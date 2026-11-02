#!/usr/bin/env python3
"""Summarize the latest exported observer phase trace; does not modify logs."""
import argparse
import json
import math
from pathlib import Path
import re
import struct

HEADER = re.compile(r"Observer phase trace: session (\d+) events (\d+) overwritten (\d+) dropped (\d+) writers (\d+) skipped updates (\d+) outside events (\d+) (\w+)")
FRAME = re.compile(r"#(\d+) frame (\d+).*?thread ([0-9a-f]+) scene ([0-9a-f]+)")
TIME = re.compile(r"frame \d+(?: (?:update|search) \d+)? ([+-]\d+)us")
UPDATE = re.compile(r"update (\d+).*?collider ([0-9a-f]+) camera collider (update begin|input B|update end)(?: bits ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}))?(?: flag (\d+))?")
SPHERE = re.compile(r"search (\d+).*?collision-user ([0-9a-f]+) sphere-bits ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) radius-bits ([0-9a-f]{8})")
RESULT = re.compile(r"search (\d+).*?collision-user ([0-9a-f]+) candidates (\d+) capacity (\d+)")
TAS = re.compile(r"native movement begin tas_frame (-?\d+) tas_flags (\d+)(?: tas_total (\d+))?")
POSE = re.compile(r"director ([0-9a-f]+) camera pose (position|target|up) bits ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) main (\d+)")
PROJECTION = re.compile(r"director ([0-9a-f]+) camera projection bits ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) ([0-9a-f]{8}) main (\d+)")


def float_bits(bits):
    return struct.unpack("<f", struct.pack("<I", bits))[0]


def expected_center(a, b):
    """Round native fadd then fmul to float32; special values are not compared."""
    out = []
    for left, right in zip(a, b):
        x, y = float_bits(left), float_bits(right)
        if not math.isfinite(x) or not math.isfinite(y):
            return None
        try:
            summed = struct.unpack("<f", struct.pack("<f", x + y))[0]
            out.append(struct.unpack("<I", struct.pack("<f", summed * 0.5))[0])
        except OverflowError:
            return None
    return tuple(out)


def analyze(text):
    headers = list(HEADER.finditer(text))
    if not headers:
        raise ValueError("no exported observer phase trace found")
    header = headers[-1]
    session, events, overwritten, dropped, writers, skipped, outside = map(int, header.groups()[:7])
    records = []
    for line in text[header.end():].splitlines():
        match = FRAME.search(line)
        if not match:
            continue
        seq, frame = map(int, match.groups()[:2])
        thread, scene = (int(value, 16) for value in match.groups()[2:])
        timing = TIME.search(line)
        tick_us = int(timing.group(1)) if timing else None
        records.append((seq, frame, thread, scene, tick_us, line))
    records.sort(key=lambda record: record[0])
    active = {}
    updates, searches, results, phases, tas_frames, poses = {}, {}, {}, {}, {}, {}
    legacy_spheres = 0
    phase_order = ("native movement begin", "camera execute begin", "camera execute end",
                   "collision execute begin", "collision execute end", "native movement end")
    for seq, frame, thread, scene, tick_us, line in records:
        scope = (frame, thread, scene)
        for marker in phase_order:
            if marker in line:
                phases.setdefault(scope, []).append(marker)
                break
        meta = TAS.search(line)
        if meta:
            tas_frames.setdefault(scope, []).append((int(meta.group(1)), int(meta.group(2)),
                                                      int(meta.group(3)) if meta.group(3) is not None else None))
        pose = POSE.search(line)
        if pose:
            director, kind, x, y, z, main = pose.groups()
            poses.setdefault(scope, {}).setdefault(director, {}).setdefault(kind, []).append(
                (int(main), (int(x, 16), int(y, 16), int(z, 16))))
        projection = PROJECTION.search(line)
        if projection:
            director, near, far, aspect, fovy, main = projection.groups()
            poses.setdefault(scope, {}).setdefault(director, {}).setdefault("projection", []).append(
                (int(main), tuple(int(v, 16) for v in (near, far, aspect, fovy))))
        match = UPDATE.search(line)
        if match:
            update_id, collider, kind, *rest = match.groups()
            key = (scope, int(update_id))
            collider = int(collider, 16)
            if kind == "update begin":
                if any(x is None for x in rest[:3]) or rest[3] is None:
                    continue
                updates[key] = {"collider": collider, "a": tuple(int(x, 16) for x in rest[:3]),
                                "flag_before": int(rest[3]), "ended": False, "b": None,
                                "start_us": tick_us, "end_us": None}
                active.setdefault(scope, []).append(key)
            elif kind == "input B" and key in updates and all(x is not None for x in rest[:3]):
                updates[key]["b"] = tuple(int(x, 16) for x in rest[:3])
            elif kind == "update end" and key in updates:
                updates[key]["ended"] = True
                updates[key]["end_us"] = tick_us
                if key in active.get(scope, []):
                    active[scope].remove(key)
            continue
        match = SPHERE.search(line)
        if match:
            search, user, x, y, z, radius = match.groups()
            user = int(user, 16)
            possible = [key for key in active.get(scope, []) if updates[key]["collider"] + 0x10 == user]
            searches[(scope, int(search))] = {"user": user, "center": tuple(int(v, 16) for v in (x, y, z)),
                                             "radius": int(radius, 16), "update": possible[0] if len(possible) == 1 else None,
                                             "start_us": tick_us}
            continue
        if "sphere-bits" in line:
            legacy_spheres += 1
        match = RESULT.search(line)
        if match:
            search, user, count, capacity = match.groups()
            results[(scope, int(search))] = (int(user, 16), int(count), int(capacity), tick_us)
    paired = [(search, results[key]) for key, search in searches.items()
              if key in results and search["user"] == results[key][0]]
    center_checked = center_mismatch = radius_checked = radius_short = 0
    search_with_entry_skip = 0
    for search, _ in paired:
        update = updates.get(search["update"])
        if update and update["b"] is not None:
            if update["flag_before"]:
                search_with_entry_skip += 1
            center = expected_center(update["a"], update["b"])
            if center is not None:
                center_checked += 1
                center_mismatch += center != search["center"]
            # Native radius includes at least the distance from center to B.
            # A small tolerance accounts for float32 rounding and FP modes.
            native_center = [float_bits(v) for v in search["center"]]
            native_b = [float_bits(v) for v in update["b"]]
            radius = float_bits(search["radius"])
            if all(math.isfinite(v) for v in native_center + native_b + [radius]) and radius >= 0:
                lower = math.dist(native_center, native_b)
                if math.isfinite(lower):
                    radius_checked += 1
                    radius_short += radius + max(1.0, lower) * 1e-5 < lower
    counts = [result[1] for _, result in paired]
    search_times = [result[3] - s["start_us"] for s, result in paired
                    if result[3] is not None and s["start_us"] is not None and result[3] >= s["start_us"]]
    update_times = [u["end_us"] - u["start_us"] for u in updates.values()
                    if u["end_us"] is not None and u["start_us"] is not None and u["end_us"] >= u["start_us"]]
    radii = [float_bits(s["radius"]) for s, _ in paired if math.isfinite(float_bits(s["radius"]))]
    complete_phases = [p for p in phases.values() if len(p) == len(phase_order) and set(p) == set(phase_order)]
    invalid_radii = sum(not math.isfinite(float_bits(s["radius"])) or float_bits(s["radius"]) < 0
                        for s in searches.values())
    complete_without_search = sum(u["ended"] and
                                  not any(s["update"] == key for s in searches.values())
                                  for key, u in updates.items())
    pose_complete = 0
    for directors in poses.values():
        complete = [pose for pose in directors.values() if all(
            len(pose.get(k, [])) == 1 and pose[k][0][0] == 1 for k in ("position", "target", "up", "projection"))]
        pose_complete += len(complete) == 1
    return {
        "session": session, "state": header.group(8), "total_events": events,
        "overwritten": overwritten, "dropped": dropped, "writers": writers,
        "skipped_updates": skipped, "outside_events": outside, "retained_records": len(records),
        "collider_begins": len(updates), "complete_collider_updates": sum(u["ended"] for u in updates.values()),
        "complete_updates_without_observed_search": complete_without_search,
        "sphere_entries": len(searches), "sphere_results": len(results), "paired_searches": len(paired),
        "legacy_sphere_entries_without_search_id": legacy_spheres, "invalid_radius_values": invalid_radii,
        "paired_with_unique_collider": sum(s["update"] is not None for s, _ in paired),
        "centers_compared": center_checked, "center_bit_mismatches": center_mismatch,
        "radius_lower_bound_checks": radius_checked, "radius_below_lower_bound": radius_short,
        "searches_with_entry_skip_flag": search_with_entry_skip,
        "complete_simple_phase_frames": len(complete_phases),
        "camera_before_collision_frames": sum(tuple(p) == phase_order for p in complete_phases),
        "tas_marked_frames": len(tas_frames),
        "tas_running_frames": sum(len(v) == 1 and bool(v[0][1] & 1) for v in tas_frames.values()),
        "tas_end_pending_frames": sum(len(v) == 1 and bool(v[0][1] & 4) for v in tas_frames.values()),
        "main_camera_pose_complete_frames": pose_complete,
        "candidate_min": min(counts) if counts else None, "candidate_max": max(counts) if counts else None,
        "radius_min": min(radii) if radii else None, "radius_max": max(radii) if radii else None,
        "search_us_min": min(search_times) if search_times else None, "search_us_max": max(search_times) if search_times else None,
        "collider_update_us_min": min(update_times) if update_times else None, "collider_update_us_max": max(update_times) if update_times else None,
        "capacity_reached": sum(count == cap and cap > 0 for _, (_, count, cap, _) in paired),
        "invalid_candidate_counts": sum(count > cap for _, (_, count, cap, _) in paired),
        "note": "Retained records only; measured durations include tracing overhead. Flags can change after entry. Radius uses a tolerant lower bound; capacity reached is not proven truncation. No TAS/lifetime guarantee.",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log", type=Path)
    args = parser.parse_args()
    try:
        report = analyze(args.log.read_text(encoding="utf-8", errors="replace"))
    except (OSError, ValueError) as exc:
        parser.exit(1, f"error: {exc}\n")
    print(json.dumps(report, ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Compare retained view-0 pose snapshots by raw STAS frame, not full game state."""
import argparse
from pathlib import Path
import sys

sys.dont_write_bytecode = True
from analyze_observer_phase_trace import FRAME, HEADER, TAS, POSE, PROJECTION


def snapshots(text, index, allow_missing_total=False):
    headers = list(HEADER.finditer(text))
    try:
        header = headers[index]
    except IndexError as exc:
        raise ValueError("phase trace occurrence not found") from exc
    next_index = headers.index(header) + 1
    end = headers[next_index].start() if next_index < len(headers) else len(text)
    session, events, overwritten, dropped, writers, skipped, outside = map(int, header.groups()[:7])
    if header.group(8) != "stopped" or dropped or writers or skipped:
        raise ValueError("trace must be stopped with no dropped writes, active writers or skipped updates")
    frames = {}
    for line in text[header.end():end].splitlines():
        match = FRAME.search(line)
        if not match:
            continue
        seq, frame = map(int, match.groups()[:2])
        scope = (frame, int(match.group(3), 16), int(match.group(4), 16))
        entry = frames.setdefault(scope, {"tas": None, "poses": {}})
        meta = TAS.search(line)
        if meta:
            if entry["tas"] is not None:
                raise ValueError("duplicate movement begin in one sampled frame")
            entry["tas"] = (int(meta.group(1)), int(meta.group(2)),
                            int(meta.group(3)) if meta.group(3) is not None else None)
        pose = POSE.search(line)
        if pose:
            director, kind, x, y, z, main = pose.groups()
            by_director = entry["poses"].setdefault(director, {})
            if kind in by_director:
                by_director[kind] = None  # repeated update: no unambiguous snapshot
            else:
                by_director[kind] = (int(main), tuple(int(v, 16) for v in (x, y, z)))
        projection = PROJECTION.search(line)
        if projection:
            director, near, far, aspect, fovy, main = projection.groups()
            by_director = entry["poses"].setdefault(director, {})
            if "projection" in by_director:
                by_director["projection"] = None
            else:
                by_director["projection"] = (int(main), tuple(int(v, 16) for v in (near, far, aspect, fovy)))
    result = {}
    omitted = 0
    for entry in frames.values():
        meta = entry["tas"]
        if meta is None or meta[0] < 0 or not (meta[1] & 1):
            continue
        if (meta[2] is None or meta[2] == 0) and not allow_missing_total:
            omitted += 1
            continue
        complete = []
        for pose in entry["poses"].values():
            if all(pose.get(k) is not None and pose[k][0] == 1 for k in ("position", "target", "up", "projection")):
                complete.append(tuple(pose[k][1] for k in ("position", "target", "up", "projection")))
        if len(complete) != 1:
            omitted += 1
            continue
        # STAS can expose the same raw frame once before and once while its
        # final input is pending consumption. Keep those two cases distinct.
        frame_key = (meta[0], bool(meta[1] & 4))
        if frame_key in result:
            raise ValueError(f"duplicate raw STAS frame/pending pair {frame_key} in trace")
        result[frame_key] = (meta[1] & 2, meta[2] or None, complete[0])
    return {"session": session, "occurrence": next_index - 1, "events": events, "overwritten": overwritten,
            "outside": outside, "omitted": omitted, "frames": result}


def compare(baseline, candidate):
    left, right = baseline["frames"], candidate["frames"]
    shared = sorted(left.keys() & right.keys())
    if not shared:
        raise ValueError("no matching TAS frames with one complete main-view pose")
    differences = [frame for frame in shared if left[frame][0] != right[frame][0]
                   or left[frame][2] != right[frame][2]
                   or (left[frame][1] is not None and right[frame][1] is not None
                       and left[frame][1] != right[frame][1])]
    missing_total = sum(left[frame][1] is None or right[frame][1] is None for frame in shared)
    return {"compared": len(shared), "first": shared[0], "last": shared[-1],
            "differences": differences, "missing_total": missing_total, "only_baseline": sorted(left.keys() - right.keys()),
            "only_candidate": sorted(right.keys() - left.keys())}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", type=Path)
    parser.add_argument("candidate", type=Path)
    parser.add_argument("--baseline-index", type=int, default=-1, help="zero-based log occurrence; negative counts from end")
    parser.add_argument("--candidate-index", type=int, default=-1)
    parser.add_argument("--allow-missing-total", action="store_true", help="compare legacy poses; result is inconclusive without script length")
    args = parser.parse_args()
    try:
        same_file = args.baseline.resolve() == args.candidate.resolve()
        baseline_text = args.baseline.read_text(encoding="utf-8", errors="replace")
        candidate_text = baseline_text if same_file else args.candidate.read_text(encoding="utf-8", errors="replace")
        baseline = snapshots(baseline_text, args.baseline_index, args.allow_missing_total)
        candidate = snapshots(candidate_text, args.candidate_index, args.allow_missing_total)
        if same_file and baseline["occurrence"] == candidate["occurrence"]:
            raise ValueError("baseline and candidate select the same trace")
        result = compare(baseline, candidate)
    except (OSError, ValueError) as exc:
        parser.exit(2, f"error: {exc}\n")
    print(f"Compared {result['compared']} retained TAS (raw frame, end-pending) pairs: {result['first']}..{result['last']}")
    print(f"Different camera poses, projection, joystick mode or script length: {len(result['differences'])}; first: {result['differences'][:5]}")
    print(f"Unpaired frames: baseline {len(result['only_baseline'])}, candidate {len(result['only_candidate'])}")
    print(f"Compared frames with unknown script length: {result['missing_total']}")
    print(f"Overwritten records: baseline {baseline['overwritten']}, candidate {candidate['overwritten']}; incomplete pose frames: {baseline['omitted']}/{candidate['omitted']}")
    print("Only recorded view-0 pose, projection values and joystick mode are compared. Inputs, RNG, gameplay, other views and identical initial conditions are not verified.")
    if result["differences"]:
        return 1
    return 2 if (result["only_baseline"] or result["only_candidate"] or baseline["omitted"] or candidate["omitted"]
                 or baseline["outside"] or candidate["outside"] or result["missing_total"]) else 0


if __name__ == "__main__":
    sys.exit(main())

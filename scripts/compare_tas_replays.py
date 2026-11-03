#!/usr/bin/env python3
"""Compare the gameplay fields saved by the current LunaKit replay format.

The format is an unversioned stream of ReplayFrame records, not TAS inputs or
camera data.  Matching files therefore do not prove identical simulation state.
"""

import argparse
import os
import struct
import sys


# include/ghost/ReplayFrame.h: little endian AArch64 layout, including trailing
# padding.  Compare fields by their bytes so even small floating-point changes
# are found, but ignore padding because it is not meaningful replay state.
FIELDS = (
    ("playerAnim", "h"),
    ("capAnim", "h"),
    ("blendWeights", "6f"),
    ("pTrans", "3f"),
    ("pRotation", "4f"),
    ("cTrans", "3f"),
    ("cRotation", "4f"),
    ("cJoint", "3f"),
    ("cSkew", "f"),
    ("isCapVisible", "?"),
    ("is2D", "?"),
    ("isHack", "?"),
)
FRAME_SIZE = 104


def field_layout():
    offset = 0
    for name, fmt in FIELDS:
        field = struct.Struct("<" + fmt)
        yield name, field, offset, offset + field.size
        offset += field.size


def frame_count(file, path):
    size = os.fstat(file.fileno()).st_size
    if not size or size % FRAME_SIZE:
        raise ValueError(f"{path}: size {size} is not a non-empty sequence of {FRAME_SIZE}-byte frames")
    return size // FRAME_SIZE


def display(values):
    return ", ".join(repr(value) for value in values)


def compare(left_path, right_path, max_differences, tas_baseline_rules=False):
    with open(left_path, "rb") as left, open(right_path, "rb") as right:
        left_count = frame_count(left, left_path)
        right_count = frame_count(right, right_path)
        if tas_baseline_rules and min(left_count, right_count) < 2:
            raise ValueError("baseline rules require at least one frame after record 0")
        print(f"Frames: {left_count} vs {right_count}")
        different_frames = 0
        displayed = 0
        skipped_initial_frames = 0
        allowed_animation_differences = 0
        for frame_index in range(min(left_count, right_count)):
            a, b = left.read(FRAME_SIZE), right.read(FRAME_SIZE)
            if len(a) != FRAME_SIZE or len(b) != FRAME_SIZE:
                raise ValueError("Replay changed or became unreadable while comparing")
            if tas_baseline_rules and frame_index == 0:
                skipped_initial_frames += 1
                continue
            differences = []
            for name, fmt, start, end in field_layout():
                if a[start:end] != b[start:end]:
                    if name == "playerAnim" and tas_baseline_rules:
                        left_anim, right_anim = fmt.unpack(a[start:end])[0], fmt.unpack(b[start:end])[0]
                        if 139 <= left_anim <= 141 and 139 <= right_anim <= 141:
                            allowed_animation_differences += 1
                            continue
                    differences.append((name, fmt.unpack(a[start:end]), fmt.unpack(b[start:end])))
            if differences:
                different_frames += 1
                if displayed < max_differences:
                    print(f"Frame {frame_index}:")
                    for name, av, bv in differences:
                        print(f"  {name}: [{display(av)}] vs [{display(bv)}]")
                    displayed += 1

        print(f"Different recorded frames: {different_frames}")
        if tas_baseline_rules:
            print(f"Skipped initial frames: {skipped_initial_frames}; allowed moon animation differences: {allowed_animation_differences}")
        if left_count != right_count:
            print(f"Unmatched frames: {abs(left_count - right_count)}")
        print("Replay does not contain TAS inputs, camera state, or all simulation state; a match is not proof of determinism.")
        return 1 if different_frames or left_count != right_count else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("baseline", help="replay recorded without the feature")
    parser.add_argument("candidate", help="replay recorded with the feature")
    parser.add_argument("--max-differences", type=int, default=5, metavar="N", help="maximum differing frames to display (default: 5)")
    parser.add_argument("--tas-baseline-rules", action="store_true", help="skip record 0 and allow moon pose 139–141 differences")
    args = parser.parse_args()
    if args.max_differences < 0:
        parser.error("--max-differences must be non-negative")
    try:
        return compare(args.baseline, args.candidate, args.max_differences, args.tas_baseline_rules)
    except (OSError, ValueError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())

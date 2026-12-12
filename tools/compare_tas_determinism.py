"""Compare complete traces from two runs of one TAS on the same game build."""
import argparse
import re
from itertools import zip_longest

FIELDS = "frame player x y z vx vy vz rng0 rng1 rng2 rng3 nerve end".split()
PAD = "hold trigger release repeat lx ly rx ry left_ax left_ay left_az left_gx left_gy left_gz right_ax right_ay right_az right_gx right_gy right_gz".split()
WITH_INPUTS = FIELDS[:-1] + [f"p{i}_{field}" for i in (1, 2) for field in PAD] + ["end"]
ROW = re.compile(r"-?\d+ [01](?: [0-9a-f]{8}){10} [0-9a-f]{1,16}(?:(?: [0-9a-f]{8}){40})? [01]\n")


def compare(off, on):
    ended = False
    count = 0
    for count, (left, right) in enumerate(zip_longest(off, on), 1):
        if ended:
            raise ValueError(f"row {count}: data after TAS end")
        for label, line in (("off", left), ("on", right)):
            if line is None:
                raise ValueError(f"row {count}: {label} log ended early")
            if not ROW.fullmatch(line):
                raise ValueError(f"row {count}: invalid {label} record")
        a, b = left.split(), right.split()
        if len(a) != len(b):
            raise ValueError(f"row {count}: different trace formats")
        fields = WITH_INPUTS if len(a) == len(WITH_INPUTS) else FIELDS
        for name, x, y in zip(fields, a, b):
            if x != y:
                raise ValueError(f"row {count}, frame {a[0]}, {name}: off={x} on={y}")
        ended = a[-1] == "1"
    if not ended:
        raise ValueError("empty or incomplete trace (missing TAS end)")
    return count


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("off")
    parser.add_argument("on")
    args = parser.parse_args()
    try:
        with open(args.off, encoding="ascii") as off, open(args.on, encoding="ascii") as on:
            print(f"Match: {compare(off, on)} samples")
    except (ValueError, OSError) as error:
        parser.exit(1, f"{error}\n")

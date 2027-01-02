#!/usr/bin/env python3
"""Check every disparity from the A53 and C906 US³Net benchmark runs."""
import argparse
import math
from pathlib import Path
import struct


def load(path):
    data = path.read_bytes()
    size = 320 * 208
    if len(data) != size * 4:
        raise ValueError(f"{path} must contain {size} FP32 disparities")
    values = struct.unpack(f"<{size}f", data)
    if not all(map(math.isfinite, values)):
        raise ValueError(f"{path} contains non-finite disparities")
    return values


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("reference", type=Path)
    parser.add_argument("candidate", type=Path)
    args = parser.parse_args()
    a, b = load(args.reference), load(args.candidate)
    errors = [abs(x - y) for x, y in zip(a, b)]
    worst = errors.index(max(errors))
    print(f"pixels={len(a)} changed={sum(x != 0 for x in errors)} "
          f"mean_abs_px={sum(errors)/len(errors):.8g} max_abs_px={errors[worst]:.8g} "
          f"worst_xy={worst % 320},{worst // 320}")
    if errors[worst]:
        raise SystemExit(1)


if __name__ == "__main__":
    main()

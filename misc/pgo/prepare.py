#!/usr/bin/env python3
# Copyright Citra Emulator Project / Azahar Emulator Project
# Licensed under GPLv2 or any later version
# Refer to the license.txt file included.

"""Prepares a recorded profile for all platforms. See README.md.

usage: prepare.py <text profile> <text profile to write>
"""

import re
import sys

# Functions that ran less than this are left out. The compiler takes code that hardly ran for cold
# and optimizes it for size, but the programs that were recorded do not use everything games use.
# Functions without a profile are compiled as usual.
MIN_COUNT = 100

# 64-bit integers in template arguments, such as std::array<u8, 16>: "long" on Linux, "long long"
# on Windows. The remapping file handles the types of parameters, but not these.
INTEGER_LITERAL = re.compile(r"L([ml])(n?\d+)E")


def windows_name(name):
    return INTEGER_LITERAL.sub(
        lambda m: "L" + {"m": "y", "l": "x"}[m[1]] + m[2] + "E", name
    )


def main():
    with open(sys.argv[1], encoding="utf-8", errors="surrogateescape") as f:
        lines = f.read().split("\n")

    header = [line for line in lines if line.startswith(":")]
    records = []
    record = []
    for line in lines:
        if line.startswith((":", "#")):
            continue
        if line:
            record.append(line)
        elif record:
            records.append(record)
            record = []

    # Each record is a name, a hash, the number of counters, then the counters.
    kept = [r for r in records if max(map(int, r[3 : 3 + int(r[2])])) >= MIN_COUNT]
    names = {r[0] for r in kept}
    output = []
    for record in kept:
        output.append(record)
        name = windows_name(record[0])
        if name not in names:
            names.add(name)
            output.append([name] + record[1:])

    with open(sys.argv[2], "w", encoding="utf-8", errors="surrogateescape") as f:
        f.write("\n".join(header) + "\n")
        for record in output:
            f.write("\n".join(record) + "\n\n")
    print(f"{len(records)} functions, {len(kept)} kept, {len(output)} written")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
"""Optionally compare the career reader with an independent file scan."""
import collections
import os
from pathlib import Path
import struct
import subprocess


def main():
    root = os.environ.get("OPENUG2_DATA")
    if not root:
        print("career_payout_check: SKIP (set OPENUG2_DATA)")
        return
    path = Path(root) / "GLOBAL" / "GLOBALB.BUN"
    if not path.is_file():
        print("career_payout_check: SKIP (GLOBAL/GLOBALB.BUN missing)")
        return
    data = path.read_bytes()

    def chunks(start, end):
        while start + 8 <= end:
            tag, size = struct.unpack_from("<II", data, start)
            payload = start + 8
            if payload + size > end:
                raise ValueError("truncated chunk")
            yield tag, payload, size
            start = payload + size

    containers = [(pos, size) for tag, pos, size in chunks(0, len(data))
                  if tag == 0x80034A10]
    pos, size = containers[0]
    tables = {tag: (at, length) for tag, at, length in chunks(pos, pos + size)}
    at, length = tables[0x34A11]
    if length % 136:
        raise ValueError("incomplete event record")
    expected = []
    for off in range(at, at + length, 136):
        key = struct.unpack_from("<I", data, off + 8)[0]
        purse = struct.unpack_from("<I", data, off + 48)[0]
        expected.append(f"{key:08x} {data[off + 55]} {purse}")
    result = subprocess.run(["build/career_payout_test", str(path)],
                            check=True, text=True, capture_output=True)
    actual = result.stdout.splitlines()
    if actual != expected:
        raise AssertionError("career reader differs from independent event scan")
    counts = collections.Counter(line.split()[1] for line in expected)
    print(f"career_payout_check: PASS ({len(expected)} event purses; "
          f"stage counts {dict(sorted(counts.items()))})")


if __name__ == "__main__":
    main()

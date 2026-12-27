#!/usr/bin/env python3
"""Optional aggregate census of HUD texture metadata; never writes game data."""
import collections
import pathlib
import struct
import sys


def records(data, start=0, end=None, depth=0):
    if end is None:
        end = len(data)
    if depth > 64:
        raise ValueError("chunk nesting too deep")
    while start < end:
        if end - start < 8:
            raise ValueError("short chunk header")
        kind, size = struct.unpack_from("<II", data, start)
        body = start + 8
        stop = body + size
        if stop > end:
            raise ValueError("chunk exceeds parent")
        if kind == 0x33310004:
            if size % 124:
                raise ValueError("partial texture record")
            for at in range(body, stop, 124):
                name = data[at + 12:at + 36].split(b"\0", 1)[0].decode("ascii")
                yield name, data[at + 86]
        elif kind & 0x80000000:
            yield from records(data, body, stop, depth + 1)
        start = stop


def main():
    root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".") / "GLOBAL"
    paths = [root / ("InGame" + name + ".bun")
             for name in ("FreeRoam", "Common", "Race", "Drag", "Drift")]
    paths += [root / "HUD_CustomTextures_ALL.bin"]
    total = collections.Counter()
    names = set()
    found = 0
    for path in paths:
        if not path.is_file():
            continue
        rows = list(records(path.read_bytes()))
        counts = collections.Counter(blend for _, blend in rows)
        total.update(counts)
        found += 1
        print(path.name + ": " + ", ".join(f"{k}={v}" for k, v in sorted(counts.items())))
        additive = sorted(name for name, blend in rows if blend == 2)
        names.update(additive)
        print("  byte 2: " + ", ".join(additive))
    if not found:
        print("SKIP: no HUD packs found")
        return
    print(f"TOTAL {found} packs: " + ", ".join(f"{k}={v}" for k, v in sorted(total.items())))
    print(f"BYTE 2: {len(names)} distinct names")


if __name__ == "__main__":
    main()

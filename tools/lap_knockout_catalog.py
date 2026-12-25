"""Optional aggregate check; never copies game data into fixtures."""
import collections
from pathlib import Path
import struct
import sys

root = Path(sys.argv[1]) if len(sys.argv) > 1 else None
if root is None or not (root / "GLOBAL/GLOBALB.BUN").is_file():
    print("SKIP: supply an installed data directory")
    sys.exit(0)
data = (root / "GLOBAL/GLOBALB.BUN").read_bytes()
records = []

def walk(start, end, depth=0):
    if depth >= 64:
        raise ValueError("excessive nesting")
    while start < end:
        if end - start < 8:
            raise ValueError("short chunk")
        tag, size = struct.unpack_from("<II", data, start)
        body, limit = start + 8, start + 8 + size
        if limit > end:
            raise ValueError("chunk outside parent")
        if tag == 0x34201:
            if size % 296:
                raise ValueError("partial track record")
            for at in range(body, limit, 296):
                name = data[at:at+64].split(b"\0", 1)[0].decode("ascii", errors="replace")
                event, flags = struct.unpack_from("<I4xI", data, at+140)
                records.append((event, flags, name))
        elif tag >> 28 == 8:
            walk(body, limit, depth+1)
        start = limit

walk(0, len(data))
circuit = sorted(event for event, flags, _ in records
                 if flags & 1 and not flags & (8192 | 2048 | 8 | 2))
named = sum("knock" in name.lower() or "lapko" in name.lower()
            or "lap_ko" in name.lower() for _, _, name in records)
print(f"Track records: {len(records)}; Circuit: {len(circuit)}; knockout-named: {named}")
print("Circuit option candidates: " + ", ".join(map(str, circuit)))
print("Flag histogram: " + str(dict(sorted(collections.Counter(f for _, f, _ in records).items()))))
print("No separate knockout flag is established by this check.")
language = root / "LANGUAGES/English.bin"
if language.is_file():
    text = language.read_bytes()
    tag, size = struct.unpack_from("<II", text)
    if tag != 0x39000 or size > len(text)-8:
        raise ValueError("unsupported language chunk")
    header, count, table, area = struct.unpack_from("<IIII", text, 8)
    if header not in (16, 32) or table+count*8 > size or area > size:
        raise ValueError("invalid language table")
    wanted = {0x7FD73849, 0x5D82DBA2, 0x1B59940C}
    found = set()
    for i in range(count):
        key, offset = struct.unpack_from("<II", text, 8+table+i*8)
        if key in wanted:
            start = 8+area+offset
            end = text.index(b"\0", start, 8+size)
            print(f"Caption {key:08x}: " + text[start:end].decode("ascii"))
            found.add(key)
    if found != wanted:
        raise ValueError("missing knockout captions")
else:
    print("SKIP: English language table unavailable")

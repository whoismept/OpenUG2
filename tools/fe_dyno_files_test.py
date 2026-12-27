"""Optional aggregate checks of a player's own files; no game data is retained."""
import math
from pathlib import Path
import re
import struct
import sys
from jdlz import jdlz_decompress

if len(sys.argv) != 2:
    print("SKIP: pass an installation directory for optional file checks")
    raise SystemExit(0)
root = Path(sys.argv[1])
paths = [root / "GLOBAL/GLOBALB.BUN", root / "GLOBAL/InGamePerformanceTuning.bun"]
if not all(p.is_file() for p in paths):
    print("SKIP: optional uncompressed bundles unavailable")
    raise SystemExit(0)

def chunks(data, start=0, end=None):
    end = len(data) if end is None else end
    p = start
    while p + 8 <= end:
        tag, size = struct.unpack_from("<II", data, p)
        q = p + 8
        assert q + size <= end
        yield tag, data[q:q+size]
        if tag >> 28 == 8:
            yield from chunks(data, q, q+size)
        p = q + size

rows = grades = tables = 0
for tag, data in chunks(paths[0].read_bytes()):
    if tag != 0x34600:
        continue
    tables += 1
    assert data[:8] == b"\x11" * 8 and (len(data)-8) % 0x890 == 0
    for p in range(8, len(data), 0x890):
        idle, _, maximum = struct.unpack_from("<3f", data, p+0x300)
        assert 0 <= idle < maximum
        for off in (0x310, 0x334, 0x570, 0x5b0, 0x5f0):
            assert all(math.isfinite(x) and x >= 0 for x in struct.unpack_from("<9f", data, p+off))
        rows += 1
        grades += 3
assert tables == 1 and rows > 0
names = set()
for tag, data in chunks(paths[1].read_bytes()):
    if tag == 0x30210 and data[4:8] == b"JDLZ":
        data = jdlz_decompress(data[4:])
    names.update(re.findall(rb"UI_[A-Za-z0-9_]+\.fng", data))
assert b"UI_PerformanceDyno_Chart.fng" in names
print(f"files: {rows} stock curves, {grades} grade curves, {len(names)} tuning packages including chart")

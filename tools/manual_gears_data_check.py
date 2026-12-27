"""Optional aggregate label check; reads data only and retains no game bytes."""
import pathlib
import struct
import sys

root = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else None
if root is None or any(not (root / "LANGUAGES" / name).is_file()
                       for name in ("English.bin", "Labels.bin")):
    print("SKIP: language data unavailable")
    sys.exit(0)


def entries(name):
    data = (root / "LANGUAGES" / name).read_bytes()
    position = data.find(struct.pack("<I", 0x39000))
    assert position >= 0
    size = struct.unpack_from("<I", data, position + 4)[0]
    payload = data[position + 8:position + 8 + size]
    header, count, table, area = struct.unpack_from("<4I", payload)
    assert header in (16, 32) and table + count * 8 <= len(payload)
    result = {}
    for i in range(count):
        key, offset = struct.unpack_from("<II", payload, table + i * 8)
        start = area + offset
        text = payload[start:payload.index(b"\0", start)].decode("latin1")
        result.setdefault(key, []).append(text)
    return result


english, labels = entries("English.bin"), entries("Labels.bin")
for key, text, label in ((0xd31407e7, "Transmission", "OPT_PLAYER_TRANSMISSION"),
                         (0x1b3a2485, "Manual", "TRANS_TYPE_MANUAL"),
                         (0x61cb0720, "Auto", "TRANS_TYPE_AUTO"),
                         (0xf760eabe, "Player", "OPT_PLAYER")):
    assert english.get(key) == [text] and labels.get(key) == [label]
    print(f"{text}: 1 matching entry and 1 matching symbolic label")
print("Player grouping supported; row order and driving behaviour unverified")

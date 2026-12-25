"""Optional aggregate check against player-owned data. No strings are exported."""
import collections
from pathlib import Path
import struct
import sys


def chunks(data):
    p = 0
    while p + 8 <= len(data):
        tag, size = struct.unpack_from('<II', data, p)
        if p + 8 + size > len(data):
            break
        yield tag, data[p + 8:p + 8 + size]
        p += 8 + size


def check(root):
    path = root / 'GLOBAL/GLOBALB.BUN'
    if not path.exists():
        print('SKIP: career data unavailable')
        return 77
    career = next(payload for tag, payload in chunks(path.read_bytes()) if tag == 0x80034A10)
    tables = dict(chunks(career))
    pool = tables[0x34A1D]
    sms = tables[0x34A17]
    assert len(sms) % 20 == 0
    rows = []
    for p in range(0, len(sms), 20):
        off, trigger, cls, flag, kind = struct.unpack_from('<HBBBB', sms, p)
        end = pool.index(0, off)
        name = pool[off:end].decode('ascii')
        arg, = struct.unpack_from('<I', sms, p + 8)
        rows.append((name, trigger, kind, arg))
    print('Message records:', len(rows))
    print('Kinds:', sorted(collections.Counter(r[2] for r in rows).items()))
    chosen = [r for r in rows if r[0] == 'SMS_INSTRUCTION' or r[0].startswith('SMS_LOC_TEXT_')]
    print('Opening instructions:', sum(r[0] == 'SMS_INSTRUCTION' for r in rows))
    print('District notices:', sum(r[0].startswith('SMS_LOC_TEXT_') for r in rows))
    print('District count/stage pairs:', sorted((r[3] & 65535, r[3] >> 16) for r in chosen if r[0].startswith('SMS_LOC_TEXT_')))
    assert len(rows) == 167 and len(chosen) == 5
    assert all(r[1] in (10, 12) and 0 < r[3] >> 16 < 8 for r in chosen if r[0].startswith('SMS_LOC_TEXT_'))
    print('PASS: aggregate record checks; timing remains a project choice')
    return 0


if __name__ == '__main__':
    if len(sys.argv) != 2:
        print('SKIP: provide a player data directory')
        sys.exit(77)
    sys.exit(check(Path(sys.argv[1])))

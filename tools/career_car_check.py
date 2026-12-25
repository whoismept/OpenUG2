#!/usr/bin/env python3
"""Independently count car/event references in optional installed career data."""
import os
from pathlib import Path
import struct
import sys


def name_hash(name):
    value = 0xffffffff
    for byte in name.encode('ascii'):
        value = (value * 33 + byte) & 0xffffffff
    return value


def check(root):
    data = (root / 'GLOBAL' / 'GLOBALB.BUN').read_bytes()

    def chunks(start, end):
        while start + 8 <= end:
            tag, size = struct.unpack_from('<II', data, start)
            if start + 8 + size > end:
                raise ValueError('chunk exceeds container')
            yield tag, start + 8, size
            start += 8 + size

    for tag, start, size in chunks(0, len(data)):
        if tag == 0x80034a10:
            tables = {tag: (start, size) for tag, start, size in chunks(start, start + size)}
            break
    else:
        raise ValueError('no career container')
    start, size = tables[0x34a11]
    if size % 136:
        raise ValueError('partial event row')
    races = {struct.unpack_from('<I', data, row + 8)[0]: row
             for row in range(start, start + size, 136)}
    forward = {key for key, row in races.items()
               if not data[row + 26] & 1 and data[row + 15] in (0, 1, 2, 4, 5)
               and struct.unpack_from('<H', data, row + 24)[0]}
    start, size = tables[0x34a1f]
    if size % 12:
        raise ValueError('partial car row')
    rows = list(struct.iter_unpack('<III', data[start:start + size]))
    installed = {name_hash(path.name) for path in (root / 'CARS').iterdir() if path.is_dir()}
    references = [value for row in rows for value in row[1:] if value]
    unique = len({row[0] for row in rows}) == len(rows)
    unresolved = sum(value not in races for value in references)
    absent = sum(row[0] not in installed for row in rows)
    print(f'career-car-check: {len(rows)} rows; {len(references)} event references; '
          f'{unresolved} unresolved; {absent} cars absent; unique={unique}')
    unsupported = sum(all(row[1:]) and not any(value in forward for value in row[1:]) for row in rows)
    print('cars without an offerable prerequisite:', unsupported)
    print('nonzero references by column:', *(sum(row[i] != 0 for row in rows) for i in (1, 2)))
    return 0 if rows and unique and not unresolved and not absent else 1


if __name__ == '__main__':
    root = os.environ.get('OPENUG2_DATA')
    if not root or not (Path(root) / 'GLOBAL' / 'GLOBALB.BUN').is_file():
        print('career-car-check: SKIP (set OPENUG2_DATA to installed files)')
        sys.exit(0)
    try:
        sys.exit(check(Path(root)))
    except (OSError, ValueError, KeyError) as error:
        print(f'career-car-check: FAIL ({error})')
        sys.exit(1)

"""Optional aggregate check; reads a supplied game-data directory, writes nothing."""
import pathlib
import struct
import sys

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else '.')
path = root / 'GLOBAL' / 'GLOBALB.BUN'
if not path.is_file():
    print('career movie data: SKIP (GLOBAL/GLOBALB.BUN absent)')
    sys.exit(0)
data = path.read_bytes()


def chunks(start, end):
    while start + 8 <= end:
        tag, size = struct.unpack_from('<II', data, start)
        stop = start + 8 + size
        if stop > end:
            raise ValueError('truncated chunk')
        yield tag, start + 8, stop
        start = stop


def inspect(start, end):
    for tag, begin, stop in chunks(start, end):
        if tag == 0x80034A10:
            rows = {t: data[a:b] for t, a, b in chunks(begin, stop)}
            if not all(t in rows for t in (0x34A11, 0x34A12, 0x34A18, 0x34A1D)):
                continue
            pool = rows[0x34A1D]
            races = rows[0x34A11]
            stages = rows[0x34A18]
            assert len(races) % 136 == len(stages) % 80 == 0
            movies = {}
            named = 0
            for pos in range(0, len(races), 136):
                row = races[pos:pos+136]
                offset = struct.unpack_from('<H', row, 4)[0]
                assert offset < len(pool) and pool.find(b'\0', offset) >= 0
                name = pool[offset:pool.index(b'\0', offset)].decode('ascii')
                if name:
                    named += 1
                    movies[struct.unpack_from('<I', row, 8)[0]] = name
            files = {f.stem.lower() for f in (root / 'MOVIES').glob('*') if f.suffix.lower() == '.vp6'}
            matched = 0
            for pos in range(0, len(stages), 80):
                row = stages[pos:pos+80]
                name = movies.get(struct.unpack_from('<I', row, 40)[0], '')
                if name:
                    assert name.lower() in files or (name + '_en').lower() in files
                    matched += 1
            print(f'career movie data: {len(races)//136} events, {len(stages)//80} stages, '
                  f'{named} win-movie references, {matched} stage-ending references with files; '
                  f'opening file present: {"scene01_en" in files}')
            return True
        if tag & 0x80000000 and inspect(begin, stop):
            return True
    return False


assert inspect(0, len(data)), 'main career records absent'

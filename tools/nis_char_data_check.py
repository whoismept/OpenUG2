"""Optional independent structural census; prints aggregate results only."""
import pathlib
import struct
import sys


def u32(p, o):
    return struct.unpack_from('<I', p, o)[0]


def chunks(p):
    at = 0
    while at < len(p):
        assert len(p) - at >= 8
        tag, size = struct.unpack_from('<II', p, at)
        at += 8
        assert size <= len(p) - at
        yield tag, p[at:at + size]
        at += size


def hash_name(s):
    h = 0xffffffff
    for c in s:
        h = (h * 33 + c) & 0xffffffff
    return h


def bank(p):
    start = 0 if p[:4] == b'\x7fELF' else 8
    p = p[start:]
    assert p[:7] == b'\x7fELF\x01\x01\x01'
    shoff = u32(p, 32)
    count, strings = struct.unpack_from('<HH', p, 48)
    sections = [struct.unpack_from('<10I', p, shoff + 40 * i) for i in range(count)]
    names = p[sections[strings][4]:][:sections[strings][5]]
    sec = {names[s[0]:].split(b'\0')[0]: (i, s) for i, s in enumerate(sections)}
    di, ds = sec[b'.data']
    data = bytearray(p[ds[4]:][:ds[5]])
    _, ss = sec[b'.symtab']
    syms = [struct.unpack_from('<IIIBBH', p, ss[4] + i) for i in range(0, ss[5], 16)]
    _, ts = sec[b'.strtab']
    text = p[ts[4]:][:ts[5]]
    if b'.rel.data' in sec:
        _, rs = sec[b'.rel.data']
        for i in range(0, rs[5], 8):
            at, info = struct.unpack_from('<II', p, rs[4] + i)
            assert info & 255 == 2
            sym = syms[info >> 8]
            assert sym[5] in (0, di)
            addend = struct.unpack_from('<i', data, at)[0]
            value = (sym[1] if sym[5] == di else 0) + addend
            assert 0 <= value <= len(data)
            struct.pack_into('<I', data, at, value)
    return data, [(text[s[0]:].split(b'\0')[0], s[1]) for s in syms if s[5] == di]


def census(root):
    files = sorted((root / 'NIS').glob('Scene_IntroNis*_BundleB.bun'))
    if not files:
        print('nis_char_data_check: SKIP (no race bundles)')
        return
    actors = meshes = skeletons = clips = matched = bone_count = vertices = palettes = 0
    sizes = {}
    for path in files:
        p = path.read_bytes()
        aa, mm, sk, cc = [], set(), set(), set()
        def visit(buf):
            nonlocal meshes, skeletons, clips, bone_count, vertices, palettes
            for tag, q in chunks(buf):
                if tag == 0x37040:
                    assert len(q) >= 144
                    aa.append(struct.unpack_from('<I', q, 8 + 0x50)[0:1] +
                              (u32(q, 8 + 0x70), u32(q, 8 + 0x6c)))
                    matrix = struct.unpack_from('<16f', q, 24)
                    assert all(abs(matrix[i] - (1 if i == 15 else 0)) < 1e-5 for i in (3, 7, 11, 15))
                if tag == 0x80134010:
                    parts = {}
                    def mesh_parts(buf):
                        for leaf, data in chunks(buf):
                            parts[leaf] = data
                            if leaf >> 28 == 8:
                                mesh_parts(data)
                    mesh_parts(q)
                    mm.add(u32(parts[0x134011], 24)); meshes += 1
                    def clean(data):
                        while data[:4] == b'\x11' * 4:
                            data = data[4:]
                        return data
                    vv, ss, ii = (clean(parts[t]) for t in (0x134b01, 0x134b02, 0x134b03))
                    assert len(vv) % 60 == len(ss) % 60 == len(ii) % 2 == 0
                    nv = len(vv) // 60; vertices += nv
                    indices = struct.unpack('<' + 'H' * (len(ii) // 2), ii)
                    for off in range(0, len(ss), 60):
                        first, count = u32(ss, off + 52), u32(ss, off + 12)
                        assert count % 3 == 0 and first + count <= len(indices)
                        palettes += 1
                        for index in set(indices[first:first + count]):
                            assert index < nv
                            weights = struct.unpack_from('<3f', vv, index * 60 + 36)
                            slots = struct.unpack_from('<3f', vv, index * 60 + 48)
                            assert abs(sum(weights) - 1) < 0.001
                            for weight, slot in zip(weights, slots):
                                if weight > 0:
                                    assert 0 <= slot < 19 and slot == int(slot)
                                    assert ss[off + 33 + int(slot)] < 64
                if tag in (0xe34009, 0xe34010):
                    data, syms = bank(q)
                    for name, at in syms:
                        if name.startswith(b'__Skeleton:::'):
                            sk.add(hash_name(name.split(b':::')[1])); skeletons += 1
                            n = u32(data, at + 8); bone_count += n
                            assert 1 <= n <= 64
                            for b in range(n):
                                off = at + 16 + 112 * b
                                scale = struct.unpack_from('<3f', data, off)
                                parent = struct.unpack_from('<i', data, off + 12)[0]
                                assert -1 <= parent < b
                                assert all(abs(x - 1) < 1e-5 for x in scale)
                        if name.startswith(b'__AnimationBank:::'):
                            n, arr, names = u32(data, at + 4), u32(data, at + 16), u32(data, at + 20)
                            for i in range(n):
                                off = u32(data, names + 4 * i)
                                name = data[off:].split(b'\0')[0]
                                cc.add(hash_name(name)); clips += 1
                if tag & 0x80000000 and tag != 0x80134010:
                    # Resource blobs are not chunk trees.
                    if tag >> 28 == 8:
                        visit(q)
        visit(p)
        for mesh, skeleton, clip in aa:
            assert mesh in mm and skeleton in sk and clip in cc
            matched += 1
        actors += len(aa)
        sizes[path.stem] = len(aa)
    assert len(files) == 28 and matched == actors
    print(f'nis_char_data_check: PASS; {len(files)} race bundles, {actors} actors, {matched} complete references')
    print(f'{meshes} mesh headers, {skeletons} skeleton symbols, {bone_count} bones with unit bind scale, {clips} named channels/clips')
    print(f'{vertices} vertices, {palettes} submesh palettes; referenced weights sum to one')
    print(f'scenes 08/12: {sizes["Scene_IntroNis08_BundleB"]}/{sizes["Scene_IntroNis12_BundleB"]} actors')


if __name__ == '__main__':
    census(pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path('build/no-such-character-root'))

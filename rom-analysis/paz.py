"""Natsume .paz archives: LZS container (halfword LZ) around an "add\\0" pack.
usage: python -I paz.py <extracted/files dir> <outdir>
LZS header: magic, u32 ver, u32 data_off, u32 literals_off, u32 out_size, u32 file_size, u32 0x100, 0, name.
  Control stream at data_off: u16 flags, LSB first; 1 = copy one halfword from the literal stream,
  0 = u16 match: length (w&7)+1 halfwords, distance w>>3 halfwords.
Pack header: "add\\0", u32 4, u32 0x20, u32 0x20(dir_off), u32 count, u32 size; entries (0x20 bytes): u32 off, size, 0, stamp, name_off, 0, 0, 0."""
import struct, sys, os, glob, json, collections

def lzs(d):
    assert d[:4] == b'LZS\0'
    q, lit, size, _ = struct.unpack_from('<4I', d, 8)
    out = []; n = (size + 1) // 2
    while len(out) < n:
        f = struct.unpack_from('<H', d, q)[0]; q += 2
        for b in range(16):
            if len(out) >= n: break
            if f >> b & 1:
                out.append(struct.unpack_from('<H', d, lit)[0]); lit += 2
            else:
                w = struct.unpack_from('<H', d, q)[0]; q += 2
                for _ in range((w & 7) + 1): out.append(out[-(w >> 3)])
    return struct.pack(f'<{len(out)}H', *out)[:size]

def pack(b):
    """[(name, hash, data)]"""
    assert b[:4] == b'add\0', b[:16]
    d0, cnt = struct.unpack_from('<2I', b, 12)
    r = []
    for i in range(cnt):
        o, s, _, h, n = struct.unpack_from('<5I', b, d0 + i * 32)
        r.append((b[n:b.index(b'\0', n)].decode('shift_jis', 'replace'), h, b[o:o+s]))
    return r

if __name__ == '__main__':
    src, dst = sys.argv[1:3]
    ext = collections.Counter(); sz = collections.Counter(); mg = collections.Counter(); idx = {}
    for p in sorted(glob.glob(src + '/*.paz')):
        a = os.path.basename(p)[:-4]
        es = pack(lzs(open(p, 'rb').read()))
        idx[a] = [(n, hex(h), len(x)) for n, h, x in es]
        for n, h, x in es:
            e = n.rsplit('.', 1)[-1]; ext[e] += 1; sz[e] += len(x); mg[e, bytes(x[:4])] += 1
            assert not set(n) & set('/\\:') and n not in ('', '.', '..'), n
            os.makedirs(f'{dst}/{a}', exist_ok=True); open(f'{dst}/{a}/{n}', 'wb').write(x)
    json.dump(idx, open(dst + '/index.json', 'w', encoding='utf-8'), indent=0, ensure_ascii=False)
    print(sum(ext.values()), 'entries', [(e, k, sz[e]) for e, k in ext.most_common()])
    print(mg.most_common(40))

"""Read-only Nintendo DS ROM reader: header, file table, overlays, BLZ/LZ10/LZ11 decompression.
usage: python -I ndsfs.py <rom> <outdir>   (extracts everything, never writes to the ROM)"""
import struct, sys, os, json

def u32(d, o): return struct.unpack_from('<I', d, o)[0]
def u16(d, o): return struct.unpack_from('<H', d, o)[0]

def files(d):
    """[(path, id, offset, size)] from the FNT/FAT"""
    fnt, fat, out = u32(d, 0x40), u32(d, 0x48), []
    def walk(i, p):
        so, fid = struct.unpack_from('<IH', d, fnt + (i & 0xfff) * 8)
        q = fnt + so
        while d[q]:
            l = d[q] & 0x7f
            nm = d[q+1:q+1+l].decode('shift_jis', 'replace')
            if d[q] & 0x80:
                walk(u16(d, q+1+l), p + nm + '/'); q += 3 + l
            else:
                a, e = struct.unpack_from('<II', d, fat + fid * 8)
                out.append((p + nm, fid, a, e - a)); fid += 1; q += 1 + l
    walk(0xf000, '')
    return out

def blz(d):
    """Decompress a bottom-LZ (backward) blob as used for arm9/overlays"""
    inc = u32(d, len(d) - 4)
    if inc == 0: return bytes(d[:-4])
    enc = u32(d, len(d) - 8)
    hdr, enc = enc >> 24, enc & 0xffffff
    out = bytearray(d) + bytearray(inc)
    src, dst, stop = len(d) - hdr, len(out), len(d) - enc
    while src > stop:
        src -= 1; flags = out[src]
        for b in range(8):
            if src <= stop: break
            if flags & (0x80 >> b):
                src -= 2; v = out[src] | out[src+1] << 8
                n, disp = (v >> 12) + 3, (v & 0xfff) + 3
                for _ in range(n):
                    dst -= 1; out[dst] = out[dst + disp]
            else:
                src -= 1; dst -= 1; out[dst] = out[src]
    return bytes(out)

def lz(d):
    """Decompress LZ10/LZ11, or return None if it is not one"""
    if len(d) < 5 or d[0] not in (0x10, 0x11): return None
    size, p, out = u32(d, 0) >> 8, 4, bytearray()
    if not size: size = u32(d, 4); p = 8
    try:
        while len(out) < size:
            f = d[p]; p += 1
            for b in range(8):
                if len(out) >= size: break
                if f & (0x80 >> b):
                    x = d[p]
                    if d[0] == 0x10:
                        n, disp, p = (x >> 4) + 3, ((x & 15) << 8 | d[p+1]) + 1, p + 2
                    elif x >> 4 == 0:
                        n, disp, p = ((x & 15) << 4 | d[p+1] >> 4) + 0x11, ((d[p+1] & 15) << 8 | d[p+2]) + 1, p + 3
                    elif x >> 4 == 1:
                        n, disp, p = ((x & 15) << 12 | d[p+1] << 4 | d[p+2] >> 4) + 0x111, ((d[p+2] & 15) << 8 | d[p+3]) + 1, p + 4
                    else:
                        n, disp, p = (x >> 4) + 1, ((x & 15) << 8 | d[p+1]) + 1, p + 2
                    if disp > len(out): return None
                    for _ in range(n): out.append(out[-disp])
                else:
                    out.append(d[p]); p += 1
    except IndexError: return None
    return bytes(out[:size])

def main(rom, outdir):
    d = open(rom, 'rb').read()
    def put(p, b):
        p = os.path.join(outdir, p); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(b)
    a9 = d[u32(d, 0x20):u32(d, 0x20) + u32(d, 0x2c)]
    put('code/arm9.bin', blz(a9))
    put('code/arm7.bin', d[u32(d, 0x30):u32(d, 0x30) + u32(d, 0x3c)])
    o, fat = u32(d, 0x50), u32(d, 0x48)
    ovl = []
    for i in range(u32(d, 0x54) // 32):
        oid, ram, size, bss, si, se, fid, fl = struct.unpack_from('<8I', d, o + i * 32)
        a, e = struct.unpack_from('<II', d, fat + fid * 8)
        b = d[a:e]
        if fl >> 24 & 1: b = blz(b[:fl & 0xffffff])
        assert len(b) == size, (i, len(b), size)
        put(f'code/overlay9_{oid:02}.bin', b)
        ovl.append(dict(id=oid, ram=hex(ram), size=size, bss=bss, sinit=[hex(si), hex(se)], file=fid, flags=hex(fl)))
    fs = files(d)
    for p, fid, a, z in fs: put('files/' + p, d[a:a+z])
    json.dump(dict(overlays=ovl, files=[dict(path=p, id=f, offset=a, size=z) for p, f, a, z in fs]),
              open(os.path.join(outdir, 'index.json'), 'w', encoding='utf-8'), indent=1, ensure_ascii=False)
    return d, a9, ovl, fs

if __name__ == '__main__':
    assert lz(bytes([0x10, 6, 0, 0, 0x20, 65, 66, 0x10, 1])) == b'ABABAB'
    d, a9, ovl, fs = main(sys.argv[1], sys.argv[2])
    print(len(fs), 'files,', len(ovl), 'overlays')
    for v in ovl: print(v)

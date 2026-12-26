"""Put changed archive entries into a NEW copy of the ROM. The original is only read.
build(rom, out, {'adt_00.paz': {'adt_00.bin': new_bytes}})   entries may change size.
usage: python -X utf8 build_rom.py <rom>    self-check on real archives, writes nothing"""
import struct, sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'rom-analysis'))
import ndsfs, paz

def compress(b, head):
    """LZS, reusing the original header up to data_off (name included)"""
    size = len(b); b = b + b'\0' * (size & 1); h = struct.unpack(f'<{len(b)//2}H', b)
    n, i, last, prev = len(h), 0, {}, [-1] * len(h)
    toks, lits = [], []
    def index(k):
        if k + 1 < n: key = (h[k], h[k+1]); prev[k] = last.get(key, -1); last[key] = k
    while i < n:
        best = dist = 0
        if i + 1 < n:
            j, tries = last.get((h[i], h[i+1]), -1), 64
            while j >= 0 and i - j <= 0x1fff and tries:
                l = 2
                while l < 8 and i + l < n and h[j+l] == h[i+l]: l += 1
                if l > best: best, dist = l, i - j
                if l == 8: break
                j = prev[j]; tries -= 1
        if best: toks.append(dist << 3 | best - 1)
        else: toks.append(None); lits.append(h[i]); best = 1
        for k in range(i, i + best): index(k)
        i += best
    ctl = []
    for k in range(0, len(toks), 16):
        g = toks[k:k+16]
        ctl.append(sum(1 << b for b, t in enumerate(g) if t is None)); ctl += [t for t in g if t is not None]
    q = struct.unpack_from('<I', head, 8)[0]; lo = q + 2 * len(ctl); out = bytearray(head[:q])
    struct.pack_into('<3I', out, 12, lo, size, lo + 2 * len(lits))
    return bytes(out) + struct.pack(f'<{len(ctl)}H', *ctl) + struct.pack(f'<{len(lits)}H', *lits)

def repack(d, changes):
    old, left = paz.lzs(d), dict(changes)
    d0, cnt = struct.unpack_from('<2I', old, 12); out = bytearray(old[:struct.unpack_from('<I', old, d0)[0]])
    for i in range(cnt):                                                    # entries follow each other in order, each at a multiple of 16
        o, s, _, _, n = struct.unpack_from('<5I', old, d0 + i * 32); new = left.pop(old[n:old.index(b'\0', n)].decode('shift_jis'), old[o:o+s])
        out += b'\0' * (-len(out) % 16) if i else b''; struct.pack_into('<2I', out, d0 + i * 32, len(out), len(new)); out += new
    if left: raise KeyError(f'not in archive: {list(left)}')
    struct.pack_into('<I', out, 20, len(out))
    if not changes: assert out == old
    r = compress(bytes(out), d)
    assert paz.lzs(r) == bytes(out)
    return r

def crc16(b):
    c = 0xffff
    for x in b:
        c ^= x
        for _ in range(8): c = c >> 1 ^ (0xa001 if c & 1 else 0)
    return c

def build(rom, out, changes):
    if os.path.exists(out) and os.path.samefile(rom, out): raise ValueError('refusing to overwrite the original ROM')
    d = bytearray(open(rom, 'rb').read()); fat, end = ndsfs.u32(d, 0x48), ndsfs.u32(d, 0x80)
    where = {p: (f, a, z) for p, f, a, z in ndsfs.files(d)}
    for p, ch in changes.items():
        f, a, z = where[p]; new = repack(bytes(d[a:a+z]), ch)
        if len(new) > z:
            a = (end + 0x1ff) & ~0x1ff; end = a + len(new)
            if end > len(d): raise ValueError('ROM is full')
        d[a:a+len(new)] = new; struct.pack_into('<2I', d, fat + f * 8, a, a + len(new))
    struct.pack_into('<I', d, 0x80, end); struct.pack_into('<H', d, 0x15e, crc16(d[:0x15e]))
    open(out, 'wb').write(d)

if __name__ == '__main__':
    d = open(sys.argv[1], 'rb').read()
    assert crc16(d[:0x15e]) == struct.unpack_from('<H', d, 0x15e)[0], 'header CRC'
    F = {p: d[a:a+z] for p, _, a, z in ndsfs.files(d)}
    for p in sys.argv[2:] or ['adt_00.paz', 'adv_cmn0.paz', 'adt_pg.paz', 'stt_KIV04.paz']:
        r = repack(F[p], {}); print(p, 'original', len(F[p]), 'repacked', len(r))

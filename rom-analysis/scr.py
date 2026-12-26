"""Tile screens (.scr): "scr\\0", u16 screens, u16 1, u16 32, u16 32, u32 32, u32 size; at 32 the DS map entries (10 bit tile, mirror x, mirror y, palette).
usage: python -I scr.py <out.png> <in.char> <in.scr>...   draws the screens side by side"""
import sys, struct, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image
import tex

def render(d, t):
    bank = {}; n = struct.unpack_from('<H', d, 4)[0]; o = Image.new('RGBA', (256, 256 * n))
    for i, e in enumerate(struct.unpack_from('<%dH' % (n * 1024), d, 32)):
        b, k = e >> 12, e & 1023
        if b not in bank: bank[b] = tex.decode(t, b, True)
        c = bank[b].crop((k % 32 * 8, k // 32 * 8, k % 32 * 8 + 8, k // 32 * 8 + 8))
        if e & 1024: c = c.transpose(0)
        if e & 2048: c = c.transpose(1)
        o.paste(c, (i % 32 * 8, i // 32 * 8))
    return o

if __name__ == '__main__':
    t = open(sys.argv[2], 'rb').read(); L = [render(open(p, 'rb').read(), t) for p in sys.argv[3:]]
    o = Image.new('RGB', (260 * len(L), max(i.size[1] for i in L)), (60, 60, 90))
    for k, i in enumerate(L): o.paste(i, (260 * k, 0), i)
    o.save(sys.argv[1])

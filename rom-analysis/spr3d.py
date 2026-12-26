"""Sprite sheets (.spr3d): count at 12, place of the offsets (24) at 16; each sprite = u32 parts, u32 offset, then 20 bytes a part:
u16 ?, palette bank, s16 x, y, w, h, u16 u, v, uw, vh. A negative w or h mirrors the part, which then ends at x or y.
Tile sprites (.spr2d, flat) are the same with 14 bytes a part: s16 x, y, w, h and the three DS sprite words; their picture is a .char.
usage: python -I spr3d.py <in.spr3d or .spr2d> <in.tex or .char> <out.png>   draws every sprite with its number"""
import sys, struct, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from PIL import Image, ImageDraw
import tex

def tile(d, o):
    """a part of a tile sprite in the form of the others"""
    x, y, w, h, _, a, c = struct.unpack_from('<4h3H', d, o); fx, fy = a & 0x1000, a & 0x2000
    return o, c & 0xc00, c >> 12, x + w * (fx > 0), y + h * (fy > 0), -w if fx else w, -h if fy else h, c % 32 * 8, (c & 1023) // 32 * 8, w, h

def sprites(d, flat=False):
    n = struct.unpack_from('<I', d, 12)[0]; out = []
    for o in struct.unpack_from('<%dI' % n, d, struct.unpack_from('<I', d, 16)[0]):
        k, a = struct.unpack_from('<2I', d, o)
        if flat: out.append([tile(d, a + 14 * i) for i in range(k)]); continue
        out.append([(a + 20 * i,) + struct.unpack_from('<2H4h4H', d, a + 20 * i) for i in range(k)] if k < 200 and a + 20 * k <= len(d) else [])
    return out

def render(s, t, bank):
    """one sprite as a picture, and the position of its top left corner"""
    box = [(min(p[3], p[3] + p[5]), min(p[4], p[4] + p[6]), abs(p[5]), abs(p[6])) for p in s]
    x0, y0 = min(b[0] for b in box), min(b[1] for b in box); x1, y1 = max(b[0] + b[2] for b in box), max(b[1] + b[3] for b in box)
    im = Image.new('RGBA', (max(x1 - x0, 1), max(y1 - y0, 1)))
    for (_, _, b, x, y, w, h, u, v, uw, vh), (X, Y, W, H) in zip(s, box):
        if b not in bank: bank[b] = tex.decode(t, b, True)
        c = bank[b].crop((u, v, u + uw, v + vh)).resize((max(W, 1), max(H, 1)), 0)
        if w < 0: c = c.transpose(0)
        if h < 0: c = c.transpose(1)
        im.alpha_composite(c, (X - x0, Y - y0))
    return im, x0, y0

if __name__ == '__main__':
    d, t = (open(p, 'rb').read() for p in sys.argv[1:3]); bank = {}; W = 1400; x = y = rh = 0; todo = []
    for i, s in enumerate(sprites(d, sys.argv[1].endswith('.spr2d'))):
        if not s: continue
        im = render(s, t, bank)[0]; w, h = im.size[0] + 26, max(im.size[1], 10) + 3
        if x + w > W: x, y, rh = 0, y + rh, 0
        todo.append((x, y, i, im)); x += w; rh = max(rh, h)
    o = Image.new('RGB', (W, y + rh), (60, 60, 90)); dr = ImageDraw.Draw(o)
    for x, y, i, im in todo: o.paste(im, (x + 22, y), im); dr.text((x, y), str(i), fill=(255, 255, 0))
    o.save(sys.argv[3])

"""Redraws the lettering inside the game's pictures in Chinese, in the colours and outlines of the Japanese lettering it replaces.
sprites(): menus made of sprites (.spr3d + .tex, or tile sprites .spr2d + .char), from sprites.csv: file, id, parts, zh, size, align
  parts  the parts of the sprite the text replaces, such as "0-2 4" (empty: all)
  zh     "|" = new line, "<3>" = go on in the style of part 3, "<=3>" = part 3 itself (an icon) at this place, "-" = no text
  size   font size in pixels (empty: DEFAULT); up to 12 is the pixel font, above is Noto Sans HK, which comes with Windows
  align  l, c or r inside the old text (empty: c)
rects(): lettering at a fixed place of a picture, from rects.csv: file, sprite, rect, zh, size, align, skew, bank, from, style, back
  align may also be a number: the text begins there
  back = background value, "v" = pull the picture together from above and below the rectangle, "-" = leave what is there
  sprite "0:28-32" = the picture that these parts of a tile sprite make together; rect is then in the sprite's own coordinates
names(): the pictures with the name of one rider, attack or skill, from names.csv
screens(): text screens made of tiles (.scr), from screens.csv: "row:text|row:text", {yellow} and [pink]; new letters replace the kana of the font"""
import sys, os, struct, csv, re, collections, glob
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFont
H = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [H, H + '/../rom-analysis']
import spr3d, build_pc
DEFAULT = 14; WEIGHT = [650]

def font(size, _c={}):
    k = size, WEIGHT[0]
    if k not in _c: _c[k] = ImageFont.truetype('C:/Windows/Fonts/NotoSansHK-VF.ttf', round(size * 4)); _c[k].set_variation_by_axes(WEIGHT)
    return _c[k]

def fine(c, _c={}):
    """a letter of the 12-pixel font drawn at 4 times the size at the same place, half-width ones narrower"""
    if c not in _c:
        half = c < '\x7f'; f = font(10.75 if half else 11.5); l, t, r, b = font(11.5).getbbox('國'); g = Image.new('L', (2048, 64))
        ImageDraw.Draw(g).text(((16 if half else 28) - f.getlength(c) / 2, 28 - (t + b) / 2 + (font(11.5).getmetrics()[0] - f.getmetrics()[0])), c, fill=255, font=f)
        small, big = build_pc.draw(c).getbbox(), g.getbbox()                                                    # punctuation sits elsewhere in the two fonts: move it to where the small one is
        if small and big: d = [0 if small[i] * 4 - 4 <= big[i] and big[i + 2] <= small[i + 2] * 4 + 4 else round((small[i] + small[i + 2]) * 2 - (big[i] + big[i + 2]) / 2) for i in (0, 1)]; g = ImageChops.offset(g, *d)
        _c[c] = g
    return _c[c]

def cover(s, size, skew=0):
    """how much of each pixel the text covers, 0 to 1, cut to the text's own height and width, its top, and the same at 4 times the size with 8 pixels (32 of the small ones) more on every side. skew: pixels to the right per pixel of height"""
    if size == 8:                                                                                                    # capitals 7 pixels high
        im = Image.new('L', (len(s) * 6 + 2, 16)); ImageDraw.Draw(im).text((0, 0), s, fill=255, font=ImageFont.load_default_imagefont()); a = np.array(im) / 255; big = Image.new('L', (len(s) * 24 + 8, 64))
        for k, c in enumerate(s):
            if c == ' ': continue
            g = Image.new('L', (64, 64)); ImageDraw.Draw(g).text((8, 0), c, fill=255, font=font(9.5)); b = g.getbbox(); q = np.nonzero(a[:, k * 6:k * 6 + 6])[1]; big.paste(g.crop(b).resize(((q.max() - q.min() + 1) * 4, 28)), ((k * 6 + q.min()) * 4, np.nonzero(a)[0].min() * 4))
        big = np.array(big)
    elif size <= 12:
        w = [6 if c < '\x7f' else 12 for c in s]; im = Image.new('L', (sum(w) + 2, 16)); x = 0
        big = Image.new('L', (im.width * 4, 64))
        for c, k in zip(s, w): im.paste(255, (x, 0), build_pc.draw(c)); big = ImageChops.lighter(big, ImageChops.offset(fine(c), x * 4, 0).crop((0, 0, *big.size)) if x else fine(c).crop((0, 0, *big.size))); x += k
        a = np.array(im) / 255; big = np.array(big)
    else:
        f = font(size); im = Image.new('L', (int(f.getlength(s)) + size * 4 + 8, size * 6)); ImageDraw.Draw(im).text((4, 0), s, fill=255, font=f)
        if skew: im = im.transform(im.size, Image.AFFINE, (1, skew, -skew * size * 5, 0, 1, 0), Image.BILINEAR)
        big = np.array(im); h, w = big.shape[0] // 4, big.shape[1] // 4; big = big[:h * 4, :w * 4]; a = big.reshape(h, 4, w, 4).mean((1, 3)) / 255
    y, x = np.nonzero(a > .3)
    return a[y.min():y.max() + 1, x.min():x.max() + 1], y.min(), np.pad(big, 32)[y.min() * 4:y.max() * 4 + 68, x.min() * 4:x.max() * 4 + 68] > 127

NONE = 0; HD = {}      # HD: new picture -> (the same without the new letters, the letters: one 4 x 4 block for each pixel)
blocks = lambda O: O.reshape(O.shape[0] // 4, 4, -1, 4).swapaxes(1, 2)
def grow(m, cross=False):
    p = np.pad(m, 1); o = np.zeros_like(m)
    for i in range(3):
        for j in range(3):
            if cross and i != 1 != j: continue
            o |= p[i:i + m.shape[0], j:j + m.shape[1]]
    return o

def style(v, light, own=''):
    """v: pixel values of old lettering, 0 = nothing; light: brightness of each value. Returns the value of the letters, the one halfway to the outline, and the outlines from inside to outside. own: "15 1 2" sets letters and outlines by hand, "15/14/13 1 2" with letters that change from top to bottom"""
    if own: k = own.split(); return [int(x) for x in k[0].split('/')], None, [int(x) for x in k[1:]]
    n = collections.Counter(v[v > 0].tolist()); near = grow(v == 0); top = [k for k, c in n.items() if c >= .08 * sum(n.values())]
    rim = {k: near[v == k].mean() for k in top}; body = max((k for k in top if rim[k] < min(rim.values()) + .05), key=n.get)
    m = np.isin(v, [k for k in n if abs(light[k] - light[body]) < 45]); rings = []
    for _ in range(0 if rim[body] > .3 else 4):                                                                  # letters that touch the background have no outline
        g = grow(m); q = v[g & ~m]; m = g
        if (q > 0).mean() < .3: break
        q = q[q > 0].tolist(); k = collections.Counter(q).most_common(1)[0][0]
        if not rings or abs(light[k] - light[rings[-1]]) > 20: rings.append(k)
    if len(rings) > 1 and n[rings[0]] < n[rings[1]] / 2 and (light[body] < light[rings[0]] < light[rings[1]] or light[body] > light[rings[0]] > light[rings[1]]): del rings[0]   # only smoothing
    a, b = light[body], light[rings[0]] if rings else 0
    mid = [k for k in n if n[k] > .01 * sum(n.values()) and min(a, b) + 40 < light[k] < max(a, b) - 40]
    return [body], max(mid, key=n.get) if mid else None, rings

def paint(s, size, st, skew=0):
    """text as pixel values in a style; also returns how far below the top of the line it starts, and the text at 4 times the size (NONE = nothing there). {text} = in the small font, on the same base line"""
    if '{' in s:
        foot = lambda z: cover('國', z)[1] + cover('國', z)[0].shape[0]; ps = [(paint(w, z, st, skew), z) for i, w in enumerate(re.split('[{}]', s)) if w for z in [12 if i % 2 else size]]
        ys = [top - foot(z) for (_, top, _), z in ps]; y = min(ys); h = max(o.shape[0] + a for ((o, *_), _), a in zip(ps, ys)) - y
        join = lambda n, k, v: np.concatenate([np.pad(o[n], (((a - y) * k, (h - o[0].shape[0] - a + y) * k), (0, 0)), constant_values=v) for (o, _), a in zip(ps, ys)], 1)
        return join(0, 1, 0), y + foot(size), join(2, 4, NONE)
    body, mid, rings = st; c, top, big = cover(s, size, skew); k = len(rings); c = np.pad(c, k); m = c >= (.6 if mid else .5); o = np.zeros(c.shape, int); g = c >= (.3 if mid else .5)
    if mid: o[g] = mid
    o[m] = np.array(body)[np.arange(len(c)) * len(body) // len(c)].repeat(c.shape[1]).reshape(c.shape)[m]
    for r in rings: n = grow(g); o[n & ~g] = r; g = n
    m = 32 - k * 4; assert m >= 0; g = big[m:big.shape[0] - m, m:big.shape[1] - m]; O = np.full(g.shape, NONE); O[g] = np.array(body)[np.arange(len(g)) * len(body) // len(g)].repeat(g.shape[1]).reshape(g.shape)[g]
    for r in rings:
        n = g
        for i in range(4): n = grow(n, i % 2)
        O[n & ~g] = r; g = n
    return o, top - k, O

def numbers(s): return [i for p in s.split() for a, b in [(p + '-' + p).split('-')[:2]] for i in range(int(a), int(b) + 1)]

def pixels(t, bank=0):
    """pixel values of a .tex or .char (0 = nothing), the brightness of each value, and a function that puts changed values back"""
    fmt, w, h, po, nc, nb, px, ps = struct.unpack_from('<3H5I', t, 6); n = {2: 4, 3: 2}.get(fmt, 1); b = np.frombuffer(t, 'u1', ps, px).astype(int); bits = 8 // n
    tiled = w >= 16; w, h = (w, h) if tiled else (8 << w, 8 << h); v = np.stack([b >> bits * i & (1 << bits) - 1 for i in range(n)], 1).ravel(); v = np.pad(v, (0, w * h - len(v)))
    low = {1: 31, 6: 7}.get(fmt); pal = np.frombuffer(t, '<u2', (px - po) // 2, po)[bank * nc // 2:].astype(int)
    if low: v[v <= low] = 0                                                                          # fully clear
    light = [((c & 31) * 3 + (c >> 5 & 31) * 6 + (c >> 10 & 31)) * 255 // 310 for c in (pal[(k & low if low else k) % len(pal)].item() for k in range(256))]
    if low: light = [l * (k // (low + 1)) // (255 // (low + 1)) for k, l in enumerate(light)]
    def back(v):
        if tiled: v = v.reshape(h // 8, 8, w // 8, 8).swapaxes(1, 2)
        return t[:px] + sum(v.reshape(-1, n)[:, i] << bits * i for i in range(n)).astype('u1').tobytes()[:ps] + t[px + ps:]
    return v.reshape(h // 8, w // 8, 8, 8).swapaxes(1, 2).reshape(h, w) if tiled else v.reshape(h, w), light, back

def rects(t, rows, sheet=''):
    """replaces the lettering inside rectangles of a picture: rect = "x y w h" (empty: the whole picture), from = "x y w h" to take the style from"""
    v = pixels(t)[0]; clean, big = HD.get(t) or (v.copy(), np.full((*v.shape, 4, 4), NONE, 'u1'))
    for r in rows:
        v, light, back = pixels(t, int(r['bank'] or 0)); x, y, w, h = map(int, r['rect'].split()) if r['rect'] else (0, 0, *v.shape[::-1])
        v = v.copy(); a = v[y:y + h, x:x + w]; ca, ba = clean[y:y + h, x:x + w], big[y:y + h, x:x + w]; at = None; fx, fy, fw, fh = map(int, r['from'].split()) if r['from'] else (x, y, w, h); q = v[fy:fy + fh, fx:fx + fw]
        if r['sprite']:
            i, k = r['sprite'].split(':'); s = spr3d.sprites(open(sheet, 'rb').read(), True)[int(i)]; at = np.full((h, w), -1); W = v.shape[1]
            for p in (s[k] for k in numbers(k)):
                for j in range(p[10]):
                    for i in range(p[9]):
                        X, Y = p[3] + i - x, p[4] + j - y
                        if 0 <= X < w and 0 <= Y < h: at[Y, X] = (p[8] + j) * W + p[7] + i
            assert (at >= 0).all(), r; a = q = v.ravel()[at]; ca = clean.ravel()[at]; ba = big.reshape(-1, 4, 4)[at]
        bg = -1 if r['back'] in ('v', '-') else int(r['back']) if r['back'] else collections.Counter([*a[0], *a[-1], *a[:, 0], *a[:, -1]]).most_common(1)[0][0]; st = r['zh'] != '-' and style(np.where(q == bg, 0, q), light, r['style'])        # what surrounds the letters
        ink = np.nonzero((a != bg).any(0))[0]; iy = np.nonzero((a != bg).any(1))[0]; left, right, mid = *((int(ink[0]), int(ink[-1]) + 1) if len(ink) else (0, w)), r.get('mid') and r['mid'] - y or (iy[0] + iy[-1] + 1) / 2
        if r['back'] == 'v': a[:h // 2] = v[y - 1, x:x + w]; a[h // 2:] = v[y + h, x:x + w]; ca[:] = a; ba[:] = NONE
        elif bg >= 0: a[:] = ca[:] = bg; ba[:] = NONE
        lines = r['zh'].split('|') if r['zh'] != '-' else []; size = int(r['size'] or DEFAULT); skew = float(r['skew'] or 0)
        while any(p.shape[1] > w or p.shape[0] + (len(lines) - 1) * (size + 2) > h for s in lines for p in [paint(s, size, st, skew)[0]]):                        # smaller, then with less outline, until it fits
            if size > 12: size -= 1
            elif st[2]: st = *st[:2], st[2][:-1]
            else: sys.exit(f"{r['file']}: no room for {r['zh']} in {w} x {h}")
        for k, s in enumerate(lines):
            p, top, P = paint(s, size, st, skew); full = cover('E' if size == 8 else '國', size); c = round(mid + (k - (len(lines) - 1) / 2) * (size + 2) + top - full[1] - full[0].shape[0] / 2)
            X = {'l': left, 'r': right - p.shape[1]}.get(r['align'], int(r['align']) - x if r['align'].isdigit() else (left + right - p.shape[1]) // 2); X = max(0, min(X, w - p.shape[1])); c = max(0, min(c, h - p.shape[0]))
            q = a[c:c + p.shape[0], X:X + p.shape[1]]; q[p > 0] = p[p > 0]; P = blocks(P); np.copyto(ba[c:c + p.shape[0], X:X + p.shape[1]], P, where=P != NONE, casting='unsafe')
        if at is not None: v.ravel()[at] = a; clean.ravel()[at] = ca; big.reshape(-1, 4, 4)[at] = ba
        t = back(v)
    HD[t] = clean, big; return t

def more(d, like):
    """new sprites after the last one, at first each like one that is there"""
    n, o = struct.unpack_from('<I', d, 12)[0], struct.unpack_from('<I', d, 16)[0]; d = bytearray(d); at = struct.unpack_from(f'<{n}I', d, o); new = [len(d) + 8 * i for i in range(len(like))]
    for i in like: d += d[at[i]:at[i] + 8]
    struct.pack_into('<2I', d, 12, n + len(like), len(d)); return bytes(d + struct.pack(f'<{n + len(like) + 1}I', *at, *new, 0xffffffff))

def sprites(d, t, rows, samples=(), spare=(), flat=False):
    """samples: sprites the game never shows, whose pictures may be overwritten; spare: x y w h of old lettering that no sprite uses"""
    sp = spr3d.sprites(d, flat); v, _, pack = pixels(t); keep = np.zeros(v.shape, bool); free = keep.copy(); gone = collections.defaultdict(set)
    box = lambda p: np.s_[p[8]:p[8] + p[10], p[7]:p[7] + p[9]]
    for r in rows: r['p'] = numbers(r['parts']) if r['parts'] else range(len(sp[int(r['id'])])); gone[int(r['id'])] |= set(r['p'])
    for i, s in enumerate(sp):
        for k, p in enumerate(s): (free if k in gone.get(i, ()) else keep)[box(p)] |= i not in samples
    for x, y, w, h in spare: free[y:y + h, x:x + w] = True
    inline = lambda r: {int(x) for x in re.findall('<=(\\d+)>', r['zh'])}
    for r in rows:
        for k in inline(r): keep[box(sp[int(r['id'])][k])] = True
    room = free & ~keep
    if flat: room = room.reshape(32, 8, 32, 8).all((1, 3)).repeat(8, 0).repeat(8, 1)                       # whole tiles only
    old = v.copy(); clean, big = HD.get(t) or (v.copy(), np.full((*v.shape, 4, 4), NONE, 'u1')); v[room] = clean[room] = 0; big[room] = NONE; done = {}; new = {i: [] if flat else [p[1:] for k, p in enumerate(sp[i]) if k not in g] for i, g in gone.items()}
    def store(a, P):
        """puts a text into the freed space, in pieces if there is no place for all of it: [(x, y, width, height, u, v)]"""
        if flat: k = (0, -a.shape[0] % 8), (0, -a.shape[1] % 8); a = np.pad(a, k); P = np.pad(P, (*k, (0, 0), (0, 0)), constant_values=NONE)
        h, w = a.shape; key = a.tobytes(), a.shape
        if key not in done:
            c = np.pad(np.cumsum(np.cumsum(~room, 0), 1), ((1, 0), (1, 0))); ok = np.argwhere(c[h:, w:] - c[:-h, w:] - c[h:, :-w] + c[:-h, :-w] == 0)
            if flat: ok = ok[(ok % 8 == 0).all(1)]
            if len(ok): y, x = ok[0].tolist(); v[y:y + h, x:x + w] = a; big[y:y + h, x:x + w] = P; clean[y:y + h, x:x + w] = 0; room[y:y + h, x:x + w] = False; done[key] = [(0, 0, w, h, x, y)]
            elif w < 16 and h < (16 if flat else 12): sys.exit(f"{rows[0]['file']}: no room for {w} x {h} after {len(done)} texts, {room.sum()} pixels left")
            elif w < 16: k = (h + 8) // 16 * 8 if flat else h // 2; done[key] = store(a[:k], P[:k]) + [(x, y + k, *q) for x, y, *q in store(a[k:], P[k:])]
            else: k = w // 16 * 8 if flat else w // 4 * 2; done[key] = store(a[:, :k], P[:, :k]) + [(x + k, *q) for x, *q in store(a[:, k:], P[:, k:])]
        return done[key]
    for r in sorted(rows, key=lambda r: (-int(r['size'] or DEFAULT), -len(r['zh']))):                                         # large ones first, they are the hardest to place
        if r['zh'] == '-': continue
        s, zh = sp[int(r['id'])], r['zh']; size = int(r['size'] or DEFAULT); bank = {}; src = [s[k] for k in r['p'] if k not in inline(r)] or [s[r['p'][0]]]
        ys = sorted(p[4] + p[6] // 2 for p in src); cut = [k for k, y in enumerate(ys) if not k or y - ys[k - 1] > 5] + [len(ys)]; ys = [ys[(a + b) // 2] for a, b in zip(cut, cut[1:])]   # middle of each old line
        im, x0, y0 = spr3d.render([s[k] for k in r['p']], t, bank); a = np.nonzero(np.array(im)[:, :, 3].any(0))[0]; left, right = x0 + int(a[0]), x0 + int(a[-1]) + 1
        lines = zh.split('|'); mid = sum(ys) / len(ys); gap = size + 2
        if len(lines) != len(ys): ys = [mid + (k - (len(lines) - 1) / 2) * gap for k in range(len(lines))]
        cur = src[0]
        for line, y in zip(lines, ys):
            out = []; x = 0
            for w in re.findall('<=?\\d+>|[^<]+', line):
                if w[0] == '<':
                    p = s[int(w.strip('<=>'))]
                    if w[1] == '=': out.append((p[1:3], x, p[4] + p[6] / 2 - y, *p[5:])); x += p[5]
                    else: cur = p
                    continue
                like = np.concatenate([np.pad(old[box(p)], ((0, 32 - p[10]), (1, 1))) for p in s if p == cur or p[2] == cur[2] and p in src and (old[box(cur)] > 0).sum() < 60 and abs(p[10] - cur[10]) < 5], 1)
                a, top, P = paint(w, size, style(like, pixels(t, cur[2])[1], r['style'])); h, n = a.shape; k = (0, 0), (0, 0 if flat else n % 2); a = np.pad(a, k); P = np.pad(blocks(P), (*k, (0, 0), (0, 0)), constant_values=NONE)
                full = cover('E' if size == 8 else '國', size); c = top + h / 2 - (full[1] + full[0].shape[0] / 2); out += [(cur[1:3], x + dx, c - h / 2 + dy + b / 2, w, b, *uv, w, b) for dx, dy, w, b, *uv in store(a, P)]; x += n
            X = {'l': left, 'r': right - x}.get(r['align'], round((left + right - x) / 2))
            for (f, b), dx, c, w, h, *uv in out: new[int(r['id'])].append((f, b, X + dx, round(y + c - h / 2), w, h, *uv))
    d = bytearray(d)
    for i, ps in new.items():
        if flat:                                                                                          # DS sprites: 8, 16 or 32 pixels wide and high, all others stay as they are
            cut = lambda n: [(sum(L[:k]), x) for L in [[32] * (n // 32) + [x for x in (16, 8) if n & x]] for k, x in enumerate(L)]
            ps = [bytes(d[p[0]:p[0] + 14]) for k, p in enumerate(sp[i]) if k not in gone[i]] + [struct.pack('<4h3H', x + X, y + Y, W, H, (W > H) << 14 | (W < H) << 15, (2 if W + H > 40 else W + H > 24) << 14, (q + Y) // 8 * 32 + (u + X) // 8 | f | b << 12)
                for f, b, x, y, w, h, u, q, *_ in ps for Y, H in cut(h) for X, W in cut(w)]
        else: ps = [struct.pack('<2H4h4H', *p) for p in ps]
        struct.pack_into('<2I', d, struct.unpack_from('<I', d, struct.unpack_from('<I', d, 16)[0] + 4 * i)[0], len(ps), len(d)); d += b''.join(ps)
    t = pack(v); HD[t] = clean, big; return bytes(d), t

TILES = {}               # 8 x 8 letters of the text screens -> (without the letter, 4 x 4 blocks)
ICONS = {'yttl1': {'✚': 0x1060, 'Ⓐ': 0x1062}, 'fk_tuto': {'Ⓐ': 0x296, 'Ⓑ': 0x298, 'Ⓧ': 0x29a, 'Ⓨ': 0x29c}}
def screens(rows):
    out = {}
    for a, font, empty, white, col in ('yttl1', 'story_scr0.char', 0x805f, 0x8000, 2), ('fk_tuto', 'tut_font0.char', 0x3de, 0, 1):
        all_ = sorted(glob.glob(f'{build_pc.PAZ}{a}*/*.scr')); todo = {r['file'].split('/')[1]: r['zh'] for r in rows if r['file'].startswith(a)}; t = bytearray(open(glob.glob(f'{build_pc.PAZ}{a}*/{font}')[0], 'rb').read())
        scr = {os.path.basename(p)[:-4]: [k for k, in struct.iter_unpack('<H', open(p, 'rb').read()[32:])] for p in all_ if os.path.basename(p)[:5] in ('tut_D', 'story')}
        with_font = [os.path.dirname(p) for p in glob.glob(f'{build_pc.PAZ}*/{font}') if open(p, 'rb').read() == t]     # other archives have the same letters and get the new ones too
        keep = {k & 1023 for d in with_font for p in glob.glob(d + '/*.scr') if os.path.basename(p)[:5] in ('tut_D', 'story') and os.path.basename(p)[:-4] not in todo for k, in struct.iter_unpack('<H', open(p, 'rb').read()[32:])} | {empty & 1023} | {(k & 1023) + i for k in ICONS[a].values() for i in (0, 1, 32, 33)}; free = iter([k for k in range(1024) if k not in keep]); cell = {}
        for n, zh in todo.items():
            m = [empty] * len(scr[n]); assert any(k & 1023 not in keep for k in scr[n])
            for line in zh.split('|'):
                row, line = line.split(':'); x = col; pal = white
                for c in line:
                    if c in '{[': pal = 0x1000 * ('{['.index(c) + 1); continue
                    if c in '}]': pal = white; continue
                    if c in ICONS[a]: k = ICONS[a][c]; q = [k, k + 1, k + 32, k + 33]
                    else:
                        if c not in cell:
                            cell[c] = [next(free) for _ in range(4)]; g = np.frombuffer(build_pc.glyph(c), 'u1').reshape(16, 8)
                            P = blocks(build_pc.levels(c))
                            for i, k in enumerate(cell[c]):
                                y, x_ = i // 2 * 8, i % 2; o = len(t) - 32768 + k * 32; t[o:o + 32] = g[y:y + 8, x_ * 4:x_ * 4 + 4].tobytes(); TILES[bytes(t[o:o + 32])] = np.zeros((8, 8), 'u1'), P[y:y + 8, x_ * 8:x_ * 8 + 8]
                        q = [k | pal for k in cell[c]]
                    if x > 30: sys.exit(f'{n}: line too long: {line}')
                    for i, k in enumerate(q): m[(int(row) + i // 2) * 32 + x + i % 2] = k
                    x += 2
            out[n + '.scr'] = open(glob.glob(f'{build_pc.PAZ}{a}*/{n}.scr')[0], 'rb').read()[:32] + struct.pack(f'<{len(m)}H', *m)
        out[font] = bytes(t); print(a, len(cell), 'letters,', len(list(free)), 'tiles left')
    return out

SAMPLES = {'story_map0': [*range(6), 113, *range(120, 124)], 'select2D': [11], 'mmenu_under0': range(13), 'menu_card': range(2), 'menu_card2': range(2), 'button3D': range(3), 'select3D': range(2), 'CF_scanUP01': [*range(34), *range(64, 70)], 'photoview': range(1), 'new_ver': range(2)}
MORE = {'menu_card': [8, 9, 10, 11, 95, 96, 97, 98]}      # the arcade version's own page of the card book, see book() in pc-port/src/arcade.c
SPARE = {'story_map0': [(16, 92, 224, 84), (0, 192, 224, 24)], 'menu_card2': [(192, 208, 32, 16)], 'menu_card': [(0, 48, 68, 16), (0, 128, 144, 16), (96, 144, 48, 16), (224, 112, 32, 16)]}

def page_ja():
    """the same rows for the game in Japanese, in all the places of the picture that nothing uses"""
    n = 'menu_card'; d, t = (open(build_pc.PAZ + 'ycard/' + n + e, 'rb').read() for e in ('.spr3d', '.tex')); free = np.ones((256, 256), bool); WEIGHT[0] = 900
    for i, s in enumerate(spr3d.sprites(d)):
        for p in s if i not in SAMPLES[n] else (): free[p[8]:p[8] + p[10], p[7]:p[7] + p[9]] = False
    rows = [dict(file='ycard/' + n, id=124 + i, parts='', zh='スキル<0>（' + s + '）', size='', align='l', style='') for i, s in enumerate(['ゼンエイ', 'コウエイ', 'りょうほう', 'とくしゅ'] * 2)]
    e, g = sprites(more(d, MORE[n]), t, rows, SAMPLES[n], [(x, y, 1, 1) for y, x in np.argwhere(free).tolist()]); WEIGHT[0] = 650; return {n + '.spr3d': e, n + '.tex': g}

def names(only=''):
    """the pictures that hold one name, from names.csv: id, ja, zh, sub (rider form or skill effect). Files with the same picture all get the new one"""
    old = {os.path.basename(p): open(p, 'rb').read() for k in ('*_HCN', '*_NL', '*_bst', '*_FAR*', 'RSK_*', 'SKL_*', 'SP?_*_SUB', 'sp_*') for p in glob.glob(f'{build_pc.PAZ}*/{k}.tex') if only in p}
    same = collections.defaultdict(list); out = {}
    for n, b in old.items(): same[b].append(n)
    for r in load('names'):
        i, zh, sub = r['id'], r['zh'], r['sub']
        far = [('', zh if re.match('S\\d{4}', i) else zh + '!', 24, 'c', 36, 'wkkr')]                                 # rect, text, size, align, middle, colours
        todo = {i + '_HCN': [('0 0 256 16', zh + (sub and '{ ' + sub + '}'), 15, 'l', 8, 'wk')], i + '_NL': [('0 0 164 43', zh, 22, 'l', 22, 'wkkr')] + [('0 43 164 21', sub, 13, 'r', 53, 'wkr')] * bool(sub),
                i + '_bst': [('0 0 128 18' if sub else '', zh, 15, 'l', 9 if sub else 11, 'wp')] + [('0 18 128 14', sub, 12, 'r', 24, 'w')] * bool(sub), 'CAD_' + i.replace('_FAR_', '_FAR'): [('0 0 132 32', zh, 15, 'c', 14, 'wk')],
                i: [('', zh, 14, 'l', 17, 'wk')] if 'SUB' in i else far, 'RSK_' + i: [('', zh, 15, 'l', 14, 'wk')], 'SKL_' + i: [('0 0 172 28', zh, 17, 'l', 16, 'wkm'), ('0 28 172 36', sub, 13, 'r', 38, 'wkm')]}
        if i[:3] == 'sp_':                                                                               # special card: name|form|skill, and the effect line by line
            zh, form, skill = zh.split('|'); q = [('0 149 128 107', '-', 0, 'c', 0, 'w'), ('0 150 128 32', zh, 15, 'c', 159 if form else 167, 'wk'), ('0 168 128 14', form, 12, 'c', 175, 'wk'), ('0 180 128 18', skill, 14, 'r', 189, 'wk')]
            top = 198 if sub.count('|') < 4 else 194
            for k, l in enumerate(sub.split('|')): red, _, l = l.rpartition('特殊技能 '); q += [(f'0 {top + k * 12} 128 14', l, 12, 'r', top + 7 + k * 12, 'wk')] + [(f'0 {top + k * 12} 60 14', '特殊技能', 12, 'l', top + 7 + k * 12, 'rk')] * bool(_)
            todo = {i: [x for x in q if x[1]], f'SP{i[5] if i[3] == "N" else i[3]}_{i[7:]}_SUB': [('', skill, 14, 'l', 17, 'wk')]}      # the picture, and the skill on the page of the card
        for f, q in todo.items():
            b = old.get(f + '.tex')
            if not b or f + '.tex' in out: continue
            po, nc = struct.unpack_from('<2I', b, 12); pal = [[c >> k & 31 for k in (0, 5, 10)] for c, in struct.iter_unpack('<H', b[po + 2:po + min(nc, {3: 16}.get(b[6], 256)) * 2])]
            near = lambda c: str(1 + min(range(len(pal)), key=lambda k: sum((x - y) ** 2 for x, y in zip(pal[k], dict(w=(31, 31, 31), k=(1, 1, 1), r=(31, 0, 0), p=(24, 0, 10), m=(20, 0, 20))[c]))))
            out.update(dict.fromkeys(same[b], rects(b, [dict(file=f, sprite='', rect=x, zh=z, size=n, align=a, skew='' if f[-3:] in ('bst', 'SUB') or f[:2] in ('SP', 'sp') else .2, bank='', back='-' if f[:3] == 'sp_' and z != '-' else '0', mid=y, style=' '.join(map(near, c)), **{'from': ''}) for x, z, n, a, y, c in q])))
    if set(old) - set(out): print('names not translated:', *sorted(set(old) - set(out)))
    return out

def load(name): return list(csv.DictReader(open(f'{H}/{name}.csv', encoding='utf-8')))

def menus(only=''):
    """all pictures of rects.csv and sprites.csv: {file name: new bytes}. only: the files with this in their name"""
    g = collections.defaultdict(list); q = collections.defaultdict(list); out = {}
    for r in load('rects'): only in r['file'] and q[r['file']].append(r)
    for r in load('sprites'): only in r['file'] and g[r['file']].append(r)
    for f, rows in q.items(): out[f.split('/')[1]] = rects(open(build_pc.PAZ + f, 'rb').read(), rows, build_pc.PAZ + f.replace('.char', '.spr2d'))
    for f, rows in g.items():
        n = f.split('/')[1]; flat = os.path.exists(build_pc.PAZ + f + '.spr2d'); e, g = ('.spr2d', '.char') if flat else ('.spr3d', '.tex'); d = open(build_pc.PAZ + f + e, 'rb').read(); d = more(d, MORE[n]) if n in MORE else d; t = out.get(n + g) or open(build_pc.PAZ + f + g, 'rb').read()
        out[n + e], out[n + g] = sprites(d, t, rows, SAMPLES.get(n, ()), SPARE.get(n, ()), flat)
    return out if only else out | names() | screens(load('screens'))

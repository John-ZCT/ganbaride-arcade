"""Builds pc-port/cards-hd.dat: the card pictures at 4 times the size for the PC version.
Real-ESRGAN (pc-port/tools/realesrgan) enlarges the picture. It turns letters of 4 pixels into nonsense, so the print is taken off first and set again
afterwards in Chinese, with the names of names.csv and the numbers of the game's own card table (ycard/CardParameter.bin).
usage: python -X utf8 cards_hd.py [work folder] [only these cards, for a test: N01_029 sp_N01_037 ...]     a test writes pictures only"""
import sys, os, glob, struct, subprocess, multiprocessing, tempfile, re
H = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [H, H + '/../rom-analysis']
import numpy as np
from PIL import Image, ImageDraw, ImageFont
import build_pc, pictures
PAZ = build_pc.PAZ; APP = H + '/../pc-port/tools/realesrgan/app/realesrgan-ncnn-vulkan.exe'
W, HH = 98, 128                                    # the card fills this part of its 128 x 128 picture
TACTIC = ['加強防守', '支援交給我', '全力進攻', '擊飛對手', '觀察對手']                      # by byte 40 of the card table, not in the order of the sprites in menu_card2 (the game turns one into the other with the table at 0x207f05c)
DOWN = {**{f'N03_{i:03}': 2 for i in range(25, 34)}, 'T00_013': 1, 'N03_049': 2, 'N03_050': 2, 'N03_051': 2, 'N05_063': 2, **{f'D00_{i:03}': -8 for i in range(5, 11)}}        # cards that sit lower in their picture
SAME = {'N04_065': 'T00_030', 'N04_067': 'T00_031', 'N04_069': 'T00_032'}      # no large picture of their own; the first sentence of these is the same
PLAIN = {'T00_053', 'T00_054', 'N09_054'}         # cards without the usual print

def font(size, weight, _c={}):
    if (size, weight) not in _c: _c[size, weight] = ImageFont.truetype('C:/Windows/Fonts/NotoSansHK-VF.ttf', size); _c[size, weight].set_variation_by_axes([weight])
    return _c[size, weight]
def lum(a): return a @ np.array([.3, .59, .11])

def rgb(t, v=None):
    """picture of a .tex with 256 colours; v: other pixel values"""
    fmt, w, h, po, nc, nb, px, ps = struct.unpack_from('<3H5I', t, 6); assert fmt == 4; pal = np.frombuffer(t, '<u2', 256, po).astype(int)
    c = pal[np.frombuffer(t, 'u1', ps, px).reshape(8 << h, 8 << w) if v is None else v]; return np.stack([(c >> k & 31) * 255 / 31 for k in (0, 5, 10)], 2)

def heal(a, box, mask):
    """fills the marked pixels of a box (x0, y0, x1, y1) smoothly from the others in it"""
    x0, y0, x1, y1 = box; z = a[y0:y1, x0:x1]
    if mask.all(): z[:] = z[lum(z) <= np.percentile(lum(z), 10)].mean(0); return
    z[mask] = z[~mask].mean(0)
    for _ in range(150): p = np.pad(z, ((1, 1), (1, 1), (0, 0)), 'edge'); z[mask] = ((p[:-2, 1:-1] + p[2:, 1:-1] + p[1:-1, :-2] + p[1:-1, 2:]) / 4)[mask]
def text(a, box):
    """marks bright letters on a dark ground"""
    x0, y0, x1, y1 = box; l = lum(a[y0:y1, x0:x1]); p = np.pad(l, 3, 'edge'); low = np.min([p[i:i + l.shape[0], j:j + l.shape[1]] for i in range(7) for j in range(7)], 0); return pictures.grow(l - low > 26)
def wipe(a, x0, y0, x1, y1):
    """takes everything in a box away; its surroundings, one pixel wide, fill it"""
    m = np.zeros((y1 - y0 + 2, min(x1 + 1, W) - x0 + 1), bool); m[1:-1, 1:x1 - x0 + 1] = True; heal(a, (x0 - 1, y0 - 1, min(x1 + 1, W), y1 + 1), m)
def ink(a, box):
    """colour of the letters: the brightest pixels"""
    x0, y0, x1, y1 = box; z = a[y0:y1, x0:x1].reshape(-1, 3); c = z[np.argsort(lum(z))[-max(6, len(z) // 25):]].mean(0); return c * min(2, 245 / c.max())

HERO = dict(name=(36, 91, 90, 98), pre=(20, 94, 44, 98), move=(15, 102, 59, 108), power=(60, 101, 73, 106), label=(18, 120, 32, 123), tactic=(35, 120, 65, 123), tag=(3, 2, 21, 7))
SPEC = dict(name=(17, 98, 90, 105), skill=(17, 107, 88, 111), text=(16, 114, 82, 122), tag=(3, 4, 21, 9))

LICENCE = dict(name=(18, 95, 84, 105), skill=(18, 106, 84, 112))          # the licence cards have neither number nor text

def clean(a, hero, i):
    """takes the print off; returns the colours it had"""
    col = {}; Z = dict(HERO if hero else SPEC)
    if DOWN.get(i) == -8: return {k: (ink(a, b), heal(a, b, text(a, b)))[0] for k, b in LICENCE.items()}
    if i == 'D00_003': Z['name'] = (17, 98, 93, 105)                                          # its name is the longest
    if not hero and (a[114:118, 84:87] @ np.array([.5, .5, -1])).max(1).mean() < 50: Z['text'] = (16, Z['text'][1], 90, Z['text'][3])      # no sign in the corner: the text is wider
    for k in ('name', 'pre', 'label') if hero else ('name', 'skill', 'text'): b = Z[k]; col[k] = ink(a, b); wipe(a, *b) if k in ('pre', 'label') else heal(a, b, text(a, b))
    for q in a[1:4] if hero else a[2:5]: q[75:94] = np.linspace(q[73:75].mean(0), q[94:97].mean(0), 19)              # tiny line at the top right, not readable
    if i == 'N05_063': a[111:113, 17:84] = np.median(a[111:113, 17:84], 1, keepdims=True)      # its letters touch the line below
    for r in a[124:128, 15:75] if np.abs(np.diff(lum(a[124:127, 16:74]), axis=1)).mean() > 20 else (): k = lum(r); r[:] = r[k >= np.percentile(k, 70)].mean(0)     # notice at the bottom edge, not readable
    x0, y0, x1, y1 = Z['tag']; z = a[y0:y1, x0:x1]; l = lum(z); col['tag'] = np.zeros(3) if l.min() < 40 else z[l <= np.percentile(l, 25)].mean(0); z[:] = np.array([r[np.argsort(lum(r))[-5:]].mean(0) for r in a[y0:y1, 0:x1]])[:, None]
    if hero:
        x0, y0, x1, y1 = Z['move']; col['move'] = ink(a, Z['move']); m = np.ones((y1 - y0, x1 - x0), bool); m[0] = m[-1] = False; heal(a, Z['move'], m)
        x0, y0, x1, y1 = Z['power']; z = a[y0:y1, x0:x1]; l = lum(z); col['power'] = ink(a, Z['power']); z[:] = z[l <= np.percentile(l, 35)].mean(0)
        x0, y0, x1, y1 = Z['tactic']; z = a[y0:y1, x0:x1]; l = lum(z); col['tactic'] = z[l <= np.percentile(l, 20)].mean(0) * .45
        for r in z: k = lum(r); r[:] = r[k >= np.percentile(k, 80)].mean(0)
        a[y1, x0:x1 - 3] = a[y1, x1 - 4:x1 - 1].mean(0) if lum(a[y1, x1 - 4:x1 - 1]).mean() > 120 else a[y1, x0:x1 - 3]
        side = a[109:118, 31:34].mean(1, keepdims=True); col['hit'] = []
        for x in (21, 39, 57):
            box = a[113:117, x + 1:x + 9]; hit = np.abs(a[117, x + 1:x + 9] - side[8]).mean() > 18; col['hit'].append(hit); a[110:113 - hit, x:x + 10] = side[1:4 - hit]
            if hit: l = lum(box); box[:] = box[l <= np.percentile(l, 40)].mean(0)
            else: a[113:117, x:x + 10] = side[4:8]
        col['wheel'] = []
        for y in (12, 21, 29, 38, 47, 55): b = (12, y - 1, 18, y + 6); col['wheel'].append(ink(a, (13, y, 17, y + 4))); m = np.ones((7, 6), bool); m[0] = m[-1] = False; heal(a, b, m)
    return col

def put(im, s, x, y, w, size, colour, weight=700, align='l', skew=0, edge=None, sizes=None):
    """a line of text; x, y (middle of the letters) and w in pixels of the DS picture. {text} is small. Pressed together if it is too wide"""
    parts = [(t, size if not i % 2 else (sizes or size * 2 // 3)) for i, t in enumerate(re.split('[{}]', s)) if t.strip()]; k = 4; n = sum(font(z * k, weight).getlength(t) + z * k // 4 for t, z in parts) - parts[-1][1] * k // 4
    m = Image.new('L', (int(n) + 80 * k // 4, size * k * 2)); d = ImageDraw.Draw(m); p = 40; base = size * k * 3 // 2
    for t, z in parts: d.text((p, base), t, fill=255, font=font(z * k, weight), anchor='ls'); p += font(z * k, weight).getlength(t) + z * k // 4
    if skew: m = m.transform(m.size, Image.AFFINE, (1, skew, -skew * base, 0, 1, 0), Image.BICUBIC)
    f = min(1, w * 4 * k / n); e = np.array(m.resize((max(1, round(m.width * f / k)), m.height // k), Image.LANCZOS)) / 255; left = 40 * f / k; wide = n * f / k
    X = round(x * 4 - left + (0 if align == 'l' else (w * 4 - wide) / (2 if align == 'c' else 1))); Y = round(y * 4 - (base / k - size * .37))
    q = np.zeros(im.shape[:2]); y0, x0 = max(0, Y), max(0, X); g = e[y0 - Y:im.shape[0] - Y, x0 - X:im.shape[1] - X]; q[y0:y0 + g.shape[0], x0:x0 + g.shape[1]] = g
    if edge is not None: o = np.max([np.roll(q, (i, j), (0, 1)) for i in (-1, 0, 1) for j in (-1, 0, 1)], 0)[..., None]; im[:] = im * (1 - o) + np.array(edge) * o
    im[:] = im * (1 - q[..., None]) + np.array(colour) * q[..., None]

def wrap(t, w):
    """lines of at most w pixels of the DS picture; numbers and words stay whole, and no line starts with a full stop"""
    out = ['']; f = font(14 * 4, 500)
    for z in re.findall('[「（(]*(?:[!-~]+|.)[，。）」、！!)]*', t): out[-1:] = [out[-1] + z] if f.getlength(out[-1] + z) <= w * 16 else [out[-1], z]
    return [x.strip() for x in out if x.strip()]

def set_print(im, i, hero, dc, col, rec):
    if DOWN.get(i) == -8:
        put(im, dc[0].split('|')[0], 18, 99.8, 66, 27, col['name'], 800, 'c', edge=(60, 40, 0)); put(im, dc[0].split('|')[2], 18, 108, 66, 17, col['skill'], 700, 'c', edge=(60, 40, 0)); return
    tag = f'{i[1:3].lstrip("0") if i[0] == "N" else i[0]}-{i[4:]}'; gold = lum(col['tag']) > 60
    put(im, 'No.' + tag, 1.5, 4.2 if hero else 6.2, 19, 17, (255, 215, 90) if gold else col['tag'], 900, skew=.2, edge=(90, 20, 0) if gold else None)
    if not hero:
        name, form, skill = dc[0].split('|'); red = col['name'][0] - col['name'][1] > 40; e = (120, 0, 10) if red else (0, 0, 0)
        put(im, name + (form and '{' + form + '}'), 18, 101.3, 72, 25, col['name'], 800, 'c', edge=e, sizes=15); put(im, skill, 18, 108.8, 68, 17, col['skill'], 700, 'c', edge=e)
        r = [l for q in re.split('(?=特殊技能)', ''.join(dc[1].split('|'))) for l in wrap(q, 72)]; k = min(4, 9 / len(r))
        for j, l in enumerate(r): put(im, l, 17, 118 + (j - (len(r) - 1) / 2) * k, 65, 14 if len(r) < 3 else 11, col['text'], 500)
        return
    name, form, move, tactic = dc; power, *val = struct.unpack_from('<4H', rec, 16); wheel = rec[25:36:2]
    m = re.match('{(.*?)}(.*)', name); pre, main = m.groups() if m else ('', name)
    if pre: put(im, pre, 20, 96, 21, 17, col['pre'], 700)
    put(im, main + (form and '{' + form + '}'), 44 if pre else 22, 94.6, 46 if pre else 66, 27, col['name'], 900, sizes=16)
    put(im, move, 16, 104.6, 41, 21, col['move'], 800, skew=.12, edge=(60, 0, 25)); put(im, str(power), 60.5, 103.6, 12, 23, col['power'], 900, 'c', .2, (110, 0, 50))
    for x, v, n, hit in zip((21.3, 39.3, 57), val, ('攻擊', '防禦', '體力'), col['hit']): put(im, n, x, 111.3, 9, 11, (215, 215, 215), 600, 'c'); put(im, str(v), x, 115, 9 + hit, 20, (255, 255, 255), 900, 'c', edge=(0, 60, 75) if hit else (0, 0, 0))
    put(im, '後衛', 19.5, 121.4, 11, 13, (225, 225, 225), 700, 'c'); put(im, TACTIC[rec[40]], 35, 121.5, 28, 15, col['tactic'], 800, 'c')
    for y, v, c in zip((12, 21, 29, 38, 47, 55), wheel, col['wheel']): put(im, str(v), 11.6, y + 2, 6.6, 18, c, 900, 'c', edge=(60, 60, 60))

def bc1(im):
    """4 x 4 pixels in 8 bytes: two colours, 16 choices between them"""
    h, w, _ = im.shape; z = im.astype('f4').reshape(h // 4, 4, w // 4, 4, 3).swapaxes(1, 2).reshape(-1, 16, 3); m = z.mean(1, keepdims=True); d = z - m; c = np.einsum('nij,nik->njk', d, d); v = np.ones((len(z), 3), 'f4')
    for _ in range(6): v = np.einsum('njk,nk->nj', c, v); v /= np.abs(v).max(1, keepdims=True) + 1e-6
    v /= np.linalg.norm(v, axis=1, keepdims=True) + 1e-6; t = np.einsum('nij,nj->ni', d, v); q = lambda t: np.clip(m[:, 0] + v * t[:, None], 0, 255)
    pack = lambda e: ((e[:, 0] * 31 / 255 + .5).astype('u4') << 11 | (e[:, 1] * 63 / 255 + .5).astype('u4') << 5 | (e[:, 2] * 31 / 255 + .5).astype('u4')).astype('<u2'); a, b = pack(q(t.max(1))), pack(q(t.min(1))); a, b = np.maximum(a, b), np.minimum(a, b)
    un = lambda x: np.stack([(x >> 11) * 255 / 31, (x >> 5 & 63) * 255 / 63, (x & 31) * 255 / 31], 1); A, B = un(a.astype(int)), un(b.astype(int)); pal = np.stack([A, B, (2 * A + B) / 3, (A + 2 * B) / 3], 1); i = ((z[:, :, None] - pal[:, None]) ** 2).sum(3).argmin(2); i[a == b] = 0
    o = np.zeros(len(z), [('a', '<u2'), ('b', '<u2'), ('i', '<u4')]); o['a'], o['b'], o['i'] = a, b, (i << np.arange(16) * 2).sum(1); return o.tobytes()

def key(t):
    """what src/gpu3d.c knows a card by: its pixels and its colours"""
    k = build_pc.key(t)
    for v, in struct.iter_unpack('<Q', t[struct.unpack_from('<I', t, 12)[0]:][:512]): k = (k ^ v) * 0x9e3779b97f4a7c15 & 0xffffffffffffffff; k ^= k >> 29
    return k

def strip(job): a, hero, dy, i = job; a = np.roll(a, -dy, 0); col = clean(a, hero, i); return np.roll(a, dy, 0), col

def finish(job):
    path, args = job; im = np.array(Image.open(path).convert('RGB')).astype(float)
    if 'N09_054' in path: im[348:] = np.array(Image.fromarray(np.load(path[:-4] + '.npy')).resize((W * 4, HH * 4), Image.LANCZOS))[348:]      # the only card with two riders and a print of its own: Japanese, only smooth
    if args: im = np.roll(im, -4 * args[0], 0); set_print(im, *args[1:]); im = np.roll(im, 4 * args[0], 0)
    im = im.clip(0, 255).round().astype('u1'); Image.fromarray(im).save(path[:-4] + '.done.png', compress_level=1); return im.shape, bc1(im)

def main(work, only):
    files = {n: f'{PAZ}{n}/{n}.tex' for n in sorted(map(os.path.basename, glob.glob(PAZ + 'CAD_*_*')))}; b = open(PAZ + 'ycard/CardParameter.bin', 'rb').read(); rec = {b[i + 2:i + 9].decode('latin1'): b[i:i + 48] for i in range(0, len(b), 48)}
    zh = {r['id']: (r['zh'], r['sub']) for r in pictures.load('names')}; jobs = {}; todo = []; os.makedirs(work + '/in', exist_ok=True); os.makedirs(work + '/out', exist_ok=True)
    for p in glob.glob(work + '/in/*.png'): os.remove(p)
    def give(n, a):                                                                             # a picture that was enlarged before, with the same pixels, is not enlarged again
        a = a.clip(0, 255).round().astype('u1'); old = f'{work}/out/{n}.npy'
        if not (os.path.exists(old) and os.path.exists(f'{work}/out/{n}.png') and np.array_equal(np.load(old), a)): Image.fromarray(a).save(f'{work}/in/{n}.png'); np.save(old, a); os.path.exists(old[:-4] + '.png') and os.remove(old[:-4] + '.png')
    for n, p in files.items():
        i = n[4:]; r = rec[i]
        if only and i not in only: continue
        t = open(p, 'rb').read(); a = rgb(t)[:HH, :W].copy(); hero = struct.unpack_from('<H', r, 16)[0] > 0; dy = DOWN.get(i, 0); dc = None; jobs[n] = (key(t), None)
        if i not in PLAIN:
            if hero: c = r[10:16].split(b'\0')[0].decode(); f = [os.path.basename(x)[4:-4] for x in glob.glob(os.path.dirname(p) + '/CAD_*_FAR*.tex')]; assert len(f) == 1, (i, f); dc = (*zh[c], zh[f[0].replace('_FAR', '_FAR_')][0], '')
            elif i in SAME: dc = zh['sp_' + SAME[i]]; dc = dc[0], dc[1].split('。')[0] + '。'
            else: dc = zh['sp_' + i]
        todo.append((n, a, hero, dy, dc, r))
    with multiprocessing.Pool(8) as p: clear = p.map(strip, [(a, hero, dy, n[4:]) for n, a, hero, dy, dc, r in todo if dc], 4)
    clear = iter(clear)
    for n, a, hero, dy, dc, r in todo:
        if dc: a, col = next(clear); jobs[n] = (jobs[n][0], (dy, n[4:], hero, dc, col, r))
        give(n, a)
    for n, t in pictures.names('sp_').items():                                                 # large pictures of the special cards, already in Chinese; letters come from zh-hant.dat
        n = n[:-4]
        if only and n not in only: continue
        jobs[n] = (key(t), None); v = pictures.HD[t][0]; a = rgb(t, v)[:148]; clear = np.asarray(v)[:148] == 0
        for _ in range(8):                                                                      # clear pixels take the colour next to them, so that the edges stay clean
            for ax, d in ((0, 1), (0, -1), (1, 1), (1, -1)): m = clear & ~np.roll(clear, d, ax); a[m] = np.roll(a, d, ax)[m]; clear = clear & ~m
        give(n, a)
    if os.listdir(work + '/in'): subprocess.run([APP, '-i', work + '/in', '-o', work + '/out', '-n', 'realesrgan-x4plus', '-s', '4', '-f', 'png', '-g', '0'], check=True, stderr=subprocess.DEVNULL); assert all(os.path.getmtime(f'{work}/out/{p}') >= os.path.getmtime(f'{work}/in/{p}') for p in os.listdir(work + '/in'))
    with multiprocessing.Pool(8) as p: out = p.map(finish, [(f'{work}/out/{n}.png', a) for n, (k, a) in jobs.items()], 4)
    if only: return
    o = b'HDCD' + struct.pack('<I', len(jobs)); at = len(o) + 16 * len(jobs)
    for (k, _), ((h, w, _), d) in zip(jobs.values(), out): o += struct.pack('<QI2H', k, at, w // 4, h // 4); at += len(d)
    open(H + '/../pc-port/cards-hd.dat', 'wb').write(o + b''.join(d for _, d in out)); print(len(jobs), 'cards,', at >> 20, 'MB')

if __name__ == '__main__': main(sys.argv[1] if len(sys.argv) > 1 else tempfile.mkdtemp(), sys.argv[2:])

"""Build pc-port/zh-hant.dat from the CSVs: what changes in the game's archives, plus the Chinese glyph sheet. ganbaride.exe loads it if present.
And pc-port/ja.dat: the same for the game in Japanese, only the names of the rows that the arcade version adds to the card book.
Both hold only what is different from the game file, never the game's own data; src/zh.c puts the two together while the game runs.
usage: python -X utf8 build_pc.py <rom> [menus]     menus = without the texts of the story and the cards, as zh-hant-menus.dat
Every Chinese character gets a 2-byte code no Japanese text or font uses; src/zh.c draws those codes from the sheet."""
import struct, sys, os, glob, csv, hashlib, re, itertools, multiprocessing
H = os.path.dirname(os.path.abspath(__file__)); sys.path[:0] = [H, H + '/../rom-analysis']
import ndsfs, gametext, build_rom, spr3d, paz
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFont
PAZ = H + '/../rom-analysis/extracted/paz/'
FONT = ImageFont.truetype(H + '/font/Cubic_11.ttf', 12)

def bitmap(ch):
    im = Image.new('L', (16, 16)); ImageDraw.Draw(im).text((1, 1), ch, fill=255, font=FONT); return im.point(lambda v: 255 * (v > 127))
def draw(ch):
    if ch != '幪': return bitmap(ch)
    im = bitmap('濛'); im.paste(bitmap('帽').crop((0, 0, 6, 16)), (0, 0)); return im           # Cubic 11 has no 幪
FILLER = b'\x98\x9e'          # unused code: src/zh.c shows nothing for it, where a space would leave a gap in the line
MISSING = bitmap('\U0010fffd').tobytes()

def glyph(ch):
    """128 bytes, 4 bits a pixel, in the story font's own palette: 15 = white body, 1 = dark outline"""
    p = draw(ch).load(); on = lambda x, y: 0 <= x < 16 and 0 <= y < 16 and p[x, y]
    v = [15 if on(x, y) else 1 if any(on(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1)) else 0 for y in range(16) for x in range(16)]
    return bytes(v[i] | v[i + 1] << 4 for i in range(0, 256, 2))

def smooth(ch, _f=[]):
    """the same letter for the sharp picture, 64 x 64: 0 = clear, up to 7 = outline, up to 15 = body, with soft edges. Noto Sans HK comes with Windows"""
    if not _f:
        f = ImageFont.truetype('C:/Windows/Fonts/NotoSansHK-VF.ttf', 48); f.set_variation_by_axes([600]); a, b, c, d = f.getbbox('國'); _f += [f, 28 - (b + d) / 2]
    f, y = _f; x = (16 if ch < '\x7f' else 28) - (f.getlength(ch) if ch < '\x7f' else 48) / 2; im = [Image.new('L', (64, 64)) for _ in range(2)]
    for i, k in zip(im, (4, 0)): ImageDraw.Draw(i).text((x, y), ch, fill=255, font=f, stroke_width=k)
    return Image.fromarray((np.array(im[0]) * (7 / 255) + np.array(im[1]) * (8 / 255) + .5).astype('u1'))
def levels(ch): v = np.array(smooth(ch)); return np.where(v > 10, 15, np.where(v > 3, 1, 0)).astype('u1')      # as values of the story font: body, outline, nothing
def nibbles(im): v = np.array(im); return (v[:, ::2] | v[:, 1::2] << 4).tobytes()

def font_table(p):
    """the characters of a font picture, 32 in a row"""
    b = open(p, 'rb').read(); out = []
    for r in range(struct.unpack_from('<I', b, 12)[0]):
        o = struct.unpack_from('<h', b, 0x20 + 2 * r)[0]; row = b''
        while b[o:o+2] != b'\0\0': row += b[o:o+2]; o += 2
        out += row.decode('cp932').ljust(32, '\u3000')
    return out

def font_codes(p):
    b = open(p, 'rb').read(); rows = struct.unpack_from('<I', b, 12)[0]; out = set()
    for r in range(rows):
        o = struct.unpack_from('<h', b, 0x20 + 2 * r)[0]
        while b[o:o+2] != b'\0\0': out.add(b[o:o+2]); o += 2
    return out

def labels():
    """spotname01: speaker names, place labels and the four card values are sprites cut from one 256 x 256 picture. The card values are redrawn in it.
    The others move to a second picture that src/zh.c shows below the first (rows 256 to 511). Returns the changed files, that picture and the same at 4 times the size"""
    P = PAZ + 'adv_cmn0/spotname01'; t, d = bytearray(open(P + '.tex', 'rb').read()), bytearray(open(P + '.spr3d', 'rb').read())
    px = [v for b in t[0x228:0x8228] for v in (b & 15, b >> 4)]; low = [0] * 65536; fine = Image.new('L', (1024, 1024)); sp = spr3d.sprites(d); u = v = 0
    step = lambda s: sum(8 if c < '\x7f' else 12 for c in s); pack = lambda px: bytes(px[i] | px[i + 1] << 4 for i in range(0, 65536, 2))
    def put(to, s, u, v, w, h, body, x0, y0, shadow):
        im = Image.new('L', (w, h)); q = im.load(); on = lambda x, y: 0 <= x < w and 0 <= y < h and q[x, y] > 127; edge = lambda x, y: any(on(x + i, y + j) for i in (-1, 0, 1) for j in (-1, 0, 1))
        for k, c in enumerate(s): im.paste(255, (x0 + step(s[:k]), y0), draw(c))
        for y in range(h):
            for x in range(w): to[(v + y) * 256 + u + x] = body[y] if on(x, y) else 1 if edge(x, y) else shadow if edge(x - 1, y - 1) else 0
    for r in csv.DictReader(open(H + '/spotname.csv', encoding='utf-8')):
        i, s = int(r['id']), r['zh']; old = sp[i]
        if 118 <= i <= 121: w, h = old[0][5:7]; put(px, s, *old[0][7:9], w, h, (11, 11, 11, 11, 12, 10, 10, 9, 9, 8, 8, 8), (w - step(s)) // 2 - 1, -1, 2); continue
        x, y = min(p[3] for p in old), old[0][4] - 1; parts = [(p + '@0').split('@')[:2] for p in s.split(' ')]     # "text@12" starts 12 to the right
        assert len(parts) <= len(old), r; struct.pack_into('<I', d, struct.unpack_from('<I', d, 24 + 4 * i)[0], len(parts))
        for o, (p, dx) in zip(old, parts):
            w = step(p) + 1
            if u + w > 256: u, v = 0, v + 13
            put(low, p, u, v, w, 13, [15] * 13, 0, 0, 0)
            for k, c in enumerate(p): im = Image.new('L', (1024, 1024)); im.paste(smooth(c), ((u + step(p[:k])) * 4, v * 4)); fine = ImageChops.lighter(fine, im)
            struct.pack_into('<2H2h6H', d, o[0], *old[0][1:3], x + int(dx), y, w, 13, u, v + 256, w, 13); u += w
    t[0x228:0x8228] = pack(px); return {'spotname01.tex': bytes(t), 'spotname01.spr3d': bytes(d)}, bytes(t[0x3228:0x3268]) + pack(low), nibbles(fine)

def wrap(s, n=14):
    """Lines of up to n characters, "|" starts a new line. Closing punctuation never starts a line and words of letters or digits stay whole"""
    out = []
    for p in s.split('|'):
        line = ''
        for w in re.findall('[０-９Ａ-Ｚａ-ｚ．％＋－]+[，。、！？」』）…]*|「?.[，。、！？」』）…]*', p):
            if len(line) + len(w) > n: out.append(line); line = ''
            line += w
        out.append(line)
    return out

def card_rows(menus=''):
    """the card texts; the public source code comes without them, then they stay Japanese"""
    return list(csv.DictReader(open(H + '/cards.csv', encoding='utf-8'))) if os.path.exists(H + '/cards.csv') and not menus else []

def cards(d, enc, menus=''):
    """CardComment.bin with the texts of cards.csv. Each text is laid out again in the bytes of the Japanese one: lines, line breaks, then empty text commands"""
    zh = {r['ja']: r['zh'] for r in card_rows(menus) if r['zh']}; b = bytearray(d); n = 0; NL = struct.pack('<3I', gametext.MSG, 0, 0); T = struct.pack('<I', gametext.TEXT)
    for _, g in itertools.groupby(gametext.rows(d), lambda x: x['box']):
        g = list(g); t = zh.get(''.join(x['ja'] for x in g)); n += bool(t)
        if not t: continue
        o, e = int(g[0]['id'], 16), int(g[-1]['id'], 16) + 5 + g[-1]['max_bytes']; ln = [enc(x) for x in wrap(t)]
        new = b''.join(T + x + b'\0' * (4 - len(x) % 4) + NL for x in ln[:-1]) + T
        if len(new) + len(ln[-1]) >= e - o: sys.exit(f'card text too long: {t}')
        b[o:e] = new + gametext.fit(ln[-1], e - o - len(new), FILLER)
    print(n, 'card texts'); return bytes(b)

def key(t):
    """what src/gpu3d.c knows a picture by: its size, its format and its pixels"""
    fmt, w, h, _, _, _, px, ps = struct.unpack_from('<3H5I', t, 6); assert ps == (8 << w) * (8 << h) * {1: 8, 2: 2, 3: 4, 4: 8, 6: 8}[fmt] // 8, (fmt, w, h, ps); k = (w << 20 | h << 23 | fmt << 26) + 1
    for v, in struct.iter_unpack('<Q', t[px:px + ps]): k = (k ^ v) * 0x9e3779b97f4a7c15 & 0xffffffffffffffff; k ^= k >> 29
    return k

def lettering(new, HD, pixels):
    """the new letters of the pictures at 4 times the size. For each picture its key and runs of pixels: first pixel, number, then for each one the value without the letter | number of its 4 x 4 block << 8"""
    pic = {key(t): (pixels(t)[0].ravel(), *HD[t]) for t in {t for n, t in new.items() if n.endswith('.tex') and t in HD}}; blocks, words, head = {bytes(16): 0}, [], b''
    for k, (v, clean, big) in pic.items():
        clean = clean.ravel(); big = big.reshape(-1, 16); at = np.nonzero((clean != v) | big.any(1))[0]; run = np.split(at, np.nonzero(np.diff(at) > 1)[0] + 1) if len(at) else []; head += struct.pack('<Q2I', k, sum(map(len, words)), len(run))
        u, i = np.unique(big[at], axis=0, return_inverse=True); no = np.array([blocks.setdefault(b.tobytes(), len(blocks)) for b in u.astype('u1')], 'u4'); w = no[i.ravel()] << 8 | clean[at].astype('u4') if len(at) else at; o = 0
        for r in run: words += [np.array([r[0], len(r)], 'u4'), w[o:o + len(r)]]; o += len(r)
    words = np.concatenate(words).astype('<u4').tobytes(); print(len(pic), 'pictures with large letters,', len(words) >> 20, 'MB'); return b'HDTX' + struct.pack('<3I', len(pic), len(blocks), len(words) // 4) + head + b''.join(blocks) + words

def tiles(new, HD, TILES, pixels):
    """the same for the 8 x 8 tiles of the 2D pictures: key, what turns its 64 values into those without the letter (xor), 64 blocks"""
    out = {t: (c.ravel() ^ np.frombuffer(t, 'u1').repeat(2) >> [0, 4] * 32 & 15, b.reshape(64, 16)) for t, (c, b) in TILES.items()}      # these have 16 colours, two in a byte
    for n, t in new.items():
        if not n.endswith('.char') or t not in HD: continue
        fmt, w, h, _, _, _, px, ps = struct.unpack_from('<3H5I', t, 6); size = {3: 32, 4: 64}[fmt]; cut = lambda a: a.reshape(h // 8, 8, w // 8, 8, -1).swapaxes(1, 2).reshape(w * h // 64, 64, -1)
        v, c, b = cut(pixels(t)[0]), cut(HD[t][0]), cut(HD[t][1].reshape(h, w, 16))
        for i in np.nonzero((v != c).any((1, 2)) | b.any((1, 2)))[0]:
            if i * size < ps: out.setdefault(t[px + i * size:px + i * size + size], (c[i] ^ v[i], b[i]))
    def key(t):
        k = len(t)
        for v, in struct.iter_unpack('<Q', t): k = (k ^ v) * 0x9e3779b97f4a7c15 & 0xffffffffffffffff; k ^= k >> 29
        return k
    out.pop(bytes(32), 0); out.pop(bytes(64), 0); print(len(out), 'tiles with large letters'); assert len(out) < 16384
    return b'HDTL' + struct.pack('<I', len(out)) + b''.join(struct.pack('<Q', key(t)) + c.astype('u1').tobytes() + b.astype('u1').tobytes() for t, (c, b) in out.items())

def check(b):
    """src/zh.c leaves an archive alone if the game file has another one there"""
    k = len(b)
    for v, in struct.iter_unpack('<Q', b + b'\0' * (-len(b) % 8)): k = (k ^ v) * 0x9e3779b97f4a7c15 & 0xffffffffffffffff; k ^= k >> 29
    return k & 0xffffffff

def steps(old, new):
    """what makes new from old: its size, then again and again how many bytes stay, how many follow here, and those"""
    def num(v):
        o = b''
        while v > 127: o += bytes((v & 127 | 128,)); v >>= 7
        return o + bytes((v,))
    k = min(len(old), len(new)); a, b = (np.frombuffer(x[:k], 'u1') for x in (old, new)); at = np.concatenate([np.nonzero(a != b)[0], np.arange(k, len(new))]); o = num(len(new)); p = 0
    for r in np.split(at, np.nonzero(np.diff(at) > 3)[0] + 1) if len(at) else []: o += num(int(r[0]) - p) + num(int(r[-1]) + 1 - int(r[0])) + new[r[0]:r[-1] + 1]; p = int(r[-1]) + 1
    return o + num(len(new) - p) + num(0)

def pack(b, files):
    """an archive: check of the old one, size of the new one, and [(place of a changed file in it, steps)]"""
    old = paz.pack(paz.lzs(b)); return check(b), len(build_rom.repack(b, files)), [(i, steps(x, files[n])) for i, (n, _, x) in enumerate(old) if n in files]

def difference(rom, change, codes, sample, tail, to):
    d = open(rom, 'rb').read(); all_ = {os.path.basename(p)[:-4]: (f, d[a:a+z]) for p, f, a, z in ndsfs.files(d) if p.endswith('.paz')}; todo = sorted((a, f) for a, f in change.items() if a in all_)
    with multiprocessing.Pool(8) as p: out = p.starmap(pack, [(all_[a][1], f) for a, f in todo], 4)
    files, blob, head, refs = {}, b'', b'', []
    for (a, _), (c, n, use) in zip(todo, out):
        head += struct.pack('<5I', all_[a][0], c, n, len(refs), len(use))
        for i, s in use:
            if s not in files: files[s] = len(blob); blob += s
            refs.append((i, files[s]))
    base = 84 + len(head) + 8 * len(refs); blob += b'\0' * (-len(blob) % 4); refs = b''.join(struct.pack('<2I', i, base + f) for i, f in refs)
    o = b'ZHG2' + struct.pack('<4I', len(todo), codes, base + len(blob), len(tail)) + sample + head + refs + blob + tail
    open(to, 'wb').write(o); print(os.path.basename(to) + ':', len(todo), 'archives changed,', len(files), 'files in them,', len(o), 'bytes')

def main(rom, menus=''):
    text = {os.path.basename(p)[:-4]: list(csv.DictReader(open(p, encoding='utf-8-sig', newline=''))) for p in sorted(glob.glob(H + '/text/*.csv')) if not menus}
    wide = str.maketrans({chr(i): chr(i + 0xfee0) for i in range(0x21, 0x7f)} | {' ': '\u3000'})                # the story font has no half-width letters
    for r in text.values():
        for x in r: x['zh'] = x['zh'].translate(wide)
    text = {n: r for n, r in text.items() if n.startswith('ad')}
    comment = open(PAZ + 'ycard/CardComment.bin', 'rb').read(); card = ''.join(r['zh'] for r in card_rows(menus))
    orig = font_codes(PAZ + 'adv_cmn0/adv_font.bin')
    used = orig | {s.encode('cp932')[i:i+2] for r in text.values() for x in [*r, *gametext.rows(comment)] for s in re.findall('[^ -~\uff61-\uff9f]+', x['ja']) for i in range(0, len(s) * 2, 2)}
    keep = {b.decode('cp932') for b in orig if not '\u4e00' <= b.decode('cp932') <= '\u9fff'} | {'\u3000'}   # letters, digits, punctuation: the game's own
    need = sorted({c for r in text.values() for x in r for c in x['zh'] if c not in keep} | {c for c in card if c not in keep and c != '|'})
    lost = [c for c in need if c != '幪' and draw(c).tobytes() == MISSING]
    if lost: sys.exit('no glyph for: ' + ''.join(lost))
    pool = (bytes((a, b)) for a in [*range(0xe0, 0xeb), *range(0x98, 0xa0), *range(0x89, 0x98)] for b in [*range(0x40, 0x5c), *range(0x5d, 0x7f), *range(0x80, 0xfd)])
    code = dict(zip(need, (c for c in pool if c not in used and c != FILLER)))
    assert len(code) <= 111 * 32, 'glyph sheet is full'
    enc = lambda s: b''.join(code[c] if c in code else c.encode('cp932') for c in s)
    change = {}                                                                                                # archive -> {file: new bytes}
    place = {}
    for p in glob.glob(PAZ + '*/*'): place.setdefault(os.path.basename(p), []).append(p)
    def swap(n, new):
        h = hashlib.sha1(open(place[n][0], 'rb').read()).digest()
        for p in place[n]:
            if hashlib.sha1(open(p, 'rb').read()).digest() == h: change.setdefault(os.path.basename(os.path.dirname(p)), {})[n] = new
    for n, r in text.items():
        ch = [(int(x['id'], 16), enc(x['zh'])) for x in r if x['zh']]
        if ch: swap(n + '.bin', gametext.put(open(place[n + '.bin'][0], 'rb').read(), ch, lambda s, room: gametext.fit(s, room, FILLER)))
        if len(ch) < len(r): print(f'{n}: {len(r) - len(ch)} lines not translated')
    import pictures; new, low, fine = labels(); new.update(pictures.menus()); new['CardComment.bin'] = cards(comment, enc, menus); new = dict(sorted(new.items())); big = lettering(new, pictures.HD, pictures.pixels) + tiles(new, pictures.HD, pictures.TILES, pictures.pixels)
    for n, b in new.items(): swap(n, b)
    tex = open(PAZ + 'adv_cmn0/adv_font.tex', 'rb').read()[0x228:]; ctex = open(PAZ + 'ycard/card_font.tex', 'rb').read()[48:]
    tail = b''.join(code.values()) + b''.join(map(glyph, code)) + low + ctex[0x3200:0x3240]
    tail += b'HDGL' + b''.join(nibbles(smooth(c)) for c in [*font_table(PAZ + 'adv_cmn0/adv_font.bin'), *code]) + fine + b''.join(nibbles(smooth(c)) for c in font_table(PAZ + 'ycard/card_font.bin')[:256]) + big
    print(len(need), 'Chinese characters'); H_ = H + '/../pc-port/'; difference(rom, change, len(code), tex[0x3000:0x3040], tail, H_ + ('zh-hant-menus.dat' if menus else 'zh-hant.dat')); difference(rom, {'ycard': pictures.page_ja()}, 0, bytes(64), b'', H_ + 'ja.dat')

if __name__ == '__main__': main(*sys.argv[1:3])

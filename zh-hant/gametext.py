"""Game text <-> CSV. The CSVs in zh-hant/text are the translation; the ROM is only an input.
usage: python -I -X utf8 gametext.py <extracted/paz dir> <text dir>
       (writes the CSVs, keeping any zh already filled in, then checks that putting the Japanese back is byte-exact)
Scripts are u32 tokens; opcodes are 0xFEFExxxx. 0xFEFE6000 = text (cp932, NUL, padded to 4).
0xFEFE6001 a b = message control: a=2 opens a box for speaker b, 0 = new line, 1 = wait/next page, 4 = close.
0xFEFE6002 a b = inline control before a text (names, colours, lines that depend on the player)."""
import struct, sys, os, glob, csv, hashlib, re

TEXT, MSG, INLINE = 0xfefe6000, 0xfefe6001, 0xfefe6002
FIELDS = ['id', 'box', 'speaker', 'inline', 'max_bytes', 'ja', 'zh']

def rows(d):
    out, box, spk, inl = [], 0, '', ''
    o, n = 0, len(d) & ~3
    while o < n:
        v = struct.unpack_from('<I', d, o)[0]
        if v == TEXT:
            e = d.index(b'\0', o + 4); nxt = (e + 4) & ~3
            out.append(dict(id=f'{o:x}', box=box, speaker=spk, inline=inl, max_bytes=nxt - o - 5,
                            ja=d[o+4:e].decode('cp932'), zh=''))
            inl = ''; o = nxt; continue
        if v in (MSG, INLINE) and o + 12 <= n:
            a, b = struct.unpack_from('<2I', d, o + 4)
            if v == INLINE: inl = (inl + ' ' if inl else '') + f'{a:x}:{b:x}'
            else:
                inl = ''
                if a: box += 1
                if a == 2: spk = f'{b:x}'
                if a == 4: spk = ''
            o += 12; continue
        o += 4
    return out

def names(d):
    """RiderName.bin: u32 string pointers up to the first string. id is 4 below the string, as put() expects."""
    ptrs = [struct.unpack_from('<I', d, i)[0] for i in range(0, struct.unpack_from('<I', d, 0)[0], 4)]
    out = []
    for p in sorted(set(ptrs) - {0}):
        e = d.index(b'\0', p); s = d[p:e].decode('cp932')
        if s: out.append(dict(id=f'{p-4:x}', box=0, speaker='', inline='', max_bytes=((e + 4) & ~3) - p - 1, ja=s, zh=''))
    return out

def cells(s):
    """Width in font cells: one per character, but half-width ASCII shares a cell in pairs."""
    return sum((len(r) + 1) // 2 for r in re.findall(r'[ -~]+|[^ -~]', s))

def fit(s, room, space=b'\x81\x40'):
    """Bytes that show s and take exactly room (a multiple of 4), so script offsets stay valid. Left-over space becomes
    empty text commands (8 bytes each); splitting a text in two uses up 4 more. Only an odd number of characters with 4 bytes
    left over still needs one trailing space."""
    pad = lambda t: t + b'\0' * (4 - len(t) % 4)
    if len(s) >= room: raise ValueError(f'text is {len(s)} bytes, room for {room - 1}')
    if (room - len(pad(s))) % 8 and len(s) % 4: s += space
    out = pad(s); op = struct.pack('<I', TEXT)
    if (room - len(out)) % 8: out = pad(s[:2]) + op + pad(s[2:]) if s else out + b'\0' * 4
    return out + (op + b'\0' * 4) * ((room - len(out)) // 8)

def put(d, items, fill=fit):
    """items: [(offset, encoded bytes)]. fill=None is for plain string tables, which have no commands: they get NULs."""
    d = bytearray(d)
    for o, s in items:
        e = d.index(b'\0', o + 4); room = ((e + 4) & ~3) - (o + 4)
        new = fill(s, room) if fill else s.ljust(room, b'\0')
        if len(new) != room or (not fill and len(s) >= room): raise ValueError(f'text at {o:x}: {len(s)} bytes, room for {room - 1}')
        d[o+4:o+4+room] = new
    return bytes(d)

for _n in range(8):                                             # self-check: every size fits exactly and shows the same text
    for _r in range(4, 40, 4):
        if 2 * _n < _r:
            _b = fit(b'\x82\xa0' * _n, _r); assert len(_b) == _r
            assert b''.join(p.split(b'\0')[0] for p in _b.split(struct.pack('<I', TEXT))).replace(b'\x81\x40', b'') == b'\x82\xa0' * _n

def main(src, dst):
    seen, total = {}, 0
    os.makedirs(dst, exist_ok=True)
    for p in sorted(glob.glob(src + '/*/*.bin')):
        d = open(p, 'rb').read(); h = hashlib.sha1(d).digest()
        if h in seen: continue
        r = names(d) if p.endswith('RiderName.bin') else rows(d)
        if not r: continue
        name = os.path.basename(p)[:-4]
        assert name not in seen.values(), f'two different files called {name}'
        seen[h] = name
        assert put(d, [(int(x['id'], 16), x['ja'].encode('cp932')) for x in r]) == d, p
        out = f'{dst}/{name}.csv'
        if os.path.exists(out):
            old = {x['id']: x for x in csv.DictReader(open(out, encoding='utf-8-sig', newline=''))}
            for x in r:
                if x['id'] in old: x['zh'] = old[x['id']]['zh']
        for x in r:
            if cells(x['zh']) * 2 > x['max_bytes']: print(f"  TOO LONG {name} {x['id']}: {x['zh']} ({cells(x['zh'])} cells, room for {x['max_bytes'] // 2})")
        with open(out, 'w', encoding='utf-8-sig', newline='') as f:
            w = csv.DictWriter(f, FIELDS); w.writeheader(); w.writerows(r)
        c = sum(len(x['ja']) for x in r); total += c
        print(f"{name}: {len(r)} lines, {len(set(x['box'] for x in r))} boxes, {c} characters, {sum(x['zh'] != '' for x in r)} translated")
    print('total', total, 'characters in', len(seen), 'files; all round-trip exactly')

if __name__ == '__main__': main(*sys.argv[1:3])

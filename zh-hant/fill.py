"""Translate one story file step by step.
python -X utf8 fill.py text/adt_xx.csv lines.txt    put lines (id, space, Chinese) into the CSV, then copy them to identical boxes in every file
python -X utf8 fill.py text/adt_xx.csv 400          show the next 400 lines without a translation
Refuses unknown ids and lines longer than the game's slot; letters and digits count as full-width, as in the story font."""
import csv, sys, glob, itertools
def load(p): return list(csv.DictReader(open(p, encoding='utf-8-sig', newline='')))
def store(p, rows):
    with open(p, 'w', encoding='utf-8-sig', newline='') as f: w = csv.DictWriter(f, rows[0].keys()); w.writeheader(); w.writerows(rows)
def boxes(rows): return [list(g) for _, g in itertools.groupby(rows, lambda x: x['box'])]
key = lambda b: tuple((x['speaker'], x['inline'], x['ja'], x['max_bytes']) for x in b)
names = {x['ja']: x['zh'] for x in load('glossary.csv')}
def auto(rows):     # highlighted names come from the glossary, and lines of nothing but punctuation stay as they are
    for x in rows:
        z = names.get(x['ja']) if '50:' in x['inline'] and '6e:0' not in x['inline'] else x['ja'].replace('、', '，') if not x['ja'].strip('。、！？…「」・～') else None
        if z and not x['zh'] and len(z) * 2 <= int(x['max_bytes']): x['zh'] = z
p, src = sys.argv[1:3]; rows = load(p); auto(rows)
if src.isdigit():
    n = 0
    for b in boxes(rows):
        if all(x['zh'] for x in b): continue
        print('\n-' + b[0]['speaker'], end=' '); n += len(b)
        for x in b:
            i = x['inline']
            for a, c in (('50:', 'c'), ('70:0', ''), ('6e:0', 'NAME'), ('73:1', 'M'), ('73:2', 'F'), ('73:0', 'E')): i = i.replace(a, c)
            i = ' '.join(i.split())
            if x['zh']: print((f'[{i}]' if i else '') + '=' + x['zh'], end=' / '); continue
            print(x['id'], (f'[{i}]' if i else '') + str(int(x['max_bytes']) // 2), x['ja'], end=' / ')
        if n >= int(src): break
    sys.exit()
by = {x['id']: x for x in rows}; bad = 0
for l in open(src, encoding='utf-8'):
    i, _, z = l.rstrip('\n').partition(' ')
    if not i: continue
    x = by.get(i)
    if x is None or not z or len(z) * 2 > int(x['max_bytes']): bad += 1; print('BAD', i, z, len(z), x and (int(x['max_bytes']) // 2, x['ja'])); continue
    x['zh'] = z
if bad: sys.exit(f'{bad} bad lines, nothing written')
store(p, rows); done = {}; files = {q: load(q) for q in sorted(glob.glob('text/ad*.csv'))}; total = left = 0
for r in files.values():
    for b in boxes(r):
        if all(x['zh'] for x in b): done.setdefault(key(b), [x['zh'] for x in b])
for q, r in files.items():
    n = sum(bool(x['zh']) for x in r); auto(r); n = sum(bool(x['zh']) for x in r) - n
    for b in boxes(r):
        if key(b) in done and not all(x['zh'] for x in b):
            for x, z in zip(b, done[key(b)]): x['zh'] = z; n += 1
    if n: store(q, r)
    total += len(r); left += sum(not x['zh'] for x in r)
print(p, sum(x['zh'] != '' for x in load(p)), 'of', len(rows), '| all story files:', total - left, 'of', total)

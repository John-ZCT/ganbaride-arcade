"""Sorts the 705 cards by their skill (ライダースキル, 超人技能) for the arcade version's own page of the card book: ../pc-port/src/skills.h has one digit for each card of ycard/CardParameter.bin:
1 works in front, 2 in the rear, 3 in both places, 4 only with a certain rider as partner or opponent, and every special card.   usage: python skills.py"""
import bisect, collections, os, re, struct
import build_pc, gametext

def kinds():
    b, c = (open(build_pc.PAZ + 'ycard/' + n, 'rb').read() for n in ('CardParameter.bin', 'CardComment.bin')); n = len(b) // 48
    at = [8 + 4 * i + x for i, x in enumerate(struct.unpack_from(f'<{n}I', c, 8))]; first = {}
    for r in gametext.rows(c): i = bisect.bisect_right(at, int(r['id'], 16)) - 1; first.setdefault(i, [r['box'], ''])[1] += r['ja'] * (r['box'] == first[i][0])      # the first text of a card is its skill
    out = []
    for i in range(705):
        s = first[i][1].strip('\u3000')
        out.append(4 if b[i * 48 + 0x26] else 1 if s.startswith('ゼンエイのとき') else 2 if s.startswith('コウエイのとき') else 4 if re.match('(ゼンエイ|コウエイ|なかま|あいて)が|このカード', s) else 3)
    return out, [first[i][1] for i in range(705)]

if __name__ == '__main__':
    k, text = kinds(); n = collections.Counter(k); print(dict(n)); assert n == {1: 284, 2: 208, 3: 66, 4: 147}
    open(os.path.dirname(os.path.abspath(__file__)) + '/../pc-port/src/skills.h', 'w', newline='\n').write('// made by zh-hant/skills.py: 1 front, 2 rear, 3 both, 4 special\nstatic const char skills[] = "' + ''.join(map(str, k)) + '";\n')

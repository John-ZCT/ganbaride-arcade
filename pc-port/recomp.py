"""Convert the game's ARM machine code to C.   usage: python recomp.py   (writes gen/*.c)
Every instruction address is an entry point (a switch case), so no function discovery is needed and the
game's own thread switches and interrupts work: guest calls return to the dispatcher in runtime.c.
Code is cut into 1 KB chunks, one C function each. Thumb is only converted for the chunks that need it:
those reached by BLX or an odd pointer, plus the ones listed in thumb.txt (runtime.c names a missing chunk)."""
import struct, os, sys
H = os.path.dirname(os.path.abspath(__file__)); CODE = H + '/../rom-analysis/extracted/code/'
rd = lambda n: open(CODE + n, 'rb').read()
CH = 0x400

def modules():
    """(name, cpu, base address, code bytes, overlay region or None)"""
    a9, a7 = rd('arm9.bin'), rd('arm7.bin')
    m = [('a9', 9, 0x2000000, a9[:0x973e0], None), ('itcm', 9, 0x1ff8000, a9[0x973e0:0x97680], None)]
    m.append(('a7crt', 7, 0x2380000, a7[:0x2e4], None))
    src = 0x2e4
    for p in (0x26358, 0x26364):
        dst, size, _ = struct.unpack_from('<3I', a7, p); m.append((f'a7_{dst:x}', 7, dst, a7[src:src+size], None)); src += size
    for i, b in enumerate([0x2120c40]*3 + [0x2120e60]*4 + [0x21474c0]):
        m.append((f'ov{i}', 9, b, rd(f'overlay9_{i:02}.bin'), i))
    return m

COND = ['fZ','!fZ','fC','!fC','fN','!fN','fV','!fV','(fC&&!fZ)','(!fC||fZ)','(fN==fV)','(fN!=fV)','(!fZ&&fN==fV)','(fZ||fN!=fV)']
sx = lambda v, b: (v ^ 1 << b-1) - (1 << b-1)
ror = lambda v, n: (v >> n | v << 32 - n) & 0xffffffff if n else v
h = lambda v: f'0x{v & 0xffffffff:x}u'
NZ = 'fN=d>>31;fZ=!d;'

class Emit:
    def __init__(s, lo, hi): s.lo, s.hi, s.n = lo, hi, 0
    def jump(s, t, a, th=0):
        """branch to a known address in the same instruction set"""
        s.used = True; cy = f'C->cyc-={s.n};'
        if s.lo <= t < s.hi:
            if t > a: return cy + f'goto L{t:x};'
            return cy + f'if(C->cyc<=0){{C->pc={h(t|th)};return;}}goto L{t:x};'
        return cy + f'C->pc={h(t|th)};return;'
    def leave(s, e): s.used = True; return f'C->cyc-={s.n+2};C->pc={e};return;'

    def arm(s, w, a):
        c = w >> 28; body = s.arm_(w, a, c == 15)
        if body is None: body = f'undef(C,{h(a)},{h(w)});return;'
        return f'if({COND[c]}){{{body}}}' if c < 14 else f'{{{body}}}'

    def op2(s, w, R):
        """(setup, value, carry-out or None)"""
        if w >> 25 & 1:
            n = (w >> 8 & 15) * 2; v = ror(w & 255, n); return '', h(v), str(v >> 31) if n else None
        t = w >> 5 & 3
        if w >> 4 & 1:
            return f'u32 k=fC;u32 b=sh{t}({R(w&15,12)},{R(w>>8&15,12)}&255,&k);', 'b', 'k'
        n, m = w >> 7 & 31, R(w & 15)
        if t == 0: return ('', m, None) if n == 0 else (f'u32 m={m};', f'(m<<{n})', f'(m>>{32-n}&1)')
        if t == 3: return (f'u32 m={m};', '(fC<<31|m>>1)', '(m&1)') if n == 0 else (f'u32 m={m};', f'(m>>{n}|m<<{32-n})', f'(m>>{n-1}&1)')
        if n == 0: return f'u32 m={m};', '0u' if t == 1 else '((u32)((s32)m>>31))', '(m>>31)'
        return f'u32 m={m};', f'(m>>{n})' if t == 1 else f'((u32)((s32)m>>{n}))', f'(m>>{n-1}&1)'

    def arm_(s, w, a, uncond):
        R = lambda i, o=8: h(a + o) if i == 15 else f'r[{i}]'
        rn, rdd, rs, rm = w >> 16 & 15, w >> 12 & 15, w >> 8 & 15, w & 15
        def setr(i, e): return s.leave(e) if i == 15 else f'r[{i}]={e};'
        top = w >> 25 & 7
        if uncond:
            if top == 5: return f'r[14]={h(a+4)};' + s.leave(h((a + 8 + sx(w & 0xffffff, 24) * 4 + (w >> 24 & 1) * 2) | 1))
            if w & 0x0d70f000 == 0x0550f000: return ';'                       # PLD
            return None
        if w & 0x0ffffff0 == 0x012fff10: return s.leave(R(rm))                 # BX
        if w & 0x0ffffff0 == 0x012fff30: return f'u32 t={R(rm)};r[14]={h(a+4)};' + s.leave('t')
        if w & 0x0fff0ff0 == 0x016f0f10: return f'u32 m={R(rm)};r[{rdd}]=m?__builtin_clz(m):32;'
        if w & 0x0f900ff0 == 0x01000050:                                       # QADD family
            o = w >> 21 & 3; x = f'(s64)(s32){R(rn)}'
            if o & 2: x = f'(s64)qsat(C,2*{x})'
            return f'r[{rdd}]=qsat(C,(s64)(s32){R(rm)}{"-" if o & 1 else "+"}{x});'
        if w & 0x0f900090 == 0x01000080:                                       # signed halfword multiplies
            o, x, y = w >> 21 & 3, w >> 5 & 1, w >> 6 & 1
            hy = f'(s32)(s16)({R(rs)}>>{16*y})'; hx = f'(s32)(s16)({R(rm)}>>{16*x})'
            if o == 0: return f'r[{rn}]=addq(C,(u32)({hx}*{hy}),{R(rdd)});'
            if o == 1:
                p = f'(u32)(((s64)(s32){R(rm)}*{hy})>>16)'
                return f'r[{rn}]={p};' if x else f'r[{rn}]=addq(C,{p},{R(rdd)});'
            if o == 2: return f'u64 q=((u64)r[{rn}]<<32|r[{rdd}])+(u64)(s64)({hx}*{hy});r[{rdd}]=(u32)q;r[{rn}]=q>>32;'
            return f'r[{rn}]=(u32)({hx}*{hy});'
        if w & 0x0fb00ff0 == 0x01000090:                                       # SWP
            b = w >> 22 & 1
            return f'u32 A=r[{rn}],o={R(rm)},v=' + (f'rd8(C,A);wr8(C,A,o);' if b else 'rdr32(C,A);wr32(C,A,o);') + f'r[{rdd}]=v;'
        if w & 0x0fc000f0 == 0x90:                                             # MUL MLA
            d = f'u32 d={R(rm)}*{R(rs)}' + (f'+{R(rdd)}' if w >> 21 & 1 else '') + f';r[{rn}]=d;'
            return d + (NZ if w >> 20 & 1 else '')
        if w & 0x0f8000f0 == 0x00800090:                                       # long multiplies
            t = '(u64)((s64)(s32)%s*(s32)%s)' if w >> 22 & 1 else '((u64)%s*%s)'
            d = f'u64 q={t % (R(rm), R(rs))}' + (f'+((u64)r[{rn}]<<32|r[{rdd}])' if w >> 21 & 1 else '') + f';r[{rdd}]=(u32)q;r[{rn}]=q>>32;'
            return d + ('fN=q>>63;fZ=!q;' if w >> 20 & 1 else '')
        if top == 0 and w & 0x90 == 0x90:                                      # halfword, signed, doubleword
            p, u, i, wb, l, k = w >> 24 & 1, w >> 23 & 1, w >> 22 & 1, w >> 21 & 1, w >> 20 & 1, w >> 5 & 3
            if k == 0: return None
            off = h(rs << 4 | rm) if i else R(rm)
            o = f'u32 B={R(rn)},O=B{"+" if u else "-"}{off},A={"O" if p else "B"};'
            back = f'r[{rn}]=O;' if (wb or not p) else ''
            if l: return o + f'u32 v={["","rd16(C,A)","(u32)(s8)rd8(C,A)","(u32)(s16)rd16(C,A)"][k]};' + back + setr(rdd, 'v')
            if k == 1: return o + f'wr16(C,A,{R(rdd,12)});' + back
            if rdd & 1 or rdd == 14: return None
            if k == 2: return o + f'u32 v=rd32(C,A),v2=rd32(C,A+4);' + back + f'r[{rdd}]=v;r[{rdd+1}]=v2;'
            return o + f'wr32(C,A,r[{rdd}]);wr32(C,A+4,r[{rdd+1}]);' + back
        if top < 2:
            o, S = w >> 21 & 15, w >> 20 & 1
            if 8 <= o <= 11 and not S:                                         # MRS MSR
                sp = w >> 22 & 1
                if w & 0x0fbf0fff == 0x010f0000: return f'r[{rdd}]={"C->spsr" if sp else "get_cpsr(C)"};'
                if w & 0x0db0f000 == 0x0120f000 and (w >> 25 & 1 or w & 0xff0 == 0):
                    v = h(ror(w & 255, (w >> 8 & 15) * 2)) if w >> 25 & 1 else R(rm)
                    k = h(sum(0xff << 8 * i for i in range(4) if w >> 16 + i & 1))
                    if sp: return f'C->spsr=(C->spsr&~{k})|({v}&{k});'
                    return f'set_cpsr(C,(get_cpsr(C)&~{k})|({v}&{k}));' + s.leave(h(a + 4))
                return None
            pre, b, k = s.op2(w, R)
            x = R(rn, 12 if not w >> 25 & 1 and w >> 4 & 1 else 8)
            log = {0: '&', 1: '^', 8: '&', 9: '^', 12: '|', 14: '&~'}
            f = ''
            if o in log: d = f'u32 d={x}{log[o]}{b};'
            elif o in (13, 15): d = f'u32 d={"~" if o == 15 else ""}{b};'
            else:
                A, B = (b, x) if o in (3, 7) else (x, b)
                d = f'u32 x={A},y={B};'
                if o in (4, 11): d += 'u32 d=x+y;'; f = 'fC=d<x;fV=(~(x^y)&(x^d))>>31;'
                elif o == 5: d += 'u64 q=(u64)x+y+fC;u32 d=(u32)q;'; f = 'fC=q>>32;fV=(~(x^y)&(x^d))>>31;'
                elif o in (6, 7): d += 'u64 q=(u64)y+!fC;u32 d=x-(u32)q;'; f = 'fC=x>=q;fV=((x^y)&(x^d))>>31;'
                else: d += 'u32 d=x-y;'; f = 'fC=x>=y;fV=((x^y)&(x^d))>>31;'
            if o in log or o in (13, 15): f = f'fC={k};' if k is not None else ''
            out = pre + d
            if rdd == 15 and not 8 <= o <= 11:
                return out + ('ret_spsr(C);' if S else '') + s.leave('C->t?d|1:d&~3u' if S else 'd')
            if S: out += f + NZ
            if not 8 <= o <= 11: out += f'r[{rdd}]=d;'
            return out
        if top in (2, 3):                                                      # LDR STR
            if top == 3 and w >> 4 & 1: return None
            p, u, b, wb, l = (w >> i & 1 for i in (24, 23, 22, 21, 20))
            if top == 2: pre, off = '', h(w & 0xfff)
            else: pre, off, _ = s.op2(w & ~(1 << 25), R)
            o = pre + f'u32 B={R(rn)},O=B{"+" if u else "-"}{off},A={"O" if p else "B"};'
            back = f'r[{rn}]=O;' if (wb or not p) else ''
            if l: return o + f'u32 v={"rd8" if b else "rdr32"}(C,A);' + back + setr(rdd, 'v')
            return o + f'u32 v={R(rdd,12)};wr{8 if b else 32}(C,A,v);' + back
        if top == 4:                                                           # LDM STM
            p, u, sb, wb, l = (w >> i & 1 for i in (24, 23, 22, 21, 20))
            L = [i for i in range(16) if w >> i & 1]; n = len(L) * 4
            if not L or rn == 15: return None
            lo = f'B+{4 if p else 0}' if u else f'B-{n - (0 if p else 4)}'
            o = f'u32 B=r[{rn}],A=({lo})&~3u;'; back = f'r[{rn}]=B{"+" if u else "-"}{n};' if wb else ''
            usr = sb and not (l and 15 in L)
            if not l:
                for k, i in enumerate(L):
                    o += f'wr32(C,A+{k*4},{"B" if i == rn and not usr else f"*usr(C,{i})" if usr and i < 15 else R(i, 12)});'
                return o + back
            o += back
            for k, i in enumerate(L):
                if i == 15: o += f'u32 t=rd32(C,A+{k*4});'
                else: o += (f'*usr(C,{i})' if usr else f'r[{i}]') + f'=rd32(C,A+{k*4});'
            if 15 in L: o += ('ret_spsr(C);' if sb else '') + s.leave('C->t?t|1:t&~3u' if sb else 't')
            return o
        if top == 5:
            t = a + 8 + sx(w & 0xffffff, 24) * 4 & 0xffffffff
            return (f'r[14]={h(a+4)};' if w >> 24 & 1 else '') + s.jump(t, a)
        if top == 7 and w >> 24 & 1: return s.leave(h(a + 4)).replace('return;', f'swi(C,{h(w >> 16 & 255)});return;')
        if top == 7 and w >> 4 & 1 and rs == 15:                                # CP15
            args = f'{rn},{rm},{w >> 5 & 7}'
            if w >> 20 & 1: return f'r[{rdd}]=cp15_rd(C,{args});' if rdd < 15 else ';'
            if (rn, rm, w >> 5 & 7) in ((7, 0, 4), (7, 8, 2)): return 'C->halt=1;' + s.leave(h(a + 4))
            return f'cp15_wr(C,{args},{R(rdd)});' if rn in (1, 9) else ';'      # caches have no PC counterpart
        return None

    def thumb(s, w, a):
        b = s.thumb_(w, a); return '{' + (b if b is not None else f'undef(C,{h(a|1)},{h(w)});return;') + '}'
    def thumb_(s, w, a):
        d, m, i3 = w & 7, w >> 3 & 7, w >> 6 & 7; top = w >> 13; i5 = w >> 6 & 31; d8, i8 = w >> 8 & 7, w & 255
        add = 'u32 d=x+y;fC=d<x;fV=(~(x^y)&(x^d))>>31;' + NZ; sub = 'u32 d=x-y;fC=x>=y;fV=((x^y)&(x^d))>>31;' + NZ
        if top == 0:
            if w >> 11 == 3:
                y = str(i3) + 'u' if w >> 10 & 1 else f'r[{i3}]'
                return f'u32 x=r[{m}],y={y};' + (sub if w >> 9 & 1 else add) + f'r[{d}]=d;'
            t = w >> 11; o = f'u32 m=r[{m}];'
            if t == 0: o += f'u32 d=m<<{i5};' + (f'fC=m>>{32-i5}&1;' if i5 else '')
            elif i5 == 0: o += f'u32 d={"0" if t == 1 else "(u32)((s32)m>>31)"};fC=m>>31;'
            else: o += f'u32 d={"m" if t == 1 else "(u32)((s32)m"}>>{i5}{"" if t == 1 else ")"};fC=m>>{i5-1}&1;'
            return o + NZ + f'r[{d}]=d;'
        if top == 1:
            o = w >> 11 & 3
            if o == 0: return f'u32 d={i8}u;{NZ}r[{d8}]=d;'
            return f'u32 x=r[{d8}],y={i8}u;' + (add if o == 2 else sub) + ('' if o == 1 else f'r[{d8}]=d;')
        if w >> 10 == 16:
            o = w >> 6 & 15; X = f'u32 x=r[{d}],y=r[{m}];'; W = f'r[{d}]=d;'
            if o in (2, 3, 4, 7): return X + f'u32 k=fC;u32 d=sh{ {2:0,3:1,4:2,7:3}[o] }(x,y&255,&k);fC=k;' + NZ + W
            if o in (0, 1, 12, 14, 8, 15, 13):
                e = {0: 'x&y', 1: 'x^y', 12: 'x|y', 14: 'x&~y', 8: 'x&y', 15: '~y', 13: 'x*y'}[o]
                return X + f'u32 d={e};' + NZ + ('' if o == 8 else W)
            if o == 5: return X + 'u64 q=(u64)x+y+fC;u32 d=(u32)q;fC=q>>32;fV=(~(x^y)&(x^d))>>31;' + NZ + W
            if o == 6: return X + 'u64 q=(u64)y+!fC;u32 d=x-(u32)q;fC=x>=q;fV=((x^y)&(x^d))>>31;' + NZ + W
            if o == 9: return f'u32 x=0,y=r[{m}];' + sub + W
            return X + (sub if o == 10 else add)
        if w >> 10 == 17:
            o = w >> 8 & 3; D, M = w & 7 | w >> 4 & 8, w >> 3 & 15
            R = lambda i: h(a + 4) if i == 15 else f'r[{i}]'
            if o == 3: return f'u32 t={R(M)};' + (f'r[14]={h(a+2|1)};' if w >> 7 & 1 else '') + s.leave('t')
            if o == 1: return f'u32 x={R(D)},y={R(M)};' + sub
            e = f'{R(D)}+{R(M)}' if o == 0 else R(M)
            return s.leave(f'({e})|1') if D == 15 else f'r[{D}]={e};'
        if w >> 11 == 9: return f'r[{d8}]=rd32(C,{h((a + 4 & ~3) + i8 * 4)});'
        if w >> 12 == 5:
            A = f'r[{m}]+r[{i3}]'; o = w >> 9 & 7
            if o < 3: return f'wr{[32,16,8][o]}(C,{A},r[{d}]);'
            return f'r[{d}]=' + ['(u32)(s8)rd8', 'rdr32', 'rd16', 'rd8', '(u32)(s16)rd16'][o-3] + f'(C,{A});'
        if top == 3:
            b, l = w >> 12 & 1, w >> 11 & 1; A = f'r[{m}]+{i5 * (1 if b else 4)}'
            return f'r[{d}]={"rd8" if b else "rdr32"}(C,{A});' if l else f'wr{8 if b else 32}(C,{A},r[{d}]);'
        if w >> 12 == 8: return f'r[{d}]=rd16(C,r[{m}]+{i5*2});' if w >> 11 & 1 else f'wr16(C,r[{m}]+{i5*2},r[{d}]);'
        if w >> 12 == 9: return f'r[{d8}]=rdr32(C,r[13]+{i8*4});' if w >> 11 & 1 else f'wr32(C,r[13]+{i8*4},r[{d8}]);'
        if w >> 12 == 10: return f'r[{d8}]=' + (f'r[13]+{i8*4};' if w >> 11 & 1 else h((a + 4 & ~3) + i8 * 4) + ';')
        if w >> 8 == 0xb0: return f'r[13]{"-" if w >> 7 & 1 else "+"}={(w & 127) * 4};'
        if w >> 12 == 11 and w >> 9 & 3 == 2:
            L = [i for i in range(8) if w >> i & 1]; l = w >> 11 & 1
            if w >> 8 & 1: L.append(15 if l else 14)
            if not L: return None
            if not l: return f'u32 A=r[13]-{len(L)*4};' + ''.join(f'wr32(C,A+{k*4},r[{i}]);' for k, i in enumerate(L)) + 'r[13]=A;'
            o = f'u32 A=r[13];r[13]=A+{len(L)*4};'
            for k, i in enumerate(L): o += f'u32 t=rd32(C,A+{k*4});' if i == 15 else f'r[{i}]=rd32(C,A+{k*4});'
            return o + (s.leave('t') if 15 in L else '')
        if w >> 12 == 12:
            L = [i for i in range(8) if w >> i & 1]; l = w >> 11 & 1
            if not L: return None
            o = f'u32 A=r[{d8}];'
            if not l: return o + ''.join(f'wr32(C,A+{k*4},r[{i}]);' for k, i in enumerate(L)) + f'r[{d8}]=A+{len(L)*4};'
            return o + ('' if d8 in L else f'r[{d8}]=A+{len(L)*4};') + ''.join(f'r[{i}]=rd32(C,A+{k*4});' for k, i in enumerate(L))
        if w >> 12 == 13:
            c = w >> 8 & 15
            if c == 15: return s.leave(h(a + 2 | 1)).replace('return;', f'swi(C,{i8});return;')
            return None if c == 14 else f'if({COND[c]}){{{s.jump(a + 4 + sx(i8, 8) * 2, a, 1)}}}'
        if w >> 11 == 28: return s.jump(a + 4 + sx(w & 2047, 11) * 2, a, 1)
        if w >> 11 == 30: return f'r[14]={h(a + 4 + (sx(w & 2047, 11) << 12))};'
        if w >> 11 in (29, 31):
            t = f'r[14]+{(w & 2047) * 2}'
            return f'u32 t={t}' + ('|1' if w >> 11 == 31 else '&~3u') + f';r[14]={h(a + 2 | 1)};' + s.leave('t')
        return None

def chunk(name, base, d, lo, thumb):
    """C function for the code in [lo, lo+CH)"""
    a0, hi = max(lo, base), min(lo + CH, base + len(d)); st = 2 if thumb else 4
    e = Emit(a0, hi); out = []
    for a in range(a0, hi - st + 1, st):
        w = struct.unpack_from('<H' if thumb else '<I', d, a - base)[0]
        e.n += 1; e.used = False
        t = e.thumb(w, a) if thumb else e.arm(w, a)
        out.append(f'case {h(a)}:L{a:x}:{t}')
        if e.used: e.n = 0
    end = a0 + (hi - a0) // st * st
    return (f'void {name}(Cpu*C){{u32*r=C->r;switch(C->pc{"&~1u" if thumb else ""}){{\n' + '\n'.join(out) +
            f'\nC->cyc-={e.n+1};C->pc={h(end | thumb)};return;}}undef(C,C->pc,0);}}\n')

def main():
    mods = modules()
    want = {int(x, 16) for x in open(H + '/thumb.txt').read().split()} if os.path.exists(H + '/thumb.txt') else set()
    inmod = lambda t, cpu: [m for m in mods if m[1] == cpu and m[2] <= t < m[2] + len(m[3])]
    need = set()                                                # (module, chunk) pairs that hold Thumb code
    for n, cpu, b, d, ov in mods:
        for o in range(0, len(d) - 3, 4):
            w = struct.unpack_from('<I', d, o)[0]; t = None
            if w >> 25 == 0x7d and cpu == 9: t = b + o + 8 + sx(w & 0xffffff, 24) * 4 + (w >> 24 & 1) * 2
            elif w & 1: t = w & ~1
            if t is not None:
                for m in inmod(t, cpu):
                    if m[4] is None or m[0] == n: need.add((m[0], t & -CH))
    for t in want: need |= {(m[0], t & -CH) for c in (9, 7) for m in inmod(t, c)}
    byname = {m[0]: m for m in mods}; todo = list(need)          # follow Thumb calls and branches out of each chunk
    while todo:
        n, lo = todo.pop(); _, cpu, b, d, ov = byname[n]
        hw = lambda a: struct.unpack_from('<H', d, a - b)[0] if b <= a <= b + len(d) - 2 else 0
        for a in range(max(lo, b), min(lo + CH, b + len(d)), 2):
            w = hw(a); t = None
            if w >> 11 == 30 and hw(a + 2) >> 11 == 31: t = a + 4 + (sx(w & 2047, 11) << 12) + (hw(a + 2) & 2047) * 2
            elif w >> 11 == 28: t = a + 4 + sx(w & 2047, 11) * 2
            elif w >> 12 == 13 and w >> 9 & 7 != 7: t = a + 4 + sx(w & 255, 8) * 2
            elif a & CH - 1 == CH - 2 and w >> 8 != 0xbd and w >> 7 != 0x8e: t = a + 2
            if t is not None:
                for m in inmod(t, cpu):
                    k = (m[0], t & -CH)
                    if (m[4] is None or m[0] == n) and k not in need: need.add(k); todo.append(k)
    os.makedirs(H + '/gen', exist_ok=True)
    for f in os.listdir(H + '/gen'): os.remove(H + '/gen/' + f)
    files, cur, size, tab = [], [], 0, []
    def flush():
        nonlocal cur, size
        if cur: open(f'{H}/gen/g{len(files):03}.c', 'w').write('#include "../src/cpu.h"\n' + ''.join(cur)); files.append(1); cur = []; size = 0
    nt = 0
    for n, cpu, b, d, ov in mods:
        if ov == 7: continue                                    # decrypts itself while running: src/interp.c runs it
        for lo in range(b & -CH, b + len(d), CH):
            for th in (0, 1):
                if th and (n, lo) not in need: continue
                nt += th; f = f'{n}_{lo:x}{"t" if th else ""}'
                c = chunk(f, b, d, lo, th); cur.append(c); size += len(c); tab.append((f, cpu, ov, lo, th))
                if size > 700000: flush()
    flush()
    with open(H + '/gen/table.c', 'w') as o:
        o.write('#include "../src/cpu.h"\n' + ''.join(f'void {f}(Cpu*);' for f, *_ in tab) + '\nconst Chunk chunks[]={\n')
        o.write(',\n'.join(f'{{{f},{h(lo)},{cpu},{-1 if ov is None else ov},{th}}}' for f, cpu, ov, lo, th in tab))
        o.write(f'}};\nconst int nchunks={len(tab)};\n')
        def sig(b):                                             # first place where all modules sharing an address differ
            d = [m[3] for m in mods if m[4] is not None and m[2] == b and any(m[3])]      # module 0 is 32 empty bytes
            return next(o for o in range(0, min(map(len, d)) - 31, 4) if len({x[o:o+32] for x in d}) == len(d))
        o.write('const Overlay overlays[]={' + ','.join(
            f'{{{h(b)},{len(d)},{sig(b)},{{{",".join(map(str, d[sig(b):sig(b)+32] or [0]))}}}}}' for n, cpu, b, d, ov in mods if ov is not None) + '};\n')
    print(len(files), 'files,', len(tab), 'chunks,', nt, 'of them Thumb')

if __name__ == '__main__': main()

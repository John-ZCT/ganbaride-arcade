// For the versions that are passed on: they hold none of the game's code. It is read from the player's own game file while the game runs, instead of being
// converted to C beforehand (recomp.py). One piece of 1 KB is taken apart at a time, when it is first needed, and kept; exec() then goes through it.
// Results and timing are the same as those of the converted code, instruction by instruction: "boot-test.exe selftest" compares the two for the whole game.
#include "hw.h"
#include "walk.h"
int interp(Cpu *C, u32 w);
enum { CH = 0x400 };

// Arithmetic: name(first operand x, second operand b), flags only when FL is set. k: carry of the second operand
#define LOGIC(e) d = e; if (FL) { C->n = d >> 31; C->z = !d; C->c = k; }
#define PLUS(p, q, in) u32 X = p, Y = q; u64 Q = (u64)X + Y + (in); d = Q; if (FL) { C->n = d >> 31; C->z = !d; C->c = Q >> 32; C->v = (~(X ^ Y) & (X ^ d)) >> 31; }
#define MINUS(p, q, in) u32 X = p, Y = q; u64 Q = (u64)Y + (in); d = X - (u32)Q; if (FL) { C->n = d >> 31; C->z = !d; C->c = X >= Q; C->v = ((X ^ Y) & (X ^ d)) >> 31; }
#define ARITH(F, f) F(0, f, 1, LOGIC(x & b)) F(1, f, 1, LOGIC(x ^ b)) F(2, f, 1, MINUS(x, b, 0)) F(3, f, 1, MINUS(b, x, 0)) F(4, f, 1, PLUS(x, b, 0)) F(5, f, 1, PLUS(x, b, C->c)) F(6, f, 1, MINUS(x, b, !C->c)) F(7, f, 1, MINUS(b, x, !C->c)) \
    F(8, f, 0, LOGIC(x & b)) F(9, f, 0, LOGIC(x ^ b)) F(10, f, 0, MINUS(x, b, 0)) F(11, f, 0, PLUS(x, b, 0)) F(12, f, 1, LOGIC(x | b)) F(13, f, 1, LOGIC(b)) F(14, f, 1, LOGIC(x & ~b)) F(15, f, 1, LOGIC(~b))
// The second operand: I = a number, R = a register, H = a register shifted by a number, Y = a register shifted by a register
#define OPER_I const u32 b = o->v, k = o->x > 1 ? C->c : o->x; (void)k;
#define OPER_R const u32 b = r[o->m], k = C->c; (void)k;
#define OPER_H u32 k = C->c; const u32 b = moved(r[o->m], o->t, o->s, &k); (void)k;
#define OPER_Y u32 k = C->c; const u32 b = turned(r[o->m], o->t, r[o->s] & 255, &k); (void)k;
static inline u32 turned(u32 m, u32 t, u32 n, u32 *k) { return t == 0 ? sh0(m, n, k) : t == 1 ? sh1(m, n, k) : t == 2 ? sh2(m, n, k) : sh3(m, n, k); }
static inline u32 moved(u32 m, u32 t, u32 n, u32 *k) {      // n = 1 to 32, 0 for a rotation through the carry
    if (t == 0) { *k = m >> (32 - n) & 1; return m << n; }
    if (n) return turned(m, t, n, k);
    const u32 v = *k << 31 | m >> 1; *k = m & 1; return v;
}
// Loads and stores: name, offset, whether the base register changes, what is done with address A
#define MEM(F) F(LDR, r[o->d] = v, u32 v = rdr32(C, A)) F(LDRB, r[o->d] = v, u32 v = rd8(C, A)) F(LDRH, r[o->d] = v, u32 v = rd16(C, A)) F(LDRSB, r[o->d] = v, u32 v = (s8)rd8(C, A)) F(LDRSH, r[o->d] = v, u32 v = (s16)rd16(C, A)) \
    F(STR, , wr32(C, A, r[o->d])) F(STRB, , wr8(C, A, r[o->d])) F(STRH, , wr16(C, A, r[o->d]))

#define OFFSET (o->t ? shifted(C, r[o->m], o) : r[o->m] << o->s)
#define N_I(N, f, W, E) A##N##f##0, A##N##f##1,
#define N_M(n, a, b) n##_I, n##_R, n##_IW, n##_RW,
enum { ARITH(N_I, I) ARITH(N_I, R) ARITH(N_I, H) ARITH(N_I, Y) MEM(N_M) LIT, LDRPC, LDM, LDMPC, STM, MUL, SMULL, UMULL, BF, BB, BOUT, BLF, BLB, BLOUT, BX, BLX, TADDPC, TMOVPC, TBL, TBLX, TBLPC, PCSET, SWI, SLOW, SLOWPC, BAD, END, WHEN };

typedef struct Op { u8 k, k2, d, n, m, s, t, x; u16 cost, to; u32 v; } Op;      // k: what to do; WHEN + condition, then k2 is what to do. cost: instructions since the last jump. to: place of the jump's target. v: number, address or the instruction itself

static inline u32 shifted(Cpu *C, u32 m, const Op *o) { u32 k = C->c; return moved(m, o->t, o->s, &k); }
static const Op *exec(Cpu *C, const Op *const first, const Op *o, u32 lo, int half) {
    #define L_I(N, f, W, E) &&A##N##f##0, &&A##N##f##1,
    #define L_M(n, a, b) &&n##_I, &&n##_R, &&n##_IW, &&n##_RW,
    static const void *const go[] = { ARITH(L_I, I) ARITH(L_I, R) ARITH(L_I, H) ARITH(L_I, Y) MEM(L_M) &&LIT, &&LDRPC, &&LDM, &&LDMPC, &&STM, &&MUL, &&SMULL, &&UMULL, &&BF, &&BB, &&BOUT, &&BLF, &&BLB, &&BLOUT, &&BX, &&BLX, &&TADDPC, &&TMOVPC, &&TBL, &&TBLX, &&TBLPC, &&PCSET, &&SWI, &&SLOW, &&SLOWPC, &&BAD, &&END,
        &&C0, &&C1, &&C2, &&C3, &&C4, &&C5, &&C6, &&C7, &&C8, &&C9, &&C10, &&C11, &&C12, &&C13 };
    u32 *const r = C->r;
    #define NEXT do { o++; goto *go[o->k]; } while (0)
    #define HERE (lo + ((u32)(o - first) << half))
    #define LEAVE(e) do { const u32 to_ = (e); C->cyc -= o->cost + 2; C->pc = to_; return o; } while (0)
    goto *go[o->k];
    #define D_I(N, f, W, E) A##N##f##0: { enum { FL = 0 }; u32 d; const u32 x = r[o->n]; OPER_##f (void)x; E if (W) r[o->d] = d; NEXT; } A##N##f##1: { enum { FL = 1 }; u32 d; const u32 x = r[o->n]; OPER_##f (void)x; E if (W) r[o->d] = d; NEXT; }
    ARITH(D_I, I) ARITH(D_I, R) ARITH(D_I, H) ARITH(D_I, Y)
    #define D_M(N, last, act) N##_I: { const u32 A = r[o->n] + o->v; act; last; NEXT; } N##_R: { const u32 f = OFFSET, A = r[o->n] + (o->x & 2 ? f : -f); act; last; NEXT; } \
        N##_IW: { const u32 B = r[o->n], O = B + o->v, A = o->x & 1 ? O : B; act; r[o->n] = O; last; NEXT; } N##_RW: { const u32 f = OFFSET, B = r[o->n], O = B + (o->x & 2 ? f : -f), A = o->x & 1 ? O : B; act; r[o->n] = O; last; NEXT; }
    MEM(D_M)
    LIT: r[o->d] = rdr32(C, o->v); NEXT;
    LDRPC: { const u32 B = r[o->n], O = B + o->v, v = rdr32(C, o->x & 1 ? O : B); if (o->x & 2) r[o->n] = O; LEAVE(v); }
    LDM: { const u32 B = r[o->n]; u32 A = (B + (s8)o->s) & ~3u; if (o->x) r[o->n] = B + (s8)o->t; for (u32 l = o->v; l; l &= l - 1, A += 4) r[__builtin_ctz(l)] = rd32(C, A); NEXT; }
    LDMPC: { const u32 B = r[o->n]; u32 A = (B + (s8)o->s) & ~3u; if (o->x) r[o->n] = B + (s8)o->t; for (u32 l = o->v; l; l &= l - 1, A += 4) r[__builtin_ctz(l)] = rd32(C, A); LEAVE(rd32(C, A)); }
    STM: { const u32 B = r[o->n]; u32 A = (B + (s8)o->s) & ~3u; for (u32 l = o->v; l; l &= l - 1, A += 4) wr32(C, A, r[__builtin_ctz(l)]); if (o->x) r[o->n] = B + (s8)o->t; NEXT; }
    MUL: { const u32 d = r[o->m] * r[o->s] + (o->x & 2 ? r[o->n] : 0); r[o->d] = d; if (o->x & 1) { C->n = d >> 31; C->z = !d; } NEXT; }
    SMULL: { const u64 q = (u64)((s64)(s32)r[o->m] * (s32)r[o->s]) + (o->x ? (u64)r[o->n] << 32 | r[o->d] : 0); r[o->d] = (u32)q; r[o->n] = q >> 32; NEXT; }
    UMULL: { const u64 q = (u64)r[o->m] * r[o->s] + (o->x ? (u64)r[o->n] << 32 | r[o->d] : 0); r[o->d] = (u32)q; r[o->n] = q >> 32; NEXT; }
    BLF: r[14] = HERE + 4; BF: C->cyc -= o->cost; o = first + o->to; goto *go[o->k];
    BLB: r[14] = HERE + 4; BB: C->cyc -= o->cost; if (C->cyc <= 0) { C->pc = o->v; return o; } o = first + o->to; goto *go[o->k];
    BLOUT: r[14] = HERE + 4; BOUT: C->cyc -= o->cost; C->pc = o->v; return o;
    BX: LEAVE(r[o->m]);
    BLX: { const u32 t = r[o->m]; r[14] = o->v; LEAVE(t); }
    TADDPC: LEAVE(o->v + r[o->m] | 1);
    TMOVPC: LEAVE(r[o->m] | 1);
    TBL: { const u32 t = r[14] + o->v | 1; r[14] = HERE + 2 | 1; LEAVE(t); }
    TBLX: { const u32 t = r[14] + o->v & ~3u; r[14] = HERE + 2 | 1; LEAVE(t); }
    TBLPC: r[14] = HERE + 2 | 1;
    PCSET: LEAVE(o->v);
    SWI: C->cyc -= o->cost + 2; C->pc = HERE + (1 << half) | (half == 1); swi(C, o->v); return o;
    SLOW: C->pc = HERE; if (!interp(C, o->v)) undef(C, HERE, o->v); NEXT;
    SLOWPC: C->pc = HERE; if (!interp(C, o->v)) undef(C, HERE, o->v); C->cyc -= o->cost + 2; return o;
    BAD: undef(C, HERE | (half == 1), o->v); return o;
    END: C->cyc -= o->cost + 1; C->pc = o->v; return o;
    #define IF(n, e) C##n: if (e) goto *go[o->k2]; NEXT;
    IF(0, C->z) IF(1, !C->z) IF(2, C->c) IF(3, !C->c) IF(4, C->n) IF(5, !C->n) IF(6, C->v) IF(7, !C->v) IF(8, C->c && !C->z) IF(9, !C->c || C->z) IF(10, C->n == C->v) IF(11, C->n != C->v) IF(12, !C->z && C->n == C->v) IF(13, C->z || C->n != C->v)
}

#define BIT(n) (w >> (n) & 1)
#define ARI(op, form, FL) (A0I0 + (form) * 32 + (op) * 2 + (FL))
#define MEMK(what, form) (LDR_I + (what) * 4 + (form))
typedef struct { u32 lo, hi, n; int used; } Place;              // the piece being taken apart; n: instructions since the last jump

static int jump(Place *p, Op *o, u32 t, u32 a, int half, int link) {      // a jump to a known address in the same kind of code
    p->used = 1; o->v = t | (half == 1);
    if (t < p->lo || t >= p->hi) return link ? BLOUT : BOUT;
    o->to = (t - (p->lo & -CH)) >> half; return t > a ? link ? BLF : BF : link ? BLB : BB;
}
static int leaves(Place *p, int k) { p->used = 1; return k; }

static int arm(Place *p, Op *o, u32 w, u32 a) {
    const u32 rn = w >> 16 & 15, rd = w >> 12 & 15, rs = w >> 8 & 15, rm = w & 15, top = w >> 25 & 7; const int FL = BIT(20);
    o->v = w; o->d = rd; o->n = rn; o->m = rm; o->s = rs;
    if (w >> 28 == 15) return top == 5 ? leaves(p, SLOWPC) : (w & 0x0d70f000) == 0x0550f000 ? SLOW : BAD;
    if ((w & 0x0ffffff0) == 0x012fff10) return leaves(p, rm == 15 ? SLOWPC : BX);
    if ((w & 0x0ffffff0) == 0x012fff30) { if (rm != 15) o->v = a + 4; return leaves(p, rm == 15 ? SLOWPC : BLX); }
    if ((w & 0x0fff0ff0) == 0x016f0f10 || (w & 0x0f900ff0) == 0x01000050 || (w & 0x0f900090) == 0x01000080 || (w & 0x0fb00ff0) == 0x01000090) return SLOW;
    if ((w & 0x0fc000f0) == 0x90) { if (rm == 15 || rs == 15 || BIT(21) && rd == 15) return SLOW; o->d = rn; o->n = rd; o->x = FL | BIT(21) << 1; return MUL; }
    if ((w & 0x0f8000f0) == 0x00800090) { if (rm == 15 || rs == 15 || FL) return SLOW; o->x = BIT(21); return BIT(22) ? SMULL : UMULL; }
    if (top == 0 && (w & 0x90) == 0x90) {                       // half words, signed, double words
        const u32 k = w >> 5 & 3; const int P = BIT(24), wb = BIT(21) || !P; if (!k) return BAD;
        if (!FL && k > 1) return rd & 1 || rd == 14 ? BAD : SLOW;
        if (FL && rd == 15) return leaves(p, SLOWPC);
        if (rn == 15 || rd == 15 || !BIT(22) && rm == 15) return SLOW;
        o->s = o->t = 0; o->x = P | BIT(23) << 1; if (BIT(22)) { const u32 f = rs << 4 | rm; o->v = BIT(23) ? f : -f; }
        return MEMK(FL ? k + 1 : 7, !BIT(22) + wb * 2);
    }
    const u32 t = w >> 5 & 3, n = w >> 7 & 31;
    if (top < 2) {
        const u32 op = w >> 21 & 15;
        if (op >= 8 && op <= 11 && !FL) {                        // status registers
            if ((w & 0x0fbf0fff) == 0x010f0000) return SLOW;
            if ((w & 0x0db0f000) == 0x0120f000 && (BIT(25) || !(w & 0xff0))) return BIT(22) ? SLOW : leaves(p, SLOWPC);
            return BAD;
        }
        if (rd == 15 && !(op >= 8 && op <= 11)) return leaves(p, SLOWPC);
        const int first = op != 13 && op != 15;
        if (BIT(25)) {
            const u32 q = rs * 2, v = q ? (w & 255) >> q | (w & 255) << (32 - q) : w & 255; o->v = v; o->x = q ? v >> 31 : 2;
            if (first && rn == 15) { if (FL || op != 4 && op != 2) { o->v = w; return SLOW; } o->v = op == 4 ? a + 8 + v : a + 8 - v; o->x = 2; return ARI(13, 0, 0); }
            return ARI(op, 0, FL);
        }
        if (first && rn == 15 || rm == 15 || BIT(4) && rs == 15) return SLOW;
        o->t = t; if (BIT(4)) return ARI(op, 3, FL);
        if (!t && !n) return ARI(op, 1, FL);
        o->s = n ? n : t == 3 ? 0 : 32; return ARI(op, 2, FL);
    }
    if (top < 4) {                                              // words and bytes
        if (top == 3 && BIT(4)) return BAD;
        const int P = BIT(24), U = BIT(23), wb = BIT(21) || !P; const u32 f = w & 0xfff;
        if (FL && rd == 15) { if (top == 3 || BIT(22) || rn == 15) return leaves(p, SLOWPC); o->v = U ? f : -f; o->x = P | wb << 1; return leaves(p, LDRPC); }
        if (FL && rn == 15 && top == 2 && !BIT(22) && !wb) { o->v = a + 8 + (U ? f : -f); return LIT; }
        if (rn == 15 || rd == 15 || top == 3 && rm == 15) return SLOW;
        o->x = P | U << 1; o->t = 0; if (top == 2) o->v = U ? f : -f; else { o->t = t; o->s = n ? n : t == 3 || !t ? 0 : 32; }
        return MEMK((FL ? 0 : 5) + BIT(22), (top == 3) + wb * 2);
    }
    if (top == 4) {
        const u32 l = w & 0xffff, z = __builtin_popcount(l) * 4; if (!l || rn == 15) return BAD;
        if (BIT(22) || !FL && l >> 15) return FL && l >> 15 ? leaves(p, SLOWPC) : SLOW;
        o->s = BIT(23) ? BIT(24) * 4 : -(int)z + !BIT(24) * 4; o->t = BIT(23) ? z : -(int)z; o->x = BIT(21); o->v = l & 0x7fff; return !FL ? STM : l >> 15 ? leaves(p, LDMPC) : LDM;
    }
    if (top == 5) return jump(p, o, a + 8 + ((s32)(w << 8) >> 6), a, 2, BIT(24));
    if (top == 7 && BIT(24)) { o->v = w >> 16 & 255; return leaves(p, SWI); }
    if (top == 7 && BIT(4) && rs == 15) return !FL && (rn == 7 && !rm && (w >> 5 & 7) == 4 || rn == 7 && rm == 8 && (w >> 5 & 7) == 2) ? leaves(p, SLOWPC) : SLOW;
    return BAD;
}

static int thumb(Place *p, Op *o, u32 w, u32 a) {
    const u32 d = w & 7, m = w >> 3 & 7, i3 = w >> 6 & 7, i5 = w >> 6 & 31, d8 = w >> 8 & 7, i8 = w & 255;
    o->v = w; o->d = o->n = d; o->m = m; o->x = 2;
    #define NUM(op, D, N, V, FL) return o->d = D, o->n = N, o->v = V, ARI(op, 0, FL)
    #define AT(what, D, N, V) return o->d = D, o->n = N, o->v = V, MEMK(what, 0)
    switch (w >> 13) {
    case 0:
        if (w >> 11 == 3) { o->n = m; if (BIT(10)) NUM(BIT(9) ? 2 : 4, d, m, i3, 1); o->m = i3; return ARI(BIT(9) ? 2 : 4, 1, 1); }
        o->t = w >> 11; o->s = i5 ? i5 : 32; return ARI(13, !o->t && !i5 ? 1 : 2, 1);
    case 1: { static const u8 op[4] = {13, 10, 4, 2}; NUM(op[w >> 11 & 3], d8, d8, i8, 1); }
    case 2: break;
    case 3: AT((BIT(11) ? 0 : 5) + BIT(12), d, m, i5 * (BIT(12) ? 1 : 4));
    case 4: if (BIT(12)) AT(BIT(11) ? 0 : 5, d8, 13, i8 * 4); AT(BIT(11) ? 2 : 7, d, m, i5 * 2);
    case 5:
        if (!BIT(12)) { if (BIT(11)) NUM(4, d8, 13, i8 * 4, 0); NUM(13, d8, d8, (a + 4 & ~3u) + i8 * 4, 0); }
        if (w >> 8 == 0xb0) NUM(BIT(7) ? 2 : 4, 13, 13, (w & 127) * 4, 0);
        if ((w >> 9 & 3) == 2) {
            const u32 l = w & 255, z = (__builtin_popcount(l) + BIT(8)) * 4; if (!z) return BAD;
            o->n = 13; o->x = 1; o->v = l; if (BIT(11)) { o->s = 0; o->t = z; return BIT(8) ? leaves(p, LDMPC) : LDM; }
            o->v |= BIT(8) << 14; o->s = o->t = -(int)z; return STM;
        }
        return BAD;
    case 6:
        if (!BIT(12)) { if (!i8) return BAD; o->n = d8; o->x = 1; o->v = i8; o->s = 0; o->t = __builtin_popcount(i8) * 4; return BIT(11) ? LDM : STM; }
        if ((w >> 8 & 15) == 15) { o->v = i8; return leaves(p, SWI); }
        if ((w >> 8 & 15) == 14) return BAD;
        return jump(p, o, a + 4 + (s8)i8 * 2, a, 1, 0);
    default:
        if (w >> 11 == 28) return jump(p, o, a + 4 + ((s32)(w << 21) >> 20), a, 1, 0);
        if (w >> 11 == 30) NUM(13, 14, 0, a + 4 + ((s32)(w << 21) >> 9), 0);
        o->v = (w & 2047) * 2; return leaves(p, w >> 11 == 31 ? TBL : TBLX);
    }
    if (w >> 10 == 16) {
        const u32 op = w >> 6 & 15;
        if (op == 2 || op == 3 || op == 4 || op == 7) { o->m = d; o->s = m; o->t = op == 7 ? 3 : op - 2; return ARI(13, 3, 1); }
        if (op == 13) { o->s = d; o->x = 1; return MUL; }
        if (op == 9) NUM(3, d, m, 0, 1);
        return ARI(op, 1, 1);                                   // the rest have the same numbers as in 32-bit code
    }
    if (w >> 10 == 17) {
        const u32 op = w >> 8 & 3, D = d | (w >> 4 & 8), M = w >> 3 & 15; o->d = o->n = D; o->m = M;
        if (op == 3) { if (BIT(7)) { if (M == 15) { o->v = a + 4; return leaves(p, TBLPC); } o->v = a + 2 | 1; return leaves(p, BLX); } o->v = a + 4; return leaves(p, M == 15 ? PCSET : BX); }
        if (op == 1) { if (D == 15) return BAD; if (M == 15) NUM(10, D, D, a + 4, 1); return ARI(10, 1, 1); }
        if (D == 15) { o->v = a + 4; if (M == 15) { o->v = (op ? 1 : 2) * (a + 4) | 1; return leaves(p, PCSET); } return leaves(p, op ? TMOVPC : TADDPC); }
        if (M == 15) NUM(op ? 13 : 4, D, D, a + 4, 0);
        return ARI(op ? 13 : 4, 1, 0);
    }
    if (w >> 11 == 9) { o->d = d8; o->v = (a + 4 & ~3u) + i8 * 4; return LIT; }
    static const u8 what[8] = {5, 7, 6, 3, 0, 2, 1, 4}; o->n = m; o->m = i3; o->s = o->t = 0; return MEMK(what[w >> 9 & 7], 1);
}

// Takes apart the code from lo to hi, which lies in one piece of 1 KB; src: where that piece begins
Op *walk_read(const u8 *src, u32 lo, u32 hi, int half) {
    Op *const all = calloc((CH >> half) + 1, sizeof(Op)); if (!all) { fprintf(stderr, "out of memory\n"); exit(1); } Place p = {lo, hi};
    for (u32 a = lo; a < hi; a += 1 << half) {
        Op *o = &all[(a & CH - 1) >> half]; const u32 at = a & CH - 1, w = half == 1 ? R16(src, at) : R32(src, at), c = half == 1 ? w >> 12 == 13 && (w >> 8 & 15) < 14 ? w >> 8 & 15 : 14 : w >> 28;
        p.n++; p.used = 0; const int k = half == 1 ? thumb(&p, o, w, a) : arm(&p, o, w, a);
        if (c < 14) o->k = WHEN + c, o->k2 = k; else o->k = k;
        o->cost = p.n; if (p.used) p.n = 0;
    }
    Op *e = &all[(hi - (lo & -CH)) >> half]; e->k = END; e->cost = p.n; e->v = hi | (half == 1); return all;
}
void walk_go(Cpu *C, const Op *all, int half) { exec(C, all, &all[(C->pc & CH - 1) >> half], C->pc & -CH, half); }

static Op *known[2][2][0x10000];                                // for each processor and kind of code. Place 0: the small area at 0x2120c40, which shares its KB with the large one after it
static void forget(u32 a, u32 b) { for (int h = 0; h < 2; h++) for (u32 i = a; i < b; i++) free(known[0][h][i]), known[0][h][i] = 0; }
// Goes on at C->pc. Returns 0 if that is no place with fixed code
int walk(Cpu *C) {
    const u32 pc = C->pc & ~1u; const int half = C->pc & 1 ? 1 : 2, seven = C->id == 7; u32 i = pc >> 10, lo = pc & -CH, hi = lo + CH;
    if (!seven && pc >= 0x2120c40 && pc < 0x21474c0) {          // the game loads its modules to these two areas in turn: other code when these 32 bytes differ
        const int g = pc >= 0x2120e60; static u8 sign[2][32]; const u8 *s = mainram + (g ? 0x120e60 : 0x120c70);
        if (memcmp(sign[g], s, 32)) {
            memcpy(sign[g], s, 32); LOG("other module at %08x (frame %u)\n", g ? 0x2120e60 : 0x2120c40, frame);
            if (g) forget(0x2120c00 >> 10, 0x2147800 >> 10); else forget(0, 1);
        }
        if (!g) i = 0, lo = 0x2120c40, hi = 0x2120e60; else if (lo < 0x2120e60) lo = 0x2120e60;
    } else if (!seven && !(pc >= 0x2000000 && pc < 0x20973e0) && !(pc >= 0x1ff8000 && pc < 0x1ff82a0)) return 0;
    Op **k = &known[seven][half - 1][i];
    if (!*k) { u8 b[CH]; for (u32 a = lo; a < hi; a += 4) R32(b, a & CH - 1) = rd32(C, a); *k = walk_read(b, lo, hi, half); }
    walk_go(C, *k, half); return 1;
}

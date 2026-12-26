// Runs ARM code one instruction at a time. Needed for module 7 (the game's cartridge check), which decrypts itself
// while running and so cannot be converted ahead of time. Also the reference for the converter test (selftest.c).
#include "cpu.h"
static u32 ror(u32 v, u32 n) { n &= 31; return n ? v >> n | v << (32 - n) : v; }
int cond(Cpu *C, u32 c) {
    int x;
    switch (c >> 1) {
    case 0: x = C->z; break; case 1: x = C->c; break; case 2: x = C->n; break; case 3: x = C->v; break;
    case 4: x = C->c && !C->z; break; case 5: x = C->n == C->v; break; case 6: x = !C->z && C->n == C->v; break;
    default: return 1;
    }
    return x ^ (c & 1);
}
static u32 shift(Cpu *C, u32 w, u32 *k) {           // operand 2, register forms
    u32 *r = C->r, t = w >> 5 & 3, m = r[w & 15]; *k = C->c;
    if (w & 0x10) {
        u32 n = r[w >> 8 & 15] & 255; if ((w & 15) == 15) m += 4;
        return t == 0 ? sh0(m, n, k) : t == 1 ? sh1(m, n, k) : t == 2 ? sh2(m, n, k) : sh3(m, n, k);
    }
    u32 n = w >> 7 & 31;
    if (n) return t == 0 ? sh0(m, n, k) : t == 1 ? sh1(m, n, k) : t == 2 ? sh2(m, n, k) : sh3(m, n, k);
    if (t == 0) return m;
    if (t == 1) return sh1(m, 32, k);
    if (t == 2) return sh2(m, 32, k);
    u32 v = C->c << 31 | m >> 1; *k = m & 1; return v;
}
// Executes w at C->pc. Returns 0 if the instruction is not handled.
int interp(Cpu *C, u32 w) {
    u32 *r = C->r, a = C->pc, next = a + 4, rn = w >> 16 & 15, rd = w >> 12 & 15, rs = w >> 8 & 15, rm = w & 15;
    r[15] = a + 8;
    #define BIT(n) (w >> (n) & 1)
    if (w >> 28 == 15) {
        if ((w >> 25 & 7) == 5) { r[14] = a + 4; C->pc = (a + 8 + ((s32)(w << 8) >> 6) + BIT(24) * 2) | 1; return 1; }
        if ((w & 0x0d70f000) == 0x0550f000) { C->pc = next; return 1; }
        return 0;
    }
    if (!cond(C, w >> 28)) { C->pc = next; return 1; }
    switch (w >> 25 & 7) {
    case 0:
        if ((w & 0x90) == 0x90) {
            u32 op = w >> 5 & 3;
            if (!op) {
                if ((w & 0x0fc00000) == 0) { u32 d = r[rm] * r[rs] + (BIT(21) ? r[rd] : 0); r[rn] = d; if (BIT(20)) { C->n = d >> 31; C->z = !d; } break; }
                if ((w & 0x0f800000) == 0x00800000) {
                    u64 q = BIT(22) ? (u64)((s64)(s32)r[rm] * (s32)r[rs]) : (u64)r[rm] * r[rs];
                    if (BIT(21)) q += (u64)r[rn] << 32 | r[rd];
                    r[rd] = q; r[rn] = q >> 32; if (BIT(20)) { C->n = q >> 63; C->z = !q; } break;
                }
                if ((w & 0x0fb00ff0) == 0x01000090) { u32 A = r[rn], o = r[rm]; if (BIT(22)) { u32 v = rd8(C, A); wr8(C, A, o); r[rd] = v; } else { u32 v = rdr32(C, A); wr32(C, A, o); r[rd] = v; } break; }
                return 0;
            }
            u32 off = BIT(22) ? rs << 4 | rm : r[rm], O = BIT(23) ? r[rn] + off : r[rn] - off, A = BIT(24) ? O : r[rn]; int wb = BIT(21) || !BIT(24);
            if (BIT(20)) { u32 v = op == 1 ? rd16(C, A) : op == 2 ? (u32)(s8)rd8(C, A) : (u32)(s16)rd16(C, A); if (wb) r[rn] = O; if (rd == 15) next = v; else r[rd] = v; }
            else if (op == 1) { wr16(C, A, r[rd] + (rd == 15 ? 4 : 0)); if (wb) r[rn] = O; }
            else if (rd & 1 || rd == 14) return 0;
            else if (op == 2) { u32 v = rd32(C, A), v2 = rd32(C, A + 4); if (wb) r[rn] = O; r[rd] = v; r[rd + 1] = v2; }
            else { wr32(C, A, r[rd]); wr32(C, A + 4, r[rd + 1]); if (wb) r[rn] = O; }
            break;
        }
        if ((w & 0x0f900000) == 0x01000000) {       // miscellaneous
            u32 o = w >> 21 & 3;
            if ((w & 0x0ffffff0) == 0x012fff10) { next = r[rm]; break; }
            if ((w & 0x0ffffff0) == 0x012fff30) { u32 t = r[rm]; r[14] = a + 4; next = t; break; }
            if ((w & 0x0fff0ff0) == 0x016f0f10) { r[rd] = r[rm] ? __builtin_clz(r[rm]) : 32; break; }
            if ((w & 0xff0) == 0x50) { s64 x = (s32)r[rn]; if (o & 2) x = (s32)qsat(C, 2 * x); r[rd] = qsat(C, o & 1 ? (s64)(s32)r[rm] - x : (s64)(s32)r[rm] + x); break; }
            if ((w & 0x90) == 0x80) {
                s32 y = BIT(6) ? (s32)r[rs] >> 16 : (s16)r[rs], x = BIT(5) ? (s32)r[rm] >> 16 : (s16)r[rm];
                if (o == 0) r[rn] = addq(C, x * y, r[rd]);
                else if (o == 3) r[rn] = x * y;
                else if (o == 2) { u64 q = ((u64)r[rn] << 32 | r[rd]) + (s64)x * y; r[rd] = q; r[rn] = q >> 32; }
                else { u32 p = ((s64)(s32)r[rm] * y) >> 16; r[rn] = BIT(5) ? p : addq(C, p, r[rd]); }
                break;
            }
            if ((w & 0x0fbf0fff) == 0x010f0000) { r[rd] = BIT(22) ? C->spsr : get_cpsr(C); break; }
            if ((w & 0x0db0fff0) != 0x0120f000) return 0;
        }
    case 1: {
        u32 k = C->c, b, o = w >> 21 & 15, S = BIT(20), x = r[rn] + (rn == 15 && !BIT(25) && BIT(4) ? 4 : 0), d; u64 q;
        if (BIT(25)) { u32 n = rs * 2; b = ror(w & 255, n); if (n) k = b >> 31; } else b = shift(C, w, &k);
        if (o >= 8 && o <= 11 && !S) {              // MSR
            if ((w & 0x0db0f000) != 0x0120f000) return 0;
            u32 m = (BIT(16) * 0xff) | (BIT(17) * 0xff00) | (BIT(18) * 0xff0000) | (u32)BIT(19) * 0xff000000;
            if (BIT(22)) C->spsr = (C->spsr & ~m) | (b & m); else set_cpsr(C, (get_cpsr(C) & ~m) | (b & m));
            break;
        }
        u32 cy = C->c, v = C->v;
        #define ADD(p, q_, c_) q = (u64)(p) + (q_) + (c_), d = q, k = q >> 32, v = (~((p) ^ (q_)) & ((p) ^ d)) >> 31
        switch (o) {
        case 0: case 8: d = x & b; break; case 1: case 9: d = x ^ b; break;
        case 2: case 10: ADD(x, ~b, 1); break; case 3: ADD(b, ~x, 1); break;
        case 4: case 11: ADD(x, b, 0); break; case 5: ADD(x, b, cy); break;
        case 6: ADD(x, ~b, cy); break; case 7: ADD(b, ~x, cy); break;
        case 12: d = x | b; break; case 13: d = b; break; case 14: d = x & ~b; break; default: d = ~b;
        }
        if (rd == 15 && (o < 8 || o > 11)) { if (S) { ret_spsr(C); next = C->t ? d | 1 : d & ~3u; } else next = d; break; }
        if (S) { C->n = d >> 31; C->z = !d; C->c = k; C->v = v; }
        if (o < 8 || o > 11) r[rd] = d;
        break; }
    case 3: if (BIT(4)) return 0;
    case 2: {
        u32 k, off = BIT(25) ? shift(C, w, &k) : w & 0xfff, O = BIT(23) ? r[rn] + off : r[rn] - off, A = BIT(24) ? O : r[rn]; int wb = BIT(21) || !BIT(24);
        if (BIT(20)) { u32 v = BIT(22) ? rd8(C, A) : rdr32(C, A); if (wb) r[rn] = O; if (rd == 15) next = v; else r[rd] = v; }
        else { u32 v = r[rd] + (rd == 15 ? 4 : 0); if (BIT(22)) wr8(C, A, v); else wr32(C, A, v); if (wb) r[rn] = O; }
        break; }
    case 4: {
        u32 n = __builtin_popcount(w & 0xffff) * 4, B = r[rn], A = BIT(23) ? B + BIT(24) * 4 : B - n + !BIT(24) * 4, W = BIT(23) ? B + n : B - n;
        if (!n || rn == 15) return 0;
        int L = BIT(20), user = BIT(22) && !(L && BIT(15)); A &= ~3u;
        if (L && BIT(21)) r[rn] = W;
        for (int i = 0; i < 16; i++) if (BIT(i)) {
            u32 *p = user && i < 15 ? usr(C, i) : &r[i];
            if (!L) wr32(C, A, i == 15 ? a + 12 : *p); else if (i == 15) next = rd32(C, A); else *p = rd32(C, A);
            A += 4;
        }
        if (L && BIT(15) && BIT(22)) { ret_spsr(C); next = C->t ? next | 1 : next & ~3u; }
        if (!L && BIT(21)) r[rn] = W;
        break; }
    case 5: next = a + 8 + ((s32)(w << 8) >> 6); if (BIT(24)) r[14] = a + 4; break;
    case 7:
        if (BIT(24)) { C->pc = next; swi(C, w >> 16 & 255); return 1; }
        if (!BIT(4) || rs != 15) return 0;
        if (BIT(20)) { u32 v = cp15_rd(C, rn, rm, w >> 5 & 7); if (rd < 15) r[rd] = v; }
        else if ((rn == 7 && rm == 0 && (w >> 5 & 7) == 4) || (rn == 7 && rm == 8 && (w >> 5 & 7) == 2)) C->halt = 1;
        else if (rn == 1 || rn == 9) cp15_wr(C, rn, rm, w >> 5 & 7, r[rd]);
        break;
    default: return 0;
    }
    C->pc = next; return 1;
}

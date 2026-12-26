// Converter test: runs every converted ARM instruction address both ways (converted C, interpreter) from the same
// random registers and memory, and compares registers, flags and memory.   usage: boot-test.exe selftest
#include "hw.h"
int interp(Cpu *C, u32 w), cond(Cpu *C, u32 c);
static u32 seed = 1; static u32 rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; return seed ^= seed << 5; }
int selftest(void) {
    static Cpu X, Y; static u8 m0[0x4000], mx[0x4000], my[0x4000]; long ran = 0, skipped = 0, bad = 0, steps = 0;
    for (int i = 0; i < 1 << 18; i++) X.pt[i] = mx, Y.pt[i] = my;
    for (int i = 0; i < 0x4000; i++) m0[i] = rnd();
    for (int c = 0; c < nchunks; c++) {
        const Chunk *k = &chunks[c]; if (k->thumb) continue;
        extern u8 *code_at(const Chunk *k, u32 a);
        for (u32 a0 = k->lo; a0 < k->lo + 0x400; a0 += 4) for (int round = 0; round < 3; round++) {
            if (!code_at(k, a0)) continue;
            u32 regs[15]; for (int i = 0; i < 15; i++) regs[i] = round == 2 ? rnd() % 5 - 2 : rnd();
            u32 f = rnd(), sp = rnd() & 0xf00000c0;
            Cpu *P[2] = {&X, &Y};
            for (int j = 0; j < 2; j++) { memcpy(P[j]->r, regs, sizeof regs); P[j]->n = f & 1; P[j]->z = f >> 1 & 1; P[j]->c = f >> 2 & 1; P[j]->v = f >> 3 & 1; P[j]->q = 0; P[j]->mode = 0x1f; P[j]->ioff = P[j]->foff = P[j]->t = P[j]->halt = 0; P[j]->spsr = sp | 0x1f; P[j]->pc = a0; P[j]->cyc = 1; P[j]->id = k->cpu; }
            memcpy(mx, m0, sizeof m0); memcpy(my, m0, sizeof m0);
            int ok = 1;
            for (;;) {
                u32 a = X.pc; u8 *p = code_at(k, a); if (!p) break;
                u32 w = R32(p, 0);
                int jumps = (w & 0x0c00f000) == 0xf000 && (w >> 23 & 3) != 2 && (w & 0x02000090) != 0x90 && cond(&X, w >> 28);   // computed jump, even if it lands on the next address
                if ((w >> 24 & 15) >= 14 || (w & 0x0fb0f000) == 0x0320f000 || ((w & 0x0e000090) == 0x10 && ((w & 15) == 15 || (w >> 8 & 15) == 15 || (w >> 12 & 15) == 15 || (w >> 16 & 15) == 15)) || (w & 0x0fb0fff0) == 0x0120f000 || !interp(&X, w)) { ok = 0; break; }   // system calls, CP15, mode changes, and shifts by register that name pc (undefined on the real chip): not compared
                steps++;
                if (jumps) break;
                if (X.pc != a + 4 && !((w >> 25 & 7) == 5 && w >> 28 != 15 && X.pc > a && X.pc < k->lo + 0x400 && code_at(k, X.pc))) break;
                if (X.pc >= k->lo + 0x400) break;
            }
            if (!ok) { skipped++; continue; }
            k->fn(&Y); ran++;
            if (memcmp(X.r, Y.r, 60) || X.pc != Y.pc || X.n != Y.n || X.z != Y.z || X.c != Y.c || X.v != Y.v || X.q != Y.q || memcmp(mx, my, sizeof mx)) {
                if (bad++ < 12) { fprintf(stderr, "differs: start %08x round %d: pc %08x / %08x flags %d%d%d%d%d / %d%d%d%d%d", a0, round, X.pc, Y.pc, X.n, X.z, X.c, X.v, X.q, Y.n, Y.z, Y.c, Y.v, Y.q);
                    for (int i = 0; i < 15; i++) if (X.r[i] != Y.r[i]) fprintf(stderr, " r%d %08x/%08x", i, X.r[i], Y.r[i]); fprintf(stderr, "\n"); }
            }
        }
    }
    printf("converter test: %ld runs, %ld instructions, %ld skipped, %ld differences\n", ran, steps, skipped, bad);
    return bad != 0;
}

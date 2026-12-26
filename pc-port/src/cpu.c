// Dispatcher, processor modes, interrupts and the DS BIOS calls
#include "hw.h"
#include "arcade.h"
#include "walk.h"
#include <math.h>
Cpu cpu9 = {.id = 9}, cpu7 = {.id = 7};
#ifdef WALK                                          // a version without converted code
#define walking 1
#else
int walking;                                         // tests: 1 = run like that version
static Fn tab9[2][0x10000], tab7[2][0x10000], tabov[8][2][164];
#define OVLO 0x2120c00u
static int curov[2] = {-1, -1};
#endif

static int bankof(u32 m) { switch (m) { case 0x11: return 1; case 0x12: return 2; case 0x13: return 3; case 0x17: return 4; case 0x1b: return 5; } return 0; }
u32 *usr(Cpu *C, int i) { return i > 12 && bankof(C->mode) ? &C->bank[0][i - 13] : &C->r[i]; }
u32 get_cpsr(Cpu *C) { return C->n << 31 | C->z << 30 | C->c << 29 | C->v << 28 | C->q << 27 | C->ioff << 7 | C->foff << 6 | C->mode; }
void set_cpsr(Cpu *C, u32 v) {
    C->n = v >> 31; C->z = v >> 30 & 1; C->c = v >> 29 & 1; C->v = v >> 28 & 1; C->q = v >> 27 & 1; C->ioff = v >> 7 & 1; C->foff = v >> 6 & 1;
    int o = bankof(C->mode), n = bankof(v & 31); C->mode = v & 31;
    if (o != n) {
        C->bank[o][0] = C->r[13]; C->bank[o][1] = C->r[14]; C->bank[o][2] = C->spsr;
        C->r[13] = C->bank[n][0]; C->r[14] = C->bank[n][1]; C->spsr = C->bank[n][2];
    }
}
void ret_spsr(Cpu *C) { u32 s = C->spsr; C->t = s >> 5 & 1; set_cpsr(C, s); }

static u32 dtcm = 0x027e0000;
u32 cp15_rd(Cpu *C, int n, int m, int o) {
    if (n == 0) return o == 1 ? 0x0f0d2112 : 0x41059461;
    if (n == 9 && m == 1) return o ? 0x20 : dtcm | 0xa;
    if (n == 1) return 0x5707d;
    return 0;
}
void cp15_wr(Cpu *C, int n, int m, int o, u32 v) {
    if (n == 9 && m == 1 && o == 0 && (v & ~0xfffu) != dtcm) { fprintf(stderr, "DTCM moved to %08x: not supported\n", v); exit(1); }
}

void (*on_stop)(void);                                // selftest.c
static void die(Cpu *C) {
    if (on_stop) on_stop();
    fprintf(stderr, "ARM%d frame %u line %d lr=%08x sp=%08x\n", C->id, frame, vcount, C->r[14], C->r[13]);
    for (int i = 0; i < 13; i++) fprintf(stderr, "r%d=%08x%c", i, C->r[i], i % 6 == 5 ? '\n' : ' ');
    fprintf(stderr, "\n");
    if (verbose) { FILE *f = fopen("obj/mainram.bin", "wb"); if (f) { fwrite(mainram, 1, sizeof mainram, f); fclose(f); } for (int i = 0; i < 48; i++) fprintf(stderr, "%08x%c", rd32(C, C->r[13] + i * 4), i % 8 == 7 ? '\n' : ' '); }
    exit(3);
}
void undef(Cpu *C, u32 a, u32 op) { fprintf(stderr, "stopped at %08x: no code for %08x\n", a, op); die(C); }

static void take_irq(Cpu *C) {                       // what the BIOS does around the game's handler
    u32 cpsr = get_cpsr(C) | (C->pc & 1) << 5, lr = (C->pc & ~1u) + 4;
    set_cpsr(C, (cpsr & ~0x3fu) | 0x92); C->spsr = cpsr;
    u32 s = C->r[13] -= 24;
    for (int i = 0; i < 4; i++) wr32(C, s + i * 4, C->r[i]);
    wr32(C, s + 16, C->r[12]); wr32(C, s + 20, lr);
    C->r[0] = 0x04000000; C->r[14] = 0xffff0274;
    C->pc = C->id == 9 ? rd32(C, dtcm + 0x3ffc) : rd32(C, 0x0380fffc);
}
static void end_irq(Cpu *C) {
    u32 s = C->r[13];
    for (int i = 0; i < 4; i++) C->r[i] = rd32(C, s + i * 4);
    C->r[12] = rd32(C, s + 16); u32 lr = rd32(C, s + 20); C->r[13] = s + 24; C->r[14] = lr;
    ret_spsr(C); C->pc = (lr - 4) | C->t;
}
void irq(Cpu *C, int n) { C->iff |= 1u << n; }

#ifndef WALK
static Fn ovfind(u32 pc) {
    int g = pc >= 0x2120e60; static const u8 first[3] = {0, 3, 7};
    u8 *m = mainram + ((g ? 0x2120e60 : 0x2120c40) & 0x3fffff);
    if (curov[g] < 0 || memcmp(m + overlays[curov[g]].off, overlays[curov[g]].sig, 32)) {
        curov[g] = -1;
        for (int i = first[g]; i < first[g + 1]; i++) if (!memcmp(m + overlays[i].off, overlays[i].sig, 32)) curov[g] = i;
        LOG("overlay %d active (frame %u)\n", curov[g], frame);
        if (curov[g] < 0) return 0;
    }
    return tabov[curov[g]][pc & 1][(pc - OVLO) >> 10];
}
#endif
int interp(Cpu *C, u32 w);
static void step(Cpu *C) {                           // code that only exists at run time
    static u8 seen[0x3000]; if (!seen[C->pc >> 12 & 0x2fff]) { seen[C->pc >> 12 & 0x2fff] = 1; LOG("interpreting at %08x (frame %u)\n", C->pc, frame); }
    u32 lo = C->pc & ~0xfffu;
    do { u32 w = rd32(C, C->pc); if (!interp(C, w)) undef(C, C->pc, w); C->cyc--; }
    while (C->cyc > 0 && !C->halt && !(C->pc & 1) && (C->pc & ~0xfffu) == lo && !((C->ie & C->iff) && C->ime && !C->ioff));
}
void run(Cpu *C, int budget) {
    C->cyc += budget; C->budget = C->cyc > 0 ? C->cyc : 0; C->synced = 0;
    while (C->cyc > 0) {
        if (C->halt) { if (C->ie & C->iff) C->halt = 0; else { C->cyc = 0; break; } }
        if ((C->ie & C->iff) && C->ime && !C->ioff) take_irq(C);
        u32 pc = C->pc; Fn f = 0;
        if (pc >= 0xffff0000) { end_irq(C); continue; }
        if (pc == 0x203b21c && zh_on && C->id == 9 && zh_glyph(C)) continue;
        if (arcade && C->id == 9 && arcade_hook(C)) continue;
        if (walking && pc < 0x4000000 && walk(C)) continue;
        #ifndef WALK
        if (!walking && pc < 0x4000000) {
            if (C->id == 7) f = tab7[pc & 1][pc >> 10];
            else f = pc >= 0x2120c40 && pc < 0x21474c0 ? ovfind(pc) : (pc >= 0x21474c0 && pc < 0x2149000) || (pc >= 0x1ff82a0 && pc < 0x2000000) ? 0 : tab9[pc & 1][pc >> 10];   // module 7, and code the game copies into fast memory, only exist at run time
        }
        #endif
        if (!f && C->id == 9 && ((pc >= 0x2120c40 && pc < 0x2400000) || (pc >= 0x1ff82a0 && pc < 0x2000000)) && !(pc & 1)) { step(C); continue; }
        if (!f) { fprintf(stderr, "stopped: no converted code at %08x%s\n", pc, pc & 1 ? " (Thumb: add this address to thumb.txt)" : ""); die(C); }
        f(C);
    }
}
void cpu_init(void) {
    #ifndef WALK
    for (int i = 0; i < nchunks; i++) {
        const Chunk *k = &chunks[i];
        if (k->ov >= 0) tabov[k->ov][k->thumb][(k->lo - OVLO) >> 10] = k->fn;
        else if (k->cpu == 7) tab7[k->thumb][k->lo >> 10] = k->fn;
        else tab9[k->thumb][k->lo >> 10] = k->fn;
    }
    #endif
    cpu9.mode = cpu7.mode = 0x13; cpu9.ioff = cpu7.ioff = 1;
}

static u16 crc16(Cpu *C, u32 c, u32 a, u32 n) {
    while (n--) { c ^= rd8(C, a++); for (int i = 0; i < 8; i++) c = c & 1 ? c >> 1 ^ 0xa001 : c >> 1; }
    return c;
}
void swi(Cpu *C, u32 n) {
    if (on_stop) return;
    u32 *r = C->r, a, d, k;
    switch (n) {
    case 3: if ((s32)r[0] > 0) C->cyc -= (r[0] > 250000 ? 250000 : r[0]) * 4; r[0] = 0; return;   // 4 clocks a turn
    case 4: case 5: {                                // IntrWait, VBlankIntrWait
        if (n == 5) { r[0] = 1; r[1] = 1; }
        u32 f = C->id == 9 ? dtcm + 0x3ff8 : 0x0380fff8, v = rd32(C, f);
        if (r[0]) { wr32(C, f, v & ~r[1]); r[0] = 0; v = 0; }
        if (v & r[1]) { wr32(C, f, v & ~r[1]); return; }
        C->ime = 1; C->halt = 1; C->pc -= C->pc & 1 ? 2 : 4; return; }
    case 6: C->halt = 1; return;
    case 7: C->halt = 1; return;
    case 8: R16(io7, 0x504) = r[0] ? 0x200 : 0; return;
    case 9: { s32 x = r[0], y = r[1]; if (!y) return; s32 q = x == INT32_MIN && y == -1 ? x : x / y; r[0] = q; r[1] = x - q * y; r[3] = q < 0 ? -q : q; return; }
    case 0xb: case 0xc: {
        a = r[0]; d = r[1]; k = r[2] & 0x1fffff; int w = n == 0xc || r[2] >> 26 & 1, fix = r[2] >> 24 & 1;
        for (; k--; d += w ? 4 : 2) { if (w) wr32(C, d, rd32(C, a)); else wr16(C, d, rd16(C, a)); if (!fix) a += w ? 4 : 2; }
        return; }
    case 0xd: r[0] = (u32)sqrt((double)r[0]); return;
    case 0xe: r[0] = crc16(C, r[0] & 0xffff, r[1], r[2]); return;
    case 0xf: r[0] = 0; return;
    case 0x11: case 0x12: {                          // LZ77
        a = r[0]; d = r[1]; u32 end = d + (rd32(C, a) >> 8); a += 4; u32 hold = 0;
        #define PUT(x) do { u32 b_ = (x); if (n == 0x11) wr8(C, d, b_); else if (d & 1) wr16(C, d - 1, hold | b_ << 8); else hold = b_; d++; } while (0)
        while (d < end) { u32 f = rd8(C, a++);
            for (int i = 0; i < 8 && d < end; i++, f <<= 1) {
                if (!(f & 0x80)) { PUT(rd8(C, a)); a++; continue; }
                u32 x = rd8(C, a++), y = rd8(C, a++), o = ((x & 15) << 8 | y) + 1;
                for (u32 l = (x >> 4) + 3; l-- && d < end;) { u32 s = d - o; PUT(n == 0x12 && (d & 1) && s == d - 1 ? hold : rd8(C, s)); }
            } }
        return; }
    case 0x1a: r[0] = (u32)lround(sin(r[0] * M_PI / 128) * 32768) & 0xffff; return;
    case 0x1b: r[0] = (u32)lround((exp2(r[0] / 768.0) - 1) * 65536) & 0xffff; return;
    case 0x1c: {                                     // volume table: 0..723 = -72.3 dB..0 dB, with the divider folded in
        int x = (int)r[0] - 723; double g = 127 * pow(10, x / 200.0);
        r[0] = (u32)lround(g * (x < -240 ? 16 : x < -120 ? 4 : x < -60 ? 2 : 1)); if (r[0] > 127) r[0] = 127; return; }
    }
    fprintf(stderr, "BIOS call %02x is not written yet, pc=%08x\n", n, C->pc); die(C);
}

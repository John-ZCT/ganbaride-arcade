// Memory map, I/O registers, timers, DMA, processor link, cartridge, touch, clock
#include "hw.h"
#include "arcade.h"
#include <time.h>
#include <stddef.h>
u8 mainram[0x400000], pal[0x4000], oam[0x4000], vram[0xa4000], io9[0x1080], io7[0x1080];
static u8 itcm[0x8000], dtcm[0x4000], swram[0x8000], wram7[0x10000], fw[0x40000], save[0x80000];
u8 *rom; u32 romsize; int vcount, verbose; u32 frame; u16 keys; int touch_x, touch_y, touching;
static const char *savefile; static int savedirty; u8 *const kept = save + 0x7f000;
static Cpu *const CP[2] = {&cpu9, &cpu7};
#define IO(C) ((C)->id == 9 ? io9 : io7)
#define IX(C) ((C)->id == 9 ? 0 : 1)

// ---- memory map ----
static void map(Cpu *C, u32 a, u32 end, u8 *m, u32 size) { for (u32 o = 0; a < end; a += 0x4000, o += 0x4000) C->pt[a >> 14] = m ? m + o % size : 0; }
static const u32 VB[9] = {0, 0x20000, 0x40000, 0x60000, 0x80000, 0x90000, 0x94000, 0x98000, 0xa0000};
static const u32 VS[9] = {0x20000, 0x20000, 0x20000, 0x20000, 0x10000, 0x4000, 0x4000, 0x8000, 0x4000};
u8 *bgA[32], *bgB[8], *objA[16], *objB[8], *extpal[2][4], *objpal[2], *texmem[4], *texpal[6];
static void pages(u8 **p, int n, int at, u8 *m, u32 size) { for (u32 i = 0; i < size >> 14; i++) if (at + (int)i < n) p[at + i] = m + (i << 14); }
static void map_vram(void) {
    memset(bgA, 0, sizeof bgA); memset(bgB, 0, sizeof bgB); memset(objA, 0, sizeof objA); memset(objB, 0, sizeof objB);
    memset(extpal, 0, sizeof extpal); memset(objpal, 0, sizeof objpal); memset(texmem, 0, sizeof texmem); memset(texpal, 0, sizeof texpal);
    map(&cpu9, 0x06000000, 0x07000000, 0, 1); map(&cpu7, 0x06000000, 0x07000000, 0, 1);
    u32 stat = 0;
    for (int b = 0; b < 9; b++) {
        u8 c = io9[0x240 + b + (b > 6)], *m = vram + VB[b]; int mst = c & 7, o = c >> 3 & 3; u32 s = VS[b], fg = (o & 1) + (o >> 1) * 4;
        if (!(c & 0x80)) continue;
        if (b < 2) mst &= 3;
        if (mst == 0) { map(&cpu9, 0x06800000 + VB[b], 0x06800000 + VB[b] + s, m, s); continue; }
        switch (b) {
        case 0: case 1: case 2: case 3:
            if (mst == 1) pages(bgA, 32, o * 8, m, s);
            else if (mst == 2 && b < 2) pages(objA, 16, (o & 1) * 8, m, s);
            else if (mst == 2) { stat |= 1u << (b - 2); map(&cpu7, 0x06000000 + (o & 1) * 0x20000, 0x06020000 + (o & 1) * 0x20000, m, s); }
            else if (mst == 3) texmem[o] = m;
            else if (mst == 4) pages(b == 2 ? bgB : objB, 8, 0, m, s);
            break;
        case 4: if (mst == 1) pages(bgA, 32, 0, m, s); else if (mst == 2) pages(objA, 16, 0, m, s); else if (mst == 3) pages(texpal, 6, 0, m, s);
            else if (mst == 4) for (int i = 0; i < 4; i++) extpal[0][i] = m + i * 0x2000; break;
        case 5: case 6: if (mst == 1) { pages(bgA, 32, fg, m, s); pages(bgA, 32, fg + 2, m, s); } else if (mst == 2) { pages(objA, 16, fg, m, s); pages(objA, 16, fg + 2, m, s); }
            else if (mst == 3) pages(texpal, 6, fg, m, s); else if (mst == 4) { extpal[0][(o & 1) * 2] = m; extpal[0][(o & 1) * 2 + 1] = m + 0x2000; }
            else if (mst == 5) objpal[0] = m; break;
        case 7: if (mst == 1) { pages(bgB, 8, 0, m, s); pages(bgB, 8, 4, m, s); } else if (mst == 2) for (int i = 0; i < 4; i++) extpal[1][i] = m + i * 0x2000; break;
        case 8: if (mst == 1) { for (int i = 2; i < 8; i += 4) { pages(bgB, 8, i, m, s); pages(bgB, 8, i + 1, m, s); } }
            else if (mst == 2) for (int i = 0; i < 8; i++) objB[i] = m; else if (mst == 3) objpal[1] = m; break;
        }
    }
    io7[0x240] = stat;
    for (int i = 0; i < 512; i++) {     // each engine's area repeats through its 2 MB window
        cpu9.pt[(0x06000000 >> 14) + i % 128] = bgA[i % 32]; cpu9.pt[(0x06200000 >> 14) + i % 128] = bgB[i % 8];
        cpu9.pt[(0x06400000 >> 14) + i % 128] = objA[i % 16]; cpu9.pt[(0x06600000 >> 14) + i % 128] = objB[i % 8];
    }
}
static void map_wram(void) {
    int m = io9[0x247] & 3; io7[0x241] = m;
    map(&cpu9, 0x03000000, 0x04000000, m == 3 ? 0 : m == 1 ? swram + 0x4000 : swram, m == 0 ? 0x8000 : 0x4000);
    map(&cpu7, 0x03000000, 0x03800000, m == 0 ? wram7 : m == 2 ? swram + 0x4000 : swram, m == 0 ? 0x10000 : m == 3 ? 0x8000 : 0x4000);
}

// ---- timers ----
static struct { u32 reload, cnt; } tm[2][4];       // cnt counts bus clocks * 1, scaled by the prescaler shift
static void timers(Cpu *C, u32 clocks) {
    int x = IX(C); u8 *io = IO(C); u32 carry = 0;
    for (int i = 0; i < 4; i++) {
        u16 c = R16(io, 0x102 + i * 4); static const u8 sh[4] = {0, 6, 8, 10};
        u32 over = 0;
        if (c & 0x80) {
            int s = i && c & 4 ? 0 : sh[c & 3]; u64 v = (u64)tm[x][i].cnt + (i && c & 4 ? carry : clocks), top = 0x10000ull << s;
            while (v >= top) { v -= top - ((u64)tm[x][i].reload << s); over++; }
            tm[x][i].cnt = v;
            if (over && c & 0x40) irq(C, 3 + i);
        }
        carry = over;
    }
}
#define SLICES 4
#define LINECLK 2130
static u32 clk_of(Cpu *C, u32 instr) { return C->id == 9 ? instr / 2 : instr; }
static void sync_timers(Cpu *C) {                  // bring the timers up to this point inside a slice
    u32 now = clk_of(C, C->budget - (C->cyc > 0 ? C->cyc : 0)); if (now > LINECLK / SLICES) now = LINECLK / SLICES;
    if (now > C->synced) { timers(C, now - C->synced); C->synced = now; }
}

// ---- DMA ----
static struct { u32 src, dst, cnt; } dm[2][4];
static void dma_run(Cpu *C, int i) {
    u8 *io = IO(C); int x = IX(C); u16 h = R16(io, 0xba + i * 12); int w = h >> 10 & 1; u32 n = dm[x][i].cnt, st = w ? 4 : 2;
    int sm = h >> 7 & 3, dm_ = h >> 5 & 3; s32 ds = sm == 0 ? st : sm == 1 ? -st : 0, dd = dm_ == 1 ? -st : dm_ == 2 ? 0 : st;
    u32 s = dm[x][i].src, d = dm[x][i].dst;
    while (n--) { if (w) wr32(C, d, rd32(C, s)); else wr16(C, d, rd16(C, s)); s += ds; d += dd; }
    dm[x][i].src = s; dm[x][i].dst = d;
    if (h & 0x200 && (C->id == 9 ? (h >> 11 & 7) % 7 : h >> 12 & 3)) {
        if (dm_ == 3) dm[x][i].dst = R32(io, 0xb4 + i * 12);
    } else R16(io, 0xba + i * 12) &= 0x7fff;
    if (h & 0x4000) irq(C, 8 + i);
}
static int dma_mode(Cpu *C, int i) { u16 h = R16(IO(C), 0xba + i * 12); return h & 0x8000 ? (C->id == 9 ? h >> 11 & 7 : h >> 12 & 3) : -1; }
void dma_event(Cpu *C, int mode) { for (int i = 0; i < 4; i++) if (dma_mode(C, i) == mode) dma_run(C, i); }
static void dma_ctl(Cpu *C, int i, u16 old) {
    u8 *io = IO(C); int x = IX(C); u16 h = R16(io, 0xba + i * 12);
    if (!(h & 0x8000) || old & 0x8000) return;
    dm[x][i].src = R32(io, 0xb0 + i * 12) & 0x0fffffff; dm[x][i].dst = R32(io, 0xb4 + i * 12) & 0x0fffffff;
    u32 n = C->id == 9 ? R32(io, 0xb8 + i * 12) & 0x1fffff : R16(io, 0xb8 + i * 12) & (i == 3 ? 0xffff : 0x3fff);
    dm[x][i].cnt = n ? n : C->id == 9 ? 0x200000 : i == 3 ? 0x10000 : 0x4000;
    int m = dma_mode(C, i);
    if (m == 0 || (C->id == 9 && m == 7)) dma_run(C, i);       // the 3D command queue here never fills up
}

// ---- processor link ----
static struct { u32 q[16], last; int n, h; } fifo[2];          // [x] = words waiting for processor x
static void ipc_send(Cpu *C, u32 v) {
    int o = 1 - IX(C); u8 *io = IO(C); if (!(R16(io, 0x184) & 0x8000)) return;
    if (fifo[o].n == 16) { R16(io, 0x184) |= 0x4000; return; }
    fifo[o].q[(fifo[o].h + fifo[o].n++) & 15] = v;
    if (fifo[o].n == 1 && R16(IO(CP[o]), 0x184) & 0x400) irq(CP[o], 18);
}
static u32 ipc_recv(Cpu *C) {
    int x = IX(C); u8 *io = IO(C);
    if (!fifo[x].n) { R16(io, 0x184) |= 0x4000; return fifo[x].last; }
    u32 v = fifo[x].q[fifo[x].h];
    if (R16(io, 0x184) & 0x8000) { fifo[x].last = v; fifo[x].h = (fifo[x].h + 1) & 15; if (!--fifo[x].n && R16(IO(CP[1 - x]), 0x184) & 4) irq(CP[1 - x], 17); }
    return v;
}

// ---- cartridge ----
static struct { u32 addr, pos, len, mode; Cpu *C; } card;
static u32 card_word(void) {
    if (card.pos >= card.len) return 0xffffffff;
    u32 v = 0xffffffff;
    if (card.mode == 0xb8) v = 0x00003fc2;
    else if (card.mode == 0xb7 || card.mode == 0) {
        u32 a = (card.addr & ~0xfffu) | ((card.addr + card.pos) & 0xfff);
        if (card.mode && a < 0x8000) a = 0x8000 + (a & 0x1ff);
        if (a + 4 <= romsize) { if (a >= zh_from) zh_need(a); memcpy(&v, rom + a, 4); }
    }
    card.pos += 4;
    if (card.pos >= card.len) for (int i = 0; i < 2; i++) R32(IO(CP[i]), 0x1a4) &= 0x7f7fffff;
    if (card.pos >= card.len && R16(IO(card.C), 0x1a0) & 0x4000) irq(card.C, 19);
    return v;
}
static void card_start(Cpu *C) {
    u8 *io = IO(C); u32 c = R32(io, 0x1a4); if (!(c & 0x80000000)) return;
    int b = c >> 24 & 7; card.len = b == 0 ? 0 : b == 7 ? 4 : 0x100u << b; card.pos = 0; card.C = C;
    card.mode = io[0x1a8]; card.addr = io[0x1a9] << 24 | io[0x1aa] << 16 | io[0x1ab] << 8 | io[0x1ac];
    if (!card.len) { R32(io, 0x1a4) &= 0x7f7fffff; if (R16(io, 0x1a0) & 0x4000) irq(C, 19); return; }
    R32(io, 0x1a4) |= 0x00800000;
    int m = C->id == 9 ? 5 : 2;
    for (u32 p = ~0u; card.pos < card.len && p != card.pos;) { p = card.pos; dma_event(C, m); }
}
// save chip: serial flash/EEPROM
static struct { u8 cmd, wel; int n; u32 addr; } bk; int save_addr_bytes = 2;
static u8 backup(u8 v, int hold) {
    u8 r = 0xff;
    if (!bk.n) { bk.cmd = v; bk.addr = 0; if (v == 6) bk.wel = 2; if (v == 4) bk.wel = 0; LOG("save chip command %02x\n", v); }
    else switch (bk.cmd) {
    case 5: r = bk.wel; break;
    case 0x9f: r = 0xff; break;
    case 3: case 2: case 0xa: case 0xb:
        if (bk.n <= save_addr_bytes) bk.addr = bk.addr << 8 | v;
        else if (bk.cmd == 3 || bk.cmd == 0xb) r = save[bk.addr++ & 0x7ffff];
        else if (bk.wel) { save[bk.addr++ & 0x7ffff] = v; savedirty = 1; }
        break;
    }
    bk.n++;
    if (!hold) { if (bk.cmd == 2 || bk.cmd == 0xa) bk.wel = 0; bk.n = 0; }
    return r;
}
#ifdef _WIN32
void hw_save(void) { if (arcade && arcade_keep()) savedirty = 1; if (!savedirty) return; FILE *f = fopen(savefile, "wb"); if (!f || fwrite(save, 1, sizeof save, f) != sizeof save) fprintf(stderr, "could not write %s\n", savefile); else savedirty = 0; if (f) fclose(f); }
#else                                                    // a phone may end the program at any moment: the old file stays until the new one is complete
void hw_save(void) {
    if (arcade && arcade_keep()) savedirty = 1; if (!savedirty) return; char part[1024]; snprintf(part, sizeof part, "%s.part", savefile); FILE *f = fopen(part, "wb"); int ok = f && fwrite(save, 1, sizeof save, f) == sizeof save; if (f && fclose(f)) ok = 0;
    if (ok && !rename(part, savefile)) savedirty = 0; else fprintf(stderr, "could not write %s\n", savefile);
}
#endif

// ---- sound processor's serial devices: power, firmware settings, touch ----
static u8 spi_out, pm_reg[8], pm_idx; static struct { u8 cmd; int n; u32 addr; } fs; static u16 tsc; static int tsc_n, pm_n;
static void spi(u8 v) {
    u16 c = R16(io7, 0x1c0); if (!(c & 0x8000)) return;
    int hold = c >> 11 & 1; spi_out = 0;
    switch (c >> 8 & 3) {
    case 0: if (!pm_n) pm_idx = v; else if (pm_idx & 0x80) spi_out = pm_reg[pm_idx & 7]; else { pm_reg[pm_idx & 7] = v; if ((pm_idx & 7) == 0 && v & 0x40) { hw_save(); exit(0); } /* the game switched the DS off */ }
        pm_n = hold ? pm_n + 1 : 0; break;
    case 1:
        if (!fs.n) { fs.cmd = v; fs.addr = 0; }
        else if (fs.cmd == 3) { if (fs.n <= 3) fs.addr = fs.addr << 8 | v; else spi_out = fw[fs.addr++ & 0x3ffff]; }
        else if (fs.cmd == 0x9f) spi_out = (const u8[]){0x20, 0x40, 0x12}[(fs.n - 1) % 3];
        fs.n = hold ? fs.n + 1 : 0; break;
    case 2:
        spi_out = tsc_n == 1 ? tsc >> 5 : tsc_n == 2 ? tsc << 3 : 0;
        if (v & 0x80) { tsc_n = 1; int k = v >> 4 & 7; tsc = k == 1 ? (touching ? touch_y << 4 : 0xfff) : k == 5 ? (touching ? touch_x << 4 : 0) : k == 6 ? 0x800 : 0xfff; }
        else tsc_n++;
        if (!hold) tsc_n = 0; break;
    }
    if (c & 0x4000) irq(&cpu7, 23);
}
// clock chip, one bit at a time
static struct { u16 io; u8 in, inbit, inpos, out[8], outbit, outpos, cmd, st1, st2; } rtc;
static u8 bcd(int v) { return v / 10 << 4 | v % 10; }
static void rtc_byte(u8 v) {
    if (rtc.inpos) { if (rtc.inpos == 1 && !(rtc.cmd & 0x80)) { if ((rtc.cmd & 0x70) == 0) rtc.st1 = v & 0xe; if ((rtc.cmd & 0x70) == 0x40) rtc.st2 = v; } return; }
    if ((v & 0xf0) == 0x60) { u8 r = 0; for (int i = 0; i < 8; i++) r |= (v >> i & 1) << (7 - i); v = r; }
    rtc.cmd = v; if (!(v & 0x80)) return;
    time_t t = time(0); struct tm *l = localtime(&t); int hr = rtc.st1 & 2 ? l->tm_hour : l->tm_hour % 12;
    u8 d[7] = {bcd(l->tm_year % 100), bcd(l->tm_mon + 1), bcd(l->tm_mday), l->tm_wday, bcd(hr) | (l->tm_hour >= 12 ? 0x40 : 0), bcd(l->tm_min), bcd(l->tm_sec % 60)};
    switch (v & 0x70) { case 0: rtc.out[0] = rtc.st1; break; case 0x40: rtc.out[0] = rtc.st2; break; case 0x20: memcpy(rtc.out, d, 7); break; case 0x60: memcpy(rtc.out, d + 4, 3); break; }
}
static void rtc_wr(u16 v) {
    if (v & 4) {
        if (!(rtc.io & 4)) { rtc.in = rtc.inbit = rtc.inpos = rtc.outbit = rtc.outpos = 0; memset(rtc.out, 0, 8); }
        else if (!(v & 2)) {
            if (v & 0x10) { rtc.in |= (v & 1) << rtc.inbit; if (++rtc.inbit == 8) { rtc.inbit = 0; rtc_byte(rtc.in); rtc.in = 0; rtc.inpos++; } }
            else { rtc.io = (rtc.io & ~1) | (rtc.out[rtc.outpos] >> rtc.outbit & 1); if (++rtc.outbit == 8) { rtc.outbit = 0; if (rtc.outpos < 7) rtc.outpos++; } }
        }
    }
    rtc.io = v & 0x10 ? v : (rtc.io & 1) | (v & 0xfffe);
}

// ---- arithmetic unit ----
static void divide(void) {
    int m = io9[0x280] & 3; s64 n = *(s64 *)(io9 + 0x290), d = *(s64 *)(io9 + 0x298), q, r;
    R16(io9, 0x280) = (R16(io9, 0x280) & 3) | (d == 0 ? 0x4000 : 0);
    if (m == 0) n = (s32)n; if (m != 2) d = (s32)d;
    if (!d) { r = n; q = n < 0 ? 1 : -1; if (m == 0) q ^= (s64)0xffffffff00000000ull; }
    else if (n == INT64_MIN && d == -1) { q = n; r = 0; } else { q = n / d; r = n % d; if (m == 0 && (s32)n == INT32_MIN && d == -1) q = 0x80000000ll; }
    *(s64 *)(io9 + 0x2a0) = q; *(s64 *)(io9 + 0x2a8) = r;
}
static void squareroot(void) {
    u64 v = io9[0x2b0] & 1 ? *(u64 *)(io9 + 0x2b8) : R32(io9, 0x2b8), r = 0, b = 1ull << 62;
    while (b > v) b >>= 2;
    for (; b; b >>= 2) { if (v >= r + b) { v -= r + b; r = (r >> 1) + b; } else r >>= 1; }
    R32(io9, 0x2b4) = r;
}

// ---- registers ----
static u32 rd_h(Cpu *C, u32 o) {                    // one aligned halfword
    u8 *io = IO(C); int x = IX(C);
    switch (o) {
    case 0x004: return (R16(io, 4) & 0xfff8) | (vcount >= 192 && vcount < 262) | (R16(io, 4) & 2) | (vcount == ((R16(io, 4) >> 8) | (R16(io, 4) << 1 & 0x100))) << 2;
    case 0x006: return vcount;
    case 0x100: case 0x104: case 0x108: case 0x10c: { int i = (o - 0x100) >> 2; sync_timers(C); u16 c = R16(io, o + 2); return tm[x][i].cnt >> (i && c & 4 ? 0 : (const u8[]){0, 6, 8, 10}[c & 3]) & 0xffff; }
    case 0x130: return ~keys & 0x3ff;
    case 0x136: if (x) return 0x3c | (~keys >> 10 & 3) | (touching ? 0 : 0x40); break;
    case 0x138: if (x) return rtc.io; break;
    case 0x180: return (R16(io, 0x180) & 0x4f00) | (R16(IO(CP[1 - x]), 0x180) >> 8 & 15);
    case 0x184: return (R16(io, 0x184) & 0xc404) | !fifo[1 - x].n | (fifo[1 - x].n == 16) << 1 | !fifo[x].n << 8 | (fifo[x].n == 16) << 9;
    case 0x1c0: if (x) return R16(io, o) & ~0x80; break;
    case 0x1c2: if (x) return spi_out; break;
    case 0x208: return C->ime; case 0x20a: return 0;
    case 0x210: return C->ie & 0xffff; case 0x212: return C->ie >> 16;
    case 0x214: return C->iff & 0xffff; case 0x216: return C->iff >> 16;
    case 0x280: if (!x) divide(); break;
    case 0x2b0: return R16(io, o) & 1;
    }
    if (!x && o >= 0x2a0 && o < 0x2b0) divide();
    if (!x && o >= 0x2b4 && o < 0x2b8) squareroot();
    if (!x && ((o >= 0x320 && o < 0x3d0) || o >= 0x400) && o < 0x700) return gx_rd(o & ~3u) >> (o & 2) * 8 & 0xffff;
    if (x && o >= 0x400 && o < 0x500) return snd_rd(o & ~3u) >> (o & 2) * 8 & 0xffff;
    return R16(io, o);
}
u32 io_rd(Cpu *C, u32 a, int size) {
    if (a == 0x04100000) return ipc_recv(C);
    if (a == 0x04100010) return card_word();
    if (a - 0x04000000 < 0x1080) {
        u32 o = a - 0x04000000;
        if (size == 4) { u32 l = rd_h(C, o); return l | rd_h(C, o + 2) << 16; }
        return size == 2 ? rd_h(C, o) : rd_h(C, o & ~1u) >> (o & 1) * 8 & 255;
    }
    if (a >= 0x08000000 && a < 0x0b000000) return size == 4 ? 0xffffffff : size == 2 ? 0xffff : 0xff;
    static u32 last; if (a >> 12 != last) { last = a >> 12; LOG("ARM%d reads unmapped %08x, pc~%08x\n", C->id, a, C->pc); }
    return 0;
}
static void wr_h(Cpu *C, u32 o, u32 v, u32 mask) {
    u8 *io = IO(C); int x = IX(C); u16 old = R16(io, o); u32 nv = (old & ~mask) | (v & mask);
    if (!x && ((o >= 0x320 && o < 0x3d0) || (o >= 0x400 && o < 0x700))) { gx_wr(o, nv, 2); R16(io, o) = nv; return; }
    if (x && o >= 0x400 && o < 0x520) { R16(io, o) = nv; snd_wr(o, nv, 2); return; }
    switch (o) {
    case 0x006: return;
    case 0x100: case 0x104: case 0x108: case 0x10c: sync_timers(C); tm[x][(o - 0x100) >> 2].reload = nv; R16(io, o) = nv; return;
    case 0x102: case 0x106: case 0x10a: case 0x10e: { sync_timers(C); int i = (o - 0x102) >> 2; if (nv & 0x80 && !(old & 0x80)) tm[x][i].cnt = tm[x][i].reload << (i && nv & 4 ? 0 : (const u8[]){0, 6, 8, 10}[nv & 3]); R16(io, o) = nv; return; }
    case 0x138: if (x) { rtc_wr(nv); return; } break;
    case 0x180: R16(io, o) = nv & 0x4f00; if (nv & 0x2000 && R16(IO(CP[1 - x]), 0x180) & 0x4000) irq(CP[1 - x], 16); return;
    case 0x184: if (nv & 8) fifo[1 - x].n = 0;
        if (nv & 4 && !(old & 4) && !fifo[1 - x].n) irq(C, 17);
        if (nv & 0x400 && !(old & 0x400) && fifo[x].n) irq(C, 18);
        R16(io, o) = (nv & 0x8404) | (old & ~nv & 0x4000); return;
    case 0x1a0: R16(io, o) = nv; return;
    case 0x1a2: if (R16(io, 0x1a0) & 0x2000) R16(io, o) = backup(v & 255, R16(io, 0x1a0) >> 6 & 1); return;
    case 0x1a4: R16(io, o) = nv; return;
    case 0x1a6: R16(io, o) = nv & 0xff7f; card_start(C); return;
    case 0x1c2: if (x) { spi(v); return; } break;
    case 0x208: C->ime = nv & 1; return; case 0x20a: return;
    case 0x210: C->ie = (C->ie & 0xffff0000) | nv; return; case 0x212: C->ie = (C->ie & 0xffff) | nv << 16; return;
    case 0x214: C->iff &= ~(v & mask); return; case 0x216: C->iff &= ~((v & mask) << 16); if (!x && R32(io9, 0x600) >> 30) irq(C, 21); return;   // the 3D queue is always empty here, so its signal repeats
    case 0x300: if (x && mask & 0xff00) { io[0x300] |= v & 1; int m = nv >> 14; if (m == 2 || m == 3) C->halt = 1; return; } R16(io, o) = nv & 3; return;
    case 0x240: case 0x242: case 0x244: case 0x246: case 0x248: if (x) return; R16(io, o) = nv; map_vram(); if (o == 0x246 && mask & 0xff00) map_wram(); return;
    }
    R16(io, o) = nv;
    if (o >= 0xb0 && o < 0xe0 && (o - 0xb0) % 12 == 10) dma_ctl(C, (o - 0xb0) / 12, old);
    if (!x && ((o >= 0x28 && o < 0x30) || (o >= 0x38 && o < 0x40))) gpu_refwrite(0, o);
    if (!x && ((o >= 0x1028 && o < 0x1030) || (o >= 0x1038 && o < 0x1040))) gpu_refwrite(1, o - 0x1000);
}
void io_wr(Cpu *C, u32 a, u32 v, int size) {
    if (a - 0x04000000 < 0x1080) {
        u32 o = a - 0x04000000;
        if (C->id == 9 && size == 4 && o >= 0x400 && o < 0x600) { gx_wr(o, v, 4); return; }
        if (C->id == 9 && size == 4 && ((o >= 0x320 && o < 0x3d0) || (o >= 0x600 && o < 0x700))) { gx_wr(o, v, 4); R32(io9, o) = v; return; }
        if (o == 0x188) { ipc_send(C, v); return; }
        if (size == 4) { wr_h(C, o, v & 0xffff, 0xffff); wr_h(C, o + 2, v >> 16, 0xffff); }
        else if (size == 2) wr_h(C, o, v, 0xffff);
        else wr_h(C, o & ~1u, v << (o & 1) * 8, 0xff << (o & 1) * 8);
        return;
    }
    static u32 last; if (a >> 12 != last) { last = a >> 12; LOG("ARM%d writes unmapped %08x = %08x, pc~%08x\n", C->id, a, v, C->pc); }
}

// ---- one scanline ----
static void slices(int from, int to) {
    for (int i = from; i < to; i++) {
        run(&cpu9, LINECLK * 2 / SLICES); if (LINECLK / SLICES > cpu9.synced) timers(&cpu9, LINECLK / SLICES - cpu9.synced);
        run(&cpu7, LINECLK / SLICES); if (LINECLK / SLICES > cpu7.synced) timers(&cpu7, LINECLK / SLICES - cpu7.synced);
        cpu9.synced = cpu7.synced = 0; cpu9.budget = cpu7.budget = 0;
    }
}
void hw_line(void) {
    for (int x = 0; x < 2; x++) {
        u16 *d = &R16(IO(CP[x]), 4); *d &= ~2;
        if (vcount == ((*d >> 8) | (*d << 1 & 0x100)) && *d & 0x20) irq(CP[x], 2);
        if (vcount == 192 && *d & 8) irq(CP[x], 0);
    }
    if (vcount == 192) { dma_event(&cpu9, 1); dma_event(&cpu7, 1); gx_vblank(); gpu_vblank(); }
    if (vcount == 214) gx_draw();
    slices(0, SLICES - 1);
    if (vcount < 192) gpu_line(vcount);
    for (int x = 0; x < 2; x++) { u16 *d = &R16(IO(CP[x]), 4); *d |= 2; if (*d & 0x10) irq(CP[x], 1); }
    if (vcount < 192) dma_event(&cpu9, 2);
    slices(SLICES - 1, SLICES);
    snd_line();
    if (++vcount == 263) { vcount = 0; frame++; }
}

// ---- power-on: what the DS menu leaves behind when it starts a cartridge ----
static u32 blz(u8 *b, u32 n) {                      // the game's program is stored backwards-compressed
    u32 inc = R32(b, n - 4), enc = R32(b, n - 8); if (!inc) return n;
    u8 *src = b + n - (enc >> 24), *dst = b + n + inc, *stop = b + n - (enc & 0xffffff);
    while (src > stop) { u32 f = *--src;
        for (int i = 0; i < 8 && src > stop; i++, f <<= 1)
            if (f & 0x80) { src -= 2; u32 v = src[0] | src[1] << 8, l = (v >> 12) + 3, o = (v & 0xfff) + 3; while (l--) { dst--; *dst = dst[o]; } }
            else *--dst = *--src; }
    return n + inc;
}
static u16 crc(const u8 *p, int n, u32 c) { while (n--) { c ^= *p++; for (int i = 0; i < 8; i++) c = c & 1 ? c >> 1 ^ 0xa001 : c >> 1; } return c; }
void hw_init(const char *savepath) {
    savefile = savepath; memset(save, 0xff, sizeof save); FILE *f = fopen(savepath, "rb"); if (f) { fread(save, 1, sizeof save, f); fclose(f); if (arcade) memset(save, 0xff, 0x7f000); }      // the arcade version always starts with an empty saved game, as in a battle both sides have to begin the same
    map(&cpu9, 0x00000000, 0x02000000, itcm, sizeof itcm); map(&cpu9, 0x02000000, 0x03000000, mainram, sizeof mainram); map(&cpu9, 0x027e0000, 0x027e4000, dtcm, sizeof dtcm);
    map(&cpu9, 0x05000000, 0x06000000, pal, 0x4000); map(&cpu9, 0x07000000, 0x08000000, oam, 0x4000);
    map(&cpu7, 0x02000000, 0x03000000, mainram, sizeof mainram); map(&cpu7, 0x03800000, 0x04000000, wram7, sizeof wram7);
    io9[0x247] = 3; map_wram(); map_vram();
    u8 *u = fw + 0x3fe00;                           // user settings, stored twice
    u[0] = 5; u[2] = 2; u[3] = 1; u[4] = 1; u[6] = 'P'; u[8] = 'C'; u[0x1a] = 2;
    R16(u, 0x5e) = 255 << 4; R16(u, 0x60) = 191 << 4; u[0x62] = 255; u[0x63] = 191; R16(u, 0x64) = 0;     // touch calibration: raw = pixel * 16; Japanese
    R16(u, 0x72) = crc(u, 0x70, 0xffff); memcpy(fw + 0x3ff00, u, 0x100);
    R16(fw, 0x20) = 0x3fe00 >> 3;
    memset(fw + 0x36, 0, 6); memcpy(fw + 0x36, "\x00\x09\xbf\x12\x34\x56", 6); R16(fw, 0x3c) = 0x3ffe; R16(fw, 0x2c) = 0x138; R16(fw, 0x2a) = crc(fw + 0x2c, 0x138, 0);
    u8 *m = mainram; u32 n9 = R32(rom, 0x2c), n7 = R32(rom, 0x3c);
    memcpy(m, rom + R32(rom, 0x20), n9);
    for (u32 o = 0; o < 0x1000; o += 4) if (R32(m, o) == 0xdec00621) { if (R32(m, o - 8)) { blz(m, R32(m, o - 8) - 0x2000000); R32(m, o - 8) = 0; } break; }
    memcpy(m + (R32(rom, 0x38) & 0x3fffff), rom + R32(rom, 0x30), n7);
    memcpy(m + 0x3ffe00, rom, 0x170);
    R32(m, 0x3ff800) = R32(m, 0x3ff804) = R32(m, 0x3ffc00) = R32(m, 0x3ffc04) = 0x00003fc2;
    R16(m, 0x3ff808) = R16(m, 0x3ffc08) = R16(rom, 0x15e); R16(m, 0x3ff80a) = R16(m, 0x3ffc0a) = R16(rom, 0x6c);
    R16(m, 0x3ff850) = R16(m, 0x3ffc10) = 0x5835; R16(m, 0x3ffc30) = 0xffff; R16(m, 0x3ffc40) = 1; memcpy(m + 0x3ffc80, u, 0x70);
    cpu9.pc = R32(rom, 0x24); cpu7.pc = R32(rom, 0x34);
    io9[0x300] = io7[0x300] = 1; R16(io9, 0x204) = 0xe880; R16(io9, 0x304) = 0x0001; R16(io7, 0x504) = 0x200; pm_reg[0] = 0xd; rtc.st1 = 2;
}
void hw_state(FILE *f, int load) {
    ST(mainram); ST(pal); ST(oam); ST(vram); ST(io9); ST(io7); ST(itcm); ST(dtcm); ST(swram); ST(wram7); ST(fw); ST(save); ST(vcount); ST(frame);
    ST(tm); ST(dm); ST(fifo); ST(card.addr); ST(card.pos); ST(card.len); ST(card.mode); ST(bk); ST(spi_out); ST(pm_reg); ST(pm_idx); ST(pm_n); ST(fs); ST(tsc); ST(tsc_n); ST(rtc);
    for (int i = 0; i < 2; i++) { size_t n = offsetof(Cpu, pt); if (load) fread(CP[i], 1, n, f); else fwrite(CP[i], 1, n, f); }
    card.C = &cpu9; if (load) { map_vram(); map_wram(); }
    gpu_state(f, load); gx_state(f, load); snd_state(f, load);
}

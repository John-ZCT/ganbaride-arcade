// 16 sound channels mixed at the DS's own rate (32728 Hz). Unlike the DS, recordings are smoothed between their samples:
// most voices have only 6000 to 8000 samples a second, and the steps between them are heard as a harsh hiss
// shortcut: sound capture (used only for echo effects) is not done, add it if music sounds dry
#include "hw.h"
#include <math.h>
#define RING 8192
static struct { int on, fmt, idx, lidx; u32 p, len, loop, sad, lfsr; s32 smp, lsmp; double t; } ch[16];
static float past[16][8], sinc[257][8];                  // the last 8 samples of each channel, and the weights for each position between two of them
#define RAW .15f                                         // this much of the unsmoothed sound stays in, or the voices turn dull
static s16 ring[RING][2]; static u32 rd_, wr_;
static const s16 STEP[89] = {7,8,9,10,11,12,13,14,16,17,19,21,23,25,28,31,34,37,41,45,50,55,60,66,73,80,88,97,107,118,130,143,157,173,190,209,230,253,279,307,337,371,408,449,494,544,598,658,724,796,876,963,1060,1166,1282,1411,1552,1707,1878,2066,2272,2499,2749,3024,3327,3660,4026,4428,4871,5358,5894,6484,7132,7845,8630,9493,10442,11487,12635,13899,15289,16818,18500,20350,22385,24623,27086,29794,32767};
static void fetch(int n) {                              // decode sample number ch.p
    u32 a = ch[n].sad, p = ch[n].p, c = R32(io7, 0x400 + n * 16);
    switch (ch[n].fmt) {
    case 0: ch[n].smp = (s8)rd8(&cpu7, a + p) << 8; break;
    case 1: ch[n].smp = (s16)rd16(&cpu7, a + p * 2); break;
    case 2: {
        if (p == ch[n].loop) { ch[n].lsmp = ch[n].smp; ch[n].lidx = ch[n].idx; }
        u32 v = rd8(&cpu7, a + 4 + (p >> 1)) >> (p & 1) * 4 & 15, s = STEP[ch[n].idx], d = s >> 3; if (v & 1) d += s >> 2;
        if (v & 2) d += s >> 1;
        if (v & 4) d += s;
        ch[n].smp += v & 8 ? -(s32)d : (s32)d; if (ch[n].smp > 32767) ch[n].smp = 32767;
        if (ch[n].smp < -32767) ch[n].smp = -32767;
        ch[n].idx += (const s8[]){-1, -1, -1, -1, 2, 4, 6, 8}[v & 7]; if (ch[n].idx < 0) ch[n].idx = 0;
        if (ch[n].idx > 88) ch[n].idx = 88;
        break; }
    case 3: if (n >= 14) { u32 b = ch[n].lfsr & 1; ch[n].lfsr >>= 1; if (b) ch[n].lfsr ^= 0x6000; ch[n].smp = b ? -32767 : 32767; } else if (n >= 8) ch[n].smp = (p & 7) > 6 - (c >> 24 & 7) && (c >> 24 & 7) != 7 ? 32767 : -32767; break;
    }
}
static void keep(int n) { memmove(past[n], past[n] + 1, 28); past[n][7] = ch[n].smp; }
static float smoothed(int n) {
    if (ch[n].fmt == 3) return ch[n].smp;               // square waves and noise are meant to have edges
    if (!sinc[0][3]) for (int i = 0; i <= 256; i++) { float sum = 0; for (int k = 0; k < 8; k++) { double x = k - 3 - i / 256., w = .5 + .5 * cos(M_PI * x / 4.5); sinc[i][k] = (x ? sin(M_PI * x) / (M_PI * x) : 1) * w; sum += sinc[i][k]; } for (int k = 0; k < 8; k++) sinc[i][k] /= sum; }
    float o = 0; const float *w = sinc[(int)(ch[n].t * 256)]; for (int k = 0; k < 8; k++) o += past[n][k] * w[k]; return o * (1 - RAW) + past[n][3] * RAW;
}
static void start(int n) {
    u8 *r = io7 + 0x400 + n * 16; u32 c = R32(r, 0), per = (const u8[]){4, 2, 8, 0}[c >> 29 & 3], ls = R16(r, 10) * per, tot = (R16(r, 10) + (R32(r, 12) & 0x3fffff)) * per;
    ch[n].on = 1; ch[n].fmt = c >> 29 & 3; ch[n].sad = R32(r, 4) & 0x7ffffff; ch[n].p = 0; ch[n].t = 0; ch[n].lfsr = 0x7fff; ch[n].smp = 0;
    if (ch[n].fmt == 2) { u32 h = rd32(&cpu7, ch[n].sad); ch[n].smp = (s16)h; ch[n].idx = h >> 16 & 127; if (ch[n].idx > 88) ch[n].idx = 88; ls = ls > 8 ? ls - 8 : 0; tot = tot > 8 ? tot - 8 : 0; }
    ch[n].loop = ls; ch[n].len = tot; if (ch[n].fmt != 3 && !tot) { ch[n].on = 0; r[3] &= 0x7f; return; }
    memset(past[n], 0, sizeof past[n]); fetch(n); keep(n);
}
void snd_wr(u32 o, u32 v, int size) { if (o < 0x500 && (o & 15) == 2) { int n = o >> 4 & 15; if (!(v & 0x8000)) ch[n].on = 0; else if (!ch[n].on) start(n); } }
u32 snd_rd(u32 o) { return R32(io7, o); }
static void sample(void) {
    s64 L = 0, R = 0; u32 m = R16(io7, 0x500);
    for (int n = 0; n < 16; n++) if (ch[n].on) {
        u8 *r = io7 + 0x400 + n * 16; u32 c = R32(r, 0), vol = c & 127, pan = c >> 16 & 127; if (vol == 127) vol = 128;
        if (pan == 127) pan = 128;
        s32 s = (s32)(smoothed(n) * vol) >> (const u8[]){0, 1, 2, 4}[c >> 8 & 3];
        if (!((n == 1 && m >> 12 & 1) || (n == 3 && m >> 13 & 1))) { L += (s64)s * (128 - pan); R += (s64)s * pan; }
        for (ch[n].t += 512.0 / (0x10000 - R16(r, 8)); ch[n].t >= 1; ch[n].t -= 1) {
            ch[n].p++;
            if (ch[n].fmt != 3 && ch[n].p >= ch[n].len) {
                if ((c >> 27 & 3) == 1 && ch[n].loop < ch[n].len) { ch[n].p = ch[n].loop; if (ch[n].fmt == 2) { ch[n].smp = ch[n].lsmp; ch[n].idx = ch[n].lidx; } }
                else { ch[n].on = 0; r[3] &= 0x7f; break; }
            }
            fetch(n); keep(n);
        }
    }
    u32 mv = m & 127; if (mv == 127) mv = 128;
    s64 o[2] = {L, R}; for (int i = 0; i < 2; i++) { o[i] = m >> 15 ? o[i] * mv >> 21 : 0; o[i] = o[i] > 32767 ? 32767 : o[i] < -32768 ? -32768 : o[i]; }
    if (wr_ - rd_ < RING) { ring[wr_ % RING][0] = o[0]; ring[wr_ % RING][1] = o[1]; wr_++; }
}
void snd_line(void) { static u32 c; for (c += 2130; c >= 1024; c -= 1024) sample(); }
int snd_take(s16 *out, int max) { int n = 0; while (n < max && rd_ != wr_) { out[n * 2] = ring[rd_ % RING][0]; out[n * 2 + 1] = ring[rd_ % RING][1]; rd_++; n++; } return n; }
void snd_state(FILE *f, int load) { ST(ch); memset(past, 0, sizeof past); }

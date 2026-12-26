// 3D engine: command queue, matrices, lighting, clipping and a software rasterizer at HR times the DS's own resolution
// shortcut: no bitmap rear plane, add it if a screen turns out to use it
#include "hw.h"
#include <math.h>
#include "port.h"
#define W_ (256 * HR)
#define H_ (192 * HR)
typedef struct { float x, y, z, w, s, t, c[3]; } Vtx;
typedef struct { Vtx v[10]; int n, y0, y1; u32 attr, tex, pal; } Poly;
#define MAXP 4096
static Poly pbuf[2][MAXP]; static int np[2], cur, ready; static u32 swapmode, drawmode;
static s32 proj[16], pos[16], vec[16], texm[16], clip[16], sproj[16], stex[16], spos[32][16], svec[32][16]; static int lproj, lpos, dirty = 1;
static u32 mode, attr, attr_next, teximg, pltt, vp = 0xbfff0000; static float color[3], nrm[3], S, T, rawS, rawT, dif[3], amb[3], spe[3], emi[3], lv[4][3], lc[4][3]; static u8 shiny[128]; static int useshiny;
static s32 vx, vy, vz; static int prim = -1, nv, odd; static Vtx vb[4]; static u32 posres[4], vecres[3], boxres;

static void ident(s32 *m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 4096; }
static void mul(s32 *c, const s32 *a) { s32 r[16]; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { s64 t = 0; for (int k = 0; k < 4; k++) t += (s64)a[i * 4 + k] * c[k * 4 + j]; r[i * 4 + j] = t >> 12; } memcpy(c, r, 64); }
static void apply(const s32 *m, int load, int scale) {
    s32 *t[2] = {mode == 0 ? proj : mode == 3 ? texm : pos, mode == 2 && !scale ? vec : 0};
    for (int i = 0; i < 2; i++) if (t[i]) { if (load) memcpy(t[i], m, 64); else mul(t[i], m); }
    dirty = 1;
}
static void toclip(const s32 *v, float *o) {
    if (dirty) { memcpy(clip, proj, 64); mul(clip, pos); dirty = 0; }
    for (int j = 0; j < 4; j++) o[j] = (float)(((s64)v[0] * clip[j] + (s64)v[1] * clip[4 + j] + (s64)v[2] * clip[8 + j] + (s64)4096 * clip[12 + j]) >> 12) / 4096;
}
static Vtx lerp(const Vtx *a, const Vtx *b, float k) { Vtx r; const float *p = &a->x, *q = &b->x; float *o = &r.x; for (int i = 0; i < 9; i++) o[i] = p[i] + (q[i] - p[i]) * k; return r; }
// What the game has drawn, before clipping. The last 8 pictures are kept, see "pictures in between"
typedef struct { Vtx v[4]; const struct Tex *T; int n; u32 attr, tex, pal, vp, key[3], zc[2]; int Z, to; } Shape;        // key: see match(); to: the same shape in the picture before
typedef struct { Shape *s; int n, id, twin, from, cut; u32 swap, wdepth; u8 io[0x90]; } Pic;      // io: the registers from 0x330 on; twin: an earlier picture that looks the same
#define MAXS 8192
static Pic pics[8]; static int rec = 1, live;            // numbers of the picture being recorded and the one on show; number n is pics[n & 7]
static int polygon(Poly *p, const Vtx *v, int n, u32 attr, u32 vp, u32 wdepth, int res) {     // 0 if nothing of it can be seen. res: size of the picture, 1 = the DS's own
    Vtx a[12], b[12]; memcpy(a, v, n * sizeof *v);
    for (int pl = 0; pl < 6; pl++) {
        float d[12]; int out = 0, m = 0; for (int i = 0; i < n; i++) { d[i] = a[i].w + (pl & 1 ? -1 : 1) * (&a[i].x)[pl >> 1]; out += d[i] < 0; }
        if (!out) continue;
        if (out == n || (pl == 5 && !(attr >> 12 & 1))) return 0;
        for (int i = 0; i < n; i++) { int j = (i + 1) % n; if (d[i] >= 0) b[m++] = a[i]; if ((d[i] < 0) != (d[j] < 0)) b[m++] = lerp(&a[i], &a[j], d[i] / (d[i] - d[j])); }
        n = m; memcpy(a, b, n * sizeof *a); if (n < 3 || n > 10) return 0;
    }
    float area = 0; int x1 = vp & 255, y1 = vp >> 8 & 255, x2 = vp >> 16 & 255, y2 = vp >> 24, lo = 9999, hi = -1;
    for (int i = 0; i < n; i++) {
        float w = a[i].w; if (w <= 0) return 0;
        a[i].x = floorf(((a[i].x / w + 1) * (x2 - x1 + 1) / 2 + x1) * res + 0.01f); a[i].y = floorf(((1 - a[i].y / w) * (y2 - y1 + 1) / 2 + 191 - y2) * res + 0.01f);
        a[i].z = wdepth ? w * 4096 : (a[i].z / w * 0x4000 + 0x3fff) * 0x200;
        if (a[i].y < lo) lo = a[i].y;
        if (a[i].y > hi) hi = a[i].y;
    }
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; area += a[i].x * a[j].y - a[j].x * a[i].y; }
    if (area < 0 ? !(attr >> 7 & 1) : area > 0 ? !(attr >> 6 & 1) : 0) return 0;       // y points down, so front = negative area
    memcpy(p->v, a, n * sizeof *a); p->n = n; p->y0 = lo; p->y1 = hi; p->attr = attr; return 1;
}
static u32 vh[4], vu[4];                                 // for each vertex in vb: its place in the model and its place in the texture, scrambled
static u32 scramble(u32 h, u32 v) { h = (h ^ v) * 0x9e3779b1u; return h ^ h >> 15; }
static void shape(const int *order, int n) {
    Vtx v[4]; u32 h = n, u = n; for (int i = 0; i < n; i++) { v[i] = vb[order[i]]; h = scramble(h, vh[order[i]]); u = scramble(u, vu[order[i]]); }
    if (np[cur] < MAXP) { Poly *p = &pbuf[cur][np[cur]]; p->tex = teximg; p->pal = pltt; np[cur] += polygon(p, v, n, attr, vp, drawmode & 2, HR); }
    Pic *P = &pics[rec & 7]; if (!P->s) P->s = calloc(MAXS, sizeof *P->s); if (!P->s || P->n >= MAXS) return;
    Shape *o = &P->s[P->n++]; memset(o, 0, sizeof *o); memcpy(o->v, v, n * sizeof *v); o->n = n; o->attr = attr; o->tex = teximg; o->pal = pltt; o->vp = vp;
    u = scramble(u, teximg); o->key[0] = scramble(h, u); o->key[1] = h; o->key[2] = u; o->to = -1;
}
static void vertex(void) {
    s32 v[3] = {vx, vy, vz}; float o[4]; toclip(v, o); S = rawS; T = rawT;
    #define TM(i) ((float)texm[i] / 4096)
    int tm = teximg >> 30;
    if (tm == 1) { S = rawS * TM(0) + rawT * TM(4) + TM(8) + TM(12); T = rawS * TM(1) + rawT * TM(5) + TM(9) + TM(13); }
    if (tm == 2) { S += nrm[0] * TM(0) + nrm[1] * TM(4) + nrm[2] * TM(8); T += nrm[0] * TM(1) + nrm[1] * TM(5) + nrm[2] * TM(9); }
    if (tm == 3) { float x = vx / 4096.f, y = vy / 4096.f, z = vz / 4096.f; S += x * TM(0) + y * TM(4) + z * TM(8); T += x * TM(1) + y * TM(5) + z * TM(9); }
    if (prim < 0) return;
    Vtx t = {o[0], o[1], o[2], o[3], S, T, {color[0], color[1], color[2]}}; vh[nv] = scramble(scramble(vx, vy), vz); vu[nv] = scramble(rawS, rawT); vb[nv++] = t;
    #define MOVE(a, b) (vb[a] = vb[b], vh[a] = vh[b], vu[a] = vu[b])
    if (prim == 0 && nv == 3) { shape((int[]){0, 1, 2}, 3); nv = 0; }
    else if (prim == 1 && nv == 4) { shape((int[]){0, 1, 2, 3}, 4); nv = 0; }
    else if (prim == 2 && nv == 3) { shape((int[]){odd, !odd, 2}, 3); MOVE(0, 1); MOVE(1, 2); nv = 2; odd ^= 1; }
    else if (prim == 3 && nv == 4) { shape((int[]){0, 1, 3, 2}, 4); MOVE(0, 2); MOVE(1, 3); nv = 2; }
}
static void col3(float *o, u32 c) { for (int i = 0; i < 3; i++) o[i] = c >> i * 5 & 31; }
static void rot(const float *v, float *o) { for (int j = 0; j < 3; j++) o[j] = (v[0] * vec[j] + v[1] * vec[4 + j] + v[2] * vec[8 + j]) / 4096; }
static void v10(u32 p, float *o) { for (int i = 0; i < 3; i++) o[i] = ((s32)(p << (22 - i * 10)) >> 22) / 512.f; }
static const u8 NP[0x80] = {[0x10] = 1, [0x12] = 1, 1, 1, [0x16] = 16, 12, 16, 12, 9, 3, 3, [0x20] = 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, [0x30] = 1, 1, 1, 1, 32, [0x40] = 1, [0x50] = 1, [0x60] = 1, [0x70] = 3, 2, 1};
static void exec(u32 c, const u32 *p) {
    s32 m[16]; const s32 *q = (const s32 *)p;
    switch (c) {
    case 0x10: mode = p[0] & 3; break;
    case 0x11: if (mode == 0) { memcpy(sproj, proj, 64); lproj = 1; } else if (mode == 3) memcpy(stex, texm, 64); else { memcpy(spos[lpos & 31], pos, 64); memcpy(svec[lpos & 31], vec, 64); lpos = (lpos + 1) & 63; } break;
    case 0x12: if (mode == 0) { memcpy(proj, sproj, 64); lproj = 0; } else if (mode == 3) memcpy(texm, stex, 64); else { lpos = (lpos - ((s32)(p[0] << 26) >> 26)) & 63; memcpy(pos, spos[lpos & 31], 64); memcpy(vec, svec[lpos & 31], 64); } dirty = 1; break;
    case 0x13: if (mode == 0) memcpy(sproj, proj, 64); else if (mode == 3) memcpy(stex, texm, 64); else { memcpy(spos[p[0] & 31], pos, 64); memcpy(svec[p[0] & 31], vec, 64); } break;
    case 0x14: if (mode == 0) memcpy(proj, sproj, 64); else if (mode == 3) memcpy(texm, stex, 64); else { memcpy(pos, spos[p[0] & 31], 64); memcpy(vec, svec[p[0] & 31], 64); } dirty = 1; break;
    case 0x15: ident(m); apply(m, 1, 0); break;
    case 0x16: case 0x18: memcpy(m, p, 64); apply(m, c == 0x16, 0); break;
    case 0x17: case 0x19: ident(m); for (int i = 0; i < 4; i++) memcpy(m + i * 4, p + i * 3, 12); apply(m, c == 0x17, 0); break;
    case 0x1a: ident(m); for (int i = 0; i < 3; i++) memcpy(m + i * 4, p + i * 3, 12); apply(m, 0, 0); break;
    case 0x1b: ident(m); m[0] = q[0]; m[5] = q[1]; m[10] = q[2]; apply(m, 0, 1); break;
    case 0x1c: ident(m); memcpy(m + 12, p, 12); apply(m, 0, 0); break;
    case 0x20: col3(color, p[0]); break;
    case 0x21: {
        float n[3]; v10(p[0], nrm); rot(nrm, n); for (int i = 0; i < 3; i++) color[i] = emi[i];
        for (int l = 0; l < 4; l++) if (attr >> l & 1) {
            float d = -(lv[l][0] * n[0] + lv[l][1] * n[1] + lv[l][2] * n[2]), h = -(lv[l][0] * n[0] + lv[l][1] * n[1] + (lv[l][2] - 1) * n[2]) / 2;
            d = d < 0 ? 0 : d > 1 ? 1 : d; h = h < 0 ? 0 : h > 1 ? 1 : h * h; if (useshiny) h = shiny[(int)(h * 127)] / 255.f;
            for (int i = 0; i < 3; i++) color[i] += lc[l][i] / 31 * (dif[i] * d + amb[i] + spe[i] * h);
        }
        for (int i = 0; i < 3; i++) if (color[i] > 31) color[i] = 31;
        break; }
    case 0x22: rawS = (s16)p[0]; rawT = (s16)(p[0] >> 16); break;
    case 0x23: vx = (s16)p[0]; vy = (s16)(p[0] >> 16); vz = (s16)p[1]; vertex(); break;
    case 0x24: vx = (s32)(p[0] << 22) >> 22 << 6; vy = (s32)(p[0] << 12) >> 22 << 6; vz = (s32)(p[0] << 2) >> 22 << 6; vertex(); break;
    case 0x25: vx = (s16)p[0]; vy = (s16)(p[0] >> 16); vertex(); break;
    case 0x26: vx = (s16)p[0]; vz = (s16)(p[0] >> 16); vertex(); break;
    case 0x27: vy = (s16)p[0]; vz = (s16)(p[0] >> 16); vertex(); break;
    case 0x28: vx += (s32)(p[0] << 22) >> 22; vy += (s32)(p[0] << 12) >> 22; vz += (s32)(p[0] << 2) >> 22; vx = (s16)vx; vy = (s16)vy; vz = (s16)vz; vertex(); break;
    case 0x29: attr_next = p[0]; break;
    case 0x2a: teximg = p[0]; break;
    case 0x2b: pltt = p[0] & 0x1fff; break;
    case 0x30: col3(dif, p[0]); col3(amb, p[0] >> 16); if (p[0] >> 15 & 1) col3(color, p[0]); break;
    case 0x31: col3(spe, p[0]); col3(emi, p[0] >> 16); useshiny = p[0] >> 15 & 1; break;
    case 0x32: { float v[3]; v10(p[0], v); rot(v, lv[p[0] >> 30]); break; }
    case 0x33: col3(lc[p[0] >> 30], p[0]); break;
    case 0x34: memcpy(shiny, p, 128); break;
    case 0x40: prim = p[0] & 3; nv = odd = 0; attr = attr_next; break;
    case 0x41: prim = -1; break;
    case 0x50: { Pic *P = &pics[rec & 7]; P->id = rec++; P->swap = p[0]; P->wdepth = drawmode & 2; P = &pics[rec & 7]; P->n = P->id = 0;
        swapmode = p[0] & 3; ready = 1; drawmode = swapmode; cur ^= 1; np[cur] = 0; break; }
    case 0x60: vp = p[0]; break;
    case 0x70: { s32 b[6] = {(s16)p[0], (s16)(p[0] >> 16), (s16)p[1], (s16)(p[1] >> 16), (s16)p[2], (s16)(p[2] >> 16)}; u32 all = 63;
        for (int i = 0; i < 8; i++) { s32 v[3] = {b[0] + (i & 1 ? b[3] : 0), b[1] + (i & 2 ? b[4] : 0), b[2] + (i & 4 ? b[5] : 0)}; float o[4]; toclip(v, o); u32 f = 0; for (int k = 0; k < 3; k++) f |= (o[k] > o[3]) << k * 2 | (o[k] < -o[3]) << (k * 2 + 1); all &= f; }
        boxres = !all; break; }
    case 0x71: { vx = (s16)p[0]; vy = (s16)(p[0] >> 16); vz = (s16)p[1]; s32 v[3] = {vx, vy, vz}; float o[4]; toclip(v, o); for (int i = 0; i < 4; i++) posres[i] = (s32)(o[i] * 4096); break; }
    case 0x72: { float v[3], o[3]; v10(p[0], v); rot(v, o); for (int i = 0; i < 3; i++) vecres[i] = (u16)(s16)(o[i] * 4096); break; }
    }
}
static struct { u32 cmds, n, p[32]; } q;                 // packed commands being filled
static void idle(void) { while (q.cmds && !NP[q.cmds & 127]) { exec(q.cmds & 255, q.p); q.cmds >>= 8; } }
void gx_fifo(u32 v) {
    if (!q.cmds) { q.cmds = v; q.n = 0; idle(); return; }
    q.p[q.n++] = v; if (q.n == NP[q.cmds & 127]) { exec(q.cmds & 255, q.p); q.cmds >>= 8; q.n = 0; idle(); }
}
void gx_cmd(u32 c, u32 v) {
    static u32 last, n, p[32]; if (c != last) { last = c; n = 0; }
    p[n++] = v; if (n >= NP[c & 127]) { exec(c, p); n = 0; }
}
void gx_wr(u32 o, u32 v, int size) {
    static u32 half; if (o == 0x600 || o == 0x602) { if ((size == 4 ? v : v << 16) >> 30 && (size == 4 || o == 0x602)) irq(&cpu9, 21); return; }
    if (o < 0x400 || o >= 0x600) return;
    if (size == 2) { if (!(o & 2)) { half = v; return; } v = half | v << 16; o &= ~3u; }
    if (o < 0x440) gx_fifo(v); else gx_cmd((o - 0x400) >> 2, v);
}
u32 gx_rd(u32 o) {
    if (o == 0x600) return (R32(io9, 0x600) & 0xc0000000) | 0x06000000 | boxres << 1 | (lpos & 31) << 8 | lproj << 13;
    if (o == 0x604) return np[cur] | np[cur] * 3 << 16;
    if (o >= 0x620 && o < 0x630) return posres[(o - 0x620) >> 2];
    if (o >= 0x630 && o < 0x638) return o == 0x630 ? vecres[0] | vecres[1] << 16 : vecres[2];
    if (o >= 0x640 && o < 0x680) { s32 z[3] = {0}; float f[4]; toclip(z, f); return clip[(o - 0x640) >> 2]; }
    if (o >= 0x680 && o < 0x6a4) { int i = (o - 0x680) >> 2; return vec[i / 3 * 4 + i % 3]; }
    return R32(io9, o);
}

// ---- drawing ----
static float zb[H_][W_]; static u8 idop[H_][W_], idtr[H_][W_], sten[H_][W_], fogf[H_][W_], edge[H_][W_];
static inline u8 tx(u32 a) { u8 *p = texmem[a >> 17 & 3]; return p ? p[a & 0x1ffff] : 0; }
static inline u32 tx16(u32 a) { u8 *p = texmem[a >> 17 & 3]; return p ? *(u16 *)(p + (a & 0x1fffe)) : 0; }
static inline u32 tp(u32 a) { u32 i = a >> 14; u8 *p = i < 6 ? texpal[i] : 0; return p ? *(u16 *)(p + (a & 0x3ffe)) : 0; }
static u32 blend15(u32 a, u32 b, int x, int y) { u32 r = 0; for (int i = 0; i < 15; i += 5) r |= ((a >> i & 31) * x + (b >> i & 31) * y) / 8 << i; return r; }
static u32 texel(const Poly *p, int s, int t) {         // colour in bits 0-14, alpha 0-31 in bits 16-20
    u32 k = p->tex, w = 8 << (k >> 20 & 7), h = 8 << (k >> 23 & 7), f = k >> 26 & 7, a = (k & 0xffff) << 3, pb = p->pal << (f == 2 ? 3 : 4), i, c0 = k >> 29 & 1;
    if (zh_on && t >= 256 && t < 2048 && s >= 0 && s < 512 && (f == 3 && h == 256 && (w == 512 || w == 256) || f == 2 && w == 512 && h == 128) && (a & 0x1ffff) <= 0x1c000 && texmem[a >> 17 & 3]) { int z = zh_texel(texmem[a >> 17 & 3] + (a & 0x1ffff), s, t, w, f); if (z >= 0) return z ? (tp(pb + z * 2) & 0x7fff) | 31 << 16 : 0; }
    if (k >> 16 & 1) { int o = k >> 18 & 1 && s & w; s &= w - 1; if (o) s = w - 1 - s; } else s = s < 0 ? 0 : s >= (int)w ? (int)w - 1 : s;
    if (k >> 17 & 1) { int o = k >> 19 & 1 && t & h; t &= h - 1; if (o) t = h - 1 - t; } else t = t < 0 ? 0 : t >= (int)h ? (int)h - 1 : t;
    u32 n = t * w + s;
    switch (f) {
    case 1: i = tx(a + n); { u32 al = i >> 5; return tp(pb + (i & 31) * 2) | (al * 4 + al / 2) << 16; }
    case 2: i = tx(a + (n >> 2)) >> (n & 3) * 2 & 3; break;
    case 3: i = tx(a + (n >> 1)) >> (n & 1) * 4 & 15; break;
    case 4: i = tx(a + n); break;
    case 5: {
        u32 b = a + ((t >> 2) * (w >> 2) + (s >> 2)) * 4, x = tx16(0x20000 + ((b & 0x1ffff) >> 1) + (b >= 0x40000 ? 0x10000 : 0)), cp = pb + (x & 0x3fff) * 4; i = tx(b + (t & 3)) >> (s & 3) * 2 & 3;
        u32 A = 31 << 16; if (i < 2) return tp(cp + i * 2) | A;
        switch (x >> 14) { case 0: return i == 3 ? 0 : tp(cp + 4) | A; case 1: return i == 3 ? 0 : blend15(tp(cp), tp(cp + 2), 4, 4) | A; case 2: return tp(cp + i * 2) | A; default: return (i == 2 ? blend15(tp(cp), tp(cp + 2), 5, 3) : blend15(tp(cp), tp(cp + 2), 3, 5)) | A; } }
    case 6: i = tx(a + n); return tp(pb + (i & 7) * 2) | (i >> 3) << 16;
    case 7: i = tx16(a + n * 2); return (i & 0x7fff) | (i >> 15 ? 31 << 16 : 0);
    default: return 31 << 16;
    }
    return !i && c0 ? 0 : (tp(pb + i * 2) & 0x7fff) | 31 << 16;
}
static inline int up6(int v) { return v ? v * 2 + 1 : 0; }

// Smooth textures (only if FINE > 1): every texture on screen is decoded once and found again by its content
typedef struct Tex { u64 key; int w, h, k; u32 used, *px; u8 *full; } Tex;    // px, at k times the size (4, or 1 until that is ready): r | g << 8 | b << 16 (6 bits each) | alpha 0-31 << 24
#define TEXN 4096
static Tex cache[TEXN]; static u32 drawn;
static u64 hash(u64 h, u8 *const *bank, u32 a, u32 n, int shift, u32 banks) {      // texture memory comes in banks of 1 << shift bytes
    while (n) {
        u32 o = a & ((1u << shift) - 1), k = (1u << shift) - o; const u8 *p = a >> shift < banks ? bank[a >> shift] : 0; if (k > n) k = n;
        if (p) for (u32 i = 0; i + 8 <= k; i += 8) { u64 v; memcpy(&v, p + o + i, 8); h = (h ^ v) * 0x9e3779b97f4a7c15u; h ^= h >> 29; }
        a += k; n -= k;
    }
    return h;
}
static inline u32 px6(u32 c) { return c >> 16 & 31 ? up6(c & 31) | up6(c >> 5 & 31) << 8 | up6(c >> 10 & 31) << 16 | (c >> 16 & 31) << 24 : 0; }
static u32 value(u32 f, u32 pb, u32 v, int clear0) { return px6(f == 1 ? tp(pb + (v & 31) * 2) | ((v >> 5) * 4 + (v >> 6)) << 16 : f == 6 ? tp(pb + (v & 7) * 2) | (v >> 3) << 16 : !v && clear0 ? 0 : tp(pb + v * 2) | 31 << 16); }
static void bleed(u32 *px, int w, int h) {               // a clear pixel takes the colour of its neighbours, so that edges do not darken
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) if (!(px[y * w + x] >> 24)) for (int i = 0; i < 24; i++) {
        static const s8 D[24][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}, {2, 0}, {-2, 0}, {0, 2}, {0, -2}, {2, 1}, {2, -1}, {-2, 1}, {-2, -1}, {1, 2}, {1, -2}, {-1, 2}, {-1, -2}, {2, 2}, {2, -2}, {-2, 2}, {-2, -2}};
        int X = x + D[i][0], Y = y + D[i][1]; if (X < 0 || Y < 0 || X >= w || Y >= h || !(px[Y * w + X] >> 24)) continue; px[y * w + x] = px[Y * w + X] & 0xffffff; break; }
}
static u8 *holes(const u32 *px, int w, int h, int k) {   // which blocks of k x k have no clear pixel in them
    u8 *full = malloc(w * h); if (full) for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { u32 all = ~0u; for (int i = 0; i < k * k; i++) all &= px[(y * k + i / k) * w * k + x * k + i % k]; full[y * w + x] = all >> 24 == 31; }
    return full;
}
// Enlarging takes long, up to a tenth of a second for a new scene. So a thread of its own does it, and the picture is drawn with the small textures until then
typedef struct { Tex *t; u64 key, picture, card; u32 *raw, *px, w, h, f, pal[256]; u8 *full; } Load;
#define LOADN 1024
static Load loads[LOADN]; static u32 asked, put; static volatile u32 loaded; static void *toload;
static void enlarge(Load *l) {
    u32 *px = l->raw, w = l->w, h = l->h, runs = 0; const u8 *blocks; const u32 *let = zh_letters(l->picture, &runs, &blocks), *q = let;      // Chinese letters: take the small ones out, put large ones in below
    for (u32 r = 0; r < runs; r++, q += 2 + q[1]) for (u32 i = 0; i < q[1]; i++) px[q[0] + i] = l->pal[q[2 + i] & 255];
    bleed(px, w, h); if (!(l->px = four_times(px, w, h))) return;
    if (l->f == 4) card_colours(l->card, l->px, w, h);
    q = let; for (u32 r = 0; r < runs; r++, q += 2 + q[1]) for (u32 i = 0; i < q[1]; i++) {
        const u32 at = q[0] + i; const u8 *b = blocks + (q[2 + i] >> 8) * 16; u32 *o = l->px + at / w * w * 16 + at % w * 4, near = 0;
        for (int j = 0; j < 16; j++) if (b[j]) o[j / 4 * w * 4 + j % 4] = near = l->pal[b[j]];
        for (int j = 0; j < 16; j++) if (!b[j] && !(o[j / 4 * w * 4 + j % 4] >> 24)) o[j / 4 * w * 4 + j % 4] = near & 0xffffff;
    }
    l->full = holes(l->px, w, h, 4);
}
static size_t bytes;                                     // of all textures
#ifdef GPU
#define MOST 256u                                         // so many MB of them
static u32 *copy(const u32 *px, u32 n) { u32 *o = malloc(n * 4); return o ? memcpy(o, px, n * 4) : 0; }
#else
#define MOST 700u
#endif
static void drop(Tex *t) {
#ifdef GPU
    if (t->k) gl_upload(t - cache, 0, 0, 0, 0);
#endif
    bytes -= (size_t)t->w * t->h * t->k * t->k * 4; free(t->px); free(t->full); t->px = 0; t->full = 0;
}
static void swap_in(Load *l) {
    Tex *t = l->t; free(l->raw); if (!l->px || t->key != l->key) { free(l->px); free(l->full); return; }
    drop(t); t->k = 4; bytes += (size_t)t->w * t->h * 64;
#ifdef GPU
    gl_upload(t - cache, t->w * 4, t->h * 4, 4, l->px); free(l->full);
#else
    t->px = l->px; t->full = l->full;
#endif
}
static u32 fresh;                                        // pixels enlarged at once for this picture
static const Tex *texture(const Shape *p) {
    static const u8 BITS[8] = {0, 8, 2, 4, 8, 2, 8, 16}; static const u16 PAL[8] = {0, 64, 8, 32, 512, 0, 16, 0};
    u32 k = p->tex, w = 8 << (k >> 20 & 7), h = 8 << (k >> 23 & 7), f = k >> 26 & 7, a = (k & 0xffff) << 3, pb = p->pal << (f == 2 ? 3 : 4), n = w * h * BITS[f] / 8, pn = PAL[f];
    u64 key = hash((k & 0x1ff00000) + 1, texmem, a, n, 17, 4); const u64 picture = key; key ^= k >> 29 & 1;
    if (f == 5) { u32 x = 0x20000 + ((a & 0x1ffff) >> 1) + (a >= 0x40000 ? 0x10000 : 0), m = 0; key = hash(key, texmem, x, n / 2, 17, 4); for (u32 i = 0; i < n / 2; i += 2) { u32 v = tx16(x + i) & 0x3fff; if (v > m) m = v; } pn = 0; key = hash(key, texpal, pb, m * 4 + 8, 14, 6); }
    key = hash(key, texpal, pb, pn, 14, 6); if (!key) key = 1;
    Tex *t = 0; for (u32 i = 0; i < 8; i++) { Tex *c = &cache[(key + i) % TEXN]; if (c->key == key) { c->used = drawn; return c; } if (!t || c->used < t->used) t = c; }
    drop(t); *t = (Tex){0}; if (asked - put == LOADN) return 0;
    u32 *px = malloc(w * h * 4); const Poly q = {.tex = p->tex & ~0xf0000u, .pal = p->pal}; if (!px) return 0;
    for (u32 y = 0; y < h; y++) for (u32 x = 0; x < w; x++) px[y * w + x] = px6(texel(&q, x, y));
    t->key = key; t->w = w; t->h = h; t->k = 1; t->used = drawn; bytes += (size_t)w * h * 4;
#ifdef GPU                                               // the graphics chip enlarges it, unless it has letters in it or is a card
    u32 runs = 0; const u8 *blocks; if (!zh_letters(picture, &runs, &blocks) && !(f == 4 && card_known(hash(picture, texpal, pb, pn, 14, 6)))) { bleed(px, w, h); gl_upload(t - cache, w, h, 1, px); t->k = 4; bytes += (size_t)w * h * 60; return t; }
#else
    if (!(t->px = malloc(w * h * 4))) { free(px); *t = (Tex){0}; return 0; } memcpy(t->px, px, w * h * 4);
#endif
    Load *l = &loads[asked & (LOADN - 1)]; *l = (Load){.t = t, .key = key, .picture = picture, .card = f == 4 ? hash(picture, texpal, pb, pn, 14, 6) : 0, .raw = px, .w = w, .h = h, .f = f}; for (u32 i = 0; i < 256; i++) l->pal[i] = value(f, pb, i, k >> 29 & 1);
    if (asked == put && fresh + w * h <= 40000) { fresh += w * h; enlarge(l); swap_in(l); }       // little enough to be done in time
#ifdef GPU
    else { u32 *small = copy(px, w * h); if (small) bleed(small, w, h), gl_upload(t - cache, w, h, 0, small); asked++; ReleaseSemaphore(toload, 1, 0); }
#else
    else { bleed(t->px, w, h); t->full = holes(t->px, w, h, 1); asked++; ReleaseSemaphore(toload, 1, 0); }
#endif
    for (u32 age = 600; bytes > MOST << 20 && age > 16; age /= 2) for (int i = 0; i < TEXN; i++) if (cache[i].k && drawn - cache[i].used > age) { drop(&cache[i]); cache[i] = (Tex){0}; }
    return t->k ? t : 0;
}
static unsigned long loader(void *x) { for (;;) { WaitForSingleObject(toload, ~0u); enlarge(&loads[loaded & (LOADN - 1)]); __sync_synchronize(); loaded++; } return 0; }
static inline int wrap(int s, int w, int rep, int flip) { if (!rep) return s < 0 ? 0 : s >= w ? w - 1 : s; return flip && s & w ? w - 1 - (s & (w - 1)) : s & (w - 1); }
static u32 smooth(const Tex *T, u32 k, float s, float t, const int *box) {      // between 2 x 2 pixels of the picture at 4 times its size, none of them outside of box
    const int K = T->k; s = s * K - K * .5f; t = t * K - K * .5f; int x = (int)floorf(s), y = (int)floorf(t); __m128 a = _mm_set1_ps(s - x), b = _mm_set1_ps(t - y);
    #define IN(v, lo, hi) ((v) < (lo) ? (lo) : (v) > (hi) ? (hi) : (v))
    int X[2], Y[2]; for (int i = 0; i < 2; i++) { X[i] = wrap(IN(x + i, box[0], box[1]), T->w * K, k >> 16 & 1, k >> 18 & 1); Y[i] = wrap(IN(y + i, box[2], box[3]), T->h * K, k >> 17 & 1, k >> 19 & 1) * T->w * K; }
    #define PX(i, j) _mm_cvtepi32_ps(_mm_cvtepu8_epi32(_mm_cvtsi32_si128(T->px[Y[j] + X[i]])))
    __m128 p = PX(0, 0), q = PX(0, 1); p = _mm_add_ps(p, _mm_mul_ps(_mm_sub_ps(PX(1, 0), p), a)); q = _mm_add_ps(q, _mm_mul_ps(_mm_sub_ps(PX(1, 1), q), a)); p = _mm_add_ps(p, _mm_mul_ps(_mm_sub_ps(q, p), b));
    u32 c = _mm_cvtsi128_si32(_mm_shuffle_epi8(_mm_cvtps_epi32(p), _mm_set1_epi32(0x0c080400))), f = k >> 26 & 7;
    return f == 1 || f == 6 ? c : c >> 24 > 15 ? c | 31u << 24 : 0;            // fully clear or fully solid textures stay that way
}
static u32 blend8(u32 a, u32 b, float k) { u32 r = 0; k = k < 0 ? 0 : k / 8; for (int i = 0; i < 24; i += 8) { int x = a >> i & 63, y = b >> i & 63; r |= (u32)(x + (y - x) * k + .5f) << i; } return r; }
// What is the same for all pixels of a polygon. In v, w is 1 / w and s, t and c are already divided by w, as they are interpolated that way
typedef struct { Vtx v[10]; const Tex *T; int n, y0, y1, Z, box[4]; u32 attr, tex, pal, zc[2]; u8 pa, id, md, fmt, wire, shadow, solid; } Face;
static Face face[MAXP]; static Poly poly[MAXP]; static u32 (*gx_hi)[W_], wdepth; static u16 own[H_][W_];         // own: the solid polygon that is in front at this pixel; painted when all of them are known
static __m128i toonv[32], shine[32], toon2[32], shine2[32]; static u32 aref; static int d3c, ids, res = HR;      // 2: the same as 16-bit numbers; ids: polygon numbers are needed later
static int nohole(const Tex *T, u32 k, const float *lo, const float *hi, const int *box) {       // the part of the texture between lo and hi has no clear pixels
    const int K = T->k; int a[2], b[2]; if (!T->full) return 0;
    for (int i = 0; i < 2; i++) {
        const int n = (i ? T->h : T->w) * K; a[i] = (int)floorf(lo[i] * K / 16 - K * .5f) - 1; b[i] = (int)floorf(hi[i] * K / 16 - K * .5f) + 2; a[i] = IN(a[i], box[i * 2], box[i * 2 + 1]); b[i] = IN(b[i], box[i * 2], box[i * 2 + 1]);
        if (!(k >> (16 + i) & 1)) a[i] = IN(a[i], 0, n - 1), b[i] = IN(b[i], 0, n - 1); else if (a[i] < 0 || b[i] >= n) a[i] = 0, b[i] = n - 1;
    }
    for (int y = a[1] / K; y <= b[1] / K; y++) if (memchr(T->full + y * T->w + a[0] / K, 0, b[0] / K - a[0] / K + 1)) return 0;
    return 1;
}
static void prepare(Face *f, const Poly *p, const Tex *T, int Z, const u32 *zc) {
    *f = (Face){.T = T, .Z = Z, .zc = {zc[0], zc[1]}, .n = p->n, .y0 = p->y0, .y1 = p->y1 > p->y0 ? p->y1 : p->y0 + res, .attr = p->attr, .tex = p->tex, .pal = p->pal, .box = {-100000, 100000, -100000, 100000}, .pa = p->attr >> 16 & 31, .id = p->attr >> 24 & 63, .md = p->attr >> 4 & 3, .fmt = d3c & 1 ? p->tex >> 26 & 7 : 0};
    if (!f->pa) f->wire = 1, f->pa = 31;
    f->shadow = f->md == 3; f->solid = !f->wire && !f->shadow && f->pa == 31 && aref < 31 && !(p->attr >> 14 & 1) && (!f->fmt || f->md == 1);
    if (T || Z) {                                        // flat pictures are cut from larger sheets: do not mix in what lies next to them
        float lo[2] = {1e9, 1e9}, hi[2] = {-1e9, -1e9}; int flat = 1;
        for (int i = 0; i < p->n; i++) { const Vtx *v = &p->v[i]; flat &= fabsf(v->w - p->v[0].w) < 1e-4f * v->w; lo[0] = fminf(lo[0], v->s); hi[0] = fmaxf(hi[0], v->s); lo[1] = fminf(lo[1], v->t); hi[1] = fmaxf(hi[1], v->t); }
        if (flat) for (int i = 0; i < 2; i++) { int *b = f->box + i * 2; b[0] = (int)floorf(lo[i] / 16 + .01f) * 4; b[1] = (int)ceilf(hi[i] / 16 - .01f) * 4 - 4; if (b[1] < b[0]) b[1] = b[0]; }
#ifndef GPU
        if (T && T->k == 1) for (int i = 0; i < 4; i++) f->box[i] >>= 2;
#endif
        if (T && f->fmt != 1 && f->fmt != 6 && !f->wire && f->md != 3 && f->pa == 31 && aref < 31 && !(p->attr >> 14 & 1)) f->solid |= nohole(T, p->tex, lo, hi, f->box);
    }
    for (int i = 0; i < p->n; i++) { Vtx v = p->v[i]; v.w = 1 / v.w; v.s *= v.w; v.t *= v.w; for (int c = 0; c < 3; c++) v.c[c] *= v.w; f->v[i] = v; }
}
static inline int span(const Face *p, int y, Vtx *e, float *ex) {      // the two ends of a row; 0 if the polygon has nothing there
    int at[2] = {-1, -1}; float ks[2] = {0}; ex[0] = 1e9; ex[1] = -1e9;
    if (p->v[0].y == p->y0 && p->y1 == p->y0 + HR) { int line = 1; for (int i = 1; i < p->n; i++) line &= p->v[i].y == p->v[0].y; if (line) { for (int i = 0; i < p->n; i++) { if (p->v[i].x < ex[0]) ex[0] = p->v[i].x, e[0] = p->v[i]; if (p->v[i].x > ex[1]) ex[1] = p->v[i].x, e[1] = p->v[i]; } return 1; } }
    for (int i = 0; i < p->n; i++) {
        const Vtx *a = &p->v[i], *b = &p->v[i + 1 < p->n ? i + 1 : 0]; if (a->y == b->y || (a->y < b->y ? y < a->y || y >= b->y : y < b->y || y >= a->y)) continue;
        const float k = (y - a->y) / (b->y - a->y), x = a->x + (b->x - a->x) * k;
        if (x < ex[0]) ex[0] = x, at[0] = i, ks[0] = k;
        if (x > ex[1]) ex[1] = x, at[1] = i, ks[1] = k;
    }
    if (at[0] < 0) return 0;
    for (int j = 0; j < 2; j++) e[j] = lerp(&p->v[at[j]], &p->v[at[j] + 1 < p->n ? at[j] + 1 : 0], ks[j]);
    return 1;
}
#define ROWS(p) for (int y = p->y0 < top ? top : p->y0; y < p->y1 && y < end; y++) { Vtx e[2] = {0}; float ex[2]; if (!span(p, y, e, ex)) continue; \
    int xl = (int)floorf(ex[0] + .5f), xr = (int)floorf(ex[1] + .5f); if (xr <= xl) xr = xl + 1; \
    float len = ex[1] - ex[0]; if (len < 1) len = 1; if (xl < 0) xl = 0; if (xr > W_) xr = W_; const int left = (int)floorf(ex[0] + .5f), right = (int)floorf(ex[1] + .5f) > left ? (int)floorf(ex[1] + .5f) - 1 : left; (void)right;
static inline __m128 depth4(int x, const Vtx *e, const float *ex, float len) {    // how far away 4 pixels are
    const __m128 one = _mm_set1_ps(1), k = _mm_min_ps(_mm_max_ps(_mm_div_ps(_mm_sub_ps(_mm_cvtepi32_ps(_mm_add_epi32(_mm_set1_epi32(x), _mm_setr_epi32(0, 1, 2, 3))), _mm_set1_ps(ex[0])), _mm_set1_ps(len)), _mm_setzero_ps()), one);
    #define ALONG(f) _mm_add_ps(_mm_set1_ps(e[0].f), _mm_mul_ps(_mm_set1_ps(e[1].f - e[0].f), k))
    return wdepth ? _mm_mul_ps(_mm_div_ps(one, ALONG(w)), _mm_set1_ps(4096)) : ALONG(z);
}
static inline __m128i within(int x, int xl, int xr) { const __m128i X = _mm_add_epi32(_mm_set1_epi32(x), _mm_setr_epi32(0, 1, 2, 3)); return _mm_and_si128(_mm_cmpgt_epi32(X, _mm_set1_epi32(xl - 1)), _mm_cmplt_epi32(X, _mm_set1_epi32(xr))); }
static inline u32 shade(const Face *p, const Vtx *e, float k) {        // the colour of a pixel, alpha 0-31 in the top byte
    const __m128 K = _mm_set1_ps(k); const float w = 1 / (e[0].w + (e[1].w - e[0].w) * k); const __m128 a = _mm_loadu_ps(&e[0].t); __m128i c;
    c = _mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(_mm_add_ps(a, _mm_mul_ps(_mm_sub_ps(_mm_loadu_ps(&e[1].t), a), K)), _mm_set1_ps(w)), _mm_set1_ps(.02f)));
    c = _mm_shuffle_epi32(_mm_min_epi32(_mm_max_epi32(c, _mm_setzero_si128()), _mm_set1_epi32(31)), 0xf9);         // t, r, g, b -> r, g, b, b
    const int c0 = _mm_cvtsi128_si32(c);
    if (p->md == 2) c = toonv[c0]; else c = _mm_sub_epi32(_mm_add_epi32(c, c), _mm_cmpgt_epi32(c, _mm_setzero_si128()));      // 5 bits to 6
    int al = p->pa;
    if (p->fmt) {
        const float s = (e[0].s + (e[1].s - e[0].s) * k) * w, t = (e[0].t + (e[1].t - e[0].t) * k) * w; u32 v, ta;
        if (p->Z) { float f = zh_smooth(p->Z, s / 16, t / 16, p->box); v = p->Z == 3 ? f < 11 ? 0 : p->zc[1] : f < 3.5f ? 0 : blend8(p->zc[0], p->zc[1], f - 7) | 31u << 24; }
        else if (p->T) v = smooth(p->T, p->tex, s / 16, t / 16, p->box);
        else { const Poly q = {.tex = p->tex, .pal = p->pal}; v = texel(&q, (int)floorf((s + .1f) / 16), (int)floorf((t + .1f) / 16)); v = px6(v); }
        ta = v >> 24; const __m128i tc = _mm_cvtepu8_epi32(_mm_cvtsi32_si128(v)), one = _mm_set1_epi32(1);
        if (p->md == 1) { int o[4], m[4]; _mm_storeu_si128((__m128i *)o, c); _mm_storeu_si128((__m128i *)m, tc); for (int i = 0; i < 3; i++) o[i] = (m[i] * ta + o[i] * (31 - ta)) / 31; c = _mm_loadu_si128((__m128i *)o); }
        else { al = ((ta + 1) * (al + 1) - 1) >> 5; c = _mm_srli_epi32(_mm_sub_epi32(_mm_mullo_epi16(_mm_add_epi32(tc, one), _mm_add_epi32(c, one)), one), 6); }
    }
    if (p->md == 2 && d3c >> 1 & 1) c = _mm_min_epi32(_mm_add_epi32(c, shine[c0]), _mm_set1_epi32(63));
    return (_mm_cvtsi128_si32(_mm_shuffle_epi8(c, _mm_set1_epi32(0x0c080400))) & 0xffffff) | (u32)al << 24;
}
static inline __m128i fold(__m128i v, int n, u32 rep, int lo, int hi) {      // wrap() for four; rep: bit 0 repeat, bit 2 every other one mirrored
    const __m128i z = _mm_setzero_si128(), n1 = _mm_set1_epi32(n - 1); v = _mm_min_epi32(_mm_max_epi32(v, _mm_set1_epi32(lo)), _mm_set1_epi32(hi)); if (!(rep & 1)) return _mm_min_epi32(_mm_max_epi32(v, z), n1);
    return _mm_xor_si128(_mm_and_si128(v, n1), rep & 4 ? _mm_and_si128(_mm_cmpgt_epi32(_mm_and_si128(v, _mm_set1_epi32(n)), z), n1) : z);
}
static inline __m128i shade4(const Face *p, const Vtx *e, const float *ex, float len, int x, int m) {     // shade() for the pixels of mask m out of four
    if (p->md == 1 || (p->fmt && !p->T)) { u32 o[4] = {0}; for (; m; m &= m - 1) { const int i = __builtin_ctz(m); float k = (x + i - ex[0]) / len; o[i] = shade(p, e, k < 0 ? 0 : k > 1 ? 1 : k); } return _mm_loadu_si128((__m128i *)o); }
    const __m128 one = _mm_set1_ps(1), k = _mm_min_ps(_mm_max_ps(_mm_div_ps(_mm_sub_ps(_mm_cvtepi32_ps(_mm_add_epi32(_mm_set1_epi32(x), _mm_setr_epi32(0, 1, 2, 3))), _mm_set1_ps(ex[0])), _mm_set1_ps(len)), _mm_setzero_ps()), one), w = _mm_div_ps(one, ALONG(w));
    const __m128i zero = _mm_setzero_si128(), last = _mm_set1_epi64x(0xffffull << 48); __m128i c01, c23, l01 = zero, l23 = zero;
    #define CH(i) _mm_min_epi32(_mm_max_epi32(_mm_cvttps_epi32(_mm_add_ps(_mm_mul_ps(ALONG(c[i]), w), _mm_set1_ps(.02f))), zero), _mm_set1_epi32(31))
    __m128i r = CH(0);
    if (p->md == 2) { const int a = _mm_cvtsi128_si32(r), b = _mm_extract_epi32(r, 1), c = _mm_extract_epi32(r, 2), d = _mm_extract_epi32(r, 3); c01 = _mm_unpacklo_epi64(toon2[a], toon2[b]); c23 = _mm_unpacklo_epi64(toon2[c], toon2[d]); if (d3c >> 1 & 1) l01 = _mm_unpacklo_epi64(shine2[a], shine2[b]), l23 = _mm_unpacklo_epi64(shine2[c], shine2[d]); }
    else {
        __m128i g = CH(1), b = CH(2), rg = _mm_or_si128(r, _mm_slli_epi32(g, 16)); rg = _mm_sub_epi16(_mm_add_epi16(rg, rg), _mm_cmpgt_epi16(rg, zero)); b = _mm_sub_epi16(_mm_add_epi16(b, b), _mm_cmpgt_epi16(b, zero));
        c01 = _mm_unpacklo_epi32(rg, b); c23 = _mm_unpackhi_epi32(rg, b);
    }
    const __m128i pa = _mm_set1_epi64x((u64)p->pa << 48); c01 = _mm_or_si128(c01, pa); c23 = _mm_or_si128(c23, pa);
    if (p->fmt) {
        const Tex *T = p->T; const int W = T->w * T->k, H = T->h * T->k, solid = p->fmt != 1 && p->fmt != 6; const __m128 q = _mm_set1_ps(T->k / 16.f), two = _mm_set1_ps(T->k * .5f), s = _mm_sub_ps(_mm_mul_ps(_mm_mul_ps(ALONG(s), w), q), two), t = _mm_sub_ps(_mm_mul_ps(_mm_mul_ps(ALONG(t), w), q), two), fs = _mm_floor_ps(s), ft = _mm_floor_ps(t);
        int X[4], X1[4], Y[4], Y1[4], fx[4], fy[4]; const __m128i i1 = _mm_set1_epi32(1), xi = _mm_cvttps_epi32(fs), yi = _mm_cvttps_epi32(ft), ww = _mm_set1_epi32(W);
        _mm_storeu_si128((__m128i *)X, fold(xi, W, p->tex >> 16, p->box[0], p->box[1])); _mm_storeu_si128((__m128i *)X1, fold(_mm_add_epi32(xi, i1), W, p->tex >> 16, p->box[0], p->box[1]));
        _mm_storeu_si128((__m128i *)Y, _mm_mullo_epi32(fold(yi, H, p->tex >> 17, p->box[2], p->box[3]), ww)); _mm_storeu_si128((__m128i *)Y1, _mm_mullo_epi32(fold(_mm_add_epi32(yi, i1), H, p->tex >> 17, p->box[2], p->box[3]), ww));
        #define WEIGHT(a, b) ({ const __m128i f = _mm_cvtps_epi32(_mm_mul_ps(_mm_sub_ps(a, b), _mm_set1_ps(128))); _mm_or_si128(_mm_sub_epi32(_mm_set1_epi32(128), f), _mm_slli_epi32(f, 16)); })      // 128 - f and f, 16 bits each
        _mm_storeu_si128((__m128i *)fx, WEIGHT(s, fs)); _mm_storeu_si128((__m128i *)fy, WEIGHT(t, ft));
        __m128i o[4] = {zero, zero, zero, zero};
        for (; m; m &= m - 1) {
            const int i = __builtin_ctz(m); const u32 *a = T->px + Y[i], *b = T->px + Y1[i];
            const __m128i u = _mm_unpacklo_epi8(X1[i] == X[i] + 1 ? _mm_loadl_epi64((__m128i *)(a + X[i])) : _mm_unpacklo_epi32(_mm_cvtsi32_si128(a[X[i]]), _mm_cvtsi32_si128(a[X1[i]])), zero), v = _mm_unpacklo_epi8(X1[i] == X[i] + 1 ? _mm_loadl_epi64((__m128i *)(b + X[i])) : _mm_unpacklo_epi32(_mm_cvtsi32_si128(b[X[i]]), _mm_cvtsi32_si128(b[X1[i]])), zero);
            const __m128i h = _mm_add_epi16(_mm_mullo_epi16(u, _mm_set1_epi16(fy[i])), _mm_mullo_epi16(v, _mm_set1_epi16(fy[i] >> 16)));      // up to 63 * 128
            o[i] = _mm_srli_epi32(_mm_add_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(h, _mm_unpackhi_epi64(h, h)), _mm_set1_epi32(fx[i])), _mm_set1_epi32(8192)), 14);
        }
        const __m128i one16 = _mm_set1_epi16(1); __m128i t01 = _mm_packs_epi32(o[0], o[1]), t23 = _mm_packs_epi32(o[2], o[3]);
        if (solid) { const __m128i mid = _mm_set1_epi16(15), full = _mm_set1_epi16(31); t01 = _mm_blendv_epi8(t01, _mm_and_si128(_mm_cmpgt_epi16(t01, mid), full), last); t23 = _mm_blendv_epi8(t23, _mm_and_si128(_mm_cmpgt_epi16(t23, mid), full), last); }      // fully clear or fully solid textures stay that way
        #define TIMES(c, t) ({ const __m128i v = _mm_sub_epi16(_mm_mullo_epi16(_mm_add_epi16(c, one16), _mm_add_epi16(t, one16)), one16); _mm_srli_epi16(_mm_add_epi16(v, _mm_and_si128(v, last)), 6); })
        c01 = TIMES(c01, t01); c23 = TIMES(c23, t23);
    }
    const __m128i top = _mm_set1_epi16(63); return _mm_packus_epi16(_mm_min_epi16(_mm_add_epi16(c01, l01), top), _mm_min_epi16(_mm_add_epi16(c23, l23), top));
}
static void cover(const Face *p, int me, int top, int end) {       // a solid polygon, first round: only where it is in front
    ROWS(p)
        for (int x = xl & ~3; x < xr; x += 4) {
            const __m128 z = depth4(x, e, ex, len), old = _mm_loadu_ps(&zb[y][x]), m = _mm_and_ps(_mm_cmplt_ps(z, old), _mm_castsi128_ps(within(x, xl, xr))); if (!_mm_movemask_ps(m)) continue;
            _mm_storeu_ps(&zb[y][x], _mm_blendv_ps(old, z, m)); const __m128i o = _mm_loadl_epi64((__m128i *)&own[y][x]), mi = _mm_castps_si128(m); _mm_storel_epi64((__m128i *)&own[y][x], _mm_blendv_epi8(o, _mm_set1_epi16(me), _mm_packs_epi32(mi, mi)));
        }
    }
}
static void paint(const Face *p, int me, int top, int end) {       // second round: its colours, where nothing came in front of it
    ROWS(p) (void)left;
        for (int x = xl & ~3; x < xr; x += 4) {
            const __m128i m = _mm_cvtepi16_epi32(_mm_cmpeq_epi16(_mm_loadl_epi64((__m128i *)&own[y][x]), _mm_set1_epi16(me))), *o = (__m128i *)&gx_hi[y][x]; int k = _mm_movemask_ps(_mm_castsi128_ps(m)); if (!k) continue;
            _mm_storeu_si128((__m128i *)o, _mm_blendv_epi8(_mm_loadu_si128(o), shade4(p, e, ex, len, x, k), m));
            if (ids) for (; k; k &= k - 1) { const int X = x + __builtin_ctz(k); idop[y][X] = p->id; edge[y][X] = 1; fogf[y][X] = p->attr >> 15 & 1; }
        }
    }
}
static void draw(const Face *p, u32 dc, int me, int top, int end) {        // all others; only rows top to end. me: the place in the DS's order, at the same depth the first one wins
    const u32 at = p->attr, id = p->id; const __m128 tol = _mm_set1_ps(wdepth ? 0xff : 0x200), sign = _mm_set1_ps(-0.f);
    ROWS(p)
        for (int X = xl & ~3; X < xr; X += 4) {
            const __m128 z4 = depth4(X, e, ex, len), old = _mm_loadu_ps(&zb[y][X]); float z[4]; _mm_storeu_ps(z, z4);
            const int in = _mm_movemask_ps(_mm_castsi128_ps(within(X, xl, xr))), pass = _mm_movemask_ps(at >> 14 & 1 ? _mm_cmple_ps(_mm_andnot_ps(sign, _mm_sub_ps(z4, old)), tol) : _mm_or_ps(_mm_cmplt_ps(z4, old), _mm_and_ps(_mm_cmpeq_ps(z4, old), _mm_castsi128_ps(({ const __m128i o = _mm_cvtepi16_epi32(_mm_loadl_epi64((__m128i *)&own[y][X])); _mm_cmpgt_epi32(o, _mm_set1_epi32(me)); })))));
            int m = p->shadow && !id ? in : in & pass; if (!m) continue; u32 cs[4]; if (!(p->shadow && !id)) _mm_storeu_si128((__m128i *)cs, shade4(p, e, ex, len, X, m));
            for (; m; m &= m - 1) {
                const int i = __builtin_ctz(m), x = X + i;
                if (p->wire && x != left && x != right && y != p->y0 && y != p->y1 - 1) continue;
                if (p->shadow) { if (!id) { if (!(pass >> i & 1)) sten[y][x] = 1; continue; } if (!sten[y][x] || idop[y][x] == id) continue; }
                u32 c = cs[i]; int al = c >> 24;
                if (al <= (int)aref) continue;
                if (al < 31 || p->shadow) {
                    if (idtr[y][x] == (id | 64)) continue;
                    u32 d = gx_hi[y][x], da = d >> 24;
                    if (da && dc >> 3 & 1) { u32 r = 0; for (int k = 0; k < 24; k += 8) r |= ((c >> k & 63) * (al + 1) + (d >> k & 63) * (31 - al)) >> 5 << k; c = r; if ((int)da > al) al = da; }
                    idtr[y][x] = id | 64; if (at >> 11 & 1) zb[y][x] = z[i]; fogf[y][x] &= at >> 15;
                } else { zb[y][x] = z[i]; idop[y][x] = id; idtr[y][x] = 0; edge[y][x] = 1; fogf[y][x] = at >> 15 & 1; own[y][x] = 0xffff; }
                gx_hi[y][x] = (c & 0xffffff) | (u32)al << 24;
            }
        }
    }
}
static int istrans(const Poly *p, u32 dc) { u32 a = p->attr >> 16 & 31, f = p->tex >> 26 & 7; return (a && a < 31) || (dc & 1 && (f == 1 || f == 6) && (p->attr >> 4 & 3) != 1) || (p->attr >> 4 & 3) == 3; }
static int bydepth(const void *a, const void *b) { const int i = *(const int *)a, j = *(const int *)b; const Poly *p = poly + i, *q_ = poly + j; int d = p->y1 / res - q_->y1 / res; if (!d) d = p->y0 / res - q_->y0 / res; return d ? d : i - j; }

// ---- pictures in between ----
// The game draws a fight 30 times a second, and scenes with 3D on both screens only 15 times for each. A shape that is in two pictures one after the other
// is drawn on its way from the one place to the other as well, so that each screen moves in every frame. The game knows nothing of it. The price: what is seen comes up to 3 frames late.
static int centre(const Shape *s, float *o) { float x = 0, y = 0, w = 0; for (int i = 0; i < s->n; i++) x += s->v[i].x, y += s->v[i].y, w += s->v[i].w; if (w <= 0) return 0; o[0] = x / w; o[1] = y / w; return 1; }
static float way(const Shape *a, const Shape *b, float *d) { float p[2], q[2]; d[0] = d[1] = 0; if (centre(a, p) && centre(b, q)) d[0] = q[0] - p[0], d[1] = q[1] - p[1]; return fmaxf(fabsf(d[0]), fabsf(d[1])); }      // 2 = the whole screen
static int level(const Shape *a, const Shape *b) { for (int i = 0; i < a->n; i++) if (fabsf(a->v[i].w - b->v[0].w) > 1e-4f * b->v[0].w || fabsf(b->v[i].w - b->v[0].w) > 1e-4f * b->v[0].w) return 0; return 1; }     // part of a menu, not of a scene
static int listed(const Shape *s, int n, const u8 *taken, int l, int *at, u8 *many) {      // the shapes left over, in their order; many: one of at least four in a row that are the same, like smoke or tiles
    int m = 0; for (int i = 0; i < n; i++) if (taken ? !taken[i] : s[i].to < 0) at[m++] = i;
    for (int i = 0, k; i < m; i = k) { for (k = i + 1; k < m && at[k] == at[k - 1] + 1 && s[at[k]].key[l] == s[at[i]].key[l]; k++) {} memset(many + i, k - i > 3, k - i); }
    return m;
}
static void match(const Pic *A, Pic *B) {               // finds the shapes of B in A
    static int first[4096]; static u16 na[4096], nb[4096]; static u8 taken[MAXS], ma[MAXS], mb[MAXS]; static int a[MAXS], b[MAXS], to[MAXS]; const Shape *P = A->s; Shape *Q = B->s; float d[2], e[2];
    memset(taken, 0, A->n); for (int i = 0; i < B->n; i++) Q[i].to = -1;
    #define PAIR(i, k) (Q[i].to = (k), taken[k] = 1)
    for (int step = 0; step < 4; step++) {
        const int l = (int[]){0, 0, 2, 1}[step];         // 0: the same place in the model and in the texture, 2: only in the texture, 1: only in the model
        if (step == 0 || step == 3) {                    // there is only one like it: most parts of the models
            memset(na, 0, sizeof na); memset(nb, 0, sizeof nb);
            for (int i = 0; i < A->n; i++) if (!taken[i]) { const u32 h = P[i].key[l] >> 20; na[h]++; first[h] = i; }
            for (int i = 0; i < B->n; i++) if (Q[i].to < 0) nb[Q[i].key[l] >> 20]++;
            for (int i = 0; i < B->n; i++) if (Q[i].to < 0) { const u32 h = Q[i].key[l] >> 20; if (na[h] == 1 && nb[h] == 1 && P[first[h]].key[l] == Q[i].key[l]) PAIR(i, first[h]); }
            continue;
        }
        const int n = listed(P, A->n, taken, l, a, ma), m = listed(Q, B->n, 0, l, b, mb); int tries = 200000;       // the others in the order they are drawn in, like the digits of a number
        for (int i = 0; i < m; i++) to[i] = -1;
        for (int i = 0, j = 0; i < n && j < m && tries > 0;) {
            #define SAME(x, y) (P[a[x]].key[l] == Q[b[y]].key[l])
            if (SAME(i, j)) { to[j++] = i++; continue; }
            int s = 1, x = 0; for (; s < 64; s++) { for (x = 0; x <= s; x++) if (tries--, i + x < n && j + s - x < m && SAME(i + x, j + s - x) && (i + x + 1 >= n || j + s - x + 1 >= m || SAME(i + x + 1, j + s - x + 1))) break; if (x <= s) break; }
            if (s < 64) i += x, j += s - x; else i++, j++;
        }
        for (int j = 0; j < m; j++) {
            if (mb[j]) {                                 // the nearest one
                int best = -1; float near = .15f; for (int i = 0; i < n; i++) if (ma[i] && !taken[a[i]] && SAME(i, j)) { const float f = way(&P[a[i]], &Q[b[j]], d); if (f < near) near = f, best = i; }
                if (best >= 0) PAIR(b[j], a[best]);
            } else if (to[j] >= 0 && !ma[to[j]]) {       // far away only together with the one before or after it
                const float f = way(&P[a[to[j]]], &Q[b[j]], d); int ok = f < .3f;
                for (int k = j - 1; !ok && f < 1.2f && k <= j + 1; k += 2) if (k >= 0 && k < m && to[k] >= 0) { way(&P[a[to[k]]], &Q[b[k]], e); ok = fabsf(d[0] - e[0]) < .05f && fabsf(d[1] - e[1]) < .05f; }
                if (ok) PAIR(b[j], a[to[j]]);
            }
        }
    }
    int found = 0, seen = 0, deep = 0, far = 0;
    for (int i = 0; i < B->n; i++) { float c[2]; if (!centre(&Q[i], c) || fabsf(c[0]) > 1 || fabsf(c[1]) > 1) continue; seen++; if (Q[i].to < 0) continue; found++; if (!level(&P[Q[i].to], &Q[i])) deep++, far += way(&P[Q[i].to], &Q[i], d) > .3f; }
    B->from = A->id; B->cut = found * 2 < seen || far * 2 > deep;        // another view: nothing lies between them. Measured in the first fight: the camera moves up to .29 from picture to picture, and cuts begin at .33
}
#ifdef GPU
static void hand(const u8 *io, u32 dc, const int *op, int no, const int *tr, int nt, int layer);
#endif
static void render(const Pic *A, const Pic *B, float t, u32 (*hi)[W_], int layer) {      // B, or what lies between A and B if t < 1. layer: for the graphics chip, hi is 0 then
    const u8 *io = B->io - 0x330; u32 dc = d3c, cc = R32(io, 0x350), cz = R16(io, 0x354) & 0x7fff, back = up6(cc & 31) | up6(cc >> 5 & 31) << 8 | up6(cc >> 10 & 31) << 16 | (cc >> 16 & 31) << 24;
    static int tr[MAXP], op[MAXP]; int nt = 0, no = 0, n = 0; float z0 = cz * 0x200 + (cz == 0x7fff ? 0x1ff : 0);
    gx_hi = hi; res = hi ? HR : FINE; wdepth = B->wdepth; aref = dc >> 2 & 1 ? io[0x340] & 31 : 0; ids = dc >> 5 & 5; int inorder = 0;       // inorder: some need what was drawn before them
    for (int i = 0; i < 32; i++) { const u32 c = R16(io, 0x380 + i * 2); const __m128i v = _mm_setr_epi32(up6(c & 31), up6(c >> 5 & 31), up6(c >> 10 & 31), 0), o = _mm_setzero_si128(); shine[i] = v; toonv[i] = dc >> 1 & 1 ? _mm_setr_epi32(up6(i), up6(i), up6(i), 0) : v; shine2[i] = _mm_packs_epi32(v, o); toon2[i] = _mm_packs_epi32(toonv[i], o); }
    for (int i = 0; i < B->n && n < MAXP; i++) {
        const Shape *s = &B->s[i]; const Vtx *v = s->v; Vtx q[4];
        if (t < 1 && s->to >= 0) {
            const Shape *a = &A->s[s->to]; const float ws = 32 << (s->tex >> 20 & 7), ht = 32 << (s->tex >> 23 & 7); int jump = a->key[2] != s->key[2]; v = q;       // a quarter of the texture
            for (int j = 0; j < s->n; j++) { q[j] = lerp(&a->v[j], &s->v[j], t); jump |= fabsf(a->v[j].s - s->v[j].s) > ws || fabsf(a->v[j].t - s->v[j].t) > ht; }
            if (jump) for (int j = 0; j < s->n; j++) q[j].s = s->v[j].s, q[j].t = s->v[j].t;
        }
        Poly *p = &poly[n]; p->tex = s->tex; p->pal = s->pal; if (!polygon(p, v, s->n, s->attr, s->vp, wdepth, res)) continue;
        const int md = s->attr >> 4 & 3; ids |= md == 3; prepare(&face[n], p, FINE > HR && hi ? 0 : s->T, FINE > HR && hi ? 0 : s->Z, s->zc);
        if (istrans(p, dc)) tr[nt++] = n; else op[no++] = n, inorder |= s->attr >> 14 & 1 || md == 3;
        n++;
    }
    qsort(op, no, sizeof *op, bydepth);                          // the DS always draws solid shapes in order of their bottom edge; ties in depth depend on it
    if (!(B->swap & 1)) qsort(tr, nt, sizeof *tr, bydepth);
#ifdef GPU
    if (!hi) { hand(io, dc, op, no, tr, nt, layer); return; }
#endif
    #pragma omp parallel for schedule(dynamic) num_threads(HR > 1 ? 8 : 1)
    for (int s = 0; s < 24; s++) {                               // 24 strips that do not depend on each other
        const int top = s * H_ / 24, end = (s + 1) * H_ / 24, n = (end - top) * W_; int mask = 0;
        for (int i = 0; i < n; i++) { gx_hi[top][i] = back; zb[top][i] = z0; }
        memset(idop[top], cc >> 24 & 63, n); memset(idtr[top], 0, n); memset(sten[top], 0, n); memset(fogf[top], cc >> 15 & 1, n); memset(edge[top], 0, n);
        memset(own[top], 255, n * 2);
        for (int k = 0; k < (inorder ? 1 : 2); k++) for (int i = 0; i < no; i++) { const Face *f = &face[op[i]]; if (f->solid ? k : !k && !inorder) continue; if (f->solid) cover(f, i, top, end); else draw(f, dc, i, top, end); }
        for (int i = 0; i < no; i++) if (face[op[i]].solid) paint(&face[op[i]], i, top, end);
        for (int i = 0; i < nt; i++) { const Face *p = &face[tr[i]]; int m = p->shadow && !p->id; if (m && !mask) memset(sten[top], 0, n); mask = m; draw(p, dc, MAXP, top, end); }
    }
    if (dc >> 5 & 1) for (int y = 0; y < H_; y++) for (int x = 0; x < W_; x++) if (edge[y][x] && !idtr[y][x]) {
        static const s8 dx[4] = {1, -1, 0, 0}, dy[4] = {0, 0, 1, -1}; int hit = 0, id = idop[y][x];
        for (int k = 0; k < 4; k++) { int X = x + dx[k], Y = y + dy[k], in = X >= 0 && Y >= 0 && X < W_ && Y < H_; if ((in ? idop[Y][X] : (int)(cc >> 24 & 63)) != id && zb[y][x] < (in ? zb[Y][X] : z0)) hit = 1; }
        if (hit) { u32 c = R16(io, 0x330 + (id >> 3) * 2); gx_hi[y][x] = (gx_hi[y][x] & 0xff000000) | up6(c & 31) | up6(c >> 5 & 31) << 8 | up6(c >> 10 & 31) << 16; }
    }
    if (dc >> 7 & 1) {
        u32 fc = R32(io, 0x358); float fo = (R16(io, 0x35c) & 0x7fff) * 512.f, st = 0x80000 >> (dc >> 8 & 15);
        #pragma omp parallel for num_threads(HR > 1 ? 8 : 1)
        for (int y = 0; y < H_; y++) for (int x = 0; x < W_; x++) if (fogf[y][x]) {
            float d = (zb[y][x] - fo) / st - 1; int i = (int)floorf(d), D; if (i < 0) D = io[0x360]; else if (i >= 31) D = io[0x37f]; else D = io[0x360 + i] + (io[0x361 + i] - io[0x360 + i]) * (d - i);
            if (D >= 127) D = 128;
            u32 c = gx_hi[y][x], r = 0; for (int k = 0; k < 3; k++) { int v = c >> k * 8 & 63; if (!(dc >> 6 & 1)) v = (up6(fc >> k * 5 & 31) * D + v * (128 - D)) >> 7; r |= v << k * 8; }
            gx_hi[y][x] = r | (((fc >> 16 & 31) * D + (c >> 24) * (128 - D)) >> 7) << 24;
        }
    }
}
#ifdef GPU
// The same shapes as a list for the graphics chip, see gles.c
// shortcut: fog, outlines, shadows, wire frames and the other kinds of depth are left out there. The game was not seen to use them; add them to gles.c if the message below ever appears
typedef struct { u64 look; int i; } Order;
static int bylook(const void *a, const void *b) { const Order *p = a, *q_ = b; return p->look < q_->look ? -1 : p->look > q_->look ? 1 : p->i - q_->i; }
static void corner(List *l, const Vtx *v, const Face *f, float back) {
    if (l->nc == l->maxc) { l->maxc = l->maxc * 2 + 3072; l->c = realloc(l->c, l->maxc * sizeof *l->c); }
    Corner *o = &l->c[l->nc++]; *o = (Corner){v->x, v->y, (v->z + 512) / 16778240 + back, 1 / v->w, v->s / 16, v->t / 16, {v->c[0], v->c[1], v->c[2]}, f->pa}; for (int i = 0; i < 4; i++) o->box[i] = f->box[i] < -32000 ? -32000 : f->box[i] > 32000 ? 32000 : f->box[i];
}
static void add(List *l, int i, int trans, float back) {
    const Face *f = &face[i]; const Poly *p = &poly[i]; const int tex = f->fmt && f->T ? f->T - cache : -1; if (f->fmt && tex < 0 && !f->Z) return;
    const Batch n = {l->nc, 0, tex, f->Z ? 0 : p->tex >> 16 & 15, f->md, !f->fmt ? 0 : f->fmt == 1 || f->fmt == 6 ? 2 : 1, f->Z, trans ? f->id : 0, trans ? 1 + (f->pa == 31) : 0, {f->Z ? f->zc[0] : 0, f->Z ? f->zc[1] : 0}}; Batch *b = l->b + l->nb - 1;
    if (!l->nb || memcmp(&b->tex, &n.tex, sizeof n - offsetof(Batch, tex))) { if (l->nb == l->maxb) { l->maxb = l->maxb * 2 + 256; l->b = realloc(l->b, l->maxb * sizeof *l->b); } b = &l->b[l->nb++]; memset(b, 0, sizeof *b); *b = n; }
    float area = 0; for (int k = 0; k < p->n; k++) { const Vtx *a = &p->v[k], *c = &p->v[k + 1 < p->n ? k + 1 : 0]; area += a->x * c->y - c->x * a->y; }
    if (area == 0) {                                     // a line: level ones are as thick as a pixel of the DS
        const int flat = p->y0 == p->y1; int a = 0, c = 0; for (int k = 1; k < p->n; k++) { if (flat ? p->v[k].x < p->v[a].x : p->v[k].y < p->v[a].y) a = k; if (flat ? p->v[k].x > p->v[c].x : p->v[k].y > p->v[c].y) c = k; }
        Vtx q[4] = {p->v[a], p->v[c], p->v[c], p->v[a]}; for (int k = 2; k < 4; k++) if (flat) q[k].y += FINE; else q[k].x += 1;
        for (int k = 0; k < 6; k++) corner(l, &q[(int[]){0, 1, 2, 0, 2, 3}[k]], f, back);
    } else for (int k = 2; k < p->n; k++) corner(l, &p->v[0], f, back), corner(l, &p->v[k - 1], f, back), corner(l, &p->v[k], f, back);
    b->n = l->nc - b->first;
}
static void hand(const u8 *io, u32 dc, const int *op, int no, const int *tr, int nt, int layer) {
    static Order o[MAXP]; static struct { u64 h, look; u32 when; int n; } same[8192]; static u32 now; static float back[MAXP]; now++;
    if (gl_now->nlist == 12) return;
    static int once; if ((wdepth || dc >> 5 & 5 || ids & 1 || aref) && !once++) LOG("3D effects that gles.c leaves out: %x %x\n", dc, ids);
    List *l = &gl_now->list[gl_now->nlist]; l->layer = layer; l->nc = l->nb = 0; l->bright = dc >> 1 & 1; l->blend = dc >> 3 & 1; for (int i = 0; i < 32; i++) l->toon[i] = R16(io, 0x380 + i * 2) & 0x7fff;
    for (int k = 0; k < no + nt; k++) {                  // the DS draws the first one if two are equally far away. Here the solid ones are put in order of their looks, so where the looks change, the later ones go a hair further back, and the half transparent ones as far as the last of those
        const int i = k < no ? op[k] : tr[k - no]; const Poly *p = &poly[i]; const Face *f = &face[i]; u64 h = 0; int flat = 1; for (int v = 1; v < p->n; v++) flat &= p->v[v].z == p->v[0].z;
        for (int v = 0; v < (flat ? 1 : p->n); v++) { u32 u[3]; memcpy(u, &p->v[v], 12); if (flat) u[0] = u[1] = 0; for (int j = 0; j < 3; j++) h = (h ^ u[j]) * 0x9e3779b97f4a7c15u, h ^= h >> 29; }
        u32 at = h & 8191; while (same[at].when == now && same[at].h != h) at = (at + 1) & 8191;
        if (same[at].when != now) same[at].when = now, same[at].h = h, same[at].n = k < no ? -1 : 0;
        if (k < no) {
            const u64 look = (u64)(f->Z ? 5000 + f->Z : f->fmt && f->T ? f->T - cache + 1 : 0) << 40 | (u64)(p->tex >> 16 & 15) << 36 | (u64)f->md << 34 | (f->Z ? f->zc[0] * 31 + f->zc[1] : 0);
            o[k] = (Order){look, k}; if (same[at].n < 0 || same[at].look != look) same[at].n++, same[at].look = look;
        }
        back[k] = same[at].n * (4 / 16777216.f);
    }
    qsort(o, no, sizeof *o, bylook); for (int i = 0; i < no; i++) add(l, op[o[i].i], 0, back[o[i].i]);
    for (int i = 0; i < nt; i++) if (!face[tr[i]].shadow) add(l, tr[i], 1, back[no + i]);
    gl_now->nlist++;
}
#endif
// Drawing is done on a thread of its own while the game goes on
typedef struct { int pic, from, old; float t; u32 used, job, (*px)[W_]; } Surf;         // a drawn picture: number, the one before it and how far it is from that one. old: better textures have come since
static Surf surf[2][8]; static struct { int s, pic, from, chip; float t; } jobs[16]; static u32 posted, waited, due; static void *work, *done;       // due: the number of the job that makes the picture last asked for. surf[1]: the ones on the graphics chip
static unsigned long worker(void *x) {
    for (u32 i = 0;; i++) {
        WaitForSingleObject(work, ~0u); const int pic = jobs[i & 15].pic, from = jobs[i & 15].from; float t = jobs[i & 15].t; Pic *B = &pics[pic & 7]; const Pic *A = &pics[from & 7];
        if (t < 1) { if (B->from != from) match(A, B); if (B->cut) t = 1; }
        render(A, B, t, jobs[i & 15].chip ? 0 : surf[0][jobs[i & 15].s].px, jobs[i & 15].s); ReleaseSemaphore(done, 1, 0);
    }
    return 0;
}
void gx_sync(void) { for (; waited != posted; waited++) WaitForSingleObject(done, ~0u); }      // everything asked for is there
static const Surf *drawing(int id, int from, float t, int chip) {  // picture id, ready after gx_sync()
    if (!work) { work = CreateSemaphoreA(0, 0, 16, 0); done = CreateSemaphoreA(0, 0, 16, 0); for (int i = 0; i < 8; i++) surf[0][i].px = calloc(H_, sizeof *surf[0]->px); CreateThread(0, 1 << 20, worker, 0, 0, 0); }
    const Pic *P = &pics[id & 7]; const int there = P->id == id, key = there ? P->twin : id; int old = -1;
    if (there && pics[from & 7].id == from && pics[from & 7].twin == key) t = 1;
    if (t >= 1) from = 0;
    for (int i = 0; i < 8; i++) { Surf *s = &surf[chip][i]; if (s->pic == key && s->from == from && s->t == t) { s->used = frame + 2; due = s->job; if (!s->old || !there) return s; old = i; break; } if (s->used < frame + 1 && (old < 0 || s->used < surf[chip][old].used)) old = i; }
    if (!there || old < 0) return 0;
    if (posted - waited > 12) gx_sync();
    Surf *s = &surf[chip][old]; s->pic = key; s->from = from; s->t = t; s->old = 0; s->used = frame + 2; const int j = posted++ & 15; jobs[j].s = old; jobs[j].pic = id; jobs[j].from = from; jobs[j].t = t; jobs[j].chip = chip; s->job = due = posted; ReleaseSemaphore(work, 1, 0); return s;
}
int gx_live(void) { return live; }
const u32 *gx_full(void) { const Surf *p = drawing(live, 0, 1, 0); for (; (s32)(due - waited) > 0; waited++) WaitForSingleObject(done, ~0u); return p ? p->px[0] : 0; }      // as the game made it, for the display capture
int gx_smooth = 1;                                       // 0: only the pictures the game makes itself
const u32 *gx_want(int sc, int id) {                    // screen sc shows picture id in this frame. The first one asked for is the one that moves smoothly
    static struct { int pic, prev; u32 since, gap, per, now; } scr[2], *x; x = &scr[sc];
    if (x->now != frame + 1) {
        x->now = frame + 1;
        if (x->pic != id) { const u32 gap = frame - x->since; x->per = gap < x->gap ? gap : x->gap; x->gap = gap; x->prev = x->pic; x->pic = id; x->since = frame; }
    }
    const u32 n = frame - x->since + 1; const int whole = !gx_smooth || speedup > 1 || id != x->pic || n >= x->per || x->per > 6 || pics[x->prev & 7].id != x->prev; const Surf *s = drawing(id, whole ? 0 : x->prev, whole ? 1 : (float)n / x->per, FINE > HR); return !s ? 0 : FINE > HR ? PIXEL(s - surf[1] + 1, 0) : s->px[0];
}
static void resolve(Pic *P) {                            // finds the textures of a finished picture, as long as they are in video memory
    memcpy(P->io, io9 + 0x330, sizeof P->io); d3c = R16(io9, 0x60); drawn++; fresh = 0; if (!toload) { toload = CreateSemaphoreA(0, 0, LOADN, 0); CreateThread(0, 1 << 20, loader, 0, 0, 0); } if (d3c >> 14 & 1) { static int once; if (!once++) LOG("3D bitmap rear plane is used\n"); }
    static struct { u32 when, tex, pal; const Tex *t; } memo[1024];
    if (FINE > 1 && d3c & 1) for (int i = 0; i < P->n; i++) {
        Shape *p = &P->s[i]; u32 k = p->tex & 0x3ff0ffff, m = (k * 0x9e3779b1u ^ p->pal * 0x85ebca6bu) >> 22; int zh = 0; if (!(k >> 26 & 7)) continue;
        const u8 *tm = texmem[k >> 14 & 3]; const int w = 8 << (k >> 20 & 7), h = 8 << (k >> 23 & 7), f = k >> 26 & 7;
        if (zh_on && tm && (k & 0x3fff) << 3 <= 0x1c000 && (f == 3 && h == 256 && (w == 512 || w == 256) || f == 2 && h == 128 && w == 512)) {        // the Chinese letters are not in texture memory
            tm += (k & 0x3fff) << 3; p->Z = zh_sheet(tm, w, h, f, p->v[0].t / 16); for (int j = 0; j < p->n; j++) zh |= p->v[j].t > 256 * 16 && zh_texel(tm, 0, 256, w, f) >= 0;
            if (p->Z) for (int j = 0; j < 2; j++) p->zc[j] = px6((tp((p->pal << (p->Z == 3 ? 3 : 4)) + (p->Z == 3 ? 2 : j ? 15 : 1) * 2) & 0x7fff) | 31 << 16);
        }
        if (zh || p->Z) continue;
        if (memo[m].when != drawn || memo[m].tex != k || memo[m].pal != p->pal) { memo[m].t = texture(p); memo[m].when = drawn; memo[m].tex = k; memo[m].pal = p->pal; }
        p->T = memo[m].t;
    }
    P->twin = P->id;
    for (int d = 1; d < 3; d++) { const Pic *o = &pics[(P->id - d) & 7]; int same = o->id == P->id - d && o->n == P->n && o->swap == P->swap && o->wdepth == P->wdepth && !memcmp(o->io, P->io, sizeof o->io); for (int i = 0; same && i < P->n; i++) same = !memcmp(&o->s[i], &P->s[i], offsetof(Shape, to)); if (same) { P->twin = o->twin; break; } }
}
static int latched;
void gx_vblank(void) { if (ready) { latched = 1; ready = 0; } }
void gx_draw(void) {                                     // called shortly before the next frame, after the game's vblank uploads
    if (asked != put && loaded != put) { gx_sync(); while (put != loaded) swap_in(&loads[put++ & (LOADN - 1)]); for (int i = 0; i < 8; i++) surf[0][i].old = surf[1][i].old = 1; }
    if (!latched) return;
    latched = 0; Pic *P = &pics[(rec - 1) & 7]; if (P->id != rec - 1) return;       // recorded before the start of a loaded state
    if (posted != waited) gx_sync();
    resolve(P); live = P->id; if (R32(io9, 0x64) >> 31) drawing(live, 0, 1, 0);        // it will be captured
}
void gx_state(FILE *f, int load) {
    static u32 out[192][256]; gx_sync(); if (!load) { const u32 *p = gx_full(); for (int y = 0; p && y < 192; y++) for (int x = 0; x < 256; x++) out[y][x] = p[y * HR * W_ + x * HR]; }
    ST(out); ST(pbuf); ST(np); ST(cur); ST(ready); ST(latched); ST(swapmode); ST(drawmode); ST(proj); ST(pos); ST(vec); ST(texm); ST(sproj); ST(stex); ST(spos); ST(svec); ST(lproj); ST(lpos); dirty = 1;
    if (load) { live = 0; drawing(0, 0, 1, 0); gx_sync(); for (int i = 0; i < 16; i++) { surf[i >> 3][i & 7].pic = i ? -1 : 0; surf[i >> 3][i & 7].t = 1; } surf[0][0].used = ~0u; for (int y = 0; y < H_; y++) for (int x = 0; x < W_; x++) surf[0][0].px[y][x] = out[y / HR][x / HR]; }
    ST(mode); ST(attr); ST(attr_next); ST(teximg); ST(pltt); ST(vp); ST(color); ST(nrm); ST(rawS); ST(rawT); ST(dif); ST(amb); ST(spe); ST(emi); ST(lv); ST(lc); ST(shiny); ST(useshiny); ST(vx); ST(vy); ST(vz); ST(prim); ST(nv); ST(odd); ST(vb); ST(q);
}

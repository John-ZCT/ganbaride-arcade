// 2D engines: backgrounds, sprites, windows, blending, display capture. Colours are 6 bits a channel: r | g << 8 | b << 16
// shortcut: no mosaic effect and no main-memory display mode, add them if a screen turns out to use them
#include "hw.h"
u32 fb[2][192 * HR][256 * HR];
#define OPAQUE 0x80000000u
static u8 zero[0x4000]; static s32 ref[2][2][2];     // [engine][bg 2/3][x/y]
typedef struct { const u8 *b; const u16 *pal; u8 flip, prio, semi; } Let;      // a pixel that is part of a large Chinese letter: its 4 x 4 block
// All that decides what a line looks like. The lines are put together after the last one, by several threads: only then the 3D pictures are ready
typedef struct Line {
    u32 bl[4][256], back, dc; struct { u32 c; u16 at; u8 cap, prio, semi, alpha; } ol[256]; u8 owin[256];         // cap, at: the pixel comes from this captured line (counted from 1) and is this one of it
    const struct Cap *cap[4]; u8 bgcap[4], ncap, kind, off, d3, y, w0, w1, lets[5], pr[4]; Let (*let)[256];              // kind: 0 white, 1 put together, 2 straight from video memory. let: [backgrounds and sprites]; lets: there are letters in this line
    u16 bc, ba, by, r0, r1, wi, wo, s3, mb; int pic; const u32 *hi, *caphi[4];                                      // pic: the 3D picture in it. hi, caphi: 3D pictures for this line and for the captured ones
} Line;
// Most screens draw 3D for the two displays in turn: each picture is captured to video memory and shown from there. What was captured is kept here, to put it together again in full resolution
typedef struct Cap { u16 low[256]; int plain; Line l; } Cap;                     // low: what went to video memory; plain: 3D only
static Cap *caps[1024][2]; static u8 capok[1024], capn[1024];                    // [line of 256 pixels in banks A to D][the newest one is capn]
#ifdef GPU
typedef u32 Big[4];                                      // the recipe of a pixel, see gles.h
#define NOTHING PIXEL(255, 0)
#else
typedef u32 Big[256 * HR];                               // one of HR lines
#define NOTHING none[0]
#endif
static Line line[2][192]; static Let letters[2][192][5][256]; static int lettering;
static void letter(Line *L, int n, int x, const u8 *t, int at, const u16 *p, int flip, int prio, int semi) {
    const u8 *b = t + 64 + at * 16; if (!*(u64 *)b && !*(u64 *)(b + 8)) return;
    if (!L->lets[n]) { memset(L->let[n], 0, sizeof L->let[n]); L->lets[n] = 1; }
    L->let[n][x] = (Let){b, p, flip, prio, semi};
}
static int captured(Line *L, const void *p) {            // p: start of a line in video memory; 0 if the game has put something else there since
    size_t o = (const u8 *)p - vram, i = o >> 9; if (FINE == 1 || (const u8 *)p < vram || o >= 0x80000 || o & 511 || !capok[i]) return 0;
    const Cap *c = caps[i][capn[i]]; if (memcmp(c->low, p, 512)) return 0;
    for (int k = 0; k < L->ncap; k++) if (L->cap[k] == c) return k + 1;
    if (L->ncap == 4) return 0;
    L->cap[L->ncap] = c; return ++L->ncap;
}
static inline u8 *bgp(int e, u32 a) { u8 *p = e ? bgB[a >> 14 & 7] : bgA[a >> 14 & 31]; return (p ? p : zero) + (a & 0x3fff); }
static inline u8 *obp(int e, u32 a) { u8 *p = e ? objB[a >> 14 & 7] : objA[a >> 14 & 15]; return (p ? p : zero) + (a & 0x3fff); }
static inline u32 c15(u32 c) { u32 r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31; return (r * 2 + (r > 0)) | (g * 2 + (g > 0)) << 8 | (b * 2 + (b > 0)) << 16; }

static void bg_text(Line *L, int e, int n, int y) {
    u32 *out = L->bl[n];
    u8 *io = io9 + e * 0x1000; u32 dc = R32(io, 0), cnt = R16(io, 8 + n * 2), hx = R16(io, 0x10 + n * 4), w = cnt >> 14 & 1 ? 512 : 256, big = cnt >> 7 & 1;
    y = (y + R16(io, 0x12 + n * 4)) & (cnt >> 15 ? 511 : 255);
    u32 cb = (cnt >> 2 & 15) * 0x4000 + (e ? 0 : (dc >> 24 & 7) * 0x10000), sb = (cnt >> 8 & 31) * 0x800 + (e ? 0 : (dc >> 27 & 7) * 0x10000) + (y >> 3 & 31) * 64;
    if (y > 255) sb += w == 512 ? 0x1000 : 0x800;
    u16 *pl = (u16 *)(pal + e * 0x400), *ep = 0; if (big && dc >> 30 & 1) { ep = (u16 *)extpal[e][n < 2 && cnt >> 13 & 1 ? n + 2 : n]; if (!ep) ep = (u16 *)zero; }
    u32 en = 0; u8 *row = 0; int last = -1, py = 0; const u8 *T = 0;
    for (int x = 0; x < 256; x++) {
        u32 X = (x + hx) & (w - 1); int px = X & 7, i;
        if ((int)(X >> 3) != last) { last = X >> 3; en = *(u16 *)bgp(e, sb + (X >> 3 & 31) * 2 + (X > 255 ? 0x800 : 0)); py = en >> 11 & 1 ? 7 - (y & 7) : y & 7; if (lettering) T = zh_tile(bgp(e, cb + (en & 1023) * (big ? 64 : 32)), big ? 64 : 32); row = bgp(e, cb + (en & 1023) * (big ? 64 : 32) + py * (big ? 8 : 4)); }
        if (en >> 10 & 1) px = 7 - px;
        if (T) letter(L, n, x, T, py * 8 + px, big ? ep ? ep + (en >> 12) * 256 : pl : pl + (en >> 12) * 16, en >> 10 & 3, 0, 0);
        if (big) { i = row[px] ^ (T ? T[py * 8 + px] : 0); out[x] = !i ? 0 : OPAQUE | c15(ep ? ep[(en >> 12) * 256 + i] : pl[i]); }
        else { i = row[px >> 1] >> (px & 1) * 4 & 15 ^ (T ? T[py * 8 + px] : 0); out[x] = !i ? 0 : OPAQUE | c15(pl[(en >> 12) * 16 + i]); }
    }
}
static void bg_affine(Line *L, int e, int n, int ext) {
    u32 *out = L->bl[n];
    u8 *io = io9 + e * 0x1000; u32 dc = R32(io, 0), cnt = R16(io, 8 + n * 2), sz = cnt >> 14; int k = n - 2, wrap = cnt >> 13 & 1;
    s32 X = ref[e][k][0], Y = ref[e][k][1], pa = (s16)R16(io, 0x20 + k * 16), pc = (s16)R16(io, 0x24 + k * 16);
    u32 cb = (cnt >> 2 & 15) * 0x4000 + (e ? 0 : (dc >> 24 & 7) * 0x10000), sb = (cnt >> 8 & 31) * 0x800 + (e ? 0 : (dc >> 27 & 7) * 0x10000), bb = (cnt >> 8 & 31) * 0x4000;
    int kind = !ext ? 0 : !(cnt & 0x80) ? 1 : cnt & 4 ? 3 : 2; s32 w = kind > 1 ? (const s16[]){128, 256, 512, 512}[sz] : 128 << sz, h = kind > 1 ? (const s16[]){128, 256, 256, 512}[sz] : 128 << sz;
    u16 *pl = (u16 *)(pal + e * 0x400), *ep = kind == 1 && dc >> 30 & 1 ? (extpal[e][n] ? (u16 *)extpal[e][n] : (u16 *)zero) : 0;
    if (kind == 3 && w == 256 && pa == 256 && !pc && !(X >> 8 & (wrap ? 255 : -1)) && (wrap || (u32)(Y >> 8) < (u32)h)) L->bgcap[n] = captured(L, bgp(e, bb + (Y >> 8 & (h - 1)) * 512));
    for (int x = 0; x < 256; x++, X += pa, Y += pc) {
        s32 u = X >> 8, v = Y >> 8; out[x] = 0;
        if (wrap) { u &= w - 1; v &= h - 1; } else if (u < 0 || v < 0 || u >= w || v >= h) continue;
        u32 i, c;
        if (kind == 0) { i = *bgp(e, cb + *bgp(e, sb + (v >> 3) * (w >> 3) + (u >> 3)) * 64 + (v & 7) * 8 + (u & 7)); c = pl[i]; }
        else if (kind == 1) { u32 en = *(u16 *)bgp(e, sb + ((v >> 3) * (w >> 3) + (u >> 3)) * 2); int px = u & 7, py = v & 7; if (en >> 10 & 1) px = 7 - px; if (en >> 11 & 1) py = 7 - py;
            i = *bgp(e, cb + (en & 1023) * 64 + py * 8 + px); c = ep ? ep[(en >> 12) * 256 + i] : pl[i]; }
        else if (kind == 2) { i = *bgp(e, bb + v * w + u); c = pl[i]; }
        else { c = *(u16 *)bgp(e, bb + (v * w + u) * 2); i = c >> 15; }
        if (i) out[x] = OPAQUE | c15(c);
    }
}
static void sprites(Line *L, int e, int ly) {
    static const u8 W[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}}, H[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};
    u32 dc = R32(io9 + e * 0x1000, 0); u16 *o = (u16 *)(oam + e * 0x400), *pl = (u16 *)(pal + 0x200 + e * 0x400);
    #define ol L->ol
    #define owin L->owin
    memset(ol, 0, sizeof ol); memset(owin, 0, sizeof owin);
    for (int i = 0; i < 128; i++) {
        u32 a0 = o[i * 4], a1 = o[i * 4 + 1], a2 = o[i * 4 + 2]; int aff = a0 >> 8 & 1, mode = a0 >> 10 & 3, sh = a0 >> 14, big = a0 >> 13 & 1;
        if ((!aff && a0 >> 9 & 1) || sh == 3) continue;
        int w = W[sh][a1 >> 14], h = H[sh][a1 >> 14], dbl = aff && a0 >> 9 & 1, bw = w << dbl, bh = h << dbl, dy = (ly - (int)(a0 & 255)) & 255, x0 = a1 & 511;
        if (dy >= bh) continue;
        if (x0 > 255) x0 -= 512;
        s32 pa = 256, pb = 0, pc = 0, pd = 256;
        if (aff) { u16 *m = o + (a1 >> 9 & 31) * 16; pa = (s16)m[3]; pb = (s16)m[7]; pc = (s16)m[11]; pd = (s16)m[15]; }
        u32 tile = a2 & 1023, prio = a2 >> 10 & 3, pn = a2 >> 12, base, stride, ts = big ? 64 : 32;
        if (mode == 3) {
            if (!pn) continue;
            if (dc >> 6 & 1) { base = tile * (dc >> 22 & 1 ? 256 : 128); stride = w * 2; }
            else if (dc >> 5 & 1) { base = (tile & 31) * 16 + (tile & 0x3e0) * 128; stride = 512; } else { base = (tile & 15) * 16 + (tile & 0x3f0) * 128; stride = 256; }
        } else if (dc >> 4 & 1) { base = tile * (32u << (dc >> 20 & 3)); stride = (w >> 3) * ts; } else { base = tile * 32; stride = 1024; }
        u16 *ep = big && dc >> 31 ? (objpal[e] ? (u16 *)objpal[e] + pn * 256 : (u16 *)zero) : 0;
        int cap = 0, at = 0; if (FINE > 1 && mode == 3 && !aff && !(a1 >> 12 & 3)) { u32 a = base + dy * stride; cap = captured(L, obp(e, a & ~511u)); at = (a & 511) / 2; }
        const u8 *T = 0; u32 seen = -1;
        for (int sx = x0 < 0 ? -x0 : 0; sx < bw && x0 + sx < 256; sx++) {
            int x = x0 + sx, u, v; u32 c;
            if (aff) { int rx = sx - bw / 2, ry = dy - bh / 2; u = ((pa * rx + pb * ry) >> 8) + w / 2; v = ((pc * rx + pd * ry) >> 8) + h / 2; if (u < 0 || v < 0 || u >= w || v >= h) continue; }
            else { u = a1 >> 12 & 1 ? w - 1 - sx : sx; v = a1 >> 13 & 1 ? h - 1 - dy : dy; }
            if (mode != 2 && ol[x].c && ol[x].prio <= prio) continue;
            if (mode == 3) { c = *(u16 *)obp(e, base + v * stride + u * 2); if (!(c >> 15)) continue; }
            else {
                u32 a = base + (v >> 3) * stride + (u >> 3) * ts; int p = big ? *obp(e, a + (v & 7) * 8 + (u & 7)) : *obp(e, a + (v & 7) * 4 + ((u & 7) >> 1)) >> (u & 1) * 4 & 15;
                if (lettering && !aff && mode != 2) {
                    if (a != seen) T = zh_tile(obp(e, a), ts), seen = a;
                    if (T) { p ^= T[(v & 7) * 8 + (u & 7)]; if (!L->lets[4] || !L->let[4][x].b || L->let[4][x].prio > prio) letter(L, 4, x, T, (v & 7) * 8 + (u & 7), ep ? ep : big ? pl : pl + pn * 16, a1 >> 12 & 3, prio, mode == 1); }
                }
                if (!p) continue;
                if (mode == 2) { owin[x] = 1; continue; }
                c = ep ? ep[p] : big ? pl[p] : pl[pn * 16 + p];
            }
            ol[x].c = OPAQUE | c15(c); ol[x].cap = cap; ol[x].at = at + u; ol[x].prio = prio; ol[x].semi = mode == 1 || mode == 3; ol[x].alpha = mode == 3 ? pn + 1 : 0;
        }
    }
}
static inline u32 mix(u32 a, u32 b, u32 ea, u32 eb, int s) {
    u32 r = ((a & 63) * ea + (b & 63) * eb) >> s, g = ((a >> 8 & 63) * ea + (b >> 8 & 63) * eb) >> s, l = ((a >> 16 & 63) * ea + (b >> 16 & 63) * eb) >> s;
    return (r > 63 ? 63 : r) | (g > 63 ? 63 : g) << 8 | (l > 63 ? 63 : l) << 16;
}
static int inside(int p, u32 r) { int a = r >> 8, b = r & 255; return a <= b ? p >= a && p < b : p >= a || p < b; }
static void engine(Line *L, int e, int y) {              // what is in this line now
    u8 *io = io9 + e * 0x1000; const u32 dc = R32(io, 0), mode = dc & 7, on = dc >> 8 & 31; int wins = dc >> 13 & 7;
    L->dc = dc; L->y = y; L->ncap = L->d3 = 0; memset(L->lets, 0, 5); if (dc & 0x80) return;
    L->d3 = !e && dc >> 3 & 1 && on & 1; L->s3 = R16(io, 0x10) & 511; L->pic = gx_live();
    for (int n = 0; n < 4; n++) {
        L->pr[n] = R16(io, 8 + n * 2) & 3; L->bgcap[n] = 0; if (!(on >> n & 1)) continue;
        if (n == 0 && !e && dc >> 3 & 1) for (int x = 0; x < 256; x++) L->bl[0][x] = OPAQUE;            // the 3D picture, looked up below
        else if (n < 2 || mode == 0 || (n == 2 && (mode == 1 || mode == 3))) bg_text(L, e, n, y);
        else bg_affine(L, e, n, n == 2 ? mode == 5 : mode >= 3);
    }
    if (on & 16) sprites(L, e, y);
    L->back = c15(*(u16 *)(pal + e * 0x400)); L->bc = R16(io, 0x50); L->ba = R16(io, 0x52); L->by = R16(io, 0x54); L->r0 = R16(io, 0x40); L->r1 = R16(io, 0x42); L->wi = R16(io, 0x48); L->wo = R16(io, 0x4a);
    L->w0 = wins & 1 && inside(y, R16(io, 0x44)); L->w1 = wins & 2 && inside(y, R16(io, 0x46));
}
typedef struct { u32 lt[256][16]; u8 on[256], any; } Seen;                       // what is seen of the letters in a line
#ifndef GPU
static void again(const Cap *c, const u32 *hi, Big *big);
#endif
static int together(const Line *L, int full, u32 *out, Big *big, Seen *S) {       // returns 1 if the line has 3D or captured 3D in it and is in big, too. Not full: only out, captured lines as they are in video memory
    const u32 dc = L->dc, on = dc >> 8 & 31; const u8 *pr = L->pr, *lets = L->lets; const Let (*let)[256] = (const Let (*)[256])L->let; const u32 (*bl)[256] = L->bl; if (S) S->any = 0;
    if (dc & 0x80) { for (int x = 0; x < 256; x++) out[x] = 0x3f3f3f; return 0; }
    const int d3 = L->d3, s3 = L->s3; int any = d3 && full; const u32 *cap[5] = {0};       // shortcut: only two captured lines in one line
#ifdef GPU
    static const u32 zeros[256]; const u32 *const nothing = full ? NOTHING : zeros; if (full) for (int k = 0; k < L->ncap && k < 2; k++) if (L->caphi[k]) cap[k + 1] = L->caphi[k], any = 1;
#else
    static const u32 none[HR][256 * HR]; const u32 *const nothing = none[0]; u32 caught[2][HR][256 * HR]; if (full) for (int k = 0; k < L->ncap && k < 2; k++) if (L->caphi[k]) { again(L->cap[k], L->caphi[k], caught[k]); cap[k + 1] = caught[k][0]; any = 1; }
#endif
    const u32 back = L->back, bc = L->bc, ba = L->ba; u32 by = L->by & 31, eva = ba & 31, evb = ba >> 8 & 31, fx = bc >> 6 & 3;
    if (eva > 16) eva = 16;
    if (evb > 16) evb = 16;
    if (by > 16) by = 16;
    const int wins = dc >> 13 & 7, w0 = L->w0, w1 = L->w1; const u32 wi = L->wi, wo = L->wo;
    u8 seq[8]; int ns = 0; u32 used = 0;                 // seq: what there is in this line, from the front to the back. 0 to 3: backgrounds, 4 to 7: sprites with priority 0 to 3
    if (on & 16) for (int x = 0; x < 256; x++) if (ol[x].c) used |= 16 << ol[x].prio;
    if (on & 16 && lets[4]) for (int x = 0; x < 256; x++) if (let[4][x].b) used |= 16 << let[4][x].prio;
    for (int n = 0; n < 4; n++) if (on >> n & 1) { u32 some = lets[n]; for (int x = 0; x < 256; x++) some |= bl[n][x]; used |= (some != 0) << n; }
    for (int p = 0; p < 4; p++) { if (used >> (4 + p) & 1) seq[ns++] = 4 + p; for (int n = 0; n < 4; n++) if (used >> n & 1 && pr[n] == p) seq[ns++] = n; }
    for (int x = 0; x < 256; x++) {
        u32 en = 63;
        if (wins) en = w0 && inside(x, L->r0) ? wi : w1 && inside(x, L->r1) ? wi >> 8 : wins & 4 && on & 16 && owin[x] ? wo >> 8 : wo;
        u32 c[4] = {back, back, back}; int l[4] = {5, 5, 5}, k = 0, ll = 0; const Let *P = 0; int at = -1; const u32 *hi = 0;          // the two topmost layers, or three with a 3D picture; at: which one that is, hi: its pixels
        for (int i = 0; i < ns && k < 2 + (at >= 0); i++) {
            const int n = seq[i];
            if (n > 3) {
                if (!(en & 16)) continue;
                if (!P && !k && lets[4] && let[4][x].b && let[4][x].prio == n - 4) P = &let[4][x], ll = 4;
                if (ol[x].c && ol[x].prio == n - 4) { if (!hi && cap[ol[x].cap]) hi = cap[ol[x].cap] + ol[x].at * HR, at = k; c[k] = ol[x].c; l[k++] = 4; }
            } else if (en >> n & 1) {
                if (!P && !k && lets[n] && let[n][x].b) P = &let[n][x], ll = n;
                if (bl[n][x]) { if (!hi && (!n && d3 || cap[L->bgcap[n]])) at = k, hi = !n && d3 ? ((x + s3) & 511) < 256 ? L->hi + ((x + s3) & 511) * HR : nothing : cap[L->bgcap[n]] + x * HR; c[k] = bl[n][x]; l[k++] = n; }
            }
        }
        #define TOP(a, b) ({ u32 c0 = c[a], c1 = c[b], r = c0; int l0 = l[a], second = bc >> (8 + l[b]) & 1; \
            if (l0 == 4 && semi && second) r = alpha ? mix(c0, c1, alpha, 16 - alpha, 4) : mix(c0, c1, eva, evb, 4); \
            else if (l0 == 0 && d3 && second) { u32 a_ = c0 >> 24 & 31; r = mix(c0, c1, a_ + 1, 31 - a_, 5); } \
            else if (en & 32 && fx && bc >> l0 & 1) { \
                if (fx == 1) { if (second) r = mix(c0, c1, eva, evb, 4); } else r = mix(c0, fx == 2 ? 0x3f3f3f : 0, 16 - by, by, 4); \
            } \
            r & 0x3f3f3f; })
        int semi = ol[x].semi; u32 alpha = ol[x].alpha;
        if (P) {                                         // shortcut: what is under a half transparent letter comes from the DS's own resolution
            const int under = k && l[0] == ll; u32 v0 = 0, r0 = 0; l[3] = ll; if (ll == 4) semi = P->semi, alpha = 0;
            for (int j = 0; j < 16; j++) { const u32 v = P->b[j ^ (P->flip & 1 ? 3 : 0) ^ (P->flip & 2 ? 12 : 0)]; if (v && v != v0) { c[3] = OPAQUE | c15(P->pal[v]); v0 = v; r0 = OPAQUE | TOP(3, under); } S->lt[x][j] = v ? r0 : 0; }
            semi = ol[x].semi; alpha = ol[x].alpha; if (!S->any) memset(S->on, 0, 256); S->on[x] = S->any = 1;
        }
#ifdef GPU
        if (at < 0) { out[x] = TOP(0, 1); if (any) memcpy(big[x], (u32[4]){out[x]}, 16); continue; }
        if (full) {
            const u32 at3 = hi - (const u32 *)0, without = at == 0 ? TOP(1, 2) : TOP(0, 2); if (hi == NOTHING) { memcpy(big[x], (u32[4]){without}, 16); continue; }
            const int l0 = l[0], second = bc >> (8 + l[1]) & 1; u32 e0 = 16, e1 = 0, o = c[1], own = 0;                  // like TOP(0, 1), but only what each of the two counts for
            if (l0 == 4 && semi && second) e0 = alpha ? alpha : eva, e1 = alpha ? 16 - alpha : evb; else if (l0 == 0 && d3 && second) own = 1; else if (en & 32 && fx && bc >> l0 & 1) { if (fx > 1) o = fx == 2 ? 0x3f3f3f : 0, e0 = 16 - by, e1 = by; else if (second) e0 = eva, e1 = evb; }
            if (at) { const u32 t = e0; if (own || !e1 || o != c[1]) o = TOP(0, 1), e0 = 0, e1 = 16; else e0 = e1, e1 = t, o = c[0]; }
            memcpy(big[x], (u32[4]){without, o & 0x3f3f3f, at3, e0 | e1 << 8 | own << 16}, 16); continue;
        }
#else
        if (at < 0) { out[x] = TOP(0, 1); if (any) for (int j = 0; j < HR; j++) for (int i = 0; i < HR; i++) big[j][x * HR + i] = out[x]; continue; }
#endif
        const int plain = at == 0 && !(en & 32 && fx && bc >> l[0] & 1) && !(l[0] == 4 && semi && alpha != 16); const u32 without = at == 0 ? TOP(1, 2) : TOP(0, 2);
        if (!full) { u32 h = hi[0]; if (!(h >> 24)) h = without; else if (plain && h >> 24 == 31) h &= 0x3f3f3f; else { c[at] = OPAQUE | h; h = TOP(0, 1); } out[x] = h; continue; }
#ifndef GPU
        for (int j = 0; j < HR; j++) for (int i = 0; i < HR; i++) {
            u32 h = hi[j * 256 * HR + i];
            if (!(h >> 24)) h = without; else if (plain && h >> 24 == 31) h &= 0x3f3f3f; else { c[at] = OPAQUE | h; h = TOP(0, 1); }
            big[j][x * HR + i] = h;
        }
        out[x] = big[0][x * HR];
#endif
    }
    #undef ol
    #undef owin
    return any;
}
#ifdef GPU
static const Cap *owner[4][192];                         // which captured line is in which one of gl_now->in
static const u32 *again(const Cap *c, const u32 *hi) {   // where the graphics chip finds a captured line. hi: its 3D picture, 0 if that is gone
    if (!hi) return 0;
    const int y = c->l.y; if (c->plain) return hi + (y << 8) + (1u << 31);
    for (int k = 0; k < 4; k++) if (owner[k][y] == c) return PIXEL(65 + k, y); else if (!owner[k][y]) {
        u32 out[256]; static Line l; l = c->l; l.hi = hi + (y << 8); memset(l.caphi, 0, sizeof l.caphi); together(&l, 1, out, gl_now->in[k].px[y], 0); owner[k][y] = c; gl_now->in[k].row[y] = gl_now->hasin[k] = 1; return PIXEL(65 + k, y);
    }
    return 0;
}
#else
static void again(const Cap *c, const u32 *hi, Big *big) {        // a captured line in full resolution; hi: its 3D picture
    if (c->plain) { for (int j = 0; j < HR; j++) for (int x = 0; x < 256 * HR; x++) { const u32 v = hi[(c->l.y * HR + j) * 256 * HR + x]; big[j][x] = v >> 24 ? v | 31u << 24 : 0; } return; }
    u32 out[256]; Line l = c->l; l.hi = hi + c->l.y * HR * 256 * HR; memset(l.caphi, 0, sizeof l.caphi);        // shortcut: a captured line in a captured line comes from the DS's own resolution
    together(&l, 1, out, big, 0); for (int j = 0; j < HR; j++) for (int x = 0; x < 256 * HR; x++) big[j][x] = big[j][x] & 0x3f3f3f | 31u << 24;
}
#endif
void gpu_refwrite(int e, u32 o) { int k = o >= 0x38, a = o >> 2 & 1; ref[e][k][a] = (s32)(R32(io9 + e * 0x1000, o & ~3u) << 4) >> 4; }
void gpu_vblank(void) { for (int e = 0; e < 2; e++) for (int o = 0x28; o < 0x40; o += o == 0x2c ? 12 : 4) gpu_refwrite(e, o); }
static void capture(int y, Line *L) {
    static int on; u32 cap = R32(io9, 0x64), dc = R32(io9, 0), sz = cap >> 20 & 3; if (y == 0) on = cap >> 31;
    if (!on) return;
    int w = sz ? 256 : 128, h = sz == 0 ? 128 : sz * 64, src = cap >> 29 & 3; u32 ea = cap & 31, eb = cap >> 8 & 31; if (ea > 16) ea = 16;
    if (eb > 16) eb = 16;
    if (y < h) {
        u16 *d = (u16 *)(vram + (cap >> 16 & 3) * 0x20000 + (((cap >> 18 & 3) * 0x8000 + y * w * 2) & 0x1ffff)), *s = (u16 *)(vram + (dc >> 18 & 3) * 0x20000 + ((((dc >> 16 & 3) == 2 ? 0 : cap >> 26 & 3) * 0x8000 + y * 512) & 0x1ffff));
        const int d3 = cap >> 24 & 1; u32 g[256]; const u32 *hi = src != 1 && (d3 || L->d3) ? gx_full() : 0; static const u32 none[256 * HR]; hi = hi ? hi + y * HR * 256 * HR : none; if (!d3 && src != 1) { L->hi = hi; together(L, 0, g, 0, 0); }
        for (int x = 0; x < w; x++) {
            u32 a = src == 1 ? 0 : d3 ? hi[x * HR] : g[x] | OPAQUE, b = c15(s[x]), al = a >> 24 ? 1 : 0, bl_ = s[x] >> 15;
            u32 r = src == 0 ? a : src == 1 ? b : mix(a, b, al ? ea : 0, bl_ ? eb : 0, 4);
            u32 op = src == 0 ? al : src == 1 ? bl_ : (al && ea) || (bl_ && eb);
            d[x] = (r >> 1 & 31) | (r >> 9 & 31) << 5 | (r >> 17 & 31) << 10 | op << 15;
        }
        if (FINE > 1 && w == 256) {
            const size_t i = ((u8 *)d - vram) >> 9; const int k = capn[i] ^ 1; if (!caps[i][k]) caps[i][k] = malloc(sizeof(Cap)); Cap *c = caps[i][k]; capok[i] = c && !src && (d3 || L->d3);
            if (capok[i]) { capn[i] = k; memcpy(c->low, d, 512); c->plain = d3; if (!d3) c->l = *L; c->l.y = y; c->l.d3 = 1; c->l.pic = gx_live(); memset(c->l.lets, 0, 5); }
        }
    }
    if (y == 191) { R32(io9, 0x64) &= 0x7fffffff; on = 0; }
}
static u32 lcol[2][192][256][16], lsum[2][192], lold[2][192]; static u8 lon[2][192][256];      // the letters of each screen; lsum: 0 = none in this line
static u8 flat[2];
#ifndef GPU
static u32 lo[2][192][256]; static u8 sharp[2][192];       // lines without 3D in them, 1 = line has 3D; flat: the screen had no 3D at all
static void write(int sc, int y) { if (lsum[sc][y]) for (int x = 0; x < 256; x++) if (lon[sc][y][x]) for (int j = 0; j < 16; j++) if (lcol[sc][y][x][j]) fb[sc][y * HR + j / 4][x * HR + j % 4] = lcol[sc][y][x][j]; }
static void enlarge(int sc) {                            // called after the last line: brings the lines without 3D to the full size
    int any = 0; for (int y = 0; y < 192; y++) any |= sharp[sc][y];
    if (any || HR != 4) {
        for (int y = 0; y < 192; y++) if (!sharp[sc][y]) { u32 *o = fb[sc][y * HR]; for (int x = 256 * HR; x--;) o[x] = lo[sc][y][x / HR]; for (int j = 1; j < HR; j++) memcpy(o + j * 256 * HR, o, 1024 * HR); }
        if (HR == 4) for (int y = 0; y < 192; y++) write(sc, y);
        flat[sc] = 0; return;
    }
    static u32 seen[2][192][256], mid[2][384][512]; u8 d[28] = {0}, m[28] = {0};     // strips of 8 lines; only what changed, and what lies next to it, is done again
    for (int i = 0; i < 24; i++) d[i + 2] = !flat[sc] || memcmp(seen[sc][i * 8], lo[sc][i * 8], 8 * 1024) || memcmp(&lold[sc][i * 8], &lsum[sc][i * 8], 32);
    memcpy(lold[sc], lsum[sc], sizeof lold[sc]);
    for (int i = 2; i < 26; i++) m[i] = d[i - 1] | d[i] | d[i + 1];
    memcpy(seen[sc], lo[sc], sizeof lo[sc]); flat[sc] = 1; int n = 0; for (int i = 2; i < 26; i++) n += m[i]; if (!n) return;
    #pragma omp parallel for schedule(dynamic) num_threads(TEAM)
    for (int i = 0; i < 24; i++) if (m[i + 2]) double_size(lo[sc][0], 256, 192, mid[sc][0], i * 8, i * 8 + 8);
    #pragma omp parallel for schedule(dynamic) num_threads(TEAM)
    for (int i = 0; i < 24; i++) if (m[i + 1] | m[i + 2] | m[i + 3]) { double_size(mid[sc][0], 512, 384, fb[sc][0], i * 16, i * 16 + 16); for (int y = 0; y < 8; y++) write(sc, i * 8 + y); }
}
#endif
static void finish(int sc, int y) {
    const Line *L = &line[sc][y]; u32 g[256]; Seen S; int hi = 0; S.any = 0;
#ifdef GPU
    Big *big = gl_now->scr[sc].px[y];
#else
    Big big[HR];
#endif
    if (L->kind == 1) hi = together(L, 1, g, big, &S);
#ifdef GPU
    else if (L->kind == 2 && L->ncap && L->caphi[0]) { hi = 1; for (int x = 0; x < 256; x++) memcpy(big[x], (u32[4]){0, 0, L->caphi[0] + x - (const u32 *)0, 16}, 16); }
#else
    else if (L->kind == 2 && L->ncap && L->caphi[0]) hi = 1, again(L->cap[0], L->caphi[0], big);
#endif
    else for (int x = 0; x < 256; x++) g[x] = L->kind ? L->bl[0][x] : 0x3f3f3f;
    const u32 mb = L->mb; u32 f = mb & 31; if (f > 16) f = 16;
    const int off = L->off, bright = mb >> 14 == 1 ? 1 : mb >> 14 == 2 ? 2 : 0;
    lsum[sc][y] = 0;
    #define SHOW(c0) ({ u32 c = off ? 0 : bright ? mix(c0, bright == 1 ? 0x3f3f3f : 0, 16 - f, f, 4) : (c0) & 0x3f3f3f; c = c << 2 | c >> 4 & 0x030303; 0xff000000 | (c & 255) << 16 | c & 0xff00 | c >> 16 & 255; })
    if (S.any) {
        u32 sum = 1; memcpy(lon[sc][y], S.on, 256);
        for (int x = 0; x < 256; x++) if (S.on[x]) for (int j = 0; j < 16; j++) { const u32 r = S.lt[x][j] ? SHOW(S.lt[x][j] & 0x3f3f3f) : 0; lcol[sc][y][x][j] = r; sum = (sum ^ r ^ x) * 0x01000193; }
        lsum[sc][y] = sum | 1;
    }
#ifdef GPU
    if (hi) for (int x = 0; x < 256; x++) big[x][0] |= (off ? 2u << 5 | 16 : bright << 5 | (bright ? f : 0)) << 24; else for (int x = 0; x < 256; x++) gl_now->lo[sc][y][x] = SHOW(g[x]);
    gl_now->scr[sc].row[y] = hi;
#else
    sharp[sc][y] = hi; for (int j = 0; j < (hi ? HR : 1); j++) {
        u32 *o = hi ? fb[sc][y * HR + j] : lo[sc][y], *in = hi ? big[j] : g; const int n = hi ? 256 * HR : 256;
        for (int x = 0; x < n; x++) o[x] = SHOW(in[x]);
    }
#endif
}
#ifdef GPU
static void enlarge(int sc) {                            // called after the last line: what is left of the work goes to the graphics chip
    static u32 seen[2][192][256]; Frame *F = gl_now; Recipe *R = &F->scr[sc]; int any = 0, let = 0; for (int y = 0; y < 192; y++) any |= R->row[y];
    for (int y = 0; y < 192; y++) if (lsum[sc][y] != lold[sc][y]) {
        let = 1; lold[sc][y] = lsum[sc][y]; F->let[F->nlet].sc = sc; F->let[F->nlet].y = y; u32 (*o)[1024] = F->let[F->nlet++].px; memset(o, 0, 4 * 4096);
        if (lsum[sc][y]) for (int x = 0; x < 256; x++) if (lon[sc][y][x]) for (int j = 0; j < 16; j++) o[j / 4][x * 4 + j % 4] = lcol[sc][y][x][j];
    }
    F->has[sc] = any; F->same[sc] = !any && !let && flat[sc] && !memcmp(seen[sc], F->lo[sc], sizeof seen[sc]); flat[sc] = !any; if (!any) { memcpy(seen[sc], F->lo[sc], sizeof seen[sc]); return; }
    for (int y = 0; y < 192; y++) if (!R->row[y]) for (int x = 0; x < 256; x++) { const u32 c = F->lo[sc][y][x] >> 2 & 0x3f3f3f; memcpy(R->px[y][x], (u32[4]){(c & 255) << 16 | c & 0xff00 | c >> 16}, 16); }
}
#endif
int speedup = 1;
void gpu_line(int y) {
    u32 pw = R16(io9, 0x304); const int skip = (frame + 1) % speedup != 0;
    for (int e = 0; e < 2; e++) {
        u8 *io = io9 + e * 0x1000; const u32 dc = R32(io, 0), dm = e ? dc >> 16 & 1 : dc >> 16 & 3; const int sc = (pw >> 15 & 1) == (u32)e, takes = !e && R32(io9, 0x64) >> 31; Line *L = &line[sc][y];
        const u16 *s = (u16 *)(vram + (dc >> 18 & 3) * 0x20000 + y * 512); lettering = FINE == 4 && zh_on && dm == 1 && !takes; L->let = letters[sc][y]; L->ncap = L->d3 = 0;
        if (skip && !takes) goto next;                       // nobody sees it and the game does not keep it
        if (dm == 1) engine(L, e, y);
        if (dm == 2) { captured(L, s); for (int x = 0; x < 256; x++) L->bl[0][x] = c15(s[x]); }      // the capture may go to the line that is being shown
        if (takes) { static Line t; if (dm != 1) engine(&t, 0, y); capture(y, dm == 1 ? L : &t); }
        if (skip) goto next;
        L->kind = dm == 3 ? 0 : dm; L->off = !(pw >> (e ? 9 : 1) & 1); L->mb = R16(io, 0x6c); L->hi = 0;
        if (L->d3) { L->hi = gx_want(sc, L->pic); if (!L->hi) L->d3 = 0; else L->hi += y * HR * 256 * HR; }
        for (int k = 0; k < L->ncap; k++) L->caphi[k] = k < 2 ? gx_want(sc, L->cap[k]->l.pic) : 0;
#ifdef GPU
        for (int k = 0; k < L->ncap; k++) L->caphi[k] = again(L->cap[k], L->caphi[k]);
#endif
        next: for (int k = 0; k < 2; k++) { ref[e][k][0] += (s16)R16(io, 0x22 + k * 16); ref[e][k][1] += (s16)R16(io, 0x26 + k * 16); }
    }
    if (y < 191 || skip) return;
    gx_sync();
    #pragma omp parallel for schedule(dynamic, 4) num_threads(TEAM)
    for (int i = 0; i < 384; i++) finish(i & 1, i >> 1);
    enlarge(0); enlarge(1);
#ifdef GPU
    memset(owner, 0, sizeof owner); gl_send();
#endif
}
void gpu_state(FILE *f, int load) { ST(ref); }

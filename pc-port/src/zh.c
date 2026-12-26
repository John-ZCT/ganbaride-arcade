// Traditional Chinese: loads zh-hant.dat (made by zh-hant/build_pc.py), which holds only what is different from the game file, and gives the
// story font extra rows. The game's font image has 16 rows; the lookup returns row 16 and up, and texel() reads those from here.
// The names and place labels work the same way: build_pc.py points their sprites at rows 256 and up of their picture.
#include "hw.h"
static u8 *sheet, *low, *hd, *big, *tiles, sample[64]; static u16 find[0x8000]; static u16 slot[0x10000]; static u32 cells; int zh_on, zh_page;

// ---- the changed archives. They get places behind the end of the game file and are put together there when the game first reads them ----
typedef struct { u32 id, check, size, first, n; } Arc;                          // n changed files in it, the first one at ref[first]
typedef struct { u32 file, steps; } Ref;
static const u8 *data; static const Arc *arc; static const Ref *ref; static u32 narc, (*at)[3]; u32 zh_from = ~0u;     // at: where the old one is, the new one, and whether that is done
static u32 number(const u8 **p) { u32 v = 0; for (int i = 0;; i += 7) { const u8 b = *(*p)++; v |= (u32)(b & 127) << i; if (b < 128) return v; } }
static u16 *open_lzs(const u8 *b, u32 *size) {                                    // see rom-analysis/paz.py
    *size = R32(b, 16); const u32 n = (*size + 1) / 2; u16 *o = malloc(n * 2 + 16); const u8 *q = b + R32(b, 8), *lit = b + R32(b, 12); if (!o) exit(1);
    for (u32 i = 0; i < n;) { u32 f = R16(q, 0); q += 2;
        for (int k = 0; k < 16 && i < n; k++, f >>= 1) if (f & 1) o[i++] = R16(lit, 0), lit += 2; else { const u32 w = R16(q, 0); q += 2; for (u32 l = (w & 7) + 1; l-- && i < n; i++) o[i] = o[i - (w >> 3)]; } }
    return o;
}
static u32 pack_lzs(const u16 *h, u32 size, const u8 *head, u8 *out) {            // step by step like compress() in zh-hant/build_rom.py, so that the size is the one it found
    const u32 n = (size + 1) / 2, start = R32(head, 8); static __thread s32 last[0x10000]; s32 *prev = malloc(n * 4 + 4); u16 *lit = malloc(n * 2 + 2), *flags = 0; u32 nl = 0, at = 0; u8 *q = out + start; if (!prev || !lit) exit(1); memset(last, 0xff, sizeof last);
    #define PAIR(k) ((u16)(h[k] * 0x9e37u ^ h[(k) + 1] * 0x79b1u))
    for (u32 i = 0; i < n; at++) {
        if (at % 16 == 0) flags = (u16 *)q, *flags = 0, q += 2;
        u32 best = 0, dist = 0;
        if (i + 1 < n) for (s32 j = last[PAIR(i)], tries = 64; j >= 0 && i - j <= 0x1fff && tries; j = prev[j]) {
            if (h[j] != h[i] || h[j + 1] != h[i + 1]) continue;
            u32 l = 2; while (l < 8 && i + l < n && h[j + l] == h[i + l]) l++;
            if (l > best) best = l, dist = i - j;
            if (l == 8) break; tries--;
        }
        if (best) R16(q, 0) = dist << 3 | (best - 1), q += 2; else *flags |= 1 << at % 16, lit[nl++] = h[i], best = 1;
        for (u32 k = i; k < i + best; k++) if (k + 1 < n) prev[k] = last[PAIR(k)], last[PAIR(k)] = k;
        i += best;
    }
    memcpy(out, head, start); const u32 lo = q - out; memcpy(q, lit, nl * 2); R32(out, 12) = lo; R32(out, 16) = size; R32(out, 20) = lo + nl * 2; free(prev); free(lit); return lo + nl * 2;
}
static void build(u32 i) {
    const Arc *a = &arc[i]; const u8 *from = rom + at[i][0]; u32 size, room; u8 *old = (u8 *)open_lzs(from, &size); const u32 dir = R32(old, 12), files = R32(old, 16); room = size + files * 16 + 16;
    for (u32 k = 0; k < a->n; k++) { const u8 *p = data + ref[a->first + k].steps; room += number(&p); }
    u8 *o = calloc(room + 16, 1); if (!o) exit(1); u32 end = R32(old, dir); memcpy(o, old, end);
    for (u32 f = 0; f < files; f++) {                                           // one after the other, each at a multiple of 16
        const u8 *s = old + R32(old, dir + f * 32), *p = 0; u32 n = R32(old, dir + f * 32 + 4); if (f) end = (end + 15) & ~15u; u8 *t = o + end;
        for (u32 k = 0; k < a->n; k++) if (ref[a->first + k].file == f) p = data + ref[a->first + k].steps;
        if (!p) memcpy(t, s, n); else { n = number(&p); for (u32 x = 0; x < n;) { u32 l = number(&p); memcpy(t + x, s + x, l); x += l; l = number(&p); memcpy(t + x, p, l); x += l; p += l; } }
        R32(o, dir + f * 32) = end; R32(o, dir + f * 32 + 4) = n; end += n;
    }
    R32(o, 20) = end; u8 *z = malloc(end * 2 + R32(from, 8) + 64); if (!z) exit(1);
    const u32 n = pack_lzs((u16 *)o, end, from, z); if (n != a->size) fprintf(stderr, "archive %u: %u bytes, not %u\n", a->id, n, a->size); memcpy(rom + at[i][1], z, n < a->size ? n : a->size); free(z); free(o); free(old); at[i][2] = 1;
}
void zh_need(u32 a) {                                                          // the game reads at place a, behind zh_from
    static u32 i; if (i >= narc || a < at[i][1] || (i + 1 < narc && a >= at[i + 1][1])) { u32 lo = 0, hi = narc; while (hi - lo > 1) { const u32 m = (lo + hi) / 2; if (a >= at[m][1]) lo = m; else hi = m; } i = lo; }
    if (!at[i][2]) build(i);
}
int zh_load(const char *path) {
    FILE *f = data_open(path); if (!f) return 0;
    fseek(f, 0, SEEK_END); const u32 n = ftell(f); rewind(f); u8 *b = malloc(n + 8); const int ok = b && fread(b, 1, n, f) == n; fclose(f);
    if (!ok || n < 84 || memcmp(b, "ZHG2", 4)) { free(b); return 0; }
    const u32 na = R32(b, 4), ng = R32(b, 8), p = R32(b, 12), left = R32(b, 16), fat = R32(rom, 0x48), files = R32(rom, 0x4c) / 8; u32 end = (romsize + 0x1ff) & ~0x1ffu, all = end;
    if (p > n || n - p != left || 84 + na * 20ull > p) { free(b); return 0; }
    data = b; arc = (const Arc *)(b + 84); ref = (const Ref *)(arc + na); at = calloc(na + 1, sizeof *at); for (u32 i = 0; i < na; i++) all += arc[i].size + 0x1ff & ~0x1ffu;
    u8 *r = realloc(rom, all); if (!r || !at) { free(b); return 0; } rom = r; memcpy(sample, b + 20, 64);
    for (u32 i = 0; i < na; i++) {
        const u32 e = fat + arc[i].id * 8; u32 a = 0, z = 0; if (arc[i].id < files) a = R32(rom, e), z = R32(rom, e + 4) - a; u64 h = z; at[i][0] = a; at[i][1] = end; at[i][2] = 1;
        if (a < romsize && z <= romsize - a) for (u32 k = 0; k < z; k += 8) { u64 v = 0; memcpy(&v, rom + a + k, z - k < 8 ? z - k : 8); h = (h ^ v) * 0x9e3779b97f4a7c15u; h ^= h >> 29; }
        if (!z || (u32)h != arc[i].check) { fprintf(stderr, "archive %u is another one in this game file\n", arc[i].id); continue; }        // that one stays as it is
        R32(rom, e) = end; R32(rom, e + 4) = end + arc[i].size; at[i][2] = 0; end += arc[i].size + 0x1ff & ~0x1ffu;
    }
    zh_from = na ? at[0][1] : ~0u; narc = na; romsize = end; zh_page = 1; if (!left) return 1;                    // the Japanese one ends here
    const u32 small = ng * 130 + 128 + 0x8000, fine = 4 + (512 + ng + 256 + 256) * 2048; if (ng > 111 * 32 || left < small + fine + 16) return 0;
    big = b + p + small + fine; const u64 z = 16 + 16ull * R32(big, 4) + 16ull * R32(big, 8) + 4ull * R32(big, 12), rest = left - small - fine; if (memcmp(big, "HDTX", 4) || rest < z + 8) { big = 0; return 0; }
    u8 *t = big + z; const u32 nt = R32(t, 4); if (memcmp(t, "HDTL", 4) || nt > 0x4000 || rest != z + 8 + nt * 1096ull) { big = 0; return 0; }
    for (u32 i = 0; i < nt; i++) { u32 k = R32(t, 8 + i * 1096) & 0x7fff; while (find[k]) k = (k + 1) & 0x7fff; find[k] = i + 1; }
    tiles = t + 8; for (u32 i = 0; i < ng; i++) slot[R16(b, p + i * 2)] = 512 + i;
    sheet = b + p + ng * 2; low = sheet + ng * 128; cells = 512 + ng; hd = b + p + small + 4; return zh_on = 1;
}
// Stands in for the game's character lookup at 0203b21c: r0 = font, r1 = character code, returns column | row << 8
int zh_glyph(Cpu *C) {
    if ((C->r[1] & 0xffff) == 0x9e98) {                                         // filler from build_pc.py, takes no room:
        if (C->r[14] == 0x203ba5c) C->pc = 0x203bbec;                           // the story text printer goes straight on to the next character
        else { C->r[0] = 0xffff; C->pc = C->r[14]; } return 1;
    }
    u32 s = slot[C->r[1] & 0xffff], bin = s ? rd32(C, C->r[0] + 4) : 0;
    if (!s || rd32(C, bin + 8) != 32 || rd32(C, bin + 12) != 16) return 0;      // only the 32 x 16 story font
    C->r[0] = (s & 31) | (s >> 5) << 8; C->pc = C->r[14]; return 1;
}
// Palette index of a texel in row 256 or below, or -1 if the texture is none of these three:
// f = 3, 512 wide: story font. f = 3, 256 wide: picture with the names and place labels. f = 2: font of the card texts, 4 colours, no outline
int zh_texel(const u8 *tex, int s, int t, int w, int f) {
    if (!tex || memcmp(tex + (f == 2 ? 0x3200 : 0x3000), f == 2 ? low + 64 + 0x8000 : w == 512 ? sample : low, 64)) return -1;
    if (w == 256) return s < 256 && t < 512 ? low[64 + (t - 256) * 128 + (s >> 1)] >> (s & 1) * 4 & 15 : 0;
    u32 i = (t >> 4) * 32 + (s >> 4) - 512; int v = sheet[i * 128 + (t & 15) * 8 + ((s & 15) >> 1)] >> (s & 1) * 4 & 15; return f == 3 ? v : v == 15 ? 2 : 0;
}
// The redrawn letters of a picture at 4 times the size, see lettering() in build_pc.py. key: from hash() in gpu3d.c
const u32 *zh_letters(u64 key, u32 *runs, const u8 **blocks) {
    if (!big) return 0;
    const u32 n = R32(big, 4), nb = R32(big, 8); const u8 *h = big + 16; *blocks = h + n * 16;
    for (u32 i = 0; i < n; i++, h += 16) if (*(u64 *)h == key) { *runs = R32(h, 12); return (const u32 *)(*blocks + nb * 16) + R32(h, 8); }
    return 0;
}
// The same for a tile of the 2D pictures, n bytes long: what turns its 64 values into those without the letter (xor), then a block of 4 x 4 for each one. See tiles() in build_pc.py
const u8 *zh_tile(const u8 *t, int n) {
    if (!tiles) return 0;
    u64 h = n; for (int i = 0; i < n; i += 8) { h = (h ^ *(u64 *)(t + i)) * 0x9e3779b97f4a7c15u; h ^= h >> 29; }
    for (u32 k = h & 0x7fff; find[k]; k = (k + 1) & 0x7fff) { const u8 *p = tiles + (find[k] - 1) * 1096; if (*(u64 *)p == h) return p + 8; }
    return 0;
}
// The same letters for the sharp picture, 64 x 64 for each cell of 16 x 16. Which texture is it: 0 = none of these, 1 = story font, 2 = names and place labels, 3 = font of the card texts
int zh_sheet(const u8 *tex, int w, int h, int f, float t) {
    if (!hd || !tex) return 0;
    if (f == 3 && h == 256 && w == 512) return !memcmp(tex + 0x3000, sample, 64);
    if (f == 3 && h == 256 && w == 256) return t >= 256 && !memcmp(tex + 0x3000, low, 64) ? 2 : 0;
    return f == 2 && h == 128 && w == 512 && !memcmp(tex + 0x3200, low + 64 + 0x8000, 64) ? 3 : 0;
}
const u8 *zh_large(u32 *n) { *n = cells; return hd; }
// 0 = clear, up to 7 = outline, up to 15 = body, between 2 x 2 pixels. box: the part that belongs to this picture, in pixels at 4 times the size
float zh_smooth(int kind, float s, float t, const int *box) {
    int cs = (int)s >> 4, ct = (int)t >> 4, lim[4] = {cs * 64, cs * 64 + 63, ct * 64, ct * 64 + 63}, X[2], Y[2]; const u8 *p; int wide = 32;
    if (kind == 2) { lim[0] = box[0]; lim[1] = box[1] + 3; lim[2] = box[2] - 1024; lim[3] = box[3] - 1021; t -= 256; p = hd + cells * 2048; wide = 512; for (int i = 0; i < 4; i++) lim[i] = lim[i] < 0 ? 0 : lim[i] > 1023 ? 1023 : lim[i]; }
    else {
        u32 i = ct * 32 + cs; if (s < 0 || t < 0 || cs > 31) return 0;
        if (kind == 3 && i < 256) i += cells + 256; else if (i >= cells) return 0;      // rows 16 and up are the same for both fonts
        p = hd + i * 2048;
        s -= cs * 16; t -= ct * 16; lim[0] = lim[2] = 0; lim[1] = lim[3] = 63;
    }
    s = s * 4 - .5f; t = t * 4 - .5f; int x = (int)(s + 1) - 1, y = (int)(t + 1) - 1; s -= x; t -= y;
    for (int i = 0; i < 2; i++) { X[i] = x + i < lim[0] ? lim[0] : x + i > lim[1] ? lim[1] : x + i; Y[i] = y + i < lim[2] ? lim[2] : y + i > lim[3] ? lim[3] : y + i; }
    #define V(i, j) (p[Y[j] * wide + (X[i] >> 1)] >> (X[i] & 1) * 4 & 15)
    float a = V(0, 0) + (V(1, 0) - V(0, 0)) * s, b = V(0, 1) + (V(1, 1) - V(0, 1)) * s; return a + (b - a) * t;
}

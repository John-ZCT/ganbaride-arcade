// Traditional Chinese: loads zh-hant.dat (made by zh-hant/build_pc.py), swaps in the translated archives, and gives the
// story font extra rows. The game's font image has 16 rows; the lookup returns row 16 and up, and texel() reads those from here.
// The names and place labels work the same way: build_pc.py points their sprites at rows 256 and up of their picture.
#include "hw.h"
static u8 *sheet, *low, *hd, *big, *tiles, sample[64]; static u16 find[0x8000]; static u16 slot[0x10000]; static u32 cells; int zh_on;
int zh_load(const char *path) {
    FILE *f = data_open(path); if (!f) return 0;
    fseek(f, 0, SEEK_END); u32 n = ftell(f), p = 76, end = (romsize + 0x1ff) & ~0x1ffu; rewind(f); u8 *b = malloc(n); int ok = b && fread(b, 1, n, f) == n; fclose(f);
    if (!ok || n < 76 || memcmp(b, "ZHGB", 4)) { free(b); return 0; }
    u32 nf = R32(b, 4), ng = R32(b, 8), fat = R32(rom, 0x48), files = R32(rom, 0x4c) / 8; u8 *r = realloc(rom, end + n + 0x200 * nf); if (!r) { free(b); return 0; }
    rom = r; memcpy(sample, b + 12, 64);
    for (u32 i = 0; i < nf; i++) {
        if (p + 8 > n) return 0;
        u32 id = R32(b, p), z = R32(b, p + 4); p += 8; if (id >= files || z > n - p) return 0;
        memcpy(rom + end, b + p, z); R32(rom, fat + id * 8) = end; R32(rom, fat + id * 8 + 4) = end + z; end = (end + z + 0x1ff) & ~0x1ffu; p += (z + 3) & ~3u;
    }
    const u32 small = ng * 130 + 128 + 0x8000, fine = 4 + (512 + ng + 256 + 256) * 2048; if (ng > 111 * 32 || n - p != small && n - p < small + fine + 16) return 0;
    if (n - p != small) { big = b + p + small + fine; const u64 z = 16 + 16ull * R32(big, 4) + 16ull * R32(big, 8) + 4ull * R32(big, 12), left = n - p - small - fine; if (memcmp(big, "HDTX", 4) || left < z + 8) { big = 0; return 0; }
        u8 *t = big + z; const u32 nt = R32(t, 4); if (memcmp(t, "HDTL", 4) || nt > 0x4000 || left != z + 8 + nt * 1096ull) { big = 0; return 0; }
        for (u32 i = 0; i < nt; i++) { u32 k = R32(t, 8 + i * 1096) & 0x7fff; while (find[k]) k = (k + 1) & 0x7fff; find[k] = i + 1; }
        tiles = t + 8; }
    romsize = end; for (u32 i = 0; i < ng; i++) slot[R16(b, p + i * 2)] = 512 + i;
    sheet = b + p + ng * 2; low = sheet + ng * 128; cells = 512 + ng; hd = n - p == small ? 0 : b + p + small + 4; return zh_on = 1;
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
// The same for a tile of the 2D pictures, n bytes long: its 64 values without the letter, then a block of 4 x 4 for each one. See tiles() in build_pc.py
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

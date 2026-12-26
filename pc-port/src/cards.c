// The card pictures enlarged beforehand with Real-ESRGAN, from cards-hd.dat (made by zh-hant/cards_hd.py). Without this file four_times() does the cards too.
#include "hw.h"
#include <stdlib.h>
typedef struct { u64 key; u32 at; u16 w, h; } Card;                             // the file: "HDCD", their number, these, then blocks of 4 x 4 pixels in 8 bytes; w, h in blocks
static FILE *file; static Card *card; static u32 cards;
int cards_load(const char *path) {
    u32 head[2]; if (!(file = data_open(path))) return 0;
    fseek(file, 0, SEEK_END); const u32 size = ftell(file); rewind(file);
    if (fread(head, 4, 2, file) == 2 && !memcmp(head, "HDCD", 4) && head[1] < 0x10000 && (card = malloc(head[1] * sizeof *card)) && fread(card, sizeof *card, head[1], file) == head[1]) cards = head[1];
    for (u32 i = 0; i < cards; i++) if (card[i].w * card[i].h * 8ull + card[i].at > size) cards = 0;
    return cards;
}
int card_known(u64 key) { for (u32 i = 0; i < cards; i++) if (card[i].key == key) return 1; return 0; }
// px: a picture of w x h at 4 times its size, as in gpu3d.c. Takes the colours of the card with this key; what is clear stays clear
void card_colours(u64 key, u32 *px, int w, int h) {
    const Card *c = card, *end = card + cards; while (c < end && c->key != key) c++;
    if (c == end || c->w > w || c->h > h) return;
    const u32 n = c->w * c->h; struct { u16 a, b; u32 i; } *z = malloc(n * 8); if (!z) return;
    if (!fseek(file, c->at, SEEK_SET) && fread(z, 8, n, file) == n) for (u32 i = 0; i < n; i++) {
        u32 pal[4]; for (int j = 0; j < 4; j++) { u32 v = 0; const u32 k = (u32[]){3, 0, 2, 1}[j]; for (int s = 0; s < 3; s++) {      // 3 steps from colour b to colour a
            static const u8 AT[3] = {11, 5, 0}; const u32 a = s == 1 ? z[i].a >> 5 & 63 : (z[i].a >> AT[s] & 31) * 63 / 31, b = s == 1 ? z[i].b >> 5 & 63 : (z[i].b >> AT[s] & 31) * 63 / 31; v |= (a * k + b * (3 - k) + 1) / 3 << s * 8; } pal[j] = v; }
        for (int j = 0; j < 16; j++) { u32 *o = px + (i / c->w * 4 + j / 4) * w * 4 + i % c->w * 4 + j % 4; *o = *o & 0xff000000 | pal[z[i].i >> j * 2 & 3]; }
    }
    free(z);
}

// DS hardware the game talks to, replaced by PC code
#pragma once
#include "cpu.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
extern Cpu cpu9, cpu7;
extern u8 mainram[0x400000], pal[0x4000], oam[0x4000], vram[0xa4000];   // banks A-I back to back
extern u8 io9[0x1080], io7[0x1080];
extern u8 *rom; extern u32 romsize;
extern int vcount, verbose; extern u32 frame;
extern u16 keys; extern int touch_x, touch_y, touching;                 // keys: 1 = held; bits 0-9 KEYINPUT, 10 X, 11 Y
#ifdef GPU                                                               // the display pictures are drawn by the graphics chip (gles.c), here they are only drawn as large as on the DS, for the game itself
#define HR 1
#define FINE 4
#include "gles.h"
#define TEAM 4                                                           // threads that share the work on a picture
FILE *data_open(const char *name);
#else
#define TEAM 8
#define data_open(name) fopen(name, "rb")
#endif
#ifndef HR
#define HR 4                                                             // 3D pictures have HR x HR pixels for each pixel of the DS
#endif
#ifndef FINE
#define FINE HR                                                          // the size of what is seen
#endif
extern u32 fb[2][192 * HR][256 * HR];                                    // [0] = top screen, 0xffRRGGBB
#define R16(io, o) (*(u16 *)((io) + (o)))
#define R32(io, o) (*(u32 *)((io) + (o)))
#define LOG(...) do { if (verbose) fprintf(stderr, __VA_ARGS__); } while (0)

void cpu_init(void); void run(Cpu *C, int budget); void irq(Cpu *C, int n);
void hw_init(const char *savepath); void hw_line(void); void hw_save(void); extern u8 *const kept;      // kept: 4 KB of the save chip the game never uses
void hw_state(FILE *f, int load);                                        // test runner only: save or load the whole machine
#define ST(x) (load ? fread(&(x), 1, sizeof(x), f) : fwrite(&(x), 1, sizeof(x), f))
void gpu_state(FILE *f, int load); void gx_state(FILE *f, int load); void snd_state(FILE *f, int load);
void dma_event(Cpu *C, int mode); u32 vram_rd(int bank, u32 a);

// zh.c
extern int zh_on, zh_page; extern u32 zh_from; int zh_load(const char *path); void zh_need(u32 a); int zh_glyph(Cpu *C); int zh_texel(const u8 *tex, int s, int t, int w, int f); int zh_sheet(const u8 *tex, int w, int h, int f, float t); const u8 *zh_tile(const u8 *t, int n); const u32 *zh_letters(u64 key, u32 *runs, const u8 **blocks); float zh_smooth(int kind, float s, float t, const int *box); const u8 *zh_large(u32 *cells); int cards_load(const char *path); int card_known(u64 key); void card_colours(u64 key, u32 *px, int w, int h);
// gpu2d.c
extern u8 *bgA[32], *bgB[8], *objA[16], *objB[8], *extpal[2][4], *objpal[2], *texmem[4], *texpal[6];   // 16 KB pages; extpal 8 KB slots; texmem 128 KB
extern int speedup;                                                      // the game makes this many frames for each one that is drawn: the last one before frame % speedup is 0 again
void gpu_line(int y); void gpu_vblank(void); void gpu_refwrite(int eng, u32 off);
// gpu3d.c
void gx_cmd(u32 cmd, u32 v); void gx_fifo(u32 v); u32 gx_rd(u32 off); void gx_wr(u32 off, u32 v, int size); void gx_vblank(void); void gx_draw(void);
#define PIXEL(layer, y) ((const u32 *)0 + ((layer) << 16 | (y) << 8))        // with GPU, the 3D pictures are not in memory. In place of pointers there are numbers: layer (counted from 1), line, pixel
extern int gx_smooth; int gx_live(void); const u32 *gx_full(void); const u32 *gx_want(int sc, int pic); void gx_sync(void);                 // drawn pictures: r | g << 8 | b << 16 (6 bits each) | alpha 0-31 << 24
// scale.c
void double_size(const u32 *in, int w, int h, u32 *out, int y0, int y1); u32 *four_times(const u32 *in, int w, int h);
// snd.c
void snd_wr(u32 off, u32 v, int size); u32 snd_rd(u32 off); void snd_line(void); int snd_take(s16 *out, int max);

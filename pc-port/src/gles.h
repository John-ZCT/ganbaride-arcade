// What the game hands to the phone's graphics chip for one frame (gles.c). Filled by gpu2d.c and gpu3d.c when they are compiled with GPU
#pragma once
#include "cpu.h"
typedef struct { float x, y, z, w, s, t, c[3], pa; s16 box[4]; } Corner;                      // x, y: pixels of the large picture; z: 0 to 1; s, t: pixels of the DS's texture; box: see prepare() in gpu3d.c
typedef struct { int first, n, tex; u8 wrap, md, fmt, Z, id, trans; u32 zc[2]; } Batch;       // triangles that look alike. tex: number of the texture, -1 = none; fmt: 1 = clear or solid, 2 = half transparent; trans: 0 = solid, 1 = half transparent, 2 = parts of it may be solid
typedef struct { int layer, nc, nb, maxc, maxb, bright, blend; Corner *c; Batch *b; u32 toon[32]; } List;      // one 3D picture
typedef struct { int tex, w, h, grow; u32 *px; } Upload;                                      // px is freed after use, 0 = throw the texture away. grow: 0 = a small one, for now, 1 = enlarge it 4 times, 4 = it is already
typedef struct { u32 px[192][256][4]; u8 row[192]; } Recipe;                                  // how each pixel of the DS is put together, see together() in gpu2d.c. row: has 3D in it
// px[0]: the colour if the 3D picture is clear here | brightness << 24 | (1 to white, 2 to black) << 29.  px[1]: the colour it is mixed with
// px[2]: pixel x | y << 8 | picture << 16 (0 none, 1-8 a List, 65-68 one of in) | 1 << 31 if it counts as solid.  px[3]: parts of 16 of the 3D picture | of the other colour << 8 | 1 << 16: by its own alpha instead
typedef struct Frame {
    List list[12]; int nlist; Upload *up; int nup, maxup;
    Recipe scr[2], in[4]; u8 has[2], hasin[4];                                                // in: captured pictures, put together first. has: the screen has 3D in it
    u32 lo[2][192][256]; u8 same[2];                                                          // the screen without 3D; same: nothing in it has changed
    int nlet; struct { u8 sc, y; u32 px[4][1024]; } let[384];                                 // lines with new large letters
    u64 due;                                                                                  // when to show it
} Frame;
extern Frame *gl_now;                                                                         // the one being filled
void gl_send(void);                                                                           // called when it is complete: queues it and puts an empty one in gl_now
void gl_upload(int tex, int w, int h, int grow, u32 *px);
// For the thread that owns the graphics chip. All frames have to be drawn, in their order, as the later ones need what the earlier ones brought
Frame *gl_take(int ms); int gl_more(void); void gl_done(Frame *f);                            // the next one, 0 if none comes in that time; is there another one already?
int gl_start(void); void gl_draw(Frame *f);
void gl_show(const float r[2][4], int w, int h);                                              // r: x, y, width and height of each DS screen on the phone's screen of w x h
void gl_read(u32 *out);                                                                       // for tests: both screens, as in fb of the PC version

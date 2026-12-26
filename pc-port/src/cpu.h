// Guest CPU state and the memory access used by the converted code in gen/
#pragma once
#include <stdint.h>
#include <string.h>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64;

typedef struct Cpu {
    u32 r[16], n, z, c, v, pc;      // pc bit 0 = Thumb
    s32 cyc;                        // instructions left in this time slice
    u32 t, q, mode, ioff, foff, spsr, bank[6][3];
    int id, halt;
    u32 ie, iff, ime, budget, synced;
    u8 *pt[1 << 18];                // 16 KB pages; NULL = I/O or unmapped, handled by hw.c
} Cpu;
typedef void (*Fn)(Cpu *);
typedef struct { Fn fn; u32 lo; s16 cpu, ov, thumb; } Chunk;
typedef struct { u32 base, size, off; u8 sig[32]; } Overlay;   // sig = the 32 bytes at off
extern const Chunk chunks[]; extern const int nchunks; extern const Overlay overlays[];

#define fN C->n
#define fZ C->z
#define fC C->c
#define fV C->v
#define likely(x) __builtin_expect(!!(x), 1)

u32 io_rd(Cpu *C, u32 a, int size); void io_wr(Cpu *C, u32 a, u32 v, int size);
void undef(Cpu *C, u32 a, u32 op); void swi(Cpu *C, u32 n);
u32 get_cpsr(Cpu *C); void set_cpsr(Cpu *C, u32 v); void ret_spsr(Cpu *C); u32 *usr(Cpu *C, int i);
u32 cp15_rd(Cpu *C, int n, int m, int o); void cp15_wr(Cpu *C, int n, int m, int o, u32 v);

static inline u32 rd8(Cpu *C, u32 a) { u8 *p = C->pt[a >> 14]; return likely(p) ? p[a & 0x3fff] : io_rd(C, a, 1); }
static inline u32 rd16(Cpu *C, u32 a) { u8 *p = C->pt[a >> 14]; a &= ~1u; if (likely(p)) { u16 v; memcpy(&v, p + (a & 0x3fff), 2); return v; } return io_rd(C, a, 2); }
static inline u32 rd32(Cpu *C, u32 a) { u8 *p = C->pt[a >> 14]; a &= ~3u; if (likely(p)) { u32 v; memcpy(&v, p + (a & 0x3fff), 4); return v; } return io_rd(C, a, 4); }
static inline u32 rdr32(Cpu *C, u32 a) { u32 v = rd32(C, a), n = (a & 3) * 8; return n ? v >> n | v << (32 - n) : v; }
static inline void wr8(Cpu *C, u32 a, u32 v) { u8 *p = C->pt[a >> 14]; if (likely(p)) p[a & 0x3fff] = v; else io_wr(C, a, v & 255, 1); }
static inline void wr16(Cpu *C, u32 a, u32 v) { u8 *p = C->pt[a >> 14]; a &= ~1u; if (likely(p)) memcpy(p + (a & 0x3fff), &v, 2); else io_wr(C, a, v & 0xffff, 2); }
static inline void wr32(Cpu *C, u32 a, u32 v) { u8 *p = C->pt[a >> 14]; a &= ~3u; if (likely(p)) memcpy(p + (a & 0x3fff), &v, 4); else io_wr(C, a, v, 4); }

static inline u32 sh0(u32 m, u32 n, u32 *k) { if (!n) return m; if (n > 32) { *k = 0; return 0; } *k = m >> (32 - n) & 1; return n == 32 ? 0 : m << n; }
static inline u32 sh1(u32 m, u32 n, u32 *k) { if (!n) return m; if (n > 32) { *k = 0; return 0; } *k = m >> (n - 1) & 1; return n == 32 ? 0 : m >> n; }
static inline u32 sh2(u32 m, u32 n, u32 *k) { if (!n) return m; if (n > 31) { *k = m >> 31; return (s32)m >> 31; } *k = m >> (n - 1) & 1; return (s32)m >> n; }
static inline u32 sh3(u32 m, u32 n, u32 *k) { if (!n) return m; n &= 31; if (!n) { *k = m >> 31; return m; } *k = m >> (n - 1) & 1; return m >> n | m << (32 - n); }
static inline u32 qsat(Cpu *C, s64 v) { if (v > INT32_MAX) { C->q = 1; return INT32_MAX; } if (v < INT32_MIN) { C->q = 1; return (u32)INT32_MIN; } return (u32)v; }
static inline u32 addq(Cpu *C, u32 a, u32 b) { s64 s = (s64)(s32)a + (s32)b; if (s != (s32)s) C->q = 1; return a + b; }

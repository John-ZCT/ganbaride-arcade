// What differs between a Windows PC and an Android phone: threads, and the names of the processor's instructions that work on four numbers at once
#pragma once
#ifdef _WIN32
#define API __declspec(dllimport)
API void *CreateThread(void *, size_t, unsigned long (*)(void *), void *, unsigned long, void *); API void *CreateSemaphoreA(void *, long, long, void *); API int ReleaseSemaphore(void *, long, void *); API unsigned long WaitForSingleObject(void *, unsigned long);
#else
#include <pthread.h>
#include <semaphore.h>
static inline void *CreateSemaphoreA(void *a, long n, long max, void *name) { sem_t *s = malloc(sizeof *s); sem_init(s, 0, n); return s; }
static inline int ReleaseSemaphore(void *s, long n, void *before) { return !sem_post(s); }
static inline unsigned long WaitForSingleObject(void *s, unsigned long ms) { while (sem_wait(s)) {} return 0; }
static inline void *CreateThread(void *a, size_t stack, unsigned long (*f)(void *), void *x, unsigned long flags, void *id) { pthread_t t; return pthread_create(&t, 0, (void *(*)(void *))f, x) ? 0 : (void *)f; }
#endif

#ifndef __aarch64__
#include <smmintrin.h>
#else                                                   // the ones used here, with the same results as on a PC, also for numbers that do not fit
#include <arm_neon.h>
typedef float32x4_t __m128; typedef int32x4_t __m128i;
#define I static inline __attribute__((always_inline))
#define S8(a) vreinterpretq_s8_s32(a)
#define U8(a) vreinterpretq_u8_s32(a)
#define S16(a) vreinterpretq_s16_s32(a)
#define U32(a) vreinterpretq_u32_s32(a)
#define F2U(a) vreinterpretq_u32_f32(a)
#define U2F(a) vreinterpretq_f32_u32(a)
I __m128 _mm_set1_ps(float a) { return vdupq_n_f32(a); }
I __m128 _mm_setzero_ps(void) { return vdupq_n_f32(0); }
I __m128 _mm_loadu_ps(const float *p) { return vld1q_f32(p); }
I void _mm_storeu_ps(float *p, __m128 a) { vst1q_f32(p, a); }
I __m128 _mm_add_ps(__m128 a, __m128 b) { return vaddq_f32(a, b); }
I __m128 _mm_sub_ps(__m128 a, __m128 b) { return vsubq_f32(a, b); }
I __m128 _mm_mul_ps(__m128 a, __m128 b) { return vmulq_f32(a, b); }
I __m128 _mm_div_ps(__m128 a, __m128 b) { return vdivq_f32(a, b); }
I __m128 _mm_min_ps(__m128 a, __m128 b) { return vbslq_f32(vcltq_f32(a, b), a, b); }
I __m128 _mm_max_ps(__m128 a, __m128 b) { return vbslq_f32(vcgtq_f32(a, b), a, b); }
I __m128 _mm_floor_ps(__m128 a) { return vrndmq_f32(a); }
I __m128 _mm_cmplt_ps(__m128 a, __m128 b) { return U2F(vcltq_f32(a, b)); }
I __m128 _mm_cmple_ps(__m128 a, __m128 b) { return U2F(vcleq_f32(a, b)); }
I __m128 _mm_cmpeq_ps(__m128 a, __m128 b) { return U2F(vceqq_f32(a, b)); }
I __m128 _mm_and_ps(__m128 a, __m128 b) { return U2F(vandq_u32(F2U(a), F2U(b))); }
I __m128 _mm_or_ps(__m128 a, __m128 b) { return U2F(vorrq_u32(F2U(a), F2U(b))); }
I __m128 _mm_andnot_ps(__m128 a, __m128 b) { return U2F(vbicq_u32(F2U(b), F2U(a))); }
I __m128 _mm_blendv_ps(__m128 a, __m128 b, __m128 m) { return vbslq_f32(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(m), 31)), b, a); }
I int _mm_movemask_ps(__m128 a) { static const u32 w[4] = {1, 2, 4, 8}; return vaddvq_u32(vandq_u32(vreinterpretq_u32_s32(vshrq_n_s32(vreinterpretq_s32_f32(a), 31)), vld1q_u32(w))); }
I __m128 _mm_castsi128_ps(__m128i a) { return vreinterpretq_f32_s32(a); }
I __m128i _mm_castps_si128(__m128 a) { return vreinterpretq_s32_f32(a); }
I __m128 _mm_cvtepi32_ps(__m128i a) { return vcvtq_f32_s32(a); }
I __m128i fits(__m128 a, __m128i v) { const uint32x4_t ok = vandq_u32(vcgeq_f32(a, vdupq_n_f32(-2147483648.f)), vcltq_f32(a, vdupq_n_f32(2147483648.f))); return vbslq_s32(ok, v, vdupq_n_s32(INT32_MIN)); }
I __m128i _mm_cvttps_epi32(__m128 a) { return fits(a, vcvtq_s32_f32(a)); }
I __m128i _mm_cvtps_epi32(__m128 a) { return fits(a, vcvtnq_s32_f32(a)); }
I __m128i _mm_setzero_si128(void) { return vdupq_n_s32(0); }
I __m128i _mm_set1_epi32(int a) { return vdupq_n_s32(a); }
I __m128i _mm_set1_epi16(short a) { return vreinterpretq_s32_s16(vdupq_n_s16(a)); }
I __m128i _mm_set1_epi64x(s64 a) { return vreinterpretq_s32_s64(vdupq_n_s64(a)); }
I __m128i _mm_setr_epi32(int a, int b, int c, int d) { const s32 v[4] = {a, b, c, d}; return vld1q_s32(v); }
I __m128i _mm_cvtsi32_si128(int a) { return vsetq_lane_s32(a, vdupq_n_s32(0), 0); }
I int _mm_cvtsi128_si32(__m128i a) { return vgetq_lane_s32(a, 0); }
#define _mm_extract_epi32(a, n) vgetq_lane_s32(a, n)
I __m128i _mm_loadu_si128(const __m128i *p) { return vreinterpretq_s32_u8(vld1q_u8((const u8 *)p)); }
I void _mm_storeu_si128(__m128i *p, __m128i a) { vst1q_u8((u8 *)p, U8(a)); }
I __m128i _mm_loadl_epi64(const __m128i *p) { return vreinterpretq_s32_u8(vcombine_u8(vld1_u8((const u8 *)p), vdup_n_u8(0))); }
I void _mm_storel_epi64(__m128i *p, __m128i a) { vst1_u8((u8 *)p, vget_low_u8(U8(a))); }
I __m128i _mm_and_si128(__m128i a, __m128i b) { return vandq_s32(a, b); }
I __m128i _mm_or_si128(__m128i a, __m128i b) { return vorrq_s32(a, b); }
I __m128i _mm_xor_si128(__m128i a, __m128i b) { return veorq_s32(a, b); }
I __m128i _mm_add_epi32(__m128i a, __m128i b) { return vaddq_s32(a, b); }
I __m128i _mm_sub_epi32(__m128i a, __m128i b) { return vsubq_s32(a, b); }
I __m128i _mm_mullo_epi32(__m128i a, __m128i b) { return vmulq_s32(a, b); }
I __m128i _mm_min_epi32(__m128i a, __m128i b) { return vminq_s32(a, b); }
I __m128i _mm_max_epi32(__m128i a, __m128i b) { return vmaxq_s32(a, b); }
I __m128i _mm_cmpgt_epi32(__m128i a, __m128i b) { return vreinterpretq_s32_u32(vcgtq_s32(a, b)); }
I __m128i _mm_cmplt_epi32(__m128i a, __m128i b) { return vreinterpretq_s32_u32(vcltq_s32(a, b)); }
#define _mm_srli_epi32(a, n) vreinterpretq_s32_u32(vshrq_n_u32(vreinterpretq_u32_s32(a), n))
#define _mm_slli_epi32(a, n) vshlq_n_s32(a, n)
#define _mm_srli_epi16(a, n) vreinterpretq_s32_u16(vshrq_n_u16(vreinterpretq_u16_s32(a), n))
I __m128i _mm_add_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_s16(vaddq_s16(S16(a), S16(b))); }
I __m128i _mm_sub_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_s16(vsubq_s16(S16(a), S16(b))); }
I __m128i _mm_mullo_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_s16(vmulq_s16(S16(a), S16(b))); }
I __m128i _mm_min_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_s16(vminq_s16(S16(a), S16(b))); }
I __m128i _mm_cmpgt_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_u16(vcgtq_s16(S16(a), S16(b))); }
I __m128i _mm_cmpeq_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_u16(vceqq_s16(S16(a), S16(b))); }
I __m128i _mm_madd_epi16(__m128i a, __m128i b) { return vpaddq_s32(vmull_s16(vget_low_s16(S16(a)), vget_low_s16(S16(b))), vmull_high_s16(S16(a), S16(b))); }
I __m128i _mm_packs_epi32(__m128i a, __m128i b) { return vreinterpretq_s32_s16(vcombine_s16(vqmovn_s32(a), vqmovn_s32(b))); }
I __m128i _mm_packus_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_u8(vcombine_u8(vqmovun_s16(S16(a)), vqmovun_s16(S16(b)))); }
I __m128i _mm_cvtepu8_epi32(__m128i a) { return vreinterpretq_s32_u32(vmovl_u16(vget_low_u16(vmovl_u8(vget_low_u8(U8(a)))))); }
I __m128i _mm_cvtepi16_epi32(__m128i a) { return vmovl_s16(vget_low_s16(S16(a))); }
I __m128i _mm_unpacklo_epi8(__m128i a, __m128i b) { return vreinterpretq_s32_s8(vzip1q_s8(S8(a), S8(b))); }
I __m128i _mm_unpacklo_epi16(__m128i a, __m128i b) { return vreinterpretq_s32_s16(vzip1q_s16(S16(a), S16(b))); }
I __m128i _mm_unpacklo_epi32(__m128i a, __m128i b) { return vzip1q_s32(a, b); }
I __m128i _mm_unpackhi_epi32(__m128i a, __m128i b) { return vzip2q_s32(a, b); }
I __m128i _mm_unpacklo_epi64(__m128i a, __m128i b) { return vcombine_s32(vget_low_s32(a), vget_low_s32(b)); }
I __m128i _mm_unpackhi_epi64(__m128i a, __m128i b) { return vcombine_s32(vget_high_s32(a), vget_high_s32(b)); }
I __m128i _mm_shuffle_epi8(__m128i a, __m128i b) { return vreinterpretq_s32_u8(vqtbl1q_u8(U8(a), vandq_u8(U8(b), vdupq_n_u8(0x8f)))); }
#define _mm_shuffle_epi32(a, n) __builtin_shufflevector(a, a, (n) & 3, (n) >> 2 & 3, (n) >> 4 & 3, (n) >> 6 & 3)
I __m128i _mm_blendv_epi8(__m128i a, __m128i b, __m128i m) { return vreinterpretq_s32_u8(vbslq_u8(vreinterpretq_u8_s8(vshrq_n_s8(S8(m), 7)), U8(b), U8(a))); }
#undef I
#undef S8
#undef U8
#undef S16
#undef U32
#undef F2U
#undef U2F
#endif

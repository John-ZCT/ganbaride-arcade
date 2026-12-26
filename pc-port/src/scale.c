// Doubles a picture with edge-directed interpolation (after Hyllian's Super-xBR): lines and outlines stay sharp and lose their steps.
// Pixels are four 8-bit channels, the last one alpha. Pixel x, y of the original ends up at 2x, 2y, the new ones lie between.
#include "hw.h"
#include <math.h>
#include "port.h"
static inline float df(float a, float b) { return fabsf(a - b); }
static inline float edge4(const float *m) {             // over 0: the picture runs from top left to bottom right; m = 4 x 4 brightness values
    #define M(i, j) m[(i) * 4 + (j)]
    return 2 * (df(M(0, 2), M(1, 1)) + df(M(1, 1), M(2, 0)) + df(M(1, 3), M(2, 2)) + df(M(2, 2), M(3, 1)) - df(M(0, 1), M(1, 2)) - df(M(1, 2), M(2, 3)) - df(M(1, 0), M(2, 1)) - df(M(2, 1), M(3, 2)))
         + df(M(0, 3), M(1, 2)) + df(M(2, 1), M(3, 0)) - df(M(0, 0), M(1, 1)) - df(M(2, 2), M(3, 3)) - df(M(0, 3), M(2, 1)) - df(M(1, 2), M(3, 0)) + df(M(0, 0), M(2, 2)) + df(M(1, 1), M(3, 3))
         + 4 * (df(M(1, 2), M(2, 1)) - df(M(1, 1), M(2, 2))) - df(M(0, 2), M(2, 0)) - df(M(1, 3), M(3, 1)) + df(M(0, 1), M(2, 3)) + df(M(1, 0), M(3, 2))
         + df(M(0, 1), M(1, 0)) + df(M(2, 3), M(3, 2)) - df(M(0, 2), M(1, 3)) - df(M(2, 0), M(3, 1));
}
static inline float edge2(const float *m) { return df(M(0, 2), M(1, 1)) + df(M(1, 1), M(2, 0)) + df(M(1, 3), M(2, 2)) + df(M(2, 2), M(3, 1)) - df(M(0, 1), M(1, 2)) - df(M(1, 2), M(2, 3)) - df(M(1, 0), M(2, 1)) - df(M(2, 1), M(3, 2)); }
static inline __m128 px4(u32 c) { return _mm_cvtepi32_ps(_mm_cvtepu8_epi32(_mm_cvtsi32_si128(c))); }
static inline u32 between(u32 far1, u32 near1, u32 near2, u32 far2, u32 o1, u32 o2, float w) {      // a little sharper than the average of the two near ones, but never beyond the four around it
    __m128 a = px4(near1), b = px4(near2), c = px4(o1), d = px4(o2), r = _mm_sub_ps(_mm_mul_ps(_mm_add_ps(a, b), _mm_set1_ps(.5f + w)), _mm_mul_ps(_mm_add_ps(px4(far1), px4(far2)), _mm_set1_ps(w)));
    r = _mm_min_ps(_mm_max_ps(r, _mm_min_ps(_mm_min_ps(a, b), _mm_min_ps(c, d))), _mm_max_ps(_mm_max_ps(a, b), _mm_max_ps(c, d)));
    return _mm_cvtsi128_si32(_mm_shuffle_epi8(_mm_cvtps_epi32(r), _mm_set1_epi32(0x0c080400)));
}
static inline float sure(float d, const float *m) {     // 0 = the picture runs the one way, 1 = the other way, between them where it is not clear, as in small digits: then both count
    float a = m[0], b = m[0]; for (int i = 1; i < 16; i++) { if (m[i] < a) a = m[i]; if (m[i] > b) b = m[i]; }
    d = .5f + d / ((b - a) * 3 + 1); return d < 0 ? 0 : d > 1 ? 1 : d;
}
static inline u32 blend(u32 a, u32 b, float t) { __m128 p = px4(a); return _mm_cvtsi128_si32(_mm_shuffle_epi8(_mm_cvtps_epi32(_mm_add_ps(p, _mm_mul_ps(_mm_sub_ps(px4(b), p), _mm_set1_ps(t)))), _mm_set1_epi32(0x0c080400))); }
static inline float light(u32 c) { return (c & 255) * .3f + (c >> 8 & 255) * .59f + (c >> 16 & 255) * .11f + (c >> 24) * 2; }
#define BOTH(edge, w) ({ const float t_ = sure(edge(m), m); const u32 a_ = t_ < 1 ? between(P(2, -1), P(1, 0), P(0, 1), P(-1, 2), P(0, 0), P(1, 1), w) : 0, b_ = t_ > 0 ? between(P(-1, -1), P(0, 0), P(1, 1), P(2, 2), P(1, 0), P(0, 1), w) : 0; t_ <= 0 ? a_ : t_ >= 1 ? b_ : blend(a_, b_, t_); })
#define EVEN(c) ({ u32 d_ = P(1, 0) ^ c | P(0, 1) ^ c | P(1, 1) ^ c; if (!d_) for (int i_ = -1; i_ < 3; i_++) d_ |= P(i_, -1) ^ c | P(i_, 2) ^ c; if (!d_) d_ = P(-1, 0) ^ c | P(-1, 1) ^ c | P(2, 0) ^ c | P(2, 1) ^ c; !d_; })      // one colour all around: nothing to work out
void double_size(const u32 *in, int w, int h, u32 *out, int y0, int y1) {       // fills rows 2 * y0 to 2 * y1 of out, which is 2w pixels wide
    const int W = w * 2; int a = y0 - 2 < 0 ? 0 : y0 - 2, b = y1 + 2 > h ? h : y1 + 2, n = b - a + 6;
    u32 *big = malloc((size_t)n * 2 * (W + 12) * 4); float *lum = malloc((size_t)n * 2 * (W + 12) * 4); const int L = W + 12;      // working copy with a margin of three pixels of the original
    if (!big || !lum) { free(big); free(lum); for (int y = 2 * y0; y < 2 * y1; y++) for (int x = 0; x < W; x++) out[y * W + x] = in[(y >> 1) * w + (x >> 1)]; return; }
    #define AT(x, y) ((y) * L + (x))
    for (int y = 0; y < n; y++) for (int x = 0; x < w + 6; x++) {
        int sy = y + a - 3, sx = x - 3; sy = sy < 0 ? 0 : sy >= h ? h - 1 : sy; sx = sx < 0 ? 0 : sx >= w ? w - 1 : sx; u32 c = in[sy * w + sx]; big[AT(x * 2, y * 2)] = c; lum[AT(x * 2, y * 2)] = light(c);
    }
    for (int y = 1; y < n - 2; y++) for (int x = 1; x < w + 4; x++) {
        const u32 *p = big + AT(x * 2, y * 2);
        #define P(i, j) p[((j) * L + (i)) * 2]
        if (EVEN(p[0])) { big[AT(x * 2 + 1, y * 2 + 1)] = p[0]; lum[AT(x * 2 + 1, y * 2 + 1)] = lum[AT(x * 2, y * 2)]; continue; }
        float m[16]; const float *l = lum + AT(x * 2, y * 2); for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) m[j * 4 + i] = l[(j - 1) * 2 * L + (i - 1) * 2];
        u32 c = BOTH(edge4, .129633f);
        big[AT(x * 2 + 1, y * 2 + 1)] = c; lum[AT(x * 2 + 1, y * 2 + 1)] = light(c);
    }
    for (int y = 2 * y0; y < 2 * y1; y++) for (int x = 0; x < W; x++) {
        const int o = AT(x + 6, y - 2 * a + 6); if (!((x + y) & 1)) { out[y * W + x] = big[o]; continue; }
        const u32 *p = big + o - L;
        #undef P
        #define P(i, j) p[((i) + (j)) * L + (i) - (j)]
        if (EVEN(p[0])) { out[y * W + x] = p[0]; continue; }
        float m[16]; const float *l = lum + o - L; for (int j = 0; j < 4; j++) for (int i = 0; i < 4; i++) m[j * 4 + i] = l[(i + j - 2) * L + i - j];
        out[y * W + x] = BOTH(edge2, .175068f);
    }
    free(big); free(lum);
}
u32 *four_times(const u32 *in, int w, int h) {         // free() the result
    const int n = h / 16 + 1; u32 *a = malloc((size_t)w * h * 16), *b = malloc((size_t)w * h * 64);
    if (a && b) for (int k = 0; k < 2; k++) {
        #pragma omp parallel for schedule(dynamic) num_threads(TEAM) if (w * h > 4096)
        for (int i = 0; i < n; i++) double_size(k ? a : in, w << k, h << k, k ? b : a, (h << k) * i / n, (h << k) * (i + 1) / n);
    }
    free(a); return a ? b : (free(b), NULL);
}

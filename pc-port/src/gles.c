// Draws the game with the graphics chip of a phone (OpenGL ES 3): the 3D pictures, the enlarging of textures and 2D pictures, and putting both together.
// The same rules as in gpu3d.c, gpu2d.c and scale.c, which the PC version uses; keep them alike
#ifdef GPU
#include "hw.h"
#include "port.h"
#include <GLES3/gl3.h>
#include <time.h>
#define W 1024
#define H 768
#define TEXN 4096
#define FRAMES 4
Frame *gl_now; static Frame frames[FRAMES]; static u32 sent, taken; static void *spare, *ready;
__attribute__((constructor)) static void init(void) { spare = CreateSemaphoreA(0, FRAMES - 1, FRAMES, 0); ready = CreateSemaphoreA(0, 0, FRAMES, 0); gl_now = frames; }
void gl_send(void) {
    ReleaseSemaphore(ready, 1, 0); WaitForSingleObject(spare, ~0u); Frame *f = gl_now = &frames[++sent % FRAMES];
    f->nlist = f->nup = f->nlet = 0; memset(f->hasin, 0, sizeof f->hasin); for (int i = 0; i < 4; i++) memset(f->in[i].row, 0, 192);
}
Frame *gl_take(int ms) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_nsec += ms * 1000000l; t.tv_sec += t.tv_nsec / 1000000000; t.tv_nsec %= 1000000000; return (ms ? sem_timedwait(ready, &t) : sem_trywait(ready)) ? 0 : &frames[taken++ % FRAMES]; }
int gl_more(void) { int n = 0; sem_getvalue(ready, &n); return n > 0; }
void gl_done(Frame *f) { ReleaseSemaphore(spare, 1, 0); }
void gl_upload(int tex, int w, int h, int grow, u32 *px) {
    Frame *f = gl_now; if (f->nup == f->maxup) { f->maxup = f->maxup * 2 + 64; f->up = realloc(f->up, f->maxup * sizeof *f->up); }
    f->up[f->nup++] = (Upload){tex, w, h, grow, px};
}

#define S(...) #__VA_ARGS__
static const char ALL[] = "#version 300 es\nprecision highp float; precision highp int; precision highp sampler2D; precision highp usampler2D; precision highp sampler2DArray;\n";
static const char FULL[] = S(void main() { gl_Position = vec4(gl_VertexID == 1 ? 3. : -1., gl_VertexID == 2 ? 3. : -1., 0., 1.); });      // one triangle that covers everything
static GLuint shader(int type, const char *a, const char *b) {
    const char *t[] = {ALL, a, b}; GLuint s = glCreateShader(type); glShaderSource(s, 3, t, 0); glCompileShader(s); GLint ok; glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) { char m[2000]; glGetShaderInfoLog(s, sizeof m, 0, m); fprintf(stderr, "shader: %s\n", m); } return s;
}
static GLuint program(const char *def, const char *v, const char *f) { GLuint p = glCreateProgram(), a = shader(GL_VERTEX_SHADER, def, v), b = shader(GL_FRAGMENT_SHADER, def, f); glAttachShader(p, a); glAttachShader(p, b); glLinkProgram(p); glDeleteShader(a); glDeleteShader(b); return p; }
static void uni(GLuint p, const char *n, int v) { glUniform1i(glGetUniformLocation(p, n), v); }

// ---- 3D ----
static const char V3[] = S(
    layout(location = 0) in vec4 p; layout(location = 1) in vec2 st; layout(location = 2) in vec4 c; layout(location = 3) in vec4 b;
    out vec4 v; out vec2 u; flat out float pa; flat out vec4 box;
    void main() { gl_Position = vec4((p.x + .5) / 512. - 1., (p.y + .5) / 384. - 1., p.z * 2. - 1., 1.); v = vec4(c.rgb * p.w, p.w); u = st * p.w; pa = c.a; box = b; });      // p.w is 1 / w: the depth and all that is divided by w runs evenly across the screen
static const char F3[] = "#define UP(c) ((c) * 2. + step(.5, c))\n" S(
    in vec4 v; in vec2 u; flat in float pa; flat in vec4 box; out vec4 o;
    uniform sampler2D tex; uniform float K; uniform vec3 toon[32]; uniform int part; uniform vec3 zc[2];
    void main() {
        float w = 1. / v.w; vec3 c = clamp(floor(v.rgb * w + .02), 0., 31.); int i = int(c.r); c = MD == 2 ? BRIGHT == 1 ? vec3(UP(c.r)) : toon[i] : UP(c);
        float al = pa;
        if (FMT > 0) {
            vec2 st = u * w; vec4 t;
            if (Z > 0) {
                vec4 l; vec2 q; if (Z == 2) { l = vec4(box.x, max(box.z - 1024., 0.), min(box.yw + vec2(3., -1021.), 1023.)); q = vec2(st.x, st.y - 256.) * 4.; l = clamp(l, 0., 1023.); q = clamp(q, l.xy + .5, l.zw + .5) + vec2(0., K); }
                else { ivec2 n = ivec2(st) >> 4; int k = n.y * 32 + n.x; if (st.x < 0. || st.y < 0. || n.x > 31 || (Z == 1 || k >= 256) && float(k) >= K * .5) discard;
                    q = clamp((st - vec2(n * 16)) * 4., .5, 63.5); q += Z == 3 && k < 256 ? vec2(1024 + (k & 15) * 64, float((k >> 4) * 64) + K) : vec2((k & 31) * 64, (k >> 5) * 64); }
                float f = texture(tex, q / vec2(textureSize(tex, 0))).r * 255.; if (f < (Z == 3 ? 11. : 3.5)) discard;
                t = vec4(Z == 3 ? zc[1] : floor(mix(zc[0], zc[1], max(f - 7., 0.) / 8.) + .5), 31.);
            } else {
                vec2 q = clamp(st * K - K * .5 + .5, floor(box.xz * K * .25) + .5, floor(box.yw * K * .25) + .5); t = floor(texture(tex, q / vec2(textureSize(tex, 0))) * 255. + .5);
                if (FMT == 1) { if (t.a < 16.) discard; t.a = 31.; }
            }
            if (MD == 1) c = floor((t.rgb * t.a + c * (31. - t.a)) / 31.); else { al = floor(((t.a + 1.) * (al + 1.) - 1.) / 32.); c = floor(((t.rgb + 1.) * (c + 1.) - 1.) / 64.); }
        }
        if (MD == 2 && BRIGHT == 1) c = min(c + toon[i], 63.);
        if (al < 1. || TRANS == 1 && part != 0 && (al > 30.5) != (part == 1)) discard;
        o = vec4(c / 63., (al + 1.) / 32.); });
static struct { GLuint p; GLint part, K, toon, zc; int layer; } prog[256];
static GLuint tex[TEXN]; static struct { int w, h, k; } size[TEXN]; static GLuint lists, ins, fbo, depth, vao, vbo, none, sheet, samp[16], letters, lo, screen[2], recipe, raw, mid, dia; static int midw, midh, sheety;
static GLuint texture2(int w, int h, int fmt, int filter) { GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D, t); glTexStorage2D(GL_TEXTURE_2D, 1, fmt, w, h); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE); return t; }
static GLuint layers(int n) { GLuint t; glGenTextures(1, &t); glBindTexture(GL_TEXTURE_2D_ARRAY, t); glTexStorage3D(GL_TEXTURE_2D_ARRAY, 1, GL_RGBA8, W, H, n); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST); return t; }
static void target(GLuint t, int layer, int w, int h) { if (layer < 0) glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t, 0); else glFramebufferTextureLayer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, t, 0, layer); glViewport(0, 0, w, h); }
static void bind(int unit, int kind, GLuint t) { glActiveTexture(GL_TEXTURE0 + unit); glBindTexture(kind, t); }

#define FIELD(i, n, type, f) glVertexAttribPointer(i, n, type, 0, sizeof(Corner), (void *)offsetof(Corner, f))
static void list(const List *l) {
    static int count; count++; float toon[32][3]; for (int i = 0; i < 32; i++) for (int j = 0; j < 3; j++) { const int c = l->toon[i] >> j * 5 & 31; toon[i][j] = c ? c * 2 + 1 : 0; }
    target(lists, l->layer, W, H); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, depth);
    glEnable(GL_DEPTH_TEST); glEnable(GL_STENCIL_TEST); glDepthFunc(GL_LESS); glDepthMask(1); glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE); glClearColor(0, 0, 0, 0); glClearStencil(128); glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, vbo); glBufferData(GL_ARRAY_BUFFER, l->nc * sizeof(Corner), l->c, GL_STREAM_DRAW);
    FIELD(0, 4, GL_FLOAT, x); FIELD(1, 2, GL_FLOAT, s); FIELD(2, 4, GL_FLOAT, c); FIELD(3, 4, GL_SHORT, box);      // each time, or the first shapes are missing in the simulated phone
    glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE); glBlendEquationSeparate(GL_FUNC_ADD, GL_MAX);
    for (int i = 0; i < l->nb; i++) {
        const Batch *b = &l->b[i]; const int hl = b->md == 2 && l->bright, key = b->fmt | (b->md & 3) << 2 | b->Z << 4 | (b->trans > 0) << 6 | hl << 7; if (b->tex >= 0 && !tex[b->tex]) continue;
        if (!prog[key].p) {
            char d[200]; sprintf(d, "#define FMT %d\n#define MD %d\n#define Z %d\n#define TRANS %d\n#define BRIGHT %d\n", b->fmt, b->md, b->Z, b->trans > 0, hl); const GLuint p = prog[key].p = program(d, V3, F3); glUseProgram(p); uni(p, "tex", 0);
            prog[key].part = glGetUniformLocation(p, "part"); prog[key].K = glGetUniformLocation(p, "K"); prog[key].toon = glGetUniformLocation(p, "toon"); prog[key].zc = glGetUniformLocation(p, "zc");
        }
        glUseProgram(prog[key].p); if (prog[key].layer != count) { prog[key].layer = count; if (prog[key].toon >= 0) glUniform3fv(prog[key].toon, 32, toon[0]); }
        if (b->Z) { float z[2][3]; for (int j = 0; j < 6; j++) z[j / 3][j % 3] = b->zc[j / 3] >> j % 3 * 8 & 63; glUniform3fv(prog[key].zc, 2, z[0]); glUniform1f(prog[key].K, sheety); bind(0, GL_TEXTURE_2D, sheet); glBindSampler(0, 0); }
        else if (b->tex >= 0) { bind(0, GL_TEXTURE_2D, tex[b->tex]); glBindSampler(0, samp[b->wrap & 15]); glUniform1f(prog[key].K, size[b->tex].k); }
        #define DRAW(part_) (prog[key].part >= 0 ? glUniform1i(prog[key].part, part_) : (void)0, glDrawArrays(GL_TRIANGLES, b->first, b->n))
        if (!b->trans) { glStencilFunc(GL_ALWAYS, 0, 255); DRAW(0); continue; }
        if (b->trans == 2) { glDepthMask(1); glStencilFunc(GL_ALWAYS, 0, 255); DRAW(1); }
        glDepthMask(0); const int part = b->trans == 2 ? 2 : 0;
        if (l->blend) { glStencilFunc(GL_NOTEQUAL, 64 | b->id, 128); DRAW(part); glEnable(GL_BLEND); }      // first where nothing is yet: nothing to blend with. Then the rest. Each polygon number only once at each place
        glStencilFunc(GL_NOTEQUAL, 64 | b->id, 255); DRAW(part); glDisable(GL_BLEND);
    }
    glBindSampler(0, 0); glDepthMask(1); glDisable(GL_DEPTH_TEST); glDisable(GL_STENCIL_TEST); glInvalidateFramebuffer(GL_FRAMEBUFFER, 2, (GLenum[]){GL_DEPTH_ATTACHMENT, GL_STENCIL_ATTACHMENT}); glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, 0);
}

// ---- enlarging, see scale.c ----
static const char XBR[] = S(
    uniform sampler2D src; uniform sampler2D dia; uniform ivec2 n; out vec4 o; vec4 c[16]; float m[16];
    float light(vec4 p) { return dot(p, vec4(.3, .59, .11, 2.)); }
    float df(int a, int b) { return abs(m[a] - m[b]); }
    vec4 between(vec4 f1, vec4 a, vec4 b, vec4 f2, vec4 p, vec4 q, float w) { return floor(clamp((a + b) * (.5 + w) - (f1 + f2) * w, min(min(a, b), min(p, q)), max(max(a, b), max(p, q))) + .5); }
    vec4 both(bool four, float w) {
        float d = df(2, 5) + df(5, 8) + df(7, 10) + df(10, 13) - df(1, 6) - df(6, 11) - df(4, 9) - df(9, 14);
        if (four) d = 2. * d + df(3, 6) + df(9, 12) - df(0, 5) - df(10, 15) - df(3, 9) - df(6, 12) + df(0, 10) + df(5, 15) + 4. * (df(6, 9) - df(5, 10)) - df(2, 8) - df(7, 13) + df(1, 11) + df(4, 14) + df(1, 4) + df(11, 14) - df(2, 7) - df(8, 13);
        float a = m[0]; float b = m[0]; for (int i = 1; i < 16; i++) { a = min(a, m[i]); b = max(b, m[i]); }
        float t = clamp(.5 + d / ((b - a) * 3. + 1.), 0., 1.);
        return floor(mix(between(c[3], c[6], c[9], c[12], c[5], c[10], w), between(c[0], c[5], c[10], c[15], c[6], c[9], w), t) + .5);
    }
    vec4 at(ivec2 p) { return floor(texelFetch(src, clamp(p, ivec2(0), n - 1), 0) * 255. + .5); });
static const char DIA[] = S(void main() { ivec2 p = ivec2(gl_FragCoord.xy) - 2; for (int i = 0; i < 16; i++) { c[i] = at(p + ivec2((i & 3) - 1, (i >> 2) - 1)); m[i] = light(c[i]); } o = both(true, .129633) / 255.; });      // the pixels in the middle of four, with a margin of two
static const char FILL[] = S(
    vec4 get(ivec2 p) { return (p.x & 1) == 0 ? at(p >> 1) : floor(texelFetch(dia, (p >> 1) + 2, 0) * 255. + .5); }
    void main() { ivec2 p = ivec2(gl_FragCoord.xy); if (((p.x + p.y) & 1) == 0) o = get(p) / 255.; else { for (int i = 0; i < 16; i++) { int x = i & 3; int y = i >> 2; c[i] = get(p + ivec2(x - y, x + y - 3)); m[i] = light(c[i]); } o = both(false, .175068) / 255.; } });
static GLuint pdia, pfill, pput, pin, pover, pshow;
static void four(GLuint from, int w, int h, GLuint to) {
    if (w > midw || h > midh) { if (mid) glDeleteTextures(1, &mid), glDeleteTextures(1, &dia); midw = w > midw ? w : midw; midh = h > midh ? h : midh; mid = texture2(midw * 2, midh * 2, GL_RGBA8, GL_NEAREST); dia = texture2(midw * 2 + 4, midh * 2 + 4, GL_RGBA8, GL_NEAREST); }
    for (int k = 0; k < 2; k++, w *= 2, h *= 2) {
        bind(0, GL_TEXTURE_2D, k ? mid : from); bind(1, GL_TEXTURE_2D, 0); target(dia, -1, w + 4, h + 4); glUseProgram(pdia); glUniform2i(glGetUniformLocation(pdia, "n"), w, h); glDrawArrays(GL_TRIANGLES, 0, 3);
        target(k ? to : mid, -1, w * 2, h * 2); bind(1, GL_TEXTURE_2D, dia); glUseProgram(pfill); glUniform2i(glGetUniformLocation(pfill, "n"), w, h); glDrawArrays(GL_TRIANGLES, 0, 3);
    }
}
static void upload(const Upload *u) {
    if (tex[u->tex]) glDeleteTextures(1, &tex[u->tex]), tex[u->tex] = 0;
    if (!u->px) return;
    size[u->tex].k = 1; glActiveTexture(GL_TEXTURE0);
    if (u->grow == 1) { glBindTexture(GL_TEXTURE_2D, raw); glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, u->w, u->h, 0, GL_RGBA, GL_UNSIGNED_BYTE, u->px); tex[u->tex] = texture2(u->w * 4, u->h * 4, GL_RGBA8, GL_LINEAR); four(raw, u->w, u->h, tex[u->tex]); size[u->tex].k = 4; }
    else { tex[u->tex] = texture2(u->w, u->h, GL_RGBA8, GL_LINEAR); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, u->w, u->h, GL_RGBA, GL_UNSIGNED_BYTE, u->px); size[u->tex].k = u->grow == 4 ? 4 : 1; }
    free(u->px);
}

// ---- putting it together, see together() in gpu2d.c ----
static const char PUT[] = S(
    uniform usampler2D recipe; uniform sampler2DArray lists; uniform sampler2DArray ins; out vec4 o; vec3 rgb(uint v) { return vec3(v & 63u, v >> 8 & 63u, v >> 16 & 63u); }
    void main() {
        ivec2 p = ivec2(gl_FragCoord.xy); uvec4 q = texelFetch(recipe, p >> 2, 0); vec3 c = rgb(q.x); int l = int(q.z >> 16 & 255u);
        if (l > 0) {
            ivec2 s = ivec2(q.z & 255u, q.z >> 8 & 255u) * 4 + (p & 3); vec4 h = l < 64 ? texelFetch(lists, ivec3(s, l - 1), 0) : texelFetch(ins, ivec3(s, l - 65), 0);
            if (h.a > 0.) { float a = q.z >> 31 > 0u ? 31. : floor(h.a * 32. + .5) - 1.; vec3 b = floor(h.rgb * 63. + .5); vec3 e = rgb(q.y); c = q.w >> 16 > 0u ? floor((b * (a + 1.) + e * (31. - a)) / 32.) : min(floor((b * float(q.w & 255u) + e * float(q.w >> 8 & 255u)) / 16.), 63.); }
        }
        float f = float(q.x >> 24 & 31u); if (IN == 0 && f > 0.) c = floor((c * (16. - f) + (q.x >> 29 == 1u ? 63. : 0.) * f) / 16.);
        o = IN == 1 ? vec4(c / 63., 1.) : vec4((c * 4. + floor(c / 16.)).bgr / 255., 1.); });
static const char OVER[] = S(uniform sampler2DArray let; uniform int k; out vec4 o; void main() { o = texelFetch(let, ivec3(ivec2(gl_FragCoord.xy), k), 0); if (o.a == 0.) discard; });
static const char VSHOW[] = S(uniform vec4 r; out vec2 u; void main() { u = vec2(gl_VertexID & 1, gl_VertexID >> 1); gl_Position = vec4(r.xy + u * r.zw, 0., 1.); });
static const char SHOW_[] = S(uniform sampler2D tex; in vec2 u; out vec4 o; void main() { o = vec4(texture(tex, u).bgr, 1.); });

int gl_start(void) {                                     // needs a current context; 0 if the phone cannot do it
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4); glDisable(GL_DITHER); memset(prog, 0, sizeof prog); memset(tex, 0, sizeof tex); midw = midh = 0; mid = 0;
    lists = layers(8); ins = layers(4); letters = layers(2); screen[0] = texture2(W, H, GL_RGBA8, GL_LINEAR); screen[1] = texture2(W, H, GL_RGBA8, GL_LINEAR); lo = texture2(256, 192, GL_RGBA8, GL_NEAREST); recipe = texture2(256, 192, GL_RGBA32UI, GL_NEAREST);
    glGenTextures(1, &raw); glBindTexture(GL_TEXTURE_2D, raw); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glGenRenderbuffers(1, &depth); glBindRenderbuffer(GL_RENDERBUFFER, depth); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8, W, H); glGenFramebuffers(1, &fbo);
    glGenVertexArrays(1, &none); glGenVertexArrays(1, &vao); glGenBuffers(1, &vbo); glBindVertexArray(vao); glBindBuffer(GL_ARRAY_BUFFER, vbo); for (int i = 0; i < 4; i++) glEnableVertexAttribArray(i);
    glGenSamplers(16, samp); for (int i = 0; i < 16; i++) { glSamplerParameteri(samp[i], GL_TEXTURE_MIN_FILTER, GL_LINEAR); glSamplerParameteri(samp[i], GL_TEXTURE_MAG_FILTER, GL_LINEAR); for (int k = 0; k < 2; k++) glSamplerParameteri(samp[i], k ? GL_TEXTURE_WRAP_T : GL_TEXTURE_WRAP_S, !(i >> k & 1) ? GL_CLAMP_TO_EDGE : i >> (k + 2) & 1 ? GL_MIRRORED_REPEAT : GL_REPEAT); }
    static char a[6000]; sprintf(a, "%s%s", XBR, DIA); pdia = program("", FULL, a); sprintf(a, "%s%s", XBR, FILL); pfill = program("", FULL, a); pput = program("#define IN 0\n", FULL, PUT); pin = program("#define IN 1\n", FULL, PUT); pover = program("", FULL, OVER); pshow = program("", VSHOW, SHOW_);
    glUseProgram(pdia); uni(pdia, "src", 0); glUseProgram(pfill); uni(pfill, "src", 0); uni(pfill, "dia", 1); for (int i = 0; i < 2; i++) { const GLuint p = i ? pin : pput; glUseProgram(p); uni(p, "recipe", 0); uni(p, "lists", 1); uni(p, "ins", 2); } glUseProgram(pover); uni(pover, "let", 0); glUseProgram(pshow); uni(pshow, "tex", 0);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo); glClearColor(0, 0, 0, 0); for (int i = 0; i < 2; i++) { target(letters, i, W, H); glClear(GL_COLOR_BUFFER_BIT); target(screen[i], -1, W, H); glClear(GL_COLOR_BUFFER_BIT); } for (int i = 0; i < 8; i++) target(lists, i, W, H), glClear(GL_COLOR_BUFFER_BIT);
    u32 n; const u8 *z = zh_large(&n);                   // the large letters, one byte for each pixel: 32 cells of 64 x 64 in a row, below them the picture of 1024 x 1024 and, next to it, the 256 cells of the third font
    if (z) {
        sheety = (n + 31) / 32 * 64; u8 *p = calloc(2048, sheety + 1024); if (!p) return 0;
        for (u32 c = 0; c < n; c++) for (int i = 0; i < 4096; i++) p[(c / 32 * 64 + i / 64) * 2048 + c % 32 * 64 + i % 64] = z[c * 2048 + i / 2] >> (i & 1) * 4 & 15;
        for (int i = 0; i < 1 << 20; i++) p[(sheety + (i >> 10)) * 2048 + (i & 1023)] = z[n * 2048 + i / 2] >> (i & 1) * 4 & 15;
        for (u32 c = 0; c < 256; c++) for (int i = 0; i < 4096; i++) p[(sheety + c / 16 * 64 + i / 64) * 2048 + 1024 + c % 16 * 64 + i % 64] = z[(n + 256 + c) * 2048 + i / 2] >> (i & 1) * 4 & 15;
        sheet = texture2(2048, sheety + 1024, GL_R8, GL_LINEAR); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2048, sheety + 1024, GL_RED, GL_UNSIGNED_BYTE, p); free(p);
    }
    const GLenum e = glGetError(); if (e) fprintf(stderr, "gl_start: %x\n", e); return !e;
}
static void cook(const Recipe *r, GLuint p, GLuint to, int layer) { bind(0, GL_TEXTURE_2D, recipe); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RGBA_INTEGER, GL_UNSIGNED_INT, r->px); target(to, layer, W, H); glUseProgram(p); glDrawArrays(GL_TRIANGLES, 0, 3); }
void gl_draw(Frame *f) {
    static u8 has[2][192]; glBindFramebuffer(GL_FRAMEBUFFER, fbo); glBindVertexArray(none); glDisable(GL_BLEND); glDisable(GL_SCISSOR_TEST);
    for (int i = 0; i < f->nup; i++) upload(&f->up[i]);
    for (int i = 0; i < f->nlist; i++) list(&f->list[i]);
    glBindVertexArray(none); bind(1, GL_TEXTURE_2D_ARRAY, lists); bind(2, GL_TEXTURE_2D_ARRAY, 0); for (int i = 0; i < 4; i++) if (f->hasin[i]) cook(&f->in[i], pin, ins, i);
    bind(0, GL_TEXTURE_2D_ARRAY, letters); for (int i = 0; i < f->nlet; i++) { const int sc = f->let[i].sc, y = f->let[i].y; const u32 *p = f->let[i].px[0]; int any = 0; for (int x = 0; x < 4096 && !any; x++) any = p[x] != 0; has[sc][y] = any; glTexSubImage3D(GL_TEXTURE_2D_ARRAY, 0, 0, y * 4, sc, W, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, p); }
    for (int sc = 0; sc < 2; sc++) {
        if (f->has[sc]) { bind(1, GL_TEXTURE_2D_ARRAY, lists); bind(2, GL_TEXTURE_2D_ARRAY, ins); cook(&f->scr[sc], pput, screen[sc], -1); }
        else { if (f->same[sc]) continue; bind(0, GL_TEXTURE_2D, lo); glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 192, GL_RGBA, GL_UNSIGNED_BYTE, f->lo[sc]); four(lo, 256, 192, screen[sc]); }
        int a = 0, b = 192; while (a < 192 && !has[sc][a]) a++; while (b > a && !has[sc][b - 1]) b--;
        if (a < b) { target(screen[sc], -1, W, H); glEnable(GL_SCISSOR_TEST); glScissor(0, a * 4, W, (b - a) * 4); glUseProgram(pover); uni(pover, "k", sc); bind(0, GL_TEXTURE_2D_ARRAY, letters); glDrawArrays(GL_TRIANGLES, 0, 3); glDisable(GL_SCISSOR_TEST); }
    }
}
void gl_show(const float r[2][4], int w, int h) {
    glBindFramebuffer(GL_FRAMEBUFFER, 0); glViewport(0, 0, w, h); glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); glBindVertexArray(none); glUseProgram(pshow);
    for (int i = 0; i < 2; i++) { glUniform4f(glGetUniformLocation(pshow, "r"), r[i][0] * 2 / w - 1, 1 - r[i][1] * 2 / h, r[i][2] * 2 / w, -r[i][3] * 2 / h); bind(0, GL_TEXTURE_2D, screen[i]); glDrawArrays(GL_TRIANGLE_STRIP, 0, 4); }
}
void gl_read(u32 *out) { glBindFramebuffer(GL_FRAMEBUFFER, fbo); for (int i = 0; i < 2; i++) { target(screen[i], -1, W, H); glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, out + i * W * H); } }
#endif

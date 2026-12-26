// The Android app's native side: the game's thread, the thread that owns the graphics chip, sound, and what GameActivity.java calls. pc-port/src/main.c does the same for Windows
#define _GNU_SOURCE
#include "../pc-port/src/hw.h"
#include "../pc-port/src/arcade.h"
#include "../pc-port/src/net.h"
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <aaudio/AAudio.h>
#include <android/asset_manager_jni.h>
#include <android/native_window_jni.h>
#include <errno.h>
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
static s64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t c = PTHREAD_COND_INITIALIZER; static int running, paused = 1, idle;      // m guards these and the next line. idle: the game's thread is waiting
static ANativeWindow *want, *have; static float rects[2][4]; static int moved;
static _Atomic int input, tapped, fast; static _Atomic s64 step = 16715114, blank; static _Atomic int part;         // as in main.c: ns a frame takes; when the screen last began a new picture; how many times it shows each frame, 0 = not in step

// ---- files inside the app ----
static AAssetManager *assets;
static int as_read(void *a, char *b, int n) { return AAsset_read(a, b, n); }
static fpos_t as_seek(void *a, fpos_t o, int w) { return AAsset_seek64(a, o, w); }
static int as_close(void *a) { AAsset_close(a); return 0; }
FILE *data_open(const char *name) { AAsset *a = AAssetManager_open(assets, name, AASSET_MODE_RANDOM); return a ? funopen(a, as_read, 0, as_seek, as_close) : 0; }

// ---- sound: the DS makes 32728 samples a second, the phone wants its own number ----
#define RING 32768
#define TAPS 16
static float fir[65][TAPS]; static s16 ring[RING][2]; static _Atomic u32 wr, rd; static _Atomic float speed = 1; static _Atomic int lost; static AAudioStream *au; static int rate;
static aaudio_data_callback_result_t fill(AAudioStream *s, void *x, void *data, int32_t n) {
    static double at; s16 *o = data; const double inc = 32728. / rate * speed; u32 r = rd; const u32 w = wr;
    for (int i = 0; i < n; i++, o += 2) {
        if ((s32)(w - r) < TAPS + 2) { o[0] = o[1] = 0; continue; }
        const float *k = fir[(int)(at * 64)]; float a = 0, b = 0; for (int j = 0; j < TAPS; j++) { const s16 *v = ring[(r + j) % RING]; a += v[0] * k[j]; b += v[1] * k[j]; }
        o[0] = (s16)clampf(a, -32768, 32767); o[1] = (s16)clampf(b, -32768, 32767); at += inc; const int k_ = (int)at; at -= k_; r += k_;
    }
    rd = r; return AAUDIO_CALLBACK_RESULT_CONTINUE;
}
static void gone(AAudioStream *s, void *x, aaudio_result_t e) { lost = 1; }      // headphones plugged in or out: the stream has to be made again
static void sound(int on) {                              // only from the game's thread
    if (au) AAudioStream_requestStop(au), AAudioStream_close(au), au = 0;
    lost = 0; AAudioStreamBuilder *b; if (!on || AAudio_createStreamBuilder(&b)) return;
    AAudioStreamBuilder_setFormat(b, AAUDIO_FORMAT_PCM_I16); AAudioStreamBuilder_setChannelCount(b, 2); AAudioStreamBuilder_setPerformanceMode(b, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY); AAudioStreamBuilder_setDataCallback(b, fill, 0); AAudioStreamBuilder_setErrorCallback(b, gone, 0);
    if (AAudioStreamBuilder_openStream(b, &au)) au = 0; AAudioStreamBuilder_delete(b); if (!au) { fprintf(stderr, "no sound\n"); return; }
    rate = AAudioStream_getSampleRate(au); AAudioStream_setBufferSizeInFrames(au, AAudioStream_getFramesPerBurst(au) * 3); fprintf(stderr, "sound: %d a second, %d at a time\n", rate, AAudioStream_getFramesPerBurst(au)); AAudioStream_requestStart(au);
}
static void put(void) {
    s16 b[256 * 2]; const int ahead = wr - rd; speed = 16715114.f / step * speedup * (1 + clampf((ahead - 1600 * speedup) / 1600.f, -1, 1) * .004f);      // keeps about 1600 samples waiting, too little to hear. The sound goes as fast as the game
    for (int k; (k = snd_take(b, 256));) { u32 w = wr; if (au && w - rd < 4800 * speedup) { for (int i = 0; i < k; i++, w++) ring[w % RING][0] = b[i * 2], ring[w % RING][1] = b[i * 2 + 1]; wr = w; } }
}

// ---- the game ----
static s64 busy[2]; static int late;                     // for the log: ns the two threads worked
static void *game(void *x) {
    setpriority(PRIO_PROCESS, gettid(), -10); for (int p = 0; p < 65; p++) { float sum = 0; for (int j = 0; j < TAPS; j++) { const double t = j - 7 - p / 64., w = .5 + .5 * cos(M_PI * t / 8.5); sum += fir[p][j] = (fabs(t) < 1e-9 ? 1 : sin(M_PI * t * .95) / (M_PI * t * .95)) * w; } for (int j = 0; j < TAPS; j++) fir[p][j] /= sum; }
    s64 next = now_ns(); int sounding = 0, tap = 0;
    for (;;) {
        pthread_mutex_lock(&m); if (paused) { pthread_mutex_unlock(&m); hw_save(); sound(sounding = 0); pthread_mutex_lock(&m); idle = 1; pthread_cond_broadcast(&c); for (int n = 0; paused;) if (net_on && n++ < 6000) { pthread_mutex_unlock(&m); net_poll(); usleep(10000); pthread_mutex_lock(&m); } else pthread_cond_wait(&c, &m);      // a friend waits for a minute
            idle = 0; next = now_ns(); } pthread_mutex_unlock(&m);
        if (!sounding || lost) { sound(sounding = 1); const u32 w = rd; memset(ring, 0, sizeof ring); wr = w + 1600; }
        if (frame % 2 == 0) tap = atomic_exchange(&tapped, 0);              // so that the shortest tap lasts two frames and is not lost
        const int in = input, pen = in >> 12 & 1 ? in : tap; keys = (in | tap) & 0xfff; touching = pen >> 12 & 1; if (touching) touch_x = pen >> 13 & 255, touch_y = pen >> 21 & 255;
        const s64 t0 = now_ns(); gl_now->due = next + step; speedup = net_on ? 1 : 1 << fast; do { for (u32 f = frame; f == frame;) hw_line(); put(); } while (frame % speedup);
        if (frame % 60 == 0) hw_save();
        busy[0] += now_ns() - t0; next += step; if (part && blank) { const s64 one = step / part; next -= clampf(((next - blank) % one - one / 2) / 8, -300000, 300000); }      // pictures come halfway between two of the screen's own, so that none is late or left out
        const s64 now = now_ns(); if (now < next) { const struct timespec t = {next / 1000000000, next % 1000000000}; while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, 0) == EINTR) {} } else { late++; if (now - next > 100000000) next = now; }       // up to 0.1 s behind, it catches up
        if (frame % 1200 == 0) { fprintf(stderr, "20 s: game %.1f ms and pictures %.1f ms a frame, %d late, %d samples of sound waiting\n", busy[0] / 1.2e9, busy[1] / 1.2e9, late, (int)(wr - rd)); busy[0] = busy[1] = late = 0; }
    }
    return 0;
}
static void *view(void *x) {                             // the thread that owns the graphics chip
    setpriority(PRIO_PROCESS, gettid(), -8); EGLDisplay d = eglGetDisplay(EGL_DEFAULT_DISPLAY); eglInitialize(d, 0, 0); EGLConfig g; EGLint n = 0; const EGLint want_[] = {EGL_SURFACE_TYPE, EGL_WINDOW_BIT | EGL_PBUFFER_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT_KHR, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    eglChooseConfig(d, want_, &g, 1, &n); EGLSurface none = eglCreatePbufferSurface(d, g, (EGLint[]){EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE}), s = EGL_NO_SURFACE; EGLContext ctx = eglCreateContext(d, g, 0, (EGLint[]){EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE});
    if (!eglMakeCurrent(d, none, none, ctx) || !gl_start()) fprintf(stderr, "the graphics chip cannot do it: %x\n", eglGetError());
    fprintf(stderr, "graphics chip: %s, %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    const PFNEGLPRESENTATIONTIMEANDROIDPROC at = (PFNEGLPRESENTATIONTIMEANDROIDPROC)eglGetProcAddress("eglPresentationTimeANDROID"); int fresh = 0;
    // shortcut: if the phone takes the graphics chip away from the app (rare), the pictures stay black until it is started again
    for (;;) {
        pthread_mutex_lock(&m);
        if (want != have) {
            eglMakeCurrent(d, none, none, ctx); if (s != EGL_NO_SURFACE) eglDestroySurface(d, s), s = EGL_NO_SURFACE;
            have = want; if (have) { s = eglCreateWindowSurface(d, g, have, 0); if (s != EGL_NO_SURFACE) eglMakeCurrent(d, s, s, ctx), fresh = 1; } pthread_cond_broadcast(&c);
        }
        float r[2][4]; memcpy(r, rects, sizeof r); fresh |= moved; moved = 0; pthread_mutex_unlock(&m);
        Frame *f = gl_take(fresh ? 1 : 20); if (!f && !fresh) continue;
        const s64 t0 = now_ns(), due = f ? f->due : 0; if (f) { gl_draw(f); gl_done(f); }
        if (s != EGL_NO_SURFACE && !gl_more()) { EGLint w, h; eglQuerySurface(d, s, EGL_WIDTH, &w); eglQuerySurface(d, s, EGL_HEIGHT, &h); gl_show(r, w, h); if (at && due) at(d, s, due); busy[1] += now_ns() - t0; eglSwapBuffers(d, s); fresh = 0; }
        else { glFlush(); if (!f) usleep(5000); }
    }
    return 0;
}

// ---- called by GameActivity.java ----
#define J(type, name, ...) JNIEXPORT type JNICALL Java_home_ganbaride_GameActivity_##name(JNIEnv *e, jobject o, ##__VA_ARGS__)
J(jboolean, start, jstring rom_, jstring save_, jstring log_, jobject am, jboolean chinese, jint mode) {      // mode: as arcade in arcade.c;       // only the first call of a process counts
    if (running) return 1;
    const char *p = (*e)->GetStringUTFChars(e, rom_, 0); size_t n = 0; FILE *f = fopen(p, "rb"); if (f) { fseek(f, 0, SEEK_END); n = ftell(f); rewind(f); rom = malloc(n); if (rom && fread(rom, 1, n, f) != n) n = 0; fclose(f); } romsize = n; (*e)->ReleaseStringUTFChars(e, rom_, p);
    if (!rom || n < 0x4000000 || memcmp(rom + 12, "B8RJ", 4)) { free(rom); rom = 0; return 0; }
    p = (*e)->GetStringUTFChars(e, log_, 0); if (freopen(p, "w", stderr)) setvbuf(stderr, 0, _IONBF, 0); (*e)->ReleaseStringUTFChars(e, log_, p);
    setenv("KMP_BLOCKTIME", "0", 1); setenv("KMP_AFFINITY", "disabled", 1);             // before the first use: do not keep the processor busy while waiting
    assets = AAssetManager_fromJava(e, (*e)->NewGlobalRef(e, am)); if (!chinese) fprintf(stderr, "Japanese: %d\n", zh_load("ja.dat")); else fprintf(stderr, "Chinese: %d, ", zh_load("zh-hant.dat") || zh_load("zh-hant-menus.dat")), fprintf(stderr, "cards: %d\n", cards_load("cards-hd.dat"));      // the second one leaves the texts of the story and the cards in Japanese
    arcade = mode; cpu_init(); p = (*e)->GetStringUTFChars(e, save_, 0); hw_init(strdup(p)); (*e)->ReleaseStringUTFChars(e, save_, p);
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 16 << 20); running = !pthread_create(&t, &a, game, 0) && !pthread_create(&t, &a, view, 0); return running;
}
static JNIEnv *env; static jobject self; static volatile int cancel;
static void tell(const char *s) { jstring t = (*env)->NewStringUTF(env, s); (*env)->CallVoidMethod(env, self, (*env)->GetMethodID(env, (*env)->GetObjectClass(env, self), "heard", "(Ljava/lang/String;)V"), t); (*env)->DeleteLocalRef(env, t); }
J(jboolean, lobby, jint side, jstring pin) {             // on a thread of its own, one at a time; before start()
    char p[8] = ""; const char *s = (*e)->GetStringUTFChars(e, pin, 0); snprintf(p, sizeof p, "%s", s); (*e)->ReleaseStringUTFChars(e, pin, s); env = e; self = o; cancel = 0; return lobby(side, p, tell, &cancel);
}
J(void, cancel) { cancel = 1; }
J(jboolean, lost) { return net_lost; }
J(jboolean, over) { return arcade_over; }
J(void, bye) { net_bye(); }                              // while the game is paused
J(void, surface, jobject s) {                            // returns when the old one is no longer in use
    pthread_mutex_lock(&m); ANativeWindow *old = want; want = s ? ANativeWindow_fromSurface(e, s) : 0; while (running && have != want) pthread_cond_wait(&c, &m); pthread_mutex_unlock(&m); if (old) ANativeWindow_release(old);
}
J(void, screens, jfloatArray r) { pthread_mutex_lock(&m); (*e)->GetFloatArrayRegion(e, r, 0, 8, rects[0]); moved = 1; pthread_mutex_unlock(&m); }
J(void, input, jint v) { input = v; tapped = v >> 12 & 1 ? (tapped & 0xfff) | v : tapped | (v & 0xfff); }
J(void, smooth, jboolean on) { gx_smooth = on; }
J(void, speed, jint n) { fast = n; }                     // 0, 1, 2: 1, 2, 4 times as fast
J(void, pause, jboolean on) { pthread_mutex_lock(&m); paused = on; pthread_cond_broadcast(&c); while (running && on && !idle) pthread_cond_wait(&c, &m); pthread_mutex_unlock(&m); }      // on: returns when the game is saved
J(void, vsync, jlong ns, jfloat hz) {                    // shortcut: only screens with about 60, 120, 180 or 240 pictures a second are in step, on others some frames stay a little longer than others
    const int n = (int)(hz / 59.826f + .5f), v = n > 0 && n < 5 && fabsf(hz / n - 59.826f) < .6f ? n : 0; if (v != part || v) step = v ? (s64)(1e9 * v / hz) : 16715114; part = v; blank = ns;
}

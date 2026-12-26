// The PC window: picture, sound, keyboard, gamepad and mouse (= touch screen)
#define COBJMACROS
#include <windows.h>
#include <dwmapi.h>
#include "hw.h"
#include "arcade.h"
#include "net.h"
#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>
// settings.ini next to the program, written by settings.exe (settings.cs has the same names and defaults); read again whenever it changes
static const wchar_t *const NAME[13] = {L"a", L"b", L"select", L"start", L"right", L"left", L"up", L"down", L"r", L"l", L"x", L"y", L"speed"};      // the DS's buttons in the order of its registers, then the key for the speed
static const int KEY[13] = {0x20, 0x1f, 0x36, 0x1c, 0x14d, 0x14b, 0x148, 0x150, 0x12, 0x10, 0x11, 0x1e, 0x21};       // D S RShift Enter, arrows, E Q W A, F: the place of a key as Windows counts, +0x100 for the "extended" ones
static const int PAD[13] = {SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_WEST, 101};
static wchar_t ini[1024]; static int key[13], padkey[13], wide, size, volume, japanese, sharpcards; static u8 held[0x200]; static u16 was[SDL_SCANCODE_COUNT];      // size: 1-4 = times the DS's, 0 = as large as fits, 5 = full screen
static int setting(const wchar_t *part, const wchar_t *name, int def, int max) { const int v = GetPrivateProfileIntW(part, name, def, ini); return v < 0 || v > max ? def : v; }
static void settings(void) {
    for (int i = 0; i < 13; i++) key[i] = setting(L"keys", NAME[i], KEY[i], 0x1ff), padkey[i] = setting(L"pad", NAME[i], PAD[i], 101);
    wide = setting(L"game", L"wide", 0, 1); size = setting(L"game", L"size", 0, 5); volume = setting(L"game", L"volume", 100, 100); japanese = setting(L"game", L"japanese", 0, 1); sharpcards = setting(L"game", L"sharpcards", 1, 1); gx_smooth = setting(L"game", L"smooth", 1, 1);
}
static int pressed(SDL_Gamepad *p, int b) {                                    // 100, 101: the triggers. The left stick works like the direction buttons
    if (b >= 100) return SDL_GetGamepadAxis(p, b == 100 ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 12000;
    return SDL_GetGamepadButton(p, b);
}
static int stick(SDL_Gamepad *p) { const int x = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTX), y = SDL_GetGamepadAxis(p, SDL_GAMEPAD_AXIS_LEFTY); return (x > 16000) << 4 | (x < -16000) << 5 | (y < -16000) << 6 | (y > 16000) << 7; }
static SDL_Window *win; static SDL_Renderer *ren;
static void layout(void) {                                                     // no larger than the desktop allows
    const int w = wide ? 512 : 256, h = wide ? 192 : 384; float k = 2; SDL_Rect r;
    if (SDL_GetDisplayUsableBounds(SDL_GetDisplayForWindow(win), &r)) k = SDL_clamp(SDL_min(r.w * .95f / w, r.h * .92f / h), 1, size % 5 ? size : HR);
    SDL_SetWindowSize(win, (int)(w * k), (int)(h * k)); SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    SDL_SetRenderLogicalPresentation(ren, w, h, SDL_LOGICAL_PRESENTATION_LETTERBOX);
}
static volatile Uint64 step = 16715114, blank; static volatile int part;         // ns a frame of the DS takes: 59.826 a second. part: in step with a screen that shows each frame this many times, 0.3 % faster at 60 Hz. blank: when that screen last began a new picture
static void pace(void) {                                                       // every frame stays on a 60, 120 or 240 Hz screen for the same time. shortcut: on others, such as 165 Hz, some stay a little longer than others
    const SDL_DisplayMode *m = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(win)); const float hz = m ? m->refresh_rate : 0; const int n = (int)(hz / 59.826f + .5f), v = n > 0 && n < 5 && SDL_fabsf(hz / n - 59.826f) < .6f ? n : 0;
    if (v != part) step = v ? (Uint64)(1e9 * v / hz) : 16715114, part = v;
    DWM_TIMING_INFO t = {sizeof t}; LARGE_INTEGER now, f; const Uint64 ns = SDL_GetTicksNS();          // shortcut: Windows tells this for the main screen only
    if (part && !DwmGetCompositionTimingInfo(0, &t) && QueryPerformanceCounter(&now) && QueryPerformanceFrequency(&f)) blank = ns - (Sint64)((double)(now.QuadPart - (Sint64)t.qpcVBlank) * 1e9 / f.QuadPart);
}
// The game and its sound run on their own thread, so that a slow window or a busy computer does not hold them up. The window takes the newest picture.
#define FRESH 4
static u32 pic[3][384 * HR][256 * HR]; static volatile Uint64 due[3]; static SDL_AtomicInt spare, input, stop, fast; static SDL_Semaphore *ready;      // spare: the picture neither side is using. input: bits 0-11 keys, 12 touching, 13-20 x, 21-28 y
static int SDLCALL game(void *x) {
    SDL_AudioStream *au = x; Uint64 next = SDL_GetTicksNS(); int back = 0; SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_TIME_CRITICAL);
    while (!SDL_GetAtomicInt(&stop)) {
        const int in = SDL_GetAtomicInt(&input); keys = in & 0xfff; touching = in >> 12 & 1; if (touching) touch_x = in >> 13 & 255, touch_y = in >> 21 & 255;
        speedup = net_on ? 1 : 1 << SDL_GetAtomicInt(&fast); s16 b[2048]; int k;
        const int ahead = au ? SDL_GetAudioStreamQueued(au) / 4 : 0; if (au) SDL_SetAudioStreamFrequencyRatio(au, 16715114.f / step * speedup * (1 + SDL_clamp((ahead - 1600 * speedup) / 1600.f, -1, 1) * .004f));      // keeps about 1600 samples waiting, too little to hear. The sound goes as fast as the game
        do { for (u32 f = frame; f == frame;) hw_line(); while ((k = snd_take(b, 1024))) if (ahead < 4800 * speedup) SDL_PutAudioStreamData(au, b, k * 4); } while (frame % speedup);
        if (frame % 60 == 0) hw_save();
        next += step; memcpy(pic[back], fb, sizeof fb); due[back] = next; back = SDL_SetAtomicInt(&spare, back | FRESH) & 3; SDL_SignalSemaphore(ready);
        if (part && blank) { const Sint64 one = step / part; next -= SDL_clamp(((Sint64)(next - blank) % one - one / 2) / 8, -300000, 300000); }     // pictures come halfway between two of the screen's own, so that none is late or left out
        const Uint64 now = SDL_GetTicksNS(); if (now < next) SDL_DelayPrecise(next - now); else if (now - next > 100000000) next = now;       // up to 0.1 s behind, it catches up
    }
    return 0;
}
static volatile int cancel;
static void tell(const char *s) { puts(s); fflush(stdout); }                    // arcade.exe reads it
static int SDLCALL listen_(void *x) { char b; DWORD n; while (ReadFile(GetStdHandle(STD_INPUT_HANDLE), &b, 1, &n, 0) && n) {} cancel = 1; return 0; }      // arcade.exe is gone
static int fail(const char *m) { SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "GanbaRide", m, 0); return 1; }
int main(int argc, char **argv) {
    char path[1024], save_[1024], set[1024]; const char *base = SDL_GetBasePath(), *file = 0; SDL_PathInfo there; int side = 0; char pin[8] = "";
    SDL_snprintf(path, sizeof path, "%sarcade.exe", base); arcade = SDL_GetPathInfo(path, &there);     // the folder of the arcade version has this program in it, with its own saved game and settings
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--solo")) arcade = 1; else if (!strcmp(argv[i], "--boss")) arcade = 2; else if (!strcmp(argv[i], "--book")) arcade = 3; else if (!strcmp(argv[i], "--host")) side = 1; else if (!strcmp(argv[i], "--join") && i + 1 < argc) side = 2, SDL_strlcpy(pin, argv[++i], sizeof pin); else if (strncmp(argv[i], "--", 2)) file = argv[i];
    if (side) arcade = 1;
    const char *title = arcade ? "GanbaRide Arcade" : "GanbaRide"; wchar_t one[1024]; int k_ = 0; MultiByteToWideChar(CP_UTF8, 0, base, -1, one, 1024); for (; one[k_]; k_++) if (one[k_] == '\\') one[k_] = '/';
    CreateMutexW(0, 0, one); if (GetLastError() == ERROR_ALREADY_EXISTS) { HWND h = FindWindowA(0, title); if (h) SetForegroundWindow(h); return 0; }      // two at once from one folder would overwrite each other's saved game
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD)) return fail(SDL_GetError());
    SDL_snprintf(set, sizeof set, "%ssettings.ini", base); MultiByteToWideChar(CP_UTF8, 0, set, -1, ini, 1024); settings();
    if (file) SDL_snprintf(path, sizeof path, "%s", file);
    else { char up[1024]; int n = 0; char **g = 0; for (int i = 0; i < 2 && !n; i++) SDL_snprintf(up, sizeof up, i ? "%s.." : "%s", base), g = SDL_GlobDirectory(up, "*.nds", 0, &n); if (!g || !n) return fail(japanese ? "ゲームの .nds ファイルをこのプログラムと同じフォルダーか、一つ上のフォルダーに置いてください。" : "請將遊戲的 .nds 檔案放在這個程式的資料夾，或者上一層的資料夾。"); SDL_snprintf(path, sizeof path, "%s/%s", up, g[0]); SDL_free(g); }
    size_t n = 0; FILE *f = fopen(path, "rb"); if (f) { fseek(f, 0, SEEK_END); n = ftell(f); rewind(f); rom = malloc(n); if (rom && fread(rom, 1, n, f) != n) n = 0; fclose(f); } romsize = (u32)n;
    if (!rom || n < 0x4000000 || memcmp(rom + 12, "B8RJ", 4)) return fail(japanese ? "このプログラムで動くのは『仮面ライダーバトル ガンバライド カードバトル大戦』（B8RJ）だけです。" : "這個程式只能執行《Kamen Rider Battle: GanbaRide – Card Battle Taisen》（B8RJ）。");
    char zh[1024]; static const char *const data[] = {"zh-hant.dat", "zh-hant-menus.dat"}; int have_ = 0;        // the second one leaves the texts of the story and the cards in Japanese
    for (int i = 0; i < 2 && !japanese && !have_; i++) SDL_snprintf(zh, sizeof zh, "%s%s", base, data[i]), have_ = zh_load(zh);        // stays Japanese without these files
    SDL_snprintf(zh, sizeof zh, "%sja.dat", base); if (japanese && arcade) zh_load(zh);
    SDL_snprintf(zh, sizeof zh, "%scards-hd.dat", base); if (!japanese && sharpcards) cards_load(zh);        // their print is Chinese
    SDL_snprintf(save_, sizeof save_, "%s%s.sav", base, arcade ? "arcade" : "ganbaride"); verbose = SDL_getenv("GB_VERBOSE") != 0;
    if (side) { SDL_DetachThread(SDL_CreateThread(listen_, "listen", 0)); if (!lobby(side, pin, tell, &cancel)) return 1; }
    if (!SDL_CreateWindowAndRenderer(title, 512, 768, SDL_WINDOW_RESIZABLE, &win, &ren)) return fail(SDL_GetError());
    layout(); SDL_SetWindowFullscreen(win, size == 5);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_XRGB8888, SDL_TEXTUREACCESS_STREAMING, 256 * HR, 384 * HR); SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
    SDL_AudioSpec as = {SDL_AUDIO_S16, 2, 32728}; SDL_AudioStream *au = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &as, 0, 0); if (au) SDL_SetAudioStreamGain(au, volume / 100.f), SDL_ResumeAudioStreamDevice(au);
    static const s16 quiet[1600 * 2]; if (au) SDL_PutAudioStreamData(au, quiet, sizeof quiet);
    SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS); PROCESS_POWER_THROTTLING_STATE full = {1, 5, 0}; SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &full, sizeof full);      // full speed and exact timers also behind other windows
    cpu_init(); hw_init(save_); pace(); ready = SDL_CreateSemaphore(0); SDL_SetAtomicInt(&spare, 1);
    SDL_PropertiesID pr = SDL_CreateProperties(); SDL_SetPointerProperty(pr, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, (void *)game); SDL_SetPointerProperty(pr, SDL_PROP_THREAD_CREATE_USERDATA_POINTER, au); SDL_SetStringProperty(pr, SDL_PROP_THREAD_CREATE_NAME_STRING, "game"); SDL_SetNumberProperty(pr, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 16 << 20);
    SDL_Thread *th = SDL_CreateThreadWithProperties(pr); if (!th) return fail(SDL_GetError());
    SDL_Gamepad *pad = 0; int front = 2, have = 0, down0 = 0, fast0 = 0, tx = 0, ty = 0; u32 shown = 0; SDL_Time read = 0;
    for (int quit = 0; !quit;) {
        for (SDL_Event e; SDL_PollEvent(&e);) {
            if (e.type == SDL_EVENT_QUIT) quit = 1;
            else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F11 && !e.key.repeat) SDL_SetWindowFullscreen(win, !(SDL_GetWindowFlags(win) & SDL_WINDOW_FULLSCREEN));
            else if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_TAB && !e.key.repeat) { wide = !wide; layout(); WritePrivateProfileStringW(L"game", L"wide", wide ? L"1" : L"0", ini); }
            else if (e.type == SDL_EVENT_KEY_DOWN) held[was[e.key.scancode] = (e.key.raw & 0xff) | (e.key.raw >> 8 == 0xe0) << 8] = 1;
            else if (e.type == SDL_EVENT_KEY_UP) held[was[e.key.scancode]] = 0;          // SDL lets go of a Shift key by itself at times, without saying where the key is
            else if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) memset(held, 0, sizeof held);
            else if (e.type == SDL_EVENT_GAMEPAD_ADDED && !pad) pad = SDL_OpenGamepad(e.gdevice.which);
            else if (e.type == SDL_EVENT_GAMEPAD_REMOVED && pad && SDL_GetGamepadID(pad) == e.gdevice.which) { SDL_CloseGamepad(pad); pad = 0; }
        }
        if (net_lost || arcade_over) quit = 1;                                                       // arcade.exe says why
        SDL_Gamepad *const p = SDL_GetKeyboardFocus() ? pad : 0;                      // behind another window, such as the settings, the game leaves the controller alone
        int in = p ? stick(p) : 0; for (int i = 0; i < 12; i++) if ((key[i] && held[key[i]]) || (p && pressed(p, padkey[i]))) in |= 1 << i;
        const int f = (key[12] && held[key[12]]) || (p && pressed(p, padkey[12])); if (f && !fast0) SDL_SetAtomicInt(&fast, (SDL_GetAtomicInt(&fast) + 1) % 3); fast0 = f;      // 1, 2, 4 times as fast, and back
        float mx, my; const int down = SDL_GetMouseState(&mx, &my) & SDL_BUTTON_LMASK; SDL_RenderCoordinatesFromWindow(ren, mx, my, &mx, &my);
        mx -= wide * 256; my -= !wide * 192;                                                          // from the corner of the touch screen
        if (down && (down0 || (mx >= 0 && mx < 256 && my >= 0 && my < 192))) down0 = 1, tx = (int)SDL_clamp(mx, 0, 255), ty = (int)SDL_clamp(my, 0, 191); else down0 = 0;
        SDL_SetAtomicInt(&input, in | down0 << 12 | tx << 13 | ty << 21);
        if (!have) { if (!SDL_WaitSemaphoreTimeout(ready, 2) || !(SDL_GetAtomicInt(&spare) & FRESH)) continue; front = SDL_SetAtomicInt(&spare, front) & 3; have = 1; }
        const Uint64 now = SDL_GetTicksNS(), at = due[front];                              // at an even pace: one frame after the game began to make it
        if (now + 2000000 < at) { SDL_Delay(1); continue; }
        if (now < at) SDL_DelayPrecise(at - now);
        have = 0; SDL_UpdateTexture(tex, 0, pic[front], 1024 * HR); SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren); for (int i = 0; i < 2; i++) SDL_RenderTexture(ren, tex, &(SDL_FRect){0, i * 192 * HR, 256 * HR, 192 * HR}, &(SDL_FRect){i * wide * 256, i * !wide * 192, 256, 192});
        if (SDL_GetAtomicInt(&fast) && !net_on) { SDL_SetRenderDrawColor(ren, 0, 0, 0, 160); SDL_RenderFillRect(ren, &(SDL_FRect){2, 2, 20, 12}); SDL_SetRenderDrawColor(ren, 255, 255, 255, 255); SDL_RenderDebugText(ren, 4, 4, SDL_GetAtomicInt(&fast) == 1 ? "2x" : "4x"); }
        SDL_RenderPresent(ren);
        if (part || shown % 60 == 0) pace();
        SDL_PathInfo now_; if (shown++ % 30 == 0 && SDL_GetPathInfo(set, &now_) && now_.modify_time != read) {      // changed while the game runs: the language and the cards follow at the next start
            const int w = wide, z = size; settings(); read = now_.modify_time; if (w != wide || z != size) layout(), SDL_SetWindowFullscreen(win, size == 5);
            if (au) SDL_SetAudioStreamGain(au, volume / 100.f);
        }
    }
    SDL_SetAtomicInt(&stop, 1); SDL_WaitThread(th, 0); hw_save(); net_bye(); SDL_Quit(); return net_lost ? 3 : 0;
}

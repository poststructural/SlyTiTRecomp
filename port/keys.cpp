/* The keyboard and mouse of the PC, given to the game as player 1's controller beside a real one (keys.h), and the buttons of
 * the real one through the player's bindings (bindings.h).
 * A click in the window hands it the mouse; Esc and leaving the window give it back.
 * For tests: SLY4_FAKE_KEYS=<file>, the keys held are the names in that file ("w space"), the keyboard is not read.
 * SLY4_FAKE_PAD=<file> with PAD_NO_HOST=pads: a controller that holds the names in it ("cross ls_right rs_up"), spaces as _;
 * "accel:x,y,z" is its motion sensor in g, "ls:x,y" and "rs:x,y" the sticks from -1 to 1. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "pad_log.h"
#include "keys.h"
#include "game_script.h"
#include "motion.h"
#include "scene_log.h"
#include "port_extension.h"
#include "rsx_host_mouse.h"
#include "look_here.h"
#include "archipelago.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace {
std::mutex s_lock;                              /* g_bindings, against the thread that reads the controllers */
std::atomic<Where> s_where{Where::Play};
std::atomic<int> s_listen{-1}, s_heard{-1}, s_kind{CELL_PAD_HOST_NONE}; std::atomic<bool> s_cancel, s_clear_first, s_swallow_keys, s_swallow_pad;

/* the words of a test's file, read again at most every few milliseconds */
struct FakeFile {
    const char* path; char text[512]{}; ULONGLONG at = 0;
    void look()
    {
        const ULONGLONG now = GetTickCount64(); if (now == at) return;
        at = now; size_t n = 0;
        if (FILE* f = fopen(path, "rb")) { n = fread(text, 1, sizeof text - 1, f); fclose(f); }
        text[n] = 0;
    }
    bool has(const char* word)
    {
        const size_t len = strlen(word); if (!len) return false;
        for (const char* p = text; (p = strstr(p, word)); p += len) if ((p == text || p[-1] <= ' ') && p[len] <= ' ') return true;
        return false;
    }
};
std::string word_of(const std::string& name) { std::string w; for (char c : name) w += c == ' ' ? '_' : c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; return w; }

ULONGLONG s_wheel[2];                           /* a notch counts as a press of a tenth of a second */
bool fake_key(FakeFile& f, int i)
{
    static std::vector<std::string> words = [] { std::vector<std::string> v; for (int k = 0; k < KEYS; k++) v.push_back(word_of(KEY_NAMES[k].name)); return v; }();
    f.look(); if (f.has(words[i].c_str())) return true;
    switch (KEY_NAMES[i].vk) { case 0x01: return f.has("lmb"); case 0x02: return f.has("rmb"); case 0x0D: return f.has("enter"); case 0x1B: return f.has("esc"); default: return false; }
}
int vk_of(int i)                                /* the key at that place, on the keyboard layout in use */
{
    static int vk[256]; static ULONGLONG next; static std::mutex m; std::lock_guard<std::mutex> g(m);
    if (const ULONGLONG now = GetTickCount64(); now >= next) {
        next = now + 1000; const HKL layout = GetKeyboardLayout(0);
        for (int k = 0; k < KEYS && k < 256; k++) { const UINT v = KEY_NAMES[k].scan ? MapVirtualKeyExA(KEY_NAMES[k].scan, MAPVK_VSC_TO_VK_EX, layout) : 0; vk[k] = v ? (int)v : KEY_NAMES[k].vk; }
    }
    return vk[i];
}
bool real_key(int i)
{
    if (KEY_NAMES[i].vk >= VK_WHEEL_UP) return GetTickCount64() < s_wheel[KEY_NAMES[i].vk - VK_WHEEL_UP];
    return (GetAsyncKeyState(vk_of(i)) & 0x8000) != 0;
}

/* "Look here", for whoever plays: F9 is a line in the log, and pictures (look_here.cpp, or port/tools/watch_play.py beside the play files). In a test's file it is the word f9. */
void look_here(bool focused)
{
    static bool was; static int n; static ULONGLONG next;
    static const ULONGLONG t0 = GetTickCount64();
    const ULONGLONG now = GetTickCount64();
    if (now < next) return;
    next = now + 20;
    static const char* const fake_path = getenv("SLY4_FAKE_KEYS"); static FakeFile fake{fake_path};
    if (fake_path) fake.look();
    const bool on = fake_path ? fake.has("f9") : focused && (GetAsyncKeyState(VK_F9) & 0x8000);
    if (on && !was) { fprintf(stderr, "\n[look here] %d at %.1f s of input\n", ++n, (now - t0) / 1000.0); fflush(stderr); look_here_mark(n); }
    was = on;
}

/* Waiting for a key or button to bind: first everything is let go, then the first that goes down counts. */
template <class Held> void listen(int n, Held held)
{
    int first = -1; for (int i = 0; i < n && first < 0; i++) if (held(i)) first = i;
    if (first < 0) s_clear_first = false;
    else if (!s_clear_first && s_heard < 0) { s_heard = first; s_listen = -1; }
}

int host_input(void*, int focused, CellPadHostInput* out)
{
    look_here(focused != 0);
    scene_log_frame();
    if (game_script_input(*out)) return 1;
    static const char* const fake_path = getenv("SLY4_FAKE_KEYS"); static FakeFile fake{fake_path};
    static MouseStick look; static bool mouse, click_held; static LARGE_INTEGER last, hz; static Latch latch;
    auto held = [&](int i) { return fake_path ? fake_key(fake, i) : real_key(i); };
    LARGE_INTEGER now; QueryPerformanceCounter(&now);
    if (!hz.QuadPart) { QueryPerformanceFrequency(&hz); last = now; }
    const double s = (double)(now.QuadPart - last.QuadPart) / hz.QuadPart; last = now;
    if (!focused && !fake_path) { look = {}; latch = {}; click_held = true; rsx_host_mouse_capture(mouse = false); return 0; }

    if (const int notches = rsx_host_mouse_take_wheel()) s_wheel[notches < 0] = GetTickCount64() + 100;
    if (archipelago_page_open()) {                      /* the keys write on it (ap_page.cpp); those still down when it closes are not the game's */
        if (mouse) rsx_host_mouse_capture(mouse = false);
        s_swallow_keys = true; click_held = true; latch = {}; return 0;
    }
    const int listening = s_listen;
    if (listening >= 0) {
        float x, y; unsigned b; const bool inside = mouse || fake_path || rsx_host_mouse_pointer(&x, &y, &b);
        if (listening == KEYBOARD) listen(KEYS, [&](int i) { return (inside || !mouse_key(KEY_NAMES[i].vk)) && held(i); });
        else { const int esc = input_named(KEYBOARD, "Escape"); if (held(esc)) { s_cancel = true; s_listen = -1; } }
        s_swallow_keys = true; click_held = true;
    }
    if (s_swallow_keys) {                               /* until all of them are up again */
        bool any = s_listen >= 0; for (int i = 0; i < KEYS && !any; i++) any = held(i);
        s_swallow_keys = any; int dx, dy; if (mouse) rsx_host_mouse_take_motion(&dx, &dy);
        latch = {}; if (any) return 0;
    }
    if (mouse && !fake_path && (GetAsyncKeyState(VK_ESCAPE) & 0x8000)) rsx_host_mouse_capture(mouse = false);
    const bool button = !fake_path && (GetAsyncKeyState(VK_LBUTTON) & 0x8000);
    if (!mouse && button && !click_held) {              /* a new click, inside the picture: this one is not the game's */
        float x, y; unsigned b;
        if (rsx_host_mouse_pointer(&x, &y, &b)) rsx_host_mouse_capture(mouse = true);
        click_held = true;
    }
    if (!button) click_held = false;
    int dx = 0, dy = 0;
    if (mouse) rsx_host_mouse_take_motion(&dx, &dy);
    look.move(dx, dy, s);
    std::lock_guard<std::mutex> g(s_lock);
    return keys_to_pad(g_bindings, held, (mouse && !click_held) || fake_path, look, *out, s_where, latch);
}

int host_pad(u32 port, int kind, const CellPadHostPad* given, CellPadHostPad* out)
{
    if (port) return 0;
    static const char* const fake_path = getenv("SLY4_FAKE_PAD"); static FakeFile fake{fake_path}; static Latch latch;
    CellPadHostPad raw = *given;
    if (fake_path) {
        fake.look(); raw = {}; raw.lx = raw.ly = raw.rx = raw.ry = 128;
        for (int i = 0; i < PAD_INPUTS; i++) if (fake.has(word_of(PAD_NAMES[i]).c_str())) { if (i < PAD_LS_UP) raw.buttons |= 1u << i; else { uint8_t* const at[4] = {&raw.ly, &raw.lx, &raw.ry, &raw.rx}; *at[(i - PAD_LS_UP) / 2] = (i - PAD_LS_UP) & 1 ? 255 : 0; } }
        if (raw.buttons & CELL_PAD_CTRL_L2) raw.l2 = 255; if (raw.buttons & CELL_PAD_CTRL_R2) raw.r2 = 255;
        float x, y;
        if (const char* a = strstr(fake.text, "rs:")) if (sscanf(a + 3, "%f,%f", &x, &y) == 2) { raw.rx = (uint8_t)lroundf(128 + 127 * x); raw.ry = (uint8_t)lroundf(128 + 127 * y); }
        if (const char* a = strstr(fake.text, "ls:")) if (sscanf(a + 3, "%f,%f", &x, &y) == 2) { raw.lx = (uint8_t)lroundf(128 + 127 * x); raw.ly = (uint8_t)lroundf(128 + 127 * y); }
        if (const char* a = strstr(fake.text, "accel:")) if (sscanf(a + 6, "%f,%f,%f", &raw.accel[0], &raw.accel[1], &raw.accel[2]) == 3) { raw.has_accel = 1; for (float& v : raw.accel) v *= 9.80665f; }
        kind = CELL_PAD_HOST_PS4;
    } else if (kind == CELL_PAD_HOST_NONE) return 0;
    s_kind = kind;
    { static PadFirsts firsts; for (auto& t : firsts.look(raw)) { printf("[pad] %s\n", t.c_str()); fflush(stdout); } }
    if (archipelago_page_open()) { uint32_t b = raw.buttons; if (raw.ly < 40) b |= CELL_PAD_CTRL_UP; if (raw.ly > 215) b |= CELL_PAD_CTRL_DOWN; if (raw.lx < 40) b |= CELL_PAD_CTRL_LEFT; if (raw.lx > 215) b |= CELL_PAD_CTRL_RIGHT; ap_page_pad(b); s_swallow_pad = true; }
    if (const int l = s_listen; l >= 0) {
        if (l == CONTROLLER) listen(PAD_INPUTS, [&](int i) { return pad_input_held(raw, i); });
        else if (raw.buttons & CELL_PAD_CTRL_CIRCLE) { if (!s_clear_first) { s_cancel = true; s_listen = -1; } }
        s_swallow_pad = true;
    }
    if (s_swallow_pad) {
        bool any = s_listen >= 0 || archipelago_page_open(); for (int i = 0; i < PAD_INPUTS && !any; i++) any = pad_input_held(raw, i);
        s_swallow_pad = any; latch = {};
        if (any) { *out = raw; out->buttons = 0; out->lx = out->ly = out->rx = out->ry = 128; out->l2 = out->r2 = 0; return 1; }
    }
    std::lock_guard<std::mutex> g(s_lock);
    static bool plain = true; static ULONGLONG next;
    if (const ULONGLONG now = GetTickCount64(); now >= next) { next = now + 50; plain = g_bindings.is_standard(CONTROLLER); }
    if (plain) { latch = {}; *out = raw; return fake_path != nullptr; }       /* as it is, to the last bit */
    pad_through(g_bindings, raw, *out, s_where, latch); return 1;
}
}

void keys_where(Where w) { s_where = w; }
void bind_listen(Device d) { s_heard = -1; s_cancel = false; s_clear_first = true; s_listen = d; }
void bind_stop() { s_listen = -1; }
int bind_heard(bool* cancelled) { *cancelled = s_cancel; return s_heard; }
int controller_kind() { return s_kind; }
std::string key_shown(int i)
{
    if (!KEY_NAMES[i].scan) return KEY_NAMES[i].name;
    const UINT c = MapVirtualKeyA(vk_of(i), MAPVK_VK_TO_CHAR) & 0x7FFFFFFF;
    if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return std::string(1, (char)c);
    return KEY_NAMES[i].name;
}
void keys_apply() { cellPad_set_deadzone(atoi(g_settings.value[SET_DEADZONE].c_str())); }
std::mutex& bindings_lock() { return s_lock; }

static const int registered = [] {
    PortExtensionCallbacks c{};
    c.start = [](const char*) { rsx_host_window_escape_closes(0); keys_apply(); motion_install(); cellPad_set_map(host_pad); cellPad_set_host_input(host_input, nullptr); };
    return port_extension_register(&c);
}();

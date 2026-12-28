/* Tests: scenes and sounds against both clocks, to see whether picture and sound stay together.
 * SLY4_SCENE_LOG=<file>: one line per event: wall ms, audio blocks mixed (187.5 a second), the game's frame and time, then
 *   C <function> <command> <8 words>   a command of a scene starts (the game calls it through the command's table, +8)
 *   D <function> <command>             its "is it done?" (+C) says yes for the first time
 *   S <slot> <handle> <type>           a sound got a handle from the sound library; E: it ended or its slot was given away
 *   N <slot>                           a slot was taken but has no handle after 30 frames: asked for, never played
 *   R <function> <args>                a script or an effect asks for a sound (the functions of WARN)
 *   W <text>                           a warning about sounds that the game or the sound library (0x6E4654) made up and then dropped.
 *                                      The game formats all its texts at 0x553550, into 8 buffers in turn, and has no log to write them to
 *   M <n> times more: <text>           a line of the library that came again, counted for a second
 *   B <frame> <of>                     a film's next picture; the file SLY4_SCENE_BINK names holds the address of its state (work/tmp/binkfind.py)
 * It only reads; nothing is installed without the setting. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "scene_log.h"
#include "ppu_recomp.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <set>
#include <utility>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
extern "C" volatile unsigned long long g_audio_blocks_mixed;     /* cellAudio.c */

namespace {
constexpr uint32_t CLOCK = 0x11DE094, SOUNDS = 0x10B0200, SOUND_SIZE = 0x110, LOG_COUNT = 0xF88734, LOG_TEXT = 0x1165050;
/* the "start" and "is it done?" functions of the 74 kinds of scene command (tables 0xB20E20 to 0xB21558) */
constexpr uint32_t START[] = {
    0x42CA60, 0x42CC80, 0x42D1AC, 0x42D288, 0x42D4C8, 0x42D814, 0x42D92C, 0x42DB60, 0x42DE54, 0x42DF40, 0x42E0E0, 0x42E27C,
    0x42E41C, 0x42E6C0, 0x42E8F8, 0x42EA30, 0x42EAEC, 0x42EC20, 0x42EF6C, 0x42F1D4, 0x42F2F4, 0x42F4BC, 0x42F620, 0x42F92C,
    0x42FA90, 0x42FB5C, 0x42FE28, 0x4300D8, 0x4307CC, 0x430BE8, 0x431800, 0x431F4C, 0x431FF8, 0x43207C, 0x432100, 0x432184,
    0x432338, 0x4332B0, 0x4334F0, 0x4337D0, 0x433A94, 0x43425C, 0x434698, 0x434ADC, 0x434D28, 0x434F1C, 0x4358F0, 0x436604,
    0x437AEC, 0x437C7C, 0x437E28, 0x43809C, 0x438400, 0x438508, 0x438578, 0x43860C, 0x4386A0, 0x4387FC, 0x438920, 0x438A5C,
    0x438CEC, 0x438DFC, 0x438FD4, 0x439164, 0x439368, 0x439CD0, 0x439DC8, 0x439E24, 0x439FF0, 0x43A690, 0x43A76C, 0x43A82C,
    0x43A904,
}, DONE[] = {
    0x42D204, 0x42D670, 0x42D89C, 0x42DA04, 0x42E140, 0x42E860, 0x42E9E8, 0x42EBB8, 0x42F0B4, 0x42F240, 0x42F398, 0x42F564,
    0x42F990, 0x42FCA4, 0x4302C0, 0x430940, 0x431030, 0x431BE0, 0x431F78, 0x4325C0, 0x4333A4, 0x433570, 0x433938, 0x433AF4,
    0x4342DC, 0x434974, 0x434B18, 0x434DAC, 0x435188, 0x435B50, 0x436EB8, 0x437BD0, 0x4382F8, 0x4385B4, 0x438648, 0x4386DC,
    0x438B20, 0x43AAD8, 0x43ACD8, 0x43AE24, 0x77F978, 0x77FBA0, 0x77FC30, 0x77FCC0, 0x77FDD8, 0x77FE68, 0x780308, 0x780530,
    0x780F88, 0x781238, 0x7813D8, 0x781468, 0x7814F8, 0x781588, 0x781728, 0x7817B8, 0x781848, 0x7818D8,
};
constexpr int STARTS = sizeof START / 4, DONES = sizeof DONE / 4;
void (*s_start[STARTS])(ppu_context*), (*s_done[DONES])(ppu_context*);
/* functions with a warning about a sound that is missing (found by their texts), and the sound library's error printer */
constexpr uint32_t WARN[] = { 0x74354, 0x83DC4, 0x8C62C, 0xA571C, 0x393F6C, 0x1FD2C8, 0x4465B0 }, PRINT = 0x6E4654;
constexpr int WARNS = sizeof WARN / 4;
void (*s_warn[WARNS])(ppu_context*), (*s_print)(ppu_context*);
FILE* s_out; std::recursive_mutex s_lock; typedef std::lock_guard<std::recursive_mutex> Lock; LARGE_INTEGER s_t0, s_freq; std::set<uint32_t> s_open;
float f32(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
void call(ppu_context* ctx, void (*fn)(ppu_context*))
{
    fn(ctx);
    while (g_trampoline_fn) { const auto tail = g_trampoline_fn; g_trampoline_fn = nullptr; tail(ctx); }
}
/* holds the lock until the line is written: every caller is Lock-ed */
void stamp()
{
    LARGE_INTEGER t; QueryPerformanceCounter(&t);
    fprintf(s_out, "%.2f %llu %u %.5f ", (t.QuadPart - s_t0.QuadPart) * 1000.0 / s_freq.QuadPart, (unsigned long long)g_audio_blocks_mixed, vm_read32(CLOCK), f32(CLOCK + 0x10));
}
void text(uint32_t a, char* t) { int k = 0; for (; k < 400 && (t[k] = (char)vm_read8(a + k)); k++) if ((unsigned char)t[k] < 32) t[k] = ' '; t[k] = 0; }
/* texts made since "from" that speak of sounds */
void warnings(uint32_t from)
{
    const uint32_t n = vm_read32(LOG_COUNT); if (n - from > 8) from = n - 8;
    for (; from != n; from++) {
        char t[401]; text(LOG_TEXT + ((from + 1) & 7) * 0x400, t);
        if (strstr(t, "ound") || strstr(t, "tream") || strstr(t, "usic") || strstr(t, "Seq")) if (strchr(t, ' ')) { Lock l(s_lock); stamp(); fprintf(s_out, "W %s\n", t); }
    }
}
template <int N> void warn(ppu_context* ctx)
{
    const uint32_t from = vm_read32(LOG_COUNT);
    if (WARN[N] != 0x4465B0) { const uint32_t me = (uint32_t)ctx->gpr[3]; Lock l(s_lock); stamp(); fprintf(s_out, "R %X %08X", WARN[N], me); for (int i = 0; i < 8; i++) fprintf(s_out, " %08X", me >= 0x10000 && me < 0xE0000000 ? vm_read32(me + 4 * i) : 0); fputc('\n', s_out); }
    call(ctx, s_warn[N]); warnings(from);
}
/* the library repeats itself: a line it printed before is only counted, and the counts are written once a second */
struct Said { char t[120]; unsigned n, more; }; Said s_said[64]; int s_saids;
void print(ppu_context* ctx)
{
    char t[401]; text((uint32_t)ctx->gpr[3], t); char key[120]; int k = 0; for (const char* p = t; *p && k < 119; p++) if (*p < '0' || *p > '9') key[k++] = *p; key[k] = 0;
    { Lock l(s_lock); Said* s = nullptr; for (int i = 0; i < s_saids; i++) if (!strcmp(s_said[i].t, key)) s = &s_said[i];
      if (!s && s_saids < 64) { s = &s_said[s_saids++]; strcpy(s->t, key); s->n = s->more = 0; }
      if (!s || !s->n++) { stamp(); fprintf(s_out, "W library: %s\n", t); } else s->more++; }
    call(ctx, s_print);
}
void said_more() { for (int i = 0; i < s_saids; i++) if (s_said[i].more) { stamp(); fprintf(s_out, "M %u times more: %s\n", s_said[i].more, s_said[i].t); s_said[i].more = 0; } }
template <int N> void start(ppu_context* ctx)
{
    const uint32_t me = (uint32_t)ctx->gpr[3];
    { Lock l(s_lock); stamp(); fprintf(s_out, "C %X %08X", START[N], me); for (int i = 0; i < 8; i++) fprintf(s_out, " %08X", vm_read32(me + 4 * i)); fputc('\n', s_out); }
    s_open.insert(me); const uint32_t from = vm_read32(LOG_COUNT); call(ctx, s_start[N]); warnings(from);
}
template <int N> void done(ppu_context* ctx)
{
    const uint32_t me = (uint32_t)ctx->gpr[3], from = vm_read32(LOG_COUNT); call(ctx, s_done[N]); warnings(from);
    if ((uint32_t)ctx->gpr[3] && s_open.erase(me)) { Lock l(s_lock); stamp(); fprintf(s_out, "D %X %08X\n", DONE[N], me); }
}
template <int... I> void install(std::integer_sequence<int, I...>) { ((s_start[I] ? ppu_register_function(START[I], start<I>) : void()), ...); }
template <int... I> void install_done(std::integer_sequence<int, I...>) { ((s_done[I] ? ppu_register_function(DONE[I], done<I>) : void()), ...); }
template <int... I> void install_warn(std::integer_sequence<int, I...>) { ((s_warn[I] ? ppu_register_function(WARN[I], warn<I>) : void()), ...); }
}

void scene_log_install()
{
    const char* e = getenv("SLY4_SCENE_LOG"); if (!e || !*e) return;
    s_out = fopen(e, "w"); if (!s_out) { fprintf(stderr, "[scene] cannot write %s\n", e); return; }
    QueryPerformanceFrequency(&s_freq); QueryPerformanceCounter(&s_t0); int n = 0;
    for (uint64_t i = 0; i < function_table_count; i++) {
        for (int k = 0; k < STARTS; k++) if (function_table[i].addr == START[k]) { s_start[k] = function_table[i].func; n++; }
        for (int k = 0; k < WARNS; k++) if (function_table[i].addr == WARN[k]) { s_warn[k] = function_table[i].func; n++; }
        if (function_table[i].addr == PRINT) { s_print = function_table[i].func; n++; }
        for (int k = 0; k < DONES; k++) if (function_table[i].addr == DONE[k]) { s_done[k] = function_table[i].func; n++; }
    }
    install(std::make_integer_sequence<int, STARTS>()); install_done(std::make_integer_sequence<int, DONES>());
    install_warn(std::make_integer_sequence<int, WARNS>()); if (s_print) ppu_register_function(PRINT, print);
    fprintf(stderr, "[scene] recording scenes and sounds, %d of %d functions\n", n, STARTS + DONES + WARNS + 1);
}

/* once a frame, on the game's thread (its look at the pad) */
void scene_log_frame()
{
    if (!s_out) return;
    Lock l(s_lock); { static ULONGLONG next; const ULONGLONG now = GetTickCount64(); if (now >= next) { next = now + 1000; said_more(); } }
    static const char* const film = getenv("SLY4_SCENE_BINK"); static uint32_t bink, was, tries;
    if (film && !bink && ++tries % 10 == 0) if (FILE* f = fopen(film, "r")) { if (fscanf(f, "%x", &bink) != 1) bink = 0; fclose(f); remove(film); was = 0; }
    if (bink) {
        const uint32_t f = vm_read32(bink + 0xC), of = vm_read32(bink + 8);
        if (vm_read32(bink) - 320 > 1600 || !of || f > of) { bink = 0; stamp(); fprintf(s_out, "B closed\n"); }
        else if (f != was) { was = f; stamp(); fprintf(s_out, "B %u %u\n", f, of); }
    }
    static uint32_t frame, handle[512], since[512], gen[512]; static bool told[512];
    if (vm_read32(CLOCK) == frame) return;
    frame = vm_read32(CLOCK);
    const uint32_t table = vm_read32(SOUNDS + 0x1C); uint32_t count = vm_read32(SOUNDS + 0x18); if (count > 512) count = 512;
    for (uint32_t i = 0; table && i < count; i++) {
        const uint32_t a = table + SOUND_SIZE * i, state = vm_read32(a + 0x100), g = state >> 15 & 0xFFFF; const bool used = !(state >> 31);
        const uint32_t h = used ? vm_read32(a + 0x10) : 0;
        if (g != gen[i] || h != handle[i]) {
            if (handle[i]) { stamp(); fprintf(s_out, "E %u %08X\n", i, handle[i]); }
            if (h) { stamp(); fprintf(s_out, "S %u %08X %08X %08X\n", i, h, vm_read32(a + 0x58), vm_read32(a + 0xAC)); }
            handle[i] = h; gen[i] = g; since[i] = frame; told[i] = false;
        } else if (used && !h && !told[i] && frame - since[i] == 30) { told[i] = true; stamp(); fprintf(s_out, "N %u\n", i); }
    }
    if (frame % 30 == 0) fflush(s_out);
}

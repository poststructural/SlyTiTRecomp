/* A test's input on the game's own clock, and a record of the game's memory once a frame, so that the same input can be
 * compared at 30 and at 60 fps.
 * SLY4_SCRIPT=<file>: when the file appears it is read and removed, and starts with the game's next look at the pad.
 *   p <t0> <t1> <lx> <ly> <rx> <ry> <buttons, hex>   held from t0 to t1, in the game's seconds from the start
 *   w <address, hex> <words>                          recorded once a frame
 *   *<address, hex> in place of the address: what the word there points to, <offset, hex> after the words
 *   f <vblanks a frame lasts at least>                as SLY4_FRAME_VBLANKS, from here on
 *   end <t>
 *   c <function, hex>[,<function>...]                 record its calls: only functions the game calls through a pointer
 * The calls go to <file>.calls.csv: function, frame, f1, r3 to r6, then the 24 words at r4 and at r5, before and after.
 * The record goes to <file>.csv: the game's frame, its time from the start, its step, then the words as hex. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "game_script.h"
#include "camera_step.h"
#include "ppu_recomp.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);

namespace {
constexpr uint32_t CLOCK = 0x11DE094;       /* +0 frame, +4 step, +0x10 total time (docs/high-frame-rate.md) */
struct Held { double t0, t1; int lx, ly, rx, ry; unsigned buttons; };
struct Watch { uint32_t at, words, off; bool pointer; };
std::vector<Held> held; std::vector<Watch> watch;
double end_at; float start_at; uint32_t last_frame; FILE* out; bool running;
float f32(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }

}
extern std::atomic<uint32_t> g_frame_vblanks;       /* main.cpp */
namespace {
/* Calls through a pointer look the function up by its address, so it can be replaced by one that records it. */
constexpr int CALLS = 8;
uint32_t call_at[CALLS]; int call_n; FILE* calls_out;
void put_words(uint64_t at)
{
    for (int i = 0; i < 24; i++) fprintf(calls_out, ",%08X", at >= 0x10000 && at < 0xE0000000 ? vm_read32((uint32_t)at + 4 * i) : 0);
}
template <int N> void recorded_call(ppu_context* ctx)
{
    void (*fn)(ppu_context*) = nullptr;
    static void (*known)(ppu_context*) = nullptr; static uint32_t known_at;
    if (known_at != call_at[N])
        for (uint64_t i = 0; i < function_table_count; i++)
            if (function_table[i].addr == call_at[N]) { known = call_at[N] == CAMERA_UPDATE ? camera_update : function_table[i].func; known_at = call_at[N]; }
    fn = known;
    const uint64_t r4 = (uint32_t)ctx->gpr[4], r5 = (uint32_t)ctx->gpr[5];
    if (calls_out) {
        fprintf(calls_out, "%X,%u,%.6f,%X,%X,%X,%X", call_at[N], vm_read32(CLOCK), ctx->fpr[1], (uint32_t)ctx->gpr[3], (uint32_t)r4, (uint32_t)r5, (uint32_t)ctx->gpr[6]);
        put_words(r4); put_words(r5);
    }
    fn(ctx);
    while (g_trampoline_fn) { const auto tail = g_trampoline_fn; g_trampoline_fn = nullptr; tail(ctx); }     /* tail calls */
    if (calls_out) { put_words(r4); put_words(r5); fputc('\n', calls_out); }
}
void record_calls(char* list)
{
    static void (*const f[CALLS])(ppu_context*) = { recorded_call<0>, recorded_call<1>, recorded_call<2>, recorded_call<3>,
                                                    recorded_call<4>, recorded_call<5>, recorded_call<6>, recorded_call<7> };
    for (char* p = strtok(list, ", \r\n"); p && call_n < CALLS; p = strtok(nullptr, ", \r\n")) {
        const uint32_t at = (uint32_t)strtoul(p, nullptr, 16);
        bool have = false;
        for (int i = 0; i < call_n; i++) have |= call_at[i] == at;
        if (have) continue;
        call_at[call_n] = at; ppu_register_function(at, f[call_n++]);
    }
}
bool load(const char* path)
{
    FILE* f = fopen(path, "r");
    if (!f) return false;
    held.clear(); watch.clear(); end_at = 0; bool calls = false;
    char line[256];
    while (fgets(line, sizeof line, f)) {
        Held h; Watch w{}; unsigned n;
        if (sscanf(line, "p %lf %lf %d %d %d %d %x", &h.t0, &h.t1, &h.lx, &h.ly, &h.rx, &h.ry, &h.buttons) == 7) held.push_back(h);
        else if (sscanf(line, "w *%x %u %x", &w.at, &w.words, &w.off) == 3) { w.pointer = true; watch.push_back(w); }
        else if (sscanf(line, "w %x %u", &w.at, &w.words) == 2) watch.push_back(w);
        else if (line[0] == 'c' && line[1] == ' ') { record_calls(line + 2); calls = true; }
        else if (sscanf(line, "f %u", &n) == 1) g_frame_vblanks = n;
        else sscanf(line, "end %lf", &end_at);
    }
    fclose(f); remove(path);
    char csv[512]; snprintf(csv, sizeof csv, "%s.csv", path);
    if (out) fclose(out);
    out = fopen(csv, "w");
    if (calls) { snprintf(csv, sizeof csv, "%s.calls.csv", path); calls_out = fopen(csv, "w"); }
    return out != nullptr;
}
}

bool game_script_input(CellPadHostInput& pad)
{
    static const char* const path = getenv("SLY4_SCRIPT");
    if (!path) return false;
    if (!running) {
        if (!load(path)) return false;
        running = true; start_at = f32(CLOCK + 0x10); last_frame = 0;
        fprintf(stderr, "[script] %zu inputs, %zu records, %.1f s\n", held.size(), watch.size(), end_at);
    }
    const double t = (double)f32(CLOCK + 0x10) - start_at;
    if (const uint32_t n = vm_read32(CLOCK); n != last_frame) {
        last_frame = n;
        fprintf(out, "%u,%.5f,%.5f", n, t, f32(CLOCK + 4));
        for (const Watch& w : watch) {
            uint32_t a = w.at;
            if (w.pointer) { a = vm_read32(a); a = a >= 0x10000 && a < 0xE0000000 ? a + w.off : 0; }
            for (uint32_t i = 0; i < w.words; i++) fprintf(out, ",%08X", a ? vm_read32(a + 4 * i) : 0);
        }
        fputc('\n', out);
    }
    if (t >= end_at) { fclose(out); out = nullptr; running = false; if (calls_out) { fclose(calls_out); calls_out = nullptr; } fprintf(stderr, "[script] done\n"); return false; }
    bool any = false;
    for (const Held& h : held)
        if (t >= h.t0 && t < h.t1) {
            pad.buttons |= (uint16_t)h.buttons; any = true;
            if (h.lx != 128 || h.ly != 128) { pad.lx = (uint8_t)h.lx; pad.ly = (uint8_t)h.ly; }
            if (h.rx != 128 || h.ry != 128) { pad.rx = (uint8_t)h.rx; pad.ry = (uint8_t)h.ry; }
        }
    return any;
}

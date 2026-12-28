/* Coins (and the other pickups of their class) fly to Sly at 60 as at 30.
 *
 * A picked-up coin is steered to Sly by its update (0x200D98, called through a pointer only, state 5). Its speed, its turning and its timer use
 * the real frame time, but its place also closes a share of what is left to Sly each frame, whatever the frame lasts: ease(time / whole time).
 * At 60 that share counts twice as often, and the coin arrives up to 0.2 s sooner. Coins circle Sly on their way in: each frame pushes them
 * out by speed * step and pulls them in by the share b, so the circle's size is speed * step * (1 - b) / b. With half the step it stays the same
 * for b / (2 - b). Here the timer the ease reads is set for the call so that this share comes out; the coin's real timer is put back afterwards.
 * Only when a frame lasts one vblank (60); at 30, and in a late frame, nothing is touched. SLY4_COIN_30=0 turns it off. */
#include "coin_home.h"
#include "ppu_recomp.h"
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
extern std::atomic<uint32_t> g_frame_vblanks;           /* main.cpp */

namespace {
constexpr uint32_t UPDATE = 0x200D98, STATE = 0x1B0, SETTINGS = 0xD8, TARGET = 0x234, TIMER = 0x238, WHOLE = 0x19C;
void (*s_update)(ppu_context*);
float f32(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
void put(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); vm_write32(a, v); }
void call(ppu_context* ctx, void (*fn)(ppu_context*))
{
    fn(ctx);
    while (g_trampoline_fn) { const auto tail = g_trampoline_fn; g_trampoline_fn = nullptr; tail(ctx); }
}
/* the game's ease (0x4A5818) and its inverse, 0 to 1 */
double ease(double x) { return x < .5 ? 2 * x * x : 1 - 2 * (1 - x) * (1 - x); }
double unease(double y) { return y < .5 ? std::sqrt(y / 2) : 1 - std::sqrt((1 - y) / 2); }
}

void coin_home_update(ppu_context* ctx)
{
    const uint32_t me = (uint32_t)ctx->gpr[3]; const double dt = ctx->fpr[1];
    if (g_frame_vblanks != 1 || vm_read32(me + STATE) >> 28 != 5 || !vm_read32(me + TARGET)) { call(ctx, s_update); return; }
    const float was = f32(me + TIMER), whole = f32(vm_read32(me + SETTINGS) + WHOLE); const double x = (was + dt) / whole;
    if (!(whole > 0) || !(x > 0) || x >= 1) { call(ctx, s_update); return; }        /* at the end the share is 1 at either rate */
    const double share = ease(x);
    const float fake = (float)(unease(share / (2 - share)) * whole - dt), after = (float)(fake + dt);
    put(me + TIMER, fake); call(ctx, s_update);
    if (std::fabs(f32(me + TIMER) - after) < 1e-5f || f32(me + TIMER) == fake) put(me + TIMER, f32(me + TIMER) == fake ? was : (float)(was + dt));   /* else the game set it anew */
}

void coin_home_install()
{
    const char* e = getenv("SLY4_COIN_30"); if (e && *e == '0') return;
    for (uint64_t i = 0; i < function_table_count; i++) if (function_table[i].addr == UPDATE) s_update = function_table[i].func;
    if (s_update) ppu_register_function(UPDATE, coin_home_update);
    fprintf(stderr, "[coin] coins at 60 fly to Sly as at 30: %s\n", s_update ? "on" : "function not found");
}

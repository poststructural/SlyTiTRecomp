/* The ships of the hacking game (System Cracker) sway at 60 as at 30.
 *
 * A ship's body and four feet hang on five springs that lag behind when it moves. The ship's update (0x187690, called through a pointer
 * only) moves them by a fixed 1/60 s each frame, so they swing twice as fast at 60. The game steps them with place += speed * h, then
 * speed += (-k * offset - c * speed) / m * h. Two steps of h / 2 with the same k and c would damp more than one step of h, so k and c change
 * too: the two values below are the ones for which two half steps have the same trace and determinant as one whole step.
 * The ship's tilt closes 4% of what is missing each frame; at 60 it is 1 - sqrt(0.96).
 * The lasso of Sly's ship shimmers by a counter that each drawing (0x18D200) raises by a random 0.02 to 0.05; at 60 half of that counts.
 * Only when a frame lasts one vblank (60); at 30, and in a late frame, nothing is touched. SLY4_SHIP_30=0 turns it off. */
#include "ship_sway.h"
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
/* STEP and TILT are constants that only the spring code (0x185D18, called by this update) reads */
constexpr uint32_t DRAW = 0x18D200, WAVE = 0xF649A4;
constexpr uint32_t UPDATE = 0x187690, STEP = 0x185D00, TILT = 0x185D0C, SPRINGS = 0x1C0, SPRING_SIZE = 0x90, STIFFNESS = 0x60, DAMPING = 0x64, MASS = 0x68;
void (*s_update)(ppu_context*), (*s_draw)(ppu_context*);
float f32(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
void put(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); vm_write32(a, v); }

void call(ppu_context* ctx, void (*fn)(ppu_context*))
{
    fn(ctx);
    while (g_trampoline_fn) { const auto tail = g_trampoline_fn; g_trampoline_fn = nullptr; tail(ctx); }
}
void update(ppu_context* ctx)
{
    if (g_frame_vblanks != 1) { call(ctx, s_update); return; }
    const uint32_t ship = (uint32_t)ctx->gpr[3]; const uint32_t step_was = vm_read32(STEP), tilt_was = vm_read32(TILT);
    const double h = f32(STEP), half = h / 2; float k[5], c[5], k60[5], c60[5]; bool ok = true;
    for (int i = 0; i < 5; i++) {
        const uint32_t s = ship + SPRINGS + SPRING_SIZE * i; k[i] = f32(s + STIFFNESS); c[i] = f32(s + DAMPING); const double m = f32(s + MASS);
        const double trace = 2 - c[i] / m * h, det = 1 - c[i] / m * h + k[i] / m * h * h, det60 = std::sqrt(det), trace60 = std::sqrt(trace + 2 * det60);
        c60[i] = (float)((2 - trace60) / half * m); k60[i] = (float)((det60 + 1 - trace60) / (half * half) * m);
        ok = ok && std::isfinite(c60[i]) && std::isfinite(k60[i]);
    }
    if (!ok) { call(ctx, s_update); return; }
    for (int i = 0; i < 5; i++) { put(ship + SPRINGS + SPRING_SIZE * i + STIFFNESS, k60[i]); put(ship + SPRINGS + SPRING_SIZE * i + DAMPING, c60[i]); }
    put(STEP, (float)half); put(TILT, 1 - std::sqrt(1 - f32(TILT)));
    call(ctx, s_update);
    vm_write32(STEP, step_was); vm_write32(TILT, tilt_was);
    for (int i = 0; i < 5; i++) {   /* only what is still ours: the ship may be gone */
        const uint32_t s = ship + SPRINGS + SPRING_SIZE * i;
        if (f32(s + STIFFNESS) == k60[i] && f32(s + DAMPING) == c60[i]) { put(s + STIFFNESS, k[i]); put(s + DAMPING, c[i]); }
    }
}
void draw(ppu_context* ctx)
{
    const float was = f32(WAVE); call(ctx, s_draw); const float now = f32(WAVE);
    if (g_frame_vblanks == 1 && now > was) put(WAVE, was + (now - was) / 2);
}
}

void ship_sway_install()
{
    const char* e = getenv("SLY4_SHIP_30"); if (e && *e == '0') return;
    for (uint64_t i = 0; i < function_table_count; i++)
        if (function_table[i].addr == UPDATE) s_update = function_table[i].func;
        else if (function_table[i].addr == DRAW) s_draw = function_table[i].func;
    if (s_update && s_draw) { ppu_register_function(UPDATE, update); ppu_register_function(DRAW, draw); }
    fprintf(stderr, "[ship] hacking-game ships at 60 sway as at 30: %s\n", s_update && s_draw ? "on" : "function not found");
}

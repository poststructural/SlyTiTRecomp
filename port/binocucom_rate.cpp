/* The Binocucom at 60.
 *
 * The camera system's update (0x491730, called through a pointer only) sets how many vblanks a frame lasts at least (0x10F0E68) every
 * frame: 0, and 2 while the Binocucom (the component of type 0x1A) is up, a 30 fps the PS3 needed. It also sets 2 while the byte 0x10C5A42
 * or the one at 0x10B7A0C asks for it; then the 2 stays. Only with the 60 fps setting; at 30 the port asks for 2 itself.
 *
 * Turning goes by the clock, the zoom does not: the Binocucom's input (0x10D258, called through a pointer only, f1 is the step) multiplies
 * the angle of view by 1 - stick * ZOOM (0.05) each frame. For a shorter step than 30 fps has, ZOOM is as much smaller during the call.
 * SLY4_BINOCUCOM_30=1 leaves the game's own 30. */
#include "binocucom_rate.h"
#include "ppu_recomp.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
extern std::atomic<uint32_t> g_frame_vblanks;           /* main.cpp */

namespace {
constexpr uint32_t UPDATE = 0x491730, INTERVAL = 0x10F0E68, OTHERS[] = {0x10C5A42, 0x10B7A0C}, INPUT = 0x10D258, ZOOM = 0x1035998;
constexpr float STEP_30 = 2 / 59.94f;
void (*s_update)(ppu_context*), (*s_input)(ppu_context*);

void call(ppu_context* ctx, void (*fn)(ppu_context*))
{
    fn(ctx);
    while (g_trampoline_fn) { const auto tail = g_trampoline_fn; g_trampoline_fn = nullptr; tail(ctx); }
}
void update(ppu_context* ctx)
{
    call(ctx, s_update);
    if (g_frame_vblanks == 1 && vm_read32(INTERVAL) && !vm_read8(OTHERS[0]) && !vm_read8(OTHERS[1])) vm_write32(INTERVAL, 0);
}
void input(ppu_context* ctx)
{
    const float step = (float)ctx->fpr[1];
    if (!(step > 0 && step < 0.9f * STEP_30)) { call(ctx, s_input); return; }
    const uint32_t was = vm_read32(ZOOM); float rate; memcpy(&rate, &was, 4);
    rate *= step / STEP_30; uint32_t less; memcpy(&less, &rate, 4);
    vm_write32(ZOOM, less); call(ctx, s_input); vm_write32(ZOOM, was);
}
}

void binocucom_rate_install()
{
    const char* e = getenv("SLY4_BINOCUCOM_30"); if (e && *e == '1') return;
    for (uint64_t i = 0; i < function_table_count; i++)
        if (function_table[i].addr == UPDATE) s_update = function_table[i].func;
        else if (function_table[i].addr == INPUT) s_input = function_table[i].func;
    const bool found = s_update && s_input;     /* both or neither: 60 without the other would zoom twice as fast */
    if (found) { ppu_register_function(UPDATE, update); ppu_register_function(INPUT, input); }
    fprintf(stderr, "[binocucom] follows the 60 fps setting: %s\n", found ? "on" : "function not found");
}

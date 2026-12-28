/* The follow camera turns as fast at 60 as at 30.
 *
 * Each frame the camera's update (0x102BE8, called through a pointer) gives its Havok body the spin it wants, and Havok
 * then damps it by 1 - 7 * step: 0.766 for a step of two vblanks, 0.883 for one. So the same stick turned the camera 12%
 * faster at 60 (measured 119.6 against 106.4 deg/s, docs/high-frame-rate.md). For a shorter step than 30 fps has, the body's
 * damping is raised so that a step keeps the share it keeps at 30. At 30 fps and below nothing changes.
 * SLY4_CAMERA_30=0 leaves the game's own damping. */
#include "camera_step.h"
#include <cstdlib>
#include <cstring>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));

namespace {
constexpr uint32_t STEP = 0x11DE098;                    /* the game clock's step, s */
constexpr uint32_t BODY = 0x18, DAMPING = 0x196;        /* camera -> its body; the body's angular damping, a float's upper half */
constexpr float OWN = 7.0f, STEP_30 = 2 / 59.94f;
void (*s_update)(ppu_context*);
bool s_on;

uint16_t half(float f) { uint32_t v; memcpy(&v, &f, 4); return (uint16_t)((v + 0x8000) >> 16); }
float whole(uint16_t h) { const uint32_t v = (uint32_t)h << 16; float f; memcpy(&f, &v, 4); return f; }
}

void camera_update(ppu_context* ctx)
{
    const uint32_t body = vm_read32((uint32_t)ctx->gpr[3] + BODY), s = vm_read32(STEP);
    float step; memcpy(&step, &s, 4);
    if (s_on && body >= 0x10000 && body < 0xD0000000 && step > 0) {
        const float now = whole(vm_read16(body + DAMPING));
        /* only a damping that is the camera's own, or one written here before */
        if (now >= OWN && now <= 4 * OWN) {
            const uint16_t want = half(step < STEP_30 ? OWN * STEP_30 / step : OWN);
            if (want != vm_read16(body + DAMPING)) vm_write16(body + DAMPING, want);
        }
    }
    s_update(ctx);
}

void camera_step_install()
{
    for (uint64_t i = 0; i < function_table_count; i++)
        if (function_table[i].addr == CAMERA_UPDATE) s_update = function_table[i].func;
    const char* e = getenv("SLY4_CAMERA_30");
    s_on = !(e && *e == '0');
    if (s_update && s_on) ppu_register_function(CAMERA_UPDATE, camera_update);
}

/* A character's jump at 60 goes through the same points as at 30.
 *
 * A character controller's update (0x269860, called through a pointer only) takes gravity off the upward speed once a frame, and Havok
 * then moves the body by that speed for the whole frame. So a launch at speed v is at v * t - g * t^2 / 2 + g * step * t / 2 after t:
 * the last part is half as much at 60, up to 7 cm in Sly's jump. A launch speed higher by g * step / 2 makes up for it:
 * at 30 the same moment would have had a step twice as long, also in slow motion.
 * The second jump's speed is set (0x149F98) after Havok has moved the body, so gravity comes off before it first counts: its last part is
 * minus g * step * t / 2, and the speed has to be lower by the same amount.
 * Only when a frame lasts one vblank (60); at 30, and in a late frame, nothing is touched. SLY4_JUMP_30=0 turns it off.
 * SLY4_JUMP_LOG=1 prints what each controller does in the air. */
#include "jump_step.h"
#include "ppu_recomp.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unordered_map>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
extern std::atomic<uint32_t> g_frame_vblanks;           /* main.cpp */

namespace {
constexpr uint32_t UPDATE = 0x269860, SECOND = 0x149F98, FRAME = 0x11DE094, WORLD_GRAVITY = 0x1057358;
constexpr float STEP_30 = 2 / 59.94f;
void (*s_update)(ppu_context*), (*s_second)(ppu_context*);
std::atomic<uint32_t> s_second_frame{0xFFFFFF00};
bool s_on, s_log;
float f32(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
void put(uint32_t a, float f) { uint32_t v; memcpy(&v, &f, 4); vm_write32(a, v); }
struct Seen { uint32_t state; float sent; };
std::mutex s_lock; std::unordered_map<uint32_t, Seen> s_seen;   /* by controller */

/* The controller: +0x1A0 state in bits 28 to 30 (1 ground, 2 air), bit 23 "launched, no gravity this frame"; +0x250 speed; +0x2A0 speed
 * added in this frame only, which is the launch of a first jump; +0x2B0 the speed given to Havok; +0x20 -> +0x10 the Havok body, place at +0x120. */
void update(ppu_context* ctx)
{
    const uint32_t c = (uint32_t)ctx->gpr[3]; const float step = (float)ctx->fpr[1];
    const uint32_t flags = vm_read32(c + 0x1A0), state = flags >> 28 & 7;
    const float up = f32(c + 0x254), extra = f32(c + 0x2A4), g = -f32(c + 0x294) * f32(WORLD_GRAVITY) * f32(c + 0xC0);
    float before; bool known;
    { std::lock_guard<std::mutex> l(s_lock); const auto i = s_seen.find(c); known = i != s_seen.end(); before = known ? i->second.sent : 0; }
    const char* what = "";
    if (state == 2 && step > 0 && step < 0.9f * STEP_30 && g > 0 && g_frame_vblanks == 1) {
        const float more = g * step / 2;
        if ((flags & 0x00800000) && extra > 1) { what = " launch"; if (s_on) put(c + 0x2A4, extra + more); }
        else if (!(flags & 0x00800000) && known && up > 1 && up - before > 1) {
            const uint32_t ago = vm_read32(FRAME) - s_second_frame.load();
            what = ago <= 1 ? " second jump" : " speed set in the air";
            if (s_on && ago <= 1) put(c + 0x254, up - more);
        }
    }
    s_update(ctx);
    while (g_trampoline_fn) { const auto tail = g_trampoline_fn; g_trampoline_fn = nullptr; tail(ctx); }
    const float sent = f32(c + 0x2B4);
    std::lock_guard<std::mutex> l(s_lock);
    if (s_seen.size() > 1024) s_seen.clear();
    Seen& s = s_seen[c];
    if (s_log && (state != s.state || state >= 2)) {
        const uint32_t rb = vm_read32(c + 0x20), body = rb ? vm_read32(rb + 0x10) : 0;
        float x = 0, y = 0, z = 0; if (body) { x = f32(body + 0x120); y = f32(body + 0x124); z = f32(body + 0x128); }
        fprintf(stderr, "[jump] %u %.4f %08X state %u flags %08X step %.4f g %.2f at %.4f %.4f %.4f up %.4f extra %.4f before %.4f sent %.4f%s\n",
                vm_read32(FRAME), f32(FRAME + 0x10), c, state, flags, step, g, x, y, z, up, extra, before, sent, what);
    }
    s = {state, sent};
}
void second(ppu_context* ctx)
{
    s_second_frame = vm_read32(FRAME);
    s_second(ctx);
}
}

void jump_step_install()
{
    const char* e = getenv("SLY4_JUMP_30"); s_on = !(e && *e == '0');
    e = getenv("SLY4_JUMP_LOG"); s_log = e && *e == '1';
    if (!s_on && !s_log) return;
    for (uint64_t i = 0; i < function_table_count; i++) {
        if (function_table[i].addr == UPDATE) s_update = function_table[i].func;
        if (function_table[i].addr == SECOND) s_second = function_table[i].func;
    }
    if (s_update && s_second) { ppu_register_function(UPDATE, update); ppu_register_function(SECOND, second); }
}

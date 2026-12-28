/* When the game reads the motion sensor, and what it is told then (motion.h).
 * The sensor's last samples come from one function, 0x464288, called in four kinds of scene; the timed-press game's shake is
 * read by another, 0x3D360C. Both are lifted with --hook (docs/HANDOFF.md): func_X is ours, func_X_lifted the game's.
 * SLY4_MOTION_LOG=1 says when a scene starts and ends. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "motion.h"
#include "settings.h"
#include "ppu_recomp.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>

void func_00464288_lifted(ppu_context* ctx);
void func_003D360C_lifted(ppu_context* ctx);

namespace {
std::atomic<ULONGLONG> s_read_at; std::atomic<uint32_t> s_reader;
void reads(uint32_t who) { s_reader = who; s_read_at = GetTickCount64(); }
const char* scene(uint32_t from)
{
    switch (from >> 12) { case 0x1E7: case 0x1E9: return "a safe"; case 0x3B6: case 0x3B7: return "fishing"; case 0x3E7: return "Spark Runner"; case 0x3FC: return "balancing"; case 0x3D3: return "a shake"; default: return "?"; }
}
void sensor(uint32_t port, const CellPadHostPad* pad, uint16_t words[4])
{
    static MotionFeed feed; static bool on; static uint32_t who;
    static const bool log = [] { const char* e = getenv("SLY4_MOTION_LOG"); return e && *e == '1'; }();
    words[0] = words[2] = words[3] = 512; words[1] = 399;
    if (port) return;
    const ULONGLONG now = GetTickCount64(), at = s_read_at; const uint32_t reader = s_reader;
    const bool active = at && now - at < 500;
    if (active && (!on || scene(reader) != scene(who))) { feed.begin(); who = reader; fprintf(stderr, "[motion] %s reads the motion sensor%s\n", scene(reader), pad->has_accel ? "" : " (none here: the right stick tilts)"); }
    if (!active && on && log) fprintf(stderr, "[motion] no longer read\n");
    on = active; if (!on) return;
    const std::string& v = g_settings.value[SET_MOTION]; float a[3];
    feed.acceleration(*pad, v == "off" ? Motion::Off : v == "stick" ? Motion::Stick : Motion::Auto, (reader >> 12) == 0x3D3, now / 1000.0, a);
    for (int i = 0; i < 3; i++) words[i] = MotionFeed::word(a[i]);
    if (log) { static ULONGLONG said; if (now - said > 250) { said = now; fprintf(stderr, "[motion] %u %u %u\n", words[0], words[1], words[2]); } }
}
}
void func_00464288(ppu_context* ctx) { reads((uint32_t)ctx->lr); func_00464288_lifted(ctx); }
void func_003D360C(ppu_context* ctx) { reads(0x3D360C); func_003D360C_lifted(ctx); }
void motion_install() { cellPad_set_motion(sensor); }

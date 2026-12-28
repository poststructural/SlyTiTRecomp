/* Tests: what the particle engine makes, to compare it at 30 and 60.
 * SLY4_PARTICLE_LOG=<file>: rewritten every 5 s, one line per kind of emitter: its settings (life, particles a second, a checksum of all),
 *   then emitter seconds, updates, particles born, died, mean age at death, mean speed at birth, most alive in one emitter, emitters seen.
 * All of it from the engine's own data, around its emitter update 0x5063C0 (this, f1 = step), called through a pointer only:
 *   emitter +4 definition, +8 its time, +0xC its time scale, +0x48 particles; particles +0 +4 ring, +8 next free, +0xC oldest, +0x14 count;
 *   a particle is 0x24 bytes: place, +0xC born at, +0x10 speed. The definition: +4 life, +0x10 particles a second.
 * It only reads; nothing is installed without the setting. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "scene_log.h"
#include "ppu_recomp.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <mutex>
#include <set>

extern "C" void ppu_register_function(uint64_t addr, void (*fn)(ppu_context*));
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);

namespace {
constexpr uint32_t UPDATE = 0x5063C0, SIZE = 0x24;
struct Kind { float life, rate; double seconds, age, speed; unsigned updates, born, died, most; std::set<uint32_t> emitters; };
std::map<uint32_t, Kind> s_kinds; std::map<uint32_t, uint32_t> s_sum; std::mutex s_lock; const char* s_path; void (*s_update)(ppu_context*);
float f32(uint32_t a) { const uint32_t v = vm_read32(a); float f; memcpy(&f, &v, 4); return f; }
bool good(uint32_t a) { return a >= 0x10000 && a < 0xE0000000; }
/* the same in every run: the definition's numbers without its pointers */
uint32_t checksum(uint32_t def)
{
    uint32_t h = 2166136261u; for (uint32_t i = 4; i < 0x58; i += 4) { const uint32_t v = vm_read32(def + i); if (v >= 0x40000000 && v < 0x50000000 && fabsf(f32(def + i)) > 100000.f) continue; h = (h ^ v) * 16777619u; } return h;
}
void write()
{
    FILE* f = fopen(s_path, "w"); if (!f) return;
    fprintf(f, "kind,life,rate,seconds,updates,born,died,age,speed,most,emitters\n");
    for (auto& [k, v] : s_kinds) fprintf(f, "%08X,%.4f,%.3f,%.3f,%u,%u,%u,%.4f,%.4f,%u,%zu\n", k, v.life, v.rate, v.seconds, v.updates, v.born, v.died, v.died ? v.age / v.died : 0, v.born ? v.speed / v.born : 0, v.most, v.emitters.size());
    fclose(f);
}
void update(ppu_context* ctx)
{
    const uint32_t e = (uint32_t)ctx->gpr[3], def = vm_read32(e + 4), p = vm_read32(e + 0x48); const float step = (float)ctx->fpr[1];
    if (!good(def) || !good(p)) { s_update(ctx); while (g_trampoline_fn) { const auto t = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); } return; }
    const uint32_t begin = vm_read32(p), end = vm_read32(p + 4), count = vm_read32(p + 0x14), oldest = vm_read32(p + 0xC); uint32_t next = vm_read32(p + 8);
    const float time = f32(e + 8), scale = f32(e + 0xC), life = f32(def + 4);
    /* which die now: the engine's own test, on the particles that are there before the update */
    float age[256]; uint32_t n = 0; for (uint32_t a = oldest; n < count && n < 256; n++) { age[n] = f32(a + 0xC); a += SIZE; if (a >= end) a = begin; }
    s_update(ctx); while (g_trampoline_fn) { const auto t = g_trampoline_fn; g_trampoline_fn = nullptr; t(ctx); }
    const float after = f32(e + 8); if (!(after > time)) return;       /* not updated: too far away */
    const uint32_t left = vm_read32(p + 0x14), now = vm_read32(p + 8); uint32_t born = 0; double speed = 0;
    for (uint32_t a = next; a != now && born < 4096; born++) { const float x = f32(a + 0x10), y = f32(a + 0x14), z = f32(a + 0x18); speed += sqrt((double)x * x + (double)y * y + (double)z * z); a += SIZE; if (a >= end) a = begin; }
    const uint32_t died = count + born - left;
    std::lock_guard<std::mutex> l(s_lock);
    auto c = s_sum.find(def); if (c == s_sum.end()) c = s_sum.emplace(def, checksum(def)).first;
    Kind& k = s_kinds[c->second]; k.life = life; k.rate = f32(def + 0x10); k.seconds += step * scale; k.updates++; k.born += born; k.speed += speed;
    k.emitters.insert(e); if (left > k.most) k.most = left;
    for (uint32_t i = 0; i < died && i < n; i++) { k.died++; k.age += after - age[i]; }
    static ULONGLONG at; const ULONGLONG t = GetTickCount64(); if (t - at > 5000) { at = t; write(); }
}
}

void particle_log_install()
{
    s_path = getenv("SLY4_PARTICLE_LOG"); if (!s_path || !*s_path) return;
    for (uint64_t i = 0; i < function_table_count; i++) if (function_table[i].addr == UPDATE) s_update = function_table[i].func;
    if (s_update) ppu_register_function(UPDATE, update);
    fprintf(stderr, "[particles] counting: %s\n", s_update ? "on" : "function not found");
}

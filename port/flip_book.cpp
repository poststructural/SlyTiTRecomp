/* The menus' flip-book pieces look at 60 as they do at 30 (flip_book.h has the rule).
 *
 * 0x34E4C8 turns an animated object's pose into the matrices it is drawn with. Two lists are gone through every frame: the world's,
 * with Sly, guards and animals (the call at 0x34F430), and the menus' (0x34F4E8). Only the menus' is touched: a fast arm turns as far
 * in a frame as a flip-book piece does, and holding it would leave it behind the body. The object's Havok pose is at +0xC, or, where the list at
 * +0x5C has exactly one entry, at that entry's +0x1C: skeleton at +0 (piece count at +0x1C), and 0xA58DC8 brings the pose up
 * to date and returns the address of its array, 0x30 bytes a piece. For a step shorter than 30 fps has, the pieces to be held
 * are put into that array for this one call and taken out again, so the game's own animation never sees them. At 30 fps and
 * below nothing changes.
 * Measured on the map's blue flash (docs/high-frame-rate.md). SLY4_FLIP_BOOK_30=0 leaves the game's poses alone;
 * SLY4_FLIP_BOOK_LOG=1 prints what is held.
 * Lifted with --hook 0x34E4C8 (docs/HANDOFF.md): func_0034E4C8 is this one, func_0034E4C8_lifted the game's. */
#include "flip_book.h"
#include "ppu_recomp.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>

void func_0034E4C8_lifted(ppu_context* ctx);
/* runs a tail call the callee left behind, as DRAIN_TRAMPOLINE does in the lifted files */
extern "C" PPU_THREAD_LOCAL void (*g_trampoline_fn)(void*);
static void drain(ppu_context* ctx) { while (g_trampoline_fn) { void (*f)(void*) = g_trampoline_fn; g_trampoline_fn = 0; f(ctx); } }

namespace {
constexpr uint32_t FRAME = 0x11DE094, STEP = 0x11DE098;     /* the game clock's frame number and step, s */
constexpr float STEP_30 = 2 / 59.94f;
constexpr uint32_t MENU = 0x34F4EC;                       /* where the call for the menus' list comes back to */
constexpr uint32_t MOST = 1024;                             /* pieces; more is no skeleton */
bool s_on = true, s_log;
std::mutex s_lock;
std::unordered_map<uint32_t, FlipBook> s_books;             /* by the pose's address */

bool ok(uint32_t p) { return p >= 0x10000 && p < 0xD0000000 && !(p & 3); }
uint32_t at(uint32_t p) { return ok(p) ? vm_read32(p) : 0; }
float f32(uint32_t p) { const uint32_t v = vm_read32(p); float f; memcpy(&f, &v, 4); return f; }
void put(uint32_t p, const PiecePose& s)
{
    const float* f = &s.at[0];
    for (int i = 0; i < 12; i++) { uint32_t v; memcpy(&v, f + i, 4); vm_write32(p + 4 * i, v); }
}
/* the object's pose, by the same steps as the game's function; 0 if it has none */
uint32_t pose_of(uint32_t object)
{
    const uint32_t own = at(object + 0xC), list = at(object + 0x5C);
    if (!own || !ok(list) || vm_read16(list + 8) != 1) return own;
    const uint32_t only = at(at(list));
    return only ? at(only + 0x1C) : 0;
}
}

void func_0034E4C8(ppu_context* ctx)
{
    const uint32_t object = (uint32_t)ctx->gpr[3];
    const float step = f32(STEP);
    const uint32_t pose = s_on && (uint32_t)ctx->lr == MENU && step > 0 && step < 0.75f * STEP_30 && ok(object) ? pose_of(object) : 0;
    const uint32_t n = pose && ok(at(pose)) ? at(at(pose) + 0x1C) : 0;
    if (!n || n > MOST) { func_0034E4C8_lifted(ctx); return; }

    uint64_t keep[13]; memcpy(keep, ctx->gpr, sizeof keep);
    const uint64_t lr = ctx->lr, ctr = ctx->ctr; const auto cr = ctx->cr;
    ctx->gpr[3] = pose; ctx->lr = 0x0034E594;
    func_00A58DC8(ctx); drain(ctx);
    const uint32_t array = at((uint32_t)ctx->gpr[3]);
    memcpy(ctx->gpr, keep, sizeof keep); ctx->lr = lr; ctx->ctr = ctr; ctx->cr = cr;

    std::vector<PiecePose> now; std::vector<uint8_t> hold; size_t held = 0;
    if (ok(array)) {
        now.resize(n);
        for (uint32_t i = 0; i < n; i++) { float* f = &now[i].at[0]; for (int k = 0; k < 12; k++) f[k] = f32(array + 0x30 * i + 4 * k); }
        std::lock_guard<std::mutex> g(s_lock);
        if (s_books.size() > 512) s_books.clear();
        FlipBook& b = s_books[pose]; const uint32_t frame = vm_read32(FRAME);
        held = b.frame(frame, now.data(), n, hold);
        for (uint32_t i = 0; held && i < n; i++) if (hold[i]) {
            if (s_log) {
                const PiecePose &o = b.shown(i), &c = now[i];
                fprintf(stderr, "[flip book] frame %u object %08X (%08X) from %08X piece %u of %u held: %.0f degrees, %.4f away, size %.2f\n", frame, object, at(object),
                        (uint32_t)lr, i, n, FlipBook::turned(o.turn, c.turn), std::hypot(o.at[0] - c.at[0], o.at[1] - c.at[1], o.at[2] - c.at[2]), c.size[0]);
            }
            put(array + 0x30 * i, b.shown(i));
        }
    }
    func_0034E4C8_lifted(ctx);
    for (uint32_t i = 0; held && i < n; i++) if (hold[i]) put(array + 0x30 * i, now[i]);
}

void flip_book_install()
{
    const char* e = getenv("SLY4_FLIP_BOOK_30"); s_on = !(e && *e == '0');
    e = getenv("SLY4_FLIP_BOOK_LOG"); s_log = e && *e == '1';
}

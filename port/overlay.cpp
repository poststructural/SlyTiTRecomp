#include "overlay.h"
#include <atomic>
#include <mutex>

static std::atomic<rsx_overlay_fn> s_layer[OVERLAYS];
static void draw(const rsx_overlay_frame* f, void*) { for (auto& l : s_layer) if (const rsx_overlay_fn fn = l) fn(f, nullptr); }
void overlay_layer(OverlayLayer which, rsx_overlay_fn fn)
{
    static std::mutex m; std::lock_guard<std::mutex> g(m);
    s_layer[which] = fn; bool any = false; for (auto& l : s_layer) any |= l != nullptr;
    rsx_overlay_set(any ? draw : nullptr, nullptr);
}

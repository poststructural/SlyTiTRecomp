#pragma once
/* What the port draws over the finished picture. The engine takes one function (rsx_overlay_set); these share it, in this order. */
#include "rsx_draw_engine.h"
enum OverlayLayer { OVERLAY_ARCHIPELAGO, OVERLAY_FPS, OVERLAYS };
void overlay_layer(OverlayLayer which, rsx_overlay_fn fn);      /* nullptr takes it away; any thread */

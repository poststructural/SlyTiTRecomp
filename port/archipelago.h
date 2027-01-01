#pragma once
/* Archipelago, experimental: pop-up messages and a tracker, from the Sly 4 Client (docs/archipelago.md). Off by default. */
#include "ap_feed.h"
#include <mutex>
#include <string>
void archipelago_mode(const std::string& mode);     /* Archipelago/mode: off, all, mine or tracker; counts at once */
bool archipelago_on();
/* the tracker, opened from the pause menu (menus.cpp) */
void archipelago_tracker(bool open);
bool archipelago_tracker_open();
void archipelago_turn(int pages);                   /* to the next page or the one before */

/* for ap_view.cpp */
struct rsx_overlay_frame;
void ap_view_draw(const rsx_overlay_frame* f, void*);
std::mutex& ap_lock();
ApFeed& ap_feed();                                  /* only under the lock */
int ap_turned();                                    /* pages turned since the tracker opened */

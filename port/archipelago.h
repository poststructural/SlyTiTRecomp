#pragma once
/* Archipelago, experimental: pop-up messages and a tracker, from the Sly 4 Client (docs/archipelago.md). Off by default. */
#include "ap_feed.h"
#include <cstdint>
#include <mutex>
#include <string>
void archipelago_mode(const std::string& mode);     /* Archipelago/mode: off, all, mine or tracker; counts at once */
bool archipelago_on();
bool archipelago_connected();                       /* either client is there: the tracker has something to show */
/* the tracker, opened from the pause menu (menus.cpp) */
void archipelago_tracker(bool open);
bool archipelago_tracker_open();
void archipelago_turn(int pages);                   /* to the next page or the one before */

/* The game's own connection (ap_link.cpp), in place of the separate Sly 4 Client, and the page where it is typed in (ap_page.cpp). */
struct ApLogin;
void ap_link_start(const std::string& folder);      /* where the login and the lists of names are kept; connects again if it was connected last time */
void ap_link_connect(const ApLogin& l);
void ap_link_leave();
bool ap_link_wanted();                              /* connected, or trying to be */
bool ap_link_in();                                  /* in the room */
ApLogin ap_link_login();
void ap_link_rival(bool there);                     /* the separate client has come to the pipe meanwhile, or gone */
void archipelago_page(bool open);
bool archipelago_page_open();
void ap_page_window(void* window);                  /* on the thread that owns the window: letters go to the page while it is open */
void ap_page_pad(uint32_t buttons);                 /* the controller's buttons, CELL_PAD_CTRL_* */
struct ApForm; ApForm ap_page_form();
std::string ap_page_note();                         /* the line under the fields */

/* for ap_view.cpp */
struct rsx_overlay_frame;
void ap_view_draw(const rsx_overlay_frame* f, void*);
std::mutex& ap_lock();
ApFeed& ap_feed();                                  /* only under the lock */
int ap_turned();                                    /* pages turned since the tracker opened */

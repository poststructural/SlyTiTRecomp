#pragma once
/* The port's items in the game's menus: Options > PC, and Quit Game in the title and pause menus (docs/menus.md). */
void menus_install();           /* once the lifted functions are registered */
void menus_frame_poll();        /* on the thread that owns the window */
bool menus_closing();          /* the window's X was used, and a save is still being written */
void menus_start();             /* before the window: the monitor, the counter, and closing it */

#pragma once
void sly4_diag_install(void);   /* crash report; call first in main */
void sly4_diag_standing(bool on);   /* the game stands still on purpose: no pictures is no fault */
void sly4_diag_start(void);     /* heartbeat, and thread dumps at SLY4_DUMP_AT */

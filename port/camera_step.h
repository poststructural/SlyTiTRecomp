#pragma once
/* The follow camera turns as fast at 60 as at 30 (camera_step.cpp). */
#include "ppu_recomp.h"
constexpr uint32_t CAMERA_UPDATE = 0x102BE8;
void camera_update(ppu_context* ctx);     /* takes the place of the game's function there */
void camera_step_install();

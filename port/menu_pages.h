#pragma once
/* The items and pages the port adds to the game's menu files (docs/menus.md), as copies of the player's own menu nodes. */
#include <cstdint>
#include "settings.h"

constexpr uint32_t MENU_ROOM = 0x7000;      /* bytes the additions may take in one file */

struct MenuRow { SettingId id; const char *name, *text; };
constexpr int MENU_COUNT = 12;               /* General/console is for the file and the command line only */
constexpr MenuRow MENU_ROWS[MENU_COUNT] = {   /* in the order of the page */
    {SET_FPS, "PcFps", "Frame Rate"}, {SET_MODE, "PcMode", "Window Mode"}, {SET_MONITOR, "PcMonitor", "Monitor"},
    {SET_WINDOW_SIZE, "PcWindowSize", "Window Size"}, {SET_VSYNC, "PcVsync", "V-Sync"}, {SET_SCALE, "PcScale", "Internal Resolution"}, {SET_ANTIALIASING, "PcSmoothing", "Edge Smoothing"},
    {SET_SOFT_SHADOWS, "PcSoftShadows", "Soft Shadows"}, {SET_FPS_COUNTER, "PcFpsCounter", "FPS Counter"},
    {SET_SKIP_LOGOS, "PcSkipLogos", "Skip Logos"}, {SET_BACKGROUND, "PcBackground", "In Background"},
    {SET_ARCHIPELAGO, "PcArchipelago", "Archipelago"},
};
/* The Controls page: which device, which part of the controller, then up to six actions (menus.cpp says which). */
constexpr int KEY_ROWS = 6;
constexpr const char* KEY_ROW_NAMES[KEY_ROWS] = {"PcKey1", "PcKey2", "PcKey3", "PcKey4", "PcKey5", "PcKey6"};
/* Whether the path is one of the three menu files. */
bool menu_file(const char* path);
/* `tracker`: the pause menu gets the item that opens Archipelago's tracker. `data` holds the file's `n` bytes and has MENU_ROOM more. False, and the file as it was, when it is not laid out as expected. */
bool menu_add(const char* path, uint8_t* data, uint32_t n, const bool fixed[SETTINGS], bool tracker);

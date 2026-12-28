#pragma once
/* Keyboard and mouse as the controller of player 1: what is held and moved in, the pad out. No Windows calls, so
 * port/tests/keys_test.cpp can check it. Which key does what: bindings.h. */
#include "bindings.h"
#include <cmath>
#include <cstdint>
#include <mutex>

/* The camera takes a speed, the mouse gives a distance: its speed over the last moments is the tilt. */
struct MouseStick {
    double vx = 0, vy = 0;                   /* counts a second, smoothed */
    void move(int dx, int dy, double seconds)
    {
        if (seconds <= 0) return;
        const double keep = std::exp(-seconds / 0.04);
        vx = vx * keep + dx / seconds * (1 - keep);
        vy = vy * keep + dy / seconds * (1 - keep);
    }
    void tilt(uint8_t& x, uint8_t& y) const
    {
        const double v = std::sqrt(vx * vx + vy * vy);
        if (v < 15) return;                  /* at rest */
        const double t = v >= 1500 ? 127 : 38 + 89 * v / 1500;      /* starts past the game's dead zone */
        x = (uint8_t)std::lround(128 + vx / v * t); y = (uint8_t)std::lround(128 + vy / v * t);
    }
};
inline bool mouse_key(int vk) { return (vk >= 1 && vk <= 6 && vk != 3) || vk >= VK_WHEEL_UP; }

/* What the keys with a fixed meaning in the menus mean, from the moment each went down (Latch::as by its place here). */
constexpr int FIXED_KEYS[] = {0x26, 0x28, 0x25, 0x27, 0x0D, 0x1B};

/* held(an index of KEY_NAMES); `mouse` whether the mouse's buttons count (the cursor is held by the window). */
template <class Held> bool keys_to_pad(const Bindings& b, Held held, bool mouse, const MouseStick& look, CellPadHostInput& out, Where where, Latch& latch)
{
    bool used = false, taken[6] = {};
    for (int f = 0; f < 6; f++) {
        int i = 0; while (KEY_NAMES[i].vk != FIXED_KEYS[f]) i++;
        const bool h = held(i);
        if (h && !latch.down[f]) latch.as[f] = fixed_key(FIXED_KEYS[f], where);
        latch.down[f] = h; if (!h) latch.as[f] = 0;
        if (latch.as[f]) { taken[f] = true; out.buttons |= latch.as[f]; used = true; }
    }
    auto on = [&](int action) {
        for (int i : b.in[KEYBOARD][action]) {
            const int vk = KEY_NAMES[i].vk; bool no = mouse_key(vk) && !mouse;
            for (int f = 0; f < 6; f++) no |= taken[f] && vk == FIXED_KEYS[f];
            if (!no && held(i)) return true;
        }
        return false;
    };
    for (int a = 0; a < ACTIONS; a++) if (ACTION[a].button && on(a)) { out.buttons |= ACTION[a].button; used = true; }
    auto axis = [&](int less, int more) { return (on(more) ? 1 : 0) - (on(less) ? 1 : 0); };
    const int x = axis(A_LS_LEFT, A_LS_RIGHT), y = axis(A_LS_UP, A_LS_DOWN), cx = axis(A_RS_LEFT, A_RS_RIGHT), cy = axis(A_RS_UP, A_RS_DOWN);
    /* The game moves nobody below about half a push: 0 m/s at .50, 1.6 at .55, 2.9 at .71, 6 at a full one. */
    const int full = (x || y) && on(A_WALK) ? 90 : 127, slant = full * 181 / 256;
    if (x || y) { out.lx = (uint8_t)(128 + x * (y ? slant : full)); out.ly = (uint8_t)(128 + y * (x ? slant : full)); used = true; }
    if (cx || cy) { out.rx = (uint8_t)(128 + cx * (cy ? 90 : 127)); out.ry = (uint8_t)(128 + cy * (cx ? 90 : 127)); used = true; }
    else if (mouse) { look.tilt(out.rx, out.ry); used |= out.rx != 128 || out.ry != 128; }
    if (out.buttons & CELL_PAD_CTRL_L2) out.l2 = 255;
    if (out.buttons & CELL_PAD_CTRL_R2) out.r2 = 255;
    return used;
}

/* For the menus (keys.cpp). */
void keys_where(Where w);
void bind_listen(Device d);                  /* wait for the next key or button of this device; the game gets nothing meanwhile */
void bind_stop();
int bind_heard(bool* cancelled);             /* the input, or -1; cancelled: circle or Escape on the other device */
int controller_kind();                       /* CELL_PAD_HOST_*, of the last controller seen */
std::string key_shown(int input);            /* the name on this keyboard: a French one shows A for the place of Q */
std::mutex& bindings_lock();                 /* around every change of g_bindings */
void keys_apply();                           /* the dead zone, after a change */

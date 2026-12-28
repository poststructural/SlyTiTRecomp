#pragma once
/* The PS3 controller's motion sensor, for the five places that read it (docs/input.md): the real one of a PS4 or PS5 controller,
 * and the right stick as a tilt. No Windows calls, so port/tests/motion_test.cpp can check it. */
#include "cellPad.h"
#include <cmath>
#include <cstdint>

enum class Motion { Off, Stick, Auto };

struct MotionFeed {
    /* the controller's own angle when the scene began counts as level: nobody holds it flat */
    bool level_wanted = true; float roll0 = 0, pitch0 = 0;
    static constexpr int PAST = 32; struct Past { double t = -1; float x = 0, y = 0; } past[PAST]; unsigned at = 0;
    double shake_until = -1; float shake_way = 1;
    static constexpr float G = 9.80665f, FULL = 0.785398f;       /* a full stick is a tilt of 45 degrees */
    static float limit(float v, float most) { return v > most ? most : v < -most ? -most : v; }

    void begin() { level_wanted = true; roll0 = pitch0 = 0; shake_until = -1; }
    /* SDL's axes in m/s^2; `now` in seconds; `shaking`: the scene waits for a shake, not a tilt */
    void acceleration(const CellPadHostPad& pad, Motion mode, bool shaking, double now, float out[3])
    {
        out[0] = out[2] = 0; out[1] = G;
        if (mode == Motion::Off) return;
        float x = (pad.rx - 128) / 127.f, y = (pad.ry - 128) / 127.f, push = std::sqrt(x * x + y * y);
        if (push > 1) { x /= push; y /= push; push = 1; }
        /* a quick push of the stick is a shake: outwards, more than half its way within a tenth of a second */
        past[at++ % PAST] = {now, x, y};
        if (push > 0.6f) for (const Past& p : past) if (now - p.t >= 0 && now - p.t <= 0.1 && now >= shake_until + 0.05 && std::hypot(x - p.x, y - p.y) > 0.6f) { shake_until = now + 0.15; shake_way = x < p.x || (x == p.x && y < p.y) ? -1.f : 1.f; break; }
        if (shaking && now < shake_until) { out[0] = shake_way * 3.5f * G; return; }
        if (push > 0.12f) {
            const float angle = FULL * (push - 0.12f) / 0.88f, s = std::sin(angle) / push;
            out[0] = -x * s * G; out[2] = -y * s * G; out[1] = std::cos(angle) * G; return;
        }
        if (mode != Motion::Auto || !pad.has_accel) return;
        const float ax = pad.accel[0], ay = pad.accel[1], az = pad.accel[2], size = std::sqrt(ax * ax + ay * ay + az * az);
        if (size < 0.5f) return;                                 /* falling, or no reading */
        float roll = std::asin(limit(ax / size, 1)), pitch = std::atan2(az, ay);
        if (level_wanted && size > 0.8f * G && size < 1.2f * G) { level_wanted = false; roll0 = limit(roll, 0.35f); pitch0 = limit(pitch, 0.9f); }
        roll -= roll0; pitch -= pitch0;
        out[0] = std::sin(roll) * size; out[1] = std::cos(roll) * std::cos(pitch) * size; out[2] = std::cos(roll) * std::sin(pitch) * size;
    }
    /* as a DualShock 3 says it: 512 the middle, 113 a g, the other way round */
    static uint16_t word(float a) { const float v = 512 - a * (113 / G); return (uint16_t)(v < 0 ? 0 : v > 1023 ? 1023 : v + .5f); }
};
void motion_install();

#include "pad_log.h"
#include "bindings.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
std::vector<std::string> PadFirsts::look(const CellPadHostPad& p)
{
    std::vector<std::string> v; char t[128];
    if (const unsigned now = p.buttons & ~pressed & 0xFFFF)
        for (int i = 0; i < 16; i++) if (now >> i & 1) { pressed |= 1u << i; v.push_back(std::string("first press of ") + PAD_NAMES[i]); }
    auto off = [](int x, int y) { return abs(x - 128) > 40 || abs(y - 128) > 40; };
    if (!left && off(p.lx, p.ly)) { left = true; snprintf(t, sizeof t, "left stick moves (%d %d)", p.lx - 128, p.ly - 128); v.push_back(t); }
    if (!right && off(p.rx, p.ry)) { right = true; snprintf(t, sizeof t, "right stick moves (%d %d)", p.rx - 128, p.ry - 128); v.push_back(t); }
    if (p.has_accel && !moved) {
        constexpr float G = 9.80665f; const float x = p.accel[0] / G, y = p.accel[1] / G, z = p.accel[2] / G;
        if (!read) { read = true; rest[0] = x; rest[1] = y; rest[2] = z; snprintf(t, sizeof t, "motion sensor's first reading %.2f %.2f %.2f g", x, y, z); v.push_back(t); }
        else if (std::fabs(x - rest[0]) > .3f || std::fabs(y - rest[1]) > .3f || std::fabs(z - rest[2]) > .3f) { moved = true; snprintf(t, sizeof t, "motion sensor moves %.2f %.2f %.2f g", x, y, z); v.push_back(t); }
    }
    return v;
}

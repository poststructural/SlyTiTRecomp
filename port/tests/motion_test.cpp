/* port/motion.h: the stick and a real sensor as the DualShock 3's words (build_keys_test.bat). */
#include "../motion.h"
#include <cstdio>
#include <cstdlib>
static int fails; static void check(bool ok, const char* what) { printf("[%s] %s\n", ok ? "PASS" : "FAIL", what); fails += !ok; }
static CellPadHostPad P(int rx, int ry) { CellPadHostPad p{}; p.lx = p.ly = 128; p.rx = rx; p.ry = ry; return p; }
static CellPadHostPad S(float x, float y, float z) { CellPadHostPad p = P(128, 128); p.has_accel = 1; p.accel[0] = x * 9.80665f; p.accel[1] = y * 9.80665f; p.accel[2] = z * 9.80665f; return p; }
struct W { int x, y, z; }; static MotionFeed F; static double T = 1;
static W at(const CellPadHostPad& p, Motion m = Motion::Auto, bool shaking = false) { float a[3]; F.acceleration(p, m, shaking, T += 0.004, a); return {F.word(a[0]), F.word(a[1]), F.word(a[2])}; }
static bool is(W w, int x, int y, int z, int by = 1) { const bool ok = abs(w.x - x) <= by && abs(w.y - y) <= by && abs(w.z - z) <= by; if (!ok) printf("       %d %d %d, not %d %d %d\n", w.x, w.y, w.z, x, y, z); return ok; }
static W slowly(int rx, int ry, Motion m = Motion::Auto) { W w{}; for (int i = 0; i <= 200; i++) w = at(P(128 + (rx - 128) * i / 200, 128 + (ry - 128) * i / 200), m); return w; }
static float g3(const CellPadHostPad& p) { const W w = at(p, Motion::Auto, true); return std::sqrt((w.x - 512.f) * (w.x - 512.f) + (w.y - 512.f) * (w.y - 512.f) + (w.z - 512.f) * (w.z - 512.f)) / 113; }
int main()
{
    check(is(at(P(128, 128)), 512, 399, 512), "at rest");
    check(is(slowly(255, 128), 592, 432, 512, 2) && is(slowly(1, 128), 432, 432, 512, 2), "the stick to the right and left: 45 degrees about one axis");
    check(is(slowly(128, 1), 512, 432, 432, 2) && is(slowly(128, 255), 512, 432, 592, 2), "forwards and back: about the other");
    check(is(at(P(138, 128)), 512, 399, 512), "a stick just off its middle: level");
    check(is(slowly(255, 128, Motion::Off), 512, 399, 512), "off: a controller lying still");
    /* the words from the sensor, 30 degrees each way */
    F.begin(); at(S(0, 1, 0)); check(is(at(S(-.5f, .866f, 0)), 568, 414, 512) && is(at(S(.5f, .866f, 0)), 456, 414, 512), "sensor: rolled");
    check(is(at(S(0, .866f, .5f)), 512, 414, 456) && is(at(S(0, .866f, -.5f)), 512, 414, 568), "sensor: pitched");
    F.begin(); at(S(0, .819f, .574f)); check(is(at(S(0, .819f, .574f)), 512, 399, 512, 2), "held at 35 degrees when the scene begins: that is level");
    check(is(at(S(0, .423f, .906f)), 512, 414, 456, 2), "and 30 more is 30");
    F.begin(); at(S(.9f, .1f, .42f)); W w = at(S(0, 1, 0)); check(abs(w.x - 512) < 45, "begun on its side: level is never far off, so the scene stays playable");
    F.begin(); at(S(0, 1, 0)); check(is(at(S(-.5f, .866f, 0), Motion::Stick), 512, 399, 512), "stick: the sensor is left out");
    CellPadHostPad both = S(-.5f, .866f, 0); both.rx = 1; for (int i = 0; i < 60; i++) w = at(both); check(w.x < 440, "the stick wins over the sensor");
    /* shakes: the game asks for more than 2.3 g */
    F.begin(); for (int i = 0; i < 60; i++) at(P(128, 128)); float most = 0; for (int i = 0; i < 30; i++) most = std::fmax(most, g3(P(255, 128))); check(most > 3, "a flick of the stick: a shake");
    for (int i = 0; i < 60; i++) most = g3(P(255, 128)); check(most < 1.1f, "held there: only one"); for (int i = 0; i < 30; i++) most = std::fmax(most, g3(P(1, 128))); check(most > 3, "from side to side: another");
    F.begin(); T += 1; for (int i = 0; i < 60; i++) at(P(128, 128)); most = 0; for (int i = 0; i <= 200; i++) most = std::fmax(most, g3(P(128 + 127 * i / 200, 128))); check(most < 1.1f, "a slow push is none");
    F.begin(); at(S(0, 1, 0)); check(g3(S(2.5f, 1.5f, 1)) > 2.9f, "a real shake keeps its strength"); most = g3(S(0, 0, 0)); check(most < 1.1f, "no reading: level");
    printf("%d failed\n", fails); return fails != 0;
}

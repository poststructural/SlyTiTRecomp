/* flip_book_test: the rule of port/flip_book.h on the turns measured on the map's blue flash (work/tmp/bone_1.csv). */
#include "../flip_book.h"
#include <cstdio>
static int bad, good;
static void check(bool ok, const char* what) { ok ? good++ : bad++; printf("%s  %s\n", ok ? "pass" : "FAIL", what); }
static PiecePose turn(float deg) { PiecePose p{}; p.turn[0] = std::sin(deg / 114.59156f); p.turn[3] = std::cos(deg / 114.59156f); return p; }
static float run(FlipBook& b, uint32_t frame, float deg, size_t* held = nullptr)      /* the turn shown, in degrees from 0 */
{
    std::vector<uint8_t> h; const PiecePose p = turn(deg); const size_t n = b.frame(frame, &p, 1, h);
    if (held) *held = n;
    const float zero[4] = {0, 0, 0, 1}; return FlipBook::turned(zero, h[0] ? b.shown(0).turn : p.turn);
}
static bool near_(float a, float b) { return std::fabs(a - b) < 0.5f; }
int main()
{
    { FlipBook b; const float in[] = {180, 180, 90, 0, 90, 180, 180}, out[] = {180, 180, 180, 0, 0, 180, 180}; bool ok = true;
      for (int i = 0; i < 7; i++) ok &= near_(run(b, 10 + i, in[i]), out[i]);
      check(ok, "away, facing for one key, away: the halfway frames keep the key before"); }
    { FlipBook b; bool ok = true; for (int i = 0; i < 40; i++) { size_t h; run(b, i, i * 20.0f, &h); ok &= !h; }
      check(ok, "a tab folding 20 degrees a frame is left alone"); }
    { FlipBook b; bool ok = true; for (int i = 0; i < 40; i++) { size_t h; run(b, i, i * 59.0f, &h); ok &= !h; }
      check(ok, "59 degrees a frame is left alone"); }
    { FlipBook b; size_t h; run(b, 1, 180); run(b, 2, 90, &h); const bool a = h == 1; run(b, 3, 90, &h);
      check(a && !h, "never held twice in a row"); }
    { FlipBook b; size_t h; run(b, 1, 180); run(b, 5, 0, &h); check(!h, "after a gap the new pose is taken as it is"); }
    { FlipBook b; size_t h, k; run(b, 1, 180); const float x = run(b, 2, 90, &h), y = run(b, 2, 90, &k);
      check(h == 1 && k == 1 && x == y, "asked twice in one frame: the same answer"); }
    { FlipBook b; std::vector<uint8_t> h; PiecePose p[2] = {turn(180), turn(0)}; b.frame(1, p, 2, h); p[0] = turn(90); p[1] = turn(5);
      const size_t n = b.frame(2, p, 2, h); check(n == 1 && h[0] && !h[1], "only the piece that jumps is held"); }
    { FlipBook b; std::vector<uint8_t> h; PiecePose p[3] = {turn(180), turn(0), turn(0)}; b.frame(1, p, 2, h); p[0] = turn(90);
      check(b.frame(2, p, 3, h) == 0, "another skeleton at the same address starts afresh"); }
    { const PiecePose a = turn(30); PiecePose b = a; for (float& f : b.turn) f = -f; const float z[4] = {};
      check(FlipBook::turned(a.turn, b.turn) < 0.1f && FlipBook::turned(z, a.turn) == 0, "q and -q are the same turn; no turn for zeros"); }
    printf("%d passed, %d failed\n", good, bad); return bad != 0;
}

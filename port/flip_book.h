#pragma once
/* The menus' flip-book pieces at 60 (flip_book.cpp). */
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

/* A piece's pose as the game keeps it: position, rotation (x y z w), size. */
struct PiecePose { float at[4], turn[4], size[4]; };

/* A menu animation has a key every 1/30 s. Some pieces are flip-book pictures: they face away, face the player for one key and
 * face away again. At 30 only the keys are seen. At 60 every second frame falls halfway between two keys, where such a piece
 * stands edge-on and vanishes. A turn that would pass CUT degrees in one frame at 30 is a cut, no movement: the frame in
 * between keeps the last pose shown. No pose is kept for two frames in a row. */
class FlipBook {
public:
    static constexpr float CUT = 120.0f;
    /* now: this frame's poses; hold[i] is set where shown(i) is to be drawn instead. Returns how many. */
    size_t frame(uint32_t number, const PiecePose* now, size_t n, std::vector<uint8_t>& hold)
    {
        if (started && number == last && shown_.size() == n) { hold = held; return count; }      /* asked again in the same frame */
        const bool follows = started && number == last + 1 && shown_.size() == n;
        if (!follows) { shown_.assign(now, now + n); held.assign(n, 0); count = 0; }
        else {
            count = 0;
            for (size_t i = 0; i < n; i++) {
                const bool keep = !held[i] && turned(shown_[i].turn, now[i].turn) > CUT / 2;
                held[i] = keep; count += keep;
                if (!keep) shown_[i] = now[i];
            }
        }
        started = true; last = number; hold = held;
        return count;
    }
    const PiecePose& shown(size_t i) const { return shown_[i]; }
    static float turned(const float* a, const float* b)      /* degrees between two rotations */
    {
        float d = 0, l = 0, m = 0;
        for (int i = 0; i < 4; i++) { d += a[i] * b[i]; l += a[i] * a[i]; m += b[i] * b[i]; }
        if (!(l > 0) || !(m > 0)) return 0;
        d = std::fabs(d) / std::sqrt(l * m);
        return d >= 1 ? 0 : 2 * std::acos(d) * 57.29578f;
    }
private:
    std::vector<PiecePose> shown_;
    std::vector<uint8_t> held;
    size_t count = 0; uint32_t last = 0; bool started = false;
};

void flip_book_install();

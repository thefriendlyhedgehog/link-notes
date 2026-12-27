// Decides when the GPS panel has to be drawn again: Tesla keeps the last frame's pixels, so a
// panel that would look the same can stay as it is.
#pragma once
#include <cmath>
#include <cstdint>
#include <string>

struct Panel {
    std::string name, across, height, extra, hint;
    float turn = 0;                    // the arrow's angle
    bool arrow = false;                // false: only `name`, as a message
    uint16_t back = 0, text = 0, small = 0, accent = 0; // colours as drawn, with any fade in them

    bool looksLike(const Panel &o) const {
        // A turn under 0.003 rad moves the arrow's tip by less than a sixth of a pixel.
        return arrow == o.arrow && back == o.back && text == o.text && small == o.small && accent == o.accent &&
               std::fabs(std::remainder(turn - o.turn, 2.f * 3.14159265f)) < 0.003f && name == o.name &&
               across == o.across && height == o.height && extra == o.extra && hint == o.hint;
    }
};

class Repaint {
public:
    static constexpr uint64_t Refresh = 1'000'000'000ULL; // drawn at least this often
    static constexpr uint64_t Gap = 250'000'000ULL;       // no frames for this long: the overlay may have been cleared

    // covered: something else (a notification) is drawn over the panel now.
    bool due(const Panel &next, uint64_t now, bool covered) {
        const bool keep = m_drawn && !covered && !m_covered && now - m_seen < Gap && now - m_drawn < Refresh && next.looksLike(m_last);
        m_seen = now;
        m_covered = covered;
        if (keep) return false;
        m_drawn = now;
        m_last = next;
        return true;
    }

private:
    Panel m_last; // as drawn, so slow turns add up until they show
    uint64_t m_drawn = 0, m_seen = 0;
    bool m_covered = false;
};

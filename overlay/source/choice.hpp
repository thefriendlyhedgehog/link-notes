// The choices shared with the phone app, see LnChoicePacket. No console code here, so tests/ runs it on a PC.
#pragma once
#include <cstring>

#include "quests.hpp"

namespace choice {

// The player's choices as the overlay keeps them.
struct Choices {
    uint32_t goal = 0, only = 0, kinds = LN_CHOICE_KINDS;
    std::vector<uint64_t> skips;
    bool operator==(const Choices &) const = default;
};

// Numbers the changes, so that the newest one counts on both sides.
class Shared {
public:
    uint32_t rev() const { return m_rev; }
    void start(const Choices &now, uint32_t rev) { m_last = now, m_rev = rev; }

    // Call after anything was saved. True when a shared choice changed: it has a new number then.
    bool note(const Choices &now) {
        if (now == m_last) return false;
        m_last = now;
        m_rev += m_rev % 2 ? 2 : 1; // odd: from the overlay
        return true;
    }

    enum Answer { Same, Take, Send };
    // What to do with the bridge's copy. Take: `out` has the newer choices.
    Answer look(const LnChoicePacket &p, Choices &out) {
        if (p.rev == m_rev) return Same;
        if (p.rev < m_rev) return Send;
        out = {p.goal, p.only, p.kinds, {}};
        for (uint32_t i = 0; i < p.count; i++) out.skips.push_back(uint64_t(p.skip[i][0]) << 32 | p.skip[i][1]);
        start(out, p.rev);
        return Take;
    }

    // Fills in what the bridge gets; returns the size.
    size_t pack(LnChoicePacket &p, uint32_t cookie) const {
        p = {};
        p.magic = LN_CHOICE_MAGIC;
        p.cookie = cookie;
        p.rev = m_rev;
        p.goal = m_last.goal;
        p.only = m_last.only;
        p.kinds = m_last.kinds;
        for (uint64_t key : m_last.skips) {
            if (p.count == LN_MAX_SKIPS) break;
            p.skip[p.count][0] = uint32_t(key >> 32);
            p.skip[p.count++][1] = uint32_t(key);
        }
        return LN_CHOICE_SIZE(p.count);
    }

private:
    Choices m_last;
    uint32_t m_rev = 0;
};

} // namespace choice

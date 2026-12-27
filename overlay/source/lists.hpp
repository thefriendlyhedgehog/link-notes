// Whether the bridge was built from the same lists as this overlay. No console code here, so tests/ runs it on a PC.
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstring>

#include "overlay_link.h"

namespace lists {

enum List { Chests, Quests, Koroks, Count };

class Match {
public:
    void init(uint32_t chests, uint32_t quests, uint32_t koroks) { m_want[Chests] = chests, m_want[Quests] = quests, m_want[Koroks] = koroks; }

    // Any packet from the bridge: the running game's reports say which lists it has.
    void packet(const void *data, size_t size) {
        uint32_t head[2]; // magic, list
        if (size < sizeof(head)) return;
        std::memcpy(head, data, sizeof(head));
        const int list = head[0] == LN_LIVE_MAGIC ? Chests : head[0] == LN_QUEST_MAGIC ? Quests : head[0] == LN_KOROK_MAGIC ? Koroks : -1;
        if (list < 0) return;
        m_heard = true;
        m_other[list] = head[1] != m_want[list];
    }

    // The file written after a save. It can be from a bridge that was replaced since.
    void file(const LnStateHeader &h) {
        if (h.magic == LN_STATE_MAGIC) m_oldFile = h.version != LN_STATE_VERSION || h.quest_table_id != m_want[Quests] || h.korok_table_id != m_want[Koroks];
    }

    // The bridge that runs now has another list.
    bool differs() const { return m_other[Chests] || m_other[Quests] || m_other[Koroks]; }

    // What to do when nothing is known about the save, or about its quests or koroks.
    const char *advice() const {
        return differs() ? "Needs the matching bridge" : m_oldFile && !m_heard ? "Save once or update bridge" : "Save your game once to start";
    }

private:
    uint32_t m_want[Count] = {};
    bool m_other[Count] = {};
    bool m_heard = false, m_oldFile = false;
};

} // namespace lists

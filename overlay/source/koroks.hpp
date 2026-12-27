// Where the koroks are and which ones were found. No console code here, so tests/ runs it on a PC.
#pragma once
#include "chests.hpp"

namespace koroks {

using chests::Vec3;

struct Korok { float x, y, z; uint32_t flag, layer; };
struct FileHeader { char magic[4]; uint16_t hidden, friends; };
static_assert(sizeof(Korok) == 20 && sizeof(FileHeader) == 8);

// The table packed by tools/build_koroks.py: hidden koroks, then the ones who want to reach a friend.
class Table {
public:
    bool load(const uint8_t *data, size_t size) {
        FileHeader h;
        if (size < sizeof(h)) return false;
        std::memcpy(&h, data, sizeof(h));
        const size_t n = size_t(h.hidden) + h.friends;
        if (std::memcmp(h.magic, "LNKR", 4) || n > LN_MAX_KOROKS || size < sizeof(h) + n * sizeof(Korok)) return false;
        all.resize(n);
        std::memcpy(all.data(), data + sizeof(h), n * sizeof(Korok));
        hidden = h.hidden;
        id = LN_FNV_START;
        for (const Korok &k : all) {
            if (k.layer > LnLayer_Depths) return false;
            id = ln_fnv(id, &k.flag, 4);
        }
        return true;
    }
    const char *name(size_t i) const { return i < hidden ? "Korok Seed" : "Korok Friends"; }

    std::vector<Korok> all;
    size_t hidden = 0;
    uint32_t id = 0;
};

// Found koroks: from the last save, kept current by the bridge's live reports.
struct State {
    std::vector<uint32_t> found; // one bit each; empty = nothing known

    // The bits at the end of the bridge's state file, already checked by chests::State::load.
    bool load(const Table &t, const chests::State &s) {
        found.clear();
        if (s.head.korok_table_id != t.id || s.head.korok_count != t.all.size()) return false;
        found = s.koroks;
        return true;
    }
    // Returns how many were found since; `changed` also tells of an older save.
    size_t apply(const Table &t, const LnKorokPacket &p, bool &changed) {
        changed = false;
        if (p.magic != LN_KOROK_MAGIC || p.table_id != t.id) return 0;
        size_t fresh = 0;
        for (size_t i = 0; i < found.size(); i++) {
            for (uint32_t more = p.found[i] & ~found[i]; more; more &= more - 1) fresh++;
            changed |= found[i] != p.found[i];
            found[i] = p.found[i];
        }
        return fresh;
    }
    bool isFound(size_t i) const { return i / 32 < found.size() && found[i / 32] >> (i % 32) & 1; }

    std::vector<uint16_t> left(const Table &t) const {
        std::vector<uint16_t> out;
        for (size_t i = 0; !found.empty() && i < t.all.size(); i++)
            if (!isFound(i)) out.push_back(uint16_t(i));
        return out;
    }
};

inline float distance(const Vec3 &from, const Korok &k) { return chests::distance(from, Vec3{k.x, k.y, k.z}); }

struct Hit { uint16_t index; float dist; };

// The closest `max` of `list`, nearest first. layer < 0 means any layer.
inline std::vector<Hit> nearest(const Table &t, const std::vector<uint16_t> &list, const Vec3 &from, size_t max, int layer) {
    std::vector<Hit> hits;
    for (uint16_t i : list)
        if (layer < 0 || int(t.all[i].layer) == layer) hits.push_back({i, distance(from, t.all[i])});
    const size_t n = std::min(max, hits.size());
    std::partial_sort(hits.begin(), hits.begin() + n, hits.end(), [](const Hit &a, const Hit &b) { return a.dist < b.dist; });
    hits.resize(n);
    return hits;
}

// The korok to go to: the picked one until it is found, else the nearest. Works like chests::Guide.
class Guide {
public:
    void pin(int index) { m_target = index; m_pinned = true; }
    void unpin() { m_target = -1; m_pinned = false; }
    bool pinned() const { return m_pinned; }

    int pick(const Table &t, const std::vector<uint16_t> &list, const Vec3 &from, int layer) {
        int best = -1;
        float dist = 0;
        bool still = false;
        for (uint16_t i : list) {
            still |= i == m_target;
            if (layer >= 0 && int(t.all[i].layer) != layer) continue;
            const float d = distance(from, t.all[i]);
            if (best < 0 || d < dist) best = i, dist = d;
        }
        if (m_pinned && still) return m_target;
        m_pinned = false;
        const bool keep = best >= 0 && still && (layer < 0 || int(t.all[m_target].layer) == layer) && dist > 0.85f * distance(from, t.all[m_target]);
        return keep ? m_target : m_target = best;
    }

private:
    int m_target = -1;
    bool m_pinned = false;
};

// Stands for a korok in quests::Skips.
inline uint64_t key(const Korok &k) { return 0x4b4f524bull << 32 | k.flag; }

} // namespace koroks

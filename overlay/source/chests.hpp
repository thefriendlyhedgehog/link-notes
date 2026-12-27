// Chest table, save state and distance logic. No console code here, so tests/ runs it on a PC.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "overlay_link.h"

namespace chests {

struct Vec3 { float x = 0, y = 0, z = 0; };

struct Chest {
    uint64_t guid;
    float x, y, z;
    uint32_t name, note;
    uint8_t mod, layer;
    uint8_t added;      // only exists with its mod; for a base-game item: the mod that puts it in another chest, or 0
    uint8_t need;       // need: 1 + index into Table::needs, 0 = always there
    uint32_t inside;    // name of the cave, well or temple, 0 = in the open
    Vec3 door[2];       // its entrances, all 0 = none known
    uint16_t firstBox, boxCount; // the space inside its cave, see Table::boxes
};
enum Kind : uint8_t { All, Outfit, Weapon, OldMap, SagesWill, Other, Addison, KindCount }; // sections of the list; All = every chest, without Addison's signs
struct Mod { uint32_t name; uint16_t firstFlag, flagCount; };
struct Need { uint32_t flag, values[7]; }; // the quest flag must have one of the values
struct Box { int16_t from[3], to[3]; }; // in quarter metres
struct FileHeader { char magic[4]; uint16_t chests, mods, flags, needs; uint32_t strings; uint16_t boxes, zero; };
static_assert(sizeof(Chest) == 64 && sizeof(Mod) == 8 && sizeof(Box) == 12 && sizeof(FileHeader) == 20);
static_assert(sizeof(Need) == 32 && sizeof(LnStateHeader) == 384 && sizeof(LnPosPacket) == 36 && sizeof(LnLivePacket) == 168);

// The table packed by tools/build_chests.py.
class Table {
public:
    bool load(const uint8_t *data, size_t size) {
        FileHeader h;
        if (size < sizeof(h)) return false;
        std::memcpy(&h, data, sizeof(h));
        const size_t want = sizeof(h) + h.chests * sizeof(Chest) + h.mods * sizeof(Mod) + h.flags * 4u + h.needs * sizeof(Need) + h.boxes * sizeof(Box) + h.chests + h.strings;
        if (std::memcmp(h.magic, "LNCH", 4) || size < want || !h.strings || data[want - 1]) return false;
        const uint8_t *p = data + sizeof(h);
        const auto take = [&p](auto &out, size_t n) {
            out.resize(n);
            std::memcpy(out.data(), p, n * sizeof(out[0]));
            p += n * sizeof(out[0]);
        };
        take(all, h.chests);
        take(mods, h.mods);
        take(flags, h.flags);
        take(needs, h.needs);
        take(boxes, h.boxes);
        take(kinds, h.chests);
        take(m_text, h.strings);
        if (all.size() > LN_MAX_CHESTS || needs.size() > LN_MAX_NEEDS) return false;
        for (const Chest &c : all)
            if (c.mod >= mods.size() || (c.mod == 0 && c.added >= mods.size()) || c.name >= h.strings || c.note >= h.strings || c.inside >= h.strings || c.need > needs.size() ||
                c.firstBox + c.boxCount > h.boxes) return false;
        for (uint8_t k : kinds)
            if (k == All || k >= KindCount) return false;
        for (const Mod &m : mods)
            if (m.name >= h.strings || m.firstFlag + m.flagCount > h.flags) return false;
        id = LN_FNV_START;
        for (const Chest &c : all) id = ln_fnv(id, &c.guid, 8);
        for (const Need &n : needs) id = ln_fnv(id, &n.flag, 4);
        return true;
    }
    const char *text(uint32_t offset) const { return m_text.data() + offset; }

    std::vector<Chest> all;
    std::vector<Mod> mods;
    std::vector<uint32_t> flags;
    std::vector<Need> needs;
    std::vector<Box> boxes;
    std::vector<uint8_t> kinds; // Kind of each chest
    uint32_t id = 0; // of this list; the bridge's live reports carry the same

private:
    std::vector<char> m_text;
};

inline float asFloat(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

inline uint8_t layerAt(float y) {
    return y >= 750.f ? LnLayer_Sky : y < -118.f ? LnLayer_Depths : LnLayer_Surface;
}

// The file the bridge writes after each save, kept current by its live reports.
// A partial or damaged file is refused.
struct State {
    LnStateHeader head{};
    std::vector<uint64_t> opened; // sorted
    std::vector<uint32_t> quests; // see quests::State
    std::vector<uint32_t> koroks; // see koroks::State
    bool changed = false;         // by the last apply()

    static size_t fileSize(const LnStateHeader &h) { return sizeof(h) + h.guid_count * 8ull + (h.quest_count + (h.korok_count + 31ull) / 32) * 4; }

    bool load(const uint8_t *data, size_t size) {
        LnStateHeader h;
        if (size < sizeof(h)) return false;
        std::memcpy(&h, data, sizeof(h));
        if (h.magic != LN_STATE_MAGIC || h.version != LN_STATE_VERSION) return false;
        if (h.flag_count > LN_MAX_FLAGS || h.guid_count > LN_MAX_GUIDS || h.quest_count > LN_MAX_WATCH || h.korok_count > LN_MAX_KOROKS) return false;
        if (size < fileSize(h)) return false;
        std::vector<uint64_t> guids(h.guid_count);
        if (h.guid_count) std::memcpy(guids.data(), data + sizeof(h), h.guid_count * 8ull);
        std::vector<uint32_t> steps(h.quest_count);
        if (h.quest_count) std::memcpy(steps.data(), data + sizeof(h) + h.guid_count * 8ull, h.quest_count * 4ull);
        std::vector<uint32_t> found((h.korok_count + 31) / 32);
        if (!found.empty()) std::memcpy(found.data(), data + fileSize(h) - found.size() * 4, found.size() * 4);
        LnStateHeader sum = h;
        sum.checksum = 0;
        uint32_t check = ln_fnv(LN_FNV_START, guids.data(), h.guid_count * 8u);
        check = ln_fnv(ln_fnv(check, steps.data(), h.quest_count * 4u), found.data(), uint32_t(found.size() * 4));
        check = ln_fnv(check, &sum, sizeof(sum));
        if (check != h.checksum) return false;
        std::sort(guids.begin(), guids.end());
        head = h;
        opened = std::move(guids);
        quests = std::move(steps);
        koroks = std::move(found);
        return true;
    }
    // Take over what the running game says. Returns false for a report about another chest list.
    // `fresh` gets the chests opened since the last call.
    bool apply(const Table &t, const LnLivePacket &p, std::vector<uint16_t> &fresh) {
        if (p.magic != LN_LIVE_MAGIC || p.table_id != t.id) return false;
        changed = false;
        for (size_t i = 0; i < t.all.size(); i++) {
            const uint64_t guid = t.all[i].guid;
            const bool now = p.opened[i / 32] >> (i % 32) & 1;
            const auto at = std::lower_bound(opened.begin(), opened.end(), guid);
            const bool was = at != opened.end() && *at == guid;
            if (now && !was) {
                opened.insert(at, guid);
                changed = true;
                fresh.push_back(static_cast<uint16_t>(i));
            } else if (!now && was) {
                opened.erase(at); // an older save was loaded
                changed = true;
            }
        }
        for (size_t i = 0; i < t.needs.size(); i++) {
            changed |= head.progress[i].flag != t.needs[i].flag || head.progress[i].value != p.progress[i];
            head.progress[i] = {t.needs[i].flag, p.progress[i]};
        }
        return true;
    }
    // False while the quest that makes the chest appear is not far enough.
    bool isThere(const Table &t, const Chest &c) const {
        if (!c.need) return true;
        const Need &n = t.needs[c.need - 1];
        for (const LnProgress &p : head.progress)
            if (p.flag == n.flag) return p.value && std::find(std::begin(n.values), std::end(n.values), p.value) != std::end(n.values);
        return false;
    }
    bool isOpen(uint64_t guid) const { return std::binary_search(opened.begin(), opened.end(), guid); }
    bool hasFlag(uint32_t f) const {
        const uint32_t *end = head.flags + head.flag_count;
        return std::find(head.flags, end, f) != end;
    }
};

// Same rule as save_parser.evaluate_mods: one of the mod's own flags is in the save,
// or a chest that only exists with the mod was opened. The base game is always on.
inline std::vector<bool> detectMods(const Table &t, const State &s) {
    std::vector<bool> on(t.mods.size());
    for (size_t i = 0; i < t.mods.size(); i++) {
        const Mod &m = t.mods[i];
        on[i] = i == 0;
        for (uint32_t f = 0; f < m.flagCount; f++)
            if (s.hasFlag(t.flags[m.firstFlag + f])) on[i] = true;
    }
    for (const Chest &c : t.all)
        if (c.mod && c.added && s.isOpen(c.guid)) on[c.mod] = true;
    return on;
}

// Indexes of chests still to open, from mods found in the save. A base-game chest that an
// installed mod refills is listed once, with the mod's contents, and an item that the mod moved
// only at its new place. Chests that a quest has yet to
// make appear are left out, or are the only ones listed with `later`.
inline std::vector<uint16_t> unopened(const Table &t, const State &s, bool later = false) {
    const std::vector<bool> on = detectMods(t, s);
    const auto refilled = [&](const Chest &c) {
        return c.mod == 0 && ((c.added && on[c.added]) || std::any_of(t.all.begin(), t.all.end(), [&](const Chest &o) {
            return o.mod != 0 && o.guid == c.guid && on[o.mod];
        }));
    };
    std::vector<uint16_t> out;
    for (size_t i = 0; i < t.all.size(); i++) {
        const Chest &c = t.all[i];
        if (on[c.mod] && !s.isOpen(c.guid) && !refilled(c) && s.isThere(t, c) != later) out.push_back(static_cast<uint16_t>(i));
    }
    return out;
}

// The part of `list` in the sections that are on (indexed by Kind; the first is not used).
inline std::vector<uint16_t> ofKinds(const Table &t, const std::vector<uint16_t> &list, const bool (&on)[KindCount]) {
    std::vector<uint16_t> out;
    for (uint16_t i : list)
        if (on[t.kinds[i]]) out.push_back(i);
    return out;
}

// The part of `list` that belongs to one section.
inline std::vector<uint16_t> ofKind(const Table &t, const std::vector<uint16_t> &list, int kind) {
    std::vector<uint16_t> out;
    for (uint16_t i : list)
        if (kind == All ? t.kinds[i] != Addison : t.kinds[i] == kind) out.push_back(i);
    return out;
}

// The row of `list` for this chest, or -1. A chest can have two rows (see unopened).
inline int rowFor(const Table &t, const std::vector<uint16_t> &list, uint64_t guid) {
    for (uint16_t i : list)
        if (t.all[i].guid == guid) return i;
    return -1;
}

inline float distance(const Vec3 &from, const Chest &c) {
    const float dx = c.x - from.x, dy = c.y - from.y, dz = c.z - from.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Clockwise from north, in radians. +X is east and +Z is south on the TOTK map.
template <typename P> // a Chest or a Vec3
float bearing(const Vec3 &from, const P &c) { return std::atan2(c.x - from.x, from.z - c.z); }

template <typename P>
const char *compass(const Vec3 &from, const P &c) {
    static const char *const dirs[8] = {"N", "NE", "E", "SE", "S", "SW", "W", "NW"};
    return dirs[static_cast<int>(std::lround(bearing(from, c) / (2.f * 3.14159265f) * 8.f) + 8) % 8];
}

// Which way Link looks, clockwise from north; north when the direction is unusable.
inline float heading(const Vec3 &front) {
    return std::hypot(front.x, front.z) > 0.01f ? std::atan2(front.x, -front.z) : 0.f;
}

struct Hit { uint16_t index; float dist; };

// The closest `max` of `list`, nearest first. layer < 0 means any layer.
inline std::vector<Hit> nearest(const Table &t, const std::vector<uint16_t> &list, const Vec3 &from, size_t max, int layer = -1) {
    std::vector<Hit> hits;
    hits.reserve(list.size());
    for (uint16_t i : list)
        if (layer < 0 || t.all[i].layer == layer) hits.push_back({i, distance(from, t.all[i])});
    const size_t n = std::min(max, hits.size());
    std::partial_sort(hits.begin(), hits.begin() + n, hits.end(), [](const Hit &a, const Hit &b) {
        return a.dist != b.dist ? a.dist < b.dist : a.index < b.index;
    });
    hits.resize(n);
    return hits;
}

// The chest the GPS points at: the one the player picked until it is opened, else the nearest.
// The nearest only changes for one that is clearly closer, so it does not flip between two.
class Guide {
public:
    void pin(int index) { m_target = index; m_pinned = true; }
    void unpin() { m_target = -1; m_pinned = false; }
    bool pinned() const { return m_pinned; }

    // Index into Table::all, or -1 when nothing is left.
    int pick(const Table &t, const std::vector<uint16_t> &open, const Vec3 &from, int layer) {
        const bool still = std::find(open.begin(), open.end(), m_target) != open.end();
        if (m_pinned && still) return m_target;
        m_pinned = false;
        const std::vector<Hit> best = nearest(t, open, from, 1, layer);
        if (best.empty()) return m_target = -1;
        const bool keep = still && (layer < 0 || t.all[m_target].layer == layer) &&
                          best[0].dist > 0.85f * distance(from, t.all[m_target]);
        return keep ? m_target : m_target = best[0].index;
    }

private:
    int m_target = -1;
    bool m_pinned = false;
};

inline float distance(const Vec3 &a, const Vec3 &b) { return std::hypot(b.x - a.x, b.y - a.y, b.z - a.z); }
inline bool known(const Vec3 &door) { return door.x != 0 || door.y != 0 || door.z != 0; }

// Distance on the map, without the height.
template <typename P> // a Chest or a Vec3
float across(const Vec3 &from, const P &to) { return std::hypot(to.x - from.x, to.z - from.z); }

// Is this place inside the chest's cave, or at most `margin` metres out of it?
inline bool inCave(const Table &t, const Chest &c, const Vec3 &at, float margin) {
    const float p[3] = {at.x * 4, at.y * 4, at.z * 4};
    for (size_t i = c.firstBox; i < size_t(c.firstBox) + c.boxCount; i++) {
        const Box &b = t.boxes[i];
        bool in = true;
        for (int k = 0; k < 3; k++) in &= p[k] >= b.from[k] - margin * 4 && p[k] <= b.to[k] + margin * 4;
        if (in) return true;
    }
    return false;
}

// For a chest in a cave: the way in while Link is outside, the chest itself while he is in there.
class WayIn {
public:
    static constexpr float Through = 12.f; // this close to an entrance counts as going in
    static constexpr float Leave = 6.f;    // this far out of the cave counts as having left

    // Entrance (0 or 1) to go to, or -1 to go straight to the chest. Call for every position.
    int step(const Table &t, int index, const Vec3 &link) {
        const Chest &c = t.all[index];
        if (index != m_index) m_index = index, m_in = false;
        int best = -1;
        float way = 0;
        bool atDoor = false;
        for (int i = 0; i < 2; i++) {
            if (!known(c.door[i])) continue;
            const float d = distance(link, c.door[i]);
            atDoor |= d <= Through;
            if (best < 0 || d + distance(c.door[i], c) < way) best = i, way = d + distance(c.door[i], c);
        }
        if (best < 0) return -1;
        m_in = atDoor || inCave(t, c, link, m_in ? Leave : 0.f);
        return m_in ? -1 : best;
    }

private:
    int m_index = -1;
    bool m_in = false;
};

// Glides the drawn direction and position towards the latest update, so the arrow turns
// smoothly between them. Works in real time: the frame rate does not change the speed.
class Glide {
public:
    static constexpr float Tau = 0.11f;   // seconds to cover about two thirds of the way
    static constexpr float Jump = 60.f;   // metres; further than this is a warp

    void to(const Vec3 &pos, const Vec3 &front, float dt) {
        const float way = heading(front);
        const float dx = pos.x - m_pos.x, dy = pos.y - m_pos.y, dz = pos.z - m_pos.z;
        if (!m_set || dx * dx + dy * dy + dz * dz > Jump * Jump) {
            m_set = true;
            m_pos = pos;
            m_way = way;
            return;
        }
        const float k = 1.f - std::exp(-std::max(dt, 0.f) / Tau);
        m_pos = {m_pos.x + dx * k, m_pos.y + dy * k, m_pos.z + dz * k};
        m_way = std::remainder(m_way + std::remainder(way - m_way, 2.f * 3.14159265f) * k, 2.f * 3.14159265f);
    }
    const Vec3 &pos() const { return m_pos; }
    float way() const { return m_way; }

private:
    Vec3 m_pos;
    float m_way = 0;
    bool m_set = false;
};

} // namespace chests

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
    uint8_t mod, layer, added, pad;
};
struct Mod { uint32_t name; uint16_t firstFlag, flagCount; };
struct FileHeader { char magic[4]; uint16_t chests, mods, flags, pad; uint32_t strings; };
static_assert(sizeof(Chest) == 32 && sizeof(Mod) == 8 && sizeof(FileHeader) == 16);
static_assert(sizeof(LnStateHeader) == 304 && sizeof(LnPosPacket) == 36);

// The table packed by tools/build_chests.py.
class Table {
public:
    bool load(const uint8_t *data, size_t size) {
        FileHeader h;
        if (size < sizeof(h)) return false;
        std::memcpy(&h, data, sizeof(h));
        const size_t want = sizeof(h) + h.chests * sizeof(Chest) + h.mods * sizeof(Mod) + h.flags * 4u + h.strings;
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
        take(m_text, h.strings);
        for (const Chest &c : all)
            if (c.mod >= mods.size() || c.name >= h.strings || c.note >= h.strings) return false;
        for (const Mod &m : mods)
            if (m.name >= h.strings || m.firstFlag + m.flagCount > h.flags) return false;
        return true;
    }
    const char *text(uint32_t offset) const { return m_text.data() + offset; }

    std::vector<Chest> all;
    std::vector<Mod> mods;
    std::vector<uint32_t> flags;

private:
    std::vector<char> m_text;
};

inline float asFloat(uint32_t bits) {
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

inline uint8_t layerAt(float y) {
    return y >= 750.f ? LnLayer_Sky : y < -50.f ? LnLayer_Depths : LnLayer_Surface;
}

// The file the bridge writes after each save. A partial or damaged file is refused.
struct State {
    LnStateHeader head{};
    std::vector<uint64_t> opened; // sorted

    bool load(const uint8_t *data, size_t size) {
        LnStateHeader h;
        if (size < sizeof(h)) return false;
        std::memcpy(&h, data, sizeof(h));
        if (h.magic != LN_STATE_MAGIC || h.version != LN_STATE_VERSION) return false;
        if (h.flag_count > LN_MAX_FLAGS || h.guid_count > LN_MAX_GUIDS) return false;
        if (size < sizeof(h) + h.guid_count * 8ull) return false;
        std::vector<uint64_t> guids(h.guid_count);
        if (h.guid_count) std::memcpy(guids.data(), data + sizeof(h), h.guid_count * 8ull);
        LnStateHeader sum = h;
        sum.checksum = 0;
        if (ln_fnv(ln_fnv(LN_FNV_START, guids.data(), h.guid_count * 8u), &sum, sizeof(sum)) != h.checksum) return false;
        std::sort(guids.begin(), guids.end());
        head = h;
        opened = std::move(guids);
        return true;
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
        if (c.added && s.isOpen(c.guid)) on[c.mod] = true;
    return on;
}

// Indexes of chests still to open, from mods found in the save. A base-game chest that an
// installed mod refills is listed once, with the mod's contents.
inline std::vector<uint16_t> unopened(const Table &t, const State &s) {
    const std::vector<bool> on = detectMods(t, s);
    const auto refilled = [&](const Chest &c) {
        return c.mod == 0 && std::any_of(t.all.begin(), t.all.end(), [&](const Chest &o) {
            return o.mod != 0 && o.guid == c.guid && on[o.mod];
        });
    };
    std::vector<uint16_t> out;
    for (size_t i = 0; i < t.all.size(); i++) {
        const Chest &c = t.all[i];
        if (on[c.mod] && !s.isOpen(c.guid) && !refilled(c)) out.push_back(static_cast<uint16_t>(i));
    }
    return out;
}

inline float distance(const Vec3 &from, const Chest &c) {
    const float dx = c.x - from.x, dy = c.y - from.y, dz = c.z - from.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// Clockwise from north, in radians. +X is east and +Z is south on the TOTK map.
inline float bearing(const Vec3 &from, const Chest &c) { return std::atan2(c.x - from.x, from.z - c.z); }

inline const char *compass(const Vec3 &from, const Chest &c) {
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

// Rows of a navigation arrow of radius r, turned clockwise from up. emit(x, y, width).
template <typename F>
void arrow(float cx, float cy, float r, float angle, F emit) {
    static constexpr float shape[4][2] = {{0.f, -1.f}, {0.68f, 0.66f}, {0.f, 0.32f}, {-0.68f, 0.66f}};
    const float sn = std::sin(angle), cs = std::cos(angle);
    float px[4], py[4];
    for (int i = 0; i < 4; i++) {
        px[i] = cx + r * (shape[i][0] * cs - shape[i][1] * sn);
        py[i] = cy + r * (shape[i][0] * sn + shape[i][1] * cs);
    }
    for (int y = static_cast<int>(cy - r) - 1; y <= static_cast<int>(cy + r) + 1; y++) {
        const float mid = y + 0.5f;
        float cut[4];
        int n = 0;
        for (int i = 0; i < 4; i++) {
            const int j = (i + 1) % 4;
            if ((py[i] <= mid) != (py[j] <= mid)) cut[n++] = px[i] + (mid - py[i]) * (px[j] - px[i]) / (py[j] - py[i]);
        }
        std::sort(cut, cut + n);
        for (int i = 0; i + 1 < n; i += 2) {
            const int from = static_cast<int>(std::lround(cut[i])), to = static_cast<int>(std::lround(cut[i + 1]));
            if (to > from) emit(from, y, to - from);
        }
    }
}

} // namespace chests

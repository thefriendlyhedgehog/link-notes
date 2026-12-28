// Voice Memories table, heard-state sync, and nearest guide. No console code here, so tests/ runs it on a PC.
#pragma once
#include "chests.hpp"

namespace voices {

using chests::Vec3;

struct Voice {
    float x, y, z;
    uint16_t nameOff, placeOff;
    uint8_t layer, speaker, num, pad;
};
struct FileHeader { char magic[4]; uint16_t count, strBytes; };
static_assert(sizeof(Voice) == 20 && sizeof(FileHeader) == 8);

class Table {
public:
    bool load(const uint8_t *data, size_t size) {
        FileHeader h;
        if (size < sizeof(h)) return false;
        std::memcpy(&h, data, sizeof(h));
        if (std::memcmp(h.magic, "LNVM", 4) || h.count > LN_MAX_VOICES) return false;
        const size_t body = size_t(h.count) * sizeof(Voice);
        if (h.strBytes == 0 || size < sizeof(h) + body + h.strBytes) return false;
        all.resize(h.count);
        std::memcpy(all.data(), data + sizeof(h), body);
        m_pool.assign(reinterpret_cast<const char *>(data + sizeof(h) + body), h.strBytes);
        m_pool.back() = '\0';
        for (const Voice &v : all) {
            if (v.layer > LnLayer_Depths || v.speaker > 2 || v.nameOff >= h.strBytes || v.placeOff >= h.strBytes) return false;
        }
        return true;
    }

    const char *text(uint16_t off) const { return off < m_pool.size() ? m_pool.c_str() + off : ""; }
    static const char *speakerName(uint8_t s) { return s == 0 ? "Rauru" : s == 1 ? "Zelda" : "Master Kohga"; }

    std::vector<Voice> all;

private:
    std::string m_pool;
};

// Stands for a voice memory in quests::Skips (matches app.js "564f4943" + hex8(index)).
inline uint64_t key(size_t index) { return 0x564f4943ULL << 32 | uint32_t(index); }

inline float distance(const Vec3 &from, const Voice &v) { return chests::distance(from, Vec3{v.x, v.y, v.z}); }

// Heard bits: odd rev = changed on Switch, even rev = changed on phone.
struct State {
    uint32_t heard[LN_VOICE_WORDS] = {};
    uint32_t rev = 0;

    bool isHeard(size_t i) const { return i / 32 < LN_VOICE_WORDS && (heard[i / 32] >> (i % 32) & 1u); }

    void setHeard(size_t i, bool v) {
        if (i >= LN_MAX_VOICES) return;
        const bool was = isHeard(i);
        if (was == v) return;
        if (v) heard[i / 32] |= 1u << (i % 32);
        else heard[i / 32] &= ~(1u << (i % 32));
        rev += rev % 2 ? 2u : 1u;
    }

    void toggle(size_t i) { setHeard(i, !isHeard(i)); }

    // Apply a packet from the bridge. Returns true if it was newer and adopted.
    // Sets `freshIndex` to the voice index if exactly one new bit was set, else -1.
    bool take(const LnVoicePacket &p, int &freshIndex) {
        freshIndex = -1;
        if (p.magic != LN_VOICE_MAGIC || p.rev <= rev) return false;
        int fresh = 0, lastBit = -1;
        if (rev > 0) {
            for (size_t w = 0; w < LN_VOICE_WORDS; w++) {
                uint32_t more = p.heard[w] & ~heard[w];
                while (more) {
                    const uint32_t bit = more & (0u - more);
                    fresh++;
                    lastBit = int(w * 32 + __builtin_ctz(bit));
                    more ^= bit;
                }
            }
        }
        std::memcpy(heard, p.heard, sizeof(heard));
        rev = p.rev;
        if (fresh == 1) freshIndex = lastBit;
        return true;
    }

    void pack(LnVoicePacket &p, uint32_t cookie) const {
        p.magic = LN_VOICE_MAGIC;
        p.cookie = cookie;
        p.rev = rev;
        std::memcpy(p.heard, heard, sizeof(heard));
    }

    std::vector<uint16_t> left(const Table &t) const {
        std::vector<uint16_t> out;
        for (size_t i = 0; i < t.all.size(); i++)
            if (!isHeard(i)) out.push_back(uint16_t(i));
        return out;
    }
};

struct Hit { uint16_t index; float dist; };

inline std::vector<Hit> nearest(const Table &t, const std::vector<uint16_t> &list, const Vec3 &from, size_t max, int layer) {
    std::vector<Hit> hits;
    for (uint16_t i : list)
        if (layer < 0 || int(t.all[i].layer) == layer) hits.push_back({i, distance(from, t.all[i])});
    const size_t n = std::min(max, hits.size());
    std::partial_sort(hits.begin(), hits.begin() + n, hits.end(), [](const Hit &a, const Hit &b) { return a.dist < b.dist; });
    hits.resize(n);
    return hits;
}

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

} // namespace voices

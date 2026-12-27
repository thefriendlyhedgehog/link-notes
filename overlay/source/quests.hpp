// Quest table, how far each quest is, and where it leads. The same rules as save_parser.quest_log.
// No console code here, so tests/ runs it on a PC.
#pragma once
#include <string>

#include "chests.hpp"

namespace quests {

using chests::Vec3;

constexpr uint16_t None = 0xFFFF;
constexpr uint32_t NotReadyValue = 0x57b849f0u, ReadyValue = 0x17bfaa46u, CompleteValue = 0x4c0a63f4u; // name hashes of the game's own steps

struct Quest {
    uint32_t name, modName;  // modName: what the mod `renamer` calls it
    uint32_t mod, who;       // the mod it is from and who starts it, 0 = none known
    uint16_t flag, firstStep, firstStart, firstPart;
    uint8_t steps, starts, parts;
    uint8_t partsFrom, partsTo; // steps (from 1) that are about doing all parts, in any order
    uint8_t kind, renamer, zero;
};
struct Step { uint32_t value, help; uint16_t firstPlace; uint8_t places, shown, of, zero[3]; };
struct Place {
    float x, y, z;           // y 0 = height unknown
    uint32_t name, when;
    uint16_t firstRule, flag, quest; // done when this flag is on or this quest is complete
    uint8_t rules, layer;
};
struct Rule { uint8_t op, count; uint16_t flag; uint32_t values[4]; };
struct FileHeader { char magic[4]; uint16_t progress, flags, quests, steps, places, rules; uint32_t strings; };
static_assert(sizeof(Quest) == 32 && sizeof(Step) == 16 && sizeof(Place) == 28 && sizeof(Rule) == 20 && sizeof(FileHeader) == 20);

// The table packed by tools/build_quests.py.
class Table {
public:
    bool load(const uint8_t *data, size_t size) {
        FileHeader h;
        if (size < sizeof(h)) return false;
        std::memcpy(&h, data, sizeof(h));
        const size_t want = sizeof(h) + h.flags * 4u + h.quests * sizeof(Quest) + h.steps * sizeof(Step) + h.places * sizeof(Place) + h.rules * sizeof(Rule) + h.strings;
        if (std::memcmp(h.magic, "LNQT", 4) || size < want || !h.strings || data[want - 1]) return false;
        if (h.progress > LN_MAX_QUESTS || h.flags > LN_MAX_WATCH || h.progress > h.flags) return false;
        const uint8_t *p = data + sizeof(h);
        const auto take = [&p](auto &out, size_t n) {
            out.resize(n);
            std::memcpy(out.data(), p, n * sizeof(out[0]));
            p += n * sizeof(out[0]);
        };
        take(flags, h.flags);
        take(all, h.quests);
        take(steps, h.steps);
        take(places, h.places);
        take(rules, h.rules);
        take(m_text, h.strings);
        progress = h.progress;
        for (const Quest &q : all)
            if (std::max({q.name, q.modName, q.mod, q.who}) >= h.strings || q.flag >= h.progress || q.firstStep + q.steps > h.steps ||
                q.firstStart + q.starts > h.places || q.firstPart + q.parts > h.places) return false;
        for (const Step &s : steps)
            if (s.help >= h.strings || s.firstPlace + s.places > h.places) return false;
        for (const Place &a : places)
            if (std::max(a.name, a.when) >= h.strings || a.firstRule + a.rules > h.rules || a.layer > LnLayer_Depths ||
                (a.flag != None && a.flag >= h.flags) || (a.quest != None && a.quest >= h.quests)) return false;
        for (const Rule &r : rules)
            if (r.op > Or || r.count > 4 || r.flag >= h.flags) return false;
        id = ln_fnv(LN_FNV_START, flags.data(), h.flags * 4u);
        return true;
    }
    const char *text(uint32_t offset) const { return m_text.data() + offset; }

    enum Op : uint8_t { On, In, Not, And, Or }; // postfix order

    std::vector<uint32_t> flags; // `progress` step flags, then on/off flags; the order the bridge reports them in
    std::vector<Quest> all;
    std::vector<Step> steps;
    std::vector<Place> places;
    std::vector<Rule> rules;
    uint16_t progress = 0;
    uint32_t id = 0;

private:
    std::vector<char> m_text;
};

enum Status { Absent, Waiting, CanStart, UnderWay, Done };

// A place to go to for a quest.
struct Spot {
    const Place *at;    // where
    const Place *part;  // what is to do there, or null: its name and hours go with it
    int own = -1;       // the part is this quest, which is under way
};

inline float distance(const Vec3 &from, const Place &p) {
    return p.y == 0 ? chests::across(from, p) : chests::distance(from, Vec3{p.x, p.y, p.z});
}

// How far every quest is: from the last save, kept current by the bridge's live reports.
struct State {
    std::vector<uint32_t> value; // like Table::flags; empty = nothing known

    // The values at the end of the bridge's state file, already checked by chests::State::load.
    bool load(const Table &t, const chests::State &s) {
        value.clear();
        if (s.head.quest_table_id != t.id || s.quests.size() != t.flags.size()) return false;
        value = s.quests;
        return true;
    }
    // Returns true when something moved. Flags the bridge could not read stay as they were in the last save.
    bool apply(const Table &t, const LnQuestPacket &p, size_t size) {
        if (size < 12 || p.magic != LN_QUEST_MAGIC || p.table_id != t.id || p.count != t.flags.size() || size != 12 + p.count * 4u) return false;
        if (value.size() != t.flags.size()) return false;
        bool moved = false;
        for (size_t i = 0; i < value.size(); i++) {
            if (p.value[i] == LN_UNKNOWN || p.value[i] == value[i]) continue;
            value[i] = p.value[i];
            moved = true;
        }
        return moved;
    }

    uint32_t now(const Quest &q) const { return q.flag < value.size() ? value[q.flag] : 0; }
    Status status(const Quest &q) const {
        switch (now(q)) {
        case 0: return Absent; // a mod's quest, and this game does not have the mod
        case NotReadyValue: return Waiting;
        case ReadyValue: return CanStart;
        case CompleteValue: return Done;
        default: return UnderWay;
        }
    }
    // Which step it is on, from 1; 0 when that is not in the list.
    int stepNumber(const Table &t, const Quest &q) const {
        for (int i = 0; i < q.steps; i++)
            if (t.steps[q.firstStep + i].value == now(q)) return i + 1;
        return 0;
    }
    const Step *step(const Table &t, const Quest &q) const {
        const int n = stepNumber(t, q);
        return n ? &t.steps[q.firstStep + n - 1] : nullptr;
    }
    // Is this one of the things to do for the quest's current step?
    bool doingParts(const Table &t, const Quest &q) const {
        const int n = stepNumber(t, q);
        return q.parts && status(q) == UnderWay && n >= q.partsFrom && n <= q.partsTo;
    }
    bool partDone(const Table &t, const Place &p) const {
        return p.quest != None ? status(t.all[p.quest]) == Done : p.flag != None && p.flag < value.size() && value[p.flag];
    }

    // Where the quest leads now, or where it starts. Empty when no place is known.
    std::vector<Spot> spots(const Table &t, const Quest &q) const {
        std::vector<Spot> out;
        const Status s = status(q);
        if (s == CanStart)
            for (int i = 0; i < q.starts; i++) out.push_back({&t.places[q.firstStart + i], nullptr});
        if (s != UnderWay) return out;
        if (doingParts(t, q)) {
            for (int i = 0; i < q.parts; i++) {
                const Place &p = t.places[q.firstPart + i];
                if (partDone(t, p)) continue;
                Spot spot{&p, &p};
                // A part that is a quest under way leads to where that quest is now.
                if (p.quest != None && status(t.all[p.quest]) == UnderWay) {
                    const std::vector<Place const *> own = stepPlaces(t, t.all[p.quest]);
                    if (!own.empty()) spot.at = own[0], spot.own = p.quest;
                }
                out.push_back(spot);
            }
            if (!out.empty()) return out;
        }
        for (const Place *p : stepPlaces(t, q)) out.push_back({p, nullptr});
        return out;
    }

private:
    std::vector<const Place *> stepPlaces(const Table &t, const Quest &q) const {
        std::vector<const Place *> out;
        if (const Step *s = step(t, q))
            for (int i = 0; i < s->places; i++) {
                const Place &p = t.places[s->firstPlace + i];
                if (!p.rules || !off(t, p)) out.push_back(&p);
            }
        return out;
    }
    // Has the game taken this place's marker away?
    bool off(const Table &t, const Place &p) const {
        std::vector<char> stack;
        for (int i = 0; i < p.rules; i++) {
            const Rule &r = t.rules[p.firstRule + i];
            const uint32_t v = r.flag < value.size() ? value[r.flag] : 0;
            if (r.op == Table::On) stack.push_back(v != 0);
            else if (r.op == Table::In) stack.push_back(std::find(r.values, r.values + r.count, v) != r.values + r.count);
            else if (r.op == Table::Not && !stack.empty()) stack.back() = !stack.back();
            else if (stack.size() >= 2) {
                const char b = stack.back();
                stack.pop_back();
                stack.back() = r.op == Table::And ? stack.back() && b : stack.back() || b;
            }
        }
        return !stack.empty() && stack.back();
    }
};

// What the game calls it: a mod in this save may have renamed it.
inline const char *name(const Table &t, const Quest &q, const std::vector<bool> &modOn) {
    return t.text(q.renamer && q.renamer < modOn.size() && modOn[q.renamer] ? q.modName : q.name);
}

// The nearest of some places. Stays with the last one until another is clearly closer.
class Guide {
public:
    void reset() { m_last = nullptr; }
    const Spot *pick(const std::vector<Spot> &spots, const Vec3 &from) {
        const Spot *best = nullptr, *last = nullptr;
        for (const Spot &s : spots) {
            if (!best || distance(from, *s.at) < distance(from, *best->at)) best = &s;
            if (s.at == m_last) last = &s;
        }
        if (last && distance(from, *best->at) > 0.85f * distance(from, *last->at)) best = last;
        m_last = best ? best->at : nullptr;
        return best;
    }

private:
    const Place *m_last = nullptr;
};

// Targets the player skipped: a chest by its guid, a quest's place by placeKey().
class Skips {
public:
    static constexpr size_t Max = 64; // then the oldest one comes back

    bool has(uint64_t key) const { return std::find(m_keys.begin(), m_keys.end(), key) != m_keys.end(); }
    void add(uint64_t key) {
        if (!key || has(key)) return;
        if (m_keys.size() == Max) m_keys.erase(m_keys.begin());
        m_keys.push_back(key);
    }
    void drop(uint64_t key) { std::erase(m_keys, key); }
    void dropQuest(uint32_t flag) { std::erase_if(m_keys, [flag](uint64_t k) { return uint32_t(k >> 32) == flag; }); }
    void clear() { m_keys.clear(); }
    const std::vector<uint64_t> &keys() const { return m_keys; }

private:
    std::vector<uint64_t> m_keys;
};

// Stands for one place of a quest on the step it is on now: a skipped place counts again on the next step.
inline uint64_t placeKey(const Table &t, const State &s, const Quest &q, const Place &p) {
    const uint32_t step = s.now(q), flag = t.flags[q.flag];
    return uint64_t(flag) << 32 | ln_fnv(ln_fnv(LN_FNV_START, &step, 4), &p, 12); // its x, y, z
}

// All places the quests under way lead to, with the quest each belongs to. layer < 0 means any layer.
struct Leads {
    std::vector<Spot> spots;
    std::vector<int> quest; // index into Table::all

    void find(const Table &t, const State &s, int layer, const Skips &skips) {
        spots.clear();
        quest.clear();
        for (size_t i = 0; i < t.all.size(); i++) {
            if (s.status(t.all[i]) != UnderWay) continue;
            for (const Spot &p : s.spots(t, t.all[i])) {
                // A part that is a quest under way is listed as that quest.
                if (p.own >= 0 || (layer >= 0 && p.at->layer != layer) || skips.has(placeKey(t, s, t.all[i], *p.at))) continue;
                spots.push_back(p);
                quest.push_back(int(i));
            }
        }
    }
};

// Which kind of thing is closest. Stays with one kind until another is clearly closer.
class Closest {
public:
    static constexpr float Nowhere = 1e9f;
    // The distance to the nearest thing of each kind, or Nowhere. Returns the kind, or -1 for nothing.
    template <size_t N>
    int pick(const float (&dist)[N]) {
        const int best = int(std::min_element(dist, dist + N) - dist);
        if (dist[best] >= Nowhere) return m_last = -1;
        const bool keep = m_last >= 0 && dist[m_last] < Nowhere && dist[best] > 0.85f * dist[m_last];
        return keep ? m_last : m_last = best;
    }

private:
    int m_last = -1;
};

// Splits a text into lines of at most `width` letters, between words.
inline std::vector<std::string> wrap(const std::string &text, size_t width) {
    std::vector<std::string> out;
    for (size_t at = 0; at < text.size();) {
        size_t end = std::min(at + width, text.size());
        if (end < text.size() && text[end] != ' ') {
            const size_t space = text.rfind(' ', end);
            if (space != std::string::npos && space > at) end = space;
        }
        out.push_back(text.substr(at, end - at));
        at = end;
        while (at < text.size() && text[at] == ' ') at++;
    }
    return out;
}

} // namespace quests

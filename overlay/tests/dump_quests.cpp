// Prints how far every quest is and where it leads. argv: chests.bin state.bin quests.bin koroks.bin [live]
// With `live`, the values come from bridge reports instead of the state file.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include "koroks.hpp"
#include "quests.hpp"

static std::vector<uint8_t> slurp(const char *p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

static void guide(const quests::Table &t) {
    quests::Place a{}, b{};
    a.x = 100, a.y = 5, b.x = -110, b.y = 5;
    const std::vector<quests::Spot> spots{{&a, nullptr}, {&b, nullptr}};
    quests::Guide g;
    assert(g.pick(spots, {0, 5, 0})->at == &a);
    assert(g.pick(spots, {-8, 5, 0})->at == &a);  // the other is barely closer: stay
    assert(g.pick(spots, {-50, 5, 0})->at == &b); // clearly closer: switch
    assert(!g.pick({}, {}) && g.pick(spots, {-8, 5, 0})->at == &b);
    a.y = 0;
    assert(quests::distance({0, 900, 0}, a) == 100); // height unknown: goes by the map

    quests::Closest c;
    constexpr float none = quests::Closest::Nowhere;
    assert(c.pick({none, none, none}) == -1 && c.pick({100, 90}) == 1);
    assert(c.pick({80, 90}) == 1 && c.pick({70, 90}) == 0); // barely closer: stay; clearly closer: switch
    assert(c.pick({none, 500}) == 1 && c.pick({none, none}) == -1 && c.pick({5, none}) == 0);

    const auto lines = quests::wrap("one two  three fourfivesix", 7);
    assert((lines == std::vector<std::string>{"one two", "three", "fourfiv", "esix"}) && quests::wrap("", 5).empty());
    for (const quests::Step &s : t.steps)
        for (const std::string &l : quests::wrap(t.text(s.help), 44)) assert(!l.empty() && l.size() <= 44);
}

int main(int argc, char **argv) {
    chests::Table ct;
    chests::State cs;
    quests::Table t;
    quests::State s;
    const auto cb = slurp(argv[1]), sb = slurp(argv[2]), qb = slurp(argv[3]);
    assert(ct.load(cb.data(), cb.size()) && t.load(qb.data(), qb.size()) && !t.load(qb.data(), qb.size() - 1));
    assert(t.load(qb.data(), qb.size()) && cs.load(sb.data(), sb.size()) && s.load(t, cs));
    guide(t);
    koroks::Table kt;
    koroks::State ks;
    const auto kb = slurp(argv[4]);
    assert(!kt.load(kb.data(), kb.size() - 1) && kt.load(kb.data(), kb.size()) && ks.load(kt, cs));
    if (argc > 5) {
        LnQuestPacket p{};
        p.magic = LN_QUEST_MAGIC, p.table_id = t.id, p.count = uint32_t(t.flags.size());
        const size_t size = 12 + p.count * 4u;
        std::copy(s.value.begin(), s.value.end(), p.value);
        assert(!s.apply(t, p, size)); // nothing new
        const uint32_t last = p.value[p.count - 1];
        p.value[p.count - 1] = LN_UNKNOWN; // could not be read: stays
        assert(!s.apply(t, p, size) && s.value.back() == last);
        p.value[p.count - 1] = last;
        std::fill(s.value.begin(), s.value.end(), 3u);
        assert(!s.apply(t, p, size - 4) && !s.apply(t, p, 8));
        p.table_id++;
        assert(!s.apply(t, p, size));
        p.table_id--;
        assert(s.apply(t, p, size));

        LnKorokPacket k{};
        k.magic = LN_KOROK_MAGIC, k.table_id = kt.id;
        bool changed;
        const std::vector<uint32_t> want = ks.found;
        std::copy(want.begin(), want.end(), k.found);
        assert(!ks.apply(kt, k, changed) && !changed);
        const auto left = ks.left(kt);
        if (!left.empty()) { // one more was found, then the older save is loaded again
            k.found[left[0] / 32] |= 1u << (left[0] % 32);
            assert(ks.apply(kt, k, changed) == 1 && changed && ks.isFound(left[0]) && ks.left(kt).size() == left.size() - 1);
        }
        std::copy(want.begin(), want.end(), k.found);
        k.table_id++;
        assert(!ks.apply(kt, k, changed) && !changed);
        k.table_id--;
        assert(!ks.apply(kt, k, changed) && changed == !left.empty() && ks.found == want);
    }
    {
        const auto left = ks.left(kt);
        const chests::Vec3 link{100, 100, 100};
        const auto near = koroks::nearest(kt, left, link, 5, -1);
        koroks::Guide g;
        assert(near.empty() ? g.pick(kt, left, link, -1) == -1 : g.pick(kt, left, link, -1) == near[0].index);
        if (left.size() > 9) {
            const int far = koroks::nearest(kt, left, link, 9, -1)[8].index;
            g.pin(far);
            assert(g.pick(kt, left, link, -1) == far && g.pick(kt, {left[0]}, link, -1) == left[0] && !g.pinned());
        }
        for (uint16_t i : left) printf("K\t%.2f\t%.2f\t%.2f\t%u\t%s\n", kt.all[i].x, kt.all[i].y, kt.all[i].z, kt.all[i].layer, kt.name(i));
    }
    // Leads: every place of every quest under way, once.
    quests::Leads leads, layers[3];
    leads.find(t, s, -1, {});
    size_t want = 0, split = 0;
    for (const quests::Quest &q : t.all)
        if (s.status(q) == quests::UnderWay)
            for (const quests::Spot &p : s.spots(t, q)) want += p.own < 0;
    for (int l = 0; l < 3; l++) {
        layers[l].find(t, s, l, {});
        split += layers[l].spots.size();
        for (const quests::Spot &p : layers[l].spots) assert(p.at->layer == l);
    }
    assert(leads.spots.size() == want && split == want && leads.quest.size() == want);
    // Skipping leaves out that place and nothing else, and ends when the quest moves on.
    if (!leads.spots.empty()) {
        const quests::Quest &q = t.all[leads.quest[0]];
        const quests::Place &p = *leads.spots[0].at;
        const uint64_t key = quests::placeKey(t, s, q, p);
        size_t same = 0;
        for (size_t i = 0; i < want; i++) same += leads.quest[i] == leads.quest[0] && quests::placeKey(t, s, q, *leads.spots[i].at) == key;
        quests::Skips skips;
        skips.add(key), skips.add(key), skips.add(0), skips.add(77);
        assert(skips.keys().size() == 2 && same >= 1);
        quests::Leads less;
        less.find(t, s, -1, skips);
        assert(less.spots.size() == want - same);
        quests::State next = s;
        next.value[q.flag]++;
        assert(quests::placeKey(t, next, q, p) != key);
        skips.dropQuest(t.flags[q.flag]);
        assert(skips.keys() == std::vector<uint64_t>{77});
        skips.drop(77);
        for (uint64_t i = 1; i <= quests::Skips::Max + 1; i++) skips.add(i);
        assert(skips.keys().size() == quests::Skips::Max && !skips.has(1) && skips.has(quests::Skips::Max + 1));
    }
    const auto on = chests::detectMods(ct, cs);
    static const char *const status[] = {"absent", "waiting", "ready", "started", "done"};
    for (const quests::Quest &q : t.all) {
        const quests::Step *step = s.step(t, q);
        printf("Q\t%s\t%s\t%s\t%s\t%d\t%d\t%s\n", quests::name(t, q, on), status[s.status(q)], t.text(q.mod), t.text(q.who),
               s.status(q) == quests::Done ? q.steps : s.stepNumber(t, q), q.steps, step ? t.text(step->help) : "");
        for (const quests::Spot &p : s.spots(t, q))
            printf("P\t%.1f\t%.1f\t%.1f\t%d\t%s\t%s\n", p.at->x, p.at->y, p.at->z, p.at->layer, t.text((p.part ? p.part : p.at)->name), t.text((p.part ? p.part : p.at)->when));
        if (s.doingParts(t, q))
            for (int i = 0; i < q.parts; i++) {
                const quests::Place &p = t.places[q.firstPart + i];
                printf("D\t%s\t%d\n", t.text(p.name), int(s.partDone(t, p)));
            }
    }
}

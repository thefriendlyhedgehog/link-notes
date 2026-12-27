// Runs the bridge's live_flags.h on a made-up copy of the game's memory, then feeds the result to
// the overlay's own logic. argv: chests.bin state.bin
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include "chests.hpp"

using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using u64 = uint64_t;
static std::map<u64, u64> g_mapped; // start -> size
static int is_readable(u64 addr, u64 size) {
    auto at = g_mapped.upper_bound(addr);
    if (at == g_mapped.begin()) return 0;
    --at;
    return addr + size <= at->first + at->second;
}
#include "live_flags.h"
#include "mod_flags.h"
#include "quest_flags.h"
#include "korok_flags.h"

static std::vector<uint8_t> slurp(const char *p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
template <typename T> static void put(std::vector<u8> &m, size_t at, T v) { std::memcpy(m.data() + at, &v, sizeof(v)); }
static u64 map(const void *p, size_t n) { return g_mapped[u64(p)] = n, u64(p); }

int main(int, char **argv) {
    chests::Table t;
    chests::State s;
    const auto tb = slurp(argv[1]), sb = slurp(argv[2]);
    assert(t.load(tb.data(), tb.size()) && s.load(sb.data(), sb.size()));
    assert(t.id == LN_TABLE_ID && t.all.size() == std::size(k_chest_guids) && t.needs.size() == std::size(k_need_flags));

    std::vector<u8> game(LN_GAME_FLAGS_PTR + 8), mgr(LN_KEYED_LIST + 8);
    u64 var = u64(mgr.data());
    // Every chest between other keyed flags, sorted as in the game.
    std::map<u64, u8> keyed;
    for (u64 g : k_chest_guids) keyed[g] = 0;
    for (u64 i = 1; i < 4000; i++) keyed.emplace(i * 0x9e3779b97f4a7c15ull, 1);
    std::vector<LnKeyedFlag> list;
    for (auto [k, v] : keyed) list.push_back({k, 0, v, {}});
    const auto entry = [&](u64 guid) -> LnKeyedFlag & {
        return *std::find_if(list.begin(), list.end(), [&](const LnKeyedFlag &f) { return f.key == guid; });
    };
    constexpr u32 slots = 7; // small, so that names collide
    std::vector<u32> index(slots * 2);
    std::vector<u8> enums(0x38 * 8);
    for (u32 i = 0; i < std::size(k_need_flags); i++) {
        u32 at = k_need_flags[i] % slots;
        while (index[at * 2]) at = (at + 1) % slots;
        index[at * 2] = k_need_flags[i];
        index[at * 2 + 1] = i + 1;
        put(enums, 0x38 * (i + 1) + 0x1c, u32(398436934)); // "Ready"
    }
    put(game, LN_GAME_BUILD_AT, u64(LN_GAME_BUILD));
    put(game, LN_GAME_FLAGS_PTR, map(&var, 8));
    put(mgr, LN_ENUM_COUNT, u32(8));
    put(mgr, LN_ENUM_LIST, map(enums.data(), enums.size()));
    put(mgr, LN_ENUM_INDEX, map(index.data(), index.size() * 4));
    put(mgr, LN_ENUM_SLOTS, slots);
    put(mgr, LN_KEYED_COUNT, u32(list.size()));
    put(mgr, LN_KEYED_LIST, map(list.data(), list.size() * sizeof(list[0])));
    const u64 base = map(game.data(), game.size());
    map(mgr.data(), mgr.size());

    const auto read = [&] {
        LnLivePacket p{};
        u32 found = 0;
        const u64 m = ln_flag_manager(base);
        assert(m == u64(mgr.data()) && ln_read_opened(m, k_chest_guids, std::size(k_chest_guids), p.opened, &found));
        assert(found == std::size(k_chest_guids));
        for (u32 i = 0; i < std::size(k_need_flags); i++) p.progress[i] = ln_read_progress(m, k_need_flags[i]);
        assert(!ln_read_progress(m, 12345));
        // All quests in one go say the same as one at a time.
        static u32 all[std::size(k_quest_flags)];
        assert(ln_read_flags(m, 0, k_quest_flags, std::size(k_quest_flags), all, 0) == std::set<u32>(std::begin(k_need_flags), std::end(k_need_flags)).size());
        for (u32 i = 0; i < std::size(k_quest_flags); i++) assert(all[i] == ln_read_progress(m, k_quest_flags[i]));
        p.magic = LN_LIVE_MAGIC;
        p.table_id = LN_TABLE_ID;
        return p;
    };
    // On/off flags: every hidden korok, every third one found, in a table with other flags.
    {
        const u32 n = std::size(k_korok_hidden), space = 1931;
        std::vector<u32> names(space * 2), out(n);
        std::vector<u8> bools(0x18 * (n + 5), 0xee);
        const auto put_name = [&](u32 name, u32 entry) {
            u32 at = name % space;
            while (names[at * 2]) at = (at + 1) % space;
            names[at * 2] = name, names[at * 2 + 1] = entry;
        };
        for (u32 i = 0; i < n; i++) {
            put_name(k_korok_hidden[i], n + 4 - i);
            bools[0x18 * (n + 4 - i) + 0x16] = i % 3 == 0;
        }
        put(mgr, LN_BOOL_COUNT, n + 5);
        put(mgr, LN_BOOL_LIST, map(bools.data(), bools.size()));
        put(mgr, LN_BOOL_INDEX, map(names.data(), names.size() * 4));
        put(mgr, LN_BOOL_SLOTS, space);
        assert(ln_read_flags(u64(mgr.data()), 1, k_korok_hidden, n, out.data(), LN_UNKNOWN) == n);
        for (u32 i = 0; i < n; i++) assert(out[i] == (i % 3 == 0));
        const u32 other = 12345;
        assert(!ln_read_flags(u64(mgr.data()), 1, &other, 1, out.data(), LN_UNKNOWN) && out[0] == LN_UNKNOWN);
        put(mgr, LN_BOOL_COUNT, u32(5)); // entry numbers past the end are not followed
        assert(ln_read_flags(u64(mgr.data()), 1, k_korok_hidden, n, out.data(), 0) == 0);
        put(mgr, LN_BOOL_COUNT, n + 5);
        g_mapped.erase(u64(names.data()));
        assert(!ln_read_flags(u64(mgr.data()), 1, k_korok_hidden, n, out.data(), 0));
        g_mapped.erase(u64(bools.data()));
        put(mgr, LN_BOOL_LIST, u64(0));
    }
    std::vector<uint16_t> fresh;
    const auto has = [&](const std::vector<uint16_t> &v, uint16_t i) { return std::find(v.begin(), v.end(), i) != v.end(); };

    // A quest reward: nowhere before the quest is done, listed after, gone at once when opened.
    uint16_t cloth = 0;
    while (t.all[cloth].guid != 18439287504087054288ull) cloth++;
    assert(s.apply(t, read(), fresh));
    assert(!has(chests::unopened(t, s), cloth) && has(chests::unopened(t, s, true), cloth));
    for (u32 i = 0; i < std::size(k_need_flags); i++) put(enums, 0x38 * (i + 1) + 0x1c, u32(1275749364)); // "Complete"
    fresh.clear();
    assert(s.apply(t, read(), fresh) && fresh.empty());
    assert(has(chests::unopened(t, s), cloth) && chests::unopened(t, s, true).empty());
    const size_t before = chests::unopened(t, s).size();
    entry(t.all[cloth].guid).value = 1;
    assert(s.apply(t, read(), fresh) && fresh == std::vector<uint16_t>{cloth});
    assert(!has(chests::unopened(t, s), cloth) && chests::unopened(t, s).size() == before - 1);
    // Nothing new: nothing to work out again. Flags that moved in memory are found again.
    assert(s.apply(t, read(), fresh) && !s.changed);
    list.insert(list.begin(), LnKeyedFlag{1, 0, 0, {}});
    put(mgr, LN_KEYED_COUNT, u32(list.size()));
    put(mgr, LN_KEYED_LIST, map(list.data(), list.size() * sizeof(list[0])));
    assert(s.apply(t, read(), fresh) && !s.changed);

    // A refilled chest is announced with what the mod put in it, not as the base-game item.
    const LnStateHeader head = s.head;
    s.head.flag_count = 0;
    for (uint32_t f : t.flags) s.head.flags[s.head.flag_count++] = f;
    size_t two = 0;
    for (uint16_t i = 0; i < t.all.size(); i++) {
        if (t.all[i].mod) continue;
        uint16_t mod = i;
        while (++mod < t.all.size() && t.all[mod].guid != t.all[i].guid) {}
        const std::vector<uint16_t> open = chests::unopened(t, s);
        const int row = chests::rowFor(t, open, t.all[i].guid);
        if (mod < t.all.size()) two++, assert(row == mod);
        else assert(row == (t.all[i].added ? -1 : i));
    }
    assert(two);
    s.head = head;

    // An older save was loaded.
    entry(t.all[cloth].guid).value = 0;
    fresh.clear();
    assert(s.apply(t, read(), fresh) && fresh.empty() && chests::unopened(t, s).size() == before);

    // Reports for another chest list, other game builds and unreadable memory change nothing.
    LnLivePacket other = read();
    other.table_id++;
    assert(!s.apply(t, other, fresh));
    u32 found;
    LnLivePacket p{};
    g_mapped.erase(u64(list.data()));
    assert(!ln_read_opened(u64(mgr.data()), k_chest_guids, std::size(k_chest_guids), p.opened, &found));
    u32 one;
    g_mapped.erase(u64(enums.data()));
    assert(!ln_read_flags(u64(mgr.data()), 0, k_need_flags, 1, &one, LN_UNKNOWN) && one == LN_UNKNOWN);
    var = 0;
    assert(!ln_flag_manager(base));
    var = u64(mgr.data());
    put(game, LN_GAME_BUILD_AT, u64(1));
    assert(!ln_flag_manager(base));
    puts("ok live flags: quest chests, opened chests, other builds");
}

// Prints what the overlay would show. argv: chests.bin state.bin [x y z [layer]]
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include "chests.hpp"

static std::vector<uint8_t> slurp(const char *p) {
    std::ifstream f(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
int main(int argc, char **argv) {
    chests::Table t;
    chests::State s;
    const auto tb = slurp(argv[1]), sb = slurp(argv[2]);
    if (!t.load(tb.data(), tb.size())) return puts("bad table"), 2;
    if (!s.load(sb.data(), sb.size())) return puts("bad state"), 3;
    chests::Vec3 at{chests::asFloat(s.head.pos[0]), chests::asFloat(s.head.pos[1]), chests::asFloat(s.head.pos[2])};
    if (argc >= 6) at = {strtof(argv[3], nullptr), strtof(argv[4], nullptr), strtof(argv[5], nullptr)};
    const int layer = argc >= 7 ? atoi(argv[6]) : -1;
    printf("S\t%u\t%u\t%u\t%u\t%.2f\t%.2f\t%.2f\n", s.head.slot, s.head.file, s.head.playtime, s.head.guid_count, at.x, at.y, at.z);
    const auto on = chests::detectMods(t, s);
    for (size_t i = 0; i < on.size(); i++) printf("M\t%s\t%d\n", t.text(t.mods[i].name), int(on[i]));
    for (const auto &h : chests::nearest(t, chests::unopened(t, s), at, 1000, layer)) {
        const auto &c = t.all[h.index];
        printf("C\t%llu\t%s\t%s\t%d\t%.3f\t%s\t%d\n", (unsigned long long)c.guid, t.text(c.name), t.text(t.mods[c.mod].name), c.layer, h.dist, chests::compass(at, c), t.kinds[h.index]);
    }
    // Every chest is in exactly one section.
    const auto open = chests::unopened(t, s);
    size_t sum = 0;
    for (int k = 1; k < chests::KindCount; k++) sum += chests::ofKind(t, open, k).size();
    bool kinds[chests::KindCount] = {true, true, true, true, true, true, true};
    if (chests::ofKinds(t, open, kinds) != open) return puts("bad choice"), 5;
    kinds[chests::OldMap] = false;
    if (chests::ofKinds(t, open, kinds).size() + chests::ofKind(t, open, chests::OldMap).size() != open.size()) return puts("bad choice"), 5;
    if (sum != open.size() || chests::ofKind(t, open, chests::All).size() + chests::ofKind(t, open, chests::Addison).size() != open.size()) return puts("bad sections"), 4;
}

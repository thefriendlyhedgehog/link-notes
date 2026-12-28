// Checks the GPS: heading, arrow direction and which chest it follows.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include "arrow.hpp"
#include "chests.hpp"
#include "lists.hpp"
#include "repaint.hpp"
#include "voices.hpp"
using namespace chests;

static Chest at(uint64_t id, float x, float z, uint8_t layer = LnLayer_Surface) { return {id, x, 0, z, 0, 0, 0, layer, 0, 0, 0, {}, 0, 0}; }
static bool near(float a, float b) { return std::fabs(std::remainder(a - b, 6.2831853f)) < 0.001f; }

// Where the tip of an arrow is: the drawn pixel furthest from the centre.
static void tip(arrow::Style style, float angle, float &x, float &y) {
    float best = 0;
    arrow::draw(arrow::shape(style), 0, 0, 100, angle, [&](int px, int py, int w, float cover) {
        assert(w > 0 && cover > 0 && cover <= 1);
        for (int i = 0; i < w; i++)
            if (cover > 0.3f && std::hypot(px + i, py) > best) best = std::hypot(px + i, py), x = px + i, y = py;
    });
    assert(best > 90 && best < 103);
}

// What the player is told when the bridge has other lists than the overlay.
static void matching() {
    const std::string save = "Save your game once to start", bridge = "Needs the matching bridge";
    const uint32_t magic[] = {LN_LIVE_MAGIC, LN_QUEST_MAGIC, LN_KOROK_MAGIC};
    const auto says = [](lists::Match &m, uint32_t what, uint32_t list) { const uint32_t p[] = {what, list, 0}; m.packet(p, sizeof(p)); };
    LnStateHeader file{};
    file.magic = LN_STATE_MAGIC, file.version = LN_STATE_VERSION, file.quest_table_id = 2, file.korok_table_id = 3;
    for (uint32_t i = 0; i < 3; i++) {
        lists::Match m;
        m.init(1, 2, 3);
        assert(!m.differs() && m.advice() == save);
        m.file(file);
        assert(m.advice() == save);
        for (uint32_t k = 0; k < 3; k++) says(m, magic[k], k + 1);
        says(m, LN_POS_MAGIC, 9), says(m, LN_CHOICE_MAGIC, 9), m.packet(magic, 4);
        assert(!m.differs());
        says(m, magic[i], 9); // any one of the three lists
        assert(m.differs() && m.advice() == bridge);
        says(m, magic[i], i + 1); // the right bridge was put in
        assert(!m.differs() && m.advice() == save);
    }
    // A file from another bridge: saving helps only if that bridge was replaced since.
    for (int old = 0; old < 3; old++) {
        LnStateHeader h = file;
        (old == 0 ? h.version : old == 1 ? h.quest_table_id : h.korok_table_id)++;
        lists::Match m;
        m.init(1, 2, 3);
        m.file(h);
        assert(!m.differs() && m.advice() == std::string("Save once or update bridge"));
        says(m, LN_LIVE_MAGIC, 1);
        assert(m.advice() == save);
        says(m, LN_LIVE_MAGIC, 9);
        assert(m.advice() == bridge);
    }
}

static void voice_tests() {
    // Minimal LNVM binary with 2 voices: Rauru #1 (sky), Zelda #1 (surface)
    std::vector<uint8_t> buf;
    auto push = [&](const void *p, size_t n) {
        const auto *b = reinterpret_cast<const uint8_t *>(p);
        buf.insert(buf.end(), b, b + n);
    };
    const std::string pool = std::string("\0", 1) + "Sacred Tree" + '\0' + "Great Sky" + '\0' + "Gates" + '\0' + "Castle" + '\0';
    const voices::FileHeader h{{'L', 'N', 'V', 'M'}, 2, uint16_t(pool.size())};
    const voices::Voice v0{10, 1500, 20, 1, 13, LnLayer_Sky, 0, 1, 0};
    const voices::Voice v1{100, 50, -200, 23, 29, LnLayer_Surface, 1, 1, 0};
    push(&h, sizeof(h));
    push(&v0, sizeof(v0));
    push(&v1, sizeof(v1));
    push(pool.data(), pool.size());

    voices::Table tbl;
    assert(tbl.load(buf.data(), buf.size()));
    assert(tbl.all.size() == 2);
    assert(std::string(tbl.text(tbl.all[0].nameOff)) == "Sacred Tree");
    assert(std::string(voices::Table::speakerName(tbl.all[1].speaker)) == "Zelda");
    assert(voices::key(5) == (0x564f4943ULL << 32 | 5u));

    voices::State st;
    assert(st.rev == 0 && st.left(tbl).size() == 2);
    st.toggle(0);
    assert(st.isHeard(0) && st.rev == 1 && st.left(tbl).size() == 1);
    st.toggle(0);
    assert(!st.isHeard(0) && st.rev == 3 && st.left(tbl).size() == 2);

    LnVoicePacket pkt{};
    pkt.magic = LN_VOICE_MAGIC;
    pkt.rev = 4;
    pkt.heard[0] = 0x2u; // bit 1 freshly set
    int fresh = -1;
    assert(st.take(pkt, fresh) && fresh == 1 && st.rev == 4 && st.isHeard(1));
    assert(!st.take(pkt, fresh)); // older/equal rev ignored

    LnVoicePacket out{};
    st.pack(out, 0x12345678u);
    assert(ln_voice_ok(&out, sizeof(out)) && out.cookie == 0x12345678u && out.rev == 4);

    voices::Guide guide;
    const auto allIdx = std::vector<uint16_t>{0, 1};
    assert(guide.pick(tbl, allIdx, {0, 0, 0}, LnLayer_Surface) == 1);
    guide.pin(0);
    assert(guide.pick(tbl, allIdx, {100, 50, -200}, LnLayer_Surface) == 0);
    guide.unpin();
    assert(guide.pick(tbl, allIdx, {100, 50, -200}, LnLayer_Surface) == 1);
    puts("ok voice memories table, sync, and guide");
}

int main() {
    matching();
    voice_tests();
    const float quarter = 1.5707963f;
    assert(near(heading({0, 0, -1}), 0) && near(heading({1, 0, 0}), quarter) && near(heading({0, 0, 1}), 2 * quarter));
    assert(near(heading({0, 1, 0}), 0)); // looking straight up: no usable direction
    // Chest to the east. Facing east it is ahead, facing north it is to the right, facing south to the left.
    const Chest east = at(1, 100, 0);
    float x, y;
    for (int s = 0; s < arrow::StyleCount; s++) {
        // Every style stays in its circle, is the same left and right of its tip, and points the right way.
        float up = -200, side = 0;
        arrow::draw(arrow::shape(arrow::Style(s)), 0, 0, 100, 0, [&](int px, int py, int w, float cover) {
            assert(std::hypot(px, py) < 103 && std::hypot(px + w - 1, py) < 103 && cover > 0 && cover <= 1);
            if (py < -80 && std::abs(px) < 30) up = std::max(up, float(-py)), side += w * cover * (px + w / 2.f);
        });
        assert(up > 90 && std::fabs(side) < 60);
    }
    tip(arrow::Link, bearing({}, east) - heading({1, 0, 0}), x, y);
    assert(y < -90 && std::fabs(x) < 5);
    tip(arrow::Link, bearing({}, east) - heading({0, 0, -1}), x, y);
    assert(x > 90 && std::fabs(y) < 5);
    tip(arrow::Link, bearing({}, east) - heading({0, 0, 1}), x, y);
    assert(x < -90 && std::fabs(y) < 5);

    Table t;
    t.all = {at(1, 100, 0), at(2, -110, 0), at(3, 10, 0, LnLayer_Depths)};
    std::vector<uint16_t> open{0, 1, 2};
    Guide g;
    assert(g.pick(t, open, {}, LnLayer_Surface) == 0);
    assert(g.pick(t, open, {-8, 0, 0}, LnLayer_Surface) == 0);  // other one is barely closer: stay
    assert(g.pick(t, open, {-50, 0, 0}, LnLayer_Surface) == 1); // clearly closer: switch
    assert(g.pick(t, open, {}, -1) == 2);
    assert(g.pick(t, open, {}, LnLayer_Surface) == 0);          // left that layer
    g.pin(1);
    assert(g.pick(t, open, {100, 0, 0}, LnLayer_Depths) == 1);  // a picked chest wins over distance and layer
    open = {0, 2};
    assert(g.pick(t, open, {100, 0, 0}, LnLayer_Surface) == 0); // opened: on to the nearest
    open.clear();
    assert(g.pick(t, open, {}, -1) == -1);
    // The soft edges add up to the arrow's true area at any angle and position.
    for (int i = 0; i < 200; i++) {
        float area = 0;
        arrow::draw(arrow::shape(arrow::Link), 42.f + i * 0.013f, 44.f - i * 0.017f, 27.f, i * 0.0731f, [&](int, int, int w, float cover) { area += w * cover; });
        assert(std::fabs(area - 27.f * 27.f * 0.68f * 1.45f) < 4.f);
    }
    puts("ok gps heading, arrow and target");

    // Chest 120 m under a village, reached through a cave mouth 200 m away (Water Sage Qia's Mask).
    Chest deep = at(9, 3336.9f, -545.7f);
    deep.y = 125;
    deep.door[0] = {3241, 181.5f, -373.5f};
    deep.firstBox = 1, deep.boxCount = 2; // box 0 belongs to another cave
    Table caves;
    caves.all = {at(1, 100, 0), deep};
    caves.boxes = {{{0, 0, 0}, {400, 400, 400}},
                   {{4 * 3230, 4 * 170, -4 * 520}, {4 * 3340, 4 * 200, -4 * 375}},
                   {{4 * 3300, 4 * 115, -4 * 570}, {4 * 3360, 4 * 185, -4 * 500}}};
    WayIn way;
    assert(way.step(caves, 1, {3337, 243, -545}) == 0);  // right above it: to the entrance
    assert(way.step(caves, 1, {3225, 200, -360}) == 0);
    assert(way.step(caves, 1, {3242, 183, -375}) == -1); // through the entrance: to the chest
    assert(way.step(caves, 1, {3320, 175, -520}) == -1);
    assert(way.step(caves, 1, {3320, 204, -450}) == -1); // a little out of the shape: still in
    assert(way.step(caves, 1, {3337, 243, -545}) == 0);  // back up in the village
    assert(way.step(caves, 1, {3320, 204, -450}) == 0);
    assert(WayIn().step(caves, 1, {3300, 190, -450}) == -1); // started deep inside, far from both ends
    assert(WayIn().step(caves, 1, {50, 50, 50}) == 0);   // in another cave
    assert(way.step(caves, 0, {}) == -1);                // in the open
    puts("ok way into caves");

    // Glide: takes the short way round, never overshoots, same speed at any frame rate, snaps on warps.
    const Vec3 nnw{-0.1f, 0, -1}, nne{0.1f, 0, -1};
    Glide slow, fast;
    slow.to({}, nnw, 0); fast.to({}, nnw, 0);
    slow.to({10, 0, 0}, nne, 0.1f);
    for (int i = 0; i < 10; i++) {
        fast.to({10, 0, 0}, nne, 0.01f);
        assert(std::fabs(fast.way()) <= heading(nne) + 0.001f && fast.pos().x > 0 && fast.pos().x < 10);
    }
    assert(near(slow.way(), fast.way()) && std::fabs(slow.pos().x - fast.pos().x) < 0.01f);
    for (int i = 0; i < 100; i++) fast.to({10, 0, 0}, nne, 0.033f);
    assert(near(fast.way(), heading(nne)) && std::fabs(fast.pos().x - 10) < 0.01f);
    Glide south; south.to({}, {0.1f, 0, 1}, 0); south.to({}, {-0.1f, 0, 1}, 0.05f); // across the +-180 seam
    assert(std::fabs(south.way()) > 3.f);
    fast.to({500, 0, 0}, nnw, 0.01f);
    assert(fast.pos().x == 500 && near(fast.way(), heading(nnw)));
    puts("ok smooth arrow");

    // The panel is drawn again only when it would look different.
    constexpr uint64_t ms = 1'000'000;
    Panel p;
    p.arrow = true, p.name = "Zonaite Bow", p.across = "110m SW", p.turn = 1;
    Repaint paint;
    uint64_t now = 5000 * ms;
    int drawn = 0;
    const auto frames = [&](int n, float turnBy = 0) {
        drawn = 0;
        for (int i = 0; i < n; i++) p.turn += turnBy, drawn += paint.due(p, now += 75 * ms, false);
        return drawn;
    };
    assert(frames(1) == 1);                             // the first frame always
    assert(frames(134) == 9);                           // 10 s standing still: once a second, to be safe
    const auto again = [&] { const bool first = frames(1) == 1; return first && frames(1) == 0; };
    p.across = "109m SW"; assert(again());
    p.height = "level"; assert(again());
    p.extra = "Right below you"; assert(again());
    p.hint = "Opened: Zonaite Bow"; assert(again());
    p.hint.clear(); assert(again());                    // the hint goes away
    p.accent = 0xF999; assert(again());                 // position no longer live
    p.back = 0x7000; assert(again());                   // fading
    p.turn += 2.f * 3.14159265f; assert(frames(1) == 0); // a full circle looks the same
    p.turn += 0.01f; assert(again());
    p.arrow = false; assert(again());
    p.arrow = true; assert(again());
    assert(frames(8, 0.001f) >= 2);                     // a slow turn adds up
    assert(frames(1, 0.01f) == 1 && frames(1) == 0);
    assert(paint.due(p, now += 75 * ms, true) && paint.due(p, now += 75 * ms, true)); // under a notification
    assert(frames(1) == 1 && frames(1) == 0);           // once more after it
    now += 300 * ms; assert(frames(1) == 1);            // was not on screen
    puts("ok panel only drawn on changes");
}

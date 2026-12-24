// Checks the GPS: heading, arrow direction and which chest it follows.
#undef NDEBUG
#include <cassert>
#include <cstdio>
#include "chests.hpp"
using namespace chests;

static Chest at(uint64_t id, float x, float z, uint8_t layer = LnLayer_Surface) { return {id, x, 0, z, 0, 0, 0, layer, 0, 0}; }
static bool near(float a, float b) { return std::fabs(std::remainder(a - b, 6.2831853f)) < 0.001f; }

// Where the tip of an arrow is: the drawn pixel furthest from the centre.
static void tip(float angle, float &x, float &y) {
    float best = 0;
    arrow(0, 0, 100, angle, [&](int px, int py, int w) {
        for (int i = 0; i < w; i++)
            if (std::hypot(px + i, py) > best) best = std::hypot(px + i, py), x = px + i, y = py;
    });
    assert(best > 90 && best < 103);
}

int main() {
    const float quarter = 1.5707963f;
    assert(near(heading({0, 0, -1}), 0) && near(heading({1, 0, 0}), quarter) && near(heading({0, 0, 1}), 2 * quarter));
    assert(near(heading({0, 1, 0}), 0)); // looking straight up: no usable direction
    // Chest to the east. Facing east it is ahead, facing north it is to the right, facing south to the left.
    const Chest east = at(1, 100, 0);
    float x, y;
    tip(bearing({}, east) - heading({1, 0, 0}), x, y);
    assert(y < -90 && std::fabs(x) < 5);
    tip(bearing({}, east) - heading({0, 0, -1}), x, y);
    assert(x > 90 && std::fabs(y) < 5);
    tip(bearing({}, east) - heading({0, 0, 1}), x, y);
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
    puts("ok gps heading, arrow and target");
}

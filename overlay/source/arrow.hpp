// The GPS arrow: its styles, and filling a shape with soft edges. No console code, see tests/.
#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace arrow {

struct Point { float x, y; };
using Outline = std::vector<Point>;
using Shape = std::vector<Outline>; // in a circle of radius 1, pointing up (y down); overlaps are holes

enum Style { Link, Zonai, Sheikah, StyleCount };
inline constexpr const char *StyleName[StyleCount] = {"Link", "Zonai", "Sheikah"};

// Part of a ring from angle a to b (radians, clockwise from up). The ends taper to `tip` of the width.
inline Outline band(Point c, float inner, float outer, float a, float b, float tip = 1.f) {
    constexpr int Steps = 20;
    const float mid = (inner + outer) / 2, half = (outer - inner) / 2;
    Outline o;
    for (int side = 0; side < 2; side++)
        for (int i = 0; i <= Steps; i++) {
            const float t = float(side ? Steps - i : i) / Steps, at = a + (b - a) * t;
            const float w = half * (tip + (1 - tip) * std::sin(3.14159265f * t));
            const float r = mid + (side ? -w : w);
            o.push_back({c.x + r * std::sin(at), c.y - r * std::cos(at)});
        }
    return o;
}

inline Outline disc(Point c, float r) { return band(c, 0, r, 0, 2 * 3.14159265f); }

inline Outline mirrored(Outline o) {
    for (Point &p : o) p.x = -p.x;
    return o;
}

// An eye: two arcs that meet in points left and right.
inline Outline eye(Point c, float w, float h) {
    constexpr int Steps = 16;
    Outline o;
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < Steps; i++) {
            const float x = (side ? -1 : 1) * (2.f * i / Steps - 1), y = (side ? 1 : -1) * (1 - x * x);
            o.push_back({c.x + w * x, c.y + h * y});
        }
    return o;
}

// A drop hanging from `top` to `bottom`.
inline Outline drop(float top, float bottom, float w) {
    constexpr int Steps = 16;
    Outline o = {{0.035f, top}};
    for (int i = 0; i <= Steps; i++) {
        const float at = (1.16f * i / Steps - 0.08f) * 3.14159265f;
        o.push_back({w * std::cos(at), bottom - w + w * std::sin(at)});
    }
    o.push_back({-0.035f, top});
    return o;
}

inline Shape make(Style style) {
    switch (style) {
    case Zonai: { // two hooked blades
        const Outline blade = {{0.000f, -1.000f}, {0.571f, -0.125f}, {0.318f, 0.134f}, {0.326f, 0.264f}, {0.411f, 0.345f},
                               {0.468f, 0.247f}, {0.701f, 0.004f}, {0.867f, 0.296f}, {0.420f, 0.620f}, {0.050f, 0.199f}};
        return {blade, mirrored(blade)};
    }
    case Sheikah: { // the eye with its three spikes, the middle one larger: it is the pointer
        const Outline spike = {{0.64f, -0.56f}, {0.65f, -0.16f}, {0.4f, -0.31f}};
        const Point c = {0, 0.1f};
        return {
            {{0, -1}, {0.32f, -0.38f}, {-0.32f, -0.38f}},
            spike, mirrored(spike),
            eye(c, 0.72f, 0.42f), eye(c, 0.55f, 0.3f), disc(c, 0.23f), disc(c, 0.11f),
            disc({0.82f, 0.08f}, 0.09f), disc({-0.82f, 0.08f}, 0.09f),
            drop(0.56f, 1, 0.12f),
        };
    }
    default: // Link's arrow on the map
        return {{{0, -1}, {0.68f, 0.67f}, {0, 0.45f}, {-0.68f, 0.67f}}};
    }
}

inline const Shape &shape(Style style) {
    static const Shape all[StyleCount] = {make(Link), make(Zonai), make(Sheikah)};
    return all[style];
}

// Draws `s` with radius r (at most 120), turned clockwise by `angle`, with soft edges.
// emit(x, y, width, cover): cover is how much of those pixels the shape fills, above 0 to 1.
template <typename F>
void draw(const Shape &s, float cx, float cy, float r, float angle, F emit) {
    static constexpr int Lines = 8, Max = 256; // sample lines per pixel row, widest shape
    const float sn = std::sin(angle), cs = std::cos(angle);
    struct Edge { float x0, y0, x1, y1; };
    static std::vector<Edge> edges; // kept between frames
    static std::vector<float> cut;
    edges.clear();
    const auto place = [&](Point p) { return Point{cx + r * (p.x * cs - p.y * sn), cy + r * (p.x * sn + p.y * cs)}; };
    for (const Outline &o : s)
        for (size_t i = 0; i < o.size(); i++) {
            const Point a = place(o[i]), b = place(o[(i + 1) % o.size()]);
            if (a.y != b.y) edges.push_back({a.x, a.y, b.x, b.y});
        }
    const int left = static_cast<int>(std::floor(cx - r)) - 1;
    const int width = std::min(static_cast<int>(std::ceil(2 * r)) + 3, Max);
    for (int y = static_cast<int>(std::floor(cy - r)); y <= static_cast<int>(std::ceil(cy + r)); y++) {
        float cover[Max] = {};
        for (int line = 0; line < Lines; line++) {
            const float at = y + (line + 0.5f) / Lines;
            cut.clear();
            for (const Edge &e : edges)
                if ((e.y0 <= at) != (e.y1 <= at)) cut.push_back(e.x0 + (at - e.y0) * (e.x1 - e.x0) / (e.y1 - e.y0));
            std::sort(cut.begin(), cut.end());
            for (size_t i = 0; i + 1 < cut.size(); i += 2) {
                const float from = std::clamp(cut[i] - left, 0.f, float(width)), to = std::clamp(cut[i + 1] - left, 0.f, float(width));
                for (int x = static_cast<int>(from); x < width && x < to; x++)
                    cover[x] += (std::min(to, x + 1.f) - std::max(from, float(x))) / Lines;
            }
        }
        for (int x = 0; x < width;) {
            const bool full = cover[x] > 0.995f;
            int end = x + 1;
            while (full && end < width && cover[end] > 0.995f) end++;
            if (cover[x] > 0.f) emit(left + x, y, end - x, full ? 1.f : std::min(cover[x], 1.f));
            x = end;
        }
    }
}

} // namespace arrow

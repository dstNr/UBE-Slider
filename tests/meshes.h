#pragma once

#include "ubeconv.h"

#include <cmath>
#include <cstdint>
#include <functional>
#include <vector>

// Shared synthetic test meshes (header-only).
struct Mesh {
    std::vector<nifly::Vector3> verts;
    std::vector<nifly::Triangle> tris;
};

// UV sphere of radius r around the origin, `flip` reverses the winding, `open` leaves out the bottom cap.
inline Mesh SphereMesh(float r, int rings, int segments, bool flip = false, bool open = false) {
    constexpr float pi = 3.14159265f;
    std::vector<nifly::Vector3> v{nifly::Vector3(0, 0, r), nifly::Vector3(0, 0, -r)};
    for (int i = 1; i < rings; ++i) {
        const float a = pi * static_cast<float>(i) / rings;
        for (int j = 0; j < segments; ++j) {
            const float b = 2 * pi * static_cast<float>(j) / segments;
            v.emplace_back(r * std::sin(a) * std::cos(b), r * std::sin(a) * std::sin(b), r * std::cos(a));
        }
    }
    const auto at = [&](int ring, int j) { return static_cast<std::uint16_t>(2 + (ring - 1) * segments + j % segments); };
    std::vector<nifly::Triangle> t;
    const auto add = [&](std::uint16_t a, std::uint16_t b, std::uint16_t c) { t.emplace_back(a, flip ? c : b, flip ? b : c); };
    for (int j = 0; j < segments; ++j) {
        add(0, at(1, j), at(1, j + 1));
        if (!open) add(1, at(rings - 1, j + 1), at(rings - 1, j));
        for (int i = 1; i < rings - 1; ++i) {
            add(at(i, j), at(i + 1, j), at(i + 1, j + 1));
            add(at(i, j), at(i + 1, j + 1), at(i, j + 1));
        }
    }
    return {std::move(v), std::move(t)};
}

// n x n vertex grid in the x/y plane, starting at (0, 0) with spacing `step` (vertex index = iy * n + ix),
// z = height(x, y), two triangles per cell, wound so that the normal points to +z.
inline Mesh GridMesh(int n, float step, const std::function<float(float, float)>& height) {
    Mesh m;
    for (int iy = 0; iy < n; ++iy)
        for (int ix = 0; ix < n; ++ix) {
            const float x = static_cast<float>(ix) * step;
            const float y = static_cast<float>(iy) * step;
            m.verts.emplace_back(x, y, height(x, y));
        }
    const auto at = [&](int ix, int iy) { return static_cast<std::uint16_t>(iy * n + ix); };
    for (int iy = 0; iy + 1 < n; ++iy)
        for (int ix = 0; ix + 1 < n; ++ix) {
            m.tris.emplace_back(at(ix, iy), at(ix + 1, iy), at(ix + 1, iy + 1));
            m.tris.emplace_back(at(ix, iy), at(ix + 1, iy + 1), at(ix, iy + 1));
        }
    return m;
}

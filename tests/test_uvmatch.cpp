#include "check.h"
#include "ubeconv.h"

using namespace ubeconv;
using nifly::Vector2;

namespace {
    // Unit square [0.2, 0.8]^2 as two triangles.
    UVLayout Square(float x0 = 0.2f, float y0 = 0.2f, float size = 0.6f) {
        UVLayout l;
        l.uvs = {{x0, y0}, {x0 + size, y0}, {x0 + size, y0 + size}, {x0, y0 + size}};
        l.tris = {{0, 1, 2}, {0, 2, 3}};
        return l;
    }

    // Each triangle split into four (midpoints): same layout, four times the triangles.
    UVLayout Subdivided(const UVLayout& in) {
        UVLayout out;
        out.uvs = in.uvs;
        auto mid = [&](std::uint32_t a, std::uint32_t b) {
            out.uvs.emplace_back((out.uvs[a].u + out.uvs[b].u) / 2, (out.uvs[a].v + out.uvs[b].v) / 2);
            return static_cast<std::uint32_t>(out.uvs.size() - 1);
        };
        for (const auto& t : in.tris) {
            const auto ab = mid(t[0], t[1]), bc = mid(t[1], t[2]), ca = mid(t[2], t[0]);
            out.tris.push_back({t[0], ab, ca});
            out.tris.push_back({ab, t[1], bc});
            out.tris.push_back({ca, bc, t[2]});
            out.tris.push_back({ab, bc, ca});
        }
        return out;
    }
}

TEST(UVLayoutIoU_IdenticalIsOne) {
    CHECK_NEAR(UVLayoutIoU(Square(), Square()), 1.0f, 1e-6f);
}

TEST(UVLayoutIoU_ReversedWindingCounts) {
    auto rev = Square();
    for (auto& t : rev.tris) std::swap(t[1], t[2]);
    CHECK_NEAR(UVLayoutIoU(rev, Square()), 1.0f, 1e-6f);
}

TEST(UVLayoutIoU_TessellationDoesNotMatter) {
    CHECK(UVLayoutIoU(Subdivided(Subdivided(Square())), Square()) > 0.98f);
}

TEST(UVLayoutIoU_DisjointIsLow) {
    CHECK(UVLayoutIoU(Square(0.0f, 0.0f, 0.3f), Square(0.6f, 0.6f, 0.3f)) < 0.1f);
}

TEST(UVLayoutIoU_HalfLayoutIsRejected) {
    auto half = Square();
    half.tris.resize(1);
    const float iou = UVLayoutIoU(half, Square());
    CHECK(iou > 0.4f);
    CHECK(iou < 0.6f);
}

TEST(UVLayoutIoU_EmptySideIsZero) {
    CHECK(UVLayoutIoU(UVLayout{}, Square()) == 0.0f);
    CHECK(UVLayoutIoU(Square(), UVLayout{}) == 0.0f);
}

TEST(UVLayoutIoU_BadIndicesAreSkipped) {
    auto bad = Square();
    bad.tris.push_back({0, 1, 99});
    CHECK_NEAR(UVLayoutIoU(bad, Square()), 1.0f, 1e-6f);
}

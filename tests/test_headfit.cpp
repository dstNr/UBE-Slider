#include "check.h"

#include "ubeconv.h"

#include <cmath>

using namespace ubeconv;

namespace {
    // UV sphere of radius r around the origin, `flip` reverses the winding, `open` leaves out the bottom cap.
    HeadSurface Sphere(float r, bool flip = false, bool open = false) {
        constexpr int rings = 48, segments = 96;
        constexpr float pi = 3.14159265f;
        std::vector<Vector3> v{Vector3(0, 0, r), Vector3(0, 0, -r)};
        for (int i = 1; i < rings; ++i) {
            const float a = pi * static_cast<float>(i) / rings;
            for (int j = 0; j < segments; ++j) {
                const float b = 2 * pi * static_cast<float>(j) / segments;
                v.emplace_back(r * std::sin(a) * std::cos(b), r * std::sin(a) * std::sin(b), r * std::cos(a));
            }
        }
        const auto at = [](int ring, int j) { return static_cast<std::uint16_t>(2 + (ring - 1) * segments + j % segments); };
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
        return HeadSurface(std::move(v), t);
    }
    float Length(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
}  // namespace

TEST(PointIndex_NearestKeepsExactHitAndNeighbours) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(5, 0, 0)});
    const auto n = idx.Nearest(Vector3(0, 0, 0), 2);
    CHECK(n.size() == 2);
    CHECK(n[0] == 0);
    CHECK(n[1] == 1);
}

TEST(HeadSurface_HeightIsSignedDistance) {
    const auto head = Sphere(10.0f);
    Vector3 n;
    CHECK_NEAR(head.Height(Vector3(0.3f, 0.2f, 10.5f), &n), 0.5f, 0.03f);
    CHECK(n.z > 0.99f);
    CHECK_NEAR(head.Height(Vector3(6.0f, 0.0f, 0.0f)), -4.0f, 0.03f);
}

TEST(HeadSurface_ReversedWindingStillPointsOut) {
    CHECK_NEAR(Sphere(10.0f, true).Height(Vector3(0.0f, 10.5f, 0.0f)), 0.5f, 0.03f);
}

TEST(HeadSurface_OpenEdgeHasNoHeight) {
    const auto head = Sphere(10.0f, false, true);
    CHECK(std::isnan(head.Height(Vector3(0.0f, 0.0f, -12.0f))));
    CHECK_NEAR(head.Height(Vector3(0.0f, 0.0f, 10.5f)), 0.5f, 0.03f);
    const auto o = FitOffset(head, Vector3(0.0f, 0.0f, -12.0f), 1.0f, 2.0f, 6.0f);
    CHECK(o.x == 0.0f && o.y == 0.0f && o.z == 0.0f);
}

TEST(FitOffset_KeepsTheHeightOverTheNewHead) {
    const auto vanilla = Sphere(10.0f), ube = Sphere(11.0f);
    for (const auto& p : {Vector3(0.1f, 0.2f, 10.01f), Vector3(7.08f, 0.0f, 7.08f), Vector3(0.0f, -9.5f, 0.0f)}) {
        const float h = vanilla.Height(p);
        CHECK_NEAR(ube.Height(p + FitOffset(ube, p, h, 2.0f, 6.0f)), h, 0.005f);
    }
}

TEST(FitOffset_FadesOverTheHeight) {
    const auto ube = Sphere(11.0f);
    const auto far = FitOffset(ube, Vector3(0.0f, 0.0f, 17.0f), 7.0f, 2.0f, 6.0f);
    CHECK(far.x == 0.0f && far.y == 0.0f && far.z == 0.0f);
    // 4 above the vanilla head, 3 above the UBE head: halfway in the fade, half of the 1 unit move.
    CHECK_NEAR(Length(FitOffset(ube, Vector3(0.0f, 0.0f, 14.0f), 4.0f, 2.0f, 6.0f)), 0.5f, 0.02f);
}

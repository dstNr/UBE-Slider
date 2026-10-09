#include "check.h"

#include "ubeconv.h"

#include <cmath>

using namespace ubeconv;

namespace {
    // Fibonacci sphere: n evenly spread points of radius r around the origin.
    std::vector<Vector3> Sphere(std::size_t n, float r) {
        std::vector<Vector3> out;
        const float golden = 2.39996323f;
        for (std::size_t i = 0; i < n; ++i) {
            const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
            const float s = std::sqrt(1.0f - y * y);
            const float a = golden * static_cast<float>(i);
            out.emplace_back(r * s * std::cos(a), r * y, r * s * std::sin(a));
        }
        return out;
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

TEST(HeadFit_SurfacePointMovesOntoTheUbeHead) {
    const HeadFit fit(Sphere(500, 10.0f), Sphere(8000, 11.0f));
    const Vector3 p(0.0f, 0.0f, 10.0f);  // on the vanilla sphere, between vertices
    CHECK_NEAR(Length(p + fit.Offset(p, 2.0f, 6.0f)), 11.0f, 0.15f);
}

TEST(HeadFit_FarPointStays) {
    const HeadFit fit(Sphere(500, 10.0f), Sphere(8000, 11.0f));
    const auto o = fit.Offset(Vector3(0.0f, 0.0f, 17.0f), 2.0f, 6.0f);
    CHECK(o.x == 0.0f && o.y == 0.0f && o.z == 0.0f);
}

TEST(HeadFit_FadeHalfwayGivesHalf) {
    const HeadFit fit(Sphere(500, 10.0f), Sphere(8000, 11.0f));
    // About 4 units off the vanilla sphere: halfway between fadeStart 2 and fadeEnd 6.
    CHECK_NEAR(Length(fit.Offset(Vector3(0.0f, 0.0f, 14.0f), 2.0f, 6.0f)), 0.5f, 0.1f);
}

TEST(HeadFit_SmoothingLimitsJumps) {
    const auto vanilla = Sphere(500, 10.0f);
    auto ube = Sphere(8000, 11.0f);
    ube.push_back(vanilla[0] * 1.05f);  // one UBE vertex just above vanilla vertex 0: raw offset 0.5 there, ~1 elsewhere
    const HeadFit sharp(vanilla, ube, 1);
    const HeadFit smooth(vanilla, ube, 16);
    CHECK(Length(sharp.Offset(vanilla[0], 2.0f, 6.0f)) < 0.6f);
    CHECK(Length(smooth.Offset(vanilla[0], 2.0f, 6.0f)) > 0.85f);
}

#include "check.h"
#include "ubeconv.h"

using namespace ubeconv;
using nifly::Vector2;

namespace {
    std::vector<Vector2> Grid() {
        std::vector<Vector2> g;
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 10; ++x) g.emplace_back(x / 10.0f, y / 10.0f);
        return g;
    }
}

TEST(MatchUVs_IdenticalLayouts) {
    const auto m = MatchUVs(Grid(), Grid(), 0.001f);
    CHECK_NEAR(m.aInB, 1.0f, 1e-6f);
    CHECK_NEAR(m.bInA, 1.0f, 1e-6f);
    CHECK(UVCompatible(m, 0.98f));
}

TEST(MatchUVs_SmallShiftWithinDistance) {
    auto shifted = Grid();
    for (auto& p : shifted) p.u += 0.0005f;
    CHECK(UVCompatible(MatchUVs(shifted, Grid(), 0.001f), 0.98f));
    CHECK(!UVCompatible(MatchUVs(shifted, Grid(), 0.0001f), 0.98f));
}

TEST(MatchUVs_SubsetIsNotCompatible) {
    auto half = Grid();
    half.resize(50);
    const auto m = MatchUVs(half, Grid(), 0.001f);
    CHECK_NEAR(m.aInB, 1.0f, 1e-6f);  // every point of the subset has a partner
    CHECK_NEAR(m.bInA, 0.5f, 1e-6f);  // half of the full layout has none
    CHECK(!UVCompatible(m, 0.98f));
}

TEST(MatchUVs_MirroredIsNotCompatible) {
    std::vector<Vector2> a{{0.1f, 0.2f}, {0.3f, 0.7f}, {0.15f, 0.9f}};
    std::vector<Vector2> mirrored;
    for (const auto& p : a) mirrored.emplace_back(1.0f - p.u, p.v);
    CHECK(!UVCompatible(MatchUVs(a, mirrored, 0.001f), 0.98f));
}

TEST(MatchUVs_EmptySideIsZero) {
    const auto m = MatchUVs({}, Grid(), 0.001f);
    CHECK(m.aInB == 0.0f);
    CHECK(m.bInA == 0.0f);
    CHECK(!UVCompatible(m, 0.0f));
}

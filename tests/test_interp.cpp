#include "check.h"

#include "ubeconv.h"

using namespace ubeconv;

TEST(PointIndex_ExactHitTakesThatPointOnly) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(10, 0, 0), Vector3(0, 10, 0)});
    const auto hits = idx.Query(Vector3(10, 0, 0), 8);
    CHECK(hits.size() == 1);
    CHECK(hits[0].index == 1);
    CHECK_NEAR(hits[0].weight, 1.0f, 1e-6f);
}

TEST(PointIndex_MidpointSplitsEvenly) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(2, 0, 0)});
    const auto hits = idx.Query(Vector3(1, 0, 0), 2);
    CHECK(hits.size() == 2);
    CHECK_NEAR(hits[0].weight, 0.5f, 1e-5f);
    CHECK_NEAR(hits[1].weight, 0.5f, 1e-5f);
}

TEST(PointIndex_KLargerThanCloud) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(1, 0, 0)});
    CHECK(idx.Query(Vector3(0.3f, 0, 0), 8).size() == 2);
}

TEST(Blend_WeightsSparseOffsets) {
    SparseDiff d;
    d[0] = Vector3(0, 0, 2);  // index 1 has no entry: counts as zero
    const std::vector<PointIndex::Hit> hits{{0, 0.25f}, {1, 0.75f}};
    CHECK_NEAR(Blend(hits, d).z, 0.5f, 1e-6f);
}

TEST(DetectRefSign_PicksDirectionTowardsTarget) {
    std::vector<Vector3> base;
    SparseDiff up;
    std::vector<Vector3> above, below;
    for (int i = 0; i < 64; ++i) {
        const float x = static_cast<float>(i % 8), y = static_cast<float>(i / 8);
        base.emplace_back(x, y, 0.0f);
        up[static_cast<std::uint32_t>(i)] = Vector3(0, 0, 1);
        above.emplace_back(x, y, 1.0f);
        below.emplace_back(x, y, -1.0f);
    }
    CHECK(DetectRefSign(base, up, PointIndex(above)) > 0.0f);
    CHECK(DetectRefSign(base, up, PointIndex(below)) < 0.0f);
}

TEST(KeepMap_RenumbersSurvivors) {
    const auto map = KeepMap(5, {1, 3});
    CHECK(map.size() == 5);
    CHECK(map[0] == 0 && map[1] == -1 && map[2] == 1 && map[3] == -1 && map[4] == 2);
}

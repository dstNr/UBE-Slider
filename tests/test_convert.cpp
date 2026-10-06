#include "check.h"

#include "ubeconv.h"

using namespace ubeconv;

TEST(MorphsFor_BlendsAndDropsNegligible) {
    std::map<std::string, SparseDiff> sliders;
    sliders["Breasts"][0] = Vector3(0, 0, 1);
    sliders["Tiny"][0] = Vector3(0, 0, 1e-7f);
    // vertex 0 sits fully on body point 0, vertex 1 has no neighbour with an offset
    const std::vector<std::vector<PointIndex::Hit>> hits{{{0, 1.0f}}, {{5, 1.0f}}};
    const auto ts = MorphsFor("Cuirass", hits, sliders, [](const Vector3& v) { return v; });
    CHECK(ts.name == "Cuirass");
    CHECK(ts.morphs.size() == 1);
    CHECK(ts.morphs[0].name == "Breasts");
    CHECK(ts.morphs[0].diff.size() == 1);
    CHECK_NEAR(ts.morphs[0].diff.at(0).z, 1.0f, 1e-6f);
}

TEST(SetBodyTri_ReplacesAndRemoves) {
    nifly::NifFile nif;
    nif.Create(nifly::NiVersion::getSK());
    SetBodyTri(nif, "a.tri");
    SetBodyTri(nif, "b.tri");
    auto count = [&] {
        int n = 0;
        for (auto& ref : nif.GetRootNode()->extraDataRefs) {
            auto* e = nif.GetHeader().GetBlock<nifly::NiStringExtraData>(ref);
            if (e && e->name.get() == "BODYTRI") {
                ++n;
                CHECK(e->stringData.get() == "b.tri");
            }
        }
        return n;
    };
    CHECK(count() == 1);
    SetBodyTri(nif, "");
    CHECK(count() == 0);
}

TEST(DistanceOf_ByIndexAndNearest) {
    const std::vector<Vector3> a{Vector3(0, 0, 0), Vector3(1, 0, 0)};
    const std::vector<Vector3> same{Vector3(0, 0, 1), Vector3(1, 0, 3)};
    const auto r = DistanceOf("S", a, same);
    CHECK(r.byIndex);
    CHECK_NEAR(r.mean, 2.0f, 1e-5f);
    CHECK_NEAR(r.max, 3.0f, 1e-5f);
    const std::vector<Vector3> other{Vector3(0, 0, 0.5f), Vector3(5, 5, 5), Vector3(9, 9, 9)};
    const auto n = DistanceOf("S", a, other);
    CHECK(!n.byIndex);
    CHECK_NEAR(n.max, 1.118034f, 1e-4f);  // (1,0,0) -> (0,0,0.5)
}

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

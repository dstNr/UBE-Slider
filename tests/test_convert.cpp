#include "check.h"

#include "ubeconv.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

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

TEST(SignedDistances_PlaneInsideOutside) {
    std::vector<Vector3> body, normals;
    for (int i = 0; i < 25; ++i) {
        body.emplace_back(static_cast<float>(i % 5), static_cast<float>(i / 5), 0.0f);
        normals.emplace_back(0.0f, 0.0f, 1.0f);
    }
    const auto d = SignedDistances({Vector3(2, 2, 1.0f), Vector3(2, 2, -0.5f), Vector3(1, 3, 0.0f)}, body, normals);
    CHECK(d.size() == 3);
    CHECK_NEAR(d[0], 1.0f, 1e-5f);
    CHECK_NEAR(d[1], -0.5f, 1e-5f);
    CHECK_NEAR(d[2], 0.0f, 1e-5f);
    CHECK(SignedDistances({Vector3(0, 0, 0)}, {}, {}).empty());
}

TEST(MergeBodies_ConcatenatesNormals) {
    SliderBody a, b;
    a.base = {Vector3(0, 0, 0)};
    a.normals = {Vector3(0, 0, 1)};
    b.base = {Vector3(1, 0, 0), Vector3(2, 0, 0)};
    b.normals = {Vector3(1, 0, 0), Vector3(0, 1, 0)};
    const auto m = MergeBodies({&a, &b});
    CHECK(m.normals.size() == 3);
    CHECK_NEAR(m.normals[0].z, 1.0f, 1e-6f);
    CHECK_NEAR(m.normals[1].x, 1.0f, 1e-6f);
    CHECK_NEAR(m.normals[2].y, 1.0f, 1e-6f);
}

TEST(TopSeam_FindsTheOpenLoopAtTheTop) {
    // An open tube from z 0 to z 2 in rings of four; the top ring has a split vertex (a UV seam) at the same position.
    std::vector<Vector3> v;
    for (int z = 0; z <= 2; ++z)
        for (const auto& [x, y] : {std::pair{1, 0}, std::pair{0, 1}, std::pair{-1, 0}, std::pair{0, -1}})
            v.emplace_back(float(x), float(y), float(z) + 0.1f * x);  // slanted rings
    v.push_back(v[8]);  // index 12: the split copy of vertex 8
    std::vector<nifly::Triangle> tris;
    for (std::uint16_t r = 0; r < 2; ++r)
        for (std::uint16_t k = 0; k < 4; ++k) {
            const std::uint16_t a = r * 4 + k, b = r * 4 + (k + 1) % 4;
            const std::uint16_t c = a + 4, d = (r == 1 && b == 4) ? 12 : b + 4;
            tris.push_back({a, b, d});
            tris.push_back({a, d, c});
        }
    const auto seam = TopSeam(v, tris);
    CHECK(seam == std::vector<std::uint32_t>({8, 9, 10, 11, 12}));
    CHECK(TopSeam(v, {}).empty());
}

TEST(MergeBodies_KeepsTheNeckOfTheHighestBody) {
    SliderBody low, high;
    low.base = {Vector3(0, 0, 0), Vector3(0, 0, 1)};
    low.neck = {1};
    high.base = {Vector3(0, 0, 5)};
    high.neck = {0};
    CHECK(MergeBodies({&low, &high}).neck == std::vector<std::uint32_t>({2}));
    CHECK(MergeBodies({&high, &low}).neck == std::vector<std::uint32_t>({0}));
}

TEST(IsBodyTexture_IncludesUbe) {
    CHECK(IsBodyTexture("textures\\actors\\character\\female\\femalebody_1.dds"));
    CHECK(IsBodyTexture("Textures/!UBE/Body/FemaleBody_1_d.dds"));
    CHECK(IsBodyTexture("textures\\!ube\\body\\femalehands_1_d.dds"));
    CHECK(!IsBodyTexture("textures\\armor\\shlh\\cuirass_d.dds"));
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

// Runs only where the (non-redistributable) test data is unpacked; see docs/TESTING-pending.md (test-data layout).
TEST(Integration_CuirassKeepsClearance) {
    const char* root = std::getenv("UBECOMP_TESTDATA");
    if (!root) {
        std::printf("  skipped: UBECOMP_TESTDATA not set\n");
        return;
    }
    const std::filesystem::path d(root);
    const std::vector<std::filesystem::path> roots{d / "ube/0base/CalienteTools/Bodyslide", d / "refs/CalienteTools/Bodyslide"};
    const auto src = d / "shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif";
    const auto out = std::filesystem::temp_directory_path() / "ubeconv_it_cuirass.nif";
    const auto assets = LoadAssets(roots);
    const auto outTri = std::filesystem::path(out).replace_extension(".tri");
    ConvertOptions opt;
    opt.bodyTriPath = "armor\\test\\cuirass.tri";
    const auto r = Convert(*assets, src, out, outTri, opt);
    CHECK(!r.replacedBody.empty());
    {
        const auto tri = ReadTri(outTri);
        for (const char* name : {"BaseShape", "Cuirass"}) {
            const TriShape* t = nullptr;
            for (const auto& ts : tri) if (ts.name == name) t = &ts;
            CHECK(t && !t->morphs.empty());
        }
        nifly::NifFile nif;
        CHECK(nif.Load(out) == 0);
        const auto* base = nif.FindBlockByName<nifly::NiShape>("BaseShape");
        CHECK(base && base->GetNumVertices() > 0 && base->GetNumVertices() < assets->torso.base.size());
        std::string bodyTri;
        auto* root = nif.GetRootNode();
        if (root) {
            for (auto& ref : root->extraDataRefs) {
                auto* e = nif.GetHeader().GetBlock<nifly::NiStringExtraData>(ref);
                if (e && e->name.get() == "BODYTRI") bodyTri = e->stringData.get();
            }
        }
        CHECK(bodyTri == opt.bodyTriPath);
    }
    const auto before = Clearance(src, assets->ref);
    const auto after = Clearance(out, assets->ube);
    const auto find = [](const std::vector<ShapeClearance>& v) -> const ShapeClearance* {
        for (const auto& c : v) if (c.shape == "Cuirass") return &c;
        return nullptr;
    };
    const auto* a = find(before);
    const auto* b = find(after);
    CHECK(a && b && a->distances.size() == b->distances.size() && !a->distances.empty());
    if (!a || !b || a->distances.size() != b->distances.size()) return;
    std::size_t insideA = 0, insideB = 0;
    double change = 0.0;
    for (std::size_t i = 0; i < a->distances.size(); ++i) {
        insideA += a->distances[i] < -kInsideTolerance;
        insideB += b->distances[i] < -kInsideTolerance;
        change += std::abs(a->distances[i] - b->distances[i]);
    }
    const std::size_t slack = std::max<std::size_t>(5, a->distances.size() / 100);
    CHECK(insideB <= insideA + slack);
    CHECK(change / static_cast<double>(a->distances.size()) < 0.1);
    std::error_code ec;
    std::filesystem::remove(out, ec);
    std::filesystem::remove(outTri, ec);
}

#include "FitMeasure.h"
#include "check.h"
#include "meshes.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>

using namespace ubeconv;

namespace {
    FitMesh Named(const char* name, Mesh m) { return {name, std::move(m.verts), std::move(m.tris)}; }
    FitMesh Moved(FitMesh m, const Vector3& d) {
        for (auto& v : m.verts) v += d;
        return m;
    }
    // Skin with a small bump that lies inside one face of the coarse cloth.
    Mesh BumpySkin() {
        return GridMesh(41, 0.1f, [](float x, float y) { return std::hypot(x - 1.3f, y - 0.6f) < 0.4f ? 0.3f : 0.0f; });
    }
    FitMesh Cloth(float z) { return Named("cloth", GridMesh(3, 2.0f, [z](float, float) { return z; })); }
    int Count(const std::vector<bool>& v) { return static_cast<int>(std::ranges::count(v, true)); }
    // Folds everything beyond x = 2 up by 45 degrees.
    FitMesh Folded(FitMesh m) {
        for (auto& v : m.verts)
            if (v.x > 2.0f) v = Vector3(2.0f + (v.x - 2.0f) * 0.70711f, v.y, v.z + (v.x - 2.0f) * 0.70711f);
        return m;
    }
}

TEST(ParallelFor_VisitsEachOnceAndPassesExceptionsOn) {
    std::vector<int> seen(1000, 0);
    ParallelFor(seen.size(), [&](std::size_t i) { ++seen[i]; });
    CHECK(std::ranges::count(seen, 1) == 1000);
    bool threw = false;
    try {
        ParallelFor(100, [](std::size_t i) { if (i == 50) throw std::runtime_error("x"); });
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(SkinThrough_FindsABumpBetweenTheVertices) {
    const auto m = BumpySkin();
    const HeadSurface skin(m.verts, m.tris);
    CHECK(Count(SkinThrough(Cloth(0.1f), skin)) >= 1);
    CHECK(Count(SkinThrough(Cloth(0.5f), skin)) == 0);
}

// Where the skin is cut away the closest skin is the other side of the body, and the point seems to lie deep inside it.
TEST(SkinThrough_SkinFarAwayIsNotThrough) {
    const auto back = GridMesh(41, 0.1f, [](float, float) { return 10.0f; });  // faces up, away from the origin
    CHECK(Count(SkinThrough(Cloth(4.0f), HeadSurface(back.verts, back.tris))) == 0);
    CHECK(Count(SkinThrough(Cloth(9.0f), HeadSurface(back.verts, back.tris))) > 0);
}

// The skin of a body ends at the neck and the wrists: whether a lining lies inside it there is told by the skin beside it.
TEST(SkinThrough_GoesOnPastTheSkinsBorder) {
    const auto body = GridMesh(41, 0.1f, [](float, float) { return 10.0f; });
    const HeadSurface skin(body.verts, body.tris);
    CHECK(Count(SkinThrough(Moved(Cloth(9.5f), {5, 0, 0}), skin)) > 0);
    CHECK(Count(SkinThrough(Moved(Cloth(10.5f), {5, 0, 0}), skin)) == 0);
}

TEST(SkinShows_NotUnderASolidLayer) {
    const auto up = [](FitMesh m) { return Moved(std::move(m), {0, 0, 10}); };  // HeadSurface: outside is away from the origin
    const auto m = up(Named("skin", GridMesh(41, 0.1f, [](float x, float y) {
        return 0.3f * std::exp(-(std::pow(x - 1.3f, 2.0f) + std::pow(y - 0.6f, 2.0f)) / 0.15f);
    })));
    const HeadSurface skin(m.verts, m.tris);
    const auto lining = up(Cloth(0.1f));
    auto coat = up(Cloth(0.5f));
    const auto shows = [&](const std::vector<FitMesh>& armor) { return Count(SkinShows(armor, skin).front()); };
    CHECK(shows({lining}) > 0);
    CHECK(shows({lining, coat}) == 0);
    CHECK(shows({lining, up(Cloth(-0.5f))}) > 0);  // under the skin it hides nothing
    CHECK(shows({lining, up(Cloth(5.0f))}) > 0);   // so far out it is seen under
    coat.solid = false;
    CHECK(shows({lining, coat}) > 0);
    // Skin the outfit cuts away is not there to be seen.
    CHECK(Count(SkinShows({lining}, skin, std::vector<bool>(m.verts.size(), true)).front()) == 0);
    CHECK(Count(SkinShows({lining}, skin, std::vector<bool>(m.verts.size(), false)).front()) > 0);
}

TEST(MeasureEdges_IgnoresChangesTooSmallToSee) {
    const auto fine = Named("g", GridMesh(5, 0.06f, [](float, float) { return 0.0f; }));
    auto wide = fine;
    for (auto& v : wide.verts) v.x *= 1.5f;
    CHECK(MeasureEdges(fine, wide).stretched == 0 && MeasureEdges(fine, wide).maxStretch == 0.0f);
    for (auto& v : wide.verts) v.x *= 3.0f;
    CHECK(MeasureEdges(fine, wide).stretched > 0 && MeasureEdges(fine, wide).maxStretch > 3.0f);
    const auto grid = Named("g", GridMesh(5, 1.0f, [](float, float) { return 0.0f; }));
    auto bit = grid;
    for (auto& v : bit.verts) v.x *= 1.2f;
    CHECK(MeasureEdges(grid, bit).maxStretch == 0.0f);  // no stretched edge, no largest stretch
}

TEST(MeasureEdges_CountsStretchAndCreases) {
    const auto grid = Named("g", GridMesh(5, 1.0f, [](float, float) { return 0.0f; }));
    CHECK(MeasureEdges(grid, grid).stretched == 0 && MeasureEdges(grid, grid).creases == 0);
    auto wide = grid;
    for (auto& v : wide.verts) v.x *= 1.5f;
    CHECK_NEAR(MeasureEdges(grid, wide).maxStretch, 0.5f, 1e-3f);
    CHECK(MeasureEdges(grid, wide).stretched >= 20);  // the 20 edges along x
    const auto fold = MeasureEdges(grid, Folded(grid));
    CHECK(fold.creases == 4);  // the four edges on the fold line
    CHECK(fold.stretched == 0);
}

TEST(MeasureEdges_SeesCreasesAcrossUvSeams) {
    // Two halves meeting at x = 2 with vertices of their own there.
    auto left = GridMesh(3, 1.0f, [](float, float) { return 0.0f; });
    FitMesh flat{"seam", left.verts, left.tris};
    for (const auto& v : left.verts) flat.verts.push_back(v + Vector3(2.0f, 0.0f, 0.0f));
    for (const auto& t : left.tris)
        flat.tris.emplace_back(static_cast<std::uint16_t>(t.p1 + 9), static_cast<std::uint16_t>(t.p2 + 9), static_cast<std::uint16_t>(t.p3 + 9));
    CHECK(MeasureEdges(flat, Folded(flat)).creases == 2);
}

TEST(SwappedPoints_OnlyWhenTheOrderChanges) {
    const auto low = Named("low", GridMesh(5, 1.0f, [](float, float) { return 1.0f; }));
    const auto high = Named("high", GridMesh(5, 1.0f, [](float, float) { return 1.2f; }));
    const std::vector<FitMesh> two{low, high};
    CHECK(SwappedPoints(two, two) == 0);
    CHECK(SwappedPoints(two, {Moved(low, {0, 0, 1}), Moved(high, {0, 0, 1})}) == 0);
    CHECK(SwappedPoints(two, {Moved(low, {0, 0, 0.4f}), high}) > 0);
    // Through z = 0 the surface's orientation guess (HeadSurface) flips, the order of the layers does not.
    CHECK(SwappedPoints(two, {Moved(low, {0, 0, -3}), Moved(high, {0, 0, -3})}) == 0);
}

// Cloth to be seen from both sides is often two sheets at one place, facing away from each other. Which one is the closest
// is chance.
TEST(SwappedPoints_DoubledClothHasNoOrderToLose) {
    const auto doubled = [](float second) {
        auto m = GridMesh(5, 1.0f, [](float, float) { return 1.0f; });
        const auto n = m.verts.size(), all = m.tris.size();
        for (std::size_t i = 0; i < n; ++i) m.verts.push_back(m.verts[i] + Vector3(0, 0, second));
        for (std::size_t i = 0; i < all; ++i) {
            const auto t = m.tris[i];
            m.tris.emplace_back(static_cast<std::uint16_t>(t.p1 + n), static_cast<std::uint16_t>(t.p3 + n), static_cast<std::uint16_t>(t.p2 + n));
        }
        return Named("doubled", m);
    };
    const auto high = Named("high", GridMesh(5, 1.0f, [](float, float) { return 1.3f; }));
    CHECK(SwappedPoints({doubled(-0.001f), high}, {doubled(0.001f), high}) == 0);
    CHECK(SwappedPoints({doubled(-0.001f), high}, {doubled(0.001f), Moved(high, {0, 0, -0.6f})}) > 0);
}

TEST(SwappedPoints_SkipsShapesWithoutTriangles) {
    const auto low = Named("low", GridMesh(5, 1.0f, [](float, float) { return 1.0f; }));
    const FitMesh dots{"dots", {Vector3(1, 1, 1.2f)}, {}};
    CHECK(SwappedPoints({low, dots}, {low, dots}) == 0);
}

namespace {
    FitScore Score() {
        FitScore s;
        s.newSkin = {{"rest", 0}, {"preset", 3}, {"leg_left", 10}};
        s.stretched = {5, 9};
        s.creases = {4, 20};
        s.maxStretch = {0.4f, 0.8f};
        s.swapped = 7;
        s.standOff = 1.0f;
        return s;
    }
}

TEST(FieldWins_NoToleranceForSkin) {
    const auto fast = Score();
    auto field = Score();
    field.creases = {0, 0};
    std::string why;
    CHECK(FieldWins(fast, field, why));
    field.newSkin["rest"] = 1;
    CHECK(!FieldWins(fast, field, why));
    CHECK(why.find("rest") != std::string::npos);
}

TEST(FieldWins_SmallTolerances) {
    const auto fast = Score();
    auto field = Score();
    field.swapped = 0;  // the gain
    std::string why;
    field.creases = {6, 22};
    field.standOff = 1.5f;
    CHECK(FieldWins(fast, field, why));
    field.creases = {7, 22};
    CHECK(!FieldWins(fast, field, why));
    field.creases = {6, 22};
    field.standOff = 1.6f;
    CHECK(!FieldWins(fast, field, why));
}

TEST(FieldWins_LosesOnEveryOtherValue) {
    std::string why;
    const auto loses = [&](auto change) {
        auto field = Score();
        field.newSkin["leg_left"] = 0;  // the gain
        change(field);
        return !FieldWins(Score(), field, why);
    };
    CHECK(loses([](FitScore& s) { s.stretched[1] = 10; }));
    CHECK(loses([](FitScore& s) { s.maxStretch[0] = 0.41f; }));
    CHECK(loses([](FitScore& s) { s.swapped = 8; }));
    CHECK(!loses([](FitScore&) {}));
}

TEST(FieldWins_ATieKeepsFast) {
    std::string why;
    CHECK(!FieldWins(Score(), Score(), why));
    CHECK(why == "no gain");
}

TEST(Worse_TakesTheWorseOfEachValue) {
    auto a = Score(), b = Score();
    a.newSkin["rest"] = 2;
    b.newSkin["leg_left"] = 12;
    b.maxStretch[1] = 0.9f;
    a.swapped = 8;
    const auto w = Worse(a, b);
    CHECK(w.newSkin.at("rest") == 2 && w.newSkin.at("leg_left") == 12 && w.swapped == 8);
    CHECK_NEAR(w.maxStretch[1], 0.9f, 1e-6f);
}

namespace {
    const FitPose& PoseNamed(const std::string& name) { return *std::ranges::find(FitPoses(), name, &FitPose::name); }
    const std::map<std::string, Vector3> kPivots{{"NPC L Thigh [LThg]", Vector3(-6, 1, 68)}, {"NPC R Thigh [RThg]", Vector3(6, 1, 68)},
                                                 {"NPC L UpperArm [LUar]", Vector3(-12, 0, 100)}, {"NPC R UpperArm [RUar]", Vector3(12, 0, 100)}};
}

TEST(PoseVerts_RaisesOnlyTheLeftLeg) {
    const std::vector<Vector3> rest{Vector3(-6, 1, 58), Vector3(6, 1, 58)};
    const auto p = PoseVerts(rest, {{{"NPC L Thigh [LThg]", 1.0f}}, {{"NPC R Thigh [RThg]", 1.0f}}}, PoseNamed("leg_left"), kPivots);
    CHECK_NEAR(p.verts[0].y - 1.0f, 8.66f, 0.01f);
    CHECK_NEAR(p.verts[0].z - 68.0f, -5.0f, 0.01f);
    CHECK((p.verts[1] - rest[1]).length() < 1e-4f);
}

TEST(PoseVerts_TurnsLowerLegWithTheThigh) {
    const std::vector<Vector3> rest{Vector3(-6, 1, 38), Vector3(-6, 1, 8)};
    const auto p = PoseVerts(rest, {{{"NPC L Calf [LClf]", 1.0f}}, {{"NPC L Foot [Lft ]", 1.0f}}}, PoseNamed("leg_left"), kPivots);
    CHECK_NEAR(p.verts[0].z - 68.0f, -15.0f, 0.01f);
    CHECK_NEAR(p.verts[1].z - 68.0f, -30.0f, 0.01f);
}

TEST(PoseVerts_LegsApartAndArmsUpGoOutwardOnBothSides) {
    const std::vector<Vector3> legs{Vector3(-6, 1, 58), Vector3(6, 1, 58)};
    const auto l = PoseVerts(legs, {{{"NPC L Thigh [LThg]", 1.0f}}, {{"NPC R Thigh [RThg]", 1.0f}}}, PoseNamed("legs_apart"), kPivots);
    CHECK_NEAR(l.verts[0].x, -11.0f, 0.01f);
    CHECK_NEAR(l.verts[1].x, 11.0f, 0.01f);
    const std::vector<Vector3> arms{Vector3(-20, 0, 92), Vector3(20, 0, 92)};
    const auto u = PoseVerts(arms, {{{"NPC L Forearm [LLar]", 1.0f}}, {{"NPC R Forearm [RLar]", 1.0f}}}, PoseNamed("arms"), kPivots);
    CHECK(u.verts[0].z > 104.0f && u.verts[1].z > 104.0f);
    CHECK(u.verts[0].x < -12.0f && u.verts[1].x > 12.0f);
}

TEST(PoseVerts_MixedWeightsAndTheirTurn) {
    const std::vector<Vector3> rest{Vector3(-6, 1, 58), Vector3(0, 0, 0)};
    const auto p = PoseVerts(rest, {{{"NPC L Thigh [LThg]", 0.5f}, {"NPC Pelvis [Pelv]", 0.5f}}, {}}, PoseNamed("leg_left"), kPivots);
    CHECK_NEAR(p.verts[0].y - 1.0f, 4.33f, 0.01f);
    CHECK((p.turn[0] * Vector3(0, 0, -10) - (p.verts[0] - kPivots.at("NPC L Thigh [LThg]"))).length() < 0.01f);
    CHECK((p.verts[1] - rest[1]).length() < 1e-6f);  // without weights a point stays put
    CHECK((p.turn[1] * Vector3(1, 2, 3) - Vector3(1, 2, 3)).length() < 1e-6f);
}

TEST(MeasureFit_WithoutATorsoTheUsersBuiltBodyCounts) {
    // A necklace on a body built thinner than the reference: it follows the skin that is there, not the reference's.
    Assets a;
    a.ref.base = a.torso.base = a.ube.base = a.ube.normals = SphereMesh(5.0f, 24, 32).verts;
    a.ref.tris = a.torso.tris = SphereMesh(5.0f, 24, 32).tris;
    a.torso.shape = "Body";
    const auto dir = std::filesystem::temp_directory_path();
    const auto save = [&](const char* file, const char* shape, float radius) {
        const auto m = SphereMesh(radius, 24, 32);
        const std::vector<nifly::Vector2> uvs(m.verts.size());
        nifly::NifFile nif;
        nif.Create(nifly::NiVersion::getSSE());
        auto* s = nif.CreateShapeFromData(shape, &m.verts, &m.tris, &uvs);
        std::string tex = "textures/a.dds";
        nif.SetTextureSlot(s, tex, 0);
        CHECK(nif.Save(dir / file) == 0);
        return dir / file;
    };
    const auto source = save("ubeconv_fit_src.nif", "Necklace", 5.3f), out = save("ubeconv_fit_out.nif", "Necklace", 4.3f),
               built = save("ubeconv_fit_body.nif", "Body", 4.0f), tri = dir / "ubeconv_fit_out.tri";
    WriteTri(tri, {});
    CHECK(MeasureFit(a, source, out, tri, {}).newSkin.at("rest") > 0);
    CHECK(MeasureFit(a, source, out, tri, {}, built).newSkin.at("rest") == 0);
}

TEST(Integration_MeasureFit_ShlhCuirass) {
    const char* root = std::getenv("UBECOMP_TESTDATA");
    if (!root) {
        std::printf("  skipped: UBECOMP_TESTDATA not set\n");
        return;
    }
    const std::filesystem::path d(root);
    const auto assets = LoadAssets({d / "ube/0base/CalienteTools/Bodyslide", d / "refs/CalienteTools/Bodyslide"});
    const auto src = d / "shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif";
    const auto out = std::filesystem::temp_directory_path() / "ubeconv_it_measure.nif";
    const auto tri = std::filesystem::path(out).replace_extension(".tri");
    Convert(*assets, src, out, tri, ConvertOptions{});
    const auto s = MeasureFit(*assets, src, out, tri, {});
    std::printf("  rest %d, stretched %d, max %.2f, creases %d, swapped %d, stand-off %.2f%%\n", s.newSkin.at("rest"), s.stretched[0],
                s.maxStretch[0], s.creases[0], s.swapped, s.standOff);
    CHECK(s.newSkin.contains("leg_left") && s.newSkin.contains("soft"));
    CHECK(!s.newSkin.contains("preset"));
    CHECK(s.maxStretch[0] > 0.0f && s.maxStretch[1] == 0.0f);
    const auto p = MeasureFit(*assets, src, out, tri, {{"big", {{"BreastsBigger", 1.0f}}}});
    CHECK(p.newSkin.contains("preset"));
    CHECK(p.maxStretch[0] == s.maxStretch[0] && p.maxStretch[1] > 0.0f);
}

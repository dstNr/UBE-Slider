#include "FitMeasure.h"
#include "check.h"
#include "meshes.h"

#include <algorithm>
#include <cmath>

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

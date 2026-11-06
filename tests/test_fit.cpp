#include "check.h"
#include "meshes.h"

#include "ubeconv.h"

#include <algorithm>
#include <cmath>
#include <functional>

using namespace ubeconv;

TEST(GridMesh_HeightAndWinding) {
    const auto m = GridMesh(3, 1.0f, [](float, float) { return 2.0f; });
    CHECK(m.verts.size() == 9);
    for (const auto& v : m.verts) CHECK_NEAR(v.z, 2.0f, 1e-6f);
    CHECK(m.tris.size() == 8);
    const auto& t = m.tris[0];
    const Vector3 n = (m.verts[t.p2] - m.verts[t.p1]).cross(m.verts[t.p3] - m.verts[t.p1]);
    CHECK(n.z > 0.0f);
}

namespace {
    SliderBody BodyOf(const Mesh& m) {
        SliderBody b;
        b.base = m.verts;
        b.tris = m.tris;
        return b;
    }

    Vector3 RotateZ(const Vector3& v, float degrees) {
        const float a = degrees * 3.14159265f / 180.0f;
        return {v.x * std::cos(a) - v.y * std::sin(a), v.x * std::sin(a) + v.y * std::cos(a), v.z};
    }

    // The vertices of m that pass `keep`, and the triangles between them, re-indexed.
    Mesh Keep(const Mesh& m, const std::function<bool(const Vector3&)>& keep) {
        Mesh out;
        std::vector<int> to(m.verts.size(), -1);
        for (std::size_t i = 0; i < m.verts.size(); ++i) {
            if (!keep(m.verts[i])) continue;
            to[i] = static_cast<int>(out.verts.size());
            out.verts.push_back(m.verts[i]);
        }
        for (const auto& t : m.tris) {
            if (to[t.p1] < 0 || to[t.p2] < 0 || to[t.p3] < 0) continue;
            out.tris.emplace_back(static_cast<std::uint16_t>(to[t.p1]), static_cast<std::uint16_t>(to[t.p2]),
                                  static_cast<std::uint16_t>(to[t.p3]));
        }
        return out;
    }

    bool Finite(const Vector3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
}  // namespace

TEST(SolveFit_KeepsEdgeLengthsOnASphere) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    std::vector<Vector3> ube;
    for (const auto& v : sphere.verts) ube.push_back(RotateZ(v, 30));
    const FitSkin skin{ube, sphere.tris, {}};
    // Mean height 2 over the skin: an outer layer. Pole and first ring left out: the UV sphere's vertex normals tilt
    // there, so the targets themselves are not rigid.
    const auto cloth = Keep(SphereMesh(12, 24, 48), [](const Vector3& v) { return v.z >= 6.0f && v.z <= 11.7f; });
    FitInput in;
    in.shapes = {{"cloth", cloth.verts, cloth.tris}};
    in.ref = &ref;
    in.refUbe = ube;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(out.size() == 1 && out[0].size() == cloth.verts.size());
    CHECK(report.maxStretch < 0.02f);
    float worst = 0.0f;
    for (std::size_t i = 0; i < cloth.verts.size(); ++i) worst = std::max(worst, out[0][i].DistanceTo(RotateZ(cloth.verts[i], 30)));
    CHECK(worst <= 0.05f);
}

TEST(SolveFit_InnerLayerSitsAtTheGap) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    const auto cloth = SphereMesh(10.6f, 24, 48);
    FitInput in;
    in.shapes = {{"cloth", cloth.verts, cloth.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const HeadSurface surface(skin.base, skin.tris);
    float sum = 0.0f;
    for (const auto& p : out[0]) sum += surface.Height(p);
    CHECK_NEAR(sum / static_cast<float>(out[0].size()), kSolveGap, 0.05f);
}

TEST(SolveFit_IsolatedFarPointStays) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    const Vector3 start(0, 0, 40);
    FitInput in;
    in.shapes = {{"point", {start}, {}}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(out.size() == 1 && out[0].size() == 1);
    CHECK(Finite(out[0][0]));
    CHECK(out[0][0].DistanceTo(start) <= 0.01f);
}

namespace {
    // The vertices of m pushed out along their own direction by 1.5 * (z - 9) where z > 9: a bump on top of a sphere.
    std::vector<Vector3> Bumped(const Mesh& m) {
        std::vector<Vector3> v = m.verts;
        for (auto& p : v) {
            if (p.z > 9.0f) p += p * (1.5f * (p.z - 9.0f) / p.length());
        }
        return v;
    }
}  // namespace

TEST(SolveFit_NoPointInsideTheSkin) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{Bumped(sphere), sphere.tris, {}};
    // The upper half of an inner layer: its targets over the smooth reference lie inside the bump.
    const auto cloth = Keep(SphereMesh(10.3f, 24, 48), [](const Vector3& v) { return v.z >= -0.1f; });
    FitInput in;
    in.shapes = {{"cloth", cloth.verts, cloth.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(report.inside == 0);
    const HeadSurface surface(skin.base, skin.tris);
    float lowest = INFINITY;
    for (const auto& p : out[0]) lowest = std::min(lowest, surface.Height(p));
    CHECK(lowest >= kSolveGap - 0.02f);
    // Over the bump the cloth must stretch about 0.16 (pole to first ring); held points sliding sideways stretch more.
    CHECK(report.maxStretch < 0.25f);
}

TEST(SolveFit_KeepsLayerOrder) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // Both inner, so both aim at kSolveGap: only the layer order keeps them apart.
    const auto under = SphereMesh(10.3f, 24, 48);
    const auto over = SphereMesh(10.5f, 24, 48);
    FitInput in;
    in.shapes = {{"over", over.verts, over.tris}, {"under", under.verts, under.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(out.size() == 2);
    const HeadSurface surface(skin.base, skin.tris);
    float worst = INFINITY;  // height over the nearest lower point, minus kLayerGap
    for (const auto& p : out[0]) {
        const auto nearest = std::ranges::min_element(out[1], {}, [&](const Vector3& q) { return q.DistanceTo(p); });
        worst = std::min(worst, surface.Height(p) - surface.Height(*nearest) - kLayerGap);
    }
    CHECK(worst >= -0.01f);
}

TEST(SolveFit_AbuttingPiecesOfOneLayerHaveNoStep) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // One cap cut along x = 0 into two pieces that share the border column, started 0.03 apart (< kLayerGap): one
    // layer, so neither piece is lifted over the other.
    const auto cap = [](const Vector3& v) { return v.z >= 5.0f; };
    const auto left = Keep(SphereMesh(10.3f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x <= 0.01f; });
    const auto right = Keep(SphereMesh(10.33f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x >= -0.01f; });
    FitInput in;
    in.shapes = {{"right", right.verts, right.tris}, {"left", left.verts, left.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const HeadSurface surface(skin.base, skin.tris);
    float step = 0.0f;  // largest height difference between a right border point and the nearest left point
    std::size_t border = 0;
    for (std::size_t i = 0; i < right.verts.size(); ++i) {
        if (std::fabs(right.verts[i].x) > 0.01f) continue;
        ++border;
        const auto& p = out[0][i];
        const auto nearest = std::ranges::min_element(out[1], {}, [&](const Vector3& q) { return q.DistanceTo(p); });
        step = std::max(step, std::fabs(surface.Height(p) - surface.Height(*nearest)));
    }
    CHECK(border > 0);
    CHECK(step < 0.01f);
}

TEST(SolveFit_LayerBesideIsNotBeneath) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // Two inner pieces side by side on the cap, about 0.7 apart across the pole: the lower one (0.3) lies beside the
    // higher one (0.6), not under it, so the higher one is not lifted to the lower one's height plus kLayerGap.
    const auto cap = [](const Vector3& v) { return v.z >= 5.0f; };
    const auto low = Keep(SphereMesh(10.3f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x > 0.3f; });
    const auto high = Keep(SphereMesh(10.6f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x < -0.3f; });
    FitInput in;
    in.shapes = {{"high", high.verts, high.tris}, {"low", low.verts, low.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const HeadSurface surface(skin.base, skin.tris);
    float highest = -INFINITY, lowLowest = INFINITY;
    for (const auto& p : out[0]) highest = std::max(highest, surface.Height(p));
    for (const auto& p : out[1]) lowLowest = std::min(lowLowest, surface.Height(p));
    CHECK(highest < kSolveGap + kLayerGap / 2);
}

TEST(SolveFit_DeepHiddenPointsStayInside) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    FitInput in;
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    {
        in.shapes = {{"point", {Vector3(0, 0, 6.5f)}, {}}};
        FitReport report;
        const auto out = SolveFit(in, report);
        CHECK(out[0][0].length() < 8.0f);
        CHECK(report.inside == 0);  // hidden on purpose: not a fault
    }
    {
        // The same point, unconnected, in an inner layer: its target is its own depth, not kSolveGap.
        auto cloth = SphereMesh(10.1f, 24, 48);
        cloth.verts.emplace_back(0.0f, 0.0f, -6.5f);
        in.shapes = {{"cloth", cloth.verts, cloth.tris}};
        FitReport report;
        const auto out = SolveFit(in, report);
        CHECK(out[0].back().length() < 8.0f);
        CHECK(report.inside == 0);
    }
}

TEST(SolveFit_NoPushOverCutSkin) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    FitSkin skin{sphere.verts, sphere.tris, {}};
    for (const auto& v : sphere.verts) skin.gone.push_back(v.z > 8.0f);
    FitInput in;
    in.shapes = {{"point", {Vector3(0, 0, 9.8f)}, {}}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(report.inside == 0);
    CHECK(out[0][0].length() <= 10.0f);
}

TEST(SolveFit_PointBeyondAnOpenEdgeIsFinite) {
    const auto sphere = SphereMesh(10, 24, 48, false, true);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    FitInput in;
    in.shapes = {{"point", {Vector3(0, 0, -10.5f)}, {}}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(out.size() == 1 && out[0].size() == 1);
    CHECK(Finite(out[0][0]));
}

#include "check.h"
#include "meshes.h"

#include "ubeconv.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>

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
    // An inner layer closer to the skin than kSolveGap rises to it. One at 10.6 kept its height (0.6) instead.
    const auto cloth = SphereMesh(10.1f, 24, 48);
    FitInput in;
    in.shapes = {{"cloth", cloth.verts, cloth.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const HeadSurface surface(skin.base, skin.tris);
    float sum = 0.0f, drift = 0.0f;
    for (std::size_t i = 0; i < cloth.verts.size(); ++i) {
        Vector3 n;
        surface.Height(cloth.verts[i], &n);
        const auto d = out[0][i] - cloth.verts[i];
        drift = std::max(drift, (d - n * d.dot(n)).length());
        sum += surface.Height(out[0][i]);
    }
    CHECK_NEAR(sum / static_cast<float>(out[0].size()), kSolveGap, 0.01f);
    // The targets move along the reference normal only (delta form): the points rise without sliding sideways.
    CHECK(drift <= 0.006f);
}

TEST(SolveFit_InnerPointUnderTheGapRisesToIt) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // One inner shape of loose points (no triangles) over skin vertices of three rings: nine 0.1 over the skin, nine
    // 0.5 (mean 0.3). kSolveGap is the least height: the low points aim at it and reach it without being held, the
    // high ones keep 0.5. Aiming at h0 the low points would only be held at kSolveGap (an active round).
    std::vector<Vector3> points;
    std::vector<float> heights;
    for (const float h : {0.1f, 0.5f})
        for (const int ring : {3, 8, 14})
            for (const int j : {0, 7, 20}) {
                const auto& v = sphere.verts[2 + (ring - 1) * 48 + j + (h > 0.3f ? 3 : 0)];
                points.push_back(v * ((10.0f + h) / 10.0f));
                heights.push_back(h);
            }
    FitInput in;
    in.shapes = {{"points", points, {}}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const HeadSurface surface(skin.base, skin.tris);
    for (std::size_t i = 0; i < points.size(); ++i) {
        CHECK_NEAR(surface.Height(points[i]), heights[i], 1e-3f);
        CHECK_NEAR(surface.Height(out[0][i]), std::max(heights[i], kSolveGap), 1e-3f);
    }
    CHECK(report.held == 0 && report.activeRounds == 0);
}

namespace {
    // The cap z >= 6 of a sphere of radius 10.55, embossed around the pole by up to 0.4 (a cosine bump of radius 5
    // around the z axis): an inner sheet (mean height about 0.6) with a relief.
    Mesh Embossed() {
        auto cap = Keep(SphereMesh(10.55f, 24, 48), [](const Vector3& v) { return v.z >= 6.0f; });
        for (auto& v : cap.verts) {
            const float r = std::hypot(v.x, v.y);
            if (r >= 5.0f) continue;
            const float bump = 0.2f * (1.0f + std::cos(3.14159265f * r / 5.0f));
            v = v * ((v.length() + bump) / v.length());
        }
        return cap;
    }
}  // namespace

TEST(SolveFit_InnerShapeKeepsItsRelief) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    const auto sheet = Embossed();
    FitInput in;
    in.shapes = {{"sheet", sheet.verts, sheet.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const HeadSurface surface(skin.base, skin.tris);
    const auto relief = [&](const std::vector<Vector3>& p, float* mean) {
        float lo = INFINITY, hi = -INFINITY, sum = 0.0f;
        for (const auto& v : p) {
            const float h = surface.Height(v);
            lo = std::min(lo, h);
            hi = std::max(hi, h);
            sum += h;
        }
        if (mean) *mean = sum / static_cast<float>(p.size());
        return hi - lo;
    };
    float mean = 0.0f;
    const float before = relief(sheet.verts, &mean);
    CHECK(before >= 0.3f);
    CHECK(mean > 0.5f && mean < kInnerLayer);  // an inner shape
    // Aiming at kSolveGap flattened the relief: the bump sank with the sheet.
    CHECK_NEAR(relief(out[0], nullptr), before, 0.02f);
    CHECK(report.maxStretch < 0.05f);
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
    // Both inner and under kSolveGap, so both rise to it: only the layer order keeps them apart.
    const auto under = SphereMesh(10.1f, 24, 48);
    const auto over = SphereMesh(10.2f, 24, 48);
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
    // One cap cut along x = 0 into two pieces that share the border column, started 0.03 apart (< kLayerGap) and both
    // under kSolveGap, so both rise to it: one layer, so neither piece is lifted over the other.
    const auto cap = [](const Vector3& v) { return v.z >= 5.0f; };
    const auto left = Keep(SphereMesh(10.1f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x <= 0.01f; });
    const auto right = Keep(SphereMesh(10.13f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x >= -0.01f; });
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
    // Two inner pieces side by side on the cap, about 0.7 apart across the pole, both under kSolveGap, so both rise to
    // it: the lower one (0.1) lies beside the higher one (0.2), not under it, so the higher one is not lifted to the
    // lower one's height plus kLayerGap.
    const auto cap = [](const Vector3& v) { return v.z >= 5.0f; };
    const auto low = Keep(SphereMesh(10.1f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x > 0.3f; });
    const auto high = Keep(SphereMesh(10.2f, 24, 48), [&](const Vector3& v) { return cap(v) && v.x < -0.3f; });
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

namespace {
    // A band around a sphere at r = 10.1 (|z| <= 9.7), cut along x = 0 into two halves that both hold the two cut
    // columns: these points are doubled. Half `a` stays at r = 10.1 (an inner layer under kSolveGap); half `b` rises
    // from 10.1 at the cut to 12.1 on +x, linear in the angle around z (mean height about 1.1: an outer layer).
    struct Halves {
        Mesh a, b;
    };
    Halves SeamHalves() {
        const auto sphere = SphereMesh(10.1f, 24, 64);
        const auto band = [](const Vector3& v) { return std::fabs(v.z) <= 9.7f; };
        Halves h{Keep(sphere, [&](const Vector3& v) { return band(v) && v.x <= 0.01f; }),
                 Keep(sphere, [&](const Vector3& v) { return band(v) && v.x >= -0.01f; })};
        for (auto& v : h.b.verts) {
            const float around = std::fabs(std::atan2(v.y, v.x)) / (3.14159265f / 2);  // 0 on +x, 1 at the cut
            v = v * ((10.1f + 2.0f * std::clamp(1.0f - around, 0.0f, 1.0f)) / 10.1f);
        }
        return h;
    }

    // Index pairs (i in `p`, j in `q`, i < j if p and q are the same) closer than kSeamDistance.
    std::vector<std::pair<std::size_t, std::size_t>> Doubled(const std::vector<Vector3>& p, const std::vector<Vector3>& q) {
        std::vector<std::pair<std::size_t, std::size_t>> pairs;
        for (std::size_t i = 0; i < p.size(); ++i)
            for (std::size_t j = &p == &q ? i + 1 : 0; j < q.size(); ++j)
                if (p[i].DistanceTo(q[j]) < kSeamDistance) pairs.emplace_back(i, j);
        return pairs;
    }
}  // namespace

TEST(SolveFit_SeamStaysClosed) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // The inner half rises from 0.1 to kSolveGap, the outer half keeps its height: without the seam the cut opens by
    // 0.15.
    const auto [a, b] = SeamHalves();
    const HeadSurface surface(skin.base, skin.tris);
    float meanB = 0.0f;
    for (const auto& v : b.verts) meanB += v.DistanceTo(v * (10.0f / v.length()));
    CHECK(meanB / static_cast<float>(b.verts.size()) > kInnerLayer);  // `b` is an outer layer
    FitInput in;
    in.shapes = {{"a", a.verts, a.tris}, {"b", b.verts, b.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const auto pairs = Doubled(a.verts, b.verts);
    CHECK(pairs.size() == 38);  // two cut columns of 19 rings
    float widest = 0.0f;
    for (const auto& [i, j] : pairs) widest = std::max(widest, out[0][i].DistanceTo(out[1][j]));
    CHECK(widest < kSeamDistance);
    // The seam settles at kSolveGap (measured 0.2500): the outer half rises with its inner partner (a negative drop).
    // The layer rule must not lift the outer point kLayerGap over its own partner: that ratchets the seam up by
    // kLayerGap each active round.
    float highest = -INFINITY;
    for (const auto& [i, j] : pairs) highest = std::max(highest, surface.Height(out[1][j]));
    CHECK(highest < kSolveGap + kLayerGap);
}

TEST(SolveFit_SeamInsideOneShapeStaysClosed) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // Both halves as one shape whose cut columns are doubled (a UV seam): an inner layer (mean height about 0.6), so
    // the flat half rises to kSolveGap while the raised half keeps its height.
    const auto [a, b] = SeamHalves();
    Mesh one = a;
    const auto offset = static_cast<std::uint16_t>(a.verts.size());
    one.verts.insert(one.verts.end(), b.verts.begin(), b.verts.end());
    for (const auto& t : b.tris)
        one.tris.emplace_back(static_cast<std::uint16_t>(t.p1 + offset), static_cast<std::uint16_t>(t.p2 + offset),
                              static_cast<std::uint16_t>(t.p3 + offset));
    FitInput in;
    in.shapes = {{"one", one.verts, one.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    const auto pairs = Doubled(one.verts, one.verts);
    CHECK(pairs.size() == 38);
    float widest = 0.0f;
    for (const auto& [i, j] : pairs) widest = std::max(widest, out[0][i].DistanceTo(out[0][j]));
    CHECK(widest < kSeamDistance);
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

namespace {
    // A band around the z axis: one ring of `segments` vertices per entry of `zs`, at radius `radius(z)`, joined ring
    // to ring, normals out. Open at both ends.
    Mesh Band(const std::vector<float>& zs, int segments, const std::function<float(float)>& radius) {
        constexpr float pi = 3.14159265f;
        Mesh m;
        for (const float z : zs)
            for (int j = 0; j < segments; ++j) {
                const float b = 2 * pi * static_cast<float>(j) / static_cast<float>(segments);
                m.verts.emplace_back(radius(z) * std::cos(b), radius(z) * std::sin(b), z);
            }
        const auto at = [&](std::size_t i, int j) { return static_cast<std::uint16_t>(i * segments + j % segments); };
        for (std::size_t i = 0; i + 1 < zs.size(); ++i)
            for (int j = 0; j < segments; ++j) {
                m.tris.emplace_back(at(i, j), at(i, j + 1), at(i + 1, j + 1));
                m.tris.emplace_back(at(i, j), at(i + 1, j + 1), at(i + 1, j));
            }
        return m;
    }

    // A cylinder of radius 10 around the z axis from z = -10 to its open rim at z = 20, rings every 0.5, closed at the
    // bottom by a fan; normals out.
    Mesh OpenCylinder() {
        std::vector<float> zs;
        for (int i = 0; i <= 60; ++i) zs.push_back(-10.0f + 0.5f * static_cast<float>(i));
        auto m = Band(zs, 48, [](float) { return 10.0f; });
        const auto center = static_cast<std::uint16_t>(m.verts.size());
        m.verts.emplace_back(0.0f, 0.0f, -10.0f);
        for (int j = 0; j < 48; ++j)
            m.tris.emplace_back(center, static_cast<std::uint16_t>((j + 1) % 48), static_cast<std::uint16_t>(j));
        return m;
    }
}  // namespace

TEST(SolveFit_CollarAboveAnOpenEdgeKeepsItsShape) {
    const auto cylinder = OpenCylinder();
    const auto ref = BodyOf(cylinder);
    const FitSkin skin{cylinder.verts, cylinder.tris, {}};
    // A collar 0.6 off the wall from z = 19.5, rising 2 over the rim and leaning out by 0.3 per unit. Over the rim its
    // closest skin point is on the open edge: the offset along the rim's (radial) normal is only 0.6 to 1.2 (mean 0.85,
    // "inner" by that measure), its true distance 0.6 to 2.3 (mean 1.27: outer). Same reference on both sides: an
    // outer layer keeps every point.
    const auto collar = Band({19.5f, 20.0f, 20.5f, 21.0f, 21.5f, 22.0f}, 48,
                             [](float z) { return 10.6f + 0.3f * std::max(0.0f, z - 20.0f); });
    FitInput in;
    in.shapes = {{"collar", collar.verts, collar.tris}};
    in.ref = &ref;
    in.refUbe = cylinder.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    float worst = 0.0f;
    for (std::size_t i = 0; i < collar.verts.size(); ++i) worst = std::max(worst, out[0][i].DistanceTo(collar.verts[i]));
    CHECK(worst <= 1e-4f);
}

TEST(SolveFit_IdentityKeepsEveryPoint) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // Side by side, neither over the other: an inner cap 0.6 over the south pole, an outer cap 1.5 over the north pole.
    // Near the poles the interpolated normals tilt away from the direction to the closest point: a target of foot
    // point plus normal times h0 would move a point sideways although the UBE reference is the 3BA one (delta form).
    const auto inner = Keep(SphereMesh(10.6f, 24, 48), [](const Vector3& v) { return v.z <= -3.0f; });
    const auto outer = Keep(SphereMesh(11.5f, 24, 48), [](const Vector3& v) { return v.z >= 3.0f; });
    FitInput in;
    in.shapes = {{"inner", inner.verts, inner.tris}, {"outer", outer.verts, outer.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    float innerMove = 0.0f, outerMove = 0.0f;
    for (std::size_t i = 0; i < inner.verts.size(); ++i) innerMove = std::max(innerMove, out[0][i].DistanceTo(inner.verts[i]));
    for (std::size_t i = 0; i < outer.verts.size(); ++i) outerMove = std::max(outerMove, out[1][i].DistanceTo(outer.verts[i]));
    // Inner shapes over kSolveGap keep their height as outer ones do. (Sinking to kSolveGap, the targets moved along
    // the normal only and the cap's points drifted sideways by 0.0039.)
    CHECK(innerMove <= 1e-4f);
    CHECK(outerMove <= 1e-4f);
}

TEST(SolveFit_AttachmentRidesOnItsPlate) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const HeadSurface was(sphere.verts, sphere.tris);
    // The UBE reference: the upper half grows, by up to 4 % at the pole, so plate and strip have to move with it.
    std::vector<Vector3> ube;
    for (const auto& v : sphere.verts) ube.push_back(v * (1.0f + 0.004f * std::max(0.0f, v.z)));
    const FitSkin skin{ube, sphere.tris, {}};
    const HeadSurface surface(skin.base, skin.tris);
    // An inner plate over the cap and an outer strip standing on it in the plane y = 0: its bottom row is the plate's
    // meridian over the pole (rings 4 to 1 on -x, the pole, rings 1 to 4 on +x, seamed to the plate), its four rows
    // above rise radially by 0.45 each. At 10.8 the plate keeps its height; at 10.15 it rises to kSolveGap, a drop of
    // -0.1 that the strip follows. Either way the strip keeps its height over the plate.
    for (const float radius : {10.8f, 10.15f}) {
        const auto full = SphereMesh(radius, 24, 48);
        const auto plate = Keep(full, [](const Vector3& v) { return v.z >= 6.0f; });
        Mesh strip;
        constexpr int columns = 9, rows = 5;
        for (int row = 0; row < rows; ++row)
            for (int k = -4; k <= 4; ++k) {
                const auto& bottom = k == 0 ? full.verts[0] : full.verts[2 + (std::abs(k) - 1) * 48 + (k < 0 ? 24 : 0)];
                strip.verts.push_back(bottom * ((radius + 0.45f * static_cast<float>(row)) / radius));
            }
        const auto at = [](int row, int col) { return static_cast<std::uint16_t>(row * columns + col); };
        for (int row = 0; row + 1 < rows; ++row)
            for (int col = 0; col + 1 < columns; ++col) {
                strip.tris.emplace_back(at(row, col), at(row, col + 1), at(row + 1, col + 1));
                strip.tris.emplace_back(at(row, col), at(row + 1, col + 1), at(row + 1, col));
            }
        FitInput in;
        in.shapes = {{"plate", plate.verts, plate.tris}, {"strip", strip.verts, strip.tris}};
        in.ref = &ref;
        in.refUbe = ube;
        in.skin = &skin;
        FitReport report;
        const auto out = SolveFit(in, report);
        const auto pairs = Doubled(plate.verts, strip.verts);
        CHECK(pairs.size() == columns);
        float widest = 0.0f;
        for (const auto& [i, j] : pairs) widest = std::max(widest, out[0][i].DistanceTo(out[1][j]));
        CHECK(widest < kSeamDistance);
        CHECK(report.maxStretch < 0.1f);  // measured 0.041 (10.8) and 0.052 (10.15)
        // The plate's mean height over the skin, and the strip's mean height over the plate where it stands, before
        // (over the 3BA reference) and after (over the UBE skin).
        const auto mean = [](const HeadSurface& s, const std::vector<Vector3>& p) {
            float sum = 0.0f;
            for (const auto& v : p) sum += s.Height(v);
            return sum / static_cast<float>(p.size());
        };
        const auto over = [&](const HeadSurface& s, const std::vector<Vector3>& p, const std::vector<Vector3>& q) {
            float onPlate = 0.0f;
            for (const auto& [i, j] : pairs) onPlate += s.Height(p[i]);
            return mean(s, q) - onPlate / static_cast<float>(pairs.size());
        };
        CHECK_NEAR(mean(surface, out[0]), std::max(mean(was, plate.verts), kSolveGap), 0.02f);
        CHECK_NEAR(over(surface, out[0], out[1]), over(was, plate.verts, strip.verts), 0.05f);  // measured 0.900 both
    }
}

TEST(SolveFit_LevelPartsDoNotLiftEachOther) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    // Two outer strips 1.5 over the cap that cross over the pole at the same height (a monogram's letters): `a` along
    // x, `b` along y, its sphere turned by 4 degrees about x so no point doubles one of `a`. Beyond |y| = 4 `b` rises
    // by 0.3 per unit: its mean height is higher, so it is the upper rank and the layer rule compares it with `a`.
    const auto a = Keep(SphereMesh(11.5f, 24, 48), [](const Vector3& v) { return v.z >= 6.0f && std::fabs(v.y) < 1.5f; });
    auto turned = SphereMesh(11.5f, 24, 48);
    const float c = std::cos(4.0f * 3.14159265f / 180.0f), s = std::sin(4.0f * 3.14159265f / 180.0f);
    for (auto& v : turned.verts) v = Vector3(v.x, c * v.y - s * v.z, s * v.y + c * v.z);
    auto b = Keep(turned, [](const Vector3& v) { return v.z >= 6.0f && std::fabs(v.x) < 1.5f; });
    for (auto& v : b.verts)
        if (std::fabs(v.y) > 4.0f) v = v * ((11.5f + 0.3f * (std::fabs(v.y) - 4.0f)) / 11.5f);
    FitInput in;
    in.shapes = {{"a", a.verts, a.tris}, {"b", b.verts, b.tris}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(Doubled(a.verts, b.verts).empty());
    float moved = 0.0f;
    for (std::size_t i = 0; i < a.verts.size(); ++i) moved = std::max(moved, out[0][i].DistanceTo(a.verts[i]));
    for (std::size_t i = 0; i < b.verts.size(); ++i) moved = std::max(moved, out[1][i].DistanceTo(b.verts[i]));
    CHECK(report.activeRounds == 0);  // the rule lifting `b` kLayerGap over `a`: 2 rounds, maxStretch 0.19, moved 0.14
    CHECK(report.maxStretch < 0.05f);
    CHECK(moved < 1e-3f);  // same reference on both sides: outer layers keep every point
}

namespace {
    constexpr float kCreaseUp = 10.0f;  // lift of the groove below, see SolveFit_BridgesAGrooveInAZone

    // A V-groove along y: walls of slope 1 meeting at x = 0, x from -10 to 10, y from 0 to 20, vertex spacing 0.5.
    Mesh VGroove() {
        auto m = GridMesh(41, 0.5f, [](float x, float) { return kCreaseUp + std::fabs(x - 10.0f); });
        for (auto& v : m.verts) v.x -= 10.0f;
        return m;
    }

    // A thin blade standing in the plane x = 0: two sheets at x = +-half, from y = 6 to 14 (spacing 0.5), its rows at
    // `zs` over kCreaseUp, joined along the top and the bottom row (a closed flat tube).
    Mesh Blade(float half, const std::vector<float>& zs) {
        std::vector<Vector3> loop;  // the cross-section: up the +x sheet, down the -x sheet
        for (const float z : zs) loop.emplace_back(half, 0.0f, kCreaseUp + z);
        for (auto it = zs.rbegin(); it != zs.rend(); ++it) loop.emplace_back(-half, 0.0f, kCreaseUp + *it);
        Mesh m;
        constexpr int columns = 17;
        for (int k = 0; k < columns; ++k)
            for (const auto& p : loop) m.verts.emplace_back(p.x, 6.0f + 0.5f * static_cast<float>(k), p.z);
        const auto n = loop.size();
        const auto at = [&](int k, std::size_t i) { return static_cast<std::uint16_t>(k * n + i % n); };
        for (int k = 0; k + 1 < columns; ++k)
            for (std::size_t i = 0; i < n; ++i) {
                m.tris.emplace_back(at(k, i), at(k + 1, i), at(k + 1, i + 1));
                m.tris.emplace_back(at(k, i), at(k + 1, i + 1), at(k, i + 1));
            }
        return m;
    }
}  // namespace

TEST(SolveFit_PinInACreaseDoesNotTear) {
    const auto groove = VGroove();
    const auto ref = BodyOf(groove);
    // An inner plate kSolveGap over both walls (x from -6 to 6, y from 4 to 16), and an outer blade 0.1 thick standing
    // on it in the crease (rows from 0.5 to 3 over kCreaseUp, mean distance 1.2). The real skin lies 0.1 higher than
    // the UBE reference: the plate comes out under kSolveGap and is held higher, the layer rule then holds the blade's
    // bottom row over it. The closest skin point of a blade target near the crease lies on either wall, so pins from
    // it pulled the two sheets apart and tore the short edges across the blade (measured 1.50; traced in along the
    // target's own normal 0.31, of it 0.15 without any pin).
    const auto plate = GridMesh(25, 0.5f, [](float x, float) { return kCreaseUp + std::fabs(x - 6.0f) + kSolveGap * std::sqrt(2.0f); });
    Mesh platePlaced = plate;
    for (auto& v : platePlaced.verts) v += Vector3(-6.0f, 4.0f, 0.0f);
    std::vector<float> rows;
    for (int k = 0; k <= 10; ++k) rows.push_back(0.5f + 0.25f * static_cast<float>(k));
    const auto blade = Blade(0.05f, rows);
    auto raised = groove.verts;
    for (auto& v : raised) v.z += 0.1f;
    const FitSkin skin{raised, groove.tris, {}};
    FitInput in;
    in.shapes = {{"plate", platePlaced.verts, platePlaced.tris}, {"blade", blade.verts, blade.tris}};
    in.ref = &ref;
    in.refUbe = groove.verts;
    in.skin = &skin;
    FitReport report;
    SolveFit(in, report);
    CHECK(report.activeRounds > 0);
    CHECK(report.inside == 0);
    CHECK(report.maxStretch < 0.5f);
    // The blade was held: the layer rule holds its bottom row over the plate. The plate alone holds as many of its own
    // points as with the blade (a higher rank changes nothing beneath it), so the rest of the active set is the blade's.
    in.shapes.pop_back();
    FitReport plateOnly;
    SolveFit(in, plateOnly);
    CHECK(plateOnly.held > 0);
    CHECK(report.held >= plateOnly.held + 2 * 17);  // at least the bottom row: both sheets, 17 columns
}

TEST(SolveFit_RejectsNonFinitePoints) {
    const auto sphere = SphereMesh(10, 24, 48);
    const auto ref = BodyOf(sphere);
    const FitSkin skin{sphere.verts, sphere.tris, {}};
    FitInput in;
    in.shapes = {{"point", {Vector3(0, 0, 10.5f), Vector3(0, 0, INFINITY)}, {}}};
    in.ref = &ref;
    in.refUbe = sphere.verts;
    in.skin = &skin;
    for (const float bad : {NAN, INFINITY}) {
        in.shapes[0].verts[1] = Vector3(0, bad, 10.5f);
        bool rejected = false;
        try {
            FitReport report;
            SolveFit(in, report);
        } catch (const std::invalid_argument&) {
            rejected = true;
        }
        CHECK(rejected);
    }
}

TEST(SmoothSkin_KeepsOpenEdgesAndFlattensASpike) {
    auto grid = GridMesh(5, 1.0f, [](float, float) { return 0.0f; });
    grid.verts[2 * 5 + 2].z = 1.0f;  // the middle vertex, all its neighbours flat
    const FitSkin skin{grid.verts, grid.tris, {}};
    const auto once = SmoothSkin(skin, 1);
    CHECK(once.size() == grid.verts.size());
    CHECK_NEAR(once[2 * 5 + 2].z, 0.5f, 1e-6f);  // half way to the mean of its neighbours
    const auto smooth = SmoothSkin(skin, 10);
    CHECK(smooth[2 * 5 + 2].z < 0.1f);
    for (int i = 0; i < 5; ++i)  // the border: on open edges
        for (const int v : {i, 4 * 5 + i, i * 5, i * 5 + 4}) CHECK(smooth[v].DistanceTo(grid.verts[v]) == 0.0f);
    CHECK(SmoothSkin(skin, 0) == grid.verts);
}

TEST(SolveFit_BridgesAGrooveInAZone) {
    // A wide shallow groove, depth 1 for |x - 10| < 3, across a 20 x 20 grid: the UBE reference and the skin. The 3BA
    // reference is the flat grid, and a flat inner layer lies 0.25 over it: keeping its height, it follows the groove
    // down. All lifted by `up`: the solver and HeadSurface orient normals by the sign of the volume to the origin, and
    // at z = 0 the groove makes this open grid's volume negative (normals down, the cloth inside).
    constexpr float up = 10.0f;
    const auto grooved = GridMesh(41, 0.5f, [](float x, float) { return up + (std::fabs(x - 10.0f) < 3.0f ? -1.0f : 0.0f); });
    const auto ref = BodyOf(GridMesh(41, 0.5f, [](float, float) { return up; }));
    const FitSkin skin{grooved.verts, grooved.tris, {}};
    CHECK(HeadSurface(skin.base, skin.tris).Height(Vector3(2, 10, up + 1)) > 0.0f);  // normals up
    const auto cloth = GridMesh(41, 0.5f, [](float, float) { return up + 0.25f; });
    FitInput in;
    in.shapes = {{"cloth", cloth.verts, cloth.tris}};
    in.ref = &ref;
    in.refUbe = grooved.verts;
    in.skin = &skin;
    constexpr std::size_t center = 20 * 41 + 20;  // (10, 10)
    FitReport plain;
    const float sunk = SolveFit(in, plain)[0][center].z - up;
    CHECK(sunk < -0.5f);

    ZoneSet zones;
    zones.zones.push_back({"groove", ZoneRule::Bridge, {}});
    for (std::uint32_t i = 0; i < grooved.verts.size(); ++i)
        if (grooved.verts[i].z < up) zones.zones[0].mask.emplace_back(i, 1.0f);
    in.zones = &zones;
    FitReport zoned;
    const float bridged = SolveFit(in, zoned)[0][center].z - up;
    CHECK(zoned.inside == 0);
    // In the zone the center aims at the skin smoothed by kSmoothBridge steps plus kSolveGap. 40 steps leave this
    // groove (12 vertex steps wide) 0.87 deep, so the center rises 0.13 (measured: -0.75 to -0.62).
    const float smoothed = SmoothSkin(skin, kSmoothBridge)[center].z - up;
    CHECK_NEAR(bridged, smoothed + kSolveGap, 0.02f);
    CHECK(bridged > sunk + 0.1f);
}

namespace {
    constexpr float kUp = 10.0f;  // lift of the grids below, see SolveFit_BridgesAGrooveInAZone
    constexpr int kSide = 41;     // vertices per side, spacing 1

    // A narrow groove along x: depth 1 for |y - 20| < 1.5 (three vertex rows), on a 40 x 40 grid of spacing 1.
    Mesh NarrowGroove() {
        return GridMesh(kSide, 1.0f, [](float, float y) { return kUp + (std::fabs(y - 20.0f) < 1.5f ? -1.0f : 0.0f); });
    }

    // Loose points (one shape, no triangles) along the groove's bottom line, kSolveGap over it, every 0.5 for x from
    // 14 to 26: an inner layer twice as dense as the skin, each point free to sit on its own target.
    std::vector<Vector3> BottomLine() {
        std::vector<Vector3> line;
        for (int k = 0; k <= 24; ++k) line.emplace_back(14.0f + 0.5f * static_cast<float>(k), 20.0f, kUp - 1.0f + kSolveGap);
        return line;
    }

    // How much the bridge smoothing lifts the groove's bottom line (its middle, far from the grid's fixed border).
    float BridgeLift(const FitSkin& skin) { return SmoothSkin(skin, kSmoothBridge)[20 * kSide + 20].z - (kUp - 1.0f); }

    Mesh Shifted(Mesh m, const Vector3& by) {
        for (auto& v : m.verts) v += by;
        return m;
    }

    // The binding weight of a point at height h over the 3BA reference: smoothstep of the follow (1 up to kBindFull,
    // linear to 0 at kBindReach).
    float Binding(float h) {
        const float f = std::clamp(1.0f - (h - kBindFull) / (kBindReach - kBindFull), 0.0f, 1.0f);
        return f * f * (3.0f - 2.0f * f);
    }
}  // namespace

TEST(SolveFit_ZoneMaskIsSoftBetweenSkinVertices) {
    const auto grooved = NarrowGroove();
    const auto ref = BodyOf(grooved);
    const FitSkin skin{grooved.verts, grooved.tris, {}};
    // A bridge mask rising linearly from 0 at x = 18 to 1 at x = 22: over four skin edges, slope 0.25.
    ZoneSet zones;
    zones.zones.push_back({"ramp", ZoneRule::Bridge, {}});
    for (std::uint32_t i = 0; i < grooved.verts.size(); ++i) {
        const float m = std::clamp((grooved.verts[i].x - 18.0f) / 4.0f, 0.0f, 1.0f);
        if (m > 0.0f) zones.zones[0].mask.emplace_back(i, m);
    }
    const auto line = BottomLine();
    FitInput in;
    in.shapes = {{"line", line, {}}};
    in.ref = &ref;
    in.refUbe = grooved.verts;
    in.skin = &skin;
    in.zones = &zones;
    FitReport report;
    const auto out = SolveFit(in, report)[0];
    const float lift = BridgeLift(skin);
    CHECK(lift > 0.3f);
    CHECK_NEAR(out.front().z, line.front().z, 0.005f);       // outside the zone: the plain target
    CHECK_NEAR(out.back().z, line.back().z + lift, 0.005f);  // fully in it: the smoothed bottom plus kSolveGap
    // A soft mask changes by 0.25 * 0.5 between neighbouring points, so their targets by 0.125 * lift. A mask taken
    // from the nearest skin vertex jumps by 0.25 at once (0.25 * lift).
    float step = 0.0f;
    for (std::size_t k = 0; k + 1 < out.size(); ++k) step = std::max(step, std::fabs(out[k + 1].z - out[k].z));
    CHECK(step <= 1.5f * 0.125f * lift);
}

TEST(SolveFit_HalfZoneMixesTargetAndWeakensBinding) {
    {
        // An inner point in a bridge zone of 0.5 aims half way between its plain target and the smoothed skin's.
        const auto grooved = NarrowGroove();
        const auto ref = BodyOf(grooved);
        const FitSkin skin{grooved.verts, grooved.tris, {}};
        ZoneSet zones;
        zones.zones.push_back({"half", ZoneRule::Bridge, {}});
        for (std::uint32_t i = 0; i < grooved.verts.size(); ++i) zones.zones[0].mask.emplace_back(i, 0.5f);
        const auto line = BottomLine();
        FitInput in;
        in.shapes = {{"line", line, {}}};
        in.ref = &ref;
        in.refUbe = grooved.verts;
        in.skin = &skin;
        in.zones = &zones;
        FitReport report;
        const auto out = SolveFit(in, report)[0];
        CHECK_NEAR(out[12].z, line[12].z + 0.5f * BridgeLift(skin), 0.005f);  // x = 20
    }
    {
        // An outer layer at height hA over a flat skin that grows by 1.5 in x and y: the binding pulls the cloth
        // toward the larger targets, shape keeping holds it back. In a zone of 0.5 its binding is times
        // 1 - kZoneWeaken * 0.5; outside a zone a layer at hB has that same binding. Outer layers keep their height,
        // so x and y solve alike for both: the zone weakens exactly by that factor.
        const auto flat = GridMesh(21, 1.0f, [](float, float) { return kUp; });
        const auto ref = BodyOf(flat);
        std::vector<Vector3> grown;
        for (const auto& v : flat.verts) grown.emplace_back(10.0f + 1.5f * (v.x - 10.0f), 10.0f + 1.5f * (v.y - 10.0f), v.z);
        const FitSkin skin{grown, flat.tris, {}};
        ZoneSet zones;
        zones.zones.push_back({"half", ZoneRule::Cover, {}});
        for (std::uint32_t i = 0; i < flat.verts.size(); ++i) zones.zones[0].mask.emplace_back(i, 0.5f);

        constexpr float hA = 4.0f;
        const float want = (1.0f - kZoneWeaken * 0.5f) * Binding(hA);
        float lo = kBindFull, hi = kBindReach;  // Binding falls with h
        for (int k = 0; k < 60; ++k) (Binding(0.5f * (lo + hi)) > want ? lo : hi) = 0.5f * (lo + hi);
        const float hB = 0.5f * (lo + hi);

        const auto corner = [&](float h, const ZoneSet* z) {  // the cloth's far corner, solved
            const auto cloth = Shifted(GridMesh(11, 1.0f, [](float, float) { return 0.0f; }), Vector3(5, 5, kUp + h));
            FitInput in;
            in.shapes = {{"cloth", cloth.verts, cloth.tris}};
            in.ref = &ref;
            in.refUbe = grown;
            in.skin = &skin;
            in.zones = z;
            FitReport report;
            return SolveFit(in, report)[0].back();  // (15, 15) before growing, its target (17.5, 17.5)
        };
        const auto zoned = corner(hA, &zones);
        const auto weaker = corner(hB, nullptr);
        const auto plain = corner(hA, nullptr);
        const float same = std::hypot(zoned.x - weaker.x, zoned.y - weaker.y);
        const float apart = std::hypot(plain.x - weaker.x, plain.y - weaker.y);
        CHECK(same < 1e-3f);
        CHECK(apart > 0.02f);
        CHECK_NEAR(zoned.z, kUp + hA, 1e-3f);  // an outer layer keeps its height in a zone
    }
}

namespace {
    // A grid over the x and y coordinates given, at height z, normals up.
    Mesh Lattice(const std::vector<float>& xs, const std::vector<float>& ys, float z) {
        Mesh m;
        for (const float y : ys)
            for (const float x : xs) m.verts.emplace_back(x, y, z);
        const auto n = xs.size();
        const auto at = [&](std::size_t ix, std::size_t iy) { return static_cast<std::uint16_t>(iy * n + ix); };
        for (std::size_t iy = 0; iy + 1 < ys.size(); ++iy)
            for (std::size_t ix = 0; ix + 1 < n; ++ix) {
                m.tris.emplace_back(at(ix, iy), at(ix + 1, iy), at(ix + 1, iy + 1));
                m.tris.emplace_back(at(ix, iy), at(ix + 1, iy + 1), at(ix, iy + 1));
            }
        return m;
    }
}  // namespace

TEST(SolveFit_DenseRegionDoesNotOutweighSparse) {
    // A flat skin (x and y from -10 to 10, lifted by kUp, see SolveFit_BridgesAGrooveInAZone) and one outer sheet 5.8
    // over it, x from -6 to 6 and y from -4 to 4: columns every 0.25 on the left half, every 1 on the right one (four
    // times the points per area), rows every 0.5. So far up the binding is weak, so shape keeping and the targets
    // weigh about alike (bound fully, the targets win: both halves follow by more than 0.98). The UBE reference
    // stretches one half by 30 % in x, the right one or the left one: its targets move out, shape keeping holds the
    // sheet back. The sparse half must follow about as far as the dense one does (a weight per point: 0.743 against
    // 0.951; per area: 0.853 against 0.886).
    const auto flat = Shifted(GridMesh(41, 0.5f, [](float, float) { return kUp; }), Vector3(-10.0f, -10.0f, 0.0f));
    const auto ref = BodyOf(flat);
    std::vector<float> xs, ys;
    for (int k = -24; k <= 0; ++k) xs.push_back(0.25f * static_cast<float>(k));
    for (int k = 1; k <= 6; ++k) xs.push_back(static_cast<float>(k));
    for (int k = -8; k <= 8; ++k) ys.push_back(0.5f * static_cast<float>(k));
    const auto sheet = Lattice(xs, ys, kUp + 5.8f);
    // How far the stretched half follows its targets: its points' moves in x as a share of their targets' moves.
    const auto follows = [&](float side) {
        std::vector<Vector3> ube = flat.verts;
        for (auto& v : ube)
            if (side * v.x > 0.0f) v.x *= 1.3f;
        const FitSkin skin{ube, flat.tris, {}};
        FitInput in;
        in.shapes = {{"sheet", sheet.verts, sheet.tris}};
        in.ref = &ref;
        in.refUbe = ube;
        in.skin = &skin;
        FitReport report;
        const auto out = SolveFit(in, report)[0];
        float moved = 0.0f, wanted = 0.0f;
        for (std::size_t i = 0; i < out.size(); ++i) {
            if (!(side * sheet.verts[i].x > 0.0f)) continue;
            moved += out[i].x - sheet.verts[i].x;
            wanted += 0.3f * sheet.verts[i].x;
        }
        return moved / wanted;
    };
    const float sparse = follows(1.0f), dense = follows(-1.0f);
    CHECK(sparse >= 0.9f * dense);
}

TEST(SolveFit_TargetForcesBalanceByArea) {
    // A lattice like SolveFit_DenseRegionDoesNotOutweighSparse's, 1.5 over the flat skin: an outer shape bound by
    // Smoothstep(0.9) alike everywhere, with columns every 0.5 on the left half and every 1 on the right one (twice the
    // points per area). The UBE reference stretches the sparse right half by 30 % in x: the targets there are 1.3 x, on
    // the left x. Nothing is held and no layer lies beneath.
    // Exact after every global step: L (cotangent Laplacian plus seam springs) has zero row sums and the ARAP right side
    // adds +d and -d per edge, so summing all rows of (L + diag(k + kAnchor)) x = k t + kAnchor r + b leaves
    // sum_i k_i (x_i - t_i) + kAnchor sum_i (x_i - r_i) = 0, with k_i = kTargetStiffness * w * a_i.
    const auto flat = Shifted(GridMesh(41, 0.5f, [](float, float) { return kUp; }), Vector3(-10.0f, -10.0f, 0.0f));
    const auto ref = BodyOf(flat);
    std::vector<float> xs, ys;
    for (int k = -12; k <= 0; ++k) xs.push_back(0.5f * static_cast<float>(k));
    for (int k = 1; k <= 6; ++k) xs.push_back(static_cast<float>(k));
    for (int k = -8; k <= 8; ++k) ys.push_back(0.5f * static_cast<float>(k));
    const auto sheet = Lattice(xs, ys, kUp + 1.5f);
    std::vector<Vector3> ube = flat.verts;
    for (auto& v : ube)
        if (v.x > 0.0f) v.x *= 1.3f;
    const FitSkin skin{ube, flat.tris, {}};
    FitInput in;
    in.shapes = {{"sheet", sheet.verts, sheet.tris}};
    in.ref = &ref;
    in.refUbe = ube;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report)[0];
    CHECK(report.held == 0 && report.activeRounds == 0);

    // a_i as the solver takes it: a third of the point's triangles' area over the mean of all points, clamped to 0.1..10
    // (FitSolver's kAreaLeast..kAreaMost; at twice the density no point reaches it).
    std::vector<double> area(sheet.verts.size(), 0.0);
    for (const auto& t : sheet.tris) {
        const auto& p = sheet.verts;
        const double third = (p[t.p2] - p[t.p1]).cross(p[t.p3] - p[t.p1]).length() / 6.0;
        for (const auto v : {t.p1, t.p2, t.p3}) area[v] += third;
    }
    double mean = 0.0;
    for (const auto a : area) mean += a / static_cast<double>(area.size());
    for (auto& a : area) a = std::clamp(a / mean, 0.1, 10.0);
    const float follow = HeadSurface(ref.base, ref.tris).Bind(sheet.verts[0], kBindFull, kBindReach).follow;
    CHECK_NEAR(follow, 0.9f, 1e-4f);
    const double w = follow * follow * (3.0 - 2.0 * follow);
    double weighted = 0.0, weightedSize = 0.0, plain = 0.0, plainSize = 0.0, anchor = 0.0;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double target = sheet.verts[i].x > 0.0f ? 1.3 * sheet.verts[i].x : sheet.verts[i].x;
        const double miss = out[i].x - target;
        weighted += area[i] * miss;
        weightedSize += area[i] * std::fabs(miss);
        plain += miss;
        plainSize += std::fabs(miss);
        anchor += out[i].x - sheet.verts[i].x;
    }
    // The anchor's share, divided by kTargetStiffness * w as the a_i sum is (measured 1.1e-5).
    weighted += kAnchor / (kTargetStiffness * w) * anchor;
    // Weighted by area the misses cancel (measured 1.7e-5 of 0.494). Weighted per point they would cancel in the plain
    // sum instead, which here stays at 0.179 of its size (0.093 of 0.520): the check tells the two apart.
    CHECK(std::fabs(weighted) <= 0.02 * weightedSize);
    CHECK(std::fabs(plain) >= 0.1 * plainSize);
}

TEST(SolveFit_PinOnASteepSkinFallsBackToTheClosestPoint) {
    // A flat reference (x from -20 to 0, lifted by kUp) and a real skin that is a wall 80 degrees steep, its normal
    // pointing up and to -x. A loose inner point 0.1 over the reference aims at kSolveGap over it, straight above the
    // wall by 1 (0.17 from it): it is held. Traced down along the reference normal, each step shrinks the gap by only
    // cos 80, so 16 steps end 0.05 above the wall: held from there it stood 0.05 from the wall. The pin falls back to
    // the closest skin point and its normal instead.
    const auto flat = Shifted(GridMesh(21, 1.0f, [](float, float) { return kUp; }), Vector3(-20.0f, 0.0f, 0.0f));
    const auto ref = BodyOf(flat);
    const float slope = std::tan(80.0f * 3.14159265f / 180.0f);
    auto wall = GridMesh(41, 0.25f, [&](float u, float) { return kUp - 0.75f + slope * (u - 5.0f) * 0.2f; });
    for (auto& v : wall.verts) v.x = -12.0f + 0.2f * v.x;  // u from 0 to 10 -> x from -12 to -10
    const FitSkin skin{wall.verts, wall.tris, {}};
    const Vector3 point(-11.0f, 5.0f, kUp + 0.1f);
    const HeadSurface surface(skin.base, skin.tris);
    CHECK_NEAR(surface.Height(point + Vector3(0.0f, 0.0f, 0.15f)), std::cos(80.0f * 3.14159265f / 180.0f), 0.01f);
    FitInput in;
    in.shapes = {{"point", {point}, {}}};
    in.ref = &ref;
    in.refUbe = flat.verts;
    in.skin = &skin;
    FitReport report;
    const auto out = SolveFit(in, report);
    CHECK(report.held == 1);
    CHECK_NEAR(surface.Height(out[0][0]), kSolveGap, 0.01f);
}

namespace {
    std::filesystem::path ZoneDir(const char* name) {
        const auto dir = std::filesystem::temp_directory_path() / name;
        std::filesystem::remove_all(dir);
        std::filesystem::create_directories(dir);
        return dir;
    }

    void WriteText(const std::filesystem::path& file, const std::string& text) {
        std::ofstream(file, std::ios::binary) << text;
    }
}  // namespace

TEST(LoadZones_ReadsRulesAndSkipsBrokenFiles) {
    const auto dir = ZoneDir("ubeconv_zones");
    WriteText(dir / "zones.ini", "a=bridge\nb=cover\nc=cover\n");
    WriteText(dir / "a.txt", "3\t0.5\n");
    WriteText(dir / "b.txt", "x\ty\n");
    std::vector<std::string> warnings;
    const auto set = LoadZones(dir, warnings);
    CHECK(set.zones.size() == 1);
    if (set.zones.size() == 1) {
        const auto& a = set.zones[0];
        CHECK(a.name == "a");
        CHECK(a.rule == ZoneRule::Bridge);
        CHECK((a.mask == std::vector<std::pair<std::uint32_t, float>>{{3, 0.5f}}));
    }
    CHECK(warnings.size() == 2);
    std::filesystem::remove_all(dir);
}

TEST(LoadZones_ClampsWeightsAndWarnsWithoutIni) {
    const auto dir = ZoneDir("ubeconv_zones_clamp");
    std::vector<std::string> warnings;
    CHECK(LoadZones(dir, warnings).zones.empty());
    CHECK(warnings.size() == 1);
    WriteText(dir / "zones.ini", "; comment\r\n\r\n d = Cover \r\n");
    WriteText(dir / "d.txt", "1\t1.5\r\n2\t-0.5\r\n\r\n");
    warnings.clear();
    const auto set = LoadZones(dir, warnings);
    CHECK(warnings.empty());
    CHECK(set.zones.size() == 1);
    if (set.zones.size() == 1) {
        CHECK(set.zones[0].name == "d");
        CHECK(set.zones[0].rule == ZoneRule::Cover);
        CHECK((set.zones[0].mask == std::vector<std::pair<std::uint32_t, float>>{{1, 1.0f}, {2, 0.0f}}));
    }
    std::filesystem::remove_all(dir);
}

TEST(LoadZones_BadNameWarnsAndDoesNotThrow) {
    const auto dir = ZoneDir("ubeconv_zones_name");
    // An ANSI umlaut (0xE4, not UTF-8) in one name: the path of its file cannot be built.
    WriteText(dir / "zones.ini", std::string("\xE4") + "rm=bridge\nok=cover\n");
    WriteText(dir / "ok.txt", "1\t1\n");
    std::vector<std::string> warnings;
    ZoneSet set;
    bool threw = false;
    try {
        set = LoadZones(dir, warnings);
    } catch (...) {
        threw = true;
    }
    CHECK(!threw);
    CHECK(set.zones.size() == 1 && set.zones[0].name == "ok");
    CHECK(warnings.size() == 1);
    std::filesystem::remove_all(dir);
}

// fitcheck measures a conversion's output against the 3BA original: shapes by name (repeated names in order), points by
// vertex index. Shapes of the output the original lacks (the spliced body) are ignored.
TEST(MatchShapes_ByNameAndOrder) {
    const std::vector<FitShape> shapes{{"Cape", {Vector3(0, 0, 0), Vector3(1, 0, 0)}, {}},
                                       {"Strap", {Vector3(2, 0, 0)}, {}},
                                       {"Strap", {Vector3(3, 0, 0), Vector3(4, 0, 0)}, {}}};
    const std::vector<FitShape> out{{"BaseShape", {Vector3(9, 9, 9)}, {}},
                                    {"Strap", {Vector3(2, 0, 1)}, {}},
                                    {"Cape", {Vector3(0, 0, 1), Vector3(1, 0, 1)}, {}},
                                    {"Strap", {Vector3(3, 0, 1), Vector3(4, 0, 1)}, {}}};
    CHECK(MatchShapes(shapes, out) == std::vector<std::size_t>({2, 1, 3}));

    const auto throws = [&](const std::vector<FitShape>& o) {
        try {
            MatchShapes(shapes, o);
        } catch (const std::runtime_error&) {
            return true;
        }
        return false;
    };
    CHECK(throws({out[0], out[1], out[2]}));  // the second Strap is missing
    auto shorter = out;
    shorter[2].verts.pop_back();  // Cape lost a vertex
    CHECK(throws(shorter));
}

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

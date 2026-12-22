#include "Field.h"
#include "check.h"
#include "meshes.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>

using namespace ubeconv;

namespace {
    using Tris = std::vector<nifly::Triangle>;

    FieldShape Shaped(const char* name, Mesh m, bool shown = true) { return {name, std::move(m.verts), std::move(m.tris), shown}; }
    Mesh Shifted(Mesh m, const Vector3& d) {
        for (auto& v : m.verts) v += d;
        return m;
    }
    // 8 x 8 skin at z = 0, with a bump inside one face of Cloth.
    Mesh Skin(float bump) {
        return GridMesh(81, 0.1f, [bump](float x, float y) { return std::hypot(x - 4.3f, y - 1.7f) < 0.4f ? bump : 0.0f; });
    }
    // 6 x 6, off the skin's open border.
    Mesh Cloth(float z) { return Shifted(GridMesh(4, 2.0f, [](float, float) { return 0.0f; }), Vector3(1, 1, z)); }
    // Two walls x = -1 and x = 1; the second wall's vertices follow the first's.
    Mesh Walls() {
        Mesh m;
        for (const float x : {-1.0f, 1.0f}) {
            const auto grid = GridMesh(9, 1.0f, [](float, float) { return 0.0f; });
            const auto at = static_cast<std::uint16_t>(m.verts.size());
            for (const auto& v : grid.verts) m.verts.emplace_back(x, v.x - 4.0f, v.y - 4.0f);
            for (const auto& t : grid.tris) m.tris.emplace_back(t.p1 + at, t.p2 + at, t.p3 + at);
        }
        return m;
    }
    // A cube of edge 1.6 whose corners are split into three vertices each, like at UV seams.
    Mesh Cube() {
        Mesh m;
        for (int axis = 0; axis < 3; ++axis)
            for (const float side : {-0.8f, 0.8f}) {
                const auto at = static_cast<std::uint16_t>(m.verts.size());
                for (const auto& [u, v] : {std::pair{-0.8f, -0.8f}, std::pair{0.8f, -0.8f}, std::pair{0.8f, 0.8f}, std::pair{-0.8f, 0.8f}}) {
                    Vector3 p;
                    p[axis] = side, p[(axis + 1) % 3] = u, p[(axis + 2) % 3] = v;
                    m.verts.push_back(p);
                }
                m.tris.emplace_back(at, at + 1, at + 2);
                m.tris.emplace_back(at, at + 2, at + 3);
            }
        return m;
    }
    float EdgeError(const Mesh& was, const std::vector<Vector3>& is) {
        float most = 0.0f;
        for (const auto& t : was.tris)
            for (const auto& [a, b] : {std::pair{t.p1, t.p2}, std::pair{t.p2, t.p3}, std::pair{t.p3, t.p1}})
                most = std::max(most, std::abs(is[a].DistanceTo(is[b]) - was.verts[a].DistanceTo(was.verts[b])));
        return most;
    }
    std::vector<Vector3> Add(std::vector<Vector3> v, const std::vector<Vector3>& d) {
        for (std::size_t i = 0; i < v.size(); ++i) v[i] += d[i];
        return v;
    }
    int Through(const FieldShape& s, const std::vector<Vector3>& verts, const HeadSurface& skin) {
        return static_cast<int>(std::ranges::count(SkinThrough({s.name, verts, s.tris}, skin), true));
    }
    std::vector<Vector3> Up(std::size_t n) { return std::vector<Vector3>(n, Vector3(0, 0, 1)); }

    // A sphere as 3BA body and, moved by `move`, as UBE body.
    Assets Balls(const std::function<Vector3(const Vector3&)>& move) {
        Assets a;
        const auto ball = SphereMesh(5.0f, 24, 32);
        a.ref.base = ball.verts, a.ref.tris = ball.tris;
        for (std::uint32_t i = 0; i < ball.verts.size(); ++i) a.ref.sliders[a.refSlider][i] = move(ball.verts[i]);
        a.torso.base = ball.verts, a.torso.tris = ball.tris;
        for (auto& v : a.torso.base) v += move(v);
        a.ube.base = a.torso.base;
        return a;
    }
}

TEST(SkinField_AUniformMoveArrivesExactly) {
    const auto ball = SphereMesh(5.0f, 24, 32);
    const SkinField f(ball.verts, ball.tris);
    SparseDiff moves;
    for (std::uint32_t i = 0; i < ball.verts.size(); ++i) moves[i] = Vector3(0.3f, -0.2f, 0.1f);
    for (const float r : {5.5f, 9.0f})
        CHECK((Blend(f.At(Vector3(0, r, 0), 1.0f), moves) - Vector3(0.3f, -0.2f, 0.1f)).length() < 1e-3f);
}

TEST(SkinField_OpposingWallsCancelInTheMiddle) {
    const auto w = Walls();
    const SkinField f(w.verts, w.tris);
    SparseDiff moves;
    for (std::uint32_t i = 0; i < w.verts.size(); ++i) moves[i] = Vector3(w.verts[i].x < 0 ? -0.5f : 0.5f, 0, 0);
    CHECK(Blend(f.At(Vector3(0, 0, 0), 1.0f), moves).length() < 0.02f);
}

TEST(SkinField_MissingSliderEntriesCountAsZero) {
    const auto w = Walls();
    const SkinField f(w.verts, w.tris);
    SparseDiff moves;
    for (std::uint32_t i = 0; i < w.verts.size() / 2; ++i) moves[i] = Vector3(-0.5f, 0, 0);
    CHECK_NEAR(Blend(f.At(Vector3(0, 0, 0), 1.0f), moves).x, -0.25f, 0.02f);
}

// Cells far away are left out or taken as one place: the plain sum over all of the skin, to 0.001.
TEST(SkinField_CellsAnswerLikeThePlainSum) {
    const auto ball = SphereMesh(30.0f, 90, 120);
    const SkinField f(ball.verts, ball.tris);
    const auto wave = [](const Vector3& v) { return Vector3(std::sin(v.x * 0.3f), std::cos(v.y * 0.2f), v.z * 0.05f); };
    SparseDiff moves;
    for (std::uint32_t i = 0; i < ball.verts.size(); ++i) moves[i] = wave(ball.verts[i]);
    for (const Vector3 p : {Vector3(0, 30.2f, 0), Vector3(17, 17, 18.5f), Vector3(29, 1, 2), Vector3(0, 0, 36), Vector3(-33, 20, 5)})
        for (const float eps : {0.6f, 1.0f}) {
            Vector3 move, normal;
            double all = 0.0;
            for (const auto& t : ball.tris) {
                const auto &a = ball.verts[t.p1], &b = ball.verts[t.p2], &c = ball.verts[t.p3];
                const auto cross = (b - a).cross(c - a);
                // The same pieces as the field.
                const int m = std::clamp(static_cast<int>(std::ceil(std::max({a.DistanceTo(b), b.DistanceTo(c), c.DistanceTo(a)}) / kFieldPiece)), 1, 6);
                const auto piece = [&](float u, float v) {
                    const auto q = (a * (1 - u - v) + b * u + c * v) - p;
                    const float r = q.dot(q) + eps * eps, w = cross.length() / (m * m) / (r * r);
                    move += (moves[t.p1] * (1 - u - v) + moves[t.p2] * u + moves[t.p3] * v) * w;
                    normal += cross / cross.length() * w;
                    all += w;
                };
                if (cross.length() < 1e-7f) continue;
                for (int i = 0; i < m; ++i)
                    for (int j = 0; i + j < m; ++j) {
                        piece((i + 1 / 3.0f) / m, (j + 1 / 3.0f) / m);
                        if (i + j < m - 1) piece((i + 2 / 3.0f) / m, (j + 2 / 3.0f) / m);
                    }
            }
            const float leftOut = (Blend(f.At(p, eps), moves) - move / static_cast<float>(all)).length();
            CHECK(leftOut < 0.02f);  // the smallest shares are left out of At by design
            auto n = f.Outward(p, eps);
            normal.Normalize();
            CHECK((n.dot(normal) < 0 ? n * -1.0f : n).DistanceTo(normal) < 1e-3f);
        }
}

TEST(SkinField_OutwardIgnoresTheWindingAndNeedsTriangles) {
    for (const bool flip : {false, true}) {
        const auto ball = SphereMesh(5.0f, 24, 32, flip);
        const auto n = SkinField(ball.verts, ball.tris).Outward(Vector3(0, 6, 0), 1.0f);
        CHECK_NEAR(n.length(), 1.0f, 1e-3f);
        CHECK(n.y > 0.99f);
    }
    bool threw = false;
    try {
        SkinField({Vector3(1, 2, 3)}, {});
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);
}

TEST(WantedHeight_KeepsFarAndHidden) {
    CHECK_NEAR(WantedHeight(1.0f), 1.0f, 0.02f);
    CHECK_NEAR(WantedHeight(0.0f), 0.1f, 1e-3f);
    CHECK_NEAR(WantedHeight(-1.0f), -1.0f, 1e-4f);
    for (float h = -1.5f; h < 3.0f; h += 0.05f) CHECK(WantedHeight(h + 0.05f) > WantedHeight(h));
}

TEST(Rigidify_KeepsEveryEdgeOfABuckle) {
    const auto cube = Cube();
    auto bent = cube.verts;
    for (auto& v : bent) v = Vector3(v.x + 0.3f * v.z * v.z + 5.0f, v.y * 1.2f, v.z + 0.4f * v.x);
    Rigidify(cube.verts, bent, RigidPieces(Shaped("buckle", cube)));
    CHECK(EdgeError(cube, bent) < 1e-3f);
    Vector3 middle;
    for (const auto& v : bent) middle += v / static_cast<float>(bent.size());
    CHECK(middle.x > 4.5f);  // it went along
}

TEST(Rigidify_FollowsAPureRotation) {
    const auto cube = Cube();
    auto turned = cube.verts;
    for (auto& v : turned) v = Vector3(-v.y, v.x, v.z);
    auto fitted = turned;
    Rigidify(cube.verts, fitted, RigidPieces(Shaped("buckle", cube)));
    for (std::size_t i = 0; i < turned.size(); ++i) CHECK(fitted[i].DistanceTo(turned[i]) < 1e-3f);
}

TEST(Rigidify_FlatAndLinePieces) {
    const Mesh flat = GridMesh(2, 1.0f, [](float, float) { return 0.0f; });
    const Mesh line{{Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(2, 0, 0)}, {nifly::Triangle(0, 1, 2)}};
    for (const auto& m : {flat, line}) {
        auto bent = m.verts;
        for (auto& v : bent) v = Vector3(v.x * 1.3f, v.y + 0.2f * v.x * v.x, v.z + 0.5f * v.x);
        Rigidify(m.verts, bent, RigidPieces(Shaped("x", m)));
        for (const auto& v : bent) CHECK(std::isfinite(v.x + v.y + v.z));
        CHECK(EdgeError(m, bent) < 1e-3f);
    }
}

TEST(RigidPieces_JoinsUvSeamsAndSkipsCloth) {
    CHECK(RigidPieces(Shaped("cube", Cube())).size() == 1);
    CHECK(RigidPieces(Shaped("cube", Cube())).front().size() == 24);
    CHECK(RigidPieces(Shaped("cloth", GridMesh(10, 1.0f, [](float, float) { return 0.0f; }))).empty());
}

TEST(PushOut_LiftsAFaceOverABump) {
    const auto flat = Skin(0.0f), bumpy = Skin(0.3f);
    const HeadSurface was(flat.verts, flat.tris), is(bumpy.verts, bumpy.tris);
    const auto cloth = Shaped("cloth", Cloth(0.1f));
    CHECK(Through(cloth, cloth.from, is) >= 1);
    const FieldGuard g({cloth}, was);
    const auto d = g.PushOut(cloth.from, is, Up(cloth.from.size()), {}, 12, true);
    CHECK(Through(cloth, Add(cloth.from, d), is) == 0);
    for (const auto& v : d) CHECK(v.z >= 0.0f && v.z < 1.0f);
}

TEST(PushOut_LeavesHiddenHemsAndCutSkin) {
    const auto flat = Skin(0.0f), bumpy = Skin(0.3f);
    const HeadSurface was(flat.verts, flat.tris), is(bumpy.verts, bumpy.tris);
    const auto hem = Shaped("hem", Cloth(-1.0f)), cloth = Shaped("cloth", Cloth(0.1f));
    for (const auto& v : FieldGuard({hem}, was).PushOut(hem.from, is, Up(hem.from.size()), {}, 12, true)) CHECK(v.length() < 1e-4f);
    const std::vector<bool> gone(bumpy.verts.size(), true);
    for (const auto& v : FieldGuard({cloth}, was).PushOut(cloth.from, is, Up(cloth.from.size()), gone, 12, true)) CHECK(v.length() < 1e-4f);
}

TEST(PushOut_AFaceIntoTheBodyStaysWhereItWas) {
    // Boot linings and plate rims run down into the body. The skin shows no more than in the original: nothing to push.
    const auto flat = Skin(0.0f);
    const HeadSurface was(flat.verts, flat.tris);
    const auto lining = Shaped("lining", Shifted(GridMesh(13, 0.5f, [](float x, float) { return 1.0f - 0.5f * x; }), Vector3(1, 1, 0)));
    const FieldGuard g({lining}, was);
    for (const auto& v : g.PushOut(lining.from, was, Up(lining.from.size()), {}, 12, true)) CHECK(v.length() < 0.011f);
}

TEST(PushOut_TheSkinInTheArmorsOwnFileCounts) {
    // Cut or shaped another way than the reference: the reference skin stands above the cloth, the file's own does not.
    const auto high = Shifted(Skin(0.0f), Vector3(0, 0, 10)), low = Shifted(Skin(0.0f), Vector3(0, 0, 9.5f));
    const HeadSurface was(high.verts, high.tris), own(low.verts, low.tris);
    const auto cloth = Shaped("cloth", Cloth(9.8f));
    const auto moved = [&](const FieldGuard& g) { return Add(cloth.from, g.PushOut(cloth.from, was, Up(cloth.from.size()), {}, 12, true)); };
    CHECK(Through(cloth, moved(FieldGuard({cloth}, was)), was) > 0);
    CHECK(Through(cloth, moved(FieldGuard({cloth}, was, &own)), was) == 0);
}

TEST(PushOut_CoversSkinTheOriginalBodyDidNotHave) {
    // The 3BA body ends (a neck seam), the UBE body goes on a little under the collar.
    const auto wide = Skin(0.0f);
    const auto narrow = GridMesh(41, 0.1f, [](float, float) { return 0.0f; });
    const HeadSurface was(narrow.verts, narrow.tris), is(wide.verts, wide.tris);
    const auto collar = Shaped("collar", Cloth(-0.1f));
    const FieldGuard g({collar}, was);
    CHECK(std::isnan(g.Heights().back()));
    CHECK(Add(collar.from, g.PushOut(collar.from, is, Up(collar.from.size()), {}, 12, true)).back().z > 0.0f);
    // Deep inside it is no collar but a lining.
    const auto lining = Shaped("lining", Cloth(-1.0f));
    CHECK(FieldGuard({lining}, was).PushOut(lining.from, is, Up(lining.from.size()), {}, 12, true).back().length() < 1e-4f);
}

TEST(PushOut_CoversSkinTheArmorsOwnFileDidNotHave) {
    // The reference body goes on where the file's own ends: the skin that shows there now is new.
    const auto wide = Shifted(Skin(0.0f), Vector3(0, 0, 10)), narrow = Shifted(GridMesh(41, 0.1f, [](float, float) { return 0.0f; }), Vector3(0, 0, 10));
    const HeadSurface was(wide.verts, wide.tris), own(narrow.verts, narrow.tris);
    const auto collar = Shaped("collar", Cloth(9.9f));
    const auto d = FieldGuard({collar}, was, &own).PushOut(collar.from, was, Up(collar.from.size()), {}, 12, true);
    CHECK(d.back().z > 0.1f);
}

TEST(PushOut_ALiningPastTheSkinsBorderStaysWhereItWas) {
    // The file's body is cut under the sleeve, whose lining runs down into the arm there.
    const auto wide = Shifted(Skin(0.0f), Vector3(0, 0, 10)), narrow = Shifted(GridMesh(11, 0.1f, [](float, float) { return 0.0f; }), Vector3(0, 0, 10));
    const HeadSurface was(wide.verts, wide.tris), own(narrow.verts, narrow.tris);
    const auto lining = Shaped("lining", Shifted(GridMesh(4, 2.0f, [](float x, float) { return 10.2f - 0.5f * x; }), Vector3(1.5f, 1.5f, 0)));
    for (const auto& v : FieldGuard({lining}, was, &own).PushOut(lining.from, was, Up(lining.from.size()), {}, 12, true)) CHECK(v.length() < 0.011f);
}

TEST(PushOut_LargeFacesAreCheckedEveryHalfUnit) {
    // A narrow bump under a face 6 wide.
    const auto flat = Skin(0.0f);
    const auto bumpy = GridMesh(81, 0.1f, [](float x, float y) { return std::hypot(x - 3.5f, y - 2.5f) < 0.3f ? 0.3f : 0.0f; });
    const HeadSurface was(flat.verts, flat.tris), is(bumpy.verts, bumpy.tris);
    const auto plate = Shaped("plate", Shifted(GridMesh(2, 6.0f, [](float, float) { return 0.0f; }), Vector3(1, 1, 0.1f)));
    const auto moved = Add(plate.from, FieldGuard({plate}, was).PushOut(plate.from, is, Up(plate.from.size()), {}, 12, true));
    float most = 0.0f;
    for (const auto& v : moved) most = std::max(most, v.z);
    CHECK(most > 0.15f);
}

TEST(PushOut_LiftsTheOuterLayer) {
    const auto flat = Skin(0.0f);
    const HeadSurface was(flat.verts, flat.tris);
    const auto inner = Shaped("inner", Cloth(0.1f)), outer = Shaped("outer", Cloth(0.25f));
    const FieldGuard g({inner, outer}, was);
    // The inner layer already came out to 0.4, through the outer one.
    auto points = Cloth(0.4f).verts;
    points.insert(points.end(), outer.from.begin(), outer.from.end());
    const auto moved = Add(points, g.PushOut(points, was, Up(points.size()), {}, 12, true));
    const std::size_t n = inner.from.size();
    const std::vector<Vector3> in(moved.begin(), moved.begin() + n), out(moved.begin() + n, moved.end());
    CHECK(SwappedPoints({{"inner", inner.from, inner.tris}, {"outer", outer.from, outer.tris}},
                        {{"inner", in, inner.tris}, {"outer", out, outer.tris}}) == 0);
    for (const auto& v : in) CHECK(v.z > 0.399f);
    for (const auto& v : out) CHECK(v.z > 0.42f);
}

TEST(PushOut_LayersThatCrossInTheOriginalDoNotClimb) {
    // Two rippled sheets through each other: each is the outer one in places.
    const auto flat = Skin(0.0f);
    const HeadSurface was(flat.verts, flat.tris);
    const auto sheet = [](float phase) {
        return Shifted(GridMesh(25, 0.25f, [phase](float x, float) { return 0.3f + 0.1f * std::sin(3.0f * x + phase); }), Vector3(1, 1, 0));
    };
    const auto a = Shaped("a", sheet(0.0f)), b = Shaped("b", sheet(3.14159f));
    const FieldGuard g({a, b}, was);
    auto points = a.from;
    for (const auto& v : b.from) points.push_back(v - Vector3(0, 0, 0.05f * std::sin(5.0f * v.y)));
    const auto most = [&](int rounds) {
        float m = 0.0f;
        for (const auto& v : g.PushOut(points, was, Up(points.size()), {}, rounds, true)) m = std::max(m, static_cast<float>(v.length()));
        return m;
    };
    CHECK(most(12) < 0.12f);
    CHECK(most(40) < most(12) + 0.01f);
}

TEST(FitShapes_LayersOfDifferentDensityMoveAlike) {
    // The body grows a ridge. The averaging must cover the same area for the dense layer's points and the coarse one's.
    const auto a = Balls([](const Vector3& v) { return v * (0.12f * std::exp(-v.x * v.x)); });
    const auto inner = Shaped("inner", SphereMesh(5.25f, 160, 220)), outer = Shaped("outer", SphereMesh(5.35f, 60, 80));
    const auto fit = FitShapes(a, {inner, outer}, {a.ube.base, a.ube.base}, {});
    const auto& in = fit.verts[1].at(0);
    CHECK(MeasureEdges({"", inner.from, inner.tris}, {"", in, inner.tris}).creases == 0);
    CHECK(SwappedPoints({{"i", inner.from, inner.tris}, {"o", outer.from, outer.tris}},
                        {{"i", in, inner.tris}, {"o", fit.verts[1].at(1), outer.tris}}) == 0);
}

TEST(PushOut_CrossingLayersGetTheirOrderBack) {
    // One sheet runs slanted through the other: neither is the outer one, both give way by half.
    const auto flat = Skin(0.0f);
    const HeadSurface was(flat.verts, flat.tris);
    const auto sheet = [](float slope) {
        return Shifted(GridMesh(25, 0.25f, [slope](float x, float) { return 0.5f + slope * (x - 3.0f); }), Vector3(1, 1, 0));
    };
    const auto a = Shaped("a", sheet(0.0f)), b = Shaped("b", sheet(0.15f));
    const FieldGuard g({a, b}, was);
    auto points = a.from;
    for (const auto& v : b.from) points.push_back(v + Vector3(0, 0, 0.2f * std::sin(5.0f * v.y)));
    const auto swapped = [&](const std::vector<Vector3>& v) {
        const auto n = a.from.size();
        return SwappedPoints({{"a", a.from, a.tris}, {"b", b.from, b.tris}},
                             {{"a", {v.begin(), v.begin() + n}, a.tris}, {"b", {v.begin() + n, v.end()}, b.tris}});
    };
    const auto d = g.PushOut(points, was, Up(points.size()), {}, 12, true);
    CHECK(swapped(points) > 20);
    CHECK(swapped(Add(points, d)) * 5 < swapped(points));
    for (const auto& v : d) CHECK(v.length() < 0.25f);
}

TEST(PushOut_GivesUpWhereAPushDoesNotHelp) {
    // Outward is wrong here: it runs along the skin. Pushing on would carry the cloth away.
    const auto flat = Skin(0.0f);
    const HeadSurface skin(flat.verts, flat.tris);
    const auto cloth = Shaped("cloth", Cloth(0.1f));
    const FieldGuard g({cloth}, skin);
    const auto low = Cloth(-0.1f).verts;
    for (const auto& v : g.PushOut(low, skin, std::vector<Vector3>(low.size(), Vector3(1, 0, 0)), {}, 12, true)) CHECK(v.length() < 1.0f);
}

TEST(FitShapes_KeepsHeightAndShapeOnAMovedBody) {
    // The UBE body: the same ball, wider by 0.5 along x.
    const auto a = Balls([](const Vector3& v) { return Vector3(v.x * 0.1f, 0, 0); });
    const auto shell = Shaped("shell", SphereMesh(5.3f, 24, 32));
    const auto fit = FitShapes(a, {shell}, {a.ube.base, a.ube.base}, {});
    CHECK(fit.names == std::vector<std::string>{"shell"});
    const HeadSurface skin(a.ube.base, a.torso.tris);
    for (int variant = 0; variant < 2; ++variant) {
        const auto& v = fit.verts[variant].at(0);
        CHECK(v.size() == shell.from.size());
        CHECK(Through(shell, v, skin) == 0);
        for (const auto& p : v) CHECK_NEAR(skin.Height(p), 0.32f, 0.1f);
    }
}

TEST(FitShapes_AShapeWithoutTrianglesOnlyGoesAlong) {
    const auto a = Balls([](const Vector3&) { return Vector3(0.5f, 0, 0); });
    const FieldShape bare{"bare", {Vector3(0, 6, 0), Vector3(0, 0, 6)}, {}};
    const auto fit = FitShapes(a, {bare, Shaped("shell", SphereMesh(5.3f, 24, 32))}, {a.ube.base, a.ube.base}, {});
    CHECK((fit.verts[1].at(0)[0] - Vector3(0.5f, 6, 0)).length() < 0.1f);
}

namespace {
    // Every vertex within 0.4 of (x, y) moves up by `up`.
    void Bump(SparseDiff& to, const Mesh& skin, float x, float y, float up) {
        for (std::uint32_t i = 0; i < skin.verts.size(); ++i)
            if (std::hypot(skin.verts[i].x - x, skin.verts[i].y - y) < 0.4f) to[i] = Vector3(0, 0, up);
    }
    std::vector<Vector3> With(std::vector<Vector3> v, const SparseDiff& d, float value) {
        for (const auto& [i, x] : d) v[i] += x * value;
        return v;
    }
    std::vector<Vector3> Scaled(std::vector<Vector3> v, float value) {
        for (auto& x : v) x *= value;
        return v;
    }
    // A ball whose slider "Out" lifts a spot around (0, 5, 0) of radius 1.2, "Up" the same spot again.
    Assets BallWithSliders(float lift) {
        auto a = Balls([](const Vector3&) { return Vector3(); });
        for (std::uint32_t i = 0; i < a.ube.base.size(); ++i) {
            const auto& v = a.ube.base[i];
            if (v.DistanceTo(Vector3(0, 5, 0)) < 1.2f) a.ube.sliders["Out"][i] = a.ube.sliders["Up"][i] = v * (lift / 5.0f);
            a.ube.sliders["Tiny"][i] = Vector3(0, 0, 0.0004f);
        }
        return a;
    }
}

namespace {
    // Above the origin: HeadSurface takes the side facing away from it.
    Mesh HighSkin() { return Shifted(Skin(0.0f), Vector3(0, 0, 10)); }
    FieldRest Resting(const FieldGuard& g, const Mesh& skin, std::vector<Vector3> points) {
        FieldRest r{std::move(points)};
        r.outward = Up(r.points.size());
        r.skin.emplace(skin.verts, skin.tris);
        r.under = g.Under(r.points, *r.skin);
        return r;
    }
    int ThroughAt(const FieldShape& s, const FieldRest& on, const Mesh& skin, const SparseDiff& slider, const std::vector<Vector3>& morph, float value) {
        return Through(s, Add(on.points, Scaled(morph, value)), HeadSurface(With(skin.verts, slider, value), skin.tris));
    }
}

TEST(GuardSlider_ABumpFromOneSliderStaysUnder) {
    const auto flat = HighSkin();
    const auto cloth = Shaped("cloth", Shifted(Cloth(0.4f), Vector3(0, 0, 10)));
    const FieldGuard g({cloth}, HeadSurface(flat.verts, flat.tris));
    SparseDiff slider;
    Bump(slider, flat, 4.3f, 1.7f, 0.6f);
    const std::vector<Vector3> none(cloth.from.size());
    const FieldRest on[]{Resting(g, flat, cloth.from)};
    CHECK(ThroughAt(cloth, on[0], flat, slider, none, 1.0f) > 0);
    CHECK(ThroughAt(cloth, on[0], flat, slider, GuardSlider(g, on, none, slider, {}), 1.0f) == 0);
}

TEST(GuardSlider_NegativeValueGetsNoWorse) {
    const auto flat = HighSkin();
    const auto cloth = Shaped("cloth", Shifted(Cloth(0.1f), Vector3(0, 0, 10)));
    const FieldGuard g({cloth}, HeadSurface(flat.verts, flat.tris));
    SparseDiff slider;
    Bump(slider, flat, 4.3f, 1.7f, 0.6f);
    const std::vector<Vector3> none(cloth.from.size());
    const FieldRest on[]{Resting(g, flat, cloth.from)};
    CHECK(ThroughAt(cloth, on[0], flat, slider, none, -1.0f) == 0);
    CHECK(ThroughAt(cloth, on[0], flat, slider, GuardSlider(g, on, none, slider, {}), -1.0f) == 0);
}

// The looser body's correction is harmless there and too much for the tighter one.
TEST(GuardSlider_NegativeValueGetsNoWorseOnEitherBody) {
    const auto flat = HighSkin();
    for (const auto& [name, mesh] : {std::pair{"cloth", Cloth(0.0f)}, std::pair{"buckle", Shifted(Cube(), Vector3(4.6f, 2.0f, 0.8f))}}) {
        const auto shape = Shaped(name, Shifted(mesh, Vector3(0, 0, 10.1f)));
        const FieldGuard g({shape}, HeadSurface(flat.verts, flat.tris));
        SparseDiff slider;
        Bump(slider, flat, 4.3f, 1.7f, 0.5f);
        const std::vector<Vector3> none(shape.from.size());
        const std::array on{Resting(g, flat, Shifted(mesh, Vector3(0, 0, 10.05f)).verts), Resting(g, flat, Shifted(mesh, Vector3(0, 0, 10.35f)).verts)};
        const auto m = GuardSlider(g, on, none, slider, {});
        for (const auto& b : on) {
            CHECK(ThroughAt(shape, b, flat, slider, none, -1.0f) == 0);
            CHECK(ThroughAt(shape, b, flat, slider, m, -1.0f) == 0);
        }
        if (name == std::string("buckle")) CHECK(EdgeError(mesh, Add(mesh.verts, m)) < 0.02f);
    }
}

TEST(FitShapes_MorphOfARigidPieceKeepsItRigid) {
    const auto a = BallWithSliders(1.0f);
    const auto cube = Shifted(Cube(), Vector3(0.9f, 6.0f, 0));
    const auto fit = FitShapes(a, {Shaped("buckle", cube)}, {a.ube.base, a.ube.base}, {});
    const auto& morph = fit.morphs.at(0).at("Out");
    CHECK(!morph.empty());
    const auto& rest = fit.verts[1].at(0);
    CHECK(EdgeError({rest, cube.tris}, With(rest, morph, 0.1f)) < 1e-2f);
}

// Each slider alone stays under the cloth, so no check corrects it: what the cloth lags behind the skin adds up in a preset.
TEST(FitShapes_ManySlidersTogetherStayUnder) {
    auto a = Balls([](const Vector3&) { return Vector3(); });
    std::map<std::string, float> all;
    SparseDiff bump;
    for (std::uint32_t i = 0; i < a.ube.base.size(); ++i)
        if (const float d = a.ube.base[i].DistanceTo(Vector3(5, 0, 0)); d < 2.5f) bump[i] = Vector3(0.1f * (1.0f - d / 2.5f), 0, 0);
    for (int k = 0; k < 12; ++k) a.ube.sliders["S" + std::to_string(k)] = bump, all["S" + std::to_string(k)] = 1.0f;
    const auto shell = Shaped("shell", SphereMesh(5.3f, 48, 64));
    const auto fit = FitShapes(a, {shell}, {a.ube.base, a.ube.base}, {});
    auto skin = a.ube.base, cloth = fit.verts[1].at(0);
    for (const auto& [name, value] : all) skin = With(skin, a.ube.sliders.at(name), value), cloth = With(cloth, fit.morphs.at(0).at(name), value);
    CHECK(Through(shell, cloth, HeadSurface(skin, a.torso.tris)) == 0);
}

TEST(FitShapes_DropsTinyMorphOffsets) {
    const auto a = BallWithSliders(0.3f);
    const auto fit = FitShapes(a, {Shaped("shell", SphereMesh(5.3f, 24, 32))}, {a.ube.base, a.ube.base}, {});
    CHECK(fit.morphs.at(0).contains("Out") && !fit.morphs.at(0).contains("Tiny"));
    for (const auto& [name, diff] : fit.morphs.at(0)) {
        CHECK(!diff.empty());
        for (const auto& [i, d] : diff) CHECK(d.length() >= 0.001f);
    }
}

// The gentler settings: nothing is moved that skin does not come through.
TEST(FitShapes_WithoutHeightsAndLiftTheFieldCarriesItAlone) {
    const auto a = BallWithSliders(0.25f);
    const auto shell = Shaped("shell", SphereMesh(5.03f, 24, 32));
    const std::vector<FitPreset> presets{{"out", {{"Out", 3.0f}, {"Up", 3.0f}}}};
    const auto worst = [&](const FieldSettings& how, const std::vector<FitPreset>& p) {
        const auto fit = FitShapes(a, {shell}, {a.ube.base, a.ube.base}, {.presets = p, .how = how});
        float most = 0.0f;
        for (std::size_t i = 0; i < shell.from.size(); ++i) most = std::max(most, fit.verts[1].at(0)[i].DistanceTo(shell.from[i]));
        return most;
    };
    CHECK(worst({}, {}) > 0.04f);  // to the least height aimed for
    CHECK(worst({.heights = false, .lift = false}, presets) < 0.03f);
    CHECK(worst({.heights = false}, presets) > 0.04f);
}

TEST(FitShapes_APresetAsAWholeIsClean) {
    // Each slider alone is checked at 1; three times both is more than either showed.
    const auto a = BallWithSliders(0.25f);
    const auto shell = Shaped("shell", SphereMesh(5.3f, 24, 32));
    const std::map<std::string, float> values{{"Out", 3.0f}, {"Up", 3.0f}};
    const auto worn = [&](const FieldFit& fit) {
        auto skin = a.ube.base, cloth = fit.verts[1].at(0);
        for (const auto& [name, v] : values) skin = With(skin, a.ube.sliders.at(name), v), cloth = With(cloth, fit.morphs.at(0).at(name), v);
        return Through(shell, cloth, HeadSurface(skin, a.torso.tris));
    };
    const auto plain = FitShapes(a, {shell}, {a.ube.base, a.ube.base}, {});
    CHECK(worn(plain) > 0);
    const auto fit = FitShapes(a, {shell}, {a.ube.base, a.ube.base}, {.presets = {{"both", values}}});
    CHECK(worn(fit) < worn(plain));
    for (std::size_t i = 0; i < shell.from.size(); ++i) CHECK(fit.verts[1][0][i].DistanceTo(plain.verts[1][0][i]) < 0.501f);
}

namespace {
    // Skin and cloth hang on "Fix" and, beyond x = `from` over a width of 1, on "Turn".
    std::vector<BoneWeights> Hinge(const std::vector<Vector3>& verts, float from) {
        std::vector<BoneWeights> w;
        for (const auto& v : verts) {
            const float t = std::clamp(v.x - from, 0.0f, 1.0f);
            w.push_back({{"Fix", 1.0f - t}, {"Turn", t}});
        }
        return w;
    }
    const std::map<std::string, Vector3> kHinge{{"Turn", Vector3(4, 0, 0)}};
}

TEST(GuardPose_LiftComesBackToTheRestShape) {
    const auto flat = Shifted(Skin(0.0f), Vector3(0, 0, 10));  // above the origin: HeadSurface takes the side facing away from it
    const auto cloth = Shaped("cloth", Shifted(GridMesh(13, 0.5f, [](float, float) { return 0.0f; }), Vector3(1, 1, 10.1f)));
    const FieldGuard g({cloth}, HeadSurface(flat.verts, flat.tris));
    const auto skinWeights = Hinge(flat.verts, 3.5f), weights = Hinge(cloth.from, 4.2f);  // the cloth turns later than the skin
    const FitPose pose{"up", {{{"Turn"}, "Turn", Vector3(0, 1, 0), -30.0f}}, {}};
    const std::map<std::string, Vector3> hinge{{"Turn", Vector3(4, 0, 10)}};
    const HeadSurface up(PoseVerts(flat.verts, skinWeights, pose, hinge).verts, flat.tris);
    const auto through = [&](const std::vector<Vector3>& points) { return Through(cloth, PoseVerts(points, weights, pose, hinge).verts, up); };
    const int before = through(cloth.from);
    CHECK(before > 0);
    const auto lift = GuardPose(g, cloth.from, Up(cloth.from.size()), weights, HeadSurface(flat.verts, flat.tris), skinWeights, pose, hinge, {});
    CHECK(through(Add(cloth.from, lift)) == 0);
}

TEST(GuardPose_NeverLiftsMoreThanTheLimit) {
    const auto flat = Skin(0.0f);
    const auto cloth = Shaped("cloth", Cloth(0.1f));
    const FieldGuard g({cloth}, HeadSurface(flat.verts, flat.tris));
    const std::vector<BoneWeights> moved(flat.verts.size(), {{"Soft", 1.0f}}), still(cloth.from.size(), {{"Fix", 1.0f}});
    const FitPose pose{"soft", {}, {{{"Soft"}, Vector3(0, 0, 2)}}};
    float most = 0.0f;
    for (const auto& d : GuardPose(g, cloth.from, Up(cloth.from.size()), still, HeadSurface(flat.verts, flat.tris), moved, pose, {}, {}))
        most = std::max(most, static_cast<float>(d.length()));
    CHECK(most > 0.3f && most < kFieldLiftMost + 0.001f);
}

TEST(FitShapes_PosesKeepRigidPiecesRigid) {
    // A buckle, half on a bone that the soft pose moves together with the skin under it.
    auto a = Balls([](const Vector3&) { return Vector3(); });
    a.ube.bones = {"NPC Pelvis [Pelv]", "NPC Belly"};
    a.ube.globalToBone.resize(2);
    for (const auto& v : a.ube.base) a.ube.weights.push_back({{static_cast<std::uint16_t>(v.x > 0.0f ? 1 : 0), 1.0f}});
    const auto cube = Shifted(Cube(), Vector3(0.0f, 5.9f, 0));
    auto buckle = Shaped("buckle", cube);
    buckle.bones = {"NPC Pelvis [Pelv]"};
    buckle.weights.assign(cube.verts.size(), {{"NPC Pelvis [Pelv]", 1.0f}});
    const auto fit = FitShapes(a, {buckle}, {a.ube.base, a.ube.base}, {});
    CHECK(EdgeError(cube, fit.verts[1].at(0)) < 1e-2f);
}

TEST(FitShapes_PosesLiftNeighboringLayersTogether) {
    // The soft pose moves the skin and the outer layer; the inner one stays and has to be lifted. Not through the outer one.
    auto a = Balls([](const Vector3&) { return Vector3(); });
    a.ube.bones = {"NPC Belly"};
    a.ube.globalToBone.resize(1);
    a.ube.weights.assign(a.ube.base.size(), {{0, 1.0f}});
    auto inner = Shaped("inner", SphereMesh(5.2f, 48, 64)), outer = Shaped("outer", SphereMesh(5.35f, 48, 64));
    inner.bones = {"NPC Pelvis [Pelv]"}, outer.bones = {"NPC Belly"};
    inner.weights.assign(inner.from.size(), {{"NPC Pelvis [Pelv]", 1.0f}});
    outer.weights.assign(outer.from.size(), {{"NPC Belly", 1.0f}});
    const auto fit = FitShapes(a, {inner, outer}, {a.ube.base, a.ube.base}, {});
    float most = 0.0f;
    for (std::size_t i = 0; i < inner.from.size(); ++i) most = std::max(most, fit.verts[1][0][i].DistanceTo(inner.from[i]));
    CHECK(most > 0.3f);
    CHECK(SwappedPoints({{"i", inner.from, inner.tris}, {"o", outer.from, outer.tris}},
                        {{"i", fit.verts[1][0], inner.tris}, {"o", fit.verts[1][1], outer.tris}}) == 0);
}

TEST(GuardPose_SingularTurnIsSkipped) {
    const auto flat = Skin(0.0f);
    const auto cloth = Shaped("cloth", Cloth(0.1f));
    const FieldGuard g({cloth}, HeadSurface(flat.verts, flat.tris));
    // Half a turn on one of two bones: the blend squashes the points onto the axis.
    const std::vector<BoneWeights> half(cloth.from.size(), {{"Fix", 0.5f}, {"Turn", 0.5f}}), still(flat.verts.size(), {{"Fix", 1.0f}});
    const FitPose pose{"flip", {{{"Turn"}, "Turn", Vector3(0, 1, 0), 180.0f}}, {}};
    for (const auto& d : GuardPose(g, cloth.from, Up(cloth.from.size()), half, HeadSurface(flat.verts, flat.tris), still, pose, kHinge, {}))
        CHECK(std::isfinite(d.x + d.y + d.z) && d.length() < 0.501f);
}

TEST(FitShapes_UnweightedShapeAndDuplicateNames) {
    auto a = BallWithSliders(0.2f);
    a.ube.bones = {"NPC Pelvis [Pelv]"};
    a.ube.globalToBone.resize(1);
    a.ube.weights.assign(a.ube.base.size(), {{0, 1.0f}});
    auto inner = Shaped("same", SphereMesh(5.3f, 24, 32)), outer = Shaped("same", SphereMesh(5.6f, 12, 16));
    outer.bones = {"NPC Pelvis [Pelv]"};
    outer.weights.assign(outer.from.size(), {{"NPC Pelvis [Pelv]", 1.0f}});
    const auto fit = FitShapes(a, {inner, outer}, {a.ube.base, a.ube.base}, {});
    CHECK(fit.verts[1].at(0).size() == inner.from.size() && fit.verts[1].at(1).size() == outer.from.size());
    CHECK_NEAR(fit.verts[1][0][0].z, 5.3f, 0.1f);
    CHECK_NEAR(fit.verts[1][1][0].z, 5.6f, 0.1f);
    CHECK(fit.weights.at(0).empty());
    CHECK(fit.weights.at(1).size() == outer.from.size());
}

TEST(BodyWeights_KeepForeignBonesAndFour) {
    auto a = Balls([](const Vector3&) { return Vector3(); });
    a.ube.bones = {"B0", "B1", "B2", "B3", "B4", "B5"};
    for (std::size_t i = 0; i < a.ube.base.size(); ++i) a.ube.weights.push_back({{static_cast<std::uint16_t>(i % 6), 1.0f}});
    const SkinField field(a.ube.base, a.torso.tris);
    const std::vector<Vector3> verts{Vector3(0, 5.2f, 0)};
    const std::vector<std::string> bones{"B0", "B1", "B2", "B3", "B4", "B5", "Skirt"};
    const auto near = [&](const Vector3& p) { return field.At(p, kFieldEps); };
    const auto w = BodyWeights(bones, {{{"Skirt", 0.4f}, {"B0", 0.6f}}}, verts, Assets{.torso = a.torso, .ube = a.ube, .ubeIndex = PointIndex(a.ube.base)}, near).at(0);
    CHECK(w.size() == 4);
    float sum = 0.0f, skirt = 0.0f;
    for (const auto& [b, x] : w) sum += x, skirt += b == "Skirt" ? x : 0.0f;
    CHECK_NEAR(sum, 1.0f, 1e-3f);
    CHECK(skirt >= 0.4f);
}

TEST(Integration_FitField_ShlhCuirass) {
    const char* root = std::getenv("UBECOMP_TESTDATA");
    if (!root) {
        std::printf("  skipped: UBECOMP_TESTDATA not set\n");
        return;
    }
    const std::filesystem::path d(root);
    const auto assets = LoadAssets({d / "ube/0base/CalienteTools/Bodyslide", d / "refs/CalienteTools/Bodyslide"});
    const auto src = d / "shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif";
    const auto out = std::filesystem::temp_directory_path() / "ubeconv_it_field.nif";
    const auto tri = std::filesystem::path(out).replace_extension(".tri");
    ConvertOptions options;
    const auto report = Convert(*assets, src, out, tri, options);
    CHECK(report.gone.size() == assets->ube.base.size());
    const auto fast = MeasureFit(*assets, src, out, tri, {});
    auto fit = FitField(*assets, src, {.gone = report.gone, .how = kFieldTries[2]});  // the one that wins here
    options.field = &fit;
    Convert(*assets, src, out, tri, options);
    const auto field = MeasureFit(*assets, src, out, tri, {});
    std::printf("  fast: max %.2f, creases %d, stand-off %.2f%%; field: rest %d, max %.2f, creases %d, swapped %d, stand-off %.2f%%\n",
                fast.maxStretch[0], fast.creases[0], fast.standOff, field.newSkin.at("rest"), field.maxStretch[0], field.creases[0],
                field.swapped, field.standOff);
    CHECK(field.newSkin.at("rest") == 0);
    CHECK(field.maxStretch[0] <= fast.maxStretch[0]);
    nifly::NifFile nif;
    CHECK(nif.Load(out) == 0);
    for (std::size_t s = 0; s < fit.names.size(); ++s) {
        const auto v = GlobalVerts(nif, FindShape(nif, fit.names[s]));
        CHECK(v.size() == fit.verts[1][s].size());
        for (std::size_t i = 0; i < v.size(); i += 97) CHECK(v[i].DistanceTo(fit.verts[1][s][i]) < 0.02f);
    }
    // A fit of another mesh is refused rather than half used.
    fit.verts[1].front().pop_back();
    bool threw = false;
    try {
        Convert(*assets, src, out, tri, options);
    } catch (const std::runtime_error&) {
        threw = true;
    }
    CHECK(threw);
}

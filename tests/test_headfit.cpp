#include "check.h"

#include "ubeconv.h"

#include <algorithm>
#include <cmath>

using namespace ubeconv;

namespace {
    struct Mesh {
        std::vector<Vector3> verts;
        std::vector<nifly::Triangle> tris;
    };

    // UV sphere of radius r around the origin, `flip` reverses the winding, `open` leaves out the bottom cap.
    Mesh SphereMesh(float r, int rings, int segments, bool flip = false, bool open = false) {
        constexpr float pi = 3.14159265f;
        std::vector<Vector3> v{Vector3(0, 0, r), Vector3(0, 0, -r)};
        for (int i = 1; i < rings; ++i) {
            const float a = pi * static_cast<float>(i) / rings;
            for (int j = 0; j < segments; ++j) {
                const float b = 2 * pi * static_cast<float>(j) / segments;
                v.emplace_back(r * std::sin(a) * std::cos(b), r * std::sin(a) * std::sin(b), r * std::cos(a));
            }
        }
        const auto at = [&](int ring, int j) { return static_cast<std::uint16_t>(2 + (ring - 1) * segments + j % segments); };
        std::vector<nifly::Triangle> t;
        const auto add = [&](std::uint16_t a, std::uint16_t b, std::uint16_t c) { t.emplace_back(a, flip ? c : b, flip ? b : c); };
        for (int j = 0; j < segments; ++j) {
            add(0, at(1, j), at(1, j + 1));
            if (!open) add(1, at(rings - 1, j + 1), at(rings - 1, j));
            for (int i = 1; i < rings - 1; ++i) {
                add(at(i, j), at(i + 1, j), at(i + 1, j + 1));
                add(at(i, j), at(i + 1, j + 1), at(i, j + 1));
            }
        }
        return {std::move(v), std::move(t)};
    }
    HeadSurface Sphere(float r, bool flip = false, bool open = false) {
        auto m = SphereMesh(r, 48, 96, flip, open);
        return HeadSurface(std::move(m.verts), m.tris);
    }
    float Length(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
}  // namespace

TEST(PointIndex_NearestKeepsExactHitAndNeighbours) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(5, 0, 0)});
    const auto n = idx.Nearest(Vector3(0, 0, 0), 2);
    CHECK(n.size() == 2);
    CHECK(n[0] == 0);
    CHECK(n[1] == 1);
}

TEST(HeadSurface_HeightIsSignedDistance) {
    const auto head = Sphere(10.0f);
    Vector3 n;
    CHECK_NEAR(head.Height(Vector3(0.3f, 0.2f, 10.5f), &n), 0.5f, 0.03f);
    CHECK(n.z > 0.99f);
    CHECK_NEAR(head.Height(Vector3(6.0f, 0.0f, 0.0f)), -4.0f, 0.03f);
}

TEST(HeadSurface_ReversedWindingStillPointsOut) {
    CHECK_NEAR(Sphere(10.0f, true).Height(Vector3(0.0f, 10.5f, 0.0f)), 0.5f, 0.03f);
}

TEST(HeadSurface_OpenEdgeHasNoHeight) {
    const auto head = Sphere(10.0f, false, true);
    CHECK(std::isnan(head.Height(Vector3(0.0f, 0.0f, -12.0f))));
    CHECK_NEAR(head.Height(Vector3(0.0f, 0.0f, 10.5f)), 0.5f, 0.03f);
    const auto o = FitOffset(head, Vector3(0.0f, 0.0f, -12.0f), 1.0f, 2.0f, 6.0f);
    CHECK(o.x == 0.0f && o.y == 0.0f && o.z == 0.0f);
}

TEST(FollowHead_MovesBoundPointsWithTheHead) {
    auto m = SphereMesh(10.0f, 24, 48);
    const HeadSurface head(m.verts, m.tris);
    const std::vector<Vector3> points{Vector3(0.1f, 0.2f, 10.5f), Vector3(0.0f, 0.3f, 14.0f), Vector3(0.0f, 0.0f, 30.0f)};
    std::vector<HeadBinding> bind;
    for (const auto& p : points) bind.push_back(head.Bind(p, 2.0f, 6.0f));
    CHECK_NEAR(bind[0].follow, 1.0f, 1e-6f);
    CHECK_NEAR(bind[1].follow, 0.5f, 0.02f);  // 4 above the skin: halfway through the fade
    CHECK(bind[2].follow == 0.0f);
    // The top of the head rises by 1 (a slider), the rest stays.
    auto to = m.verts;
    for (auto& v : to) v.z += v.z > 8.0f ? 1.0f : 0.0f;
    const auto move = FollowHead(bind, head.Triangles(), m.verts, to);
    CHECK_NEAR(move[0].z, 1.0f, 1e-4f);
    CHECK_NEAR(move[1].z, 0.5f, 0.02f);
    CHECK(Length(move[2]) == 0.0f);
    CHECK_NEAR(Length(FollowHead(bind, head.Triangles(), m.verts, m.verts)[0]), 0.0f, 1e-6f);
}

TEST(CombineMoves_KeepsThePartsOwnMorphWithoutMovingTwice) {
    const auto near = [](const Vector3& a, const Vector3& b) { return Length(a - b) < 1e-5f; };
    const Vector3 up(0.0f, 0.0f, 1.0f), side(1.0f, 0.0f, 0.0f);
    CHECK(near(CombineMoves(side, {}), side));             // only the part's own morph (brow angle on a still head)
    CHECK(near(CombineMoves({}, up), up));                 // only the head moved
    CHECK(near(CombineMoves(up, up), up));                 // one slider on head and part: once, not twice
    CHECK(near(CombineMoves(up * 2.0f, up), up * 2.0f));   // the larger of the two along the head's move
    CHECK(near(CombineMoves(up * -1.0f, up), Vector3()));  // against it: both
    CHECK(near(CombineMoves(side, up), side + up));        // across it: both
}

TEST(FitOffset_KeepsTheHeightOverTheNewHead) {
    const auto vanilla = Sphere(10.0f), ube = Sphere(11.0f);
    for (const auto& p : {Vector3(0.1f, 0.2f, 10.01f), Vector3(7.08f, 0.0f, 7.08f), Vector3(0.0f, -9.5f, 0.0f)}) {
        const float h = vanilla.Height(p);
        CHECK_NEAR(ube.Height(p + FitOffset(ube, p, h, 2.0f, 6.0f)), h, 0.005f);
    }
}

TEST(FitOffset_FadesOverTheHeight) {
    const auto ube = Sphere(11.0f);
    const auto far = FitOffset(ube, Vector3(0.0f, 0.0f, 17.0f), 7.0f, 2.0f, 6.0f);
    CHECK(far.x == 0.0f && far.y == 0.0f && far.z == 0.0f);
    // 4 above the vanilla head, 3 above the UBE head: halfway in the fade, half of the 1 unit move.
    CHECK_NEAR(Length(FitOffset(ube, Vector3(0.0f, 0.0f, 14.0f), 4.0f, 2.0f, 6.0f)), 0.5f, 0.02f);
}

TEST(FitPart_LiftsTrianglesTheFinerHeadPokesThrough) {
    // A coarse vanilla head and a part 0.02 above its vertices on the same triangles. The fine UBE head of the same
    // radius bulges above the coarse triangles, so per-vertex heights alone leave it poking through the part.
    auto coarse = SphereMesh(10.0f, 12, 24);
    const HeadSurface vanilla(coarse.verts, coarse.tris);
    const auto ube = Sphere(10.0f);
    auto part = coarse.verts;
    for (auto& v : part) v *= 10.02f / 10.0f;
    const auto measured = MeasurePart(vanilla, part, coarse.tris);
    const auto offsets = FitPart(ube, measured, part, 2.0f, 6.0f);
    float lowest = 1.0f;
    for (const auto& t : coarse.tris) {
        const auto c = (part[t.p1] + offsets[t.p1] + part[t.p2] + offsets[t.p2] + part[t.p3] + offsets[t.p3]) / 3.0f;
        lowest = std::min(lowest, ube.Height(c));
    }
    CHECK(lowest > -0.005f);
    float plain = 1.0f;  // the per-vertex fit alone pokes through
    for (const auto& t : coarse.tris) {
        Vector3 c;
        for (const auto i : {t.p1, t.p2, t.p3}) c += (part[i] + FitOffset(ube, part[i], measured.verts[i], 2.0f, 6.0f)) / 3.0f;
        plain = std::min(plain, ube.Height(c));
    }
    CHECK(plain < -0.05f);
}

TEST(FitPartMorphed_FollowsSidewaysHeadMoves) {
    // The morphed head is the reference turned by 0.1 rad about x: a slider that moves the skin sideways under a brow.
    auto m = SphereMesh(10.0f, 24, 48);
    const HeadSurface ref(m.verts, m.tris);
    const auto turn = [](const Vector3& v) {
        const float c = std::cos(0.1f), s = std::sin(0.1f);
        return Vector3(v.x, c * v.y - s * v.z, s * v.y + c * v.z);
    };
    auto turned = m.verts;
    for (auto& v : turned) v = turn(v);
    const HeadSurface ube(turned, m.tris);
    const std::vector<Vector3> part{Vector3(0.5f, 0.3f, 10.05f), Vector3(-0.4f, 1.0f, 10.0f), Vector3(0.2f, -0.8f, 10.03f)};
    const auto measured = MeasurePart(ref, part, {{0, 1, 2}});
    const auto offsets = FitPartMorphed(ref, ube, measured, part, 2.0f, 6.0f);
    for (std::size_t i = 0; i < part.size(); ++i) CHECK(Length(part[i] + offsets[i] - turn(part[i])) < 0.02f);
    // The part's own morph (here sideways in x) is kept on top.
    auto own = part;
    for (auto& v : own) v.x += 0.3f;
    const auto withOwn = FitPartMorphed(ref, ube, measured, own, 2.0f, 6.0f);
    for (std::size_t i = 0; i < part.size(); ++i) CHECK(std::fabs((own[i] + withOwn[i]).x - (turn(part[i]).x + 0.3f)) < 0.02f);
}

namespace {
    // Largest change of the offset along an edge of the part, per unit of edge length: a zigzag hair edge is large.
    float Roughness(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris, const std::vector<Vector3>& offsets) {
        float worst = 0.0f;
        for (const auto& t : tris) {
            for (const auto& [a, b] : {std::pair{t.p1, t.p2}, std::pair{t.p2, t.p3}, std::pair{t.p3, t.p1}}) {
                worst = std::max(worst, Length(offsets[a] - offsets[b]) / Length(verts[a] - verts[b]));
            }
        }
        return worst;
    }

    // Grid patch of n x n vertices at radius r around +x, spanning +-span rad up/down and sideways.
    Mesh Patch(float r, int n, float span) {
        Mesh m;
        for (int i = 0; i < n; ++i) {
            for (int j = 0; j < n; ++j) {
                const float a = -span + 2 * span * i / (n - 1), b = -span + 2 * span * j / (n - 1);
                m.verts.emplace_back(r * std::cos(a) * std::cos(b), r * std::cos(a) * std::sin(b), r * std::sin(a));
            }
        }
        const auto at = [n](int i, int j) { return static_cast<std::uint16_t>(i * n + j); };
        for (int i = 0; i + 1 < n; ++i) {
            for (int j = 0; j + 1 < n; ++j) {
                m.tris.emplace_back(at(i, j), at(i + 1, j), at(i + 1, j + 1));
                m.tris.emplace_back(at(i, j), at(i + 1, j + 1), at(i, j + 1));
            }
        }
        return m;
    }
}  // namespace

TEST(SmoothOffsets_EvensOutAZigzagAndKeepsAnEvenMove) {
    const auto strip = Patch(10.0f, 12, 0.3f);
    std::vector<Vector3> zigzag(strip.verts.size());
    for (std::size_t i = 0; i < zigzag.size(); ++i) zigzag[i] = Vector3(i % 2 ? 1.0f : 0.0f, 0.0f, 0.0f);
    const float before = Roughness(strip.verts, strip.tris, zigzag);
    SmoothOffsets(strip.tris, zigzag, 10);
    CHECK(Roughness(strip.verts, strip.tris, zigzag) < before * 0.2f);
    std::vector<Vector3> even(strip.verts.size(), Vector3(0.0f, 0.0f, 1.0f));
    SmoothOffsets(strip.tris, even, 10);
    for (const auto& d : even) CHECK(Length(d - Vector3(0.0f, 0.0f, 1.0f)) < 1e-5f);
}

TEST(FitPart_SmoothEvensOutTheFitAtAnEarAndStaysOutside) {
    // The UBE head has an ear (a small sphere) where the vanilla head has none. Hair 1 above the vanilla head hugs
    // the ear vertex by vertex: the closest skin jumps between ear and skull, the hair edge zigzags (in game: hair
    // around the ears). Smoothed, it moves evenly and still stays outside the skin.
    const auto skull = SphereMesh(10.0f, 48, 96);
    const auto ear = SphereMesh(1.5f, 16, 32);
    Mesh head = skull;
    for (const auto& v : ear.verts) head.verts.push_back(v + Vector3(10.3f, 0.0f, 0.0f));
    for (const auto& t : ear.tris) {
        head.tris.emplace_back(static_cast<std::uint16_t>(t.p1 + skull.verts.size()), static_cast<std::uint16_t>(t.p2 + skull.verts.size()),
                               static_cast<std::uint16_t>(t.p3 + skull.verts.size()));
    }
    const HeadSurface vanilla(skull.verts, skull.tris);
    const HeadSurface ube(head.verts, head.tris);
    const auto hair = Patch(11.0f, 25, 0.35f);
    const auto measured = MeasurePart(vanilla, hair.verts, hair.tris);
    const float raw = Roughness(hair.verts, hair.tris, FitPart(ube, measured, hair.verts, 2.0f, 6.0f));
    const auto offsets = FitPart(ube, measured, hair.verts, 2.0f, 6.0f, 20);
    CHECK(Roughness(hair.verts, hair.tris, offsets) < raw * 0.5f);
    for (std::size_t i = 0; i < hair.verts.size(); ++i) CHECK(ube.Height(hair.verts[i] + offsets[i]) > -0.01f);
}

TEST(FitPart_EvenHeadsDrapeHairOverAnEarAndKeepItOffTheSkull) {
    // As above, the UBE head has an ear the vanilla head lacks. Fitted per point, hair takes the ear's shape (in game:
    // crumpled hair at the ears, seen from the front). On evened heads it stays smoother; the real skin guards the
    // skull, the ear may stand through the hair.
    const auto skull = SphereMesh(10.0f, 48, 96);
    const auto ear = SphereMesh(1.5f, 16, 32);
    Mesh head = skull;
    for (const auto& v : ear.verts) head.verts.push_back(v + Vector3(10.3f, 0.0f, 0.0f));
    for (const auto& t : ear.tris) {
        head.tris.emplace_back(static_cast<std::uint16_t>(t.p1 + skull.verts.size()), static_cast<std::uint16_t>(t.p2 + skull.verts.size()),
                               static_cast<std::uint16_t>(t.p3 + skull.verts.size()));
    }
    const HeadSurface vanilla(skull.verts, skull.tris), ube(head.verts, head.tris);
    const HeadSurface vanillaEven(EvenHead(skull.verts, skull.tris), skull.tris), ubeEven(EvenHead(head.verts, head.tris), head.tris);
    const auto hair = Patch(11.0f, 25, 0.35f);
    const float perPoint = Roughness(hair.verts, hair.tris, FitPart(ube, MeasurePart(vanilla, hair.verts, hair.tris), hair.verts, 2.0f, 6.0f));
    const auto offsets = FitPart(ubeEven, MeasurePart(vanillaEven, hair.verts, hair.tris), hair.verts, 2.0f, 6.0f, 20, &ube);
    CHECK(Roughness(hair.verts, hair.tris, offsets) < perPoint * 0.5f);
    for (std::size_t i = 0; i < hair.verts.size(); ++i) {
        const auto q = hair.verts[i] + offsets[i];
        if (Length(q - Vector3(10.3f, 0.0f, 0.0f)) > 4.5f) CHECK(ube.Height(q) > -0.01f);
    }
}

namespace {
    // Skull of radius 10 with an ear at +x, its vertices after the skull's: a thin flap (two sheets facing +-y) that
    // stands out sideways, a fold like a real ear.
    struct EarHead {
        Mesh head;
        std::size_t skull = 0;
    };
    EarHead MakeEarHead() {
        const auto skull = SphereMesh(10.0f, 48, 96);
        EarHead e{skull, skull.verts.size()};
        constexpr int nx = 8, nz = 16;
        for (const float y : {0.15f, -0.15f}) {
            const auto first = static_cast<std::uint16_t>(e.head.verts.size());
            for (int i = 0; i < nx; ++i)
                for (int k = 0; k < nz; ++k) e.head.verts.emplace_back(9.8f + 1.7f * i / (nx - 1), y, -1.5f + 3.0f * k / (nz - 1));
            const auto at = [&](int i, int k) { return static_cast<std::uint16_t>(first + i * nz + k); };
            for (int i = 0; i + 1 < nx; ++i) {
                for (int k = 0; k + 1 < nz; ++k) {
                    e.head.tris.emplace_back(at(i, k), at(i + 1, k), at(i + 1, k + 1));
                    e.head.tris.emplace_back(at(i, k), at(i + 1, k + 1), at(i, k + 1));
                }
            }
        }
        return e;
    }
    // An elf ear slider: the ear stretched up to a long tip.
    std::vector<Vector3> ElfEar(const EarHead& e, std::vector<Vector3> verts) {
        for (std::size_t i = e.skull; i < verts.size(); ++i) verts[i].z += (e.head.verts[i].z + 1.5f) * 1.5f;
        return verts;
    }
}  // namespace

TEST(EvenMorph_HairDoesNotWrapAroundAnElfEar) {
    // In game: with an elf ear slider the hair wrapped around the ear, because the evened head carried the ear morph.
    const auto e = MakeEarHead();
    const auto skull = SphereMesh(10.0f, 48, 96);
    const HeadSurface vanillaEven(EvenHead(skull.verts, skull.tris), skull.tris);
    const HeadSurface ref(e.head.verts, e.head.tris);
    const auto refEvenPts = EvenHead(e.head.verts, e.head.tris);
    const HeadSurface refEven(refEvenPts, e.head.tris);
    std::vector<bool> ear(e.head.verts.size(), false);  // the flap (the real UBE ears are found by EarPoints)
    for (std::size_t i = e.skull; i < ear.size(); ++i) ear[i] = true;

    const auto morphed = ElfEar(e, e.head.verts);
    const auto evened = EvenMorph(ref, refEvenPts, ear).Apply(morphed);
    for (std::size_t i = 0; i < evened.size(); ++i) CHECK(Length(evened[i] - refEvenPts[i]) < 1e-5f);
    // The hair on it (without the skin guard, whose ear test needs a real ear) sits as without the slider; on the
    // evened head as before (reference evened plus the morph) it follows the stretched ear.
    const HeadSurface ubeEven(evened, e.head.tris);
    auto before = refEvenPts;
    for (std::size_t i = 0; i < before.size(); ++i) before[i] += morphed[i] - e.head.verts[i];
    const HeadSurface ubeEvenBefore(before, e.head.tris);
    const auto hair = Patch(11.0f, 25, 0.35f);
    const auto measured = MeasurePart(vanillaEven, hair.verts, hair.tris);
    const auto plain = FitPartMorphed(refEven, refEven, measured, hair.verts, 2.0f, 6.0f, 20);
    const auto elf = FitPartMorphed(refEven, ubeEven, measured, hair.verts, 2.0f, 6.0f, 20);
    const auto wrapped = FitPartMorphed(refEven, ubeEvenBefore, measured, hair.verts, 2.0f, 6.0f, 20);
    float worst = 0.0f, worstBefore = 0.0f;
    for (std::size_t i = 0; i < hair.verts.size(); ++i) {
        worst = std::max(worst, Length(elf[i] - plain[i]));
        worstBefore = std::max(worstBefore, Length(wrapped[i] - plain[i]));
    }
    CHECK(worst < 1e-4f);
    CHECK(worstBefore > 0.5f);
}

TEST(EvenMorph_FollowsHeadWideMorphs) {
    // A slider that makes the whole head 10% larger, together with the elf ear: the evened head grows with it.
    const auto e = MakeEarHead();
    const HeadSurface ref(e.head.verts, e.head.tris);
    const auto refEvenPts = EvenHead(e.head.verts, e.head.tris);
    std::vector<bool> ear(e.head.verts.size(), false);
    for (std::size_t i = e.skull; i < ear.size(); ++i) ear[i] = true;
    auto morphed = ElfEar(e, e.head.verts);
    for (auto& v : morphed) v = v * 1.1f;
    const auto even = EvenMorph(ref, refEvenPts, ear).Apply(morphed);
    for (std::size_t i = 0; i < e.skull; ++i) CHECK(Length(even[i] - refEvenPts[i] * 1.1f) < 0.05f);
    // The ear points move as the skull at the ear (about 1 outward, z scaled), without the elf ear's stretch (up to 5 in z).
    for (std::size_t i = e.skull; i < even.size(); ++i) {
        const auto move = even[i] - refEvenPts[i];
        CHECK(move.x > 0.8f && move.x < 1.2f);
        CHECK(std::fabs(move.z - 0.1f * e.head.verts[i].z) < 0.1f);
    }
}

TEST(FitLashes_MapsEachSideOntoTheReferenceBox) {
    // Two lash sides; the reference is shifted by (0, 1, -1) and half as deep in y.
    const std::vector<Vector3> lashes{Vector3(1, 0, 0), Vector3(3, 2, 1), Vector3(-1, 0, 0), Vector3(-3, 2, 1)};
    const std::vector<Vector3> reference{Vector3(1, 1, -1), Vector3(3, 2, 0), Vector3(-1, 1, -1), Vector3(-3, 2, 0)};
    const auto o = FitLashes(lashes, reference);
    for (std::size_t i = 0; i < lashes.size(); ++i) {
        const auto q = lashes[i] + o[i];
        CHECK_NEAR(q.x, reference[i].x, 1e-5f);
        CHECK_NEAR(q.y, reference[i].y, 1e-5f);
        CHECK_NEAR(q.z, reference[i].z, 1e-5f);
    }
    const auto none = FitLashes(lashes, {Vector3(2, 0, 0)});  // no reference on the x < 0 side
    CHECK(none[2].x == 0.0f && none[2].y == 0.0f && none[2].z == 0.0f);
}

// Poses and sliders move the same body many times: the shortcut must answer like a surface built from scratch.
TEST(HeadSurface_MovedLikeAnotherEqualsAFreshOne) {
    std::vector<ubeconv::Vector3> a, b;
    std::vector<nifly::Triangle> tris;
    for (int y = 0; y < 6; ++y)
        for (int x = 0; x < 6; ++x) {
            a.emplace_back(static_cast<float>(x), static_cast<float>(y), 10.0f);
            b.emplace_back(x * 1.1f, static_cast<float>(y), 10.0f + 0.3f * std::sin(x * 1.3f + y));
            if (x == 5 || y == 5) continue;
            const auto i = static_cast<std::uint16_t>(y * 6 + x);
            tris.emplace_back(i, static_cast<std::uint16_t>(i + 1), static_cast<std::uint16_t>(i + 7));
            tris.emplace_back(i, static_cast<std::uint16_t>(i + 7), static_cast<std::uint16_t>(i + 6));
        }
    const ubeconv::HeadSurface first(a, tris), fresh(b, tris), moved(b, first);
    int border = 0;
    for (float x = -0.5f; x < 6.0f; x += 0.37f)
        for (float y = -0.5f; y < 6.0f; y += 0.41f) {
            const ubeconv::Vector3 p{x, y, 10.4f};
            const float h = fresh.Height(p), m = moved.Height(p);
            CHECK(std::isnan(h) ? std::isnan(m) : h == m);
            border += std::isnan(h);
            CHECK(fresh.Bind(p, 1.0f, 2.0f).tri == moved.Bind(p, 1.0f, 2.0f).tri);
        }
    CHECK(border > 0);
    bool threw = false;
    try {
        a.pop_back();
        const ubeconv::HeadSurface bad(a, first);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    CHECK(threw);
}

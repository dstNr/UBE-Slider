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

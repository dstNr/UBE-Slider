#include "ubeconv.h"

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <span>
#include <stdexcept>

namespace ubeconv {

namespace {
    constexpr double kMinEdgeWeight = 1e-4;  // cotangent weights are bounded below: bad triangles must not tip the system
    constexpr float kLayerReach = 2.0f;      // the layer below a point is searched this far around it
    constexpr float kLayerBeneath = kLayerReach / 4;  // a lower point lies beneath when this close across the normal
    constexpr std::size_t kLayerAround = 16;          // nearest lower points tried for one beneath

    // True if a corner of skin triangle `t` is cut away by the outfit.
    bool OverGone(const FitSkin& skin, std::uint32_t t) {
        const auto& f = skin.tris[t];
        for (const std::size_t i : {f.p1, f.p2, f.p3})
            if (i < skin.gone.size() && skin.gone[i]) return true;
        return false;
    }

    float Smoothstep(float t) {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    // +1 if the mesh encloses a positive volume (as HeadSurface orients its normals outward), else -1.
    float OutwardSign(const std::vector<Vector3>& v, const std::vector<nifly::Triangle>& tris) {
        double volume = 0.0;
        for (const auto& t : tris) volume += v[t.p1].dot(v[t.p2].cross(v[t.p3]));
        return volume < 0.0 ? -1.0f : 1.0f;
    }

    // Area weighted vertex normals, unit length, times `sign`; zero for a vertex in no triangle.
    std::vector<Vector3> VertexNormals(const std::vector<Vector3>& v, const std::vector<nifly::Triangle>& tris, float sign) {
        std::vector<Vector3> n(v.size());
        for (const auto& t : tris) {
            const auto face = (v[t.p2] - v[t.p1]).cross(v[t.p3] - v[t.p1]);
            n[t.p1] += face;
            n[t.p2] += face;
            n[t.p3] += face;
        }
        for (auto& x : n) {
            const float len = x.length();
            x = len > 1e-12f ? x * (sign / len) : Vector3();
        }
        return n;
    }

    // The surface point with barycentric weights `w` on triangle `t` and the blended vertex normal there (the face
    // normal where the blend vanishes).
    void Frame(const std::vector<Vector3>& v, const std::vector<Vector3>& normals, const nifly::Triangle& t,
               const std::array<float, 3>& w, float sign, Vector3& point, Vector3& normal) {
        point = v[t.p1] * w[0] + v[t.p2] * w[1] + v[t.p3] * w[2];
        normal = normals[t.p1] * w[0] + normals[t.p2] * w[1] + normals[t.p3] * w[2];
        float len = normal.length();
        if (len < 1e-6f) {
            normal = (v[t.p2] - v[t.p1]).cross(v[t.p3] - v[t.p1]) * sign;
            len = normal.length();
        }
        normal = len > 1e-12f ? normal / len : Vector3();
    }
}  // namespace

struct FitSolver::Impl {
    struct Point {
        std::uint32_t tri = 0;
        std::array<float, 3> w{};
        float h0 = 0.0f;      // height over the 3BA reference along its blended normal
        float weight = 0.0f;  // binding to the skin target, smoothstep of HeadBinding::follow
        std::uint32_t shape = 0;
    };
    struct ShapeInfo {
        std::size_t offset = 0, count = 0;  // into the concatenated points
        float meanH0 = 0.0f;
        bool inner = false;  // mean |h0| below kInnerLayer: aims at kSolveGap
        int rank = -1;       // layer by mean h0, ascending, among the shapes with points; -1: no points
    };
    struct Edge {
        std::uint32_t a, b;
        double w;
    };
    // A point of the active set: held hard at `at`, `height` over the skin along `normal` from `foot`.
    struct Hard {
        bool on = false;
        float height = 0.0f;
        Vector3 foot, normal, at;
    };

    std::vector<Vector3> refBase;
    std::vector<nifly::Triangle> refTris;
    float sign = 1.0f;
    std::vector<Vector3> rest;  // all shapes' points, concatenated
    std::vector<Point> points;
    std::vector<ShapeInfo> shapes;
    std::vector<std::uint32_t> layers;                               // the shapes with points, rank ascending
    std::vector<Edge> edges;                                         // ARAP edges, cotangent weights
    std::vector<std::vector<std::pair<std::uint32_t, double>>> ring;  // per point: neighbour, edge weight
    // Per point: one of its seam partners lies in a lower rank. Such a point is no subject of the layer rule: it would
    // lift the point kLayerGap over its own partner while the seam spring holds both together.
    std::vector<char> seamBelow;
    Eigen::SparseMatrix<double> laplace;  // cotangent Laplacian plus the seam springs
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> ldlt;
    Eigen::VectorXd factored;  // the diagonal of the current factorization; empty: none yet

    // Deeper than kLiftDepth in the 3BA original: hidden on purpose (a nipple under a bra). Keeps its own height and
    // never comes into the active set.
    bool Hidden(std::size_t i) const { return points[i].h0 < -kLiftDepth; }

    // Per point: aims at its own height h0, not kSolveGap. Hidden points, and points whose own place over `refUbe`
    // lies over skin the outfit cut away: no skin is shown there to keep them off.
    std::vector<char> OwnHeight(const std::vector<Vector3>& refUbe, const std::vector<Vector3>& normals,
                                const FitSkin& skin, const HeadSurface& surface) const {
        const bool cut = std::ranges::find(skin.gone, true) != skin.gone.end();
        std::vector<char> own(points.size());
        for (std::size_t i = 0; i < points.size(); ++i) {
            own[i] = Hidden(i);
            if (own[i] || !cut) continue;
            const auto& p = points[i];
            Vector3 at, n;
            Frame(refUbe, normals, refTris[p.tri], p.w, sign, at, n);
            own[i] = OverGone(skin, surface.Bind(at + n * p.h0, 0.0f, 1.0f).tri);
        }
        return own;
    }

    // Targets over `refUbe` per point; `dirs` receives the reference normal under each.
    std::vector<Vector3> Targets(const std::vector<Vector3>& refUbe, const std::vector<Vector3>& normals,
                                 const std::vector<char>& own, std::vector<Vector3>& dirs) const {
        std::vector<Vector3> t(points.size());
        dirs.resize(points.size());
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = points[i];
            Vector3 at;
            Frame(refUbe, normals, refTris[p.tri], p.w, sign, at, dirs[i]);
            t[i] = at + dirs[i] * TargetHeight(i, own[i]);
        }
        return t;
    }

    float TargetHeight(std::size_t i, bool own) const {
        const auto& p = points[i];
        return shapes[p.shape].inner && !own ? kSolveGap : p.h0;
    }

    // Local/global steps from `x` until no point moves farther than kStepTolerance, at most kMaxSteps; returns the
    // steps taken. Needs the factorization of the system whose constant right side is `pull`.
    int Iterate(const Eigen::MatrixX3d& pull, Eigen::MatrixX3d& x) const {
        std::vector<Eigen::Matrix3f> rot(rest.size());
        int steps = 0;
        while (steps < kMaxSteps) {
            // Local: the rotation that best maps each rest one-ring onto its current one.
            for (std::size_t i = 0; i < rest.size(); ++i) {
                Eigen::Matrix3d cov = Eigen::Matrix3d::Zero();
                for (const auto& [j, w] : ring[i]) {
                    const auto e0 = rest[i] - rest[j];
                    const Eigen::Vector3d e(e0.x, e0.y, e0.z);
                    cov += w * e * (x.row(i) - x.row(j));
                }
                const Eigen::JacobiSVD<Eigen::Matrix3f> svd(cov.cast<float>(), Eigen::ComputeFullU | Eigen::ComputeFullV);
                Eigen::Matrix3f v = svd.matrixV();
                Eigen::Matrix3f r = v * svd.matrixU().transpose();
                if (r.determinant() < 0.0f) {  // a reflection: flip the axis of the smallest singular value
                    v.col(2) *= -1.0f;
                    r = v * svd.matrixU().transpose();
                }
                rot[i] = r;
            }
            // Global: the positions whose edges best match the rotated rest edges, pulled to their targets.
            Eigen::MatrixX3d rhs = pull;
            for (const auto& e : edges) {
                const auto d0 = rest[e.a] - rest[e.b];
                const Eigen::Vector3d d = (0.5 * e.w) * ((rot[e.a] + rot[e.b]).cast<double>() * Eigen::Vector3d(d0.x, d0.y, d0.z));
                rhs.row(e.a) += d.transpose();
                rhs.row(e.b) -= d.transpose();
            }
            const Eigen::MatrixX3d next = ldlt.solve(rhs);
            const double moved = (next - x).rowwise().norm().maxCoeff();
            x = next;
            ++steps;
            if (moved < kStepTolerance) break;
        }
        return steps;
    }

    // The skin point a held point stands on: where its soft target `t`, moved out along its reference normal `dir`,
    // reaches the skin. From deep under a bump the closest skin point slides sideways and the held cloth stretches
    // (tripled over a test bump). Sphere tracing: a step of the depth never crosses the skin. `normal`: the skin
    // normal at the foot.
    static void FootOf(const HeadSurface& surface, const FitSkin& skin, Vector3 t, const Vector3& dir, Vector3& foot,
                       Vector3& normal, std::uint32_t& tri) {
        for (int step = 0; step < 16; ++step) {
            const float h = surface.Height(t);
            if (!(h < -kStepTolerance)) break;  // out, on the skin, or over an open edge
            t += dir * -h;
        }
        surface.Height(t, &normal);
        const auto b = surface.Bind(t, 0.0f, 1.0f);
        const auto& f = skin.tris[b.tri];
        foot = skin.base[f.p1] * b.w[0] + skin.base[f.p2] * b.w[1] + skin.base[f.p3] * b.w[2];
        tri = b.tri;
    }

    // The active set after a solve to `x`, rank by rank from the innermost: a point comes in when it lies in the skin,
    // when it belongs to an inner shape and lies more than kActiveTolerance under kSolveGap, or when it lies lower than
    // the nearest point of a lower rank beneath it (within kLayerReach, less than kLayerBeneath across the skin normal)
    // plus kLayerGap. It is then held at the larger of these heights over the foot point of its soft target
    // (`targets`, reference normals `dirs`, see FootOf). Hidden points and points over an open skin edge (no height)
    // stay out, also out of the layer search; points over cut skin are not held. Points in the set stay in, their
    // height only grows. Returns the number of points that came in or whose held place moved farther than
    // kStepTolerance.
    std::size_t Activate(const HeadSurface& surface, const FitSkin& skin, const Eigen::MatrixX3d& x,
                         const std::vector<Vector3>& targets, const std::vector<Vector3>& dirs,
                         std::vector<Hard>& hard) const {
        struct Rank {
            PointIndex index;
            std::vector<std::size_t> ids;  // per index point: the point
        };
        std::vector<float> planned(points.size());  // the height each point will have: the floor for the next rank
        std::vector<Rank> below;                     // per lower rank: its points with a height
        std::vector<Vector3> pts;                    // the current rank's, joining `below` after it
        std::vector<std::size_t> ids;
        std::size_t changed = 0;
        for (std::size_t l = 0; l < layers.size(); ++l) {
            const auto& info = shapes[layers[l]];
            for (std::size_t k = 0; k < info.count; ++k) {
                const auto i = info.offset + k;
                const auto r = static_cast<Eigen::Index>(i);
                const Vector3 p(static_cast<float>(x(r, 0)), static_cast<float>(x(r, 1)), static_cast<float>(x(r, 2)));
                Vector3 normal;
                const float h = surface.Height(p, &normal);
                auto& a = hard[i];
                planned[i] = a.on ? a.height : h;
                if (Hidden(i) || std::isnan(h)) continue;
                pts.push_back(p);
                ids.push_back(i);

                float need = -INFINITY;
                if (h < 0.0f || (info.inner && h < kSolveGap - kActiveTolerance)) need = kSolveGap;
                float nearest = kLayerReach, lower = NAN;  // the height of the nearest lower point beneath
                // A point seamed to a lower rank is no subject (seamBelow). Any other point's partners share its rank
                // or lie higher, so its own partner never serves as the point beneath.
                for (const auto& b : seamBelow[i] ? std::span<const Rank>() : std::span<const Rank>(below)) {
                    for (const auto j : b.index.Nearest(p, kLayerAround)) {  // nearest first
                        const auto d = p - b.index.Points()[j];
                        const float dist = d.length();
                        if (dist > nearest) break;
                        if ((d - normal * d.dot(normal)).length() >= kLayerBeneath) continue;  // beside, not beneath
                        nearest = dist;
                        lower = planned[b.ids[j]];
                        break;
                    }
                }
                if (!std::isnan(lower) && h < lower + kLayerGap) need = std::max(need, lower + kLayerGap);

                if (a.on) {
                    if (!(need > a.height)) continue;
                    const auto at = a.foot + a.normal * need;
                    if (at.DistanceTo(a.at) > kStepTolerance) ++changed;
                    a.height = need;
                    a.at = at;
                } else {
                    if (!(h < need)) continue;
                    std::uint32_t tri = 0;
                    FootOf(surface, skin, targets[i], dirs[i], a.foot, a.normal, tri);
                    // No hard condition over cut skin, under the target or under the point.
                    if (OverGone(skin, tri) || OverGone(skin, surface.Bind(p, 0.0f, 1.0f).tri)) continue;
                    a.on = true;
                    a.height = need;
                    a.at = a.foot + a.normal * need;
                    ++changed;
                }
                planned[i] = a.height;
            }
            if (l + 1 == layers.size() || shapes[layers[l + 1]].rank != info.rank) {
                below.push_back({PointIndex(std::move(pts)), std::move(ids)});
                pts = {};
                ids = {};
            }
        }
        return changed;
    }

    // Factorizes L + diag(d) unless the current factorization has this diagonal already.
    void Factor(const Eigen::VectorXd& d) {
        if (factored.size() == d.size() && factored == d) return;
        Eigen::SparseMatrix<double> a = laplace;
        for (Eigen::Index i = 0; i < d.size(); ++i) a.coeffRef(i, i) += d[i];
        ldlt.compute(a);
        if (ldlt.info() != Eigen::Success) throw std::runtime_error("FitSolver: factorization failed");
        factored = d;
    }
};

FitSolver::FitSolver(const FitInput& in) : impl_(std::make_unique<Impl>()) {
    auto& m = *impl_;
    if (!in.ref || in.ref->base.empty() || in.ref->tris.empty()) throw std::invalid_argument("FitSolver: reference without triangles");
    m.refBase = in.ref->base;
    m.refTris = in.ref->tris;
    const HeadSurface surface(m.refBase, m.refTris);  // checks the triangle indices
    m.sign = OutwardSign(m.refBase, m.refTris);
    const auto normals = VertexNormals(m.refBase, m.refTris, m.sign);

    std::map<std::pair<std::uint32_t, std::uint32_t>, double> cot;  // edge -> summed half cotangents
    for (std::uint32_t s = 0; s < in.shapes.size(); ++s) {
        const auto& shape = in.shapes[s];
        Impl::ShapeInfo info;
        info.offset = m.rest.size();
        info.count = shape.verts.size();
        const auto base = static_cast<std::uint32_t>(info.offset);
        float sumAbs = 0.0f, sum = 0.0f;
        for (const auto& p : shape.verts) {
            const auto b = surface.Bind(p, kBindFull, kBindReach);
            Impl::Point point;
            point.tri = b.tri;
            point.w = b.w;
            point.weight = Smoothstep(b.follow);
            point.shape = s;
            Vector3 at, n;
            Frame(m.refBase, normals, m.refTris[b.tri], b.w, m.sign, at, n);
            point.h0 = (p - at).dot(n);
            sumAbs += std::fabs(point.h0);
            sum += point.h0;
            m.points.push_back(point);
            m.rest.push_back(p);
        }
        if (info.count > 0) {
            info.meanH0 = sum / static_cast<float>(info.count);
            info.inner = sumAbs / static_cast<float>(info.count) < kInnerLayer;
        }
        m.shapes.push_back(info);

        for (const auto& t : shape.tris) {
            if (t.p1 >= info.count || t.p2 >= info.count || t.p3 >= info.count) throw std::invalid_argument("FitSolver: bad triangle in " + shape.name);
            const std::array<std::uint32_t, 3> c{base + t.p1, base + t.p2, base + t.p3};
            for (int k = 0; k < 3; ++k) {
                // The angle at c[k] weighs the opposite edge.
                const auto a = c[k], b = c[(k + 1) % 3], o = c[(k + 2) % 3];
                const auto u = m.rest[b] - m.rest[a], v = m.rest[o] - m.rest[a];
                const float area2 = u.cross(v).length();
                auto& e = cot[std::minmax(b, o)];
                if (area2 > 1e-12f) e += 0.5 * u.dot(v) / area2;
            }
        }
    }

    // Only shapes with points are layers: an empty one has no mean height to rank by.
    for (std::uint32_t s = 0; s < m.shapes.size(); ++s)
        if (m.shapes[s].count > 0) m.layers.push_back(s);
    std::ranges::stable_sort(m.layers, {}, [&](auto s) { return m.shapes[s].meanH0; });
    // Shapes less than kLayerGap apart in mean height are pieces of one layer (cut along a seam): they share a rank,
    // so no piece is lifted over its neighbour. Chained: each next shape compares with the one before it.
    for (std::size_t l = 0; l < m.layers.size(); ++l) {
        auto& info = m.shapes[m.layers[l]];
        if (l == 0) info.rank = 0;
        else {
            const auto& prev = m.shapes[m.layers[l - 1]];
            info.rank = info.meanH0 - prev.meanH0 < kLayerGap ? prev.rank : prev.rank + 1;
        }
    }

    // Seams: points closer than kSeamDistance in the 3BA original, across shapes or doubled inside one (a UV seam).
    std::vector<std::pair<std::uint32_t, std::uint32_t>> seams;
    m.seamBelow.assign(m.rest.size(), 0);
    if (!m.rest.empty()) {
        const PointIndex index(m.rest);
        const auto rankOf = [&](std::uint32_t i) { return m.shapes[m.points[i].shape].rank; };
        for (std::uint32_t i = 0; i < m.rest.size(); ++i) {
            std::vector<std::uint32_t> near;
            for (std::size_t k = 8;; k *= 2) {  // more coincident points than k: ask for more
                near = index.Nearest(m.rest[i], k);
                if (near.size() < k || m.rest[i].DistanceTo(m.rest[near.back()]) >= kSeamDistance) break;
            }
            for (const auto j : near) {
                if (m.rest[i].DistanceTo(m.rest[j]) >= kSeamDistance) break;  // nearest first
                if (j <= i) continue;  // itself, or the pair was found from j
                seams.emplace_back(i, j);
                if (rankOf(j) < rankOf(i)) m.seamBelow[i] = 1;
                if (rankOf(i) < rankOf(j)) m.seamBelow[j] = 1;
            }
        }
    }

    const auto n = static_cast<Eigen::Index>(m.rest.size());
    m.ring.resize(m.rest.size());
    std::vector<Eigen::Triplet<double>> triplets;
    triplets.reserve(cot.size() * 4 + seams.size() * 4 + m.rest.size());
    for (const auto& [e, c] : cot) {
        const double w = std::max(c, kMinEdgeWeight);
        m.edges.push_back({e.first, e.second, w});
        m.ring[e.first].emplace_back(e.second, w);
        m.ring[e.second].emplace_back(e.first, w);
        triplets.emplace_back(e.first, e.first, w);
        triplets.emplace_back(e.second, e.second, w);
        triplets.emplace_back(e.first, e.second, -w);
        triplets.emplace_back(e.second, e.first, -w);
    }
    // A seam is a spring of rest length zero: no term on the right side, so it lives in the constant matrix.
    for (const auto& [a, b] : seams) {
        triplets.emplace_back(a, a, kSeamStiffness);
        triplets.emplace_back(b, b, kSeamStiffness);
        triplets.emplace_back(a, b, -kSeamStiffness);
        triplets.emplace_back(b, a, -kSeamStiffness);
    }
    for (int i = 0; i < static_cast<int>(n); ++i) triplets.emplace_back(i, i, 0.0);  // every diagonal entry exists
    m.laplace.resize(n, n);
    m.laplace.setFromTriplets(triplets.begin(), triplets.end());
}

FitSolver::~FitSolver() = default;
FitSolver::FitSolver(FitSolver&&) noexcept = default;
FitSolver& FitSolver::operator=(FitSolver&&) noexcept = default;

std::vector<std::vector<Vector3>> FitSolver::Solve(const std::vector<Vector3>& refUbe, const FitSkin& skin,
                                                   const std::vector<std::vector<Vector3>>* start, FitReport& report) {
    const auto began = std::chrono::steady_clock::now();
    auto& m = *impl_;
    if (refUbe.size() != m.refBase.size()) throw std::invalid_argument("FitSolver: the UBE reference differs in vertex count");
    if (start) {
        bool fits = start->size() == m.shapes.size();
        for (std::size_t s = 0; fits && s < m.shapes.size(); ++s) fits = (*start)[s].size() == m.shapes[s].count;
        if (!fits) throw std::invalid_argument("FitSolver: the start differs from the shapes");
    }
    const auto n = static_cast<Eigen::Index>(m.rest.size());
    std::vector<std::vector<Vector3>> out(m.shapes.size());
    if (n == 0) {  // nothing to solve; the solver never runs without a factorization
        report = FitReport{};
        report.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
        return out;
    }
    const HeadSurface surface(skin.base, skin.tris);
    const auto normals = VertexNormals(refUbe, m.refTris, m.sign);
    std::vector<Vector3> dirs;
    const auto targets = m.Targets(refUbe, normals, m.OwnHeight(refUbe, normals, skin, surface), dirs);

    // Constant part of the right side and the diagonal: targets and the anchor at the 3BA position.
    Eigen::VectorXd soft(n);
    Eigen::MatrixX3d softPull(n, 3);
    Eigen::MatrixX3d x(n, 3);
    for (Eigen::Index i = 0; i < n; ++i) {
        const auto& p = m.points[i];
        const double k = kTargetStiffness * p.weight;
        soft[i] = k + kAnchor;
        const auto& t = targets[i];
        const auto& r = m.rest[i];
        softPull.row(i) << k * t.x + kAnchor * r.x, k * t.y + kAnchor * r.y, k * t.z + kAnchor * r.z;
        const auto s = start ? (*start)[p.shape][i - m.shapes[p.shape].offset] : r + (t - r) * p.weight;
        x.row(i) << s.x, s.y, s.z;
    }

    // Solve, then hold the points that sank too low and solve again, while points come into the active set or held
    // places move.
    std::vector<Impl::Hard> hard(m.points.size());
    int iterations = 0, rounds = 0;
    for (;;) {
        Eigen::VectorXd diag = soft;
        Eigen::MatrixX3d pull = softPull;
        for (Eigen::Index i = 0; i < n; ++i) {
            const auto& a = hard[i];
            if (!a.on) continue;
            diag[i] += kHardStiffness;
            pull.row(i) += kHardStiffness * Eigen::RowVector3d(a.at.x, a.at.y, a.at.z);
        }
        m.Factor(diag);
        iterations += m.Iterate(pull, x);
        if (rounds == kMaxActive || m.Activate(surface, skin, x, targets, dirs, hard) == 0) break;
        ++rounds;
    }

    for (std::size_t s = 0; s < m.shapes.size(); ++s) {
        const auto& info = m.shapes[s];
        out[s].reserve(info.count);
        for (std::size_t k = 0; k < info.count; ++k) {
            const auto i = static_cast<Eigen::Index>(info.offset + k);
            out[s].emplace_back(static_cast<float>(x(i, 0)), static_cast<float>(x(i, 1)), static_cast<float>(x(i, 2)));
        }
    }
    report = Measure(refUbe, skin, out);
    report.iterations = iterations;
    report.activeRounds = rounds;
    report.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    return out;
}

FitReport FitSolver::Measure(const std::vector<Vector3>& refUbe, const FitSkin& skin,
                             const std::vector<std::vector<Vector3>>& result) const {
    const auto& m = *impl_;
    if (refUbe.size() != m.refBase.size()) throw std::invalid_argument("FitSolver: the UBE reference differs in vertex count");
    bool fits = result.size() == m.shapes.size();
    for (std::size_t s = 0; fits && s < m.shapes.size(); ++s) fits = result[s].size() == m.shapes[s].count;
    if (!fits) throw std::invalid_argument("FitSolver: the result differs from the shapes");
    std::vector<Vector3> x;
    x.reserve(m.rest.size());
    for (const auto& shape : result) x.insert(x.end(), shape.begin(), shape.end());

    FitReport report;
    const HeadSurface surface(skin.base, skin.tris);
    for (std::size_t i = 0; i < x.size(); ++i) {
        // Not a fault: hidden points, points over an open edge (NaN) or over cut skin, as Activate leaves them out.
        if (m.Hidden(i) || !(surface.Height(x[i]) < 0.0f)) continue;
        if (!OverGone(skin, surface.Bind(x[i], 0.0f, 1.0f).tri)) ++report.inside;
    }

    const auto normals = VertexNormals(refUbe, m.refTris, m.sign);
    const auto own = m.OwnHeight(refUbe, normals, skin, surface);
    double heightError = 0.0;
    std::size_t bound = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const auto& p = m.points[i];
        if (p.weight <= 0.0f) continue;
        Vector3 at, n;
        Frame(refUbe, normals, m.refTris[p.tri], p.w, m.sign, at, n);
        heightError += std::fabs((x[i] - at).dot(n) - m.TargetHeight(i, own[i]));
        ++bound;
    }
    if (bound > 0) report.meanHeightError = static_cast<float>(heightError / static_cast<double>(bound));

    double stretch = 0.0;
    std::size_t counted = 0;
    for (const auto& e : m.edges) {
        const float len0 = m.rest[e.a].DistanceTo(m.rest[e.b]);
        if (len0 < 1e-9f) continue;
        const float s = std::fabs(x[e.a].DistanceTo(x[e.b]) / len0 - 1.0f);
        stretch += s;
        report.maxStretch = std::max(report.maxStretch, s);
        ++counted;
    }
    if (counted > 0) report.meanStretch = static_cast<float>(stretch / static_cast<double>(counted));
    return report;
}

std::vector<std::vector<Vector3>> SolveFit(const FitInput& in, FitReport& report) {
    if (!in.skin) throw std::invalid_argument("SolveFit: no skin");
    return FitSolver(in).Solve(in.refUbe, *in.skin, nullptr, report);
}

FitReport MeasureFit(const FitInput& in, const std::vector<std::vector<Vector3>>& result) {
    if (!in.skin) throw std::invalid_argument("MeasureFit: no skin");
    return FitSolver(in).Measure(in.refUbe, *in.skin, result);
}

}  // namespace ubeconv

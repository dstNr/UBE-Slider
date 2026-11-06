#include "ubeconv.h"

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <stdexcept>

namespace ubeconv {

namespace {
    constexpr double kMinEdgeWeight = 1e-4;  // cotangent weights are bounded below: bad triangles must not tip the system
    constexpr float kLayerReach = 2.0f;      // the layer below a point is searched this far around it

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
        int rank = -1;       // position by mean h0, ascending, among the shapes with points; -1: no points
    };
    struct Edge {
        std::uint32_t a, b;
        double w;
    };
    // A point of the active set: held hard at `at`, `height` over the skin (its foot point plus the normal there).
    struct Hard {
        bool on = false;
        float height = 0.0f;
        Vector3 at;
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
    Eigen::SparseMatrix<double> laplace;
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

    // Targets over `refUbe` per point.
    std::vector<Vector3> Targets(const std::vector<Vector3>& refUbe, const std::vector<Vector3>& normals,
                                 const std::vector<char>& own) const {
        std::vector<Vector3> t(points.size());
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = points[i];
            Vector3 at, n;
            Frame(refUbe, normals, refTris[p.tri], p.w, sign, at, n);
            t[i] = at + n * TargetHeight(i, own[i]);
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

    // The active set after a solve to `x`, layer by layer from the innermost: a point comes in when it lies in the
    // skin, when it belongs to an inner shape and lies closer than kSolveGap to it, or when it lies lower than the
    // nearest point of a lower layer (within kLayerReach) plus kLayerGap. It is then held at the larger of these
    // heights over its foot point. Hidden points, points over an open skin edge (no height) and points whose closest
    // skin triangle is cut stay out. Points in the set stay in; their foot point follows them, their height only
    // grows. Returns the number of points that came in.
    std::size_t Activate(const HeadSurface& surface, const FitSkin& skin, const Eigen::MatrixX3d& x,
                         std::vector<Hard>& hard) const {
        std::vector<float> planned(points.size());  // the height each point will have: the floor for the next layer
        std::vector<PointIndex> below;               // per lower layer: its points
        std::vector<std::uint32_t> belowShape;
        std::size_t added = 0;
        for (const auto s : layers) {
            const auto& info = shapes[s];
            std::vector<Vector3> pts;
            pts.reserve(info.count);
            for (std::size_t k = 0; k < info.count; ++k) {
                const auto i = info.offset + k;
                const auto r = static_cast<Eigen::Index>(i);
                const Vector3 p(static_cast<float>(x(r, 0)), static_cast<float>(x(r, 1)), static_cast<float>(x(r, 2)));
                pts.push_back(p);
                Vector3 normal;
                const float h = surface.Height(p, &normal);
                planned[i] = hard[i].on ? hard[i].height : h;
                if (Hidden(i) || std::isnan(h)) continue;

                float need = -INFINITY;
                if (h < 0.0f || (info.inner && h < kSolveGap)) need = kSolveGap;
                float nearest = kLayerReach, lower = NAN;  // the nearest lower point's height
                for (std::size_t b = 0; b < below.size(); ++b) {
                    const auto j = below[b].Nearest(p, 1);
                    if (j.empty()) continue;
                    const float d = below[b].Points()[j[0]].DistanceTo(p);
                    if (d > nearest) continue;
                    nearest = d;
                    lower = planned[shapes[belowShape[b]].offset + j[0]];
                }
                if (!std::isnan(lower) && h < lower + kLayerGap) need = std::max(need, lower + kLayerGap);

                auto& a = hard[i];
                if (!a.on && !(h < need)) continue;
                const auto foot = surface.Bind(p, 0.0f, 1.0f);
                if (OverGone(skin, foot.tri)) continue;  // no hard condition over cut skin; an active point keeps its place
                if (!a.on) {
                    a.on = true;
                    a.height = need;
                    ++added;
                } else {
                    a.height = std::max(a.height, need);
                }
                const auto& t = skin.tris[foot.tri];
                a.at = skin.base[t.p1] * foot.w[0] + skin.base[t.p2] * foot.w[1] + skin.base[t.p3] * foot.w[2] + normal * a.height;
                planned[i] = a.height;
            }
            below.emplace_back(std::move(pts));
            belowShape.push_back(s);
        }
        return added;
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
    for (std::size_t r = 0; r < m.layers.size(); ++r) m.shapes[m.layers[r]].rank = static_cast<int>(r);

    const auto n = static_cast<Eigen::Index>(m.rest.size());
    m.ring.resize(m.rest.size());
    std::vector<Eigen::Triplet<double>> triplets;
    triplets.reserve(cot.size() * 4);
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
    const auto targets = m.Targets(refUbe, normals, m.OwnHeight(refUbe, normals, skin, surface));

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

    // Solve, then hold the points that sank too low and solve again, while points come into the active set.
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
        if (rounds == kMaxActive || m.Activate(surface, skin, x, hard) == 0) break;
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

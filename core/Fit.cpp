#include "ubeconv.h"

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <map>
#include <numeric>
#include <stdexcept>

namespace ubeconv {

namespace {
    constexpr double kMinEdgeWeight = 1e-4;  // cotangent weights are bounded below: bad triangles must not tip the system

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
        int rank = 0;        // position by mean h0, ascending
    };
    struct Edge {
        std::uint32_t a, b;
        double w;
    };

    std::vector<Vector3> refBase;
    std::vector<nifly::Triangle> refTris;
    float sign = 1.0f;
    std::vector<Vector3> rest;  // all shapes' points, concatenated
    std::vector<Point> points;
    std::vector<ShapeInfo> shapes;
    std::vector<Edge> edges;                                         // ARAP edges, cotangent weights
    std::vector<std::vector<std::pair<std::uint32_t, double>>> ring;  // per point: neighbour, edge weight
    Eigen::SparseMatrix<double> laplace;
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> ldlt;
    Eigen::VectorXd factored;  // the diagonal of the current factorization; empty: none yet

    // Targets over `refUbe` per point.
    std::vector<Vector3> Targets(const std::vector<Vector3>& refUbe) const {
        const auto normals = VertexNormals(refUbe, refTris, sign);
        std::vector<Vector3> t(points.size());
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = points[i];
            Vector3 at, n;
            Frame(refUbe, normals, refTris[p.tri], p.w, sign, at, n);
            t[i] = at + n * TargetHeight(i);
        }
        return t;
    }

    float TargetHeight(std::size_t i) const {
        const auto& p = points[i];
        return shapes[p.shape].inner ? kSolveGap : p.h0;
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

    std::vector<std::uint32_t> order(m.shapes.size());
    std::iota(order.begin(), order.end(), 0u);
    std::stable_sort(order.begin(), order.end(), [&](auto a, auto b) { return m.shapes[a].meanH0 < m.shapes[b].meanH0; });
    for (std::size_t r = 0; r < order.size(); ++r) m.shapes[order[r]].rank = static_cast<int>(r);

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
    const auto targets = m.Targets(refUbe);

    // Constant part of the right side and the diagonal: targets and the anchor at the 3BA position.
    Eigen::VectorXd diag(n);
    Eigen::MatrixX3d pull(n, 3);
    Eigen::MatrixX3d x(n, 3);
    for (Eigen::Index i = 0; i < n; ++i) {
        const auto& p = m.points[i];
        const double k = kTargetStiffness * p.weight;
        diag[i] = k + kAnchor;
        const auto& t = targets[i];
        const auto& r = m.rest[i];
        pull.row(i) << k * t.x + kAnchor * r.x, k * t.y + kAnchor * r.y, k * t.z + kAnchor * r.z;
        const auto s = start ? (*start)[p.shape][i - m.shapes[p.shape].offset] : r + (t - r) * p.weight;
        x.row(i) << s.x, s.y, s.z;
    }
    m.Factor(diag);

    std::vector<Eigen::Matrix3f> rot(m.rest.size());
    int iterations = 0;
    while (iterations < kMaxSteps) {
        // Local: the rotation that best maps each rest one-ring onto its current one.
        for (std::size_t i = 0; i < m.rest.size(); ++i) {
            Eigen::Matrix3d cov = Eigen::Matrix3d::Zero();
            for (const auto& [j, w] : m.ring[i]) {
                const auto e0 = m.rest[i] - m.rest[j];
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
        for (const auto& e : m.edges) {
            const auto d0 = m.rest[e.a] - m.rest[e.b];
            const Eigen::Vector3d d = (0.5 * e.w) * ((rot[e.a] + rot[e.b]).cast<double>() * Eigen::Vector3d(d0.x, d0.y, d0.z));
            rhs.row(e.a) += d.transpose();
            rhs.row(e.b) -= d.transpose();
        }
        const Eigen::MatrixX3d next = m.ldlt.solve(rhs);
        const double moved = n > 0 ? (next - x).rowwise().norm().maxCoeff() : 0.0;
        x = next;
        ++iterations;
        if (moved < kStepTolerance) break;
    }

    std::vector<std::vector<Vector3>> out(m.shapes.size());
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
    for (const auto& p : x) {
        if (surface.Height(p) < 0.0f) ++report.inside;  // NaN (an open edge) does not count
    }

    const auto normals = VertexNormals(refUbe, m.refTris, m.sign);
    double heightError = 0.0;
    std::size_t bound = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const auto& p = m.points[i];
        if (p.weight <= 0.0f) continue;
        Vector3 at, n;
        Frame(refUbe, normals, m.refTris[p.tri], p.w, m.sign, at, n);
        heightError += std::fabs((x[i] - at).dot(n) - m.TargetHeight(i));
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

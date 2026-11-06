#include "ubeconv.h"

#include <Eigen/Dense>
#include <Eigen/Sparse>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <fstream>
#include <map>
#include <span>
#include <stdexcept>
#include <string_view>

namespace ubeconv {

namespace {
    constexpr double kMinEdgeWeight = 1e-4;  // cotangent weights are bounded below: bad triangles must not tip the system
    constexpr float kLayerReach = 2.0f;      // the layer below a point is searched this far around it
    constexpr float kLayerBeneath = kLayerReach / 4;  // a lower point lies beneath when this close across the normal
    constexpr std::size_t kLayerAround = 16;          // nearest lower points tried for one beneath
    constexpr int kDropSmooth = 3;  // 1-ring averages of an outer shape's drop: it follows the plate without steps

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

    std::filesystem::path Utf8Path(const std::string& s) { return std::filesystem::path(std::u8string(s.begin(), s.end())); }

    std::string_view Trim(std::string_view s) {
        constexpr std::string_view space = " \t\r\n";
        const auto first = s.find_first_not_of(space);
        if (first == std::string_view::npos) return {};
        return s.substr(first, s.find_last_not_of(space) - first + 1);
    }

    bool EqualNoCase(std::string_view a, std::string_view b) {
        return std::ranges::equal(a, b, [](char x, char y) {
            return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
        });
    }

    // The mask in `file`: one "index<TAB>weight" line per vertex, blank lines skipped, weights clamped to 0..1. False if
    // the file is missing or any line is not of that form.
    bool ReadMask(const std::filesystem::path& file, std::vector<std::pair<std::uint32_t, float>>& mask) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return false;
        std::string line;
        while (std::getline(in, line)) {
            const auto text = Trim(line);
            if (text.empty()) continue;
            const auto tab = text.find('\t');
            if (tab == std::string_view::npos) return false;
            const auto a = Trim(text.substr(0, tab)), b = Trim(text.substr(tab + 1));
            std::uint32_t index = 0;
            float weight = 0.0f;
            const auto ra = std::from_chars(a.data(), a.data() + a.size(), index);
            const auto rb = std::from_chars(b.data(), b.data() + b.size(), weight);
            if (a.empty() || ra.ec != std::errc() || ra.ptr != a.data() + a.size()) return false;
            if (b.empty() || rb.ec != std::errc() || rb.ptr != b.data() + b.size() || !std::isfinite(weight)) return false;
            mask.emplace_back(index, std::clamp(weight, 0.0f, 1.0f));
        }
        return true;
    }
}  // namespace

struct FitSolver::Impl {
    struct Point {
        std::uint32_t tri = 0;
        std::array<float, 3> w{};
        float h0 = 0.0f;  // height over the 3BA reference along its blended normal
        float d0 = 0.0f;  // signed distance to the 3BA reference (HeadSurface::Height); NaN over an open edge
        // The rest of the point's offset from its foot point, across that normal: p = foot + normal * h0 + offset. A
        // target keeps it (delta form), so a reference that does not change moves no point sideways.
        Vector3 offset;
        float weight = 0.0f;  // binding to the skin target, smoothstep of HeadBinding::follow; 0 over an open edge
        // The point's area share (a third of its triangles' area) over the mean share of all points of all shapes,
        // clamped to kAreaLeast..kAreaMost; 1 without triangles. Scales the pull to its target and its hard pin, so a
        // densely meshed region or shape pulls no harder than a sparse one of the same size.
        float area = 1.0f;
        std::uint32_t shape = 0;
    };
    static constexpr float kAreaLeast = 0.1f, kAreaMost = 10.0f;  // slivers and huge triangles do not dominate
    struct ShapeInfo {
        std::size_t offset = 0, count = 0;  // into the concatenated points
        float meanH0 = 0.0f;
        bool inner = false;  // mean distance to the 3BA reference below kInnerLayer: at least kSolveGap over the skin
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
    // Per point of an outer shape: the inner point beneath it in the 3BA original, whose drop it follows (see
    // TargetHeights): a seam partner of an inner shape, else the nearest of the kLayerAround nearest inner points that
    // lies less than kLayerBeneath across the point's reference normal; -1: none.
    std::vector<std::int32_t> under;
    std::vector<char> underSeam;  // `under` is a seam partner: its drop is taken as it is, not smoothed
    std::vector<std::pair<std::uint32_t, std::uint32_t>> outerSeams;  // seam pairs of two outer points
    ZoneSet zones;                      // FitInput::zones; empty: none
    Eigen::SparseMatrix<double> laplace;  // cotangent Laplacian plus the seam springs
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> ldlt;
    Eigen::VectorXd factored;  // the diagonal of the current factorization; empty: none yet

    // Deeper than kLiftDepth in the 3BA original: hidden on purpose (a nipple under a bra). Keeps its own height and
    // never comes into the active set.
    bool Hidden(std::size_t i) const { return points[i].h0 < -kLiftDepth; }

    // Per point: aims at its own height h0, even under kSolveGap. Hidden points, and points whose own place over `refUbe`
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
            own[i] = OverGone(skin, surface.Bind(at + n * p.h0 + p.offset, 0.0f, 1.0f).tri);
        }
        return own;
    }

    // Targets over `refUbe` per point, in delta form: foot point plus normal times the target height plus the point's
    // offset across the normal (Point::offset); `dirs` receives the reference normal under each.
    std::vector<Vector3> Targets(const std::vector<Vector3>& refUbe, const std::vector<Vector3>& normals,
                                 const std::vector<char>& own, std::vector<Vector3>& dirs) const {
        std::vector<Vector3> t(points.size());
        dirs.resize(points.size());
        const auto heights = TargetHeights(own);
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = points[i];
            Vector3 at;
            Frame(refUbe, normals, refTris[p.tri], p.w, sign, at, dirs[i]);
            t[i] = at + dirs[i] * heights[i] + p.offset;
        }
        return t;
    }

    // The target height over the skin per point. Points of inner shapes keep their height h0, but no less than
    // kSolveGap. Points of outer shapes keep their height over the layer beneath: h0 minus the drop (h0 - target
    // height, so 0 or a rise where kSolveGap lifts) of the inner point under them (0 without one), averaged kDropSmooth
    // times over the 1-ring so the drop has no steps. A drop taken from a seam partner stays as it is and outer seam
    // partners share theirs, so seams are not torn. Points that keep their own height (`own`) aim at h0 and drop
    // nothing.
    std::vector<float> TargetHeights(const std::vector<char>& own) const {
        const auto inner = [&](std::size_t i) { return shapes[points[i].shape].inner; };
        std::vector<float> heights(points.size());
        for (std::size_t i = 0; i < points.size(); ++i)
            heights[i] = inner(i) && !own[i] ? std::max(points[i].h0, kSolveGap) : points[i].h0;
        const auto free = [&](std::size_t i) { return !inner(i) && !own[i] && !underSeam[i]; };
        std::vector<float> drop(points.size(), 0.0f);
        for (std::size_t i = 0; i < points.size(); ++i)
            if (!inner(i) && !own[i] && under[i] >= 0) drop[i] = points[under[i]].h0 - heights[under[i]];
        for (int pass = 0; pass < kDropSmooth; ++pass) {
            auto next = drop;
            for (std::size_t i = 0; i < points.size(); ++i) {
                if (!free(i) || ring[i].empty()) continue;
                float sum = drop[i];
                for (const auto& [j, w] : ring[i]) sum += drop[j];
                next[i] = sum / static_cast<float>(ring[i].size() + 1);
            }
            for (const auto& [a, b] : outerSeams) {
                if (own[a] || own[b]) continue;
                const float shared = !free(a) ? next[a] : !free(b) ? next[b] : 0.5f * (next[a] + next[b]);
                if (free(a)) next[a] = shared;
                if (free(b)) next[b] = shared;
            }
            drop.swap(next);
        }
        for (std::size_t i = 0; i < points.size(); ++i)
            if (!inner(i) && !own[i]) heights[i] = points[i].h0 - drop[i];
        return heights;
    }

    // What the points aim at over `refUbe`: per point its soft target, the reference normal under it and its binding.
    struct Aims {
        std::vector<Vector3> targets, dirs;
        std::vector<float> weights;
    };
    Aims Aim(const std::vector<Vector3>& refUbe, const std::vector<Vector3>& normals, const FitSkin& skin,
             const HeadSurface& surface) const {
        Aims a;
        const auto own = OwnHeight(refUbe, normals, skin, surface);
        a.targets = Targets(refUbe, normals, own, a.dirs);
        a.weights.reserve(points.size());
        for (const auto& p : points) a.weights.push_back(p.weight);
        ApplyZones(refUbe, normals, skin, surface, own, a);
        return a;
    }

    // The zones (spec section 3) on the aims. Per skin vertex and rule the largest mask weight counts; a point takes
    // both rules' weights (mb: Bridge, mc: Cover) interpolated over the skin triangle closest to its place on `refUbe`,
    // so the mask stays soft between skin vertices. With m = max(mb, mc) > 0 the binding is times
    // 1 - kZoneWeaken * m, and a point of an inner shape (not keeping its own height) aims, mixed over m, at the skin
    // smoothed by each rule's steps (SmoothSkin) plus kSolveGap along the smoothed normal, the rules split in
    // proportion to mb and mc: at the smoothed place of its closest real skin point, plus its offset across the normal
    // (delta form, as Targets). The hard condition stays with the real skin.
    void ApplyZones(const std::vector<Vector3>& refUbe, const std::vector<Vector3>& normals, const FitSkin& skin,
                    const HeadSurface& surface, const std::vector<char>& own, Aims& a) const {
        constexpr std::array<ZoneRule, 2> kRules{ZoneRule::Bridge, ZoneRule::Cover};
        std::array<std::vector<float>, 2> mask;  // per rule, per skin vertex
        for (auto& m : mask) m.assign(skin.base.size(), 0.0f);
        bool any = false;
        for (const auto& z : zones.zones) {
            auto& m = mask[static_cast<std::size_t>(z.rule)];
            for (const auto& [v, w] : z.mask) {
                if (v >= m.size() || !(w > m[v])) continue;  // beyond the skin, or not the largest
                m[v] = std::min(w, 1.0f);                    // a set made in code may hold more than LoadZones allows
                any = true;
            }
        }
        if (!any) return;

        const float skinSign = OutwardSign(skin.base, skin.tris);  // as `surface` orients the real skin
        std::array<std::vector<Vector3>, 2> smooth, smoothNormals;  // per rule, made when first needed
        for (std::size_t i = 0; i < points.size(); ++i) {
            const auto& p = points[i];
            Vector3 at, n;
            Frame(refUbe, normals, refTris[p.tri], p.w, sign, at, n);
            const auto b = surface.Bind(at, 0.0f, 1.0f);
            const auto& f = skin.tris[b.tri];
            std::array<float, 2> share{};
            for (std::size_t r = 0; r < 2; ++r)
                share[r] = mask[r][f.p1] * b.w[0] + mask[r][f.p2] * b.w[1] + mask[r][f.p3] * b.w[2];
            const float m = std::max(share[0], share[1]);
            if (!(m > 0.0f)) continue;
            a.weights[i] *= 1.0f - kZoneWeaken * m;
            if (!shapes[p.shape].inner || own[i]) continue;
            Vector3 zone;  // the rules' targets, split in proportion to their weights
            const float total = share[0] + share[1];
            for (std::size_t r = 0; r < 2; ++r) {
                if (!(share[r] > 0.0f)) continue;
                if (smooth[r].empty()) {
                    smooth[r] = SmoothSkin(skin, kRules[r] == ZoneRule::Bridge ? kSmoothBridge : kSmoothCover);
                    smoothNormals[r] = VertexNormals(smooth[r], skin.tris, skinSign);
                }
                Vector3 s, sn;
                Frame(smooth[r], smoothNormals[r], f, b.w, skinSign, s, sn);
                zone += (s + sn * kSolveGap) * (share[r] / total);
            }
            zone += p.offset;
            a.targets[i] += (zone - a.targets[i]) * m;
        }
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

    // The skin point a held point stands on: where its soft target `t`, moved along its reference normal `dir`, reaches
    // the skin, and the normal it is held along. Sphere tracing, at most kTraceSteps steps: a step of the distance never
    // crosses the skin.
    // - Outside the skin: in along -dir, held along `dir`. The closest skin point flips between the two walls of a
    //   crease (the midline, the spine), and the walls' normals pull the points of a thin part apart. A trace that does
    //   not reach the skin (it runs past an open edge, or along a steep skin it closes in too slowly) falls back to the
    //   closest skin point of `t` and its normal: held from where it stopped, the point would stand off the skin.
    // - Inside: out along dir, held along the skin normal at the foot. From deep under a bump the closest skin point
    //   slides sideways and the held cloth stretches (tripled over a test bump).
    static constexpr int kTraceSteps = 16;
    static void FootOf(const HeadSurface& surface, const FitSkin& skin, Vector3 t, const Vector3& dir, Vector3& foot,
                       Vector3& normal, std::uint32_t& tri) {
        if (surface.Height(t) > kStepTolerance) {
            auto s = t;
            float h = surface.Height(s);
            for (int step = 0; step < kTraceSteps && h > kStepTolerance; ++step) {
                s -= dir * h;
                h = surface.Height(s);
            }
            if (!std::isnan(h) && !(h > kStepTolerance)) {  // reached the skin
                foot = s;
                normal = dir;
                tri = surface.Bind(s, 0.0f, 1.0f).tri;
                return;
            }
        } else {
            for (int step = 0; step < kTraceSteps; ++step) {
                const float h = surface.Height(t);
                if (!(h < -kStepTolerance)) break;  // out, on the skin, or over an open edge
                t += dir * -h;
            }
        }
        surface.Height(t, &normal);
        const auto b = surface.Bind(t, 0.0f, 1.0f);
        const auto& f = skin.tris[b.tri];
        foot = skin.base[f.p1] * b.w[0] + skin.base[f.p2] * b.w[1] + skin.base[f.p3] * b.w[2];
        tri = b.tri;
    }

    // The active set after a solve to `x`, rank by rank from the innermost: a point comes in when it lies in the skin,
    // when it belongs to an inner shape and lies more than kActiveTolerance under kSolveGap, or when it lay above the
    // nearest point of a lower rank beneath it (within kLayerReach, less than kLayerBeneath across the skin normal) in
    // the 3BA original and now lies lower over it than then, up to kLayerGap. It is then held at the larger of these
    // heights over the foot point of its soft target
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
                // The nearest lower point beneath: its planned height and how far the point lay over it in the 3BA
                // original.
                float nearest = kLayerReach, lower = NAN, above = 0.0f;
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
                        above = points[i].d0 - points[b.ids[j]].d0;
                        break;
                    }
                }
                // Only where the point lay above it, and by no more than it did: level or interlaced parts (a
                // monogram's letters) never lift each other. Measured as `h` is (Point::d0), so a pair that kept its
                // place compares equal; within kActiveTolerance counts as level, under kStepTolerance as kept.
                if (!std::isnan(lower) && above > kActiveTolerance) {
                    const float floor = lower + std::min(kLayerGap, above);
                    if (h < floor - kStepTolerance) need = std::max(need, floor);
                }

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
    if (in.zones) m.zones = *in.zones;
    const HeadSurface surface(m.refBase, m.refTris);  // checks the triangle indices
    m.sign = OutwardSign(m.refBase, m.refTris);
    const auto normals = VertexNormals(m.refBase, m.refTris, m.sign);

    std::map<std::pair<std::uint32_t, std::uint32_t>, double> cot;  // edge -> summed half cotangents
    std::vector<Vector3> pointNormals;                               // per point: the reference normal under it
    std::vector<double> share;  // per point: a third of its triangles' area (Point::area before normalising)
    for (std::uint32_t s = 0; s < in.shapes.size(); ++s) {
        const auto& shape = in.shapes[s];
        Impl::ShapeInfo info;
        info.offset = m.rest.size();
        info.count = shape.verts.size();
        const auto base = static_cast<std::uint32_t>(info.offset);
        float sumDistance = 0.0f, sum = 0.0f;
        for (const auto& p : shape.verts) {
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z))
                throw std::invalid_argument("FitSolver: a point of " + shape.name + " is not finite");
            const auto b = surface.Bind(p, kBindFull, kBindReach);
            Impl::Point point;
            point.tri = b.tri;
            point.w = b.w;
            // Over an open edge (a collar above the neck rim) the reference holds no place for the point: shape
            // keeping carries it.
            point.d0 = surface.Height(p);
            point.weight = std::isnan(point.d0) ? 0.0f : Smoothstep(b.follow);
            point.shape = s;
            Vector3 at, n;
            Frame(m.refBase, normals, m.refTris[b.tri], b.w, m.sign, at, n);
            point.h0 = (p - at).dot(n);
            point.offset = p - (at + n * point.h0);
            sumDistance += p.DistanceTo(at);  // the true distance: the height alone drops the offset across the normal
            sum += point.h0;
            m.points.push_back(point);
            m.rest.push_back(p);
            pointNormals.push_back(n);
        }
        if (info.count > 0) {
            info.meanH0 = sum / static_cast<float>(info.count);
            info.inner = sumDistance / static_cast<float>(info.count) < kInnerLayer;
        }
        m.shapes.push_back(info);

        share.resize(m.rest.size(), 0.0);
        for (const auto& t : shape.tris) {
            if (t.p1 >= info.count || t.p2 >= info.count || t.p3 >= info.count) throw std::invalid_argument("FitSolver: bad triangle in " + shape.name);
            const std::array<std::uint32_t, 3> c{base + t.p1, base + t.p2, base + t.p3};
            const double third = (m.rest[c[1]] - m.rest[c[0]]).cross(m.rest[c[2]] - m.rest[c[0]]).length() / 6.0;
            for (const auto v : c) share[v] += third;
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
    // Point::area over the mean share of all points with one, in all shapes; points without one keep 1.
    double sumShare = 0.0;
    std::size_t withShare = 0;
    for (const auto a : share) {
        if (!(a > 0.0)) continue;
        sumShare += a;
        ++withShare;
    }
    for (std::size_t i = 0; i < share.size(); ++i) {
        if (!(share[i] > 0.0)) continue;
        const auto ratio = static_cast<float>(share[i] / (sumShare / static_cast<double>(withShare)));
        m.points[i].area = std::clamp(ratio, Impl::kAreaLeast, Impl::kAreaMost);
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

    // The inner point under each outer point (Impl::under): a seam partner first, else the nearest beneath.
    const auto innerOf = [&](std::uint32_t i) { return m.shapes[m.points[i].shape].inner; };
    m.under.assign(m.rest.size(), -1);
    m.underSeam.assign(m.rest.size(), 0);
    for (const auto& [a, b] : seams) {
        if (innerOf(a) == innerOf(b)) {
            if (!innerOf(a)) m.outerSeams.emplace_back(a, b);
            continue;
        }
        const auto outer = innerOf(a) ? b : a;
        if (m.under[outer] >= 0) continue;
        m.under[outer] = static_cast<std::int32_t>(innerOf(a) ? a : b);
        m.underSeam[outer] = 1;
    }
    std::vector<Vector3> innerPoints;
    std::vector<std::uint32_t> innerIds;
    for (std::uint32_t i = 0; i < m.rest.size(); ++i) {
        if (!innerOf(i)) continue;
        innerPoints.push_back(m.rest[i]);
        innerIds.push_back(i);
    }
    if (!innerPoints.empty()) {
        const PointIndex inner(std::move(innerPoints));
        for (std::uint32_t i = 0; i < m.rest.size(); ++i) {
            if (innerOf(i) || m.under[i] >= 0) continue;
            const auto& n = pointNormals[i];
            for (const auto j : inner.Nearest(m.rest[i], kLayerAround)) {  // nearest first
                const auto d = m.rest[i] - inner.Points()[j];
                if ((d - n * d.dot(n)).length() >= kLayerBeneath) continue;  // beside, not beneath
                m.under[i] = static_cast<std::int32_t>(innerIds[j]);
                break;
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
    const auto aims = m.Aim(refUbe, normals, skin, surface);
    const auto& targets = aims.targets;
    const auto& dirs = aims.dirs;

    // Constant part of the right side and the diagonal: targets and the anchor at the 3BA position.
    Eigen::VectorXd soft(n);
    Eigen::MatrixX3d softPull(n, 3);
    Eigen::MatrixX3d x(n, 3);
    for (Eigen::Index i = 0; i < n; ++i) {
        const auto& p = m.points[i];
        const float weight = aims.weights[i];
        const double k = kTargetStiffness * weight * p.area;
        soft[i] = k + kAnchor;
        const auto& t = targets[i];
        const auto& r = m.rest[i];
        softPull.row(i) << k * t.x + kAnchor * r.x, k * t.y + kAnchor * r.y, k * t.z + kAnchor * r.z;
        const auto s = start ? (*start)[p.shape][i - m.shapes[p.shape].offset] : r + (t - r) * weight;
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
            const double hold = kHardStiffness * m.points[i].area;
            diag[i] += hold;
            pull.row(i) += hold * Eigen::RowVector3d(a.at.x, a.at.y, a.at.z);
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
    report.held = static_cast<std::size_t>(std::ranges::count_if(hard, [](const auto& a) { return a.on; }));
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

    // Along the reference normal from the target: outside zones |h - target h|.
    const auto aims = m.Aim(refUbe, VertexNormals(refUbe, m.refTris, m.sign), skin, surface);
    double heightError = 0.0;
    std::size_t bound = 0;
    for (std::size_t i = 0; i < x.size(); ++i) {
        if (m.points[i].weight <= 0.0f) continue;
        heightError += std::fabs((x[i] - aims.targets[i]).dot(aims.dirs[i]));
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

ZoneSet LoadZones(const std::filesystem::path& dir, std::vector<std::string>& warnings) {
    ZoneSet set;
    std::ifstream ini(dir / "zones.ini");
    if (!ini) {
        warnings.push_back("zones: no zones.ini in " + PathText(dir));
        return set;
    }
    std::string line;
    while (std::getline(ini, line)) {
        const auto text = Trim(line);
        if (text.empty() || text.front() == ';' || text.front() == '#') continue;
        const auto eq = text.find('=');
        const auto name = eq == std::string_view::npos ? std::string_view() : Trim(text.substr(0, eq));
        const auto rule = eq == std::string_view::npos ? std::string_view() : Trim(text.substr(eq + 1));
        if (name.empty() || name.find_first_of("/\\:") != std::string_view::npos) {
            warnings.push_back("zones: no zone name in zones.ini line \"" + std::string(text) + "\"");
            continue;
        }
        Zone zone{std::string(name), ZoneRule::Bridge, {}};
        if (EqualNoCase(rule, "bridge")) zone.rule = ZoneRule::Bridge;
        else if (EqualNoCase(rule, "cover")) zone.rule = ZoneRule::Cover;
        else {
            warnings.push_back("zones: no rule bridge or cover in zones.ini line \"" + std::string(text) + "\"");
            continue;
        }
        // A name that is no valid UTF-8 (an ANSI umlaut) makes the path throw: that zone is left out, not the set.
        std::string problem;
        try {
            const auto file = dir / Utf8Path(zone.name + ".txt");
            if (!ReadMask(file, zone.mask)) problem = PathText(file) + " is missing or broken";
        } catch (const std::exception& e) {
            problem = std::string("its file cannot be read: ") + e.what();
        }
        if (!problem.empty()) {
            warnings.push_back("zones: zone " + zone.name + " left out, " + problem);
            continue;
        }
        set.zones.push_back(std::move(zone));
    }
    return set;
}

std::vector<Vector3> SmoothSkin(const FitSkin& skin, int steps) {
    std::vector<Vector3> v = skin.base;
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> uses;  // edge -> triangles on it
    for (const auto& t : skin.tris) {
        if (t.p1 >= v.size() || t.p2 >= v.size() || t.p3 >= v.size()) throw std::invalid_argument("SmoothSkin: bad triangle");
        for (const auto [a, b] : {std::pair{t.p1, t.p2}, std::pair{t.p2, t.p3}, std::pair{t.p3, t.p1}})
            ++uses[std::minmax<std::uint32_t>(a, b)];
    }
    std::vector<std::vector<std::uint32_t>> ring(v.size());
    std::vector<char> fixed(v.size());
    for (const auto& [e, n] : uses) {
        ring[e.first].push_back(e.second);
        ring[e.second].push_back(e.first);
        if (n == 1) fixed[e.first] = fixed[e.second] = 1;  // an open edge
    }
    std::vector<Vector3> next(v.size());
    for (int step = 0; step < steps; ++step) {
        for (std::size_t i = 0; i < v.size(); ++i) {
            next[i] = v[i];
            if (fixed[i] || ring[i].empty()) continue;
            Vector3 mean;
            for (const auto j : ring[i]) mean += v[j];
            mean /= static_cast<float>(ring[i].size());
            next[i] += (mean - v[i]) * 0.5f;
        }
        v.swap(next);
    }
    return v;
}

}  // namespace ubeconv

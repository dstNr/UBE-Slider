#include "ubeconv.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>

namespace ubeconv {

namespace {
    // Closest point to p on triangle abc as barycentric weights (Ericson, Real-Time Collision Detection 5.1.5).
    std::array<float, 3> ClosestOnTriangle(const Vector3& p, const Vector3& a, const Vector3& b, const Vector3& c) {
        const auto ab = b - a, ac = c - a, ap = p - a;
        const float d1 = ab.dot(ap), d2 = ac.dot(ap);
        if (d1 <= 0 && d2 <= 0) return {1, 0, 0};
        const auto bp = p - b;
        const float d3 = ab.dot(bp), d4 = ac.dot(bp);
        if (d3 >= 0 && d4 <= d3) return {0, 1, 0};
        const float vc = d1 * d4 - d3 * d2;
        if (vc <= 0 && d1 >= 0 && d3 <= 0) {
            const float v = d1 / (d1 - d3);
            return {1 - v, v, 0};
        }
        const auto cp = p - c;
        const float d5 = ab.dot(cp), d6 = ac.dot(cp);
        if (d6 >= 0 && d5 <= d6) return {0, 0, 1};
        const float vb = d5 * d2 - d1 * d6;
        if (vb <= 0 && d2 >= 0 && d6 <= 0) {
            const float w = d2 / (d2 - d6);
            return {1 - w, 0, w};
        }
        const float va = d3 * d6 - d5 * d4;
        if (va <= 0 && (d4 - d3) >= 0 && (d5 - d6) >= 0) {
            const float w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
            return {0, 1 - w, w};
        }
        const float denom = 1 / (va + vb + vc);
        const float v = vb * denom, w = vc * denom;
        return {1 - v - w, v, w};
    }
}  // namespace

HeadSurface::HeadSurface(std::vector<Vector3> verts, const std::vector<nifly::Triangle>& tris) : index_(std::move(verts)) {
    const auto n = index_.Points().size();
    if (n == 0 || tris.empty()) throw std::invalid_argument("HeadSurface: empty mesh");
    auto mesh = std::make_shared<Mesh>();
    mesh->tris = tris;
    mesh->first.resize(n + 1);
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
    for (const auto& tri : tris) {
        if (tri.p1 >= n || tri.p2 >= n || tri.p3 >= n) throw std::invalid_argument("HeadSurface: bad triangle");
        for (const auto i : {tri.p1, tri.p2, tri.p3}) ++mesh->first[i + 1];
        for (auto [a, b] : {std::pair{tri.p1, tri.p2}, std::pair{tri.p2, tri.p3}, std::pair{tri.p3, tri.p1}}) {
            ++edges[std::minmax<std::uint32_t>(a, b)];
        }
    }
    for (std::size_t i = 0; i < n; ++i) mesh->first[i + 1] += mesh->first[i];
    mesh->incident.resize(mesh->first.back());
    auto at = mesh->first;
    for (std::uint32_t t = 0; t < tris.size(); ++t)
        for (const auto i : {tris[t].p1, tris[t].p2, tris[t].p3}) mesh->incident[at[i]++] = t;
    mesh->open.resize(n);
    for (const auto& [e, uses] : edges) {
        if (uses == 1) mesh->open[e.first] = mesh->open[e.second] = true;
    }
    mesh_ = std::move(mesh);
    FindNormals();
}

HeadSurface::HeadSurface(std::vector<Vector3> verts, const HeadSurface& like) : index_(std::move(verts)), mesh_(like.mesh_) {
    if (index_.Points().size() != like.index_.Points().size()) throw std::invalid_argument("HeadSurface: another vertex count");
    FindNormals();
}

void HeadSurface::FindNormals() {
    const auto& v = index_.Points();
    normals_.resize(v.size());
    float volume = 0.0f;
    for (const auto& tri : mesh_->tris) {
        const auto n = (v[tri.p2] - v[tri.p1]).cross(v[tri.p3] - v[tri.p1]);  // area weighted
        volume += v[tri.p1].dot(v[tri.p2].cross(v[tri.p3]));
        for (const auto i : {tri.p1, tri.p2, tri.p3}) normals_[i] += n;
    }
    const float sign = volume < 0.0f ? -1.0f : 1.0f;
    for (auto& n : normals_) {
        n.Normalize();
        n *= sign;
    }
}

void HeadSurface::Closest(const Vector3& p, std::uint32_t& tri, std::array<float, 3>& w, float& distance, bool& open) const {
    const auto& v = index_.Points();
    distance = std::numeric_limits<float>::max();
    open = false;
    std::array<std::uint32_t, 8> near;
    std::array<float, 8> d2;
    const auto found = index_.Nearest(p, near, d2);
    for (std::size_t n = 0; n < found; ++n) {
        for (auto k = mesh_->first[near[n]]; k < mesh_->first[near[n] + 1]; ++k) {
            const auto t = mesh_->incident[k];
            const auto& f = mesh_->tris[t];
            bool seen = false;  // came with a nearer vertex
            for (std::size_t m = 0; m < n; ++m) seen |= near[m] == f.p1 || near[m] == f.p2 || near[m] == f.p3;
            if (seen) continue;
            const auto b = ClosestOnTriangle(p, v[f.p1], v[f.p2], v[f.p3]);
            const float d = (v[f.p1] * b[0] + v[f.p2] * b[1] + v[f.p3] * b[2]).DistanceTo(p);
            if (d < distance) {
                distance = d;
                tri = t;
                w = b;
                // On an edge or a corner (a zero weight) whose vertices are all open.
                open = (b[0] == 0 || b[1] == 0 || b[2] == 0) && (b[0] == 0 || mesh_->open[f.p1]) &&
                       (b[1] == 0 || mesh_->open[f.p2]) && (b[2] == 0 || mesh_->open[f.p3]);
            }
        }
    }
}

float HeadSurface::Height(const Vector3& p, Vector3* normal) const {
    const auto& v = index_.Points();
    std::uint32_t t = 0;
    std::array<float, 3> w{};
    float best = 0.0f;
    bool open = false;
    Closest(p, t, w, best, open);
    const auto& f = mesh_->tris[t];
    const auto point = v[f.p1] * w[0] + v[f.p2] * w[1] + v[f.p3] * w[2];
    auto n = normals_[f.p1] * w[0] + normals_[f.p2] * w[1] + normals_[f.p3] * w[2];
    n.Normalize();
    if (normal) *normal = n;
    if (open) return std::numeric_limits<float>::quiet_NaN();
    return (p - point).dot(n) < 0.0f ? -best : best;
}

namespace {
    // 1 up to fadeStart, linear to 0 at fadeEnd.
    float Fade(float d, float fadeStart, float fadeEnd) {
        return d <= fadeStart ? 1.0f : d >= fadeEnd ? 0.0f : (fadeEnd - d) / (fadeEnd - fadeStart);
    }
}

HeadBinding HeadSurface::Bind(const Vector3& p, float fadeStart, float fadeEnd) const {
    HeadBinding b;
    float d = 0.0f;
    bool open = false;
    Closest(p, b.tri, b.w, d, open);
    b.follow = Fade(d, fadeStart, fadeEnd);
    return b;
}

HeadBinding HeadSurface::BindFacing(const Vector3& p, const Vector3& normal, float minDot, std::size_t k) const {
    const auto& v = index_.Points();
    HeadBinding b;
    float best = std::numeric_limits<float>::max();
    for (const auto i : index_.Nearest(p, k)) {
        for (auto j = mesh_->first[i]; j < mesh_->first[i + 1]; ++j) {
            const auto t = mesh_->incident[j];
            const auto& f = mesh_->tris[t];
            const auto w = ClosestOnTriangle(p, v[f.p1], v[f.p2], v[f.p3]);
            auto n = normals_[f.p1] * w[0] + normals_[f.p2] * w[1] + normals_[f.p3] * w[2];
            n.Normalize();
            if (n.dot(normal) < minDot) continue;
            const float d = (v[f.p1] * w[0] + v[f.p2] * w[1] + v[f.p3] * w[2]).DistanceTo(p);
            if (d < best) {
                best = d;
                b.tri = t;
                b.w = w;
            }
        }
    }
    b.follow = 1.0f;
    if (best == std::numeric_limits<float>::max()) {
        float d = 0.0f;
        bool open = false;
        Closest(p, b.tri, b.w, d, open);
    }
    return b;
}

std::vector<Vector3> FollowHead(const std::vector<HeadBinding>& bind, const std::vector<nifly::Triangle>& tris,
                                const std::vector<Vector3>& from, const std::vector<Vector3>& to) {
    if (from.size() != to.size()) throw std::invalid_argument("FollowHead: the heads differ in vertex count");
    std::vector<Vector3> out(bind.size());
    for (std::size_t i = 0; i < bind.size(); ++i) {
        const auto& b = bind[i];
        if (b.follow == 0.0f) continue;
        if (b.tri >= tris.size()) throw std::invalid_argument("FollowHead: bad triangle");
        const auto& f = tris[b.tri];
        if (f.p1 >= to.size() || f.p2 >= to.size() || f.p3 >= to.size()) throw std::invalid_argument("FollowHead: bad triangle");
        out[i] = ((to[f.p1] - from[f.p1]) * b.w[0] + (to[f.p2] - from[f.p2]) * b.w[1] + (to[f.p3] - from[f.p3]) * b.w[2]) * b.follow;
    }
    return out;
}

Vector3 CombineMoves(const Vector3& own, const Vector3& head) {
    const float len = head.length();
    if (len < 1e-6f) return own;
    const auto dir = head / len;
    const float along = own.dot(dir);
    return dir * (along > 0.0f ? std::max(len, along) : len + along) + (own - dir * along);
}

Vector3 FitOffset(const HeadSurface& ube, const Vector3& p, float height, float fadeStart, float fadeEnd) {
    const float d = std::fabs(height);
    if (std::isnan(d)) return {};
    const float fade = Fade(d, fadeStart, fadeEnd);
    if (fade == 0.0f) return {};
    Vector3 n;
    const float now = ube.Height(p, &n);
    if (std::isnan(now)) return {};
    return n * ((height - now) * fade);
}

namespace {
    constexpr std::array<std::array<float, 3>, PartHeights::kSamples> kWeights{{{1 / 3.0f, 1 / 3.0f, 1 / 3.0f},
                                                                                {0.5f, 0.5f, 0.0f},
                                                                                {0.0f, 0.5f, 0.5f},
                                                                                {0.5f, 0.0f, 0.5f},
                                                                                {2 / 3.0f, 1 / 6.0f, 1 / 6.0f},
                                                                                {1 / 6.0f, 2 / 3.0f, 1 / 6.0f},
                                                                                {1 / 6.0f, 1 / 6.0f, 2 / 3.0f}}};

    Vector3 Sample(const std::vector<Vector3>& v, const nifly::Triangle& t, const std::array<float, 3>& w) {
        return v[t.p1] * w[0] + v[t.p2] * w[1] + v[t.p3] * w[2];
    }
}  // namespace

PartHeights MeasurePart(const HeadSurface& vanilla, const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris) {
    PartHeights out{{}, tris, {}};
    out.rest = verts;
    out.verts.reserve(verts.size());
    for (const auto& v : verts) out.verts.push_back(vanilla.Height(v));
    out.samples.reserve(tris.size() * PartHeights::kSamples);
    for (const auto& t : tris) {
        if (t.p1 >= verts.size() || t.p2 >= verts.size() || t.p3 >= verts.size()) throw std::invalid_argument("MeasurePart: bad triangle");
        for (const auto& w : kWeights) out.samples.push_back(vanilla.Height(Sample(verts, t, w)));
    }
    return out;
}

std::vector<Vector3> EvenHead(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris, float blur,
                              std::size_t near) {
    // Each point weighs with its share of the surface: the vanilla head is dense at the face and sparse on the skull.
    std::vector<float> area(verts.size(), 0.0f);
    for (const auto& t : tris) {
        if (t.p1 >= verts.size() || t.p2 >= verts.size() || t.p3 >= verts.size()) throw std::invalid_argument("EvenHead: bad triangle");
        const float a = (verts[t.p2] - verts[t.p1]).cross(verts[t.p3] - verts[t.p1]).length() / 6.0f;
        for (const auto i : {t.p1, t.p2, t.p3}) area[i] += a;
    }
    const PointIndex index(verts);
    std::vector<Vector3> out(verts.size());
    for (std::size_t i = 0; i < verts.size(); ++i) {
        Vector3 sum;
        float weight = 0.0f;
        for (const auto j : index.Nearest(verts[i], near)) {
            const float r = verts[j].DistanceTo(verts[i]) / blur;
            const float w = std::exp(-r * r) * area[j];
            sum += verts[j] * w;
            weight += w;
        }
        out[i] = weight > 0.0f ? sum / weight : verts[i];
    }
    return out;
}

std::vector<bool> EarPoints(const HeadSurface& head, const HeadSurface& even, float zone) {
    constexpr float kEarTurn = 0.7f;  // as in FitPart
    const auto& pts = head.Points();
    if (even.Points().size() != pts.size()) throw std::invalid_argument("EarPoints: heads differ");
    std::vector<Vector3> fold;
    for (std::size_t k = 0; k < pts.size(); ++k) {
        Vector3 n, nEven;
        head.Height(pts[k], &n);
        even.Height(even.Points()[k], &nEven);
        if (n.dot(nEven) < kEarTurn) fold.push_back(pts[k]);
    }
    std::vector<bool> ear(pts.size(), false);
    if (fold.empty()) return ear;
    const PointIndex index(std::move(fold));
    for (std::size_t k = 0; k < pts.size(); ++k) ear[k] = index.NearestDistance(pts[k]) < zone;
    return ear;
}

EvenMorph::EvenMorph(const HeadSurface& ref, std::vector<Vector3> refEven, const std::vector<bool>& ear, float blur, std::size_t near)
    : ref_(ref.Points()), refEven_(std::move(refEven)) {
    if (refEven_.size() != ref_.size() || ear.size() != ref_.size()) throw std::invalid_argument("EvenMorph: heads differ");
    // Area weights as in EvenHead, on the reference (a morph moves points a little, the weights hardly change).
    std::vector<float> area(ref_.size(), 0.0f);
    for (const auto& t : ref.Triangles()) {
        const float a = (ref_[t.p2] - ref_[t.p1]).cross(ref_[t.p3] - ref_[t.p1]).length() / 6.0f;
        for (const auto i : {t.p1, t.p2, t.p3}) area[i] += a;
    }
    std::vector<Vector3> skullPts;
    std::vector<std::uint32_t> skullIdx;
    for (std::uint32_t i = 0; i < ref_.size(); ++i) {
        if (!ear[i]) skullPts.push_back(ref_[i]), skullIdx.push_back(i);
    }
    if (skullPts.empty()) throw std::invalid_argument("EvenMorph: the whole head is ear");
    const PointIndex skull(std::move(skullPts));
    for (std::uint32_t i = 0; i < ref_.size(); ++i) {
        if (!ear[i]) continue;
        const auto first = from_.size();
        float total = 0.0f;
        for (const auto j : skull.Nearest(ref_[i], near)) {
            const float r = skull.Points()[j].DistanceTo(ref_[i]) / blur;
            const float w = std::exp(-r * r) * area[skullIdx[j]];
            if (!(w > 0.0f)) continue;
            from_.push_back(skullIdx[j]);
            weight_.push_back(w);
            total += w;
        }
        for (auto k = first; k < from_.size(); ++k) weight_[k] /= total;
        ears_.push_back({i, static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(from_.size())});
    }
}

std::vector<Vector3> EvenMorph::Apply(const std::vector<Vector3>& morphed) const {
    if (morphed.size() != ref_.size()) throw std::invalid_argument("EvenMorph: the morphed head has other vertices");
    // Off the ear the evened head moves as the head (head sliders are smooth at the scale of the blur); the ear points
    // move as the skin around them, so their own morph (an elf ear) is left out.
    auto out = refEven_;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] += morphed[i] - ref_[i];
    for (const auto& e : ears_) {
        Vector3 move;
        for (auto k = e.first; k < e.last; ++k) move += (morphed[from_[k]] - ref_[from_[k]]) * weight_[k];
        out[e.point] = refEven_[e.point] + move;
    }
    return out;
}

void SmoothOffsets(const std::vector<nifly::Triangle>& tris, std::vector<Vector3>& offsets, int rounds) {
    std::vector<std::vector<std::uint32_t>> next(offsets.size());
    for (const auto& t : tris) {
        if (t.p1 >= offsets.size() || t.p2 >= offsets.size() || t.p3 >= offsets.size()) throw std::invalid_argument("SmoothOffsets: bad triangle");
        for (const auto& [a, b] : {std::pair{t.p1, t.p2}, std::pair{t.p2, t.p3}, std::pair{t.p3, t.p1}}) {
            next[a].push_back(b);
            next[b].push_back(a);
        }
    }
    for (auto& n : next) {
        std::ranges::sort(n);
        n.erase(std::unique(n.begin(), n.end()), n.end());
    }
    std::vector<Vector3> mean(offsets.size());
    for (int round = 0; round < rounds; ++round) {
        for (std::size_t i = 0; i < offsets.size(); ++i) {
            if (next[i].empty()) {
                mean[i] = offsets[i];
                continue;
            }
            Vector3 sum;
            for (const auto j : next[i]) sum += offsets[j];
            mean[i] = sum / static_cast<float>(next[i].size());
        }
        for (std::size_t i = 0; i < offsets.size(); ++i) offsets[i] = (offsets[i] + mean[i]) * 0.5f;
    }
}

std::vector<Vector3> FitPart(const HeadSurface& ube, const PartHeights& part, const std::vector<Vector3>& verts,
                             float fadeStart, float fadeEnd, int smooth, const HeadSurface* skin) {
    if (part.verts.size() != verts.size()) throw std::invalid_argument("FitPart: vertex count differs from the measured part");
    std::vector<Vector3> q(verts.size());
    for (std::size_t i = 0; i < verts.size(); ++i) q[i] = verts[i] + FitOffset(ube, verts[i], part.verts[i], fadeStart, fadeEnd);
    if (smooth > 0) {
        // Hair: even out, then push what sank under the skin back out, no higher than it was measured (and kHairGap).
        constexpr float kHairGap = 0.1f;
        constexpr float kEarTurn = 0.7f;       // real and evened skin normals differ more (about 45 degrees): an ear
        constexpr float kEarZone = 2.0f;       // hair this near an ear is not pushed out
        constexpr std::size_t kHairNear = 32;  // points around each hair point that move with it
        std::vector<Vector3> d(q.size());
        for (std::size_t i = 0; i < q.size(); ++i) d[i] = q[i] - verts[i];
        SmoothOffsets(part.tris, d, smooth);
        for (std::size_t i = 0; i < q.size(); ++i) q[i] = verts[i] + d[i];
        // Pushed out point by point, hair crumples (each card and point moves by itself). Each push moves the hair
        // around it too (a Gaussian over the nearby points, other cards included), a few rounds until nothing is under.
        // With `skin`, `ube` is an evened head: the real skin decides, and at an ear the hair stays (the ear may show).
        const auto& real = skin ? *skin : ube;
        const PointIndex near(verts);
        // Ear skin: where the real head turns away from the evened one (same vertices; the ear is a fold). Hair within
        // kEarZone of it is not pushed: pushed against the ear, it crumples; the ear may show through instead.
        std::vector<Vector3> ears;
        if (skin && skin->Points().size() == ube.Points().size()) {
            for (std::size_t k = 0; k < skin->Points().size(); ++k) {
                Vector3 n, nEven;
                skin->Height(skin->Points()[k], &n);
                ube.Height(ube.Points()[k], &nEven);
                if (n.dot(nEven) < kEarTurn) ears.push_back(skin->Points()[k]);
            }
        }
        const std::optional<PointIndex> earIndex = ears.empty() ? std::nullopt : std::optional<PointIndex>(std::move(ears));
        const auto atEar = [&](const Vector3& p) { return earIndex && earIndex->NearestDistance(p) < kEarZone; };
        for (int round = 0; round < 6; ++round) {
            std::vector<Vector3> push(q.size());
            bool any = false;
            for (std::size_t i = 0; i < q.size(); ++i) {
                const float h = part.verts[i];
                if (!(h > 0.0f)) continue;  // NaN fails too: open edges and parts inside the head stay
                Vector3 n;
                const float now = real.Height(q[i], &n);
                const float want = std::min(h, kHairGap);
                if (!(now < want) || atEar(q[i])) continue;  // a NaN `now` fails the test
                push[i] = n * (want - now);
                any = true;
            }
            if (!any) break;
            for (std::size_t i = 0; i < q.size(); ++i) {
                Vector3 sum;
                float weight = 0.0f, most = 0.0f;
                for (const auto j : near.Nearest(verts[i], kHairNear)) {
                    const float r = verts[j].DistanceTo(verts[i]);
                    const float w = std::exp(-r * r);
                    sum += push[j] * w;
                    weight += w;
                    most = std::max(most, push[j].length() * w);
                }
                // The mean of a lone push is small: scale it up to the largest weighted push near, so each round lifts.
                const float len = (sum / weight).length();
                q[i] += len > 1e-6f ? sum / weight * (most / len) : Vector3();
            }
        }
        for (std::size_t i = 0; i < q.size(); ++i) q[i] -= verts[i];
        return q;  // no lift band: its per-triangle lifts crumple hair too
    }
    // ponytail: two lift rounds over a fixed band; more rounds or a per-part band if pokes remain in game.
    constexpr float kBand = 0.5f;
    for (int round = 0; round < 2; ++round) {
        std::vector<float> lift(q.size(), 0.0f);
        for (std::size_t t = 0; t < part.tris.size(); ++t) {
            const auto& tri = part.tris[t];
            for (std::size_t k = 0; k < PartHeights::kSamples; ++k) {
                const float h = part.samples[t * PartHeights::kSamples + k];
                if (!(h > 0.0f && h < kBand)) continue;  // NaN fails too
                const float d = h - ube.Height(Sample(q, tri, kWeights[k]));
                if (!(d > 0.0f && d < 0.2f)) continue;  // deeper: a different head shape there, not a sagging triangle
                for (const auto i : {tri.p1, tri.p2, tri.p3}) lift[i] = std::max(lift[i], d);
            }
        }
        bool lifted = false;
        for (std::size_t i = 0; i < q.size(); ++i) {
            Vector3 n;
            if (lift[i] > 0.0f && !std::isnan(ube.Height(q[i], &n))) {
                q[i] += n * lift[i];
                lifted = true;
            }
        }
        if (!lifted) break;
    }
    for (std::size_t i = 0; i < q.size(); ++i) q[i] -= verts[i];
    return q;
}

std::vector<Vector3> FitPartMorphed(const HeadSurface& ref, const HeadSurface& ube, const PartHeights& part,
                                    const std::vector<Vector3>& verts, float fadeStart, float fadeEnd, int smooth,
                                    const HeadSurface* skin) {
    if (part.rest.size() != verts.size()) throw std::invalid_argument("FitPartMorphed: vertex count differs from the measured part");
    const auto onRef = FitPart(ref, part, part.rest, fadeStart, fadeEnd, smooth);
    std::vector<Vector3> placed(verts.size());
    std::vector<HeadBinding> bind(verts.size());
    for (std::size_t i = 0; i < verts.size(); ++i) {
        placed[i] = part.rest[i] + onRef[i];
        bind[i] = ref.Bind(placed[i], fadeStart, fadeEnd);
    }
    const auto move = FollowHead(bind, ref.Triangles(), ref.Points(), ube.Points());
    for (std::size_t i = 0; i < verts.size(); ++i) placed[i] += CombineMoves(verts[i] - part.rest[i], move[i]);
    const auto lift = FitPart(ube, part, placed, fadeStart, fadeEnd, smooth, skin);
    for (std::size_t i = 0; i < verts.size(); ++i) placed[i] += lift[i] - verts[i];
    return placed;
}

std::vector<Vector3> FitLashes(const std::vector<Vector3>& lashes, const std::vector<Vector3>& reference) {
    struct Box {
        Vector3 lo{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max()};
        Vector3 hi{-std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()};
        bool empty = true;
        void Add(const Vector3& p) {
            lo = Vector3(std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z));
            hi = Vector3(std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z));
            empty = false;
        }
    };
    std::array<Box, 2> from, to;  // [0]: x < 0, [1]: x >= 0
    for (const auto& p : lashes) from[p.x >= 0.0f].Add(p);
    for (const auto& p : reference) to[p.x >= 0.0f].Add(p);
    const auto scale = [](float a, float b) { return a > 1e-4f ? b / a : 1.0f; };  // a flat side keeps its size
    std::vector<Vector3> out(lashes.size());
    for (std::size_t i = 0; i < lashes.size(); ++i) {
        const auto& p = lashes[i];
        const auto& f = from[p.x >= 0.0f];
        const auto& t = to[p.x >= 0.0f];
        if (t.empty) continue;
        const auto fs = f.hi - f.lo, ts = t.hi - t.lo;
        const auto fc = (f.lo + f.hi) * 0.5f, tc = (t.lo + t.hi) * 0.5f;
        const Vector3 q(tc.x + (p.x - fc.x) * scale(fs.x, ts.x), tc.y + (p.y - fc.y) * scale(fs.y, ts.y),
                        tc.z + (p.z - fc.z) * scale(fs.z, ts.z));
        out[i] = q - p;
    }
    return out;
}

std::vector<Vector3> HeadBoneVerts(nifly::NifFile& nif, nifly::NiShape* shape) {
    std::vector<Vector3> out;
    nifly::MatTransform toBone;
    const auto* verts = nif.GetVertsForShape(shape);
    if (!verts || !nif.GetShapeTransformSkinToBone(shape, kHeadBone, toBone)) return out;
    out.reserve(verts->size());
    for (const auto& v : *verts) out.push_back(toBone.ApplyTransform(v));
    return out;
}

void SetHeadBoneVerts(nifly::NifFile& nif, nifly::NiShape* shape, const std::vector<Vector3>& verts) {
    nifly::MatTransform toBone;
    if (!nif.GetShapeTransformSkinToBone(shape, kHeadBone, toBone)) throw std::runtime_error("shape not skinned to the head bone");
    const auto toSkin = toBone.InverseTransform();
    std::vector<Vector3> local;
    local.reserve(verts.size());
    for (const auto& v : verts) local.push_back(toSkin.ApplyTransform(v));
    nif.SetVertsForShape(shape, local);
}

nifly::NiShape* LargestShape(nifly::NifFile& nif) {
    nifly::NiShape* best = nullptr;
    std::size_t most = 0;
    for (auto* s : nif.GetShapes()) {
        const auto* verts = nif.GetVertsForShape(s);
        if (verts && verts->size() > most) {
            most = verts->size();
            best = s;
        }
    }
    return best;
}

}  // namespace ubeconv

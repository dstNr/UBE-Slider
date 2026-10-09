#include "ubeconv.h"

#include <array>
#include <cmath>
#include <limits>
#include <map>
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

HeadSurface::HeadSurface(std::vector<Vector3> verts, const std::vector<nifly::Triangle>& tris)
    : index_(std::move(verts)), tris_(tris) {
    const auto& v = index_.Points();
    if (v.empty() || tris_.empty()) throw std::invalid_argument("HeadSurface: empty mesh");
    incident_.resize(v.size());
    normals_.resize(v.size());
    float volume = 0.0f;
    for (std::uint32_t t = 0; t < tris_.size(); ++t) {
        const auto& tri = tris_[t];
        if (tri.p1 >= v.size() || tri.p2 >= v.size() || tri.p3 >= v.size()) throw std::invalid_argument("HeadSurface: bad triangle");
        const auto n = (v[tri.p2] - v[tri.p1]).cross(v[tri.p3] - v[tri.p1]);  // area weighted
        volume += v[tri.p1].dot(v[tri.p2].cross(v[tri.p3]));
        for (const auto i : {tri.p1, tri.p2, tri.p3}) {
            incident_[i].push_back(t);
            normals_[i] += n;
        }
    }
    std::map<std::pair<std::uint32_t, std::uint32_t>, int> edges;
    for (const auto& tri : tris_) {
        for (auto [a, b] : {std::pair{tri.p1, tri.p2}, std::pair{tri.p2, tri.p3}, std::pair{tri.p3, tri.p1}}) {
            ++edges[std::minmax<std::uint32_t>(a, b)];
        }
    }
    open_.resize(v.size());
    for (const auto& [e, uses] : edges) {
        if (uses == 1) open_[e.first] = open_[e.second] = true;
    }
    const float sign = volume < 0.0f ? -1.0f : 1.0f;
    for (auto& n : normals_) {
        n.Normalize();
        n *= sign;
    }
}

float HeadSurface::Height(const Vector3& p, Vector3* normal) const {
    const auto& v = index_.Points();
    float best = std::numeric_limits<float>::max();
    Vector3 point, n;
    bool open = false;
    for (const auto i : index_.Nearest(p, 8)) {
        for (const auto t : incident_[i]) {
            const auto& tri = tris_[t];
            const auto w = ClosestOnTriangle(p, v[tri.p1], v[tri.p2], v[tri.p3]);
            const auto c = v[tri.p1] * w[0] + v[tri.p2] * w[1] + v[tri.p3] * w[2];
            const float d = c.DistanceTo(p);
            if (d < best) {
                best = d;
                point = c;
                n = normals_[tri.p1] * w[0] + normals_[tri.p2] * w[1] + normals_[tri.p3] * w[2];
                // On an edge or a corner (a zero weight) whose vertices are all open.
                open = (w[0] == 0 || w[1] == 0 || w[2] == 0) && (w[0] == 0 || open_[tri.p1]) &&
                       (w[1] == 0 || open_[tri.p2]) && (w[2] == 0 || open_[tri.p3]);
            }
        }
    }
    n.Normalize();
    if (normal) *normal = n;
    if (open) return std::numeric_limits<float>::quiet_NaN();
    return (p - point).dot(n) < 0.0f ? -best : best;
}

Vector3 FitOffset(const HeadSurface& ube, const Vector3& p, float height, float fadeStart, float fadeEnd) {
    const float d = std::fabs(height);
    if (std::isnan(d)) return {};
    const float fade = d <= fadeStart ? 1.0f : d >= fadeEnd ? 0.0f : (fadeEnd - d) / (fadeEnd - fadeStart);
    if (fade == 0.0f) return {};
    Vector3 n;
    const float now = ube.Height(p, &n);
    if (std::isnan(now)) return {};
    return n * ((height - now) * fade);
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

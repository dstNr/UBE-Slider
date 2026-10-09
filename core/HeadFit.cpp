#include "ubeconv.h"

#include <stdexcept>

namespace ubeconv {

HeadFit::HeadFit(std::vector<Vector3> vanillaHead, const std::vector<Vector3>& ubeHead, std::size_t smoothK)
    : vanilla_(std::move(vanillaHead)) {
    const auto& v = vanilla_.Points();
    if (v.empty() || ubeHead.empty()) throw std::invalid_argument("HeadFit: empty head");
    const PointIndex ube(ubeHead);
    std::vector<Vector3> raw(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) raw[i] = ubeHead[ube.Nearest(v[i], 1)[0]] - v[i];
    field_.resize(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        const auto near = vanilla_.Nearest(v[i], smoothK);
        Vector3 sum;
        for (const auto j : near) sum += raw[j];
        field_[i] = sum * (1.0f / static_cast<float>(near.size()));
    }
}

Vector3 HeadFit::Offset(const Vector3& p, float fadeStart, float fadeEnd) const {
    const float d = vanilla_.NearestDistance(p);
    const float fade = d <= fadeStart ? 1.0f : d >= fadeEnd ? 0.0f : (fadeEnd - d) / (fadeEnd - fadeStart);
    if (fade == 0.0f) return {};
    Vector3 r;
    for (const auto& h : vanilla_.Query(p, 8)) r += field_[h.index] * h.weight;
    return r * fade;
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

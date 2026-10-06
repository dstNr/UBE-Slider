#include "ubeconv.h"

#include <algorithm>
#include <stdexcept>

namespace ubeconv {

ShapeDistance DistanceOf(const std::string& shape, const std::vector<Vector3>& a, const std::vector<Vector3>& b) {
    ShapeDistance r;
    r.shape = shape;
    r.verts = a.size();
    r.byIndex = a.size() == b.size();
    if (a.empty() || b.empty()) return r;
    const PointIndex index(r.byIndex ? std::vector<Vector3>{} : b);
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const float d = r.byIndex ? a[i].DistanceTo(b[i]) : index.NearestDistance(a[i]);
        sum += d;
        r.max = std::max(r.max, d);
    }
    r.mean = static_cast<float>(sum / static_cast<double>(a.size()));
    return r;
}

std::vector<ShapeDistance> Compare(const std::filesystem::path& a, const std::filesystem::path& b) {
    nifly::NifFile na, nb;
    if (na.Load(a) != 0) throw std::runtime_error("cannot load " + a.string());
    if (nb.Load(b) != 0) throw std::runtime_error("cannot load " + b.string());
    std::vector<ShapeDistance> out;
    for (auto* s : na.GetShapes()) {
        auto* t = FindShape(nb, s->name.get());
        if (!t) continue;
        out.push_back(DistanceOf(s->name.get(), GlobalVerts(na, s), GlobalVerts(nb, t)));
    }
    return out;
}

std::vector<float> SignedDistances(const std::vector<Vector3>& points, const std::vector<Vector3>& bodyPoints,
                                   const std::vector<Vector3>& bodyNormals) {
    if (bodyNormals.size() != bodyPoints.size()) throw std::invalid_argument("body normals/points size mismatch");
    std::vector<float> out;
    if (bodyPoints.empty()) return out;
    const PointIndex index(bodyPoints);
    out.reserve(points.size());
    for (const auto& p : points) {
        const auto i = index.Query(p, 1).at(0).index;
        out.push_back((p - bodyPoints[i]).dot(bodyNormals[i]));
    }
    return out;
}

std::vector<ShapeClearance> Clearance(const std::filesystem::path& path) {
    nifly::NifFile nif;
    if (nif.Load(path) != 0) throw std::runtime_error("cannot load " + path.string());
    std::vector<Vector3> bodyPoints, bodyNormals;
    std::vector<nifly::NiShape*> armor;
    for (auto* s : nif.GetShapes()) {
        std::string tex;
        nif.GetTextureSlot(s, tex, 0);
        if (!IsBodyTexture(tex)) {
            armor.push_back(s);
            continue;
        }
        const auto v = GlobalVerts(nif, s);
        const auto n = GlobalNormals(nif, s);
        if (n.size() != v.size()) throw std::runtime_error("no normals for body shape " + s->name.get());
        bodyPoints.insert(bodyPoints.end(), v.begin(), v.end());
        bodyNormals.insert(bodyNormals.end(), n.begin(), n.end());
    }
    if (bodyPoints.empty()) throw std::runtime_error("no body shape in " + path.string());
    std::vector<ShapeClearance> out;
    for (auto* s : armor) out.push_back({s->name.get(), SignedDistances(GlobalVerts(nif, s), bodyPoints, bodyNormals)});
    return out;
}

}  // namespace ubeconv

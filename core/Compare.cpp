#include "ubeconv.h"

#include <algorithm>
#include <map>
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
    if (na.Load(a) != 0) throw std::runtime_error("cannot load " + PathText(a));
    if (nb.Load(b) != 0) throw std::runtime_error("cannot load " + PathText(b));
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

std::vector<ShapeClearance> Clearance(const std::filesystem::path& path, const SliderBody& body) {
    nifly::NifFile nif;
    if (nif.Load(path) != 0) throw std::runtime_error("cannot load " + PathText(path));
    std::vector<ShapeClearance> out;
    for (auto* s : nif.GetShapes()) {
        std::string tex;
        nif.GetTextureSlot(s, tex, 0);
        if (IsBodyTexture(tex)) continue;
        out.push_back({s->name.get(), SignedDistances(GlobalVerts(nif, s), body.base, body.normals)});
    }
    return out;
}

std::vector<std::size_t> MatchShapes(const std::vector<FitShape>& shapes, const std::vector<FitShape>& out) {
    std::map<std::string, std::size_t> seen;  // name -> shapes of that name matched so far
    std::vector<std::size_t> match;
    for (const auto& shape : shapes) {
        auto n = seen[shape.name]++;
        std::size_t at = 0;
        while (at < out.size() && !(out[at].name == shape.name && n-- == 0)) ++at;
        if (at == out.size()) throw std::runtime_error("output lacks shape " + shape.name);
        if (out[at].verts.size() != shape.verts.size())
            throw std::runtime_error("shape " + shape.name + " has " + std::to_string(out[at].verts.size()) +
                                     " vertices in the output, " + std::to_string(shape.verts.size()) + " in the original");
        match.push_back(at);
    }
    return match;
}

}  // namespace ubeconv

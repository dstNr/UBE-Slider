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

}  // namespace ubeconv

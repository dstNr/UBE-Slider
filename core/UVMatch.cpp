#include "ubeconv.h"

namespace ubeconv {

std::vector<nifly::Vector2> ShapeUVs(nifly::NifFile& nif) {
    std::vector<nifly::Vector2> uvs;
    for (auto* shape : nif.GetShapes()) {
        if (const auto* u = nif.GetUvsForShape(shape)) uvs.insert(uvs.end(), u->begin(), u->end());
    }
    return uvs;
}

namespace {
    // ponytail: brute force O(n*m); eye meshes have a few hundred UVs. A grid hash if larger meshes come in.
    float Share(const std::vector<nifly::Vector2>& from, const std::vector<nifly::Vector2>& to, float distance) {
        if (from.empty() || to.empty()) return 0.0f;
        const float d2 = distance * distance;
        std::size_t hits = 0;
        for (const auto& p : from) {
            for (const auto& q : to) {
                const float du = p.u - q.u, dv = p.v - q.v;
                if (du * du + dv * dv <= d2) {
                    ++hits;
                    break;
                }
            }
        }
        return static_cast<float>(hits) / static_cast<float>(from.size());
    }
}

UVMatch MatchUVs(const std::vector<nifly::Vector2>& a, const std::vector<nifly::Vector2>& b, float distance) {
    return {Share(a, b, distance), Share(b, a, distance)};
}

}  // namespace ubeconv

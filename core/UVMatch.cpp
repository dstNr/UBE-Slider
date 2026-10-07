#include "ubeconv.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace ubeconv {

UVLayout ShapeLayout(nifly::NifFile& nif) {
    UVLayout l;
    for (auto* shape : nif.GetShapes()) {
        const auto* u = nif.GetUvsForShape(shape);
        std::vector<nifly::Triangle> t;
        if (!u || u->empty() || !shape->GetTriangles(t)) continue;
        const auto base = static_cast<std::uint32_t>(l.uvs.size());
        l.uvs.insert(l.uvs.end(), u->begin(), u->end());
        for (const auto& tri : t) l.tris.push_back({base + tri.p1, base + tri.p2, base + tri.p3});
    }
    return l;
}

namespace {
    // Cell-centre rasterisation on UV [-0.25, 1.25]^2; either winding. Invalid triangles are skipped.
    std::vector<std::uint8_t> Mask(const UVLayout& l, int res) {
        std::vector<std::uint8_t> m(static_cast<std::size_t>(res) * res, 0);
        const float s = res / 1.5f;
        auto px = [&](const nifly::Vector2& p) { return nifly::Vector2((p.u + 0.25f) * s, (p.v + 0.25f) * s); };
        for (const auto& t : l.tris) {
            if (t[0] >= l.uvs.size() || t[1] >= l.uvs.size() || t[2] >= l.uvs.size()) continue;
            const auto a = px(l.uvs[t[0]]), b = px(l.uvs[t[1]]), c = px(l.uvs[t[2]]);
            if (!std::isfinite(a.u + a.v + b.u + b.v + c.u + c.v)) continue;
            const float area = (b.u - a.u) * (c.v - a.v) - (b.v - a.v) * (c.u - a.u);
            if (area == 0.0f) continue;
            // ponytail: float->int of huge finite UVs is UB in theory (MSVC yields INT_MIN, so the loop is empty); clamp if it ever matters.
            const int x0 = std::max(0, static_cast<int>(std::floor(std::min({a.u, b.u, c.u}))));
            const int x1 = std::min(res - 1, static_cast<int>(std::ceil(std::max({a.u, b.u, c.u}))));
            const int y0 = std::max(0, static_cast<int>(std::floor(std::min({a.v, b.v, c.v}))));
            const int y1 = std::min(res - 1, static_cast<int>(std::ceil(std::max({a.v, b.v, c.v}))));
            for (int y = y0; y <= y1; ++y) {
                for (int x = x0; x <= x1; ++x) {
                    const float qx = x + 0.5f, qy = y + 0.5f;
                    const float w0 = (b.u - a.u) * (qy - a.v) - (b.v - a.v) * (qx - a.u);
                    const float w1 = (c.u - b.u) * (qy - b.v) - (c.v - b.v) * (qx - b.u);
                    const float w2 = (a.u - c.u) * (qy - c.v) - (a.v - c.v) * (qx - c.u);
                    if (area > 0 ? (w0 >= 0 && w1 >= 0 && w2 >= 0) : (w0 <= 0 && w1 <= 0 && w2 <= 0))
                        m[static_cast<std::size_t>(y) * res + x] = 1;
                }
            }
        }
        return m;
    }
}

float UVLayoutIoU(const UVLayout& a, const UVLayout& b, int res) {
    if (a.tris.empty() || b.tris.empty() || res <= 0) return 0.0f;
    const auto ma = Mask(a, res), mb = Mask(b, res);
    std::size_t inter = 0, uni = 0;
    for (std::size_t i = 0; i < ma.size(); ++i) {
        inter += ma[i] & mb[i];
        uni += ma[i] | mb[i];
    }
    return uni ? static_cast<float>(inter) / static_cast<float>(uni) : 0.0f;
}

}  // namespace ubeconv

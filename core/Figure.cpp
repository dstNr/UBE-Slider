#include "ubeconv.h"

#include <algorithm>
#include <cmath>

namespace ubeconv {

namespace {
    bool TwoSided(const std::string& name) { return name.find("n|p") != std::string::npos; }
    bool Has(const std::vector<std::string>& sorted, const std::string& name) { return std::ranges::binary_search(sorted, name); }
}

FigureTable BuildFigureTable(const SliderBody& ube, const SliderBody& src, const SliderBody& ref, const SparseDiff& refOffsets,
                             float refSign, const FigureOptions& o) {
    FigureTable t;
    for (const auto& [name, diff] : ube.sliders)
        if (!diff.empty()) t.ube.push_back(name);
    std::vector<const SparseDiff*> srcDiffs;
    for (const auto& [name, diff] : src.sliders) {
        if (diff.empty()) continue;
        t.src.push_back(name);
        srcDiffs.push_back(&diff);
    }

    // A UBE vertex's 3BA-space position: the unmoved reference blended over its neighbours in the moved one.
    std::vector<Vector3> moved = ref.base;
    for (const auto& [i, d] : refOffsets)
        if (i < moved.size()) moved[i] += d * refSign;
    const PointIndex movedIndex(moved);
    const PointIndex srcIndex(src.base);
    std::vector<SparseDiff*> out;
    for (const auto& name : t.src) out.push_back(&t.transferred[name]);
    for (std::uint32_t u = 0; u < ube.base.size(); ++u) {
        Vector3 p;
        for (const auto& h : movedIndex.Query(ube.base[u], o.k)) p += ref.base[h.index] * h.weight;
        const auto hits = srcIndex.Query(p, o.k);
        for (std::size_t k = 0; k < srcDiffs.size(); ++k) {
            const auto d = Blend(hits, *srcDiffs[k]);
            if (d.length() > 1e-6f) (*out[k])[u] = d;
        }
    }

    // Normal equations, accumulated per vertex over the sliders that move it.
    const std::size_t n = t.ube.size(), m = t.src.size();
    std::vector<std::vector<std::pair<std::uint32_t, Vector3>>> a(ube.base.size()), b(ube.base.size());
    for (std::uint32_t j = 0; j < n; ++j)
        for (const auto& [v, d] : ube.sliders.at(t.ube[j]))
            if (v < a.size()) a[v].emplace_back(j, d);
    for (std::uint32_t k = 0; k < m; ++k)
        for (const auto& [v, d] : *out[k]) b[v].emplace_back(k, d);
    std::vector<double> weight(ube.base.size(), 1.0);
    for (const auto v : ube.neck)
        if (v < weight.size()) weight[v] = o.neckWeight;
    if (o.neckReach > 0.0f) {
        for (std::size_t v = 0; v < weight.size(); ++v) {
            float d = o.neckReach;
            for (const auto s : ube.neck)
                if (s < weight.size()) d = std::min(d, (ube.base[v] - ube.base[s]).length());
            weight[v] = std::max(weight[v], 1.0 + (o.neckWeight - 1.0) * (1.0 - d / o.neckReach));
        }
    }
    t.h.assign(n * n, 0.0);
    t.c.assign(n * m, 0.0);
    for (std::size_t v = 0; v < a.size(); ++v) {
        const double w = weight[v];
        for (const auto& [i, di] : a[v]) {
            for (const auto& [j, dj] : a[v]) t.h[i * n + j] += w * di.dot(dj);
            for (const auto& [k, dk] : b[v]) t.c[i * m + k] += w * di.dot(dk);
        }
    }
    double diag = 0.0;
    for (std::size_t i = 0; i < n; ++i) diag += t.h[i * n + i];
    const double lambda = n ? o.regularization * diag / static_cast<double>(n) : 0.0;
    for (std::size_t i = 0; i < n; ++i) t.h[i * n + i] += lambda;
    for (const auto& name : t.ube) {
        t.lo.push_back(TwoSided(name) ? -o.hi : o.lo);
        t.hi.push_back(o.hi);
    }
    return t;
}

std::map<std::string, float> ConvertFigure(const FigureTable& t, const std::map<std::string, float>& input, int iterations) {
    const std::size_t n = t.ube.size(), m = t.src.size();
    std::vector<double> v(m, 0.0);
    bool any = false;
    for (std::size_t k = 0; k < m; ++k) {
        if (const auto it = input.find(t.src[k]); it != input.end()) {
            v[k] = it->second;
            any = any || it->second != 0.0f;
        }
    }
    std::map<std::string, float> result;
    if (!any) return result;
    std::vector<double> rhs(n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t k = 0; k < m; ++k) rhs[i] += t.c[i * m + k] * v[k];
    // ponytail: projected Gauss-Seidel, O(n^2) per sweep with n ≈ 196 UBE sliders (measured); warm-start from the last
    // result if a figure mod that changes morphs every frame makes this show up.
    std::vector<double> x(n, 0.0);
    for (int it = 0; it < iterations; ++it) {
        for (std::size_t i = 0; i < n; ++i) {
            const double hii = t.h[i * n + i];
            if (hii <= 0.0) continue;
            double r = rhs[i];
            for (std::size_t j = 0; j < n; ++j)
                if (j != i) r -= t.h[i * n + j] * x[j];
            x[i] = std::clamp(r / hii, static_cast<double>(t.lo[i]), static_cast<double>(t.hi[i]));
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        auto w = static_cast<float>(x[i]);
        if (Has(t.src, t.ube[i])) {
            if (const auto it = input.find(t.ube[i]); it != input.end()) w -= it->second;
        }
        if (std::abs(w) > 1e-4f) result[t.ube[i]] = w;
    }
    return result;
}

bool UbeNative(const FigureTable& t, const std::map<std::string, float>& morphs) {
    int ubeOnly = 0, srcOnly = 0;
    for (const auto& [name, value] : morphs) {
        if (std::abs(value) <= 1e-6f) continue;
        const bool inSrc = Has(t.src, name), inUbe = Has(t.ube, name);
        ubeOnly += inUbe && !inSrc;
        srcOnly += inSrc && !inUbe;
    }
    return ubeOnly >= 10 && ubeOnly > srcOnly;
}

FigureErrorStat FigureError(const FigureTable& t, const SliderBody& ube, const std::map<std::string, float>& input,
                            const std::map<std::string, float>& output) {
    FigureErrorStat s;
    std::vector<Vector3> diff(ube.base.size());
    for (std::size_t i = 0; i < t.ube.size(); ++i) {
        const auto& name = t.ube[i];
        float total = 0.0f;
        if (const auto it = output.find(name); it != output.end()) total += it->second;
        if (Has(t.src, name)) {
            if (const auto it = input.find(name); it != input.end()) total += it->second;
        }
        if (total == 0.0f) continue;
        if (total <= t.lo[i] + 1e-4f || total >= t.hi[i] - 1e-4f) ++s.atBound;
        for (const auto& [v, d] : ube.sliders.at(name))
            if (v < diff.size()) diff[v] += d * total;
    }
    for (const auto& [name, value] : input) {
        const auto it = t.transferred.find(name);
        if (it == t.transferred.end()) continue;
        for (const auto& [v, d] : it->second) diff[v] -= d * value;
    }
    double sum = 0.0;
    for (const auto& d : diff) {
        const float len = d.length();
        sum += len;
        s.max = std::max(s.max, len);
    }
    if (!diff.empty()) s.mean = static_cast<float>(sum / static_cast<double>(diff.size()));
    return s;
}

}  // namespace ubeconv

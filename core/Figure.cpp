#include "ubeconv.h"

#include <algorithm>
#include <cmath>

namespace ubeconv {

namespace {
    bool TwoSided(const std::string& name) { return name.find("n|p") != std::string::npos; }
    bool Has(const std::vector<std::string>& sorted, const std::string& name) { return std::ranges::binary_search(sorted, name); }
    // Relative to each nipple slider's own strength; calibrated on NipBGone (OBody refit) against strong preset values.
    constexpr double kNippleRegularization = 0.1;
    // Distance of a UBE vertex's 3BA-space position to the 3BA body: up to kFigureCovered it takes the 3BA sliders
    // fully, from kFigureBeyond on not at all. Measured: UBE torso at most 1.27, UBE hands and feet mostly over 2.
    constexpr float kFigureCovered = 1.5f;
    constexpr float kFigureBeyond = 2.5f;
    // 3BA NipBGone, NippleDip, AreolaSize; UBE NippleFlatten, AreolaeSizeSmall. Not 3BA NippleDown/Up/Distance:
    // they move the nipple over the breast and need the breast sliders (alone on nipple sliders: at their bounds).
    bool Nipple(const std::string& name) {
        if (name.find("Down") != std::string::npos || name.find("Up") != std::string::npos ||
            name.find("Distance") != std::string::npos)
            return false;
        return name.find("Nip") != std::string::npos || name.find("Areola") != std::string::npos;
    }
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
    for (const auto& [name, d] : src.defaults)
        if (std::ranges::binary_search(t.src, name) && std::ranges::find(src.hidden, name) == src.hidden.end()) t.defaults[name] = d;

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
        // Where the 3BA body has no surface (hands, feet past the wrist and ankle) its sliders move nothing: those
        // vertices hold still in the fit, so sliders that scale a hand are not used to shape the forearm.
        const float cover = std::clamp((kFigureBeyond - srcIndex.NearestDistance(p)) / (kFigureBeyond - kFigureCovered), 0.0f, 1.0f);
        if (cover <= 0.0f) continue;
        const auto hits = srcIndex.Query(p, o.k);
        for (std::size_t k = 0; k < srcDiffs.size(); ++k) {
            const auto d = Blend(hits, *srcDiffs[k]) * cover;
            if (d.length() > 1e-6f) (*out[k])[u] = d;
        }
    }

    // Normal equations, accumulated per vertex over the sliders that move it.
    const std::size_t n = t.ube.size(), m = t.src.size();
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
    // Offsets are measured with their part along the skin shrunk (FigureOptions::slide), on both sides alike. Not at the
    // neck: against the head any misfit shows.
    const float along = std::sqrt(o.slide);
    const auto seen = [&](std::uint32_t v, const Vector3& d) {
        return v < ube.normals.size() && weight[v] == 1.0 ? d * along + ube.normals[v] * (ube.normals[v].dot(d) * (1.0f - along)) : d;
    };
    std::vector<std::vector<std::pair<std::uint32_t, Vector3>>> a(ube.base.size()), b(ube.base.size());
    for (std::uint32_t j = 0; j < n; ++j)
        for (const auto& [v, d] : ube.sliders.at(t.ube[j]))
            if (v < a.size()) a[v].emplace_back(j, seen(v, d));
    for (std::uint32_t k = 0; k < m; ++k)
        for (const auto& [v, d] : *out[k]) b[v].emplace_back(k, seen(v, d));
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
    t.nippleDiag.assign(n, 0.0);
    for (std::size_t i = 0; i < n; ++i) {
        if (Nipple(t.ube[i])) t.nippleDiag[i] = (1.0 + kNippleRegularization) * t.h[i * n + i];
        t.h[i * n + i] += lambda;
    }
    for (const auto& name : t.ube) {
        t.lo.push_back(TwoSided(name) ? -o.hi : o.lo);
        t.hi.push_back(o.hi);
    }
    return t;
}

std::map<std::string, float> ConvertFigure(const FigureTable& t, const std::map<std::string, float>& input, int iterations) {
    const std::size_t n = t.ube.size(), m = t.src.size();
    // Two stages: the 3BA nipple sliders only onto the UBE nipple sliders, with their own light regularization;
    // everything else onto all UBE sliders, where the lambda from the mean (big body sliders, the heavy neck) keeps
    // the nipple sliders near zero. Freed there, they made up for breast misfit at their bounds (NippleLength +2).
    std::vector<double> body(m, 0.0), nipple(m, 0.0);
    bool any = false;
    for (std::size_t k = 0; k < m; ++k) {
        if (const auto it = input.find(t.src[k]); it != input.end()) {
            (Nipple(t.src[k]) ? nipple : body)[k] = it->second;
            any = any || it->second != 0.0f;
        }
    }
    std::map<std::string, float> result;
    if (!any) return result;
    // ponytail: projected Gauss-Seidel, O(n^2) per sweep with n ≈ 196 UBE sliders (measured); warm-start from the last
    // result if a figure mod that changes morphs every frame makes this show up.
    const auto solve = [&](const std::vector<double>& v, bool nippleStage) {
        std::vector<double> rhs(n, 0.0), x(n, 0.0);
        if (std::ranges::all_of(v, [](double d) { return d == 0.0; })) return x;
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t k = 0; k < m; ++k) rhs[i] += t.c[i * m + k] * v[k];
        for (int it = 0; it < iterations; ++it) {
            for (std::size_t i = 0; i < n; ++i) {
                const double hii = nippleStage ? t.nippleDiag[i] : t.h[i * n + i];
                if (hii <= 0.0) continue;
                double r = rhs[i];
                for (std::size_t j = 0; j < n; ++j)
                    if (j != i) r -= t.h[i * n + j] * x[j];
                x[i] = std::clamp(r / hii, static_cast<double>(t.lo[i]), static_cast<double>(t.hi[i]));
            }
        }
        return x;
    };
    auto x = solve(body, false);
    const auto xn = solve(nipple, true);
    for (std::size_t i = 0; i < n; ++i) x[i] = std::clamp(x[i] + xn[i], static_cast<double>(t.lo[i]), static_cast<double>(t.hi[i]));
    for (std::size_t i = 0; i < n; ++i) {
        auto w = static_cast<float>(x[i]);
        if (Has(t.src, t.ube[i])) {
            if (const auto it = input.find(t.ube[i]); it != input.end()) w -= it->second;
        }
        if (std::abs(w) > 1e-4f) result[t.ube[i]] = w;
    }
    return result;
}

std::map<std::string, float> WithBuildDefaults(const FigureTable& t, std::map<std::string, float> input, float weight) {
    if (input.empty()) return input;
    for (const auto& [name, d] : t.defaults) {
        auto& v = input[name];
        v += d[0] * (1.0f - weight) + d[1] * weight;
        if (std::abs(v) <= 1e-6f) input.erase(name);
    }
    return input;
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
        const auto it = ube.sliders.find(name);  // `ube` may be the torso alone, the first part of the table's body
        if (it == ube.sliders.end()) continue;
        for (const auto& [v, d] : it->second)
            if (v < diff.size()) diff[v] += d * total;
    }
    for (const auto& [name, value] : input) {
        const auto it = t.transferred.find(name);
        if (it == t.transferred.end()) continue;
        for (const auto& [v, d] : it->second)
            if (v < diff.size()) diff[v] -= d * value;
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

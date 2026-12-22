#include "FitMeasure.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <exception>
#include <mutex>
#include <optional>
#include <random>
#include <thread>
#include <tuple>

namespace ubeconv {

void ParallelFor(std::size_t n, const std::function<void(std::size_t)>& f) {
    thread_local bool inside = false;
    const auto cores = std::max(1u, std::thread::hardware_concurrency());
    const auto threads = std::min<std::size_t>(n, std::max(1u, cores * 3 / 4));  // the PC stays usable
    if (inside || threads <= 1) {
        for (std::size_t i = 0; i < n; ++i) f(i);
        return;
    }
    std::atomic<std::size_t> next = 0;
    std::exception_ptr error;
    std::mutex lock;
    const auto work = [&] {
        inside = true;
        try {
            for (std::size_t i; (i = next++) < n;) f(i);
        } catch (...) {
            next = n;
            const std::lock_guard g(lock);
            if (!error) error = std::current_exception();
        }
    };
    {
        std::vector<std::jthread> pool;
        for (std::size_t t = 0; t < threads; ++t) pool.emplace_back(work);
    }
    if (error) std::rethrow_exception(error);
}

namespace {
    Vector3 FaceNormal(const std::vector<Vector3>& v, const nifly::Triangle& t) {
        const auto n = (v[t.p2] - v[t.p1]).cross(v[t.p3] - v[t.p1]);
        const float l = n.length();
        return l > 1e-9f ? n / l : Vector3();
    }

    // Vertices at the same place (UV seams split them) share an id.
    std::vector<int> Welded(const std::vector<Vector3>& verts) {
        std::map<std::tuple<long, long, long>, int> ids;
        std::vector<int> out;
        out.reserve(verts.size());
        for (const auto& v : verts)
            out.push_back(ids.try_emplace({std::lround(v.x * 500), std::lround(v.y * 500), std::lround(v.z * 500)},
                                          static_cast<int>(ids.size())).first->second);
        return out;
    }

    // Which side of a shape a point lies on, by the shape's own winding (HeadSurface guesses the outside from the
    // volume, which flips when an open sheet moves through the origin).
    class Sides {
    public:
        explicit Sides(const FitMesh& m) : mesh_(m), surface_(m.verts, m.tris), normals_(m.verts.size()) {
            for (const auto& t : m.tris) {
                const auto n = (m.verts[t.p2] - m.verts[t.p1]).cross(m.verts[t.p3] - m.verts[t.p1]);
                for (const auto i : {t.p1, t.p2, t.p3}) normals_[i] += n;
            }
        }
        // Signed distance; nullopt beside the shape's border, where there is no side.
        std::optional<float> Of(const Vector3& p) const {
            const auto b = surface_.Bind(p, 1e6f, 2e6f);
            const auto& t = mesh_.tris[b.tri];
            const auto& v = mesh_.verts;
            const auto d = p - (v[t.p1] * b.w[0] + v[t.p2] * b.w[1] + v[t.p3] * b.w[2]);
            const auto n = normals_[t.p1] * b.w[0] + normals_[t.p2] * b.w[1] + normals_[t.p3] * b.w[2];
            const float l = n.length(), dist = d.length();
            if (l < 1e-9f) return std::nullopt;
            const float h = d.dot(n) / l;
            if (std::abs(h) < 0.5f * dist) return std::nullopt;
            return h < 0.0f ? -dist : dist;
        }

    private:
        const FitMesh& mesh_;
        HeadSurface surface_;
        std::vector<Vector3> normals_;
    };
}  // namespace

std::vector<bool> SkinThrough(const FitMesh& armor, const HeadSurface& skin) {
    std::vector<char> through(armor.tris.size(), 0);
    ParallelFor(armor.tris.size(), [&](std::size_t f) {
        std::mt19937 gen(static_cast<std::uint32_t>(f) * 7919u + 1u);
        const auto next = [&] { return static_cast<float>(gen()) / 4294967296.0f; };
        const auto& t = armor.tris[f];
        for (int i = 0; i < 12 && !through[f]; ++i) {
            float u = next(), v = next();
            if (u + v > 1.0f) u = 1.0f - u, v = 1.0f - v;
            // NaN at an open edge of the skin: no answer, not through.
            if (skin.Height(armor.verts[t.p1] * (1.0f - u - v) + armor.verts[t.p2] * u + armor.verts[t.p3] * v) < -kFitThrough)
                through[f] = 1;
        }
    });
    return {through.begin(), through.end()};
}

EdgeScore MeasureEdges(const FitMesh& from, const FitMesh& to) {
    EdgeScore s;
    const auto id = Welded(from.verts);
    struct Edge {
        std::vector<std::size_t> faces;
        std::uint16_t a, b;
    };
    std::map<std::pair<int, int>, Edge> edges;
    for (std::size_t f = 0; f < from.tris.size(); ++f) {
        const auto& t = from.tris[f];
        for (const auto& [a, b] : {std::pair{t.p1, t.p2}, std::pair{t.p2, t.p3}, std::pair{t.p3, t.p1}}) {
            if (id[a] == id[b]) continue;
            auto& e = edges[std::minmax(id[a], id[b])];
            if (e.faces.empty()) e.a = a, e.b = b;
            e.faces.push_back(f);
        }
    }
    const auto angle = [](const FitMesh& m, const Edge& e) {
        const auto n = FaceNormal(m.verts, m.tris[e.faces[0]]), o = FaceNormal(m.verts, m.tris[e.faces[1]]);
        return std::acos(std::clamp(n.dot(o), -1.0f, 1.0f)) * 57.29578f;
    };
    for (const auto& [ids, e] : edges) {
        const float was = from.verts[e.a].DistanceTo(from.verts[e.b]);
        if (was >= 0.05f) {
            const float change = std::abs(to.verts[e.a].DistanceTo(to.verts[e.b]) / was - 1.0f);
            s.maxStretch = std::max(s.maxStretch, change);
            s.stretched += change > kFitStretched;
        }
        if (e.faces.size() == 2 && angle(to, e) - angle(from, e) > kFitCreaseDegrees) ++s.creases;
    }
    return s;
}

int SwappedPoints(const std::vector<FitMesh>& from, const std::vector<FitMesh>& to) {
    int swapped = 0;
    for (std::size_t q = 0; q < from.size(); ++q) {
        if (from[q].tris.empty()) continue;
        const Sides was(from[q]), is(to[q]);
        for (std::size_t p = 0; p < from.size(); ++p) {
            if (p == q) continue;
            std::atomic<int> here = 0;
            ParallelFor(from[p].verts.size(), [&](std::size_t i) {
                const auto a = was.Of(from[p].verts[i]);
                if (!a || std::abs(*a) < kFitLayerTie || std::abs(*a) > kFitLayerNear) return;
                const auto b = is.Of(to[p].verts[i]);
                if (b && *a * *b < 0.0f && std::abs(*b) > kFitLayerTie) ++here;
            });
            swapped += here;
        }
    }
    return swapped;
}

FitScore Worse(const FitScore& a, const FitScore& b) {
    FitScore w = a;
    for (const auto& [state, n] : b.newSkin) w.newSkin[state] = std::max(w.newSkin[state], n);
    for (int i = 0; i < 2; ++i) {
        w.stretched[i] = std::max(a.stretched[i], b.stretched[i]);
        w.creases[i] = std::max(a.creases[i], b.creases[i]);
        w.maxStretch[i] = std::max(a.maxStretch[i], b.maxStretch[i]);
    }
    w.swapped = std::max(a.swapped, b.swapped);
    w.standOff = std::max(a.standOff, b.standOff);
    return w;
}

bool FieldWins(const FitScore& fast, const FitScore& field, std::string& why) {
    constexpr float kSame = 1e-4f;  // rounding, not a difference
    bool gain = false;
    why.clear();
    const auto check = [&](const std::string& name, float was, float is, float allowed) {
        gain |= is < was - kSame;
        if (!why.empty() || is <= was + allowed + kSame) return;
        char text[96];
        std::snprintf(text, sizeof text, ": %.4g -> %.4g", was, is);
        why = name + text;
    };
    for (const auto& [state, n] : field.newSkin) {
        const auto it = fast.newSkin.find(state);
        check("new skin " + state, it == fast.newSkin.end() ? 0.0f : static_cast<float>(it->second), static_cast<float>(n), 0.0f);
    }
    const char* when[]{" at rest", " with preset"};
    for (int i = 0; i < 2; ++i) {
        check(std::string("stretched edges") + when[i], static_cast<float>(fast.stretched[i]), static_cast<float>(field.stretched[i]), 0.0f);
        check(std::string("largest stretch") + when[i], fast.maxStretch[i], field.maxStretch[i], 0.0f);
        check(std::string("creases") + when[i], static_cast<float>(fast.creases[i]), static_cast<float>(field.creases[i]), 2.0f);
    }
    check("layer points swapped", static_cast<float>(fast.swapped), static_cast<float>(field.swapped), 0.0f);
    check("points standing off (%)", fast.standOff, field.standOff, 0.5f);
    if (why.empty() && !gain) why = "no gain";
    return why.empty();
}

}  // namespace ubeconv

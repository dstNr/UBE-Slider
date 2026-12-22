#include "Field.h"

#include "Parallel.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <numeric>
#include <set>
#include <stdexcept>
#include <tuple>

namespace ubeconv {

namespace {
    Vector3 Unit(const Vector3& v) {
        const float l = v.length();
        return l > 1e-9f ? v / l : Vector3();
    }
}  // namespace

SkinField::SkinField(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris) : verts_(verts.size()) {
    float volume = 0.0f;
    for (const auto& t : tris) {
        const auto &a = verts.at(t.p1), &b = verts.at(t.p2), &c = verts.at(t.p3);
        volume += a.dot(b.cross(c));
        const auto cross = (b - a).cross(c - a);
        const float area = cross.length() * 0.5f;
        if (area < 1e-8f) continue;
        const float longest = std::max({a.DistanceTo(b), b.DistanceTo(c), c.DistanceTo(a)});
        const int m = std::clamp(static_cast<int>(std::ceil(longest / kFieldPiece)), 1, 6);
        const auto add = [&](float u, float v) {
            const float w = 1.0f - u - v;
            const auto p = a * w + b * u + c * v;
            from_.push_back({{t.p1, t.p2, t.p3}, {w, u, v}});
            x_.push_back(p.x), y_.push_back(p.y), z_.push_back(p.z);
            area_.push_back(area / static_cast<float>(m * m));
            normal_.push_back(cross / (2.0f * area));
        };
        // The centers of the m * m equal pieces of the triangle.
        for (int i = 0; i < m; ++i)
            for (int j = 0; i + j < m; ++j) {
                add((static_cast<float>(i) + 1 / 3.0f) / m, (static_cast<float>(j) + 1 / 3.0f) / m);
                if (i + j < m - 1) add((static_cast<float>(i) + 2 / 3.0f) / m, (static_cast<float>(j) + 2 / 3.0f) / m);
            }
    }
    if (from_.empty()) throw std::invalid_argument("SkinField: no triangles");
    if (volume < 0.0f)  // like HeadSurface
        for (auto& n : normal_) n *= -1.0f;
}

void SkinField::Weigh(const Vector3& p, float eps, std::vector<float>& w) const {
    w.resize(x_.size());
    const float e = eps * eps;
    for (std::size_t i = 0; i < x_.size(); ++i) {
        const float dx = x_[i] - p.x, dy = y_[i] - p.y, dz = z_[i] - p.z;
        const float q = dx * dx + dy * dy + dz * dz + e;
        w[i] = area_[i] / (q * q);
    }
}

std::vector<PointIndex::Hit> SkinField::At(const Vector3& p, float eps) const {
    thread_local std::vector<float> w, vert;
    Weigh(p, eps, w);
    vert.assign(verts_, 0.0f);
    for (std::size_t i = 0; i < w.size(); ++i)
        for (int k = 0; k < 3; ++k) vert[from_[i].verts[k]] += w[i] * from_[i].part[k];
    const float least = *std::ranges::max_element(vert) * 1e-4f;
    std::vector<PointIndex::Hit> hits;
    double sum = 0.0;
    for (std::uint32_t i = 0; i < verts_; ++i)
        if (vert[i] > least) hits.push_back({i, vert[i]}), sum += vert[i];
    for (auto& h : hits) h.weight = static_cast<float>(h.weight / sum);
    return hits;
}

Vector3 SkinField::Outward(const Vector3& p, float eps) const {
    thread_local std::vector<float> w;
    Weigh(p, eps, w);
    Vector3 n;
    for (std::size_t i = 0; i < w.size(); ++i) n += normal_[i] * w[i];
    return Unit(n);
}

float WantedHeight(float h) {
    const float shown = (h + std::sqrt(h * h + 4.0f * kFieldGap * kFieldGap)) / 2.0f;
    const float t = std::clamp((h + kFieldHidden) / (kFieldHidden - kFieldShown), 0.0f, 1.0f);
    return h + (shown - h) * t;
}

std::vector<std::vector<std::uint32_t>> RigidPieces(const FieldShape& shape) {
    const auto id = Welded(shape.from);
    std::vector<int> root(id.size());
    std::iota(root.begin(), root.end(), 0);
    const auto find = [&](int i) {
        while (root[i] != i) i = root[i] = root[root[i]];
        return i;
    };
    std::vector<bool> used(id.size(), false);
    for (const auto& t : shape.tris) {
        root[find(id[t.p1])] = find(id[t.p2]);
        root[find(id[t.p2])] = find(id[t.p3]);
        for (const auto i : {t.p1, t.p2, t.p3}) used[id[i]] = true;
    }
    std::map<int, std::vector<std::uint32_t>> pieces;
    for (std::uint32_t i = 0; i < id.size(); ++i)
        if (used[id[i]]) pieces[find(id[i])].push_back(i);
    std::vector<std::vector<std::uint32_t>> out;
    for (auto& [r, points] : pieces) {
        Vector3 lo = shape.from[points.front()], hi = lo;
        for (const auto i : points)
            for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], shape.from[i][k]), hi[k] = std::max(hi[k], shape.from[i][k]);
        if (lo.DistanceTo(hi) < kFieldRigidSize) out.push_back(std::move(points));
    }
    return out;
}

namespace {
    // The rotation that turns the centered points `a` best onto `b` (Horn: the largest eigenvector of a symmetric 4x4
    // matrix as quaternion, by Jacobi rotations). Always a rotation, also for flat, straight or single-point pieces.
    nifly::Matrix3 BestTurn(const std::vector<Vector3>& a, const std::vector<Vector3>& b) {
        double s[3][3]{};
        for (std::size_t i = 0; i < a.size(); ++i)
            for (int r = 0; r < 3; ++r)
                for (int c = 0; c < 3; ++c) s[r][c] += static_cast<double>(a[i][r]) * b[i][c];
        double m[4][4]{{s[0][0] + s[1][1] + s[2][2], s[1][2] - s[2][1], s[2][0] - s[0][2], s[0][1] - s[1][0]},
                       {0, s[0][0] - s[1][1] - s[2][2], s[0][1] + s[1][0], s[2][0] + s[0][2]},
                       {0, 0, -s[0][0] + s[1][1] - s[2][2], s[1][2] + s[2][1]},
                       {0, 0, 0, -s[0][0] - s[1][1] + s[2][2]}};
        for (int r = 0; r < 4; ++r)
            for (int c = 0; c < r; ++c) m[r][c] = m[c][r];
        double e[4][4]{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};  // columns: eigenvectors
        for (int sweep = 0; sweep < 20; ++sweep)
            for (int p = 0; p < 4; ++p)
                for (int q = p + 1; q < 4; ++q) {
                    if (std::abs(m[p][q]) < 1e-12 * (std::abs(m[p][p]) + std::abs(m[q][q])) + 1e-30) continue;
                    const double t0 = (m[q][q] - m[p][p]) / (2 * m[p][q]);
                    const double t = (t0 >= 0 ? 1.0 : -1.0) / (std::abs(t0) + std::sqrt(t0 * t0 + 1));
                    const double c = 1 / std::sqrt(t * t + 1), d = t * c;
                    for (int k = 0; k < 4; ++k) {
                        const double x = m[k][p], y = m[k][q];
                        m[k][p] = c * x - d * y, m[k][q] = d * x + c * y;
                    }
                    for (int k = 0; k < 4; ++k) {
                        const double x = m[p][k], y = m[q][k];
                        m[p][k] = c * x - d * y, m[q][k] = d * x + c * y;
                    }
                    for (int k = 0; k < 4; ++k) {
                        const double x = e[k][p], y = e[k][q];
                        e[k][p] = c * x - d * y, e[k][q] = d * x + c * y;
                    }
                }
        int best = 0;
        for (int k = 1; k < 4; ++k)
            if (m[k][k] > m[best][best]) best = k;
        const double w = e[0][best], x = e[1][best], y = e[2][best], z = e[3][best];
        const auto f = [](double v) { return static_cast<float>(v); };
        return nifly::Matrix3(f(1 - 2 * (y * y + z * z)), f(2 * (x * y - w * z)), f(2 * (x * z + w * y)),
                              f(2 * (x * y + w * z)), f(1 - 2 * (x * x + z * z)), f(2 * (y * z - w * x)),
                              f(2 * (x * z - w * y)), f(2 * (y * z + w * x)), f(1 - 2 * (x * x + y * y)));
    }

    Vector3 Mean(const std::vector<Vector3>& v) {
        Vector3 m;
        for (const auto& p : v) m += p;
        return m / static_cast<float>(v.size());
    }

    // Pushes at some places, spread softly over the points [first, last): the Gaussian mean of those around, times the
    // largest weight, so one push fades with the distance and many do not add up.
    struct Pushes {
        std::vector<Vector3> at, by;
        void Spread(std::vector<Vector3>& points, std::size_t first, std::size_t last) const {
            if (at.empty()) return;
            const PointIndex index(at);
            ParallelFor(last - first, [&](std::size_t j) {
                auto& p = points[first + j];
                float sum = 0.0f, most = 0.0f;
                Vector3 move;
                for (const auto i : index.Nearest(p, std::min<std::size_t>(48, at.size()))) {
                    const float d = p.DistanceTo(at[i]);
                    if (d > 3 * kFieldSpread) break;
                    const float g = std::exp(-d * d / (2 * kFieldSpread * kFieldSpread));
                    sum += g, most = std::max(most, g), move += by[i] * g;
                }
                if (sum > 0.0f) p += move * (most / sum);
            });
        }
    };
}  // namespace

void Rigidify(const std::vector<Vector3>& from, std::vector<Vector3>& to, const std::vector<std::vector<std::uint32_t>>& pieces) {
    ParallelFor(pieces.size(), [&](std::size_t k) {
        std::vector<Vector3> a, b;
        for (const auto i : pieces[k]) a.push_back(from[i]), b.push_back(to[i]);
        const auto ma = Mean(a), mb = Mean(b);
        for (auto& v : a) v -= ma;
        for (auto& v : b) v -= mb;
        const auto turn = BestTurn(a, b);
        for (std::size_t j = 0; j < a.size(); ++j) to[pieces[k][j]] = turn * a[j] + mb;
    });
}

FieldGuard::FieldGuard(const std::vector<FieldShape>& shapes, const HeadSurface& skin3ba) {
    std::vector<Spot> spots;
    for (const auto& s : shapes) {
        const auto first = static_cast<std::uint32_t>(from_.size());
        start_.push_back(first);
        from_.insert(from_.end(), s.from.begin(), s.from.end());
        for (auto& piece : RigidPieces(s)) {
            for (auto& i : piece) i += first;
            rigid_.push_back(std::move(piece));
        }
        if (!s.shown) continue;
        std::set<std::uint32_t> corners;
        std::set<std::tuple<std::uint32_t, std::uint32_t, int>> edges;  // places on edges, once per edge
        for (const auto& t : s.tris) {
            const std::array<std::uint32_t, 3> p{t.p1 + first, t.p2 + first, t.p3 + first};
            const auto &a = from_[p[0]], &b = from_[p[1]], &c = from_[p[2]];
            // Every half unit along the edges and inside, at least the corners, the edge middles and the center.
            const int m = std::clamp(static_cast<int>(std::ceil(std::max({a.DistanceTo(b), b.DistanceTo(c), c.DistanceTo(a)}) / 0.5f)), 2, 6);
            for (int i = 0; i <= m; ++i)
                for (int j = 0; i + j <= m; ++j) {
                    const std::array<int, 3> n{m - i - j, i, j};
                    const auto zeros = std::ranges::count(n, 0);
                    if (zeros == 2 && !corners.insert(p[std::ranges::find(n, m) - n.begin()]).second) continue;
                    if (zeros == 1) {
                        const int x = n[0] ? 0 : 1, y = n[2] ? 2 : 1;
                        const auto key = p[x] < p[y] ? std::tuple{p[x], p[y], n[x]} : std::tuple{p[y], p[x], n[y]};
                        if (!edges.insert(key).second) continue;
                    }
                    spots.push_back({p, {static_cast<float>(n[0]) / m, static_cast<float>(n[1]) / m, static_cast<float>(n[2]) / m}});
                }
            if (m == 2) spots.push_back({p, {1 / 3.0f, 1 / 3.0f, 1 / 3.0f}});
        }
    }
    start_.push_back(from_.size());

    heights_.resize(from_.size());
    ParallelFor(from_.size(), [&](std::size_t i) { heights_[i] = skin3ba.Height(from_[i]); });
    // Skin that shows through the original there may do so again.
    std::vector<char> keep(spots.size(), 0);
    ParallelFor(spots.size(), [&](std::size_t i) {
        const float h = skin3ba.Height(At(spots[i], from_));
        keep[i] = h > -kFieldShown;  // false for NaN
    });
    for (std::size_t i = 0; i < spots.size(); ++i)
        if (keep[i]) spots_.push_back(spots[i]);

    for (std::size_t q = 0; q < shapes.size(); ++q) {
        if (!shapes[q].shown || shapes[q].tris.empty()) continue;
        const LayerSide layer(shapes[q].from, shapes[q].tris);
        for (std::size_t p = 0; p < shapes.size(); ++p) {
            if (p == q || !shapes[p].shown || shapes[p].tris.empty()) continue;
            std::vector<std::optional<Contact>> found(shapes[p].from.size());
            ParallelFor(found.size(), [&](std::size_t i) {
                HeadBinding at;
                const auto d = layer.Of(shapes[p].from[i], &at);
                if (!d || std::abs(*d) < kFitLayerTie || std::abs(*d) > kFitLayerNear) return;
                const auto& t = shapes[q].tris[at.tri];
                const auto first = static_cast<std::uint32_t>(start_[q]);
                const Spot spot{{t.p1 + first, t.p2 + first, t.p3 + first}, at.w};
                const float mine = heights_[start_[p] + i], other = skin3ba.Height(At(spot, from_));
                if (std::isnan(mine) || std::isnan(other)) return;
                if (std::abs(mine - other) < 0.5f * std::abs(*d)) return;  // side by side, not one over the other
                found[i] = Contact{static_cast<std::uint32_t>(start_[p] + i), spot, *d < 0 ? -1.0f : 1.0f, mine >= other, mine >= other ? p : q};
            });
            for (const auto& c : found)
                if (c) contacts_.push_back(*c);
        }
    }
    // Where two shapes run through each other in the original, each is the outer one in places and both would climb
    // over the other round by round. There is no order to keep there.
    std::map<std::pair<std::size_t, std::size_t>, std::vector<std::size_t>> pairs;  // outer shape, inner shape -> contacts
    const auto shapeOf = [&](std::uint32_t point) {
        return static_cast<std::size_t>(std::ranges::upper_bound(start_, point) - start_.begin()) - 1;
    };
    for (std::size_t i = 0; i < contacts_.size(); ++i) {
        const auto& c = contacts_[i];
        const auto p = shapeOf(c.point), q = shapeOf(c.spot.points[0]);
        pairs[{c.shape, c.shape == p ? q : p}].push_back(i);
    }
    std::vector<char> contested(contacts_.size(), 0);
    for (const auto& [order, mine] : pairs) {
        const auto other = pairs.find({order.second, order.first});
        if (other == pairs.end()) continue;
        std::vector<Vector3> places;
        for (const auto i : other->second) places.push_back(from_[contacts_[i].point]);
        const PointIndex index(std::move(places));
        for (const auto i : mine) contested[i] = index.NearestDistance(from_[contacts_[i].point]) < kFieldSpread;
    }
    std::size_t at = 0;
    std::erase_if(contacts_, [&](const Contact&) { return contested[at++] != 0; });
}

void FieldGuard::KeepRigid(std::vector<Vector3>& points) const { Rigidify(from_, points, rigid_); }

std::vector<Vector3> FieldGuard::PushOut(const std::vector<Vector3>& points, const HeadSurface& skin, const std::vector<Vector3>& outward,
                                         const std::vector<bool>& gone, int rounds, bool layers) const {
    auto now = points;
    const auto isGone = [&](const Vector3& p) {
        if (gone.empty()) return false;
        const auto at = skin.Bind(p, 1.0f, 2.0f);
        const auto& t = skin.Triangles()[at.tri];
        const auto most = std::ranges::max_element(at.w) - at.w.begin();
        return static_cast<bool>(gone[most == 0 ? t.p1 : most == 1 ? t.p2 : t.p3]);
    };
    for (int round = 0; round < rounds; ++round) {
        std::mutex lock;
        std::vector<std::pair<std::size_t, Vector3>> low;  // spot, push
        ParallelFor(spots_.size(), [&](std::size_t i) {
            const auto p = At(spots_[i], now);
            const float h = skin.Height(p);
            // Deeper than this the closest skin is the other side of the body.
            if (!(h < kFieldLimit && h > -2.5f) || isGone(p)) return;
            const auto push = Unit(At(spots_[i], outward)) * (kFieldTarget - h);
            const std::lock_guard g(lock);
            low.emplace_back(i, push);
        });
        std::ranges::sort(low, {}, &std::pair<std::size_t, Vector3>::first);  // the same result whatever the threads did
        Pushes skinPushes;
        for (const auto& [i, push] : low) skinPushes.at.push_back(At(spots_[i], now)), skinPushes.by.push_back(push);
        skinPushes.Spread(now, 0, now.size());

        bool crossed = false;
        if (layers) {
            std::vector<Pushes> byShape(start_.size() - 1);
            for (const auto& c : contacts_) {
                const auto &a = now[c.spot.points[0]], &b = now[c.spot.points[1]], &d = now[c.spot.points[2]];
                const auto n = Unit((b - a).cross(d - a));
                const auto foot = At(c.spot, now);
                const float h = c.side * (now[c.point] - foot).dot(n);
                if (h >= kFitLayerTie || h < -2.0f) continue;
                const auto out = Unit(c.pointOuter ? outward[c.point] : At(c.spot, outward));
                // How much a move outward of the outer one parts them; sideways it would not help.
                const float gain = (c.pointOuter ? c.side : -c.side) * out.dot(n);
                if (gain < 0.3f) continue;
                byShape[c.shape].at.push_back(c.pointOuter ? now[c.point] : foot);
                byShape[c.shape].by.push_back(out * ((kFitLayerTie + 0.01f - h) / gain));
                crossed = true;
            }
            for (std::size_t s = 0; s < byShape.size(); ++s) byShape[s].Spread(now, start_[s], start_[s + 1]);
        }
        if (low.empty() && !crossed) break;
        KeepRigid(now);
    }
    for (std::size_t i = 0; i < now.size(); ++i) now[i] -= points[i];
    return now;
}

namespace {
    // The triangles of a.ube (torso, hands, feet in a row).
    std::vector<nifly::Triangle> UbeTriangles(const Assets& a) {
        std::vector<nifly::Triangle> tris;
        std::size_t first = 0;
        for (const auto* part : {&a.torso, &a.hands, &a.feet}) {
            if (first + part->base.size() > 0xFFFF) throw std::runtime_error("the UBE body has too many vertices");
            for (const auto& t : part->tris)
                tris.emplace_back(static_cast<std::uint16_t>(t.p1 + first), static_cast<std::uint16_t>(t.p2 + first),
                                  static_cast<std::uint16_t>(t.p3 + first));
            first += part->base.size();
        }
        return tris;
    }

    // Per point the move of the skin around it.
    void GoAlong(std::vector<Vector3>& points, const SkinField& field, const std::vector<Vector3>& moves) {
        ParallelFor(points.size(), [&](std::size_t i) {
            Vector3 d;
            for (const auto& h : field.At(points[i], kFieldEps)) d += moves[h.index] * h.weight;
            points[i] += d;
        });
    }

    std::vector<Vector3> OutwardAt(const std::vector<Vector3>& points, const SkinField& field, float eps) {
        std::vector<Vector3> out(points.size());
        ParallelFor(points.size(), [&](std::size_t i) { out[i] = field.Outward(points[i], eps); });
        return out;
    }

    // Brings the points back to the heights they had over 3BA's skin, as a soft field over all shapes.
    void RestoreHeights(std::vector<Vector3>& points, const FieldGuard& guard, const SkinField& field, const HeadSurface& skin,
                        const std::vector<bool>& gone) {
        for (const float radius : {1.0f, 1.0f, 0.6f, 0.6f}) {
            std::vector<Vector3> want(points.size());
            std::vector<float> weight(points.size(), 0.0f);
            ParallelFor(points.size(), [&](std::size_t i) {
                const float was = guard.Heights()[i];
                const float w = std::clamp((kFieldHeightNone - std::abs(was)) / (kFieldHeightNone - kFieldHeightFull), 0.0f, 1.0f);
                const float is = skin.Height(points[i]);
                if (!(w > 0.0f) || std::isnan(is)) return;
                if (!gone.empty()) {
                    const auto& t = skin.Triangles()[skin.Bind(points[i], 1.0f, 2.0f).tri];
                    if (gone[t.p1] && gone[t.p2] && gone[t.p3]) return;
                }
                weight[i] = w;
                want[i] = field.Outward(points[i], kFieldEps) * std::clamp(WantedHeight(was) - is, -1.0f, 1.0f);
            });
            const PointIndex index(points);
            auto moved = points;
            ParallelFor(points.size(), [&](std::size_t i) {
                float sum = 1e-6f;
                Vector3 d;
                for (const auto j : index.Nearest(points[i], std::min<std::size_t>(96, points.size()))) {
                    const float r = points[i].DistanceTo(points[j]);
                    if (r > 3 * radius) break;
                    const float g = std::exp(-r * r / (2 * radius * radius));
                    sum += g, d += want[j] * (g * weight[j]);
                }
                moved[i] += d / sum;
            });
            points = std::move(moved);
            guard.KeepRigid(points);
        }
    }
}  // namespace

FieldFit FitShapes(const Assets& a, const std::vector<FieldShape>& shapes, const std::array<std::vector<Vector3>, 2>& skins,
                   const FieldOptions& opt) {
    const auto tris = UbeTriangles(a);
    const HeadSurface skin3ba(a.ref.base, a.ref.tris);
    const FieldGuard guard(shapes, skin3ba);

    // From 3BA's skin to UBE's.
    std::vector<Vector3> along;
    for (const auto& s : shapes) along.insert(along.end(), s.from.begin(), s.from.end());
    std::vector<Vector3> moves(a.ref.base.size());
    for (const auto& [i, d] : a.ref.sliders.at(a.refSlider))
        if (i < moves.size()) moves[i] = d * a.refSign;
    GoAlong(along, SkinField(a.ref.base, a.ref.tris), moves);
    const SkinField ube(a.ube.base, tris);

    FieldFit fit;
    for (const auto& s : shapes) fit.names.push_back(s.name);
    for (std::size_t variant = 0; variant < 2; ++variant) {
        const auto& base = skins[variant];
        auto points = along;
        // ... and to the body the user built.
        std::vector<Vector3> built(base.size());
        for (std::size_t i = 0; i < base.size(); ++i) built[i] = base[i] - a.ube.base[i];
        GoAlong(points, ube, built);
        guard.KeepRigid(points);
        const HeadSurface skin(base, tris);
        const SkinField field(base, tris);
        RestoreHeights(points, guard, field, skin, opt.gone);
        const auto push = guard.PushOut(points, skin, OutwardAt(points, field, 0.7f), opt.gone, kFieldRestRounds, true);
        std::size_t at = 0;
        for (const auto& s : shapes) {
            auto& out = fit.verts[variant].emplace_back(s.from.size());
            for (auto& v : out) v = points[at] + push[at], ++at;
        }
    }
    return fit;
}

FieldFit FitField(const Assets& a, const std::filesystem::path& inNif, const FieldOptions& opt) {
    nifly::NifFile nif;
    if (nif.Load(inNif) != 0) throw std::runtime_error("cannot load " + PathText(inNif));
    std::vector<FieldShape> shapes;
    for (auto* s : KeptArmorShapes(nif, opt.armorShapes)) {
        FieldShape f{s->name.get(), GlobalVerts(nif, s), {}};
        s->GetTriangles(f.tris);
        std::string tex;
        nif.GetTextureSlot(s, tex, 0);
        f.shown = !(s->flags & 1) && !tex.empty();
        shapes.push_back(std::move(f));
    }
    return FitShapes(a, shapes, {SkinUnder(a, opt.builtTorso[0]).base, SkinUnder(a, opt.builtTorso[1]).base}, opt);
}

}  // namespace ubeconv

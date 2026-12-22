#include "Field.h"

#include "Parallel.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <optional>
#include <set>
#include <stdexcept>
#include <tuple>
#include <unordered_map>

namespace ubeconv {

namespace {
    constexpr float kFieldFarSide = -2.5f;  // deeper than this the closest skin is the other side of the body
    constexpr float kFieldCell = 4.0f;      // SkinField's cells
    constexpr float kFieldFar = 14.0f;      // a cell with its middle farther away counts as one place
    constexpr float kFieldLeast = 1e-4f;    // vertices with less than this share of the largest weight are left out
    constexpr float kFieldStill = 0.02f;    // a slider moving skin and armor less than this needs no check

    Vector3 Unit(const Vector3& v) {
        const float l = v.length();
        return l > 1e-9f ? v / l : Vector3();
    }
}  // namespace

SkinField::SkinField(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris) : verts_(verts.size()) {
    struct Piece {
        Source from;
        Vector3 at, normal;
        float area;
    };
    std::map<std::array<int, 3>, std::vector<Piece>> pieces;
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
            std::array<int, 3> cell;
            for (int k = 0; k < 3; ++k) cell[k] = static_cast<int>(std::floor(p[k] / kFieldCell));
            pieces[cell].push_back({{{t.p1, t.p2, t.p3}, {w, u, v}}, p, cross / (2.0f * area), area / static_cast<float>(m * m)});
        };
        // The centers of the m * m equal pieces of the triangle.
        for (int i = 0; i < m; ++i)
            for (int j = 0; i + j < m; ++j) {
                add((static_cast<float>(i) + 1 / 3.0f) / m, (static_cast<float>(j) + 1 / 3.0f) / m);
                if (i + j < m - 1) add((static_cast<float>(i) + 2 / 3.0f) / m, (static_cast<float>(j) + 2 / 3.0f) / m);
            }
    }
    if (pieces.empty()) throw std::invalid_argument("SkinField: no triangles");
    const float sign = volume < 0.0f ? -1.0f : 1.0f;  // like HeadSurface
    std::vector<float> stands(verts_, 0.0f);
    for (const auto& [key, in] : pieces) {
        Cell c;
        c.first = from_.size(), c.lo = c.hi = in.front().at;
        float area = 0.0f;
        for (const auto& s : in) {
            from_.push_back(s.from);
            x_.push_back(s.at.x), y_.push_back(s.at.y), z_.push_back(s.at.z);
            area_.push_back(s.area);
            normal_.push_back(s.normal * sign);
            for (int k = 0; k < 3; ++k) {
                stands[s.from.verts[k]] += s.area * s.from.part[k];
                c.lo[k] = std::min(c.lo[k], s.at[k]), c.hi[k] = std::max(c.hi[k], s.at[k]);
            }
            c.center += s.at * s.area, c.normals += normal_.back() * s.area, area += s.area;
        }
        c.center /= area, c.last = from_.size();
        cells_.push_back(c);
    }
    for (auto& c : cells_)
        for (auto i = c.first; i < c.last; ++i)
            for (const auto v : from_[i].verts) c.most = std::max(c.most, stands[v]);
}

void SkinField::Weigh(const Vector3& p, float eps, std::size_t first, std::size_t last, std::vector<float>& w) const {
    const auto n = last - first;
    if (w.size() < n) w.resize(n);
    const float e = eps * eps;
    const float *x = x_.data() + first, *y = y_.data() + first, *z = z_.data() + first, *area = area_.data() + first;
    float* out = w.data();
    for (std::size_t i = 0; i < n; ++i) {
        const float dx = x[i] - p.x, dy = y[i] - p.y, dz = z[i] - p.z;
        const float q = dx * dx + dy * dy + dz * dz + e;
        out[i] = area[i] / (q * q);
    }
}

std::vector<PointIndex::Hit> SkinField::At(const Vector3& p, float eps) const {
    thread_local std::vector<float> w, vert, away;  // vert: all 0 between calls
    thread_local std::vector<std::uint32_t> touched;
    if (vert.size() < verts_) vert.resize(verts_, 0.0f);
    away.resize(cells_.size());
    float nearest = std::numeric_limits<float>::max();
    for (std::size_t c = 0; c < cells_.size(); ++c) {
        float d2 = 0.0f;
        for (int k = 0; k < 3; ++k) {
            const float d = std::max({cells_[c].lo[k] - p[k], p[k] - cells_[c].hi[k], 0.0f});
            d2 += d * d;
        }
        away[c] = d2, nearest = std::min(nearest, d2);
    }
    const auto add = [&](const Cell& c) {
        Weigh(p, eps, c.first, c.last, w);
        for (auto i = c.first; i < c.last; ++i)
            for (int k = 0; k < 3; ++k) {
                auto& v = vert[from_[i].verts[k]];
                if (v == 0.0f) touched.push_back(from_[i].verts[k]);
                v += w[i - c.first] * from_[i].part[k];
            }
    };
    // The closest cells give the largest weight, or almost; then only those that can still reach the least one.
    const float reach = (std::sqrt(nearest) + kFieldCell) * (std::sqrt(nearest) + kFieldCell);
    for (std::size_t c = 0; c < cells_.size(); ++c)
        if (away[c] <= reach) add(cells_[c]);
    float most = 0.0f;
    for (const auto i : touched) most = std::max(most, vert[i]);
    for (std::size_t c = 0; c < cells_.size(); ++c) {
        const float q = away[c] + eps * eps;
        if (away[c] > reach && cells_[c].most > most * kFieldLeast * q * q) add(cells_[c]);
    }
    for (const auto i : touched) most = std::max(most, vert[i]);
    std::vector<PointIndex::Hit> hits;
    double sum = 0.0;
    for (const auto i : touched) {
        if (vert[i] > most * kFieldLeast) hits.push_back({i, vert[i]}), sum += vert[i];
        vert[i] = 0.0f;
    }
    touched.clear();
    for (auto& h : hits) h.weight = static_cast<float>(h.weight / sum);
    return hits;
}

Vector3 SkinField::Outward(const Vector3& p, float eps) const {
    thread_local std::vector<float> w;
    Vector3 n;
    for (const auto& c : cells_) {
        const auto d = c.center - p;
        const float d2 = d.dot(d), q = d2 + eps * eps;
        if (d2 > kFieldFar * kFieldFar) {
            n += c.normals / (q * q);
            continue;
        }
        Weigh(p, eps, c.first, c.last, w);
        for (auto i = c.first; i < c.last; ++i) n += normal_[i] * w[i - c.first];
    }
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
    // Notices pushes that do not help (a wrong direction, something else in the way): going on would only tear the armor.
    class Patience {
    public:
        // Whether to push `i`, now at `height`, once more towards `target`.
        bool Try(std::size_t i, float height, float target) {
            const auto [it, first] = tried_.try_emplace(i, height, 0);
            auto& [last, useless] = it->second;
            if (!first && height - last < 0.1f * (target - last)) ++useless;
            last = height;
            return useless < 2;
        }

    private:
        std::unordered_map<std::size_t, std::pair<float, int>> tried_;
    };

    Vector3 Shorter(const Vector3& v, float most) {
        const float l = v.length();
        return l > most ? v * (most / l) : v;
    }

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

    constexpr std::size_t kAround = 256;  // enough for three layers of cells within three radii

    // Moves at some places, those in the same cell of a grid merged: the averages below then cover the same area
    // whatever the density of the meshes, not just the closest of many points.
    struct Merged {
        std::vector<Vector3> at, by;
        std::vector<float> weight;
        Merged(const std::vector<Vector3>& points, const std::vector<Vector3>& moves, const std::vector<float>* weights, float cell) {
            std::map<std::array<int, 3>, std::size_t> cells;
            std::vector<float> count;
            for (std::size_t i = 0; i < points.size(); ++i) {
                std::array<int, 3> key;
                for (int k = 0; k < 3; ++k) key[k] = static_cast<int>(std::floor(points[i][k] / cell));
                const auto [it, fresh] = cells.emplace(key, at.size());
                if (fresh) at.emplace_back(), by.emplace_back(), weight.push_back(0.0f), count.push_back(0.0f);
                const auto j = it->second;
                const float w = weights ? (*weights)[i] : 1.0f;
                at[j] += points[i], by[j] += moves[i] * w, weight[j] += w, count[j] += 1.0f;
            }
            for (std::size_t j = 0; j < at.size(); ++j) at[j] /= count[j], by[j] /= count[j], weight[j] /= count[j];
        }
    };

    // Pushes at some places, spread softly over the points [first, last): the Gaussian mean of those around, times the
    // largest weight, so one push fades with the distance and many do not add up.
    struct Pushes {
        std::vector<Vector3> at, by;
        void Spread(std::vector<Vector3>& points, std::size_t first, std::size_t last, float radius = kFieldSpread) const {
            if (at.empty()) return;
            std::vector<float> strong(at.size());  // the strong ones count more, else the many weak ones around hold them back
            std::ranges::transform(by, strong.begin(), [](const Vector3& v) { return static_cast<float>(v.length()); });
            const Merged merged(at, by, &strong, radius / 2);
            const PointIndex index(merged.at);
            Vector3 lo = at.front(), hi = lo;
            for (const auto& p : at)
                for (int k = 0; k < 3; ++k) lo[k] = std::min(lo[k], p[k] - 3 * radius), hi[k] = std::max(hi[k], p[k] + 3 * radius);
            ParallelFor(last - first, [&](std::size_t j) {
                auto& p = points[first + j];
                if (p.x < lo.x || p.y < lo.y || p.z < lo.z || p.x > hi.x || p.y > hi.y || p.z > hi.z) return;
                float sum = 0.0f, most = 0.0f;
                Vector3 move;
                for (const auto i : index.Nearest(p, std::min(kAround, merged.at.size()))) {
                    const float d = p.DistanceTo(merged.at[i]);
                    if (d > 3 * radius) break;
                    const float g = std::exp(-d * d / (2 * radius * radius));
                    sum += g * merged.weight[i], most = std::max(most, g), move += merged.by[i] * g;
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

FieldGuard::FieldGuard(const std::vector<FieldShape>& shapes, const HeadSurface& skin3ba, const HeadSurface* own) {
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
            const int m = std::clamp(static_cast<int>(std::ceil(std::max({a.DistanceTo(b), b.DistanceTo(c), c.DistanceTo(a)}) / 0.5f)), 2, 24);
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
        const auto p = At(spots[i], from_);
        float h = skin3ba.Height(p);
        if (const float other = own ? own->Height(p) : h; !(other <= h)) h = other;
        // Beyond the border of the original's skin (NaN) the UBE body may go on: cover it if the armor lies about there,
        // but leave a lining that runs down into the body.
        keep[i] = std::isnan(h) ? std::ranges::none_of(spots[i].points, [&](auto c) { return heights_[c] < -kFieldShown; }) : h > -kFitThrough;
        spots[i].least = std::isnan(h) ? 0.0f : std::min(h, kFieldLimit);
        spots[i].deepest = std::isnan(h) ? -kFieldShown : kFieldFarSide;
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
                found[i] = Contact{static_cast<std::uint32_t>(start_[p] + i), spot, *d < 0 ? -1.0f : 1.0f, mine >= other, mine >= other ? p : q, mine >= other ? q : p};
            });
            for (const auto& c : found)
                if (c) contacts_.push_back(*c);
        }
    }
    // Where two shapes run through each other in the original, each is the outer one in places and both would climb
    // over the other round by round.
    std::map<std::pair<std::size_t, std::size_t>, std::vector<std::size_t>> pairs;  // outer shape, inner shape -> contacts
    for (std::size_t i = 0; i < contacts_.size(); ++i) pairs[{contacts_[i].shape, contacts_[i].inner}].push_back(i);
    for (const auto& [order, mine] : pairs) {
        const auto other = pairs.find({order.second, order.first});
        if (other == pairs.end()) continue;
        std::vector<Vector3> places;
        for (const auto i : other->second) places.push_back(from_[contacts_[i].point]);
        const PointIndex index(std::move(places));
        for (const auto i : mine) contacts_[i].crossing = index.NearestDistance(from_[contacts_[i].point]) < kFieldSpread;
    }
}

void FieldGuard::KeepRigid(std::vector<Vector3>& points) const { Rigidify(from_, points, rigid_); }

bool FieldGuard::Gone(const Vector3& p, const HeadSurface& skin, const std::vector<bool>& gone) {
    if (gone.empty()) return false;
    const auto at = skin.Bind(p, 1.0f, 2.0f);
    const auto& t = skin.Triangles()[at.tri];
    const auto most = std::ranges::max_element(at.w) - at.w.begin();
    return gone[most == 0 ? t.p1 : most == 1 ? t.p2 : t.p3];
}

std::vector<std::uint32_t> FieldGuard::Under(const std::vector<Vector3>& points, const HeadSurface& skin) const {
    std::vector<std::uint32_t> under(spots_.size());
    ParallelFor(spots_.size(), [&](std::size_t i) { under[i] = skin.Bind(At(spots_[i], points), 1.0f, 2.0f).tri; });
    return under;
}

std::vector<char> FieldGuard::Touched(const std::vector<std::uint32_t>& under, const std::vector<nifly::Triangle>& tris,
                                      const SparseDiff& slider, const std::vector<Vector3>& morph) const {
    std::vector<char> out(spots_.size(), 0), skin(0x10000, 0), armor(morph.size());  // triangles have 16-bit indices
    for (const auto& [v, d] : slider)
        if (v < skin.size()) skin[v] = d.length() > kFieldStill;
    for (std::size_t i = 0; i < morph.size(); ++i) armor[i] = morph[i].length() > kFieldStill;
    for (std::size_t i = 0; i < out.size(); ++i) {
        const auto& t = tris[under[i]];
        const auto& p = spots_[i].points;
        out[i] = skin[t.p1] | skin[t.p2] | skin[t.p3] | armor[p[0]] | armor[p[1]] | armor[p[2]];
    }
    return out;
}

std::set<std::uint32_t> FieldGuard::NewlyThrough(const std::vector<Vector3>& points, const std::vector<Vector3>& before,
                                                 const HeadSurface& skin, const std::vector<bool>& gone, const std::vector<char>& only) const {
    std::set<std::uint32_t> out;
    std::mutex lock;
    ParallelFor(spots_.size(), [&](std::size_t i) {
        const auto& s = spots_[i];
        if (!only[i]) return;
        const auto p = At(s, points), was = At(s, before);
        if (p.DistanceTo(was) < 1e-4f) return;
        const float h = skin.Height(p);
        if (!(h < 0.0f && h > s.deepest) || skin.Height(was) < 0.0f || Gone(p, skin, gone)) return;
        const std::lock_guard g(lock);
        out.insert(s.points.begin(), s.points.end());
    });
    return out;
}

void FieldGuard::KeepMorphRigid(const std::vector<Vector3>& points, std::vector<Vector3>& morph) const {
    for (const auto& piece : rigid_) {
        const auto n = static_cast<float>(piece.size());
        Vector3 middle, shift;
        for (const auto i : piece) middle += points[i] / n, shift += morph[i] / n;
        // Least squares for d = shift + turn x r.
        nifly::Matrix3 m{Vector3(), Vector3(), Vector3()};
        Vector3 b;
        float size = 0.0f;
        for (const auto i : piece) {
            const auto r = points[i] - middle;
            const float l = r.dot(r);
            size += l;
            for (int x = 0; x < 3; ++x)
                for (int y = 0; y < 3; ++y) m[x][y] += (x == y ? l : 0.0f) - r[x] * r[y];
            b += r.cross(morph[i] - shift);
        }
        for (int x = 0; x < 3; ++x) m[x][x] += 1e-4f * size + 1e-9f;  // a straight piece has no turn about itself
        nifly::Matrix3 inverse;
        const auto turn = m.Invert(&inverse) ? inverse * b : Vector3();
        for (const auto i : piece) morph[i] = shift + turn.cross(points[i] - middle);
    }
}

std::vector<Vector3> FieldGuard::PushOut(const std::vector<Vector3>& points, const HeadSurface& skin, const std::vector<Vector3>& outward,
                                         const std::vector<bool>& gone, int rounds, bool layers, const std::vector<char>* only) const {
    auto now = points;
    thread_local std::vector<std::uint32_t> look;  // hundreds of thousands, for each of hundreds of sliders
    look.clear();
    std::set<std::uint32_t> pushed;
    for (std::size_t i = 0; i < spots_.size(); ++i)
        if (!only || (*only)[i]) look.push_back(static_cast<std::uint32_t>(i));
    Patience spots, contacts;
    auto seen = now;  // where the points were when their spots were last checked
    for (int round = 0; round < rounds; ++round) {
        if (round > 0) {
            // Only what moved since needs another look; most did not.
            std::vector<char> moved(now.size());
            for (std::size_t i = 0; i < now.size(); ++i) moved[i] = now[i].DistanceTo(seen[i]) > 1e-5f;
            look.clear();
            for (std::uint32_t i = 0; i < spots_.size(); ++i) {
                const auto& c = spots_[i].points;
                if ((!only || (*only)[i]) && (moved[c[0]] | moved[c[1]] | moved[c[2]] || pushed.contains(i))) look.push_back(i);
            }
            for (std::size_t i = 0; i < now.size(); ++i)
                if (moved[i]) seen[i] = now[i];
        }
        std::mutex lock;
        struct Low {
            std::uint32_t spot;
            float height;
            Vector3 push;
            bool corners;  // to be pushed at its corners
        };
        std::vector<Low> low;
        ParallelFor(look.size(), [&, at = look.data()](std::size_t k) {  // not `look`: that is another one in each thread
            const auto i = at[k];
            const auto p = At(spots_[i], now);
            const float h = skin.Height(p);
            const float target = spots_[i].least + kFieldOver;
            if (!(h < spots_[i].least && h > spots_[i].deepest) || Gone(p, skin, gone)) return;
            // On a coarse face the corners take only a part of the push (Spread): ask for more, or push them themselves.
            float arrives = 0.0f;
            for (int c = 0; c < 3; ++c) {
                const float d = p.DistanceTo(now[spots_[i].points[c]]);
                arrives += spots_[i].part[c] * std::exp(-d * d / (2 * kFieldSpread * kFieldSpread));
            }
            const auto push = Unit(At(spots_[i], outward)) * (target - h);
            const std::lock_guard g(lock);
            low.push_back(arrives < 0.3f ? Low{i, h, push, true} : Low{i, h, push / arrives, false});
        });
        std::ranges::sort(low, {}, &Low::spot);  // the same result whatever the threads did
        Pushes skinPushes;
        pushed.clear();
        std::erase_if(low, [&](const Low& l) { return !spots.Try(l.spot, l.height, spots_[l.spot].least + kFieldOver); });
        for (const auto& [i, h, push, corners] : low) {
            pushed.insert(i);
            const auto& s = spots_[i];
            if (!corners) skinPushes.at.push_back(At(s, now)), skinPushes.by.push_back(push);
            else
                for (int c = 0; c < 3; ++c)  // the smallest moves that lift the spot by the push
                    skinPushes.at.push_back(now[s.points[c]]),
                        skinPushes.by.push_back(push * (s.part[c] / (s.part[0] * s.part[0] + s.part[1] * s.part[1] + s.part[2] * s.part[2])));
        }
        skinPushes.Spread(now, 0, now.size());

        bool crossed = false;
        if (layers) {
            std::vector<Pushes> byShape(start_.size() - 1), between(start_.size() - 1);
            for (std::size_t i = 0; i < contacts_.size(); ++i) {
                const auto& c = contacts_[i];
                const auto &a = now[c.spot.points[0]], &b = now[c.spot.points[1]], &d = now[c.spot.points[2]];
                const auto n = Unit((b - a).cross(d - a));
                const auto foot = At(c.spot, now);
                const float h = c.side * (now[c.point] - foot).dot(n);
                if (h >= kFitLayerTie || h < -2.0f) continue;
                if (c.crossing) {
                    if (h < -kFitLayerNear || !contacts.Try(i, h, kFitLayerTie + 0.01f)) continue;
                    const auto half = n * (c.side * (kFitLayerTie + 0.01f - h) / 2);
                    auto &mine = between[c.pointOuter ? c.shape : c.inner], &its = between[c.pointOuter ? c.inner : c.shape];
                    mine.at.push_back(now[c.point]), mine.by.push_back(half);
                    its.at.push_back(foot), its.by.push_back(half * -1.0f);
                    crossed = true;
                    continue;
                }
                const auto out = Unit(c.pointOuter ? outward[c.point] : At(c.spot, outward));
                // How much a move outward of the outer one parts them; sideways it would not help.
                const float gain = (c.pointOuter ? c.side : -c.side) * out.dot(n);
                if (gain < 0.3f || !contacts.Try(i, h, kFitLayerTie + 0.01f)) continue;
                byShape[c.shape].at.push_back(c.pointOuter ? now[c.point] : foot);
                byShape[c.shape].by.push_back(out * ((kFitLayerTie + 0.01f - h) / gain));
                crossed = true;
            }
            for (std::size_t s = 0; s < byShape.size(); ++s) {
                byShape[s].Spread(now, start_[s], start_[s + 1]);
                between[s].Spread(now, start_[s], start_[s + 1], kFieldCrossSpread);
            }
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
            const Merged merged(points, want, &weight, radius / 2);
            const PointIndex index(merged.at);
            auto moved = points;
            ParallelFor(points.size(), [&](std::size_t i) {
                float sum = 1e-6f;
                Vector3 d;
                for (const auto j : index.Nearest(points[i], std::min(kAround, merged.at.size()))) {
                    const float r = points[i].DistanceTo(merged.at[j]);
                    if (r > 3 * radius) break;
                    const float g = std::exp(-r * r / (2 * radius * radius));
                    sum += g, d += merged.by[j] * g;
                }
                moved[i] += d / sum;
            });
            points = std::move(moved);
            guard.KeepRigid(points);
        }
    }
}  // namespace

std::vector<Vector3> GuardSlider(const FieldGuard& g, const std::vector<Vector3>& points, const std::vector<Vector3>& outward,
                                 const std::vector<std::uint32_t>& under, const std::vector<Vector3>& morph,
                                 const HeadSurface& skin, const SparseDiff& slider, const std::vector<bool>& gone) {
    const auto only = g.Touched(under, skin.Triangles(), slider, morph);
    if (std::ranges::count(only, 1) == 0) return morph;
    const auto skinAt = [&](float value) {
        auto v = skin.Points();
        for (const auto& [i, d] : slider)
            if (i < v.size()) v[i] += d * value;
        return HeadSurface(std::move(v), skin);
    };
    const auto worn = [&](const std::vector<Vector3>* push, float value) {
        auto v = points;
        for (std::size_t i = 0; i < v.size(); ++i) v[i] += (push ? morph[i] + (*push)[i] : morph[i]) * value;
        return v;
    };
    auto push = g.PushOut(worn(nullptr, 1.0f), skinAt(1.0f), outward, gone, kFieldSliderRounds, false, &only);
    if (std::ranges::all_of(push, [](const Vector3& d) { return d.length() < 1e-5f; })) return morph;
    const auto in = skinAt(-1.0f);
    const auto plain = worn(nullptr, -1.0f);
    for (int round = 0; round < 3; ++round) {
        const auto bad = g.NewlyThrough(worn(&push, -1.0f), plain, in, gone, only);
        if (bad.empty()) break;
        for (const auto i : bad) push[i] = Vector3();
    }
    for (std::size_t i = 0; i < push.size(); ++i) push[i] += morph[i];
    return push;
}

std::vector<Vector3> GuardPose(const FieldGuard& g, const std::vector<Vector3>& points, const std::vector<Vector3>& outward,
                               const std::vector<BoneWeights>& weights, const HeadSurface& skin,
                               const std::vector<BoneWeights>& skinWeights,
                               const FitPose& pose, const std::map<std::string, Vector3>& joints, const std::vector<bool>& gone) {
    const auto posed = PoseVerts(points, weights, pose, joints);
    auto out = outward;
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = Unit(posed.turn[i] * out[i]);
    auto lift = g.PushOut(posed.verts, HeadSurface(PoseVerts(skin.Points(), skinWeights, pose, joints).verts, skin), out, gone,
                          kFieldSliderRounds, false);
    for (std::size_t i = 0; i < lift.size(); ++i) {
        nifly::Matrix3 back;
        // Where opposite turns blend to almost nothing there is no way back.
        if (std::abs(posed.turn[i].Determinant()) < 0.1f || !posed.turn[i].Invert(&back)) lift[i] = Vector3();
        else lift[i] = Shorter(back * lift[i], kFieldLiftMost);
    }
    return lift;
}

FieldFit FitShapes(const Assets& a, const std::vector<FieldShape>& shapes, const std::array<std::vector<Vector3>, 2>& skins,
                   const FieldOptions& opt, const HeadSurface* own) {
    const auto tris = UbeTriangles(a);
    const HeadSurface skin3ba(a.ref.base, a.ref.tris);
    const FieldGuard guard(shapes, skin3ba, own);

    // From 3BA's skin to UBE's.
    std::vector<Vector3> along;
    for (const auto& s : shapes) along.insert(along.end(), s.from.begin(), s.from.end());
    std::vector<Vector3> moves(a.ref.base.size());
    for (const auto& [i, d] : a.ref.sliders.at(a.refSlider))
        if (i < moves.size()) moves[i] = d * a.refSign;
    GoAlong(along, SkinField(a.ref.base, a.ref.tris), moves);
    const SkinField ube(a.ube.base, tris);

    struct Variant {
        std::vector<Vector3> points, outward;
        std::vector<std::uint32_t> under;
        std::optional<HeadSurface> skin;
    };
    std::array<Variant, 2> rest;
    for (std::size_t k = 0; k < 2; ++k) {
        auto& points = rest[k].points = along;
        // ... and to the body the user built.
        std::vector<Vector3> built(skins[k].size());
        for (std::size_t i = 0; i < built.size(); ++i) built[i] = skins[k][i] - a.ube.base[i];
        GoAlong(points, ube, built);
        guard.KeepRigid(points);
        const auto& skin = rest[k].skin.emplace(skins[k], tris);
        const SkinField field(skins[k], tris);
        RestoreHeights(points, guard, field, skin, opt.gone);
        rest[k].outward = OutwardAt(points, field, 0.7f);
        const auto push = guard.PushOut(points, skin, rest[k].outward, opt.gone, kFieldRestRounds, true);
        for (std::size_t i = 0; i < points.size(); ++i) points[i] += push[i];
        rest[k].under = guard.Under(points, skin);
    }

    // The sliders at the heavy variant (one .tri serves both), each checked against both bodies.
    std::vector<std::string> names;
    std::vector<const SparseDiff*> sliders;
    for (const auto& [name, diff] : a.ube.sliders) names.push_back(name), sliders.push_back(&diff);
    std::vector<std::vector<Vector3>> morphs(names.size(), std::vector<Vector3>(along.size()));
    {
        std::vector<std::vector<std::pair<std::uint32_t, Vector3>>> at(a.ube.base.size());  // per skin vertex: slider, move
        for (std::uint32_t k = 0; k < sliders.size(); ++k)
            for (const auto& [i, d] : *sliders[k])
                if (i < at.size()) at[i].emplace_back(k, d);
        const SkinField field(skins[1], tris);
        ParallelFor(along.size(), [&](std::size_t p) {
            std::vector<Vector3> sum(names.size());  // close together: written straight to `morphs` it is five times slower
            for (const auto& h : field.At(rest[1].points[p], kFieldSliderEps))
                for (const auto& [k, d] : at[h.index]) sum[k] += d * h.weight;
            for (std::size_t k = 0; k < sum.size(); ++k) morphs[k][p] = sum[k];
        });
    }
    ParallelFor(names.size(), [&](std::size_t k) {
        auto& morph = morphs[k];
        guard.KeepMorphRigid(rest[1].points, morph);
        const auto plain = morph;
        for (std::size_t v = 0; v < 2; ++v) {
            const auto guarded = GuardSlider(guard, rest[v].points, rest[v].outward, rest[v].under, plain, *rest[v].skin, *sliders[k], opt.gone);
            for (std::size_t i = 0; i < morph.size(); ++i)
                if (guarded[i].DistanceTo(plain[i]) > morph[i].DistanceTo(plain[i])) morph[i] = guarded[i];
        }
        guard.KeepMorphRigid(rest[1].points, morph);
    });

    // The weights, from the heavy variant for both.
    FieldFit fit;
    {
        const SkinField field(a.ube.base, tris);
        const auto near = [&](const Vector3& p) {
            auto hits = field.At(p, kFieldEps);
            const float most = std::ranges::max(hits, {}, &PointIndex::Hit::weight).weight;
            std::erase_if(hits, [&](const auto& h) { return h.weight < 1e-3f * most; });  // thousands, for four bones
            return hits;
        };
        std::size_t first = 0;
        for (const auto& s : shapes) {
            auto& w = fit.weights.emplace_back(s.weights.size());
            ParallelFor(w.size(), [&](std::size_t i) {
                const auto one = BodyWeights(s.bones, {s.weights[i]}, {rest[1].points[first + i]}, a, near);
                w[i] = one.empty() ? s.weights[i] : one.front();
            });
            first += s.from.size();
        }
    }
    // What the poses move: Convert folds the breast weights itself.
    std::vector<BoneWeights> weights, skinWeights = NamedWeights(a.ube);
    for (std::size_t s = 0; s < shapes.size(); ++s) {
        auto w = fit.weights[s].empty() ? shapes[s].weights : fit.weights[s];
        w.resize(shapes[s].from.size());
        const bool target = std::ranges::find(shapes[s].bones, kBreastTarget) != shapes[s].bones.end();
        for (auto& x : w) weights.push_back(opt.foldBreasts ? FoldBreasts(x, kBreastTarget, target) : std::move(x));
    }
    if (opt.foldBreasts)
        for (auto& w : skinWeights) w = FoldBreasts(w, kBreastTarget, true);
    skinWeights.resize(a.ube.base.size());
    const auto joints = Joints(a.ube);

    // Each preset as a whole and the poses with it (without one: at rest). What still comes through lifts the rest shape.
    std::vector<const FitPreset*> states;
    for (const auto& p : opt.presets) states.push_back(&p);
    if (states.empty()) states.push_back(nullptr);
    for (std::size_t v = 0; v < 2; ++v) {
        auto& points = rest[v].points;
        const auto start = points;
        // Spread again at rest: layers that part in a pose would else be lifted one by one, through each other.
        const auto raise = [&](const std::vector<Vector3>& lift) {
            Pushes pushes;
            for (std::size_t i = 0; i < points.size(); ++i)
                if (lift[i].length() > 1e-4f) pushes.at.push_back(points[i]), pushes.by.push_back(lift[i]);
            pushes.Spread(points, 0, points.size());
            for (std::size_t i = 0; i < points.size(); ++i) points[i] = start[i] + Shorter(points[i] - start[i], kFieldLiftMost);
            guard.KeepRigid(points);
        };
        for (const auto* preset : states) {
            auto skin = skins[v];
            std::vector<Vector3> moves(points.size());
            for (std::size_t k = 0; preset && k < names.size(); ++k) {
                const auto value = preset->values.find(names[k]);
                if (value == preset->values.end()) continue;
                for (const auto& [i, d] : *sliders[k])
                    if (i < skin.size()) skin[i] += d * value->second;
                for (std::size_t i = 0; i < moves.size(); ++i) moves[i] += morphs[k][i] * value->second;
            }
            const auto worn = [&] {
                auto w = points;
                for (std::size_t i = 0; i < w.size(); ++i) w[i] += moves[i];
                return w;
            };
            const HeadSurface shaped(std::move(skin), *rest[v].skin);
            if (preset) raise(guard.PushOut(worn(), shaped, rest[v].outward, opt.gone, kFieldSliderRounds, true));
            for (const auto& pose : FitPoses())
                raise(GuardPose(guard, worn(), rest[v].outward, weights, shaped, skinWeights, pose, joints, opt.gone));
        }
        const auto push = guard.PushOut(points, *rest[v].skin, rest[v].outward, opt.gone, kFieldSliderRounds, true);
        for (std::size_t i = 0; i < points.size(); ++i) points[i] += push[i];
    }

    std::size_t first = 0;
    for (const auto& s : shapes) {
        fit.names.push_back(s.name);
        for (std::size_t v = 0; v < 2; ++v)
            fit.verts[v].emplace_back(rest[v].points.begin() + first, rest[v].points.begin() + first + s.from.size());
        auto& mine = fit.morphs.emplace_back();
        for (std::size_t k = 0; k < names.size(); ++k) {
            SparseDiff diff;
            for (std::uint32_t i = 0; i < s.from.size(); ++i)
                if (const auto& d = morphs[k][first + i]; d.length() >= kFieldMorphLeast) diff[i] = d;
            if (!diff.empty()) mine[names[k]] = std::move(diff);
        }
        first += s.from.size();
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
        if (!ReadWeights(nif, s, f.bones, f.weights)) f.bones.clear(), f.weights.clear();
        shapes.push_back(std::move(f));
    }
    // Like MeasureFit: only a file with a torso has a skin of its own.
    std::vector<Vector3> skin;
    std::vector<nifly::Triangle> skinTris;
    bool torso = false;
    for (auto* s : nif.GetShapes()) {
        const auto kind = ClassifyShape(nif, s);
        if (kind == PartKind::Armor || (s->flags & 1)) continue;
        torso |= kind == PartKind::Torso;
        const auto first = static_cast<std::uint32_t>(skin.size());
        std::vector<nifly::Triangle> t;
        s->GetTriangles(t);
        const auto v = GlobalVerts(nif, s);
        if (first + v.size() > 0xFFFF) throw std::runtime_error("the body in the file has too many vertices");
        skin.insert(skin.end(), v.begin(), v.end());
        for (const auto& x : t)
            skinTris.emplace_back(static_cast<std::uint16_t>(x.p1 + first), static_cast<std::uint16_t>(x.p2 + first), static_cast<std::uint16_t>(x.p3 + first));
    }
    std::optional<HeadSurface> own;
    if (torso) own.emplace(std::move(skin), skinTris);
    return FitShapes(a, shapes, {SkinUnder(a, opt.builtTorso[0]).base, SkinUnder(a, opt.builtTorso[1]).base}, opt, own ? &*own : nullptr);
}

}  // namespace ubeconv

#include "ubeconv.h"

#include <nanoflann.hpp>

#include <algorithm>
#include <cmath>

namespace ubeconv {

namespace {
    struct Cloud {
        std::vector<Vector3> pts;
        std::size_t kdtree_get_point_count() const { return pts.size(); }
        float kdtree_get_pt(std::size_t i, std::size_t dim) const {
            return dim == 0 ? pts[i].x : dim == 1 ? pts[i].y : pts[i].z;
        }
        template <class BBox>
        bool kdtree_get_bbox(BBox&) const { return false; }
    };
    using Tree = nanoflann::KDTreeSingleIndexAdaptor<nanoflann::L2_Simple_Adaptor<float, Cloud>, Cloud, 3, std::uint32_t>;
}  // namespace

struct PointIndex::Impl {
    Cloud cloud;
    Tree tree;
    // nanoflann builds the index in its constructor; an empty cloud is legal and simply finds nothing.
    explicit Impl(std::vector<Vector3> p) : cloud{std::move(p)}, tree(3, cloud, nanoflann::KDTreeSingleIndexAdaptorParams(10)) {}
};

PointIndex::PointIndex(std::vector<Vector3> points) : impl_(std::make_unique<Impl>(std::move(points))) {}
PointIndex::~PointIndex() = default;
PointIndex::PointIndex(PointIndex&&) noexcept = default;
PointIndex& PointIndex::operator=(PointIndex&&) noexcept = default;

const std::vector<Vector3>& PointIndex::Points() const { return impl_->cloud.pts; }

std::vector<PointIndex::Hit> PointIndex::Query(const Vector3& p, std::size_t k) const {
    k = std::min(k, impl_->cloud.pts.size());
    std::vector<Hit> hits;
    if (k == 0) return hits;
    std::vector<std::uint32_t> idx(k);
    std::vector<float> d2(k);
    const float q[3]{p.x, p.y, p.z};
    k = impl_->tree.knnSearch(q, k, idx.data(), d2.data());
    if (k == 0) return hits;
    if (d2[0] < 1e-12f) return {{idx[0], 1.0f}};
    float sum = 0.0f;
    for (std::size_t i = 0; i < k; ++i) {
        const float w = 1.0f / d2[i];
        hits.push_back({idx[i], w});
        sum += w;
    }
    for (auto& h : hits) h.weight /= sum;
    return hits;
}

float PointIndex::NearestDistance(const Vector3& p) const {
    if (impl_->cloud.pts.empty()) return INFINITY;
    std::uint32_t i = 0;
    float d2 = 0.0f;
    const float q[3]{p.x, p.y, p.z};
    if (impl_->tree.knnSearch(q, 1, &i, &d2) == 0) return INFINITY;
    return std::sqrt(d2);
}

std::vector<std::uint32_t> PointIndex::Nearest(const Vector3& p, std::size_t k) const {
    k = std::min(k, impl_->cloud.pts.size());
    std::vector<std::uint32_t> idx(k);
    std::vector<float> d2(k);
    idx.resize(Nearest(p, idx, d2));
    return idx;
}

std::size_t PointIndex::Nearest(const Vector3& p, std::span<std::uint32_t> out, std::span<float> squaredDistances) const {
    const auto k = std::min({out.size(), squaredDistances.size(), impl_->cloud.pts.size()});
    const float q[3]{p.x, p.y, p.z};
    return k == 0 ? 0 : impl_->tree.knnSearch(q, k, out.data(), squaredDistances.data());
}

Vector3 Blend(const std::vector<PointIndex::Hit>& hits, const SparseDiff& offsets) {
    Vector3 r;
    for (const auto& h : hits) {
        const auto it = offsets.find(h.index);
        if (it != offsets.end()) r += it->second * h.weight;
    }
    return r;
}

float DetectRefSign(const std::vector<Vector3>& refBase, const SparseDiff& refOffsets, const PointIndex& target) {
    double plus = 0.0, minus = 0.0;
    for (const auto& [i, d] : refOffsets) {
        if (i >= refBase.size()) continue;
        plus += target.NearestDistance(refBase[i] + d);
        minus += target.NearestDistance(refBase[i] - d);
    }
    return plus <= minus ? 1.0f : -1.0f;
}

std::vector<std::int32_t> KeepMap(std::size_t count, const std::vector<std::uint32_t>& dropped) {
    std::vector<bool> gone(count, false);
    for (auto d : dropped) {
        if (d < count) gone[d] = true;
    }
    std::vector<std::int32_t> map(count, -1);
    std::int32_t next = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (!gone[i]) map[i] = next++;
    }
    return map;
}

}  // namespace ubeconv

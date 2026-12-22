#include "FitMeasure.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <exception>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <thread>
#include <tuple>

namespace ubeconv {

void ParallelFor(std::size_t n, const std::function<void(std::size_t)>& f) {
    // Threads that could still work, one per core over all calls: loops inside loops, or many armors at once, share them.
    static std::atomic<int> idle = static_cast<int>(std::max(1u, std::thread::hardware_concurrency())) - 1;
    std::atomic<std::size_t> next = 0;
    std::exception_ptr error;
    std::mutex lock;
    const auto one = [&](std::size_t i) {
        try {
            f(i);
        } catch (...) {
            const std::lock_guard g(lock);
            if (!error) error = std::current_exception();
            next = n;
        }
    };
    {
        std::vector<std::jthread> pool;
        for (std::size_t i; (i = next++) < n;) {
            // Also in the middle of a long loop: other calls may have finished meanwhile.
            while (next < n && idle > 0) {
                if (idle.fetch_sub(1) <= 0) {
                    ++idle;
                    break;
                }
                pool.emplace_back([&] {
                    for (std::size_t k; (k = next++) < n;) one(k);
                    ++idle;
                });
            }
            one(i);
        }
    }
    if (error) std::rethrow_exception(error);
}

namespace {
    Vector3 FaceNormal(const std::vector<Vector3>& v, const nifly::Triangle& t) {
        const auto n = (v[t.p2] - v[t.p1]).cross(v[t.p3] - v[t.p1]);
        const float l = n.length();
        return l > 1e-9f ? n / l : Vector3();
    }
}  // namespace

std::vector<int> Welded(const std::vector<Vector3>& verts) {
    std::map<std::tuple<long, long, long>, int> ids;
    std::vector<int> out;
    out.reserve(verts.size());
    for (const auto& v : verts)
        out.push_back(ids.try_emplace({std::lround(v.x * 500), std::lround(v.y * 500), std::lround(v.z * 500)},
                                      static_cast<int>(ids.size())).first->second);
    return out;
}

LayerSide::LayerSide(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris)
    : surface_(verts, tris), normals_(verts.size()) {
    for (const auto& t : tris) {
        const auto n = (verts[t.p2] - verts[t.p1]).cross(verts[t.p3] - verts[t.p1]);
        for (const auto i : {t.p1, t.p2, t.p3}) normals_[i] += n;
    }
}

std::optional<float> LayerSide::Of(const Vector3& p, HeadBinding* at) const {
    const auto b = surface_.Bind(p, 1e6f, 2e6f);
    if (at) *at = b;
    const auto& t = surface_.Triangles()[b.tri];
    const auto& v = surface_.Points();
    const auto d = p - (v[t.p1] * b.w[0] + v[t.p2] * b.w[1] + v[t.p3] * b.w[2]);
    const auto n = normals_[t.p1] * b.w[0] + normals_[t.p2] * b.w[1] + normals_[t.p3] * b.w[2];
    const float l = n.length(), dist = d.length();
    if (l < 1e-9f) return std::nullopt;
    const float h = d.dot(n) / l;
    if (std::abs(h) < 0.5f * dist) return std::nullopt;
    return h < 0.0f ? -dist : dist;
}

float LayerSide::Over(const Vector3& p, const HeadBinding& at) const {
    const auto& t = surface_.Triangles()[at.tri];
    const auto& v = surface_.Points();
    auto n = normals_[t.p1] * at.w[0] + normals_[t.p2] * at.w[1] + normals_[t.p3] * at.w[2];
    n.Normalize();
    return (p - (v[t.p1] * at.w[0] + v[t.p2] * at.w[1] + v[t.p3] * at.w[2])).dot(n);
}

namespace {
    // Per face of `armor` whether `counts(point, height, outward)` holds at one of twelve points; the height is NaN at an
    // open edge of the skin.
    template <class F>
    std::vector<bool> ThroughWhere(const FitMesh& armor, const HeadSurface& skin, const F& counts) {
        std::vector<char> through(armor.tris.size(), 0);
        ParallelFor(armor.tris.size(), [&](std::size_t f) {
            std::mt19937 gen(static_cast<std::uint32_t>(f) * 7919u + 1u);
            const auto next = [&] { return static_cast<float>(gen()) / 4294967296.0f; };
            const auto& t = armor.tris[f];
            for (int i = 0; i < 12 && !through[f]; ++i) {
                float u = next(), v = next();
                if (u + v > 1.0f) u = 1.0f - u, v = 1.0f - v;
                const auto p = armor.verts[t.p1] * (1.0f - u - v) + armor.verts[t.p2] * u + armor.verts[t.p3] * v;
                Vector3 out;
                const float h = skin.Height(p, &out);
                if (counts(p, h, out)) through[f] = 1;
            }
        });
        return {through.begin(), through.end()};
    }

    // The solid faces of an armor, to find those over a place.
    class SolidFaces {
    public:
        explicit SolidFaces(const std::vector<FitMesh>& armor) {
            for (const auto& m : armor)
                for (const auto& t : m.tris) {
                    if (!m.solid) break;
                    const std::array<Vector3, 3> c{m.verts[t.p1], m.verts[t.p2], m.verts[t.p3]};
                    std::array<int, 3> lo, hi;
                    for (int k = 0; k < 3; ++k) {
                        lo[k] = Cell(std::min({c[0][k], c[1][k], c[2][k]}));
                        hi[k] = Cell(std::max({c[0][k], c[1][k], c[2][k]}));
                    }
                    for (int x = lo[0]; x <= hi[0]; ++x)
                        for (int y = lo[1]; y <= hi[1]; ++y)
                            for (int z = lo[2]; z <= hi[2]; ++z) cells_[{x, y, z}].push_back(static_cast<std::uint32_t>(faces_.size()));
                    faces_.push_back(c);
                }
        }
        // Whether a face lies within kFitCover of `from` in the direction `to` (length 1).
        bool Over(const Vector3& from, const Vector3& to) const {
            const auto end = from + to * kFitCover;
            std::array<int, 3> lo, hi;
            for (int k = 0; k < 3; ++k) lo[k] = Cell(std::min(from[k], end[k])), hi[k] = Cell(std::max(from[k], end[k]));
            for (int x = lo[0]; x <= hi[0]; ++x)
                for (int y = lo[1]; y <= hi[1]; ++y)
                    for (int z = lo[2]; z <= hi[2]; ++z)
                        if (const auto in = cells_.find({x, y, z}); in != cells_.end())
                            for (const auto f : in->second)
                                if (Hits(faces_[f], from, to)) return true;
            return false;
        }

    private:
        static int Cell(float v) { return static_cast<int>(std::floor(v / kFitCover)); }
        static bool Hits(const std::array<Vector3, 3>& c, const Vector3& from, const Vector3& to) {
            const auto a = c[1] - c[0], b = c[2] - c[0], p = to.cross(b), s = from - c[0], q = s.cross(a);
            const float det = a.dot(p);
            if (std::abs(det) < 1e-9f) return false;
            const float u = s.dot(p) / det, v = to.dot(q) / det, away = b.dot(q) / det;
            return u >= 0.0f && v >= 0.0f && u + v <= 1.0f && away > 0.0f && away < kFitCover;
        }
        std::vector<std::array<Vector3, 3>> faces_;
        std::map<std::array<int, 3>, std::vector<std::uint32_t>> cells_;
    };
}  // namespace

std::vector<bool> SkinThrough(const FitMesh& armor, const HeadSurface& skin) {
    return ThroughWhere(armor, skin, [&](const Vector3& p, float h, const Vector3& n) {
        if (!std::isnan(h)) return h < -kFitThrough && h > kFitFarSide - 0.5f;
        const auto at = skin.Bind(p, 1.0f, 2.0f);
        const auto& t = skin.Triangles()[at.tri];
        const auto& v = skin.Points();
        return (p - (v[t.p1] * at.w[0] + v[t.p2] * at.w[1] + v[t.p3] * at.w[2])).dot(n) < -kFitThrough;
    });
}

bool CutAway(const Vector3& p, const HeadSurface& skin, const std::vector<bool>& gone) {
    if (gone.empty()) return false;
    const auto at = skin.Bind(p, 1.0f, 2.0f);
    const auto& t = skin.Triangles()[at.tri];
    const auto most = std::ranges::max_element(at.w) - at.w.begin();
    return gone[most == 0 ? t.p1 : most == 1 ? t.p2 : t.p3];
}

std::vector<std::vector<bool>> SkinShows(const std::vector<FitMesh>& armor, const HeadSurface& skin, const std::vector<bool>& gone) {
    const SolidFaces cover(armor);
    std::vector<std::vector<bool>> out;
    for (const auto& m : armor)
        out.push_back(ThroughWhere(m, skin, [&](const Vector3& p, float h, const Vector3& n) {
            return h < -kFitThrough && h > kFitFarSide && !CutAway(p, skin, gone) && !cover.Over(p - n * h, n);
        }));
    return out;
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
            const float longer = std::abs(to.verts[e.a].DistanceTo(to.verts[e.b]) - was);
            if (longer >= kFitStretchSeen && longer / was > kFitStretched) ++s.stretched, s.maxStretch = std::max(s.maxStretch, longer / was);
        }
        if (e.faces.size() == 2 && angle(to, e) - angle(from, e) > kFitCreaseDegrees) ++s.creases;
    }
    return s;
}

int SwappedPoints(const std::vector<FitMesh>& from, const std::vector<FitMesh>& to) {
    int swapped = 0;
    for (std::size_t q = 0; q < from.size(); ++q) {
        if (from[q].tris.empty()) continue;
        const LayerSide was(from[q].verts, from[q].tris), is(to[q].verts, to[q].tris);
        for (std::size_t p = 0; p < from.size(); ++p) {
            if (p == q) continue;
            std::atomic<int> here = 0;
            ParallelFor(from[p].verts.size(), [&](std::size_t i) {
                HeadBinding at;
                const auto a = was.Of(from[p].verts[i], &at);
                if (!a || std::abs(*a) < kFitLayerTie || std::abs(*a) > kFitLayerNear) return;
                const auto b = is.Of(to[p].verts[i]);
                if (b && *a * *b < 0.0f && std::abs(*b) > kFitLayerTie && *a * is.Over(to[p].verts[i], at) < 0.0f) ++here;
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
    if (why.empty() && !gain) why = kNoGain;
    return why.empty();
}

const std::vector<FitPose>& FitPoses() {
    static const auto poses = [] {
        const auto leg = [](const std::string& side) {
            std::vector<std::string> b;
            for (const char* n : {"Thigh", "Calf", "RearThigh", "FrontThigh", "RearCalf", "Foot", "Toe"}) b.push_back(" " + side + " " + n);
            b.push_back(side == "L" ? "CalfLft" : "CalfRgt");
            return b;
        };
        const auto arm = [](const std::string& side) {
            std::vector<std::string> b;
            for (const char* n : {"UpperArm", "Upperarm", "Forearm", "Hand", "Finger"}) b.push_back(" " + side + " " + n);
            return b;
        };
        const std::string lThigh = "NPC L Thigh [LThg]", rThigh = "NPC R Thigh [RThg]";
        const Vector3 side(1, 0, 0), front(0, 1, 0);  // Skyrim bodies face +y, their left is -x
        // The bend is shared by the three spine joints like in the game's animations.
        std::vector<std::string> spine{"Spine2", "Clavicle", "Neck", "Head", "Breast"};
        for (const char* s : {"L", "R"}) std::ranges::copy(arm(s), std::back_inserter(spine));
        auto spine1 = spine;
        spine1.push_back("Spine1");
        auto spine0 = spine1;
        spine0.insert(spine0.end(), {"NPC Spine [", "Belly"});
        return std::vector<FitPose>{
            {"leg_left", {{leg("L"), lThigh, side, 60.0f}}, {}},
            {"leg_right", {{leg("R"), rThigh, side, 60.0f}}, {}},
            {"legs_apart", {{leg("L"), lThigh, front, 30.0f}, {leg("R"), rThigh, front, -30.0f}}, {}},
            {"bend",
             {{spine, "NPC Spine2 [Spn2]", side, -10.0f}, {spine1, "NPC Spine1 [Spn1]", side, -10.0f}, {spine0, "NPC Spine [Spn0]", side, -10.0f}},
             {}},
            {"arms", {{arm("L"), "NPC L UpperArm [LUar]", front, 80.0f}, {arm("R"), "NPC R UpperArm [RUar]", front, -80.0f}}, {}},
            {"soft", {}, {{{"Breast", "Belly"}, Vector3(0, 1, -1.5f)}, {{"Butt"}, Vector3(0, -1, -1.5f)}}},
        };
    }();
    return poses;
}

std::map<std::string, Vector3> Joints(const SliderBody& body) {
    std::map<std::string, Vector3> joints;
    for (std::size_t b = 0; b < body.bones.size(); ++b)
        joints[body.bones[b]] = body.globalToBone[b].InverseTransform().translation;
    return joints;
}

std::vector<BoneWeights> NamedWeights(const SliderBody& body) {
    std::vector<BoneWeights> out(body.weights.size());
    for (std::size_t i = 0; i < out.size(); ++i)
        for (const auto& [b, w] : body.weights[i]) out[i].emplace_back(body.bones[b], w);
    return out;
}

Posed PoseVerts(const std::vector<Vector3>& verts, const std::vector<BoneWeights>& weights, const FitPose& pose,
                const std::map<std::string, Vector3>& joints) {
    struct Move {
        nifly::Matrix3 turn;
        Vector3 shift;
    };
    std::map<std::string, Move> moves;
    const auto moveOf = [&](const std::string& bone) -> const Move& {
        const auto [it, isNew] = moves.try_emplace(bone);
        if (!isNew) return it->second;
        const auto listed = [&](const std::vector<std::string>& names) {
            return std::ranges::any_of(names, [&](const std::string& n) { return bone.find(n) != std::string::npos; });
        };
        auto& m = it->second;
        for (const auto& t : pose.turns) {
            const auto joint = joints.find(t.pivot);
            if (joint == joints.end() || !listed(t.bones)) continue;
            // RotVecToMat turns clockwise about its vector.
            const auto r = nifly::RotVecToMat(t.axis * (-t.degrees / 57.29578f));
            m.turn = r * m.turn;
            m.shift = r * (m.shift - joint->second) + joint->second;
        }
        for (const auto& s : pose.shifts)
            if (listed(s.bones)) m.shift += s.by;
        return m;
    };
    Posed out{verts, std::vector<nifly::Matrix3>(verts.size())};
    for (std::size_t i = 0; i < verts.size() && i < weights.size(); ++i) {
        float sum = 0.0f;
        nifly::Matrix3 turn{Vector3(), Vector3(), Vector3()};
        Vector3 shift;
        for (const auto& [bone, w] : weights[i]) {
            const auto& m = moveOf(bone);
            sum += w;
            turn += m.turn * w;
            shift += m.shift * w;
        }
        if (sum <= 1e-6f) continue;
        out.turn[i] = turn / sum;
        out.verts[i] = out.turn[i] * verts[i] + shift / sum;
    }
    return out;
}

std::vector<FitPreset> LoadFitPresets(const std::filesystem::path& xml, float weight) {
    std::vector<FitPreset> out;
    for (const auto& p : ReadPresets(xml)) {
        FitPreset f{p.name, {}};
        for (const auto& [slider, v] : p.smallValues) f.values[slider] += v * (1.0f - weight);
        for (const auto& [slider, v] : p.bigValues) f.values[slider] += v * weight;
        std::erase_if(f.values, [](const auto& e) { return e.second == 0.0f; });
        out.push_back(std::move(f));
    }
    return out;
}

namespace {
    struct Part {
        FitMesh mesh;
        std::vector<BoneWeights> weights;
        const TriShape* morphs = nullptr;
        nifly::NiShape* shape = nullptr;
    };
    // One side of the comparison: the armor shapes and the skin parts under them.
    struct Side {
        std::vector<Part> armor, skin;
    };

    void Append(FitMesh& to, const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris) {
        const auto at = to.verts.size();
        if (at + verts.size() > 0xFFFF) throw std::runtime_error("the body has too many vertices to measure");
        to.verts.insert(to.verts.end(), verts.begin(), verts.end());
        for (const auto& t : tris)
            to.tris.emplace_back(static_cast<std::uint16_t>(t.p1 + at), static_cast<std::uint16_t>(t.p2 + at), static_cast<std::uint16_t>(t.p3 + at));
    }

    Part ReadPart(nifly::NifFile& nif, nifly::NiShape* s) {
        Part p;
        p.shape = s;
        p.mesh.name = s->name.get();
        p.mesh.verts = GlobalVerts(nif, s);
        p.mesh.solid = !s->HasAlphaProperty();
        s->GetTriangles(p.mesh.tris);
        std::vector<std::string> bones;
        if (!ReadWeights(nif, s, bones, p.weights)) p.weights.clear();
        return p;
    }

    bool Shown(nifly::NifFile& nif, nifly::NiShape* s) {
        std::string tex;
        nif.GetTextureSlot(s, tex, 0);
        return !(s->flags & 1) && !tex.empty();  // hidden, or an SMP collision mesh
    }

    // The part under a preset (null: as it is) and a pose (null: the bind pose).
    std::vector<Vector3> Shaped(nifly::NifFile& nif, const Part& p, const FitPreset* preset, const FitPose* pose,
                                const std::map<std::string, Vector3>& joints) {
        auto v = p.mesh.verts;
        if (preset && p.morphs)
            for (const auto& m : p.morphs->morphs)
                if (const auto it = preset->values.find(m.name); it != preset->values.end())
                    for (const auto& [i, d] : m.diff)
                        if (i < v.size()) v[i] += (p.shape ? OffsetToGlobal(nif, p.shape, d) : d) * it->second;
        return pose ? PoseVerts(v, p.weights, *pose, joints).verts : v;
    }
}  // namespace

FitScore MeasureFit(const Assets& a, const std::filesystem::path& source, const std::filesystem::path& outNif,
                    const std::filesystem::path& outTri, const std::vector<FitPreset>& presets,
                    const std::filesystem::path& builtTorso, const std::vector<bool>& gone) {
    nifly::NifFile was, is;
    if (was.Load(source) != 0) throw std::runtime_error("cannot load " + PathText(source));
    if (is.Load(outNif) != 0) throw std::runtime_error("cannot load " + PathText(outNif));
    const auto tri = ReadTri(outTri);
    const auto joints = Joints(a.ube);

    Side from, to;
    bool torso = false;
    for (auto* s : was.GetShapes()) {
        const auto kind = ClassifyShape(was, s);
        torso |= kind == PartKind::Torso && !(s->flags & 1);
        if (kind != PartKind::Armor && !(s->flags & 1)) from.skin.push_back(ReadPart(was, s));
    }
    // ClassifyShape does not know UBE bodies: the converter names them after the reference.
    const auto isBody = [&](nifly::NiShape* s) {
        const auto n = s->name.get();
        return n == a.torso.shape || n == a.hands.shape || n == a.feet.shape;
    };
    auto shapes = is.GetShapes();
    const auto morphsOf = [&](const std::string& name) -> const TriShape* {
        const auto it = std::ranges::find(tri, name, &TriShape::name);
        return it == tri.end() ? nullptr : &*it;
    };
    for (auto* s : shapes)
        if (isBody(s) && !(s->flags & 1)) {
            to.skin.push_back(ReadPart(is, s));
            to.skin.back().morphs = morphsOf(to.skin.back().mesh.name);
        }
    // The same armor shape on both sides, in nif order (names may repeat; the build may have left some out).
    std::size_t next = 0;
    for (auto* s : was.GetShapes()) {
        if (ClassifyShape(was, s) != PartKind::Armor) continue;
        std::size_t j = next;
        while (j < shapes.size() && (shapes[j]->name.get() != s->name.get() || shapes[j]->GetNumVertices() != s->GetNumVertices())) ++j;
        if (j == shapes.size()) continue;
        next = j + 1;
        if (!Shown(was, s) || !Shown(is, shapes[j])) continue;
        from.armor.push_back(ReadPart(was, s));
        to.armor.push_back(ReadPart(is, shapes[j]));
        to.armor.back().morphs = morphsOf(to.armor.back().mesh.name);
    }
    TriShape bodyMorphs;
    if (!torso) {
        from.skin.assign(1, Part{{a.ref.shape, a.ref.base, a.ref.tris}, {}, nullptr, nullptr});
        Part ube;
        for (const auto* p : {&a.torso, &a.hands, &a.feet}) Append(ube.mesh, p->base, p->tris);
        std::ranges::copy(SkinUnder(a, builtTorso).base, ube.mesh.verts.begin());
        ube.weights = NamedWeights(a.ube);
        for (const auto& [name, diff] : a.ube.sliders) bodyMorphs.morphs.push_back({name, diff});
        ube.morphs = &bodyMorphs;
        to.skin.assign(1, std::move(ube));
    }

    // All armor shapes and the skin in one state.
    struct State {
        std::vector<FitMesh> armor;
        HeadSurface skin;
    };
    const auto state = [&](nifly::NifFile& nif, const Side& side, const FitPreset* preset, const FitPose* pose, const HeadSurface* like) {
        FitMesh skin;
        for (const auto& p : side.skin) Append(skin, Shaped(nif, p, preset, pose, joints), p.mesh.tris);
        State s{{}, like ? HeadSurface(std::move(skin.verts), *like) : HeadSurface(std::move(skin.verts), skin.tris)};
        for (const auto& p : side.armor) s.armor.push_back({p.mesh.name, Shaped(nif, p, preset, pose, joints), p.mesh.tris, p.mesh.solid});
        return s;
    };
    using Faces = std::vector<std::vector<bool>>;
    // Per face whether the skin already lay over it in the original, shown or not: when nothing moved but the rim of the
    // layer above, that is no skin coming through.
    const auto before = [](const State& s) {
        Faces f;
        for (const auto& m : s.armor) f.push_back(SkinThrough(m, s.skin));
        return f;
    };
    const auto rest0 = state(was, from, nullptr, nullptr, nullptr), rest1 = state(is, to, nullptr, nullptr, nullptr);
    const auto shown = before(rest0);
    const auto fresh = [&](const State& s, const Faces* alsoShown) {
        const auto now = SkinShows(s.armor, s.skin, torso ? std::vector<bool>() : gone);  // a torso's file has its skin cut already
        int n = 0;
        for (std::size_t m = 0; m < now.size(); ++m)
            for (std::size_t f = 0; f < now[m].size(); ++f)
                n += now[m][f] && !shown[m][f] && !(alsoShown && (*alsoShown)[m][f]);
        return n;
    };
    const auto edges = [&](const State& s, FitScore& score, int column) {
        for (std::size_t m = 0; m < s.armor.size(); ++m) {
            const auto e = MeasureEdges(rest0.armor[m], s.armor[m]);
            score.stretched[column] += e.stretched;
            score.creases[column] += e.creases;
            score.maxStretch[column] = std::max(score.maxStretch[column], e.maxStretch);
        }
    };

    FitScore score;
    score.newSkin["rest"] = fresh(rest1, nullptr);
    edges(rest1, score, 0);
    score.swapped = SwappedPoints(rest0.armor, rest1.armor);
    std::size_t close = 0, off = 0;
    for (std::size_t m = 0; m < rest0.armor.size(); ++m)
        for (std::size_t i = 0; i < rest0.armor[m].verts.size(); ++i) {
            const float h0 = rest0.skin.Height(rest0.armor[m].verts[i]);
            if (!(h0 >= 0.0f && h0 < 1.5f)) continue;
            const float h1 = rest1.skin.Height(rest1.armor[m].verts[i]);
            if (std::isnan(h1)) continue;
            ++close, off += h1 - h0 > kFitStandOff;
        }
    score.standOff = close ? 100.0f * static_cast<float>(off) / static_cast<float>(close) : 0.0f;

    std::map<std::string, Faces> posed;
    if (torso)
        for (const auto& pose : FitPoses()) posed[pose.name] = before(state(was, from, nullptr, &pose, &rest0.skin));
    std::vector<const FitPreset*> shapesOf;
    for (const auto& p : presets) shapesOf.push_back(&p);
    if (shapesOf.empty()) shapesOf.push_back(nullptr);
    for (const auto* preset : shapesOf) {
        FitScore s;
        if (preset) {
            const auto worn = state(is, to, preset, nullptr, &rest1.skin);
            s.newSkin["preset"] = fresh(worn, nullptr);
            edges(worn, s, 1);
        }
        for (const auto& pose : FitPoses())
            s.newSkin[pose.name] = fresh(state(is, to, preset, &pose, &rest1.skin), torso ? &posed.at(pose.name) : nullptr);
        score = Worse(score, s);
    }
    return score;
}

}  // namespace ubeconv

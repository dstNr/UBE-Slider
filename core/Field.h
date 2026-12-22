#pragma once
// Fits an armor to the UBE body through a displacement field around the skin (spec "armor field fit", sections 1-5).
// Used by ubeconv-cli prebuild only; the game converts with Convert's own steps.
#include "FitMeasure.h"
#include "ubeconv.h"

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace ubeconv {

// Tuned on docs/measurements/field-fit-reference.txt.
inline constexpr float kFieldEps = 1.0f;          // FieldSettings::eps unless said otherwise
inline constexpr float kFieldPiece = 0.8f;        // the skin counts in pieces with edges up to this
inline constexpr float kFieldGap = 0.1f;          // least height over the skin aimed for
inline constexpr float kFieldHeightFull = 2.0f;   // the original height is restored fully up to here
inline constexpr float kFieldHeightNone = 4.0f;   // ... and not at all from here
inline constexpr float kFieldHidden = 0.8f;       // points this deep in the original stay hidden
inline constexpr float kFieldShown = 0.3f;        // ... blending to kFieldGap at this depth
inline constexpr float kFieldLimit = 0.05f;       // a spot lower than this and than in the original is pushed out
inline constexpr float kFieldOver = 0.01f;        // ... to this much above the limit
inline constexpr float kFieldSpread = 0.8f;       // Gaussian radius of a push
inline constexpr float kFieldCrossSpread = 0.3f;  // ... of a push between two shapes that run through each other
inline constexpr int kFieldRestRounds = 12;
inline constexpr float kFieldSliderEps = 0.1f;    // ... of the field that carries the sliders over: what a softer one lags behind the
                                                  // skin adds up over a preset's many sliders
inline constexpr int kFieldSliderRounds = 5;      // per slider, preset and pose
inline constexpr float kFieldMorphLeast = 0.001f; // shorter morph offsets are dropped
inline constexpr float kFieldLiftMost = 0.4f;     // presets and poses together lift the rest shape at most this far; below kFitStandOff
inline constexpr float kFieldRigidSize = 3.0f;    // a loose piece with a smaller bounding box diagonal is rigid; at 6 the buckles and
                                                  // zips on the curved chest cut through the cloth under them

// What the skin around a point does: the mean over the skin's area, weighted 1 / (distance^2 + eps^2)^2. No nearest
// point is chosen, so both walls of a crease count and nothing tears there.
class SkinField {
public:
    // Throws std::invalid_argument without a usable triangle.
    SkinField(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris);
    // Weight per skin vertex, summing to 1; for Blend with any slider (missing entries count as 0).
    std::vector<PointIndex::Hit> At(const Vector3& p, float eps) const;
    // The smoothed outward skin normal, length 1.
    Vector3 Outward(const Vector3& p, float eps) const;

private:
    // Weights of the sources [first, last) into w[0] and on.
    void Weigh(const Vector3& p, float eps, std::size_t first, std::size_t last, std::vector<float>& w) const;

    struct Source {
        std::array<std::uint32_t, 3> verts;
        std::array<float, 3> part;
    };
    // Sources close together, so that skin far away costs one look each instead of thousands.
    struct Cell {
        std::size_t first = 0, last = 0;
        Vector3 lo, hi, center;  // bounds; the mean place, weighted by area
        Vector3 normals;         // sum of normal * area
        float most = 0.0f;       // the largest skin area one of its vertices stands for
    };
    std::size_t verts_;
    std::vector<Cell> cells_;
    std::vector<Source> from_;  // cell by cell
    std::vector<float> x_, y_, z_, area_;  // per source, apart so the compiler can vectorize
    std::vector<Vector3> normal_;
};

struct FieldShape {
    std::string name;
    std::vector<Vector3> from;  // global, on the 3BA body
    std::vector<nifly::Triangle> tris;
    bool shown = true;  // false (hidden, or an SMP collision mesh): goes along, is not checked
    std::vector<std::string> bones;    // ReadWeights; empty: stays put in the poses
    std::vector<BoneWeights> weights;
};

// The height over the UBE skin a point should get that had `original` over 3BA's.
float WantedHeight(float original);
// The loose pieces of a shape (vertices at the same place are joined) small enough to be a buckle, a stud or a stone.
std::vector<std::vector<std::uint32_t>> RigidPieces(const FieldShape& shape);
// Gives every piece the best common move and turn of its points instead of their own.
void Rigidify(const std::vector<Vector3>& from, std::vector<Vector3>& to, const std::vector<std::vector<std::uint32_t>>& pieces);

// Knows heights, layer order and rigid pieces of the original and restores them. Points are those of all shapes in a row.
class FieldGuard {
public:
    // `own` (null: none): the skin in the armor's file, which may be cut or shaped another way. Where either hides, the
    // fit has to.
    FieldGuard(const std::vector<FieldShape>& shapes, const HeadSurface& skin3ba, const HeadSurface* own = nullptr);
    // The move of each point until no skin comes through that the original hides and, with `layers`, no layer crosses
    // another, or `rounds` are over. `outward`: per point. `gone` (empty: none): skin vertices the outfit cuts away.
    // `only` (null: all): per spot whether to look at it.
    std::vector<Vector3> PushOut(const std::vector<Vector3>& points, const HeadSurface& skin, const std::vector<Vector3>& outward,
                                 const std::vector<bool>& gone, int rounds, bool layers, const std::vector<char>* only = nullptr) const;
    // Per spot the closest skin triangle.
    std::vector<std::uint32_t> Under(const std::vector<Vector3>& points, const HeadSurface& skin) const;
    // The spots (see Under) that `slider` moves, or `morph` their points.
    std::vector<char> Touched(const std::vector<std::uint32_t>& under, const std::vector<nifly::Triangle>& tris,
                              const SparseDiff& slider, const std::vector<Vector3>& morph) const;
    // The points of the faces that skin comes through with `points` but not with `before`, and all of the rigid pieces they
    // belong to.
    std::set<std::uint32_t> NewlyThrough(const std::vector<Vector3>& points, const std::vector<Vector3>& before,
                                         const HeadSurface& skin, const std::vector<bool>& gone) const;
    // Makes a morph move every rigid piece as a whole: a shift plus a linearized turn (SKEE adds morphs up linearly).
    void KeepMorphRigid(const std::vector<Vector3>& points, std::vector<Vector3>& morph) const;
    const std::vector<float>& Heights() const { return heights_; }  // per point over the 3BA skin, NaN at its open edges
    // Rigidify for every shape, against the original.
    void KeepRigid(std::vector<Vector3>& points) const;

private:
    struct Spot {  // a place on a face
        std::array<std::uint32_t, 3> points;
        std::array<float, 3> part;
        float least = kFieldLimit;  // lower than this it is pushed out: its height in the original, at most kFieldLimit
        float deepest = 0.0f;       // lower than this it is not the skin's surface the spot belongs over
    };
    struct Contact {  // a point close to a face of another shape
        std::uint32_t point;
        Spot spot;
        float side;       // 1 or -1: the side of the face the point lies on
        bool pointOuter;  // the point's shape is the outer one, else the face's
        std::size_t shape;  // the outer shape
        std::size_t inner;
        bool crossing = false;  // the shapes run through each other about here: neither is the outer one
    };
    static Vector3 At(const Spot& s, const std::vector<Vector3>& v) {
        return v[s.points[0]] * s.part[0] + v[s.points[1]] * s.part[1] + v[s.points[2]] * s.part[2];
    }

    std::vector<Vector3> from_;
    std::vector<std::size_t> start_;  // per shape its first point, then the end
    std::vector<float> heights_;
    std::vector<Spot> spots_;  // those to keep the skin under
    std::vector<Contact> contacts_;
    std::vector<std::vector<std::uint32_t>> rigid_;
};

// The armor at rest on one body.
struct FieldRest {
    std::vector<Vector3> points, outward;
    std::vector<std::uint32_t> under;  // FieldGuard::Under
    std::optional<HeadSurface> skin;
};
// `morph` (the armor's move for a slider, see KeepMorphRigid) corrected so that the skin moved by `slider` stays under the
// armor at 1 on all `bodies`. Where the correction would let skin through at -1 on one of them, it is taken back.
std::vector<Vector3> GuardSlider(const FieldGuard& g, std::span<const FieldRest> bodies, const std::vector<Vector3>& morph,
                                 const SparseDiff& slider, const std::vector<bool>& gone);

// The lift of each point at rest, at most kFieldLiftMost, that keeps the skin under the armor in a pose. The push happens
// in the pose and is turned back.
std::vector<Vector3> GuardPose(const FieldGuard& g, const std::vector<Vector3>& points, const std::vector<Vector3>& outward,
                               const std::vector<BoneWeights>& weights, const HeadSurface& skin,
                               const std::vector<BoneWeights>& skinWeights,
                               const FitPose& pose, const std::map<std::string, Vector3>& joints, const std::vector<bool>& gone);

// A finished fit for Convert (ConvertOptions::field), per armor shape in nif order (KeptArmorShapes).
struct FieldFit {
    std::vector<std::string> names;
    std::array<std::vector<std::vector<Vector3>>, 2> verts;  // [weight variant][shape], global
    std::vector<std::map<std::string, SparseDiff>> morphs;     // [shape], slider -> global offsets, for both variants
    std::vector<std::vector<BoneWeights>> weights;             // [shape]; empty: Convert's own (TransferWeights)
};
struct FieldSettings {
    float eps = kFieldEps;  // softening radius of the field that carries the armor along
    bool heights = true;    // brings back the original heights over the skin
    bool push = true;       // pushes the armor out where skin comes through at rest
    bool lift = true;       // ... and lifts the rest shape where it does with a preset or in a pose
};
// Every correction bends the armor a little. Where one costs more than it gains (hands, boots, thick folds), a fit without
// it or a softer one can be nowhere worse. In this order, those that guard the most first; tuned on the 88 armors that
// lost with the first one alone.
inline constexpr std::array<FieldSettings, 7> kFieldTries{{
    {},
    {.heights = false},
    {.eps = 2.0f, .heights = false},
    {.eps = 2.2f},
    {.lift = false},
    {.heights = false, .lift = false},
    {.push = false, .lift = false},
}};
struct FieldOptions {
    std::array<std::filesystem::path, 2> builtTorso;  // _0, _1; like ConvertOptions::builtTorso
    std::vector<std::string> armorShapes;             // like ConvertOptions::armorShapes
    std::vector<bool> gone;                           // ConvertReport::gone of the usual conversion
    bool foldBreasts = false;                         // the usual conversion made the breasts rigid (FoldBreastWeights)
    std::vector<FitPreset> presets;                   // to look good with, each as a whole
    FieldSettings how;
};
FieldFit FitField(const Assets& a, const std::filesystem::path& inNif, const FieldOptions& opt);
// The same for shapes already read. `skins`: the UBE body per weight variant, vertices like a.ube. `own`: see FieldGuard.
FieldFit FitShapes(const Assets& a, const std::vector<FieldShape>& shapes, const std::array<std::vector<Vector3>, 2>& skins,
                   const FieldOptions& opt, const HeadSurface* own = nullptr);

}  // namespace ubeconv

#pragma once
// How well a converted armor sits on the UBE body, compared with the 3BA original, and which of two conversions to keep
// (spec "armor field fit", section 6).
#include "Parallel.h"
#include "ubeconv.h"

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace ubeconv {

struct FitMesh {
    std::string name;
    std::vector<Vector3> verts;
    std::vector<nifly::Triangle> tris;
};

inline constexpr float kFitThrough = 0.05f;       // skin counts as through a face when it stands out this far
inline constexpr float kFitStretched = 0.25f;     // an edge changed by more than this share is stretched
inline constexpr float kFitCreaseDegrees = 30.0f;  // an edge folded this much sharper than in the original is a crease
inline constexpr float kFitLayerNear = 0.6f;      // points this close to another shape have an order to keep
inline constexpr float kFitLayerTie = 0.03f;      // closer than this the order means nothing
inline constexpr float kFitStandOff = 0.5f;       // a point this much farther off the skin than in the original stands off

// Vertices at the same place (UV seams split them) share an id.
std::vector<int> Welded(const std::vector<Vector3>& verts);

// Which side of a shape a point lies on, by the shape's own winding (HeadSurface guesses the outside from the volume,
// which flips when an open sheet moves through the origin).
class LayerSide {
public:
    // Throws std::invalid_argument without triangles.
    LayerSide(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris);
    // Signed distance; nullopt beside the shape's border, where there is no side. `at`: the closest place on it.
    std::optional<float> Of(const Vector3& p, HeadBinding* at = nullptr) const;

private:
    HeadSurface surface_;
    std::vector<Vector3> normals_;
};

struct FitScore {
    std::map<std::string, int> newSkin;  // state ("rest", "preset", a pose) -> faces with skin the original does not show
    std::array<int, 2> stretched{}, creases{};  // [0] at rest, [1] with the preset
    std::array<float, 2> maxStretch{};
    int swapped = 0;        // points whose layer order changed
    float standOff = 0.0f;  // percent of the points near the skin
};

// Per face: whether the skin comes through at one of 12 random points in it (fixed seed; not the fit's own samples).
std::vector<bool> SkinThrough(const FitMesh& armor, const HeadSurface& skin);

struct EdgeScore {
    int stretched = 0, creases = 0;
    float maxStretch = 0.0f;
};
// `to` is `from` moved (same vertices and triangles).
EdgeScore MeasureEdges(const FitMesh& from, const FitMesh& to);
// Points close to another shape that lie on its other side in `to`.
int SwappedPoints(const std::vector<FitMesh>& from, const std::vector<FitMesh>& to);

// The worse of each value: one score for both weight variants.
FitScore Worse(const FitScore& a, const FitScore& b);
// Whether `field` replaces `fast`: worse in no value, better in one. `why` names the first value that is worse with both
// numbers, or "no gain".
inline constexpr const char* kNoGain = "no gain";
bool FieldWins(const FitScore& fast, const FitScore& field, std::string& why);

// ---- Poses: simple stand-ins for the game's animations ----
struct FitPose {
    // Bones holding one of `bones` in their name turn around the joint of `pivot` (a full bone name). Turns apply in
    // order, the innermost joint first.
    struct Turn {
        std::vector<std::string> bones;
        std::string pivot;
        Vector3 axis;
        float degrees;
    };
    struct Shift {
        std::vector<std::string> bones;
        Vector3 by;
    };
    std::string name;
    std::vector<Turn> turns;
    std::vector<Shift> shifts;
};
// leg_left, leg_right (raised 60 degrees), legs_apart (30 each), bend (30 forward), arms (raised 80), soft (breasts,
// belly and buttocks displaced).
const std::vector<FitPose>& FitPoses();
// Where the UBE body's joints lie in the bind pose, by bone name.
std::map<std::string, Vector3> Joints(const SliderBody& body);
struct Posed {
    std::vector<Vector3> verts;
    std::vector<nifly::Matrix3> turn;  // per vertex: the blended rotation, for moving an offset back to the bind pose
};
// Linear blend skinning. A vertex without weights stays put, a turn whose pivot is not in `joints` is left out.
Posed PoseVerts(const std::vector<Vector3>& verts, const std::vector<BoneWeights>& weights, const FitPose& pose,
                const std::map<std::string, Vector3>& joints);
// A SliderBody's weights by bone name.
std::vector<BoneWeights> NamedWeights(const SliderBody& body);

struct FitPreset {
    std::string name;
    std::map<std::string, float> values;  // slider -> value at the weight it was loaded for
};
// Every preset of a BodySlide preset file at `weight` 0..1.
std::vector<FitPreset> LoadFitPresets(const std::filesystem::path& xml, float weight);

// Measures a finished conversion (`outNif`, `outTri`) against its 3BA source at rest, with each preset (the worst
// counts) and in every pose (with the preset, without one in the bind shape). A face whose skin already comes through
// in the original, at rest or in the same pose, is not new. Without a torso in the file both sides are measured against
// the full reference bodies, the UBE one with the user's `builtTorso` (SkinUnder); the 3BA one has no weights and counts
// at rest only.
FitScore MeasureFit(const Assets& a, const std::filesystem::path& source, const std::filesystem::path& outNif,
                    const std::filesystem::path& outTri, const std::vector<FitPreset>& presets,
                    const std::filesystem::path& builtTorso = {});

}  // namespace ubeconv

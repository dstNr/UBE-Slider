#pragma once
// How well a converted armor sits on the UBE body, compared with the 3BA original, and which of two conversions to keep
// (spec "armor field fit", section 6).
#include "Parallel.h"
#include "ubeconv.h"

#include <array>
#include <map>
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
bool FieldWins(const FitScore& fast, const FitScore& field, std::string& why);

}  // namespace ubeconv

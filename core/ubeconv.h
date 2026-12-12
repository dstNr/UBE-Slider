#pragma once

#include <NifFile.hpp>

#include <array>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace ubeconv {

using nifly::Vector3;

// UTF-8 text of a path for error messages (path::string() throws outside the ANSI code page).
inline std::string PathText(const std::filesystem::path& p) {
    const auto u = p.u8string();
    return std::string(u.begin(), u.end());
}

// Sparse per-vertex offsets keyed by vertex index. 32-bit keys so merged point clouds can
// exceed 65535; the BodySlide file formats themselves are limited to uint16 (checked on IO).
using SparseDiff = std::unordered_map<std::uint32_t, Vector3>;

// ---- BodySlide slider data (.osd) ----
// Key: entry name as stored in the file (shape name + slider name, e.g. "3BA to UBE3ba").
std::map<std::string, SparseDiff> ReadOsd(const std::filesystem::path& file);
void WriteOsd(const std::filesystem::path& file, const std::map<std::string, SparseDiff>& data);

// ---- BodySlide project (.osp) ----
struct OspData {
    std::string name;     // data name, e.g. "BaseShapeSkinnyMorph"
    std::string target;   // shape name
    bool local = false;   // true: osd in the set's DataFolder; false: in the shape's DataFolder
    std::string osdFile;  // e.g. "UBE SE 2.0 Release Body.osd"
    std::string entry;    // entry name inside the osd
};
struct OspSlider {
    std::string name;
    float smallValue = 0.0f;  // percent 0..100, used for the _0 mesh
    float big = 0.0f;    // percent 0..100, used for the _1 mesh
    bool invert = false;
    bool uv = false;  // uv="true": a texture-coordinate slider, not a vertex offset
    std::vector<OspData> data;
};
struct OspShape {
    std::string name;
    std::string dataFolder;  // set only for shared reference shapes such as a body
};
struct OspSet {
    std::string name, dataFolder, sourceFile, outputPath, outputFile;
    std::vector<OspShape> shapes;
    std::vector<OspSlider> sliders;
};
std::vector<OspSet> ReadOsp(const std::filesystem::path& file);

// ---- BodySlide presets (SliderPresets\*.xml) ----
struct BodyPreset {
    std::string name, set;
    std::map<std::string, float> smallValues, bigValues;  // slider -> value / 100 ("small" is a Windows macro)
};
std::vector<BodyPreset> ReadPresets(const std::filesystem::path& file);

// ---- RaceMenu body morphs (.tri as BodySlide writes it) ----
struct TriMorph {
    std::string name;
    SparseDiff diff;
};
struct TriShape {
    std::string name;
    std::vector<TriMorph> morphs;
};
void WriteTri(const std::filesystem::path& file, const std::vector<TriShape>& shapes);
std::vector<TriShape> ReadTri(const std::filesystem::path& file);

// ---- FaceGen expression morphs of a head part (.tri, "FRTRI003") ----
struct FaceMorph {
    std::string name;
    std::vector<Vector3> deltas;  // one per vertex
};
struct FaceTri {
    std::vector<Vector3> verts;         // base positions, as the part's .nif stores them
    std::vector<nifly::Triangle> tris;  // quads split in two
    std::vector<FaceMorph> morphs;
    std::string head, tail;  // the bytes before and after the morphs, written back as read
};
FaceTri ReadFaceTri(const std::filesystem::path& file);
// Writes `tri` with its morphs re-quantised; the vertex and morph counts must be those that were read.
void WriteFaceTri(const std::filesystem::path& file, const FaceTri& tri);

// ---- Nearest-neighbour interpolation ----
// k nearest points with inverse-square-distance weights summing to 1.
class PointIndex {
public:
    struct Hit {
        std::uint32_t index;
        float weight;
    };

    explicit PointIndex(std::vector<Vector3> points);
    ~PointIndex();
    PointIndex(PointIndex&&) noexcept;
    PointIndex& operator=(PointIndex&&) noexcept;

    // An exact hit (distance < 1e-6) returns that single point with weight 1, so a vertex
    // sitting on a reference vertex receives exactly that vertex's offset.
    std::vector<Hit> Query(const Vector3& p, std::size_t k = 8) const;
    float NearestDistance(const Vector3& p) const;
    // Indices of the k nearest points, nearest first, unweighted (an exact hit is simply the first).
    std::vector<std::uint32_t> Nearest(const Vector3& p, std::size_t k) const;
    const std::vector<Vector3>& Points() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

Vector3 Blend(const std::vector<PointIndex::Hit>& hits, const SparseDiff& offsets);

// The reference's single slider is stored either as 3BA->UBE or UBE->3BA. Returns +1 or -1:
// the sign whose moved reference lies closer to `target` (the UBE body) on average.
float DetectRefSign(const std::vector<Vector3>& refBase, const SparseDiff& refOffsets, const PointIndex& target);

// For `count` vertices of which `dropped` are removed: new index per old index, -1 if removed.
std::vector<std::int32_t> KeepMap(std::size_t count, const std::vector<std::uint32_t>& dropped);

// ---- NIF geometry in global (skeleton) space ----
nifly::NiShape* FindShape(nifly::NifFile& nif, const std::string& name);
std::vector<Vector3> GlobalVerts(nifly::NifFile& nif, nifly::NiShape* shape);
void SetGlobalVerts(nifly::NifFile& nif, nifly::NiShape* shape, const std::vector<Vector3>& verts);
Vector3 OffsetToGlobal(nifly::NifFile& nif, nifly::NiShape* shape, const Vector3& offset);
Vector3 OffsetToSkin(nifly::NifFile& nif, nifly::NiShape* shape, const Vector3& offset);

// First existing `root / rel`; throws if none exists.
std::filesystem::path Resolve(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& rel);

// A body-like shape with its BodySlide sliders, everything in global space.
struct SliderBody {
    std::filesystem::path nif;  // the ShapeData nif the shape was read from
    std::string shape;
    std::vector<Vector3> base;
    std::vector<Vector3> normals;  // global, unit length, parallel to base
    std::map<std::string, SparseDiff> sliders;
    std::vector<std::uint32_t> neck;  // the open edge loop through the highest vertex: the neck seam of a torso
    std::vector<nifly::Triangle> tris;  // LoadSliderBody only, not merged
    // Sliders BodySlide applies even with every preset value at 0 ("small"/"big" in the project, inverted where the
    // project says so): effective value for the _0 and the _1 mesh. Only sliders with a value other than 0.
    std::map<std::string, std::array<float, 2>> defaults;
    std::vector<std::string> bones;                // bone names of the shape
    std::vector<nifly::MatTransform> globalToBone;  // per bone: global space -> bone space in the bind pose
    std::vector<std::vector<std::pair<std::uint16_t, float>>> weights;  // per vertex: (index into bones, weight)
};
// The shape a BodySlide build with all preset values at 0 produces: base plus the defaults. variant 0 or 1 (_0/_1).
std::vector<Vector3> DefaultShape(const SliderBody& body, int variant);
// The vertices on the open edge loop through the highest open-edge vertex. Vertices at the same position count as one
// (UV seams split vertices without opening the surface).
std::vector<std::uint32_t> TopSeam(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris);
SliderBody LoadSliderBody(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& ospRel,
                          const std::string& setName, const std::string& shapeName);
// Concatenates point clouds; slider indices are shifted by the preceding bodies' sizes, bones are merged by name. The
// neck is the one of the body holding the highest vertex.
SliderBody MergeBodies(const std::vector<const SliderBody*>& bodies);

// ---- Which shapes of an armor are a built-in 3BA body ----
enum class PartKind { Armor, Torso, Hands, Feet };
inline constexpr float kFeetMaxZ = 20.0f;  // centroid height below which a body-textured shape is feet
// By diffuse texture, not vertex count: built-in bodies are often cut.
PartKind ClassifyTexture(std::string diffusePath, float centroidZ);
PartKind ClassifyShape(nifly::NifFile& nif, nifly::NiShape* shape);
// The shapes in the order the game walks the tree: their place is the 3D index alternate textures (ARMA) name.
std::vector<nifly::NiShape*> ShapesInTreeOrder(nifly::NifFile& nif);

// ---- Conversion 3BA -> UBE ----
// How the armor points get from the 3BA onto the UBE body: Fast reshapes and lifts them (ReshapeOffset, LiftOffBody),
// Solve solves all shapes of an outfit together (SolveFit, see Fit Solve below).
enum class Fit : std::uint8_t { Fast, Solve };
struct ZoneSet;
struct FitReport {
    // Points under the skin after solving (hard condition left unmet); points deeper than kLiftDepth in the 3BA
    // original, over an open skin edge, or whose closest skin triangle is cut (FitSkin::gone) do not count.
    std::size_t inside = 0;
    int iterations = 0, activeRounds = 0;  // local/global steps in all; re-solves for new points in the active set
    std::size_t held = 0;                  // points in the active set at the end (held hard)
    // Distance from the target along the reference normal (outside zones |h - target h|); |len/len0 - 1|.
    float meanHeightError = 0, meanStretch = 0, maxStretch = 0;
    double ms = 0;
};
struct FitSkin {
    std::vector<Vector3> base;  // global
    std::vector<nifly::Triangle> tris;
    std::vector<bool> gone;  // per base vertex: cut away by the outfit; empty: nothing cut
};

struct Assets {
    SliderBody ref;  // "3BA to UBE" with its single slider
    std::string refSlider = "3ba";
    float refSign = 1.0f;  // detected at load, see DetectRefSign
    SliderBody torso, hands, feet;  // UBE parts that replace built-in 3BA bodies
    SliderBody ube;                 // torso + hands + feet merged, source of morphs
    PointIndex refIndex{std::vector<Vector3>{}};
    PointIndex ubeIndex{std::vector<Vector3>{}};
    // The full 3BA reference body moved to UBE like an armor's body (ReshapeOffset), as SurfaceSamples: what a
    // complete 3BA body leaves of UBE's (FollowCounterparts).
    PointIndex refSurface{std::vector<Vector3>{}};
};
std::unique_ptr<Assets> LoadAssets(const std::vector<std::filesystem::path>& roots);
// The 3BA reference moved onto UBE by its single slider (ref.base + refSign * slider): FitInput::refUbe.
std::vector<Vector3> RefOnUbe(const Assets& assets);

struct ConvertOptions {
    std::size_t k = 8;
    // UBE body vertices farther than this from the converted 3BA body, beyond the full reference's distance, are cut away
    float cutDistance = 1.0f;
    std::string bodyTriPath;   // BODYTRI value, relative to Data\meshes (see Spec B, B5)
    // The user's built UBE torso for this weight variant (e.g. meshes\!UBE\Body\femalebody_tangent_1.nif). Spliced
    // instead of the ShapeData torso when it has the same vertex count, so the neck seam matches the game body.
    std::filesystem::path builtTorso;
    bool weights = true;  // body bone weights of armor shapes taken from the UBE body (TransferWeights)
    bool rigidBreasts = true;  // rigid armor: the breasts stop swinging (FoldBreastWeights)
    // When not empty, armor shapes not named here are left out: the user's BodySlide build zapped them (a bra).
    std::vector<std::string> armorShapes;
    // When not empty, the nif the game shows for this armor (when inNif is its ShapeData). Armor shapes take the
    // material (shader, texture set, alpha) of its shape of the same name: a patcher (PGPatcher TruePBR) changes the
    // game mesh, never the ShapeData.
    std::filesystem::path materialSource;
    // Solve: the armor shapes keep their 3BA points and SolveFit puts them on the UBE skin (the body copy is cut as with
    // Fast and never changes shape). Without reference triangles, with more than 65535 skin vertices or when the solver
    // throws, this armor falls back to Fast (ConvertReport::fit says why).
    Fit fit = Fit::Fast;
    const ZoneSet* zones = nullptr;  // fixed body zones for Solve, indices into the merged UBE skin; null: none
    bool keepSkin = false;  // fill ConvertReport::skin (fitcheck); the game never needs it
};
struct ConvertReport {
    std::vector<std::string> converted;     // armor shapes moved to UBE
    std::vector<std::string> replacedBody;  // built-in 3BA body shapes removed
    std::vector<std::string> weighted;      // armor shapes whose body bone weights now come from the UBE body
    std::vector<std::string> left;          // armor shapes left out (ConvertOptions::armorShapes)
    std::vector<std::string> rigid;         // rigid shapes over the breasts, when they made the breasts rigid
    std::vector<std::string> folded;        // shapes whose breast weights went to kBreastTarget
    std::vector<std::string> material;      // armor shapes whose material came from ConvertOptions::materialSource
    float breastCover = 0.0f;               // share of the body copy's breast vertices under rigid shapes
    float refSign = 1.0f;
    std::string fit = "fast";  // "fast", "solve" or "fast (solve failed: <reason>)"
    FitReport fitReport;       // of the solve (zero unless fit is "solve")
    // With ConvertOptions::keepSkin, the UBE skin the armor shapes were fitted to, for measuring (fitcheck): the built
    // torso when it fit, the parts' triangles, what the outfit cuts away. Empty otherwise, and when the parts have more
    // vertices than a triangle can index.
    FitSkin skin;
};
ConvertReport Convert(const Assets& assets, const std::filesystem::path& inNif, const std::filesystem::path& outNif,
                      const std::filesystem::path& outTri, const ConvertOptions& options);

// The vertices plus every edge midpoint and triangle center: the cut cloud of a 3BA body part. Its mesh is coarser than
// UBE's (edges up to 3 on the legs), and a UBE vertex over a triangle's middle is farther than the cut distance from
// every 3BA vertex: the plain vertices punched holes into the legs.
std::vector<Vector3> SurfaceSamples(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris);

// UBE body vertices with no counterpart even in the full converted 3BA body (`only`: the vaginal canal, UBE's own) say
// nothing about what the outfit cuts: each takes `drop` of its nearest vertex (at `pos`) that has one. Cut by distance
// they left the crotch open under every armor with a full 3BA body (Gotha Rensa).
void FollowCounterparts(const std::vector<Vector3>& pos, const std::vector<bool>& only, std::vector<bool>& drop);

// The partition slots of the spliced UBE body (`ube`, in order). The engine draws a partition only when its slot is in
// the ARMA: one the replaced 3BA body did not have (`old`) takes `main`, the replaced body's largest. UBE's pelvis
// partition 53, which only the naked UBE ARMA lists, left black holes beside revealing pants (Gotha Rensa).
std::vector<std::uint16_t> AdoptPartitionSlots(const std::vector<std::uint16_t>& ube, const std::vector<std::uint16_t>& old,
                                               std::uint16_t main);

// Bone weights of one vertex by bone name.
using BoneWeights = std::vector<std::pair<std::string, float>>;
// An armor vertex's weights with the body bones (isBody) taken from `body`: the share the body bones had stays, split
// as in `body`; other bones (skirt, cape) are kept. `follow` 0..1 blends from the old body weights to the new ones. A
// vertex without body weights is kept as it is. At most 4 bones, largest first, summing to 1.
BoneWeights MixWeights(const BoneWeights& own, const BoneWeights& body, float follow,
                       const std::function<bool(const std::string&)>& isBody);
inline constexpr float kWeightFollowNear = 2.0f;  // armor vertices this close to the UBE body take its weights fully
inline constexpr float kWeightFollowFar = 6.0f;   // ... fading to none at this distance
// Replaces the body bone weights of a skinned armor shape like Outfit Studio's "Copy Bone Weights": per vertex the
// blend of the k nearest UBE body vertices (`verts`: global, already on the UBE shape). Body bones are those of the
// UBE body and of the 3BA reference. Only bones the shape already has get weights. False if the shape is not skinned
// or its name is not unique (nifly addresses weights by name).
bool TransferWeights(nifly::NifFile& nif, nifly::NiShape* shape, const std::vector<Vector3>& verts, const Assets& assets,
                     std::size_t k);

// A rigid armor (3BA's "No Armor Physics"): visible shapes without breast bones in the original lie over most of the
// UBE breasts (kRigidCoverShare of the body copy's vertices weighted at least kBreastCore to them are within
// kRigidCoverDistance). The UBE body hangs far more on the breast bones than 3BA's, under such a plate its breasts
// swing through. Then the breast weights of the body copy and of every shape in the nif go to NPC Spine2: the shape
// stays, the breasts stop swinging. Only the weights change.
inline constexpr float kRigidCoverDistance = 3.0f;
inline constexpr float kRigidCoverShare = 0.5f;
inline constexpr float kBreastCore = 0.5f;
inline constexpr const char* kBreastTarget = "NPC Spine2 [Spn2]";
bool IsBreastBone(const std::string& bone);
// `w` with the weights of the breast bones moved to `target` (when `hasTarget`), else spread over the other bones.
// Unchanged when no other bone is left. Largest first, summing to 1.
BoneWeights FoldBreasts(const BoneWeights& w, const std::string& target, bool hasTarget);
// FoldBreasts on every vertex of a skinned shape, onto kBreastTarget when the shape has it. The breast bones stay
// listed, without weights. False if nothing changed or the shape cannot be rewritten (not skinned, name not unique).
bool FoldBreastWeights(nifly::NifFile& nif, nifly::NiShape* shape);

// Step 1, the offset from the 3BA to the UBE shape for a point near the reference body: averaged over kReshapeRadius
// (the k nearest vertices step and pull fabric over a crease into it), outward at least as far as the skin right
// there grows. `sign` is Assets::refSign.
inline constexpr float kReshapeRadius = 3.0f;
inline constexpr std::size_t kReshapeAround = 256;  // nearest reference vertices searched for kReshapeRadius
Vector3 ReshapeOffset(const SliderBody& ref, const PointIndex& index, const SparseDiff& offsets, float sign,
                      const Vector3& v, std::size_t k);

// Moves armor points (all layers of one outfit) off the UBE body like a hand conversion (Zen's SHLH pair): an even
// shell of kLiftGap over everything up to 1 above the skin, fading to nothing at kLiftReach; points inside come out
// to between 0 and kLiftGap. Monotonic in the height, so stacked layers keep their order. Deeper than kLiftDepth
// points are meant to be hidden and stay. The body itself never moves.
inline constexpr float kLiftDepth = 3.0f;  // a nipple poking through a bra reaches about this deep
inline constexpr float kLiftGap = 0.25f;   // Zen's shirt over the UBE body; less clips in motion
inline constexpr float kLiftReach = 2.0f;  // the shell fades over its last unit, also beside the skin's edge
inline constexpr float kLiftFade = 4.0f;   // the morph cover reaches kLiftGap + this over the body
inline constexpr float kLiftDirRadius = 3.0f;  // outward is the mean normal around: in a crease the walls cancel
// `cut` (empty: none) marks body vertices the outfit cuts away: no skin there to clear, points inside just shift.
void LiftOffBody(const SliderBody& body, const PointIndex& index, std::vector<std::vector<Vector3>>& layers,
                 const std::vector<bool>& cut = {});

// Sets BODYTRI on the first shape, removing every other BODYTRI in the nif; an empty path removes them all.
void SetBodyTri(nifly::NifFile& nif, const std::string& path);

// The body right under one armor vertex and the outward direction there (empty `under`: not close to the body).
struct Cover {
    std::vector<std::uint32_t> under;
    Vector3 normal;
};
inline constexpr float kCoverRadius = 1.0f;  // about the vertex spacing of a garment over the chest

// Morphs for one shape: per vertex the same neighbour weights for every slider; offsets
// shorter than 1e-5 are dropped. `toSkin` maps a global offset into the shape's skin space.
// With `cover` (one per vertex), nipple and areola morphs move a vertex out at least as far as the body under it: the
// blend of a sharp nipple tip with its surroundings is lower than the tip, which then pokes through.
TriShape MorphsFor(const std::string& shapeName, const std::vector<std::vector<PointIndex::Hit>>& hits,
                   const std::map<std::string, SparseDiff>& sliders, const std::function<Vector3(const Vector3&)>& toSkin,
                   const std::vector<Cover>& cover = {});

// ---- Clearance to the body ----
// True for built-in and UBE body/hands textures alike (unlike ClassifyTexture).
bool IsBodyTexture(std::string diffusePath);
// Vertex normals rotated into global space, unit length. If the shape has none, they are
// recalculated and WRITTEN into the given NifFile (fallback works for BSTriShape only; others throw).
std::vector<Vector3> GlobalNormals(nifly::NifFile& nif, nifly::NiShape* shape);
// Per point dot(p - b, n), b the nearest body vertex and n its normal: positive outside, negative inside.
std::vector<float> SignedDistances(const std::vector<Vector3>& points, const std::vector<Vector3>& bodyPoints,
                                   const std::vector<Vector3>& bodyNormals);
inline constexpr float kInsideTolerance = 0.1f;  // a vertex is "inside the body" below -kInsideTolerance
struct ShapeClearance {
    std::string shape;
    std::vector<float> distances;
};
// Every shape of the nif that is not IsBodyTexture, measured against the given full body.
std::vector<ShapeClearance> Clearance(const std::filesystem::path& nif, const SliderBody& body);

// ---- Head fit (Spec E) ----
// A head mesh for closest-point queries, in head-bone space (see HeadBoneVerts). Normals point out of the head:
// the winding is flipped if the mesh encloses a negative volume.
// A point bound to a head surface: the closest head triangle, the barycentric weights of the closest point on it, and
// how much the point follows the head there (1 near the skin, fading with the distance).
struct HeadBinding {
    std::uint32_t tri = 0;
    std::array<float, 3> w{};
    float follow = 0.0f;
};

class HeadSurface {
public:
    // Throws std::invalid_argument if there are no vertices or triangles, or a triangle index is out of range.
    HeadSurface(std::vector<Vector3> verts, const std::vector<nifly::Triangle>& tris);
    // Signed distance from p to its closest surface point, positive outside; `normal` receives the outward
    // (interpolated vertex) normal there. Searches the triangles around the 8 nearest vertices. NaN if that point
    // lies on an open edge (neck, eye and mouth holes): there the sign is unreliable.
    float Height(const Vector3& p, Vector3* normal = nullptr) const;
    // p's closest surface point; follow: 1 up to fadeStart from the surface, linear to 0 at fadeEnd. Open edges count
    // too: lashes on the eye rim follow the lids.
    HeadBinding Bind(const Vector3& p, float fadeStart, float fadeEnd) const;
    // p's closest surface point among those whose normal faces like `normal` (dot at least minDot), searched around
    // the k nearest vertices; Bind's point if none does. Keeps an upper lip off the lower lip of another head.
    HeadBinding BindFacing(const Vector3& p, const Vector3& normal, float minDot, std::size_t k) const;
    const std::vector<nifly::Triangle>& Triangles() const { return tris_; }
    const std::vector<Vector3>& Points() const { return index_.Points(); }

private:
    // The closest surface point: triangle, weights, distance; `open` if it lies on an open edge.
    void Closest(const Vector3& p, std::uint32_t& tri, std::array<float, 3>& w, float& distance, bool& open) const;

    PointIndex index_;
    std::vector<nifly::Triangle> tris_;
    std::vector<std::vector<std::uint32_t>> incident_;  // per vertex: its triangles
    std::vector<Vector3> normals_;                     // per vertex, outward
    std::vector<bool> open_;                           // per vertex: on an edge of only one triangle
};
// The offset along the UBE head's normal that puts p `height` above the UBE head, `height` being p's height over
// the vanilla head in its part's nif. Times a fade over |height|: 1 up to fadeStart, linear to 0 at fadeEnd.
// Zero if either height is NaN (an open edge).
Vector3 FitOffset(const HeadSurface& ube, const Vector3& p, float height, float fadeStart, float fadeEnd);
// A head part shape as made for the vanilla head: heights over it of its vertices and of points inside its triangles.
struct PartHeights {
    static constexpr std::size_t kSamples = 7;  // per triangle: centroid, edge midpoints, points toward the corners
    std::vector<float> verts;
    std::vector<nifly::Triangle> tris;
    std::vector<float> samples;  // kSamples per triangle
    std::vector<Vector3> rest;   // the measured vertices: the part without any chargen morph
};
PartHeights MeasurePart(const HeadSurface& vanilla, const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris);
// Offsets that put the part (`verts`, same order as measured) on the UBE head: FitOffset per vertex, then the
// vertices of triangles whose inner points sank under their measured height (the denser UBE head pokes through
// between vertices) are lifted along the UBE normal by the largest deficit. Only for points less than 0.5 above
// the vanilla head (thin parts on the skin such as brows, scars and hairlines) and deficits below 0.2.
// `smooth` > 0 (hair): the per-vertex offsets are evened out over the part's own mesh for that many rounds
// (SmoothOffsets), then what sank under the skin is pushed back out to its measured height (at most kHairGap) as a
// smooth field: each push moves the hair around it too (a Gaussian over nearby points, other cards included), over a
// few rounds, and there is no lift band. Pushed point by point, hair crumples where the heads' ears differ.
// `skin` (with smooth > 0): the real UBE head when `ube` and the measure are evened heads (EvenHead). The real skin
// decides what is under; hair near an ear (where real and evened normals differ) is not pushed: the ear may show.
std::vector<Vector3> FitPart(const HeadSurface& ube, const PartHeights& part, const std::vector<Vector3>& verts,
                             float fadeStart, float fadeEnd, int smooth = 0, const HeadSurface* skin = nullptr);
// A head with its ears and other small bumps evened out: each point moves to the Gaussian (radius `blur`) and area
// weighted mean of its `near` nearest points. Hair is fitted on such heads: per point, the closest real skin jumps
// between ear and skull, and hair that passes behind or over an ear takes the ear's shape and crumples.
// The defaults are measured on Apachii hair: 1.5 leaves crumples at the ears, 3.5 puffs the hair up.
std::vector<Vector3> EvenHead(const std::vector<Vector3>& verts, const std::vector<nifly::Triangle>& tris, float blur = 2.5f,
                              std::size_t near = 500);
// Laplacian smoothing of per-vertex offsets over a mesh: each round moves every offset halfway to the mean of its
// edge neighbours'. An even offset stays as it is.
void SmoothOffsets(const std::vector<nifly::Triangle>& tris, std::vector<Vector3>& offsets, int rounds);
// FitPart for a part on a morphed UBE head (`ube`, same triangles as `ref`, the unmorphed UBE head): the unmorphed part
// (PartHeights::rest) is fitted to `ref`, follows the head's move from `ref` to `ube` (FollowHead), adds its own morph
// (`verts` - rest, CombineMoves), then FitPart on `ube`. A plain FitPart moves only along the normal and so loses the
// head's sideways moves (a brow angle slider on the head, not on the brows).
// `skin`: the real morphed UBE head for evened `ref` and `ube`, as FitPart's.
std::vector<Vector3> FitPartMorphed(const HeadSurface& ref, const HeadSurface& ube, const PartHeights& part,
                                    const std::vector<Vector3>& verts, float fadeStart, float fadeEnd, int smooth = 0,
                                    const HeadSurface* skin = nullptr);
// Offsets that lay lashes made for the vanilla head onto UBE's own lashes (`reference`), per eye (x < 0, x >= 0):
// each side's bounding box onto the reference side's. The vanilla head has closed lids and UBE open eyes, so the
// skin height does not place lashes. Zero for a side either shape lacks.
std::vector<Vector3> FitLashes(const std::vector<Vector3>& lashes, const std::vector<Vector3>& reference);
// Moves of bound points when the head (`tris`) goes from `from` to `to` (same vertex order): each point follows the
// move of its bound surface point, times its `follow`. A face slider moves the head every frame while it is dragged;
// this keeps the parts on it until a full fit can run.
std::vector<Vector3> FollowHead(const std::vector<HeadBinding>& bind, const std::vector<nifly::Triangle>& tris,
                                const std::vector<Vector3>& from, const std::vector<Vector3>& to);
// A followed part vertex: `own` is the move of the part's own chargen morph since the full fit, `head` the head's move
// under it. Most face sliders morph head and part alike, so along the head's move the larger of the two counts, not
// the sum; the rest of `own` (a brow angle the head lacks) is kept.
Vector3 CombineMoves(const Vector3& own, const Vector3& head);
// The shape with the most vertices (a head nif's head shape); nullptr if the nif has none.
nifly::NiShape* LargestShape(nifly::NifFile& nif);
// Head parts share the space of the head bone: .nif positions through the shape's skin-to-bone transform of
// kHeadBone (engine notes §12.3). Their stored global-to-skin transform is unreliable (identity in some mods).
inline constexpr const char* kHeadBone = "NPC Head [Head]";
// Empty if the shape is not skinned to kHeadBone.
std::vector<Vector3> HeadBoneVerts(nifly::NifFile& nif, nifly::NiShape* shape);
void SetHeadBoneVerts(nifly::NifFile& nif, nifly::NiShape* shape, const std::vector<Vector3>& verts);

// ---- Measuring ----
struct ShapeDistance {
    std::string shape;
    std::size_t verts = 0;
    bool byIndex = false;  // same topology: vertex i against vertex i; else nearest vertex
    float mean = 0.0f;
    float max = 0.0f;
};
ShapeDistance DistanceOf(const std::string& shape, const std::vector<Vector3>& a, const std::vector<Vector3>& b);
// Shapes matched by name, both in global space.
std::vector<ShapeDistance> Compare(const std::filesystem::path& a, const std::filesystem::path& b);

// ---- Figure: 3BA body morphs -> UBE body morphs (Spec D) ----
// The 3BA body as the official 3BA package installs it (engine notes §11.4).
inline constexpr const char* k3BAOsp = "SliderSets/SE 3BBB Amazing.osp";
inline constexpr const char* k3BASet = "CBBE 3BBB Body Amazing";
inline constexpr const char* k3BAShape = "3BA";

struct FigureOptions {
    float regularization = 0.01f;  // lambda relative to the mean diagonal of A^T A
    float lo = -2.0f;              // UBE slider bounds, calibrated (plugin [Figure] fMin/fMax); "n|p" sliders get
    float hi = 2.0f;               // [-hi, hi] (engine notes §11.5)
    std::size_t k = 8;             // neighbours for the transfer through the reference
    // The head does not follow body morphs: the torso's neck seam vertices (SliderBody::neck) count neckWeight times,
    // so the seam stays where the 3BA preset puts it.
    float neckWeight = 1000.0f;  // calibrated, docs/TESTING.md
    // Vertices nearer than neckReach to the seam count too, fading linearly from neckWeight to 1, so the neck below the
    // seam follows the 3BA target instead of bulging against the held seam.
    float neckReach = 4.0f;  // calibrated, docs/TESTING.md
};
struct FigureTable {
    std::vector<std::string> ube;  // UBE slider names, sorted
    std::vector<std::string> src;  // 3BA slider names, sorted
    std::vector<double> h;         // ube x ube, row-major: A^T A + lambda I
    std::vector<double> c;         // ube x src, row-major: A^T B
    std::vector<float> lo, hi;     // per UBE slider
    std::vector<double> nippleDiag;  // per UBE slider: its diagonal for the nipple stage, 0 if no nipple slider
    // 3BA sliders as offsets on the UBE body's vertices; only FigureError needs them, the plugin clears them.
    std::map<std::string, SparseDiff> transferred;
};
// `ube`: the UBE torso; `src`: the 3BA body; `ref`, `refOffsets`, `refSign`: the "3BA to UBE" reference as in Assets.
FigureTable BuildFigureTable(const SliderBody& ube, const SliderBody& src, const SliderBody& ref, const SparseDiff& refOffsets,
                             float refSign, const FigureOptions& options);
// `input`: morph name -> value summed over all keys but the plugin's own; only 3BA slider names count.
// Returns the values to set under the plugin's own key: the UBE slider totals, minus the input for names
// the UBE body has itself (those already act directly). Values below 1e-4 are left out.
std::map<std::string, float> ConvertFigure(const FigureTable& table, const std::map<std::string, float>& input, int iterations = 200);
// The morphs (name -> value, any names) come from a preset made for UBE: at least 10 sliders only UBE has, and more of
// them than sliders only 3BA has. Such morphs act on the UBE body as they are and must not be converted. On 198
// presets: UBE presets 35..129 UBE-only and no 3BA-only sliders, 3BA presets at most 2 UBE-only.
bool UbeNative(const FigureTable& table, const std::map<std::string, float>& morphs);
struct FigureErrorStat {
    float mean = 0.0f;         // per UBE vertex, game units
    float max = 0.0f;
    std::size_t atBound = 0;   // UBE sliders whose total sits on a bound
};
FigureErrorStat FigureError(const FigureTable& table, const SliderBody& ube, const std::map<std::string, float>& input,
                            const std::map<std::string, float>& output);

// ---- UV layout comparison (Spec C, foreign eyes) ----
// UVs and triangles of every shape, concatenated (both eyes). Indices are 32-bit across shapes.
struct UVLayout {
    std::vector<nifly::Vector2> uvs;
    std::vector<std::array<std::uint32_t, 3>> tris;
};
UVLayout ShapeLayout(nifly::NifFile& nif);
// Intersection over union of the rasterised UV coverage on [-0.25, 1.25]^2 (res x res cells). Blind to
// tessellation: a finer mesh of the same layout scores ~1. Triangles thinner than a cell may vanish
// (fine for eye meshes). 0 if either side has no triangles.
float UVLayoutIoU(const UVLayout& a, const UVLayout& b, int res = 128);

// ---- Fit Solve ----
// Armor fit by solving: all shapes of one outfit move from the 3BA reference body onto the UBE body in one system.
// Every point aims at its height over the skin (inner layers: at least kSolveGap), every shape keeps its form (ARAP).
// The choice (Fit), the report (FitReport) and the skin (FitSkin) stand before ConvertOptions.
inline constexpr float kSolveGap = 0.25f;         // minimum height of inner layers over the skin (as kLiftGap)
inline constexpr float kInnerLayer = 1.0f;        // a shape whose mean distance to the skin is below this is inner
inline constexpr float kBindFull = 1.0f;          // a point binds fully to the skin up to this distance
inline constexpr float kBindReach = 6.0f;         // and not at all from this distance on: shape keeping carries it
inline constexpr int kMaxSteps = 50;              // local/global steps per solve
inline constexpr float kStepTolerance = 0.001f;   // done when no point moved farther in one step
inline constexpr double kAnchor = 1e-6;           // pull of every point to its 3BA position: keeps the system regular
inline constexpr double kTargetStiffness = 10.0;  // pull of a fully bound point to its target over the skin
inline constexpr int kMaxActive = 20;             // re-solves while points come into the active set or held ones move
inline constexpr double kHardStiffness = 1e4;     // pull of an active point to its place kSolveGap over the skin
inline constexpr float kLayerGap = 0.05f;         // least height of a layer over the nearest point of the one below
inline constexpr float kActiveTolerance = 0.01f;  // an inner point is held once it lies this much under kSolveGap
inline constexpr float kSeamDistance = 0.001f;    // points closer than this in the 3BA original are one seam point
inline constexpr double kSeamStiffness = 1e4;     // spring between the points of a seam (rest length zero)
inline constexpr int kSmoothBridge = 40;          // Laplace steps of the skin under a bridge zone: spans folds
inline constexpr int kSmoothCover = 10;           // Laplace steps of the skin under a cover zone: smooths bulges
inline constexpr float kZoneWeaken = 0.8f;        // in a zone the binding is times 1 - kZoneWeaken * mask

struct FitShape {
    std::string name;
    std::vector<Vector3> verts;
    std::vector<nifly::Triangle> tris;
};
// A fixed body zone: a soft mask (0 to 1) on the skin's vertices. In a zone an inner layer aims at the smoothed skin
// (Bridge: kSmoothBridge steps, spans folds; Cover: kSmoothCover steps, smooths over bulges) plus kSolveGap, and every
// point binds weaker (kZoneWeaken).
enum class ZoneRule : std::uint8_t { Bridge, Cover };
struct Zone {
    std::string name;
    ZoneRule rule;
    std::vector<std::pair<std::uint32_t, float>> mask;  // skin vertex, weight
};
struct ZoneSet {
    std::vector<Zone> zones;
};
// The zones in `dir`: zones.ini maps each zone to its rule ("name=bridge" or "name=cover"; blank lines and lines
// starting with ';' or '#' are skipped), <name>.txt holds its mask, one "index<TAB>weight" line per vertex. Weights are
// clamped to 0..1; indices are kept as they are (the solver drops those beyond its skin). Without zones.ini: no zones
// and one warning. A zone with an unknown rule or a missing or broken mask file is left out with one warning.
ZoneSet LoadZones(const std::filesystem::path& dir, std::vector<std::string>& warnings);
// The skin's vertices after `steps` uniform Laplace steps: each vertex moves half way to the mean of its edge
// neighbours. Vertices on open edges stay fixed. Throws std::invalid_argument for a triangle index out of range.
std::vector<Vector3> SmoothSkin(const FitSkin& skin, int steps);
struct FitInput {
    std::vector<FitShape> shapes;     // global, as in the 3BA original
    const SliderBody* ref = nullptr;  // Assets::ref, base = 3BA, needs tris
    std::vector<Vector3> refUbe;      // ref.base + refSign * ref slider: the same topology on UBE
    const FitSkin* skin = nullptr;    // the real UBE skin (built torso, hands, feet)
    const ZoneSet* zones = nullptr;   // may be null
};
// Binds every point to the 3BA reference once; Solve then fits to any UBE reference of the same topology. The matrix
// factorization is kept across solves while its diagonal stays the same.
class FitSolver {
public:
    // Every point binds to its closest point on the 3BA reference: its height along the normal there changes, its
    // offset across the normal stays (a target in delta form); a point whose closest point lies on an open edge is not
    // bound. Inner shapes keep their height, but no less than kSolveGap; outer shapes keep their height over the inner
    // layer beneath them (they rise with it). A point pulls to its target, and is held, in proportion to its area
    // share (a third of its triangles' area) over the mean share of all points, so a densely meshed region or shape
    // does not outweigh a sparse one. Points closer than kSeamDistance (across shapes, or doubled inside one) are
    // joined by a seam spring.
    // Keeps a copy of the zones (indices into the skin given to Solve; those beyond it are dropped). Throws
    // std::invalid_argument without a reference, reference triangles, with a triangle index out of range or a point
    // that is not finite.
    explicit FitSolver(const FitInput& in);
    ~FitSolver();
    FitSolver(FitSolver&&) noexcept;
    FitSolver& operator=(FitSolver&&) noexcept;
    // `refUbe` parallel to the reference base; `start` (null: the 3BA points pulled toward their targets) per shape.
    // Points that end up in the skin, inner layers more than kActiveTolerance under kSolveGap, and points that lay over
    // the layer beneath them and now lie lower over it than then (up to kLayerGap; level parts never lift each other)
    // are held hard at that height over the skin and solved again (active set, at most kMaxActive times). Shapes less
    // than kLayerGap apart in mean height are one layer. Points over cut skin keep their own height. In zones the
    // targets and bindings change (ZoneRule); the hard condition stays with the real skin. Returns the solved points
    // per shape. Throws std::invalid_argument on a size mismatch, or (with points to solve) for a skin without
    // vertices or triangles.
    std::vector<std::vector<Vector3>> Solve(const std::vector<Vector3>& refUbe, const FitSkin& skin,
                                            const std::vector<std::vector<Vector3>>* start, FitReport& report);

private:
    friend FitReport MeasureFit(const FitInput& in, const std::vector<std::vector<Vector3>>& result);
    // The report for `result` (per shape) without ms and iterations.
    FitReport Measure(const std::vector<Vector3>& refUbe, const FitSkin& skin,
                      const std::vector<std::vector<Vector3>>& result) const;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};
// FitSolver(in).Solve(in.refUbe, *in.skin, nullptr, report); throws std::invalid_argument without a skin.
std::vector<std::vector<Vector3>> SolveFit(const FitInput& in, FitReport& report);
// The report for `result` (per shape) without ms and iterations; throws std::invalid_argument without a skin.
FitReport MeasureFit(const FitInput& in, const std::vector<std::vector<Vector3>>& result);
// Per shape of `shapes` (the 3BA original's armor shapes) the index of the same shape in a conversion's output `out`,
// found by name; its points correspond by vertex index, since neither fit cuts anything from armor shapes. The n-th
// shape of a name in `shapes` takes the n-th shape of that name in `out`. Throws std::runtime_error when one is missing
// or its vertex count differs.
std::vector<std::size_t> MatchShapes(const std::vector<FitShape>& shapes, const std::vector<FitShape>& out);

}  // namespace ubeconv

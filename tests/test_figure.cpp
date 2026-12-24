#include "check.h"
#include "ubeconv.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

using namespace ubeconv;

namespace {
    // Four far-apart vertices; the reference is the identity (same points, no offsets).
    SliderBody Body(std::map<std::string, SparseDiff> sliders) {
        SliderBody b;
        b.base = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}, {0, 0, 10}};
        b.normals.assign(4, Vector3(0, 0, 1));
        b.neck = {3};
        b.sliders = std::move(sliders);
        return b;
    }

    FigureTable Table(const SliderBody& ube, const SliderBody& src, FigureOptions o = {}) {
        o.regularization = 1e-6f;
        const auto ref = Body({});
        return BuildFigureTable(ube, src, ref, {}, 1.0f, o);
    }

    float Get(const std::map<std::string, float>& m, const std::string& k) {
        const auto it = m.find(k);
        return it == m.end() ? 0.0f : it->second;
    }
}

TEST(Figure_SameShapeMapsOneToOne) {
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}, {"U2", {{1, Vector3(0, 1, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto t = Table(ube, src);
    const auto out = ConvertFigure(t, {{"S1", 0.5f}});
    CHECK_NEAR(Get(out, "U1"), 0.5f, 1e-3f);
    CHECK(!out.contains("U2"));
    const auto err = FigureError(t, ube, {{"S1", 0.5f}}, out);
    CHECK(err.max < 1e-3f);
}

TEST(Figure_BoundsHold) {
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    FigureOptions o;
    o.lo = 0.0f;
    o.hi = 1.0f;
    const auto out = ConvertFigure(Table(ube, src, o), {{"S1", 3.0f}});
    CHECK_NEAR(Get(out, "U1"), 1.0f, 1e-6f);  // hi = 1
}

TEST(Figure_TwoSidedSliderGoesNegative) {
    const auto ube = Body({{"Size n|p", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(-1, 0, 0)}}}});
    const auto out = ConvertFigure(Table(ube, src), {{"S1", 0.5f}});
    CHECK_NEAR(Get(out, "Size n|p"), -0.5f, 1e-3f);
}

TEST(Figure_SharedNameIsNotCountedTwice) {
    // The UBE body has "S1" itself: the input already acts on it directly.
    const auto ube = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto out = ConvertFigure(Table(ube, src), {{"S1", 0.5f}});
    CHECK(std::abs(Get(out, "S1")) < 1e-3f);
}

TEST(Figure_UbeOnlyInputIsLeftAlone) {
    // A UBE slider the user set in RaceMenu is not 3BA input and is not subtracted.
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto out = ConvertFigure(Table(ube, src), {{"S1", 0.5f}, {"U1", 0.3f}});
    CHECK_NEAR(Get(out, "U1"), 0.5f, 1e-3f);
}

TEST(Figure_NeckWeightKeepsTheTopStill) {
    // U1 moves vertex 0 and the neck vertex 3 alike; the 3BA slider moves only vertex 0. Unweighted, least squares
    // splits the difference (0.5); with the neck weighted, the top stays nearly still.
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}, {3, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    FigureOptions plain;
    plain.neckWeight = 1.0f;
    plain.neckReach = 0.0f;
    CHECK_NEAR(Get(ConvertFigure(Table(ube, src, plain), {{"S1", 1.0f}}), "U1"), 0.5f, 1e-3f);
    FigureOptions neck;
    neck.neckWeight = 50.0f;
    neck.neckReach = 0.0f;
    CHECK(Get(ConvertFigure(Table(ube, src, neck), {{"S1", 1.0f}}), "U1") < 0.05f);
}

TEST(Figure_NeckReachHoldsTheNeckBelowTheSeam) {
    // U1 moves vertex 0 (10 from the neck vertex 3) and vertex 1 (14.1 from it) alike; the 3BA slider moves only
    // vertex 1. Within a reach of 12, vertex 0 counts about 168 times, so U1 stays nearly 0 instead of 0.5.
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}, {1, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{1, Vector3(1, 0, 0)}}}});
    FigureOptions o;
    o.neckWeight = 1000.0f;
    o.neckReach = 0.0f;
    CHECK_NEAR(Get(ConvertFigure(Table(ube, src, o), {{"S1", 1.0f}}), "U1"), 0.5f, 1e-3f);
    o.neckReach = 12.0f;
    CHECK(Get(ConvertFigure(Table(ube, src, o), {{"S1", 1.0f}}), "U1") < 0.05f);
}

TEST(Figure_BeyondThe3BABodyNothingMoves) {
    // A hand vertex 4 the 3BA body does not have (the reference does). Wrist moves the wrist vertex 1 and the hand
    // alike, Arm only the wrist; the 3BA slider moves the wrist. Arm alone matches without touching the hand.
    auto ube = Body({{"Wrist", {{1, Vector3(1, 0, 0)}, {4, Vector3(1, 0, 0)}}}, {"Arm", {{1, Vector3(1, 0, 0)}}}});
    ube.base.push_back({30, 0, 0});
    ube.normals.push_back({0, 0, 1});
    const auto src = Body({{"S1", {{1, Vector3(1, 0, 0)}}}});
    auto ref = Body({});
    ref.base = ube.base;
    ref.normals = ube.normals;
    FigureOptions o;
    o.regularization = 1e-6f;
    o.neckReach = 0.0f;
    const auto out = ConvertFigure(BuildFigureTable(ube, src, ref, {}, 1.0f, o), {{"S1", 0.5f}});
    CHECK(std::abs(Get(out, "Wrist")) < 0.02f);
    CHECK_NEAR(Get(out, "Arm"), 0.5f, 0.02f);
}

TEST(Figure_UbePresetIsRecognised) {
    std::map<std::string, SparseDiff> ubeSliders{{"S1", {{0, Vector3(1, 0, 0)}}}};
    std::map<std::string, float> ubePreset{{"S1", 0.5f}};
    for (int i = 0; i < 10; ++i) {
        ubeSliders["U" + std::to_string(i)] = {{0, Vector3(1, 0, 0)}};
        ubePreset["U" + std::to_string(i)] = 0.3f;
    }
    const auto t = Table(Body(ubeSliders), Body({{"S1", {{0, Vector3(1, 0, 0)}}}, {"S2", {{1, Vector3(1, 0, 0)}}}}));
    CHECK(UbeNative(t, ubePreset));
    // A 3BA preset with two UBE-only sliders, as one in the calibration set.
    CHECK(!UbeNative(t, {{"S1", 0.5f}, {"S2", 0.2f}, {"U0", 0.8f}, {"U1", 0.4f}}));
    ubePreset["U9"] = 0.0f;  // nine set: too few
    CHECK(!UbeNative(t, ubePreset));
}

TEST(Figure_NoInputNoMorphs) {
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto t = Table(ube, src);
    CHECK(ConvertFigure(t, {}).empty());
    CHECK(ConvertFigure(t, {{"Unknown", 1.0f}}).empty());
}

TEST(Figure_BuildDefaultsComeBackBlendedByWeight) {
    // 3BA AnkleSize: small="100" big="0". OBody NG 5.3.3 sends preset minus that default; the built body has it.
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    auto src = Body({{"AnkleSize", {{0, Vector3(1, 0, 0)}}}, {"NeckSeam", {{3, Vector3(1, 0, 0)}}}, {"S2", {{1, Vector3(1, 0, 0)}}}});
    src.defaults = {{"AnkleSize", {1.0f, 0.0f}}, {"NeckSeam", {1.0f, 0.0f}}};
    src.hidden = {"NeckSeam"};  // a helper slider no preset sets: OBody leaves it alone
    const auto t = Table(ube, src);
    CHECK(t.defaults.size() == 1 && t.defaults.contains("AnkleSize"));
    // AnkleSize 0 in the preset: OBody sends -1 at weight 0, the built body shows 0.
    CHECK(WithBuildDefaults(t, {{"AnkleSize", -1.0f}}, 0.0f).empty());
    CHECK_NEAR(Get(WithBuildDefaults(t, {{"AnkleSize", -0.5f}}, 0.5f), "AnkleSize"), 0.0f, 1e-6f);
    const auto other = WithBuildDefaults(t, {{"S2", 0.3f}}, 0.25f);
    CHECK_NEAR(Get(other, "AnkleSize"), 0.75f, 1e-6f);
    CHECK_NEAR(Get(other, "S2"), 0.3f, 1e-6f);
    CHECK(WithBuildDefaults(t, {}, 0.0f).empty());  // no 3BA morphs: nothing to convert
}

TEST(ReadPresets_BigAndSmallValues) {
    const auto file = std::filesystem::temp_directory_path() / "ubeconv_presets.xml";
    {
        std::ofstream out(file);
        out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<SliderPresets>\n"
               "  <Preset name=\"P\" set=\"CBBE 3BBB Body Amazing\">\n"
               "    <Group name=\"3BA\"/>\n"
               "    <SetSlider name=\"Breasts\" size=\"small\" value=\"20\"/>\n"
               "    <SetSlider name=\"Breasts\" size=\"big\" value=\"40\"/>\n"
               "  </Preset>\n</SliderPresets>\n";
    }
    const auto presets = ReadPresets(file);
    CHECK(presets.size() == 1);
    CHECK(presets[0].name == "P");
    CHECK(presets[0].set == "CBBE 3BBB Body Amazing");
    CHECK_NEAR(presets[0].smallValues.at("Breasts"), 0.2f, 1e-6f);
    CHECK_NEAR(presets[0].bigValues.at("Breasts"), 0.4f, 1e-6f);
    std::filesystem::remove(file);
}

TEST(Figure_NippleSlidersMapOntoNippleSlidersOnly) {
    // A strong body slider sets the regularization; the small UBE nipple slider fits vertex 1 exactly.
    const auto ube = Body({{"U1", {{0, Vector3(3, 0, 0)}}}, {"NippleFlatten", {{1, Vector3(0.1f, 0, 0)}}}});
    const auto src = Body({{"NipBGone", {{1, Vector3(0.1f, 0, 0)}}}, {"Breasts", {{1, Vector3(0.1f, 0, 0)}}}});
    FigureOptions o;  // default regularization
    const auto t = BuildFigureTable(ube, src, Body({}), {}, 1.0f, o);
    CHECK(Get(ConvertFigure(t, {{"NipBGone", 1.0f}}), "NippleFlatten") > 0.85f);
    // A body slider does not reach for it: its misfit there is not made up at the nipple.
    CHECK(Get(ConvertFigure(t, {{"Breasts", 1.0f}}), "NippleFlatten") < 0.3f);
}

TEST(Figure_TheSurfaceCountsMoreThanSlidingAlongIt) {
    // The normal is z. The 3BA slider lifts the vertex; U1 lifts it and drags it along the skin as far. Sliding does not
    // show, so U1 comes close to the full height (1 / (1 + 0.1)) instead of the halfway point.
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 1)}}}});
    const auto src = Body({{"S1", {{0, Vector3(0, 0, 1)}}}});
    CHECK_NEAR(Get(ConvertFigure(Table(ube, src), {{"S1", 1.0f}}), "U1"), 0.909f, 1e-2f);
}

#include "check.h"
#include "ubeconv.h"

#include <cmath>
#include <filesystem>
#include <fstream>

using namespace ubeconv;

namespace {
    // Four far-apart vertices; the reference is the identity (same points, no offsets).
    SliderBody Body(std::map<std::string, SparseDiff> sliders) {
        SliderBody b;
        b.base = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}, {0, 0, 10}};
        b.normals.assign(4, Vector3(0, 0, 1));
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

TEST(Figure_NoInputNoMorphs) {
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto t = Table(ube, src);
    CHECK(ConvertFigure(t, {}).empty());
    CHECK(ConvertFigure(t, {{"Unknown", 1.0f}}).empty());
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

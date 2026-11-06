// Measures how one armor fits the UBE body, outside the game (spec "armor fit Solve", section 5): converts a 3BA nif with
// Fast and/or Solve into a new folder below the temp folder and prints per fit the points in the skin, the height error,
// the stretch (MeasureFit over the output's armor shapes against the skin) and the time. With a BodySlide preset also
// the points in the skin under that preset, and per slider at 1. Writes only below the temp folder.
#include "Pipeline.h"
#include "mo2.h"
#include "ubeconv.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fs = std::filesystem;
using namespace ubeconv;

namespace {
    // Every shape of `nif` in nif order, global; `armorOnly`: only the armor shapes, the ones Convert fits.
    std::vector<FitShape> Shapes(nifly::NifFile& nif, bool armorOnly) {
        std::vector<FitShape> out;
        for (auto* s : nif.GetShapes()) {
            if (armorOnly && ClassifyShape(nif, s) != PartKind::Armor) continue;
            FitShape shape{s->name.get(), GlobalVerts(nif, s), {}};
            s->GetTriangles(shape.tris);
            out.push_back(std::move(shape));
        }
        return out;
    }

    struct Run {
        std::string fit;  // as asked for: "fast" or "solve"
        ConvertReport report;
        double ms = 0.0;  // the conversion
        // Per armor shape of the original: the output's points, and its morphs from the .tri as global offsets.
        std::vector<std::vector<Vector3>> points;
        std::vector<std::map<std::string, SparseDiff>> morphs;
    };

    // The output's points in the skin under `values` (slider -> value): the skin gets value * the UBE slider, every
    // armor shape value * its morph.
    std::size_t InsideUnder(FitInput in, const Run& run, const SliderBody& ube, const std::map<std::string, float>& values) {
        auto skin = run.report.skin;
        auto points = run.points;
        for (const auto& [name, value] : values) {
            if (value == 0.0f) continue;
            if (const auto it = ube.sliders.find(name); it != ube.sliders.end())
                for (const auto& [i, d] : it->second)
                    if (i < skin.base.size()) skin.base[i] += d * value;
            for (std::size_t s = 0; s < points.size(); ++s)
                if (const auto it = run.morphs[s].find(name); it != run.morphs[s].end())
                    for (const auto& [i, d] : it->second)
                        if (i < points[s].size()) points[s][i] += d * value;
        }
        in.skin = &skin;
        return MeasureFit(in, points).inside;
    }
}  // namespace

int FitCheck(int argc, char** argv) {
    if (argc < 3 || argv[2][0] == '-') throw std::runtime_error("fitcheck needs the 3BA nif first");
    const fs::path source = argv[2];
    fs::path mo2, presetFile;
    std::string profile, presetName, fitValue = "both";
    std::vector<fs::path> data;  // Data-like folders, first wins; with --mo2 above every mod
    for (int i = 3; i < argc; i += 2) {
        if (i + 1 >= argc) throw std::runtime_error(std::string("missing value for ") + argv[i]);
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) data.emplace_back(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--fit")) fitValue = argv[i + 1];
        else if (!std::strcmp(argv[i], "--preset")) presetFile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--name")) presetName = argv[i + 1];
        else throw std::runtime_error(std::string("unknown option ") + argv[i]);
    }
    if (mo2.empty() ? data.empty() : profile.empty())
        throw std::runtime_error("fitcheck needs --mo2 and --profile, or --data");
    if (!presetName.empty() && presetFile.empty()) throw std::runtime_error("--name needs --preset");
    std::vector<std::pair<std::string, Fit>> fits;
    if (fitValue == "both") fits = {{"fast", Fit::Fast}, {"solve", Fit::Solve}};
    else fits = {{fitValue, ParseFit(fitValue)}};

    auto roots = data;
    if (!mo2.empty())
        for (auto& r : Mo2Roots(mo2, profile, Mo2GameData(mo2))) roots.push_back(std::move(r));
    std::vector<fs::path> bs;
    for (const auto& r : roots) {
        std::error_code ec;
        if (fs::is_directory(r / "CalienteTools" / "BodySlide", ec)) bs.push_back(r / "CalienteTools" / "BodySlide");
    }
    std::printf("%zu data roots, %zu with BodySlide data\n", roots.size(), bs.size());
    const auto assets = LoadAssets(bs);

    // The output folder, new for every run.
    const auto dir = fs::temp_directory_path() /
                     ("ubeconv-fitcheck-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count()));
    fs::create_directories(dir);
    const UBEComp::Pipeline::ProjectIndex noProjects;
    const auto env = MakeEnv(roots, dir, *assets, noProjects);
    const auto zones = ModZones(env);
    // The weight variant as the file name says (BodySlide's _0/_1): the user's built torso and the preset values.
    const auto stem = source.stem().string();
    const int variant = stem.ends_with("_0") ? 0 : 1;
    const auto built = env.resolve(fs::path("meshes") / "!UBE" / "Body" / ("femalebody_tangent_" + std::to_string(variant) + ".nif"));
    std::printf("%zu zones, variant _%d, built torso: %s\noutput: %s\n", zones.zones.size(), variant,
                built.empty() ? "none" : PathText(built).c_str(), PathText(dir).c_str());

    nifly::NifFile original;
    if (original.Load(source) != 0) throw std::runtime_error("cannot load " + PathText(source));
    FitInput in;
    in.shapes = Shapes(original, true);
    if (in.shapes.empty()) throw std::runtime_error("no armor shapes in " + PathText(source));
    in.ref = &assets->ref;
    in.refUbe = RefOnUbe(*assets);
    in.zones = &zones;

    std::vector<Run> runs;
    std::printf("%-6s %7s %16s %12s %11s %8s\n", "fit", "inside", "meanHeightError", "meanStretch", "maxStretch", "ms");
    for (const auto& [name, fit] : fits) {
        Run run;
        run.fit = name;
        const auto nif = dir / (stem + "_" + name + ".nif"), tri = dir / (stem + "_" + name + ".tri");
        ConvertOptions opt;
        opt.bodyTriPath = stem + ".tri";
        opt.builtTorso = built;
        opt.fit = fit;
        opt.zones = &zones;
        opt.keepSkin = true;
        const auto t0 = std::chrono::steady_clock::now();
        run.report = Convert(*assets, source, nif, tri, opt);
        run.ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();

        nifly::NifFile out;
        if (out.Load(nif) != 0) throw std::runtime_error("cannot load " + PathText(nif));
        const auto outShapes = Shapes(out, false);
        const auto match = MatchShapes(in.shapes, outShapes);
        const auto triShapes = ReadTri(tri);
        std::map<std::string, int> names;  // the .tri names its shapes: a doubled name takes the first one's morphs
        for (const auto& s : outShapes) ++names[s.name];
        for (const auto& [n, count] : names)
            if (count > 1) std::fprintf(stderr, "warning: %d output shapes named %s, their morphs are looked up by name\n", count, n.c_str());
        for (const auto m : match) {
            run.points.push_back(outShapes[m].verts);
            auto& morphs = run.morphs.emplace_back();
            const auto ts = std::ranges::find(triShapes, outShapes[m].name, &TriShape::name);
            if (ts == triShapes.end()) continue;
            auto* shape = out.GetShapes()[m];
            for (const auto& morph : ts->morphs)
                for (const auto& [i, d] : morph.diff) morphs[morph.name][i] = OffsetToGlobal(out, shape, d);
        }
        const auto as = run.report.fit == name ? std::string() : "  (" + run.report.fit + ")";
        if (run.report.skin.base.empty()) {
            std::printf("%-6s no skin to measure%s\n", name.c_str(), as.c_str());
            continue;
        }
        in.skin = &run.report.skin;
        const auto m = MeasureFit(in, run.points);
        std::printf("%-6s %7zu %16.4f %12.4f %11.4f %8.0f%s\n", name.c_str(), m.inside, m.meanHeightError, m.meanStretch,
                    m.maxStretch, run.ms, as.c_str());
        runs.push_back(std::move(run));
    }
    in.skin = nullptr;  // InsideUnder sets its own
    if (presetFile.empty()) return 0;

    const auto presets = ReadPresets(presetFile);
    const auto preset = std::ranges::find_if(presets, [&](const BodyPreset& p) { return p.name == presetName || (presetName.empty() && presets.size() == 1); });
    if (preset == presets.end())
        throw std::runtime_error(presetName.empty() ? "the preset file holds several presets: name one with --name"
                                                    : "no preset " + presetName + " in " + PathText(presetFile));
    const auto& values = variant == 0 ? preset->smallValues : preset->bigValues;
    std::vector<std::string> sliders;
    for (const auto& [slider, value] : values)
        if (value != 0.0f) sliders.push_back(slider);
    const auto onSkin = std::ranges::count_if(sliders, [&](const std::string& n) { return assets->ube.sliders.contains(n); });
    std::printf("\npreset %s, %s values, %zu sliders set, %zu of them in the UBE skin\n", preset->name.c_str(),
                variant == 0 ? "small" : "big", sliders.size(), static_cast<std::size_t>(onSkin));
    for (const auto& run : runs) {
        const auto inTri = std::ranges::count_if(sliders, [&](const std::string& n) {
            return std::ranges::any_of(run.morphs, [&](const auto& m) { return m.contains(n); });
        });
        std::printf("%-6s %zu of them in the .tri\n", run.fit.c_str(), static_cast<std::size_t>(inTri));
    }
    for (const auto& run : runs) std::printf("%-6s inside %zu\n", run.fit.c_str(), InsideUnder(in, run, assets->ube, values));
    for (const auto& run : runs) {
        std::vector<std::pair<std::size_t, std::string>> rows;
        for (const auto& slider : sliders) rows.emplace_back(InsideUnder(in, run, assets->ube, {{slider, 1.0f}}), slider);
        std::ranges::sort(rows, [](const auto& a, const auto& b) { return a.first != b.first ? a.first > b.first : a.second < b.second; });
        std::printf("%s, inside per slider at 1, worst %zu of %zu:\n", run.fit.c_str(), std::min<std::size_t>(rows.size(), 10), rows.size());
        for (std::size_t i = 0; i < rows.size() && i < 10; ++i) std::printf("  %6zu  %s\n", rows[i].first, rows[i].second.c_str());
    }
    return 0;
}

// Calibration for Spec D: converts every 3BA/CBBE BodySlide preset of an MO2 profile and reports the fit.
#include "ubeconv.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace ubeconv;

std::vector<fs::path> Mo2Roots(const fs::path& mo2, const std::string& profile, const fs::path& gameData);  // dryrun.cpp

namespace {
    // The converted UBE body against the 3BA target: largest move of the neck vertices, mean move along the normal.
    struct Shape {
        float neckUbe = 0, neck3ba = 0, shrinkUbe = 0, shrink3ba = 0;
    };
    Shape Measure(const FigureTable& t, const SliderBody& ube, const std::map<std::string, float>& input,
                  const std::map<std::string, float>& output, const std::vector<std::uint32_t>& neck) {
        std::vector<Vector3> got(ube.base.size()), want(ube.base.size());
        for (std::size_t i = 0; i < t.ube.size(); ++i) {
            const auto& name = t.ube[i];
            float total = 0.0f;
            if (const auto it = output.find(name); it != output.end()) total += it->second;
            if (std::ranges::binary_search(t.src, name)) {
                if (const auto it = input.find(name); it != input.end()) total += it->second;
            }
            const auto slider = ube.sliders.find(name);  // the torso alone: hand and feet sliders are left out
            if (total == 0.0f || slider == ube.sliders.end()) continue;
            for (const auto& [v, d] : slider->second)
                if (v < got.size()) got[v] += d * total;
        }
        for (const auto& [name, value] : input) {
            const auto it = t.transferred.find(name);
            if (it == t.transferred.end()) continue;
            for (const auto& [v, d] : it->second)
                if (v < want.size()) want[v] += d * value;
        }
        Shape r;
        for (const auto v : neck) {
            r.neckUbe = std::max(r.neckUbe, got[v].length());
            r.neck3ba = std::max(r.neck3ba, want[v].length());
        }
        for (std::size_t v = 0; v < got.size(); ++v) {
            r.shrinkUbe += got[v].dot(ube.normals[v]);
            r.shrink3ba += want[v].dot(ube.normals[v]);
        }
        r.shrinkUbe /= static_cast<float>(got.size());
        r.shrink3ba /= static_cast<float>(got.size());
        return r;
    }

    std::string Quote(const std::string& s) {
        std::string q = "\"";
        for (const char c : s) q += c == '"' ? std::string("\"\"") : std::string(1, c);
        return q + "\"";
    }
}

int Morphs(int argc, char** argv) {
    fs::path mo2, gameData, out;
    std::string profile;
    std::vector<fs::path> data;  // --extra folders first, above every mod
    FigureOptions opt;
    fs::path preset;
    float presetWeight = 1.0f;
    bool refit = false;
    for (int i = 2; i < argc; ++i)
        if (!std::strcmp(argv[i], "--refit")) refit = true;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--refit")) {
            --i;
            continue;
        }
        if (!std::strcmp(argv[i], "--preset")) preset = argv[i + 1];
        else if (!std::strcmp(argv[i], "--weight")) presetWeight = std::stof(argv[i + 1]);
        else
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) gameData = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!std::strcmp(argv[i], "--extra")) data.emplace_back(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--reg")) opt.regularization = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--min")) opt.lo = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--max")) opt.hi = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--neck")) opt.neckWeight = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--reach")) opt.neckReach = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--slide")) opt.slide = std::stof(argv[i + 1]);
        else throw std::runtime_error(std::string("unknown option ") + argv[i]);
    }
    if (mo2.empty() || profile.empty() || gameData.empty() || out.empty())
        throw std::runtime_error("morphs needs --mo2, --profile, --data and --out");
    for (auto& r : Mo2Roots(mo2, profile, gameData)) data.push_back(std::move(r));
    std::vector<fs::path> bodySlide;
    for (const auto& r : data) bodySlide.push_back(r / "CalienteTools" / "BodySlide");

    const auto start = std::chrono::steady_clock::now();
    const auto assets = LoadAssets(bodySlide);
    const auto src = LoadSliderBody(bodySlide, k3BAOsp, k3BASet, k3BAShape);
    const auto table = BuildFigureTable(assets->ube, src, assets->ref, assets->ref.sliders.at(assets->refSlider),
                                        assets->refSign, opt);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("table: %zu 3BA sliders -> %zu UBE sliders, %.1f s\n", table.src.size(), table.ube.size(), seconds);

    // --preset: one preset as the game gets it (optionally with OBody's clothed refit), converted and written as a
    // UBE preset for `morphclip`.
    if (!preset.empty()) {
        const auto p = ReadPresets(preset).at(0);
        std::map<std::string, float> input;
        for (const auto& [k, v] : p.smallValues) input[k] += v * (1.0f - presetWeight);
        for (const auto& [k, v] : p.bigValues) input[k] += v * presetWeight;
        if (refit) {
            // OBody NG GenerateClotheSliders, as logged in STATUS.md item 12; the zero sliders cancel the preset.
            for (const auto& [k, v] : std::map<std::string, float>{{"NipBGone", 1.0f}, {"AreolaSize", -0.3f}, {"NipplePerkManga", -0.25f},
                                                                    {"NavelEven", 1.0f}, {"Butt", -0.05f}, {"AppleCheeks", -0.05f}})
                input[k] += v;
            input.erase("ButtDimples");
            input.erase("ButtUnderFold");
        }
        std::map<std::string, float> src;
        for (const auto& [k, v] : input)
            if (std::ranges::binary_search(table.src, k)) src[k] = v;
        auto ube = ConvertFigure(table, src);
        for (const auto& [k, v] : input)  // a 3BA name that is a UBE slider too reaches the UBE body directly
            if (std::ranges::binary_search(table.ube, k)) ube[k] += v;
        std::ofstream xml(out);
        if (!xml) throw std::runtime_error("cannot write " + PathText(out));
        xml << "<SliderPresets>\n<Preset name=\"" << p.name << " (UBE)\" set=\"UBE\">\n";
        for (const auto& [k, v] : ube)
            for (const char* size : {"small", "big"})
                xml << "<SetSlider name=\"" << k << "\" size=\"" << size << "\" value=\"" << v * 100.0f << "\"/>\n";
        xml << "</Preset>\n</SliderPresets>\n";
        std::printf("%s: %zu 3BA values -> %zu UBE values -> %s\n", p.name.c_str(), src.size(), ube.size(), PathText(out).c_str());
        return 0;
    }

    std::ofstream csv(out);
    if (!csv) throw std::runtime_error("cannot write " + PathText(out));
    csv << "file,preset,set,weight,inputs,meanError,maxError,atBound,neckUbe,neck3ba,shrinkUbe,shrink3ba\n";
    const auto& neck = assets->torso.neck;  // the neck seam (TopSeam)
    {
        float lo = 1e9f, hi = -1e9f;
        for (const auto v : neck) lo = std::min(lo, assets->torso.base[v].z), hi = std::max(hi, assets->torso.base[v].z);
        std::printf("neck seam vertices %zu, z %.2f..%.2f\n", neck.size(), lo, hi);
    }
    std::set<fs::path> seen;  // first root wins, as in the game's Data view
    std::size_t count = 0, native = 0;
    double meanSum = 0.0;
    float worst = 0.0f;
    for (const auto& r : bodySlide) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(r / "SliderPresets", ec)) {
            if (e.path().extension() != ".xml" || !seen.insert(e.path().filename()).second) continue;
            std::vector<BodyPreset> presets;
            try {
                presets = ReadPresets(e.path());
            } catch (const std::exception& ex) {
                std::fprintf(stderr, "skip %s: %s\n", PathText(e.path().filename()).c_str(), ex.what());
                continue;
            }
            for (const auto& p : presets) for (const int weight : {0, 100}) {
                std::map<std::string, float> input;
                for (const auto& [name, value] : weight ? p.bigValues : p.smallValues)
                    if (std::ranges::binary_search(table.src, name)) input[name] = value;
                if (input.empty()) continue;
                if (UbeNative(table, weight ? p.bigValues : p.smallValues)) {
                    ++native;
                    continue;
                }
                const auto output = ConvertFigure(table, input);
                const auto err = FigureError(table, assets->torso, input, output);  // torso error, as before hands and feet joined
                const auto m = Measure(table, assets->torso, input, output, neck);
                csv << Quote(PathText(e.path().filename())) << ',' << Quote(p.name) << ',' << Quote(p.set) << ',' << weight << ','
                    << input.size() << ',' << err.mean << ',' << err.max << ',' << err.atBound << ',' << m.neckUbe << ','
                    << m.neck3ba << ',' << m.shrinkUbe << ',' << m.shrink3ba << '\n';
                ++count;
                meanSum += err.mean;
                worst = std::max(worst, err.max);
            }
        }
    }
    std::printf("%zu presets, mean error %.4f, worst %.4f, %zu made for UBE skipped\n", count, count ? meanSum / count : 0.0,
                worst, native);
    return 0;
}

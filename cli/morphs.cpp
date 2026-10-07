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
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) gameData = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!std::strcmp(argv[i], "--extra")) data.emplace_back(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--reg")) opt.regularization = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--min")) opt.lo = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--max")) opt.hi = std::stof(argv[i + 1]);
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
    const auto table = BuildFigureTable(assets->torso, src, assets->ref, assets->ref.sliders.at(assets->refSlider),
                                        assets->refSign, opt);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("table: %zu 3BA sliders -> %zu UBE sliders, %.1f s\n", table.src.size(), table.ube.size(), seconds);

    std::ofstream csv(out);
    if (!csv) throw std::runtime_error("cannot write " + PathText(out));
    csv << "file,preset,set,inputs,meanError,maxError,atBound\n";
    std::set<fs::path> seen;  // first root wins, as in the game's Data view
    std::size_t count = 0;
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
            for (const auto& p : presets) {
                std::map<std::string, float> input;
                for (const auto& [name, value] : p.bigValues)
                    if (std::ranges::binary_search(table.src, name)) input[name] = value;
                if (input.empty()) continue;
                const auto output = ConvertFigure(table, input);
                const auto err = FigureError(table, assets->torso, input, output);
                csv << Quote(PathText(e.path().filename())) << ',' << Quote(p.name) << ',' << Quote(p.set) << ','
                    << input.size() << ',' << err.mean << ',' << err.max << ',' << err.atBound << '\n';
                ++count;
                meanSum += err.mean;
                worst = std::max(worst, err.max);
            }
        }
    }
    std::printf("%zu presets, mean error %.4f, worst %.4f\n", count, count ? meanSum / count : 0.0, worst);
    return 0;
}

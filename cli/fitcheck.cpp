// Converts the armors of a list and measures how each sits on the UBE body compared with its 3BA original: at rest,
// with presets and in simple poses (core/FitMeasure.h). Writes only below --out.
#include "FitMeasure.h"
#include "Logic.h"
#include "Pipeline.h"
#include "Seh.h"
#include "mo2.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace Logic = UBEComp::Logic;
namespace Pipeline = UBEComp::Pipeline;
using namespace ubeconv;

namespace {
    using Clock = std::chrono::steady_clock;
    long long Ms(Clock::time_point since) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count();
    }

    // The converted mesh with the preset's sliders worked in, for pictures.
    void SavePreset(const fs::path& in, const fs::path& tri, const FitPreset& preset, const fs::path& out) {
        nifly::NifFile nif;
        if (nif.Load(in) != 0) throw std::runtime_error("cannot load " + PathText(in));
        const auto morphs = ReadTri(tri);
        for (auto* s : nif.GetShapes()) {
            const auto it = std::ranges::find(morphs, s->name.get(), &TriShape::name);
            const auto* rest = nif.GetVertsForShape(s);
            if (it == morphs.end() || !rest) continue;
            auto verts = *rest;
            for (const auto& m : it->morphs)
                if (const auto v = preset.values.find(m.name); v != preset.values.end())
                    for (const auto& [i, d] : m.diff)
                        if (i < verts.size()) verts[i] += d * v->second;
            nif.SetVertsForShape(s, verts);
        }
        if (nif.Save(out) != 0) throw std::runtime_error("cannot save " + PathText(out));
    }

    std::vector<std::string> States() {
        std::vector<std::string> out{"rest", "preset"};
        for (const auto& p : FitPoses()) out.push_back(p.name);
        return out;
    }

    std::string Cells(const FitScore& s) {
        std::string out;
        const auto add = [&](auto v) { out += std::to_string(v) + ','; };
        for (const auto& state : States()) {
            const auto it = s.newSkin.find(state);
            it != s.newSkin.end() ? add(it->second) : void(out += ',');
        }
        for (int c = 0; c < 2; ++c) add(s.stretched[c]), add(s.maxStretch[c]), add(s.creases[c]);
        add(s.swapped), add(s.standOff);
        return out;
    }
}  // namespace

int FitCheck(int argc, char** argv) {
    fs::path mo2, gameData, out, list;
    std::string profile;
    std::vector<FitPreset> presets;
    for (int i = 2; i < argc; i += 2) {
        if (i + 1 >= argc) throw std::runtime_error(std::string("missing value for ") + argv[i]);
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) gameData = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!std::strcmp(argv[i], "--list")) list = argv[i + 1];
        else if (!std::strcmp(argv[i], "--preset")) {
            const auto arg = Logic::ParsePresetArg(argv[i + 1]);
            if (!arg) throw std::runtime_error(std::string("--preset needs <xml>:<weight 0..100>, not ") + argv[i + 1]);
            for (auto& p : LoadFitPresets(arg->first, arg->second)) presets.push_back(std::move(p));
        } else throw std::runtime_error(std::string("unknown option ") + argv[i]);
    }
    if (mo2.empty() || profile.empty() || gameData.empty() || out.empty() || list.empty())
        throw std::runtime_error("fitcheck needs --mo2, --profile, --data, --out and --list");
    const auto meshes = ReadMeshList(list);

    const auto roots = Mo2Roots(mo2, profile, gameData);
    const auto bs = BodySlideRoots(roots);
    const auto assets = LoadAssets(bs);
    std::size_t sets = 0, bad = 0;
    const auto projects = Pipeline::IndexProjects(bs, sets, bad);
    auto env = MakeEnv(roots, out / "meshes", *assets, projects);
    env.convertUnknown = true;

    fs::create_directories(out);
    std::ofstream csv(out / "fitcheck.csv", std::ios::trunc);
    csv << "n,mesh,fit,";
    for (const auto& s : States()) csv << "skin_" << s << ',';
    csv << "stretched_rest,max_rest,creases_rest,stretched_preset,max_preset,creases_preset,swapped,standoff,ms,ms_measure,note\n";
    int n = 0;
    for (const auto& mesh : meshes) {
        ++n;
        auto t0 = Clock::now();
        const auto r = Pipeline::ConvertMesh(env, mesh, {}, true);
        const auto ms = Ms(t0);
        std::string note = r.detail, cells(std::ranges::count(Cells({}), ','), ',');
        t0 = Clock::now();
        if (r.outcome != Pipeline::Outcome::Converted) {
            note = std::string(Pipeline::OutcomeText(r.outcome)) + ": " + note;
        } else {
            std::string error;
            const bool ok = UBEComp::Guarded(
                [&] {
                    const auto tri = env.writeMeshes / fs::path(r.tri);
                    FitScore score;
                    for (const auto& f : r.files)
                        score = Worse(score, MeasureFit(*assets, env.resolve(fs::path(r.entry.source)), env.writeMeshes / fs::path(f), tri, presets));
                    cells = Cells(score);
                    const auto heavy = env.writeMeshes / fs::path(*std::ranges::find_if(r.files, [&](const auto& f) {
                        return r.files.size() == 1 || !f.ends_with("_0.nif");
                    }));
                    const auto name = std::to_string(n) + "_fast";
                    fs::copy_file(heavy, out / (name + ".nif"), fs::copy_options::overwrite_existing);
                    fs::copy_file(tri, out / (name + ".tri"), fs::copy_options::overwrite_existing);
                    if (!presets.empty()) SavePreset(heavy, tri, presets.front(), out / (name + "_preset.nif"));
                },
                error);
            if (!ok) note += "not measured: " + error;
        }
        std::ranges::replace(note, '"', '\'');
        csv << n << ",\"" << mesh << "\",fast," << cells << ms << ',' << Ms(t0) << ",\"" << note << "\"\n";
        csv.flush();
        std::printf("%2d %-55s fast  %s %lld + %lld ms  %s\n", n, mesh.c_str(), cells.c_str(), ms, Ms(t0), note.c_str());
    }
    return 0;
}

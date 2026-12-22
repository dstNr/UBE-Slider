// Converts the armors of a list and measures how each sits on the UBE body compared with its 3BA original: at rest,
// with presets and in simple poses (core/FitMeasure.h). Writes only below --out.
#include "FitMeasure.h"
#include "Logic.h"
#include "Pipeline.h"
#include "mo2.h"

#include <algorithm>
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
}  // namespace

std::vector<std::string> FitColumns() {
    std::vector<std::string> out;
    for (const auto& s : States()) out.push_back("skin_" + s);
    for (const char* c : {"stretched_rest", "max_rest", "creases_rest", "stretched_preset", "max_preset", "creases_preset", "swapped", "standoff"})
        out.push_back(c);
    return out;
}

std::string FitCells(const FitScore* s) {
    if (!s) return std::string(FitColumns().size() - 1, ',');
    std::vector<std::string> cells;
    for (const auto& state : States()) {
        const auto it = s->newSkin.find(state);
        cells.push_back(it != s->newSkin.end() ? std::to_string(it->second) : "");
    }
    const auto add = [&](auto v) { cells.push_back(std::to_string(v)); };
    for (int c = 0; c < 2; ++c) add(s->stretched[c]), add(s->maxStretch[c]), add(s->creases[c]);
    add(s->swapped), add(s->standOff);
    std::string out;
    for (const auto& c : cells) out += (&c == &cells.front() ? "" : ",") + c;
    return out;
}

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
    auto env = MakeEnv(roots, out / "fitcheck.tmp", *assets, projects);
    env.convertUnknown = true;

    fs::create_directories(out);
    std::ofstream csv(out / "fitcheck.csv", std::ios::trunc);
    csv << "n,mesh,fit,";
    for (const auto& c : FitColumns()) csv << c << ',';
    csv << "ms,ms_measure,note\n";
    int n = 0;
    const Pipeline::FieldRequest request{presets};
    for (const auto& mesh : meshes) {
        ++n;
        const auto p = Pipeline::Prepare(env, Pipeline::Describe(env, mesh), &request);
        const auto row = [&](const std::string& fit, const Pipeline::Version& v, std::string note) {
            const auto cells = FitCells(v.score ? &*v.score : nullptr) + ',';
            std::ranges::replace(note, '"', '\'');
            csv << n << ",\"" << mesh << "\"," << fit << ',' << cells << v.ms << ',' << v.msMeasure << ",\"" << note << "\"\n";
            csv.flush();
            std::printf("%2d %-50s %-5s %s %lld + %lld ms  %s\n", n, mesh.c_str(), fit.c_str(), cells.c_str(), v.ms, v.msMeasure, note.c_str());
            // The heavier variant for pictures; the rest is of no use here.
            const auto tmp = [&](const std::string& f) { return env.writeMeshes / fs::path(f + ".tmp"); };
            const auto name = std::to_string(n) + "_" + fit;
            for (const auto& f : v.files) {
                if (v.files.size() > 1 && f.ends_with("_0.nif")) fs::remove(tmp(f));
                else fs::rename(tmp(f), out / (name + ".nif"));
            }
            fs::rename(tmp(v.tri), out / (name + ".tri"));
            if (!presets.empty()) SavePreset(out / (name + ".nif"), out / (name + ".tri"), presets.front(), out / (name + "_preset.nif"));
        };
        const auto& r = p.what.result;
        if (p.what.done) {
            const auto note = std::string(Pipeline::OutcomeText(r.outcome)) + ": " + r.detail;
            csv << n << ",\"" << mesh << "\",," << FitCells(nullptr) + ",,," << '"' << note << "\"\n";
            std::printf("%2d %-50s %s\n", n, mesh.c_str(), note.c_str());
            continue;
        }
        fs::copy_file(p.what.source, out / (std::to_string(n) + "_original.nif"), fs::copy_options::overwrite_existing);
        row("fast", p.fast, r.detail + p.fieldNote);
        if (p.field) {
            std::string why;
            const bool wins = p.fast.score && FieldWins(*p.fast.score, *p.field->score, why);
            row("field", *p.field, wins ? "WINS" : why);
        }
    }
    fs::remove_all(env.writeMeshes);  // our own folder, empty by now but for !UBEGen subfolders
    return 0;
}

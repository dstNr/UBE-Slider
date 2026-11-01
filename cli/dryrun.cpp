// Dry run of the in-game AutoConvert pipeline against a Mod Organizer 2 instance, outside the game.
// Mirrors Process() in plugin/AutoConvert.cpp step by step; keep both in step. Writes only below --out.
#include "Logic.h"
#include "ubeconv.h"

#include <Windows.h>
#include <malloc.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace ubeconv;
namespace Logic = UBEComp::Logic;

namespace {
    fs::path Utf8Path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

    // Same guard as the plugin: a crash inside nifly becomes an error instead of ending the run.
    bool SehGuard(void (*fn)(void*), void* ctx) {
        __try {
            fn(ctx);
            return true;
        } __except (EXCEPTION_EXECUTE_HANDLER) {
            if (GetExceptionCode() == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();
            return false;
        }
    }

    bool Guarded(const std::function<void()>& fn, std::string& error) {
        struct Ctx {
            const std::function<void()>* fn;
            std::string* error;
            bool threw;
        } ctx{&fn, &error, false};
        const bool noCrash = SehGuard(
            [](void* p) {
                auto& c = *static_cast<Ctx*>(p);
                try {
                    (*c.fn)();
                } catch (const std::exception& e) {
                    *c.error = e.what();
                    c.threw = true;
                } catch (...) {
                    *c.error = "unknown exception";
                    c.threw = true;
                }
            },
            &ctx);
        if (!noCrash) error = "crash in converter (SEH)";
        return noCrash && !ctx.threw;
    }

}  // namespace

// The game's view of Data under MO2, highest priority first: overwrite, enabled mods (modlist.txt
// lists the highest priority first), then the game's own Data folder.
std::vector<fs::path> Mo2Roots(const fs::path& mo2, const std::string& profile, const fs::path& gameData) {
    std::vector<fs::path> roots{mo2 / "overwrite"};
    std::ifstream in(mo2 / "profiles" / Utf8Path(profile) / "modlist.txt");
    if (!in) throw std::runtime_error("cannot read modlist.txt of profile " + profile);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 2 || line[0] != '+') continue;
        auto dir = mo2 / "mods" / Utf8Path(line.substr(1));
        std::error_code ec;
        if (fs::is_directory(dir, ec)) roots.push_back(std::move(dir));
    }
    roots.push_back(gameData);
    return roots;
}

namespace {
    // Index of the first root holding `rel` as a file, or -1.
    int Find(const std::vector<fs::path>& roots, const fs::path& rel) {
        for (std::size_t i = 0; i < roots.size(); ++i) {
            std::error_code ec;
            if (fs::is_regular_file(roots[i] / rel, ec)) return static_cast<int>(i);
        }
        return -1;
    }

    struct Project {
        fs::path source;  // ShapeData nif, empty if no root has it
        std::string mod, set;
        bool evidence = false;
        std::vector<std::string> shapes;
    };

    // Slider sets of all BodySlide roots. A set file in a higher root hides same-named ones below (VFS).
    std::map<std::string, std::vector<Project>> IndexProjects(const std::vector<fs::path>& bs, std::size_t& sets,
                                                              std::size_t& bad) {
        std::map<std::string, std::vector<Project>> projects;
        std::vector<std::wstring> seen;
        for (const auto& root : bs) {
            std::error_code ec;
            for (fs::directory_iterator it(root / "SliderSets", ec), end; !ec && it != end; it.increment(ec)) {
                auto name = it->path().filename().wstring();
                std::ranges::transform(name, name.begin(), [](wchar_t c) { return static_cast<wchar_t>(towlower(c)); });
                if (!name.ends_with(L".osp") || std::ranges::find(seen, name) != seen.end()) continue;
                seen.push_back(name);
                try {
                    for (const auto& s : ReadOsp(it->path())) {
                        std::vector<Logic::ShapeInfo> shapes;
                        std::vector<std::string> names;
                        for (const auto& sh : s.shapes) {
                            shapes.push_back({sh.name, 0});
                            names.push_back(sh.name);
                        }
                        std::vector<std::string> sliders;
                        for (const auto& sl : s.sliders) sliders.push_back(sl.name);
                        const auto rel = fs::path("ShapeData") / Utf8Path(s.dataFolder) / Utf8Path(s.sourceFile);
                        const int at = Find(bs, rel);
                        projects[Logic::ProjectKey(s.outputPath, s.outputFile)].push_back(
                            {at < 0 ? fs::path() : bs[at] / rel, PathText(root.parent_path().parent_path().filename()), s.name,
                             Logic::Has3BAEvidence(shapes, sliders), std::move(names)});
                        ++sets;
                    }
                } catch (...) {
                    ++bad;
                }
            }
        }
        return projects;
    }

    // As in the plugin (Logic::PickProject against the game mesh's shapes).
    const Project* PickProject(const std::vector<Project>& list, const std::vector<Logic::ShapeInfo>& built) {
        std::vector<Logic::ProjectCandidate> candidates;
        for (const auto& p : list) candidates.push_back({!p.source.empty(), p.evidence, p.shapes});
        std::vector<std::string> names;
        for (const auto& s : built) names.push_back(s.name);
        const auto pick = Logic::PickProject(candidates, names);
        return pick ? &list[*pick] : nullptr;
    }

    std::pair<std::size_t, std::size_t> Inside(const std::vector<ShapeClearance>& shapes) {
        std::size_t verts = 0, inside = 0;
        for (const auto& s : shapes) {
            verts += s.distances.size();
            for (const float d : s.distances) inside += d < -kInsideTolerance;
        }
        return {verts, inside};
    }

    std::string Csv(std::string s) {
        for (auto& c : s) {
            if (c == '"') c = '\'';
        }
        return '"' + s + '"';
    }

    struct Row {
        std::string group, key, mod, set, outcome, detail;
        std::size_t shapes = 0, bodies = 0, verts = 0, before = 0, after = 0;
        long long ms = 0;
    };

    Row Run(const Assets& assets, const std::vector<fs::path>& data, const std::vector<Project>& list,
            const std::string& key, const fs::path& out) {
        Row r;
        r.key = key;
        const std::string mesh = key + "_1.nif";  // the armor path the game would request
        const auto exists = [&](const std::string& rel) { return Find(data, fs::path("meshes") / Utf8Path(rel)) >= 0; };
        if (Logic::PickRedirect(mesh, exists) == Logic::Redirect::HandMade) {
            r.outcome = "hand-made UBE exists";  // the game never requests a conversion
            return r;
        }
        if (!exists(mesh)) r.detail = "not built in BodySlide; ";  // no armor would point at this path
        const auto outs = Logic::GeneratedOutputs(mesh);
        if (!outs) {
            r.outcome = "unsupported mesh path";
            return r;
        }
        std::vector<Logic::ShapeInfo> built;
        if (const int at = Find(data, fs::path("meshes") / Utf8Path(mesh)); at >= 0) {
            std::string error;
            const auto file = data[at] / "meshes" / Utf8Path(mesh);
            Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(file) != 0) throw std::runtime_error("cannot load");
                    for (auto* s : nif.GetShapes()) built.push_back({s->name.get(), s->GetNumVertices()});
                },
                error);
        }
        const auto* project = PickProject(list, built);
        // As the plugin: a project for another body does not build the 3BA mesh the game shows.
        if (project && !project->evidence && Logic::Has3BAEvidence(built, {})) {
            r.detail += "no 3BA project, game mesh used; ";
            project = nullptr;
        }
        fs::path source, material;
        if (project) {
            source = project->source;
            r.mod = project->mod;
            r.set = project->set;
            if (const int at = Find(data, fs::path("meshes") / Utf8Path(mesh)); at >= 0) material = data[at] / "meshes" / Utf8Path(mesh);
        } else if (const int at = Find(data, fs::path("meshes") / Utf8Path(mesh)); at >= 0) {
            source = data[at] / "meshes" / Utf8Path(mesh);
            r.mod = PathText(data[at].filename());
        } else {
            r.outcome = "source not loose";
            return r;
        }

        std::vector<Logic::ShapeInfo> shapes;
        bool alreadyUbe = false;
        std::string error;
        if (!Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(source) != 0) throw std::runtime_error("cannot load " + PathText(source));
                    for (auto* s : nif.GetShapes()) {
                        shapes.push_back({s->name.get(), s->GetNumVertices()});
                        std::string tex;
                        nif.GetTextureSlot(s, tex, 0);
                        if (IsBodyTexture(tex) && ClassifyTexture(tex, 0.0f) == PartKind::Armor) alreadyUbe = true;
                    }
                },
                error)) {
            r.outcome = "source unreadable";
            r.detail += error;
            return r;
        }
        if (alreadyUbe) {
            r.outcome = "already UBE";
            return r;
        }
        if (!Logic::Has3BAEvidence(shapes, {}) && !(project && project->evidence)) r.detail += "no 3BA evidence, assumed 3BA; ";

        const auto first = out / "meshes" / Utf8Path(outs->meshes.front());
        const auto tri = out / "meshes" / Utf8Path(outs->tri);
        std::error_code ec;
        fs::create_directories(first.parent_path(), ec);
        ConvertOptions options;
        options.bodyTriPath = outs->tri;
        options.materialSource = material;
        ConvertReport report;
        const auto t0 = std::chrono::steady_clock::now();
        const bool ok = Guarded([&] { report = Convert(assets, source, first, tri, options); }, error);
        r.ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (!ok) {
            r.outcome = error.starts_with("crash") ? "crash" : "convert failed";
            r.detail += error;
            return r;
        }
        r.outcome = "converted";
        r.shapes = report.converted.size();
        r.bodies = report.replacedBody.size();
        // Armor vertices inside the body: source vs 3BA reference, result vs UBE body.
        std::vector<ShapeClearance> before, after;
        if (Guarded([&] {
                before = Clearance(source, assets.ref);
                after = Clearance(first, assets.ube);
            }, error)) {
            r.verts = Inside(after).first;
            r.before = Inside(before).second;
            r.after = Inside(after).second;
        } else {
            r.detail += "clearance: " + error;
        }
        return r;
    }

    void ZeroedCheck(const Assets& assets, const std::vector<fs::path>& data) {
        for (const char* v : {"_0", "_1"}) {
            const auto rel = fs::path("meshes") / "!UBE" / "Body" / (std::string("femalebody_tangent") + v + ".nif");
            const int at = Find(data, rel);
            if (at < 0) {
                std::printf("zeroed check: %s not found\n", PathText(rel).c_str());
                continue;
            }
            std::vector<Vector3> built;
            std::string error;
            const bool read = Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(data[at] / rel) != 0) throw std::runtime_error("cannot load");
                    auto* shape = FindShape(nif, assets.torso.shape);
                    if (!shape) throw std::runtime_error("shape " + assets.torso.shape + " missing");
                    built = GlobalVerts(nif, shape);
                },
                error);
            std::printf("zeroed check: %s from %s: %s\n", PathText(rel).c_str(), PathText(data[at].filename()).c_str(),
                        !read                                                                              ? error.c_str()
                        : Logic::IsZeroedBuild(built, DefaultShape(assets.torso, v[1] - '0'), 0.05f) ? "zeroed"
                                                                                                     : "NOT zeroed");
        }
    }

    // Every n-th key, so the sample spreads over all mods.
    std::vector<std::string> Sample(const std::vector<std::string>& keys, std::size_t limit) {
        if (keys.size() <= limit) return keys;
        std::vector<std::string> out;
        for (std::size_t i = 0; i < limit; ++i) out.push_back(keys[i * keys.size() / limit]);
        return out;
    }
}  // namespace

int DryRun(int argc, char** argv) {
    fs::path mo2, gameData, out;
    std::string profile, only;
    std::vector<fs::path> extra;  // Data-like folders above every mod, e.g. a UBE install not yet in the list
    std::size_t limit = 30;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--extra")) extra.emplace_back(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) gameData = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!std::strcmp(argv[i], "--limit")) limit = std::stoul(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--only")) only = Logic::NormalizeMeshPath(argv[i + 1]);
        else throw std::runtime_error(std::string("unknown option ") + argv[i]);
    }
    if (mo2.empty() || profile.empty() || gameData.empty() || out.empty())
        throw std::runtime_error("dryrun needs --mo2, --profile, --data and --out");

    auto data = Mo2Roots(mo2, profile, gameData);
    data.insert(data.begin(), extra.begin(), extra.end());
    std::vector<fs::path> bs;
    for (const auto& r : data) {
        std::error_code ec;
        if (fs::is_directory(r / "CalienteTools" / "BodySlide", ec)) bs.push_back(r / "CalienteTools" / "BodySlide");
    }
    std::printf("%zu data roots, %zu with BodySlide data\n", data.size(), bs.size());

    auto t0 = std::chrono::steady_clock::now();
    const auto assets = LoadAssets(bs);
    std::printf("references loaded in %.1f s\n",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    ZeroedCheck(*assets, data);

    std::size_t sets = 0, bad = 0;
    t0 = std::chrono::steady_clock::now();
    const auto projects = IndexProjects(bs, sets, bad);
    std::printf("%zu slider sets, %zu projects, %zu unreadable files, indexed in %.1f s\n", sets, projects.size(), bad,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());

    std::vector<std::string> with, without;
    for (const auto& [key, list] : projects) {
        if (!only.empty() && key.find(only) == std::string::npos) continue;
        (std::ranges::any_of(list, &Project::evidence) ? with : without).push_back(key);
    }
    std::printf("candidates: %zu with 3BA evidence, %zu without\n", with.size(), without.size());

    fs::create_directories(out);
    std::ofstream csv(out / "dryrun.csv", std::ios::trunc);
    csv << "group,key,mod,set,outcome,shapes,bodiesReplaced,verts,insideBefore,insideAfter,ms,detail\n";
    std::map<std::string, std::size_t> counts;
    for (const auto& [group, keys] : {std::pair{"3ba", &with}, std::pair{"unknown", &without}}) {
        for (const auto& key : Sample(*keys, limit)) {
            auto r = Run(*assets, data, projects.at(key), key, out);
            r.group = group;
            ++counts[r.group + " | " + r.outcome];
            std::printf("%-8s %-22s %6lld ms  %s  %s\n", group, r.outcome.c_str(), r.ms, key.c_str(), r.detail.c_str());
            csv << r.group << ',' << Csv(r.key) << ',' << Csv(r.mod) << ',' << Csv(r.set) << ',' << Csv(r.outcome) << ','
                << r.shapes << ',' << r.bodies << ',' << r.verts << ',' << r.before << ',' << r.after << ',' << r.ms << ','
                << Csv(r.detail) << '\n';
            csv.flush();
        }
    }
    std::printf("\nsummary\n");
    for (const auto& [k, n] : counts) std::printf("  %-40s %zu\n", k.c_str(), n);
    return 0;
}

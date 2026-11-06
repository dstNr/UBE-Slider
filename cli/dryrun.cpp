// Dry run of the in-game AutoConvert pipeline against a Mod Organizer 2 instance, outside the game.
// Mirrors Process() in plugin/AutoConvert.cpp step by step; keep both in step. Unlike the game it fits with Solve unless
// --fit fast. Writes only below --out.
#include "Logic.h"
#include "Pipeline.h"
#include "mo2.h"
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
namespace Pipeline = UBEComp::Pipeline;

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

// ModOrganizer.ini stores it as gamePath=@ByteArray(E:\\Games\\Skyrim) (Qt, backslashes doubled).
fs::path Mo2GameData(const fs::path& mo2) {
    std::ifstream in(mo2 / "ModOrganizer.ini");
    if (!in) throw std::runtime_error("cannot read " + PathText(mo2 / "ModOrganizer.ini"));
    const std::string key = "gamePath=";
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (!line.starts_with(key)) continue;
        auto value = line.substr(key.size());
        if (value.starts_with("@ByteArray(") && value.ends_with(")")) value = value.substr(11, value.size() - 12);
        std::string path;
        for (std::size_t i = 0; i < value.size(); ++i) {
            path += value[i];
            if (value[i] == '\\' && i + 1 < value.size() && value[i + 1] == '\\') ++i;
        }
        return Utf8Path(path) / "Data";
    }
    throw std::runtime_error("no gamePath in " + PathText(mo2 / "ModOrganizer.ini"));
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
        std::string fit, inside;  // of a conversion: ConvertReport::fit, FitReport::inside (solve only)
        std::size_t shapes = 0, bodies = 0, verts = 0, before = 0, after = 0;
        long long ms = 0;
    };

    Row Run(const Assets& assets, const std::vector<fs::path>& data, const Pipeline::ProjectIndex& projects,
            const std::string& key, const fs::path& out, Fit fit, const ZoneSet* zones) {
        Row r;
        r.key = key;
        const std::string mesh = key + "_1.nif";  // the armor path the game would request
        const auto exists = [&](const std::string& rel) { return Find(data, fs::path("meshes") / Utf8Path(rel)) >= 0; };
        if (Logic::PickRedirect(mesh, exists) == Logic::Redirect::HandMade) {
            r.outcome = "hand-made UBE exists";  // the game never requests a conversion
            return r;
        }
        if (!exists(mesh)) r.detail = "not built in BodySlide; ";  // no armor would point at this path
        if (const auto it = projects.find(key); it != projects.end() && !it->second.empty())
            r.mod = it->second.front().mod, r.set = it->second.front().set;
        auto env = MakeEnv(data, out / "meshes", assets, projects);
        env.fit = fit;
        env.zones = zones;
        const auto t0 = std::chrono::steady_clock::now();
        const auto res = Pipeline::ConvertMesh(env, mesh, {}, true);
        r.ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        r.outcome = Pipeline::OutcomeText(res.outcome);
        r.detail += res.detail;
        if (res.outcome != Pipeline::Outcome::Converted) return r;
        r.shapes = res.report.converted.size();
        r.bodies = res.report.replacedBody.size();
        r.fit = res.report.fit;
        if (res.report.fit == "solve") r.inside = std::to_string(res.report.fitReport.inside);
        // Armor vertices inside the body: source vs 3BA reference, result (the _1 variant) vs UBE body.
        const auto result = out / "meshes" / Utf8Path(res.files.back());
        const auto source = env.resolve(Utf8Path(res.entry.source));
        std::vector<ShapeClearance> before, after;
        std::string error;
        if (Guarded([&] {
                if (!source.empty()) before = Clearance(source, assets.ref);
                after = Clearance(result, assets.ube);
            }, error)) {
            r.verts = Inside(after).first;
            r.before = Inside(before).second;
            r.after = Inside(after).second;
        } else {
            r.detail += "clearance: " + error;
        }
        return r;
    }

}  // namespace

Pipeline::Env MakeEnv(const std::vector<fs::path>& data, const fs::path& outMeshes, const Assets& assets,
                      const Pipeline::ProjectIndex& projects) {
    Pipeline::Env env;
    env.resolve = [data](const fs::path& rel) {
        const int at = Find(data, rel);
        return at < 0 ? fs::path() : data[at] / rel;
    };
    env.list = [data](const fs::path& relDir) {
        std::vector<std::string> out;
        for (const auto& root : data) {
            std::error_code ec;
            for (fs::directory_iterator it(root / relDir, ec), end; !ec && it != end; it.increment(ec)) {
                try {
                    auto name = it->path().filename().string();
                    if (std::ranges::find(out, name) == out.end()) out.push_back(std::move(name));
                } catch (...) {
                }
            }
        }
        return out;
    };
    env.writeMeshes = outMeshes;
    env.assets = &assets;
    env.projects = &projects;
    env.convertUnknown = true;
    return env;
}

Fit ParseFit(const std::string& value) {
    if (value == "fast") return Fit::Fast;
    if (value == "solve") return Fit::Solve;
    throw std::runtime_error("--fit takes fast or solve, not " + value);
}

ZoneSet ModZones(const Pipeline::Env& env) {
    const auto rel = fs::path("SKSE") / "Plugins" / "UBEComp" / "zones" / "zones.ini";
    const auto ini = env.resolve(rel);
    if (ini.empty()) {
        std::fprintf(stderr, "zones: %s not found, solving without zones\n", PathText(rel).c_str());
        return {};
    }
    std::vector<std::string> warnings;
    auto zones = LoadZones(ini.parent_path(), warnings);
    for (const auto& w : warnings) std::fprintf(stderr, "%s\n", w.c_str());
    return zones;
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

namespace {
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
    Fit fit = Fit::Solve;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--extra")) extra.emplace_back(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) gameData = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!std::strcmp(argv[i], "--limit")) limit = std::stoul(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--only")) only = Logic::NormalizeMeshPath(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--fit")) fit = ParseFit(argv[i + 1]);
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
    const auto projects = Pipeline::IndexProjects(bs, sets, bad);
    std::printf("%zu slider sets, %zu projects, %zu unreadable files, indexed in %.1f s\n", sets, projects.size(), bad,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());

    std::vector<std::string> with, without;
    for (const auto& [key, list] : projects) {
        if (!only.empty() && key.find(only) == std::string::npos) continue;
        (std::ranges::any_of(list, &Pipeline::Project::evidence) ? with : without).push_back(key);
    }
    std::printf("candidates: %zu with 3BA evidence, %zu without\n", with.size(), without.size());

    // Zones only matter to Solve.
    const auto zones = fit == Fit::Solve ? ModZones(MakeEnv(data, out / "meshes", *assets, projects)) : ZoneSet{};
    std::printf("fit: %s, %zu zones\n", fit == Fit::Solve ? "solve" : "fast", zones.zones.size());

    fs::create_directories(out);
    std::ofstream csv(out / "dryrun.csv", std::ios::trunc);
    csv << "group,key,mod,set,outcome,shapes,bodiesReplaced,verts,insideBefore,insideAfter,ms,detail,fit,inside\n";
    std::map<std::string, std::size_t> counts;
    for (const auto& [group, keys] : {std::pair{"3ba", &with}, std::pair{"unknown", &without}}) {
        for (const auto& key : Sample(*keys, limit)) {
            auto r = Run(*assets, data, projects, key, out, fit, &zones);
            r.group = group;
            ++counts[r.group + " | " + r.outcome];
            const auto fitText = r.fit.empty() ? std::string() : "fit=" + r.fit + (r.inside.empty() ? "" : " inside=" + r.inside) + "  ";
            std::printf("%-8s %-22s %6lld ms  %s  %s%s\n", group, r.outcome.c_str(), r.ms, key.c_str(), fitText.c_str(),
                        r.detail.c_str());
            csv << r.group << ',' << Csv(r.key) << ',' << Csv(r.mod) << ',' << Csv(r.set) << ',' << Csv(r.outcome) << ','
                << r.shapes << ',' << r.bodies << ',' << r.verts << ',' << r.before << ',' << r.after << ',' << r.ms << ','
                << Csv(r.detail) << ',' << Csv(r.fit) << ',' << r.inside << '\n';
            csv.flush();
        }
    }
    std::printf("\nsummary\n");
    for (const auto& [k, n] : counts) std::printf("  %-40s %zu\n", k.c_str(), n);
    return 0;
}

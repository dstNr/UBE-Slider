// Converts the armors the game asked for before (its manifest), plus listed ones, into a mod folder of their own, before
// the game starts. The plugin reads the list written here (UBEComp.prebuild.manifest) and skips what is up to date.
// Every armor is converted with the game's fit (fast) and the one of core/Field.h, both are measured against the 3BA
// original, and an outfit takes the field versions only when none of its pieces gets worse. Built and compared on the
// zeroed body, no preset: the TRI carries the sliders, OBody sets them in game.
// Writes only below --out.
#include "Logic.h"
#include "Parallel.h"
#include "Pipeline.h"
#include "mo2.h"
#include "ubeconv.h"

#include <Windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
namespace Logic = UBEComp::Logic;
namespace Pipeline = UBEComp::Pipeline;
using ubeconv::PathText;

namespace {
    fs::path Utf8Path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
    fs::path Tmp(fs::path p) { return p += ".tmp"; }

    bool SkyrimRunning() {
        const HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return false;
        PROCESSENTRY32W e{};
        e.dwSize = sizeof(e);
        bool found = false;
        for (BOOL ok = Process32FirstW(snap, &e); ok && !found; ok = Process32NextW(snap, &e))
            found = _wcsicmp(e.szExeFile, L"SkyrimSE.exe") == 0;
        CloseHandle(snap);
        return found;
    }

    std::string Lower(std::string s) {
        std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    std::string Trim(std::string s) {
        const auto first = s.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return {};
        return s.substr(first, s.find_last_not_of(" \t\r\n") - first + 1);
    }

    // `out` is an enabled mod of the profile (MO2 sees it).
    bool Enabled(const fs::path& mo2, const std::string& profile, const fs::path& out) {
        std::error_code ec;
        if (!fs::equivalent(out.parent_path(), mo2 / "mods", ec)) return false;
        std::ifstream in(mo2 / "profiles" / Utf8Path(profile) / "modlist.txt");
        const auto want = "+" + Lower(PathText(out.filename()));
        std::string line;
        while (std::getline(in, line))
            if (Lower(Trim(line)) == want) return true;
        return false;
    }

    // [AutoConvert] bConvertUnknown of the first UBESlider.ini; the plugin's default (State.h) without one.
    bool ConvertUnknown(const std::vector<fs::path>& roots) {
        for (const auto& r : roots) {
            std::ifstream in(r / "SKSE" / "Plugins" / "UBESlider.ini");
            if (!in) continue;
            std::string line, section;
            while (std::getline(in, line)) {
                line = Trim(line);
                if (line.starts_with('[')) section = Lower(line);
                if (section != "[autoconvert]") continue;
                const auto eq = line.find('=');
                if (eq == std::string::npos || Lower(Trim(line.substr(0, eq))) != "bconvertunknown") continue;
                auto value = Lower(Trim(line.substr(eq + 1)));
                if (const auto c = value.find_first_of(";#"); c != std::string::npos) value = Trim(value.substr(0, c));
                return value == "true" || value == "1";
            }
            return true;
        }
        return true;
    }

    std::string ReadText(const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        std::stringstream text;
        if (in) text << in.rdbuf();
        return text.str();
    }

    void WriteText(const fs::path& file, const std::string& text) {
        fs::create_directories(file.parent_path());
        {
            std::ofstream out(Tmp(file), std::ios::binary | std::ios::trunc);
            out << text;
            out.close();
            if (!out) throw std::runtime_error("cannot write " + PathText(Tmp(file)));
        }
        fs::rename(Tmp(file), file);
    }

    // Armors that get the same fit.
    struct Outfit {
        std::string name;
        std::vector<std::string> meshes;
        std::vector<std::string> asked;  // the mesh of each piece
        std::vector<Pipeline::Described> pieces;
        std::string inputs;  // Logic::InputsKey
        bool current = false;
    };

    const Logic::ManifestEntry* Find(const std::vector<Logic::ManifestEntry>& list, const std::string& output) {
        const auto it = std::ranges::find(list, output, &Logic::ManifestEntry::output);
        return it == list.end() ? nullptr : &*it;
    }

    // Older stamped files of `name` (a GeneratedOutputs name) below `meshes`, all but `keep`.
    void RemoveStale(const fs::path& meshes, const std::string& name, const std::string& keep) {
        const auto rel = fs::path(name);
        const auto leaf = rel.filename().string();
        const auto kept = fs::path(keep).filename().string();
        std::vector<fs::path> stale;
        std::error_code ec;
        for (fs::directory_iterator it(meshes / rel.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
            try {
                const auto f = it->path().filename().string();
                if (Logic::IsGeneratedOf(leaf, f) && f != kept) stale.push_back(it->path());
            } catch (...) {
            }
        }
        for (const auto& p : stale) fs::remove(p, ec);
    }

    void AddTask(std::vector<std::string>& tasks, std::string mesh) {
        if (mesh.empty() || std::ranges::find(tasks, mesh) != tasks.end()) return;
        tasks.push_back(std::move(mesh));
    }

    std::string Csv(std::string s) {
        for (auto& c : s) {
            if (c == '"') c = '\'';
        }
        return '"' + s + '"';
    }
}  // namespace

std::vector<std::string> ReadMeshList(const fs::path& file) {
    std::ifstream in(file);
    if (!in) throw std::runtime_error("cannot read " + PathText(file));
    std::vector<std::string> out;
    std::string line;
    while (std::getline(in, line)) {
        line = Trim(line);
        if (!line.empty() && !line.starts_with('#')) out.push_back(Logic::NormalizeMeshPath(line));
    }
    return out;
}

void UseAllCores() {
    PROCESS_POWER_THROTTLING_STATE power{PROCESS_POWER_THROTTLING_CURRENT_VERSION, PROCESS_POWER_THROTTLING_EXECUTION_SPEED, 0};
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &power, sizeof(power));
}

int Prebuild(int argc, char** argv) {
    fs::path mo2, gameData, out, list;
    std::string profile, only;
    std::vector<std::string> groups;
    bool force = false, chooses = true;
    for (int i = 2; i < argc; ++i) {
        if (!std::strcmp(argv[i], "--force")) {
            force = true;
            continue;
        }
        if (i + 1 >= argc) throw std::runtime_error(std::string("missing value for ") + argv[i]);
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) gameData = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!std::strcmp(argv[i], "--list")) list = argv[i + 1];
        else if (!std::strcmp(argv[i], "--only")) only = Logic::NormalizeMeshPath(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--group")) groups.push_back(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--fit")) {
            const std::string fit = argv[i + 1];
            if (fit != "field" && fit != "fast") throw std::runtime_error("--fit is field or fast, not " + fit);
            chooses = fit == "field";
        } else throw std::runtime_error(std::string("unknown option ") + argv[i]);
        ++i;
    }
    if (mo2.empty() || profile.empty() || gameData.empty() || out.empty()) {
        std::fprintf(stderr, "prebuild needs --mo2, --profile, --data and --out\n");
        return 2;
    }
    // 1. The game holds its files open and loads models by path: converting under it mixes old and new.
    if (SkyrimRunning()) {
        std::fprintf(stderr, "prebuild: Skyrim is running, nothing written\n");
        return 2;
    }
    // Two at once would delete each other's unfinished files. Held until the process ends.
    CreateMutexW(nullptr, FALSE, L"Local\\UBESliderPrebuild");
    if (GetLastError() == ERROR_ALREADY_EXISTS) throw std::runtime_error("armors are already being patched, wait for that to end");

    // 2. The data roots; --out first, so its outputs count as there.
    out = fs::absolute(out);
    auto roots = Mo2Roots(mo2, profile, gameData);
    std::erase_if(roots, [&](const fs::path& r) {
        std::error_code ec;
        return fs::equivalent(r, out, ec);
    });
    roots.insert(roots.begin(), out);
    if (!Enabled(mo2, profile, out))
        std::printf("prebuild: %s is not an enabled mod in profile %s; the game will not see the results\n",
                    PathText(out).c_str(), profile.c_str());

    // 3. Leftovers of an interrupted run.
    const auto meshes = out / "meshes";
    const auto gen = meshes / "!UBEGen";
    if (const auto n = Pipeline::RemoveLeftovers(gen)) std::printf("removed %zu leftover .tmp files\n", n);
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);  // takes a while: other programs go first

    // 4. References, slider sets, the zeroed check.
    const auto bs = BodySlideRoots(roots);
    std::printf("%zu data roots, %zu with BodySlide data\n", roots.size(), bs.size());
    const auto t0 = std::chrono::steady_clock::now();
    const auto assets = ubeconv::LoadAssets(bs);
    std::printf("references loaded in %.1f s\n",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    ZeroedCheck(*assets, roots);
    std::size_t sets = 0, bad = 0;
    const auto projects = Pipeline::IndexProjects(bs, sets, bad);
    std::printf("%zu slider sets, %zu projects, %zu unreadable files\n", sets, projects.size(), bad);

    auto env = MakeEnv(roots, meshes, *assets, projects);
    env.convertUnknown = ConvertUnknown(roots);

    // 5. The game's list (the plugin writes it, normally into MO2's overwrite) and ours.
    std::vector<Logic::ManifestEntry> game;
    const auto gameRel = fs::path("meshes") / "!UBEGen" / "UBEComp.manifest";
    for (std::size_t i = 1; i < roots.size(); ++i) {
        std::error_code ec;
        if (fs::is_regular_file(roots[i] / gameRel, ec)) {
            game = Logic::ParseManifest(ReadText(roots[i] / gameRel));
            std::printf("game manifest: %zu entries from %s\n", game.size(), PathText(roots[i].filename()).c_str());
            break;
        }
    }
    const auto prebuildFile = gen / "UBEComp.prebuild.manifest";
    auto prebuild = Logic::ParseManifest(ReadText(prebuildFile));
    std::printf("prebuild manifest: %zu entries\n", prebuild.size());

    // 6. What to convert, sorted into outfits (armors of one mesh folder, worn together). Without a choice between two
    // fits every armor stands alone.
    auto tasks = Logic::PrebuildTasks(game, prebuild);
    if (!list.empty()) {
        for (auto& mesh : ReadMeshList(list)) AddTask(tasks, std::move(mesh));
    }
    if (!only.empty()) {
        std::vector<std::string> keys;
        for (const auto& [key, candidates] : projects)
            if (key.find(only) != std::string::npos && std::ranges::any_of(candidates, &Pipeline::Project::evidence))
                keys.push_back(key);
        std::ranges::sort(keys);
        for (const auto& key : keys) AddTask(tasks, key + "_1.nif");
    }
    std::vector<std::string> names;
    std::map<std::string, std::vector<std::string>> byFolder;
    for (const auto& mesh : tasks) {
        auto& in = byFolder[Logic::GroupOf(mesh)];
        if (in.empty()) names.push_back(Logic::GroupOf(mesh));
        in.push_back(mesh);
    }
    std::vector<Outfit> outfits;
    for (const auto& name : Logic::GroupsWanted(names, groups)) {
        if (chooses) outfits.push_back({name, byFolder[name]});
        else for (const auto& mesh : byFolder[name]) outfits.push_back({name, {mesh}});
    }

    // 7. What is up to date.
    const auto fieldFile = gen / "UBEComp.prebuild.field";
    auto choices = Logic::ParseFieldList(ReadText(fieldFile));
    const auto choiceOf = [&](const std::string& output) -> const Logic::FieldEntry* {
        const auto it = std::ranges::find(choices, output, &Logic::FieldEntry::output);
        return it == choices.end() ? nullptr : &*it;
    };
    // The file the game would load for each of its outputs is ours, not a later conversion of the game's.
    const auto ownIsNewest = [&](const Pipeline::Described& d) {
        return std::ranges::all_of(d.outs.meshes, [&](const std::string& m) {
            const auto rel = Utf8Path(m);
            const auto pick = Logic::PickGenerated(PathText(rel.filename()), env.list("meshes" / rel.parent_path()));
            std::error_code ec;
            return pick && fs::is_regular_file(meshes / rel.parent_path() / Utf8Path(*pick), ec);
        });
    };
    // An outfit stays as built until one of its armors changes. Another body does not count (the user's wish, a run
    // takes a while): --force chooses again.
    const std::string rules = std::format("converter {} unknown {}", Logic::kConverterVersion, env.convertUnknown);
    ubeconv::ParallelFor(outfits.size(), [&](std::size_t n) {
        auto& o = outfits[n];
        std::vector<std::string> parts{rules};
        std::set<std::string> seen;
        for (const auto& mesh : o.meshes) {
            Pipeline::Described d;
            try {
                d = Pipeline::Describe(env, mesh);
            } catch (const fs::filesystem_error&) {
                throw;
            } catch (const std::system_error& error) {  // a name that is no UTF-8: the game's list has the system's code page
                d.done = true;
                d.result.outcome = Pipeline::Outcome::Unsupported;
                d.result.detail = error.what();
            }
            const auto& e = d.result.entry;
            if (!d.done && !seen.insert(e.output).second) continue;  // both weight variants asked for
            if (!d.done) parts.push_back(std::format("{} {} {} {} {}", e.output, e.size, e.mtime, e.materialSize, e.materialMtime));
            o.asked.push_back(mesh);
            o.pieces.push_back(std::move(d));
        }
        o.inputs = chooses ? Logic::InputsKey(std::move(parts)) : std::string();
        o.current = !force && std::ranges::all_of(o.pieces, [&](const Pipeline::Described& d) {
            if (d.done) return true;
            const auto& output = d.result.entry.output;
            const auto* choice = choiceOf(output);
            const Logic::ManifestEntry* own = Find(prebuild, output);
            if (chooses) {
                if (choice && choice->picked == "none") return Logic::FieldUpToDate(choice, o.inputs, true);
                const Logic::ManifestEntry* known[]{own};
                return Logic::FieldUpToDate(choice, o.inputs, ownIsNewest(d)) && Pipeline::StillUpToDate(env, d, known).has_value();
            }
            const Logic::ManifestEntry* known[]{Find(game, output), own};
            return !(choice && choice->picked == "field") && Pipeline::StillUpToDate(env, d, known).has_value();
        });
    });
    std::size_t todo = 0, stale = 0;
    for (const auto& o : outfits)
        if (!o.current) todo += o.pieces.size(), ++stale;
    std::printf("%zu armors to check, %zu to convert in %zu %s\n", tasks.size(), todo, stale, chooses ? "outfits" : "steps");

    // 8. Convert, many side by side.
    fs::create_directories(out);
    std::ofstream csv(out / "prebuild.csv", std::ios::trunc);
    csv << "mesh,outfit,outcome,fit,reason,mod,set,shapes,bodiesReplaced,ms,detail";
    for (const char* fit : {"fast_", "field_"})
        for (const auto& c : FitColumns()) csv << ',' << fit << c;
    csv << '\n';
    std::map<std::string, std::size_t> counts, fits;
    const auto row = [&](const Outfit& o, std::size_t i, const Pipeline::Result& r, const std::string& fit) {
        const auto& mesh = o.asked[i];
        std::string mod, set;
        if (const auto it = projects.find(Logic::ProjectKeyForMesh(Logic::StripPgDups(mesh))); it != projects.end()) {
            const auto p = std::ranges::find(it->second, r.entry.source, [](const Pipeline::Project& p) { return PathText(p.rel); });
            const auto& pick = p != it->second.end() ? *p : it->second.front();
            mod = pick.mod, set = pick.set;
        }
        const std::string outcome = Pipeline::OutcomeText(r.outcome);
        ++counts[outcome];
        if (!fit.empty() && fit != "none") ++fits[fit];
        csv << Csv(mesh) << ',' << Csv(o.name) << ',' << Csv(outcome) << ',' << fit << ',' << Csv(r.choice) << ',' << Csv(mod) << ','
            << Csv(set) << ',' << r.report.converted.size() << ',' << r.report.replacedBody.size() << ',' << r.ms << ',' << Csv(r.detail);
        for (const auto* s : {&r.fast, &r.field}) csv << ',' << FitCells(*s ? &**s : nullptr);
        csv << '\n';
        if (r.outcome != Pipeline::Outcome::UpToDate)
            std::printf("  %-28s %-5s %6lld ms  %s  %s\n", outcome.c_str(), fit.c_str(), r.ms, mesh.c_str(), r.detail.c_str());
    };
    for (const auto& o : outfits) {
        if (!o.current) continue;
        for (std::size_t i = 0; i < o.pieces.size(); ++i) {
            auto r = o.pieces[i].result;
            const auto* choice = choiceOf(r.entry.output);
            if (!o.pieces[i].done) r.outcome = Pipeline::Outcome::UpToDate;
            row(o, i, r, o.pieces[i].done || !choice ? "" : choice->picked);
        }
    }

    // Ended halfway, this run leaves outfits with both old and new files: the next one has to go on with them.
    for (const auto& o : outfits)
        for (const auto& d : o.pieces)
            if (!o.current && !d.done) Logic::Reopen(choices, d.result.entry.output);
    if (todo > 0) WriteText(fieldFile, Logic::FormatFieldList(choices));

    // Each outfit's files, lists and rows go out together.
    std::mutex write;
    std::size_t done = 0;
    const auto record = [&](const Outfit& o, std::vector<Pipeline::Result> results) {
        const std::scoped_lock lock(write);
        std::vector<std::string> picked;
        for (std::size_t i = 0; i < results.size(); ++i) {
            const auto& r = results[i];
            const auto& d = o.pieces[i];
            const bool converted = r.outcome == Pipeline::Outcome::Converted;
            picked.push_back(converted ? r.usesField ? "field" : "fast" : "");
            if (converted) {
                for (std::size_t k = 0; k < r.files.size(); ++k) RemoveStale(meshes, d.outs.meshes[k], r.files[k]);
                RemoveStale(meshes, d.outs.tri, r.tri);
            }
            if (Pipeline::Recorded(r.outcome)) {
                if (const auto it = std::ranges::find(prebuild, r.entry.output, &Logic::ManifestEntry::output); it != prebuild.end())
                    *it = r.entry;
                else
                    prebuild.push_back(r.entry);
            }
            if (!Pipeline::Recorded(r.outcome) && r.outcome != Pipeline::Outcome::Unknown3BA) continue;
            Logic::FieldEntry line{r.entry.output, chooses ? Logic::kFieldVersion : 0, o.inputs, converted ? picked.back() : "none"};
            if (const auto it = std::ranges::find(choices, line.output, &Logic::FieldEntry::output); it != choices.end())
                *it = std::move(line);
            else
                choices.push_back(std::move(line));
        }
        try {
            WriteText(prebuildFile, Logic::FormatManifest(prebuild));
            WriteText(fieldFile, Logic::FormatFieldList(choices));
        } catch (const std::exception& e) {
            for (auto& r : results) r.detail += std::string("; list not saved: ") + e.what();
        }
        done += o.pieces.size();
        std::printf("[%zu/%zu] %s\n", done, todo, o.name.c_str());  // UBESliderPrebuild.exe reads this line
        for (std::size_t i = 0; i < results.size(); ++i) row(o, i, results[i], picked[i]);
        csv.flush();
        std::fflush(stdout);
    };
    // Armor by armor, many at once: one alone keeps only a few cores busy. The last piece of an outfit publishes it.
    struct Piece {
        std::size_t outfit = 0, piece = 0;
    };
    struct Waiting {
        std::vector<Pipeline::Prepared> ready;
        std::atomic<std::size_t> left = 0;
        std::mutex lock;
        std::string error;
    };
    std::vector<Piece> work;
    std::vector<Waiting> waiting(outfits.size());
    for (std::size_t n = 0; n < outfits.size(); ++n) {
        if (outfits[n].current) continue;
        waiting[n].ready.resize(outfits[n].pieces.size());
        waiting[n].left = outfits[n].pieces.size();
        for (std::size_t i = 0; i < outfits[n].pieces.size(); ++i) work.push_back({n, i});
    }
    const Pipeline::FieldRequest zeroed;
    std::atomic<bool> stopped = false;
    const auto convert = [&](std::size_t k) {
        if (stopped) return;
        if (SkyrimRunning()) {
            stopped = true;
            return;
        }
        const auto& o = outfits[work[k].outfit];
        auto& w = waiting[work[k].outfit];
        try {
            w.ready[work[k].piece] = Pipeline::Prepare(env, o.pieces[work[k].piece], chooses ? &zeroed : nullptr);
        } catch (const std::exception& e) {
            const std::scoped_lock lock(w.lock);
            w.error = e.what();
        }
        if (--w.left) return;
        if (SkyrimRunning()) {  // started since
            stopped = true;
            return;
        }
        std::vector<Pipeline::Result> results;
        if (w.error.empty()) {
            results = Pipeline::PublishOutfit(env, std::move(w.ready));
            if (!chooses) results.front().choice.clear();
        } else {
            // Environmental (disk full, folder locked): nothing recorded, the next run tries again.
            for (const auto& d : o.pieces) {
                results.push_back(d.result);
                if (!d.done) results.back().outcome = Pipeline::Outcome::PublishFailed, results.back().detail += w.error;
            }
        }
        record(o, std::move(results));
    };
    std::fflush(stdout);
    ubeconv::ParallelFor(work.size(), convert);
    Pipeline::RemoveLeftovers(gen);

    // 9. Summary.
    std::printf("\nsummary\n");
    for (const auto& [k, n] : counts) std::printf("  %-28s %zu\n", k.c_str(), n);
    for (const auto& [k, n] : fits) std::printf("  fit %-24s %zu\n", k.c_str(), n);
    if (stopped) {
        std::fprintf(stderr, "prebuild: Skyrim was started, stopped after %zu of %zu armors; run it again to go on\n", done, todo);
        return 3;
    }
    return 0;
}

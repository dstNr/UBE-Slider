// Converts the armors the game asked for before (its manifest), plus listed ones, into a mod folder of their own, before
// the game starts. The plugin reads the list written here (UBEComp.prebuild.manifest) and skips what is up to date.
// Writes only below --out.
#include "Logic.h"
#include "Pipeline.h"
#include "mo2.h"
#include "ubeconv.h"

#include <Windows.h>
#include <TlHelp32.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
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

    // [AutoConvert] bConvertUnknown of the first UBEComp.ini; the plugin's default (State.h) without one.
    bool ConvertUnknown(const std::vector<fs::path>& roots) {
        for (const auto& r : roots) {
            std::ifstream in(r / "SKSE" / "Plugins" / "UBEComp.ini");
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

    std::vector<Logic::ManifestEntry> ReadManifest(const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return {};
        std::stringstream text;
        text << in.rdbuf();
        return Logic::ParseManifest(text.str());
    }

    void WriteManifest(const fs::path& file, const std::vector<Logic::ManifestEntry>& entries) {
        fs::create_directories(file.parent_path());
        {
            std::ofstream out(Tmp(file), std::ios::binary | std::ios::trunc);
            out << Logic::FormatManifest(entries);
            out.close();
            if (!out) throw std::runtime_error("cannot write " + PathText(Tmp(file)));
        }
        fs::rename(Tmp(file), file);
    }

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

int Prebuild(int argc, char** argv) {
    fs::path mo2, gameData, out, list;
    std::string profile, only;
    bool force = false;
    ubeconv::Fit fit = ubeconv::Fit::Solve;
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
        else if (!std::strcmp(argv[i], "--fit")) fit = ParseFit(argv[i + 1]);
        else throw std::runtime_error(std::string("unknown option ") + argv[i]);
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
    {
        std::vector<fs::path> temps;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(gen, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".tmp") temps.push_back(it->path());
        for (const auto& t : temps) fs::remove(t, ec);
        if (!temps.empty()) std::printf("removed %zu leftover .tmp files\n", temps.size());
    }

    // 4. References, slider sets, the zeroed check.
    std::vector<fs::path> bs;
    for (const auto& r : roots) {
        std::error_code ec;
        if (fs::is_directory(r / "CalienteTools" / "BodySlide", ec)) bs.push_back(r / "CalienteTools" / "BodySlide");
    }
    std::printf("%zu data roots, %zu with BodySlide data\n", roots.size(), bs.size());
    auto t0 = std::chrono::steady_clock::now();
    const auto assets = ubeconv::LoadAssets(bs);
    std::printf("references loaded in %.1f s\n",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
    ZeroedCheck(*assets, roots);
    std::size_t sets = 0, bad = 0;
    const auto projects = Pipeline::IndexProjects(bs, sets, bad);
    std::printf("%zu slider sets, %zu projects, %zu unreadable files\n", sets, projects.size(), bad);

    auto env = MakeEnv(roots, meshes, *assets, projects);
    env.convertUnknown = ConvertUnknown(roots);
    // Zones only matter to Solve.
    const auto zones = fit == ubeconv::Fit::Solve ? ModZones(env) : ubeconv::ZoneSet{};
    env.fit = fit;
    env.zones = &zones;
    std::printf("fit: %s, %zu zones\n", fit == ubeconv::Fit::Solve ? "solve" : "fast", zones.zones.size());

    // 5. The game's list (the plugin writes it, normally into MO2's overwrite) and ours.
    std::vector<Logic::ManifestEntry> game;
    const auto gameRel = fs::path("meshes") / "!UBEGen" / "UBEComp.manifest";
    for (std::size_t i = 1; i < roots.size(); ++i) {
        std::error_code ec;
        if (fs::is_regular_file(roots[i] / gameRel, ec)) {
            game = ReadManifest(roots[i] / gameRel);
            std::printf("game manifest: %zu entries from %s\n", game.size(), PathText(roots[i].filename()).c_str());
            break;
        }
    }
    const auto prebuildFile = gen / "UBEComp.prebuild.manifest";
    auto prebuild = ReadManifest(prebuildFile);
    std::printf("prebuild manifest: %zu entries\n", prebuild.size());

    // 6. What to convert.
    auto tasks = Logic::PrebuildTasks(game, prebuild);
    if (!list.empty()) {
        std::ifstream in(list);
        if (!in) throw std::runtime_error("cannot read " + PathText(list));
        std::string line;
        while (std::getline(in, line)) {
            line = Trim(line);
            if (line.empty() || line.starts_with('#')) continue;
            AddTask(tasks, Logic::NormalizeMeshPath(line));
        }
    }
    if (!only.empty()) {
        std::vector<std::string> keys;
        for (const auto& [key, candidates] : projects)
            if (key.find(only) != std::string::npos && std::ranges::any_of(candidates, &Pipeline::Project::evidence))
                keys.push_back(key);
        std::ranges::sort(keys);
        for (const auto& key : keys) AddTask(tasks, key + "_1.nif");
    }
    std::printf("%zu armors to check\n", tasks.size());

    // 7. Convert.
    fs::create_directories(out);
    std::ofstream csv(out / "prebuild.csv", std::ios::trunc);
    csv << "mesh,outcome,mod,set,shapes,bodiesReplaced,ms,detail,fit,inside\n";
    std::map<std::string, std::size_t> counts;
    for (const auto& mesh : tasks) {
        const auto outs = Logic::GeneratedOutputs(mesh);
        const auto output = outs ? outs->meshes.front() : std::string();
        const Logic::ManifestEntry* known[]{Find(game, output), Find(prebuild, output)};
        t0 = std::chrono::steady_clock::now();
        auto r = Pipeline::ConvertMesh(env, mesh, known, force);
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        if (Pipeline::Recorded(r.outcome)) {
            if (const auto it = std::ranges::find(prebuild, r.entry.output, &Logic::ManifestEntry::output); it != prebuild.end())
                *it = r.entry;
            else
                prebuild.push_back(r.entry);
            try {
                WriteManifest(prebuildFile, prebuild);
            } catch (const std::exception& e) {
                r.detail += std::string("; manifest not saved: ") + e.what();
            }
        }
        if (r.outcome == Pipeline::Outcome::Converted) {
            for (std::size_t i = 0; i < r.files.size(); ++i) RemoveStale(meshes, outs->meshes[i], r.files[i]);
            RemoveStale(meshes, outs->tri, r.tri);
        }
        std::string mod, set;
        if (const auto it = projects.find(Logic::ProjectKeyForMesh(Logic::StripPgDups(mesh))); it != projects.end()) {
            const auto p = std::ranges::find(it->second, r.entry.source, [](const Pipeline::Project& p) { return PathText(p.rel); });
            const auto& pick = p != it->second.end() ? *p : it->second.front();
            mod = pick.mod, set = pick.set;
        }
        const std::string outcome = Pipeline::OutcomeText(r.outcome);
        ++counts[outcome];
        // Fit of a conversion; inside only from a solve (FitReport).
        const auto fitText = r.outcome == Pipeline::Outcome::Converted ? r.report.fit : std::string();
        const auto inside = fitText == "solve" ? std::to_string(r.report.fitReport.inside) : std::string();
        const auto shown = fitText.empty() ? std::string() : "fit=" + fitText + (inside.empty() ? "" : " inside=" + inside) + "  ";
        std::printf("%-28s %6lld ms  %s  %s%s\n", outcome.c_str(), static_cast<long long>(ms), mesh.c_str(), shown.c_str(),
                    r.detail.c_str());
        csv << Csv(mesh) << ',' << Csv(outcome) << ',' << Csv(mod) << ',' << Csv(set) << ',' << r.report.converted.size() << ','
            << r.report.replacedBody.size() << ',' << ms << ',' << Csv(r.detail) << ',' << Csv(fitText) << ',' << inside << '\n';
        csv.flush();
    }

    // 8. Summary.
    std::printf("\nsummary\n");
    for (const auto& [k, n] : counts) std::printf("  %-28s %zu\n", k.c_str(), n);
    return 0;
}

#include "AutoConvert.h"

#include "ArmorSelect.h"
#include "BodySwap.h"
#include "Logic.h"
#include "Seh.h"
#include "State.h"

#include "ubeconv.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <format>
#include <fstream>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace UBEComp::AutoConvert {

    namespace {
        namespace fs = std::filesystem;
        using ubeconv::PathText;

        // Shared with the armor thunk.
        std::mutex g_lock;
        std::condition_variable g_cv;
        std::deque<std::string> g_queue;
        std::unordered_set<std::string> g_keys;  // project keys queued this session
        std::atomic_bool g_off = false;
        fs::path g_data;  // Data folder; set before the worker starts

        // Worker thread only.
        struct Project {
            fs::path source;  // ShapeData nif
            bool evidence = false;
        };
        bool g_prepared = false;
        std::unique_ptr<const ubeconv::Assets> g_assets;
        std::unordered_map<std::string, std::vector<Project>> g_projects;  // Logic::ProjectKey -> slider sets
        std::vector<Logic::ManifestEntry> g_manifest;

        fs::path Utf8Path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
        fs::path MeshesDir() { return g_data / "meshes"; }
        fs::path GenDir() { return MeshesDir() / "!UBEGen"; }
        fs::path Tmp(fs::path p) { return p += ".tmp"; }

        // File names in the folder of `name` (relative to Data\meshes); names outside the code page are skipped.
        std::vector<std::string> FolderNames(const std::string& name) {
            std::vector<std::string> out;
            std::error_code ec;
            for (fs::directory_iterator it(MeshesDir() / fs::path(name).parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
                try {
                    out.push_back(it->path().filename().string());
                } catch (...) {
                }
            }
            return out;
        }

        // The file a GeneratedOutputs name lives in now (Logic::PickGenerated), relative to Data\meshes.
        std::optional<std::string> CurrentFile(const std::string& name) {
            const auto pick = Logic::PickGenerated(fs::path(name).filename().string(), FolderNames(name));
            return pick ? std::optional((fs::path(name).parent_path() / *pick).string()) : std::nullopt;
        }

        // Earlier files of a GeneratedOutputs name (unstamped or stamped) except those in `keep`.
        // shortcut: a mesh the engine still holds from before loses its morphs until it reloads; fine for a rebuild.
        // shortcut: files kept for a session (the engine could not see the new ones) go with the next conversion.
        void RemoveStale(const std::string& name, const std::vector<std::string>& keep) {
            const auto leaf = fs::path(name).filename().string();
            std::vector<std::string> kept;
            for (const auto& k : keep) kept.push_back(fs::path(k).filename().string());
            std::error_code ec;
            for (const auto& f : FolderNames(name))
                if (Logic::IsGeneratedOf(leaf, f) && std::ranges::find(kept, f) == kept.end())
                    fs::remove(MeshesDir() / fs::path(name).parent_path() / f, ec);
        }

        // Log text of a game string (ANSI code page); the raw bytes when it does not convert.
        std::string SafeText(const std::string& s) {
            try {
                return PathText(fs::path(s));
            } catch (...) {
                return s;
            }
        }

        void Notify(std::string msg) {
            SKSE::GetTaskInterface()->AddTask([msg = std::move(msg)] { RE::SendHUDMessage::ShowHUDMessage(msg.c_str()); });
        }

        std::size_t Bytes(const ubeconv::SliderBody& b) {
            std::size_t n = (b.base.size() + b.normals.size()) * sizeof(ubeconv::Vector3);
            for (const auto& [name, diff] : b.sliders) n += diff.size() * (sizeof(std::uint32_t) + sizeof(ubeconv::Vector3) + 2 * sizeof(void*));
            return n;
        }

        void IndexProjects(const fs::path& bodySlide) {
            std::size_t sets = 0, bad = 0;
            std::error_code ec;
            for (fs::directory_iterator it(bodySlide / "SliderSets", ec), end; !ec && it != end; it.increment(ec)) {
                auto ext = it->path().extension().wstring();
                std::ranges::transform(ext, ext.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (ext != L".osp") continue;
                try {
                    for (const auto& s : ubeconv::ReadOsp(it->path())) {
                        std::vector<Logic::ShapeInfo> shapes;
                        for (const auto& sh : s.shapes) shapes.push_back({sh.name, 0});
                        std::vector<std::string> sliders;
                        for (const auto& sl : s.sliders) sliders.push_back(sl.name);
                        g_projects[Logic::ProjectKey(s.outputPath, s.outputFile)].push_back(
                            {bodySlide / "ShapeData" / Utf8Path(s.dataFolder) / Utf8Path(s.sourceFile),
                             Logic::Has3BAEvidence(shapes, sliders)});
                        ++sets;
                    }
                } catch (...) {
                    ++bad;
                    logger::warn("AutoConvert: unreadable slider set skipped: {}", PathText(it->path()));
                }
            }
            if (ec) logger::warn("AutoConvert: listing slider sets failed: {}", ec.message());
            logger::info("AutoConvert: {} slider sets indexed ({} projects), {} files unreadable", sets, g_projects.size(), bad);
        }

        void LoadManifest() {
            std::ifstream in(GenDir() / "UBEComp.manifest", std::ios::binary);
            if (!in) return;
            std::stringstream text;
            text << in.rdbuf();
            g_manifest = Logic::ParseManifest(text.str());
            logger::info("AutoConvert: manifest has {} entries", g_manifest.size());
        }

        void SaveManifest() {
            const auto file = GenDir() / "UBEComp.manifest";
            fs::create_directories(GenDir());
            {
                std::ofstream out(Tmp(file), std::ios::binary | std::ios::trunc);
                out << Logic::FormatManifest(g_manifest);
                out.close();
                if (!out) throw std::runtime_error("cannot write " + PathText(Tmp(file)));
            }
            fs::rename(Tmp(file), file);
        }

        void Record(Logic::ManifestEntry e) {
            const auto it = std::ranges::find(g_manifest, e.output, &Logic::ManifestEntry::output);
            if (it != g_manifest.end()) *it = std::move(e);
            else g_manifest.push_back(std::move(e));
            try {
                SaveManifest();
            } catch (const std::exception& ex) {
                logger::error("AutoConvert: manifest not saved: {}", ex.what());
            }
        }

        // The user's built UBE torso of a weight variant (0 or 1).
        fs::path BuiltTorso(int variant) {
            return MeshesDir() / "!UBE" / "Body" / ("femalebody_tangent_" + std::to_string(variant) + ".nif");
        }

        // The user's UBE body must be built from Zeroed Sliders (+ Build Morphs), else generated armor will not fit.
        void CheckZeroed() {
            for (const int variant : {0, 1}) {
                const auto file = BuiltTorso(variant);
                std::error_code ec;
                if (!fs::is_regular_file(file, ec)) {
                    logger::warn("AutoConvert: {} not found as loose file, zeroed-build check skipped", PathText(file));
                    continue;
                }
                std::vector<ubeconv::Vector3> built;
                std::string error;
                const bool read = Guarded(
                    [&] {
                        nifly::NifFile nif;
                        if (nif.Load(file) != 0) throw std::runtime_error("cannot load");
                        auto* shape = ubeconv::FindShape(nif, g_assets->torso.shape);
                        if (!shape) throw std::runtime_error("shape " + g_assets->torso.shape + " missing");
                        built = ubeconv::GlobalVerts(nif, shape);
                    },
                    error);
                if (!read) {
                    logger::warn("AutoConvert: zeroed-build check skipped for {}: {}", PathText(file), error);
                    continue;
                }
                // The project's own slider values (SkinnyMorph, NipplesShowUp) apply in a zeroed build too.
                if (!Logic::IsZeroedBuild(built, ubeconv::DefaultShape(g_assets->torso, variant), 0.05f)) {
                    logger::warn("AutoConvert: {} is not a zeroed build; build the UBE body with the Zeroed Sliders "
                                 "preset and Build Morphs, or converted armor will not fit",
                                 PathText(file));
                    Notify("UBEComp: UBE body not built with Zeroed Sliders + Morphs - converted armor may not fit");
                    return;
                }
            }
        }

        // Heavy one-time setup, on the worker at the first job. False: auto conversion is off.
        bool Prepare() {
            if (g_prepared) return g_assets != nullptr;
            g_prepared = true;
            const auto bodySlide = g_data / "CalienteTools" / "BodySlide";
            std::string error;
            std::unique_ptr<ubeconv::Assets> assets;
            if (!Guarded([&] { assets = ubeconv::LoadAssets({bodySlide}); }, error)) {
                logger::error("AutoConvert: conversion references missing ({}), auto conversion off", error);
                g_off = true;
                Notify("UBEComp: UBE conversion references missing - auto conversion off");
                return false;
            }
            const auto& a = *assets;
            const std::size_t bytes = Bytes(a.ref) + Bytes(a.torso) + Bytes(a.hands) + Bytes(a.feet) + Bytes(a.ube) +
                                      (a.refIndex.Points().size() + a.ubeIndex.Points().size()) * sizeof(ubeconv::Vector3);
            logger::info("AutoConvert: conversion references loaded, about {} MB", bytes >> 20);
            g_assets = std::move(assets);
            IndexProjects(bodySlide);
            LoadManifest();
            CheckZeroed();
            return true;
        }

        // Among the slider sets that build this mesh, one whose ShapeData nif exists; 3BA ones first
        // (a mod's CBBE and 3BA projects often share the output path).
        const Project* PickProject(const std::string& key) {
            const auto it = g_projects.find(key);
            if (it == g_projects.end()) return nullptr;
            const Project* pick = nullptr;
            for (const auto& p : it->second) {
                std::error_code ec;
                if (!fs::is_regular_file(p.source, ec)) continue;
                if (p.evidence) return &p;
                if (!pick) pick = &p;
            }
            return pick;
        }

        // The loose nif has a 3BA body part (Logic::Has3BAEvidence); false if missing or unreadable.
        bool MeshHas3BA(const fs::path& file) {
            std::error_code ec;
            if (!fs::is_regular_file(file, ec)) return false;
            std::vector<Logic::ShapeInfo> shapes;
            std::string error;
            const bool read = Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(file) != 0) throw std::runtime_error("cannot load");
                    for (auto* s : nif.GetShapes()) shapes.push_back({s->name.get(), s->GetNumVertices()});
                },
                error);
            return read && Logic::Has3BAEvidence(shapes, {});
        }

        // DIAG (STATUS.md item 25): where new files of this session stay invisible to the engine. Win32 with the
        // engine's relative path (MO2's VFS hooks it), then the engine on the main thread, at once and later.
        void DiagVisibility(const std::vector<std::string>& files) {
            for (const auto& f : files) {
                const auto rel = "Data\\meshes\\" + f;
                const bool attributes = GetFileAttributesA(rel.c_str()) != INVALID_FILE_ATTRIBUTES;
                const HANDLE h = CreateFileA(rel.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
                const bool opens = h != INVALID_HANDLE_VALUE;
                if (opens) CloseHandle(h);
                logger::info("DIAG visibility {}: Win32 attributes {}, opens {}", SafeText(f), attributes, opens);
            }
            std::thread([files] {
                int waited = 0;
                for (const int wait : {0, 10, 60}) {
                    std::this_thread::sleep_for(std::chrono::seconds(wait - waited));
                    waited = wait;
                    SKSE::GetTaskInterface()->AddTask([files, wait] {
                        for (const auto& f : files) {
                            RE::NiPointer<RE::NiNode> model;
                            const auto rc = RE::BSModelDB::Demand(f.c_str(), model, {});
                            logger::info("DIAG engine load of {} on the main thread after {} s: {}", SafeText(f), wait,
                                         rc == RE::BSResource::ErrorCode::kNone && model ? std::string("ok")
                                                                                          : std::format("failed ({})", std::to_underlying(rc)));
                        }
                    });
                }
            }).detach();
        }

        void Process(const std::string& mesh) {
            const auto meshText = SafeText(mesh);
            const auto outs = Logic::GeneratedOutputs(mesh);
            if (!outs) {
                logger::warn("AutoConvert: unsupported mesh path, skipped: {}", meshText);
                return;
            }
            const auto* project = PickProject(Logic::ProjectKeyForMesh(Logic::StripPgDups(mesh)));
            // Only projects for another body (CBBE) found, but the game mesh has a 3BA body: the 3BA project is hidden,
            // e.g. by another mod's slider set file of the same name. Convert what the game shows.
            if (project && !project->evidence && MeshHas3BA(MeshesDir() / fs::path(mesh))) {
                logger::info("AutoConvert: {}: no 3BA BodySlide project found, converting the 3BA game mesh", meshText);
                project = nullptr;
            }
            const auto source = project ? project->source : MeshesDir() / fs::path(mesh);
            std::error_code ec;
            if (!fs::is_regular_file(source, ec)) {
                // Not recorded: the file may become loose later (v1 limit: no BSA reading).
                logger::info("AutoConvert: source not loose: {} ({})", meshText, PathText(source));
                return;
            }
            // Relative to Data: the manifest travels with a shared !UBEGen and must not carry the install path.
            const auto relSource = source.lexically_relative(g_data);
            Logic::ManifestEntry entry{outs->meshes.front(), PathText(relSource.empty() ? source : relSource), fs::file_size(source),
                                       static_cast<std::uint64_t>(fs::last_write_time(source).time_since_epoch().count()),
                                       kConverterVersion, false};
            // From ShapeData the material comes from the game mesh, which a patcher (PGPatcher TruePBR) may have
            // changed; a rebuild in BodySlide changes it too, and with it the zapped shapes.
            fs::path material;
            if (project) {
                const auto game = MeshesDir() / fs::path(mesh);
                if (fs::is_regular_file(game, ec)) {
                    material = game;
                    entry.materialSize = fs::file_size(game);
                    entry.materialMtime = static_cast<std::uint64_t>(fs::last_write_time(game).time_since_epoch().count());
                }
            }
            const auto it = std::ranges::find(g_manifest, entry.output, &Logic::ManifestEntry::output);
            const bool outputsThere = std::ranges::all_of(outs->meshes, [](const std::string& m) { return CurrentFile(m).has_value(); });
            const Logic::ManifestEntry* known = it == g_manifest.end() || (it->ok && !outputsThere) ? nullptr : &*it;
            if (!Logic::NeedsConversion(known, entry)) {
                logger::info("AutoConvert: {} up to date ({}), skipped", meshText, known->ok ? "ok" : "failed before");
                return;
            }

            // Shapes for the "already UBE" and 3BA-evidence checks.
            std::vector<Logic::ShapeInfo> shapes;
            bool alreadyUbe = false;
            std::string error;
            const bool read = Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(source) != 0) throw std::runtime_error("cannot load " + PathText(source));
                    for (auto* s : nif.GetShapes()) {
                        shapes.push_back({s->name.get(), s->GetNumVertices()});
                        std::string tex;
                        nif.GetTextureSlot(s, tex, 0);
                        // A body texture that is no built-in 3BA part is a UBE body (centroid irrelevant here).
                        if (ubeconv::IsBodyTexture(tex) && ubeconv::ClassifyTexture(tex, 0.0f) == ubeconv::PartKind::Armor)
                            alreadyUbe = true;
                    }
                },
                error);
            if (!read) {
                logger::error("AutoConvert: {}: {}", meshText, error);
                return Record(entry);
            }
            if (alreadyUbe) {
                logger::info("AutoConvert: already UBE: {}", meshText);
                return Record(entry);
            }
            if (!Logic::Has3BAEvidence(shapes, {}) && !(project && project->evidence)) {
                if (!State::GetSettings().convertUnknown) {
                    // Not recorded, so switching bConvertUnknown on later converts it.
                    logger::info("AutoConvert: body unknown, not converted: {}", meshText);
                    return;
                }
                logger::info("AutoConvert: no 3BA evidence, assumed 3BA: {}", meshText);
            }

            // The armor shapes the user's build kept; a zapped bra stays in the ShapeData.
            std::vector<std::string> built;
            if (!material.empty()) {
                std::string ignored;
                Guarded(
                    [&] {
                        nifly::NifFile nif;
                        if (nif.Load(material) != 0) return;
                        for (auto* s : nif.GetShapes()) built.push_back(s->name.get());
                    },
                    ignored);
            }

            // Fresh file names per conversion (Logic::StampedName): the engine keeps models and SKEE tri files by path
            // for the session. An old tri on the rebuilt mesh, or a held old weight variant blended with the new one,
            // stretches it into spikes.
            const auto stamp = static_cast<std::uint64_t>(fs::file_time_type::clock::now().time_since_epoch().count());
            std::vector<std::string> files;
            for (const auto& m : outs->meshes) files.push_back(Logic::StampedName(m, stamp));
            const auto triRel = Logic::StampedName(outs->tri, stamp);
            const auto tri = MeshesDir() / triRel;
            const auto first = MeshesDir() / files.front();
            // The files of an earlier conversion, there since the game started (each project converts once per
            // session): the engine sees them, and keeps them if it cannot see the new ones.
            std::vector<std::optional<std::string>> before;
            for (const auto& m : outs->meshes) before.push_back(CurrentFile(m));
            const auto triBefore = CurrentFile(outs->tri);
            ubeconv::ConvertReport report;
            const auto removeTemps = [&] {
                for (const auto& f : files) fs::remove(Tmp(MeshesDir() / f), ec);
                fs::remove(Tmp(tri), ec);
            };
            // One conversion per weight variant: the spliced torso is the user's built one of that weight, so the neck
            // seam meets the head. The .tri is the same for all.
            for (std::size_t i = 0; i < files.size(); ++i) {
                ubeconv::ConvertOptions options;
                options.bodyTriPath = triRel;
                options.builtTorso = BuiltTorso(outs->meshes[i].ends_with("_0.nif") ? 0 : 1);
                options.armorShapes = built;
                options.materialSource = material;
                if (!Guarded([&] { report = ubeconv::Convert(*g_assets, source, Tmp(MeshesDir() / files[i]), Tmp(tri), options); }, error)) {
                    removeTemps();
                    logger::error("AutoConvert: {}: {}", meshText, error);
                    return Record(entry);
                }
            }
            try {
                fs::rename(Tmp(tri), tri);
                for (std::size_t i = 1; i < files.size(); ++i) fs::rename(Tmp(MeshesDir() / files[i]), MeshesDir() / files[i]);
                fs::rename(Tmp(first), first);
            } catch (const std::exception& e) {
                // Environmental (locked file, disk full): not recorded, retried next session.
                removeTemps();
                logger::error("AutoConvert: {}: publishing failed: {}", meshText, e.what());
                return;
            }
            entry.ok = true;
            Record(entry);
            logger::info("AutoConvert: converted {} ({} shapes, {} with UBE body weights, {} body parts replaced, {} left out as in the "
                         "built mesh, {} with the material of the game mesh, {} without breast physics under a rigid armor) -> {}",
                         meshText, report.converted.size(), report.weighted.size(), report.replacedBody.size(), report.left.size(),
                         report.material.size(), report.folded.size(), PathText(first));
            // The engine loads the new files once here. Files first written during a session stay invisible to it until
            // the next start (STATUS.md items 13 and 20); then the earlier conversion stays this session, else the
            // original. The next start picks the new files (Logic::PickGenerated).
            bool loads = true;
            for (const auto& f : files) {
                RE::NiPointer<RE::NiNode> model;
                const auto rc = RE::BSModelDB::Demand(f.c_str(), model, {});
                const bool ok = rc == RE::BSResource::ErrorCode::kNone && model;
                loads = loads && ok;
                logger::info("AutoConvert: engine load of {}: {}", SafeText(f), ok ? std::string("ok") : std::format("failed ({})", std::to_underlying(rc)));
            }
            if (!loads) DiagVisibility(files);  // DIAG
            const bool kept = !loads && std::ranges::all_of(before, [](const auto& b) { return b.has_value(); });
            for (std::size_t i = 0; i < files.size(); ++i) {
                const auto name = Logic::NormalizeMeshPath(outs->meshes[i]);
                if (loads) ArmorSelect::SetGenerated(name, Logic::NormalizeMeshPath(files[i]));
                else if (kept) ArmorSelect::SetGenerated(name, Logic::NormalizeMeshPath(*before[i]));
                else ArmorSelect::MarkMissing(name);
            }
            if (kept) logger::info("AutoConvert: {}: the earlier conversion stays until the next start", meshText);
            // After the switch: nothing asks for the old files any more, but for the kept ones.
            for (std::size_t i = 0; i < files.size(); ++i) {
                std::vector<std::string> keep{files[i]};
                if (kept) keep.push_back(*before[i]);
                RemoveStale(outs->meshes[i], keep);
            }
            std::vector<std::string> keepTri{triRel};
            if (kept && triBefore) keepTri.push_back(*triBefore);
            RemoveStale(outs->tri, keepTri);
            // Nothing the player wears changed when the engine cannot see the new files.
            if (loads) BodySwap::Rebuild3D();
        }

        // Used from catch handlers: must not throw.
        void LogFailure(const std::string& mesh, const char* what) noexcept {
            try {
                logger::error("AutoConvert: {}: {}", SafeText(mesh), what);
            } catch (...) {
            }
        }

        // Detached and never stopped: at process exit the OS ends it; no join in DLL_PROCESS_DETACH.
        void Run() {
            SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
            for (;;) {
                // "The game never crashes because of B": nothing escapes this thread.
                std::string mesh;
                try {
                    {
                        std::unique_lock lock(g_lock);
                        g_cv.wait(lock, [] { return !g_queue.empty(); });
                        mesh = std::move(g_queue.front());
                        g_queue.pop_front();
                    }
                    if (Prepare()) Process(mesh);
                } catch (const std::exception& e) {
                    LogFailure(mesh, e.what());
                } catch (...) {
                    LogFailure(mesh, "unknown exception");
                }
            }
        }
    }  // namespace

    void Request(const std::string& normalizedMesh, RE::TESObjectARMO* armor) {
        try {
            if (g_off || !armor) return;
            if (Logic::IsHeadItem(armor->bipedModelData.bipedObjectSlots.underlying())) return;  // B2
            {
                std::lock_guard lock(g_lock);
                if (!g_keys.insert(Logic::ProjectKeyForMesh(normalizedMesh)).second) return;
                g_queue.push_back(normalizedMesh);
            }
            g_cv.notify_one();
        } catch (...) {
            // bad_alloc at most; the armor simply stays unconverted
        }
    }

    void Install() {
        if (!State::GetSettings().autoConvert) {
            logger::info("AutoConvert: off (bEnabled=0)");
            return;
        }
        g_data = fs::current_path() / "Data";
        std::thread(Run).detach();
        // Last: if anything above throws, ArmorSelect runs without a callback (main.cpp catches).
        ArmorSelect::SetConvertCallback(Request);
        logger::info("AutoConvert: worker started, data folder {}", PathText(g_data));
    }
}

#include "AutoConvert.h"

#include "ArmorSelect.h"
#include "BodySwap.h"
#include "Logic.h"
#include "Seh.h"
#include "State.h"

#include "ubeconv.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cwctype>
#include <deque>
#include <format>
#include <fstream>
#include <future>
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
        std::unordered_map<std::string, std::unordered_set<RE::FormID>> g_wearers;  // project key -> armors that showed it
        std::atomic_bool g_off = false;
        fs::path g_data;  // Data folder; set before the worker starts

        // Worker thread only.
        struct Project {
            fs::path source;  // ShapeData nif
            bool evidence = false;
            std::vector<std::string> shapes;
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
                        std::vector<std::string> names;
                        for (const auto& sh : s.shapes) {
                            shapes.push_back({sh.name, 0});
                            names.push_back(sh.name);
                        }
                        std::vector<std::string> sliders;
                        for (const auto& sl : s.sliders) sliders.push_back(sl.name);
                        g_projects[Logic::ProjectKey(s.outputPath, s.outputFile)].push_back(
                            {bodySlide / "ShapeData" / Utf8Path(s.dataFolder) / Utf8Path(s.sourceFile),
                             Logic::Has3BAEvidence(shapes, sliders), std::move(names)});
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

        // The shapes of a loose nif; empty if missing or unreadable.
        std::vector<Logic::ShapeInfo> LooseShapes(const fs::path& file) {
            std::error_code ec;
            if (!fs::is_regular_file(file, ec)) return {};
            std::vector<Logic::ShapeInfo> shapes;
            std::string error;
            const bool read = Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(file) != 0) throw std::runtime_error("cannot load");
                    for (auto* s : nif.GetShapes()) shapes.push_back({s->name.get(), s->GetNumVertices()});
                },
                error);
            return read ? shapes : std::vector<Logic::ShapeInfo>{};
        }

        // The slider set that built this mesh (Logic::PickProject against the game mesh `built`).
        const Project* PickProject(const std::string& key, const std::vector<Logic::ShapeInfo>& built) {
            const auto it = g_projects.find(key);
            if (it == g_projects.end()) return nullptr;
            std::vector<Logic::ProjectCandidate> candidates;
            for (const auto& p : it->second) {
                std::error_code ec;
                candidates.push_back({fs::is_regular_file(p.source, ec), p.evidence, p.shapes});
            }
            std::vector<std::string> names;
            for (const auto& s : built) names.push_back(s.name);
            const auto pick = Logic::PickProject(candidates, names);
            return pick ? &it->second[*pick] : nullptr;
        }

        std::string LoadText(RE::BSResource::ErrorCode rc, bool model) {
            return rc == RE::BSResource::ErrorCode::kNone && model ? std::string("ok") : std::format("failed ({})", std::to_underlying(rc));
        }

        // Slots (STATUS.md item 25): the engine sees only loose files that were there when the game started, so a
        // conversion of this session goes into fixed files laid out at an earlier start. One conversion per slot and session:
        // the engine keeps models by path.
        constexpr int kSlots = 64;
        constexpr std::array<std::string_view, 4> kSlotFiles{"_0.nif", "_1.nif", ".nif", ".tri"};
        std::deque<int> g_freeSlots;  // complete since the game started; worker only once it runs

        std::string SlotFile(int slot, std::string_view suffix) {
            return (fs::path("!UBEGen") / "_slots" / std::format("s{:03}{}", slot, suffix)).string();
        }

        // Install: notes the complete slots and lays out the missing files for the next start.
        void PrepareSlots() {
            std::error_code ec;
            fs::remove_all(GenDir() / "_diag", ec);  // probes of the item 25 diagnosis
            fs::create_directories(GenDir() / "_slots", ec);
            int made = 0;
            for (int slot = 0; slot < kSlots; ++slot) {
                bool complete = true;
                for (const auto suffix : kSlotFiles) {
                    const auto path = MeshesDir() / SlotFile(slot, suffix);
                    if (fs::exists(path, ec)) continue;
                    complete = false;
                    // Placeholders: an empty nif, an empty tri.
                    std::string error;
                    const bool written = suffix == ".tri" ? std::ofstream(path, std::ios::binary).good() : Guarded([&] {
                        nifly::NifFile nif;
                        nif.Create(nifly::NiVersion::getSSE());
                        if (nif.Save(path) != 0) throw std::runtime_error("cannot write " + PathText(path));
                    }, error);
                    if (written) ++made;
                }
                if (complete) g_freeSlots.push_back(slot);
            }
            logger::info("AutoConvert: {} slots for conversions in this session, {} slot files laid out for the next start",
                         g_freeSlots.size(), made);
        }

        // Copies a published conversion into the next free slot, its meshes' BODYTRI pointing at the slot's tri. The slot's
        // meshes in the order of `files` (relative to Data\meshes); nullopt if no slot is left or a write fails.
        std::optional<std::vector<std::string>> FillSlot(const std::vector<std::string>& files, const fs::path& tri) {
            if (g_freeSlots.empty()) return std::nullopt;
            const int slot = g_freeSlots.front();
            g_freeSlots.pop_front();  // also after a failed write: its files are in an unknown state
            const auto slotTri = SlotFile(slot, ".tri");
            std::vector<std::string> out;
            std::string error;
            const bool ok = Guarded([&] {
                fs::copy_file(tri, MeshesDir() / slotTri, fs::copy_options::overwrite_existing);
                for (const auto& f : files) {
                    nifly::NifFile nif;
                    if (nif.Load(MeshesDir() / f) != 0) throw std::runtime_error("cannot load " + SafeText(f));
                    ubeconv::SetBodyTri(nif, slotTri);
                    out.push_back(SlotFile(slot, f.ends_with("_0.nif") ? "_0.nif" : f.ends_with("_1.nif") ? "_1.nif" : ".nif"));
                    if (nif.Save(MeshesDir() / out.back()) != 0) throw std::runtime_error("cannot write " + out.back());
                }
            }, error);
            if (!ok) {
                logger::error("AutoConvert: slot {}: {}", slot, error);
                return std::nullopt;
            }
            return out;
        }

        // The worn armor shows the new conversion when its wearer's 3D is rebuilt: each actor near the player wearing an
        // armor of this conversion, the player only when wearing one. A reset of a bystander shows (physics jumps, the
        // weapon blinks), and an NPC kept the old mesh until its cell loaded again.
        void ResetWearers(const std::string& key, const std::string& meshText) {
            std::unordered_set<RE::FormID> armors;
            {
                std::lock_guard lock(g_lock);
                if (const auto it = g_wearers.find(key); it != g_wearers.end()) armors = it->second;
            }
            if (armors.empty()) return;
            SKSE::GetTaskInterface()->AddTask([armors = std::move(armors), meshText] {
                try {
                    std::vector<RE::NiPointer<RE::Actor>> actors;
                    if (auto* player = RE::PlayerCharacter::GetSingleton()) actors.emplace_back(player);
                    if (auto* lists = RE::ProcessLists::GetSingleton())
                        for (auto& h : lists->highActorHandles)
                            if (auto actor = h.get()) actors.push_back(std::move(actor));
                    std::string names;
                    for (const auto& actor : actors) {
                        if (!actor->Is3DLoaded()) continue;
                        const auto& biped = actor->GetBiped(false);
                        if (!biped || std::ranges::none_of(biped->objects, [&](const auto& o) {
                                return o.item && armors.contains(o.item->GetFormID());
                            }))
                            continue;
                        actor->DoReset3D(true);
                        names += std::format("{}{} ({:08X})", names.empty() ? "" : ", ", actor->GetName(), actor->GetFormID());
                    }
                    logger::info("AutoConvert: {}: 3D rebuilt for {}", meshText, names.empty() ? "nobody, not worn nearby" : names);
                } catch (...) {
                    logger::error("AutoConvert: exception in the 3D rebuild of the wearers");
                }
            });
        }

        // The engine loads `files` once on the main thread; "ok" or "failed (n)" each. A loading screen holds the main
        // thread for a while (30 s were too short: the armor stayed unconverted for the session); only this
        // worker waits. Waits at most kMainWait; a timeout counts as failed.
        constexpr auto kMainWait = std::chrono::minutes(5);
        std::vector<std::string> LoadOnMain(const std::vector<std::string>& files) {
            auto done = std::make_shared<std::promise<std::vector<std::string>>>();
            auto result = done->get_future();
            SKSE::GetTaskInterface()->AddTask([files, done] {
                std::vector<std::string> out;
                for (const auto& f : files) {
                    RE::NiPointer<RE::NiNode> model;
                    const auto rc = RE::BSModelDB::Demand(f.c_str(), model, {});
                    out.push_back(LoadText(rc, model != nullptr));
                }
                done->set_value(std::move(out));
            });
            if (result.wait_for(kMainWait) != std::future_status::ready) {
                return std::vector<std::string>(files.size(), "failed (no main thread answer in 5 min)");
            }
            return result.get();
        }

        void Process(const std::string& mesh) {
            const auto meshText = SafeText(mesh);
            const auto outs = Logic::GeneratedOutputs(mesh);
            if (!outs) {
                logger::warn("AutoConvert: unsupported mesh path, skipped: {}", meshText);
                return;
            }
            const auto gameShapes = LooseShapes(MeshesDir() / fs::path(mesh));
            const auto* project = PickProject(Logic::ProjectKeyForMesh(Logic::StripPgDups(mesh)), gameShapes);
            // Only projects for another body (CBBE) found, but the game mesh has a 3BA body: the 3BA project is hidden,
            // e.g. by another mod's slider set file of the same name. Convert what the game shows.
            if (project && !project->evidence && Logic::Has3BAEvidence(gameShapes, {})) {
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
            // Files first written during a session stay invisible to the engine until the next start (STATUS.md items 13,
            // 20 and 25): this session shows a slot copy the engine loads once here. Without one the earlier conversion
            // stays this session, else the original. The next start picks the new files (Logic::PickGenerated).
            auto slot = FillSlot(files, tri);
            if (slot) {
                const auto results = LoadOnMain(*slot);
                bool ok = true;
                for (std::size_t i = 0; i < results.size(); ++i) {
                    logger::info("AutoConvert: engine load of {}: {}", (*slot)[i], results[i]);
                    ok = ok && results[i] == "ok";
                }
                if (!ok) slot.reset();
            } else {
                logger::warn("AutoConvert: {}: no slot left, shown from the next start", meshText);
            }
            const bool loads = slot.has_value();
            const bool kept = !loads && std::ranges::all_of(before, [](const auto& b) { return b.has_value(); });
            for (std::size_t i = 0; i < files.size(); ++i) {
                const auto name = Logic::NormalizeMeshPath(outs->meshes[i]);
                if (loads) ArmorSelect::SetGenerated(name, Logic::NormalizeMeshPath((*slot)[i]));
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
            // Nobody's armor changed when the engine cannot see the new files.
            if (loads) ResetWearers(Logic::ProjectKeyForMesh(mesh), meshText);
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
                const auto key = Logic::ProjectKeyForMesh(normalizedMesh);
                g_wearers[key].insert(armor->GetFormID());
                if (!g_keys.insert(key).second) return;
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
        PrepareSlots();
        std::thread(Run).detach();
        // Last: if anything above throws, ArmorSelect runs without a callback (main.cpp catches).
        ArmorSelect::SetConvertCallback(Request);
        logger::info("AutoConvert: worker started, data folder {}", PathText(g_data));
    }
}

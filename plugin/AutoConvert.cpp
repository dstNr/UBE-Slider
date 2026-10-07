#include "AutoConvert.h"

#include "ArmorSelect.h"
#include "BodySwap.h"
#include "Logic.h"
#include "State.h"

#include "ubeconv.h"

#include <Windows.h>
#include <malloc.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cwctype>
#include <deque>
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

        // No C++ objects with destructors in this frame: __try cannot coexist with unwinding.
        bool SehGuard(void (*fn)(void*), void* ctx) {
            __try {
                fn(ctx);
                return true;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                if (GetExceptionCode() == EXCEPTION_STACK_OVERFLOW) _resetstkoflw();  // restore the guard page
                return false;
            }
        }

        // Runs nifly-backed work: false with `error` on a C++ exception or a crash (access violation) inside.
        // No locks may be held in `fn`: a structured exception skips destructors under /EHsc.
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

        // The user's UBE body must be built from Zeroed Sliders (+ Build Morphs), else generated armor will not fit.
        void CheckZeroed() {
            for (const char* variant : {"_0", "_1"}) {
                const auto file = MeshesDir() / "!UBE" / "Body" / (std::string("femalebody_tangent") + variant + ".nif");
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
                if (!Logic::IsZeroedBuild(built, g_assets->torso.base, 0.05f)) {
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

        void Process(const std::string& mesh) {
            const auto meshText = SafeText(mesh);
            const auto outs = Logic::GeneratedOutputs(mesh);
            if (!outs) {
                logger::warn("AutoConvert: unsupported mesh path, skipped: {}", meshText);
                return;
            }
            const auto* project = PickProject(Logic::ProjectKeyForMesh(mesh));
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
            const auto it = std::ranges::find(g_manifest, entry.output, &Logic::ManifestEntry::output);
            const bool outputsThere = std::ranges::all_of(outs->meshes, [](const std::string& m) {
                std::error_code e;
                return fs::is_regular_file(MeshesDir() / m, e);
            });
            const Logic::ManifestEntry* known = it == g_manifest.end() || (it->ok && !outputsThere) ? nullptr : &*it;
            if (!Logic::NeedsConversion(known, entry.size, entry.mtime, kConverterVersion)) {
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

            const auto first = MeshesDir() / outs->meshes.front();
            const auto tri = MeshesDir() / outs->tri;
            ubeconv::ConvertOptions options;
            options.bodyTriPath = outs->tri;
            ubeconv::ConvertReport report;
            const auto removeTemps = [&] {
                for (const auto& m : outs->meshes) fs::remove(Tmp(MeshesDir() / m), ec);
                fs::remove(Tmp(tri), ec);
            };
            if (!Guarded([&] { report = ubeconv::Convert(*g_assets, source, Tmp(first), Tmp(tri), options); }, error)) {
                removeTemps();
                logger::error("AutoConvert: {}: {}", meshText, error);
                return Record(entry);
            }
            try {
                fs::rename(Tmp(tri), tri);
                for (std::size_t i = 1; i < outs->meshes.size(); ++i) {  // weight variants: same content
                    const auto target = MeshesDir() / outs->meshes[i];
                    fs::copy_file(Tmp(first), Tmp(target), fs::copy_options::overwrite_existing);
                    fs::rename(Tmp(target), target);
                }
                fs::rename(Tmp(first), first);
            } catch (const std::exception& e) {
                // Environmental (locked file, disk full): not recorded, retried next session.
                removeTemps();
                logger::error("AutoConvert: {}: publishing failed: {}", meshText, e.what());
                return;
            }
            entry.ok = true;
            Record(entry);
            logger::info("AutoConvert: converted {} ({} shapes, {} body parts replaced) -> {}", meshText,
                         report.converted.size(), report.replacedBody.size(), PathText(first));
            for (const auto& m : outs->meshes) ArmorSelect::InvalidatePath(Logic::NormalizeMeshPath(m));
            BodySwap::Rebuild3D();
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

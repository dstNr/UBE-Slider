#include "HeadFit.h"

#include "BodySwap.h"
#include "Eyes.h"
#include "GameFiles.h"
#include "Hook.h"
#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <format>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace UBEComp::HeadFit {

    namespace {
        struct Fit {
            ubeconv::HeadSurface vanilla;
            std::vector<nifly::Triangle> ubeTris;  // the UBE reference head's, shared by the player's UBE head
            ubeconv::PointIndex ube;               // the UBE reference head, for the space check
            ubeconv::HeadSurface ubeRef;           // the same, unmorphed surface for FitPartMorphed
            // Both heads evened out (ubeconv::EvenHead): hair is measured and fitted on them, so it does not take the
            // shape of the ears.
            std::optional<ubeconv::HeadSurface> vanillaEven, ubeRefEven;
            // The player's evened head (morphs in, ear sliders out): hair is fitted to it and follows it.
            std::optional<ubeconv::EvenMorph> evenMorph;
            bool checked = false;  // main thread: the player's UBE head was compared with `ube`
            // PartKey -> Measure, nullopt if the part cannot be measured. Under g_partsLock; only the ticker thread adds,
            // entries are never changed or erased.
            std::unordered_map<std::string, std::optional<ubeconv::PartHeights>> parts;
        };
        std::unordered_map<const RE::TESRace*, std::shared_ptr<Fit>> g_fits;  // vanilla race -> fit of its female heads
        std::atomic_bool g_off = false;                                       // the space check failed
        std::mutex g_partsLock;                                               // Fit::parts

        // Main thread only.
        struct Done {
            const RE::NiPoint3* data = nullptr;
            std::string name;  // the shape's: a rebuilt shape of the same name takes the fit over
            std::uint64_t sum = 0;
            std::vector<RE::NiPoint3> fitted;  // FOD content right after our write
            std::vector<RE::NiPoint3> offset;  // the shape-space offsets we added: content minus our base
            std::uint64_t head = 0;            // the UBE head and lashes the full fit was for (Tick's headSum)
            std::uint64_t followed = 0;        // the head `offset` follows
            bool provisional = false;          // FOD changed under us; the last offset was put back, a full fit is due
            // The last full fit: FOD right after it, and each vertex bound to the head it was fitted to (followed until the
            // next full fit).
            std::vector<RE::NiPoint3> fullFitted;
            std::vector<RE::NiPoint3> fullBase;  // our base then: the part's own chargen morph since is base minus this
            std::vector<ubeconv::HeadBinding> bind;
            std::shared_ptr<const std::vector<ubeconv::Vector3>> boundHead;
            bool even = false;  // bound to the evened head (hair), not the real one
            // What the full fit was made for besides name and fullBase (Logic::KeptFits).
            const void* owner = nullptr;  // its Fit, compared only
            std::shared_ptr<const std::vector<ubeconv::Vector3>> headVerts;
            std::vector<ubeconv::Vector3> lashes;
        };
        std::unordered_map<const RE::BSGeometry*, Done> g_done;  // shape -> its FOD after our last write (engine notes §12.4)
        Logic::KeptFits<Done> g_kept;                             // main thread: the last full fits, worn or not
        std::unordered_set<std::string> g_skipLogged;

        // The longest single piece of HeadFit's work on the main thread since the last "head ready", for the log.
        std::chrono::steady_clock::duration g_longest{};
        struct MainThreadTime {
            const std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
            ~MainThreadTime() { g_longest = std::max(g_longest, std::chrono::steady_clock::now() - start); }
        };

        // Copies the shape's FOD into its dynamic data (engine notes §12.2).
        void UpdateModelFace(RE::NiAVObject* geo) {
            using Fn = std::uint32_t(RE::NiAVObject*);
            static const REL::Relocation<Fn> fn{RELOCATION_ID(26458, 27044)};
            fn(geo);
        }

        struct Mesh {
            std::vector<ubeconv::Vector3> verts;
            std::vector<nifly::Triangle> tris;
        };

        // A head nif's largest shape in head-bone space; nullopt (logged) if unreadable or not skinned to the head bone.
        std::optional<Mesh> HeadMesh(const char* model) {
            const auto key = Logic::NormalizeMeshPath(model);
            nifly::NifFile nif;
            std::string error;
            Mesh mesh;
            const auto read = [&] {
                auto* shape = ubeconv::LargestShape(nif);
                if (shape && shape->GetTriangles(mesh.tris)) mesh.verts = ubeconv::HeadBoneVerts(nif, shape);
            };
            if (!GameFiles::LoadNif(key, nif, error) || !Guarded(read, error)) {
                logger::error("HeadFit: {}: {}", key, error);
                return std::nullopt;
            }
            if (mesh.verts.empty() || mesh.tris.empty()) {
                logger::error("HeadFit: {}: no triangle shape skinned to the head bone", key);
                return std::nullopt;
            }
            return mesh;
        }

        // `even`: measured over the evened vanilla head, for hair.
        std::string PartKey(const std::string& nif, std::size_t count, bool even) {
            return nif + "|" + std::to_string(count) + (even ? "|even" : "");
        }

        // Measure ran for this part and failed.
        bool Unmeasurable(const Fit& fit, const std::string& key) {
            std::scoped_lock lock(g_partsLock);
            const auto it = fit.parts.find(key);
            return it != fit.parts.end() && !it->second;
        }

        // Ticker thread: the part's nif shape with `count` vertices as made for the vanilla head: the heights it keeps over
        // the UBE head. Morphs move a part with its head, so the nif holds the heights it was made for. nullptr (logged
        // once) if the nif has no such shape. 50 to 240 ms for hair, once per part and session: too long for a frame.
        const ubeconv::PartHeights* Measure(Fit& fit, const std::string& name, const std::string& path, std::size_t count, bool even) {
            const auto key = PartKey(path, count, even);
            {
                std::scoped_lock lock(g_partsLock);
                if (const auto it = fit.parts.find(key); it != fit.parts.end()) return it->second ? &*it->second : nullptr;
            }
            const auto start = std::chrono::steady_clock::now();
            std::optional<ubeconv::PartHeights> heights;
            nifly::NifFile nif;
            std::string error = std::format("no triangle shape skinned to the head bone with {} vertices", count);
            const auto read = [&] {
                for (auto* shape : nif.GetShapes()) {
                    const auto verts = ubeconv::HeadBoneVerts(nif, shape);
                    std::vector<nifly::Triangle> tris;
                    if (verts.size() != count || !shape->GetTriangles(tris)) continue;
                    heights = ubeconv::MeasurePart(even ? *fit.vanillaEven : fit.vanilla, verts, tris);
                    return;
                }
            };
            if (!GameFiles::LoadNif(path, nif, error) || !Guarded(read, error) || !heights) {
                heights.reset();
                logger::warn("HeadFit: {} skipped, {}: {}", name, path, error);
            } else {
                logger::info("HeadFit: {} measured ({} ms)", name,
                             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
            }
            std::scoped_lock lock(g_partsLock);
            const auto& entry = fit.parts.emplace(key, std::move(heights)).first->second;
            return entry ? &*entry : nullptr;
        }

        std::uint64_t Checksum(const RE::NiPoint3* data, std::uint32_t count) {
            std::uint64_t h = 1469598103934665603ull;  // FNV-1a
            const auto* bytes = reinterpret_cast<const unsigned char*>(data);
            for (std::size_t i = 0; i < count * sizeof(RE::NiPoint3); ++i) h = (h ^ bytes[i]) * 1099511628211ull;
            return h;
        }

        // The player's head parts by EditorID, which is the shape name (engine notes §10.1); extra parts included.
        void Collect(RE::BGSHeadPart* part, std::unordered_map<std::string_view, RE::BGSHeadPart*>& out) {
            if (!part || !out.emplace(part->formEditorID.c_str(), part).second) return;
            for (auto* extra : part->extraParts) Collect(extra, out);
        }

        // Shape vertex space -> head-bone space: the skin-to-bone transform of ubeconv::kHeadBone, as
        // ubeconv::HeadBoneVerts does offline (engine notes §12.3). nullopt if the shape is not skinned to the head bone.
        std::optional<RE::NiTransform> ToHeadBone(RE::BSGeometry* geo) {
            auto* skin = geo->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!data || !skin->bones) return std::nullopt;
            for (std::uint32_t i = 0; i < data->GetBoneCount(); ++i) {
                const auto* bone = skin->bones[i];
                if (bone && bone->name == ubeconv::kHeadBone) {
                    return reinterpret_cast<const RE::NiSkinData::BoneData*>(data->GetBoneDataAddress(i))->skinToBone;
                }
            }
            return std::nullopt;
        }

        // FOD whose counts match the shape (engine notes §12.1), else nullptr.
        RE::BSFaceGenBaseMorphExtraData* UsableFod(RE::BSGeometry* geo) {
            auto* tri = geo->AsTriShape();
            auto* fod = geo->GetExtraData<RE::BSFaceGenBaseMorphExtraData>("FOD");
            if (!tri || !fod || !fod->vertexData) return nullptr;
            const std::uint32_t count = tri->GetTrishapeRuntimeData().vertexCount;
            return fod->vertexCount == count && fod->modelVertexCount == count ? fod : nullptr;
        }

        // The player's UBE head in head-bone space must lie on the UBE reference head, else the spaces differ.
        // 1.0: chargen morphs and sculpt move single regions by a few units, not the whole head.
        bool SpaceMatches(const RE::NiTransform& toBone, const RE::BSFaceGenBaseMorphExtraData* fod, const ubeconv::PointIndex& ube) {
            double sum = 0.0;
            for (std::uint32_t i = 0; i < fod->vertexCount; ++i) {
                const auto b = toBone * fod->vertexData[i];
                sum += ube.NearestDistance({b.x, b.y, b.z});
            }
            const double mean = sum / fod->vertexCount;
            logger::info("HeadFit: player head against the UBE reference, mean distance {:.3f}", mean);
            return mean < 1.0;
        }

        // FOD without our offset. A rebuild drops it; SKEE and relative morphs edit FOD in place (`vertexData[i] += diff`,
        // engine notes §12.2) and keep it: content nearer our last write than that write minus the offset still holds it.
        std::vector<RE::NiPoint3> Base(const RE::BSFaceGenBaseMorphExtraData* fod, const Done* last) {
            std::vector<RE::NiPoint3> base(fod->vertexData, fod->vertexData + fod->vertexCount);
            if (!last || last->data != fod->vertexData || last->fitted.size() != base.size()) return base;
            double toFitted = 0.0, toUnfitted = 0.0;  // sums: same vertex count, so the means compare alike
            for (std::size_t i = 0; i < base.size(); ++i) {
                toFitted += base[i].GetDistance(last->fitted[i]);
                toUnfitted += base[i].GetDistance(last->fitted[i] - last->offset[i]);
            }
            if (toFitted < toUnfitted) {
                for (std::size_t i = 0; i < base.size(); ++i) base[i] -= last->offset[i];
            }
            return base;
        }

        std::vector<ubeconv::Vector3> HeadBone(const RE::NiTransform& toBone, const RE::NiPoint3* data, std::size_t count) {
            std::vector<ubeconv::Vector3> out;
            out.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                const auto b = toBone * data[i];
                out.emplace_back(b.x, b.y, b.z);
            }
            return out;
        }

        // The player's UBE head and UBE's own lashes in head-bone space, from their FOD. `sum` covers both: what the parts
        // are fitted to.
        struct Head {
            std::vector<ubeconv::Vector3> verts;
            std::vector<ubeconv::Vector3> lashes;  // empty without UBE lashes
            std::uint64_t sum = 0;
        };

        // One fit round: built by Tick on the main thread, computed on the ticker thread (a refit takes about 100 ms, too
        // long for a frame while a RaceMenu slider moves), written back by Commit on the main thread.
        struct Job {
            std::shared_ptr<Fit> fit;
            Head head;  // its verts moved into headVerts
            std::shared_ptr<const std::vector<ubeconv::Vector3>> headVerts;
            std::shared_ptr<const std::vector<ubeconv::Vector3>> headEven;  // EvenMorph of headVerts, if a part is hair
            float fadeStart = 0.0f, fadeEnd = 0.0f;
            struct Part {
                const RE::BSGeometry* geo = nullptr;  // compared only, never dereferenced off the main thread
                const RE::NiPoint3* data = nullptr;
                std::uint64_t sum = 0;  // FOD content the job was built from; Commit writes only onto that
                RE::NiTransform toBone;
                std::string name, nif;                           // for Measure
                bool lashes = false;                             // placed with FitLashes, not measured
                std::vector<RE::NiPoint3> base;                  // FOD without our offset
                std::vector<RE::NiPoint3> offset;                // shape space, the result; empty: not measurable
                std::vector<ubeconv::HeadBinding> bind;          // the fitted vertices bound to the head
                int smooth = 0;  // ubeconv::FitPart rounds: [HeadFit] iHairSmooth for hair and misc parts, 0 for brows, scars and lashes
            };
            std::vector<Part> parts;
            bool failed = false;
            long long ms = 0;
        };
        std::mutex g_jobLock;
        std::shared_ptr<Job> g_pending;  // built, not yet taken by the ticker thread
        std::atomic_bool g_busy = false;    // a job is between Tick and Commit
        std::atomic_bool g_queued = false;  // a Tick task is queued
        std::atomic_bool g_raceMenu = false;  // RaceMenu is open: tick about every frame
        std::uint64_t g_lastHead = 0;                           // main thread: the head seen by the last tick
        std::chrono::steady_clock::time_point g_headSince;    // and since when

        using Parts = std::unordered_map<std::string_view, RE::BGSHeadPart*>;

        // The player's fit, or nullptr when foreign parts are not fitted (UBE head off, male, fitting off).
        std::shared_ptr<Fit> CurrentFit(RE::PlayerCharacter* player) {
            auto* npc = player ? player->GetActorBase() : nullptr;
            if (g_off || !npc || !BodySwap::UbeHead()) return nullptr;
            const auto it = g_fits.find(player->GetRace());
            return it != g_fits.end() ? it->second : nullptr;
        }

        Parts PlayerParts(RE::Actor* actor) {
            Parts parts;
            auto* npc = actor->GetActorBase();
            for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) Collect(npc->headParts[i], parts);
            return parts;
        }

        // The player's UBE head (the space check once per fit) and UBE's lashes. nullopt when there is no usable UBE head
        // yet (the head is still being built), it does not match the reference (logged), or the space check failed.
        std::optional<Head> PlayerHead(Fit& ref, RE::NiNode* face, const Parts& parts) {
            std::optional<Head> head;
            for (auto& child : face->GetChildren()) {
                const auto it = child ? parts.find(child->name.c_str()) : parts.end();
                if (it == parts.end() || !Records::UbeMade(it->second) ||
                    it->second->type.get() != RE::BGSHeadPart::HeadPartType::kFace) {
                    continue;
                }
                auto* geo = child->AsDynamicTriShape();
                const auto* fod = geo ? UsableFod(geo) : nullptr;
                const auto toBone = geo ? ToHeadBone(geo) : std::nullopt;
                if (!fod || !toBone) {
                    if (g_skipLogged.emplace(child->name.c_str()).second) {
                        logger::warn("HeadFit: UBE head {} unusable for the space check, {}", child->name.c_str(),
                                     !geo ? "not a dynamic shape" : fod ? "not skinned to the head bone" : "no FOD matching its vertex count");
                    }
                    continue;
                }
                if (!ref.checked) {
                    ref.checked = true;
                    if (!SpaceMatches(*toBone, fod, ref.ube)) {
                        logger::error("HeadFit: head parts are not in the reference space, fitting off");
                        g_off = true;
                        Records::FilterRaceMenu(BodySwap::UbeHead());  // Active() is false now
                        return std::nullopt;
                    }
                }
                if (fod->vertexCount != ref.ube.Points().size()) {  // the reference's triangles would not fit
                    if (g_skipLogged.emplace(child->name.c_str()).second) {
                        logger::error("HeadFit: UBE head {} has {} vertices, the reference {}, fitting skipped",
                                      child->name.c_str(), fod->vertexCount, ref.ube.Points().size());
                    }
                    return std::nullopt;
                }
                head.emplace();
                head->verts = HeadBone(*toBone, fod->vertexData, fod->vertexCount);
                head->sum = Checksum(fod->vertexData, fod->vertexCount);
                break;
            }
            if (!head) return std::nullopt;

            // UBE's own lashes, the target for foreign lashes (FitLashes).
            std::uint64_t lashSum = 0;
            for (auto& child : face->GetChildren()) {
                const auto it = child ? parts.find(child->name.c_str()) : parts.end();
                if (it == parts.end() || !Records::UbeMade(it->second) ||
                    it->second->type.get() != RE::BGSHeadPart::HeadPartType::kFacialHair) {
                    continue;
                }
                auto* geo = child->AsDynamicTriShape();
                const auto* fod = geo ? UsableFod(geo) : nullptr;
                const auto toBone = geo ? ToHeadBone(geo) : std::nullopt;
                if (!fod || !toBone) continue;
                head->lashes = HeadBone(*toBone, fod->vertexData, fod->vertexCount);
                lashSum = Checksum(fod->vertexData, fod->vertexCount);
                break;
            }
            head->sum = head->sum * 1099511628211ull ^ lashSum;
            return head;
        }

        // Main thread: keeps every eligible shape on the player's UBE head. A face slider moves the head in every frame
        // while it is dragged, and a full fit takes 30 ms or more (in game, 4 parts), so a fitted part follows the head:
        // its position after the last full fit plus the move of the head under each vertex since then (microseconds).
        // The part's own chargen morph (brows have one) is kept, but along the head's move only the larger of the two
        // counts (ubeconv::CombineMoves): most sliders morph head and brows alike, the sum moved the brows twice. While RaceMenu is open, only new parts get a full fit, so the parts do not jump at every pause
        // of a slider; the others get it once the menu is closed. The full fit runs on the ticker thread once the head
        // has held still for 200 ms. Called each tick and right after every slider morph (ApplySliderMorphHook).
        // DIAG (STATUS.md items 31, 32): brows seemed rigid in dialogue and SexLab scenes. Every 2 s, per face part of the
        // player, the dialogue partner and the actor under the crosshair: head part, model and TRI paths with the vertex
        // counts of shape, FOD and each TRI, and the live expression amount (largest distance of the drawn vertices from
        // the FOD base). Logged when a line changes.
        std::chrono::steady_clock::time_point g_diagFaceAt;
        std::unordered_map<std::string, std::string> g_diagFaceLast;  // actor and child name -> last line
        std::unordered_map<std::string, std::string> g_triCounts;     // TRI key -> "n" or "?"
        int g_diagFaceLines = 0;

        std::string TriText(const char* path) {
            if (!path || !*path) return "-";
            const auto key = Logic::NormalizeMeshPath(path);
            auto it = g_triCounts.find(key);
            if (it == g_triCounts.end()) {
                const auto n = GameFiles::TriVertexCount(key);
                it = g_triCounts.emplace(key, n ? std::to_string(*n) : "?").first;
            }
            return std::format("'{}' {}", path, it->second);
        }

        void DiagFace(RE::Actor* actor, std::string_view role) {
            auto* face = actor && actor->GetActorBase() ? actor->GetFaceNode() : nullptr;
            if (!face) return;
            const auto who = std::format("{} {} ({:08X})", role, actor->GetDisplayFullName(), actor->GetFormID());
            const auto parts = PlayerParts(actor);
            for (auto& child : face->GetChildren()) {
                const auto it = child ? parts.find(child->name.c_str()) : parts.end();
                if (it == parts.end()) continue;
                const auto* part = it->second;
                auto* geo = child->AsDynamicTriShape();
                std::uint32_t verts = 0;
                if (auto* tri = child->AsTriShape()) verts = tri->GetTrishapeRuntimeData().vertexCount;
                auto* fod = geo ? geo->GetExtraData<RE::BSFaceGenBaseMorphExtraData>("FOD") : nullptr;
                std::string live = "-";
                if (geo && fod && fod->vertexData && verts && fod->vertexCount == verts) {
                    auto& dyn = geo->GetDynamicTrishapeRuntimeData();
                    RE::BSSpinLockGuard guard(dyn.lock);
                    const auto stride = dyn.dynamicData ? dyn.dataSize / verts : 0;
                    if (stride >= 12) {
                        float most = 0.0f;
                        const auto* bytes = static_cast<const std::uint8_t*>(dyn.dynamicData);
                        for (std::uint32_t i = 0; i < verts; ++i) {
                            const auto* p = reinterpret_cast<const float*>(bytes + std::size_t(i) * stride);
                            most = std::max(most, RE::NiPoint3(p[0], p[1], p[2]).GetDistance(fod->vertexData[i]));
                        }
                        live = std::format("{:.2f}", std::round(most * 20.0f) / 20.0f);
                    }
                }
                const auto line = std::format("{} {} ({:08X}) type {} model '{}' {} | race {} | expr {} | chargen {} | fod {} | live {}",
                                              child->name.c_str(), part->GetFormEditorID(), part->GetFormID(),
                                              static_cast<int>(part->type.get()), part->GetModel() ? part->GetModel() : "", verts,
                                              TriText(part->morphs[RE::BGSHeadPart::MorphIndices::kRaceMorph].model.c_str()),
                                              TriText(part->morphs[RE::BGSHeadPart::MorphIndices::kDefaultMorph].model.c_str()),
                                              TriText(part->morphs[RE::BGSHeadPart::MorphIndices::kChargenMorph].model.c_str()),
                                              fod ? std::to_string(fod->vertexCount) : "-", live);
                auto& last = g_diagFaceLast[std::format("{:08X} {}", actor->GetFormID(), child->name.c_str())];
                if (line == last) continue;
                last = line;
                ++g_diagFaceLines;
                logger::info("DIAG face {} | {}", who, line);
            }
        }

        void DiagFaces() {
            const auto now = std::chrono::steady_clock::now();
            if (g_diagFaceLines >= 10000 || now - g_diagFaceAt < std::chrono::seconds(2)) return;
            g_diagFaceAt = now;
            auto* player = RE::PlayerCharacter::GetSingleton();
            DiagFace(player, "player");
            RE::Actor* speaker = nullptr;
            if (auto* topics = RE::MenuTopicManager::GetSingleton()) {
                auto ref = topics->speaker.get();
                if (!ref) ref = topics->lastSpeaker.get();
                speaker = ref ? ref->As<RE::Actor>() : nullptr;
                if (speaker && speaker != player) DiagFace(speaker, "speaker");
            }
            if (auto* pick = RE::CrosshairPickData::GetSingleton()) {
                const auto ref = pick->GetActiveTarget().get();
                auto* target = ref ? ref->As<RE::Actor>() : nullptr;
                if (target && target != player && target != speaker) DiagFace(target, "crosshair");
            }
        }

        // Main thread only.
        Logic::HeadReady g_ready;
        std::atomic<bool> g_rebuilt{false};  // any thread sets it, the next tick takes it
        std::vector<const RE::NiAVObject*> g_shapes;  // the face's children at the last tick, only compared

        // SKSE mod event "UBESlider_HeadReady" (sender: the player): the head is done after a change, e.g. for a mod that
        // hides a form change behind an effect. Not sent while RaceMenu is open or without the UBE head.
        void AnnounceReady() {
            logger::info("HeadFit: head ready (at most {:.1f} ms at once on the main thread)",
                         std::chrono::duration<double, std::milli>(std::exchange(g_longest, {})).count());
            SKSE::ModCallbackEvent e{"UBESlider_HeadReady", "", 0.0f, RE::PlayerCharacter::GetSingleton()};
            if (auto* source = SKSE::GetModCallbackEventSource()) source->SendEvent(&e);
        }

        int g_diagLines = 0;  // DIAG
        void Tick() {
            g_queued = false;
            const MainThreadTime time;
            try {
                if (g_rebuilt.exchange(false)) g_ready.Changed(std::chrono::steady_clock::now());
                if (State::GetSettings().diag) DiagFaces();  // DIAG
                // A part chosen in RaceMenu goes on the UBE mesh; a CharGen preset's face texture set takes its UBE
                // counterpart (STATUS.md item 39). One rebuild for both (no short-circuit).
                if (Eyes::Poll() | BodySwap::PollFaceTexture()) {
                    BodySwap::Rebuild3D();
                    g_ready.Changed(std::chrono::steady_clock::now());
                }
                auto* ui = RE::UI::GetSingleton();
                const bool wasMenu = g_raceMenu;  // DIAG
                g_raceMenu = ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
                if (!wasMenu && g_raceMenu) g_diagLines = 0;  // DIAG
                auto* player = RE::PlayerCharacter::GetSingleton();
                const auto fit = CurrentFit(player);
                if (!fit) {
                    g_done.clear();  // UBE off or male: the head is rebuilt without our offsets
                    g_ready = {};
                    g_shapes.clear();
                    return;
                }
                auto* face = player->GetFaceNode();
                if (!face) return;  // keep g_done: the 3D may come back with the same fitted shapes
                const auto parts = PlayerParts(player);
                auto head = PlayerHead(*fit, face, parts);
                if (!head) return;
                const auto now = std::chrono::steady_clock::now();
                if (head->sum != g_lastHead) {
                    g_lastHead = head->sum;
                    g_headSince = now;
                    g_ready.Changed(now);
                }
                std::vector<const RE::NiAVObject*> shapes;
                for (auto& child : face->GetChildren()) shapes.push_back(child.get());
                if (shapes != g_shapes) {
                    g_shapes = std::move(shapes);
                    g_ready.Changed(now);
                }

                // Hair follows the evened head (EvenMorph, a few ms), worked out once per tick when needed.
                std::optional<std::vector<ubeconv::Vector3>> headEven;
                const auto HeadEven = [&]() -> const std::vector<ubeconv::Vector3>& {
                    if (!headEven) headEven = fit->evenMorph->Apply(head->verts);
                    return *headEven;
                };

                auto job = std::make_shared<Job>();
                std::unordered_set<const RE::BSGeometry*> seen;
                std::size_t kept = 0;
                for (auto& child : face->GetChildren()) {
                    const auto it = child ? parts.find(child->name.c_str()) : parts.end();
                    if (it == parts.end() || Records::UbeMade(it->second)) continue;
                    const auto type = it->second->type.get();
                    if (type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes) continue;
                    if (Eyes::OnUbeMesh(it->second)) continue;  // brows on the UBE brow mesh fit the UBE head as they are
                    auto* geo = child->AsDynamicTriShape();
                    auto* fod = geo ? UsableFod(geo) : nullptr;
                    const auto toBone = geo ? ToHeadBone(geo) : std::nullopt;
                    if (!fod || !toBone) {
                        if (g_skipLogged.emplace(child->name.c_str()).second) {
                            logger::warn("HeadFit: {} skipped, {}", child->name.c_str(),
                                         !geo ? "not a dynamic shape" : fod ? "not skinned to the head bone" : "no FOD matching its vertex count");
                        }
                        continue;
                    }
                    // Female facial hair is lashes: placed on UBE's lashes, the vanilla head has closed lids.
                    const bool lashes = type == RE::BGSHeadPart::HeadPartType::kFacialHair && !head->lashes.empty();
                    // Brows and scars lie on the skin and keep exact heights; hair is evened out (crumples at the ears).
                    const bool onSkin = type == RE::BGSHeadPart::HeadPartType::kEyebrows || type == RE::BGSHeadPart::HeadPartType::kScar;
                    const int smooth = onSkin || lashes ? 0 : State::GetSettings().headFitHairSmooth;
                    auto nif = Logic::NormalizeMeshPath(it->second->model.c_str());
                    if (!lashes && Unmeasurable(*fit, PartKey(nif, fod->vertexCount, smooth > 0))) continue;
                    seen.insert(geo);
                    auto sum = Checksum(fod->vertexData, fod->vertexCount);
                    auto last = g_done.find(geo);
                    if (last == g_done.end()) {
                        // RaceMenu rebuilds the player's 3D at many slider changes: the new shape takes over the fit of
                        // its gone predecessor at once (followed below) instead of showing unfitted until a full fit.
                        const auto gone = [&](const RE::BSGeometry* g) {
                            return std::ranges::none_of(face->GetChildren(), [&](const auto& c) { return c && c->AsDynamicTriShape() == g; });
                        };
                        const auto old = std::ranges::find_if(g_done, [&](const auto& e) {
                            return e.second.name == child->name.c_str() && e.second.offset.size() == fod->vertexCount && gone(e.first);
                        });
                        if (old != g_done.end()) last = g_done.emplace(geo, old->second).first;
                    }
                    const Done* prev = last != g_done.end() ? &last->second : nullptr;
                    const bool held = prev && prev->data == fod->vertexData && prev->sum == sum;
                    // A 3D rebuild (equipping, RaceMenu, a form change) gives the shape a fresh FOD. If this part was fitted
                    // from these points to this head before, that fit is written again at once: a new one would compute the
                    // same (about 800 ms on the ticker thread for hair).
                    const std::span<const RE::NiPoint3> points{fod->vertexData, fod->vertexCount};
                    if (const auto* full = held ? nullptr : g_kept.Find(fit.get(), child->name.c_str(), head->verts, head->lashes, points)) {
                        Done next = *full;
                        next.data = fod->vertexData;
                        std::ranges::copy(next.fullFitted, fod->vertexData);
                        next.sum = Checksum(fod->vertexData, fod->vertexCount);
                        next.head = next.followed = head->sum;
                        g_done[geo] = std::move(next);  // prev is gone from here on
                        UpdateModelFace(geo);
                        ++kept;
                        continue;
                    }
                    if (held && !prev->provisional && prev->head == head->sum && prev->followed == head->sum) continue;
                    auto base = Base(fod, prev);
                    if (prev && (!held || prev->followed != head->sum) && prev->offset.size() == base.size()) {
                        Done next = *prev;
                        if (next.boundHead && next.boundHead->size() == head->verts.size() && next.fullFitted.size() == base.size() &&
                            next.fullBase.size() == base.size() && next.bind.size() == base.size()) {
                            const auto move = ubeconv::FollowHead(next.bind, fit->ubeTris, *next.boundHead, next.even ? HeadEven() : head->verts);
                            const auto toShape = toBone->Invert();
                            double dOwn = 0, dHead = 0, dBoth = 0, dCos = 0;  // DIAG
                            std::size_t dN = 0;
                            const bool dSub = !base.empty() && !(base[0] == fod->vertexData[0]);
                            for (std::size_t i = 0; i < base.size(); ++i) {
                                const auto m = toShape.rotate * (RE::NiPoint3(move[i].x, move[i].y, move[i].z) * toShape.scale);
                                const auto own = base[i] - next.fullBase[i];
                                const auto both = ubeconv::CombineMoves({own.x, own.y, own.z}, {m.x, m.y, m.z});
                                next.offset[i] = next.fullFitted[i] - base[i] + RE::NiPoint3(both.x, both.y, both.z);
                                dOwn += own.Length(), dHead += m.Length(), dBoth += both.length();
                                if (own.Length() > 1e-4f && m.Length() > 1e-4f) dCos += own.Dot(m) / (own.Length() * m.Length()), ++dN;
                            }
                            if (State::GetSettings().diag && g_raceMenu && g_diagLines < 300) {  // DIAG
                                ++g_diagLines;
                                const double n = static_cast<double>(base.size());
                                logger::info("DIAG {} held={} baseSubtracted={} own {:.3f} head {:.3f} both {:.3f} cos {:.2f}",
                                             child->name.c_str(), held, dSub, dOwn / n, dHead / n, dBoth / n, dN ? dCos / dN : 0.0);
                            }
                        }
                        next.data = fod->vertexData;
                        for (std::size_t i = 0; i < base.size(); ++i) fod->vertexData[i] = base[i] + next.offset[i];
                        next.fitted.assign(fod->vertexData, fod->vertexData + fod->vertexCount);
                        next.sum = sum = Checksum(fod->vertexData, fod->vertexCount);
                        next.followed = head->sum;
                        next.provisional = prev->provisional || !held;
                        g_done[geo] = std::move(next);  // prev is gone from here on
                        UpdateModelFace(geo);
                    }
                    if (!prev || !g_raceMenu) {
                        job->parts.push_back({geo, fod->vertexData, sum, *toBone, it->second->formEditorID.c_str(), std::move(nif), lashes,
                                              std::move(base), {}, {}, smooth});
                    }
                }
                std::erase_if(g_done, [&](const auto& e) { return !seen.contains(e.first); });
                if (kept) logger::info("HeadFit: {} head part shapes kept their fit after a 3D rebuild", kept);
                if (g_ready.Done(now, BodySwap::LastFaceCheck(), !job->parts.empty() || g_busy || g_raceMenu)) AnnounceReady();
                if (job->parts.empty() || g_busy || now - g_headSince < std::chrono::milliseconds(200)) return;
                const auto& s = State::GetSettings();
                job->fit = fit;
                job->headVerts = std::make_shared<const std::vector<ubeconv::Vector3>>(std::move(head->verts));
                job->head = std::move(*head);
                job->fadeStart = s.headFitFadeStart;
                job->fadeEnd = s.headFitFadeEnd;
                g_busy = true;
                std::scoped_lock lock(g_jobLock);
                g_pending = std::move(job);
            } catch (const std::exception& e) {
                logger::error("HeadFit: exception in tick: {}", e.what());
            } catch (...) {
                logger::error("HeadFit: unknown exception in tick");
            }
        }

        // Ticker thread: the shape-space offsets of every part of the job, and its fitted vertices bound to the head.
        void Compute(Job& job) {
            try {
                const ubeconv::HeadSurface ube(*job.headVerts, job.fit->ubeTris);
                std::optional<ubeconv::HeadSurface> ubeEven;
                if (std::ranges::any_of(job.parts, [](const auto& p) { return p.smooth > 0; })) {
                    // The evened reference plus the player's morphs, but not the ear sliders': with them in, the hair
                    // followed an elf ear and wrapped around it.
                    job.headEven = std::make_shared<const std::vector<ubeconv::Vector3>>(job.fit->evenMorph->Apply(*job.headVerts));
                    ubeEven.emplace(*job.headEven, job.fit->ubeTris);
                }
                // A hair and its hairline have the same size: side by side they take half the time, with the same result.
                const auto fitOne = [&](Job::Part& part) {
                    const bool even = part.smooth > 0;
                    const auto* measured = part.lashes ? nullptr : Measure(*job.fit, part.name, part.nif, part.base.size(), even);
                    if (!part.lashes && !measured) return;
                    const auto verts = HeadBone(part.toBone, part.base.data(), part.base.size());
                    const auto fit = part.lashes ? ubeconv::FitLashes(verts, job.head.lashes)
                                     : even ? ubeconv::FitPartMorphed(*job.fit->ubeRefEven, *ubeEven, *measured, verts, job.fadeStart,
                                                                      job.fadeEnd, part.smooth, &ube)
                                            : ubeconv::FitPartMorphed(job.fit->ubeRef, ube, *measured, verts, job.fadeStart, job.fadeEnd, 0);
                    const auto toShape = part.toBone.Invert();
                    part.offset.resize(fit.size());
                    part.bind.resize(fit.size());
                    for (std::size_t i = 0; i < fit.size(); ++i) {
                        part.offset[i] = toShape.rotate * (RE::NiPoint3(fit[i].x, fit[i].y, fit[i].z) * toShape.scale);
                        part.bind[i] = (even ? *ubeEven : ube).Bind(verts[i] + fit[i], job.fadeStart, job.fadeEnd);
                    }
                };
                std::vector<std::future<void>> running;
                for (auto& part : job.parts) running.push_back(std::async(std::launch::async, fitOne, std::ref(part)));
                for (auto& r : running) r.get();  // throws what the fit threw; the others are waited for either way
            } catch (const std::exception& e) {
                job.failed = true;
                logger::error("HeadFit: exception in fit: {}", e.what());
            } catch (...) {
                job.failed = true;
                logger::error("HeadFit: unknown exception in fit");
            }
        }

        // Main thread: keeps each fit, and writes base + offset into the FOD of each part that still holds what the job was
        // built from, if the player's UBE head is still the one it was fitted to. Each write is recorded at once, so a later
        // exception cannot lose it. Anything stale (a slider moved on meanwhile) is fitted again by the next tick, or taken
        // from the kept fits if only the 3D was rebuilt.
        void Commit(const std::shared_ptr<Job>& job) {
            const MainThreadTime time;
            try {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* face = !job->failed && CurrentFit(player) == job->fit ? player->GetFaceNode() : nullptr;
                const auto head = face ? PlayerHead(*job->fit, face, PlayerParts(player)) : std::nullopt;
                const bool sameHead = head && head->sum == job->head.sum;
                std::size_t fitted = 0, stale = 0;
                for (auto& part : job->parts) {
                    if (job->failed || part.offset.empty()) continue;  // empty: not measurable
                    Done full;
                    full.name = part.name;
                    full.head = full.followed = job->head.sum;
                    full.offset = std::move(part.offset);
                    full.bind = std::move(part.bind);
                    full.even = part.smooth > 0;
                    full.boundHead = full.even ? job->headEven : job->headVerts;
                    full.fitted.resize(full.offset.size());
                    for (std::size_t i = 0; i < full.fitted.size(); ++i) full.fitted[i] = part.base[i] + full.offset[i];
                    full.fullFitted = full.fitted;
                    full.fullBase = std::move(part.base);
                    full.owner = job->fit.get();
                    full.headVerts = job->headVerts;
                    full.lashes = job->head.lashes;
                    ++stale;
                    if (sameHead) {
                        const auto& shapes = face->GetChildren();
                        const auto shape = std::ranges::find_if(shapes, [&](const auto& c) { return c && c->AsDynamicTriShape() == part.geo; });
                        auto* geo = shape != shapes.end() ? (*shape)->AsDynamicTriShape() : nullptr;
                        auto* fod = geo ? UsableFod(geo) : nullptr;
                        if (fod && fod->vertexData == part.data && fod->vertexCount == full.fitted.size() &&
                            Checksum(fod->vertexData, fod->vertexCount) == part.sum) {
                            Done next = full;
                            next.data = fod->vertexData;
                            std::ranges::copy(next.fitted, fod->vertexData);
                            next.sum = Checksum(fod->vertexData, fod->vertexCount);
                            g_done[geo] = std::move(next);
                            UpdateModelFace(geo);
                            ++fitted, --stale;
                        }
                    }
                    g_kept.Put(std::move(full));
                }
                if (fitted) logger::info("HeadFit: {} head part shapes fitted ({} ms)", fitted, job->ms);
                if (stale) logger::info("HeadFit: {} fits kept only, head or shape changed meanwhile ({} ms)", stale, job->ms);
            } catch (const std::exception& e) {
                logger::error("HeadFit: exception in commit: {}", e.what());
            } catch (...) {
                logger::error("HeadFit: unknown exception in commit");
            }
            g_busy = false;
        }

        // Slider morphs on all parts of a face (RaceMenu's chargen sliders, SKEE's SetMorph): AE 26831+0x27 calls
        // AE 26845 (engine notes §10.1, W3). The parts follow the head right after the morph, in the same frame.
        struct SliderMorph {
            RE::NiNode* faceNode;
            RE::TESNPC* npc;
            RE::BSFixedString* morph;
            float relative;
        };
        using ApplySliderMorph = void(RE::TESNPC*, SliderMorph*);
        ApplySliderMorph* g_applySliderMorph = nullptr;
        std::thread::id g_mainThread;

        void ApplySliderMorphHook(RE::TESNPC* npc, SliderMorph* ctx) {
            g_applySliderMorph(npc, ctx);
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!ctx || !player || std::this_thread::get_id() != g_mainThread ||
                static_cast<const void*>(ctx->faceNode) != static_cast<const void*>(player->GetFaceNode())) {
                return;
            }
            Tick();
        }

        void InstallSliderHook() {
            if (!REL::Module::IsAE()) {
                logger::info("Hook SliderMorph: no SE offset known, parts follow the head on the next tick");
                return;
            }
            const auto site = REL::ID(26831).address() + 0x27;
            const auto* code = reinterpret_cast<const std::uint8_t*>(site);
            const auto target = site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1);
            if (code[0] != 0xE8 || target != REL::ID(26845).address()) {
                logger::error("Hook SliderMorph: unexpected code at {:X} ({}), skipped", site - REL::Module::get().base(),
                              Hook::HexDump({code, 5}));
                return;
            }
            g_applySliderMorph = reinterpret_cast<ApplySliderMorph*>(
                Hook::WriteCallChecked(site, reinterpret_cast<std::uintptr_t>(&ApplySliderMorphHook), "SliderMorph"));
        }
    }  // namespace

    void Install() {
        if (!State::GetSettings().headFit) {
            logger::info("HeadFit: off (bEnabled=0)");
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        std::unordered_map<std::string, std::shared_ptr<Fit>> byPair;  // "vanilla|ube" mesh keys
        for (auto* vanilla : Records::MappedRaces()) {
            const char* from = Records::DefaultFaceModel(vanilla, RE::SEX::kFemale);
            const char* to = Records::DefaultFaceModel(Records::UbeFor(vanilla), RE::SEX::kFemale);
            if (!from || !to) continue;
            const auto key = Logic::NormalizeMeshPath(from) + "|" + Logic::NormalizeMeshPath(to);
            auto it = byPair.find(key);
            if (it == byPair.end()) {
                auto vanillaHead = HeadMesh(from);
                auto ubeHead = HeadMesh(to);
                std::shared_ptr<Fit> fit;
                std::string error;
                const auto build = [&] {
                    fit.reset(new Fit{ubeconv::HeadSurface(std::move(vanillaHead->verts), vanillaHead->tris), ubeHead->tris,
                                      ubeconv::PointIndex(ubeHead->verts), ubeconv::HeadSurface(std::move(ubeHead->verts), ubeHead->tris)});
                    fit->vanillaEven.emplace(ubeconv::EvenHead(fit->vanilla.Points(), fit->vanilla.Triangles()), fit->vanilla.Triangles());
                    fit->ubeRefEven.emplace(ubeconv::EvenHead(fit->ubeRef.Points(), fit->ubeRef.Triangles()), fit->ubeRef.Triangles());
                    fit->evenMorph.emplace(fit->ubeRef, fit->ubeRefEven->Points(), ubeconv::EarPoints(fit->ubeRef, *fit->ubeRefEven));
                };
                if (vanillaHead && ubeHead && !Guarded(build, error)) {
                    logger::error("HeadFit: {}: {}", key, error);
                    fit.reset();  // a half-built fit (without the evened heads) is not used
                }
                it = byPair.emplace(key, std::move(fit)).first;
            }
            if (it->second) g_fits.emplace(vanilla, it->second);
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        if (g_fits.empty()) {
            logger::error("HeadFit: no readable head pair, foreign head parts stay hidden in UBE mode");
            return;
        }
        logger::info("HeadFit: {} head mesh pairs, {} races ({} ms)", byPair.size(), g_fits.size(), ms);
        g_mainThread = std::this_thread::get_id();  // kDataLoaded runs on the main thread
        InstallSliderHook();
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(g_raceMenu ? 10 : 100));
                std::shared_ptr<Job> job;
                {
                    std::scoped_lock lock(g_jobLock);
                    job = std::move(g_pending);
                }
                if (job) {
                    const auto begin = std::chrono::steady_clock::now();
                    Compute(*job);
                    job->ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();
                    SKSE::GetTaskInterface()->AddTask([job] { Commit(job); });
                }
                if (!g_queued.exchange(true)) SKSE::GetTaskInterface()->AddTask(Tick);
            }
        }).detach();
    }

    bool Active() { return !g_fits.empty() && !g_off; }

    void Rebuilt() { g_rebuilt = true; }
}

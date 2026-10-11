#include "HeadFit.h"

#include "BodySwap.h"
#include "GameFiles.h"
#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <format>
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
            // Main thread only. A Job reads the PartHeights it points to on the ticker thread; entries are never erased.
            bool checked = false;  // the player's UBE head was compared with `ube`
            std::unordered_map<std::string, std::optional<ubeconv::PartHeights>> parts;  // "part nif|vertex count" -> Measure
        };
        std::unordered_map<const RE::TESRace*, std::shared_ptr<Fit>> g_fits;  // vanilla race -> fit of its female heads
        std::atomic_bool g_off = false;                                       // the space check failed

        // Main thread only.
        struct Done {
            const RE::NiPoint3* data = nullptr;
            std::uint64_t sum = 0;
            std::vector<RE::NiPoint3> fitted;  // FOD content right after our write
            std::vector<RE::NiPoint3> offset;  // the shape-space offsets we added
            std::uint64_t head = 0;            // the UBE head and lashes they were fitted to (Tick's headSum)
            bool provisional = false;          // the last offset put back at once, not yet fitted (Tick)
        };
        std::unordered_map<const RE::BSGeometry*, Done> g_done;  // shape -> its FOD after our last write (engine notes §12.4)
        std::unordered_set<std::string> g_skipLogged;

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

        // The part's nif shape with `count` vertices as made for the vanilla head: the heights it keeps over the UBE head.
        // Morphs move a part with its head, so the nif holds the heights it was made for. nullopt (logged once) if the
        // nif has no such shape.
        const std::optional<ubeconv::PartHeights>& Measure(Fit& fit, const RE::BGSHeadPart* part, std::uint32_t count) {
            const auto path = Logic::NormalizeMeshPath(part->model.c_str());
            auto [it, added] = fit.parts.try_emplace(path + "|" + std::to_string(count));
            if (!added) return it->second;
            nifly::NifFile nif;
            std::string error = std::format("no triangle shape skinned to the head bone with {} vertices", count);
            const auto read = [&] {
                for (auto* shape : nif.GetShapes()) {
                    const auto verts = ubeconv::HeadBoneVerts(nif, shape);
                    std::vector<nifly::Triangle> tris;
                    if (verts.size() != count || !shape->GetTriangles(tris)) continue;
                    it->second = ubeconv::MeasurePart(fit.vanilla, verts, tris);
                    return;
                }
            };
            if (!GameFiles::LoadNif(path, nif, error) || !Guarded(read, error) || !it->second) {
                it->second.reset();
                logger::warn("HeadFit: {} skipped, {}: {}", part->formEditorID.c_str(), path, error);
            }
            return it->second;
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
            Head head;
            float fadeStart = 0.0f, fadeEnd = 0.0f;
            struct Part {
                const RE::BSGeometry* geo = nullptr;  // compared only, never dereferenced off the main thread
                const RE::NiPoint3* data = nullptr;
                std::uint64_t sum = 0;  // FOD content the job was built from; Commit writes only onto that
                RE::NiTransform toBone;
                const ubeconv::PartHeights* measured = nullptr;  // nullptr: lashes, placed with FitLashes
                std::vector<RE::NiPoint3> base;                  // FOD without our offset
                std::vector<RE::NiPoint3> offset;                // shape space, the result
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
        int g_diagLines = 0;                  // RaceMenu diagnostics logged so far (capped)

        // Whether the shown shape matches its FOD (first 64 vertices). RaceMenu diagnostics: a face slider showed fitted
        // parts unfitted for a moment although their FOD kept our offset.
        bool ShowsFod(RE::BSDynamicTriShape* geo, const RE::BSFaceGenBaseMorphExtraData* fod) {
            auto& rt = geo->GetDynamicTrishapeRuntimeData();
            RE::BSSpinLockGuard guard(rt.lock);
            const auto* v = static_cast<const float*>(rt.dynamicData);
            if (!v) return true;
            const std::uint32_t n = std::min({rt.dataSize / 16, fod->vertexCount, 64u});
            for (std::uint32_t i = 0; i < n; ++i) {
                const auto& f = fod->vertexData[i];
                if (std::abs(v[4 * i] - f.x) + std::abs(v[4 * i + 1] - f.y) + std::abs(v[4 * i + 2] - f.z) > 0.01f) return false;
            }
            return true;
        }

        using Parts = std::unordered_map<std::string_view, RE::BGSHeadPart*>;

        // The player's fit, or nullptr when foreign parts are not fitted (UBE head off, male, fitting off).
        std::shared_ptr<Fit> CurrentFit(RE::PlayerCharacter* player) {
            auto* npc = player ? player->GetActorBase() : nullptr;
            if (g_off || !npc || !BodySwap::UbeHead()) return nullptr;
            const auto it = g_fits.find(player->GetRace());
            return it != g_fits.end() ? it->second : nullptr;
        }

        Parts PlayerParts(RE::PlayerCharacter* player) {
            Parts parts;
            auto* npc = player->GetActorBase();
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

        // Main thread: queues a job for every eligible shape whose FOD or UBE head changed since our last write.
        // A RaceMenu face slider rebuilds the FOD of the parts it morphs, which drops our offset, and shows other parts
        // unfitted although their FOD keeps it (second in-game test). So on every change: a rebuilt part gets its last
        // offset back at once (provisional, the job refines it) and every fitted part is shown from its FOD again.
        void Tick() {
            g_queued = false;
            try {
                auto* ui = RE::UI::GetSingleton();
                g_raceMenu = ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
                auto* player = RE::PlayerCharacter::GetSingleton();
                const auto fit = CurrentFit(player);
                if (!fit) {
                    g_done.clear();  // UBE off or male: the head is rebuilt without our offsets
                    return;
                }
                auto* face = player->GetFaceNode();
                if (!face) return;  // keep g_done: the 3D may come back with the same fitted shapes
                const auto parts = PlayerParts(player);
                auto head = PlayerHead(*fit, face, parts);
                if (!head) return;

                auto job = std::make_shared<Job>();
                std::unordered_set<const RE::BSGeometry*> seen;
                std::vector<RE::NiAVObject*> current;  // fitted shapes whose FOD still holds our last write
                std::vector<RE::NiAVObject*> stale;    // of those, shown without their FOD (RaceMenu only)
                std::size_t predicted = 0;
                for (auto& child : face->GetChildren()) {
                    const auto it = child ? parts.find(child->name.c_str()) : parts.end();
                    if (it == parts.end() || Records::UbeMade(it->second)) continue;
                    const auto type = it->second->type.get();
                    if (type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes) continue;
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
                    const auto* measured = lashes ? nullptr : &Measure(*fit, it->second, fod->vertexCount);
                    if (measured && !*measured) continue;
                    seen.insert(geo);
                    auto sum = Checksum(fod->vertexData, fod->vertexCount);
                    const auto last = g_done.find(geo);
                    const Done* prev = last != g_done.end() ? &last->second : nullptr;
                    const bool held = prev && prev->data == fod->vertexData && prev->sum == sum;
                    if (held) current.push_back(geo);
                    if (held && g_raceMenu && !ShowsFod(geo, fod)) stale.push_back(geo);
                    if (held && !prev->provisional && prev->head == head->sum) continue;
                    auto base = Base(fod, prev);
                    if (prev && !held && prev->offset.size() == base.size()) {
                        Done guess{fod->vertexData};
                        guess.offset = prev->offset;
                        for (std::size_t i = 0; i < base.size(); ++i) fod->vertexData[i] = base[i] + guess.offset[i];
                        guess.fitted.assign(fod->vertexData, fod->vertexData + fod->vertexCount);
                        guess.sum = sum = Checksum(fod->vertexData, fod->vertexCount);
                        guess.provisional = true;
                        g_done[geo] = std::move(guess);  // prev is gone from here on
                        UpdateModelFace(geo);
                        ++predicted;
                    }
                    job->parts.push_back({geo, fod->vertexData, sum, *toBone, measured ? &**measured : nullptr, std::move(base), {}});
                }
                std::erase_if(g_done, [&](const auto& e) { return !seen.contains(e.first); });
                if ((predicted || !stale.empty()) && g_diagLines < 300) {
                    ++g_diagLines;
                    logger::info("HeadFit: RaceMenu: {} parts rebuilt (last offset put back), {} fitted parts shown without "
                                 "their FOD, {} to refit",
                                 predicted, stale.size(), job->parts.size());
                }
                for (auto* geo : job->parts.empty() ? stale : current) UpdateModelFace(geo);
                if (job->parts.empty()) return;
                if (g_busy) return;  // the running job's Commit comes first; provisional parts go into the next job
                const auto& s = State::GetSettings();
                job->fit = fit;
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

        // Ticker thread: the shape-space offsets of every part of the job.
        void Compute(Job& job) {
            try {
                const ubeconv::HeadSurface ube(std::move(job.head.verts), job.fit->ubeTris);
                for (auto& part : job.parts) {
                    const auto verts = HeadBone(part.toBone, part.base.data(), part.base.size());
                    const auto fit = part.measured ? ubeconv::FitPart(ube, *part.measured, verts, job.fadeStart, job.fadeEnd)
                                                   : ubeconv::FitLashes(verts, job.head.lashes);
                    const auto toShape = part.toBone.Invert();
                    part.offset.resize(fit.size());
                    for (std::size_t i = 0; i < fit.size(); ++i) {
                        part.offset[i] = toShape.rotate * (RE::NiPoint3(fit[i].x, fit[i].y, fit[i].z) * toShape.scale);
                    }
                }
            } catch (const std::exception& e) {
                job.failed = true;
                logger::error("HeadFit: exception in fit: {}", e.what());
            } catch (...) {
                job.failed = true;
                logger::error("HeadFit: unknown exception in fit");
            }
        }

        // Main thread: writes base + offset into the FOD of each part that still holds what the job was built from, if
        // the player's UBE head is still the one it was fitted to. Each write is recorded at once, so a later exception
        // cannot lose it. Anything stale (a slider moved on meanwhile) is fitted again by the next tick.
        void Commit(const std::shared_ptr<Job>& job) {
            try {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* face = !job->failed && CurrentFit(player) == job->fit ? player->GetFaceNode() : nullptr;
                const auto head = face ? PlayerHead(*job->fit, face, PlayerParts(player)) : std::nullopt;
                if (head && head->sum == job->head.sum) {
                    std::size_t fitted = 0;
                    for (auto& child : face->GetChildren()) {
                        auto* geo = child ? child->AsDynamicTriShape() : nullptr;
                        const auto part = std::ranges::find(job->parts, static_cast<const RE::BSGeometry*>(geo), &Job::Part::geo);
                        if (!geo || part == job->parts.end()) continue;
                        auto* fod = UsableFod(geo);
                        if (!fod || fod->vertexData != part->data || fod->vertexCount != part->offset.size() ||
                            Checksum(fod->vertexData, fod->vertexCount) != part->sum) {
                            continue;
                        }
                        Done next{fod->vertexData};
                        next.head = job->head.sum;
                        next.offset = std::move(part->offset);
                        for (std::size_t i = 0; i < next.offset.size(); ++i) fod->vertexData[i] = part->base[i] + next.offset[i];
                        next.fitted.assign(fod->vertexData, fod->vertexData + fod->vertexCount);
                        next.sum = Checksum(fod->vertexData, fod->vertexCount);
                        g_done[geo] = std::move(next);
                        UpdateModelFace(geo);
                        ++fitted;
                    }
                    if (fitted) logger::info("HeadFit: {} head part shapes fitted ({} ms)", fitted, job->ms);
                }
            } catch (const std::exception& e) {
                logger::error("HeadFit: exception in commit: {}", e.what());
            } catch (...) {
                logger::error("HeadFit: unknown exception in commit");
            }
            g_busy = false;
        }
    }  // namespace

    void Install() {
        if (!State::GetSettings().headFit) {
            logger::info("HeadFit: off (bEnabled=0)");
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        std::unordered_map<std::string, std::shared_ptr<Fit>> byPair;  // "vanilla|ube" mesh keys
        for (auto* vanilla : Records::VanillaRaces()) {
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
                    fit.reset(new Fit{ubeconv::HeadSurface(std::move(vanillaHead->verts), vanillaHead->tris), std::move(ubeHead->tris),
                                      ubeconv::PointIndex(std::move(ubeHead->verts))});
                };
                if (vanillaHead && ubeHead && !Guarded(build, error)) logger::error("HeadFit: {}: {}", key, error);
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
}

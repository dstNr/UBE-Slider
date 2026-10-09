#include "HeadFit.h"

#include "BodySwap.h"
#include "GameFiles.h"
#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <atomic>
#include <chrono>
#include <format>
#include <functional>
#include <memory>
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
            // Main thread only.
            bool checked = false;                        // the player's UBE head was compared with `ube`
            std::optional<ubeconv::HeadSurface> player;  // the player's UBE head, from its FOD
            std::uint64_t playerSum = 0;                 // Checksum of that FOD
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
        };
        std::unordered_map<const RE::BSGeometry*, Done> g_done;  // shape -> its FOD after our last write (engine notes §12.4)
        std::unordered_set<std::string> g_skipLogged;

        using UpdateModelFace = std::uint32_t(RE::NiAVObject*);  // engine notes §12.2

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

        // Writes base + offset into FOD, the offset from `fitter` (head-bone space); `offset` receives the shape-space offsets.
        void Apply(const RE::NiTransform& toBone, RE::BSFaceGenBaseMorphExtraData* fod,
                   const std::function<std::vector<ubeconv::Vector3>(const std::vector<ubeconv::Vector3>&)>& fitter,
                   const std::vector<RE::NiPoint3>& base, std::vector<RE::NiPoint3>& offset) {
            const auto toShape = toBone.Invert();
            const auto fit = fitter(HeadBone(toBone, base.data(), base.size()));
            offset.resize(base.size());
            for (std::size_t i = 0; i < base.size(); ++i) {
                offset[i] = toShape.rotate * (RE::NiPoint3(fit[i].x, fit[i].y, fit[i].z) * toShape.scale);
                fod->vertexData[i] = base[i] + offset[i];
            }
        }

        void Tick() {
            try {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* npc = player ? player->GetActorBase() : nullptr;
                const auto fit = g_off || !npc || !BodySwap::UbeHead() ? g_fits.end() : g_fits.find(player->GetRace());
                if (fit == g_fits.end()) {
                    g_done.clear();  // UBE off or male: the head is rebuilt without our offsets
                    return;
                }
                auto* face = player->GetFaceNode();
                if (!face) return;  // keep g_done: the 3D may come back with the same fitted shapes
                std::unordered_map<std::string_view, RE::BGSHeadPart*> parts;
                for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) Collect(npc->headParts[i], parts);

                // Pass 1: the player's UBE head. The space check once per fit, then its surface whenever its FOD changes.
                auto& ref = *fit->second;
                const ubeconv::HeadSurface* ube = nullptr;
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
                            return;
                        }
                    }
                    if (fod->vertexCount != ref.ube.Points().size()) {  // the reference's triangles would not fit
                        if (g_skipLogged.emplace(child->name.c_str()).second) {
                            logger::error("HeadFit: UBE head {} has {} vertices, the reference {}, fitting skipped",
                                          child->name.c_str(), fod->vertexCount, ref.ube.Points().size());
                        }
                        return;
                    }
                    const auto sum = Checksum(fod->vertexData, fod->vertexCount);
                    if (!ref.player || sum != ref.playerSum) {
                        ref.player.emplace(HeadBone(*toBone, fod->vertexData, fod->vertexCount), ref.ubeTris);
                        ref.playerSum = sum;
                    }
                    ube = &*ref.player;
                    break;
                }
                if (!ube) return;  // no UBE head yet (the head is still being built)

                // UBE's own lashes, the target for foreign lashes (FitLashes).
                std::vector<ubeconv::Vector3> ubeLashes;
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
                    ubeLashes = HeadBone(*toBone, fod->vertexData, fod->vertexCount);
                    lashSum = Checksum(fod->vertexData, fod->vertexCount);
                    break;
                }
                const std::uint64_t headSum = ref.playerSum * 1099511628211ull ^ lashSum;  // what the parts are fitted to

                // Pass 2: fit every eligible shape whose FOD or UBE head changed since our last write. Each write is recorded at
                // once, so a later exception in this tick cannot lose it; shapes gone from the face node are dropped at the end.
                static const REL::Relocation<UpdateModelFace> updateModelFace{RELOCATION_ID(26458, 27044)};
                std::unordered_set<const RE::BSGeometry*> seen;
                std::size_t fitted = 0;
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
                    const bool lashes = type == RE::BGSHeadPart::HeadPartType::kFacialHair && !ubeLashes.empty();
                    const auto* measured = lashes ? nullptr : &Measure(ref, it->second, fod->vertexCount);
                    if (measured && !*measured) continue;
                    seen.insert(geo);
                    const auto last = g_done.find(geo);
                    const Done* prev = last != g_done.end() ? &last->second : nullptr;
                    if (prev && prev->data == fod->vertexData && prev->head == headSum &&
                        prev->sum == Checksum(fod->vertexData, fod->vertexCount)) {
                        continue;
                    }
                    Done next{fod->vertexData};
                    next.head = headSum;
                    const auto& s = State::GetSettings();
                    Apply(*toBone, fod,
                          [&](const std::vector<ubeconv::Vector3>& verts) {
                              return lashes ? ubeconv::FitLashes(verts, ubeLashes)
                                            : ubeconv::FitPart(*ube, **measured, verts, s.headFitFadeStart, s.headFitFadeEnd);
                          },
                          Base(fod, prev), next.offset);
                    next.fitted.assign(fod->vertexData, fod->vertexData + fod->vertexCount);
                    next.sum = Checksum(fod->vertexData, fod->vertexCount);
                    g_done[geo] = std::move(next);
                    updateModelFace(geo);
                    ++fitted;
                }
                std::erase_if(g_done, [&](const auto& e) { return !seen.contains(e.first); });
                if (fitted) logger::info("HeadFit: {} head part shapes fitted", fitted);
            } catch (const std::exception& e) {
                logger::error("HeadFit: exception in tick: {}", e.what());
            } catch (...) {
                logger::error("HeadFit: unknown exception in tick");
            }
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
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                SKSE::GetTaskInterface()->AddTask(Tick);
            }
        }).detach();
    }

    bool Active() { return !g_fits.empty() && !g_off; }
}

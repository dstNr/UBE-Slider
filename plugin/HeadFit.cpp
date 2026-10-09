#include "HeadFit.h"

#include "BodySwap.h"
#include "GameFiles.h"
#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace UBEComp::HeadFit {

    namespace {
        struct Fit {
            ubeconv::HeadFit field;
            ubeconv::PointIndex ube;  // the UBE head, for the space check
            bool checked = false;     // main thread: the player's UBE head was compared with `ube`
        };
        std::unordered_map<const RE::TESRace*, std::shared_ptr<Fit>> g_fits;  // vanilla race -> fit of its female heads
        std::atomic_bool g_off = false;                                       // the space check failed

        // Main thread only.
        struct Done {
            const RE::NiPoint3* data = nullptr;
            std::uint64_t sum = 0;
            std::vector<RE::NiPoint3> fitted;  // FOD content right after our write
            std::vector<RE::NiPoint3> offset;  // the shape-space offsets we added
        };
        std::unordered_map<const RE::BSGeometry*, Done> g_done;  // shape -> its FOD after our last write (engine notes §12.4)
        std::unordered_set<std::string> g_skipLogged;

        using UpdateModelFace = std::uint32_t(RE::NiAVObject*);  // engine notes §12.2

        std::vector<ubeconv::Vector3> HeadVerts(const char* model) {
            const auto key = Logic::NormalizeMeshPath(model);
            nifly::NifFile nif;
            std::string error;
            std::vector<ubeconv::Vector3> verts;
            const auto read = [&] {
                if (auto* shape = ubeconv::LargestShape(nif)) verts = ubeconv::HeadBoneVerts(nif, shape);
            };
            if (!GameFiles::LoadNif(key, nif, error) || !Guarded(read, error)) {
                logger::error("HeadFit: {}: {}", key, error);
                return {};
            }
            if (verts.empty()) logger::error("HeadFit: {}: no shape skinned to the head bone", key);
            return verts;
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

        // Writes base + offset into FOD; `offset` receives the shape-space offsets.
        void Apply(const RE::NiTransform& toBone, RE::BSFaceGenBaseMorphExtraData* fod, const ubeconv::HeadFit& field,
                   const std::vector<RE::NiPoint3>& base, std::vector<RE::NiPoint3>& offset) {
            const auto& s = State::GetSettings();
            const auto toShape = toBone.Invert();
            offset.resize(base.size());
            for (std::size_t i = 0; i < base.size(); ++i) {
                const auto b = toBone * base[i];
                const auto o = field.Offset({b.x, b.y, b.z}, s.headFitFadeStart, s.headFitFadeEnd);
                offset[i] = toShape.rotate * (RE::NiPoint3(o.x, o.y, o.z) * toShape.scale);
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

                // Pass 1: the space check, once per fit, on the player's UBE head.
                auto& ref = *fit->second;
                for (auto& child : face->GetChildren()) {
                    if (ref.checked) break;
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
                    ref.checked = true;
                    if (!SpaceMatches(*toBone, fod, ref.ube)) {
                        logger::error("HeadFit: head parts are not in the reference space, fitting off");
                        g_off = true;
                        Records::FilterRaceMenu(BodySwap::UbeHead());  // Active() is false now
                        return;
                    }
                }
                if (!ref.checked) return;  // no UBE head yet (the head is still being built)

                // Pass 2: fit every eligible shape whose FOD changed since our last write. Each write is recorded at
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
                    seen.insert(geo);
                    const auto last = g_done.find(geo);
                    const Done* prev = last != g_done.end() ? &last->second : nullptr;
                    if (prev && prev->data == fod->vertexData && prev->sum == Checksum(fod->vertexData, fod->vertexCount)) {
                        continue;
                    }
                    Done next{fod->vertexData};
                    Apply(*toBone, fod, ref.field, Base(fod, prev), next.offset);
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
                auto vanillaHead = HeadVerts(from);
                auto ubeHead = HeadVerts(to);
                std::shared_ptr<Fit> fit;
                if (!vanillaHead.empty() && !ubeHead.empty()) {
                    fit.reset(new Fit{ubeconv::HeadFit(std::move(vanillaHead), ubeHead), ubeconv::PointIndex(ubeHead)});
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
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                SKSE::GetTaskInterface()->AddTask(Tick);
            }
        }).detach();
    }

    bool Active() { return !g_fits.empty() && !g_off; }
}

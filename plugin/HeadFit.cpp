#include "HeadFit.h"

#include "BodySwap.h"
#include "GameFiles.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>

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
        };
        std::unordered_map<const RE::BSGeometry*, Done> g_done;  // shape -> its FOD after our last write (engine notes §12.4)
        std::unordered_set<std::string> g_skipLogged;

        using UpdateModelFace = std::uint32_t(RE::NiAVObject*);  // engine notes §12.2

        std::vector<ubeconv::Vector3> HeadVerts(const char* model) {
            const auto key = Logic::NormalizeMeshPath(model);
            nifly::NifFile nif;
            std::string error;
            if (!GameFiles::LoadNif(key, nif, error)) {
                logger::error("HeadFit: {}: {}", key, error);
                return {};
            }
            auto* shape = ubeconv::LargestShape(nif);
            auto verts = shape ? ubeconv::HeadBoneVerts(nif, shape) : std::vector<ubeconv::Vector3>{};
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

        void Apply(const RE::NiTransform& toBone, RE::BSFaceGenBaseMorphExtraData* fod, const ubeconv::HeadFit& field) {
            const auto& s = State::GetSettings();
            const auto toShape = toBone.Invert();
            for (std::uint32_t i = 0; i < fod->vertexCount; ++i) {
                const auto b = toBone * fod->vertexData[i];
                const auto o = field.Offset({b.x, b.y, b.z}, s.headFitFadeStart, s.headFitFadeEnd);
                fod->vertexData[i] += toShape.rotate * (RE::NiPoint3(o.x, o.y, o.z) * toShape.scale);
            }
        }

        void Tick() {
            try {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* npc = player ? player->GetActorBase() : nullptr;
                const auto fit = g_off || !npc || !BodySwap::UbeHead() ? g_fits.end() : g_fits.find(player->GetRace());
                auto* face = fit != g_fits.end() ? player->GetFaceNode() : nullptr;
                if (!face) {
                    g_done.clear();
                    return;
                }
                std::unordered_map<std::string_view, RE::BGSHeadPart*> parts;
                for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) Collect(npc->headParts[i], parts);

                // Pass 1: the space check, once per fit, on the player's UBE head.
                auto& ref = *fit->second;
                for (auto& child : face->GetChildren()) {
                    if (ref.checked) break;
                    auto* geo = child ? child->AsDynamicTriShape() : nullptr;
                    const auto it = geo ? parts.find(geo->name.c_str()) : parts.end();
                    if (it == parts.end() || !Records::UbeMade(it->second) ||
                        it->second->type.get() != RE::BGSHeadPart::HeadPartType::kFace) {
                        continue;
                    }
                    const auto toBone = ToHeadBone(geo);
                    if (const auto* fod = UsableFod(geo); fod && toBone) {
                        ref.checked = true;
                        if (!SpaceMatches(*toBone, fod, ref.ube)) {
                            logger::error("HeadFit: head parts are not in the reference space, fitting off");
                            g_off = true;
                            return;
                        }
                    }
                }
                if (!ref.checked) return;  // no UBE head yet (the head is still being built)

                // Pass 2: fit every eligible shape whose FOD changed since our last write.
                static const REL::Relocation<UpdateModelFace> updateModelFace{RELOCATION_ID(26458, 27044)};
                std::unordered_map<const RE::BSGeometry*, Done> done;
                std::size_t fitted = 0;
                for (auto& child : face->GetChildren()) {
                    auto* geo = child ? child->AsDynamicTriShape() : nullptr;
                    const auto it = geo ? parts.find(geo->name.c_str()) : parts.end();
                    if (it == parts.end() || Records::UbeMade(it->second)) continue;
                    const auto type = it->second->type.get();
                    if (type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes) continue;
                    auto* fod = UsableFod(geo);
                    const auto toBone = ToHeadBone(geo);
                    if (!fod || !toBone) {
                        if (g_skipLogged.emplace(geo->name.c_str()).second) {
                            logger::warn("HeadFit: {} skipped, {}", geo->name.c_str(),
                                         fod ? "not skinned to the head bone" : "no FOD matching its vertex count");
                        }
                        continue;
                    }
                    const auto last = g_done.find(geo);
                    if (last != g_done.end() && last->second.data == fod->vertexData &&
                        last->second.sum == Checksum(fod->vertexData, fod->vertexCount)) {
                        done.emplace(geo, last->second);
                        continue;
                    }
                    Apply(*toBone, fod, ref.field);
                    updateModelFace(geo);
                    done.emplace(geo, Done{fod->vertexData, Checksum(fod->vertexData, fod->vertexCount)});
                    ++fitted;
                }
                g_done = std::move(done);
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

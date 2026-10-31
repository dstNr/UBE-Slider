#include "Eyes.h"

#include "BodySwap.h"
#include "GameFiles.h"
#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <optional>
#include <unordered_map>

namespace UBEComp::Eyes {

    namespace {
        using Type = RE::BGSHeadPart::HeadPartType;

        std::mutex g_mutex;

        // Model plus the three TRI paths: they must change together (foreign eye TRIs have 176/186 vertices,
        // UBE eye TRIs 1892; engine notes §10.2). BSFixedString keeps every string alive while a loader
        // thread may still read the old pointer (§10.3).
        struct Paths {
            RE::BSFixedString model;
            std::array<RE::BSFixedString, RE::BGSHeadPart::MorphIndices::kTotal> tris;
        };

        Paths PathsOf(const RE::BGSHeadPart* part) {
            Paths out{part->model, {}};
            for (std::size_t i = 0; i < out.tris.size(); ++i) out.tris[i] = part->morphs[i].model;
            return out;
        }

        // Field writes, not SetModel: the virtual setter of TESModelTextureSwap may touch the alternate textures.
        // The model and TRI fields are written one after another: a loader thread building a from-parts NPC head in
        // that microsecond window could pair the new mesh with an old TRI (engine notes §10.2/§10.3); accepted risk of the record swap.
        void Write(RE::BGSHeadPart* part, const Paths& paths) {
            part->model = paths.model;
            for (std::size_t i = 0; i < paths.tris.size(); ++i) part->morphs[i].model = paths.tris[i];
        }

        // Eyes (Spec C) and brows (STATUS.md item 26) take the same record swap; only the references differ.
        struct Kind {
            Type type;
            const char* name;                                      // log noun
            std::unordered_map<RE::BGSHeadPart*, Paths> originals;  // every compatible part, filled by Classify
            const RE::BGSHeadPart* target = nullptr;               // the part whose paths are written now
        };
        std::array<Kind, 2> g_kinds{{{Type::kEyes, "eye"}, {Type::kEyebrows, "brow"}}};

        // The UBE default part of the kind for the player's race and sex (Records::UbeDefaultPart); nullptr outside UBE mode or in beast form.
        const RE::BGSHeadPart* PlayerTarget(Type type) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            auto* ube = player ? Records::UbeFor(player->GetRace()) : nullptr;
            if (!npc || !ube || !BodySwap::UbeHead()) return nullptr;
            return Records::UbeDefaultPart(ube, npc->GetSex(), type);
        }

        bool PlayerWears(const Kind& kind) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            for (std::int8_t i = 0; npc && npc->headParts && i < npc->numHeadParts; ++i) {
                if (kind.originals.contains(npc->headParts[i])) return true;
            }
            return false;
        }

        // `key` is the normalized mesh path (Logic::NormalizeMeshPath). nullopt if missing or unreadable.
        std::optional<ubeconv::UVLayout> ReadLayout(const std::string& key) {
            nifly::NifFile nif;
            std::string error;
            ubeconv::UVLayout layout;
            if (!GameFiles::LoadNif(key, nif, error) || !Guarded([&] { layout = ubeconv::ShapeLayout(nif); }, error)) {
                logger::warn("Eyes: {}: {}", key, error);
                return std::nullopt;
            }
            return layout;
        }

        // `references`: meshes whose UV layout a compatible part must share by at least `minIoU`.
        void Classify(Kind& kind, const std::vector<std::string>& references, const std::vector<RE::BGSHeadPart*>& parts,
                      float minIoU) {
            const auto start = std::chrono::steady_clock::now();
            std::vector<ubeconv::UVLayout> refs;
            for (const auto& model : references) {
                auto layout = ReadLayout(Logic::NormalizeMeshPath(model));
                if (!layout || layout->tris.empty()) {
                    logger::warn("Eyes: {} mesh {} unreadable, skipped as reference", kind.name, model);
                    continue;
                }
                refs.push_back(std::move(*layout));
            }
            if (refs.empty()) {
                logger::error("Eyes: no readable {} reference mesh, foreign {} parts keep their own mesh", kind.name, kind.name);
                return;
            }
            std::unordered_map<std::string, bool> byMesh;  // normalized path -> matches a reference
            std::size_t usable = 0;
            for (auto* part : parts) {
                const char* model = part->GetModel();
                if (!model || !*model) continue;
                const auto key = Logic::NormalizeMeshPath(model);
                auto it = byMesh.find(key);
                if (it == byMesh.end()) {
                    bool ok = false;
                    if (const auto layout = ReadLayout(key)) {
                        ok = std::ranges::any_of(refs, [&](const auto& r) { return ubeconv::UVLayoutIoU(*layout, r) >= minIoU; });
                    } else {
                        logger::warn("Eyes: {} unreadable, treated as not compatible", model);
                    }
                    it = byMesh.emplace(key, ok).first;
                }
                if (it->second) {
                    kind.originals.emplace(part, PathsOf(part));
                    ++usable;
                }
            }
            const auto compatible = std::ranges::count_if(byMesh, [](const auto& m) { return m.second; });
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            logger::info("Eyes: {} meshes checked, {} compatible, {} {} head parts usable in UBE mode ({} ms)",
                         byMesh.size(), compatible, usable, kind.name, ms);
        }

        // Brows on the UBE mesh keep their texture only through the part's texture set (the NIF's own textures
        // are the UBE ones), and only female brows go on the female-only UBE head.
        std::vector<RE::BGSHeadPart*> ForeignBrows() {
            auto parts = Records::ForeignParts(Type::kEyebrows);
            std::erase_if(parts, [](const RE::BGSHeadPart* p) {
                return !p->textureSet || !p->flags.all(RE::BGSHeadPart::Flag::kFemale);
            });
            return parts;
        }
    }  // namespace

    void Install() {
        const auto& s = State::GetSettings();
        if (s.eyes) {
            Classify(g_kinds[0], Records::VanillaDefaultEyeMeshes(), Records::ForeignParts(Type::kEyes), s.eyesUVIoU);
        } else {
            logger::info("Eyes: off (bEnabled=0)");
        }
        if (s.brows) {
            Classify(g_kinds[1], Records::UbeDefaultMeshes(Type::kEyebrows), ForeignBrows(), s.browsUVIoU);
        } else {
            logger::info("Eyes: brows off ([Brows] bEnabled=0)");
        }
    }

    bool UbeCompatible(const RE::BGSHeadPart* part) {
        auto* p = const_cast<RE::BGSHeadPart*>(part);
        return std::ranges::any_of(g_kinds, [p](const Kind& k) { return k.originals.contains(p); });
    }

    bool OnUbeMesh(const RE::BGSHeadPart* part) {
        auto* p = const_cast<RE::BGSHeadPart*>(part);
        const std::lock_guard lock(g_mutex);
        return std::ranges::any_of(g_kinds, [p](const Kind& k) { return k.target && k.originals.contains(p); });
    }

    // ponytail: the target follows the player's sex at the last Sync; a sex change in RaceMenu without a race or UBE switch keeps the other sex's mesh until the next load.
    bool Sync() {
        try {
            const std::lock_guard lock(g_mutex);
            bool rebuild = false;
            for (auto& kind : g_kinds) {
                const auto* target = PlayerTarget(kind.type);
                if (target == kind.target || kind.originals.empty()) continue;
                if (target) {
                    const auto paths = PathsOf(target);
                    for (auto& [part, original] : kind.originals) Write(part, paths);
                } else {
                    for (auto& [part, original] : kind.originals) Write(part, original);
                }
                kind.target = target;
                logger::info("Eyes: {} foreign {} head parts {}", kind.originals.size(), kind.name,
                             target ? "use the UBE mesh" : "use their own mesh");
                rebuild |= PlayerWears(kind);
            }
            return rebuild;
        } catch (...) {
            logger::error("Eyes: exception in Sync");
        }
        return false;
    }

    void Reset() {
        const std::lock_guard lock(g_mutex);
        for (auto& kind : g_kinds) {
            for (auto& [part, original] : kind.originals) Write(part, original);
            kind.target = nullptr;
        }
    }
}

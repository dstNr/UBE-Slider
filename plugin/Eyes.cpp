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
#include <unordered_set>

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
        // Only copies are written, never a record of the load order.
        void Write(RE::BGSHeadPart* part, const Paths& paths) {
            part->model = paths.model;
            for (std::size_t i = 0; i < paths.tris.size(); ++i) part->morphs[i].model = paths.tris[i];
        }

        // Eyes (Spec C) and brows (STATUS.md item 26) take the same copies; only the references differ.
        struct Kind {
            Type type;
            const char* name;                                // log noun
            std::unordered_set<const RE::BGSHeadPart*> compatible;  // every compatible part, filled by Classify
            const RE::BGSHeadPart* target = nullptr;         // the UBE part whose paths the copies carry now
        };
        std::array<Kind, 2> g_kinds{{{Type::kEyes, "eye"}, {Type::kEyebrows, "brow"}}};

        // STATUS.md item 32: the player's copies. Writing the records themselves (up to v18) also pointed NPC heads at
        // UBE TRIs whose vertex count does not match the mesh in their FaceGen file (brows 102/371 against 501), so
        // their brows and eyes did not move. A copy lives for the session and is reused; saves never hold one.
        std::unordered_map<const RE::BGSHeadPart*, RE::BGSHeadPart*> g_copyOf;  // original -> copy
        std::unordered_map<const RE::BGSHeadPart*, RE::BGSHeadPart*> g_originalOf;  // copy -> original

        Kind* KindOf(const RE::BGSHeadPart* part) {
            for (auto& kind : g_kinds)
                if (kind.type == part->type.get()) return &kind;
            return nullptr;
        }

        // The UBE default part of the kind for the player's race and sex (Records::UbeDefaultPart); nullptr outside UBE mode or in beast form.
        const RE::BGSHeadPart* PlayerTarget(Type type) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            auto* ube = player ? Records::UbeFor(player->GetRace()) : nullptr;
            if (!npc || !ube || !BodySwap::UbeHead()) return nullptr;
            return Records::UbeDefaultPart(ube, npc->GetSex(), type);
        }

        // A runtime head part with every field of `original` but the target's mesh and TRIs. It keeps the EditorID:
        // the engine finds a part's geometry by it (engine notes §10.1), and the original is never attached at the same
        // time. [I] A generated FormID (FF...) is enough for the head build and for SKEE; to verify in game.
        RE::BGSHeadPart* MakeCopy(const RE::BGSHeadPart* original, const RE::BGSHeadPart* target) {
            auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::BGSHeadPart>();
            auto* copy = factory ? factory->Create() : nullptr;
            if (!copy) return nullptr;
            copy->SetFormID(RE::TESDataHandler::GetSingleton()->GetNextID(), false);
            copy->SetFormEditorID(original->formEditorID.c_str());
            copy->flags = original->flags;
            copy->type = original->type;
            for (auto* extra : original->extraParts) copy->extraParts.push_back(extra);
            copy->textureSet = original->textureSet;  // the look of the chosen part stays
            copy->color = original->color;
            copy->validRaces = original->validRaces;
            Write(copy, PathsOf(target));
            return copy;
        }

        // Main thread, g_mutex held. Applies Logic::PlayerPartChanges to the player's worn parts by writing the head part
        // array in place: ChangeHeadPart would also take extra parts in and out and mark the face changed, and the
        // array keeps its size. True if a part changed.
        bool SwapWorn(bool useCopies) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            if (!npc || !npc->headParts) return false;
            std::vector<Logic::WornPart> worn;
            for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                const auto* part = npc->headParts[i];
                const auto* kind = part ? KindOf(part) : nullptr;
                worn.push_back(!kind                           ? Logic::WornPart::kOther
                               : g_originalOf.contains(part)   ? Logic::WornPart::kCopy
                               : kind->compatible.contains(part) ? Logic::WornPart::kCompatible
                                                               : Logic::WornPart::kOther);
            }
            bool changed = false;
            for (const auto& c : Logic::PlayerPartChanges(worn, useCopies)) {
                auto*& slot = npc->headParts[c.pos];
                if (c.swap == Logic::PartSwap::kToOriginal) {
                    slot = g_originalOf.at(slot);
                    changed = true;
                    continue;
                }
                const auto* target = KindOf(slot)->target;
                if (!target) continue;
                auto& copy = g_copyOf[slot];
                if (!copy) {
                    copy = MakeCopy(slot, target);
                    if (!copy) {
                        logger::error("Eyes: cannot create a copy of {}, it keeps its own mesh", slot->formEditorID.c_str());
                        g_copyOf.erase(slot);
                        continue;
                    }
                    g_originalOf.emplace(copy, slot);
                    logger::info("Eyes: copy of {} ({:08X}) on the UBE mesh as {:08X}", slot->formEditorID.c_str(),
                                 slot->GetFormID(), copy->GetFormID());
                }
                slot = copy;
                changed = true;
            }
            return changed;
        }

        bool WearsCopy() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            return npc && npc->headParts &&
                   std::any_of(npc->headParts, npc->headParts + npc->numHeadParts, [](const RE::BGSHeadPart* p) { return g_originalOf.contains(p); });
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
                if (it->second) kind.compatible.insert(part);
            }
            const auto compatible = std::ranges::count_if(byMesh, [](const auto& m) { return m.second; });
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            logger::info("Eyes: {} meshes checked, {} compatible, {} {} head parts usable in UBE mode ({} ms)",
                         byMesh.size(), compatible, kind.compatible.size(), kind.name, ms);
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

        std::chrono::steady_clock::time_point g_lastPollSwap;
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
        const std::lock_guard lock(g_mutex);
        if (const auto it = g_originalOf.find(part); it != g_originalOf.end()) part = it->second;
        return std::ranges::any_of(g_kinds, [part](const Kind& k) { return k.compatible.contains(part); });
    }

    bool OnUbeMesh(const RE::BGSHeadPart* part) {
        const std::lock_guard lock(g_mutex);
        return g_originalOf.contains(part);
    }

    // ponytail: the target follows the player's sex at the last Sync; a sex change in RaceMenu without a race or UBE switch keeps the other sex's mesh until the next load.
    bool Sync() {
        try {
            const std::lock_guard lock(g_mutex);
            bool retarget = false;
            for (auto& kind : g_kinds) {
                const auto* target = PlayerTarget(kind.type);
                if (target == kind.target) continue;
                kind.target = target;
                retarget = true;
                if (!target) continue;
                // Existing copies follow the new target (race or sex change).
                for (auto& [original, copy] : g_copyOf) {
                    if (original->type.get() == kind.type) Write(copy, PathsOf(target));
                }
            }
            const bool useCopies = std::ranges::any_of(g_kinds, [](const Kind& k) { return k.target; });
            const bool swapped = SwapWorn(useCopies);
            if (swapped || retarget) {
                logger::info("Eyes: the player wears {} compatible eyes and brows", useCopies ? "UBE-mesh copies of" : "the original");
            }
            return swapped || (retarget && WearsCopy());  // a worn copy took a new target's paths
        } catch (...) {
            logger::error("Eyes: exception in Sync");
        }
        return false;
    }

    bool Poll() {
        try {
            const std::lock_guard lock(g_mutex);
            if (std::ranges::none_of(g_kinds, [](const Kind& k) { return k.target; })) return false;
            // RaceMenu picks the original record; at most one swap per second, so a menu that sets the part again and
            // again cannot make the head rebuild every frame.
            const auto now = std::chrono::steady_clock::now();
            if (now - g_lastPollSwap < std::chrono::seconds(1) || !SwapWorn(true)) return false;
            g_lastPollSwap = now;
            logger::info("Eyes: a newly chosen eye or brow part now uses its UBE-mesh copy");
            return true;
        } catch (...) {
            logger::error("Eyes: exception in Poll");
        }
        return false;
    }

    void BeforeSave() {
        try {
            const std::lock_guard lock(g_mutex);
            if (!SwapWorn(false)) return;
            logger::info("Eyes: original eyes and brows in place for the save");
        } catch (...) {
            logger::error("Eyes: exception before the save");
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        // [I] SKSE sends kSaveGame before the game writes the save (skse64 Hooks_SaveLoad.cpp, SaveGame_Hook), and the
        // game writes the player's change form within that call; the task runs a frame later, so the copies come back
        // after the save. The 3D keeps showing the copies in between.
        SKSE::GetTaskInterface()->AddTask([start] {
            try {
                const std::lock_guard lock(g_mutex);
                if (std::ranges::any_of(g_kinds, [](const Kind& k) { return k.target; }) && SwapWorn(true)) {
                    logger::info("Eyes: UBE-mesh copies back after the save ({} ms)",
                                 std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count());
                }
            } catch (...) {
                logger::error("Eyes: exception after the save");
            }
        });
    }

    void Reset() {
        const std::lock_guard lock(g_mutex);
        for (auto& kind : g_kinds) kind.target = nullptr;  // the loaded save holds originals; Sync decides again
    }
}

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

        // Guards g_kinds and g_written. Taken alone: nothing is called under it that takes another UBESlider lock.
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
        // The write is not atomic: model and the three TRI paths change one after another, so a concurrent from-parts
        // NPC build on a loader thread can see a mixed pair for that one build (accepted, engine notes §10.3). Each
        // replaced string stays alive (g_written holds the record's own paths, the target record the UBE paths).
        void Write(RE::BGSHeadPart* part, const Paths& paths) {
            part->model = paths.model;
            for (std::size_t i = 0; i < paths.tris.size(); ++i) part->morphs[i].model = paths.tris[i];
        }

        // Eyes (Spec C) and brows (STATUS.md item 26) take the same paths; only the references differ.
        struct Kind {
            Type type;
            const char* name;                                // log noun
            std::unordered_set<const RE::BGSHeadPart*> compatible;  // compatible foreign parts, filled by Classify
            // STATUS.md item 39: compatible base-game parts (no vanilla race default), for the player's worn parts only;
            // UbeCompatible (RaceMenu lists, race changes) does not read them.
            std::unordered_set<const RE::BGSHeadPart*> baseGame;
            const RE::BGSHeadPart* target = nullptr;         // the UBE part whose paths worn compatible parts carry now
        };
        std::array<Kind, 2> g_kinds{{{Type::kEyes, "eye"}, {Type::kEyebrows, "brow"}}};

        // STATUS.md item 39: the records that carry UBE paths now (the player wears them), with their own paths and the
        // target whose paths they carry. Item 32's runtime copies had a generated FormID that a CharGen preset cannot
        // store, so a preset load (Daedra Seducers' form switch) dropped the chosen part.
        struct Written {
            Paths own;
            const RE::BGSHeadPart* target = nullptr;
        };
        std::unordered_map<RE::BGSHeadPart*, Written> g_written;

        // While a worn record carries UBE paths, its extra parts not made for UBE (Logic::SuspendedExtras: NEB/NOV and
        // dint lashes shaped for the vanilla head) leave the player's head part list, where the engine put them with the
        // record. The record keeps its extra list: emptying it (f5954d5) left the lashes of every eye passed in RaceMenu
        // on the player, because the engine takes a replaced part's extras off by that list (run 15), and NPCs wearing
        // the record lost theirs. In place, as BodySwap's RemoveUbeParts. True if a part was taken off.
        bool DropForeignExtras(RE::TESNPC* npc) {
            if (!npc || !npc->headParts) return false;
            std::unordered_set<const RE::BGSHeadPart*> off;
            for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                auto* part = npc->headParts[i];
                if (!part || !g_written.contains(part)) continue;
                std::vector<RE::BGSHeadPart*> extras{part->extraParts.begin(), part->extraParts.end()};
                std::vector<Logic::ExtraView> views;
                for (auto* extra : extras) views.push_back({extra != nullptr, extra && Records::UbeMade(extra)});
                for (const auto pos : Logic::SuspendedExtras(views)) off.insert(extras[pos]);
            }
            if (off.empty()) return false;
            std::vector<RE::BGSHeadPart*> kept;
            for (std::int8_t i = 0; i < npc->numHeadParts; ++i) {
                auto* part = npc->headParts[i];
                if (part && off.contains(part)) {
                    logger::info("Eyes: extra part {} ({:08X}) off the player while its record carries UBE paths",
                                 part->formEditorID.c_str(), part->GetFormID());
                    continue;
                }
                kept.push_back(part);
            }
            if (kept.size() == static_cast<std::size_t>(npc->numHeadParts)) return false;
            BodySwap::SetHeadParts(npc, kept);
            return true;
        }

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

        void Restore(RE::BGSHeadPart* part, const Written& written) {
            Write(part, written.own);
            logger::info("Eyes: {} ({:08X}) has its own mesh again", part->formEditorID.c_str(), part->GetFormID());
        }

        // g_mutex held. Applies Logic::PlayerPartChanges to the eye and brow records the player wears or that carry UBE
        // paths, then DropForeignExtras. True if a part the player wears changed paths or lost an extra part (the head
        // needs a rebuild).
        bool Update() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            std::vector<RE::BGSHeadPart*> parts;
            std::vector<Logic::PartState> states;
            const auto add = [&](RE::BGSHeadPart* part, bool worn) {
                const auto* kind = KindOf(part);
                if (!kind || std::ranges::find(parts, part) != parts.end()) return;
                const auto it = g_written.find(part);
                const bool written = it != g_written.end();
                parts.push_back(part);
                const bool compatible = kind->compatible.contains(part) || kind->baseGame.contains(part);
                states.push_back({worn, compatible, kind->target != nullptr, written, written && it->second.target == kind->target});
            };
            for (std::int8_t i = 0; npc && npc->headParts && i < npc->numHeadParts; ++i) {
                if (auto* part = npc->headParts[i]) add(part, true);
            }
            for (const auto& entry : g_written) add(entry.first, false);  // no-op for the worn ones added above

            bool changed = false;
            for (const auto& c : Logic::PlayerPartChanges(states)) {
                auto* part = parts[c.pos];
                if (c.paths == Logic::PartPaths::kRestore) {
                    const auto it = g_written.find(part);
                    Restore(part, it->second);
                    g_written.erase(it);
                    changed |= states[c.pos].worn;
                    continue;
                }
                const auto* target = KindOf(part)->target;
                // The first write keeps the record's own paths; a later one (race or sex change) only moves the target.
                auto it = g_written.find(part);
                if (it == g_written.end()) it = g_written.emplace(part, Written{PathsOf(part), nullptr}).first;
                it->second.target = target;
                Write(part, PathsOf(target));
                logger::info("Eyes: {} ({:08X}) worn on the UBE mesh of {}", part->formEditorID.c_str(), part->GetFormID(),
                             target->formEditorID.c_str());
                changed = true;
            }
            changed |= DropForeignExtras(npc);
            return changed;
        }

        // g_mutex held. A UBE target is set and still wanted: BodySwap::Apply switches the UBE head off some time before its
        // Sync clears the targets, and an Update in between would take the vanilla head's own lashes off for good.
        bool Active() {
            return BodySwap::UbeHead() && std::ranges::any_of(g_kinds, [](const Kind& k) { return k.target; });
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

        // `references`: meshes whose UV layout a compatible part must share by at least `minIoU`. Compatible parts go into
        // `into` (one of the kind's sets); `noun` names the parts in the log.
        void Classify(const Kind& kind, std::unordered_set<const RE::BGSHeadPart*>& into, const char* noun,
                      const std::vector<std::string>& references, const std::vector<RE::BGSHeadPart*>& parts, float minIoU) {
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
                logger::error("Eyes: no readable {} reference mesh, {} parts keep their own mesh", kind.name, noun);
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
                if (it->second && into.insert(part).second) ++usable;
            }
            const auto compatible = std::ranges::count_if(byMesh, [](const auto& m) { return m.second; });
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            logger::info("Eyes: {} meshes checked, {} compatible, {} {} head parts usable in UBE mode ({} ms)",
                         byMesh.size(), compatible, usable, noun, ms);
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
            const auto references = Records::VanillaDefaultEyeMeshes();
            auto& eyes = g_kinds[0];
            Classify(eyes, eyes.compatible, "foreign eye", references, Records::ForeignParts(Type::kEyes), s.eyesUVIoU);
            // STATUS.md item 39: a CharGen preset can put a base-game eye on the player (Daedra Seducers' race default
            // FemaleEyesHumanDemon); the same IoU rule into an own set, read for the player's worn parts only.
            Classify(eyes, eyes.baseGame, "base-game eye", references, Records::BaseGameParts(Type::kEyes), s.eyesUVIoU);
        } else {
            logger::info("Eyes: off (bEnabled=0)");
        }
        if (s.brows) {
            auto& brows = g_kinds[1];
            Classify(brows, brows.compatible, "foreign brow", Records::UbeDefaultMeshes(Type::kEyebrows), ForeignBrows(),
                     s.browsUVIoU);
        } else {
            logger::info("Eyes: brows off ([Brows] bEnabled=0)");
        }
    }

    bool UbeCompatible(const RE::BGSHeadPart* part) {
        const std::lock_guard lock(g_mutex);
        return std::ranges::any_of(g_kinds, [part](const Kind& k) { return k.compatible.contains(part); });
    }

    bool OnUbeMesh(const RE::BGSHeadPart* part) {
        const std::lock_guard lock(g_mutex);
        return g_written.contains(const_cast<RE::BGSHeadPart*>(part));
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
            }
            const bool changed = Update();  // also writes a new target's paths into the worn records
            if (changed || retarget) {
                const bool on = std::ranges::any_of(g_kinds, [](const Kind& k) { return k.target; });
                logger::info("Eyes: {} eye and brow records carry UBE paths ({})", g_written.size(), on ? "UBE head" : "no UBE head");
            }
            return changed;
        } catch (...) {
            logger::error("Eyes: exception in Sync");
        }
        return false;
    }

    bool Poll() {
        try {
            const std::lock_guard lock(g_mutex);
            if (!Active()) return false;
            // RaceMenu or a CharGen preset picks a record on its own mesh; at most one change per second, so a menu that
            // sets the part again and again cannot make the head rebuild every frame.
            const auto now = std::chrono::steady_clock::now();
            if (now - g_lastPollSwap < std::chrono::seconds(1) || !Update()) return false;
            g_lastPollSwap = now;
            logger::info("Eyes: a newly worn eye or brow part now uses the UBE mesh");
            return true;
        } catch (...) {
            logger::error("Eyes: exception in Poll");
        }
        return false;
    }

    bool BeforeRebuild() {
        try {
            const std::unique_lock lock(g_mutex, std::try_to_lock);
            return lock && Active() && Update();
        } catch (...) {
            logger::error("Eyes: exception in BeforeRebuild");
        }
        return false;
    }

    void Reset() {
        const std::lock_guard lock(g_mutex);
        for (auto& kind : g_kinds) kind.target = nullptr;  // Sync decides again for the loaded save
        for (const auto& [part, written] : g_written) Restore(part, written);
        g_written.clear();
    }
}

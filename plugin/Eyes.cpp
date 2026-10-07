#include "Eyes.h"

#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace UBEComp::Eyes {

    namespace {
        std::unordered_set<RE::BGSHeadPart*> g_compatible;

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
        void Write(RE::BGSHeadPart* part, const Paths& paths) {
            part->model = paths.model;
            for (std::size_t i = 0; i < paths.tris.size(); ++i) part->morphs[i].model = paths.tris[i];
        }

        std::unordered_map<RE::BGSHeadPart*, Paths> g_originals;  // every compatible part, filled by Install
        const RE::BGSHeadPart* g_target = nullptr;               // the part whose paths are written now

        // The default eyes of the player's UBE race and sex; nullptr outside UBE mode or in beast form.
        const RE::BGSHeadPart* PlayerTarget() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            auto* ube = player ? Records::UbeFor(player->GetRace()) : nullptr;
            if (!npc || !ube || !State::IsUBE()) return nullptr;
            const auto sex = npc->GetSex();
            const auto* face = sex < RE::SEX::kTotal ? ube->faceRelatedData[sex] : nullptr;
            if (!face || !face->headParts) return nullptr;
            for (const auto* part : *face->headParts) {
                if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kEyes) return part;
            }
            return nullptr;
        }

        bool PlayerWearsCompatible() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            for (std::int8_t i = 0; npc && npc->headParts && i < npc->numHeadParts; ++i) {
                if (g_originals.contains(npc->headParts[i])) return true;
            }
            return false;
        }

        // A mesh through the game's file system (loose or BSA); engine notes §10.4. nullopt if missing or unreadable.
        // `binary_read` is protected in CommonLib: `read` reports only success, so the byte count comes from tell().
        std::optional<std::vector<nifly::Vector2>> ReadUVs(const std::string& model) {
            RE::BSResourceNiBinaryStream stream("meshes\\" + model);
            if (!stream.good()) return std::nullopt;
            std::string bytes;
            std::vector<char> buffer(64 * 1024);
            for (;;) {
                const auto before = stream.tell();
                stream.read(buffer.data(), static_cast<std::uint32_t>(buffer.size()));
                const auto n = stream.tell() - before;
                if (n == 0) break;
                bytes.append(buffer.data(), n);
            }
            std::vector<nifly::Vector2> uvs;
            std::string error;
            const bool ok = Guarded(
                [&] {
                    std::istringstream in(bytes);
                    nifly::NifFile nif;
                    if (nif.Load(in) != 0) throw std::runtime_error("not a nif");
                    uvs = ubeconv::ShapeUVs(nif);
                },
                error);
            if (!ok) {
                logger::warn("Eyes: {}: {}", model, error);
                return std::nullopt;
            }
            return uvs;
        }

        void Classify() {
            const auto start = std::chrono::steady_clock::now();
            const auto& s = State::GetSettings();
            std::vector<std::vector<nifly::Vector2>> targets;
            for (const auto& model : Records::UbeDefaultEyeMeshes()) {
                auto uvs = ReadUVs(model);
                if (!uvs || uvs->empty()) {
                    logger::error("Eyes: UBE eye mesh {} unreadable, foreign eyes stay hidden", model);
                    return;
                }
                targets.push_back(std::move(*uvs));
            }
            if (targets.empty()) {
                logger::error("Eyes: UBE races have no default eyes, foreign eyes stay hidden");
                return;
            }
            std::unordered_map<std::string, bool> byMesh;  // normalized path -> compatible with every target
            std::size_t usable = 0;
            const auto parts = Records::ForeignEyes();
            for (auto* part : parts) {
                const char* model = part->GetModel();
                if (!model || !*model) continue;
                const auto key = Logic::NormalizeMeshPath(model);
                auto it = byMesh.find(key);
                if (it == byMesh.end()) {
                    bool ok = false;
                    if (const auto uvs = ReadUVs(model)) {
                        ok = std::ranges::all_of(targets, [&](const auto& t) {
                            return ubeconv::UVCompatible(ubeconv::MatchUVs(*uvs, t, s.eyesUVDistance), s.eyesUVShare);
                        });
                    } else {
                        logger::warn("Eyes: {} unreadable, treated as not compatible", model);
                    }
                    it = byMesh.emplace(key, ok).first;
                }
                if (it->second) {
                    g_compatible.insert(part);
                    ++usable;
                }
            }
            const auto compatible = std::ranges::count_if(byMesh, [](const auto& m) { return m.second; });
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
            logger::info("Eyes: {} meshes checked, {} compatible, {} eye head parts usable in UBE mode ({} ms)",
                         byMesh.size(), compatible, usable, ms);
        }
    }  // namespace

    void Install() {
        if (!State::GetSettings().eyes) {
            logger::info("Eyes: off (bEnabled=0)");
            return;
        }
        Classify();
        for (auto* part : g_compatible) g_originals.emplace(part, PathsOf(part));
    }

    bool UbeCompatible(const RE::BGSHeadPart* part) {
        return g_compatible.contains(const_cast<RE::BGSHeadPart*>(part));
    }

    // ponytail: the target follows the player's sex at the last Sync; a sex change in RaceMenu without a race or UBE switch keeps the other sex's eye mesh until the next load.
    bool Sync() {
        try {
            const auto* target = PlayerTarget();
            if (target == g_target || g_originals.empty()) return false;
            if (target) {
                const auto paths = PathsOf(target);
                for (auto& [part, original] : g_originals) Write(part, paths);
            } else {
                for (auto& [part, original] : g_originals) Write(part, original);
            }
            g_target = target;
            logger::info("Eyes: {} foreign eye head parts {}", g_originals.size(),
                         target ? "use the UBE eye mesh" : "use their own mesh");
            return PlayerWearsCompatible();
        } catch (...) {
            logger::error("Eyes: exception in Sync");
        }
        return false;
    }
}

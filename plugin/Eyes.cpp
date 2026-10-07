#include "Eyes.h"

#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>

namespace UBEComp::Eyes {

    namespace {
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

        std::unordered_map<RE::BGSHeadPart*, Paths> g_originals;  // every compatible part, filled by Classify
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
        // `key` is the normalized mesh path (Logic::NormalizeMeshPath).
        std::optional<ubeconv::UVLayout> ReadLayout(const std::string& key) {
            RE::BSResourceNiBinaryStream stream("meshes\\" + key);
            if (!stream.good()) return std::nullopt;
            std::string bytes;
            std::vector<char> buffer(64 * 1024);
            for (;;) {
                const auto before = stream.tell();
                stream.read(buffer.data(), static_cast<std::uint32_t>(buffer.size()));
                const auto n = stream.tell() - before;
                if (n == 0) break;  // engine notes §10.4 marks "0 at EOF" as inferred
                if (n > buffer.size() || bytes.size() + n > (16u << 20)) {
                    logger::warn("Eyes: {}: read size implausible, treated as unreadable", key);
                    return std::nullopt;
                }
                bytes.append(buffer.data(), n);
            }
            ubeconv::UVLayout layout;
            std::string error;
            const bool ok = Guarded(
                [&] {
                    std::istringstream in(bytes);
                    nifly::NifFile nif;
                    if (nif.Load(in) != 0) throw std::runtime_error("not a nif");
                    layout = ubeconv::ShapeLayout(nif);
                },
                error);
            if (!ok) {
                logger::warn("Eyes: {}: {}", key, error);
                return std::nullopt;
            }
            return layout;
        }

        void Classify() {
            const auto start = std::chrono::steady_clock::now();
            const auto& s = State::GetSettings();
            std::vector<ubeconv::UVLayout> refs;
            for (const auto& model : Records::VanillaDefaultEyeMeshes()) {
                auto layout = ReadLayout(Logic::NormalizeMeshPath(model));
                if (!layout || layout->tris.empty()) {
                    logger::warn("Eyes: vanilla eye mesh {} unreadable, skipped as reference", model);
                    continue;
                }
                refs.push_back(std::move(*layout));
            }
            if (refs.empty()) {
                logger::error("Eyes: no readable vanilla eye mesh, foreign eyes stay hidden");
                return;
            }
            std::unordered_map<std::string, bool> byMesh;  // normalized path -> matches a vanilla reference
            std::size_t usable = 0;
            const auto parts = Records::ForeignEyes();
            for (auto* part : parts) {
                const char* model = part->GetModel();
                if (!model || !*model) continue;
                const auto key = Logic::NormalizeMeshPath(model);
                auto it = byMesh.find(key);
                if (it == byMesh.end()) {
                    bool ok = false;
                    if (const auto layout = ReadLayout(key)) {
                        ok = std::ranges::any_of(refs, [&](const auto& r) {
                            return ubeconv::UVLayoutIoU(*layout, r) >= s.eyesUVIoU;
                        });
                    } else {
                        logger::warn("Eyes: {} unreadable, treated as not compatible", model);
                    }
                    it = byMesh.emplace(key, ok).first;
                }
                if (it->second) {
                    g_originals.emplace(part, PathsOf(part));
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
    }

    bool UbeCompatible(const RE::BGSHeadPart* part) {
        return g_originals.contains(const_cast<RE::BGSHeadPart*>(part));
    }

    // ponytail: the target follows the player's sex at the last Sync; a sex change in RaceMenu without a race or UBE switch keeps the other sex's eye mesh until the next load.
    bool Sync() {
        try {
            const std::lock_guard lock(g_mutex);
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

    void Reset() {
        const std::lock_guard lock(g_mutex);
        for (auto& [part, original] : g_originals) Write(part, original);
        g_target = nullptr;
    }
}

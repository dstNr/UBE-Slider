#include "Eyes.h"

#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "State.h"

#include <algorithm>
#include <chrono>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace UBEComp::Eyes {

    namespace {
        std::unordered_set<RE::BGSHeadPart*> g_compatible;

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
    }

    bool UbeCompatible(const RE::BGSHeadPart* part) {
        return g_compatible.contains(const_cast<RE::BGSHeadPart*>(part));
    }
}

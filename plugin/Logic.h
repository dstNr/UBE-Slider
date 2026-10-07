#pragma once
// Game-independent rules of the plugin; unit-tested in ubeconv-tests.

#include "ubeconv.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace UBEComp::Logic {

    // "NordRace" -> "00UBE_NordRace", "NordRaceVampire" -> "00UBE_NordRaceVampire"; nullopt if unsupported.
    std::optional<std::string> UbeRaceEditorId(std::string_view vanillaEdid);

    // Lowercase, backslashes, no leading "meshes\".
    std::string NormalizeMeshPath(std::string_view path);

    enum class Redirect { None, HandMade, Generated };
    // Stage 2 (hand-made "!ube\") before stage 3 ("!ubegen\"); never re-redirects such paths.
    Redirect PickRedirect(std::string_view normalized, const std::function<bool(const std::string&)>& exists);

    // Spec A, P1: body armor also covers slot 53 so the UBE torso (32+53) hides under it.
    std::uint32_t EffectiveSlots(std::uint32_t mask, bool slot53Rule);

    struct ManifestEntry {
        std::string output;
        std::string source;
        std::uint64_t size = 0;
        std::uint64_t mtime = 0;
        std::uint32_t converterVersion = 0;
        bool ok = false;
    };
    std::vector<ManifestEntry> ParseManifest(std::string_view text);
    std::string FormatManifest(const std::vector<ManifestEntry>& entries);
    bool NeedsConversion(const ManifestEntry* existing, std::uint64_t size, std::uint64_t mtime, std::uint32_t converterVersion);

    // BodySlide output "meshes\armor\x" + "cuirass" and game mesh "armor\x\cuirass_1.nif" map to the same key.
    std::string ProjectKey(std::string_view outputPath, std::string_view outputFile);
    std::string ProjectKeyForMesh(std::string_view normalizedMesh);

    // The user's built UBE body equals the zeroed base shape within tolerance (game units).
    bool IsZeroedBuild(const std::vector<ubeconv::Vector3>& built, const std::vector<ubeconv::Vector3>& base, float tolerance);

    // B2 decision (docs/measurements/baseline.md): head items stay unconverted in v1.
    bool IsHeadItem(std::uint32_t armorSlotMask);

    struct ShapeInfo {
        std::string name;
        std::size_t vertexCount = 0;
    };
    // Engine notes §9: a shape named "3BA*", the full 3BA body vertex count, or a 3BA-only slider.
    bool Has3BAEvidence(const std::vector<ShapeInfo>& shapes, const std::vector<std::string>& projectSliders);

    // Engine notes §1, DAV coexistence: the 0x17 bytes at InitWornForm+0x2F0 after DAV's patch are
    // `mov rdx,r13; mov rcx,rbp; mov rax,imm64; call rax; nop x5`. Returns DAV's call target (the imm64).
    std::optional<std::uintptr_t> MatchDavPatch(std::span<const std::uint8_t, 0x17> code);
    // The engine's original 0x17 bytes at `siteBase` (= InitWornForm+0x2F0), ending in `call callee`;
    // nullopt if the callee is out of rel32 range.
    std::optional<std::array<std::uint8_t, 0x17>> OriginalInitWornBytes(std::uintptr_t siteBase, std::uintptr_t callee);
}

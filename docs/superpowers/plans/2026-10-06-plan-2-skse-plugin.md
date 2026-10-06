# Plan 2: SKSE-Plugin UBEComp (Spec A + Anbindung B)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Das SKSE-Plugin `UBEComp.dll`. Es macht UBE zu einer Body-Option der Vanilla-Rasse (Toggle in RaceMenu, Skin-, Headpart- und Tint-Tausch, Rüstungs-Weiche über vier Stufen) und konvertiert fehlende Rüstungen im Hintergrund mit `ubeconv` aus Plan 1.

**Architecture:** CommonLibSSE-NG (Fork alandtse, v7.5.4) als Submodul, MinHook für Detours. Das Build-Muster stammt aus dem bestehenden Projekt `isekai-hero-skyrim` des Nutzers. Die Spiel-Logik ist in reine, ohne Spiel testbare Funktionen (`plugin/Logic.*`) und dünne Engine-Schichten getrennt.

**Tech Stack:** wie Plan 1, zusätzlich CommonLibSSE-NG, MinHook, spdlog (über CommonLib), Papyrus-Compiler aus dem Creation Kit, Python 3 (ESP-Generator).

**Voraussetzung:** Plan 1 ist abgeschlossen. Insbesondere stehen in `docs/measurements/baseline.md` die Entscheidungen zu B1, B2 und B7.

**Specs:** `docs/superpowers/specs/2026-10-05-ube-comp-design.md` (A), `docs/superpowers/specs/2026-10-06-ube-comp-autoconvert-design.md` (B).

## Global Constraints

- Alle Global Constraints aus Plan 1 gelten (GPL-3, Englisch für Persistentes, `dstNr`-Identität, Privacy-Check vor jedem Commit und Push, keine Testdaten im Repo).
- Zielversion: Skyrim **1.7.104** (Testsystem des Nutzers) und 1.6.1170 über Address Library. Keine festen Adressen, nur `REL::RelocationID`/`REL::VariantID`.
- **Privacy in Binärdateien:** `/PDBALTPATH:%_PDB%` an jedem Target. Die `.pdb` wird nie ausgeliefert. Vor jedem Paketbau sucht `tools/privacy-check-dist.sh` (Task 10) im gebauten Paket nach dem Namen.
- Das Spiel darf nie wegen UBEComp abstürzen. Jede Engine-Schicht fängt Ausnahmen ab und protokolliert sie, jeder Hook hat einen Rückfall auf das Originalverhalten.
- Logs: `UBEComp.log` und `UBEComp_Unconverted.txt` in `SKSE::log::log_directory()`.
- Ein laufendes Skyrim hält die DLL fest. Das Deploy muss dann **laut** scheitern, wie in `isekai-hero-skyrim/build.bat`.
- Rassen-Konvention: unterstützt sind `Breton`, `DarkElf`, `HighElf`, `Imperial`, `Nord`, `Orc`, `Redguard`, `WoodElf`, jeweils `<X>Race` und `<X>RaceVampire`. UBE-Gegenstück ist `00UBE_<X>Race[Vampire]`.
- UBE-Formen in `UBE_AllRace.esp`: Skin `00UBE_SkinNaked` = lokale FormID `0x0144E7`.

## Dateistruktur

| Datei | Verantwortung |
|---|---|
| `extern/CommonLibSSE-NG` | Submodul (alandtse, Tag v7.5.4) |
| `plugin/PCH.h` | CommonLib-Setup (Muster aus isekai) |
| `plugin/main.cpp` | `SKSEPluginLoad`, Logger, Messaging, Registrierung |
| `plugin/Logic.h`, `plugin/Logic.cpp` | reine Funktionen: Rassen-EDID, Pfad-Normalisierung, Weiche, Slot-Regel, Manifest, Projekt-Schlüssel, Zeroed-Check |
| `plugin/State.h`, `plugin/State.cpp` | Flag „Spieler ist UBE“ und Co-Save |
| `plugin/Records.h`, `plugin/Records.cpp` | RaceMap und RecordPatch nach dem Laden der Daten |
| `plugin/BodySwap.h`, `plugin/BodySwap.cpp` | Skin- und Headpart-Tausch, 3D neu aufbauen, Papyrus-API |
| `plugin/ArmorSelect.h`, `plugin/ArmorSelect.cpp` | Hooks für AA-Auswahl und Mesh-Pfad, Slot 53, Unconverted-Log |
| `plugin/TintSwap.h`, `plugin/TintSwap.cpp` | Tint-Liste tauschen (RaceMenu offen), Layer neu aufbauen |
| `plugin/RaceEvents.h`, `plugin/RaceEvents.cpp` | Reaktion auf Rassenwechsel |
| `plugin/AutoConvert.h`, `plugin/AutoConvert.cpp` | ProjectIndex, Manifest-Datei, ConvertQueue, 3D-Refresh |
| `tests/test_logic.cpp` | Tests für `plugin/Logic.cpp` (laufen in `ubeconv-tests`) |
| `papyrus/UBEComp.psc`, `papyrus/UBEComp_RaceMenu.psc` | native API, RaceMenu-Slider |
| `tools/make_esp.py` | erzeugt `UBEComp.esp` (Quest + Script, ESL-Flag) |
| `data/meshes/actors/character/facegenmorphs/UBEComp.esp/races.ini` | Gesichts-Slider für Vanilla-Rassen (Form nach Recherche P4) |
| `docs/research/engine-notes.md` | Ergebnis von Task 1 |
| `package.ps1`, `tools/privacy-check-dist.sh` | Paketbau und Binär-Privacy-Check |

---

### Task 1: Recherche Engine-Details (Gate für Task 6–9)

**Files:**
- Create: `docs/research/engine-notes.md`

**Interfaces:**
- Produces: `docs/research/engine-notes.md` mit genau den Abschnitten §1 bis §9 unten. Jede Antwort mit Quelle: Datei und Zeile im CommonLib-Submodul bzw. URL und Commit des fremden Quellcodes. Wo ein Test im Spiel nötig ist, steht „needs in-game check“ und ein konkreter Testvorschlag.

Quellen (nur lesen, nichts kopieren außer den Fakten):
- CommonLibSSE-NG-Header unter `extern/CommonLibSSE-NG/include/RE/` (nach Task 2 vorhanden, sonst github.com/alandtse/CommonLibSSE-NG, Tag v7.5.4)
- Race Compatibility SKSE: github.com/shuc1/race-compatibility-skse (Hook auf `TESObjectARMA::IsValidRace`)
- Dynamic Armor Variants: github.com/Parapets/DynamicArmorVariants (AA-Tausch und Mesh-Laden)
- RaceMenu/skee: Quellcode bzw. die mit RaceMenu installierten Papyrus-Quellen `Scripts/Source/RaceMenuBase.psc`, `RaceMenu.psc`
- BodySlide/Outfit Studio: github.com/ousnius/BodySlide-and-Outfit-Studio (`BODYTRI`)
- Champollion (Papyrus-Decompiler) für die `.pex` aus UBE

- [ ] **Step 1: Fragen beantworten und in `docs/research/engine-notes.md` festhalten**

```markdown
# Engine notes (research for plan 2)

## §1 Armor addon selection (Spec A, ArmorSelect stage 1)
- Which function picks the ArmorAddon of an armor for an actor's race? Name, signature, RelocationID (SE, AE).
- Can a detour substitute the race for the player only (actor pointer available at that point)?

## §2 Armor addon model path (stages 2-3)
- Where is the ArmorAddon's model path read when the biped model is loaded? Name, signature, RelocationID.
- Smallest hook that lets us return a different path for the player only, including 1st person.
- How do we test whether a mesh path exists in loose files or BSAs (e.g. RE::BSResourceNiBinaryStream, BSResource::Location)?

## §3 Skin slots (Spec A, P1)
- Does a worn slot-32 armor hide a skin ArmorAddon whose mask is 32+53? Code path that decides. If code can't tell: in-game test plan.
- Where can the effective slot mask be adjusted for the player only?

## §4 Tints (Spec A, TintSwap, P2)
- Layout of TESRace::FaceRelatedData tint data in CommonLib (member names).
- Does PlayerCharacter::tintMasks store texture paths or race indices; what happens on load (P2)?
- Which call regenerates the player's face tint texture?

## §5 RaceMenu (P3, P4)
- RaceMenuBase.psc: exact signatures to add a slider in the Body category and receive changes.
- How to make RaceMenu re-read head parts and tint list after we swap them (P3).
- races.ini: does a slider path pointing into another plugin's folder resolve (P4)? If not: we ship our own sliders ini copy - license check of UBE permissions needed (ask the user).
- How to reset face morphs/sculpt for the player (RaceMenu NiOverride/skee interface).

## §6 Head parts and skin (BodySwap)
- CommonLib members: TESNPC skin (BGSSkinForm::skin), head part array, ChangeHeadPart/RemoveHeadPart; TESRace::FaceRelatedData default head parts.
- Correct call to rebuild the player's 3D and head (Update3DModel / DoReset3D / face regeneration).

## §7 UBE scripts (P5)
- Decompile UBE_*RaceController.pex and UBE_RaceMenuMorphs.pex: what do they do, does anything break without the UBE race?

## §8 BODYTRI (B5)
- Exact string BodySlide writes into BODYTRI (relative to which folder, with or without "meshes\").

## §9 3BA detection (B4)
- Sample at least five common 3BA armor projects (.osp) from the user's install: which slider names occur in all of them and never in CBBE-only projects? Result: an exact list `k3baSliders` used by AutoConvert.
- Vertex count of the 3BA body shape in those projects (cut bodies differ, so only a hint).
```

- [ ] **Step 2: Gate. Dem Nutzer die Antworten zusammenfassen und Plan 2 überarbeiten**

Mit den Ergebnissen aus §1–§9 werden Task 6 (ArmorSelect), Task 7 (TintSwap) und die markierten Stellen in Task 5 mit exaktem Code nachgetragen (`superpowers:writing-plans`, gleiche Datei). Erst danach geht es mit Task 5 weiter. Task 2 bis 4 hängen nicht davon ab und dürfen parallel laufen.

Offene Prüfpunkte, die einen Test im Spiel brauchen (P1, P2, P7, B6), werden dem Nutzer als Testanleitung übergeben. Sie blockieren das Schreiben, aber nicht das Bauen.

- [ ] **Step 3: Commit** (Privacy-Check, Message `docs: engine research notes for the SKSE plugin`)

---

### Task 2: Plugin-Gerüst, Logger, Co-Save-State

**Files:**
- Submodule: `extern/CommonLibSSE-NG`
- Create: `plugin/PCH.h`, `plugin/main.cpp`, `plugin/State.h`, `plugin/State.cpp`
- Modify: `CMakeLists.txt`, `vcpkg.json`, `build.bat`

**Interfaces:**
- Produces: Target `UBEComp` (DLL). `namespace UBEComp::State { bool IsUBE(); void SetUBE(bool); void Install(); }`. Co-Save-ID `'UBEC'`, Record `'STAT'` Version 1 mit einem Byte.

- [ ] **Step 1: Submodul und Abhängigkeiten**

```bash
cd /h/UBE-Comp
git submodule add -b ng https://github.com/alandtse/CommonLibSSE-NG.git extern/CommonLibSSE-NG
git -C extern/CommonLibSSE-NG checkout v7.5.4
```

`vcpkg.json`, `dependencies` ersetzen durch:

```json
["nanoflann", "tinyxml2", "minhook", "spdlog", "fmt", "directxtk", "directxmath", "rapidcsv", "simpleini", "xbyak"]
```

Die Liste übernimmt die CommonLib-relevanten Pakete aus `isekai-hero-skyrim/vcpkg.json`. Meldet CMake beim Configure ein fehlendes Paket, ergänzt man genau dieses.

- [ ] **Step 2: `CMakeLists.txt` erweitern** (nach den ubeconv-Targets)

```cmake
# CommonLibSSE-NG from source (alandtse fork): the vcpkg port cannot run Skyrim 1.7.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SKSE_SUPPORT_XBYAK OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/CommonLibSSE-NG)
get_target_property(COMMONLIB_SRC_DIR CommonLibSSE SOURCE_DIR)
include(${COMMONLIB_SRC_DIR}/cmake/CommonLibSSE.cmake)
find_package(minhook CONFIG REQUIRED)

add_commonlibsse_plugin(
    UBEComp
    AUTHOR "dstNr"
    SOURCES
        plugin/main.cpp
        plugin/PCH.h
        plugin/State.cpp
        plugin/State.h
)
target_compile_features(UBEComp PRIVATE cxx_std_23)
target_link_libraries(UBEComp PRIVATE ubeconv minhook::minhook)
target_include_directories(UBEComp PRIVATE plugin)
target_precompile_headers(UBEComp PRIVATE plugin/PCH.h)
target_compile_definitions(UBEComp PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
if (MSVC)
    target_compile_options(UBEComp PRIVATE /permissive- /Zc:preprocessor /utf-8)
    target_link_options(UBEComp PRIVATE /PDBALTPATH:%_PDB%)
endif()
```

- [ ] **Step 3: `plugin/PCH.h`**

```cpp
#pragma once

// CommonLibSSE-NG requires its setup header first (defines namespace stl).
#include <SKSE/Impl/PCH.h>

#include <RE/Skyrim.h>
#include <SKSE/SKSE.h>

#include <spdlog/sinks/basic_file_sink.h>

using namespace std::literals;
namespace logger = SKSE::log;
```

- [ ] **Step 4: `plugin/State.h` / `plugin/State.cpp`**

```cpp
#pragma once

namespace UBEComp::State {
    bool IsUBE();
    void SetUBE(bool on);  // flag only; BodySwap applies it
    void Install();        // registers the co-save callbacks
}
```

```cpp
#include "State.h"

#include <atomic>

namespace UBEComp::State {

    namespace {
        constexpr std::uint32_t kUniqueId = 'UBEC';
        constexpr std::uint32_t kRecord = 'STAT';
        constexpr std::uint32_t kVersion = 1;

        // Read on the main thread and by the loader thread that builds biped models.
        std::atomic<bool> g_ube{false};

        void OnSave(SKSE::SerializationInterface* a) {
            if (!a->OpenRecord(kRecord, kVersion)) {
                logger::error("State: cannot open co-save record");
                return;
            }
            const std::uint8_t v = g_ube ? 1 : 0;
            a->WriteRecordData(v);
        }

        void OnLoad(SKSE::SerializationInterface* a) {
            g_ube = false;
            std::uint32_t type = 0, version = 0, length = 0;
            while (a->GetNextRecordInfo(type, version, length)) {
                if (type != kRecord) continue;
                if (version != kVersion) {
                    logger::warn("State: unknown co-save version {}, defaulting to off", version);
                    continue;
                }
                std::uint8_t v = 0;
                if (a->ReadRecordData(v)) g_ube = v != 0;
            }
            logger::info("State: loaded, UBE {}", g_ube ? "on" : "off");
        }

        void OnRevert(SKSE::SerializationInterface*) { g_ube = false; }
    }  // namespace

    bool IsUBE() { return g_ube; }
    void SetUBE(bool on) { g_ube = on; }

    void Install() {
        auto* s = SKSE::GetSerializationInterface();
        s->SetUniqueID(kUniqueId);
        s->SetSaveCallback(OnSave);
        s->SetLoadCallback(OnLoad);
        s->SetRevertCallback(OnRevert);
    }
}
```

- [ ] **Step 5: `plugin/main.cpp`**

```cpp
#include "State.h"

namespace {
    void InitLogger() {
        auto path = SKSE::log::log_directory();
        if (!path) return;
        *path /= "UBEComp.log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
        auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (m->type == SKSE::MessagingInterface::kDataLoaded) {
            logger::info("data loaded");
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    SKSE::Init(a_skse);
    InitLogger();
    logger::info("UBEComp loaded, runtime {}", a_skse->RuntimeVersion().string());
    UBEComp::State::Install();
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
```

- [ ] **Step 6: `build.bat` um das Deploy erweitern**

Den Deploy-Block aus `isekai-hero-skyrim/build.bat` übernehmen und anpassen:
- Abbruch bei laufendem `SkyrimSE.exe` (`DEPLOY_FAILED`)
- Kopie von `build\UBEComp.dll` und `.pdb` nach `%SKYRIM_DATA%\SKSE\Plugins`
- `SKYRIM_DATA` mit dem Steam-Standardpfad als Rückfall

Die `.pdb` nur lokal deployen, nie paketieren. `ctest` bleibt vor dem Deploy.

- [ ] **Step 7: Bauen und im Spiel prüfen lassen**

Run: `cmd //c build.bat`
Expected: `BUILD_OK`, die DLL liegt im Plugins-Ordner.

Dann den Nutzer bitten, das Spiel zu starten und einen Spielstand zu laden. Erwartet in `UBEComp.log`:
- `UBEComp loaded, runtime 1.7.104.0`
- `data loaded`
- `State: loaded, UBE off`

Falls der Nutzer über MO2 startet, liegt das Log laut isekai-Erfahrung unter `Documents\My Games\Skyrim.INI\SKSE\`. Dort zuerst nachsehen.

- [ ] **Step 8: Commit** (Privacy-Check, Message `feat(plugin): SKSE plugin scaffold with co-save state`)

---

### Task 3: Reine Logik (`plugin/Logic.*`) mit Tests

**Files:**
- Create: `plugin/Logic.h`, `plugin/Logic.cpp`, `tests/test_logic.cpp`
- Modify: `CMakeLists.txt` (`plugin/Logic.cpp` nur in `ubeconv`, das `UBEComp` ohnehin linkt; `tests/test_logic.cpp` in `ubeconv-tests`)

**Interfaces:**
- Produces (Namespace `UBEComp::Logic`, ohne CommonLib-Abhängigkeit):
  - `std::optional<std::string> UbeRaceEditorId(std::string_view vanillaEdid)`
  - `std::string NormalizeMeshPath(std::string_view path)`: Kleinschreibung, `\`, ohne führendes `meshes\`
  - `enum class Redirect { None, HandMade, Generated }` und `Redirect PickRedirect(std::string_view normalized, const std::function<bool(const std::string&)>& exists)` (prüft `!ube\` vor `!ubegen\`, nie bei schon umgeleiteten Pfaden)
  - `std::uint32_t EffectiveSlots(std::uint32_t mask, bool slot53Rule)`
  - `struct ManifestEntry { std::string output, source; std::uint64_t size, mtime; std::uint32_t converterVersion; bool ok; }`
  - `std::vector<ManifestEntry> ParseManifest(std::string_view text)`, `std::string FormatManifest(const std::vector<ManifestEntry>&)`
  - `bool NeedsConversion(const ManifestEntry* existing, std::uint64_t size, std::uint64_t mtime, std::uint32_t converterVersion)`
  - `std::string ProjectKey(std::string_view outputPath, std::string_view outputFile)` und `std::string ProjectKeyForMesh(std::string_view normalizedMesh)` (entfernt `_0`/`_1` und `.nif`)
  - `bool IsZeroedBuild(const std::vector<ubeconv::Vector3>& built, const std::vector<ubeconv::Vector3>& base, float tolerance)`

- [ ] **Step 1: Failing Tests**

`tests/test_logic.cpp`:

```cpp
#include "check.h"

#include "Logic.h"

using namespace UBEComp::Logic;

TEST(UbeRaceEditorId_MapsSupportedAndVampire) {
    CHECK(UbeRaceEditorId("NordRace") == std::optional<std::string>("00UBE_NordRace"));
    CHECK(UbeRaceEditorId("DarkElfRaceVampire") == std::optional<std::string>("00UBE_DarkElfRaceVampire"));
    CHECK(!UbeRaceEditorId("KhajiitRace"));
    CHECK(!UbeRaceEditorId("WerewolfBeastRace"));
    CHECK(!UbeRaceEditorId("00UBE_NordRace"));
}

TEST(NormalizeMeshPath_LowerBackslashNoPrefix) {
    CHECK(NormalizeMeshPath("Meshes/Armor/Iron/Cuirass_1.nif") == "armor\\iron\\cuirass_1.nif");
    CHECK(NormalizeMeshPath("armor\\iron\\cuirass_1.nif") == "armor\\iron\\cuirass_1.nif");
}

TEST(PickRedirect_HandMadeBeatsGenerated) {
    const std::string p = "armor\\iron\\cuirass_1.nif";
    auto both = [](const std::string&) { return true; };
    auto genOnly = [](const std::string& s) { return s.starts_with("!ubegen\\"); };
    auto none = [](const std::string&) { return false; };
    CHECK(PickRedirect(p, both) == Redirect::HandMade);
    CHECK(PickRedirect(p, genOnly) == Redirect::Generated);
    CHECK(PickRedirect(p, none) == Redirect::None);
    CHECK(PickRedirect("!ube\\armor\\x.nif", both) == Redirect::None);
    CHECK(PickRedirect("!ubegen\\armor\\x.nif", both) == Redirect::None);
}

TEST(EffectiveSlots_AddsSlot53OnlyWithBodySlot) {
    constexpr std::uint32_t k32 = 1u << 2, k53 = 1u << 23, k33 = 1u << 3;
    CHECK(EffectiveSlots(k32, true) == (k32 | k53));
    CHECK(EffectiveSlots(k32, false) == k32);
    CHECK(EffectiveSlots(k33, true) == k33);
}

TEST(Manifest_RoundTripAndStaleness) {
    std::vector<ManifestEntry> m{{"!ubegen\\armor\\a_1.nif", "armor\\a_1.nif", 100, 200, 1, true},
                                 {"!ubegen\\armor\\b_1.nif", "armor\\b_1.nif", 5, 6, 1, false}};
    const auto back = ParseManifest(FormatManifest(m));
    CHECK(back.size() == 2 && back[0].source == "armor\\a_1.nif" && back[0].ok && !back[1].ok);
    CHECK(!NeedsConversion(&back[0], 100, 200, 1));  // unchanged
    CHECK(NeedsConversion(&back[0], 101, 200, 1));   // source changed
    CHECK(NeedsConversion(&back[0], 100, 200, 2));   // converter upgraded
    CHECK(!NeedsConversion(&back[1], 5, 6, 1));      // failed, source unchanged: no retry loop
    CHECK(NeedsConversion(&back[1], 5, 7, 1));       // failed, source changed: retry
    CHECK(NeedsConversion(nullptr, 1, 1, 1));
}

TEST(ProjectKey_MatchesGameMeshPaths) {
    CHECK(ProjectKey("meshes\\armor\\Sav'Har Life Hunter", "shlh_cuirass") == "armor\\sav'har life hunter\\shlh_cuirass");
    CHECK(ProjectKeyForMesh("armor\\sav'har life hunter\\shlh_cuirass_1.nif") == "armor\\sav'har life hunter\\shlh_cuirass");
    CHECK(ProjectKeyForMesh("armor\\x\\boots_0.nif") == "armor\\x\\boots");
    CHECK(ProjectKeyForMesh("armor\\x\\ring.nif") == "armor\\x\\ring");
}

TEST(IsZeroedBuild_Tolerance) {
    const std::vector<ubeconv::Vector3> base{{0, 0, 0}, {1, 1, 1}};
    CHECK(IsZeroedBuild({{0, 0, 0.01f}, {1, 1, 1}}, base, 0.05f));
    CHECK(!IsZeroedBuild({{0, 0, 0.5f}, {1, 1, 1}}, base, 0.05f));
    CHECK(!IsZeroedBuild({{0, 0, 0}}, base, 0.05f));  // different vertex count
}
```

- [ ] **Step 2: Bauen, Fehlschlag prüfen**

Run: `cmd //c build.bat`
Expected: Compile-Fehler, `Logic.h` fehlt.

- [ ] **Step 3: `plugin/Logic.h`**

```cpp
#pragma once
// Game-independent rules of the plugin; unit-tested in ubeconv-tests.

#include "ubeconv.h"

#include <cstdint>
#include <functional>
#include <optional>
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
}
```

- [ ] **Step 4: `plugin/Logic.cpp`**

```cpp
#include "Logic.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>

namespace UBEComp::Logic {

    namespace {
        constexpr std::array<std::string_view, 8> kSupported{"Breton", "DarkElf", "HighElf", "Imperial",
                                                              "Nord",   "Orc",     "Redguard", "WoodElf"};
        constexpr std::uint32_t kSlot32 = 1u << 2;
        constexpr std::uint32_t kSlot53 = 1u << 23;

        std::string Lower(std::string_view s) {
            std::string r(s);
            std::transform(r.begin(), r.end(), r.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            std::replace(r.begin(), r.end(), '/', '\\');
            return r;
        }
        std::string StripMeshes(std::string s) {
            if (s.starts_with("meshes\\")) s.erase(0, 7);
            return s;
        }
    }  // namespace

    std::optional<std::string> UbeRaceEditorId(std::string_view edid) {
        for (auto name : kSupported) {
            const std::string race = std::string(name) + "Race";
            if (edid == race || edid == race + "Vampire") return "00UBE_" + std::string(edid);
        }
        return std::nullopt;
    }

    std::string NormalizeMeshPath(std::string_view path) { return StripMeshes(Lower(path)); }

    Redirect PickRedirect(std::string_view normalized, const std::function<bool(const std::string&)>& exists) {
        if (normalized.starts_with("!ube\\") || normalized.starts_with("!ubegen\\")) return Redirect::None;
        if (exists("!ube\\" + std::string(normalized))) return Redirect::HandMade;
        if (exists("!ubegen\\" + std::string(normalized))) return Redirect::Generated;
        return Redirect::None;
    }

    std::uint32_t EffectiveSlots(std::uint32_t mask, bool slot53Rule) {
        return slot53Rule && (mask & kSlot32) ? (mask | kSlot53) : mask;
    }

    // One entry per line, tab separated: output, source, size, mtime, converterVersion, ok|failed.
    std::vector<ManifestEntry> ParseManifest(std::string_view text) {
        std::vector<ManifestEntry> out;
        std::istringstream in{std::string(text)};
        std::string line;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            std::vector<std::string> f;
            std::istringstream ls(line);
            std::string field;
            while (std::getline(ls, field, '\t')) f.push_back(field);
            if (f.size() != 6) continue;
            try {
                out.push_back({f[0], f[1], std::stoull(f[2]), std::stoull(f[3]),
                               static_cast<std::uint32_t>(std::stoul(f[4])), f[5] == "ok"});
            } catch (const std::exception&) {
                // malformed line: ignored, the file is rewritten on the next conversion
            }
        }
        return out;
    }

    std::string FormatManifest(const std::vector<ManifestEntry>& entries) {
        std::ostringstream out;
        for (const auto& e : entries) {
            out << e.output << '\t' << e.source << '\t' << e.size << '\t' << e.mtime << '\t' << e.converterVersion << '\t'
                << (e.ok ? "ok" : "failed") << '\n';
        }
        return out.str();
    }

    bool NeedsConversion(const ManifestEntry* e, std::uint64_t size, std::uint64_t mtime, std::uint32_t version) {
        if (!e) return true;
        const bool sourceChanged = e->size != size || e->mtime != mtime;
        if (!e->ok) return sourceChanged;
        return sourceChanged || e->converterVersion != version;
    }

    std::string ProjectKey(std::string_view outputPath, std::string_view outputFile) {
        return StripMeshes(Lower(std::string(outputPath) + "\\" + std::string(outputFile)));
    }

    std::string ProjectKeyForMesh(std::string_view normalizedMesh) {
        std::string s(normalizedMesh);
        if (s.ends_with(".nif")) s.resize(s.size() - 4);
        if (s.ends_with("_0") || s.ends_with("_1")) s.resize(s.size() - 2);
        return s;
    }

    bool IsZeroedBuild(const std::vector<ubeconv::Vector3>& built, const std::vector<ubeconv::Vector3>& base, float tol) {
        if (built.size() != base.size()) return false;
        for (std::size_t i = 0; i < built.size(); ++i) {
            if (built[i].DistanceTo(base[i]) > tol) return false;
        }
        return true;
    }
}
```

Falls `Vector3::DistanceTo` in nifly anders heißt: `(built[i] - base[i]).length()` (gleiche Regel wie Plan 1, Task 6).

In `CMakeLists.txt`: `target_sources(ubeconv PRIVATE plugin/Logic.cpp)` und `target_include_directories(ubeconv PUBLIC plugin)`. Die Logik lebt damit in der Bibliothek, die Tests und Plugin ohnehin linken. `tests/test_logic.cpp` kommt zu `ubeconv-tests`.

- [ ] **Step 5: Bauen und testen**

Run: `cmd //c build.bat`
Expected: sieben neue Tests `PASS`, `BUILD_OK`.

- [ ] **Step 6: Commit** (Privacy-Check, Message `feat(plugin): game-independent rules for races, redirects, slots and manifest`)

---

### Task 4: RaceMap und RecordPatch (nach dem Laden der Daten)

**Files:**
- Create: `plugin/Records.h`, `plugin/Records.cpp`
- Modify: `plugin/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `Logic::UbeRaceEditorId`.
- Produces (`namespace UBEComp::Records`):
  - `bool Init()`: nach `kDataLoaded`. `false`, falls UBE fehlt; dann ist das Plugin aus.
  - `RE::TESRace* UbeFor(RE::TESRace* vanilla)`: nullptr, falls nicht unterstützt
  - `RE::TESObjectARMO* UbeSkin()`
  - `bool Enabled()`

- [ ] **Step 1: `plugin/Records.h`**

```cpp
#pragma once

namespace UBEComp::Records {
    bool Init();
    bool Enabled();
    RE::TESRace* UbeFor(RE::TESRace* vanilla);
    RE::TESObjectARMO* UbeSkin();
}
```

- [ ] **Step 2: `plugin/Records.cpp`**

```cpp
#include "Records.h"

#include "Logic.h"

#include <unordered_map>

namespace UBEComp::Records {

    namespace {
        constexpr std::string_view kUbePlugin = "UBE_AllRace.esp";
        constexpr RE::FormID kUbeSkinLocal = 0x0144E7;  // 00UBE_SkinNaked

        bool g_enabled = false;
        RE::TESObjectARMO* g_skin = nullptr;
        std::unordered_map<RE::TESRace*, RE::TESRace*> g_map;  // vanilla -> UBE

        bool FromUbePlugin(const RE::TESForm* f) {
            const auto* file = f ? f->GetFile(0) : nullptr;
            return file && file->GetFilename() == kUbePlugin;
        }

        // UBE head parts list only UBE races as valid; add the mapped vanilla races.
        void PatchHeadParts() {
            std::size_t added = 0;
            for (auto* hp : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                if (!FromUbePlugin(hp) || !hp->validRaces) continue;
                for (const auto& [vanilla, ube] : g_map) {
                    if (hp->validRaces->HasForm(ube) && !hp->validRaces->HasForm(vanilla)) {
                        hp->validRaces->AddForm(vanilla);
                        ++added;
                    }
                }
            }
            logger::info("Records: {} head part race entries added", added);
        }

        // The UBE skin's addons are valid for UBE races only; allow the mapped vanilla races.
        void PatchSkinAddons() {
            for (auto* aa : g_skin->armorAddons) {
                for (const auto& [vanilla, ube] : g_map) {
                    const bool hasUbe = aa->race == ube ||
                                        std::find(aa->additionalRaces.begin(), aa->additionalRaces.end(), ube) != aa->additionalRaces.end();
                    const bool hasVanilla = std::find(aa->additionalRaces.begin(), aa->additionalRaces.end(), vanilla) !=
                                            aa->additionalRaces.end();
                    if (hasUbe && !hasVanilla) aa->additionalRaces.push_back(vanilla);
                }
            }
        }
    }  // namespace

    bool Init() {
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh->LookupModByName(kUbePlugin)) {
            logger::error("Records: {} not loaded, UBEComp disabled", kUbePlugin);
            return false;
        }
        g_skin = dh->LookupForm<RE::TESObjectARMO>(kUbeSkinLocal, kUbePlugin);
        if (!g_skin) {
            logger::error("Records: 00UBE_SkinNaked not found, UBEComp disabled");
            return false;
        }
        std::unordered_map<std::string, RE::TESRace*> byEdid;
        for (auto* race : dh->GetFormArray<RE::TESRace>()) {
            if (const char* edid = race->GetFormEditorID(); edid && *edid) byEdid.emplace(edid, race);
        }
        for (const auto& [edid, race] : byEdid) {
            const auto ubeEdid = Logic::UbeRaceEditorId(edid);
            if (!ubeEdid) continue;
            if (const auto it = byEdid.find(*ubeEdid); it != byEdid.end()) g_map.emplace(race, it->second);
        }
        if (g_map.empty()) {
            logger::error("Records: no UBE races found, UBEComp disabled");
            return false;
        }
        logger::info("Records: {} vanilla races mapped to UBE", g_map.size());
        PatchHeadParts();
        PatchSkinAddons();
        g_enabled = true;
        return true;
    }

    bool Enabled() { return g_enabled; }

    RE::TESRace* UbeFor(RE::TESRace* vanilla) {
        const auto it = g_map.find(vanilla);
        return it != g_map.end() ? it->second : nullptr;
    }

    RE::TESObjectARMO* UbeSkin() { return g_skin; }
}
```

Bei `kDataLoaded` in `plugin/main.cpp` `UBEComp::Records::Init()` aufrufen und das Ergebnis protokollieren. `plugin/Records.cpp`/`.h` in die `SOURCES` von `UBEComp` eintragen.

Abweichende CommonLib-Membernamen (`validRaces`, `additionalRaces`, `race`, `GetFilename`) in den Headern unter `extern/CommonLibSSE-NG/include/RE/` nachschlagen (`BGSHeadPart.h`, `TESObjectARMA.h`, `TESFile.h`) und die vorhandenen verwenden.

- [ ] **Step 3: Bauen und im Spiel prüfen lassen**

Run: `cmd //c build.bat`
Expected: `BUILD_OK`.

Nutzer startet das Spiel mit UBE. Erwartet im Log:
- `Records: 16 vanilla races mapped to UBE`
- `… head part race entries added` mit einer Zahl > 0

Ohne UBE (Plugin deaktiviert) erwartet: `UBE_AllRace.esp not loaded, UBEComp disabled`, und kein Absturz.

- [ ] **Step 4: Commit** (Privacy-Check, Message `feat(plugin): map vanilla races to UBE races and open UBE records to them`)

---

### Task 5: BodySwap, Papyrus-API, ESP und RaceMenu-Slider

**Files:**
- Create: `plugin/BodySwap.h`, `plugin/BodySwap.cpp`, `papyrus/UBEComp.psc`, `papyrus/UBEComp_RaceMenu.psc`, `tools/make_esp.py`, `data/meshes/actors/character/facegenmorphs/UBEComp.esp/races.ini`
- Modify: `plugin/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `State`, `Records`, Engine-Notizen §5 und §6.
- Produces:
  - `namespace UBEComp::BodySwap { bool Apply(bool on); void ReapplySkin(); }`
  - Papyrus: `Bool Function SetUBE(Bool abOn) global native`, `Bool Function IsUBE() global native`, `Bool Function IsSupported() global native` im Script `UBEComp`.

- [ ] **Step 1: `papyrus/UBEComp.psc`**

```papyrus
Scriptname UBEComp Hidden

; Switches the player between the vanilla and the UBE body. Returns false if the
; current race has no UBE counterpart or UBEComp is disabled.
Bool Function SetUBE(Bool abOn) global native
Bool Function IsUBE() global native
Bool Function IsSupported() global native
```

- [ ] **Step 2: `papyrus/UBEComp_RaceMenu.psc`**

Die exakten Signaturen von `RaceMenuBase` stehen in Engine-Notizen §5. Das Gerüst unten nutzt die dort zu bestätigenden Namen `OnSliderRequest`, `OnSliderChanged`, `AddSliderEx` und `CATEGORY_BODY`. Weichen die Namen ab, werden die aus §5 übernommen. Die Logik bleibt: ein Slider 0/1, ein Callback-Name, beim Ändern `SetUBE` aufrufen.

```papyrus
Scriptname UBEComp_RaceMenu extends RaceMenuBase

String Property CALLBACK = "UBEComp_UBEBody" AutoReadOnly

Event OnSliderRequest(Actor player, ActorBase playerBase, Race actorRace, Bool isFemale)
	If UBEComp.IsSupported()
		Float value = 0.0
		If UBEComp.IsUBE()
			value = 1.0
		EndIf
		AddSliderEx("UBE Body", CATEGORY_BODY, CALLBACK, 0.0, 1.0, 1.0, value)
	EndIf
EndEvent

Event OnSliderChanged(String callback, Float value)
	If callback == CALLBACK
		UBEComp.SetUBE(value >= 0.5)
	EndIf
EndEvent
```

- [ ] **Step 3: ESP-Generator `tools/make_esp.py`**

Erzeugt `UBEComp.esp`:
- TES4-Header mit ESL-Flag `0x200`, Master `Skyrim.esm`
- eine Quest `UBEComp_RaceMenuQuest`, Flag „Start Game Enabled“, mit angehängtem Script `UBEComp_RaceMenu` ohne Properties

Die Prüfung erfolgt mit dem Parser `esp.py` aus dem Brainstorming, die Logik steht unten im Testblock.

```python
"""Writes UBEComp.esp: one start-game-enabled quest carrying the UBEComp_RaceMenu script.

Record layout per UESP (Skyrim mod file format: TES4, GRUP, QUST, VMAD).
"""
import struct
import sys

FORM_VERSION = 44


def sub(tag: bytes, data: bytes) -> bytes:
    return tag + struct.pack("<H", len(data)) + data


def zstr(s: str) -> bytes:
    return s.encode("ascii") + b"\0"


def record(tag: bytes, flags: int, form_id: int, data: bytes) -> bytes:
    return tag + struct.pack("<IIIIHH", len(data), flags, form_id, 0, FORM_VERSION, 0) + data


def group(label: bytes, records: bytes) -> bytes:
    return b"GRUP" + struct.pack("<I4sIIHH", 24 + len(records), label, 0, 0, FORM_VERSION, 0) + records


def vmad(script: str) -> bytes:
    name = script.encode("ascii")
    # version 5, object format 2, one script, no properties
    return struct.pack("<hhH", 5, 2, 1) + struct.pack("<H", len(name)) + name + struct.pack("<BH", 0, 0)


def build() -> bytes:
    hedr = struct.pack("<fII", 1.71, 1, 0x801)  # version, number of records, next object id
    tes4 = record(b"TES4", 0x200, 0, sub(b"HEDR", hedr) + sub(b"CNAM", zstr("dstNr"))
                  + sub(b"MAST", zstr("Skyrim.esm")) + sub(b"DATA", struct.pack("<Q", 0)))
    # DNAM: flags (0x0001 start game enabled, 0x0010 run once off), priority, unknown, quest type
    dnam = struct.pack("<HBBIi", 0x0001, 0, 0, 0, 0)
    qust = record(b"QUST", 0, 0x800, sub(b"EDID", zstr("UBEComp_RaceMenuQuest"))
                  + sub(b"VMAD", vmad("UBEComp_RaceMenu"))
                  + sub(b"FULL", zstr("UBEComp RaceMenu"))
                  + sub(b"DNAM", dnam)
                  + sub(b"NEXT", b""))
    return tes4 + group(b"QUST", qust)


if __name__ == "__main__":
    out = sys.argv[1] if len(sys.argv) > 1 else "UBEComp.esp"
    with open(out, "wb") as f:
        f.write(build())
    print("wrote", out)
```

Vor dem Commit gegen UESP prüfen: Feldreihenfolge von QUST (`EDID`, `VMAD`, `FULL`, `DNAM`, `NEXT`) und Layout von `DNAM` und `VMAD`. Danach mit dem Generator eine Datei schreiben, mit `esp.py` (Brainstorming-Scratchpad) bzw. einem gleichwertigen Leser zurücklesen und dem Nutzer vorschlagen, sie einmal in xEdit zu öffnen. Erwartet: keine Fehler, Quest mit Script `UBEComp_RaceMenu`.

- [ ] **Step 4: BodySwap implementieren**

Die engine-abhängigen Aufrufe aus Engine-Notizen §6 einsetzen: Skin setzen, Standard-Headparts der Rasse, Morph-Reset, 3D neu aufbauen. Feste Logik:

```cpp
#pragma once

namespace UBEComp::BodySwap {
    // Switches the player; false if unsupported race or plugin disabled. Main thread only.
    bool Apply(bool on);
    // After loading a save: put the UBE skin back if the flag is set (idempotent).
    void ReapplySkin();
    void RegisterPapyrus();
}
```

```cpp
#include "BodySwap.h"

#include "Records.h"
#include "State.h"

namespace UBEComp::BodySwap {

    namespace {
        // Engine notes §6: replace with the confirmed calls for default head parts of
        // `race` and sex, ChangeHeadPart, face morph reset and the 3D/face rebuild.
        void SwapHeadParts(RE::TESNPC* npc, RE::TESRace* race);
        void Rebuild3D(RE::PlayerCharacter* player);

        bool SetUBE(RE::StaticFunctionTag*, bool on) { return Apply(on); }
        bool IsUBE(RE::StaticFunctionTag*) { return State::IsUBE(); }
        bool IsSupported(RE::StaticFunctionTag*) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return Records::Enabled() && player && Records::UbeFor(player->GetRace());
        }
    }  // namespace

    bool Apply(bool on) {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* npc = player ? player->GetActorBase() : nullptr;
        if (!Records::Enabled() || !npc) return false;
        auto* race = player->GetRace();
        auto* ube = Records::UbeFor(race);
        if (on && !ube) {
            logger::info("BodySwap: race {} has no UBE counterpart", race ? race->GetFormEditorID() : "?");
            return false;
        }
        State::SetUBE(on);
        npc->skin = on ? Records::UbeSkin() : nullptr;  // nullptr: race default skin
        SwapHeadParts(npc, on ? ube : race);
        Rebuild3D(player);
        logger::info("BodySwap: UBE {}", on ? "on" : "off");
        return true;
    }

    void ReapplySkin() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* npc = player ? player->GetActorBase() : nullptr;
        if (!npc || !State::IsUBE() || !Records::Enabled()) return;
        if (!Records::UbeFor(player->GetRace())) return;  // beast form: RaceEvents handles it
        if (npc->skin != Records::UbeSkin()) {
            npc->skin = Records::UbeSkin();
            Rebuild3D(player);
        }
    }

    void RegisterPapyrus() {
        SKSE::GetPapyrusInterface()->Register([](RE::BSScript::IVirtualMachine* vm) {
            vm->RegisterFunction("SetUBE"sv, "UBEComp"sv, SetUBE);
            vm->RegisterFunction("IsUBE"sv, "UBEComp"sv, IsUBE);
            vm->RegisterFunction("IsSupported"sv, "UBEComp"sv, IsSupported);
            return true;
        });
    }
}
```

`SwapHeadParts` und `Rebuild3D` werden nach dem Gate in Task 1 mit dem Code aus §6 ausgefüllt, ebenso der RaceMenu-Refresh aus §5 (P3) am Ende von `Apply`. `RegisterPapyrus()` gehört in `SKSEPluginLoad`, `ReapplySkin()` in den Messaging-Listener bei `kPostLoadGame`.

- [ ] **Step 5: Papyrus kompilieren**

Den Compiler aus dem Creation Kit verwenden (`%SKYRIM%\Papyrus Compiler\PapyrusCompiler.exe`). Die Imports sind:
- `Data\Source\Scripts` (Vanilla)
- die RaceMenu-Quellen (`RaceMenuBase.psc`, aus der RaceMenu-Installation des Nutzers, Pfad laut §5)
- `papyrus/`

Das Flag-File ist `TESV_Papyrus_Flags.flg`. Die Ausgabe `UBEComp.pex` und `UBEComp_RaceMenu.pex` geht nach `build/scripts/`. Den exakten Aufruf in `build.bat` als eigenen Schritt aufnehmen. Fehlt RaceMenu bzw. sein Quellcode, bricht der Schritt mit klarer Meldung ab.

- [ ] **Step 6: `races.ini`**

Je nach Ergebnis §5/P4 (gilt für `data/meshes/actors/character/facegenmorphs/UBEComp.esp/races.ini`):
- Fremder Ordner funktioniert: pro unterstützter Rasse und Vampir-Variante eine Zeile `<Rasse> = ..\UBE_AllRace.esp\sliders\JohnWick.ini`.
- Funktioniert nicht: Den Nutzer fragen, ob die Slider-Datei von UBE mitgeliefert werden darf (UBE-Permissions). Erst nach seiner Antwort weitermachen.

- [ ] **Step 7: Test im Spiel (mit dem Nutzer)**

Paket nach Task 10 oder Deploy plus ESP in den Data-Ordner. Der Nutzer:
1. Startet ein neues Spiel bzw. öffnet `showracemenu` mit einer Nord.
2. Schiebt „UBE Body“ auf 1.

Erwartet:
- UBE-Körper und -Kopf sind sichtbar.
- Die UBE-Gesichts-Slider sind da.
- Im Log steht `BodySwap: UBE on`.
- Zurück auf 0 ergibt wieder Vanilla.
- Speichern, Laden: Der Zustand bleibt erhalten.
- P7: Falls „Racial Skin Variance – SPID“ installiert ist, einmal mit und einmal ohne dessen Option „Player Vanilla“ testen. Der UBE-Skin muss beim Spieler bleiben; sonst als bekannte Inkompatibilität in die README.

Ergebnis und Screenshots vom Nutzer in `docs/research/engine-notes.md` unter „In-game results“ festhalten.

- [ ] **Step 8: Commit** (Privacy-Check, Message `feat(plugin): RaceMenu toggle switching skin and head parts`)

---

### Task 6: ArmorSelect (nach Gate aus Task 1 ausformulieren)

**Files:**
- Create: `plugin/ArmorSelect.h`, `plugin/ArmorSelect.cpp`
- Modify: `plugin/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `Logic::NormalizeMeshPath`, `Logic::PickRedirect`, `Logic::EffectiveSlots`, `State::IsUBE`, `Records::UbeFor`, Engine-Notizen §1–§3.
- Produces: `namespace UBEComp::ArmorSelect { bool Install(); bool Installed(); void InvalidatePath(const std::string& normalized); void SetConvertCallback(std::function<void(const std::string& normalizedMesh, RE::TESObjectARMO*)>); }`

Fest vorgegebenes Verhalten (Spec A, Abschnitt ArmorSelect):
1. Nur wenn der Actor der Spieler ist und `State::IsUBE()` gilt, sonst immer Originalverhalten.
2. **Stufe 1:** Bei der AA-Auswahl wird `Records::UbeFor(race)` statt `race` eingesetzt (Hook laut §1).
3. **Stufe 2–3:** Für den Mesh-Pfad des gewählten AA (3rd und 1st Person) wählt `PickRedirect` den Pfad. `exists` prüft lose Dateien und BSAs (§2) und cacht pro normalisiertem Pfad in einer `std::unordered_map<std::string, bool>` hinter einem `std::shared_mutex`, denn Modelle laden auch außerhalb des Haupt-Threads. `InvalidatePath` löscht einen Eintrag, wenn B eine Datei erzeugt hat.
4. **Stufe 4:** Original-Pfad. Einmal pro Pfad eine Zeile in `UBEComp_Unconverted.txt` (`Plugin\tFormID\tName\tMesh`) und der Aufruf des Convert-Callbacks (Task 9).
5. Slot 53: nur wenn §3/P1 „Slot-32-Teil blendet UBE-Torso nicht aus“ ergibt. Dann `Logic::EffectiveSlots(mask, true)` an der Stelle aus §3.
6. Scheitert die Installation eines Hooks: Log-Eintrag und `Install()` gibt `false` zurück. `BodySwap::Apply(true)` verweigert dann (Spec A: ohne ArmorSelect bleibt der Toggle gesperrt). Dazu bekommt `ArmorSelect` ein `bool Installed()`, und in `BodySwap::Apply` kommt direkt nach der Prüfung `on && !ube` die Zeile `if (on && !ArmorSelect::Installed()) { logger::error("BodySwap: armor hooks missing, UBE refused"); return false; }`. `IsSupported` prüft dasselbe, damit der Slider gar nicht erscheint.

- [ ] **Step 1: Nach dem Gate:** Code mit den Hook-Adressen aus §1–§3 schreiben (MinHook-Muster wie `isekai-hero-skyrim/src/CraftHooks.cpp`: `MH_Initialize`, `MH_CreateHook` auf `REL::RelocationID(...).address()`, `MH_EnableHook`, bei Fehler `MH_Uninitialize` und `false`).
- [ ] **Step 2:** Bauen, Test im Spiel mit dem Nutzer: Rüstung mit Conversion-ESP, Rüstung nur mit `!UBE`-NIF, Rüstung ohne Conversion (Eintrag in `UBEComp_Unconverted.txt`), NPC mit derselben Rüstung (unverändert).
- [ ] **Step 3: Commit** (Privacy-Check, Message `feat(plugin): four-stage armor mesh selection for the UBE player`)

---

### Task 7: TintSwap (nach Gate aus Task 1 ausformulieren)

**Files:**
- Create: `plugin/TintSwap.h`, `plugin/TintSwap.cpp`
- Modify: `plugin/main.cpp`, `plugin/BodySwap.cpp`

**Interfaces:**
- Consumes: Engine-Notizen §4 und §5, `Records::UbeFor`, `State::IsUBE`.
- Produces: `namespace UBEComp::TintSwap { void Install(); void RebuildPlayerLayers(bool ube); }`

Fest vorgegebenes Verhalten (Spec A, Abschnitt TintSwap):
1. Ein `RE::BSTEventSink<RE::MenuOpenCloseEvent>` auf `RE::RaceSexMenu::MENU_NAME`. Beim Öffnen im UBE-Modus wird der Tint-Listen-Zeiger der Spieler-Rasse für das Geschlecht des Spielers gegen den der UBE-Rasse getauscht, beim Schließen zurückgetauscht. Ein Flag verhindert doppeltes Tauschen. Das Zurücktauschen geschieht auch dann, wenn das Menü auf anderem Weg endet (beim nächsten Öffnen/Laden prüfen, `kPreLoadGame` und `kNewGame` setzen zurück).
2. `RebuildPlayerLayers(ube)`, aufgerufen von `BodySwap::Apply`: Die Tint-Layer des Spielers werden aus der Liste der Zielrasse neu aufgebaut. Der Hautton-Layer (Typ Skin Tone) behält Farbe und Deckkraft, alle anderen starten leer. Danach wird die Gesichts-Textur neu erzeugt (§4).
3. P2: Speichert der Spielstand Rassen-Indizes (§4), läuft derselbe Tausch kurz während des Ladens, bevor die Gesichts-Textur entsteht.

- [ ] **Step 1: Nach dem Gate:** Code mit Membernamen und Aufrufen aus §4 schreiben.
- [ ] **Step 2:** Test im Spiel mit dem Nutzer: UBE an, Warpaint wählen, speichern, neu laden. Das Warpaint sitzt richtig, NPCs derselben Rasse sind unverändert.
- [ ] **Step 3: Commit** (Privacy-Check, Message `feat(plugin): swap race tint masks for the UBE player`)

---

### Task 8: Rassenwechsel (Vampir, Werwolf, RaceMenu)

**Files:**
- Create: `plugin/RaceEvents.h`, `plugin/RaceEvents.cpp`
- Modify: `plugin/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `State`, `Records`, `BodySwap` (inklusive `SwapHeadParts` aus Task 5).
- Produces: `namespace UBEComp::RaceEvents { void Install(); }`

- [ ] **Step 1: Implementieren**

```cpp
#pragma once

namespace UBEComp::RaceEvents {
    void Install();  // after kDataLoaded
}
```

```cpp
#include "RaceEvents.h"

#include "BodySwap.h"
#include "Records.h"
#include "State.h"

namespace UBEComp::RaceEvents {

    namespace {
        class Sink final : public RE::BSTEventSink<RE::TESSwitchRaceCompleteEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESSwitchRaceCompleteEvent* e,
                                                  RE::BSTEventSource<RE::TESSwitchRaceCompleteEvent>*) override {
                try {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!e || !player || e->subject.get() != player || !State::IsUBE()) return RE::BSEventNotifyControl::kContinue;
                    auto* npc = player->GetActorBase();
                    auto* race = player->GetRace();
                    const bool menuOpen = RE::UI::GetSingleton()->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
                    if (Records::UbeFor(race)) {
                        // e.g. Nord -> Nord vampire: UBE again, with the UBE parts of the new race
                        npc->skin = Records::UbeSkin();
                        BodySwap::Apply(true);
                    } else if (menuOpen) {
                        // chose an unsupported race in RaceMenu: switch off for good
                        BodySwap::Apply(false);
                    } else {
                        // werewolf / vampire lord: keep the flag, give the beast its own skin
                        npc->skin = nullptr;
                        logger::info("RaceEvents: beast form {}, UBE skin suspended", race ? race->GetFormEditorID() : "?");
                    }
                } catch (const std::exception& ex) {
                    logger::error("RaceEvents: {}", ex.what());
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }  // namespace

    void Install() {
        static Sink sink;
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESSwitchRaceCompleteEvent>(&sink);
    }
}
```

`Apply(true)` setzt die Headparts der neuen Rasse und baut das 3D neu auf. Bei einer Vampir-Rasse liefert `UbeFor` die passende UBE-Vampir-Rasse, deren Standard-Headparts die UBE-Vampiraugen enthalten.

`RaceEvents::Install()` bei `kDataLoaded` aufrufen, wenn `Records::Init()` erfolgreich war.

- [ ] **Step 2:** Bauen, Test im Spiel mit dem Nutzer, je per Konsole (`player.setrace`):
  1. Nord → `NordRaceVampire` → Nord: UBE bleibt.
  2. Werwolf-Verwandlung hin und zurück: Bestie ohne UBE-Körper, danach wieder UBE.
  3. In RaceMenu auf Khajiit wechseln: Flag aus, Vanilla.
- [ ] **Step 3: Commit** (Privacy-Check, Message `feat(plugin): keep the UBE body consistent across race changes`)

---

### Task 9: Anbindung B (AutoConvert)

**Files:**
- Create: `plugin/AutoConvert.h`, `plugin/AutoConvert.cpp`
- Modify: `plugin/main.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `ubeconv::LoadAssets`, `ubeconv::Convert`, `ubeconv::ReadOsp`, `Logic::*` (Manifest, ProjectKey, IsZeroedBuild), `ArmorSelect::InvalidatePath`, `ArmorSelect::SetConvertCallback`.
- Produces: `namespace UBEComp::AutoConvert { void Install(); void Request(const std::string& normalizedMesh); }` sowie die Konstante `kConverterVersion = 1`. Sie wird erhöht, wenn sich Rechnung oder Format ändern.

Fest vorgegebenes Verhalten (Spec B):
1. **Datenwurzel:** `std::filesystem::current_path() / "Data"`. Unter MO2 sieht der Prozess über USVFS die virtuelle Data-Ansicht, ebenso `CalienteTools\BodySlide` darin. Die BodySlide-Wurzel ist `Data\CalienteTools\BodySlide`.
2. **Start bei `kDataLoaded`** in einem Hintergrund-Thread:
   - `LoadAssets({bodySlideRoot})`. Bei einer Ausnahme ist B aus, mit Log-Eintrag und **einmal** `RE::DebugNotification("UBEComp: UBE conversion references missing - auto conversion off")`.
   - ProjectIndex: alle `SliderSets\*.osp` lesen und `Logic::ProjectKey(set.outputPath, set.outputFile)` → (osp, set) abbilden.
   - Manifest `Data\meshes\!UBEGen\UBEComp.manifest` lesen.
   - Zeroed-Check: `meshes\!UBE\Body\femalebody_tangent_0.nif` und `_1.nif` gegen `assets->torso.base` mit `Logic::IsZeroedBuild(…, 0.05f)` vergleichen. Weichen sie ab, Warnung ins Log und einmal `DebugNotification` mit dem Hinweis auf Zeroed Sliders + Morphs.
3. **Request(mesh):** Ein Auftrag pro Schlüssel (`std::unordered_set` + `std::mutex` + `std::condition_variable`). Ein Worker-Thread mit `THREAD_PRIORITY_BELOW_NORMAL`. Der Worker fängt jede Ausnahme ab und markiert das Ergebnis im Manifest als `failed`.
4. **Ablauf pro Auftrag:**
   - Quelle über `ProjectKeyForMesh` → Projekt-Quell-NIF (`ShapeData\<DataFolder>\<SourceFile>`), sonst `Data\meshes\<mesh>`.
   - 3BA-Beleg (Spec B): Das Projekt hat Slider-Namen aus `k3baSliders` (Engine-Notizen §9, als `constexpr`-Array in `AutoConvert.cpp`), oder `ClassifyShape` findet in der Quelle eine `Torso`-Shape. Ohne Beleg Manifest `failed`, Log „body unknown“.
   - Kopf-Teile: ARMO-Slots 30, 31, 41, 42, 43 nach der Entscheidung zu B2 in `docs/measurements/baseline.md` überspringen oder konvertieren.
   - `NeedsConversion` mit Größe und Änderungszeit der Quelle. Falls nötig: `Convert` in temporäre Dateien `*.tmp`, dann `std::filesystem::rename`. Hat der angefragte Pfad eine Gewichtsvariante, entstehen `meshes\!UBEGen\<mesh ohne _0/_1>_0.nif` und `_1.nif` (identischer Inhalt, Spec B); sonst (z. B. Ringe, Piercings) genau eine Datei `meshes\!UBEGen\<mesh>`. `.tri` daneben. `bodyTriPath` laut §8.
   - Manifest-Eintrag `ok` schreiben, ebenfalls über temporäre Datei plus `rename`.
   - Danach `ArmorSelect::InvalidatePath` für `_0` und `_1` und über `SKSE::GetTaskInterface()->AddTask(...)` im Haupt-Thread das 3D des Spielers neu aufbauen (gleicher Aufruf wie in `BodySwap::Rebuild3D`).

- [ ] **Step 1: Implementieren** nach den Regeln oben. Datei-Ein- und -Ausgabe im Worker, nie im Haupt-Thread.
- [ ] **Step 2:** Bauen, `ctest` grün.
- [ ] **Step 3: Test im Spiel mit dem Nutzer** (Spec B, manuelle Tests 1–6): ein unkonvertiertes 3BA-Outfit (der Nutzer wählt eines aus seiner Liste), Morph-Folgen mit OBody, Neustart aus dem Cache, Handarbeit schlägt Erzeugtes, Handschuhe, Stiefel und freizügiges Outfit, Warnung bei Preset-Build. Dazu B6: ein 3BA-Piercing.
- [ ] **Step 4: Commit** (Privacy-Check, Message `feat(plugin): convert missing UBE armor in the background on first equip`)

---

### Task 10: Paket, Binär-Privacy-Check, Doku

**Files:**
- Create: `package.ps1`, `tools/privacy-check-dist.sh`, `README.md`, `docs/TESTING.md`

**Interfaces:**
- Produces: `dist\UBEComp-<version>.7z` mit `SKSE\Plugins\UBEComp.dll`, `UBEComp.esp`, `Scripts\UBEComp.pex`, `Scripts\UBEComp_RaceMenu.pex`, `Scripts\Source\*.psc`, `meshes\actors\character\facegenmorphs\UBEComp.esp\races.ini`, `LICENSE`, `README.md`.

- [ ] **Step 1: `tools/privacy-check-dist.sh`**

```sh
#!/bin/sh
# Prints CLEAN only if no file in the staged package directory contains the author's real name
# (text or binary, any case). Fail closed.
dir="$1"
[ -d "$dir" ] || { echo "REFUSED: no package dir"; exit 1; }
name="$(powershell -NoProfile -c "[Environment]::GetEnvironmentVariable('JADEGATE_REAL_NAME','User')" | tr -d '\r')"
[ -n "$name" ] || { echo "REFUSED: JADEGATE_REAL_NAME is not set"; exit 1; }
pat="$(printf '%s' "$name" | tr -s ' ' '|')"
grep -r -a -i -l -E "$pat" "$dir"; rc=$?
[ "$rc" -eq 1 ] || { echo "REFUSED: name found in package (rc=$rc)"; exit 1; }
# UTF-16 strings in the DLL (resources, wide literals)
for f in $(find "$dir" -name '*.dll'); do
  for w in $(printf '%s' "$name"); do
    wide="$(printf '%s' "$w" | sed 's/./&\\x00/g')"
    LC_ALL=C grep -a -i -q -P "$wide" "$f"; rc=$?
    [ "$rc" -eq 1 ] || { echo "REFUSED: wide string in $f (rc=$rc)"; exit 1; }
  done
done
echo CLEAN
```

Negativkontrolle wie in Plan 1, Task 1, Step 2: eine Datei mit dem Namen ins Staging legen, `REFUSED` erwarten, Datei entfernen.

- [ ] **Step 2: `package.ps1`**

Staging-Ordner `build\stage` neu anlegen und die Dateien aus „Produces“ hineinkopieren (ohne `.pdb`). Dann `bash tools/privacy-check-dist.sh build/stage` ausführen und **nur bei exakt `CLEAN`** mit `7z a dist\UBEComp-<version>.7z .\build\stage\*` packen. Die Version wird aus `CMakeLists.txt` gelesen und nie selbst erhöht.

- [ ] **Step 3: `README.md`** (Englisch)
  - Zweck
  - Voraussetzungen: UBE 2.0, UBE Conversion references, RaceMenu (die UBE-skee64.dll), SKSE, Address Library
  - Hinweis „UBE-Body mit Zeroed Sliders + Morphs bauen“
  - Benutzung: Slider „UBE Body“
  - Cache `meshes\!UBEGen`: Lage unter MO2 (Overwrite) bzw. Vortex, löschen
  - Deinstallation: vorher den Slider auf 0
  - Bekannte Grenzen: nur Spieler, nur CBBE-Familie, Kopf-Teile laut Basislinie, keine CBBE-Hauttexturen
  - Lizenz GPL-3

- [ ] **Step 4: `docs/TESTING.md`:** die manuellen Tests aus Spec A und Spec B als Checkliste mit Ergebnis-Spalte.

- [ ] **Step 5:** Paket bauen und dem Nutzer zur Installation in MO2 übergeben. Gemeinsam `docs/TESTING.md` durchgehen und die Ergebnisse eintragen.

- [ ] **Step 6: Commit und Push** (Privacy-Check, Message `build: package script with binary privacy gate, README and test checklist`)

# Plan 2: SKSE-Plugin UBEComp (Spec A + Anbindung B)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Das SKSE-Plugin `UBEComp.dll`. Es macht UBE zu einer Body-Option der Vanilla-Rasse (Toggle in RaceMenu, Skin-, Headpart- und Tint-Tausch, Rüstungs-Weiche über vier Stufen) und konvertiert fehlende Rüstungen im Hintergrund mit `ubeconv` aus Plan 1.

**Architecture:** CommonLibSSE-NG (Fork alandtse, v7.5.4) als Submodul. Hooks sind ausschließlich Call-Site-Thunks über den SKSE-Trampolin (`SKSE::GetTrampoline().write_call<5>`), keine Detours am Funktionsanfang (Engine-Notizen §1: RCS und SKEE patchen dort). Das Build-Muster stammt aus dem bestehenden Projekt des Nutzers `%USERPROFILE%\Documents\GitHub\isekai-hero-skyrim` (nur lesen). Die Spiel-Logik ist in reine, ohne Spiel testbare Funktionen (`plugin/Logic.*`) und dünne Engine-Schichten getrennt.

**Tech Stack:** wie Plan 1, zusätzlich CommonLibSSE-NG, spdlog (über CommonLib), SimpleIni, Papyrus-Compiler aus dem Creation Kit, Python 3 (ESP-Generator, BSA-Extraktor).

**Voraussetzung:** Plan 1 ist abgeschlossen. Insbesondere stehen in `docs/measurements/baseline.md` die Entscheidungen zu B1, B2 und B7.

**Specs:** `docs/superpowers/specs/2026-10-05-ube-comp-design.md` (A), `docs/superpowers/specs/2026-10-06-ube-comp-autoconvert-design.md` (B).

## Global Constraints

- Alle Global Constraints aus Plan 1 gelten (GPL-3, Englisch für Persistentes, `dstNr`-Identität, Privacy-Check vor jedem Commit und Push, keine Testdaten im Repo).
- Zielversion: Skyrim **1.6.1170** (Testsystem des Nutzers: MO2-Liste NYA) und 1.7.104 über Address Library. Keine festen Adressen, nur `REL::RelocationID`/`REL::VariantID`.
- **Jeder Call-Site-Hook prüft zur Laufzeit, dass an der Stelle ein `0xE8` steht, bevor er schreibt.** Sonst gibt es einen Log-Eintrag, und das Feature bleibt aus. Die Stellen sind nur auf 1.7.104 statisch geprüft, denn 1.6.1170 ist auf der Platte verschlüsselt (Engine-Notizen §1).
- Engine-Fakten (IDs, Offsets, Membernamen) stehen in `docs/research/engine-notes.md`. Weicht ein CommonLib-Name ab, wird er in `extern/CommonLibSSE-NG/include/RE/` nachgeschlagen und im Report festgehalten.
- Fremder Quellcode (RaceSwapper, DAV, RCS, SKEE) wird gelesen, nie kopiert. Die Lizenz von RaceSwapper ist ungeprüft.
- **Tests im Spiel werden in diesem Durchgang nicht ausgeführt.** Der Nutzer kann gerade nicht testen. Jeder Schritt „Test im Spiel“ bzw. „im Spiel prüfen lassen“ wird stattdessen als Checkliste in `docs/TESTING.md` übernommen (Task 10). Ein Task gilt als fertig, wenn `BUILD_OK` erreicht ist, die Tests grün sind und die Review besteht.
- Einstellungen liegen in `SKSE\Plugins\UBEComp.ini` (Task 2).
- Das Deploy-Ziel kommt aus der Umgebungsvariable `UBECOMP_DEPLOY` (MO2-Mod-Ordner). Sie wird in der ungetrackten `build.local.bat` gesetzt. Ohne sie wird nur gebaut und getestet, nicht deployt.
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
| `plugin/State.h`, `plugin/State.cpp` | Flag „Spieler ist UBE“, Co-Save und Einstellungen aus `UBEComp.ini` |
| `plugin/Hook.h` | `WriteCallChecked`: Call-Site-Thunk mit `0xE8`-Prüfung (Task 6, auch von Task 7 genutzt) |
| `data/SKSE/Plugins/UBEComp.ini` | Standard-Einstellungen |
| `build.local.bat` | ungetrackt (`.gitignore`), setzt `UBECOMP_DEPLOY` |
| `tools/extract_bsa.py` | zieht `RaceMenuBase.psc` für den Papyrus-Compiler aus `RaceMenu.bsa` (nur Build-Hilfe, nichts davon geht ins Repo oder Paket) |
| `plugin/Records.h`, `plugin/Records.cpp` | RaceMap und RecordPatch nach dem Laden der Daten |
| `plugin/BodySwap.h`, `plugin/BodySwap.cpp` | Skin- und Headpart-Tausch, 3D neu aufbauen, Papyrus-API |
| `plugin/ArmorSelect.h`, `plugin/ArmorSelect.cpp` | Call-Site-Hooks für AA-Auswahl (inkl. DAV-Fall), Pfad-Umleitung über eigene Modelle, Slot 53, Unconverted-Log |
| `plugin/TintSwap.h`, `plugin/TintSwap.cpp` | FaceRelatedData des Spielers auf die UBE-Rasse umleiten, Tint-Layer neu aufbauen, Gesicht neu erzeugen |
| `plugin/RaceEvents.h`, `plugin/RaceEvents.cpp` | Reaktion auf Rassenwechsel |
| `plugin/AutoConvert.h`, `plugin/AutoConvert.cpp` | ProjectIndex, Manifest-Datei, ConvertQueue, 3D-Refresh |
| `tests/test_logic.cpp` | Tests für `plugin/Logic.cpp` (laufen in `ubeconv-tests`) |
| `papyrus/UBEComp.psc`, `papyrus/UBEComp_RaceMenu.psc` | native API, RaceMenu-Slider |
| `tools/make_esp.py` | erzeugt `UBEComp.esp` (Quest + Script, ESL-Flag) |
| `data/meshes/actors/character/facegenmorphs/UBEComp.esp/races.ini` | Gesichts-Slider für Vanilla-Rassen, verweist auf UBEs `JohnWick.ini` (P4 gelöst) |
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

- [x] **Step 1: Fragen beantworten und in `docs/research/engine-notes.md` festhalten**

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

- [x] **Step 2: Gate. Dem Nutzer die Antworten zusammenfassen und Plan 2 überarbeiten**

Erledigt am 2026-10-07. Die Entscheidungen des Nutzers am Gate:
- **3BA-Beleg (B4):** Teile ohne Beleg werden trotzdem als 3BA konvertiert. Ein INI-Schalter (`bConvertUnknown`) stellt das ab. Jede Konvertierung ohne Beleg steht im Log.
- **TintSwap:** wird jetzt nach dem RaceSwapper-Muster gebaut (Umleitung der FaceRelatedData), auf Verdacht und vor den Tests P2/P3.
- **Testsystem:** NYA über MO2, Skyrim 1.6.1170. Das Deploy geht in einen eigenen MO2-Mod-Ordner.

Offene Prüfpunkte, die einen Test im Spiel brauchen, sind P1, P2, P3, P-A1, P-A2, P-A6, P7 und B6. Sie gehen gesammelt in `docs/TESTING.md` (Task 10). Sie blockieren das Bauen nicht.

- [x] **Step 3: Commit** (Privacy-Check, Message `docs: engine research notes for the SKSE plugin`)

---

### Task 2: Plugin-Gerüst, Logger, Co-Save-State

**Files:**
- Submodule: `extern/CommonLibSSE-NG`
- Create: `plugin/PCH.h`, `plugin/main.cpp`, `plugin/State.h`, `plugin/State.cpp`
- Create: `data/SKSE/Plugins/UBEComp.ini`
- Modify: `CMakeLists.txt`, `vcpkg.json`, `build.bat` (`build.local.bat` steht schon in `.gitignore`)

**Interfaces:**
- Produces: Target `UBEComp` (DLL). `namespace UBEComp::State { bool IsUBE(); void SetUBE(bool); void Install(); struct Settings; const Settings& GetSettings(); void LoadSettings(); }`. Co-Save-ID `'UBEC'`, Record `'STAT'` Version 1 mit einem Byte. `Settings { bool slot53Rule = false; bool autoConvert = true; bool convertUnknown = true; }`.

- [ ] **Step 1: Submodul und Abhängigkeiten**

```bash
cd /h/UBE-Comp
git submodule add -b ng https://github.com/alandtse/CommonLibSSE-NG.git extern/CommonLibSSE-NG
git -C extern/CommonLibSSE-NG checkout v7.5.4
```

`vcpkg.json`, `dependencies` ersetzen durch:

```json
["nanoflann", "tinyxml2", "spdlog", "fmt", "directxtk", "directxmath", "rapidcsv", "simpleini", "xbyak"]
```

Die Liste übernimmt die CommonLib-relevanten Pakete aus `isekai-hero-skyrim/vcpkg.json`, ohne MinHook. Meldet CMake beim Configure ein fehlendes Paket, ergänzt man genau dieses.

- [ ] **Step 2: `CMakeLists.txt` erweitern** (nach den ubeconv-Targets)

```cmake
# CommonLibSSE-NG from source (alandtse fork): the vcpkg port cannot run Skyrim 1.7.
set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(SKSE_SUPPORT_XBYAK OFF CACHE BOOL "" FORCE)
add_subdirectory(extern/CommonLibSSE-NG)
get_target_property(COMMONLIB_SRC_DIR CommonLibSSE SOURCE_DIR)
include(${COMMONLIB_SRC_DIR}/cmake/CommonLibSSE.cmake)
find_path(SIMPLEINI_INCLUDE_DIRS "SimpleIni.h" REQUIRED)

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
target_link_libraries(UBEComp PRIVATE ubeconv)
target_include_directories(UBEComp PRIVATE plugin ${SIMPLEINI_INCLUDE_DIRS})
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

    // Data\SKSE\Plugins\UBEComp.ini, read once at plugin load.
    struct Settings {
        bool slot53Rule = false;     // [General] bSlot53Rule: body armor also hides slot 53 (fallback for P1)
        bool autoConvert = true;     // [AutoConvert] bEnabled
        bool convertUnknown = true;  // [AutoConvert] bConvertUnknown: convert parts without 3BA evidence
    };
    const Settings& GetSettings();
    void LoadSettings();
}
```

```cpp
#include "State.h"

#include <SimpleIni.h>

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

        Settings g_settings;
    }  // namespace

    bool IsUBE() { return g_ube; }
    void SetUBE(bool on) { g_ube = on; }

    const Settings& GetSettings() { return g_settings; }

    void LoadSettings() {
        CSimpleIniA ini;
        // A missing file keeps the defaults; the shipped ini only documents them.
        if (ini.LoadFile("Data/SKSE/Plugins/UBEComp.ini") < 0) {
            logger::info("Settings: UBEComp.ini not found, using defaults");
        }
        g_settings.slot53Rule = ini.GetBoolValue("General", "bSlot53Rule", g_settings.slot53Rule);
        g_settings.autoConvert = ini.GetBoolValue("AutoConvert", "bEnabled", g_settings.autoConvert);
        g_settings.convertUnknown = ini.GetBoolValue("AutoConvert", "bConvertUnknown", g_settings.convertUnknown);
        logger::info("Settings: slot53Rule {}, autoConvert {}, convertUnknown {}", g_settings.slot53Rule,
                     g_settings.autoConvert, g_settings.convertUnknown);
    }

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
    UBEComp::State::LoadSettings();
    UBEComp::State::Install();
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}
```

- [ ] **Step 6: `data/SKSE/Plugins/UBEComp.ini`**

```ini
; UBEComp settings. Delete a line to get its default.
[General]
; 1 = body armor (slot 32) also hides slot 53. Only needed if the UBE torso clips through armor.
bSlot53Rule=0

[AutoConvert]
; 1 = convert 3BA armor to UBE on first equip (cached in meshes\!UBEGen).
bEnabled=1
; 1 = also convert parts without proof that they are 3BA (assumed 3BA, noted in UBEComp.log).
bConvertUnknown=1
```

- [ ] **Step 7: `build.bat` um das Deploy erweitern**

Hinter `ctest` und vor `echo BUILD_OK` einfügen. Das Muster stammt aus `isekai-hero-skyrim/build.bat`: lautes Scheitern bei laufendem Spiel, die INI nur beim ersten Mal kopieren. Das Ziel ist ein MO2-Mod-Ordner, den der Nutzer einmal aktiviert.

```bat
REM Deploy target: a MO2 mod folder, set in the untracked build.local.bat, e.g.
REM   set "UBECOMP_DEPLOY=<MO2 instance>\mods\UBEComp"
REM Without it, build and test only (worktrees, CI).
if exist "%~dp0build.local.bat" call "%~dp0build.local.bat"
if not defined UBECOMP_DEPLOY (
  echo deploy skipped: UBECOMP_DEPLOY not set
  goto :done
)

REM A running Skyrim holds the DLL open; a silent copy failure would test stale code.
tasklist /FI "IMAGENAME eq SkyrimSE.exe" 2>nul | find /I "SkyrimSE.exe" >nul
if not errorlevel 1 goto :game_running

set "PLUGINS=%UBECOMP_DEPLOY%\SKSE\Plugins"
if not exist "%PLUGINS%" mkdir "%PLUGINS%"
copy /Y "%~dp0build\UBEComp.dll" "%PLUGINS%\" >nul
if errorlevel 1 goto :copy_failed
REM The .pdb is deployed locally for crash logs, never packaged.
copy /Y "%~dp0build\UBEComp.pdb" "%PLUGINS%\" >nul
if errorlevel 1 goto :copy_failed
REM Seed the ini once; the tester edits the deployed copy.
if not exist "%PLUGINS%\UBEComp.ini" copy "%~dp0data\SKSE\Plugins\UBEComp.ini" "%PLUGINS%\" >nul
echo Deployed UBEComp.dll -^> %UBECOMP_DEPLOY%

:done
echo BUILD_OK
exit /b 0

:game_running
echo DEPLOY_FAILED: Skyrim is running and holding UBEComp.dll open. Close the game, then build again.
exit /b 1

:copy_failed
echo DEPLOY_FAILED: could not copy into %UBECOMP_DEPLOY%
exit /b 1
```

Die bisherige letzte Zeile `echo BUILD_OK` entfällt (sie steht jetzt unter `:done`). `build.local.bat` liegt nur im Haupt-Checkout und ist ignoriert. Spätere Tasks (5, 10) ergänzen den Deploy-Block um ESP, Skripte und `races.ini`.

- [ ] **Step 8: Bauen und im Spiel prüfen lassen**

Run: `cmd //c build.bat`
Expected: `BUILD_OK`. Im Worktree erscheint zusätzlich `deploy skipped`.

Der Test im Spiel ist gesammelt in `docs/TESTING.md` (Task 10). Erwartet in `UBEComp.log`:
- `UBEComp loaded, runtime 1.6.1170.0`
- `Settings: …`
- `data loaded`
- `State: loaded, UBE off`

Unter MO2 liegt das Log laut isekai-Erfahrung unter `Documents\My Games\Skyrim.INI\SKSE\`, sonst unter `Documents\My Games\Skyrim Special Edition\SKSE\`.

- [ ] **Step 9: Commit** (Privacy-Check, Message `feat(plugin): SKSE plugin scaffold with co-save state and settings`)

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
  - `bool IsHeadItem(std::uint32_t armorSlotMask)`: Kopf-Teil laut B2-Entscheidung (Slots 30, 31, 41, 42, 43 ohne Slot 32), wird nicht konvertiert
  - `struct ShapeInfo { std::string name; std::size_t vertexCount; }` und `bool Has3BAEvidence(const std::vector<ShapeInfo>& shapes, const std::vector<std::string>& projectSliders)` (Engine-Notizen §9)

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

TEST(IsHeadItem_HeadSlotsWithoutBody) {
    constexpr std::uint32_t k30 = 1u << 0, k31 = 1u << 1, k32 = 1u << 2, k35 = 1u << 5, k43 = 1u << 13;
    CHECK(IsHeadItem(k30 | k31));    // helmet
    CHECK(IsHeadItem(k43));          // ears
    CHECK(!IsHeadItem(k31 | k32));   // hooded robe: body item
    CHECK(!IsHeadItem(k35));         // amulet
}

TEST(Has3BAEvidence_ShapeNameVertexCountOrSlider) {
    CHECK(Has3BAEvidence({{"3BA_Vagina", 10}}, {}));
    CHECK(Has3BAEvidence({{"Body", 18436}}, {}));
    CHECK(Has3BAEvidence({{"Cuirass", 900}}, {"Breasts", "ClitSwell_v2"}));
    CHECK(!Has3BAEvidence({{"CBBE", 13554}}, {"Breasts", "MuscleBack_v2"}));
    CHECK(!Has3BAEvidence({}, {}));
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

    // B2 decision (docs/measurements/baseline.md): head items stay unconverted in v1.
    bool IsHeadItem(std::uint32_t armorSlotMask);

    struct ShapeInfo {
        std::string name;
        std::size_t vertexCount = 0;
    };
    // Engine notes §9: a shape named "3BA*", the full 3BA body vertex count, or a 3BA-only slider.
    bool Has3BAEvidence(const std::vector<ShapeInfo>& shapes, const std::vector<std::string>& projectSliders);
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

    bool IsHeadItem(std::uint32_t mask) {
        // slots 30, 31, 41, 42, 43 (bit = slot - 30)
        constexpr std::uint32_t kHead = (1u << 0) | (1u << 1) | (1u << 11) | (1u << 12) | (1u << 13);
        return (mask & kHead) && !(mask & kSlot32);
    }

    bool Has3BAEvidence(const std::vector<ShapeInfo>& shapes, const std::vector<std::string>& sliders) {
        // 0 % false positives on the 7,073 NYA slider sets (engine notes §9)
        constexpr std::array<std::string_view, 6> k3baSliders{"Labiaprotrude", "Labiaprotrudeback", "Clit",
                                                               "ClitSwell_v2",  "AnalTexPos_v2",     "AnalTexPosRe_v2"};
        constexpr std::size_t k3baBodyVerts = 18436;
        for (const auto& s : shapes) {
            if (Lower(s.name).starts_with("3ba") || s.vertexCount == k3baBodyVerts) return true;
        }
        for (const auto& name : sliders) {
            if (std::find(k3baSliders.begin(), k3baSliders.end(), name) != k3baSliders.end()) return true;
        }
        return false;
    }
}
```

Falls `Vector3::DistanceTo` in nifly anders heißt: `(built[i] - base[i]).length()` (gleiche Regel wie Plan 1, Task 6).

In `CMakeLists.txt`: `target_sources(ubeconv PRIVATE plugin/Logic.cpp)` und `target_include_directories(ubeconv PUBLIC plugin)`. Die Logik lebt damit in der Bibliothek, die Tests und Plugin ohnehin linken. `tests/test_logic.cpp` kommt zu `ubeconv-tests`.

- [ ] **Step 5: Bauen und testen**

Run: `cmd //c build.bat`
Expected: neun neue Tests `PASS`, `BUILD_OK`.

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
- Create: `plugin/BodySwap.h`, `plugin/BodySwap.cpp`, `papyrus/UBEComp.psc`, `papyrus/UBEComp_RaceMenu.psc`, `tools/make_esp.py`, `tools/extract_bsa.py`, `data/meshes/actors/character/facegenmorphs/UBEComp.esp/races.ini`
- Modify: `plugin/main.cpp`, `CMakeLists.txt`, `build.bat`

**Interfaces:**
- Consumes: `State`, `Records`, Engine-Notizen §5 und §6.
- Produces:
  - `namespace UBEComp::BodySwap { bool Apply(bool on); void ReapplySkin(); void RegisterPapyrus(); void Rebuild3D(); void SwapHeadParts(RE::TESNPC*, RE::TESRace*); }`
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

Signaturen laut Engine-Notizen §5 (RaceMenu 0.4.19.16). `AddSliderEx` erwartet als Kategorie einen String-Schlüssel, deshalb nutzt das Skript die ältere Form `AddSlider(name, section, callback, min, max, interval, position)` mit `CATEGORY_BODY` (int 4).

```papyrus
Scriptname UBEComp_RaceMenu extends RaceMenuBase

String Property CALLBACK = "UBEComp_UBEBody" AutoReadOnly

Event OnSliderRequest(Actor player, ActorBase playerBase, Race actorRace, Bool isFemale)
	If UBEComp.IsSupported()
		Float value = 0.0
		If UBEComp.IsUBE()
			value = 1.0
		EndIf
		AddSlider("UBE Body", CATEGORY_BODY, CALLBACK, 0.0, 1.0, 1.0, value)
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

Die Abfolge spiegelt RaceMenus eigenes Preset-Laden (Engine-Notizen §5, §6):
1. Skin setzen.
2. Standard-Headparts der Zielrasse per `ChangeHeadPart`.
3. Vanilla-Gesichts-Morphs zurücksetzen.
4. Änderung markieren, damit der Spielstand die Headparts speichert.
5. 3D im Haupt-Thread mit `DoReset3D(true)` neu aufbauen.

Sculpt-Daten von RaceMenu bleiben bestehen, denn es gibt dafür keine API (bekannte Grenze, README). `SetSkinFromTint` entfällt, weil die Gesichts-Neuerzeugung in Task 7 die Hautfarbe mit aktualisiert.

```cpp
#pragma once

namespace UBEComp::BodySwap {
    // Switches the player; false if unsupported race or plugin disabled. Called from the Papyrus VM
    // (like SKSE's own ActorBase natives) or the main thread; the 3D rebuild is queued to the main thread.
    bool Apply(bool on);
    // After loading a save: put the UBE skin back if the flag is set (idempotent).
    void ReapplySkin();
    void RegisterPapyrus();
    // Full body and head rebuild of the player, queued to the main thread. Also used by AutoConvert.
    void Rebuild3D();
    // Default head parts of `race` for the NPC's sex.
    void SwapHeadParts(RE::TESNPC* npc, RE::TESRace* race);
}
```

```cpp
#include "BodySwap.h"

#include "Records.h"
#include "State.h"

#include <algorithm>

namespace UBEComp::BodySwap {

    namespace {
        // Vanilla chargen morphs and presets; RaceMenu's sculpt data has no API and stays (README).
        void ResetFaceMorphs(RE::TESNPC* npc) {
            if (!npc->faceData) return;
            std::ranges::fill(npc->faceData->morphs, 0.0f);
            std::ranges::fill(npc->faceData->parts, 0);
        }

        bool SetUBE(RE::StaticFunctionTag*, bool on) { return Apply(on); }
        bool IsUBE(RE::StaticFunctionTag*) { return State::IsUBE(); }
        bool IsSupported(RE::StaticFunctionTag*) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return Records::Enabled() && player && Records::UbeFor(player->GetRace());
        }
    }  // namespace

    void SwapHeadParts(RE::TESNPC* npc, RE::TESRace* race) {
        const auto sex = npc->GetSex();
        auto* face = race ? race->faceRelatedData[sex] : nullptr;
        if (!face || !face->headParts) {
            logger::warn("BodySwap: race {} has no default head parts", race ? race->GetFormEditorID() : "?");
            return;
        }
        // ChangeHeadPart replaces the part of the same type. Extra parts (scars, beards) stay;
        // Records::PatchHeadParts made the UBE parts valid for the vanilla race.
        for (auto* part : *face->headParts) {
            if (part) npc->ChangeHeadPart(part);
        }
    }

    void Rebuild3D() {
        SKSE::GetTaskInterface()->AddTask([] {
            if (auto* player = RE::PlayerCharacter::GetSingleton()) player->DoReset3D(true);
        });
    }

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
        ResetFaceMorphs(npc);
        npc->AddChange(RE::TESNPC::ChangeFlags::kFace);  // RaceMenu: MarkChanged(0x800), saves head parts
        Rebuild3D();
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
            Rebuild3D();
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

Hinweise zur Umsetzung:
- Weichen CommonLib-Namen ab (`faceRelatedData`, `headParts`, `ChangeHeadPart`, `faceData->morphs`/`parts`, `AddChange`, `ChangeFlags::kFace`, `DoReset3D`), die vorhandenen aus den Headern nehmen. Gibt es kein `kFace`, gilt der Wert `0x800`.
- `RegisterPapyrus()` gehört in `SKSEPluginLoad`, `ReapplySkin()` in den Messaging-Listener bei `kPostLoadGame`.
- **RaceMenu-Refresh (P3):** Es gibt keine API, die RaceMenu zum Neu-Einlesen zwingt (§5). In v1 kommt dafür kein Code. Ob die Listen nach dem Umschalten bei offenem Menü stimmen, prüft der Test P3. Fällt er negativ aus, kommt nach `SetUBE` im Skript ein `Debug.Notification("UBEComp: reopen RaceMenu to refresh the lists")` dazu.

- [ ] **Step 5: Papyrus kompilieren**

**5a. `tools/extract_bsa.py`.** `RaceMenuBase.psc` liegt nur in `RaceMenu.bsa` (BSA v105, LZ4-komprimiert, Archiv-Flags `0x1F`). Das Skript zieht alle Dateien unter `scripts\source\` heraus. Aufruf: `python tools/extract_bsa.py <bsa> <outdir>`.
- Format laut UESP „Skyrim Mod:Archive File Format“ (Header, Folder-Records, File-Records, Namens-Block). Bit `0x40000000` in der Dateigröße kehrt das Kompressions-Flag des Archivs um. Bei eingebetteten Namen (Archiv-Flag `0x100`) steht ein Namens-Präfix vor den Daten.
- Komprimierte Dateien: 4 Byte Originalgröße, danach ein LZ4-Frame. Das Modul `lz4` ist nicht installiert und wird nicht nachinstalliert. Das Skript enthält einen eigenen kleinen LZ4-Frame- und Block-Decoder (Frame-Header mit FLG/BD und optionaler Content-Size, Blöcke mit Größen-Wort, oberstes Bit = unkomprimiert, Block-Decoder nach der LZ4-Block-Spezifikation).
- Prüfung: Die Länge jeder entpackten Datei muss der Originalgröße entsprechen, sonst Abbruch. `RaceMenuBase.psc` muss danach mit `Scriptname RaceMenuBase extends Quest` beginnen.
- Ziel ist `%USERPROFILE%\ubecomp-testdata\papyrus\racemenu`, also außerhalb des Repos. RaceMenu-Quellen kommen nie ins Repo oder Paket.

**5b. Papyrus-Schritt in `build.bat`** (vor dem Deploy-Block). Die Pfade kommen aus Umgebungsvariablen, die `build.local.bat` setzt:
- `PAPYRUS_COMPILER`: beim Nutzer `PapyrusCompiler.exe` der Steam-Installation, Ordner `Papyrus Compiler`
- `PAPYRUS_IMPORTS`: in dieser Reihenfolge
  1. `papyrus`
  2. die RaceMenu-Quellen aus 5a
  3. `Scripts\Source` des MO2-Mods „Skyrim Script Extender (SKSE64)“
  4. `Data\Source\Scripts` der Spielinstallation

```bat
if not defined PAPYRUS_COMPILER (
  echo papyrus skipped: PAPYRUS_COMPILER not set
  goto :papyrus_done
)
"%PAPYRUS_COMPILER%" "%~dp0papyrus" -all -q -f="TESV_Papyrus_Flags.flg" -i="%PAPYRUS_IMPORTS%" -o="%~dp0build\scripts"
if errorlevel 1 (
  echo PAPYRUS_FAILED
  exit /b 1
)
:papyrus_done
```

Erwartet: `build\scripts\UBEComp.pex` und `UBEComp_RaceMenu.pex`. Der Deploy-Block kopiert zusätzlich:
- `build\scripts\*.pex` nach `%UBECOMP_DEPLOY%\Scripts`
- `papyrus\*.psc` nach `%UBECOMP_DEPLOY%\Scripts\Source`
- `build\UBEComp.esp` (aus Step 3, `python tools\make_esp.py build\UBEComp.esp` als Build-Schritt) nach `%UBECOMP_DEPLOY%`
- `data\meshes\...\races.ini` an denselben relativen Ort

Der Implementer setzt die beiden Variablen nur in seiner eigenen Shell, nie in Repo-Dateien. Die Werte stehen im Dispatch.

- [ ] **Step 6: `races.ini`**

P4 ist gelöst (Engine-Notizen §5): Ein Eintrag mit führendem `:` wird relativ zu `meshes\actors\character\FaceGenMorphs\` aufgelöst. `data/meshes/actors/character/facegenmorphs/UBEComp.esp/races.ini`:

```ini
# Gives the vanilla races UBE's face sliders (UBEComp toggles the UBE head on these races).
# The leading ":" makes RaceMenu resolve the path from FaceGenMorphs\, so UBE's own file is used.
BretonRace          = :UBE_AllRace.esp\sliders\JohnWick.ini
BretonRaceVampire   = :UBE_AllRace.esp\sliders\JohnWick.ini
DarkElfRace         = :UBE_AllRace.esp\sliders\JohnWick.ini
DarkElfRaceVampire  = :UBE_AllRace.esp\sliders\JohnWick.ini
HighElfRace         = :UBE_AllRace.esp\sliders\JohnWick.ini
HighElfRaceVampire  = :UBE_AllRace.esp\sliders\JohnWick.ini
ImperialRace        = :UBE_AllRace.esp\sliders\JohnWick.ini
ImperialRaceVampire = :UBE_AllRace.esp\sliders\JohnWick.ini
NordRace            = :UBE_AllRace.esp\sliders\JohnWick.ini
NordRaceVampire     = :UBE_AllRace.esp\sliders\JohnWick.ini
OrcRace             = :UBE_AllRace.esp\sliders\JohnWick.ini
OrcRaceVampire      = :UBE_AllRace.esp\sliders\JohnWick.ini
RedguardRace        = :UBE_AllRace.esp\sliders\JohnWick.ini
RedguardRaceVampire = :UBE_AllRace.esp\sliders\JohnWick.ini
WoodElfRace         = :UBE_AllRace.esp\sliders\JohnWick.ini
WoodElfRaceVampire  = :UBE_AllRace.esp\sliders\JohnWick.ini
```

Der Dateiname `JohnWick.ini` ist in UBEs eigener `races.ini` belegt.

- [ ] **Step 7: Test im Spiel (geht nach `docs/TESTING.md`)**

Der Nutzer:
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

### Task 6: ArmorSelect

**Files:**
- Create: `plugin/Hook.h`, `plugin/ArmorSelect.h`, `plugin/ArmorSelect.cpp`
- Modify: `plugin/main.cpp`, `plugin/Records.h`, `plugin/Records.cpp`, `plugin/BodySwap.cpp`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `Logic::NormalizeMeshPath`, `Logic::PickRedirect`, `Logic::EffectiveSlots`, `State::IsUBE`, `State::GetSettings`, `Records::UbeFor`, Engine-Notizen §1–§3.
- Produces:
  - `namespace UBEComp::Hook { std::uintptr_t WriteCallChecked(std::uintptr_t site, std::uintptr_t thunk, std::string_view name); }` (0 = nicht installiert)
  - `namespace UBEComp::ArmorSelect { bool Install(); bool Installed(); void InvalidatePath(const std::string& normalized); using ConvertCallback = std::function<void(const std::string& normalizedMesh, RE::TESObjectARMO*)>; void SetConvertCallback(ConvertCallback); }`
  - `bool Records::IsUbeAddon(const RE::TESObjectARMA*)`: Die AA nennt eine UBE-Rasse als `race` oder in `additionalRaces`.

Fest vorgegebenes Verhalten (Spec A, ArmorSelect; Engine-Notizen §1–§3):
1. Nur wenn der Actor der Spieler ist und `State::IsUBE()` gilt. Sonst geht der Aufruf unverändert an das Original.
2. **Stufe 1:** Der Thunk ruft das Original mit `Records::UbeFor(race)` statt `race` auf. IsValidRace (und damit die RCS-Proxies) bleibt im Spiel. Eine eigene AA-Schleife gibt es nicht.
3. **Stufe 2–3:** Nach dem Original-Aufruf prüft der Thunk die belegten `BIPOBJECT`-Slots mit `item == armor`. Für jede AA, die nicht `IsUbeAddon` ist, gilt: Zeigt `part` auf `addon->bipedModels[i]` oder `addon->bipedModel1stPersons[i]`, wählt `PickRedirect` den Pfad. `part` zeigt danach auf ein eigenes, gecachtes Modell mit dem Präfix `!UBE\` bzw. `!UBEGen\` (§2, Variante b). Damit sind 3rd und 1st Person abgedeckt, denn beide Bipeds laufen durch dieselbe Funktion.
4. **Existenz-Test:** `RE::BSResourceNiBinaryStream("meshes\\" + normalized).good()` findet lose Dateien und BSAs (§2). Das Ergebnis wird pro normalisiertem Pfad gecacht, in einer `std::unordered_map<std::string, bool>` hinter einem `std::shared_mutex`, denn Modelle laden auch außerhalb des Haupt-Threads. `InvalidatePath` löscht einen Eintrag, nachdem B eine Datei erzeugt hat.
5. **Stufe 4:** Der Original-Pfad bleibt. Einmal pro Pfad wird eine Zeile in `UBEComp_Unconverted.txt` geschrieben (`Plugin\tFormID\tName\tMesh`), und der Convert-Callback (Task 9) wird aufgerufen.
6. **Slot 53 (P1-Rückfall):** Nur wenn `GetSettings().slot53Rule`. Dann ODER-verknüpft der Thunk um den Original-Aufruf herum `Logic::EffectiveSlots(mask, true)` in `armor->bipedModelData.bipedObjectSlots` und stellt den Wert danach wieder her (§3, Variante 1).
7. **Installation** bei `kDataLoaded` nach `Records::Init()`. Dann haben DAV und andere Plugins ihre Ladezeit-Patches geschrieben. Ohne Stelle 1 oder ohne die Skin-Stelle gibt `Install()` `false` zurück. Dann verweigert `BodySwap::Apply(true)`, und `IsSupported` ist `false`, sodass der Slider gar nicht erscheint (Spec A).
8. Jede Ausnahme im Thunk nach dem Original-Aufruf wird abgefangen und protokolliert. Der Original-Aufruf selbst passiert genau einmal.

- [ ] **Step 1: `plugin/Hook.h`**

```cpp
#pragma once

namespace UBEComp::Hook {
    // Replaces the 5-byte E8 call at `site` with a call to `thunk` through the SKSE trampoline.
    // Returns the original callee, or 0 (logged) if the site holds no E8 call: never patch blind
    // (engine notes §1; 1.6.1170 could not be checked on disk).
    inline std::uintptr_t WriteCallChecked(std::uintptr_t site, std::uintptr_t thunk, std::string_view name) {
        if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) {
            logger::error("Hook {}: no call instruction at {:X}, skipped", name, site - REL::Module::get().base());
            return 0;
        }
        const auto original = SKSE::GetTrampoline().write_call<5>(site, thunk);
        logger::info("Hook {}: installed", name);
        return original;
    }
}
```

In `SKSEPluginLoad` vor allen Hooks: `SKSE::AllocTrampoline(1 << 8);`. Das reicht für 14 Byte pro Stelle bei bis zu sechs Stellen (Task 6 und 7) mit Reserve.

- [ ] **Step 2: `plugin/ArmorSelect.h`**

```cpp
#pragma once

#include <functional>
#include <string>

namespace UBEComp::ArmorSelect {
    bool Install();    // kDataLoaded, after Records::Init
    bool Installed();  // stage 1 and the skin site are active
    void InvalidatePath(const std::string& normalized);
    using ConvertCallback = std::function<void(const std::string& normalizedMesh, RE::TESObjectARMO* armor)>;
    void SetConvertCallback(ConvertCallback cb);
}
```

- [ ] **Step 3: `plugin/ArmorSelect.cpp`**

```cpp
#include "ArmorSelect.h"

#include "Hook.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"

#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

namespace UBEComp::ArmorSelect {

    namespace {
        // Engine notes §1: void(TESObjectARMO*, TESRace*, BipedAnim**, bool isFemale), AE ID 17792.
        using AddArmorFn = void (*)(RE::TESObjectARMO*, RE::TESRace*, RE::BipedAnim**, bool);

        bool g_installed = false;
        ConvertCallback g_convert;

        std::shared_mutex g_existsLock;
        std::unordered_map<std::string, bool> g_exists;  // normalized path -> found

        std::mutex g_modelLock;
        std::unordered_map<std::string, RE::TESModelTextureSwap*> g_models;  // new path -> own model, never freed

        std::mutex g_logLock;
        std::unordered_set<std::string> g_logged;

        bool Exists(const std::string& normalized) {
            {
                std::shared_lock lock(g_existsLock);
                if (const auto it = g_exists.find(normalized); it != g_exists.end()) return it->second;
            }
            RE::BSResourceNiBinaryStream stream(std::string("meshes\\") + normalized);
            const bool found = stream.good();
            std::unique_lock lock(g_existsLock);
            g_exists[normalized] = found;
            return found;
        }

        // Own copy of an ARMA model with another path (engine notes §2, variant b). Byte copy keeps the
        // engine vtable and the alternate-texture pointers; only the path string is new.
        // ponytail: never freed, one per redirected path (a few hundred at most per session).
        RE::TESModel* ModelFor(const RE::TESModelTextureSwap* source, const std::string& path) {
            std::lock_guard lock(g_modelLock);
            auto& slot = g_models[path];
            if (!slot) {
                slot = static_cast<RE::TESModelTextureSwap*>(RE::malloc(sizeof(RE::TESModelTextureSwap)));
                std::memcpy(slot, source, sizeof(RE::TESModelTextureSwap));
                std::construct_at(&slot->model, path.c_str());  // copied handle was not ours; no release
            }
            return slot;
        }

        void LogUnconverted(const std::string& normalized, RE::TESObjectARMO* armor) {
            {
                std::lock_guard lock(g_logLock);
                if (!g_logged.insert(normalized).second) return;
                auto dir = SKSE::log::log_directory();
                if (dir) {
                    std::ofstream out(*dir / "UBEComp_Unconverted.txt", std::ios::app);
                    const auto* file = armor->GetFile(0);
                    out << (file ? file->GetFilename() : "?") << '\t' << std::format("{:08X}", armor->GetFormID()) << '\t'
                        << armor->GetName() << '\t' << normalized << '\n';
                }
            }
            if (g_convert) g_convert(normalized, armor);
        }

        // Which ARMA model does `part` point at? nullptr if it is none of the addon's four models.
        const RE::TESModelTextureSwap* AddonModel(const RE::TESObjectARMA* addon, const RE::TESModel* part) {
            for (const auto& m : addon->bipedModels) if (part == &m) return &m;
            for (const auto& m : addon->bipedModel1stPersons) if (part == &m) return &m;
            return nullptr;
        }

        void Redirect(RE::TESObjectARMO* armor, RE::BipedAnim* biped) {
            for (auto& obj : biped->objects) {
                if (obj.item != armor || !obj.addon || !obj.part || Records::IsUbeAddon(obj.addon)) continue;
                const auto* source = AddonModel(obj.addon, obj.part);
                if (!source) continue;
                const std::string original = source->GetModel();
                const auto normalized = Logic::NormalizeMeshPath(original);
                switch (Logic::PickRedirect(normalized, Exists)) {
                    case Logic::Redirect::HandMade: obj.part = ModelFor(source, "!UBE\\" + normalized); break;
                    case Logic::Redirect::Generated: obj.part = ModelFor(source, "!UBEGen\\" + normalized); break;
                    case Logic::Redirect::None:
                        if (!normalized.starts_with("!ube")) LogUnconverted(normalized, armor);
                        break;
                }
            }
        }

        template <int Site>
        struct AddArmor {
            static void thunk(RE::TESObjectARMO* armor, RE::TESRace* race, RE::BipedAnim** biped, bool female) {
                RE::TESRace* ube = nullptr;
                if (armor && biped && *biped && State::IsUBE()) {
                    const auto actor = (*biped)->actorRef.get();
                    if (actor && actor->IsPlayerRef()) ube = Records::UbeFor(race);
                }
                if (!ube) return original(armor, race, biped, female);

                auto& slots = armor->bipedModelData.bipedObjectSlots;
                const auto saved = slots;
                if (State::GetSettings().slot53Rule) {
                    slots = static_cast<RE::BIPED_MODEL::BipedObjectSlot>(
                        Logic::EffectiveSlots(static_cast<std::uint32_t>(saved.underlying()), true));
                }
                original(armor, ube, biped, female);
                slots = saved;

                try {
                    Redirect(armor, *biped);
                } catch (const std::exception& ex) {
                    logger::error("ArmorSelect: {}", ex.what());
                }
            }
            static inline AddArmorFn original = nullptr;
        };

        template <int Site>
        bool Write(REL::RelocationID id, std::size_t offset, std::string_view name) {
            const auto o = Hook::WriteCallChecked(id.address() + offset, reinterpret_cast<std::uintptr_t>(&AddArmor<Site>::thunk), name);
            AddArmor<Site>::original = reinterpret_cast<AddArmorFn>(o);
            return o != 0;
        }

        bool InstallForDAV();  // Step 4
    }  // namespace

    bool Install() {
        // Engine notes §1: four call sites of the same per-armor function.
        const bool worn = Write<0>(RELOCATION_ID(24232, 24736), 0x302, "InitWornArmor") || InstallForDAV();
        Write<1>(RELOCATION_ID(24233, 24737), 0x78, "AddArmor2");
        Write<2>(RELOCATION_ID(24237, 24741), 0xEE, "AddArmor3");
        const bool skin = Write<3>(RELOCATION_ID(15499, 15676), REL::VariantOffset(0x173, 0x359, 0x173).offset(), "Skin");
        g_installed = worn && skin;
        if (!g_installed) logger::error("ArmorSelect: required hooks missing, UBE toggle disabled");
        return g_installed;
    }

    bool Installed() { return g_installed; }

    void InvalidatePath(const std::string& normalized) {
        std::unique_lock lock(g_existsLock);
        g_exists.erase(normalized);
    }

    void SetConvertCallback(ConvertCallback cb) { g_convert = std::move(cb); }
}
```

- [ ] **Step 4: `InstallForDAV()` (Fall: DAV hat Stelle 1 überschrieben)**

Ist Dynamic Armor Variants geladen, fehlt das `E8` an `24736+0x302`. DAV NOPt dann ab `+0x2F0` 0x17 Bytes und schreibt `mov rdx,r13; mov rcx,rbp; call <DAV-InitWornArmor>` (Engine-Notizen §1, „DAV coexistence“). Das Vorgehen ist eine Nachbildung von RaceSwapper `InstallForDAVAndDDNG` (github.com/Nightfallstorm/RaceSwapper, Commit `ce58ac4d58c19e38dc05a5e10a5a935d88594d3b3`, `src/hooks/LoadTESObjectARMOHook.h`): lesen, verstehen, eigenständig neu schreiben, nichts kopieren.
1. Den Bytes ab `+0x2F0` das DAV-Muster entnehmen und das Sprungziel von DAVs `call` lesen. Passt das Muster nicht: Log mit Hex-Dump der 0x17 Bytes, Rückgabe `false`.
2. Die Original-Sequenz wiederherstellen: die 23 Bytes aus Engine-Notizen §1, also `44 8b 49 38 41 83 e1 01 48 8b 91 58 01 00 00 48 8b cd` plus `e8 <rel32>`. Das `rel32` wird aus der Adresse von AE `17792` berechnet; unter SE gibt es keine ID, dann wird DAV-Fall SE nicht unterstützt (Log, `false`). Dafür `REL::safe_write`.
3. Danach mit einer eigenen Thunk-Variante `AddArmorDAV::thunk` auf `+0x302` schreiben. Die Variante leitet **jeden** Aufruf an DAVs Funktion weiter, sonst wäre DAV für alle Actors aus. Für den Spieler im UBE-Modus tauscht sie dabei die Rasse so, wie RaceSwapper es in `CallAttachToBipedDAV` tut. Danach läuft `Redirect` wie oben.
4. Jeder Schritt wird protokolliert. Schlägt einer fehl, ist der Rückgabewert `false`. Die Bytes werden nur geschrieben, wenn das Muster vollständig gepasst hat.

Die Signatur von DAVs Funktion steht im DAV-Quellcode (`src/main/Hooks.cpp:14-35`, github.com/Exit-9B/DynamicArmorVariants, Commit `9c805c3b935254a684862f10d5596fc1640409e1`). Das Ergebnis kommt in den Report.

- [ ] **Step 5: Anbindung**
- `Records::IsUbeAddon`: `true`, wenn `addon->race` oder ein Eintrag in `additionalRaces` ein Wert der RaceMap ist. Dafür ein `std::unordered_set<RE::TESRace*>` der UBE-Rassen, gefüllt in `Init()`.
- `plugin/main.cpp` bei `kDataLoaded`, nach erfolgreichem `Records::Init()`: `ArmorSelect::Install()`, mit Ergebnis im Log.
- `BodySwap::Apply`: direkt nach der Prüfung `on && !ube` kommt `if (on && !ArmorSelect::Installed()) { logger::error("BodySwap: armor hooks missing, UBE refused"); return false; }`. `IsSupported` prüft zusätzlich `ArmorSelect::Installed()`.
- Weichen CommonLib-Namen ab (`BipedAnim::objects`, `actorRef`, `BIPOBJECT::item/addon/part`, `bipedModelData.bipedObjectSlots`, `BIPED_MODEL::BipedObjectSlot`), die vorhandenen nehmen und im Report festhalten.

- [ ] **Step 6: Bauen**

Run: `cmd //c build.bat`
Expected: `BUILD_OK`.

Test im Spiel, geht nach `docs/TESTING.md` (P-A1, P-A2, P1):
- Rüstung mit Conversion-ESP
- Rüstung nur mit `!UBE`-NIF
- Rüstung ohne Conversion (Eintrag in `UBEComp_Unconverted.txt`)
- NPC mit derselben Rüstung (unverändert)
- jeweils 1st und 3rd Person
- mit DAV-Variante
- P1 mit `bSlot53Rule=0`, bei Clipping mit `1` wiederholen

- [ ] **Step 7: Commit** (Privacy-Check, Message `feat(plugin): four-stage armor mesh selection for the UBE player`)

---

### Task 7: TintSwap (auf Verdacht, vor P2/P3)

Der Nutzer hat entschieden, TintSwap jetzt zu bauen, nach dem RaceSwapper-Muster und vor den Tests P2/P3 im Spiel. Das Verhalten im Spiel ist ungeprüft. Darum gilt hier besonders: Jede unerwartete Lage (Null-Zeiger, Listen ungleicher Länge, unbekannter Tint-Index) führt zu einem Log-Eintrag, und die Tints bleiben unangetastet. Lieber ein falsches Warpaint als ein Absturz.

**Files:**
- Create: `plugin/TintSwap.h`, `plugin/TintSwap.cpp`
- Modify: `plugin/main.cpp`, `plugin/BodySwap.cpp`, `plugin/RaceEvents.cpp` (falls Task 8 schon da ist, sonst dort beim Anlegen), `CMakeLists.txt`

**Interfaces:**
- Consumes: `Hook::WriteCallChecked` (Task 6), `Records::UbeFor`, `State::IsUBE`, Engine-Notizen §4 und §5.
- Produces: `namespace UBEComp::TintSwap { void Install(); void RebuildPlayerLayers(RE::TESRace* target); void RemapAfterLoad(); void RegenerateFace(); void RestoreMenuSwap(); }`

Fest vorgegebenes Verhalten:
1. **FaceRelatedData-Weiche (RaceSwapper-Muster, §4).** Call-Site-Thunks an:
   - `RELOCATION_ID(24226, 24730)` + `REL::VariantOffset(0x8B, 0x5A, 0x8B)`
   - `RELOCATION_ID(26258, 26837)` + `REL::VariantOffset(0x95, 0x7D, 0x95)`

   Beide mit `Hook::WriteCallChecked`. Signatur und Rückgabe der aufgerufenen Funktion nimmt der Implementer aus RaceSwapper `src/hooks/GetFaceRelatedDataHook.h` (github.com/Nightfallstorm/RaceSwapper, Commit `ce58ac4d58c19e38dc05a5e10a5a935d88594d3b3`); nachbilden, nicht kopieren. Ist das NPC dieses Aufrufs das ActorBase des Spielers und gilt `State::IsUBE()` sowie `Records::UbeFor(race)`, sieht die Engine die `faceRelatedData[sex]` der UBE-Rasse. Das gilt für Gesichts-Details, Tint-Assets und Standard-Headparts. Andere NPCs bleiben unverändert. Fehlt eine Stelle, läuft der Rest trotzdem (Log, kein Abbruch).
2. **RaceMenu offen (Spec A).** Ein `RE::BSTEventSink<RE::MenuOpenCloseEvent>` für `RE::RaceSexMenu::MENU_NAME`.
   - Beim Öffnen im UBE-Modus wird `race->faceRelatedData[sex]` der Vanilla-Spieler-Rasse gegen den Zeiger der UBE-Rasse getauscht, damit RaceMenus Listen (Tints, Haare, Brauen) die UBE-Einträge zeigen. Beim Schließen wird zurückgetauscht.
   - Ein Merker (Rasse, Geschlecht, Original-Zeiger) verhindert doppeltes Tauschen.
   - `RestoreMenuSwap()` tauscht zurück, falls noch getauscht ist. Aufgerufen wird es bei `kPreLoadGame`, `kNewGame`, beim Schließen und vor jedem neuen Tausch.
3. **`RebuildPlayerLayers(target)`**, aufgerufen von `BodySwap::Apply` nach dem Headpart-Tausch (Ziel: UBE-Rasse bzw. Vanilla-Rasse).
   - Für jede `TintMask` in `PlayerCharacter::GetTintList()` wird das `TintAsset` der *alten* Rasse gesucht, auf dessen `texture.file` ihr `texture`-Zeiger zeigt. In der Zielrasse wird das Asset mit gleichem `TintLayer::index` gesucht, und der `texture`-Zeiger wird darauf umgesetzt.
   - Der Hautton-Layer (`TintMask::Type::kSkinTone`) behält Farbe und Deckkraft. Alle anderen bekommen `alpha = 0` (Spec A: leer).
   - Ohne Gegenstück in der Zielrasse bleibt der Zeiger, und `alpha` wird 0.
   - So entsteht kein Aliasing: Der Spieler zeigt nur noch auf Texturen der Rasse, deren Liste er benutzt, und `SetNthTintMaskTexturePath` von RaceMenu verändert keine fremde Rasse.
   - Der Schalter sitzt in RaceMenu, also ist der Menü-Tausch aus 2 beim Umschalten meist aktiv. Die Suche benutzt deshalb die echten Listen beider Rassen: den gemerkten Original-Zeiger statt des getauschten. Danach wird der Menü-Tausch an den neuen Zustand angepasst: bei `on` getauscht, bei `off` zurückgetauscht.
4. **`RemapAfterLoad()`** bei `kPostLoadGame`, wenn `State::IsUBE()`: dieselbe Zeiger-Umsetzung wie in 3, aber ohne `alpha` zu ändern. Das ist für den Fall P2, dass der Spielstand die Masken auf die Vanilla-Rasse zurückführt.
5. **`RegenerateFace()`** ruft über die VM die SKSE-Funktion `Game.UpdateTintMaskColors()` auf (§4, „simplest safe route“): `RE::BSScript::Internal::VirtualMachine::GetSingleton()->DispatchStaticCall("Game", "UpdateTintMaskColors", args, callback)` mit leeren Argumenten (`RE::MakeFunctionArguments()`) und `nullptr`-Callback. Aufgerufen wird es nach 3 und nach 4. Die Gesichts-Textur und die Hautfarbe entstehen dabei neu.
6. Alle Thunks und Sinks fangen Ausnahmen ab und fallen auf das Originalverhalten zurück.

- [ ] **Step 1: RaceSwapper- und CommonLib-Quellen lesen.** Ins Report kommen: die Signatur der Funktion an den beiden Stellen, wie RaceSwapper das NPC und das Geschlecht erhält, und die CommonLib-Namen für `TintAsset`, `TintLayer::index`, `TintMask::type` und `GetTintList`. Weicht etwas von Engine-Notizen §4 ab, kommt das als Concern ins Report.
- [ ] **Step 2: `plugin/TintSwap.h`/`.cpp`** nach den Regeln 1–6 schreiben. `TintSwap::Install()` gehört nach `ArmorSelect::Install()` bei `kDataLoaded`. Aufrufe: `BodySwap::Apply` ruft `TintSwap::RebuildPlayerLayers(on ? ube : race)` und `TintSwap::RegenerateFace()`. Der Messaging-Listener ruft `RestoreMenuSwap()` (bei `kPreLoadGame`/`kNewGame`) sowie `RemapAfterLoad()` und `RegenerateFace()` (bei `kPostLoadGame`).
- [ ] **Step 3: Bauen**, `BUILD_OK`. Test im Spiel, geht nach `docs/TESTING.md` (P2, P3): UBE an, Warpaint wählen, speichern, neu laden. Das Warpaint sitzt richtig, NPCs derselben Rasse sind unverändert, bei offenem RaceMenu zeigt die Tint-Liste die UBE-Einträge.
- [ ] **Step 4: Commit** (Privacy-Check, Message `feat(plugin): redirect face data and tint masks to the UBE race for the player`)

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
- Consumes: `ubeconv::LoadAssets`, `ubeconv::Convert`, `ubeconv::ReadOsp`, `ubeconv::IsBodyTexture`, `ubeconv::ClassifyTexture`, `ubeconv::PathText`, `Logic::*` (Manifest, ProjectKey, IsZeroedBuild, IsHeadItem, Has3BAEvidence), `State::GetSettings`, `ArmorSelect::InvalidatePath`, `ArmorSelect::SetConvertCallback`, `BodySwap::Rebuild3D`.
- Produces: `namespace UBEComp::AutoConvert { inline constexpr std::uint32_t kConverterVersion = 1; void Install(); void Request(const std::string& normalizedMesh, RE::TESObjectARMO* armor); }`. Die Konstante wird erhöht, wenn sich Rechnung oder Format in `core/` ändern.

Fest vorgegebenes Verhalten (Spec B, Gate-Entscheidungen, Übertrag aus Plan 1 in `.superpowers/sdd/2026-10-06-plan-2-skse-plugin/carry-over-from-plan-1.md`):
1. **Aus:** Bei `GetSettings().autoConvert == false` tut `Install()` nichts außer einem Log-Eintrag.
2. **Datenwurzel:** `std::filesystem::current_path() / "Data"`. Unter MO2 sieht der Prozess über USVFS die virtuelle Data-Ansicht, Schreibzugriffe landen in Overwrite. Die BodySlide-Wurzel ist `Data\CalienteTools\BodySlide`.
3. **`Install()` bei `kDataLoaded`:** registriert `ArmorSelect::SetConvertCallback(Request)` und startet den Worker (`std::jthread`, `THREAD_PRIORITY_BELOW_NORMAL`). Schwere Arbeit läuft **verzögert im Worker beim ersten Auftrag**, nie im Haupt-Thread:
   - `LoadAssets({bodySlideRoot})`, einmal, etwa 180 MB. Die Größe kommt ins Log. Bei einer Ausnahme ist B aus: Log-Eintrag und **einmal** `RE::DebugNotification("UBEComp: UBE conversion references missing - auto conversion off")` über `SKSE::GetTaskInterface()->AddTask`.
   - ProjectIndex: alle `SliderSets\*.osp` lesen (in NYA über 7.000 Sets) und `Logic::ProjectKey(set.outputPath, set.outputFile)` auf (osp, set) abbilden. Eine unlesbare .osp wird übersprungen und protokolliert.
   - Manifest `Data\meshes\!UBEGen\UBEComp.manifest` lesen.
   - Zeroed-Check: `meshes\!UBE\Body\femalebody_tangent_0.nif` und `_1.nif` (lose Dateien) gegen `assets->torso.base` mit `Logic::IsZeroedBuild(…, 0.05f)` vergleichen. Bei Abweichung: Warnung ins Log und einmal `DebugNotification` mit dem Hinweis auf Zeroed Sliders + Morphs.
4. **`Request(mesh, armor)`** läuft im Thunk von ArmorSelect, also schnell und ohne Datei-Zugriff:
   - Kopf-Teile laut B2: `Logic::IsHeadItem(armor slot mask)` → kein Auftrag.
   - Ein Auftrag pro `ProjectKeyForMesh`-Schlüssel (`std::unordered_set` + `std::mutex` + `std::condition_variable`).
5. **Ablauf pro Auftrag im Worker:**
   - **Quelle:** über `ProjectKeyForMesh` das Projekt-Quell-NIF (`ShapeData\<dataFolder>\<sourceFile>`), sonst `Data\meshes\<mesh>`. Fehlt die Datei als lose Datei (z. B. nur im BSA), wird der Auftrag `failed`, Log „source not loose“ (v1-Grenze).
   - **Schon UBE:** Hat eine Shape eine Körper-Textur (`IsBodyTexture`), die `ClassifyTexture` nicht als 3BA-Teil erkennt (`PartKind::Armor`), ist die Quelle schon UBE. Dann `failed`, Log „already UBE“. Die Bibliothek selbst lehnt UBE-Eingaben nicht ab (Übertrag).
   - **3BA-Beleg (Gate-Entscheidung):** `Logic::Has3BAEvidence(shapes, projectSliders)`. Ohne Beleg und mit `GetSettings().convertUnknown` wird trotzdem konvertiert, Log `AutoConvert: no 3BA evidence, assumed 3BA: <mesh>`. Ohne Beleg und ohne den Schalter: `failed`, Log „body unknown“.
   - `NeedsConversion` mit Größe und Änderungszeit der Quelle.
   - **Konvertieren** in temporäre Dateien (`*.nif.tmp`, `*.tri.tmp`). `ConvertOptions::bodyTriPath` ist der finale relative Pfad laut §8 (relativ zu `meshes\`, ohne `meshes\`, Backslashes, ohne `_0`/`_1`, z. B. `!UBEGen\armor\x\cuirass.tri`). Nach erfolgreichem Return per `std::filesystem::rename` ans Ziel. Bei Fehler werden die Temp-Dateien gelöscht.
   - **Ziele:** Hat der angefragte Pfad eine Gewichtsvariante, entstehen `meshes\!UBEGen\<mesh ohne _0/_1>_0.nif` und `_1.nif` (identischer Inhalt, Spec B). Sonst (z. B. Ringe, Piercings) entsteht genau eine Datei `meshes\!UBEGen\<mesh>`. Die `.tri` liegt daneben.
   - **Manifest:** Eintrag `ok` bzw. `failed`, ebenfalls über Temp-Datei plus `rename`.
   - Danach `ArmorSelect::InvalidatePath` für `_0` und `_1` und `BodySwap::Rebuild3D()`.
6. **Absturzsicherheit (Übertrag):** Der Worker fängt `catch (...)` ab, nicht nur `std::exception`. Zusätzlich läuft `Convert` hinter einem SEH-Schutz, denn kaputte NIFs können in nifly eine Zugriffsverletzung auslösen. „Das Spiel stürzt nie wegen B ab.“ Muster: eine freie Funktion ohne C++-Objekte mit Destruktor.
   ```cpp
   // No C++ objects with destructors in this frame: __try cannot coexist with unwinding.
   bool SehGuard(void (*fn)(void*), void* ctx) {
       __try {
           fn(ctx);
           return true;
       } __except (EXCEPTION_EXECUTE_HANDLER) {
           return false;
       }
   }
   ```
   `fn` ist ein captureloser Lambda-Trampolin, der intern `try { Convert(...) } catch (...) { … }` macht und das Ergebnis in `ctx` schreibt. Bei `false` wird der Auftrag `failed`, Log „crash in converter (SEH)“.
7. Logs nutzen `ubeconv::PathText(path)` für Pfade (UTF-8-sicher).

- [ ] **Step 1: Implementieren** nach den Regeln oben. Datei-Ein- und -Ausgabe nur im Worker.
- [ ] **Step 2:** Bauen, `ctest` grün, `BUILD_OK`.
- [ ] **Step 3: Test im Spiel, geht nach `docs/TESTING.md`** (Spec B, manuelle Tests 1–6):
  - ein unkonvertiertes 3BA-Outfit, das der Nutzer aus seiner Liste wählt
  - Morph-Folgen mit OBody
  - Neustart aus dem Cache
  - Handarbeit schlägt Erzeugtes
  - Handschuhe, Stiefel und ein freizügiges Outfit
  - Warnung bei einem Preset-Build
  - B6: ein 3BA-Piercing (Kandidaten laut Engine-Notizen: „Sharkish Piercings“, „Ayleid Piercings“)
  - ein CBBE-Teil ohne Beleg, mit `bConvertUnknown=1` und `0`
- [ ] **Step 4: Commit** (Privacy-Check, Message `feat(plugin): convert missing UBE armor in the background on first equip`)

---

### Task 10: Paket, Binär-Privacy-Check, Doku

**Files:**
- Create: `package.ps1`, `tools/privacy-check-dist.sh`, `README.md`, `docs/TESTING.md`

**Interfaces:**
- Produces: `dist\UBEComp-<version>.7z` mit `SKSE\Plugins\UBEComp.dll`, `SKSE\Plugins\UBEComp.ini`, `UBEComp.esp`, `Scripts\UBEComp.pex`, `Scripts\UBEComp_RaceMenu.pex`, `Scripts\Source\*.psc`, `meshes\actors\character\facegenmorphs\UBEComp.esp\races.ini`, `LICENSE`, `README.md`.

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
  - Bekannte Grenzen: nur Spieler, nur CBBE-Familie, Kopf-Teile laut Basislinie, keine CBBE-Hauttexturen, RaceMenu-Sculpt bleibt beim Umschalten erhalten, Quell-Meshes nur als lose Dateien, Teile ohne 3BA-Beleg werden als 3BA angenommen (`bConvertUnknown`)
  - Einstellungen: `UBEComp.ini` mit allen drei Schaltern
  - Kompatibilität: Dynamic Armor Variants, Race Compatibility SKSE, RaceMenu. UBE liefert eine eigene `skee64.dll`, die sich von der RaceMenus unterscheidet; welche gewinnt, regelt die Ladereihenfolge. UBEComp ist mit der UBE-Variante getestet (nach dem Test eintragen).
  - Lizenz GPL-3, Third-party: nifly (GPL-3), CommonLibSSE-NG (Lizenz am Tag v7.5.4), nanoflann, tinyxml2, SimpleIni

- [ ] **Step 4: Lizenz von CommonLibSSE-NG prüfen.** Die Datei `extern/CommonLibSSE-NG/LICENSE` am Tag v7.5.4 lesen. Laut Engine-Notizen wurde die Lizenz im August 2026 auf GPL-3 mit Ausnahmen umgestellt; v7.5.4 kann davor liegen. Das Ergebnis kommt in die README. Ist sie nicht mit GPL-3 vereinbar, wird der Nutzer gefragt, bevor ein Paket entsteht.

- [ ] **Step 5: `docs/TESTING.md`.** Eine Checkliste mit Ergebnis-Spalte, gesammelt aus allen Schritten „Test im Spiel“ dieses Plans und den manuellen Tests aus Spec A und Spec B. Die Prüfpunkte aus den Engine-Notizen kommen mit ihrem Testvorschlag dazu: P1, P2, P3, P-A1, P-A2, P-A6, P7 und B6. Vorne steht die Installation: MO2-Mod `UBEComp` aktivieren, `UBEComp.esp` aktivieren, wo das Log liegt. Dazu ein Verweis auf die offene Sichtprüfung in `docs/TESTING-pending.md`.

- [ ] **Step 6:** Paket bauen (`package.ps1`), Privacy-Check `CLEAN`. Das Paket liegt bereit, bis der Nutzer testen kann.

- [ ] **Step 7: Commit** (Privacy-Check, Message `build: package script with binary privacy gate, README and test checklist`). Der Push geschieht beim Abschluss des Branches.

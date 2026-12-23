# Paints Test Build Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A test build of UBE Slider that shows already converted paints on the player's UBE body and head and gives the originals back, so the swap can be judged in the game before a converter is built.

**Architecture:** One pure rule in `Logic` says which texture path a paint should show. `plugin/Paints.cpp` applies it four times a second to RaceMenu's overlays through SKEE's `Overlay` and `Override` interfaces; `TintSwap` applies it to the player's tint layers under its existing locks. Six paints converted by the probe are supplied as files.

**Tech Stack:** C++23, MSVC, CMake/Ninja, CommonLibSSE-NG, own test framework (`tests/check.h`), Python with Blender 5.2 and `Texconvx64.exe` for the six test files.

**Spec:** `docs/superpowers/specs/2026-12-23-paints-design.md`

## Global Constraints

- **Where:** worktree `H:\UBE-Comp-tint`, branch `fix/obody-build-defaults`. Never run `H:\UBE-Comp\build.bat` (it deploys).
- **Nothing is written to `E:\Modlists\NYA`**, MO2 and Skyrim are never started, nothing is pushed. Installing is a step of its own after the user's yes (last section).
- Converted paints: `textures\!ubegen\paints\<body|hands|face>\<original path>`, feet use `body`.
- `[Paints] bEnabled` defaults to 0, in the code and in the shipped ini. With 0 nothing new runs.
- Player only, UBE mode, female (`BodySwap::UbeHead()`), race with a UBE counterpart.
- Stored overrides are never written: only `SetNodeProperty`, never `AddNodeOverride`.
- No new dependency. `kConverterVersion` stays 22, the converter core is not touched.
- **Build and test** (PowerShell), below called **Build**:
  `$env:TMP=$env:TEMP='H:\UBE-Comp-tint\build\tmp'; $env:_CL_='/d1trimfile:H:\UBE-Comp-tint\'; $env:UBECOMP_TESTDATA='H:\UBE-Comp\testdata'; .\build.bat`
  Expected at the end: `0 failure(s)`, `deploy skipped`, `BUILD_OK`.
- Keep each file's line endings (`plugin/*.cpp`, `plugin/*.h` named here are CRLF; `tests/test_logic.cpp`, `CMakeLists.txt` LF).
- Before every commit `sh tools/privacy-check.sh`, only on `CLEAN`. English commits with paths, last line `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`.

## Review Focus

1. A paint path left over from a removed file or an older session: must fall back to the original, never show purple. (Task 1)
2. The same file used as hand and as face paint (RX "Face"): each area gets its own converted file. (Task 1)
3. Saving, loading or toggling "UBE Body" while the tint swap runs: no deadlock, no lost makeup. (Task 4)
4. RaceMenu missing or too old: one log line, the rest of UBE Slider works. (Task 2)
5. Werewolf or vampire lord form while UBE is on: no swap. (Task 3)

---

### Task 1: The path rule

**Files:**
- Modify: `plugin/Logic.h`, `plugin/Logic.cpp`
- Test: `tests/test_logic.cpp`

**Interfaces:**
- Produces, in `UBEComp::Logic`:
  - `enum class PaintArea : std::uint8_t { kBody, kHands, kFace };`
  - `std::string NormalizeTexturePath(std::string_view path);` lowercase, backslashes, no leading `data\`, then no leading `textures\`.
  - `std::string PaintOriginal(std::string_view live);` normalized; the part behind `!ubegen\paints\<area>\` if it is one of ours.
  - `std::optional<std::string> PaintRedirect(std::string_view live, PaintArea area, bool ube, const std::function<bool(const std::string&)>& exists);` the path to show instead of `live`, `nullopt` if `live` is right. `exists` gets a path relative to `textures\`.

- [ ] **Step 1: Write the failing tests**

```cpp
TEST(PaintRedirect_ConvertedInUbeOriginalOtherwise) {
    const std::string conv = "!ubegen\\paints\\body\\actors\\rx\\dragon.dds";
    const auto has = [&](const std::string& p) { return p == conv; };
    const auto none = [](const std::string&) { return false; };
    // As RaceMenu writes it, and with the prefixes the engine may add.
    CHECK(PaintRedirect("Actors\\RX\\Dragon.dds", PaintArea::kBody, true, has) == conv);
    CHECK(PaintRedirect("Data/Textures/Actors/RX/Dragon.dds", PaintArea::kBody, true, has) == conv);
    CHECK(!PaintRedirect(conv, PaintArea::kBody, true, has));                     // already right
    CHECK(!PaintRedirect("textures\\" + conv, PaintArea::kBody, true, has));
    CHECK(!PaintRedirect("Actors\\RX\\Dragon.dds", PaintArea::kBody, true, none)); // nothing converted
    CHECK(!PaintRedirect("Actors\\RX\\Dragon.dds", PaintArea::kBody, false, has)); // UBE off
    CHECK(!PaintRedirect("", PaintArea::kBody, true, has));
    // UBE off, or the converted file is gone: the original comes back.
    CHECK(PaintRedirect(conv, PaintArea::kBody, false, has) == std::optional<std::string>("actors\\rx\\dragon.dds"));
    CHECK(PaintRedirect(conv, PaintArea::kBody, true, none) == std::optional<std::string>("actors\\rx\\dragon.dds"));
}

TEST(PaintRedirect_EachAreaHasItsOwnFile) {
    const auto all = [](const std::string&) { return true; };
    CHECK(PaintRedirect("rx\\face.dds", PaintArea::kHands, true, all) == std::optional<std::string>("!ubegen\\paints\\hands\\rx\\face.dds"));
    CHECK(PaintRedirect("rx\\face.dds", PaintArea::kFace, true, all) == std::optional<std::string>("!ubegen\\paints\\face\\rx\\face.dds"));
    CHECK(PaintRedirect("!ubegen\\paints\\hands\\rx\\face.dds", PaintArea::kFace, true, all) ==
          std::optional<std::string>("!ubegen\\paints\\face\\rx\\face.dds"));
    CHECK(PaintOriginal("!ubegen\\paints\\nothing\\x.dds") == "!ubegen\\paints\\nothing\\x.dds");  // not an area of ours
}
```

- [ ] **Step 2: Build.** Expected: compile error, `PaintRedirect` unknown.
- [ ] **Step 3: Implement the three functions.** `want = ube && exists(root + area + original) ? that : original`; return it if it differs from the normalized `live`. For a path that is not ours and has no converted file the result is `nullopt`.
- [ ] **Step 4: Build.** Expected: `0 failure(s)`.
- [ ] **Step 5: Commit** `feat(paints): rule which texture a paint shows` with the three files.

### Task 2: RaceMenu's overlay interfaces

**Files:**
- Modify: `plugin/Skee.h`, `plugin/Skee.cpp`

**Interfaces:**
- Produces, in `UBEComp::Skee`: `class IOverlayInterface`, `class IOverrideInterface` (both `: public IPluginInterface`), `IOverlayInterface* Overlays();`, `IOverrideInterface* Overrides();` (nullptr if missing or version below 2).

- [ ] **Step 1: Declare both classes** in the exact order of `ModderResource\IPluginInterface.h` in the installed RaceMenu 0.4.20 (read only), with `RE::` types. All virtuals up to the last one used must be there: `IOverlayInterface` completely, `IOverrideInterface` up to `GetNodeProperty` (vtable slot 23, `SetNodeProperty` is slot 22, `GetOverlayCount` is slot 11). `GetVariant` and `SetVariant` get **no virtual destructor**, like the visitors of `IBodyMorphInterface`; `SetVariant::Type` is `{ None, Int, Float, String, Bool, TextureSet }`. Add the slot numbers as a comment.
- [ ] **Step 2: Extend `Exchange()`**: query `"Overlay"` and `"Override"`, minimum version 2 each. A missing one logs a warning and must not cost the body morph interface, so it no longer returns early there.
- [ ] **Step 3: Build.** Expected: `0 failure(s)`.
- [ ] **Step 4: Compare the slots with the DLL.** Disassemble nothing by hand: `.superpowers\paint-spike\vt.py` prints the vtables of the installed `skee64.dll`. Expected: `OverlayInterface` 25 slots, `OverrideInterface` 39 slots, `GetVersion` bytes `b802000000c3` for both.
- [ ] **Step 5: Commit** `feat(paints): RaceMenu's overlay and override interfaces`.

### Task 3: Swap the overlays

**Files:**
- Create: `plugin/Paints.h`, `plugin/Paints.cpp`
- Modify: `plugin/State.h`, `plugin/State.cpp` (`bool paints = false;  // [Paints] bEnabled`), `plugin/main.cpp` (`TryInstall("Paints", ...)` after `HeadFit`), `CMakeLists.txt`, `data/SKSE/Plugins/UBESlider.ini`

**Interfaces:**
- Consumes: `Logic::PaintRedirect`, `Skee::Overlays()`, `Skee::Overrides()`.
- Produces, in `UBEComp::Paints`: `void Install();` and `bool Converted(const std::string& path);` (main thread; `textures\` + path exists in the game's file system, loose or BSA; remembered per path for the session).

- [ ] **Step 1: Write `Install()`.** Off or an interface missing: one log line, no thread. Otherwise a detached thread that queues `Tick` on the main thread every 250 ms, never a second one while one is queued (pattern: `HeadFit::Install`).
- [ ] **Step 2: Write `Tick()`**, all in `try`/`catch`:
  - Player with 3D loaded, else return. `ube = BodySwap::UbeHead() && Records::UbeFor(player->GetRace())`.
  - `Overlays()->HasOverlays(player)`, else return.
  - Nodes `Body [Ovl{}]` and `Feet [Ovl{}]` (area body), `Hands [Ovl{}]` (hands), `Face [Ovl{}]` (face), counts from `GetOverlayCount(Normal, ...)`, for `firstPerson` false and true.
  - `GetNodeProperty(player, firstPerson, node, 9, 0, get)`; copy the string inside the callback, it dies with the call.
  - `PaintRedirect(...)`; with a result `SetNodeProperty(player, firstPerson, node, 9, 0, set, true)`.
- [ ] **Step 3: Log what the test needs**, prefix `Paints: `:
  - per swap: node, first or third person, old path, new path, milliseconds;
  - after each swap `GetNodeOverride` for the same node: `stored path stays <path>`, as a warning if it is one of ours;
  - per worn paint without a converted file, once per path: `no converted file for <node> <path>`;
  - every 60 s: number of ticks, mean and longest tick in microseconds.
- [ ] **Step 4: Ini text.** Section `[Paints]`, `bEnabled=0`, comment: `1 = TEST: tattoos, makeup and warpaint show their converted UBE version from textures\!ubegen\paints, if there is one.`
- [ ] **Step 5: Build.** Expected: `0 failure(s)`.
- [ ] **Step 6: Commit** `feat(paints): show converted overlays in UBE mode (off by default)`.

### Task 4: Swap the tint layers

**Files:**
- Modify: `plugin/TintSwap.h`, `plugin/TintSwap.cpp`, `plugin/Paints.cpp`

**Interfaces:**
- Consumes: `Logic::PaintRedirect`, `Paints::Converted`.
- Produces, in `UBEComp::TintSwap`: `std::size_t RedirectPaints(bool ube, const std::function<bool(const std::string&)>& exists);` main thread; number of layers changed.

- [ ] **Step 1: Write `RedirectPaints`.**
  - `g_moveLock` and `g_privLock` with `std::try_to_lock`, in this order; busy: return 0, the next tick tries again.
  - Return 0 while the save window is open or before the hold time (Step 2) is over.
  - Every mask with a texture, alpha above 0 and type other than skin tone, in both lists: `PaintRedirect(path, kFace, ...)`; write with `SetPath`. Only masks on a private texture, or any while RaceMenu is open (rule of `PutBackMakeup`). A texture both lists share is written once by itself, the second pass finds it right.
  - Log per layer: index, type, old path, new path.
- [ ] **Step 2: Originals back when RaceMenu closes.** First thing in `MenuSink` on closing: the same loop with `ube = false`, with blocking locks, and `g_paintsHold = now + 3 s` (atomic). RaceMenu's script reads the paths right after that (`SaveTints`). Only if `[Paints] bEnabled`.
- [ ] **Step 3: Call it from `Paints::Tick`** after the overlays, also when the player has no overlays; if it changed anything, call `RegenerateFace()` once.
- [ ] **Step 4: Log what RaceMenu remembered.** On the first `RedirectPaints` after `RemapAfterLoad`, count layers whose path is already ours before anything is changed: `Paints: after the load n layers came back converted` (expected 0).
- [ ] **Step 5: Check the lock order by reading**: `g_moveLock`, `g_privLock`, `g_diagLock`, `g_lock`, never the reverse; `RegenerateFace` and `exists` run with no lock of `TintSwap` held. For `exists` that means: collect the paths under the lock, look them up outside, write under the lock only where the path is unchanged.
- [ ] **Step 6: Build.** Expected: `0 failure(s)`.
- [ ] **Step 7: Commit** `feat(paints): show converted makeup and warpaint in UBE mode (off by default)`.

### Task 5: Six test paints and the checklist

**Files:**
- Create (git-ignored): `.superpowers/paint-spike/testpaints.py`, output in `build/paint-test/textures/!ubegen/paints/`
- Modify: `docs/TESTING-pending.md`, `docs/STATUS.md`

| Name in RaceMenu | List | Source | Area |
|---|---|---|---|
| RX 29 (dragon, right arm) | body paint | RX'Overlays, `RX ArmR Dragon.dds`, 4K | body |
| RX 177 | hand paint | RX'Overlays, `RX Hand.dds`, 2K | hands |
| Simple Toenail Polish | foot paint | Simple Nail Polish, `SimpleToenailPolish.dds` | body |
| SDZ21 Lovely Makeup 3 Eyeliner 2 Facepaint | face paint | Lovely Makeup 3, 4K | face |
| SDZ21 Lovely Makeup 3 Eyeshadow 3 | warpaint | Lovely Makeup 3, 4K | face |
| SDZ21 Lovely Makeup 3 Lips 1 | warpaint | Lovely Makeup 3, 4K | face |

- [ ] **Step 1: Write `testpaints.py`.** Bake the maps at 4096 (`R` in `bake.py`/`bake2.py`; the 600-texel triangle limit becomes 1200), run head, hands, feet and torso at the same time. The body file is torso plus feet. Fill 8 texels beyond the UV islands with the nearest colour, so mip levels do not bleed. Write PNG, encode with `Texconvx64.exe -f BC7_UNORM -m 0`, size as the source, hands twice that (at most 4K). The mod files are only read.
- [ ] **Step 2: Run it.** Expected: six `.dds`, each found again by `NormalizeTexturePath` of the path the mod registers (compare by script with the paths in its `.psc`/`.pex`).
- [ ] **Step 3: Look at them** on the UBE mesh in Blender: arm, hand, foot, head only. Expected: like the probe's picture, no seam lines.
- [ ] **Step 4: Add the checklist** to `docs/TESTING-pending.md`, section "Paints test build":

  - PT1: UBE on, choose each of the six in RaceMenu and give it a colour with full strength. Does it jump to the right place, and how fast?
  - PT2: Change only the colour, then the paint: still right?
  - PT3: Close RaceMenu: does the makeup jump for a few seconds and come back right?
  - PT4: "UBE Body" 0: tattoos sit right on the normal body. Back to 1: right again.
  - PT5: Save, quit, load: right again without touching anything.
  - PT6: First person: arm and hand right.
  - PT7: Undress, change armour, change cell: paints stay, no stutter.
  - PT8: Set `[Paints] bEnabled=0`, load the save from PT5: all paints are the originals, none purple.

- [ ] **Step 5: `docs/STATUS.md`**: one item with spec, plan and "test build, off by default".
- [ ] **Step 6: Commit** `docs(paints): test build checklist`.

### Task 6: Review

- [ ] **Step 1: Build** once more from a clean `build\UBESlider.dll`; `sh tools/privacy-check.sh`: `CLEAN`; `git diff --stat 30a66ab -- core cli gui`: empty.
- [ ] **Step 2: One fresh reviewer** over all commits of this plan with this file, the spec and the Review Focus. Important findings: test first, then fix.

## After the plan: installing (needs the user's yes)

Report to the user, tell the project lead, check that the instance is not in use, then into `mods\UBEComp`: new `UBESlider.dll` and `.pdb`, the six files, and `[Paints] bEnabled=1` added to the installed ini. The installed DLL, PDB and ini and the preset folder `overwrite\SKSE\Plugins\CharGen\Presets\deadra-seducer` go to `H:\SotN-Rollback\ube-paints-test` first. Undo: copy the three back, remove `mods\UBEComp\textures\!ubegen\paints`, and search the presets for `!ubegen\\paints`: a hit gets its original path back (the part behind `face\\`).

| Result | What follows |
|---|---|
| PT1 to PT9 pass | plan for the converter |
| Overlays fail, tint layers pass | ask the user about approach C for overlays |
| Tint layers fail, overlays pass | ask the user about a first version without warpaint and makeup |
| A stored path is one of ours | fix before anything else: the save must stay clean |

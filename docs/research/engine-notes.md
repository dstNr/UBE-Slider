# Engine notes (research for plan 2)

Conventions:
- **[V]** means verified: I read it in the cited source, or I checked the bytes / data myself.
- **[I]** means inference: my reading or design suggestion, not proven.
- **needs in-game check** marks anything that only a game run can settle. Each one comes with a test proposal.
- IDs are written as `RELOCATION_ID(SE, AE)`, exactly as they appear in the cited source. Where no ID was found, the notes say so.

Sources used (short names in the text):

| Short | Repo / location | Revision |
|---|---|---|
| CL | github.com/alandtse/CommonLibSSE-NG | tag v7.5.4, commit c5424463bba9af0d75cde8640ba7ddd4cacb9e39 |
| RCS | github.com/shuc1/race-compatibility-skse | a294d9eb098ba38eecd695b52347c5cb63459645 |
| DAV | github.com/Exit-9B/DynamicArmorVariants (the brief's Parapets URL is a 404; Exit-9B is the live repo) | 9c805c3b935254a684862f10d5596fc1640409e1 |
| DAV-1.7.99 | github.com/Juan-MZ/DynamicArmorVariants-1.7.99-Patch | fdbce2ac (HEAD at time of reading) |
| RSW | github.com/Nightfallstorm/RaceSwapper | ce58ac4d4c19e38dc05a5e10a5a935d88594d3b3 |
| SKEE | github.com/expired6978/SKSE64Plugins (skee64 = RaceMenu's DLL) | 9ebcb733e17be695f994cd2e9cc383043446bc02 |
| SKSE | github.com/ianpatt/skse64 | 25b72352adb6543fa6d0bd3795780672b2e238e0 |
| BS | github.com/ousnius/BodySlide-and-Outfit-Studio | 3f6bd6557d8934f921fca0b4382b2394e36e33e9 |
| MP | github.com/gabriel-andreescu/MyPreciouses | 63217565 |
| FR | github.com/maartenharms/fitting-room | 8717ae7a |
| RM-psc | Papyrus sources extracted read-only from RaceMenu 0.4.19.16 `RaceMenu.bsa`, in the user's MO2 list "NYA" (`<MO2 instance>\mods\...`) | installed version |

Local test binaries, read only and never executed:
- `SkyrimSE.exe` 1.6.1170.0, from the NYA list's `<game root>` (its stock game folder). It has its own Address Library v2 file.
- `SkyrimSE.exe` 1.7.104.0, from a separate Steam install (`<Steam game root>`). It has an Address Library v5 file (`versionlib-1-7-104-0.bin`).

The byte checks below come from a small Python script. It decodes the Address Library format per CL `src/REL/IDDB.cpp:274-301` (v5) and `:383-468` (v2), then maps each RVA to a file offset using the PE section table.

---

## §1 Armor addon selection (Spec A, ArmorSelect stage 1)

### Which function picks the ArmorAddon?

The chain is `TESObjectARMO::InitWornArmor` → for each addon: race check → `TESObjectARMA::InitWornArmorAddon`.

| Function | Signature | ID (SE, AE) | Source |
|---|---|---|---|
| `TESObjectARMO::InitWornArmor` | `void(TESObjectARMO*, Actor*, BSTSmartPointer<BipedAnim>*)` | `RELOCATION_ID(24232, 24736)` | [V] CL `src/RE/T/TESObjectARMO.cpp:36-41`. DAV `src/RE/Offset.Ext.h` labels AE 24736 as "TESNPC::InitWornForm". |
| `TESObjectARMA::InitWornArmorAddon` (RSW calls it `addToBiped`) | `(TESObjectARMA*, TESObjectARMO*, BSTSmartPointer<BipedAnim>*, SEX)` | `RELOCATION_ID(17361, 17759)` | [V] CL `src/RE/T/TESObjectARMA.cpp:71-76`; RSW `src/hooks/LoadTESObjectARMOHook.h` |
| Engine race check, `TESObjectARMA::IsValidRace` / "HasRace" | `bool(const TESObjectARMA*, const TESRace*)` | `RELOCATION_ID(17359, 17757)` | [V] RCS `rcs/src/Hook.cpp` (struct `TESObjectARMA::IsValidRace`); DAV `Offset.Ext.h` (AE 17757 "HasRace") |
| Per-armor "add armor to biped for race" (callee of the call site below) | `void(TESObjectARMO* armor, TESRace* race, BipedAnim** biped, bool isFemale)` | **SE: no ID found.** AE: the call target resolves to ID **17792** in the 1.7.104 Address Library. | [V] RSW `LoadTESObjectARMOHook.h` gives the signature and captures the callee from the E8 call instead of using an ID. The AE ID 17792 is my own reverse lookup of the call target (see the byte check below), not a name from any project. |

Notes:
- CL's `TESObjectARMA::IsValidRace`, `TESObjectARMO::GetArmorAddon` and `GetArmorAddonByMask` are C++ re-implementations. They never call into the engine, so hooking them has no effect on the game. [V] CL `src/RE/T/TESObjectARMA.cpp:13-46`, `src/RE/T/TESObjectARMO.cpp:12-34`.
- On the 1.7.104 exe, the entry of AE 17757 reads `mov rax,rcx; test rdx,rdx; je …; mov r8,[rdx+0x440]`. Offset 0x440 is `TESRace::armorParentRace` (CL `include/RE/T/TESRace.h`). [V] by byte check. This is consistent with "addon race or the race's armor race".

### Can a detour substitute the race for the player only?

Yes, but not at IsValidRace.

**Do not detour IsValidRace.** [V] It receives no actor. [V] RCS overwrites the function entry with a 14-byte absolute `jmp` (`write_jump_to_thunk`, RCS `rcs/include/Hook.h`) and in its non-Detours build never calls the original.
- RCS is installed in NYA: Race Compatibility SKSE 2.4.0, non-Detours build. [V] `race-compatibility.dll` has no "Using Detours" string but does contain "Installed hook for TESObjectARMA::IsValidRace".
- RCS installs the hook only when armor proxies exist, and NYA ships `SKSE\Plugins\rcs\UBE-*.json` with proxies (e.g. `00UBE_NordRace` proxies `NordRace`).
- A second entry patch would therefore either be overwritten or overwrite RCS.

**Recommended hook: RSW's call-site hook.**
- [V] RSW `src/hooks/LoadTESObjectARMOHook.h` hooks the call `stl::write_thunk_call<5>` at `RELOCATION_ID(24232, 24736)` + `VariantOffset(0x302, 0x302, 0x302)` (SE, AE, VR offsets).
- The callee gets the race explicitly. The actor is available as `(*biped)->actorRef` (`BipedAnim::actorRef` at 0x2770, CL `include/RE/B/BipedAnim.h`).
- Inside the thunk: if the actor is the player and UBE mode is on, call the original with the UBE race. Otherwise pass the race through.
- RSW's replacement also loops over `addon->race` and `additionalRaces` itself, then calls `RELOCATION_ID(17361, 17759)` directly. That bypasses IsValidRace and therefore RCS. Prefer calling the captured original with a swapped race, so RCS proxies keep working. [I]
- The same callee is reached from other call sites, all with an explicit race [V] RSW:
  - `RELOCATION_ID(24233, 24737)+0x78`
  - `RELOCATION_ID(24237, 24741)+0xEE`
  - skin: `RELOCATION_ID(15499, 15676)` + `VariantOffset(0x173, 0x359, 0x173)`, signature `(TESObjectARMO* skin, TESRace*, BipedAnim**, bool)`

Hook all four sites so that the worn armor and the naked skin (§6) agree. [I]

**Byte check on 1.7.104.0** [V] (Address Library v5 → exe file bytes):

```
24736+0x2F0: 44 8b 49 38 41 83 e1 01 48 8b 91 58 01 00 00 48 8b cd e8 59 a7 eb ff
24736+0x302: e8 59 a7 eb ff -> rva 0x27eae0 = ID 17792
24737+0x78 : e8 .. -> ID 17792
24741+0xEE : e8 .. -> ID 17792
15676+0x359: e8 .. -> ID 17792
```

- All four sites are intact `E8` calls to the same function on 1.7.104.
- The +0x2F0 sequence matches RSW's "original bytes" pattern for DAV coexistence, except the rel32 (`79 44 ec ff` in RSW, from an older build). The operands decode as:
  - `r9d = [rcx+0x38] & 1` (isFemale)
  - `rdx = [rcx+0x158]` (TESNPC race)
  - `rcx = rbp` (armor)
- On 1.6.1170.0 the bytes at the same RVAs are not code. That `.text` is encrypted on disk (Steam DRM) and only decrypted at runtime, so **1.6.1170 could not be verified statically**.
- Plan rule: verify at runtime before patching. Check that the byte at the site is `0xE8`; if not, log and skip the feature. Never patch blind. [I]

### DAV coexistence

DAV is installed in NYA. [V] DAV `src/main/Patches.cpp` `WriteInitWornPatch`:
- NOPs 0x17 bytes at AE `24736+0x2F0`.
- Writes `mov rdx,r13; mov rcx,rbp; call <DAV InitWornArmor>`. That function loops the addons with HasRace and calls InitWornArmorAddon (`src/main/Hooks.cpp:14-35`).
- With DAV loaded, the E8 at +0x302 no longer exists in memory.

[V] RSW `InstallForDAVAndDDNG` handles this case:
- It reads DAV's target from the `mov`/`call` at +0x8.
- It restores the original bytes and puts its thunk at +0x12 (= +0x302).
- It calls DAV with the actor's race temporarily swapped (`CallAttachToBipedDAV`).

Copy this approach (rewrite it, do not copy the code; RSW's licence was not checked). [I]

DAV-1.7.99 changes only CMake/PCH/SKSEPlugin/WornFormUpdater and keeps the offsets. So DAV's +0x2F0 patch is meant to apply on 1.7.x [V by diff]. The byte check above agrees.

**needs in-game check (P-A1):** with UBE mode on and DAV + RCS loaded:
1. Equip a vanilla cuirass that has a UBE AA (e.g. Iron Armor).
2. Check that the UBE AA is used (UBE mesh visible, 1st and 3rd person).
3. Check that an NPC Nord wearing the same armor still gets the vanilla AA.
4. Repeat with DAV's variant (e.g. a DAV "toggle hood" armor) to confirm both run.

---

## §2 Armor addon model path (stages 2–3)

### Where is the model path read?

- [V] `TESObjectARMA::bipedModels[2]` at 0x50 and `bipedModel1stPersons[2]` at 0xC0, both `TESModelTextureSwap` (CL `include/RE/T/TESObjectARMA.h:60-61`).
- [V] `TESModel::model` is a `BSFixedString` at 0x08, with virtual `GetModel()` at vfunc 04 (CL `include/RE/T/TESModel.h:29-34`).
- [V] InitWornArmorAddon fills a `BIPOBJECT { TESForm* item; TESObjectARMA* addon; TESModel* part; … }` slot (CL `include/RE/B/BipedAnim.h:21-35`). `part` points at the ARMA's `bipedModels[sex]` or the 1st-person counterpart.
- [V] The path is read and loaded later in `BipedAnim` attach code:
  - "AttachBipedObject" / "ApplySkinnedObject" = `VariantID(15534, 15711, 0x1DB680)` (MP `src/native/Hooks.cpp:629-638`). SKEE hooks the same function at its entry (Write6Branch, comment "15711") as `AttachBipedObject(Biped*, NiNode* root, UInt32 bipedIndex, …)` (SKEE `skee64/SKEEHooks.cpp:121,165,329-340,1397-1418`).
  - "CreateArmorNodes" / "AttachArmor" = `RELOCATION_ID(15535, 15712)`. This ID is cited by MaterialSwapperFramework (`Offset.h`), EngineFixes and EquipmentToggle; I did not re-read each repo line by line.
  - The model itself goes through `BSModelDB::Demand` = `RELOCATION_ID(74040, 75782)` (CL `src/RE/B/BSModelDB.cpp:10`). That function is global and has no actor context.
- 1.7.104 entry bytes of AE 15711: `48 8b c4 44 88 48 20 …`. This is a normal prologue, not patched on disk [V], but SKEE patches it in memory at runtime.

### Smallest hook for "different path, player only, incl. 1st person"

[I] Do not add a new path hook. Reuse the §1 call-site thunk instead. When the player gets a UBE race AA whose mesh is missing or whose path must change, two options:

- (a) **Shadow ARMA (preferred).** Create a runtime clone of the ARMA once per source ARMA via `IFormFactory` (CL `RE::IFormFactory::GetConcreteFormFactoryByType<TESObjectARMA>()`).
  - Set its `bipedModels`/`bipedModel1stPersons` paths.
  - Make the per-armor callee see the clone. This only works if we do the addon loop ourselves (RSW style) and call `RELOCATION_ID(17361, 17759)` with the clone.
  - This covers 3rd and 1st person, because both models live on the ARMA.
- (b) After the original call returns, rewrite `BIPOBJECT::part` for the slots it filled to a `TESModel` that we own.
  - This is smaller, but needs separate 1st-person handling (the 1st-person biped has its own BipedAnim), and it relies on part not being cached elsewhere.

Avoid hooking 15711 or BSModelDB: SKEE already hooks 15711, and BSModelDB is global with no actor.

**needs in-game check (P-A2):** in UBE mode, equip an armor that we redirect via (a), then toggle 1st/3rd person and reload the save. Expected: the redirected mesh shows in both views. Log the path seen in the thunk for comparison.

### Does a mesh path exist (loose or BSA)?

- [V] `RE::BSResourceNiBinaryStream stream(path); stream.good()`. The ctor is `RELOCATION_ID(69636, 71014)` (CL `src/RE/B/BSResourceNiBinaryStream.cpp:62`). It goes through the BSResource locator, so it finds loose files and archive entries alike.
- Used the same way in:
  - RSW `src/RaceSwapDatabase.h`
  - doodlum/skyrim-community-shaders `WeatherUtils.cpp`, which comments that BSA-packed textures count as present
- The path must include the `meshes\` prefix. ARMA record paths have no prefix and usually name the `_1.nif` weight variant; the engine derives `_0`.
- Normalise (lower-case, backslashes) and cache the result per path. [I]

---

## §3 Skin slots (Spec A, P1)

### Does slot-32 armor hide a skin ArmorAddon with mask 32+53?

[V] No source I read states the rule explicitly.
- RSW `GetCorrectBipedSlots` rewrites `armor->bipedModelData.bipedObjectSlots` in memory because slot overlap decides what is shown.
- DAV replaces `InventoryChanges::GetWornMask` (AE `16044`, DAV `Offset.Ext.h`). This is the function that builds the worn slot mask the biped uses.

From the biped code paths I read, the engine appears to hide a skin addon only when a worn item claims **one** of its slots (any overlap), not all of them. If so, slot 32 alone already hides a 32+53 torso. That is an inference, not verified. [I]

**needs in-game check (P1):**
1. In UBE mode, naked, look at the torso.
2. Equip a body armor whose ARMO **and** AA use slot 32 only (e.g. vanilla Iron Armor without a UBE AA, or any 3BA outfit that does not use 53). Check for the UBE torso clipping through.
3. Equip an outfit that uses 32+53 and one that uses 53 only (e.g. a UBE "revealing" outfit if available).
4. Expected if "any overlap" is true: the torso is hidden in steps 2 and 3, and Task 9 step 5 (`EffectiveSlots`) is not needed.

### Where to adjust the effective mask for the player only

Only if P1 fails. [I] Two places, in order of preference:
- (1) In the §1 thunk for the player, temporarily OR 53 into `armor->bipedModelData.bipedObjectSlots` around the original call, then restore it. This is RSW's pattern, made temporary.
- (2) `InventoryChanges::GetWornMask` (SE ID not found in DAV; AE `16044`). DAV already replaces it, so a second hook there is a conflict risk. Avoid it.

---

## §4 Tints (Spec A, TintSwap, P2)

### TESRace::FaceRelatedData layout (CL `include/RE/T/TESRace.h:197-286`) [V]

| Off | Member |
|---|---|
| 0x00 | `availableMorphs[4]` |
| … | `numFlagsSet` |
| 0x90 | `BSTArray<TintAsset*>* tintMasks` |
| 0x98 | `faceDetailsTextureSets` |
| 0xA0 | `defaultFaceDetailsTextureSet` |
| 0xA8 | `presetNPCs` |
| 0xB0 | `availableHairColors` |
| 0xB8 | `defaultHairColor` |
| 0xC0 | `BSTArray<BGSHeadPart*>* headParts` |

`TintAsset`:
- `texture` is a `TintLayer`:
  - `uint16 index`
  - `skinTone`
  - `TESTexture file` at 0x08
  - `BGSColorForm* presetDefault`
- `presets` has `colors`, `defaultValues` and `indices`.

`TESRace` members: `faceRelatedData[2]` (one pointer per sex) at 0x4A8 (line 352), `armorParentRace` at 0x440, `skeletonModels` at 0x098.

### PlayerCharacter::tintMasks: paths or indices?

[V] It stores pointers.
- `PlayerCharacter::tintMasks` is a `BSTArray<TintMask*>` at SE 0xB10 / AE 0xB18, plus `overlayTintMasks*` at SE 0xB28 / AE 0xB30. `GetTintList()` prefers the overlay (CL `src/RE/P/PlayerCharacter.cpp:175-183`).
- `TintMask { TESTexture* texture; Color color; float alpha; Type type }` (CL `include/RE/T/TintMask.h`) holds a **pointer** to a `TESTexture`, not an index or a path.
- [V] SKSE `SetNthTintMaskTexturePath` writes `tintMask->texture->str = path` (SKSE `skse64/PapyrusGame.cpp:454-471`). So writing a path through a mask mutates whatever TESTexture it points to. If that TESTexture is the race's `TintAsset::file`, the change hits every actor of that race. [I]

Accessors:
- [V] `GetTintMask` = `RELOCATION_ID(39612, 40698)` and `GetNumTints` = `RELOCATION_ID(39614, 40700)` (CL `PlayerCharacter.cpp`).
- Unverified third-party data, labelled "measured in Ghidra" in FR `src/MakeupApi.cpp`:
  - face tint regeneration: `RELOCATION_ID(51521, 52396)`
  - overlay accessor SE 39339 / AE 40410
  - overlay installer 39338 / 40409
  - tint job filer `RELOCATION_ID(26454, 27040)`
  - FR also states that `TESNPC::SetRace` destroys the overlay and keeps the old list with only the skin tone replaced
  - Treat all of this as leads, not facts.

What happens on load (P2):
- [V] UESP's save format page lists the player's face change flag as unknown ("var ?"), so the save format does not tell us whether masks are saved as race indices or paths.
- [V] RaceMenu re-applies tints itself, which partly masks the engine behaviour:
  - RM-psc `RaceMenu.psc` `SaveTints` (lines 344-361) stores type, colour and **texture path** per index when the menu closes.
  - `OnGameReload` and `On3DLoaded` (lines 202-239, 327-341) write them back via `Game.SetNthTintMaskTexturePath` / `SetNthTintMaskColor`.
  - [I] So with RaceMenu installed, the player's tints after load come from RaceMenu's saved paths. That rewrite goes through the pointer, i.e. into whichever TESTexture the mask points at.

**needs in-game check (P2):**
1. In UBE mode, apply a warpaint whose texture differs between the vanilla race and the UBE race.
2. Save, quit to desktop, load.
3. Log for each `GetTintMask(i)`: the `texture` pointer, its path, and whether it equals `&race->faceRelatedData[sex]->tintMasks[k]->texture.file` for the vanilla race or the UBE race. Do this before and after RaceMenu's `OnGameReload`.
4. Repeat with UBE mode off.
5. The result decides whether TintSwap must remap pointers on load (Task 7 step 3) and whether `SetNthTintMaskTexturePath` aliases race data.

### Which call regenerates the face tint?

- [V] SKSE `UpdateTintMaskColors` queues a task that calls `UpdateSkinColor()` + `UpdatePlayerTints()` (SKSE `skse64/InternalTasks.cpp:97-101`). SKSE `GameData.cpp` holds only an absolute address (0x0096BE70) for UpdatePlayerTints, so **no Address Library ID was found in SKSE**.
- In CL, `Actor::UpdateSkinColor` / `UpdateHairColor` are C++ re-implementations (CL `src/RE/A/Actor.cpp:1430-1484`).
- Candidate from FR (unverified): `RELOCATION_ID(51521, 52396)`.
- Simplest safe route: call SKSE's Papyrus `Game.UpdateTintMaskColors()` from our script, or let RaceMenu do it, instead of calling an engine ID. [I]

A pointer-swap alternative, with no tint copying, appears in RSW `src/hooks/GetFaceRelatedDataHook.h`:
- `RELOCATION_ID(24226, 24730)+0x8B/0x5A`
- `GetFaceRelatedDataHook2` at `RELOCATION_ID(26258, 26837)+0x95/0x7D` temporarily swaps `race->faceRelatedData[sex]`

[V] for what RSW does; whether it suits TintSwap is my inference.

---

## §5 RaceMenu (P3, P4)

### Slider API (RM-psc `RaceMenuBase.psc`, RaceMenu 0.4.19.16) [V]

- `Scriptname RaceMenuBase extends Quest`, with `int Property CATEGORY_BODY = 4`.
- Request event: `Event OnSliderRequest(Actor player, ActorBase playerBase, Race actorRace, bool isFemale)`.
- Add a slider:
  - `Function AddSliderEx(string name, string category_key, string callback, float min, float max, float interval, float position, int section = 0, int priority = 0)`
  - older form: `Function AddSlider(string name, int section, string callback, float min, float max, float interval, float position)` with `section = CATEGORY_BODY`
- Receive changes: `Event OnSliderChanged(string callback, float value)`. Update with `SetSliderParameters(callback, min, max, interval, position)`.
- Mod events used: `RSM_Initialized`, `RSM_Reinitialized`, `RSM_SliderChange`, `RSM_LoadPlugins`, `RSM_CategoriesInitialized`. `OnMenuReinitialized` calls `OnResetMenu` + `OnSliderRequest`. `GetScriptVersionRelease()` returns 7.

### Making RaceMenu re-read head parts and tints (P3)

- [V] Scaleform `ReloadSliders` calls `raceMenu->LoadSliders(playerBase, 0)` + `QueueNiNodeUpdate` (SKEE `skee64/ScaleformCharGenFunctions.cpp:320-333`, registered in `skee64/main.cpp:493`).
- [V] RaceMenu's `OnMenuReinitialized` (RM-psc `RaceMenu.psc`) runs `SaveHair`, `SaveTints`, `UpdateColors`, `UpdateOverlays`.
- There is no Papyrus or C++ plugin API to force a reload from outside. [I] Two routes:
  - If the swap happens while the menu is closed, RaceMenu reads fresh data next time it opens.
  - If it happens while the menu is open, send the `RSM_Reinitialized` path by having the menu reinitialise (e.g. our slider callback triggers a race refresh).

**needs in-game check (P3):** toggle UBE mode with RaceMenu open (via our body slider) and with it closed, then check that the head-part lists (hair, brows) and the tint list show the target race's entries.

### races.ini cross-plugin path (P4): resolves; no copy needed

- [V] `FaceMorphInterface::LoadMods` iterates the **active** mods. For each, it uses fixed path `Meshes\` + `actors\character\FaceGenMorphs\` and mod path `<plugin>\` (SKEE `skee64/FaceMorphInterface.cpp:517-534`; `SLIDER_MOD_DIRECTORY` in `FaceMorphInterface.h:28`).
- [V] In `ReadRaces`, a file entry starting with `:` clears the mod path (lines 796-809).
- [V] Races are matched by EditorID (`skee64/FileUtils.cpp:114`), and `ForEachMod` covers only active mods (`FileUtils.cpp:255`).
- Result: a line `NordRace = :UBE_AllRace.esp\sliders\<file>.ini` in `meshes\actors\character\FaceGenMorphs\UBEComp.esp\races.ini` resolves to UBE's own file. No copy, no licence question.

### Resetting face morphs / sculpt

- [V] No Papyrus or `IPluginInterface` call for sculpt or morph erase exists. Only the Scaleform function `ClearSculptData` exists (SKEE `main.cpp:539`).
- [V] RaceMenu's own preset-apply sequence (SKEE `skee64/PresetInterface.cpp:1529-1602`):
  1. `SetRace`
  2. face morph presets/options
  3. `EraseSculptData` / `EraseMorphData` (internal `g_morphInterface`)
  4. copy the race's chargen `headParts` into the NPC
  5. `ChangeHeadPart`
  6. `MarkChanged(0x800)`
  7. `SetSkinFromTint`
  8. `QueueNiNodeUpdate`
- [V] Slider morphs are keyed per race (SKEE `SKEEHooks.cpp:824`, `GetSliderByIndex(player->race)`), so a race switch already selects another morph set.
- Vanilla morphs can be reset from Papyrus with `ActorBase.SetFaceMorph` / `SetFacePreset` (RM-psc `RaceMenu.psc:364-401` uses them).
- The interface exchange message is `kMessage_ExchangeInterface = 0x9E3779B9` (SKEE `IPluginInterface.h:42-50`). Its interfaces do **not** expose a sculpt erase.

[I] v1: reset only the vanilla morphs via Papyrus and leave sculpt data. Mark it as a known limit.

Caveat: UBE ships its own `skee64.dll` (2,007,552 bytes) in `<repo>\testdata\ube\1skse\SKSE\Plugins`, which differs from RaceMenu 0.4.19.16's (2,491,392 bytes). I did not analyse it. The plan must decide which one wins in the load order.

---

## §6 Head parts and skin (BodySwap)

CL members and IDs [V]:

`TESNPC` (CL `include/RE/T/TESNPC.h:271-301`):

| Off | Member |
|---|---|
| 0x1E8 | `originalRace` |
| 0x1F0 | `faceNPC` |
| 0x210 | `farSkin` |
| 0x238 | `headParts` (`BGSHeadPart**`) |
| 0x240 | `numHeadParts` (`int8`) |
| 0x246 | `bodyTintColor` |
| 0x258 | `faceData` |
| 0x260 | `tintLayers` |

Functions:

| Function | ID (SE, AE) | Source |
|---|---|---|
| `TESNPC::ChangeHeadPart` | `RELOCATION_ID(24246, 24750)` | CL `src/RE/T/TESNPC.cpp:55` |
| `TESNPC::HasOverlays` | `(24274, 24790)` | CL `src/RE/T/TESNPC.cpp:214` |
| `TESNPC::SetSkinFromTint` | `(24206, 24710)` | CL `src/RE/T/TESNPC.cpp:282` |
| `Actor::DoReset3D(bool)` | `(39181, 40255)` | CL `src/RE/A/Actor.cpp` |
| `AIProcess::Update3DModel_Impl` | `(38404, 39395)` | CL `src/RE/A/AIProcess.cpp:343-355`; reached via `Actor::Update3DModel()`, which also sends an NiNodeUpdateEvent |
| `Actor::SwitchRace` | `(36901, 37925)` | CL `src/RE/A/Actor.cpp` |
| `BSFaceGenManager::PrepareHeadPartForShaders` | `(26259, 26838)` | CL |

- **RemoveHeadPart: no ID found** in CL.
- `BGSSkinForm::skin` (`TESObjectARMO*`) is at 0x08. The default head parts are in `TESRace::FaceRelatedData::headParts` (§4).
- SKSE `RegenHead` task: `FaceGen::RegenerateHead(faceNode, facePart, npc)` (SKSE `skse64/InternalTasks.cpp:128`).
- SKEE's RegenerateHead / UpdateHeadState addresses (SKEE `SKEEHooks.cpp`) have only AE IDs in comments (24724, 24731, 24732, 24725, 26831, …) and **no SE IDs**.

Rebuild call [I]:
- Mirror RaceMenu's sequence (§5): swap head parts (`ChangeHeadPart` per part), `SetSkinFromTint`, then `Actor::DoReset3D(true)` for a full body and head rebuild on the main thread via `SKSE::GetTaskInterface()->AddTask`.
- `Update3DModel()` is lighter, but does not rebuild the FaceGen head.

**needs in-game check (P-A6):** after a swap, compare `Update3DModel` with `DoReset3D(true)`: head mesh, neck seam and skin colour must match the new race; repeat in 1st person.

**P7 (Racial Skin Variance – SPID):** not installed in NYA (no matching mod folder), so it cannot be tested here. Test proposal unchanged from the plan (with and without "Player Vanilla").

---

## §7 UBE scripts (P5)

Analysed with my own Python `.pex` disassembler (string table plus call/propset trace). No external decompiler was run. [V]

- **`UBE_<Race>RaceController extends Quest`**:
  - `OnInit` sets properties `NewArgonian … NewWoodElfVampire` on a `raceController` property of type `genericracecontroller` (the legacy Race Compatibility script) to the `HeadParts<Race>_UBE` / `_Vampire` FormLists, then calls `raceController.proxyRaces()`.
  - It has no actor logic and no SKSE natives. `RegisterCustomRaceScript` is the stock RC template (named "YgNord").
  - In NYA, `genericracecontroller.pex` is absent because RCS replaces RC, so the property is probably None and the calls are no-ops. [I]
  - Nothing breaks if the player is not the UBE race.
- **`UBE_RaceMenuMorphs extends RaceMenuBase`**:
  - Body sliders through NiOverride `SetBodyMorph` / `ClearBodyMorph` / `UpdateModelWeight`, with keys `rsm_bodymorph_UBE*`. Presets go through JsonUtil and menus through UIExtensions.
  - It has **no race checks**, so it works on a vanilla-race player.
- **`UBE_NailOverlaysBasic`**: adds face, hand and feet paint overlays. No race dependency seen.
- **`UBE_TNG_53Q`**: adds `Spell53` to the player on init and on load. It is relevant to slot 53 (§3). [I] The spell's effect was not analysed.

---

## §8 BODYTRI (B5)

[V] BS `src/program/BodySlideApp.cpp:4497-4516`:
1. `triPath = GetOutputFilePath() + ".tri"`, where `GetOutputFilePath() = outputpath + PathSepStr + outputfile` (BS `src/components/SliderSet.cpp:652`).
2. Repeated slashes are collapsed to a single `\`.
3. The regex `.*meshes\\` (case-insensitive, greedy) is removed.

`SetTriData` (lines 5680-5715) removes every existing BODYTRI block and adds one `NiStringExtraData` named `BODYTRI` to the first shape that has vertices (the root node for FO4).

**String:** relative to `meshes\`, **without** `meshes\`, backslashes, no `_0`/`_1` suffix. Confirmed on real outputs in NYA, e.g. `3td\[3TD] Silver Knight\armor.tri` and `actors\character\character assets\1stpersonfemalebody.tri`.

---

## §9 3BA detection (B4)

Sample from all NYA mods with `CalienteTools\BodySlide\SliderSets\*.osp` [V]:
- 7,073 slider sets.
- 3,844 sets from 221 mods are named 3BA/3BBB with more than 20 sliders.
- 546 sets from 20 mods are CBBE-only.

**There is no slider that is present in all 3BA projects and absent from all CBBE projects.** Every `_v2` slider also appears in the CBBE 2.0.2 projects installed in NYA (e.g. `MuscleBack_v2` in 128 "CBBE Vanilla" sets).

Best positive markers (0 % of CBBE-only sets):

| Slider | Share of 3BA sets |
|---|---|
| `Labiaprotrude` | 37.8 % |
| `ClitSwell_v2` | 36.2 % |
| `Clit` | 35.4 % |
| `Labiaprotrudeback` | 30.1 % |
| `AnalTexPos_v2` | n/a |
| `AnalTexPosRe_v2` | n/a |

- Matching any one of these gives 39.8 % recall with 0 % false positives.
- A shape named `3BA`, `3BA_Anus` or `3BA_Vagina` gives 29.1 %.
- Either signal (slider or shape) gives 42.1 % with 0 % false positives.
- Among sets that contain a 3BA body shape (1,189 sets / 212 mods), these appear in ≥ 98 % of sets: `MuscleBack_v2` 99.8 %, `BreastsConverage_v2` 99.7 %, `BackWing_v2`, `Clavicle_v2`, `BreastsPressed_v2`. They appear in 0 % of the (small: 60 sets / 4 mods) CBBE-body set group. They are not exclusive across the full CBBE sample, though.

Proposed `k3baSliders` (exact names):

```
Labiaprotrude, Labiaprotrudeback, Clit, ClitSwell_v2, AnalTexPos_v2, AnalTexPosRe_v2
```

AutoConvert rule [I]:
- An armor is 3BA when any shape is named `3BA*`, or its project has one of `k3baSliders`, or a body shape has 18,436 vertices.
- Otherwise do not convert (unknown body) and log it.

Vertex counts of the shape named "3BA" in source NIFs [V]:

| Vertices | NIFs |
|---|---|
| 18,436 | 962 |
| 1,856 | 92 |
| 19,787 | 11 |

Other counts were rare. CBBE body shapes for comparison: 13,554, 1,760, and a Labia shape with 1,435. Cut bodies differ, so vertex count is only a hint.

**Concern:** project-based detection reaches only about 42 %. Many built 3BA outfits ship without an .osp, or have one without the genital sliders. B4 needs the NIF-side signals (shape name, vertex count) as the main test, not the slider list.

---

## §10 Head part model loading: where to swap the eye mesh (plan 3)

Extra sources for this section:

| Short | Repo / location | Revision |
|---|---|---|
| SKEE-SE | github.com/expired6978/SKSE64Plugins, `skee/SKEEHooks.cpp` at "Refactor various things" (last pre-AE commit, runtime 1.5.97) | 4cf6d628e7a74e1204fc5bdc0fc4885de6481a03 |
| SKSE | as in the table at the top; its `CURRENT_RELEASE_RUNTIME` is 1.7.104 (`skse64_common/skse_version.h:65`), so its addresses are 1.7.104 RVAs | 25b72352 |
| VRAL | github.com/alandtse/skyrim_vr_address_library, `se_ae.csv`, `se_ae_offsets.csv` (SE ID → 1.5.97 address, plus the few SE↔AE pairs it knows) | 3623ffd2e5a726ee5e4f3492ac36e2c77adbe6ca |
| ALDB | github.com/meh321/AddressLibraryDatabase, `skyrimae.rename` (AE ID → class name) | 0379cb6fdaa0d68e69ef9ad1a2d39caa6611ac91 |

Method: the call graph of the 1.7.104 exe was built from its `.pdata` function table with capstone (every 5-byte `E8`), RVAs mapped to IDs through the v5 Address Library (§1 method). "AE x+0xN" below is always that ID plus offset on 1.7.104. Names in quotes are mine unless a source is given; ALDB only knows the class for most of these IDs (`TESNPC::sub_*`, `TESRace::sub_*`, `QueuedHead::sub_*`).

### §10.1 Which function loads a head part's model?

**The chain for a head built from parts** (the player; NPCs without a FaceGen file) [V, 1.7.104 disassembly]:

```
QueuedHead vfunc 01 (AE 13092)+0x77 ┐
Update3DModel_Impl (AE 39395)+0x20B ├─> AE 24731 "build or load head"(npc, NiPointer<BSFaceGenNiNode>*, handles*)
console ModifyFaceGen (AE 23017)    ┘      +0x117 -> AE 25366 "build head from parts"   (also from AE 24740+0x37E)
                                                 +0x343 -> AE 26835 "attach head parts"(mgr, parts, faceNode, npc, bool)
                                                       +0x8A (loop) -> AE 26836 "attach one head part"   <- loads the mesh
                                                       +0xB7 -> AE 24713 UpdateNPCMorphs (SKEE hooks this call)
                                                 +0x35F -> AE 26837 -> +0x7D AE 26838 PrepareHeadPartForShaders
```

- AE 24731 is SKEE's "PreprocessedHeads" (SKEE `skee64/SKEEHooks.cpp:108`); it decides between the FaceGen file and building from parts.
- AE 26838 is CL's `BSFaceGenManager::PrepareHeadPartForShaders` (`include/RE/B/BSFaceGenManager.h:44-49`). It is also SKSE's `FaceGen::RegenerateHead` (SKSE `skse64/GameData.h:530`, address 0x433120 = AE 26838 on 1.7.104) and SKEE detours its entry (SKEE `SKEEHooks.cpp:168-170,1319`). It does **not** load geometry: it looks the part's geometry up by name (`faceNode->GetObjectByName(part->formEditorID)`, vfunc 0x150 with `part+0x118`) and sets up the shader and texture set. Its call to AE 26825 with the model path (+0xA8) only tests that a FaceGen model exists.

**AE 26836 "attach one head part"** [V]: `void (BSFaceGenManager* mgr, BSFaceGenNiNode* faceNode, BGSHeadPart* part, TESNPC* npc, bool flag)`.
- `part->GetModel()` (TESModel at `part+0x30`, vfunc 0x20) → mesh path, and `part+0xB8` (`morphs[1]`, a `TESModelTri`, CL `include/RE/B/BGSHeadPart.h:89`) → TRI path.
- +0xA4: `call AE 26825 (mgr, meshPath, triPath, NiPointer<BSFaceGenModel>* out, true, false)`. AE 26825 looks the FaceGen model up in `mgr->modelMap` by mesh path (SKSE `GameData.h:494-495` `Get/SetFaceGenModelMapEntry(meshPath, …)`) and creates it (mesh + TRI) on a miss.
- +0x124: race morph, `call AE 26882 (model, raceName, &part->morphs[0], &geometry, …)` (SKEE hooks this call: `SKEEHooks.cpp:109,1349-1350`). It yields the geometry with the morph applied.
- If that fails, +0x141 `AE 26881 (model, &geometry)` clones the plain geometry instead.
- +0x162 names the geometry `part->formEditorID`; +0x2CA `faceNode->AttachChild(geometry)` (vfunc 0x1A8).
- Return value unused by both callers. `flag`: both callers pass false (meaning not established).

So the mesh is loaded inside AE 26836, keyed by the path string that 26836 reads from the part. No E8 call receives the mesh path **and** the part or actor (variant a): the path goes to AE 26825, whose arguments carry neither. **Variant (b)** fits: AE 26836 receives `part` and `npc` as arguments.

Call sites of AE 26836 (both intact E8 on 1.7.104) [V]:

| Site | Caller does | 1.7.104 RVA, bytes | 1.6.1170 RVA (AL v2) |
|---|---|---|---|
| AE 26835+0x8A | loop over the head parts of a head built from parts | 0x432C1A `e8 81 00 00 00` → AE 26836 | 0x42B88A |
| AE 27061+0x70 | rebuild one part of an existing head | 0x43D500 `e8 9b 57 ff ff` → AE 26836 | 0x4360D0 |

- 1.6.1170: the bytes on disk are encrypted (§1). The function RVAs from the 1.6.1170 Address Library match SKEE-1170's hard-coded addresses (AE 26835 = 0x42B800, 26836 = 0x42B910, 27061 = 0x436060; SKEE `SKEEHooks.cpp:109-111`), and SKEE-1170 patches E8 calls at 26835+0xB7, 27061+0x7E and 26836+0x124. All three are E8 calls at the same offsets on 1.7.104. So the function layout is the same on both runtimes. [V for the matches; the 1.6.1170 bytes at our offsets are [I]]
- **SE: function IDs only, no offsets.** Pairs: AE 26835 = SE 26256 [V: SKEE-SE `skee/SKEEHooks.cpp:1681` hooks `0x3D24F0+0xC7`, VRAL gives 0x3D24F0 = SE 26256, SKEE-1170 hooks the same call as 26835+0xB7]. AE 27061 = SE 26466 [V: SKEE-SE `:1684` `0x3DC1C0+0x79`, VRAL 0x3DC1C0 = SE 26466]. AE 26836 = SE 26257 [I: between the verified pairs 26256/26835 and 26258/26837 (RSW, §4), sizes 0x370/0x3B0]. **The SE offsets differ from AE** (+0xC7 vs +0xB7, +0x79 vs +0x7E), and no 1.5.97 binary was available, so no SE call-site offset is known.

### §10.2 Coverage

| Case | Path to AE 26836 | Status |
|---|---|---|
| Loading a save | QueuedPlayer (AE 13111) creates the QueuedHead (vtable ref at +0x2DF); QueuedHead vfunc 01 (AE 13092)+0x77 → 24731 → 25366 → 26835+0x8A | [V] static chain; that the player takes the "from parts" branch is [I] (the player has no FaceGen file) |
| `DoReset3D(bool)` | AE 40255+0x197 → 39395 (`Update3DModel_Impl`, CL `src/RE/A/AIProcess.cpp:343-355`) +0x20B → 24731 → … → 26835+0x8A | [V] static chain, branch [I]. 1.6.1170: stack of 2026-10-17 has the return address 0x7270AC = 40255 (0x726F10) + 0x19C, so the call at +0x197 is there too [V]; SKSE's `QueueNiNodeUpdate` and SKEE hold the RVA 0x726F10 [V]. The bool only adds virtual calls before (+0x2A on 1.7.104: player vfunc +0x3F0 twice, others +0x3F8) [V]; both values reach +0x197 [V]. At +0x158 `TaskQueueInterface::ShouldUseTaskQueue` (AE 39033) may queue the call instead (AE 36947); the queue (AE 36991+0xEE5) calls 40255 again [V]. SKSE 2.2.8 replaces the call at +0x197 with its own (skse64_1_6_1170.dll+0xDEB0: calls 39395, then sends the NiNodeUpdate event) [V: disassembly, and its return address +0xDECF in the main-thread stacks of 2026-12-24]. Hooked by `BodySwap::Install` before SKSE's. Without the queue it runs on the caller's thread [V], for Papyrus natives possibly the VM's [I] |
| Other whole-head builds | AE 24740+0x37E → 25366 (from Actor AE 19743, itself called by 39395+0x2E9); console ModifyFaceGen | covered by the same site, since every build goes through 26835 |
| Head part change in the vanilla chargen menu | RaceSexMenu AE 52357+0xAB → AE 27063 "change head part"(Actor*, oldPart, newPart): removes the old part and its extra parts (AE 27062, 27064), then +0xBE (new part) and +0xE6 (its extra parts) → AE 27061(Actor*, BGSHeadPart*) → +0x70 | [V] static chain. **RaceMenu's own preview route was not traced** [I that it uses the same menu code] |
| `RegenerateHead` (SKSE Papyrus, SKSE task, SKEE) | SKSE `skse64/InternalTasks.cpp:128-136` → AE 26838 only | does not reload the mesh, so nothing to swap. Only the existence test (26825 with the original path) runs; harmless while the original mesh exists |

So both sites from §10.1 together cover the cases in which the mesh is loaded.

**Which thread rebuilds, and what the main thread does meanwhile** (1.6.1170, disassembly of 2026-12-25 [V]; all 10 rebuilds of that day's log were off the main thread [V]):
- The job manager is a `BSThread` at the pointer AE 403107: +0x58 start event, +0x60 done event, +0x68 the state asked for, +0x6C the state running. `Main::Update` (AE 36564) starts a run at +0x29F (AE 35408: both states 1) and collects it at +0xAAD (AE 35409: only if +0x6C is 1, sets +0x68 to 0, waits for +0x60 without a time limit, then sets +0x6C to 0). So +0x6C = 1 and +0x68 = 0 means that the main thread waits, or is about to with nothing in between. Same IDs, fields and order on 1.7.104 [V: disassembly of 35408, 35409 and the start call at 36564+0x29F, 2026-12-25; not run there].
- The manager thread (AE 35423) sets +0x60 only after every job of the run is done. SKSE tasks run after the wait, at +0xBA1.
- `ShouldUseTaskQueue` (AE 39033) is true while +0x6C is 1, except on the thread that holds the task queue. So during a run `DoReset3D` passes +0x158 only inside the job that works off the queue (AE 39100 -> 36998 -> 36991), and the main thread cannot return from its wait before that job ends.
- Between start and wait the main thread works on and may save: +0x825 -> 13288 -> 13363 -> 35772 -> 35727. `TESNPC::SaveGame` (AE 24777) writes the count at +0x240, then loads +0x238 and the count again for each part.


**The mesh path alone is not enough** [V for the facts, I for the conclusion]:
- TRI vertex counts: vanilla `eyesfemale.tri` / `eyesfemalechargen.tri` 176, `eyesmale*.tri` 186 (`Skyrim - Meshes0/1.bsa`); UBE `!UBE\Eyes\eyesfemale.tri` / `eyesfemalechargen.tri` 1892 (UBE mod folder). Read from the `FRTRI003` headers.
- A foreign eye part names the vanilla TRIs. AE 26836 creates the FaceGen model for the **swapped mesh with the part's own TRI path** (+0xA4). The cache is keyed by mesh path, so if the UBE eye mesh is not cached yet, the UBE mesh entry is created with a 176-vertex TRI. That entry is also used by real UBE eyes.
- Chargen morphs are applied later, outside AE 26836: AE 26833 (SKSE `FaceGen::ApplyMorph`, `GameData.h:531`) looks the model up by `part->GetModel()` (+0xAA) and applies the TRI at `part+0xE0` (`morphs[2]`) to the geometry found by name (+0xF1 → AE 26883). Callers: AE 24713 via 26832/26844 (inside 26835, +0xB7), AE 24714 (inside 27061, +0x7E), AE 26831 via 26845 (vanilla chargen sliders AE 52400–52402; SKEE's `SetMorph`, SKEE `skee64/FaceMorphInterface.cpp:1258-1264`), and SKEE directly (`FaceMorphInterface.cpp:1147-1167`, reached from SKEE's `UpdateMorph_Hooked`, `SKEEHooks.cpp:568-570`, i.e. inside 27061).
- Whether the morph code tolerates a TRI whose vertex count differs from the geometry was not established. Treat it as unsafe.

Consequence for the swap [I]: it must replace the model path **and** the three `TESModelTri` paths (`part+0x90/+0xB8/+0xE0`) with those of the target UBE eye part. It must also stay active for every call that reads them for the player:

| Wrap (E8 site) | Callee and arguments | Covers |
|---|---|---|
| W1 AE 25366+0x343 (1.7.104 0x3E8053 `e8 38 ab 04 00`) | AE 26835 `bool (BSFaceGenManager*, BSTArray<BGSHeadPart*>* parts, BSFaceGenNiNode* faceNode, TESNPC* npc, bool)` | attach (26836) + morphs (24713, SKEE `ApplyMorphs`) of every head built from parts |
| W2 AE 27063+0xBE and +0xE6 (0x43D79E `e8 ed fc ff ff`, 0x43D7C6 `e8 c5 fc ff ff`) | AE 27061 `void (Actor* actor, BGSHeadPart* part)`; it gets the face node via vfunc 0x61 (`GetFaceNodeSkinned`, CL `include/RE/T/TESObjectREFR.h:277`) and the NPC via AE 37683 | single-part rebuild (26836, 24714, 26838) |
| W3 AE 26831+0x27 (0x4329C7 `e8 d4 18 00 00`) | AE 26845 `void (TESNPC* npc, Ctx* c)`, `Ctx { BSFaceGenNiNode* faceNode; TESNPC* npc; BSFixedString* morph; float relative; }` (built at 26831+0x0D..0x22) | slider morphs on all parts (chargen menu, SKEE `SetMorph`) |

- All three are intact E8 calls on 1.7.104 [V]. W3 is hooked by HeadFit (plan 5) so parts follow a slider morph in the same frame; the hook checks the E8 and its target 26845 at install. Known conflicts: none. SKEE patches 26835+0xB7, 27061+0x7E, 26836+0x124 and the entry of 26838; RSW patches 26837+0x7D. All of these sites are different from W1–W3.
- SE: W1's function AE 25366 has no SE ID; W2's caller AE 27063 = SE 26468 [I: next ID after the 27061/26466 pair, plus a matching 0x70-byte function between them]; W3's AE 26831 = SE 26252 [V: SKEE-SE `:101` `FaceGenApplyMorph(0x3D2220)` = VRAL SE 26252, SKEE-1170 `:125` 26831]. No SE offsets.

### §10.3 Thread safety of variant (b)

The premise "NPCs with a FaceGen file never read the head part model" is **refuted** [V]:
- Every QueuedHead runs vfunc 09 (AE 13095)+0x67 → AE 26842 "queue head part files" (mgr, npc, …). For each head part, AE 26842+0x174 calls AE 14792 (`TESModel::sub_*`, ALDB) on `part+0x30`. This queues the model file.
- The player check (`formID == 7`) at 26842+0xD5 only changes which extra files are queued, and the one at 13095+0x6C only skips the FaceGen file for the player. The model request at +0x174 runs for every actor. So NPCs with FaceGen also read the model path, but only to queue a file. They never reach 26836/26833/26838.
- NPCs without a FaceGen file, and any NPC shown in a build from parts, run the full chain from §10.2.

Which thread runs QueuedHead vfunc 01/09 (and so the save-load build) was not established statically. That they run on a loader thread is [I].

If the swap writes to the shared `BGSHeadPart`, a second thread reading the same part during the wrap can therefore:
- queue the UBE mesh instead of the original (harmless), or
- give an NPC without a FaceGen file the UBE eye or brow mesh (cosmetic, only for NPCs that share the eye or brow record the player wears; since STATUS.md item 39 that includes base-game eyes other than the vanilla races' defaults).

The record swap writes the model and the three TRI paths one after another (not atomically): a concurrent from-parts NPC build can see a mixed pair (accepted, see `Eyes.cpp`).

Memory safety then depends on the old `BSFixedString` staying alive. Restore from a held `RE::BSFixedString` copy, not from a `std::string`, so the old pool entry cannot be freed while another thread holds its pointer. [I]

### §10.4 Engine stream

- **Loose files and BSA.** `RE::BSResourceNiBinaryStream(path)` goes through the BSResource locator and finds both (§2) [V]. The plugin already uses it at `kDataLoaded` on the main thread (`plugin/ArmorSelect.cpp:44`). That archives of active plugins are all registered by `kDataLoaded` is [I], but the Plan 2 path check relies on the same thing.
- **`binary_read`.** It returns the bytes read [V]:
  - CL `src/RE/N/NiBinaryStream.cpp` returns `_readFn(...)` and adds it to the position.
  - The ctor (AE 71014+0x51) installs AE 71027 as `_readFn`. AE 71027 calls `Stream::DoRead` (vfunc 0x30, CL `include/RE/S/Stream.h:34`), adds its `a_read` to `streamPos` (+0x30) and returns it. The component sizes are ignored, so `size1 = 1` is irrelevant.
  - 0 at end of file is [I], as the normal `DoRead` contract.
  - **But `binary_read` is `protected`** (CL `include/RE/N/NiBinaryStream.h:52`), so `stream.binary_read(...)` does not compile. Use the public `read(buf, n)` and take the count from `tell()` (returns `streamPos`, the field AE 71027 advances) before and after the call. Alternatively, read `stream.stream->totalSize` bytes (CL `include/RE/S/StreamBase.h:77`).
- **Paths relative to `meshes\`.** `TESModel::GetModel()` paths are relative to `meshes\` [V by data]. UBE's eye parts store `!UBE\Eyes\eyesfemale.nif` (string scan of `UBE_AllRace.esp`); the Plan 3 survey of a large mod list found `eyesfemale.nif` etc. AE 26836 passes the string unchanged to the FaceGen model loader. `BSResourceNiBinaryStream` needs the `meshes\` prefix (§2).

### §10.5 Result

`hook: none`

What is missing for a site at the §1 standard:
1. **SE call-site offsets.** The SE function layouts differ from AE (see the SKEE offsets above), and no 1.5.97 binary was available. SE IDs are known for 26835/26836/27061/26831; 25366 has none.
2. **Wrap scope.** The planned Task 5 design is "swap the model path around the call". That is not safe (§10.2 TRI counts). A working design must swap model + 3 TRI paths, at W1, W2 and W3 (four E8 sites).
3. **RaceMenu preview route** and the **thread of the save-load build** are inference only.

Candidate if the user accepts the open points: variant (b), wraps W1 (AE 25366+0x343 → 26835), W2 (AE 27063+0xBE and +0xE6 → 27061), W3 (AE 26831+0x27 → 26845).
- AE runtimes only (1.6.1170, 1.7.x).
- For SE, either leave the feature off, or find each site at runtime: the one E8 inside the known SE function (SE 26468, 26252; 25366 has no SE ID) whose target equals the callee's ID address. [I]

Checks the candidate needs in game:

| ID | What | Test |
|---|---|---|
| E1 | the player's head is built through 26835+0x8A on load, with `DoReset3D(true)`, and on a RaceMenu eye change | log thread ID, part and NPC in each wrap; load a save, run `DoReset3D`, change eyes in RaceMenu |
| E2 | TRI swap: no broken eyes on blink or expressions, or with RaceMenu eye sliders | with swapped eyes, move every eye slider and talk to an NPC |
| E3 | the UBE eye cache stays clean | first load a save with swapped eyes, then look at a UBE NPC's eyes |
| E4 | concurrency | an NPC without FaceGen that uses the same foreign eye record, loaded together with the player |

---

## §11 Figure conversion: morph values and the SKEE body morph interface (plan 4)

Extra sources for this section:

| Short | Repo / location | Revision |
|---|---|---|
| SKEE-1170 | github.com/expired6978/SKSE64Plugins, `skee64/` at the commit "Update to 1.6.1170" | 348607e9 (2025-04-14). Installed RaceMenu is 0.4.19.16 (file version of `skee64.dll`); that this commit is the source of that exact build is [I], see check F1 at the end |
| OB | github.com/Aietos/OBody-NG | a7340edfda6ee4337fb31ddf42dfd272f279f98a |

Paths below are relative to the repo root. `SKEE` without a suffix means revision 9ebcb733 from the table at the top (RM 1.7.99, the newest public one). Where the two differ, the text says so.

### §11.1 BodySlide slider to RaceMenu morph [V]

- **What a TRI morph holds.** `OutfitProject::WriteMorphTRI` (BS `src/program/OutfitProject.cpp:1550-1629`) writes one morph per slider (`morph->name = activeSet[s].name`, line 1567) and per shape. Sliders with `bClamp` or `bZap` are skipped (line 1565). Hidden sliders are NOT skipped. Offsets are `baseDiffData.ApplyDiff(dn, target, 1.0f, &verts)` (line 1606): the slider's OSD record applied at scale **1.0**, stored sparse (zero offsets dropped, lines 1611-1616). `uv="true"` sliders get `MORPHTYPE_UV` and the same record is read as (u, v) in x, y (`ApplyUVDiff`, `src/components/DiffData.cpp:458-487`; the position version is at `:489-520`).
- **Morph value 1.0 = exactly the OSD record of that slider.** Confirmed. SKEE applies `vertex += delta * factor`, `factor` being the sum over all keys of that morph name (SKEE-1170 `skee64/BodyMorphInterface.cpp:359-376` for the vertex loop, `:212-244` for `GetBodyMorphs`). Nothing is clamped in `SetMorph` (`:150-154`), so any float works and negative values extrapolate linearly. Summing is the default mode; `iBodyMorphMode` in `skee64.ini` can switch to average (1) or max (2) (`:224-237`; the installed ini has 0).
- **Small/big are not two data sets.** A slider has one `<Data>` per target shape in the .osp, i.e. one OSD record. `small` and `big` are only the slider's default percentages for the `_0` and `_1` mesh (`src/components/SliderData.cpp:39-47`; `SliderData.h:39-40`). At build time the `_1` mesh gets `ApplyDiff(dn, target, vbig)` and the `_0` mesh `ApplyDiff(dn, target, vsmall)` (BS `src/program/BodySlideApp.cpp:5186-5236`, `vbig`/`vsmall` = percent / 100). The game blends `_0` and `_1` by weight; the TRI morph is added on top. So per slider there is one offset set, and the morph value is a plain factor.
- **Invert.** `invert="true"` flips the build value to `1 - v` (`BodySlideApp.cpp:5204-5208`, also `:1373`). The TRI stores the unflipped record (`WriteMorphTRI` ignores `bInvert`). So for an inverted slider RaceMenu's factor is NOT the BodySlide percentage. Neither 3BA (0 of 159 sliders in the Body set) nor the UBE body has any, so this does not affect plan 4; `OspSlider::invert` just must not be applied to morph values.
- **`LoadSliderBody` (`core/Mesh.cpp:68-109`) check.**
  - It reads the raw OSD record per `<Data>` whose `target` equals the shape and ignores the slider's small/big. That is right: it yields the offsets of one morph unit.
  - BodySlide picks only the FIRST `<Data>` per target (`SliderData.h:52-58`, `TargetDataName`); `LoadSliderBody` merges all matching entries into one map (later entries overwrite earlier indices). The two differ only if a slider had two `<Data>` for the same target. Checked: none in the 3BA Body set. Multiple `<Data>` per slider normally are different targets (3BA, 3BA_Vagina, 3BA_Anus) and the `target` filter separates them. No change needed; a first-wins guard would match BodySlide exactly and is cheap.
  - **Gap found:** `uv="true"` sliders are read as position offsets. The 3BA Body set has 3 (`AreolaSize`, `AnalTexPos_v2`, `AnalTexPosRe_v2`), the UBE Body set 6 (names ending `_UV_fix`). Their records hold (u, v, 0), so they become bogus vertex offsets. The conversion must skip `uv="true"` sliders on both sides, or `OspSlider` gets a `uv` flag first. (`ReadOsp` has no `uv`, `zap` or `clamp` handling today; `zap` and `clamp` do not occur in these two sets.)
- **How OBody NG turns preset values into morphs.** OB `src/PresetManager/PresetManager.cpp:258-282`: `val = value / 100`; the `size="big"` entry goes to `max`, `size="small"` to `min`. For UNP-type bodies only, ten default sliders (`Breasts`, `BreastsSmall`, `NippleDistance`, `NippleSize`, `ButtCrack`, `Butt`, `ButtSmall`, `Legs`, `Arms`, `ShoulderWidth`) are inverted (`1 - val`, lines 260-262); CBBE and 3BA are not. `src/Body/Body.cpp:366-370`: `morph = (max - min) * weight + min` with `weight = ActorBase::GetWeight() / 100` (`:474`). The key is the string `"OBody"` (`:306`, `:418`; clothes use `"OClothe"`), the name is the slider name, and `ApplyBodyMorphs(actor, true)` follows (`:52`). So with OBody the morph value is percentage / 100 interpolated by weight: **value 1.0 = 100 % slider = the OSD record**, as the plan assumes. The plan's `small + (big - small) * weight` is correct. The spec's calibration with `big` values matches weight 100; at other weights the in-game value lies between small and big.
- Morph keys seen in the sources: `"RSMBodyGen"` (BodyGen, SKEE `BodyMorphInterface.cpp:1838`), `"OBody"`, `"OClothe"`; RaceMenu's own sliders and scripts use their own keys (UBE: `rsm_bodymorph_UBE*`, §7). Since all keys are summed, an extra key `UBEComp` adds on top and replaces nothing.
- **Useful consequence.** The body TRI contains only the names of its own sliders. A 3BA morph name that the UBE TRI lacks (nearly all of them) has no effect on a UBE mesh, so leaving the 3BA values in place is harmless. Names present in both (`ForearmSize`, `NippleLength`, `PregnancyBelly`) act directly on UBE, as the spec already says.

### §11.2 SKEE interface (layout for 0.4.19.16 / SKEE-1170) [V]

`skee64/IPluginInterface.h` at SKEE-1170. The plan's `Skee.h` declaration (Task 4, Step 1) matches it line for line; nothing to change.

| Item | Order / value | Lines |
|---|---|---|
| `IPluginInterface` | virtual dtor (first slot), `GetVersion()` -> `skee_u32`, `Revert()` | 21-29 |
| `IInterfaceMap` (no base, no dtor) | `QueryInterface(const char*)`, `AddInterface(const char*, IPluginInterface*)`, `RemoveInterface(const char*)` | 31-37 |
| `InterfaceExchangeMessage` | enum `kMessage_ExchangeInterface = 0x9E3779B9`; one member `IInterfaceMap* interfaceMap` | 39-47 |
| `IBodyMorphInterface : IPluginInterface` | enum `kPluginVersion1..4`, `kCurrentPluginVersion = kPluginVersion4` | 55-64 |
| visitors (nested) | `MorphKeyVisitor::Visit(const char*, float)`, `StringVisitor::Visit(const char*)`, `ActorVisitor::Visit(TESObjectREFR*)`, `MorphValueVisitor::Visit(TESObjectREFR*, const char* name, const char* key, float)`, `MorphVisitor::Visit(TESObjectREFR*, const char* name)`. All pure virtual, no virtual dtor | 70-98 |
| methods, vtable order after `Revert` | `SetMorph(ref, name, key, float)`, `GetMorph(ref, name, key)`, `ClearMorph(ref, name, key)`, `GetBodyMorphs(ref, name)` -> float (sum over keys), `ClearBodyMorphNames(ref, name)`, `VisitMorphs(ref, MorphVisitor&)`, `VisitKeys(ref, name, MorphKeyVisitor&)`, `VisitMorphValues(ref, MorphValueVisitor&)`, `ClearMorphs(ref)`, `ApplyVertexDiff(ref, NiAVObject*, bool erase=false)`, `ApplyBodyMorphs(ref, bool deferUpdate=true)`, `UpdateModelWeight(ref, bool immediate=false)`, `SetCacheLimit(skee_u64)`, `HasMorphs(ref)`, `EvaluateBodyMorphs(ref)` -> `skee_u32`, `HasBodyMorph(ref, name, key)`, `HasBodyMorphName(ref, name)`, `HasBodyMorphKey(ref, key)`, `ClearBodyMorphKeys(ref, key)`, `VisitStrings(StringVisitor&)`, `VisitActors(ActorVisitor&)`, `ClearMorphCache()` -> `skee_u64` | 100-128 |

- All morph methods take `TESObjectREFR*` and key the data by `actor->formID` (`BodyMorphInterface.cpp:153`). The `MorphValueVisitor` gets the morph NAME as its second string and the KEY as its third (`BodyMorphInterface.h:344-350`, wrapper calls `visitor.Visit(actor, name, key, value)`).
- **Version.** `BodyMorphInterface::GetVersion()` returns `kCurrentPluginVersion` (`BodyMorphInterface.cpp:50-53`) = 4 in SKEE-1170. `VisitMorphValues` and `ClearBodyMorphKeys` are already in the oldest revision I could read (de08d7d9, 2022-10-15: `skee64/IPluginInterface.h:89` and `:105`; its `BodyMorphInterface.h:328` has `kCurrentPluginVersion = 4`). Which of versions 1-3 introduced them is not recorded in any source I found, so **require version >= 4**, as the plan has it. The newest revision (SKEE, RM 1.7.99) is version 5: it appends `AddMorphShapeCallback(MorphShapeCallback, skee_u64 order = 0)` at the END of the vtable (`IPluginInterface.h:134-137` there). The 22-method layout stays valid; do not call anything beyond `ClearMorphCache` and accept `GetVersion() >= 4`.
- `ClearBodyMorphKeys(ref, key)` removes `key` from every morph name of the actor (`BodyMorphInterface.cpp:265-280`); the now-empty name entries stay (harmless: the sum of nothing is 0, but `HasBodyMorphName` still returns true, so do not use it to detect "no morphs").

### §11.3 Exchange, timing, threads [V unless marked]

- **Receiver and message.** `SKSEPlugin_Version` names the plugin `"skee"` (SKEE-1170 `skee64/main.cpp:723`), so `Dispatch(0x9E3779B9, &msg, sizeof(void*), "skee")` reaches it. The listener `InterfaceExchangeMessageHandler` (`main.cpp:555-566`) writes `exchangeMessage->interfaceMap = &g_interfaceMap` into the message data. The data is the `InterfaceExchangeMessage` struct itself, just the one pointer, initialised to `nullptr` by the caller; an unanswered message leaves it null. OBody NG dispatches `sizeof(SKEE::InterfaceExchangeMessage*)` as the length (OB `src/main.cpp:109-120`); skee does not read the length.
- **Timing.** skee registers that listener on its SKSE `kMessage_PostLoad` (`main.cpp:572-577`), or directly in `SKSEPlugin_Load` if `bEnableEarlyRegistration=1` (`:928-931`; ini default 0, as installed). Either way it exists before `kPostPostLoad`, which is when OBody NG asks (OB `src/main.cpp:108-113`). **`kPostPostLoad` is right.**
- **Interface name.** `g_interfaceMap.AddInterface("BodyMorph", &g_bodyMorphInterface)` (`main.cpp:946`): the name is `"BodyMorph"` and the cast target is `IBodyMorphInterface*`. Other names (not needed): `Override`, `Overlay`, `NiTransform`, `ItemData`, `TintMask`, `FaceMorph`, `ActorUpdateManager`, `Attachment`, `Command`, `FormTag`. The pointer lives as long as the process.
- **Threads.**
  - `SetMorph`, `GetMorph`, `ClearMorph`, `GetBodyMorphs`, `HasBodyMorph*`, `ClearBodyMorphKeys` take `actorMorphs.m_lock` (`SimpleLocker`). They are safe from any thread against each other, **but not against `VisitKeys` on another thread** (next point but one; crash 2026-12-24). At SKEE-1170: `Impl_SetMorph` `BodyMorphInterface.cpp:150-154`, `Impl_GetMorph` `:156-174`, `Impl_GetBodyMorphs` `:212-244`, each starting with `SimpleLocker locker(&actorMorphs.m_lock)`; the interface methods `GetMorph`/`GetBodyMorphs` call these `Impl_` functions directly.
  - `VisitMorphs`, `VisitMorphValues`, `VisitKeys` do NOT lock (`BodyMorphInterface.cpp:1254-1280`; wrappers at `BodyMorphInterface.h:344-356`). A Papyrus VM thread can call `SetBodyMorph` at the same moment and rehash the map under the visit, which can crash, not just tear.
  - **`VisitKeys` also crashes the locked calls [V, installed 0.4.20, reproduced outside the game].** SKEE keeps names in a table of `weak_ptr`s (`StringTable::GetString`, `skee64.dll+0x1394A0`). A name no actor holds is made for the call and dropped at its end. Between the last release and the removal from the table, `GetString` for the same name on another thread returns null, and the caller reads its hash at `[null+0x20]`: `GetMorph` `+0x19727`, `GetBodyMorphs` `+0x19F8C`, `VisitKeys` `+0x1FFF8`. The locked calls make and drop the name inside the morph lock, so they never meet there; `VisitKeys` does it without the lock. Measured with the installed DLL: reads on one thread and `VisitKeys` on another crashed in 4 of 4 runs within seconds, `GetBodyMorphs` for a few shared names (what `ApplyBodyMorphs` does) against `VisitKeys` in 8 of 8, locked calls only on two or three threads in 0 of 12.
  - So: never call `VisitKeys` while other threads may use the interface (OBody does, from the game's loading threads). `GetBodyMorphs` minus `GetMorph` per unwanted key gives the same sum. And as long as another plugin calls `VisitKeys` on the main thread, call the locked functions on the main thread as well.
  - **Read path of the figure observer (plugin `Figure.cpp`).** The check reads its input on the main thread, in portions of at most 0.5 ms per frame, with locked calls only: for every 3BA slider name of the table, `GetBodyMorphs(player, name)` (sum over all keys), minus `GetMorph(player, name, "UBEComp")` where the name is also a UBE slider (the three shared names). The subtraction assumes the default sum mode (`iBodyMorphMode=0`, §11.1). The two calls are not one atomic read; a value changed between them, or between two portions, is caught by the rule that only an input read the same twice is converted. `VisitMorphValues` remains only for the one-time log of unconvertible morph names: it runs from `Refresh` (load, toggle, table ready), on the main thread from an SKSE task, copies names out and calls nothing on skee from inside the visitor. That rare visit is the only remaining unlocked access; F3 checks it in game.
  - `ApplyBodyMorphs(ref, deferUpdate)`: on the main thread it applies the vertex work and uploads synchronously (`BodyMorphInterface.cpp:669-680`: `defer` is recomputed as "not on the main thread", so the argument is effectively ignored); from another thread the GPU-side update is queued through the SKSE task interface. `UpdateModelWeight(ref, immediate)` queues a task unless `immediate` (`:1296-1310`) and then calls `ApplyBodyMorphs(actor, false)`.
  - So `GetBodyMorphs`, `GetMorph`, `SetMorph`, `ClearBodyMorphKeys` and `ApplyBodyMorphs` called from an SKSE task (main thread) are safe. `ApplyBodyMorphs` from another thread calls `GetBodyMorphs` for the names in the meshes' TRI files and so has the `VisitKeys` problem above. `VisitMorphValues` is not made safe by the main thread (Papyrus runs on its own threads), hence its restriction to the rare log visit above. `ApplyBodyMorphs` needs the actor's 3D to be loaded; without it nothing happens [I].
- **Applying twice (the wrinkled body, STATUS.md item 10) [V in SKEE-1170, same on master 2026-12-24].** The first apply on a shape keeps its unmorphed vertex block in the extra data `SHAPEDATA`. `ApplyBodyMorphs` copies that block back before it adds the morphs (`BodyMorphInterface.cpp:523-536`). `OnAttach` (`:1860-1873`) calls `ApplyVertexDiff(..., true)`, and with `isAttaching` the copy back is skipped: the morphs are added to the shape as it is. So an `ApplyBodyMorphs` between the building of a new body and its attach doubles every morph, until the next `ApplyBodyMorphs`.
- **Attach signal.** The interface `ActorUpdateManager` (`IActorUpdateManager::AddInterface`, slot 11) takes an `IAddonAttachmentInterface`; its `OnAttach` runs for armor and skin meshes, after skee's own observers in the order they were added (`main.cpp:957-968`), the body morphs among them.
- skee saves and restores its morph storage with the save (`'MRPH'` record, `main.cpp:427`; `g_bodyMorphInterface.Save(...)` at `:396`) and clears it on revert (`Revert()`, `BodyMorphInterface.cpp:144-148`). Morphs under the key `UBEComp` therefore persist, as the spec assumes.

### §11.4 3BA project [V for the installed copy, [I] for the official package]

- The file in the installed 3BA mod is `CalienteTools\BodySlide\SliderSets\SE 3BBB Amazing.osp` and holds four sets: `CBBE 3BBB Body Amazing` (159 sliders), `CBBE 3BBB Feet` (2), `CBBE 3BBB Hands` (1), `CBBE 3BBB Hands Beast` (1), 163 sliders in the file in total (that is where the 163 comes from). The body set has the shapes `3BA`, `3BA_Anus`, `3BA_Vagina`, source `SE 3BBB Body Amazing v2.nif`, data folder `SE 3BBB Amazing`, output `femalebody` with `GenWeights="true"`; the data is in `ShapeData\SE 3BBB Amazing\SE 3BBB Body Amazing v2.osd`. 0 sliders have `invert="true"`, 3 have `uv="true"`, 3 have small != big (`AnkleSize`, `NeckSeam`, `WristSize`, all 100/0), and none has zap or clamp.
- Shared names with the UBE body set (`UBE SE 2.0 Release Body`, 202 sliders, 55 of them `n|p`, 6 UV): `ForearmSize`, `NippleLength`, `PregnancyBelly` [V by name comparison].
- That this is the file layout of the official package (Nexus mod 30174, "CBBE 3BA (3BBB)") fits the Nexus page and the set name `CBBE 3BBB Body Amazing`, which is the buildable body there [V for the page text through a web search; the package's file list itself was not read]. Variants exist as separate mods: one swaps in a different anus and ships `SE 3BBB Body Amazing UBE Anus.osp` with the set `CBBE 3BBB Body Amazing UBE Anus` (178 sliders, same three shapes). The installed package also has `CBBE 3BA 1st person.osp` with the sets `CBBE 3BBB Arm (1st person)` (39 sliders) and two hands sets. So the lookup must not assume the project file name: search all `SliderSets\*.osp` in the Data view for a set that has a shape named `3BA` (prefer the name `CBBE 3BBB Body Amazing`, the "UBE Anus" variant second) and skip the `1st person` sets (arm only).
- Vertex counts of the shape `3BA`: see §9.

### §11.5 UBE sliders ending `n|p` [V for the data, [I] for the name]

- They are two-sided in practice. Each has a single OSD record (one `<Data>`, `small=0 big=0`, no invert); BodySlide applies it linearly with the signed slider value (`ApplyDiff` has no sign test, `DiffData.cpp:489-520`), so a negative value moves the vertices the opposite way. BodySlide allows negative slider values when `Input/SliderMinimum` is negative (`BodySlideApp.cpp:6087`).
- UBE's own presets use it: in the shipped `SliderPresets\*.xml`, 416 of 1,058 values on `n|p` sliders are negative (e.g. `BackDepth n|p` -35, `BellyLowerDepth n|p` -71). Reading "n|p" as "negative/positive" is mine [I].
- **Not only `n|p`:** 231 values on sliders without `|` are negative as well (e.g. `RectusOuterDepth`, `Arms_width`, `LatsSize`), so the name is no reliable discriminator. The plan's `[-fMax, fMax]` for `n|p` is right; for the other sliders the lower bound (`fMin`, spec section 4) should be set by the calibration against the real presets rather than assumed to be 0. RaceMenu itself does not clamp (§11.1).

### §11.6 SKEE's cache of morph files, filled ahead [V in the code of 0.4.20 for 1.6.1170, not run in game]

- skee64.dll 0.4.20: time stamp 0x69E40A71, image size 0x274000. `MorphCache::ApplyMorphs` = +0x1CFA0..0x1D092. It takes the
  cache's own recursive lock (+0x149FE0, spins with `Sleep`) first and gives it back last: lookup, reading the .tri, morphing
  and dropping old files (`Shrink`, +0x1D390) all lie inside. Filling it from another thread is safe; a thread that needs a
  file meanwhile waits for the one being read.
- Public way in: slot 12 of the BodyMorph interface, `ApplyVertexDiff` (+0x14970) = `ApplyMorphs` on interface + 0x58. It looks
  for a `NiStringExtraData` named BODYTRI under the node, caches `meshes\<value>` and morphs the shapes of the names in the file.
  A node without shapes: the file is cached, nothing is morphed.
- In the cache: +0x48 the limit (`uBodyMorphMemoryLimit`, counts bytes read from the files), +0x50 the bytes in use. Above the
  limit the files unused for longest go. In memory a file takes several times its size.

### Open in-game checks added by §11

| ID | What | Test |
|---|---|---|
| F1 | SKEE-1170 is the source of the installed 0.4.19.16 and `GetVersion()` is >= 4 | log the BodyMorph `GetVersion()` at `kPostPostLoad`; expect 4 |
| F2 | `ApplyBodyMorphs` from the SKSE task refreshes the player body without a visible hitch | set a `UBEComp` morph on the player from a console-triggered task and watch the body change |
| F3 | the unlocked `VisitMorphValues` (now only on `Refresh`: load, UBE toggle) while a script sets morphs | run OBody's re-roll in a loop while loading saves and toggling UBE; expect no crash |

---

## §12 Head part geometry: where a per-player offset must go (plan 5)

Extra sources for this section:

| Short | Repo / location | Revision |
|---|---|---|
| MFEE | github.com/Acro748/MuFacialExpressionExtended | 99d411b |
| FR | github.com/maartenharms/fitting-room, `src/` | 8717ae7 |
| NV | github.com/vinymayan/NPC-Visual, `src/` | ff5603f |

`SKEE` is revision 9ebcb733 as at the top. `CL` is CommonLibSSE-NG v7.5.4.

### §12.1 Layout

- `BSFaceGenBaseMorphExtraData` ("FOD") holds `NiPoint3* vertexData`, `modelVertexCount` (0x20, allocation size) and `vertexCount` (0x24, the tri-morph count). [V] CL `BSFaceGenBaseMorphExtraData.h`
  - The two counts differ only with a mismatched .tri (skse64 `NiExtraData.h:275`). [V]
  - FR gates on 0x20, NV on 0x24. A writer should require both to equal the shape's `GetTrishapeRuntimeData().vertexCount`. [I]
- `BSDynamicTriShape` dynamic data: one 16-byte `{x,y,z,w}` per vertex, count `dataSize/16`. [V] SKEE `Morpher.cpp:76`, `CDXNifCommands.cpp:437`; MFEE `MorphManager.cpp:223`
  - Every reader and writer takes `GetDynamicTrishapeRuntimeData().lock`. [V] MFEE `MorphManager.cpp:71`, SKEE `Morpher.cpp:32`
  - No upload call is needed after a write. [I] MFEE writes and calls nothing.

### §12.2 Who writes what

- The engine rebuilds the dynamic data from FOD plus the current expression weights in its face-morph pass (ID 26418/26999). That pass runs while `BSFaceGenNiNode::flags & 1` is set: expressions, blinking, lip sync. [V] MFEE `Hook.cpp:42-72`
  - A write to the dynamic data alone is overwritten before the frame draws. [V] FR `NpcHair.cpp:1252-1258`
- SKEE writes FOD only (`vertexData[i] += diff`, `FaceMorphInterface.cpp:1118, 1194`), then calls `UpdateModelFace`. [V]
  - SKEE's comment on it: "Copies from the FOD into the Dynamic Geometry" (`FaceMorphInterface.cpp:1722`).
  - `UpdateModelFace`: `RELOCATION_ID(26458, 27044)`, `std::uint32_t(RE::NiAVObject*)`. It takes a single geometry (SKEE `CDXNifCommands.cpp:225`) or the face node (`NifUtils.cpp:260`). [V] MFEE `MorphManager.cpp:427-432`
- A RaceMenu slider change or a head rebuild re-creates FOD and drops a foreign offset. [I, strong]
  - The FOD pointer can stay the same while the contents are rebuilt. A writer detects that by content, not by pointer. [I]

### §12.3 Space, order, sharing

- FOD and the dynamic data are in the shape's vertex space, i.e. the raw .nif positions. Neither the local transform nor skinning is applied. [V] SKEE `NifUtils.cpp:497-512`
  - The common space of heads and head parts is the head bone's: `.nif` positions through the shape's skin-to-bone transform of `NPC Head [Head]` (SKEE's view chain ends in `SkinToBone(head)`, `NifUtils.cpp:680-701`). [V] offline, 2026-10-09:
    - The vanilla `femalehead.nif` stores global-to-skin with a translation of -120, and the UBE head stores identity. Both land on the same head-bone space.
    - Mod brows were found with an identity global-to-skin but vertices already in head-bone space. In global space they sit about 115 units below the head; in head-bone space they sit on it.
    - The stored global-to-skin (`rootParentToSkin`) is therefore unreliable for head parts. In game: `skinInstance->bones[i]` named `NPC Head [Head]` and `skinData` bone data `i`, `skinToBone`.
- FOD index i is .nif vertex i. [V/I] SKEE `FaceMorphInterface.cpp:223-242, 1781`
- FOD belongs to each actor's clone. [I, strong] Chargen morphs and sculpt write it in place, and NPCs never show the player's sculpt.
- The cached `BSFaceGenModel` behind FMD (`BSFaceGenManager::modelMap`, keyed by model path) is shared by every actor using that path. **Never write it.** NV does, and leaks to every actor. [V] CL `BSFaceGenManager.h`; NV `Manager.cpp:1580-1600`
- SKEE face overlays share the head's dynamic data pointer and follow a change automatically. [V] SKEE `OverlayInterface.cpp:166-176`

### §12.4 Write recipe (plan 5)

Main thread only.

1. For each `BSDynamicTriShape` child of the player's face node whose name is the EditorID of an eligible head part:
   - Require FOD with a non-null `vertexData` and both counts equal to the shape's vertex count.
2. Skip the shape if it is the same geometry with the same `vertexData` pointer and the same content checksum as after the last write, and the player's UBE head FOD (the surface the parts are fitted to) has not changed since.
3. Otherwise take the base content: the current FOD, minus our last offset if the content is nearer our last write than that write minus the offset (an in-place edit kept it). Compute the offset from the base in head-bone space and write base + offset, mapped back to shape vertex space, into `vertexData[i]`.
4. Call `UpdateModelFace(shape)`.
5. Store the pointer and the new checksum.

A rebuilt FOD (new contents) gets the offset again; a fitted one is never offset twice.

### Open in-game checks added by §12

| ID | What | Test |
|---|---|---|
| G1 | `UpdateModelFace(shape)` shows the FOD change at once and expressions keep it | fitted hair visible right after the tick; talk to an NPC and watch the hairline during lip sync |
| G2 | a RaceMenu slider change rebuilds FOD and the tick fits again exactly once | move a face slider; the hair stays on the head and does not drift outward |
| G3 | SMP hair keeps the fit | a hair with SMP physics |

---

## Open in-game checks (summary for the gate)

| ID | What | Test |
|---|---|---|
| P1 | slot 32 vs. 32+53 torso | §3 |
| P2 | tint pointer and path after load, aliasing | §4 |
| P3 | RaceMenu refresh after a swap | §5 |
| P-A1 | call-site hook with DAV + RCS, player only | §1 |
| P-A2 | redirected path in 1st and 3rd person | §2 |
| P-A6 | DoReset3D vs. Update3DModel | §6 |
| P7 | Racial Skin Variance | not installed here; plan's test unchanged |
| E1–E4 | eye mesh swap candidate (only if the user accepts §10.5's open points) | §10.5 |
| G1–G3 | head part fit: display, rebuild, SMP | §12 |
| B6 | piercings | NYA has "Sharkish Piercings - BHUNP and 3BA Body Piercings" and "Ayleid Piercings - CBBE 3BA - SoS" as candidates |

Other risks:
- All hook sites are verified statically only on 1.7.104. 1.6.1170 is encrypted on disk.
- CommonLibSSE-NG's licence changed to GPL-3 with exceptions in August 2026, according to the DAV-1.7.99 patch notice. Check this before release. [V for the notice; the licence text itself was not read]

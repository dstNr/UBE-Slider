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

Caveat: UBE ships its own `skee64.dll` (2,007,552 bytes) in `%USERPROFILE%\ubecomp-testdata\ube\1skse\SKSE\Plugins`, which differs from RaceMenu 0.4.19.16's (2,491,392 bytes). I did not analyse it. The plan must decide which one wins in the load order.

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
| B6 | piercings | NYA has "Sharkish Piercings - BHUNP and 3BA Body Piercings" and "Ayleid Piercings - CBBE 3BA - SoS" as candidates |

Other risks:
- All hook sites are verified statically only on 1.7.104. 1.6.1170 is encrypted on disk.
- CommonLibSSE-NG's licence changed to GPL-3 with exceptions in August 2026, according to the DAV-1.7.99 patch notice. Check this before release. [V for the notice; the licence text itself was not read]

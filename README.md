# UBE Unbound

UBE body and head for the vanilla races, without a custom race. An SKSE plugin that lets the UBE 2.0 body work with vanilla races, custom races built on them, and with armor that was never made for it. A
RaceMenu slider "UBE Body" switches the player between the vanilla body and UBE. Armor follows: converted armor is
picked automatically, and unconverted 3BA armor is converted in the background on first equip.

The files keep the technical name `UBEComp` (`UBEComp.dll`, `UBEComp.esp`, `UBEComp.ini`, `UBEComp.log`), so saves
stay compatible.

## Requirements

- Skyrim SE/AE (target: 1.6.1170, also 1.7.104 through Address Library; not yet tested in game)
- SKSE, Address Library for SKSE Plugins
- UBE 2.0 (`UBE_AllRace.esp`) and the UBE conversion references (BodySlide)
- RaceMenu. UBE's installer ships its own `skee64.dll` only for SE 1.5.97; on AE keep RaceMenu's.

Build the UBE body in BodySlide with **Zeroed Sliders** and **Build Morphs**. UBEComp warns if the body was built
from a preset.

## Usage

Open RaceMenu and set the slider "UBE Body" in the Body category to 1 (UBE) or 0 (vanilla). The setting is saved with the
game. UBE's own races are hidden from the race list; UBE's "UBE_Preset" category is UBE's preset tool, not this switch.

Settings in `SKSE\Plugins\UBEComp.ini`:

- `[General] bSlot53Rule` - 1: body armor (slot 32) also hides slot 53. Needed only if the UBE torso clips.
- `[AutoConvert] bEnabled` - 1: convert 3BA armor to UBE on first equip.
- `[AutoConvert] bConvertUnknown` - 1: also convert parts without proof that they are 3BA (assumed 3BA, noted in the log).
- `[Eyes] bEnabled` - 1: eye mods with the vanilla eye UV layout are selectable in UBE mode (default: 1).
- `[Brows] bEnabled` - 1: brow mods whose texture layout fits the UBE default brows (`fUVIoU`, default: 0.6) use the UBE brow mesh and TRIs with their own texture in UBE mode so they move with the UBE face during expressions (default: 1).
- `[HeadFit] bEnabled` - 1: hair, non-swapped brows, scars and other head parts from mods are fitted to the UBE head (default: 1).
- `[Figure] bEnabled` - 1: transfer the player's 3BA/CBBE body shape to UBE within about a second (default: 1).
- `[Figure] bNpcs` - 1: also convert 3BA/CBBE body shapes to UBE morphs for female NPCs of a fixed UBE race (`00UBE_NordRace`, etc.) in either mode (default: 1).

Logs: `UBEComp.log` and `UBEComp_Unconverted.txt` in the SKSE log folder,
`Documents\My Games\Skyrim Special Edition\SKSE\` (GOG: `Skyrim Special Edition GOG`). This holds under MO2 too,
even where other plugins log to a list-specific folder such as `Skyrim.INI`.

## Eyes & Brows

In UBE mode RaceMenu lists the eyes of eye mods whose meshes have the vanilla eye UV layout (`[Eyes] fUVIoU`, default `0.6`) and the brows of brow mods whose texture layout fits the UBE default brows (`[Brows] fUVIoU`, default `0.6`). While UBE mode is on, the player wears runtime head-part copies that combine the UBE eye/brow mesh and TRIs with the mod's textures so they move with the UBE face during expressions; before saving (`kSaveGame`), the original head parts are put back in place so save files contain only real records and NPCs keep their own FaceGen geometry. Turn these off with `[Eyes] bEnabled=0` or `[Brows] bEnabled=0`. Brows without a matching texture set stay with HeadFit.

## Custom races

A playable custom race whose MorphRace is a vanilla race (most human and elf race mods use Nord) gets that race's UBE
race automatically; its vampire variant (EditorID `<race>Vampire`) gets the UBE vampire race where UBE has one.
Races the player cannot pick need an entry. Set or exclude a race in `UBEComp.ini`:

```ini
[Races]
MyCustomRace = 00UBE_DarkElfRace
MyOtherRace = none
```

The log lists every custom race and the UBE race it got. In UBE mode a custom race wears UBE skin and face textures
(its skin tone comes from the tints); its own textures are made for 3BA and do not fit the UBE body. Race parts such
as tails or claws are armor and are handled like any other armor.

## Head parts from mods

In UBE mode RaceMenu also lists hair, hairlines, brows, scars and other head parts from mods. They are made for the
vanilla head; UBEComp moves them onto the UBE head for the player within about half a second (extra parts such as
lashes on eye mods included). Parts close to the head follow it fully; from `[HeadFit] fFadeStart` to `fFadeEnd`
(distance from the head) the fit fades out, so long hair keeps its fall. NPCs and the mod files stay unchanged. Faces
from mods stay hidden in UBE mode; eye mods follow the rules above. Turn it off with `[HeadFit] bEnabled=0`; then UBE
mode lists only UBE's own parts, hair and compatible eye mods, as before.

## Figure transfer

When UBE mode is on, the player's 3BA or CBBE body shape is automatically converted to UBE morphs and follows every change (in OBody, RaceMenu, BodySlide presets, or via script). With `[Figure] bNpcs=1` (default), female NPCs of a fixed UBE race (`00UBE_NordRace`, etc.) whose preset is 3BA/CBBE also get their figure converted to UBE morphs in either mode. After each update, the plugin sends the `UBEComp_FigureChanged` SKSE mod event. The conversion runs in the background; no menu or slider adjustment is needed. Turn it off with `[Figure] bEnabled=0` in `UBEComp.ini`.

The transfer assumes RaceMenu's default body morph mode, where the values of all mods add up (`iBodyMorphMode=0` in `skee64.ini`, engine notes §11.1).

**Prerequisites:**
- 3BA installed, with BodySlide project `CBBE 3BBB Body Amazing`.
- UBE body built in BodySlide with **Zeroed Sliders** and **Build Morphs**.
- BodySlide conversion references for "3BA to UBE 2.0" loaded (same ones as for armor auto-conversion).

**Limit:** A body shape baked into the 3BA mesh (built with a BodySlide preset instead of Zeroed Sliders) exists only as a 3D model, not as morphs, and therefore cannot be transferred.

## Converted-mesh cache

Generated meshes go to `meshes\!UBEGen`. Under MO2 they appear in Overwrite, under Vortex in the game's `Data`
folder. Delete the folder to force a new conversion (a hand-made conversion always wins over a generated one).

## Uninstall

Set the slider to 0 and save before removing the mod. Then remove `UBEComp` and, if you like, `meshes\!UBEGen`.

## Known limits

- The RaceMenu UBE toggle and HeadFit are player-only; female NPCs of a fixed UBE race (`00UBE_*`) receive UBE armor selection and figure transfer (`[Figure] bNpcs=1`), while vanilla-race NPCs are untouched.
- CBBE family only.
- Head parts follow the baseline measurement.
- No CBBE skin textures.
- RaceMenu sculpt data is kept when toggling. The toggle resets head parts, vanilla face morphs and warpaints;
  race changes (vampire, cure, beast forms) keep them and swap only head parts the new race cannot use.
- On SE 1.5.97 face tints and the RaceMenu head part and tint lists stay vanilla (the face data hook is AE only).
- Source meshes must be loose files (not in BSAs).
- Parts without 3BA evidence are assumed 3BA (`bConvertUnknown`).
- Dynamic Armor Variants works on SE/AE 1.6.x/1.7.x only where its patch is recognised; with Devious Devices NG
  the toggle is disabled and UBE is switched off on load.
- Custom races wear UBE textures in UBE mode, not their own; races without a vanilla MorphRace need a `[Races]` entry.
- "Racial Skin Variance - SPID" may conflict (not yet tested).
- Expected to work with Race Compatibility SKSE and RaceMenu (untested; to be confirmed after the first in-game test).

## Building

```
git clone <repo>
git submodule update --init --recursive
```

The recursive update is required: CommonLibSSE-NG has a nested `openvr` submodule.

`build.bat` configures, builds and tests (expected end: `BUILD_OK`). Needs Visual Studio 2022 Build Tools and vcpkg
(`VCPKG_ROOT`, default `%USERPROFILE%\vcpkg`).

The Papyrus scripts need `RaceMenuBase.psc`, extracted from `RaceMenu.bsa` with `tools/extract_bsa.py`. Set these in
an untracked `build.local.bat` (or the environment):

- `PAPYRUS_COMPILER` - path to `PapyrusCompiler.exe`
- `PAPYRUS_IMPORTS` - semicolon-separated import folders: this repo's `papyrus`, the extracted RaceMenu sources,
  the SKSE script sources and the base game script sources
- `UBECOMP_DEPLOY` - optional; an MO2 mod folder to copy the build into

Without `PAPYRUS_COMPILER` only the ESP is built. `package.ps1` builds `dist\UBEComp-<version>.7z` from a finished
build, but only after `tools/privacy-check-dist.sh` printed `CLEAN` for the staged files.

Offline CLI tool (`build\ubeconv-cli.exe`):

```
ubeconv-cli inspect <nif|tri>
ubeconv-cli expressions <vanilla head.nif> <vanilla.tri> <ube head.nif> <ube.tri> <out dir> <brows.nif> <brows.tri> [<part.nif> <part.tri> ...]
ubeconv-cli bones <nif> [max height]
ubeconv-cli morphclip <nif> <tri> [value | <preset.xml> [weight]]
ubeconv-cli morphs --mo2 <instance> --profile <name> --data <game Data> --preset <3BA preset.xml> [--weight W] [--refit] --out <UBE preset.xml>
ubeconv-cli clip --root <BodySlide dir> [--root ...] <3BA nif> [<converted nif>]
```

In-game test checklist: `docs/TESTING.md`.

## Licence

GPL-3.0, see `LICENSE`.

Third-party:

- nifly - GPL-3.0
- CommonLibSSE-NG, tag v7.5.4 - GPL-3.0-or-later with a Modding Exception and a GPL-3.0 Linking Exception (with
  Corresponding Source); compatible with distributing this GPL-3 plugin. Parts derive from the earlier MIT licence
  (`licenses/LICENSE-MIT.txt` in that repository).
- nanoflann - BSD
- tinyxml2 - zlib
- SimpleIni - MIT

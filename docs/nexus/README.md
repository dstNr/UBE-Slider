# Nexus release material

Everything for the Nexus Mods page of **UBE Slider**. The upload itself is done by hand on Nexus.

| Field | Value |
|---|---|
| Name | UBE Slider |
| Version | 0.3.0 (early release, may still contain bugs) |
| Category | Body, Face, and Hair |
| Adult content | yes (UBE 2.0 itself is marked adult) |
| Summary | Early release. Play your character with the UBE 2.0 body and head while she keeps her vanilla race – one RaceMenu slider. 3BA armour is converted to UBE automatically in-game. Player only; does not convert faces or NPCs. |
| Description | [description.bbcode](description.bbcode) (paste in the BBCode editor) |
| Images | [images](images), in this order; rendered from game meshes, outfits, eyes, brows and hair from other mods, credited in the pictures |
| Main file | `dist\UBE-Slider-0.3.0.7z`, built by `package.ps1` |
| Requirements | SKSE64 (30379), Address Library (32444), RaceMenu (19080), UBE 2.0 (92989), CBBE 3BA (30174), BodySlide and Outfit Studio (201) |
| Permissions | GPL-3.0; source link github.com/dstNr/UBE-Slider (the repository must be public before the upload) |

## Archive contents

`UBESlider.esp`, `SKSE\Plugins\UBESlider.dll` and `UBESlider.ini`, `Scripts\*.pex` with sources, the
`facegenmorphs\UBESlider.esp\races.ini`, `tools\UBESliderPrebuild.exe` (armour patcher window) and `tools\ubeconv-cli.exe` (the same from the command line), `README.md`, `LICENSE`.
No UBE, 3BA or vanilla assets. The UBE body, hands and feet come from the user's own BodySlide build (a requirement);
converted armour and fitted head parts are generated on the user's machine. Stronger UBE expression TRIs
(`ubeconv-cli expressions`) are an optional local step and are not shipped, because they derive from other mods' assets.

## File description

UBE Slider 0.3.0. Updating from 0.2.0: replace the old version, no new game needed. Early release, may still contain bugs.

## Release steps

1. Play test of the build that is released; correct the 0.3.0 changelog and "New in 0.3.0" if something is taken out.
2. `package.ps1`. The `UBESlider.dll` in the archive must be the one that was installed and tested (compare the MD5).
3. Push, tag `v0.3.0`, GitHub pre-release with the archive.
4. Nexus, by hand: file with version and file description, changelog, description, summary, images. Set the old main file to "Old files".

## Changelog

One line per entry in the Nexus changelog form.

**0.3.0**
- New: armour patcher for Mod Organizer 2 (tools\UBESliderPrebuild.exe). Converts your outfits before the game starts and uses a closer fit along the skin where it is measurably better.
- Body shape: 3BA/CBBE presets are converted closer to the original figure, with fewer creases.
- Body shape: fixed the wrinkled body after the body was loaded again (morphs applied twice).
- Body shape: fixed shins, ankles and wrists that were too thick at low weight with OBody NG 5.3.3.
- Armour: high heels keep their pose and height. Armour converted by 0.2.0 is converted once more on first equip.
- Hair: no longer wraps around elf ears.
- RaceMenu: the "UBE Body" slider is no longer listed twice.
- Performance: body shapes and new head parts are worked out in the background, and a head that did not change is not fitted again after every armour change.
- Performance: changes of form that load a RaceMenu preset (for example Daedra Seducers) rebuild the character less often (Skyrim 1.6 and newer).
- For mod authors: mod event UBESlider_HeadReady tells when the player's UBE head is done; mod event UBESlider_Preload reads the morph files of an armour ahead (only with RaceMenu 0.4.20 on Skyrim 1.6.1170, and not if another plugin patches RaceMenu).

**0.2.0** — all files renamed from `UBEComp` to `UBESlider` (DLL, ESP, INI, log, Papyrus scripts, archive). Remove 0.1.0 completely and start a new game. The figure morph key and the `UBEComp_FigureChanged` event keep their names for companion mods. No other changes.

**0.1.0** — first public release (early release, may still contain bugs).
- RaceMenu "UBE Body" slider switches the player between vanilla/3BA and UBE 2.0 without a race change.
- 3BA armour converted to UBE in the background on first equip (converter v21), or before the game with `ubeconv-cli prebuild`.
- 3BA/CBBE figure transferred to UBE morphs, optionally for female NPCs of the fixed UBE races.
- Vanilla-layout eye and brow mods get the UBE meshes and expression TRIs; hair, scars and other head parts are fitted to the UBE head, hair smooth around the ears.
- Custom races mapped to UBE races by their MorphRace or by `[Races]` in the INI.

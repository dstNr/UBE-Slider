# Nexus release material

Everything for the Nexus Mods page of **UBE Slider**. The upload itself is done by hand on Nexus.

| Field | Value |
|---|---|
| Name | UBE Slider |
| Version | 0.2.0 (early release, may still contain bugs) |
| Category | Body, Face, and Hair |
| Adult content | yes (UBE 2.0 itself is marked adult) |
| Summary | Early release. UBE 2.0 body and head for the vanilla races, without a custom race. One RaceMenu slider; 3BA armour, 3BA/CBBE figures, eyes, brows and hair are converted or fitted to UBE automatically. |
| Description | [description.bbcode](description.bbcode) (paste in the BBCode editor) |
| Images | [images](images), in this order; rendered from game meshes, outfits by Dayhawk and the Legion of Modders (credited in the pictures) |
| Main file | `dist\UBE-Slider-0.2.0.7z`, built by `package.ps1` |
| Requirements | SKSE64 (30379), Address Library (32444), RaceMenu (19080), UBE 2.0 (92989), CBBE 3BA (30174), BodySlide and Outfit Studio (201) |
| Permissions | GPL-3.0; source link github.com/dstNr/UBE-Slider (the repository must be public before the upload) |

## Archive contents

`UBESlider.esp`, `SKSE\Plugins\UBESlider.dll` and `UBESlider.ini`, `Scripts\*.pex` with sources, the
`facegenmorphs\UBESlider.esp\races.ini`, `tools\ubeconv-cli.exe` (offline prebuild), `README.md`, `LICENSE`.
No UBE, 3BA or vanilla assets. The UBE body, hands and feet come from the user's own BodySlide build (a requirement);
converted armour and fitted head parts are generated on the user's machine. Stronger UBE expression TRIs
(`ubeconv-cli expressions`) are an optional local step and are not shipped, because they derive from other mods' assets.

## Changelog

**0.2.0** — all files renamed from `UBEComp` to `UBESlider` (DLL, ESP, INI, log, Papyrus scripts, archive). Remove 0.1.0 completely and start a new game. The figure morph key and the `UBEComp_FigureChanged` event keep their names for companion mods. No other changes.

**0.1.0** — first public release (early release, may still contain bugs).
- RaceMenu "UBE Body" slider switches the player between vanilla/3BA and UBE 2.0 without a race change.
- 3BA armour converted to UBE in the background on first equip (converter v21), or before the game with `ubeconv-cli prebuild`.
- 3BA/CBBE figure transferred to UBE morphs, optionally for female NPCs of the fixed UBE races.
- Vanilla-layout eye and brow mods get the UBE meshes and expression TRIs; hair, scars and other head parts are fitted to the UBE head, hair smooth around the ears.
- Custom races mapped to UBE races by their MorphRace or by `[Races]` in the INI.

# In-game test checklist

Fill the Result column with OK / FAIL plus a short note. Ids (P1, B6, ...) refer to the open questions in
`docs/research/engine-notes.md`; write findings back there under "In-game results".

The open visual check of the offline converter (Outfit Studio) is separate: see `docs/TESTING-pending.md`.

## Offline dry run (no game needed)

`ubeconv-cli dryrun` runs the AutoConvert pipeline against an MO2 profile and writes only below `--out`:

```
build\ubeconv-cli.exe dryrun --mo2 <MO2 instance> --profile "<profile>" --data "<game root>\Data" --out <dir> [--extra <UBE mod folder>] [--limit N]
```

`--extra` adds a mod folder above all others, e.g. UBE 2.0 before it is installed in the list. Results go to
`<dir>\dryrun.csv`; `insideBefore`/`insideAfter` count armor vertices inside the 3BA reference and the UBE body.

Result on 2026-10-07, NYA list with UBE 2.0 added via `--extra`, 800 projects spread over all 4876:

- 789 converted, 6 already UBE, 1 hand-made UBE present, 4 without a loose source. No crash, no failure.
- Armor vertices inside the body: 3BA group 2.87 % before, 2.63 % after; group without 3BA evidence 3.33 % / 3.06 %.
  Worst single item +1.2 points.
- 1.1 s per 3BA item on average, 13.6 s at most.
- UBE 2.0 itself is not yet installed in the NYA list: install it (and build the UBE body with Zeroed Sliders +
  Build Morphs) before the in-game test.

## Offline prebuild (no game needed)

`ubeconv-cli prebuild` converts the game's known armors into a mod folder (README, "Converting before the game"). Check
with a scratch `--out` first:

```
build\ubeconv-cli.exe prebuild --mo2 <MO2 instance> --profile "<profile>" --data "<game root>\Data" --out "<scratch>\UBEComp - Umwandlungen" --only crudesteel
```

| Do | Expected |
|---|---|
| First run. | Warning `not an enabled mod`; one `converted` row per armor of the game manifest and per Crude Steel project (unless `source not loose`); exit 0. Size and mtime of each prebuild manifest entry equal the game manifest's row. |
| Same command again. | Every armor `up to date`; file list unchanged. |
| An empty `meshes\!UBEGen\armor\x.nif.tmp`, then `--force --only crudesteel`. | The `.tmp` is gone, Crude Steel `converted`, one stamp per name left. |
| Run while Skyrim is running. | `Skyrim is running, nothing written`, exit 2, `--out` not created. |
| `compare` a prebuild output with the `dryrun` output of the same armor. | 0.0000 on all shapes. |

## Offline figure calibration (no game needed)

`ubeconv-cli morphs` converts every 3BA/CBBE BodySlide preset of an MO2 profile with the figure table and writes one
CSV row per preset and weight (0 and 100): `file,preset,set,weight,inputs,meanError,maxError,atBound,neckUbe,neck3ba,
shrinkUbe,shrink3ba`. `neckUbe`/`neck3ba` are the largest move of the UBE torso's neck seam (`TopSeam`) on the converted
body and in the 3BA target; `shrinkUbe`/`shrink3ba` the mean move along the normal (negative = thinner).
Presets made for UBE (`UbeNative`) are skipped and counted.

```
build\ubeconv-cli.exe morphs --mo2 <MO2 instance> --profile "<profile>" --data "<game root>\Data" --out <csv> --extra <UBE mod folder> --extra <folder with the 3BA to UBE 2.0 reference> [--reg R] [--min L] [--max H] [--neck W] [--reach D]
```

Result on 2026-10-07, the test modlist with UBE 2.0 and the reference added via `--extra`: table of 154 3BA sliders to
196 UBE sliders in 3.4 to 4.1 s, 268 presets with at least one known slider. Error is the mean vertex distance per
preset between the 3BA body and the converted UBE body, atBound the average number of UBE sliders (of 196) that sit
on a bound.

| Setting | mean error | worst | atBound (avg / max) |
|---|---|---|---|
| default (reg 0.01, 0..1) | 0.5589 | 5.181 | 4.5 / 25 |
| --reg 0.001 | 0.5526 | 5.180 | 12.0 / 33 |
| --reg 0.1 | 0.5950 | 5.221 | 0.5 / 9 |
| --max 1.5 | 0.5515 | 5.135 | 1.2 / 13 |
| --min -1 | 0.4964 | 5.074 | 5.7 / 38 |
| --min -1 --max 1.5 | 0.4924 | 5.007 | 3.2 / 26 |
| --min -1 --max 1.5 --reg 0.001 | 0.4797 | 5.006 | 13.9 / 55 |
| --min -1 --max 1.5 --reg 0.1 | 0.5484 | 5.015 | 0.1 / 4 |
| --min -2 --max 2 | 0.4882 | 4.949 | 0.6 / 10 |

Selection rule: the setting with the smallest mean error whose average atBound stays under 5 % of the UBE sliders
(9.8 of 196). Chosen: `fRegularization=0.01`, `fMin=-2.0`, `fMax=2.0` (mean error 0.4882, atBound 0.6). Allowing
negative values helps most (0.559 to 0.496); a wider range lowers atBound. Lower regularization fits slightly better
but pins over 5 % of the sliders to a bound.

Rerun on 2026-10-09 after a first in-game test (some presets gave a neck seam, others a very thin body), with the
modlist's 99 presets at weights 0 and 100:
- 61 of the 198 rows came from presets made for UBE (sets "UBE SE 2.0 Release Preview", "UBE 3.0 Release Preview",
  "UBE 2.0 Yarin Chest"). Their names shared with 3BA were read as 3BA input and converted on top of the UBE preset.
  These presets set 35 to 129 sliders only UBE has and none only 3BA has; 3BA presets set at most 2 UBE-only sliders.
  `UbeNative` (at least 10 UBE-only sliders, more than 3BA-only ones) now leaves such morphs unconverted.
- The thinness of the converted bodies matched the 3BA targets (mean move along the normal within 0.06), so the
  conversion itself does not shrink bodies.
- The neck seam moved: least squares let the few neck vertices drift. Weighting the vertices in the top 1.5 units
  (`FigureOptions::neckWeight`):

| neckWeight | neck move median / p90 / max | worst excess over the 3BA target | mean error (all 198 rows) |
|---|---|---|---|
| 1 | 0.068 / 0.150 / 0.328 | 0.226 | 0.2690 |
| 50 | 0.049 / 0.119 / 0.200 | 0.113 | 0.2689 |
| 200 | 0.040 / 0.091 / 0.149 | 0.079 | 0.2692 |
| 1000 | 0.031 / 0.064 / 0.136 | 0.048 | 0.2701 |
| 5000 | | | 0.2729 |
| 20000 | | | 0.2813 |

The 3BA target itself moves those vertices by 0.013 (median). Chosen: 1000, the largest weight before the body error
grows by more than 1 %. Without the UBE presets the mean error is 0.3864 (137 rows, worst 3.74).

The seam still showed in game. The UBE torso's neck seam is slanted: its open edge loop (83 vertices) runs from z 110.63
at the front to 114.48 at the back, so the top 1.5 units missed most of it. The weight now goes to that loop
(`SliderBody::neck`, found by `TopSeam`). On the loop, the sliders that move it most are UBE `SkinnyMorph` 0.91,
`NeckSize__HEAD>` 0.71, `UpperChestHeight_n|p__HEAD>` 0.35 and 3BA `NeckSeam` 0.67, `BigTorso` 0.22. The UBE head nif has
no BODYTRI, so the head follows none of them. Rerun over the 137 rows of 3BA presets:

| neckWeight | seam move median / p90 / max | worst excess over the 3BA target | mean error |
|---|---|---|---|
| 1 | 0.077 / 0.155 / 0.328 | 0.226 | 0.3849 |
| 50 | 0.040 / 0.075 / 0.170 | 0.085 | 0.3849 |
| 200 | 0.021 / 0.038 / 0.076 | 0.035 | 0.3853 |
| 1000 | 0.006 / 0.018 / 0.057 | 0.004 | 0.3864 |

Kept: 1000. The 3BA target moves the seam by up to 0.17.

Second in-game report: the seam still showed with thick 3BA presets, not with thin ones or UBE presets. The seam held,
but 2 to 4 edge rings below it (about 1 to 2 units; seam-to-first-ring edges 0.47 long) the converted neck bulged up to
0.31 beyond the 3BA target, mostly from `Juicy_body` (0.3 to 0.4 there), which the conversion uses to thicken the body.
Vertices nearer than `FigureOptions::neckReach` to the seam now count too, fading from `neckWeight` to 1. Bulge over the
3BA target on rings 1 to 4 (137 rows):

| neckReach | bulge median / p90 / max | seam move max | mean error |
|---|---|---|---|
| 0 | 0.102 / 0.263 / 0.312 | 0.057 | 0.3864 |
| 4 | 0.013 / 0.067 / 0.108 | 0.069 | 0.3889 |
| 6 | 0.003 / 0.034 / 0.064 | | 0.4005 |

Kept: 4 (error +0.7 %; 6 costs +3.6 %).

Rerun on 2026-12-24 with the 68 3BA/CBBE presets of the modlist (weight 100), 229 UBE sliders. A misfit along the skin does
not show, one square to it is the figure, so the first now counts less (`FigureOptions::slide`, not near the neck seam).
"Surface error" is the mean distance square to the skin, "creased" the share of the torso whose edges bend by more than 10
degrees more than on the unmorphed body:

| | surface error (mean / worst) | creased (mean / worst) | flipped faces | neck seam move (worst) |
|---|---|---|---|---|
| 3BA body with the same presets | | 0.48 % | 0.011 % | |
| slide 1 (before) | 0.165 / 0.40 | 0.26 % / 2.18 % | 0.027 % | 0.07 |
| slide 0.1 | 0.142 / 0.33 | 0.15 % / 1.04 % | 0.010 % | 0.07 |
| slide 1, morphs applied twice (STATUS.md item 10) | | 1.65 % / 13.5 % | 0.19 % | |

Kept: 0.1. Below that the surface hardly gains (0.02: a further 4 % in a trial without the neck exception) while the nipples
slide further from their place (0.17 to 0.33). Lower regularization fits closer but creases more (0.003: +70 %).

## Offline eye calibration (no game needed)

`ubeconv-cli eyes` measures how well the UV layout of eye meshes covers the UV layout of a reference mesh and prints one
CSV row per mesh: UV count, triangle count and the IoU (intersection over union) of the two rasterised UV areas
(128 x 128 cells on [-0.25, 1.25]^2). The IoU does not depend on the vertex density. The plugin runs the same measure
against the default eye meshes of the mapped vanilla races (`[Eyes] fUVIoU`): an eye mod is compatible if its mesh
reaches the threshold against at least one of them.

```
build\ubeconv-cli.exe eyes <vanilla eyesfemale.nif> <eye mesh>...
```

Why this measure: the UBE eye mesh has its own UV layout (a polar disk around (0.5, 0.75)), but it shows vanilla-layout
eye textures correctly, and UBE itself pairs it with such textures. So a foreign eye mod fits when its textures are made
for the vanilla layout, which shows in a mesh with the vanilla layout. The first version compared the UVs point by point
with the UBE mesh. That measured the vertex density instead of the layout (vanilla against vanilla scored only 0.68,
vanilla subdivided once 0.094) and could never match.

Run on 2026-10-07 on the same large mod list as before: 36 distinct playable eye meshes, none UBE-made, plus the UBE
meshes `eyesfemale.nif` and `eyesfemale_8_1.nif` (3264 triangles each). Reference: vanilla `eyesfemale.nif`. The run used the vanilla
female eye mesh as the only reference; the plugin takes the best IoU over all vanilla default eye meshes (male scored 0.95
against female in the research).

| Class | Meshes | IoU range |
|---|---|---|
| Vanilla layout (female and male, vampire, face-part halves, mod meshes) | 23 | 0.8100 to 1.0000 |
| UBE `eyesfemale.nif` | 1 | 0.4151 |
| UBE `eyesfemale_8_1.nif` | 1 | 0.2315 |
| Beast layout (Khajiit, Argonian, vanilla and mod) | 13 | 0.2633 to 0.2689 |

The gap between the classes is 0.415 to 0.810. Chosen: `fUVIoU=0.6`, the middle of the gap (0.61), rounded.

## Offline head fit calibration (no game needed)

`ubeconv-cli headfit` fits every shape of a head part (hair, hairline, brows) from the vanilla female head onto the UBE
head, the same way the plugin does, and writes the result. Everything is measured in the space of the head bone
(`NPC Head [Head]`, engine notes §12.3). Some mods store an identity global-to-skin transform for brows whose vertices
are in head-bone space, so the stored global transform would put them far from the head.

Per shape it prints:
- the vertex count
- `near`: vertices less than `fadeEnd` above or below the vanilla head
- `sitErr(ube)` and `sitErr(fit)`: the mean over the near vertices of |height over the UBE head - height over the
  vanilla head|. Height is the signed distance to the closest surface point, positive outside. 0 means the part sits
  on the UBE head exactly as on the vanilla head. `sitErr(ube)` measures the part unchanged, `sitErr(fit)` after the
  fit.
- `maxOffset`: the largest vertex move
- `poke`: points inside the part's triangles (a 1/5 barycentric grid) less than `fadeStart` above the vanilla head
  that end up under the UBE skin, of all such points

The fit moves each vertex along the UBE head's normal until its height over the UBE head equals its height over the
vanilla head. It fades out linearly between `fadeStart` and `fadeEnd` (height over the vanilla head), so long hair
keeps its fall. Vertices whose closest point lies on an open edge of either head (neck, eye and mouth holes) stay put:
there the sign of the height is unreliable. The UBE head is much denser than the vanilla head, so between a part's
vertices its skin can still poke through the part's triangles. Two lift rounds follow: points inside each triangle
(centroid, edge midpoints, points toward the corners) less than 0.5 above the vanilla head that sank under their height
lift the triangle's vertices along the UBE normal by the deficit, if it is below 0.2 (deeper means a different head
shape, not a sagging triangle).

```
build\ubeconv-cli.exe headfit <vanilla femalehead.nif> <UBE femalehead.nif> <part.nif> <out.nif> [<fadeStart> <fadeEnd>]
```

Run on 2026-10-09 with the vanilla female head, the UBE female head, two mod hairs and mod brows, fade 2..6:

| part | near | sitErr unchanged | sitErr fit | max move | poke |
|---|---|---|---|---|---|
| a mod hair | 8089 | 0.1046 | 0.0205 | 0.74 | 0 / 124654 |
| a second mod hair | 4902 | 0.1086 | 0.0204 | 1.01 | 29 / 86558 |
| a hairline (scalp) | 869 | 0.1169 | 0.0245 | 0.50 | 17 / 28565 |
| mod brows | 371 | 0.0639 | 0.0096 | 0.21 | 0 / 11404 |

The lift raises `sitErr` a little (the vertices end up slightly above their height) but stops the skin showing
through, which the first in-game test of the per-vertex fit still showed at the hairline and the brows' inner ends.

The first version moved parts by a smoothed field of nearest-vertex offsets between the two heads. Offline it only
halved the error, and in game it left brows and scars under the skin: dumps of the player's head parts showed 78 % of a
mod brow's vertices and 68 % of a scar's below the UBE head after that fit. Brows and scars lie about 0.01 above the
skin, so they need the height kept exactly. In game the plugin measures against the player's UBE head as it is, with
its chargen morphs, and takes each part's heights from the part's own .nif. Morphs move a part together with its head,
so the .nif holds the heights the part was made for. For a visual check, `out.nif` can be laid over the UBE head in
Outfit Studio.

## 0. Installation

| Do | Expected | Result |
|---|---|---|
| Install the package as MO2 mod `UBEComp` and enable it. | Mod shows in the left pane. | |
| Enable `UBEComp.esp` in the right pane (it is ESL-flagged, no regular slot used). | Plugin active. | |
| Enable UBE 2.0 (`UBE_AllRace.esp`), RaceMenu, SKSE, Address Library. | All active. | |
| Start the game once, quit. Open `UBEComp.log` in `Documents\My Games\Skyrim Special Edition\SKSE\` (GOG: `Skyrim Special Edition GOG`; not the list's own folder such as `Skyrim.INI`, which other plugins may use). | Lines: `UBEComp loaded, runtime 1.6.1170.0`, `Settings: ...`, `data loaded`, `State: loaded, UBE off`. Also: `Skee: BodyMorph interface version 4`, `Figure: started`, `Figure: conversion table ready, N 3BA sliders -> M UBE sliders, T s`. | |
| Check the log for hook lines. | `Hook InitWornArmor/AddArmor2/AddArmor3/Skin: installed`, `ArmorSelect: installed`, `Hook FaceData1: installed`, `Hook FaceData2: installed`. Any `unknown code` / `unknown patch` line: keep the hex dump. | |
| SE 1.5.97 only: check the log. | `TintSwap: disabled, face data site 1 not installed` once; no `FaceData2` hook line; the UBE toggle still works, tints stay vanilla. | |
| Check the log for `Records: 16 vanilla races mapped to UBE` and `... head part race entries added` with a number above 0. | Present. | |
| Disable `UBE_AllRace.esp`, start the game. | Log: `UBE_AllRace.esp not loaded, UBEComp disabled`; no crash; no UBE slider. | |
| Open `UBEComp.esp` in xEdit. | No errors; quest FormID shows as `xx000800` (own index); script `UBEComp_RaceMenu` attached; quest `UBEComp_RaceMenuQuest` has Start Game Enabled; ESL flag set. | |

## 1. Body and head toggle (RaceMenu slider "UBE Body")

| Do | Expected | Result | Id |
|---|---|---|---|
| New game or `showracemenu` with a Nord. Move "UBE Body" to 1. | UBE body and head visible; UBE face sliders present; log `BodySwap: UBE on`. | | |
| Move the slider back to 0. | Vanilla body and head again. | | |
| Turn UBE off in RaceMenu (slider to 0 with the menu still open). | The head is vanilla (head mesh, eyes, hair and brow lists); log `RaceMenu face data swap released`. | | P3 |
| Toggle UBE with RaceMenu open and closed. | Hair, brow and tint lists show the target race's entries. If not: add a "reopen RaceMenu" notification in `UBEComp_RaceMenu.psc` after SetUBE. | | P3 |
| UBE on, RaceMenu open: look through eyes, brows, scars, facial hair and the head list. Log: `Records: RaceMenu lists for UBE on, N head parts hidden`. | Only UBE versions (incl. UBE brow patches such as Kyoe's for UBE); hair still lists all hairs. | | P3 |
| UBE off, RaceMenu open: same lists. | No UBE parts, the HPH/vanilla parts are back. If the lists only change after reopening RaceMenu, note it (lists are built at menu open). | | P3 |
| Compare head mesh, neck seam, skin colour and 1st person after a switch (Update3DModel vs DoReset3D(true)). | Matches the new race everywhere; no seam. | | P-A6 |
| Equip "Racial Skin Variance - SPID" test: once with and once without its option "Player Vanilla". | UBE skin stays on the player. Otherwise record as known incompatibility in the README. | | P7 |
| Load with the `races.ini` entry in place (RaceMenu open in UBE mode). | UBE face sliders listed (path `:UBE_AllRace.esp\sliders\...` resolves across plugin folders). | | P4 |
| Save and load in UBE-on and UBE-off states. | State is kept in both. | | |
| Start with UBE not installed or disabled. | Clean off, no crash (see section 0). | | |
| UBE on, vanilla first person (no first-person body mod, or such a mod switched off), naked and in clothes. | Arms and hands visible; log `Records: N first-person models taken from SkinNaked` (N = 4: torso and hands, both sexes). | | P5 |

## 2. Faces and tints

| Do | Expected | Result | Id |
|---|---|---|---|
| UBE on, choose a warpaint, save, reload. | Warpaint sits correctly; the RaceMenu tint list shows the UBE entries. | | P2 |
| After a toggle, read the log line `TintSwap: X -> Y: n masks moved, ...`. | n > 0. If n = 0 and f = all, masks do not point into race assets (rule 3 is a no-op); report. | | P2 |
| Non-Nord race (e.g. Imperial): UBE on, set a warpaint from the UBE list, save, reload. | The chosen warpaint stays. | | |
| Close RaceMenu in UBE mode, and again after loading a save: look at NPC faces of the player's race and sex. | Unchanged (vanilla faces, no UBE head parts or tints). | | |
| Load a save with UBE on while the RaceMenu swap was active; start a new game from the main menu. | Vanilla NPCs show no UBE head parts or tints. Log shows `RaceMenu shows the UBE face data` / `swap restored` in pairs. | | |
| Alternate Start / new game: open RaceMenu in UBE mode. | RaceMenu lists show UBE entries; no crash. | | |

## 3. Race changes

| Do | Expected | Result | Id |
|---|---|---|---|
| `player.setrace NordRaceVampire`, then back to `NordRace`. | UBE stays. | | |
| Werewolf (or Vampire Lord) transformation and back. | Beast form without UBE body; afterwards UBE again. | | |
| Become a vampire and get cured. | UBE stays through both. | | |
| Become a vampire with UBE on. | Face (morphs), hair and warpaint stay; only parts the vampire race cannot use change (e.g. eyes). Log `BodySwap: UBE reapplied for ...`. | | |
| Cure vampirism with UBE on. | Face, hair and warpaint stay. | | |
| Return from werewolf form with UBE on. | Face, hair and warpaint stay. | | |
| In one RaceMenu session with UBE on: pick Khajiit, then Nord. | Flag goes off at Khajiit; back on Nord the hair, brow and tint lists are vanilla. | | P3 |
| Switch race inside RaceMenu with UBE on (Nord to Orc). | UBE stays on the new race; body and head consistent. | | |
| Switch to an unsupported race in RaceMenu (Khajiit). | Flag goes off; vanilla body. | | |
| Console `player.setrace KhajiitRace` outside RaceMenu with UBE on. | Known: treated like beast form (UBE paused, restored on return to a supported race). Note behaviour. | | |

## 4. Armor

| Do | Expected | Result | Id |
|---|---|---|---|
| Equip armor that has a conversion ESP (UBE AA). | UBE mesh in 1st and 3rd person. | | P-A1, P-A2 |
| Equip armor with only a `!UBE` NIF. | `!UBE` mesh used. | | |
| Equip armor without conversion (with AutoConvert off, `bEnabled=0`). | Original mesh; one line in `UBEComp_Unconverted.txt` (`Plugin<TAB>FormID<TAB>Name<TAB>Mesh`), no duplicates after re-equipping. | | |
| NPC wearing the same armors. | Unchanged (vanilla AA). | | P-A1 |
| UBE on: two armors whose ARMAs share a mesh but set different alternate textures (e.g. colour variants), both redirected. | Each shows its own textures. | | |
| Toggle 1st/3rd person and reload the save with a redirected armor. | Redirected mesh shows in both views. | | P-A2 |
| With DAV: equip an armor with a DAV variant; look at an NPC wearing a DAV variant. | Variant still applies for both. Log: hex-dump line, `engine call restored at site 1`, `Hook InitWornArmor (DAV): installed`. `site 1 holds an unknown patch`: send the hex dump. | | P-A1 |
| Body armor (slot 32) with `bSlot53Rule=0`, then also a revealing outfit. Repeat with `bSlot53Rule=1` if the torso clips through. | No torso clipping, or rule 1 fixes it. | | P1 |
| Load a UBE-on save after adding DDNG, or with hooks unavailable. | UBE switched off (vanilla body and head); HUD message `UBEComp: armor hooks unavailable - UBE body switched off` once; log `armor hooks unavailable, switching UBE off`. | | |
| Without `UBE_AllRace.esp` or with a hook missing. | The RaceMenu UBE slider does not appear. | | |

## 5. Auto conversion (3BA to UBE)

| Do | Expected | Result | Id |
|---|---|---|---|
| Start the game; read the log. | `AutoConvert: worker started`. | | |
| Equip an unconverted 3BA outfit of your choice (UBE on). | Original first; after a few seconds the UBE form, without re-equipping. Log: `conversion references loaded, about N MB`, slider-set count (about 7000 in NYA), zeroed-check result. Game stays responsive. | | |
| Look in MO2 Overwrite. | `meshes\!UBEGen\...` with `_0.nif`, `_1.nif`, `.tri`, `UBEComp.manifest`; no `.tmp` left. The file is visible right after conversion (mesh switches without a restart); a manifest rewrite works. | | |
| Change a RaceMenu/OBody preset. | The armor follows the morphs (BODYTRI points to `!UBEGen\<path>\<name>.tri`). | | |
| Restart the game, equip the same outfit. | Immediately from the cache; no new conversion. | | |
| Install a real conversion for an already generated armor. | The hand-made conversion wins over the generated one. | | |
| Gloves, boots and a revealing outfit. | No seams, UBE texture. | | |
| Build the UBE body with a preset instead of Zeroed Sliders. | Warning HUD message appears. A body built with Zeroed Sliders + Build Morphs gives no warning (tolerance 0.05, shape `BaseShape`). | | |
| A 3BA piercing (e.g. "Sharkish Piercings", "Ayleid Piercings"). | Sits accurately enough; otherwise `UBE 2.0 Nipple Piercing ref` is needed. | | B6 |
| A CBBE part without 3BA evidence, with `bConvertUnknown=1` and with `0`. | 1: converted (note in log); 0: left unconverted and listed. | | |
| Equip a helmet or circlet. | Never queued for conversion. | | |
| `[AutoConvert] bEnabled=0`. | Log `AutoConvert: off`; nothing written. | | |
| Remove the UBE BodySlide references. | Exactly one HUD message, auto conversion off, no crash. | | |
| Under MO2: converted file in Overwrite. | Visible right after conversion; manifest rewrite works (see above). | | |
| A 3BA outfit whose 3BA slider set file is replaced by another mod's file of the same name (only the CBBE project is left), e.g. vanilla clothes. | Log `no 3BA BodySlide project found, converting the 3BA game mesh`; no extra `Bra` shape, the outfit moves with body physics. | | |
| After a prebuild run (mod folder enabled), start the game and equip a prebuilt armor. | Log `prebuild manifest has N entries` and `<mesh> up to date (ok), skipped`; no `converted` line, no rebuild; DIAG shows the stamp from the prebuild folder. | | |

## 6. Figure on the UBE body

The player's 3BA or CBBE body shape from OBody, RaceMenu presets or BodySlide is converted to UBE morphs within about a second and follows every change (including UBE slider adjustments on top). UBE mode off or the feature disabled clears the converted morphs.

**Prerequisites:** 3BA installed with BodySlide project `CBBE 3BBB Body Amazing`; UBE body built with Zeroed Sliders + Build Morphs; UBE BodySlide conversion references loaded.

| Do | Expected | Result | Id |
|---|---|---|---|
| OBody: select a 3BA preset, then turn UBE on. | UBE body with similar figure. Log: `Figure: N 3BA morphs -> M UBE morphs`. | | F1, F2 |
| UBE on, OBody: select a different 3BA preset. | Figure follows within about 1 second. | | F2 |
| UBE on, OBody: select a CBBE preset. | Figure follows. Unknown slider names appear in the log at most once each (`Figure: morph {} cannot be converted, ignored`). | | |
| UBE on, RaceMenu: load a Body Morphs preset, close the menu. | Figure follows the preset. | | F2 |
| UBE on, RaceMenu: move a UBE slider. | UBE adjustments add to the converted figure (both act together). | | F2 |
| UBE off. | 3BA/CBBE figure returns immediately. Log: `Figure: UBE morphs removed`. | | |
| Save and load with UBE on, then with UBE off. | Figure matches the saved state in both cases. | | |
| Equip a converted armor (see section 5). | Armor mesh follows the figure. | | |
| Transform to werewolf and back. | Converted figure returns after the transformation. | | |
| Without RaceMenu or SKEE installed, start the game. | Log: `Figure: SKEE body morph interface unavailable, figure conversion off`. No figure conversion. | | |
| Save with UBE on and figure applied. Disable the feature (`[Figure] bEnabled=0`). Load the save. | Converted figure gone (3BA/CBBE sliders untouched). Log: `Figure: off (bEnabled=0)` and `Figure: UBE morphs removed`. | | |

## 7. Foreign eyes in UBE mode

Eye mods whose meshes have the vanilla UV layout (their textures are made for it) are listed in RaceMenu in UBE mode and,
while UBE mode is on, use the UBE eye mesh and TRIs (`[Eyes] bEnabled`, `fUVIoU`). Eye mods with beast or their own
layouts stay hidden. See "Offline eye calibration".

| Do | Expected | Result | Id |
|---|---|---|---|
| Start the game, read the log. After loading with UBE on, read it again. | At start `Eyes: N meshes checked, M compatible, K eye head parts usable in UBE mode`; after the load with UBE on `Eyes: K foreign eye head parts use the UBE eye mesh`. | | E1 |
| UBE on, RaceMenu: pick the eyes of an eye mod with the vanilla layout. | Listed, sit on the UBE head, iris texture of the mod. | | E2 |
| Look at those eyes from the front and from above and below. | Iris centred and round, no black edges visible (the UBE mesh has areas at the top and bottom without vanilla texture; the eyelids should cover them). | | E2 |
| With the swapped eyes: blink, talk (dialogue expressions), move the RaceMenu eye sliders. | No distorted or torn eyes (the TRIs match the mesh). | | E3 |
| Then look at a UBE NPC with the UBE default eyes. | Eyes unchanged (cache clean). | | E3 |
| An NPC without FaceGen data wearing vanilla eyes (e.g. a leveled NPC via `placeatme`). | Unchanged. | | E4 |
| An NPC without FaceGen data wearing the same eye-mod head part. | In UBE mode: UBE eye mesh with the mod's textures, no crash. Known side effect, see README. | | E4 |
| Save and load. | The eyes stay. | | E5 |
| UBE off, then on again. | UBE off: vanilla default eyes (the toggle resets head parts). Pick the same eye mod in RaceMenu: listed, own mesh on the vanilla head. UBE on again: UBE default eyes; pick it again: UBE mesh with the mod's textures. | | E5 |
| Become a vampire with compatible foreign eyes, then cure. | Eyes stay if the part is valid for the vampire race, else UBE default eyes; cure: same rule back. | | E6 |
| An eye mod with beast or its own layout (e.g. Khajiit eyes, or eyes with an eyelash shape). | Not listed in UBE mode. | | E7 |
| NPCs with the same eyes. | Unchanged. | | E7 |
| RaceMenu sculpt of swapped eyes in UBE mode, save, load with UBE off and on. | No broken eyes (SKEE may key sculpt data by the chargen TRI path, which is the swapped path in UBE mode). | | E8 |
| `[Eyes] bEnabled=0` with a save wearing compatible eyes in UBE mode. | The eye mod's own mesh on the UBE head until other eyes are picked (documented limit). | | E9 |

## 8. Head parts from mods in UBE mode

Hair, hairlines, brows, scars and other head parts from mods are listed in UBE mode and fitted to the UBE head
(`[HeadFit] bEnabled`, `fFadeStart`, `fFadeEnd`). Faces from mods stay hidden. See "Offline head fit calibration".

| Do | Expected | Result | Id |
|---|---|---|---|
| Start the game, read the log. | `HeadFit: N head mesh pairs, M races (… ms)`; no `HeadFit:` error. | | H1 |
| Female, UBE on, RaceMenu: pick a mod hair where the scalp showed through before. | Hair sits on the UBE head, no scalp through it; log `HeadFit: player head against the UBE reference, mean distance …` below 1.0 and `HeadFit: K head part shapes fitted`. | | H1 |
| Pick mod brows and a mod scar. | Listed in UBE mode; sit on the skin, neither float nor sink in. | | H2 |
| Pick an eye mod with a lash extra part. | Lashes sit on the UBE eyelids. | | H2 |
| Talk to an NPC (lip sync), blink. | Hairline and brows stay on the head (engine notes §12, G1). | | H3 |
| Move a face slider in RaceMenu (nose, forehead, brow height), drag it for a few seconds. | No stutter and no flicker while dragging: brows, hair and scars move with the head. About 200 ms after the slider stops, the log shows the refit once with its duration (`fitted (N ms)`), and the parts move at most slightly (engine notes §12, G2). | | H4 |
| Change the hairstyle several times in RaceMenu. | Every hairstyle fits. | | H5 |
| Save, load. Then UBE off and on again, re-picking the mod hair after each switch. | Fit back after the load. Each switch resets hair and brows to the race defaults (like the eyes, E5); the re-picked mod hair is unfitted on the vanilla head and fitted on the UBE head. A mod scar survives the switches and follows each head. | | H6 |
| A hair with SMP physics. | Fits and still moves (engine notes §12, G3). | | H7 |
| An NPC with the same hairstyle. | Unchanged (no fit). | | H8 |
| `[HeadFit] bEnabled=0`. | Log `HeadFit: off (bEnabled=0)`; UBE mode lists only UBE parts, hair and compatible eye mods, as before. | | H9 |
| With a fitted mod hair, switch to first person and back a few times; also open and close the inventory. | The hair stays on the head and does not drift outward. | | H10 |

## 9. Custom races

Needs a playable custom race whose MorphRace is a vanilla race (`[Races]` in `UBEComp.ini`, Spec F).

| Do | Expected | Result | Id |
|---|---|---|---|
| Start the game, read the log. | `Records: N races mapped to UBE, 16 of them vanilla`; one line `Records: <race> mapped to 00UBE_… (MorphRace …)` per custom race, its vampire variant on the UBE vampire race. | | R1 |
| New game or RaceMenu, pick the custom race (female), UBE on. | UBE body and head; UBE skin and face textures, skin tone from the tints; no `has no UBE counterpart` in the log. | | R2 |
| Mod hair, brows, a scar; drag a face slider. | Fitted to the UBE head as in section 8. | | R3 |
| A BodySlide or OBody preset. | Figure transferred as in section 6. | | R4 |
| Race parts of the race (tail, claws) and normal armor. | Shown; converted like any other armor where needed. | | R5 |
| UBE off, then on again. | Vanilla race body, head and textures back; then UBE again. | | R6 |
| Become a vampire, then cure it. | UBE stays on through both race changes (log `BodySwap: UBE reapplied for …`). | | R7 |
| `[Races] <race>=none`, restart. | The race is not in the log; in RaceMenu the UBE switch does nothing for it. | | R8 |
| `[Races] <race>=00UBE_DarkElfRace`, restart. | Log `mapped to 00UBE_DarkElfRace (ini)`. A misspelled target logs `is no UBE race, ignored`. | | R9 |

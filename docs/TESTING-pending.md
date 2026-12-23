# Pending manual checks

Open checks from plan 1 that need a person and Outfit Studio. Results go into `docs/measurements/baseline.md`.

## Test data

The test data is not redistributable and is never committed. Unpack it to the git-ignored `testdata` folder in the
repo (or any other folder) and set `UBECOMP_TESTDATA` to that folder. Expected layout:

- `ube` - UBE 2.0 main archive
- `refs` - UBE conversion references (with feet reference fix)
- `shlh3ba` - Sav'Har Life Hunter 2K (3BA)
- `shlhube` - ZEN UBE patch for it

## Regenerate the outputs

From the repo root in `cmd` (set `P` to each of `Cuirass v2`, `Boots`, `Gloves`, `Pants`, `Shirt`, and `N` to
`cuirass`, `boots`, `gloves`, `pants`, `shirt` to match):

```bat
set R1=%UBECOMP_TESTDATA%\ube\0base\CalienteTools\Bodyslide
set R2=%UBECOMP_TESTDATA%\refs\CalienteTools\Bodyslide
set S3=%UBECOMP_TESTDATA%\shlh3ba\Sav'Har Life Hunter 2K\CalienteTools\BodySlide\ShapeData
mkdir "%UBECOMP_TESTDATA%\out"
build\ubeconv-cli.exe convert --root "%R1%" --root "%R2%" "%S3%\[Zen] - SHLH %P%\[Zen] - SHLH %P%.nif" "%UBECOMP_TESTDATA%\out\%N%.nif" "%UBECOMP_TESTDATA%\out\%N%.tri" "armor\Sav'Har Life Hunter\shlh_%N%.tri"
build\ubeconv-cli.exe clip --root "%R1%" --root "%R2%" "%S3%\[Zen] - SHLH %P%\[Zen] - SHLH %P%.nif" "%UBECOMP_TESTDATA%\out\%N%.nif"
```

Add `--cut 0.5` or `--cut 2.0` to `convert` to try another body cut distance (default 1.0).

## Visual check in Outfit Studio (Task 8, Step 6)

- [ ] `out\cuirass.nif` - focus on `Neck guard 2` (passes only through the improvement rule)
- [ ] `out\boots.nif` - focus on `Boots_-_Heel_Blade` (passes only through the relative tolerance)
- [ ] `out\gloves.nif`
- [ ] `out\pants.nif`
- [ ] `out\shirt.nif`

For each file:
1. Does it load?
2. Does the armor sit on the UBE body?
3. Is the UBE body cut cleanly where the 3BA body was cut (B7)? If not, try `--cut 0.5 / 1.0 / 2.0` and record the best value.
4. Are bones and weights present?

## Head items in game (B2)

- [ ] Head items (helmet, hood, mask) stay unconverted in v1. Check in game on a UBE character whether they clip.

## Armor patcher and skin fit in game

Once `UBESliderPrebuild.exe` is an MO2 executable and its output mod is enabled:

- [ ] AP1: Start it from MO2 with the game closed. It names the selected profile and lists the outfits; **Patch armors** runs
  through; the results land in the output mod, nothing new in `overwrite`.
- [ ] AP2: Press **Patch armors** again: all outfits are skipped, done within a minute.
- [ ] AP3: Start the game. `UBESlider.log` says `up to date` for these armors, no `converted` line, no rebuild.
- [ ] AP4: Wear an outfit with the skin fit (state column) standing, running and sneaking: no skin through the cloth, no sharp
  creases at crotch and buttocks, buckles keep their shape.
- [ ] AP5: Change the body with OBody while wearing it: the armor follows.
- [ ] AP6: Wear an outfit that kept the standard fit: looks as before.
- [ ] AP7: Mix pieces of two outfits, one of each fit: note where one comes through the other.
- [ ] AP8: Outfits new on the skin fit (hide, draugr, dragonbone): no skin through the cloth, plates and straps keep their shape.
- [ ] AP9: NPCs with very large presets (Chubby, Thiccc) in such an outfit: note armor and preset if skin shows.

## Paints test build in game

Needs `[Paints] bEnabled=1` and the six converted files. Everything is in `UBESlider.log`: `Paints:` and `TintSwap: paint`.

| Name in RaceMenu | List |
|---|---|
| RX 29 (dragon, right arm) | body paint |
| RX 177 (small stars, thumb and fingers) | hand paint |
| Simple Toenail Polish | foot paint |
| SDZ21 Lovely Makeup 3 Eyeliner 2 Facepaint | face paint |
| SDZ21 Lovely Makeup 3 Eyeshadow 3 | warpaint |
| SDZ21 Lovely Makeup 3 Lips 1 | warpaint |

- [ ] PT1: "UBE Body" 1, choose each of the six and give it a strong colour. Does it jump to the right place, and how fast?
- [ ] PT2: Change only the colour, then choose another paint: still right?
- [ ] PT3: Close RaceMenu. Eyeshadow and lips may sit wrong for about 3 seconds, then right again. How disturbing is it?
- [ ] PT4: "UBE Body" 0: tattoos sit right on the normal body. Back to 1: right again, eyeshadow and lips too.
- [ ] PT5: Save, quit, start, load: right again without touching anything.
- [ ] PT6: First person: arm and hand right.
- [ ] PT7: Undress, change armour, change cell: the paints stay, no stutter.
- [ ] PT8: Daedra Seducers: with UBE on, change the form in RaceMenu and back, close, "UBE Body" 0: no makeup in the wrong place.
- [ ] PT9: Quit, set `[Paints] bEnabled=0`, load the save of PT5: all six are the originals (in the wrong place), none purple.
  Open and close RaceMenu once, so the log lists the makeup paths: none contains `!ubegen\paints`.

## Signal "head ready" in game

- [ ] HR1: "UBE Body" 1, close RaceMenu, change to the Daedra form and back. `UBESlider.log` has `HeadFit: head ready` after the
  last `head part shapes fitted` of each change, and hair, brows, eyes and mouth do not move any more after it.
- [ ] HR2: Stand still for a minute: no further `head ready` lines.
- [ ] HR3: "UBE Body" 0: no `head ready` lines.

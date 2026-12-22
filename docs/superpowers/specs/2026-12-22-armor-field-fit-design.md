# Fitting armors through a field around the skin (fit Field): design

2026-12-22 · Status: approved by the user, updated to what was built (section "Changes since the approval"). Builds on
prebuild ([`2026-11-06-prebuild-design.md`](2026-11-06-prebuild-design.md)). The solver of
[`2026-11-06-armor-fit-solve-design.md`](2026-11-06-armor-fit-solve-design.md) stays parked and is not needed.

## Goal

Prebuild (`ubeconv-cli prebuild`) used to convert exactly like the game (fit Fast). It shall convert armors from 3BA to UBE
better, with the skin as the border.

What was wrong, measured on the Gotha pants and nine more armors:

- Fast lifts everything about 0.25 off the skin, also where the original lies close.
- Fast warps the cloth at crotch, buttock fold and seams and leaves sharp creases there.
- OBody's sliders make that worse.

**It works when** armors sit on UBE like the original sits on 3BA, also in motion, and none gets worse than before.

Not part of it:

- The conversion inside the game. It stays Fast.
- Changes to the body. Only the armor is fitted (the user's rule).
- Cloth physics and hand-painted body zones.
- **High heels and head pieces.** They stay Fast.
  - High heels are built around raised 3BA feet, the reference has flat ones only. Recognized as before
    (`ConvertReport::heels`).
  - There is no reference skin for heads. A piece counts as one when most of its points lie above the neck seam.

## Approaches

| Approach | For | Against |
|---|---|---|
| A: tune Fast further | little work | warping and stand-off belong to the method |
| **B: field around the skin, then a border check (chosen)** | keeps shape and layers, does not tear at folds, no new library | motion and layers need a check of their own |
| C: solver (parked) | fewest points inside the skin | tore the crotch seam open (largest stretch 213.6), spikes in the buttock fold |

## What the probe showed

A throwaway program, not part of the mod. Gotha pants, before and after:

| Measure | Fast | probe |
|---|---|---|
| largest stretch at the front crotch seam | 40 % | 8 % |
| new sharp creases at rest | 17 | 2 |
| extra distance to the skin | 0.26 | 0.04 |
| new skin faces at rest | 0 | 0 |

"New skin face": skin comes through a face through which it does not come in the 3BA original.

- **Checking slider by slider is needed:** without it skin came through at the crotch (21 faces, 0 with it).
- **Hidden seams** lie inside the skin in the original already. Pulled out they stretched, so they stay there.

What the finished method reaches is in [`field-fit.md`](../../measurements/field-fit.md).

## Steps per armor

All shapes of an armor are fitted together, each weight variant (`_0`, `_1`) against the built UBE torso of that variant. The
torso is the zeroed one. No body preset takes part: the armor is built with zeroed sliders and carries its sliders in the
`.tri`, OBody sets them in game (the user's rule, 2026-12-22).

### 1. Move along

- For every armor point the shift from 3BA skin to UBE skin is averaged over the skin surface, weighted with
  `area / (distance² + ε²)²`, ε = 1.0.
- For that the skin is cut into pieces with edges up to 0.8. Skin points without an entry in the reference slider count with
  shift 0. Beyond the torso's border the skin of the full reference body goes on.
- A second field of the same kind takes the points from the UBE reference body to the built torso.
- Nothing is bound to one nearest point. In folds both sides average out instead of tearing.

### 2. Distance to the skin

- Every point shall keep the height it has over the 3BA skin in the original, at least about 0.1. It is pushed only up to
  that original height plus 0.01.
- The correction works fully up to height 2 and fades out until 4. It is spread over all shapes as a soft field.
- Points deeper than 0.8 inside the skin in the original stay that deep, blended between 0.8 and 0.3.
- Nothing is pushed out over skin that was cut away.

### 3. Rigid parts

- A connected piece (points at the same place count as connected) whose bounding box diagonal is below 3 is a rigid part:
  buckle, rivet, gem.
- After every step it gets the best common shift and rotation of its points instead of a deformation.
- For sliders that is a shift plus a linearized rotation, because SKEE adds morphs linearly.

### 4. Weights and sliders

- **Weights:** the body bone weights of an armor point come from the same field over the UBE skin instead of the 8 nearest skin
  points (reference set, all motions: 186 new skin faces instead of 451). The other rules of `TransferWeights` stay: the
  armor's own bones, fading with the distance, at most 4 bones. Both variants get the weights computed at the heavy one.
- **Sliders:** every UBE slider goes through the same field with ε = 0.1. What a softer field (0.6 before) lags
  behind the skin adds up over the many sliders of a body preset. Shifts below 0.001 are dropped.
- **One `.tri` for both variants:** sliders are computed on `_1`, the border check per slider runs against both.

### 5. Border check

Whole faces are checked (corners, edge middles, centre) in these states:

1. **Rest.**
2. **Every slider alone at 1 and at −1.** SKEE is linear: what lifts at 1 presses in at −1.
   - The correction for 1 goes into that slider's morph.
   - Where that lets new skin through at −1, it is taken back at those points.
3. **Motion:** left and right leg 60° forward, legs spread 30°, torso bent 30°, arms raised 80°, soft parts shifted. Pivots
   come from the bind pose of the UBE body (`globalToBone`), the bones from a name table in the code. The correction is
   turned back into the rest pose.

What is corrected:

- **Skin:** a spot below the least height that was not inside the skin in the original is lifted along the smoothed skin
  normal. The push spreads softly (Gauss, radius 0.8) over all nearby shapes.
- **Layers:** for points at most 0.6 away from another shape in the original it is remembered on which side they lie. When a
  point changes sides the outer layer is lifted, never the inner one pressed in. Outer is the shape that lies higher over the
  skin there in the original. Shapes that cross each other already in the original give way by half each.

**Other settings where that loses** (2026-12-22): every correction bends the armor a little, and on hands, boots and thick
folds it can cost more than it gains. An armor whose fit loses against Fast (section 6) is fitted again with up to six other
settings (`kFieldTries`): without restoring heights, with a softer field (ε = 2 or 2.2), without lifting for motions, without
pushing at rest. The first that is nowhere worse is taken; if none is, the first fit speaks for the armor. The checks of the
sliders always stay.

Limits: at most 12 rounds at rest, 5 per slider and per motion. Motions may lift a point by at most 0.4 together, so that
nothing stands off. What is left then counts in the measurement.

### 6. Never worse than before

`prebuild` converts every armor with Fast and with Field, measures both against the 3BA original and keeps one version for the
whole armor: both variants and the `.tri`.

**Pieces worn together** (the user's choice: together): Fast lifts by about 0.25, Field by 0.04. Fast panties under a Field
dress can come through. So all armors of one mesh folder form an outfit and get the same version: Field only when no piece
gets worse and at least one gets better. A tie does not stand in the way. High heels and head pieces have no say. The price:
one bad piece keeps the whole outfit on Fast.

| Measure | States | Field at most |
|---|---|---|
| new visible skin faces | rest, every motion | Fast, per state |
| edges stretched over 25 % and by at least 0.1 | rest | Fast |
| largest stretch among them | rest | Fast |
| new sharp creases (over 30°) | rest | Fast + 2 |
| layer points with swapped order | rest | Fast |
| points standing off more than 0.5 | rest | Fast + 0.5 percentage points |

- The two small tolerances keep a single crease or a few points from deciding. There is none for skin.
- A skin face is **new** when no skin lies over it in the 3BA original, neither at rest nor in the same motion. Past the
  border of the original's skin (neck, wrists) the skin counts as going on straight.
- Skin counts as **visible** unless a solid face (no alpha property) lies within 2.0 over it. It does not count where the
  outfit cuts it away, or deeper than 2.5: there the closest skin is the other side of the body.
- A layer point is **swapped** when it changes sides both of the face closest now and of the place that was closest before.
  Doubled cloth has a face on either side; the closest one alone flips without anything moving.
- Measured at other spots than the border check uses (12 random ones per face, fixed seed). Otherwise the method would grade
  itself.
- **Both variants** are measured, the worse one counts per measure.
- **Armors without a body of their own** (gloves, flat boots, jewelry) are fitted and measured against the full reference
  bodies, with the built body in place of the torso. The 3BA reference has no weights, so its rest pose counts for motions.

## Where it lives

- **Core:** `core/Field.cpp` for field, border check and rigid parts, `core/FitMeasure.cpp` for the measurement. `Convert` gets
  the choice `Fit { Fast, Field }` in `ConvertOptions`, Fast by default.
- **Flow:** `Pipeline::Prepare` converts and measures both versions into `.tmp` files, `PublishOutfit` publishes the chosen
  one as soon as all pieces of the outfit are measured. When one piece cannot be published the whole outfit is taken back. An
  interrupted outfit is converted again by the next run.
- **CLI:** `prebuild --fit field|fast` (field by default), `--group <folder>` (only these outfits, repeatable; an exact folder
  name wins over a part of one), `--force`, and `fitcheck <mesh>`, which prints the measured values of both versions.
  `fitcheck` can also measure with a body preset; that is for looking, prebuild never does it.
- **Window:** `UBESliderPrebuild.exe`, see below.
- **Plugin:** unchanged, it always converts Fast. A prebuilt armor counts as up to date for the game. When its source changes
  the game converts it with Fast until `prebuild` runs again.
- **When an outfit is converted again:** `!UBEGen\UBEComp.prebuild.field` in the output folder has one line per output:
  `output<TAB>version<TAB>key of the inputs<TAB>field|fast|none`. Only `prebuild` reads it.
  - **Built outfits are skipped** (the user's rule, 2026-12-22). The key covers the converter version, `bConvertUnknown` and
    the armors of the outfit, so only a changed armor or a new method converts again. Another built body does not;
    `--force` does.
  - `none`: nothing to convert (no 3BA armor). `--fit fast` writes version 0.
  - Only prebuild's own list counts as up to date, not the game's. Otherwise an armor the game converted with Fast would stay
    Fast forever. A newer file by the game also counts as a reason to convert again.
  - The manifest is unchanged. `ParseManifest` drops lines with an unknown column: an installed plugin would convert the
    prebuilt armors again in game, and the newer file wins.
  - `kConverterVersion` stays 22, because Fast does not change.
- **Report:** `prebuild.csv` holds per armor the chosen version, all measured values of both and the reason when Fast stayed.
- **No new dependency.**

## The window

`UBESliderPrebuild.exe` lies next to `ubeconv-cli.exe` in the mod's `tools` folder and is started from MO2 without arguments.

- It finds the MO2 instance by itself (portable or global), offers its profiles and starts with the selected one.
- It lists all outfits with their number of pieces and state, everything ticked. One button patches.
- No body preset to choose: everything is built with zeroed sliders for OBody.
- Results go to the enabled mod that already holds prebuilt armors, else to `mods\UBE Slider - Prebuilt Armour`. In that
  case the window says to enable it.
- The work runs in `ubeconv-cli.exe` as a child process that ends with the window. Cancel keeps the finished outfits.
- Plain Win32, English only.

## Run time

About 400 armors take minutes, not hours; the measured time is in [`field-fit.md`](../../measurements/field-fit.md). Many
armors run side by side on all cores with one shared thread budget, below normal priority. The run stops when Skyrim starts and goes on
next time.

## Failures

| Case | Behaviour |
|---|---|
| exception in Field or in the measurement | Fast stays, reason in the CSV |
| built torso missing or with another number of points | Field uses the torso of the ShapeData like Fast, note in the CSV |
| points stay below the skin after all rounds | no error, the measurement decides |
| bones of a motion are missing in the armor | the motion moves the bones that are there |
| Skyrim runs | nothing is written, exit code 2; started meanwhile: stops, exit code 3 |

## Changes since the approval

Values tuned on the reference set, seen by the user with images before the full run:

| What | Approved | Built |
|---|---|---|
| lift by motions together | 0.5 | 0.4 |
| rigid part below | 6 | 3 |
| push out to | least height | original height + 0.01 |
| layers of crossing shapes | outer one lifted | half each |
| skin beyond the torso's border | none | reference body goes on |
| weights through the field | to be measured | kept, 186 instead of 451 new skin faces |
| body preset in check and choice | optional | none, always zeroed |
| key of the inputs | presets, torsos, armors | armors, converter version |
| what counts as a flaw | skin under another layer, any change of length, closest layer face | only what can be seen (section 6) |
| settings per armor | one | up to seven, the first that is nowhere worse |

## Installing

Installing into the modlist and testing in game: only with the user's yes and after signing in with the project lead.

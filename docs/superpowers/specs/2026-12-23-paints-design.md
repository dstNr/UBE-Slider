# Tattoos, makeup and warpaint from normal mods on the UBE body (Paints): design

2026-12-23 · Status: approved by the user as a draft in the chat; this is the written version. First comes a small test
build ([plan](../plans/2026-12-23-paints-test-build.md)), the rest only if it passes.

## Goal

Body paints, tattoos, makeup and warpaint made for the normal female body (CBBE/3BA, vanilla head) shall sit in the right
place on the UBE body and head. Today they land somewhere else, because UBE lays its textures out differently.

**It works when** the user picks a paint in RaceMenu as always, sees it in the right place in UBE mode, and gets the
untouched original back when "UBE Body" is 0.

Not part of it:

- Skin textures (the user's words: "keine Hauttextur, sondern Bemalungen, Tätowierungen und Makeup").
- NPCs and male characters. First the player with the female UBE body and head.
- Changing any file of another mod.

## Approaches

| Approach | For | Against |
|---|---|---|
| **A: convert on demand, swap the shown texture (chosen)** | only what the character wears, originals untouched | a paint worn for the first time appears a moment late |
| B: convert everything beforehand in the patcher | no wait in game | about 3,400 textures, 53 GB, most never worn |
| C: give the overlay mesh the CBBE layout | no new textures | overlays copy the body mesh; the paint would probably smear at texture seams (not tried) |

## What the probe showed

A throwaway program outside the mod. For every point of the UBE texture it finds the point on the UBE mesh, then the matching
point on the 3BA mesh or vanilla head, and takes the colour there.

- Body, hands and feet go through BodySlide's "3BA to UBE" reference. The head is aligned at the eyelid rims, lips, mouth
  line and nose first.
- Compared with 92 paints that have a UBE version by their author (mean overlap 0 to 1, median): unchanged 0.00, first try
  0.16, aligned 0.28. Aligned is the better one in 65 of 92. Authors partly redrew their designs, so 1 is out of reach.
- Known weak spots: the upper lip edge is slightly wavy, nails are shifted a little, designs in the intimate area are inexact.

## How RaceMenu handles paints

Read in its source and scripts. The interface file shipped with the installed RaceMenu 0.4.20 declares `Overlay` and
`Override` exactly like that source.

| | Overlays | Tint layers |
|---|---|---|
| RaceMenu lists | body, hand, foot and face paint | warpaint and makeup, also most lipsticks and eyeshadows |
| Drawn as | an own mesh over the skin | mixed into the face texture by the game |
| The choice is stored | in RaceMenu's save data, apart from what is shown | only in the layer itself |
| Swapping only what is shown | yes, `SetNodeProperty` | no: whoever reads the layer reads the swapped path |

Consequences:

- **Overlays:** the save and RaceMenu presets keep the original path. RaceMenu's list reads the *shown* path when it opens,
  so it may not highlight the chosen paint. That is cosmetic.
- **Tint layers:** RaceMenu's script remembers the paths when its menu closes and writes them back after a load. So the
  originals go back into the layers the moment the menu closes, and the converted ones return a few seconds later.
- **A preset saved in RaceMenu's menu** in UBE mode contains the converted path of tint layers. Daedra Seducers does that by
  itself on every change of form in the menu. The plugin heals such a path when the preset is loaded, also with the feature
  off. Without the plugin, or for someone else, the paint is missing. Open point for after the test.

## Design

1. **Place of converted paints:** `textures\!ubegen\paints\<body|hands|face>\<original path>`. Feet use `body`, as in 3BA. The
   area is part of the path because mods offer one file for several areas (RX "Face" is also a hand paint).
2. **No memory of its own:** the original path is always the part behind `<area>\`. A path left over anywhere heals itself.
3. **Swap:** four times a second the plugin compares the paths shown on the player with what they should be and corrects the
   difference. UBE on and a converted file exists: converted path. Otherwise: original path.
4. **Conversion (after the test):** the mapping is computed once, because the meshes are fixed, and shipped as data. In the
   game only the lookup runs, on a worker thread. The result is written to the folder above and used from then on. It
   keeps the detail of the source: same size, for hand paints twice the edge length (UBE gives hands half the texels), at
   most 4K.
5. **Paints made for UBE are left alone:** "UBE" as a word of its own in the path (`!UBE\`, ` UBE `, `UBE_`), or a texture of
   the UBE races' own tint lists. A UBE paint without any such hint would be converted by mistake.
6. **Makeup per head stays as it is:** UBE Slider already remembers makeup separately for the vanilla and the UBE head.
7. **Setting:** `[Paints] bEnabled` in `UBESlider.ini`, 0 until the feature is finished. Off, only point 2 stays active for
   makeup layers.

## Test build

It contains points 1, 2, 3 and 7, no conversion. Six paints converted by the probe are supplied with it. It answers:

- Does the swap show, and does the original come back at 0?
- Do the stored choice and the save keep the original path?
- Is there a visible jump after loading, in RaceMenu and in first person?
- What does the check cost per run?

If the overlay swap fails, approach C is the fallback for overlays. If the tint swap fails, warpaint and makeup stay out of
the first version. Both need a new decision by the user.

## Left to the builder after the test

- The data format of the mapping and the texture encoder. A probe wrote a 4K BC3 texture in 0.9 s with an external tool; the
  lookup itself has not been timed in C++.
- How long old converted files are kept.

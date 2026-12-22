# Skin fit against standard fit (2026-12-22)

Full run of `ubeconv-cli prebuild` over the armors the game converted in this modlist, zeroed sliders, no preset. *Standard fit* (Fast)
is the game's own method, *skin fit* (Field) the new one. Both are measured against the 3BA original; per value the worse of
both weight variants counts. The rules are in the [spec](../superpowers/specs/2026-12-22-armor-field-fit-design.md), section 6.

## Result

- 394 armors converted (source not loose: 19, failed: 3), run time 31 minutes.
- 297 of them can have both fits. The others are head pieces and high heels, which always keep the standard fit.
- Piece by piece, the skin fit is nowhere worse for **278 of 297** armors.
- An outfit takes the skin fit only when that holds for all its pieces: **75 of 90 outfits, 234 armors**.
- 11 outfits stay on the standard fit because of a single piece.

Sum over the 297 armors with both fits:

| | standard fit | skin fit |
|---|---|---|
| new skin faces, rest | 1,141 | 600 |
| new skin faces, all motions | 19,015 | 13,265 |
| edges stretched over 25 % | 58,943 | 7,261 |
| sharp creases | 33,842 | 1,551 |
| swapped layer points | 3,533 | 521 |

## Why outfits keep the standard fit

19 pieces are worse in at least one value: new skin faces (9), swapped layer points (6), % standing off (5), largest stretch (4), sharp creases (3), stretched edges (2).

Pieces with the most new skin faces, the ones to look at first:

| Armor | worse in |
|---|---|
| `armor\aokili\dracania\cuirass_1.nif` | new skin faces (legs apart) 11 → 43 |
| `armor\aokili\shatteredroyalarmor\skirt_1.nif` | new skin faces (legs apart) 1253 → 1263 |
| `bdo reborn nereid\c_hands_1.nif` | new skin faces (bend) 9 → 19 |
| `coco_cloths\joanofarc\qipaosmp_1.nif` | new skin faces (legs apart) 1 → 10; sharp creases 1 → 6 |
| `armor\imperial\f\gauntletsheavy_1.nif` | new skin faces (rest) 0 → 4; new skin faces (leg left) 0 → 4 |
| `bdo reborn checkmate\cm_main_1.nif` | new skin faces (leg right) 0 → 4; swapped layer points 0 → 2 |
| `bdo reborn selaine\s_cloak_1.nif` | new skin faces (arms) 89 → 91 |
| `clothes\yarlclothes03\outfitf_1.nif` | new skin faces (rest) 0 → 1; new skin faces (leg left) 0 → 1 |
| `bdo reborn nereid\c_main_1.nif` | new skin faces (leg left) 0 → 1 |
| `clothes\fineclothes02\outfitf_1.nif` | largest stretch 1.01507 → 1.74001; sharp creases 17 → 27 |
| `armor\[elle] chaosrunner\top_1.nif` | stretched edges 0 → 2; largest stretch 0 → 0.256974 |
| `clothes\sheogorath\female\sheogorathoutfit_1.nif` | stretched edges 92 → 144; largest stretch 2.00539 → 5.29361 |

Outfits held back by one piece:

| Armor | worse in |
|---|---|
| `armor\aokili\shatteredroyalarmor\skirt_1.nif` | new skin faces (legs apart) 1253 → 1263 |
| `armor\aokili\dracania\cuirass_1.nif` | new skin faces (legs apart) 11 → 43 |
| `armor\[elle] chaosrunner\top_1.nif` | stretched edges 0 → 2; largest stretch 0 → 0.256974 |
| `bdo reborn checkmate\cm_main_1.nif` | new skin faces (leg right) 0 → 4; swapped layer points 0 → 2 |
| `coco_cloths\joanofarc\qipaosmp_1.nif` | new skin faces (legs apart) 1 → 10; sharp creases 1 → 6 |
| `actors\character\daedra-seducer\tails\fc\cc_tail_1.nif` | % standing off 49.7881 → 73.6617 |
| `clothes\fineclothes02\outfitf_1.nif` | largest stretch 1.01507 → 1.74001; sharp creases 17 → 27 |
| `armor\imperial\f\gauntletsheavy_1.nif` | new skin faces (rest) 0 → 4; new skin faces (leg left) 0 → 4 |
| `clothes\yarlclothes03\outfitf_1.nif` | new skin faces (rest) 0 → 1; new skin faces (leg left) 0 → 1 |
| `clothes\sheogorath\female\sheogorathoutfit_1.nif` | stretched edges 92 → 144; largest stretch 2.00539 → 5.29361 |
| `armor\claws\clawsblackf_1.nif` | % standing off 0 → 75.1566 |

## Reference set

The 15 armors the method was tuned on. With a body preset (Lush and Lithe, weight 70), as measured while tuning, 10 of 15 won
and 7 of the 10 probe armors.

| Armor | skin fit |
|---|---|
| `bdo reborn gotha rensa f\gr_main_1.nif` | fits better |
| `armor\bandit\1stpersonbodyf_1.nif` | fits better |
| `armor\hide\f\1stpersoncuirassheavy_1.nif` | fits better |
| `armor\iron\f\cuirassheavy_1.nif` | fits better |
| `clothes\monk\1stpersonmonkrobes_f_1.nif` | fits better |
| `dlc01\clothes\vampire\vampirerobesf_v2_1.nif` | fits better |
| `hwybee\silverdesire\silver desire sfw top_1.nif` | fits better |
| `bdo reborn nereid\c_main_1.nif` | worse: new skin faces (leg left) 0 → 1 |
| `armor\orcish\cuirassf_1.nif` | fits better |
| `hmmworks\marika_the_eternal\dress_1.nif` | fits better |
| `armor\orcish\gauntletsf_1.nif` | fits better |
| `armor\orcish\bootsf_1.nif` | fits better |
| `hmmworks\marika_the_eternal\belt_1.nif` | fits better |
| `hmmworks\marika_the_eternal\panties_1.nif` | fits better |
| `hmmworks\marika_the_eternal\heels_1.nif` | standard fit only |

## With body presets

The choice above uses no preset. As a check, visible skin faces with six real body presets at weight 70, summed over the
armors with the skin fit.

147 armors that had the standard fit before:

| | standard fit | skin fit | armors better | armors worse |
|---|---|---|---|---|
| no preset (zeroed) | 507 | 342 | 21 | 1 |
| Lush and Lithe Nude | 628 | 372 | 30 | 5 |
| Big | 1,800 | 811 | 30 | 36 |
| Chubby | 13,807 | 18,001 | 16 | 41 |
| Thiccc | 9,242 | 8,005 | 48 | 31 |
| Skinny | 165 | 36 | 19 | 4 |
| UBE Slim Curvy3 | 504 | 345 | 21 | 1 |

87 armors that had the skin fit already (first full run against this one):

| | before | now | armors better | armors worse |
|---|---|---|---|---|
| no preset (zeroed) | 270 | 270 | 0 | 0 |
| Lush and Lithe Nude | 691 | 371 | 25 | 2 |
| Big | 2,593 | 658 | 38 | 2 |
| Chubby | 11,041 | 5,626 | 29 | 4 |
| Thiccc | 8,120 | 3,372 | 36 | 5 |
| Skinny | 77 | 70 | 3 | 1 |
| UBE Slim Curvy3 | 282 | 276 | 6 | 0 |

## What the check of the measurement changed

The first full run gave the skin fit to 43 of 90 outfits. Looking at the pieces that lost showed errors in the measure itself:

- Skin in the original counted as "through" although it was far away or past the open border of the body.
- Skin under a solid layer, on the far side or cut away in the file counted as visible.
- Tiny edges counted as stretched although the change was too small to see.
- Doubled cloth counted as swapped layers although it has no order to lose.

The rules for the choice are unchanged. Where the first setting of the field still loses, up to six others are tried.

## Known weaknesses of the measurement

- Sliders are checked one by one, not in sum, and no preset takes part. Presets with many strong sliders can show more skin
  than the standard fit, see the table above.
- Counts are faces, not areas: one large face weighs as much as a small one.

## What tuning changed

Mostly the method, not its numbers; all with tests in `tests/test_field.cpp`:

- Spots are pushed up to their original height only. A fixed target lifted linings and plate rims that run into the body.
- The field averages over a fixed area instead of the nearest points; dense meshes were pulled about.
- Pushes that do not help stop after two tries.
- Lifts for motions keep rigid parts rigid and move layers together.
- Large faces are checked finer.
- Skin beyond the 3BA body of the file (neckline) is covered.
- Two shapes that already cross in the original give way by half each.
- Pieces without a body of their own are measured against the built body instead of the reference body.

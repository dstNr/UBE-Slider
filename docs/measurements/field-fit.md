# Skin fit against standard fit (2026-12-22)

Full run of `ubeconv-cli prebuild` over the armors the game converted in this modlist, zeroed sliders, no preset. *Standard fit* (Fast)
is the game's own method, *skin fit* (Field) the new one. Both are measured against the 3BA original; per value the worse of
both weight variants counts. The rules are in the [spec](../superpowers/specs/2026-12-22-armor-field-fit-design.md), section 6.

## Result

- 394 armors converted (source not loose: 19, failed: 3), run time 20 minutes.
- 297 of them can have both fits. The others are head pieces and high heels, which always keep the standard fit.
- Piece by piece, the skin fit is nowhere worse for **209 of 297** armors.
- An outfit takes the skin fit only when that holds for all its pieces: **43 of 90 outfits, 87 armors**.
- 23 outfits stay on the standard fit because of a single piece.

Sum over the 297 armors with both fits:

| | standard fit | skin fit |
|---|---|---|
| new skin faces, rest | 1,863 | 2,362 |
| new skin faces, all motions | 26,463 | 25,076 |
| edges stretched over 25 % | 118,230 | 17,784 |
| sharp creases | 33,842 | 1,995 |
| swapped layer points | 10,582 | 7,352 |

## Why outfits keep the standard fit

88 pieces are worse in at least one value: new skin faces (44), swapped layer points (27), stretched edges (14), largest stretch (14), % standing off (10), sharp creases (6).

Pieces with the most new skin faces, the ones to look at first:

| Armor | worse in |
|---|---|
| `actors\character\character assets\femalebody_1.nif` | new skin faces (rest) 17 → 563; new skin faces (leg left) 17 → 567 |
| `armor\studded\female\body_1.nif` | new skin faces (rest) 0 → 76; new skin faces (leg left) 0 → 76 |
| `armor\aokili\dracania\cuirass_1.nif` | new skin faces (legs apart) 20 → 59 |
| `armor\steel\f\cuirass_1.nif` | new skin faces (rest) 6 → 35; new skin faces (leg left) 8 → 35 |
| `bdo reborn shudad\alt\f\sd_main_a_1.nif` | new skin faces (rest) 31 → 58; new skin faces (leg left) 31 → 60 |
| `armor\bandit\bodyf_1.nif` | new skin faces (rest) 18 → 36; new skin faces (leg left) 21 → 36 |
| `armor\crudesteel\crudesteelcuirassextraf_1.nif` | new skin faces (rest) 4 → 21; new skin faces (leg left) 4 → 21 |
| `armor\aokili\senecio\cuirass_1.nif` | new skin faces (rest) 22 → 32; new skin faces (leg left) 22 → 32 |
| `armor\hedgewitch\gauntlet_1.nif` | new skin faces (rest) 0 → 13; new skin faces (leg left) 0 → 13 |
| `armor\aokili\shatteredroyalarmor\cuirass_1.nif` | new skin faces (rest) 19 → 31; new skin faces (leg left) 19 → 27 |
| `armor\steel\f\1stpersoncuirass_1.nif` | new skin faces (rest) 9 → 15; new skin faces (leg left) 9 → 15 |
| `bdo reborn nereid\c_hands_1.nif` | new skin faces (bend) 9 → 19 |

Outfits held back by one piece:

| Armor | worse in |
|---|---|
| `armor\[elle] chaosrunner\top_1.nif` | stretched edges 13 → 29; swapped layer points 0 → 11 |
| `armor\[elle] tavern maid\top_1.nif` | stretched edges 53 → 65 |
| `armor\dd - werehunter\dd - werehunter belt_1.nif` | swapped layer points 3 → 7 |
| `yoerksun\shadow rabbit\gloves_1.nif` | swapped layer points 3 → 8 |
| `armor\[elle] bio spike\vambraces_1.nif` | stretched edges 184 → 294 |
| `actors\character\character assets\femalebody_1.nif` | new skin faces (rest) 17 → 563; new skin faces (leg left) 17 → 567 |
| `coco_cloths\joanofarc\qipaosmp_1.nif` | new skin faces (legs apart) 1 → 5; sharp creases 1 → 6 |
| `clothes\minerclothes\1stpersonminerclothesf_1.nif` | stretched edges 42 → 368; largest stretch 1.3776 → 8.31163 |
| `armor\draugr\draugrarmorfemale_1.nif` | new skin faces (rest) 2 → 8; new skin faces (leg left) 2 → 8 |
| `armor\aokili\senecio\cuirass_1.nif` | new skin faces (rest) 22 → 32; new skin faces (leg left) 22 → 32 |
| `actors\character\daedra-seducer\tails\fc\cc_tail_1.nif` | % standing off 49.7881 → 73.6617 |
| `clothes\fineclothes02\outfitf_1.nif` | largest stretch 1.01507 → 1.74001; sharp creases 17 → 27 |
| `clothes\farmclothes01\torsof_1.nif` | swapped layer points 9 → 10 |
| `clothes\yarlclothes03\outfitf_1.nif` | new skin faces (rest) 10 → 19; new skin faces (leg left) 10 → 19 |
| `armor\imperial\f\gauntletsheavy_1.nif` | new skin faces (rest) 0 → 4; new skin faces (leg left) 0 → 4 |
| `clothes\barkeeper\f\torso_1.nif` | swapped layer points 22 → 38 |
| `creationclub\bgssse021\armor\lordsmail\f\cuirass_1.nif` | new skin faces (rest) 1 → 2; new skin faces (leg left) 1 → 2 |
| `twilight princess armor\f\twilightprincess_cuirass_home_1.nif` | new skin faces (rest) 0 → 4; new skin faces (leg left) 0 → 4 |
| `armor\claws\clawsblackf_1.nif` | % standing off 0 → 75.1566 |
| `tmhousecarls\lydiacuirassf_1.nif` | new skin faces (rest) 985 → 988; new skin faces (soft) 985 → 988 |
| `dlc01\clothes\blindmothpriest\blindmothpriestsandalsf_1.nif` | stretched edges 4 → 13; largest stretch 0.394908 → 0.425398 |
| `coco_cloths\pandora box v6\briefschain_1.nif` | swapped layer points 17 → 28 |
| `armor\scrapdwarven\scrapdwarvencuirass2f_1.nif` | new skin faces (rest) 1 → 4; new skin faces (leg left) 1 → 4 |

## Reference set

The 15 armors the method was tuned on. With a body preset (Lush and Lithe, weight 70), as measured while tuning, 10 of 15 won
and 7 of the 10 probe armors.

| Armor | skin fit |
|---|---|
| `bdo reborn gotha rensa f\gr_main_1.nif` | fits better |
| `armor\bandit\1stpersonbodyf_1.nif` | worse: new skin faces (rest) 0 → 1; new skin faces (leg left) 0 → 1 |
| `armor\hide\f\1stpersoncuirassheavy_1.nif` | fits better |
| `armor\iron\f\cuirassheavy_1.nif` | fits better |
| `clothes\monk\1stpersonmonkrobes_f_1.nif` | fits better |
| `dlc01\clothes\vampire\vampirerobesf_v2_1.nif` | fits better |
| `hwybee\silverdesire\silver desire sfw top_1.nif` | worse: swapped layer points 8 → 14 |
| `bdo reborn nereid\c_main_1.nif` | fits better |
| `armor\orcish\cuirassf_1.nif` | fits better |
| `hmmworks\marika_the_eternal\dress_1.nif` | worse: new skin faces (leg right) 0 → 1 |
| `armor\orcish\gauntletsf_1.nif` | fits better |
| `armor\orcish\bootsf_1.nif` | fits better |
| `hmmworks\marika_the_eternal\belt_1.nif` | fits better |
| `hmmworks\marika_the_eternal\panties_1.nif` | worse: swapped layer points 3 → 4 |
| `hmmworks\marika_the_eternal\heels_1.nif` | standard fit only |

## Known weaknesses of the measurement

- A sample at the open border of the skin counts as "no skin" in the original. A face there can flip by chance.
- The layer check takes the nearest face of the other shape. With doubled or folded cloth a point counts as swapped although
  nothing can be seen.
- Sliders are checked one by one, not in sum. No preset takes part.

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

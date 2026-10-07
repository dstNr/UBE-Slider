# Conversion baseline (Zen pair: Sav'Har Life Hunter 3BA vs ZEN UBE)

Converter: a79000a. Reference: "3BA to UBE 2.0" (UBE Conversion references, U 0.7).
Defaults: k = 8, cutDistance = 1.0. All values in game units.

## Reference direction (B1)
refsign: sign +1, mean(+1) 0.0135, mean(-1) 0.7537 (32482 slider entries, measured against the merged UBE torso + hands + feet).

The stored slider points from 3BA to UBE.

## Clearance to the body (acceptance criterion)

"inside" counts vertices more than 0.1 inside the body. 3BA armor is measured against the full 3BA reference body,
our converted armor against the full merged UBE body. A shape passes if inside(ours) is at most inside(3BA) + max(5, 1 % of
verts) and the mean abs change is below 0.1 or below 5 % of the 3BA mean clearance. A shape also passes if inside(ours)
is below inside(3BA), but it then needs a visual check.

| Part | Shape | verts | inside 3BA/3BA body | inside ours/UBE body | mean clearance 3BA / ours | mean abs change |
|---|---|---|---|---|---|---|
| Cuirass | Neck guard 1 | 1190 | 0 | 0 | 0.2881 / 0.2783 | 0.0151 |
| Cuirass | Neck guard 2 | 1046 | 84 | 16 | 0.5617 / 0.5640 | 0.2240 (improvement, visual check) |
| Cuirass | Blade_-_sides | 454 | 0 | 0 | 2.6417 / 2.6562 | 0.0167 |
| Cuirass | Blade_socket_-_Upper | 1110 | 0 | 0 | 1.1047 / 1.1064 | 0.0085 |
| Cuirass | Cuirass | 3754 | 20 | 20 | 0.8309 / 0.8288 | 0.0158 |
| Cuirass | Logo_H | 790 | 0 | 0 | 1.4633 / 1.4499 | 0.0147 |
| Cuirass | Logo_S | 757 | 0 | 0 | 1.5498 / 1.5400 | 0.0134 |
| Cuirass | Upper_Rim | 1147 | 0 | 0 | 0.6748 / 0.6657 | 0.0149 |
| Cuirass | Upper_Rim_-_Hood_socket | 637 | 0 | 0 | 0.7074 / 0.6928 | 0.0173 |
| Cuirass | Sleeve_Rim | 854 | 0 | 0 | 0.0413 / 0.0424 | 0.0039 |
| Cuirass | Base - Shirt_2 | 10583 | 364 | 304 | -0.0015 / 0.0046 | 0.0123 |
| Cuirass | Upper Blade | 180 | 0 | 0 | 1.7254 / 1.7237 | 0.0180 |
| Boots | bshin | 5372 | 49 | 49 | 0.4754 / 0.4840 | 0.0211 |
| Boots | Boots_-_Main | 6276 | 396 | 388 | 2.5388 / 2.5666 | 0.0594 |
| Boots | Boots_-_Heel_Blade | 776 | 0 | 0 | 5.3293 / 5.4589 | 0.1398 (2.6 % of 5.33, relative rule) |
| Gloves | Leather | 8110 | 509 | 316 | 0.0503 / 0.0626 | 0.0175 |
| Gloves | Armor - Forearm | 2066 | 0 | 0 | 0.6041 / 0.6043 | 0.0136 |
| Gloves | Armor - Palm | 2410 | 52 | 34 | 0.2218 / 0.2498 | 0.0345 |
| Gloves | Armor - Fingers | 13932 | 9 | 2 | 0.1690 / 0.1807 | 0.0152 |
| Gloves | Crystal - Envenomed | 256 | 0 | 0 | 0.1889 / 0.2058 | 0.0200 |
| Gloves | Claws | 1940 | 0 | 0 | 0.3415 / 0.3470 | 0.0079 |
| Gloves | PartDull | 12 | 0 | 0 | 0.2652 / 0.2872 | 0.0220 |
| Pants | Belts | 1549 | 0 | 0 | 0.7193 / 0.7150 | 0.0091 |
| Pants | Pants - Done | 8958 | 58 | 46 | 0.0995 / 0.0987 | 0.0112 |
| Pants | Metal | 785 | 0 | 0 | 1.1930 / 1.1984 | 0.0071 |
| Pants | Belt Holders | 4712 | 0 | 0 | 0.4209 / 0.4118 | 0.0115 |
| Shirt | Base_-_Sleeve_Rim | 854 | 0 | 0 | 0.0413 / 0.0424 | 0.0039 |
| Shirt | Breast_Acc_1_-_Crystal | 137 | 0 | 0 | 0.5422 / 0.5363 | 0.0090 |
| Shirt | Breast_Acc_1_-_Crystal.001 | 137 | 0 | 0 | 0.4426 / 0.4375 | 0.0051 |
| Shirt | Breast_Lace_Curve_Base | 1605 | 6 | 6 | 0.2438 / 0.2434 | 0.0063 |
| Shirt | Shirt_-_Metal_Acc | 3835 | 0 | 0 | 0.2492 / 0.2471 | 0.0068 |
| Shirt | Base - Shirt_2 | 10704 | 206 | 144 | 0.0024 / 0.0085 | 0.0123 |
| Shirt | Sleeve_Rim | 854 | 0 | 0 | 0.0413 / 0.0424 | 0.0039 |

All 33 armor shapes pass. Built-in 3BA bodies were replaced in Cuirass and Shirt (three body shapes each); Boots,
Gloves and Pants have none.

## Distance to Zen's hand conversion (info only, mean / max, game units)

Zen's UBE version is a hand conversion. It leaves extra room (about 0.2 to 1.0 more clearance), leaves rigid parts and
the gloves unchanged, and moves the boots by about 1 unit. Closeness to it is therefore not the acceptance criterion.

| Part | Shape | Control (3BA vs Zen) | Ours (converted vs Zen) |
|---|---|---|---|
| Cuirass | Neck guard 1 | 0.1889 / 0.5154 | 0.6835 / 1.9970 |
| Cuirass | Neck guard 2 | 0.2622 / 0.5082 | 0.3372 / 1.1632 |
| Cuirass | Blade_-_sides | 0.0792 / 0.9113 | 0.0846 / 0.6169 |
| Cuirass | Blade_socket_-_Upper | 0.0000 / 0.0002 | 0.1925 / 0.3473 |
| Cuirass | Cuirass | 0.2535 / 1.8886 | 0.3336 / 1.7638 |
| Cuirass | Logo_H | 0.0000 / 0.0001 | 0.1259 / 0.1662 |
| Cuirass | Logo_S | 0.0000 / 0.0001 | 0.1232 / 0.2005 |
| Cuirass | Upper_Rim | 0.0559 / 0.2551 | 0.6486 / 1.8548 |
| Cuirass | Upper_Rim_-_Hood_socket | 0.0964 / 0.2176 | 0.9429 / 1.8097 |
| Cuirass | Sleeve_Rim | 0.0154 / 0.0625 | 0.2093 / 0.4546 |
| Cuirass | Base - Shirt_2 | 0.3559 / 2.4091 | 0.3458 / 1.7931 |
| Cuirass | Upper Blade | 0.0001 / 0.0015 | 0.2268 / 0.4840 |
| Cuirass | BaseShape (body, nearest) | - | 0.0114 / 0.4157 |
| Boots | bshin | 1.7177 / 2.1964 | 1.7351 / 2.1730 |
| Boots | Boots_-_Main | 1.4276 / 1.9820 | 1.4929 / 2.1743 |
| Boots | Boots_-_Heel_Blade | 1.2146 / 1.9045 | 1.2523 / 1.9293 |
| Gloves | Leather | 0.0146 / 0.2193 | 0.6198 / 1.4161 |
| Gloves | Armor - Forearm | 0.4294 / 0.7493 | 0.5918 / 1.1832 |
| Gloves | Armor - Palm | 0.0121 / 0.0527 | 0.5843 / 1.3580 |
| Gloves | Armor - Fingers | 0.0014 / 0.0332 | 0.7023 / 1.4146 |
| Gloves | Crystal - Envenomed | 0.0079 / 0.0300 | 0.3778 / 0.6566 |
| Gloves | Claws | 0.0000 / 0.0000 | 1.1064 / 1.3953 |
| Gloves | PartDull | 0.0000 / 0.0000 | 0.8945 / 0.9280 |
| Pants | Belts | 0.6732 / 1.3508 | 0.3284 / 0.8820 |
| Pants | Pants - Done | 0.4810 / 2.3383 | 0.4077 / 2.0651 |
| Pants | Metal | 0.7168 / 0.8275 | 0.3143 / 0.4215 |
| Pants | Belt Holders | 0.5842 / 1.2840 | 0.2730 / 0.8577 |
| Shirt | Base_-_Sleeve_Rim | 0.0301 / 0.1147 | 0.2189 / 0.4295 |
| Shirt | Breast_Acc_1_-_Crystal | 0.0344 / 0.0359 | 0.0468 / 0.0516 |
| Shirt | Breast_Acc_1_-_Crystal.001 | 0.0396 / 0.0422 | 0.0458 / 0.0504 |
| Shirt | Breast_Lace_Curve_Base | 0.0328 / 0.0428 | 0.0714 / 0.1345 |
| Shirt | Shirt_-_Metal_Acc | 0.0382 / 0.1466 | 0.1627 / 1.9831 |
| Shirt | Base - Shirt_2 | 0.4140 / 2.1477 | 0.4247 / 2.0459 |
| Shirt | BaseShape (body, nearest) | - | 0.0000 / 0.0000 |

## Head items (B2)

| Part | Shape | 3BA vs Zen UBE mean / max |
|---|---|---|
| Helmet | VirtualGround | 0.0000 / 0.0000 |
| Helmet | TailACC | 0.0000 / 0.0000 |
| Helmet | Tail | 0.0000 / 0.0000 |
| Helmet | Tail End | 0.0000 / 0.0000 |
| Helmet | Shoulders | 0.0001 / 0.0001 |
| Helmet | Helmet - Back Lid | 0.0477 / 0.2011 |
| Helmet | Helmet - Face guard - Base | 0.2491 / 1.4447 |
| Helmet | Helmet - Top | 0.2077 / 1.0692 |
| Helmet | Helmet - Blade | 0.0023 / 0.0468 |
| Helmet | Helmet - Top 2 | 0.1248 / 0.5722 |
| Helmet | Helmet - Blade Holder | 0.0059 / 0.0912 |
| Hood | Hood - Main | 0.0244 / 0.4116 |
| Hood | Base | 0.0663 / 0.7414 |
| Mask | Mask | 0.1398 / 0.4010 |

Vertex-weighted means: Helmet 0.060 (helmet shell only 0.175), Hood 0.043, Mask 0.140.

Decision: head items stay unconverted in v1 (measurement distorted by hand edits in the comparison mod; revisit if
clipping is visible in game).

## Body cut (B7)

cutDistance = 1.0, provisional: visual check in Outfit Studio pending (see docs/TESTING-pending.md).

## Visual check pending

Open each converted part in Outfit Studio: cuirass, boots, gloves, pants and shirt (`.nif` with its `.tri`).
Look closest at Cuirass / Neck guard 2 (passes only through the improvement rule) and Boots / Boots_-_Heel_Blade
(passes only through the relative rule). For each part:
1. Does the file load?
2. Does the armor sit on the UBE body?
3. Is the body cut cleanly where the 3BA body was cut (B7)?
4. Are bones and weights present?

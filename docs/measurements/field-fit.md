# Rüstungsanpassung über ein Feld: Field gegen Fast (2026-12-22)

Gemessen mit `ubeconv-cli fitcheck` gegen das 3BA-Original, Preset „Lush and Lithe“ bei Gewicht 70, je Wert die schlechtere
der beiden Gewichtsvarianten. Fast ist das heutige Verfahren, Field das neue. Field gewinnt nur, wenn es in keinem Wert
schlechter ist (`FieldWins`, unverändert).

**Ergebnis:** 7 der 10 Proberüstungen gewinnen, darunter Gotha; 10 der 15 Rüstungen des Referenzsatzes. Vor dem Einstellen waren es
3 und 3. Das Ziel (Gotha und mindestens sieben der zehn) ist erreicht.

## Referenzsatz

Die ersten zehn sind die Proberüstungen.

| Rüstung | Fassung | neue Haut: Ruhe / Preset / Bein links / Bein rechts / Beine breit / Beugen / Arme / Weich | gedehnte Kanten Ruhe / Preset | größte Dehnung Ruhe / Preset | Knicke Ruhe / Preset | Lagen getauscht | absteh. % | Ergebnis |
|---|---|---|---|---|---|---|---|---|
| `bdo reborn gotha rensa f\gr_main_1.nif` | Fast | 0 / 0 / 38 / 31 / 0 / 0 / 0 / 0 | 77 / 1344 | 0,77 / 1,15 | 17 / 94 | 6 | 1,46 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 8 / 742 | 0,33 / 0,55 | 1 / 11 | 5 | 0,00 | **gewinnt** |
| `armor\bandit\1stpersonbodyf_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 36 / 100 | 3,78 / 4,10 | 45 / 50 | 82 | 0,00 |  |
|  | Field | 1 / 1 / 1 / 1 / 1 / 1 / 1 / 1 | 3 / 18 | 0,30 / 0,39 | 1 / 3 | 79 | 0,00 | verliert: neue Hautfläche in jeder Haltung: 0 → 1 |
| `armor\hide\f\1stpersoncuirassheavy_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 9 / 88 | 0,30 / 0,51 | 0 / 0 | 12 | 0,29 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 36 | 0,20 / 0,37 | 0 / 1 | 11 | 0,00 | **gewinnt** |
| `armor\iron\f\cuirassheavy_1.nif` | Fast | 5 / 6 / 81 / 51 / 6 / 33 / 206 / 6 | 325 / 4356 | 1,96 / 3,43 | 106 / 393 | 49 | 0,83 |  |
|  | Field | 0 / 0 / 8 / 5 / 0 / 2 / 2 / 0 | 21 / 2654 | 0,48 / 1,78 | 15 / 149 | 33 | 0,03 | **gewinnt** |
| `clothes\monk\1stpersonmonkrobes_f_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 69 / 96 | 0,81 / 0,87 | 4 / 11 | 0 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 32 / 54 | 0,49 / 0,56 | 0 / 2 | 0 | 0,00 | **gewinnt** |
| `dlc01\clothes\vampire\vampirerobesf_v2_1.nif` | Fast | 0 / 0 / 23 / 24 / 0 / 14 / 0 / 16 | 213 / 1852 | 0,75 / 2,01 | 52 / 203 | 15 | 1,73 |  |
|  | Field | 0 / 0 / 1 / 0 / 0 / 0 / 0 / 0 | 3 / 806 | 0,29 / 0,81 | 5 / 50 | 8 | 0,00 | **gewinnt** |
| `hwybee\silverdesire\silver desire sfw top_1.nif` | Fast | 6 / 6 / 6 / 6 / 6 / 12 / 579 / 20 | 40 / 6182 | 1,24 / 1,25 | 535 / 3270 | 8 | 0,43 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 849 | 0,24 / 0,59 | 0 / 35 | 16 | 0,00 | verliert: Lagenpunkte getauscht: 8 → 16 |
| `bdo reborn nereid\c_main_1.nif` | Fast | 0 / 0 / 16 / 18 / 0 / 10 / 12 / 24 | 655 / 3276 | 3,42 / 4,17 | 242 / 857 | 26 | 2,86 |  |
|  | Field | 0 / 0 / 0 / 1 / 0 / 0 / 0 / 0 | 63 / 982 | 0,39 / 4,43 | 4 / 85 | 14 | 0,00 | verliert: größte Dehnung mit Preset: 4.17 → 4.427 |
| `armor\orcish\cuirassf_1.nif` | Fast | 0 / 0 / 132 / 131 / 0 / 6 / 5 / 0 | 519 / 2376 | 3,13 / 3,51 | 192 / 522 | 91 | 0,14 |  |
|  | Field | 0 / 0 / 4 / 0 / 0 / 0 / 0 / 0 | 44 / 916 | 0,42 / 0,58 | 10 / 85 | 36 | 0,05 | **gewinnt** |
| `hmmworks\marika_the_eternal\dress_1.nif` | Fast | 0 / 0 / 31 / 27 / 0 / 0 / 0 / 0 | 274 / 1141 | 1,49 / 1,55 | 30 / 170 | 0 | 19,23 |  |
|  | Field | 0 / 0 / 28 / 22 / 0 / 0 / 0 / 0 | 0 / 576 | 0,19 / 0,59 | 0 / 36 | 0 | 0,00 | **gewinnt** |
| `armor\orcish\gauntletsf_1.nif` | Fast | 4 / 4 / 4 / 4 / 4 / 4 / 4 / 4 | 325 / 338 | 0,83 / 0,84 | 38 / 38 | 0 | 0,22 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 43 / 38 | 0,35 / 0,35 | 1 / 1 | 0 | 0,15 | **gewinnt** |
| `armor\orcish\bootsf_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 4 / 4 | 0,31 / 0,31 | 0 / 0 | 0 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,15 / 0,15 | 0 / 0 | 0 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\belt_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 95 / 2154 | 0,55 / 0,91 | 59 / 487 | 83 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 106 | 0,22 / 0,32 | 1 / 0 | 21 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\panties_1.nif` | Fast | 4 / 12 / 77 / 53 / 5 / 12 / 12 / 15 | 363 / 2085 | 5,46 / 3,32 | 224 / 440 | 3 | 0,03 |  |
|  | Field | 0 / 0 / 43 / 3 / 0 / 0 / 0 / 0 | 83 / 1380 | 0,46 / 2,82 | 4 / 111 | 4 | 0,02 | verliert: Lagenpunkte getauscht: 3 → 4 |
| `hmmworks\marika_the_eternal\heels_1.nif` | Fast | 2 / 2 / 2 / 2 / 2 / 2 / 2 / 2 | 431 / 445 | 2,55 / 2,56 | 281 / 275 | 0 | 0,64 | bleibt Fast: Absätze |

## Die drei schlechtesten Ergebnisse

1. **Silver Desire (Oberteil):** verliert mit 8 → 16 getauschten Lagenpunkten. Es sind Schnallen, die schon im Original im
   Gürtel stecken. Vor der letzten Änderung (Formen, die sich durchdringen) waren es 10; sie half dem Marika-Gürtel (95 → 21)
   und schadete hier. In allen anderen Werten ist Field weit besser (Arme 579 → 0 Hautflächen, Dehnung mit Preset 6182 → 849).
2. **Marika-Slip:** 43 Hautflächen beim Anheben des linken Beins, mehr als bei jeder anderen Rüstung (Fast: 77). Verliert mit
   3 → 4 getauschten Punkten und hält damit das ganze Outfit bei Fast.
3. **Nereid:** eine Kante unter der Brust dehnt sich mit dem Preset auf das 5,4-Fache (Fast: 5,2-Fache). Dort treffen Brust
   und Rumpf aufeinander, die das Preset verschieden weit bewegt.

Bandit (Ego-Ansicht) verliert an einer einzigen Fläche am offenen Rand der Hand.

## Ganze Outfits

Alle Teile eines Ordners bekommen dieselbe Fassung. Teile am Kopf und Absatzschuhe bleiben Fast und stimmen nicht mit ab.

**`armor\orcish`: gewinnt als Outfit.** Jedes abstimmende Teil gewinnt auch einzeln.

| Rüstung | Fassung | neue Haut: Ruhe / Preset / Bein links / Bein rechts / Beine breit / Beugen / Arme / Weich | gedehnte Kanten Ruhe / Preset | größte Dehnung Ruhe / Preset | Knicke Ruhe / Preset | Lagen getauscht | absteh. % | Ergebnis |
|---|---|---|---|---|---|---|---|---|
| `armor\orcish\cuirassf_1.nif` | Fast | 0 / 0 / 132 / 131 / 0 / 6 / 5 / 0 | 519 / 2376 | 3,13 / 3,51 | 192 / 522 | 91 | 0,14 |  |
|  | Field | 0 / 0 / 4 / 0 / 0 / 0 / 0 / 0 | 44 / 916 | 0,42 / 0,58 | 10 / 85 | 36 | 0,05 | **gewinnt** |
| `armor\orcish\cuirassfkha_1.nif` | Fast | 5 / 5 / 5 / 5 / 5 / 5 / 0 / 7 | 56 / 433 | 2,35 / 2,93 | 18 / 85 | 0 | 1,47 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 3 / 231 | 0,32 / 0,52 | 6 / 28 | 0 | 0,13 | **gewinnt** |
| `armor\orcish\gauntletsf_1.nif` | Fast | 4 / 4 / 4 / 4 / 4 / 4 / 4 / 4 | 325 / 338 | 0,83 / 0,84 | 38 / 38 | 0 | 0,22 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 43 / 38 | 0,35 / 0,35 | 1 / 1 | 0 | 0,15 | **gewinnt** |
| `armor\orcish\1stpersoncuirassf_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 71 / 282 | 0,58 / 0,62 | 5 / 30 | 8 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 14 / 121 | 0,37 / 0,52 | 0 / 4 | 1 | 0,00 | **gewinnt** |
| `armor\orcish\bootsf_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 4 / 4 | 0,31 / 0,31 | 0 / 0 | 0 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,15 / 0,15 | 0 / 0 | 0 | 0,00 | **gewinnt** |
| `armor\orcish\cuirassfarg_1.nif` | Fast | 5 / 5 / 5 / 5 / 5 / 5 / 0 / 7 | 51 / 428 | 2,35 / 2,93 | 18 / 85 | 0 | 1,49 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 3 / 231 | 0,32 / 0,52 | 6 / 28 | 0 | 0,13 | **gewinnt** |
| `armor\orcish\helmetfk_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 10 / 14 | 0,59 / 0,74 | 4 / 4 | 0 | 0,00 | bleibt Fast: Kopfteil |
| `armor\orcish\helmetf.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 4 / 4 | 0,27 / 0,27 | 0 / 0 | 14 | 0,00 | bleibt Fast: Kopfteil |
| `armor\orcish\helmetfa_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 10 / 12 | 0,59 / 0,74 | 4 / 4 | 0 | 0,00 | bleibt Fast: Kopfteil |

**`hmmworks\marika_the_eternal`: bleibt als Outfit bei Fast.** Einzeln gewinnen Kleid (beide Fassungen), Gürtel, Armreif
(`armband`), beide Halsketten und Schenkelband. Beide Slips und das Armband (`bracelet`) verlieren knapp. Das Kleid der Ego-Ansicht liegt in einem
eigenen Ordner und ist in beiden Fassungen gleich.

| Rüstung | Fassung | neue Haut: Ruhe / Preset / Bein links / Bein rechts / Beine breit / Beugen / Arme / Weich | gedehnte Kanten Ruhe / Preset | größte Dehnung Ruhe / Preset | Knicke Ruhe / Preset | Lagen getauscht | absteh. % | Ergebnis |
|---|---|---|---|---|---|---|---|---|
| `hmmworks\marika_the_eternal\dress_1.nif` | Fast | 0 / 0 / 31 / 27 / 0 / 0 / 0 / 0 | 274 / 1141 | 1,49 / 1,55 | 30 / 170 | 0 | 19,23 |  |
|  | Field | 0 / 0 / 28 / 22 / 0 / 0 / 0 / 0 | 0 / 576 | 0,19 / 0,59 | 0 / 36 | 0 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\heels_1.nif` | Fast | 2 / 2 / 2 / 2 / 2 / 2 / 2 / 2 | 431 / 445 | 2,55 / 2,56 | 281 / 275 | 0 | 0,64 | bleibt Fast: Absätze |
| `hmmworks\marika_the_eternal\dress_alpha_1.nif` | Fast | 0 / 0 / 31 / 27 / 0 / 0 / 0 / 0 | 272 / 1151 | 1,49 / 1,55 | 30 / 168 | 0 | 19,14 |  |
|  | Field | 0 / 0 / 28 / 22 / 0 / 0 / 0 / 0 | 0 / 592 | 0,19 / 0,58 | 0 / 38 | 0 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\panties_alpha_1.nif` | Fast | 4 / 12 / 77 / 53 / 5 / 12 / 12 / 15 | 363 / 2085 | 5,46 / 3,32 | 224 / 440 | 3 | 0,03 |  |
|  | Field | 0 / 0 / 43 / 3 / 0 / 0 / 0 / 0 | 83 / 1380 | 0,46 / 2,82 | 4 / 111 | 4 | 0,02 | verliert: Lagenpunkte getauscht: 3 → 4 |
| `hmmworks\marika_the_eternal\panties_1.nif` | Fast | 4 / 12 / 77 / 53 / 5 / 12 / 12 / 15 | 363 / 2085 | 5,46 / 3,32 | 224 / 440 | 3 | 0,03 |  |
|  | Field | 0 / 0 / 43 / 3 / 0 / 0 / 0 / 0 | 83 / 1380 | 0,46 / 2,82 | 4 / 111 | 4 | 0,02 | verliert: Lagenpunkte getauscht: 3 → 4 |
| `hmmworks\marika_the_eternal\armband_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 84 / 117 | 0,99 / 1,22 | 19 / 17 | 0 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 8 | 0,17 / 0,55 | 0 / 6 | 0 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\necklace_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 42 / 140 | 0,45 / 0,64 | 10 / 14 | 0 | 37,61 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,21 / 0,21 | 0 / 0 | 0 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\thighstrap_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 128 | 0,15 / 0,34 | 0 / 0 | 0 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,06 / 0,25 | 0 / 0 | 0 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\bracelet_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 25 / 16 | 0,29 / 0,29 | 0 / 0 | 0 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 29 / 0 | 0,28 / 0,25 | 0 / 0 | 0 | 0,00 | verliert: gedehnte Kanten in Ruhe: 25 → 29 |
| `hmmworks\marika_the_eternal\necklace_emissive_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 42 / 140 | 0,45 / 0,64 | 10 / 14 | 0 | 37,61 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,21 / 0,21 | 0 / 0 | 0 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\1stperson\dress_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,00 / 0,00 | 0 / 0 | 0 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,00 / 0,00 | 0 / 0 | 0 | 0,00 | kein Unterschied |
| `hmmworks\marika_the_eternal\belt_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 95 / 2154 | 0,55 / 0,91 | 59 / 487 | 83 | 0,00 |  |
|  | Field | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 106 | 0,22 / 0,32 | 1 / 0 | 21 | 0,00 | **gewinnt** |
| `hmmworks\marika_the_eternal\circlet_hair.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,14 / 0,14 | 0 / 0 | 0 | 0,00 | bleibt Fast: Kopfteil |
| `hmmworks\marika_the_eternal\hair_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 133 / 0 / 0 | 2753 / 5021 | 2,85 / 6,13 | 606 / 936 | 244 | 0,00 | bleibt Fast: Kopfteil |
| `hmmworks\marika_the_eternal\circlet_head.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 0 / 0 | 0,20 / 0,20 | 0 / 0 | 0 | 0,00 | bleibt Fast: Kopfteil |
| `hmmworks\marika_the_eternal\pot_helmet_1.nif` | Fast | 0 / 0 / 0 / 0 / 0 / 0 / 0 / 0 | 46 / 149 | 2,70 / 2,70 | 18 / 29 | 0 | 0,00 | bleibt Fast: Kopfteil |

## Was sich beim Einstellen geändert hat

Zahlen in `core/Field.h`:

| Zahl | alt | neu | Grund |
|---|---|---|---|
| `kFieldRigidSize` | 6 | 3 | größere „harte Teile“ schnitten auf der Brust durch den Stoff |
| `kFieldLiftMost` | 0,5 | 0,4 | Punkte galten sonst als abstehend (Grenze der Messung: 0,5) |
| `kFieldTarget` 0,06 | fester Zielwert | entfällt, `kFieldOver` 0,01 über der Grenze der Stelle | siehe unten |
| `kFieldCrossSpread` | – | 0,3 | Schub zwischen Formen, die sich im Original durchdringen |
| `kFieldSliderEps` | 0,6 | 0,6 | 0,8 versucht und verworfen: 10 neue Hautflächen beim Slip |

**Abweichungen vom Plan:** Vorgesehen war, nur Zahlen zu ändern, in höchstens fünf Durchgängen. Es wurden sechs volle
Durchgänge und ein Wiederholungslauf nach der Korrektur der Messung, und der größte Teil sind Änderungen am Verfahren
(`core/Field.cpp`, rund 180 Zeilen). Eine weicht vom Entwurf ab: Er sagt, die innere Lage wird nie hineingedrückt. Wo sich
zwei Formen schon im Original durchdringen, gibt es keine innere; dort weichen jetzt beide je zur Hälfte.

Die meisten Verluste kamen aus Fehlern im Verfahren. Sie sind behoben, mit Tests; nur für die Mittelung und
das gemeinsame Anheben der Lagen zeigt den Unterschied allein die Messung oben, die Tests dazu bestanden auch vorher:

- Stellen wurden immer bis 0,06 über die Haut geschoben, auch Futter und Plattenränder, die im Original in den Körper laufen.
  Jetzt nur so hoch wie im Original.
- Bei dichten Netzen mittelte das Feld nur über die nächsten Punkte statt über eine feste Fläche. Das zerrte am Stoff.
- Schübe, die nichts bewirken, liefen bis zur letzten Runde weiter. Jetzt ist nach zwei vergeblichen Versuchen Schluss.
- Das Anheben für Presets und Bewegungen verbog harte Teile und hob Lagen einzeln, durcheinander durch.
- Große Flächen wurden zu grob geprüft und ließen sich von der Mitte aus nicht anheben.
- Haut, die es am 3BA-Körper der Datei nicht gab (Halsausschnitt), wurde nicht abgedeckt.
- Die Messung nahm bei Teilen ohne eigenen Körper den Referenzkörper statt des gebauten. Das galt für beide Verfahren und
  ändert auch Werte von Fast (Halsketten: 0 → 37,6 % abstehend).

## Bekannte Schwächen der Messung

Nicht geändert, weil die Regeln beim Einstellen fest bleiben:

- Eine Probe am offenen Rand der Haut zählt im Original als „keine Haut“. Eine Fläche dort kann zufällig kippen (Bandit).
- Die Lagenprüfung nimmt die nächste Fläche der anderen Form. Bei doppeltem oder gefaltetem Stoff zählt ein Punkt als
  getauscht, ohne dass man etwas sieht.

- Eingestellt und gemessen wurde am selben Satz. Nicht dabei waren die 11 übrigen abstimmenden Teile der beiden Outfits:
  Davon gewinnen 8, 2 verlieren knapp, eins ist gleich. Zwei der 11 sind andere Fassungen von Teilen aus dem Satz.

## Laufzeit

Alle 15 Rüstungen zusammen brauchen 448 s Rechenzeit (Fast, Field und beide Messungen), also 30 s je Rüstung, die größte 75 s.
Bei drei Läufen nebeneinander dauerte der Satz rund dreieinhalb Minuten, also 14 s je Rüstung. Für die 416 Rüstungen im
Manifest dieser Installation ergibt das etwa 1,6 Stunden bei drei Läufen nebeneinander und bis zu 3,5 Stunden bei einem,
einmalig. Der Satz enthält viele große Rüstungen, die Schätzung ist also eher hoch.

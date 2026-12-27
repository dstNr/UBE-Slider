# Arbeitsstand

Stand: 2026-10-17. Alles hier ist auf `main`. Getestet ist nur, was ausdrücklich als im Spiel
bestätigt markiert ist.

## Erledigt in dieser Runde

| Commit | Inhalt | Im Spiel |
|---|---|---|
| d38dc6f | Eigene Rassen bekommen eine UBE-Rasse über `MorphRace` oder `[Races]` (Spec F) | Zuordnung im Log bestätigt, Rest offen (TESTING.md Abschnitt 9) |
| 29a5198 | AutoConvert rechnet das 3BA-Spiel-Mesh um, wenn nur ein CBBE-Projekt sichtbar ist (ein gleichnamiges `.osp` einer anderen Mod verdeckte das 3BA-Projekt) | umgerechnet, Ergebnis siehe unten |
| 4888d34 | UBE-Haut-Addons bekommen die Vanilla-First-Person-Modelle | bestätigt: Arme in First Person wieder da |
| 8ec74f2 | Head Fit: Teile behalten beim Folgen ihren eigenen Chargen-Morph (`CombineMoves`) | Zurückspringen weg, neues Problem siehe unten |
| e20b6c8, f7bd225, 9f22f3e, 105c31f | CLI: `inspect` (Partitionen, Bounds, Skinning, `.tri` mit größtem Offset), `bones` (Bind-Posen, Gewichte gegen den Körper, optional bis Höhe), `morphclip` (Durchstoßpunkte je Morph oder für ein BodySlide-Preset), `clip` (Höhenbänder, Abstand des Körpers zum Zeroed-3BA) | Werkzeug |

## Offen

### 1. Lumpen: Waden zerlöchert, Kleidung zu kurz (im Spiel bestätigt behoben)

- Ursache: Ein Addon über mehrere Slots trägt in den Neben-Slots (Item = das ARMA) denselben
  `part`-Zeiger. `Redirect` leitete nur den ersten Slot um; 34 und 38 zeigten weiter auf das
  Original, die Engine blendete deshalb Partition 38 (Waden) des `!UBEGen`-Meshes aus.
- Fix (nicht committet): Neben-Slots desselben Addons mit gleichem `part` bekommen das umgeleitete
  Modell. Tester 2026-10-15: Lumpen sitzen richtig. Slot-Log (`DIAG`) entfernt.

### 2. Lumpen: Brust, Bauch, Po clippen in Bewegung (Tester: Physik nach Neuanziehen richtig)

- Die Kleidung behielt die 3BA-Knochengewichte, der eingesetzte UBE-Körper hat eigene. Abweichung
  zum Körper nach der Umrechnung etwa doppelt so groß wie im Original (Spine1/2, Pelvis, Breast).
- Fix (nicht committet, `TransferWeights`/`MixWeights` in `core/Convert.cpp`): Körperknochen der
  Kleidung bekommen die Gewichte der k nächsten UBE-Körper-Vertices (bis 2 Einheiten voll, bis 6
  ausblendend), eigene Knochen (Rock) behalten ihren Anteil; fehlende Knochen werden ergänzt.
  Körperknochen = Knochen des UBE-Körpers und der 3BA-Referenz. CLI `bones` auf den Lumpen: Pelvis
  0.120 -> 0.013, Spine1 0.108 -> unter 0.005 (3BA-Original: 0.075 / 0.064).

### 3. Augenbrauen: Stirn bewegt sich, Braue nicht (Eyebrow Angle; Tester 2026-10-15: Brauen folgen dem Angle)

- Brows_Angle ist ein SKEE-Morph nur auf dem UBE-Kopf (`UBE_AllRace.esp` morphs.ini); fremde Brauen
  (MM_AsheBrows) haben ihn nicht, sie müssen der Kopfbewegung folgen.
- DIAG-Log: Beim Ziehen folgen die Brauen (`held=true`, Kopfbewegung bis 0.11 im Mittel). Aber nach
  jeder Slider-Änderung baut das Spiel den Spieler-3D neu (Slot-Log alle ~330 ms), die Brauen sind
  neue Geometrie, und ein voller Fit setzt sie. `FitPart` verschiebt nur entlang der Normalen und
  verliert so die seitliche Bewegung des Kopfes: die Braue springt zurück.
- Fix (nicht committet):
  - `FitPartMorphed` (`core/HeadFit.cpp`): Teil ohne Morph auf den unveränderten UBE-Referenzkopf,
    dann mit der Kopfbewegung Referenz -> aktueller Kopf mit (`FollowHead`), eigener Morph dazu
    (`CombineMoves`), zum Schluss `FitPart` auf den aktuellen Kopf. Test mit gedrehtem Kopf.
  - Neu gebaute Teile gleichen Namens übernehmen den Fit ihres Vorgängers sofort (`Done::name`),
    statt bis zum vollen Fit unangepasst zu stehen.
- DIAG-Zeilen in `plugin/HeadFit.cpp` bleiben für eine Runde drin.

### 4. Lücken am Hals (Tester 2026-10-15: Hals sieht gut aus)

- Dunkle Striche an der Halsnaht (Screenshot vom Tester).
- Ursachen (gemessen an den Lumpen): Der gebaute UBE-Körper ist nicht das ShapeData-Grundmodell,
  die Projekt-Standardwerte `SkinnyMorph` (_0) und `NipplesShowUp` gelten auch zeroed (_0 bis 0.91
  verschoben, ganze Halsnaht im Mittel 0.53 daneben). Außerdem schnitt der Zuschnitt 28 von 83
  Nahtpunkten weg.
- Fix (nicht committet): Der eingesetzte Torso kommt pro Gewichtsstufe aus dem gebauten Körper
  (`ConvertOptions::builtTorso`, AutoConvert rechnet _0 und _1 getrennt um), und eine gezeigte
  Naht bleibt mit 3 Einheiten Band ganz. Danach alle 83 Nahtpunkte exakt (beide Stufen).
- Offen, falls die Striche auch nackt oder mit UBE aus auftreten: dann ist es nicht die Kleidung.

### 5. Weitere offene Punkte

- Unsichtbarer Körper direkt nach einer Umrechnung: 2026-10-19 wieder, siehe Punkt 13.
- Behoben (nicht committet): Generierte Dateien werden einmal pro Sitzung gegen die Quelle geprüft,
  wenn das Spiel sie benutzt (`Redirect`, Fall Generated). `kConverterVersion` 4: alle bisher
  umgerechneten Outfits werden beim ersten Tragen neu umgerechnet.
- Behoben (nicht committet): Zeroed-Prüfung rechnet die Projekt-Standardwerte ein
  (`DefaultShape`); gegen die gebauten Körper des Testers Abweichung 0.0000.
- Gewichtsregler im RaceMenu wirkt mit Zeroed-Körper nur über OBody. OBody rechnet das Gewicht beim
  Anwenden des Presets ein; danach Preset neu anwenden. Kein Fehler von UBEComp.
- Blick durch den Hals in First Person mit Body In First Person: Kamera-Einstellung dieser Mod
  (Vorwärts-Versatz erhöhen), kein Fehler von UBEComp.
- Ältere Punkte: schwarze Quadrate in fremden Augen, Vanilla-Mund im UBE-Modus, UBE-Wimpern und
  Augen-Mods, Textur-Übertragung für eigene Rassen (Spec F Phase 2), Männer ungetestet,
  SE-Offset für den SliderMorph-Hook.

### 6. Lumpen folgen den OBody-Presets nicht (Tester 2026-10-17: Lumpen folgen jetzt)

- `.tri` der Lumpen geprüft: Format wie SKEE es liest, Morph-Namen gleich dem UBE-Körper, Indizes
  passen zur nif. OBody setzt die Presets auch angezogen (OBody.log).
- Defekt: Der aus dem gebauten UBE-Körper geklonte `BaseShape` brachte einen eigenen BODYTRI
  (`!UBE\Body\femalebody_tangent.tri`) mit; die nif hatte zwei.
- Fix (nicht committet): `SetBodyTri` entfernt BODYTRI unterhalb des Roots. Test dazu.
- Test 2026-10-15 abends: weiterhin nur eine Form. BodySlide-Dateien gibt es (`3BA Vanilla.osp`,
  Projekt mit `3BA Prisoner.nif`/`.osd`, OutputFile `prisonerclothes_f`). Neu erzeugte Dateien geprüft:
  ein BODYTRI am Root, eigener `.tri`-Name, Morph-Namen wie der UBE-Körper.
- Diagnose (nicht committet, `DiagMorphs` in `plugin/Figure.cpp`, `DIAG morphs:`): Knoten mit
  UBE-BODYTRI am Spieler und je Form, ob SKEE sie gemorpht hat (`SHAPEDATA`, `+`/`-`).
- Ergebnis: Lumpen getragen (Zeilen ohne Körper), aber nie ein `!UBEGen`-Knoten gelistet. Nicht
  beweiskräftig: die DIAG nutzte `GetExtraData` der Engine (Binärsuche), SKEE sucht notfalls linear
  (`NifUtils::GetExtraData`). Name der `.tri`-Shapes = Namen der nif-Geometrien (geprüft).
- DIAG v2: geht wie SKEE über `BipedAnim::objects[].partClone`, sucht linear, listet je Objekt
  Item/ARMA, BODYTRI-Fundort und `SHAPEDATA` je Geometrie.
- Ergebnis 2026-10-17: Der angezogene Lumpen-Knoten (`partClone`) hat keine Extra-Data mehr (`x0`), alle
  Geometrien ohne `SHAPEDATA`. Die Engine verwirft die Extra-Data des Roots beim Anziehen; SKEE findet
  keinen BODYTRI. Körper/Hände/Füße tragen ihn an der Geometrie (wie BodySlide) und werden gemorpht.
- Fix (nicht committet): `SetBodyTri` entfernt jeden BODYTRI und setzt ihn an die erste Geometrie.
  `kConverterVersion` 5: die Lumpen werden neu umgerechnet.

### 7. Bildschirmfüllende Spitzen kurz nach dem Anziehen (Tester 2026-10-17: nicht mehr aufgetreten)

- Ursache: Umrechnung während die Lumpen getragen wurden (17:29:33). SKEE hält `.tri`-Dateien pro
  Pfad für die Sitzung im Speicher und wendete die alte `.tri` auf das neue Mesh an.
- Fix (nicht committet): jede Umrechnung schreibt `<key>.<16 hex>.tri` und löscht ältere `.tri`
  desselben Outfits. Ein Mesh, das die Engine noch von vorher hält, verliert bis zum Neuladen die
  Morphs, statt Spitzen zu zeigen.

### 8. RaceMenu ruckelt, Brauen und Texturen werden neu angewendet (teilweise)

- Log: Während des Ziehens baut das Spiel den Spieler-3D etwa alle 330 ms neu (Körper, Hände,
  First Person). Keiner unserer `Rebuild3D`-Aufrufer hat dabei geloggt; Auslöser vermutlich RaceMenu
  oder eine andere Mod. Unser Anteil (Brauen ~0,2 s unangepasst nach jedem Neuaufbau) ist durch die
  Fit-Übernahme in Punkt 3 behoben.
- Tester 2026-10-15: ruckelt weiterhin. DIAG (`DIAG rebuild:` in `plugin/ArmorSelect.cpp`): Aufrufer-Stack
  (Modul+Offset) jedes unterschiedlichen Wegs, auf dem die Rüstung des Spielers neu aufgebaut wird.
- Runde 2026-10-17: RaceMenu kaum benutzt, Stacks nur einmal geloggt, nicht zuzuordnen. Jetzt jeder Aufruf
  mit Nummer (`DIAG rebuild #n`), der volle Stack beim ersten Mal.
- Ursache gefunden (2026-10-17): Stack beim Ziehen: Papyrus-VM -> SKSE-Native -> `Actor::DoReset3D`
  (`SkyrimSE+7270AC`, ID 40255). `DaedraSeducersRaceMenu.psc` (Daedra Seducers Redux) ruft in
  `OnSliderChanged` für jeden Slider `StateController.ForceRedraw()` = `PlayerRef.UpdateWeight(0)`: voller
  3D-Neuaufbau pro Slider-Schritt. Nicht UBEComp. Unser Anteil: nach jedem Neuaufbau ein voller Kopf-Fit
  (~50 ms, Thread) und das Wieder-Anwenden der Morphs.
- Abhilfe außerhalb von UBEComp: Patch des Skripts, `ForceRedraw` nur für die eigenen Slider
  (Form/Hörner/Schwanz/Klauen).
- Patch gebaut (2026-10-17, lokal, nicht Teil von UBEComp): MO2-Mod `Daedra Seducers - RaceMenu Redraw Fix`
  mit `DaedraSeducersRaceMenu.pex` (+ `.psc`), `ForceRedraw` nur noch bei den vier eigenen Callbacks.
- Tester 2026-10-17: kein Ruckeln mehr bei Gesichts-Slidern; bei den Daedra-Slidern selbst weiterhin (gewollt,
  dort braucht die Mod den Neuaufbau).

### 9. Manche Frisuren wirken unangepasst

- Übersprungen werden nur `_BDO_`-Shapes (unsichtbare SMP-Physik-Proxys); sichtbare Haar-Shapes
  werden gefittet. Vermutung: SMP-Frisuren, bei denen die Physik die Vertices selbst setzt
  (TESTING.md G3). Zu prüfen: sind die betroffenen Frisuren SMP-Frisuren?

### 10. OBody: 3BA/CBBE-Preset formt den Körper erst „schrumpelig“, erneutes Wählen hilft (wieder offen, Fix im Spiel zu bestätigen)

- OBody löscht nur seinen Schlüssel, setzt die Werte auf seinem Thread und wendet sie sofort an; bis
  `Figure` nachzog (einmal pro Sekunde, gedrosselt), lag das neue 3BA-Preset auf der Umrechnung des
  alten, eine Prüfung mitten im Setzen rechnete ein halbes Preset um.
- Fix (nicht committet): Prüfung alle 250 ms, umgerechnet wird erst, wenn die Werte eine Prüfung
  lang gleich blieben. Jede Umrechnung steht im Log.

- Tester 2026-10-17 nachmittags: weiterhin, auch beim Anziehen (ORefit). Log: jedes Mal, wenn UBEComp die Morphs
  anwendete, schrumpelig; jedes Mal, wenn nur OBody anwendete (gleiches Preset erneut, UBEComp rechnet nicht um),
  richtig. Gleiche Werte, anderes Anwenden: OBody ruft `ApplyBodyMorphs` aus eigenem Thread (SKEE stellt das
  Vertex-Update in die Task-Queue), UBEComp aus dem Hauptthread (SKEE schreibt sofort).
- Fix (nicht committet): `Apply()` in `plugin/Figure.cpp` ruft `ApplyBodyMorphs` aus einem eigenen Thread.
- Tester 2026-10-17 abends: beim 3BA-Pear-Preset weiter schrumpelig. Log: zweites Wählen desselben Presets (nur OBody
  wendet an, UBEComp-Werte unverändert) sieht richtig aus; beim ersten (UBEComp wendet an) schrumpelig.
- Offline ausgeschlossen: Umrechnung des Pear-Presets (`3ba-pear-default`, Strawberry body 3) ist nicht rauer als das
  3BA-Ziel; die OBody-Refit-Slider einzeln ebenso; die Körper-Morphs der Lumpen-.tri sind identisch mit der
  gebauten `femalebody_tangent.tri` (196 Morphs, 0 Abweichungen); SKEE serialisiert Anwendungen (`m_lock`); OBody
  liest nur seinen eigenen Key; niemand hört auf `Obody_ApplyMorph`.
- Vermutung: Übergangszustand, während OBody auf seinem Thread noch anwendet und Figure auf dem Hauptthread den
  UBEComp-Key leert und neu setzt.
- Fix (nicht committet, Symptom): `Apply()` wendet nach 1 s ein zweites Mal an, wie das zweite Wählen beim Tester.
- Tester 2026-10-27: weiterhin bei manchen Presets beim ersten Wählen (Pear 16:02:36, AlmuAlim McDs' Mom 16:02:56,
  Judy's Punk Ass 16:04:01; jeweils erneut gewählt). Auch beim UBE-Preset McDs' Mom, wo die Morph-Werte beim
  ersten und zweiten Wählen gleich sind: Es liegt also am Anwenden, nicht an den Werten.
- Befund im Log: Jeder OBody-Wechsel baut die 3D des Spielers neu (`DIAG rebuild #3/#1` ~40 ms danach). Der neue
  Körper erscheint ohne Morphs (`DIAG morphs` `'…'-`, ohne SHAPEDATA), SKEE morpht ihn beim Anhängen einige 100 ms
  später. Bei Judy wandte UBEComp 6 ms nach dem Eintrag „Körper ungemorpht“ an (16:04:02.304/.310); bei Lush
  (richtig) war der Körper schon gemorpht. Beim zweiten Wählen wendet UBEComp nicht an, also kein Wettlauf.
- Fix (nicht committet, `plugin/Figure.cpp`): umgerechnet und angewendet wird erst, wenn jede Form mit eigenem
  BODYTRI SKEEs SHAPEDATA hat, oder die Formen 1 s gleich blieben. Log: `Figure: waited N ms for SKEE to morph the
  new body 3D`. Der zweite Durchgang nach 1 s ist entfernt.
- Offen: BodyFitPhysics las beim zweiten Wählen (16:02:46, 16:04:08) keine UBE-Morphs mehr. DIAG: fehlt der
  `UBEComp`-Schlüssel nach einer Umrechnung, steht `Figure: the UBE morphs were removed by someone else` im Log und
  es wird neu umgerechnet.
- Test 2026-10-31: Die Zeile kommt (08:49:32, 08:58:54, 08:59:01). Bei 08:58:54 rechnete Figure aber sofort um,
  während die Eingabe sich noch änderte: Das UBE-Preset „Lush and Lithe - Nude“ galt als 3BA-Preset (81 3BA-Morphs,
  0,5 s später 77), erst 08:59:01 wieder als UBE-Preset. Ursache: Der Pfad setzte `seen = input` und übersprang das
  Stillhalten. Fix (nicht committet): Auch dort muss die Eingabe einen Check lang stillhalten.

- Ursache gefunden 2026-12-24 (SKEE-Quelltext, engine notes §11.3): Beim Anhängen eines neuen Körpers addiert SKEE die Morphs
  auf die Form, wie sie gerade ist. Hat vorher schon jemand angewendet (OBody oder UBE Slider aus einem anderen Thread), sind
  alle Morphs doppelt drin, bis zum nächsten Anwenden. Im Log vom 2026-12-21 (ab 18:20) kam jedes Mal 3 bis 143 ms nach der
  Umrechnung ein Neuaufbau. Offline: Die Umrechnung selbst ist nicht faltiger als das 3BA-Ziel; doppelt angewendet hat
  der Körper im Mittel 6-mal so viel Faltenfläche (Pear: 11-mal).
- Fix: SKEE meldet jedes Anhängen (`ActorUpdateManager`), danach und nach jeder eigenen Umrechnung wird einmal neu
  angewendet, sobald 200 ms Ruhe ist. Passte der Körper vorher nicht, steht `Figure: the body did not match its morphs (up to N units
  off, <shape>), applied again` im Log. Gilt auch für UBE-Presets und UBE-NPCs. Im Spiel zu bestätigen.
- Absturz 2026-12-24 13:29 (`skee64.dll+0x19727`) mit dem ersten Stand des Fixes: Er las die Morphs auf dem Figure-Thread, während
  BodyFitPhysics auf dem Hauptthread `VisitKeys` aufrief (engine notes §11.3). Jetzt liest der Hauptthread, höchstens 0,5 ms je
  Bild und Körper. Das Anwenden bleibt auf dem Figure-Thread; ganz sicher ist es erst mit einem BodyFitPhysics ohne `VisitKeys`.
- Dazu: Eigenes Anwenden läuft auf dem Figure-Thread; die Umrechnung wertet Abweichungen quer zur Haut
  höher als entlang der Haut (`FigureOptions::slide`, docs/TESTING.md).

### 11. Daedra Seducer: nach Verwandeln Standardkopf statt UBE-Kopf (Tester 2026-10-17: behoben)

- Die Verwandlung lädt RaceMenu-Presets (`CharGen.LoadPreset`). SKEE setzt die Standardteile der
  Rasse und übernimmt nur Preset-Teile mit dem Geschlechts-Flag des Actors. `00UBE_FemaleHead` und
  `00UBE_FemaleMouth` haben keins und fielen weg.
- Fix (nicht committet, `Records::FlagFemaleDefaults`): weibliche Standardteile der UBE-Rassen ohne
  Geschlechts-Flag bekommen „Female“.

### 12. UBE-Presets: Nippel, unterer Bauch und Po stechen leicht durch die Lumpen (Lift überarbeitet, BH-Schicht entfernt, im Spiel zu bestätigen)

- Tester 2026-10-17, vor allem Bauch und Po beim Laufen; nur bei UBE-Presets.
- Ursache: OBody legt angezogen ein Refit unter dem Key `OClothe` an (`GenerateClotheSliders` in OBody NG
  `Body.cpp`, kein `*-Refit`-Preset vorhanden): 3BA-Slider wie `NipBGone` 1, `AreolaSize` -0.3,
  `NipplePerkManga` -0.25, `NavelEven` 1, `Butt`/`AppleCheeks` -0.05, `ButtDimples`/`ButtUnderFold` 0. Bei
  3BA-Presets rechnet Figure das mit um; bei UBE-Presets wurde gar nichts umgerechnet, das Refit fiel weg.
- Fix (nicht committet, `plugin/Figure.cpp`): bei UBE-Presets werden nur die `OClothe`-Morphs umgerechnet; für
  die Erkennung UBE-Preset zählen sie nicht mit.
- Tester 2026-10-17: etwas besser, Nippel/Bauch/Po weiter leicht sichtbar, bei UBE- und 3BA-Presets.
- `morphclip` mit 025-YI-DarkMageFork: 261 Lumpen-Vertices im Körper, ohne Preset genauso viele. `clip`: das
  3BA-Original steckt im 3BA-Körper an denselben Stellen (clothes 147, clothes_underwear 50, Bra 64; mean|d| 0.02).
  Die Umrechnung ist treu, das Original-Mesh clippt.
- Möglich: im Converter Vertices knapp im Körper (bis ~1 tief) auf einen kleinen Abstand nach außen schieben.
  Risiko: Lagen (Unterwäsche unter Kleid) können sich dann gegenseitig durchstechen.
- Fix (nicht committet, Tester wollte es): Converter Step 1b, `LiftHeight` (`core/Convert.cpp`): Höhen über dem
  UBE-Körper von 3 innen bis 0.5 außen linear auf 0.05..0.5, entlang der Normalen des nächsten Körper-Vertex. Monoton,
  damit Lagen ihre Reihenfolge behalten; tiefer liegende Punkte bleiben. Test dazu. `kConverterVersion` 6.
- Offline (Lumpen, 025-YI-DarkMageFork): 261 Vertices im Körper -> 11 (alle tiefer als 3); BH und Unterwäsche 0.
- Nippel: OBodys Refit flacht sie nur mit der MCM-Option „Nipple sliders ORefit“ ab (`NippleSlidersORefitEnabled`,
  Default aus).
- Tester 2026-10-17 abends: Bauch beim Laufen, Po beim Hocken, Nippel (auch mit der OBody-Option) kommen weiter
  durch, und der BH erscheint unter den Lumpen.
- BH: Der Konverter liest die BodySlide-ShapeData (`3BA Vanilla\Body\3BA Prisoner.nif`), die eine Schicht `Bra`
  hat; die gebaute Lumpen-Mesh des Nutzers hat sie nicht (beim Bauen weggelassen). Fix (nicht committet):
  `ConvertOptions::armorShapes`, AutoConvert übergibt die Shape-Namen der gebauten Mesh; Rüstungs-Shapes, die
  dort fehlen, bleiben weg (Log: „left out as in the built mesh“). Nennt die Liste keine Rüstungs-Shape der
  Quelle, wird sie ignoriert. CLI: `convert --shapes-of <built.nif>`. Grenze: ein späterer Neubau mit anderen
  Zaps wird nicht bemerkt (das Manifest prüft die ShapeData).
- `LiftHeight` stauchte 3,5 Einheiten Tiefe auf 0,45: BH und Kleidung rückten auf Hundertstel zusammen und
  kreuzten (Unterwäsche +0.28 im Mittel, Kleidung +0.08). Ersetzt durch `LiftOffBody` (`core/Convert.cpp`):
  - Pro Körper-Vertex die nötige Anhebung des tiefsten Punkts darüber, über `kLiftRadius` 2 ausgebreitet und
    gemittelt; jeder Punkt (alle Schichten gemeinsam) bekommt die Anhebung an seinem Fußpunkt auf der Haut,
    ausgeblendet über `kLiftFade` 4 oberhalb des Abstands. Übereinanderliegende Schichten behalten ihren Abstand.
  - Mindestabstand `kLiftGap` 0.2 statt 0.05 (Skinning mischt Gewichte, knapp clippt es in Bewegung).
  - (v7, zurückgenommen) Punkte, die schon im 3BA-Original tiefer als `kLiftHidden` 0.5 im Körper lagen, zählten
    nicht.
  - Offline (Lumpen): BH-unter-Kleidung-Kreuzungen neu 2 (alter Fix 6, erster Versuch ohne Glätten 19);
    Kleidung im Mittel 0.075 verschoben; im Körper bleiben nur Punkte, die im Original tiefer als 0.5 lagen.
  - Test `LiftOffBody_LiftsLayersTogether`. `kConverterVersion` 7.
  - Tester 2026-10-17 mittags (v7): 3BA/CBBE-Presets deutlich besser, noch nicht ganz; UBE-Presets deutlich
    schlechter. Ursache: die `kLiftHidden`-Regel. Die 114 Punkte an Bauch, Po und Hüfte (z70-90), die schon im
    3BA-Original tiefer als 0.5 im Körper lagen, wurden nicht mehr angehoben: in Ruhe 125 Punkte im Körper statt 11.
  - Fix (nicht committet): Regel entfernt, alle Punkte bis `kLiftDepth` werden angehoben. Offline in Ruhe 10 im
    Körper; mit UBE-Presets weniger als v6 (FATAF 23 statt 36, BELLDANDY 24 statt 44); BH-Kreuzungen neu 2.
    Preis: Kleidung steht im Mittel 0.56 weiter ab. Ein Ausblenden proportional zur Anhebung änderte daran nichts
    (das Abstehen kommt von den tiefen Punkten selbst) und brachte mehr Kreuzungen, verworfen. `kConverterVersion` 8.
- Nippel: Die 3BA-Nippel-Slider (NipBGone, NippleDip, NippleTip, …) haben im UBE-Körper kaum ein Gegenstück und
  werden fast nicht übertragen (NippleDip 0 %, NipBGone etwa 40 %). OBodys Nippel-Abflachung wirkt auf UBE daher
  nicht; nur der Lift schützt.
- Ursache: UBE hat passende Slider (NippleFlatten, NippleLength, AreolaeSizeSmall, NipplesPerkiness, …), aber die
  Regularisierung ist ein Lambda aus dem mittleren Diagonalwert (große Körper-Slider, Hals mit Gewicht 1000) und
  hält diese kleinen, lokalen Slider bei 0.
  - Global gelockert (Lambda höchstens relativ zum eigenen Slider): Nippel besser, aber Nippel-Slider gleichen dann
    Brust-Restfehler aus, Slider am Anschlag 28 -> 112 in 58 Presets (Dremora: NippleLength +2, NippleFlatten -2).
    Verworfen.
  - Fix (nicht committet, `core/Figure.cpp`): zweite Stufe. 3BA-Nippel-Slider (Nip*/Areola*, ohne die
    Positions-Slider NippleDown/Up/Distance) werden nur auf die UBE-Nippel-Slider umgerechnet, mit eigener
    Regularisierung 0.1 relativ zum Slider (`kNippleRegularization`, `FigureTable::nippleDiag`); alles andere wie
    bisher. Test `Figure_NippleSlidersMapOntoNippleSlidersOnly`.
  - Offline: NipBGone etwa 65 % statt 40 % übertragen (Restfehler 0.145 statt 0.248 bei 0.417), NippleDip, Puffy,
    PerkManga leicht besser. Kalibrierung über 137 Presets: Slider am Anschlag 28 wie vorher, kein Preset im
    Maximalfehler schlechter, mittlerer Fehler 0.3889 -> 0.3887. Presets mit starken Nippel-Werten (Granhadd:
    Perkiness 75, AreolaSize 49) bekommen sie jetzt teilweise, vorher fielen sie weg.
- Tester 2026-10-19: Nippel stechen weiter leicht durch, nur bei UBE-Presets.
- Messung (neu: `morphclip` misst die Nippelspitzen, die 340 Vertices, die `NippleLength` am stärksten bewegt, gegen die
  Dreiecke der Kleidung; `morphs --preset <xml> [--weight W] [--refit] --out <xml>` schreibt ein 3BA-Preset als
  UBE-Preset): Spitze schon in Ruhe bündig mit der Kleidung (-0.01). Mit den 17 UBE-YI-Presets 190-300 Spitzen-Vertices
  bis 0.35 darüber; 3ba-pear-default mit Refit 4, höchstens 0.01.
- Ursachen und Fix (nicht committet, `core/Convert.cpp`, `kConverterVersion` 9):
  - Lift und Morph-Abdeckung rechneten gegen den ShapeData-Körper; eingesetzt wird der gebaute, dessen Nippel durch die
    Projekt-Standardwerte (`NipplesShowUp`) weiter vorstehen. Jetzt gegen den gebauten Torso (`skin` in `Convert`).
  - `LiftOffBody` maß nur Kleidungs-Vertex über seinem nächsten Körper-Vertex; die Spitze ist für keinen der nächste,
    das Dreieck dazwischen schneidet sie. Neu auch umgekehrt: Kleidungs-Vertices bis `kLiftBeside` 0.5 seitlich neben
    einem Körper-Vertex liegen mindestens `kLiftGap` über ihm (1.0 hob den Punkt über der Spitze zum Zelt, verworfen).
    Test `LiftOffBody_ClearsATipBeside`.
  - `MorphsFor`: Nippel-/Areola-Morphs bewegen einen Kleidungs-Vertex nach außen mindestens so weit wie der Körper unter
    ihm (`Cover`, `kCoverRadius` 1), statt nur das Mittel. Grenze: negativ gesetzt sinkt die Kleidung dort etwas
    stärker ein. Test `MorphsFor_CoverKeepsANippleTipUnder`. Für alle Slider probiert: mehr Kleidung im Körper, verworfen.
- Offline (Lumpen): Spitze in Ruhe 0.18 unter der Kleidung; mit den UBE-Presets 0-22 Spitzen-Vertices darüber (LINK,
  BELLDANDY, FATV2 einzelne bis 0.56). Kleidung im Mittel 0.006 verschoben. Shattered-Kürass: im Mittel 0.005,
  Spitzen besser, Kleidung im Körper bei BELLDANDY 203 -> 216.

### 13. Shattered Royal Armor: Körper (und alle Teile) unsichtbar direkt nach der Umrechnung

- Tester 2026-10-19. Log: jedes Shattered-Teil verschwindet aus dem Biped (`partClone` fehlt in `DIAG morphs`), sobald
  es umgerechnet ist; Kürass, Rock, Handschuhe, Stiefel gleichermaßen. Die erzeugten Dateien sind sauber (`inspect`, beide
  Gewichtsstufen gleich). Die Lumpen wurden in derselben Sitzung neu umgerechnet und blieben sichtbar.
- Unterschied: Die Shattered-Ordner (`!UBEGen\armor\…`) und -Dateien entstanden erst in dieser Sitzung, die Lumpen-Dateien
  gab es schon und die Engine hatte sie vorher geladen. Passt zur alten Notiz (unsichtbar direkt nach einer Umrechnung,
  nach Neuladen sichtbar). Ursache nicht bewiesen; andere Möglichkeit: HDT-SMP der Rüstung (`Cape.xml`).
- Diagnose und Absicherung (nicht committet, `plugin/AutoConvert.cpp`): nach jeder Umrechnung lädt UBEComp die neuen
  Meshes selbst über `BSModelDB::Demand` und loggt `AutoConvert: engine load of …: ok | failed (n)`. Scheitert das,
  bleibt in dieser Sitzung das Original (`ArmorSelect::MarkMissing`), ab dem nächsten Start die Umrechnung.
- Auswertung: `failed` = die Engine sieht die neue Datei nicht (Ordner/Datei der Sitzung). `ok` und trotzdem
  unsichtbar = nicht das Laden (dann SMP prüfen).
- Tester 2026-10-20: Shattered wird angezeigt (Log: alle `engine load … ok`), Nippel-Problem behoben.

### 14. Shattered-Kürass sieht verbuggt aus (Fix im Spiel zu bestätigen)

- Ursache: `TransferWeights` gab Rüstungs-Shapes alle Knochen der nahen UBE-Körper-Vertices und hängte fehlende an.
  `Cuirass_32` hatte im Original 9 Knochen (Spine, Pelvis, Schlüsselbeine, Oberschenkel), umgerechnet 34: Brust,
  Bauch, Po, `NPC Head`, Genital-Knochen. Die starren Platten folgten so der Körperphysik und dem Kopf. Fast alle
  Shattered-Teile betroffen (Kragen 3 -> 8, Beinschiene 4 -> 14, `Skirt_Col` 10 -> 20); die Lumpen bekamen
  `NPC Head`, Fuß- und Genital-Knochen dazu.
- Fix (nicht committet, `core/Convert.cpp`): nur Knochen, die die Shape schon hat, bekommen Gewichte vom UBE-Körper;
  es werden keine Knochen mehr angehängt. Die Lumpen behalten ihre Brust-/Bauch-/Po-Knochen (hatten sie im
  Original). Prüfung im Integrationstest. `kConverterVersion` 10.
- Offline (Kürass, gebaute Mesh): Knochen wie im Original (9/19/11/11); in Ruhe 10 Kürass-Vertices im UBE-Körper
  (3BA-Original im 3BA-Körper: 392), Positionen im Mittel 0.65, höchstens 2.8 verschoben.
- Integrationstest: Schwelle für die mittlere Abstandsänderung 0.1 -> 0.4; der Lift (`kLiftGap` 0.2) verschiebt den
  SHLH-Kürass im Mittel um 0.26 (im Körper 20 -> 0). Der Test lief bisher ohne `UBECOMP_TESTDATA` nicht.
- Render in Blender (PyNifly, `build\sra`, Höschenteil des Kürass): im Schritt Zacken, am Venushügel Beulen, an den Hüften
  steht der Bund ab, ~20 kleine Löcher in den Beinen des eingesetzten Körpers.
- Löcher (behoben, nicht committet): Der Zuschnitt verwarf UBE-Vertices weiter als 1 vom nächsten 3BA-*Vertex*; die
  3BA-Kanten an den Beinen sind 1.5-2.3 lang, eine Dreiecksmitte liegt weiter weg. Jetzt gegen Vertices, Kantenmitten und
  Dreiecksmitten (`SurfaceSamples`). Test dazu. Gebauter UBE-Torso 11 Randschleifen, eingesetzt vorher 30, jetzt ohne
  die kleinen.
- Ohne Lift ist die Umrechnung treu (392 Kürass-Punkte im Körper wie im 3BA-Original, mittlere Änderung 0.02) und sieht im
  Render sauber aus. Die Beulen und der abstehende Bund kommen vom Lift (Punkt 12): Punkte bis 2.4 tief heben über
  `kLiftRadius`/`kLiftFade` das ganze Höschen im Median um 0.9-1.5 statt 0.2-0.3 über die Haut.
- Fix (nicht committet): Der Lift misst gegen die volle Haut, aber weggeschnittene Körper-Vertices fordern keine Anhebung
  (`LiftOffBody(..., cut)`, Test). SHLH: mittlere Änderung 0.26 -> 0.05, das Unterhemd liegt auf weggeschnittener Haut.
  Beim Shattered-Höschen kaum Wirkung, dort liegt echte 3BA-Haut darunter (Gegenprobe mit strengerem Zuschnitt 0.5 für
  den Lift: keine Änderung, verworfen).
- Fix (nicht committet): Die Anhebung wird als Vektor gemittelt; in Spalten (Schritt, Pofalte) drückte jede Seite die
  Rüstung in die andere. In den Körper gedrückte Punkte 34 -> 9. Lumpen unverändert (im Körper 10, wie v9).
- Offen: Beulen und Bund bleiben, solange der Lift tiefe Punkte (bis `kLiftDepth` 3) anhebt. `kConverterVersion` 11.
- Tester 2026-10-20: Lift sieht schlecht aus, ersetzt eine Handkonvertierung nicht. Vorbild Zens SHLH-Paar (3BA und
  UBE von Hand): Zen hebt nicht punktuell, sondern legt eine gleichmäßige Schale: Shirt am Körper 0.23 über UBE
  (wir 0.01), Cuirass +0.25 nah am Körper, ab Abstand ~2 unverändert; der Körper bleibt ganz.
- Fix (nicht committet): `LiftOffBody` ist jetzt diese Schale (`kLiftGap` 0.25, `kLiftReach` 2; Punkte im Körper
  weich auf 0..0.25, über weggeschnittener Haut nur verschoben, neben dem Hautrand (Halsnaht) nichts). `kConverterVersion` 12.
- Offline, 17 YI-Presets: Lumpen Nippelspitzen über dem Stoff 187 -> 16, im Körper 271 -> 277; Shattered-Cuirass im
  Körper 2848 -> 3304 (ohne Lift 8823). Blender: sieht aus wie das Original ohne Lift, keine Beulen, kein Bund.
- Nippel-Refit (Nippelslider angezogen auf 0) gemessen: mit Schale 16 -> 0 Spitzen, ohne Abstand allein 2424 -> 1615
  (das Original clippt schon in Ruhe). Noch nicht gebaut; erst im Spiel prüfen, ob OBodys Option reicht.
- Tester 2026-10-20 (Blender): Schale weniger glatt als 3BA, Unterhose verschwindet in der Pospalte. Ursachen:
  Schritt 1 nimmt je Punkt die 8 nächsten 3BA-Vertices (springt, Stoff über der Spalte folgt der Spalte, die
  Backen gehen 0.9 mit); die Schale schob Punkte, die in der Backe steckten, entlang der Spaltenwand zur Mitte.
- Fix (nicht committet, Standard): Schritt 1 als weicher Kern (w=(1-t²)², Radius `kReshapeRadius` 3), nach außen
  mindestens so weit wie die Haut lokal (kNN), entlang der über den Kern gemittelten Normale (`ReshapeOffset`).
  Danach die Schale überall (`LiftOffBody`), Richtung und Höhe entlang der mittleren Normale über
  `kLiftDirRadius` 3: entlang der Wandnormale schob sie Stoff in Spalten seitlich zur Mitte. Tests dazu.
- Verworfen: Abstand durch Einsinken der versteckten Körperkopie. Sank bis 1.9 (Shattered) / 2.5 (Lumpen) statt
  0.25, am stärksten am Rand des Höschens, sichtbare Delle über dem Bund, Dellen unter den Ketten. Tester
  2026-10-23: der Körper soll sich gar nicht verändern, nur die Kleidung. Jetzt geprüft: 0 Körperpunkte bewegt.
  `kConverterVersion` 14.
- Testsatz `build/check` (12 Rüstungen, `run.sh`, `render_cli.py` headless), feste 17 Presets + Lush and Lithe Nude,
  Summe ohne Sav'Har (im Körper / Spitzen): ohne Abstand 19377/12042, alte Schale 3282/5819, Einsinken 4816/11169,
  jetzt 3601/4318.
- Die „Kerbe“ am hinteren Lumpen-Saum war ein Render-Artefakt: der Saum ist doppelt (Außen- und Innenfläche 0.01
  auseinander), Blender zeigte die Rückseite der Innenfläche. Der Shader ist einseitig, das Spiel blendet sie aus.
  `render_cli.py` blendet Rückseiten jetzt wie das Spiel aus (nur wenn kein Teil zweiseitig ist).
- Blender: Shattered-Höschen glatt über der Pospalte, keine Delle am Bund; Fine Clothes ohne durchstechende Nippel.
- Offen: Dwarven: Po drückt innere Lage durch die Rückenplatte (schon vor R3). Im Spiel ungetestet.
- Tester 2026-10-23: Anpassung an den Körper passt erstmal gut.

### 15. Shattered (Golden/Ebony): falsche Texturen; Stufe am Unterarm im RaceMenu (Fix im Spiel zu bestätigen)

- Texturen: Die ARMAs der Golden- und Ebony-Varianten tauschen Texturen per Alternate Textures, und die Engine nimmt
  den 3D-Index (Platz der Shape im Baum), nicht den Namen: `Chains_32` 1, `Cuirass_32` 2, `Sleeves_32` 4. Die
  Umrechnung löschte `3BA1` (Platz 0) und hängte `BaseShape` hinten an, alles rutschte um eins: Goldtextur auf
  `Cuirass_Col` und dem Körper.
- Fix (nicht committet, `core/Convert.cpp`): der UBE-Teil nimmt den Platz des ersten 3BA-Teils (`TakePlace`), weitere
  Körperteile derselben Art (`3BA_Vagina`, `3BA_Anus`) bleiben ausgeblendet statt gelöscht, damit die Shapes dahinter
  ihren Index behalten. BODYTRI an die erste sichtbare Shape. Integrationstest prüft die Plätze, `inspect` zeigt
  jetzt Baumreihenfolge mit `[3D-Index]` und `hidden`. Shattered und Qipao offline geprüft. `kConverterVersion` 15.
- Unterarm: Das Qipao (Joan of Arc) wurde in der Sitzung erstmals umgerechnet, der Ordner
  `!UBEGen\coco_cloths\joanofarc` war neu, `engine load … failed (1)` (Punkt 13). In der Sitzung blieb darum das
  3BA-Original sichtbar: 3BA-Unterarm an UBE-Händen der Skin. Ab dem nächsten Start nimmt die Engine die Umrechnung.
  Offen bleibt Punkt 13 selbst: Dateien in neuen Ordnern sieht die Engine erst nach einem Neustart.

### 16. Mesh „explodiert“ in alle Richtungen, Aus- und Anziehen hilft (Fix im Spiel zu bestätigen)

- Tester 2026-10-23, öfters nach dem Start mit v15 (alles wird beim Anziehen neu umgerechnet). Wie Punkt 7, aber für die
  `.nif`: die Umrechnung überschrieb `_0.nif`/`_1.nif` unter demselben Pfad, die Engine hält Modelle pro Pfad
  (`BSModelDB`, mit Release-Queue). Log: Wristguard, Halo, Gorget, Pauldrons hingen nach Umrechnung und `DoReset3D`
  noch bis zu 45 s mit der alten `.tri` am Körper, also das alte Modell. Die Engine mischt die beiden Gewichtsstufen
  Shape für Shape; kommt eine alt aus dem Cache und eine neu von der Platte (v15: Körper an anderer Stelle), stehen
  Vertices in alle Richtungen ab. Nicht im Spiel bewiesen, passt aber zu „Aus- und Anziehen hilft“.
- Neue Dateinamen in vorhandenen Ordnern lädt die Engine sofort (SKEE hat die neue `.tri` um 11:54:09 angewendet,
  Datei von 11:53:55).
- Fix (nicht committet): jede Umrechnung schreibt `<name>.<16 hex>_1.nif` (Gewichtsendung zuletzt, die Engine tauscht
  sie), `.tri` wie bisher (`Logic::StampedName`). ArmorSelect sucht die neueste Datei im Ordner, sonst den alten Namen
  ohne Stempel (`Logic::PickGenerated`, gepackt: über die Engine); AutoConvert meldet die neue nach dem Laden
  (`ArmorSelect::SetGenerated`) und löscht danach ältere Stände (`RemoveStale`). Kein Versionssprung: v15-Dateien
  bleiben gültig. Tests für Name, Auswahl, Zuordnung.
- Tester 2026-10-23: Explosionen nicht mehr gesehen (noch ohne neue Umrechnungswelle).

### 17. Hände „komisch klein“; Gewicht scheint sich beim Anziehen zu ändern (Hände: Fix im Spiel zu bestätigen)

- Hände: Figure passte nur den UBE-Rumpf an den 3BA-Preset an. Slider wie `BiggerHands_CBBE-like`, `WristSize` gibt es
  in Rumpf und Händen; am Rumpf bewegen sie nur den Handgelenkrand, an der Hand die ganze Hand. Der Fit nahm
  `BiggerHands` −12 bis −24 % für den Unterarm (Stichprobe aus 12 Presets der Liste), die Hände schrumpften mit.
- Fix (nicht committet, `core/Figure.cpp`): Figure passt den ganzen UBE-Körper an (Rumpf, Hände, Füße). Wo der
  3BA-Körper keine Fläche hat (Abstand der 3BA-Position über 2.5, ab 1.5 ausgeblendet), ist das Ziel „bleibt“.
  Gemessen: UBE-Rumpf höchstens 1.27 vom 3BA-Körper, Hände und Füße meist über 2. 137 Presets: Hände im Mittel
  0.033 -> 0.009 bewegt, `BiggerHands` höchstens −9 %; Rumpffehler 0.3887 -> 0.3927, schlimmster 3.81 -> 3.82. Test
  dazu. Tabelle 229 statt 196 UBE-Slider, Aufbau ~3 s.
- Gewicht: `_0` und `_1` werden getrennt umgerechnet, mit dem gebauten UBE-Rumpf der jeweiligen Stufe; die Rüstung
  selbst kommt für beide Stufen aus derselben ShapeData-Grundform. Gemessen bei Shattered: `_0` und `_1` unterscheiden
  sich kaum (Körper höchstens 0.9, Rüstung unter 0.1), im BodySlide-Original genauso. Was sich beim Anziehen ändert:
  OBodys Refit (`OClothe`), umgerechnet vor allem Nippel, `GluteSize` −8 %, Bauch etwa −3 %.

### 18. Finger sinken bei einer Animation in die Hand (Korrektur im Spiel zu testen)

- Nur bei einer Animation, auch nackt; im Stand und im RaceMenu alles richtig. Mit 3BA ebenfalls, nur schwächer.
  OAR-Log: „Aroused Sexy Idles - OAR“, Submod `Arousal 71-80`, `female/mt_idle.hkx` (ersetzt `MT_Idle.HKX`).
- Nicht der Konverter: die Hand im konvertierten Handschuh gleicht der UBE-Haut-Hand (Gewichte, Bind-Pose, Positionen).
- Verworfen: starre UBE-Fingergewichte (Hand mit übertragenen 3BA-Gewichten half im Spiel nicht) und die
  Skalierungsschlüssel der Animation (auf 1 gesetzt, im Spiel keine Änderung).
- Ursache (Animation, nicht UBEComp): in `Arousal 71-80` sind die Positionen aller 30 Fingerknochen auf etwa 72,5 %
  gestaucht (Finger10: 6,1 statt 8,4 vom Handknochen), wohl für eine kleinere Hand animiert. Die übrigen Aroused-Idles
  und die Gulan0-Idles haben die normalen Längen. Die Fingergrundgelenke liegen dadurch 2–3 Einheiten im Handrücken;
  die UBE-Hand zeigt das stärker als die 3BA-Hand. Offline (pynifly `anim_skyrim`, Hand gegen echte Frames gehäutet)
  verschwindet der Effekt mit den normalen Fingerpositionen bei unveränderten Rotationen.
- Korrektur: MO2-Mod `Aroused Sexy Idles - OAR Hand Fix` mit nur `Arousal 71-80/female/mt_idle.hkx`; darin sind die
  gespeicherten Positionswerte der Fingerspuren auf die von `Arousal 61-70` gesetzt (270 Floats), Dateigröße und alle
  übrigen Bytes gleich. Nachgeprüft: Rotationen, Skalierungen und alle anderen Spuren unverändert.

### 19. Brüste schlagen durch starre Rüstungsplatten (Fix im Spiel zu bestätigen)

- Shattered Royal Armor: die Brustplatte `Cuirass_32` hängt (schon im 3BA-Original) an keinem Brustknochen, die
  3BA-Körperkopie im selben Nif aber schon. Mit 3BA fällt das nicht auf: der 3BA-Körper hängt kaum an den
  Brustknochen (Gesamtgewicht auf `L Breast01-03` je Brust-Vertex: Median 0.08), der UBE-Körper viel stärker (0.40;
  `L Breast03` max 0.56 statt 0.18). Mit derselben CBPC-Konfiguration (`CBPConfig_3b_armor.txt`, Rüstungsamplituden
  1.0) schwingt die UBE-Brust durch die starre Platte.
- So lösen es 3BA-Rüstungen (gebaute Nifs der Liste mit Körperkopie, 503): 77 % Platte und Körper mit Brustknochen
  (Platte wippt mit), 15 % beide ohne („No Armor Physics“), 7 % wie Shattered (starre Platte über wippendem Körper).
- Umgesetzt (`kConverterVersion` 16): liegen sichtbare, texturierte Rüstungsteile ohne Brustknochen über mindestens
  der Hälfte der Brust-Vertices der Körperkopie (Brustgewicht >= 0.5, Abstand <= 3), gehen die Brustgewichte der
  Körperkopie und aller Teile im Nif auf `NPC Spine2` (`FoldBreastWeights`, Convert Schritt 3c). Form unverändert,
  die Brustknochen bleiben ohne Gewicht gelistet. CLI `convert` zeigt `breasts under rigid shapes` und die Teile.
- Offline: Shattered-Kürass und Vanilla-Glas-Kürass werden starr erkannt (Abdeckung 1.00), Lumpen, Bandit,
  Wayward Knight und Silver Knight nicht (0.00). Shattered: Körperkopie und Ketten ohne Brustgewicht, Spine2 um
  genau die Summe höher.
- Grenzen: Teile ohne Körperkopie (anderer Slot über dem nackten Körper) bleiben wie sie sind; dort ist die Brust
  weiter beweglich.

### 20. Nach einer Neuumrechnung im Spiel trägt der UBE-Spieler die 3BA-Originale (Fix im Spiel zu bestätigen)

- Tester 2026-10-26 (Konverter-Version 16, alle Shattered-Teile in der Sitzung neu umgerechnet): jedes
  `engine load of !UBEGen\…: failed (1)`, danach zeigt `DIAG morphs` die Originale (`'3BA1'`, `Cuirass.tri`), schon
  beim Neuaufbau nach der Umrechnung (08:29:37), nicht erst beim OBody-Wechsel danach.
- Ursache: Seit den gestempelten Dateinamen (03c9f62) hat jede Neuumrechnung neue Namen, und Dateien, die erst in der
  Sitzung entstehen, sieht die Engine bis zum nächsten Start nicht (Punkt 13). Dann setzte AutoConvert `MarkMissing`
  (Original) und löschte die alte, geladene Umrechnung trotzdem.
- Fix (`plugin/AutoConvert.cpp`): sieht die Engine die neuen Dateien nicht, bleibt die frühere Umrechnung bis zum
  nächsten Start (`SetGenerated` auf die alte Datei, alte Dateien und tri werden nicht gelöscht, kein Neuaufbau). Nur
  ohne frühere Umrechnung bleibt das Original. Der nächste Start nimmt die neuen Dateien (`PickGenerated`).
- Grenze: die behaltenen alten Dateien löscht erst die nächste Umrechnung desselben Projekts.

### 21. „UBE Body“ steht im RaceMenu mehrmals untereinander (Fix im Spiel zu bestätigen)

- Tester 2026-10-26: schon beim Öffnen, bevor ein Regler bewegt wurde.
- Ursache: `RaceMenuBase.OnReceiveDataRequest` ruft bei einer reinen Slider-Anfrage (Flag 0x20) `OnSliderRequest` und
  `AddSliders(_sliders)`, leert den Puffer aber nicht (`FlushBuffer` nur bei Textur- oder Kategorie-Flags). Jede
  weitere Anfrage schickte die alten Einträge noch einmal plus einen neuen.
- Fix (`papyrus/UBEComp_RaceMenu.psc`): `OnSliderRequest` leert zuerst den eigenen Slider-Puffer
  (`FlushBuffer(BUFFER_SLIDERS)`), dann wird genau ein Regler hinzugefügt.
- Tester 2026-12-27 (0.3.0, neues Spiel): wieder zweimal. In den losen Skripten, `.swf` und DLLs der Ladeliste schickt nichts
  `RSMDT_SendDataRequest`; die Ursache oben trifft hier also wohl nicht zu.
- Gelesen in `racesex_menu.swf` (RaceMenu 0.4.20, Bytecode): `RSM_AddSliders` hängt nur an (`customSliders`, `entryList`), ohne auf
  gleiche Callbacks zu prüfen. Geleert wird nur in `SetSliders` (`SetOptionSliders` des Spiels). 500 ms danach fragt
  `InitializeSliders` die Skripte: zuerst `RSM_Initialized`, später `RSM_Reinitialized`.
- Folge, die verdoppelt: Anfrage 1 -> Spiel leert die Liste neu (Rasse, Geschlecht, Preset) -> späte Antwort auf Anfrage 1 ->
  Anfrage 2 -> Antwort 2. Beide stehen da bis zum nächsten Leeren. Das kann jeden Skript-Mod mit Reglern treffen, der so spät
  antwortet. Aus dem Code abgeleitet, im Spiel nicht mitgeschnitten.
- Fix (`plugin/BodySwap.cpp`, `papyrus/UBESlider_RaceMenu.psc`): Nach jedem `AddSliders` nimmt `UBESlider.KeepOneSlider` weitere
  Einträge mit unserem Callback aus der Liste. SKSE arbeitet `UI.Invoke` und UI-Tasks in einer Schlange der Reihe nach ab. DLL
  und beide Skripte gehören zusammen. Log je Antwort: `RaceMenu: UBESlider_UBEBody sent, N repeated entries taken out`;
  N > 0 bestätigt die Ursache. Im Spiel zu bestätigen.

### 22. NPCs mit fester UBE-Rasse sind nackt (Fix wirkt nicht, siehe Punkt 29)

- Gemeldet 2026-10-27 aus der SotN-Session: 57 NPCs aus `SotN - YI GMS Appearance.esp` / `UBE YI GMS ALTER.esp` haben
  UBE-Rassen im Basis-Record (z. B. `00UBE_NordRace`), etwa Lydia, Aela und Serana.
- Ursache: In der Ladeliste nennen nur 35 ARMAs eine UBE-Rasse (UBE-Körperteile, YI-Haut, 3BBB UBE patch,
  SOS-Addon), keine Kleidung oder Rüstung. `00UBE_NordRace` hat keine ArmorRace. Die RCS-Dateien `UBE-*.json`
  (`SotN - Overwrite Output v2\SKSE\Plugins\rcs`, früher `N.Y.A - …`) sind ungültiges JSON (Komma vor `}`), RCS liest sie nicht
  (`race-compatibility.log`: `Failed to read file for "expected_quote"`). Inhaltlich setzen sie die Rüstungsrasse
  ohnehin auf die UBE-Rasse selbst. ArmorSelect galt nur für die Spielfigur.
- Fix (`9f16189`, `plugin/ArmorSelect.cpp`, `plugin/Records.cpp`): Hat eine Rüstung kein ARMA für die UBE-Rasse
  eines NPCs, wählt ArmorSelect das ARMA der Vanilla-Rasse nach der Namensregel (`00UBE_NordRace` -> `NordRace`,
  Vampire ebenso), auch über DAV. Bei Frauen gehen die Meshes wie bei der Spielfigur auf `!UBE`/`!UBEGen` oder in
  AutoConvert; Männer behalten die Vanilla-Meshes. Spielfigur und Vanilla-Rassen unverändert. Log einmal pro
  Rüstung: `ArmorSelect: <Name> (<FormID>) has no addon for <UBE-Rasse>, NPCs of that race wear the <Rasse> addon`.
- Grenzen: Rüstungen ohne fertige UBE-Variante tragen NPCs bis zur Umrechnung im 3BA-Original; neue Dateien sieht
  die Engine erst nach einem Neustart (Punkt 13). Custom-UBE-Rassen ohne Vanilla-Gegenstück nach Namen bleiben wie
  bisher.

### 23. PGPatcher TruePBR auf Rüstungen: UBE-Fassung bliebe ohne PBR (umgesetzt, im Spiel zu testen)

- Vorschlag 2026-10-27 aus der Modlisten-Session: PGPatcher soll später auch ARMO/ARMA auf TruePBR patchen. Er patcht
  das Spielmesh, nie die BodySlide-ShapeData. AutoConvert liest bei vorhandenem BodySlide-Projekt die ShapeData, die
  UBE-Fassung wäre also nicht-PBR, die alternativen Texturen der ARMA (PBR-TXSTs aus `PG_1.esp`) lägen auf einem
  Nicht-PBR-Shader. Das Manifest prüfte nur die Quelle, das hätte sich nie korrigiert.
- Umgesetzt (nicht committet):
  - `ConvertOptions::materialSource` (`core/Convert.cpp`): Rüstungs-Shapes übernehmen Shader (mit Texture Set und
    Controllern) und Alpha-Property der gleichnamigen Shape im Spielmesh. Geometrie weiter aus der ShapeData. Nur wenn
    der Name dort eindeutig ist, die Shape dort auch Rüstung ist und beide denselben Normalenraum haben. Körperteile
    behalten die UBE-Haut. CLI: `convert --material-of <game.nif>`; `dryrun` nimmt das Spielmesh automatisch.
  - AutoConvert gibt bei einem Projekt das lose Spielmesh als Materialquelle mit. Größe und Zeit des Spielmeshs stehen
    im Manifest (zwei neue Spalten, alte Zeilen werden noch gelesen), `kConverterVersion` 17. Ein PGPatcher-Lauf oder
    ein BodySlide-Neubau rechnet damit neu um; damit fällt auch die alte Lücke „anderer Zap im Neubau wird nicht
    bemerkt“ weg.
  - `_pgpatcher_dups\<n>\`: Das handgemachte `!UBE`-Mesh und das BodySlide-Projekt werden ohne diesen Präfix gesucht.
    Die Umrechnung bleibt je Kopie (`!UBEGen\_pgpatcher_dups\<n>\…`), denn jede Kopie hat ihr eigenes Material.
- Grenzen: Handgemachte `!UBE`-Meshes bekommen kein Material (nicht unseres). Liegt das Spielmesh nur im BSA, bleibt
  es beim ShapeData-Material. Ohne Projekt war das Spielmesh schon immer die Quelle.
- Test: Integrationstest `Integration_MaterialFromGameMesh`. Im Spiel nach dem ersten Start: alle Einträge werden
  einmal neu umgerechnet (Version 17); Rüstungen sehen aus wie vorher.

### 24. NPCs mit fester UBE-Rasse und 3BA-Preset haben kaum Form (umgesetzt, im Spiel zu testen)

- Gemeldet 2026-10-27 aus der OBody-Physik-Session: Carlotta Valentia (0001A675) und Adrianne Avenicci (0001A67C)
  haben über `SotN - YI GMS Appearance.esp` die Rasse `00UBE_ImperialRace`. OBody gibt ihnen 3BA-Presets. BodyFitPhysics
  las 0 bzw. 1 UBE-Morph: Auf dem UBE-Körper wirken nur die Namen, die 3BA und UBE teilen.
- Ursache: Figure rechnete nur die Spielfigur um (`Target()`), mit genau einem Zustand.
- Umgesetzt (nicht committet, `plugin/Figure.cpp`): Der Zustand gilt jetzt pro Körper (`Body`). Neben der Spielfigur
  prüft der Check reihum zwei geladene NPCs je Durchlauf (alle 250 ms). In Frage kommen Frauen einer UBE-Rasse mit
  Vanilla-Gegenstück (`Records::VanillaFor`), keine Kinder, nur mit SKEE-Morphs. Unabhängig vom UBE-Modus der
  Spielfigur. Dieselben Regeln wie beim Spieler: UBE-Presets bleiben, nur OClothe wird umgerechnet; erst umrechnen,
  wenn die Eingabe einen Check lang stillhält; auf SKEEs Attach-Morph warten; fehlt der Schlüssel `UBEComp`, neu
  umrechnen. Log mit Name und FormID, z. B. `Figure: Carlotta Valentia (0001A675): 31 3BA morphs -> 220 UBE morphs`.
  Abschaltbar mit `[Figure] bNpcs=0`.
- Nach jedem Schreiben (Spieler und NPCs) und nach dem Entfernen beim Spieler sendet Figure das SKSE-Mod-Event
  `UBEComp_FigureChanged` (sender: der Actor, numArg: Zahl der UBE-Morphs, 0 = entfernt). BodyFitPhysics liest nach
  einem Auslöser nur 2 s lang; bei 10 UBE-NPCs dauert es bis zum Schreiben bis etwa 4 s, bei 20 bis etwa 8 s.
- Grenzen: `bNpcs=0` oder `bEnabled=0` entfernt bei NPCs keine schon gesetzten Morphs (sie stehen im Spielstand).
  Bei vielen geladenen UBE-NPCs dauert eine Runde länger (2 pro 250 ms).

### 25. Halsnaht bei fast jeder Rüstung im neuen Spiel (Fix im Spiel zu testen)

- Tester 2026-10-31 (neues Spiel 14:03): Halsnaht, „sobald ich die meisten Armor oder clothes anziehe“. Jede erste
  Umrechnung endet mit `engine load … failed (1)` (Punkt 13), also trägt die Spielerin bis zum nächsten Start das
  3BA-Original unter dem UBE-Kopf (`MarkMissing`). In einem neuen Spiel trifft das fast jedes Teil einmal.
- Ursache weiter offen: Code 1 ist `kNotExist`. Möglich sind MO2s VFS (neue Datei über `.tmp` + Umbenennen), ein
  Datei-Cache der Engine oder der Aufruf vom Worker-Thread.
- DIAG (nicht committet, `plugin/AutoConvert.cpp` `DiagVisibility`): Scheitert das Laden, loggt UBEComp, ob Win32
  die Datei unter dem Pfad der Engine sieht und öffnet (`DIAG visibility …: Win32 attributes …, opens …`), und lädt
  sie auf dem Main-Thread sofort, nach 10 s und nach 60 s erneut (`DIAG engine load of … on the main thread after
  N s`).
- Danach je nach Befund: Win32 sieht sie nicht → ohne Umbenennen schreiben; nur die Engine nicht → feste, beim Start
  vorhandene Dateinamen (Platzhalter) oder Neuladen nach dem Laden eines Spielstands; Main-Thread ok → dort laden.
  Rückfall: Vorab-Umrechnung im CLI, solange das Spiel aus ist.
- Befund 2026-10-31 15:26 (Fellrüstung): Die Dateien liegen in `overwrite\meshes\!UBEGen\…`, Win32 sieht und öffnet sie
  (`attributes true, opens true`), die Engine scheitert aber auch auf dem Main-Thread nach 0, 10 und 60 s (`failed (1)`).
  Kein Schreib- oder Zeitproblem. Offen: Merkt sich die Engine den ersten Fehlschlag (erstes Laden lief auf dem
  Worker), oder sieht sie grundsätzlich nur Dateien, die beim Start da waren?
- Probe 2026-10-31 (Start 15:48): Zwei beim Laden der Daten neu angelegte Kopien einer UBE-Mesh scheitern beide mit
  `failed (1)`, auch beim allerersten Laden auf dem Main-Thread. Ursache damit: Die Engine sieht nur Loose-Dateien, die
  beim Spielstart schon da waren. Der Worker-Thread war es nicht.
- Fix (umgesetzt, im Spiel zu testen; `plugin/AutoConvert.cpp`): Slots. Bei jedem Start notiert AutoConvert die
  vollständigen Slots unter `!UBEGen\_slots\` (je `sNNN_0.nif`, `sNNN_1.nif`, `sNNN.nif`, `sNNN.tri`, 64 Stück) und legt
  fehlende als Platzhalter (leere Nif, leere Tri) für den nächsten Start an. Eine Umrechnung der Sitzung schreibt wie
  bisher ihre gestempelten Dateien und kopiert sie zusätzlich in den nächsten freien Slot, mit BODYTRI auf die Slot-Tri.
  Lädt die Engine den Slot (`AutoConvert: engine load of !UBEGen\_slots\…: ok`), zeigt die Rüstung ihn sofort; ab dem
  nächsten Start übernehmen die gestempelten Dateien. Jeder Slot dient einmal pro Sitzung (die Engine hält Modelle nach
  Pfad). Log beim Start: `AutoConvert: N slots for conversions in this session, M slot files laid out for the next start`.
- Grenzen: Im ersten Start nach dem Einbau gibt es noch keine Slots (Naht wie bisher). Mehr als 64 neue Umrechnungen
  in einer Sitzung: der Rest wie bisher bis zum nächsten Start (`no slot left`). Ob das Überschreiben einer beim Start
  vorhandenen Datei wirkt, zeigt erst der Test.
- Die Diagnose (`DiagVisibility`, `DiagProbe`) ist entfernt; `PrepareSlots` löscht `!UBEGen\_diag\`.

### 26. Fremde Augenbrauen sinken bei Mimik in den UBE-Kopf (umgesetzt, im Spiel zu testen)

- Tester 2026-10-31: eigene (Nicht-UBE-)Brauen sitzen in Ruhe richtig, mit Mimik sinken sie in den Kopf.
- Ursache: HeadFit passt nur die Grundform (FOD) an den UBE-Kopf an; die Mimik-Morphs kommen aus der Brauen-TRI der
  Mod und gehören zum Vanilla-/HPH-Kopf.
- Fix wie bei den Augen (Spec C): Fremde weibliche Brauen mit Texturset, deren UV-Layout zu den UBE-Brauen passt
  (`[Brows] fUVIoU`, Standard 0.6; Vanilla-Layout-Brauen wie HPH/Ashe Anew messen 0.68), bekommen im UBE-Modus Mesh
  und drei TRI-Pfade der Standardbrauen der UBE-Rasse. Die Textur bleibt die eigene (Texturset). HeadFit lässt diese
  Brauen aus, und das RaceMenu zeigt sie auch ohne HeadFit. Log: `Eyes: … brow head parts usable in UBE mode` beim
  Start, `Eyes: N foreign brow head parts use the UBE mesh` beim Umschalten.
- Grenzen: Bei 68 % UV-Überdeckung kann die Textur auf dem UBE-Mesh leicht verschoben sitzen. Brauen ohne Texturset
  (meist 3D-Khajiit-Brauen) bleiben bei HeadFit. Wie bei den Augen trifft der Tausch im UBE-Modus auch NPCs ohne
  FaceGen, die diese Brauen tragen (Kopf aus Teilen).

### 27. Schmiedeschürze wird nie umgerechnet (eingebaut, im Spiel zu testen)

- Lauf 3 Start 2 (2026-11-01): `clothes\blacksmith\f\torso_1.nif up to date (failed before), skipped`. Die Shape
  `Apron01Down` hat `textures\clothes\blacksmith\f\BlacksmithFemaleBody.dds`; `IsBodyTexture` suchte „femalebody“
  irgendwo im Pfad, die Prüfung „schon UBE“ hielt die Schürze für einen UBE-Körper und trug sie als `failed` ein.
- Fix (`core/Mesh.cpp`): Körpertextur nur, wenn der Dateiname mit `femalebody`/`femalehands` beginnt oder der Pfad
  unter `actors\character\` bzw. `!UBE\` liegt (Argonier-Haut bleibt erkannt). `kConverterVersion` 18, damit der
  `failed`-Eintrag neu umgerechnet wird; alle anderen Einträge rechnet AutoConvert dabei einmal neu um.
- Dry-Run: `clothes\blacksmith\f\torso` und `torsoa` jetzt `converted` (Projekt „DH 3BA Blacksmith Outfit“).

### 28. Umgerechnet wird die Vanilla-Rüstung statt des Replacers (eingebaut, im Spiel zu testen)

- Tester 2026-11-01: „nach dem Umrechnen ist es die default Vanilla rüstung“, z. B. Leder. Manifest:
  `armor\studded\female\body_0.nif <- ShapeData\3BA Vanilla\Body\3BA Leather.nif`, obwohl „Somewhere in Between - 3BA
  Armor compilation replacer“ (`DH 3BA Leather armor`) dasselbe Mesh baut und das Spielmesh aus diesem Projekt stammt.
- Ursache: `PickProject` nahm das erste 3BA-Projekt des Ausgabepfads in Verzeichnisreihenfolge („3BA Vanilla …“ vor
  „DH …“).
- Fix (`Logic::PickProject`, Plugin und `dryrun`): unter den vorhandenen Projekten das mit den meisten Shape-Namen des
  gebauten Spielmeshs, dann 3BA, dann das erste. Ohne loses Spielmesh wie bisher. Die geänderte Quelle rechnet über das
  Manifest neu um. Dry-Run Leder: Projekt „DH 3BA Leather armor“, 30 Shapes (Jacket, Trousers, Belt …).

### 29. YI-NPCs ganz nackt (DIAG eingebaut, wartet auf Start 3)

- Lauf 3 Start 2: Adrianne Avenicci und laut Tester alle YI-NPCs ganz nackt, auch ohne Schuhe. Punkt 22 greift laut Log
  (`ArmorSelect: Blacksmith's Apron … NPCs of that race wear the ImperialRace addon`), Schuhe umgerechnet (Slot s016).
  RCS lädt die `UBE-*.json` inzwischen (8 Rüstungsrassen, Hook auf `IsValidRace`). Ursache offen.
- DIAG (`plugin/Figure.cpp` `DiagNpc`): Für jede von Figure geprüfte NPC-Frau pro belegtem Biped-Slot Item, ARMA, Modellpfad
  und das geladene 3D mit allen Shapes (`c` = gecullt), bei Änderung: `DIAG npc <Name> (<FormID>): race …: | s32 …`.
  Zeigt, ob die Kleidung im Biped fehlt, ohne 3D bleibt oder geladen, aber unsichtbar ist.

### 30. Mimik auf dem UBE-Kopf wirkt schwach (TRIs eingebaut 2026-11-01, im Spiel ungetestet)

- Tester Lauf 3: Gesichtsausdrücke kaum sichtbar. Im Dialog steuert Better Facial Animations die Mimik aus dem Audio und
  bekam bisher keine Emotion (Leitung, SentimentAnalysis=1 gesetzt); die TRIs wirken vor allem bei SexLab/MFG, Moods, Idles.
- Messung (größter Vertex-Weg): Expressive Facial Animation ist nicht stärker als Vanilla, meist schwächer; UBE liegt in
  derselben Größe. Schwächer als Vanilla ist UBE bei Happy (Kopf 0,30 gegen 0,65), Surprise (0,48 gegen 0,79; Brauen
  0,29 gegen 0,80) und BrowUp (Brauen 0,27 gegen 0,41). Wut, Angst und Grübeln sind bei UBE stärker.
- Entscheid Nutzer: je Morph den stärkeren, Happy und Surprise von Expressive, Brauen mindestens Vanilla bei Surprise und
  BrowUp, Mund, Wimpern und Augenränder ziehen mit.
- `ubeconv-cli expressions`: bindet jeden UBE-Vertex an den nächsten gleich gerichteten Punkt des Vanilla-Kopfs (Lücke
  p50 0,10, p99 0,86). Happy/Surprise: je Vertex weich zum stärkeren Delta gemischt (Gewicht |e|²/(|e|²+|u|²)), sonst
  verlöre das Lächeln UBEs Brauen-Hebung (Brauen 0,29 → 0,04). Teile bekommen ihren UBE-Morph plus die Änderung des Kopfs
  unter ihnen. Brauen-Untergrenzen: ein Faktor je Morph auf Kopf und allen Teilen (Surprise ×1,5, BrowUp ×1,53). Basis ist
  jeweils das Nif nach Vertex-Index (die Expressive-TRI wurde auf einem anderen Vanilla-Kopf gebaut, bis 1,2 Einheiten
  Abweichung), in Kopf-Bone-Raum samt der kleinen Drehung des Vanilla-Kopfs.
- Ergebnis: Kopf Surprise 0,80, MoodHappy 0,59, BrowUp 0,41; Brauen Surprise 0,80, Happy 0,29 (wie bisher).
- Lesefehler behoben: `ReadFaceTri` las x und z vertauscht (Reihenfolge von Funktionsargumenten ist nicht festgelegt).
- Sichtprüfung 2026-11-01 (Blender, Kopf mit Brauen, Wimpern, Mund und Augenhüllen; neutral, alt, neu): keine Fehler.
  Basen identisch, geändert nur Mood/DialogueSurprise, Mood/DialogueHappy und BrowUpLeft/Right. Brauen und Wimpern
  bleiben auf der Haut (Abstand zum Kopf ≤ 0,04 wie neutral). Nebenwirkung: Die Augenhüllen (outer, shadows, wetness)
  bewegen sich bei Surprise und Happy bis 0,11 mit, vorher bis 0,08. Im Bild ist das nicht sichtbar.
- Eingebaut vor Start 5 mit Ja des Nutzers: 7 TRIs in `mods\UBEComp\meshes\!UBE\` (Head, Brows, Lashes, Mouth, Eyes). Sie
  überdecken die losen Dateien von UBE 2.0. Erzeugt mit dem `expressions`-Befehl unten, der Vanilla-Kopf aus Expressive
  Facegen Morphs SE, die TRI aus Expressive Facial Animation -Female Edition-. Rücknahme: die 7 Dateien löschen. Das gilt
  für alle Frauen mit UBE-Kopf, auch für NPCs. Prüfpunkt: Die Mimik ist in SexLab/MFG und bei Moods sichtbar stärker, die
  Brauen heben sich bei Überraschung, nichts sticht an Lidern und Mund durch.

### 31. Brauen wirken im Dialog und in SexLab-Szenen starr (DIAG gebaut, nicht eingebaut)

- Tester: Brauen bewegen sich in Dialogen und SexLab-Szenen kaum. Der Brauen-Tausch (Punkt 26) setzt Modell und alle drei
  TRI-Pfade zusammen; UBE-Brauen-Mesh und -TRI haben je 501 Vertices, die TRI hat alle Mimik-Morphs. Ursache offen.
- DIAG (`plugin/HeadFit.cpp` `DiagFace`): alle 2 s je Gesichtsteil der Spielerin Head Part, Modell mit Vertex-Zahl, die
  drei TRI-Pfade mit der Vertex-Zahl aus der Datei, FOD-Vertex-Zahl und der Live-Ausschlag (größter Abstand der gezeichneten
  Vertices von der FOD-Basis, auf 0,05 gerundet), nur bei Änderung: `DIAG face <Shape> <EDID> (<FormID>) ...`.
  Bewegt sich der Kopf (live > 0) und die Brauen bleiben bei 0, sind sie starr.

### 32. NPC-Brauen und -Augen bewegen sich im UBE-Modus nicht (Entwurf gebaut, nicht eingebaut)

- Bis v18 schrieb `Eyes::Sync` Modell- und TRI-Pfade der kompatiblen fremden Augen und Brauen in die Records selbst. Das
  galt für alle Figuren. Die FaceGen-Köpfe der NPCs behalten aber ihr altes Mesh: 562 Frauenköpfe mit getauschten Brauen
  (102/371/… Vertices gegen 501 der UBE-TRI) und 47 mit Vanilla-Augen (176 gegen 1892). Listen und Bericht:
  NYA-Repo `berichte/2026-11-01-ube-brauen-augen-npc*`. Ob die Engine bei FaceGen-NPCs die TRI über den Record lädt, ist offen.
- Entwurf (`plugin/Eyes.cpp`, `Logic::PlayerPartChanges`): Die Records bleiben unangetastet. Die Spielerin trägt mit
  UBE-Kopf Laufzeit-Kopien ihrer kompatiblen Augen und Brauen (Form-Factory, generierte FormID, gleiche EditorID,
  Texture Set des Originals, Modell und TRIs vom UBE-Standardteil). Die Kopie wird direkt in die Head-Part-Liste
  geschrieben. Eine Wahl in RaceMenu (Original) tauscht `Eyes::Poll` im HeadFit-Tick (höchstens einmal je Sekunde, dann
  Neuaufbau). Bei `kSaveGame` kommen die Originale in die Liste, einen Frame später wieder die Kopien. Spielstände
  enthalten also nur echte Records.
- Annahmen, im Spiel zu prüfen: generierte FormID reicht für Kopfaufbau und SKEE; `kSaveGame` kommt vor dem Schreiben des
  Spielstands; RaceMenu setzt das Original nicht in jedem Frame neu.
- Prüfpunkte zum Tausch beim Speichern (größtes Risiko, mit der Projektleitung abgestimmt):
  - Autosave beim Zellwechsel und beim Schlafen, Quicksave im Kampf, Speichern direkt nach einer RaceMenu-Wahl: Der
    Spielstand enthält nur Originale (DIAG face direkt nach dem Speichern, dann Laden).
  - Einen so erstellten Spielstand ohne UBEComp-DLL laden: Die Spielerin trägt die Original-Teile, ohne Fehlermeldung.
  - Kein sichtbares Flackern und kein Ruckler beim Speichern. Falls doch: Dauer messen (Log "copies back after the
    save (… ms)"; fehlt die Zeile nach "originals in place for the save", trägt die Spielerin die Originale weiter).
  - Ohne `kSaveGame` (Absturz, Alt+F4) entsteht kein Spielstand. Zu prüfen ist, dass jeder Weg, der einen Spielstand
    schreibt (auch Autosave), `kSaveGame` vorher schickt. Sonst enthielte er Kopien.
- DIAG face erweitert (`HeadFit.cpp`, `DiagFaces`): neben der Spielerin auch der Dialogpartner (`MenuTopicManager`
  speaker, sonst lastSpeaker) und der Actor unter dem Fadenkreuz, je Zeile mit Rolle, Name und Ref-ID. Grenze 10000
  Zeilen. Ziele im Spiel: Bei einem NPC mit getauschten Brauen (Liste im Bericht) zeigen Modell, TRI und FOD dieselbe
  Vertexzahl, und `live` steigt im Dialog über 0. Bei der Spielerin zeigt die Brauen-Zeile die Kopie (andere FormID,
  UBE-Mesh) und ebenfalls `live` > 0.
- Einbau vor Start 5 freigegeben (Vorgabe des Nutzers: erst alles bauen, Tests danach), nur mit dem Ja des Nutzers.
- Die Kopien sind durch Punkt 39 ersetzt (Branch `fix/ds-presets`): Ein CharGen-Preset kann keine FF-FormID speichern.
  Der getragene Record trägt jetzt selbst die UBE-Pfade, solange die Spielerin ihn trägt.

### 33. Loch im Schritt bei Rüstungen mit vollem 3BA-Körper (eingebaut 2026-11-06, im Spiel ungetestet)

- Gotha Rensa F (BDO Reborn): AutoConvert schnitt 1.577 Vertices aus dem UBE-Körper, alle im Schritt (Kanal und sein
  Rand). Der Kanal gehört nur zu UBE, er liegt mehr als `cutDistance` vom vollen 3BA-Körper weg. Die BDO-Rüstungen
  tragen außerdem eine andere 3BA-Version, um die Vulva bis 0,5 weiter weg als die Referenz.
- Fix (`core/Convert.cpp` `CutAway`, `FollowCounterparts`, `Assets::refSurface`): Geschnitten wird nur, wo der 3BA-Körper
  der Rüstung mehr als `cutDistance` weiter weg ist als der volle, umgeformte 3BA-Referenzkörper. UBE-eigene Vertices
  (mehr als `cutDistance` von der Referenz) folgen dem nächsten Vertex, der ein Gegenstück hat. Schneidet eine Rüstung
  den Schritt weg, geht der Kanal mit. Test `FollowCounterparts_CanalFollowsTheSkinAroundIt`. `kConverterVersion` 19.
- Offline geprüft: Gotha, Cavaro, Shudad A/B haben 0 geschnittene Vertices, 0 offene Kanten im Schritt (vorher 119),
  der Körper gleicht dem ungeschnittenen. Crude Steel Cuirass (Fashions of the Banditry, getrimmter 3BA-Körper) schneidet
  weiter 6.402 Vertices (vorher 6.660), die Schnitte unter Hose und Oberteil bleiben.
- Nach einer Umwandlung wird nur noch das 3D der Träger in der Nähe neu aufgebaut (`ResetWearers`: Spieler und
  `highActorHandles`, deren Biped eine ARMO dieser Umwandlung trägt). Vorher immer der Spieler, auch bei NPC-Rüstungen,
  und der NPC sah die neue Fassung erst nach einem Zellwechsel. Log: `AutoConvert: <mesh>: 3D rebuilt for …`.
- `LoadOnMain` wartet bis 5 min statt 30 s. Lauf 9 Start 2: Eisa Blackthorns Crude Steel Cuirass war umgewandelt, das
  Laden der Slot-Kopie lief während eines Ladebildschirms in den Timeout, die Rüstung blieb die Sitzung über 3BA.
- Prüfpunkte: Gotha, Cavaro, Shudad anlegen, Zeile `converted …` (v19), Schritt geschlossen (Foto). Ein NPC mit
  umgewandelter Rüstung in der Nähe: nur er wird neu aufgebaut, der Spieler nicht. Beim ersten Laden nach v19 rechnet
  AutoConvert jede sichtbare umgewandelte Rüstung nacheinander neu (ca. 2–4 s je Rüstung im Hintergrund, je ein Neuaufbau
  des Trägers). Höchstens 64 je Sitzung erscheinen sofort, der Rest ab dem nächsten Start.

### 34. Schwarze Dreiecke am Becken umgewandelter Rüstungen (v20 eingebaut 2026-11-06, Lauf 11 bestanden)

- Lauf 11: Gotha ohne Hüftdreiecke, „Blue String Bikini“ (offenes Becken) ohne Löcher, Cavaro und Shudad neu
  umgewandelt und in Ordnung, Neuaufbau nur am Träger (Lydia), kein „no main thread answer“.

- Lauf 10: Gotha Rensa F an Lydia zeigte neben der Hosen-V zwei schwarze Dreiecke, auch nach einem Neustart
  (`up to date (ok), skipped`). Keine alte Generation: Ordner und Slot s021 enthielten nur die Umwandlung von 14:43.
- Ursache: Der gebaute UBE-Körper hat zwei Partitionen: 32 und 53 (Becken, 10.864 Dreiecke, z 63–74). Nur die nackte
  UBE-ARMA `00UBE_NakedTorso` führt Slot 53. Eine umgewandelte Rüstung (ARMA nur Slot 32, z. B.
  `BDORGothaRensaFMainAA`) blendet die Partition 53 aus, wo die Rüstung das Becken nicht deckt, sieht man ins Dunkle.
  Betraf jede umgewandelte Rüstung; Cavaro und Shudad decken das Becken ganz.
- Fix (`core/Convert.cpp` `SpliceBody`, `AdoptPartitionSlots`): Partitionen des eingesetzten UBE-Körpers mit einem
  Slot, den der ersetzte 3BA-Körper nicht hatte, bekommen dessen größte Partition (meist 32). Test
  `AdoptPartitionSlots_ForeignSlotsTakeTheReplacedBodysMain`. `kConverterVersion` 20: jede Rüstung wird einmal neu
  umgewandelt.
- Offline geprüft: Gotha `_1` gegen die v19-Datei aus dem Spiel 0,0000 auf allen Formen, nur die Partition 53 ist jetzt
  32. Mit weggeschnittenen Vertices (Crude Steel, `--cut 0.02`) bleiben die Partitionen gültig.
- Prüfpunkte: Gotha an Lydia, Hüften ohne Dreiecke. Eine umgewandelte Rüstung mit offenem Becken (Bikini, Tanga):
  keine Löcher. Cavaro und Shudad unverändert. Log `converted …` mit v20 beim ersten Anlegen.

### 35. Rüstungen vor dem Spiel umwandeln: `ubeconv-cli prebuild` (gebaut 2026-11-06, Plugin-Teil nicht eingebaut)

- `prebuild` wandelt außerhalb des Spiels um: jede Rüstung aus der Spiel-Liste (`UBEComp.manifest`), dazu `--list` und
  `--only`. Ergebnis in einem eigenen Mod-Ordner (`--out`): Stempel-Dateien unter `meshes\!UBEGen`,
  `UBEComp.prebuild.manifest`, `prebuild.csv`. Eine Umwandlung ist dieselbe wie im Spiel (`Pipeline::ConvertMesh`,
  von Plugin, `dryrun` und `prebuild` gemeinsam genutzt). Skyrim läuft: Exit 2, nichts geschrieben. README, Abschnitt
  „Converting before the game“.
- Das Plugin liest zusätzlich `UBEComp.prebuild.manifest` (Log `prebuild manifest has N entries`). Eine Rüstung, die dort
  aktuell steht und deren Dateien da sind, wird übersprungen: kein Slot, kein Neuaufbau.
- Offline (NYA, Scratch-Ordner, Wandler v19): erster Lauf 146 umgewandelt, 29 aktuell (vom Spiel schon mit v19
  umgewandelt), 1 Fehler (`sosskeleton.nif`, keine Form für BODYTRI). Größe und Zeitstempel der Vorab-Einträge gleich der
  Spiel-Liste. Zweiter Lauf: alle 176 aktuell, keine Datei geändert. `--force` mit liegengebliebener `.tmp`: `.tmp` weg,
  je Name ein Stempel. `prebuild` gegen `dryrun` (Crude Steel Extra `_1`): 0,0000 auf allen Formen.
- Einrichtung (Projektleitung): Ordner `mods\UBEComp - Umwandlungen` anlegen und aktivieren, MO2-Programm
  „UBEComp vorab umwandeln“ mit den Argumenten aus dem README. Der erste echte Lauf und das Aufräumen alter Dateien in
  `overwrite` brauchen jeweils das Ja des Nutzers. Die neue DLL (liest die Vorab-Liste) wird erst nach dem Review
  eingebaut.
- Prüfpunkte im Spiel: Nach einem Vorab-Lauf steht bei diesen Rüstungen `up to date (ok), skipped`, keine
  `converted`-Zeile, kein Neuaufbau. DIAG zeigt den Stempel aus dem Vorab-Ordner.

### 36. Absturz beim erneuten Öffnen von RaceMenu nach einem Rassenwechsel (eingebaut 2026-11-06, e158431, im Spiel ungetestet)

- Absturz am 2026-11-06 um 16:21:45:
  - Ort: `SkyrimSE.exe+095A263` (`mov ebx,[rdx+8]`, rdx=0) in RaceSexMenu, Kategorie „Complexion“, RBX=DaedraSeducerRace.
  - Davor im Log: „RaceMenu shows the UBE face data“.
- Ursache, aus den Registern abgeleitet:
  - Die Disassemblierung ist nicht möglich, weil die exe auf der Platte verschlüsselt ist.
  - Beim Öffnen tauscht TintSwap die Gesichtsdaten der Rasse gegen die der UBE-Rasse.
  - RaceSexMenu liest deren Tint-Assets parallel zur Tint-Liste des Spielers.
  - Nach einem Rassenwechsel im Menü baut die Engine diese Liste für die Vanilla-Rasse. Vanilla-Rassen haben 33–36 Tints, UBE-Rassen 108.
  - Bei Index 33 ist die Maske null. Passend dazu: RCX=33, R10=108.
  - Betroffen ist jede Rasse. TintSwap gibt es seit 2026-10-07, der Fehler kommt also nicht aus v19 oder v20.
- Fix (`plugin/TintSwap.cpp` `SwapForMenu`, `Logic::MenuSwapFits`):
  - Getauscht wird nur noch, wenn jede Tint-Liste des Spielers mindestens so viele Einträge hat wie die UBE-Rasse Tint-Assets.
  - Sonst bleiben die Vanilla-Listen, und das Log meldet: „player tint list built for … RaceMenu lists stay vanilla“.
  - Test `MenuSwapFits_EveryTintListCoversTheUbeAssets`.
- Offen: Die Tint-Liste ins UBE-Layout umbauen, damit RaceMenu auch nach einem Rassenwechsel die UBE-Tints zeigt.
- Prüfpunkte:
  - UBE an, im Menü die Rasse wechseln (eigene Rasse und eine Vanilla-Rasse), das Menü dreimal schließen und wieder öffnen.
  - Erwartet: kein Absturz und die neue Warnzeile im Log.
  - Gegenprobe: Speichern und Laden, dann RaceMenu öffnen.

### 37. TintSwap ordnet Tint-Masken nach Index statt nach Inhalt zu (eingebaut, im Spiel ungetestet)

- Anlass: Lauf 12 (2026-11-06), dunkler Rand an der Nase und einmal eine große schwarze Fläche. Die Diagnose fand drei
  Fehler in TintSwap, die unabhängig vom Rand bestehen:
  - a) Index ist nicht Inhalt. Derselbe TintLayer-Index trägt in der UBE-Rasse ein anderes Motiv. Nord 70/73/74
    (`BothiahTattoo_01`, `BlackBloodTattoo_01/02`, ohne Maskentyp) landeten auf `!COR\Warpaints\Warpaint_Female_16-18`
    (Typ Paint, mit Brauen-, Lid- und Nasenformen). `MoveMasks` verschob nur nach Index.
    - Schlimmer bei anderen Rassen: Alle UBE-Rassen nummerieren wie Nord (Hautton 24, Lippen 31, Kinn 34, Hals 35).
      Breton nutzt 16–27, Imperial und die Elfen sind verschoben, Redguard teilt keinen Index. Nach Index landeten
      Schichten auf einem anderen Maskentyp, z. B. Imperial-Lippen (34) auf der COR-Kinnmaske.
    - Die eingebaute DLL legte das Breton-Kinn (26) auf die COR-Maske für die obere Lidschattenzone (26). Das könnte den
      lidförmigen Schlitz in Lauf 12, Bild 180703 (erstes Bild nach dem Wechsel zu Breton) erklären: zweiter Kandidat
      neben der KL-Narbe.
  - b) Seit e158431 (Punkt 36) zeigt RaceMenu fast immer die Vanilla-Assets, weil die Tint-Liste eines Spielstands
    für die Vanilla-Rasse gebaut ist. Eine Tint-Änderung im Menü legte ein Vanilla-Asset (Vanilla-UV) auf den UBE-Kopf,
    und bis zum nächsten Laden oder Rassenwechsel ordnete nichts neu zu.
  - c) RaceMenu schreibt mit `LoadTints` (`OnGameReload`, jedes `On3DLoaded` bei geschlossenem Menü) Pfade per
    `SetNthTintMaskTexturePath` durch den Masken-Zeiger. Nach dem Umhängen ist das das `TintAsset::file` der Rasse,
    die Änderung trifft also die Rassendaten (Engine-Notizen §4). Ob das in Lauf 12 passiert ist, zeigt kein Log.
- Änderungen (`plugin/TintSwap.cpp`, `Logic::PlanTintMoves`, `Logic::RewrittenAssets`):
  - Diagnose (ff8a644): `DumpMasks` schreibt je Maske Index, Typ, Alpha, Farbe, Textur und Besitzer (`vanilla[k]`,
    `ube[k]` oder `foreign`). Alpha > 0 auf Info-Ebene, der Rest auf Debug. Aufgerufen nach jedem Umhängen, beim
    Öffnen und Schließen von RaceMenu und vor dem Umhängen nach dem Laden. Beim Laden der Spieldaten (kDataLoaded)
    merkt sich TintSwap die
    Pfade aller Tint-Assets der zugeordneten Rassen (Vanilla und UBE, beide Geschlechter). Weicht ein Pfad ab, steht
    im Log `TintSwap: asset path rewritten: <Rasse> idx <TINI> <alt> -> <neu>`, je neuem Pfad einmal.
  - b (0d41882): Beim Schließen von RaceMenu laufen im UBE-Modus `RemapAfterLoad` und `RegenerateFace` als Task auf
    dem Hauptthread (Log `remap after RaceMenu close`). Masken auf Vanilla-Assets gehen zurück auf die UBE-Rasse,
    Masken auf UBE-Assets bleiben.
    - Grenze: Zurück auf ein UBE-Asset geht eine Maske nur, wenn es ein Gegenstück gleichen Typs gibt. Tattoos (ohne
      Typ), Dirt (UBE nutzt dafür 1214–1219, kein Vanilla-Index passt) und sichtbare Bemalung bleiben auf dem
      Vanilla-Asset.
    - Ob dieser Task vor oder nach RaceMenus `SaveTints` (Papyrus `OnMenuClose`) läuft, ist ungeprüft. Läuft
      `SaveTints` zuerst, speichert RaceMenu Vanilla-Pfade, und `LoadTints` schreibt sie später in die UBE-Assets zurück
      (Fehler c, behebt erst T4). Der Dump im Testlauf klärt die Reihenfolge.
  - a (9462ee7, 4040d63):
    - Gewöhnliche Schichten (jeder Maskentyp außer Paint, Dirt und ohne Typ, je Rasse einmal) wandern zum einzigen
      Asset gleichen Typs in der Zielrasse, gleichgültig welcher Index. Gibt es mehrere, entscheidet der Index.
    - Paint, Dirt und Schichten ohne Typ wandern nur, wenn ihr Index in der Zielrasse genau einmal vorkommt und der
      Maskentyp (TINP) gleich ist.
    - Eine sichtbare Paint-Schicht oder eine ohne Typ (Tattoos) wandert nie: Beim Laden behält sie ihren Zeiger und
      steht im Log („visible design, not moved“). Unsichtbare Paint-Schichten (Alpha 0) wandern wie bisher.
    - `MoveMasks` läuft unter eigener Sperre (Aufrufer auf Hauptthread und Papyrus-VM). Die Zuordnung Maske → Asset
      steht in `Logic::TintSlot`.
  - Was sich für Spieler ändert:
    - Nicht-Nord-Rassen: Lippen, Wangen, Kinn usw. landen jetzt auf der richtigen UBE-Maske statt auf der mit demselben
      Index (oder, nach 9462ee7 allein, gar nicht).
    - Nach dem Laden bleibt eine sichtbare Bemalung oder ein Tattoo auf dem Vanilla-Asset (Vanilla-UV, kann auf dem
      UBE-Kopf verschoben wirken), statt das COR-Motiv mit demselben Index zu zeigen.
    - Das Umschalten von UBE an sich ist unverändert: Es leerte schon vorher jede Schicht außer dem Hautton.
- Tests: `RewrittenAssets_FlagsChangedPathsOnly`, `TintSlot_FindsOnlyAssetsOfTheGivenRace`,
  `PlanTintMoves_SecondPassIsNoOp` (läuft über `TintSlot` auf Zeigern), `PlanTintMoves_TypeMismatchDoesNotMove`,
  `PlanTintMoves_VisiblePaintKeepsDesign`, `PlanTintMoves_InvisiblePaintMoves`,
  `PlanTintMoves_BretonLayoutMatchesByType`, `PlanTintMoves_ImperialLayoutMatchesByType`,
  `PlanTintMoves_NordLayoutUnchanged`, `PlanTintMoves_SingleTypeTiebreakByIndex`. Die Breton-, Imperial- und
  Nord-Listen stammen aus den Rassen-Records (Realistic Natural Skin Tones.esp, UBE_AllRace.esp).
  `PlanTintMoves_ByIndexSkinToneKeepsAlpha` auf die neuen Felder umgestellt, Erwartungen gleich.
- Offen:
  - T4: Spieler-Masken auf eigene `TESTexture`-Kopien statt auf `&TintAsset::file` zeigen lassen, damit RaceMenus
    `LoadTints` keine Rassendaten mehr umschreibt (Fehler c). Braucht eine Prüfung, ob Spielstand und Gesichts-Tint-Bau
    einen Zeiger außerhalb der Rasse annehmen. Gebaut als Punkt 38.
  - Weißes Rouge (Befund 1 aus Lauf 12) kommt aus SLIS (Living Skin, weiße UBE-Rouge-Textur mit Tint-Shader), nicht
    aus UBEComp.
  - Der Rand an der Nase (Befund 2) kommt vermutlich aus HeadFit, nicht aus TintSwap: die KL-Narbe
    `000CoDB_MarksFemaleHumanoid01LeftGash` (`FemaleMaskLeftSide.nif`) passt nicht sauber auf den UBE-Kopf (scharfe
    Kante, man sieht hindurch). Bestätigt sich das, gehört es zu den offenen Head-Fit-Punkten. Zweiter Kandidat für
    den Schlitz über der Braue: das Breton-Kinn auf der COR-Lidmaske (siehe a).
- Prüfpunkte (ein Start):
  - `SotNTest_lauf12` laden, Dump lesen: welche sichtbaren Masken haben welchen Besitzer.
  - RaceMenu öffnen, Lippenfarbe ändern, schließen. Erwartet: `remap after RaceMenu close`, keine sichtbare Maske mit
    Besitzer `vanilla[…]`, kein `asset path rewritten`.
  - Zellwechsel (`On3DLoaded`), danach Menü öffnen: kein `asset path rewritten`.
  - Mit sichtbarem Rand die Narbe auf „keine“ stellen (HeadFit-Gegenprobe), mit `tfc` um die Fläche kreisen.
  - Rassenwechsel Nord → Breton → Nord: der Dump zeigt die Paint- und Tattoo-Schichten und was mit ihnen geschah.
    Bei Breton zeigt jede sichtbare gewöhnliche Schicht einen Besitzer `ube[…]` gleichen Typs (Kinn auf `tini 34 chin`),
    und im Gesicht ist kein Schlitz über der Braue.

### 38. RaceMenu schreibt Spieler-Makeup in die Tint-Assets der Rasse (T4, gebaut, nicht eingebaut, im Spiel ungetestet)

- Befund (Lauf 13, `UBEComp.log`): Fehler c aus Punkt 37 ist echt. 18 geteilte Assets meldeten `asset path rewritten`,
  z. B. `00UBE_NordRace` idx 47–59 mit Makeup-Pfaden statt `!COR\Warpaints\Warpaint_Female_04..15` und
  `DaedraSeducerRace` idx 44/45/46/70/73/74 mit UBE-Makeup statt der Vanilla-Bemalung und -Tattoos.
  - Ursache: RaceMenus `LoadTints` (`OnGameReload`, `OnMenuInitialized`, jedes `On3DLoaded` bei geschlossenem Menü)
    schreibt per `SetNthTintMaskTexturePath` `mask->texture->str = path`. Nach dem Umhängen zeigt die Maske auf das
    `TintAsset::file` der Rasse.
  - Folge: Jeder NPC dieser Rassen trägt das Makeup des Spielers, und das Aussehen des Spielers hängt davon ab, auf
    welches geteilte Asset die Maske gerade zeigt.
- Änderungen (`plugin/TintSwap.cpp`, `Logic::PrivateTextures`, `Logic::Privatize`, `Logic::OriginsForSave`,
  `Logic::PrivateAfterSave`, `Logic::AssetsToRestore`):
  - Eigene Texturen: Je (Tint-Liste, Maskenindex) gibt es eine `TESTexture` des Spielers. Sie wird einmal angelegt,
    wiederverwendet und nie freigegeben. Jede merkt sich ihren Ursprung, das Rassen-Asset, von dem sie stammt.
    Angelegt wird ein Block auf dem Spiel-Heap (`RE::malloc`) mit dem vtable-Zeiger des Ursprungs und einem eigenen
    `BSFixedString`. CommonLib deklariert die virtuellen Funktionen von `TESTexture` nur, ein C++-Konstruktor geht also
    nicht (gleiches Muster wie die Modellkopien in ArmorSelect).
  - Privatisieren läuft am Ende von `RemapAfterLoad` (Laden, Rassenwechsel, Umhängen nach dem Schließen von RaceMenu)
    und `RebuildPlayerLayers` (UBE an/aus):
    - Eine Maske auf einem Asset einer zugeordneten Rasse (Vanilla oder UBE, beide Geschlechter) geht auf ihre eigene
      Textur. Die bekommt den aktuellen Pfad des Assets (kann RaceMenus Makeup sein), das Asset wird Ursprung.
    - Eine Maske, die schon eine eigene Textur hat, behält Pfad und Ursprung. RaceMenus Makeup überlebt also ein
      erneutes Privatisieren.
    - Eine verschobene Maske: `MoveMasks` hängt sie wie bisher auf das Ziel-Asset, das Privatisieren direkt danach
      nimmt sie wieder auf (gleiche Textur, Pfad des neuen Ursprungs).
    - Danach bekommt jedes aufgezeichnete Rassen-Asset, dessen Pfad vom Pfad beim Laden der Spieldaten abweicht, den
      alten Pfad zurück. Log: `TintSwap: tint masks privatized <wann> (...): N adopted, N already private, ...;
      N race asset paths restored`, danach ein Dump.
    - Nicht bei offenem RaceSexMenu (Log `RaceMenu open, tint masks not privatized`).
  - `MoveMasks` und `DumpMasks` lösen eine eigene Textur zu ihrem Ursprung auf. Sonst gälte eine privatisierte Maske
    als „nicht von“ ihrer Rasse, und Rassenwechsel und UBE-Umschalten verschöben sie nicht mehr. Der Dump zeigt z. B.
    `private(ube[6]) tini 31 lips`.
  - Speichern: Bei `kSaveGame` zeigen alle Masken mit eigener Textur wieder auf ihren Ursprung, ein Task einen Frame
    später hängt sie zurück, Pfade unverändert (Muster wie `Eyes::BeforeSave`). Log `N tint masks on their race
    assets for the save` und `N tint masks back on their private textures after the save`. `kPreLoadGame` und
    `kNewGame` verwerfen einen noch offenen Rück-Task.
    - Ein zweites Speichern bei offenem Fenster lässt das Fenster, wie es ist (Log `save window already open`); der
      schon eingereihte Task schließt es.
    - Läuft ein Umschalten oder Rassenwechsel vor dem Task, schließt das Privatisieren zuerst das Fenster (Log `save
      window closed before privatize`). Sonst übernähme es die Ladepfade der Ursprünge und das Makeup ginge verloren.
  - Ersetzte Pfade (Kopie in die eigene Textur, Wiederherstellen der Rassen-Assets) bleiben in einer Liste
    referenziert (Engine-Notizen §10.3): Ein anderer Thread, der den alten Zeiger noch hält, liest keinen freigegebenen
    Eintrag.
  - Threads: Jeder Schreiber von `mask->texture` hält `g_moveLock` (`MoveMasks` mit dem Privatisieren danach, das
    Speicherfenster). Pool, Speicherfenster, Behalte-Liste und Privatisieren laufen unter `g_privLock`. Reihenfolge:
    `g_moveLock`, dann `g_privLock`, dann `g_diagLock`, dann `g_lock`.
  - Punkt 39: `BodySwap`s `g_faceLock` steht vor allen diesen Sperren. `Apply` hält sie von `SetUBE` bis
    `SyncFaceTexture` und nimmt darunter `Eyes`' `g_mutex` (`FilterRaceMenu`) und TintSwap-Sperren
    (`ReleaseMenuHold`; `RealFaceData` nimmt `g_lock`, das letzte der Reihenfolge), nie über `RebuildPlayerLayers`.
    Reihenfolge also: `g_faceLock`, dann `Eyes`' `g_mutex` oder `g_moveLock` … `g_lock`. `Eyes`' `g_mutex` nimmt
    darunter keine andere UBEComp-Sperre; TintSwap und Eyes nehmen `g_faceLock` nie.
- Tests: `PrivateTextures_SameListAndIndexReuseTheSlot`, `PrivateTextures_ResolveLeavesUnknownPointersUnchanged`,
  `Privatize_AdoptsRaceAssetsLeavesNullAndForeign`, `Privatize_UnmovedMaskKeepsRaceMenuMakeup`,
  `Privatize_MovedMaskTakesTheNewOriginsPath`, `Privatize_PlanOnResolvedSlotsMovesPrivateMasksOnToggle`,
  `Privatize_MaskOnAnotherSlotsTextureIsKept`, `SaveWindow_OriginsDuringTheSaveThenTheSamePrivateTextures`,
  `SaveWindow_SecondSaveKeepsTheOpenWindow`, `SaveWindow_NothingPrivateOpensNoWindow`,
  `SaveWindow_PrivatizeInsideTheWindowKeepsTheMakeup`, `AssetsToRestore_ExactlyTheRewrittenAssets`.
- Offen:
  - Annahme Speicherfenster: Ob der Spielstand das Asset einer Maske über den Zeiger sucht, ist ungeprüft. Deshalb
    zeigen die Masken beim Speichern auf die Rassen-Assets. Im Fenster tragen diese den Pfad vom Laden der Spieldaten;
    RaceMenu setzt seine Pfade beim Laden wieder.
  - Bei offenem Menü wird nicht privatisiert. Nach einem Rassenwechsel im Menü baut die Engine die Liste auf
    Rassen-Assets neu, und RaceMenu schreibt bis zum Schließen in geteilte Assets. Erst das Umhängen beim Schließen
    privatisiert (übernimmt diese Pfade) und stellt die Assets wieder her. Wird UBE im Menü ausgeschaltet, läuft kein
    Umhängen beim Schließen; die Masken bleiben auf den Vanilla-Assets, wie ohne UBE (RaceMenu schreibt dort die
    Pfade zurück, die es aus denselben Assets gelesen hat).
  - Ungeprüft ist auch, ob RaceSexMenu oder der Gesichts-Tint-Bau einen Masken-Zeiger mit den Rassen-Assets vergleicht
    (z. B. für die Vorauswahl einer Bemalung). Eine eigene Textur passt dort auf kein Asset.
  - Die Pfad-Schreibzugriffe sind nicht gegen RaceMenu (Papyrus-VM) synchronisiert; wie bisher bei den Rassen-Assets.
- Prüfpunkte (ein Start):
  - Laden: Log zeigt `tint masks privatized after remap` mit Zahlen. Nach dem ersten Wiederherstellen kein
    `asset path rewritten` mehr. Der Dump zeigt Besitzer `private(...)`.
  - RaceMenu öffnen, eine Makeup-Schicht ändern, schließen: Makeup bleibt, kein `asset path rewritten`.
  - Mehrmals die Zelle wechseln (`On3DLoaded`): kein `asset path rewritten`.
  - Speichern, laden: Makeup unverändert. Log zeigt die beiden Zeilen zum Speicherfenster.
  - Ein NPC der `00UBE_NordRace` mit Kriegsbemalung zeigt seine eigene Bemalung, nicht das Makeup des Spielers.
  - UBE aus und wieder an: Die Masken wandern (Besitzer im Dump wechselt), kein Absturz.

### 39. Daedra-Seducers-Presets zerstören Kopftextur und Augen des UBE-Kopfs (gebaut, nicht eingebaut, im Spiel ungetestet)

- Befund (2026-11-06): DaedraSeducersStateController speichert bei jedem Formwechsel ein CharGen-Preset der alten
  Form (`CharGen.SavePreset`) und lädt das der neuen (`CharGen.LoadPreset`), Dateien
  `SKSE\Plugins\CharGen\Presets\deadra-seducer\DS-DONOTDELETE-{HumanForm,DaedraForm}-<id>.jslot`.
- Fehler 1, Kopftextur: Das HumanForm-Preset hat `actor.headTexture = DaedraSeducerRace.esp|798D6B`
  (DaedraSeducer_SkinHead_Female, Vanilla-UV). Auf dem UBE-Kopf: Flecken und falscher Glanz (Augenhöhle, Nasenspitze).
  `SyncFaceTexture` lief nur beim Umschalten und beim Rassenwechsel.
  - RaceMenu-Quelle (skee64 `PresetInterface.cpp`, `ApplyPresetData`; `CharGen.LoadPreset` ruft
    `LoadCharacterPresetEx` mit allen Flags): `npc->headData->headTexture = presetData->headTexture`, ein reines
    Feld-Schreiben wie `TESNPC::SetFaceTexture`. `faceTextures` wird nur gelesen und nie angewandt (beim Speichern aus
    dem Texturset abgeleitet). Kein Override auf der Kopf-Geometrie; die Overrides der DS-Presets gelten nur dem
    Overlay-Knoten `Face [Ovl0]`. Das Korrigieren von `faceDetails` reicht also.
- Fehler 2, Augen: Die Spielerin trug eine Laufzeit-Kopie (FF-FormID, Punkt 32), die ein Preset nicht speichern kann.
  Beide Presets hatten `Skyrim.esm|0401A7` FemaleEyesHumanDemon (nicht spielbar, Basisspiel), das `ForeignParts`
  ausschließt; es blieb auf dem Vanilla-Mesh. Herkunft: `ApplyPresetData` setzt zuerst die Standardteile der Rasse.
  Die weiblichen Standardteile von `DaedraSeducerRace` (eigene Rasse, über MorphRace auf `00UBE_NordRace`) sind
  FemaleEyesHumanDemon und FemaleBrowsHuman01; das Preset-Teil (die Kopie) ließ sich nicht auflösen, also blieb der
  Standard. Ihr Gesichts-Set `DaedraSeducer_SkinHead_Female` (FE798D6B) ist Eintrag 0 ihrer Liste.
- Änderungen:
  - Kopftextur (`BodySwap::PollHead`, `Logic::UbeFaceTexture`, `Logic::IsUbeFaceTexture`): Im HeadFit-Tick,
    höchstens einmal je Sekunde, mit UBE-Kopf: Ein Nicht-UBE-Set (aus der Vanilla-Liste, einer anderen Rasse, keins)
    bekommt sein UBE-Gegenstück nach Index in der Liste der eigenen Rasse (`TintSwap::RealFaceData`), sonst den
    UBE-Standard. Das DS-Set ist Eintrag 0 der Liste von `DaedraSeducerRace`, bekommt also Eintrag 0 der Liste von
    `00UBE_NordRace` (sonst deren Standard). Ein Set aus `UBE_AllRace.esp` gilt als UBE (auch im Aus-Pfad von
    `SyncFaceTexture`), z. B. `UBE_AllRace.esp|011D49` des DaedraForm-Presets. Danach `kFace` und ein Neuaufbau,
    gemeinsam mit `Eyes::Poll`. Log: `BodySwap: face texture … on the UBE head replaced by … after an outside change`.
  - Kopftextur bei UBE aus (Korrekturrunde 1, gewählt statt nur dokumentiert): Für eine Spielerin einer zugeordneten
    Rasse mit UBE aus bekommt ein UBE-Set (DaedraForm-Preset bei UBE aus geladen) im selben Tick sein
    Vanilla-Gegenstück, wie beim Umschalten. Log: `… on the vanilla head replaced by …`. Männer bleiben unberührt.
    Wäre das Gegenstück das Set selbst (Set in beiden Listen, Vanilla-Standard zugleich UBE-Standard), ändert sich
    nichts (`Logic::VanillaFaceTexture`): kein Neuaufbau je Sekunde.
  - `g_faceLock` (`BodySwap`): Der Tick prüft den UBE-Zustand und korrigiert das Set unter derselben Sperre, unter der
    `Apply` (Papyrus-VM) Zustand, Kopfteile und Set umschaltet und `ReapplyForRace` Teile und Set setzt. So korrigiert
    der Tick nie mit einem halb umgeschalteten Zustand.
  - Augen und Brauen (`plugin/Eyes.cpp`, `Logic::PlayerPartChanges` neu): Statt Kopien trägt der Record, den die
    Spielerin mit UBE-Kopf trägt, selbst Modell und TRI-Pfade des UBE-Standardteils. Seine eigenen Pfade kommen
    zurück, sobald sie ihn nicht mehr trägt, bei UBE aus und vor dem Laden eines Spielstands (`Eyes::Reset`). Der
    getragene Teil hat seine Plugin-FormID; ein Preset speichert also den gewählten Teil. Log: `Eyes: <EDID> (…) worn
    on the UBE mesh of …` und `… has its own mesh again`.
  - Speichern: nichts mehr nötig. Der Spielstand speichert die FormIDs der Kopfteile, nie ihre Pfade.
    `Eyes::BeforeSave`, `MakeCopy` und der Kopien-Weg sind entfernt. `OnUbeMesh` heißt weiter „dieser getragene Teil
    sitzt auf dem UBE-Mesh“ (HeadFit lässt solche Brauen aus).
  - Basisspiel-Augen (`Records::BaseGameParts`, `Logic::CandidateSet`, spielbar oder nicht): gleiche IoU-Regel in
    einer eigenen Menge, eigene Log-Zeile `… base-game eye head parts usable in UBE mode`. Nur die getragenen Teile
    der Spielerin (`Eyes::Update`) lesen sie. `UbeCompatible` (RaceMenu-Listen, `ReapplyForRace`) liest nur die
    fremden Teile: Listen und Rassenwechsel verhalten sich wie vor diesem Branch (ein Basisspiel-Auge bekommt beim
    Rassenwechsel das UBE-Standardauge).
  - Die Standardaugen der Vanilla-Rassen (nach Namen, beide Geschlechter) sind ausgenommen und werden nie
    beschrieben; Log je Teil `… is a vanilla race default, never written`. In der aktuellen Ladereihenfolge:
    FemaleEyesHumanHazelBrown, FemaleEyesDarkElfRed, FemaleEyesHighElfOrange, FemaleEyesOrcYellow,
    FemaleEyesWoodElfBrown, FemaleEyesHumanVampire, FemaleEyesHumanVampire01 (Dawnguard), MaleEyesHumanBrown,
    MaleEyesHumanLightBlue, MaleEyesDarkElfRed, MaleEyesHighElfYellow, MaleEyesOrcYellow, MaleEyesWoodElfBrown,
    MaleEyesHumanVampire, MaleEyesHumanVampire01 (Dawnguard). Trägt ein Preset eins davon, bleibt es auf dem
    Vanilla-Mesh (die Kopftextur wird trotzdem korrigiert). FemaleEyesHumanDemon ist Standard nur der eigenen Rasse
    `DaedraSeducerRace`, keiner Vanilla-Rasse: Es bleibt Kandidat und kommt auf das UBE-Mesh.
  - Brauen: Umfang unverändert (nur fremde Brauen, wie Punkt 26). Das HumanForm-Preset trägt `FemaleBrowsHuman01`
    (Skyrim.esm, Standardbraue von Nord, Hochelf, Ork, Rothwardon und DS); die bleibt wie bisher bei HeadFit
    (Ruheform angepasst, Mimik aus der Vanilla-TRI, Punkt 26). Der Nutzer hat am 2026-11-06 entschieden: Die
    Record-Methode bleibt für Augen und Brauen, eingefrorene Brauen oder Augen bei NPCs mit demselben Record nimmt er
    in Kauf (wie v18).
- Tests: `UbeFaceTexture_VanillaOrForeignSetTakesItsUbeCounterpart`, `UbeFaceTexture_UbeSetsStay`,
  `PlayerPartChanges_WornCompatibleRecordsTakeTheUbePaths`, `PlayerPartChanges_OwnPathsBackWhenNoLongerWornOrUbeOff`
  (ersetzt `PlayerPartChanges_CopiesOnlyWithTheUbeHead`), `CandidateSet_ForeignAndBaseGameApart`,
  `VanillaFaceTexture_UbeSetTakesItsVanillaCounterpartNeverItself`.
- Threads: neue Sperre `g_faceLock` in `BodySwap`, vor allen anderen (Reihenfolge bei Punkt 38). `Eyes::Sync` läuft
  wie bisher auch aus der Papyrus-VM (`Apply`).
- Offen:
  - In Kauf genommen (vom Nutzer am 2026-11-06 bestätigt): NPCs ohne FaceGen mit demselben Record sehen ihn auf dem
    UBE-Mesh, solange die Spielerin ihn trägt. NPCs mit FaceGen und demselben Record bekommen vielleicht starre
    Brauen oder Augen (UBE-TRI zu ihrem Mesh, wie v18, Punkt 32). Die Standardaugen der Vanilla-Rassen sind
    ausgenommen.
  - DaedraForm-Preset bei UBE aus geladen: wird jetzt im Tick korrigiert (siehe Änderungen); ohne HeadFit-Tick bleiben
    die UBE-UV-Texturen bis zum nächsten Laden oder Umschalten auf dem Vanilla-Kopf.
  - Der Tick läuft nur, wenn HeadFit eingebaut ist (`[HeadFit] bEnabled=1` und ein lesbares Kopf-Paar); sonst greifen
    weder `Eyes::Poll` noch die Kopftextur-Korrektur.
  - Zwischen `LoadPreset` und der Korrektur (bis 1 s) zeigt der Kopf das Preset-Set bzw. das Vanilla-Augen-Mesh, dann
    ein zweiter Neuaufbau.
  - Spielstände und Presets von vor diesem Stand halten FemaleEyesHumanDemon statt der gewählten Augen: erst nach dem
    ersten Speichern beider Formen tragen die Presets die richtigen Augen.
- Prüfpunkte (ein Start):
  1. UBE an, Human-Form: Kopf ohne Flecken und ohne falschen Glanz; Log zeigt `face texture … replaced by …`.
  2. DS-Form in RaceMenu 3× hin und her wechseln: Die Augen bleiben auf dem UBE-Mesh und behalten nach dem ersten
     Speichern beider Formen die gewählte Farbe.
  3. Ein Basisspiel-Auge (z. B. FemaleEyesHumanDemon, kommt über das Preset) bei UBE an: sitzt auf dem UBE-Mesh
     (DIAG face: Modell `!UBE\Eyes\eyesfemale.nif`, FormID 000401A7).
  4. UBE aus: Augen und Kopftextur wieder Vanilla; kein Absturz.
  5. Speichern und laden: Augen unverändert.
  6. UBE an, die Spielerin trägt fremde Brauen aus der Liste von Punkt 32 (NYA-Bericht
     `berichte/2026-11-01-ube-brauen-augen-npc*`): Mit einem NPC mit denselben Brauen sprechen. `DIAG face speaker`
     muss für die Brauen dieselbe Vertexzahl bei Modell, TRI und FOD zeigen und `live` > 0. Sonst sind sie starr
     (in Kauf genommen, aber zu notieren).
  7. Ein NPC ohne FaceGen (z. B. ein Bandit aus einer Vorlage) mit dem Augen-Record der Spielerin: Aussehen der Augen
     prüfen (in Kauf genommen, dokumentieren: sitzen sie verschoben?).
  8. Rassenwechsel bei UBE an (z. B. Vampir werden) mit einem Basisspiel-Auge: Es wird wie vor diesem Branch durch das
     UBE-Standardauge ersetzt.
  9. DaedraForm laden bei UBE aus: Der Vanilla-Kopf zeigt höchstens 1 s UBE-Texturen; Log `… on the vanilla head
     replaced by …`.

### 40. Skin fit and armor patcher window (built and installed 2026-12-22, untested in game)

- `prebuild` converts every armor in two ways: like the game (standard fit) and through a field around the skin (skin fit,
  `core/Field.cpp`). `core/FitMeasure.cpp` measures both against the 3BA original. An outfit (one mesh folder) takes the
  skin fit only when no piece gets worse and one gets better. The game itself keeps using the standard fit.
- Always zeroed sliders plus `.tri` for OBody, no body preset. Built outfits are skipped until one of their armors changes.
- `UBESliderPrebuild.exe` (in `tools`, started from MO2 without arguments) is the window for it. It finds the instance and the
  selected profile by itself.
- Spec `docs/superpowers/specs/2026-12-22-armor-field-fit-design.md`, results `docs/measurements/field-fit.md`, usage in the
  README, checks in game in `docs/TESTING-pending.md`.
- Installed in Sins of the North from commit 811ace0: both programs in the plugin mod's `tools`, the output of a full run for
  the profile `SotN EasyLod Test` (19 minutes, 394 armors, 87 with the skin fit) as mod `UBE Slider - Prebuilt Armour`. The
  plugin stays at 0.2.5. Enabling the mod and the MO2 executable are the project lead's.
- An interrupted run goes on where it stopped. A slider correction that lets skin through at the negative value on one weight
  variant is taken back for both; run times and fits stayed the same, 55 of 394 `.tri` files changed.
- Improved and installed again on 2026-12-22, 22:06, from commit ae837bd: errors in the measure corrected, up to six other
  settings tried where the first loses, sliders followed closely (slider epsilon 0.1). 75 of 90 outfits, 234 armors, take the
  skin fit; none lost it. Run 31 minutes. The 19 losing pieces and the check with body presets are in
  `docs/measurements/field-fit.md`. Known limit: the presets Chubby and Thiccc show more skin on some armors. Rollback of
  the state before: `H:\SotN-Rollback\ube-prebuilt-2`.

### 41. Tattoos, makeup and warpaint from normal mods on UBE (test build installed 2026-12-23, untested in game)

- `[Paints] bEnabled` (default 0). In UBE mode the player's RaceMenu overlays and makeup layers show
  `textures\!ubegen\paints\<body|hands|face>\<original path>` if that file exists, else the original. No converter yet.
- `plugin/Paints.cpp` checks the overlays four times a second (`SetNodeProperty`, stored values stay),
  `TintSwap::RedirectPaints` the makeup layers. When RaceMenu closes, the layers go back to their originals for 3 seconds,
  because its script stores the paths then. The makeup in the co-save keeps originals too.
- Six converted paints for the test are made by git-ignored scripts (`.superpowers/paint-spike/testpaints.py`).
- Known: a RaceMenu preset saved in UBE mode contains converted paths for makeup layers (Daedra Seducers saves presets by
  itself). The plugin gives such layers their originals when needed, also with `bEnabled=0`.
- Spec `docs/superpowers/specs/2026-12-23-paints-design.md`, checks in game PT1 to PT9 in `docs/TESTING-pending.md`.

### 42. Signal "the head is done" for other mods (built 2026-12-23, installed, signals after every rebuild since 2026-12-24)

- SKSE mod event `UBESlider_HeadReady` (sender: the player), wanted by SotN - Allure to end the smoke of a form change.
- `Logic::HeadReady`, driven by the HeadFit tick: sent once after the last change of the head (other shapes under the face
  node, moved head, a corrected eye, face texture, scar or mouth), when no part is being fitted, nothing changed for 0.5 s and
  the face texture was checked since. Not sent in RaceMenu, on the vanilla head or with HeadFit off.
- Since 2026-12-24 (item 43) every rebuild of the player's 3D counts as a change (`HeadFit::Rebuilt`), also one that ends with
  the same head: the signal always follows, 0.5 to about 1.1 s later, or later while a new part is being fitted. AE only.
- Also comes after changes nobody waits for (loading, changing armor). A listener clears its flag before its own change and
  needs a time limit. Log: `HeadFit: head ready`.
- Expected about 3 to 3.5 s after the start of a Daedra Seducers form change (log of 2026-12-21, 0.2.5).

### 43. Daedra Seducers form change: slow and stuttering (built and installed 2026-12-24, untested in game)

- Play test 2026-12-24, six form changes: UBE Slider rebuilt the player's 3D once or twice more per change (a poll found the
  preset's eyes, up to a second later the vanilla mouth). In 7 of the 8 stalls (0.42 to 0.78 s) such a rebuild fell into the
  stall. That is a link in time; the log samples the main thread only, so the cause is not proven.
- `BodySwap::Install` hooks the build call inside `Actor::DoReset3D` (AE 40255+0x197): eyes, mouth, scar and face texture are
  put right before the game builds. The polls stay for changes without a full rebuild and for SE (no offset known).
  - SKSE has its own call at that place (NiNodeUpdate event); ours goes before it and calls it. The first build (1afe856)
    accepted only the game's own target and would have skipped the hook in every game with SKSE.
  - Play test 2026-12-25: all 10 rebuilds ran on the game's job thread (`Main::Update`, AE 36564, starts it at +0x29F and
    waits for it at +0xAAD), so the first version, main thread only, never corrected anything: the poll's rebuild stayed,
    139 ms on the way there and 135 ms back. Now it corrects on the job thread too. Eyes, head part list and face texture set are
    read and written under `g_faceLock` everywhere in the plugin (`PollHead`, `HeadParts`, `SyncEyes`); the hook only tries
    the lock and leaves a busy one and a race switch under way to the poll. It calls nothing of SKEE and touches no 3D.
  - Only while the main thread waits (`MainThreadWaits`, engine notes §10.2): before that it may save the game, and
    `TESNPC::SaveGame` (24777) reads the number of head parts again for every part it writes, so a change in between would
    leave a broken record in the save. The rebuild starts up to a few ms later for it (limit 50 ms, in the log).
  - `Apply` (the RaceMenu toggle, Papyrus thread) still changes the list without that check, as before.
  - `SetHeadParts` always builds a new array and never writes into or frees the old one; each has room for the largest
    count. A reader on a loader thread sees valid parts only, at worst one missing or one twice.
  - Open: a mod that changes the parts on another thread in the same microseconds can lose its change, as with the poll
    before. SKEE's `LoadPreset` queues the rebuild only after its own changes to the parts (its source, `PresetInterface.cpp:1309-1311`).
- `Logic::KeptFits`: the last 12 full fits stay, so the head and hair of the other form are written at once. A fit that a
  rebuild overtook is kept too and used by the next tick. Head, lashes and part must match to 1e-4 units.
- The parts of one job are fitted side by side: two hairs of 11,708 points 1034 -> 535 ms offline, same result bit for bit.
- To check in game: `HeadFit: 3 head part shapes kept their fit after a 3D rebuild` from the second change into each form on;
  no `Eyes: a newly worn eye or brow part now uses the UBE mesh` and no second rebuild during a change; hair, eyes, mouth and
  scar right in both forms; fewer stalls. `Hook Update3D: installed` at the start, no `left to the next poll` and `eyes or face put right` in the
  first `BodySwap: 3D of the player rebuilt in ... ms` of a change; that line and `HeadFit: head ready (at most ... ms
  at once on the main thread)` give our share.
- Install together with SotN - Allure's change: its `kHeadLeast` ignores a signal that comes early and would then wait longer.

### 44. Morph files read ahead (built 2026-12-25, untested in game)

- SKEE parses the .tri of each new armor on the thread that puts it on: about 0.46 to 1.06 s for one set of five in the logs of
  2026-12-25. `Preload` has it do that before, on a side thread (engine notes §11.6).
- Mod event `UBESlider_Preload`, sender = the armor, one per piece, agreed with SotN - Allure: some seconds after loading, after a
  form change for the other form, when the wardrobe changes. Without the event nothing happens.
- One mesh at a time, each only after a go from the main thread: 5 s without load, save, cell change, pause or RaceMenu. A game
  that quits gives no go. Load and save wait for a file being read, at most 1 s.
- Never pushes other files out: reads only while SKEE's cache stays under three quarters of its limit (192 of 256 MB).
  Rimebound and Abyssal need 108 MB; all four Isekai sets 257 MB, so not all of them fit.
- Off with one log line for any other skee64.dll, a changed function start or `[Preload] bEnabled=0`.
- Known: if the main thread needs a file while another is read, it waits for that one (one file, estimated up to 0.3 s).
  Variants of Dynamic Armor Variants are not looked up. Of a mesh that names several .tri files the first in the file is read,
  SKEE takes the first in the node tree. An armor with addons for both races may have both read. Alt+F4 during a read is not
  waited for.
- To check in game: `Preload: ready`, then `... read ahead in ... ms` some seconds after loading, none during a change; shorter
  stalls at the first change into each form.

## Nützliche Befehle

```
ubeconv-cli inspect <nif|tri>
ubeconv-cli expressions <vanilla head.nif> <vanilla.tri> <ube head.nif> <ube.tri> <out dir> <brows.nif> <brows.tri> [<part.nif> <part.tri> ...]
ubeconv-cli bones <nif> [max height]
ubeconv-cli morphclip <nif> <tri> [value | <preset.xml> [weight]]
ubeconv-cli morphs --mo2 <instance> --profile <name> --data <game Data> --preset <3BA preset.xml> [--weight W] [--refit] --out <UBE preset.xml>
ubeconv-cli clip --root <BodySlide dir> [--root ...] <3BA nif> [<converted nif>]
```

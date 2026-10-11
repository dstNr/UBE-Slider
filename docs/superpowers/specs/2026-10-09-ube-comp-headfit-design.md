# UBE-Comp E: Fremde Kopfteile auf dem UBE-Kopf (Head Fit)

Stand: 2026-10-09 · Status: Entwurf zur Freigabe · Baut auf
[`2026-10-05-ube-comp-design.md`](2026-10-05-ube-comp-design.md) (Spec A) und
[`2026-10-07-ube-comp-eyes-design.md`](2026-10-07-ube-comp-eyes-design.md) (Spec C) auf.

## Ziel

Haare, Haaransätze, Brauen, Narben und Zusatzteile aus Mods sind für den Vanilla-Kopf modelliert.
Auf dem UBE-Kopf stößt die Kopfhaut durch die Haare, Brauen und Narben schweben oder versinken.
UBE-Comp verformt diese Kopfteile im UBE-Modus so, dass sie auf dem UBE-Kopf sitzen. Die
Verformung wirkt nur auf die Kopie des Spielers; NPCs und Datensätze bleiben unverändert.

## Umfang v1

- Nur der Spieler, nur im UBE-Modus mit UBE-Kopf (`BodySwap::UbeHead()`, also Frauen).
- Alle Kopfteile des Spielers, die nicht aus `UBE_AllRace.esp` stammen, außer Typ Gesicht und
  Augen. Augen bleiben bei Spec C (Tausch gegen das UBE-Augen-Mesh). Zusatzteile (`extraParts`)
  gehören dazu, z.B. Wimpern an fremden Augen oder Haaransätze an Frisuren.
- RaceMenu zeigt im UBE-Modus auch fremde Brauen, Narben und Gesichtsbehaarung.
- Keine Mod-Namen, Listen oder Pfade im Code. Der Mod muss in jeder Modliste funktionieren.

Nicht in v1: Männer (UBE hat keinen Männerkopf, siehe README), NPCs, rassenspezifische
Kopf-Morphs über die Grundform hinaus, Kopfbedeckungen (Rüstung, nicht Kopfteil).

## Befunde

- Diagnose im Spiel (2026-10-09, Log `Head:`): Alle Kopfteile unter dem Gesichtsknoten des
  Spielers sind `BSDynamicTriShape`, geskinnt, mit `FOD` (`BSFaceGenBaseMorphExtraData`) und
  `FMD` (`BSFaceGenModelExtraData`). Das gilt für Kopf, Brauen, Augen, Narbe, Frisur und
  Haaransatz. Die Shape heißt wie die EditorID des Kopfteils (engine-notes §10.1, +0x162).
- Jeder Charakter bekommt eigene Kopien der Kopfteil-Geometrie (Klon beim Anbringen, §10.1).
- RaceMenus Sculpt arbeitet genauso: Es addiert pro Charakter Verschiebungen auf
  `FOD::vertexData` (SKEE `FaceMorphInterface.cpp:1101-1125`). Körper-Morphs (BODYTRI) erreichen
  Kopfteile dagegen nicht (nur Biped-Daten, Recherche 2026-10-09).
- Vanilla- und UBE-Kopf liegen im selben Koordinatenraum. Abstand der Oberflächen
  (`ubeconv-cli compare`): Mittel 0,20, Maximum 1,58 Einheiten.

## Ablauf

### 1. Verschiebungsfeld (Kern, `ubeconv`)

- Eingaben: die Vertices des Vanilla-Kopfes und des UBE-Kopfes (je Frau).
- Je Vanilla-Vertex `v`: `d(v) = nächster UBE-Vertex − v`. Der UBE-Kopf ist dicht (11498 Vertices),
  der nächste Vertex reicht als Oberflächenpunkt.
- Glätten: `d` wird über die k nächsten Vanilla-Vertices gemittelt (IDW, `PointIndex`), damit
  Sprünge an Ohren und Lippen nicht auf Haare durchschlagen.
- Verschiebung eines Punkts `p`: IDW der k nächsten Vanilla-Vertices, mal Ausblendung über den
  Abstand zum Vanilla-Kopf: voll bis `fFadeStart`, linear auf 0 bis `fFadeEnd`. Lange Haare weit
  unter dem Kopf bleiben so, wie sie sind.
- Der Kern kennt keine Spiel-Typen. Er bekommt Punktlisten und liefert Verschiebungen.

### 2. Referenzköpfe (Plugin)

- Vanilla-Kopf: das Mesh des Standard-Gesichtsteils der Vanilla-Rasse des Spielers (Frau). Ist
  in der Liste ein High-Poly-Kopf eingesetzt, wird gegen diesen gerechnet; für ihn sind dort meist
  auch die Haare gemacht.
- UBE-Kopf: das Gesichtsteil der UBE-Rasse (Frau).
- Gelesen über den Engine-Stream wie bei Spec C (lose Dateien und BSA). Das Feld wird je
  Mesh-Paar einmal gebaut und behalten.

### 3. Anwenden (Plugin)

- Ein Takt alle 0,5 s, solange `UbeHead()` gilt: Er prüft die Kinder des Gesichtsknotens des
  Spielers (3. Person). Das deckt Umschalten, Laden, Rassenwechsel und Frisurwechsel in RaceMenu
  ab, ohne Hook.
- Für jede Shape, deren Kopfteil passt (Umfang v1) und die noch keine Markierung hat:
  - Verschiebung je Vertex aus `FOD::vertexData` berechnen.
  - Auf `FOD::vertexData` addieren (Grundlage für spätere Morphs) und auf die dynamischen
    Vertexdaten (sofort sichtbar), Letzteres unter dem Lock der Shape.
  - Markierung an die Shape hängen (`NiIntegerExtraData` "UBEComp_Fit"). Eine neu gebaute Shape
    hat keine Markierung und wird neu angepasst; nichts wird doppelt verschoben.
- Auf dem Hauptthread (SKSE-Task). UBE aus: Der Kopf wird ohnehin neu gebaut, nichts zurückzurechnen.

### 4. RaceMenu-Filter

`Logic::HideInRaceMenu` im UBE-Modus: fremde Gesichter weiter versteckt, fremde Augen nur, wenn
nicht kompatibel (Spec C). Alle anderen Typen sind sichtbar. UBE aus: unverändert.

### 5. Einstellungen

`[HeadFit]` in `UBEComp.ini`: `bEnabled=1`, `fFadeStart`, `fFadeEnd` (Werte aus der Kalibrierung).

## Fehlerbehandlung

- Referenzkopf nicht lesbar: Log-Fehler, Funktion aus, Filter wie bisher (fremde Teile versteckt).
- Shape ohne `FOD`, mit `vertexCount` ≠ `modelVertexCount` oder ohne dynamische Daten:
  übersprungen, einmal geloggt.
- Ausnahmen im Takt: gefangen und geloggt, wie in den anderen Modulen.

## Tests

- Kern: Unit-Tests mit synthetischen Köpfen (Kugel gegen größere Kugel): Punkt auf der
  Oberfläche wandert mit, Punkt jenseits `fFadeEnd` bleibt, Glättung begrenzt Sprünge.
- CLI `ubeconv-cli headfit <vanilla head> <ube head> <part.nif> <out.nif>`: passt ein Kopfteil
  offline an und schreibt es. Zur Kalibrierung von `fFadeStart`/`fFadeEnd` und zur Sichtprüfung
  in Outfit Studio auf dem UBE-Kopf.
- Im Spiel (TESTING.md): Frisur mit durchstoßender Kopfhaut, Brauen aus Mods, Narbe, Augen mit
  Wimpern-Zusatzteil, Frisurwechsel in RaceMenu, Laden, Umschalten, ein NPC mit derselben Frisur.

## Abweichungen (Plan 5)

- **Kopfknochen-Raum.** Gemeinsamer Raum von Köpfen und Kopfteilen ist der Raum des Kopfknochens `NPC Head [Head]` (Skin-to-Bone), nicht der globale Raum der .nif. Kopfteile ohne diesen Knochen werden übersprungen.
- **Prüfsumme statt Markierung.** Statt `NiIntegerExtraData "UBEComp_Fit"` merkt sich der Takt je Shape den `vertexData`-Zeiger und eine Prüfsumme nach dem Schreiben, weil die Engine `FOD` neu aufbauen kann, ohne die Shape zu ersetzen. In-place-Änderungen am FOD werden so erkannt, der alte Offset wird vor dem erneuten Anpassen herausgenommen (Nächster-von-zwei-Heuristik).
- **Nur FOD plus `UpdateModelFace`.** Geschrieben wird nur `FOD`, danach `UpdateModelFace`, weil der Gesichts-Morph-Pass der Engine die dynamischen Daten überschreibt.
- **Felder bei `kDataLoaded`.** Die Felder für alle Rassenpaare entstehen synchron beim Laden der Daten, damit der RaceMenu-Filter von Anfang an weiß, ob Head Fit aktiv ist.
- **Raumprüfung.** Einmal je Feld vergleicht der Takt den UBE-Kopf des Spielers mit dem UBE-Referenzkopf; bei mittlerem Abstand ≥ 1,0 ist die Funktion aus.
- **Höhen statt Verschiebungsfeld (nach dem ersten Spieltest).** Das Feld aus Abschnitt 1 ließ Brauen und Narben im Spiel unter der Haut verschwinden (Dumps: 78 % bzw. 68 % der Vertices unter dem UBE-Kopf). Jetzt behält jeder Vertex seine Höhe über dem Kopf: Höhe über dem Vanilla-Kopf aus der .nif des Teils, Verschiebung entlang der Normale des UBE-Kopfes des Spielers (aus dessen FOD, also mit Chargen-Morphs). Abstand zur nächsten Dreiecksfläche statt zum nächsten Vertex. Punkte, deren nächster Flächenpunkt auf einer offenen Kante liegt (Hals, Augen, Mund), bleiben stehen. Ändert sich der UBE-Kopf des Spielers, werden die Teile neu angepasst. Teile, deren .nif keine Shape mit passender Vertexzahl hat, werden übersprungen.
- **Durchstoßende Haut (zweiter Spieltest).** Der UBE-Kopf ist rund elfmal dichter als der Vanilla-Kopf und wölbt sich zwischen den Vertices eines Teils durch dessen Dreiecke. Nach dem Vertex-Fit heben zwei Runden die Dreiecke an, deren innere Punkte unter ihre gemessene Höhe gesunken sind (nur Punkte unter 0,5 über dem Kopf, Defizit unter 0,2).
- **Wimpern eigens.** Der Vanilla-Kopf hat geschlossene Lider, der UBE-Kopf offene Augen; die Hauthöhe platziert Wimpern daher nicht. Fremde Wimpern (Gesichtsbehaarung bei Frauen) werden je Auge per Bounding Box auf UBEs eigene Wimpern im Spiel gelegt.
- **Rechnen im Hintergrund (dritter Spieltest).** Jeder Schritt eines Gesichts-Sliders ändert den UBE-Kopf, und ein
  Refit aller Teile kostet rund 100 ms (Kopffläche 9 ms, Haar 36 ms, Scalp 34 ms, Brauen 13 ms), bisher im Haupt-Thread:
  ein Ruckler je Schritt. Jetzt prüft der Takt alle 100 ms im Haupt-Thread nur, was sich geändert hat, und kopiert die
  Eingaben; gerechnet wird im Ticker-Thread. Zurückgeschrieben wird im Haupt-Thread nur auf Shapes, deren FOD und UBE-Kopf
  noch dem Stand der Kopie entsprechen; sonst passt der nächste Takt neu an. Solange ein Slider bewegt wird, wird so
  nichts geschrieben, kurz nach dem Loslassen einmal.
- **Teile folgen dem Kopf (vierter und fünfter Spieltest).** Beim Ziehen eines Gesichts-Sliders flackerten Brauen, Haare
  und Narben. Diagnose im Spiel: RaceMenu ändert dabei nur den Kopf, nicht die FOD der Teile; die Teile hingen bis zum
  nächsten vollen Fit hinterher. Jetzt bindet der volle Fit jeden Vertex an den nächsten Punkt des UBE-Kopfes (Dreieck,
  baryzentrische Gewichte, Abklingen über die Höhe wie beim Fit). Bewegt sich der Kopf, folgt jedes Teil im selben Takt
  dessen Bewegung (`FollowHead`, Mikrosekunden). Der volle Fit läuft erst, wenn der Kopf 200 ms stillsteht. Solange
  RaceMenu offen ist, läuft der Takt alle 10 ms statt alle 100 ms. Auf AE folgen die Teile zusätzlich im selben Frame:
  ein Hook auf den Aufruf der Slider-Morphs (AE 26831+0x27 → 26845, engine-notes §10.1 W3; RaceMenus Chargen-Slider und
  SKEEs `SetMorph`) führt den Takt direkt nach dem Morph aus. Installiert nur, wenn dort ein Aufruf genau auf 26845 steht.
  Beim Folgen zählt die Lage nach dem letzten vollen Fit plus die Kopfbewegung; der eigene Chargen-Morph eines Teils
  (Brauen haben einen) bleibt dabei außen vor, sonst bewegten sich die Brauen doppelt. Solange RaceMenu offen ist, bekommen
  nur neue Teile einen vollen Fit, die übrigen beim Schließen des Menüs: sonst sprangen die Teile bei jeder Slider-Pause.

## Offene Punkte für den Plan

- Format und Pflege der dynamischen Vertexdaten (`BSDynamicTriShape::dynamicData`: Stride,
  Reihenfolge) und ob die Engine sie aus `FOD` neu berechnet: per Recherche klären
  (engine-notes §12), bevor geschrieben wird.
- SMP-Physik-Haare: ob die Verschiebung übernommen wird, zeigt erst der Test im Spiel.
- Die Diagnose `BodySwap::LogHead` (Commit 5161b8b) entfällt mit diesem Feature.

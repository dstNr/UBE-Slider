# UBE-Comp D: Die Figur bleibt beim UBE-Körper erhalten

Stand: 2026-10-07 · Status: Entwurf zur Freigabe · Baut auf
[`2026-10-05-ube-comp-design.md`](2026-10-05-ube-comp-design.md) (Spec A) und
[`2026-10-06-ube-comp-autoconvert-design.md`](2026-10-06-ube-comp-autoconvert-design.md)
(Spec B) auf.

## Ziel

OBody, RaceMenu und BodySlide-Preset-Mods setzen die Figur als NiOverride/SKEE-Body-Morphs
mit 3BA- bzw. CBBE-Slider-Namen. Auf dem UBE-Körper wirken diese Morphs nicht, weil der
UBE-Körper andere Slider hat. Im UBE-Modus rechnet UBE-Comp die jeweils gesetzte Figur
laufend in UBE-Slider-Morphs um und wendet sie an: beim Einschalten von UBE und bei jeder
späteren Änderung, z.B. wenn der Spieler in OBody ein 3BA- oder CBBE-Preset wählt.

## Umfang v1

- Nur der Spieler, nur im UBE-Modus.
- Quelle: alle Morphs auf dem Spieler, deren Name ein Slider des installierten
  3BA-Projekts ist. CBBE-Slider sind in 3BA unter denselben Namen enthalten.
- Keine Preset-Dateien, keine Mod-Namen oder Pfade im Code. Die Slider-Daten kommen aus den
  BodySlide-Projekten der jeweiligen Load Order. Der Mod muss in jeder Modliste
  funktionieren.

Nicht in v1:
- Figuren, die fest ins 3BA-Mesh gebaut sind (BodySlide-Build mit Preset statt Zeroed
  Sliders). Sie liegen nicht als Morphs vor. Das kommt in die README.
- Andere Quell-Bodies (UNP, BHUNP, TBD).
- NPCs.

## Befunde

- Die UBE-RaceMenu-Slider setzen Morphs über NiOverride `SetBodyMorph` mit Schlüsseln
  `rsm_bodymorph_UBE*` (`docs/research/engine-notes.md` §7).
- SKEE-Interface-Austausch per SKSE-Message `0x9E3779B9`.
- BodySlide-Slider sind lineare Vertex-Offsets. Die Referenz `3BA to UBE 2.0` (Spec B)
  liefert die Zuordnung von UBE- zu 3BA-Vertices (PointIndex/Blend wie in `Convert`).
- Umgewandelte Rüstungen (Spec B) tragen eine `.tri` mit UBE-Slidern und folgen damit den
  UBE-Morphs.

## Ablauf

### 1. Umrechnungstabelle (einmal pro Spielstart, Hintergrund)

- Laden:
  - Slider-Daten des 3BA-Körpers
  - Slider-Daten des UBE-Körpers
  - die Referenz `3BA to UBE 2.0`
  Alles aus den installierten BodySlide-Projekten. Der Fundort wird wie bei AutoConvert
  über die Data-Ansicht bestimmt.
- Die 3BA-Slider-Offsets werden über die Referenz-Zuordnung auf UBE-Vertices übertragen
  (Matrix `B`, Spalten = 3BA-Slider). Die UBE-Slider-Offsets bilden Matrix `A`.
- Gelöst wird `w = argmin ||A·w − B·v||² + λ·||w||²` mit Grenzen `lo ≤ w ≤ hi`.
- Ohne Grenzen ist das eine feste Matrix `M = (AᵀA + λI)⁻¹ AᵀB`. Sie wird vorab berechnet.
- Mit Grenzen: projiziertes Gauss-Seidel auf `AᵀA + λI` (Startwert `M·v`). Eine Umrechnung
  kostet einige Millisekunden.
- Gleichnamige Slider, die 3BA und UBE beide haben, wirken auf dem UBE-Körper schon direkt.
  Ihr Anteil `A_s·v_s` wird vom Ziel `B·v` abgezogen, damit nichts doppelt wirkt.
- Nachtrag 2026-10-09 (erster Spieltest): Morphs aus einem für UBE gemachten Preset (mindestens 10 UBE-only-Slider,
  mehr als 3BA-only-Slider) werden nicht umgerechnet. Die Halsnaht-Vertices (die offene Kantenschleife oben am Torso,
  `TopSeam`) zählen im Ausgleich 1000-fach, weil der Kopf Körper-Morphs nicht folgt. Vertices bis 4 Einheiten unter der
  Naht zählen abklingend mit, damit sich der Hals unter der festgehaltenen Naht nicht wölbt. Kalibrierung in
  `docs/TESTING.md`.
- Recherche (engine-notes §11.1): Ein Slider hat einen einzigen OSD-Datensatz. Morph-Wert 1.0 ist
  genau dieser Datensatz (Prozent/100). `small`/`big` sind nur Vorgaben für die Meshes `_0`/`_1`;
  OBody setzt `min + (max − min)·Gewicht`. Slider mit `uv="true"` (3BA 3, UBE 6) bleiben
  außen vor, ihre Datensätze sind UV-Offsets.
- Log: `Figure: conversion table ready, N 3BA sliders -> M UBE sliders, T s`.

### 2. Beobachten

- Die SKEE-Schnittstelle zählt die Morphs des Spielers auf, alle Schlüssel außer `UBEComp`.
  Pro Slider-Name wird die Summe über alle Schlüssel gebildet.
- Zeitpunkte:
  - Einschalten von UBE
  - Laden eines Spielstands
  - etwa einmal pro Sekunde, solange UBE an ist (fängt auch das Schließen von RaceMenu ab,
    ein eigener Auslöser dafür ist nicht nötig)
- Damit sind OBody, RaceMenu und Skript-Mods erfasst, ohne sie zu kennen.
- Neu gerechnet wird nur, wenn sich die Werte geändert haben. Neu angewendet wird höchstens
  einmal pro Sekunde.
- Unbekannte Morph-Namen, die weder 3BA- noch UBE-Slider sind, werden ignoriert und
  einmal pro Name geloggt.

### 3. Anwenden

- Die UBE-Werte werden unter dem eigenen Schlüssel `UBEComp` gesetzt, danach
  `ApplyBodyMorphs` / `UpdateModelWeight`.
- Die 3BA-Morphs der anderen Mods bleiben unangetastet.
- UBE aus: Alle Morphs unter `UBEComp` werden gelöscht und neu angewendet. Die 3BA-Figur
  ist sofort wieder da.
- UBE-Slider aus RaceMenu (`rsm_bodymorph_UBE*`) wirken weiter zusätzlich.
- Die Morphs unter `UBEComp` speichert SKEE mit dem Spielstand. Beim Laden prüft Abschnitt 2,
  ob sie noch zur Figur passen.

### 4. Kalibrierung offline

- CLI-Kommando `ubeconv-cli morphs --mo2 <instanz> --profile <profil> --data <Data>
  [--extra <dir>]...`.
- Lädt dieselbe Umrechnungstabelle (gemeinsamer Code mit dem Plugin) und rechnet jedes
  BodySlide-Preset der Load Order (`CalienteTools\BodySlide\SliderPresets\*.xml`) mit
  3BA- oder CBBE-Slidern um.
- Ausgabe pro Preset: mittlere und maximale Rest-Abweichung pro Vertex in Spieleinheiten,
  Anteil der Werte an den Grenzen. Geschrieben wird `morphs.csv`.
- Bewertet wird mit den `big`-Werten der Presets (Gewicht 100, `size="big"`).
- Damit werden `λ`, `lo` und `hi` festgelegt. Sie stehen in `UBEComp.ini` unter
  `[Figure] fRegularization`, `fMin`, `fMax`. Ergebnis kommt nach `docs/TESTING.md`.

### 5. Einstellung

- `[Figure] bEnabled=1` in `UBEComp.ini`.

### 6. Recherche als erste Aufgabe

- BodySlide: Abbildung von Slider-Wert, "small"/"big"-Daten und Gewicht auf
  RaceMenu-Morph-Werte. Quelle: BodySlide-Quellcode und `Build Morphs`-Ausgabe.
- SKEE-Schnittstelle in der installierten RaceMenu-Version:
  - Kann sie Morphs und Schlüssel eines Actors aufzählen (`VisitMorphs`, `VisitKeys`)?
  - Von welchem Thread aus ist der Aufruf sicher?
  - Welche Version muss vorausgesetzt werden?
- Fundort der Slider-Daten von 3BA- und UBE-Körper (Projekt- und `.osd`-Namen) und ob sie
  aus den installierten Paketen ohne feste Pfade gefunden werden.
- Ergebnisse in `docs/research/engine-notes.md`.

## Fehlerfälle

- SKEE-Schnittstelle fehlt oder kann nicht aufzählen: Funktion aus, Log
  `Figure: SKEE body morph interface unavailable`.
- 3BA- oder UBE-Projekt oder Referenz fehlt: Funktion aus, ein Log-Eintrag mit dem
  fehlenden Teil.
- Tabelle noch nicht fertig, wenn UBE eingeschaltet wird: Die Umrechnung folgt, sobald
  sie fertig ist.
- Fehler in der Umrechnung: Morphs unter `UBEComp` bleiben auf dem letzten Stand, ein
  Log-Eintrag, kein Absturz.

## Aufbau

- `core/Figure.cpp` (Deklaration in `core/ubeconv.h`): Tabelle bauen und lösen, ohne
  Engine-Abhängigkeit (Plugin, CLI, Tests).
- `plugin/Figure.{h,cpp}`: SKEE-Anbindung, Beobachten, Anwenden.
- `cli/morphs.cpp`: Kalibrierungskommando.
- `BodySwap::Apply` und `BodySwap::ReapplySkin` stoßen `Figure::Refresh()` an.

## Tests

- Unit-Tests `core/Figure` mit kleinen synthetischen Körpern:
  - 3BA-Slider gleich einem UBE-Slider → Gewicht 1
  - Grenzen werden eingehalten
  - gleichnamiger Slider wird nicht doppelt gezählt
  - Null-Figur ergibt Null
- Kalibrierlauf über die Presets einer großen Liste.
- Prüfpunkte im Spiel in `docs/TESTING.md`:
  - OBody-Preset 3BA, dann CBBE im UBE-Modus wählen
  - RaceMenu-Preset laden
  - UBE an und aus mit gesetzter Figur
  - Speichern und Laden
  - Rüstung folgt der Figur
  - Log-Zeilen

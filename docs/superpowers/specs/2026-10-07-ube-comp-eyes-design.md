# UBE-Comp C: Fremde Augen auf dem UBE-Kopf

Stand: 2026-10-07 · Status: Entwurf zur Freigabe · Baut auf
[`2026-10-05-ube-comp-design.md`](2026-10-05-ube-comp-design.md) (Spec A) auf.

## Ziel

Im UBE-Modus zeigt RaceMenu nur UBE-Kopfteile (Playable-Filter aus Spec A). Augen-Mods
sind damit für den UBE-Kopf nicht wählbar,
obwohl ihre Texturen meist auf das Vanilla-UV-Layout passen. UBE-Comp macht diese Augen im
UBE-Modus wählbar: Der Spieler bekommt das UBE-Augen-Mesh mit den Texturen des Mods.

## Umfang v1

- Nur der Spieler, nur im UBE-Modus.
- Nur Kopfteile vom Typ Augen (`HeadPartType::kEyes`).
- Keine Mod-Namen, Listen oder Pfade im Code. Alles kommt aus den Daten der jeweiligen
  Load Order. Der Mod muss in jeder Modliste funktionieren.

Nicht in v1: Brauen (UBE-Brauen haben ein eigenes UV-Layout), Narben, NPCs.

## Befunde

- Das UBE-Augen-Mesh `!UBE\eyes\eyesfemale.nif` hat ein eigenes UV-Layout (polare Scheibe),
  zeigt Vanilla-Augen-Texturen aber korrekt (Iris mittig und rund). UBE selbst kombiniert
  es mit Vanilla-Texturen. `eyesfemale_8_1.nif` hat ein drittes Layout mit eigenen
  Texturen. (Korrigiert nach der Kalibrierung, Plan 3 Task 7.)
- Umfrage in einer großen Modliste: 4731 spielbare Augen-Kopfteile (mit Overrides).
  Die meisten nutzen `eyesmale.nif` / `eyesfemale.nif` (1391 / 1340), dazu
  `eyeballsmale/female` (je 318), Beast-Meshes und wenige Mod-eigene Meshes.
  Insgesamt etwa 20 bis 30 verschiedene Meshes.
- CommonLib hat keine Funktion für das Laden von Kopfteil-Meshes. Die Aufrufstelle muss
  per Engine-Recherche gefunden werden (Kandidat in der Nähe von
  `BSFaceGenManager::PrepareHeadPartForShaders`, ID 26259 / 26838).
- Stand der Recherche (`docs/research/engine-notes.md` §10): Ergebnis `hook: none`.
  - Das Mesh lädt AE 26836 (Aufrufe 26835+0x8A, 27061+0x70).
  - Für SE fehlen die Offsets der Aufrufstellen.
  - Nur den Mesh-Pfad zu tauschen reicht nicht. Fremde Augen nennen die Vanilla-TRIs mit
    176 Vertices, das UBE-Augen-Mesh hat 1892. Morphs werden auch außerhalb des Ladens
    angewendet (RaceMenu-Regler).
  - Ein Hook-Kandidat (drei Wrap-Stellen, nur AE) ist dort beschrieben. Entschieden ist der
    Tausch am Datensatz (Abschnitt 3), ohne Hook.

## Ablauf

### 1. Einstufung (synchron bei Data Loaded, Hauptthread)

Augen-Meshes sind klein und wenige, die Einstufung dauert Millisekunden.

- Kandidaten: spielbare Augen-Kopfteile, die nicht UBE-gemacht sind (Regel aus
  `Records::RecordMenuParts`) und für mindestens eine gemappte Vanilla-Rasse gelten, ohne Augen-Kopfteile des
  Basisspiels (Skyrim.esm, Update.esm, DLC-Masters); für diese hat UBE eigene Augen.
- Passend heißt: Die Texturen des Kopfteils sind für das Vanilla-Augen-Layout gemacht.
  Erkennbar daran, dass sein Mesh das Vanilla-Layout hat.
- Referenz: die Standard-Augen der gemappten Vanilla-Rassen (beide Geschlechter), gelesen
  aus ihren Face-Daten (`faceRelatedData[sex]->headParts`, Typ Augen). Nicht fest
  verdrahtet.
- Pro einmaligem Mesh-Pfad wird das Mesh einmal gelesen (lose Datei oder BSA).
- Maß: Überdeckung der gerasterten UV-Dreiecksflächen (IoU) mit einer Referenz. Das Maß
  hängt nicht von der Vertex-Dichte ab. Passend, wenn die IoU mit mindestens einer
  Referenz die Schwelle erreicht.
- Die Schwelle wird offline kalibriert (Abschnitt 4) und in `UBEComp.ini` als
  `[Eyes] fUVIoU` abgelegt (0.6; Vanilla-Layout ab 0.81, UBE-Mesh 0.42, Beast 0.27).
- Getauscht wird gegen die Standard-Augen der UBE-Rasse (Abschnitt 3), nicht gegen die
  Referenz.
- Ergebnis: Menge passender Kopfteile. Log:
  `Eyes: N meshes checked, M compatible, K eye head parts usable in UBE mode`.

### 2. RaceMenu-Filter

- Passende Augen zählen im UBE-Modus als UBE-Version und bleiben sichtbar.
- Im Vanilla-Modus ändert sich nichts.
- Unpassende fremde Augen bleiben im UBE-Modus ausgeblendet.
- Die Einstufung läuft synchron bei Data Loaded, vor jedem Filter-Aufruf (der Filter läuft
  beim Laden und beim Umschalten).
- `Logic::HideInRaceMenu` bekommt einen Parameter `ubeCompatible`. Die Regel bleibt eine
  reine Funktion mit Unit-Test.
- `BodySwap::ReapplyForRace` akzeptiert passende Augen ebenfalls als gültig für die
  UBE-Rasse. Bei einem Rassenwechsel bleiben sie, wenn das Kopfteil für die neue Rasse gilt.

### 3. Mesh-Tausch am Datensatz

- Im UBE-Modus bekommen alle passenden fremden Augen-Kopfteile den Modellpfad und die drei
  TRI-Pfade (`morphs[]`) des Standard-Augen-Kopfteils der UBE-Rasse des Spielers für sein
  Geschlecht. Mesh und TRIs wechseln immer zusammen. Das Texture Set des Kopfteils bleibt,
  also die Texturen des Mods.
- UBE aus: Die Original-Pfade werden zurückgeschrieben (gemerkt als `BSFixedString` bei Data
  Loaded).
- Abgeglichen wird bei UBE an/aus, bei Rassenwechsel (Vampir) und nach dem Laden eines
  Spielstands, jeweils vor dem Neuaufbau des Kopfes. RaceMenu-Vorschau und `DoReset3D`
  lesen danach die getauschten Pfade ohne eigenen Eingriff.
- Gespeichert wird weiter das Original-Kopfteil.
- Kein Engine-Hook, keine Adresse.
- Nebenwirkung: Nur NPCs ohne FaceGen-Datei, die dasselbe Augen-Mod-Kopfteil tragen,
  bekommen im UBE-Modus ebenfalls das UBE-Augen-Mesh (Basisspiel-Augen sind ausgenommen).
  NPCs mit FaceGen-Datei sind nicht betroffen.
- Vor dem Laden eines Spielstands (`kPreLoadGame`) schreibt `Eyes::Reset` alle Original-Pfade
  zurück; das Laden baut also mit den Originalen, danach tauscht der Abgleich erneut.
- Ein Mutex schützt Abgleich und Reset. Modell- und TRI-Felder werden nacheinander
  geschrieben; ein Loader-Thread, der gerade einen Kopf aus Teilen baut, könnte in diesem
  Moment neues Mesh mit altem TRI paaren (engine-notes §10.2/§10.3). Akzeptiertes Risiko.
- Grenze: Das Ziel folgt dem Geschlecht beim letzten Abgleich. Ein Geschlechtswechsel in
  RaceMenu ohne Rassen- oder UBE-Wechsel greift erst nach dem nächsten Laden.

### 4. Kalibrierung offline

- CLI-Kommando `ubeconv-cli eyes <reference.nif> <nif>...`. Die Mesh-Liste einer Modliste
  stellt der Kalibrierschritt bereit.
- Wendet denselben UV-Vergleich (gemeinsamer Code mit dem Plugin) auf die Meshes an. Gibt je
  Mesh UVs, Dreiecke und die IoU mit dem ersten Mesh (der Referenz) aus.
- Ergebnis und gewählte Werte kommen nach `docs/TESTING.md`.

## Fehlerfälle

- Kein Vanilla-Referenz-Mesh lesbar: Funktion aus, fremde Augen bleiben im UBE-Modus
  ausgeblendet, ein Log-Eintrag.
- Einzelnes Mesh unlesbar oder kaputt: gilt als unpassend, ein Log-Eintrag pro Mesh. Das
  Lesen mit nifly läuft unter dem Absturzschutz (`Seh.h`).

## Aufbau

- `plugin/Eyes.{h,cpp}`: Einstufung, Abfrage `bool Eyes::UbeCompatible(RE::BGSHeadPart*)`,
  Abgleich der Pfade `bool Eyes::Sync()`.
- `core/UVMatch.cpp` (Deklaration in `core/ubeconv.h`): UV-Vergleich ohne
  Engine-Abhängigkeit, in der Bibliothek `ubeconv` für Plugin, CLI und Tests.
- `cli/main.cpp` (`EyesCmd`): Kalibrierungskommando.
- Änderungen in `Logic`, `Records`, `BodySwap` wie oben.

## Tests

- Unit-Tests `UVLayoutIoU` mit synthetischen Layouts: identisch, feiner unterteilt,
  getrennt, halbes Layout, leer, ungültige Indizes.
- Unit-Test `HideInRaceMenu` mit `ubeCompatible`.
- Kalibrierlauf auf einer großen Liste.
- Prüfpunkte im Spiel in `docs/TESTING.md`: Augen-Mod im UBE-Modus wählen, Speichern und
  Laden, UBE aus und wieder an, Vampir, RaceMenu-Vorschau, Log-Zeilen; Blinzeln, Mimik und
  Augen-Regler; Augen eines UBE-NPCs unverändert; NPC ohne FaceGen mit denselben Augen.

## Recherche als erste Aufgabe

Erledigt: `docs/research/engine-notes.md` §10. Ergebnis `hook: none`, daraus folgt der
Tausch am Datensatz (Abschnitt 3).

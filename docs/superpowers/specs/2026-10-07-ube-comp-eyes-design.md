# UBE-Comp C: Fremde Augen auf dem UBE-Kopf

Stand: 2026-10-07 · Status: Entwurf zur Freigabe · Baut auf
[`2026-10-05-ube-comp-design.md`](2026-10-05-ube-comp-design.md) (Spec A) auf.

## Ziel

Im UBE-Modus zeigt RaceMenu nur UBE-Kopfteile (Playable-Filter aus Spec A). Augen-Mods
(Eyes of Aber, Nouveaux Eyes of Beauty usw.) sind damit für den UBE-Kopf nicht wählbar,
obwohl ihre Texturen meist auf das Vanilla-UV-Layout passen. UBE-Comp macht diese Augen im
UBE-Modus wählbar: Der Spieler bekommt das UBE-Augen-Mesh mit den Texturen des Mods.

## Umfang v1

- Nur der Spieler, nur im UBE-Modus.
- Nur Kopfteile vom Typ Augen (`HeadPartType::kEyes`).
- Keine Mod-Namen, Listen oder Pfade im Code. Alles kommt aus den Daten der jeweiligen
  Load Order. Der Mod muss in jeder Modliste funktionieren.

Nicht in v1: Brauen (UBE-Brauen haben ein eigenes UV-Layout), Narben, NPCs.

## Befunde

- UBE-Augen-Mesh `!UBE\eyes\eyesfemale.nif` nutzt das Vanilla-UV-Layout;
  `eyesfemale_8_1.nif` bringt eigene Texturen mit.
- Umfrage in einer großen Liste (NYA): 4731 spielbare Augen-Kopfteile (mit Overrides).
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
  - Ein Kandidat (Modell- und TRI-Pfade tauschen, drei Wrap-Stellen) ist dort mit seinen
    offenen Punkten beschrieben. Die Entscheidung liegt beim Nutzer.

## Ablauf

### 1. Einstufung (synchron bei Data Loaded, Hauptthread)

Augen-Meshes sind klein und wenige, die Einstufung dauert Millisekunden.

- Kandidaten: spielbare Augen-Kopfteile, die nicht UBE-gemacht sind (Regel aus
  `Records::RecordMenuParts`) und für mindestens eine gemappte Vanilla-Rasse gelten.
- Ziel-Mesh: Standard-Augen der UBE-Rasse pro Geschlecht, gelesen aus den Face-Daten der
  UBE-Rasse (`faceRelatedData[sex]->headParts`, Typ Augen). Nicht fest verdrahtet.
- Pro einmaligem Mesh-Pfad wird das Mesh einmal gelesen (lose Datei oder BSA) und seine
  UV-Koordinaten mit denen des Ziel-Meshes verglichen.
- Vergleich in beide Richtungen: Anteil der UV-Punkte des einen Meshes, die einen
  UV-Punkt des anderen in Abstand `d` haben. Passend, wenn beide Anteile über der Schwelle
  `p` liegen. Ein Mesh, das nur einen Teil des Layouts abdeckt, gilt damit nicht als
  passend.
- `d` und `p` werden offline kalibriert (Abschnitt 4) und in `UBEComp.ini` als
  `[Eyes] fUVDistance`, `fUVShare` abgelegt.
- Ergebnis: Menge passender Kopfteile pro Geschlecht des Ziel-Meshes. Log:
  `Eyes: N meshes checked, M compatible, K eye head parts usable in UBE mode`.

### 2. RaceMenu-Filter

- Passende Augen zählen im UBE-Modus als UBE-Version und bleiben sichtbar.
- Im Vanilla-Modus ändert sich nichts.
- Unpassende fremde Augen bleiben im UBE-Modus ausgeblendet.
- Ist die Einstufung fertig, ruft sie `Records::FilterRaceMenu(State::IsUBE())` erneut auf
  (über die Task-Queue im Hauptthread).
- `Logic::HideInRaceMenu` bekommt einen Parameter `ubeCompatible`. Die Regel bleibt eine
  reine Funktion mit Unit-Test.
- `BodySwap::ReapplyForRace` akzeptiert passende Augen ebenfalls als gültig für die
  UBE-Rasse. Ein Vampirwechsel tauscht sie dann nicht aus.

### 3. Mesh-Tausch per Hook

- Wenn die Engine das Mesh eines passenden Augen-Kopfteils für den Kopf des Spielers lädt,
  bekommt sie den Pfad des Ziel-Meshes. Die Texturen (Texture Set des Kopfteils) bleiben
  unverändert.
- Gespeichert wird weiter das Original-Kopfteil. Beim Ausschalten von UBE kommt das alte
  Mesh automatisch zurück.
- Abzudecken: Laden des Spielers, Vorschau in RaceMenu, Neuaufbau des Kopfes
  (`DoReset3D`, `RegenerateHead`).
- Die Prüfung "ist das der Spieler" muss an der Aufrufstelle möglich sein. Sonst zählt die
  Stelle als ungeeignet.
- Installation wie in Plan 2: Call-Site-Thunk mit E8-Prüfung (`Hook::WriteCallChecked`).
  Unbekannter Code: Hex-Dump ins Log, Hook nicht installiert.

### 4. Kalibrierung offline

- CLI-Kommando `ubeconv-cli eyes <target.nif> <nif>...`. Die Mesh-Liste einer Modliste
  stellt der Kalibrierschritt bereit.
- Wendet denselben UV-Vergleich (gemeinsamer Code mit dem Plugin) auf die Meshes an. Gibt je
  Mesh die beiden Anteile für mehrere Abstände aus und schreibt `eyes.csv`.
- Ergebnis und gewählte Werte kommen nach `docs/TESTING.md`.

## Fehlerfälle

- Kein sicherer Hook gefunden oder Installation fehlgeschlagen: Funktion aus. Passende
  Augen bleiben im UBE-Modus ausgeblendet, wie bisher. Log
  `Eyes: mesh hook not installed, foreign eyes stay hidden`.
- Ziel-Mesh fehlt oder ist unlesbar: Funktion aus, ein Log-Eintrag.
- Einzelnes Mesh unlesbar: gilt als unpassend, ein Log-Eintrag pro Mesh.

## Aufbau

- `plugin/Eyes.{h,cpp}`: Einstufung, Hook, Abfrage `bool Eyes::UbeCompatible(RE::BGSHeadPart*)`.
- `core/UVMatch.cpp` (Deklaration in `core/ubeconv.h`): UV-Vergleich ohne
  Engine-Abhängigkeit, in der Bibliothek `ubeconv` für Plugin, CLI und Tests. nanoflann
  liegt dort schon.
- `cli/eyes.cpp`: Kalibrierungskommando.
- Änderungen in `Logic`, `Records`, `BodySwap` wie oben.

## Tests

- Unit-Tests `UVMatch` mit synthetischen Punktwolken: identisch, leicht verschoben,
  Teilmenge, gespiegelt, leer.
- Unit-Test `HideInRaceMenu` mit `ubeCompatible`.
- Kalibrierlauf auf einer großen Liste.
- Prüfpunkte im Spiel in `docs/TESTING.md`: Augen-Mod im UBE-Modus wählen, Speichern und
  Laden, UBE aus und wieder an, Vampir, RaceMenu-Vorschau, Log-Zeilen.

## Recherche als erste Aufgabe

Aufrufstelle(n) für das Laden von Kopfteil-Meshes auf 1.6.1170 und 1.5.97 (Address
Library) finden und belegen: Funktion, Aufruf, Zugriff auf Kopfteil und Actor, alle drei
Fälle aus Abschnitt 3. Ergebnis in `docs/research/engine-notes.md`. Ohne Beleg wird die
Funktion nicht gebaut.

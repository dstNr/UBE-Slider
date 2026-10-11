# UBE-Comp F: Eigene Rassen (Custom Races)

Stand: 2026-10-11 · Status: freigegeben · Baut auf
[`2026-10-05-ube-comp-design.md`](2026-10-05-ube-comp-design.md) (Spec A) auf.

## Ziel

Bisher kennt UBE-Comp nur die acht Vanilla-Rassen und ihre Vampir-Varianten. Spielbare Rassen aus
Mods bekommen im UBE-Modus nichts, der Schalter bleibt wirkungslos. Rassen, die auf einer
Vanilla-Rasse aufbauen, sollen künftig dieselbe UBE-Rasse bekommen wie diese, ohne Konfiguration
und in jeder Modliste.

## Umfang Phase 1

- Zuordnung einer Rasse zu einer UBE-Rasse aus `UBE_AllRace.esp`: automatisch über `MorphRace`,
  überschreibbar per ini.
- Alles andere bleibt wie bei den Vanilla-Rassen: UBE-Skin, UBE-Kopf und -Kopfteile, Tints,
  Gesichtstextur, Augen, Figur, Head Fit, Rüstungswahl.
- Keine Mod-Namen, Listen oder Pfade im Code oder in den Dokumenten.

Nicht in Phase 1: die eigenen Haut- und Gesichtstexturen der Rasse. Sie sind für 3BA- bzw.
Vanilla-UVs gemacht und passen nicht auf UBE. Im UBE-Modus trägt die Rasse UBE-Texturen, der
Hautton kommt über die Tints. Eine Übertragung der Texturen auf UBE-UVs ist ein eigenes, späteres
Feature.

## Befunde

- Alles im Plugin hängt an einer Zuordnung `Records::UbeFor(race)` (`g_map`, gebaut in
  `Records::Init`). `Logic::UbeRaceEditorId` füllt sie heute nur über den Namen:
  `<Name>Race` und `<Name>RaceVampire` werden zu `00UBE_<EditorID>`.
- Typische Rassen-Mods setzen `MorphRace` auf eine Vanilla-Rasse, meist Nord. `MorphRace` heißt:
  Die FaceGen-Morphs der Rasse kommen von dieser Rasse, der Kopf ist dazu kompatibel. Genau das
  braucht Head Fit.
- In einer Testmodliste (2026-10-11) haben drei von vier spielbaren eigenen Rassen
  `MorphRace = NordRace`. Die vierte (Spinnenkörper) hat `MorphRace = DefaultRace` und fällt so
  von selbst heraus.
- Eine der Testrassen: Kopf-Mesh mit eigener Textur, aber Vanilla-Geometrie (gleiche `.tri`,
  Partitionen und Knochen). Körper ist ein 3BA-Body. Ihre Vampir-Variante hat ebenfalls
  `MorphRace = NordRace`.
- In derselben Modliste haben rund 60 reine NPC-Rassen (Dremora, Puppen, Doppelgänger, Varianten
  aus Quest-Mods) ebenfalls eine Vanilla-`MorphRace`. Sie automatisch zuzuordnen brächte nichts und
  kostete beim Start je ein Head-Fit-Paar; daher gilt Schritt 3 nur für Spieler-Rassen.
- Rassenteile wie Schwanz oder Klauen sind Rüstungen, deren Addons meist `DefaultRace` und die
  `MorphRace` mit aufführen. Sie laufen wie jede Fremdrüstung durch `ArmorSelect`.

## Zuordnung

Für jede Rasse, die nicht aus `UBE_AllRace.esp` stammt, in dieser Reihenfolge:

1. **ini:** `[Races] <EditorID> = <UBE-EditorID>` erzwingt das Ziel, `= none` schließt die
   Rasse aus. Ein Ziel, das keine Rasse aus `UBE_AllRace.esp` ist, wird mit Warnung ignoriert;
   dann gelten die Schritte 2 und 3.
2. **Vanilla-Regel** wie bisher (`Logic::UbeRaceEditorId`).
3. **MorphRace:** Nur für Rassen, die der Spieler haben kann: spielbar, oder die Vampir-Variante
   einer spielbaren Rasse (EditorID `<spielbare EditorID>Vampire`). Ergibt die Vanilla-Regel für
   die EditorID der `MorphRace` ein Ziel, gilt dieses. Endet die EditorID der Rasse auf `Vampire` (ohne Rücksicht auf Groß-/Kleinschreibung)
   und das Ziel nicht, wird zuerst `<Ziel>Vampire` versucht, dann das Ziel selbst.

EditorIDs werden ohne Rücksicht auf Groß-/Kleinschreibung verglichen. Die Regel ist eine reine
Funktion in `Logic` und liefert die Kandidaten in Reihenfolge; `Records::Init` nimmt den ersten,
den es als Rasse gibt. Das Log nennt die Zahl der Vanilla-Zuordnungen und jede weitere Rasse mit
ihrem Ziel und der Quelle (ini oder MorphRace).

## Folgen im Plugin

Keine Änderung nötig, nur Kommentare: `g_map` heißt dann "Rasse -> UBE", nicht mehr
"Vanilla -> UBE". `Records::PatchHeadParts` und `PatchSkinAddons` tragen die neuen Rassen in die
UBE-Listen ein. `HeadFit::Install` baut für jede Rasse aus ihrem Standardkopf ein Kopfpaar;
ein eigener Kopf bekommt ein eigenes Paar. `RaceEvents` (Vampir werden und heilen) und der
RaceMenu-Schalter (`IsSupported`) folgen der Zuordnung von selbst.

## Grenzen (README, TESTING.md)

- Haut und Gesicht werden UBE-Texturen; der eigene Look der Rasse fehlt in Phase 1.
- Rassenteile (Schwanz, Klauen) werden wie jede Fremdrüstung behandelt und bei Bedarf umgerechnet.
- Tintmasken der Rasse ohne UBE-Gegenstück fallen weg, wie bei den Vanilla-Rassen.
- Rassen ohne passende `MorphRace` brauchen einen ini-Eintrag. Ob ihr Kopf zum UBE-Kopf passt,
  prüft Head Fit wie bisher beim Laden.

## Tests

- `test_logic.cpp`: ini-Vorrang, `none`, NPC-Rasse nur per ini, ungültiges ini-Ziel fällt auf die Regeln zurück,
  Vanilla-Regel, MorphRace, Vampir-Bevorzugung mit Rückfall, Groß-/Kleinschreibung, Rasse ohne
  passende MorphRace.
- Im Spiel (TESTING.md): eigene Rasse mit UBE an und aus, Vampir werden und heilen, Head Fit,
  Figur, Rassenteile, ini-Ausschluss.

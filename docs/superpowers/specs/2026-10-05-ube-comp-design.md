# UBE-Comp: UBE als Body-Option statt eigener Rasse

Stand: 2026-10-05 · Status: Entwurf zur Freigabe

## Ziel

UBE 2.0 (Nexus 92989) bringt heute eigene Rassen (`00UBE_NordRace` usw.) mit. Dadurch
braucht jede Rüstung ein eigenes ArmorAddon für diese Rassen (xEdit-Patch über die ganze
Load Order), und Dialoge, Vampirismus und Rassen-Conditions müssen über
`RaceCompatibility.esm` nachgezogen werden.

UBE-Comp macht UBE zu einer **Body-Option der Vanilla-Rasse**: Ein Toggle in RaceMenu tauscht
Körper, Kopf, Gesichts-Slider und Tints. Die Rasse des Spielers bleibt `NordRace`.
Rüstungen werden zur Laufzeit auf UBE-Meshes umgeleitet, ohne ESP-Patch.

## Umfang v1

- Nur der Spieler.
- Umschalten setzt das Gesicht zurück (frisches Gesicht des neuen Kopfes). Zwei Gesichter
  werden nicht gespeichert.
- Tints werden vollständig getauscht (UBE-Masken mit den normalen RaceMenu-Reglern).

Nicht in v1: NPCs, zwei Gesichter merken. Der Auto-Konverter für Rüstungen ist Teilprojekt
**B** mit eigener Spec (`2026-10-06-ube-comp-autoconvert-design.md`); er hängt sich an
Stufe 4 von ArmorSelect und schreibt nach `meshes\!UBEGen\<Pfad>`.

## Befunde aus UBE 2.0 (U 0.7)

Geprüft in `UBE_AllRace.esp` und den mitgelieferten Configs:

| Punkt | Befund |
|---|---|
| Skeleton | `actors\Character\Character Assets Female\skeleton_female.nif` (Vanilla-Pfad) |
| Body | Skin-Armor `00UBE_SkinNaked` (`030144E7`), AAs `00UBE_NakedTorso` (Slots 32, 34, 35, 36, 38, 53), `00UBE_NakedHands` (33), `00UBE_NakedFeet` (37); Meshes unter `!UBE\Body\`, `!UBE\Hands\`, `!UBE\Feet\` |
| Rassen | 16 Records: 8 Rassen plus je eine Vampir-Variante, EDID-Muster `00UBE_<Name>Race[Vampire]`; keine Khajiit/Argonier |
| Headparts | 455 HDPT, gültige Rassen über 32 FLST |
| Gesichts-Slider | RaceMenu `facegenmorphs\UBE_AllRace.esp\races.ini` ordnet nur die UBE-Rassen `sliders\JohnWick.ini` zu |
| Tints | Race-Record verweist auf `!COR\TintMasks\…` und `!COR\Warpaints\…`; Hautton nutzt die Vanilla-`SkinTone.dds` |
| Master | `Skyrim.esm`, `Dawnguard.esm`, `RaceCompatibility.esm`; 71 DIAL, 189 INFO für Rassen-Kompatibilität |
| Scripts | `UBE_<Rasse>RaceController`-Quests, Funktion unbekannt (Prüfpunkt P5) |

## Komponenten

### `UBEComp.esp` (ESL-Flag)

Nur eine Quest mit dem RaceMenu-Script. Alle Record-Änderungen passieren zur Laufzeit im
Plugin, damit keine Konflikte mit `UBE_headparts_patch.esp` und ähnlichen Patches entstehen.

### `UBEComp.dll` (SKSE, CommonLibSSE-NG, SE und AE aus einem Build)

| Modul | Aufgabe |
|---|---|
| RaceMap | Nach dem Laden der Daten: ordnet jeder Vanilla-Rasse ihre UBE-Rasse nach EDID zu (`NordRace` → `00UBE_NordRace`, `NordRaceVampire` → `00UBE_NordRaceVampire`). Keine Config. Rassen ohne Gegenstück gelten als nicht unterstützt. |
| RecordPatch | Nach dem Laden der Daten: trägt die unterstützten Vanilla-Rassen in die Headpart-FLSTs von UBE und in die Skin-AAs von UBE ein (im Speicher). |
| State | Flag „Spieler ist UBE“ im SKSE-Co-Save, mit Versionsfeld. |
| BodySwap | Setzt bzw. entfernt den Skin an der Spieler-Basis, tauscht Headparts, setzt Gesichts-Morphs zurück, baut das 3D neu auf. |
| ArmorSelect | Hook in die AA-Auswahl und das Laden der AA-Meshes (siehe unten). |
| TintSwap | Tauscht die Tint-Liste der Spieler-Rasse während RaceMenu offen ist und baut die Tint-Layer beim Umschalten neu auf. |
| Papyrus-API | `UBEComp.SetUBE(bool)`, `UBEComp.IsUBE()`, `UBEComp.IsSupported()` |

### RaceMenu-Script

Erweitert `RaceMenuBase` und fügt in der Kategorie Body den Slider „UBE Body“ (0/1) hinzu.
Bei einer Änderung ruft es `SetUBE` auf. Der Slider erscheint nur, wenn `IsSupported()` wahr ist.

### `races.ini` für die Gesichts-Slider

Ordnet die unterstützten Vanilla-Rassen den UBE-Gesichts-Slidern zu. Im Vanilla-Modus sind
die Slider sichtbar, bewirken aber nichts (die Morphs hängen am UBE-Kopf).

### Abhängigkeiten

UBE 2.0 (inklusive der mitgelieferten `skee64.dll`), RaceMenu, SKSE, Address Library.
UBE-Comp liefert keine UBE-Assets aus.

## Ablauf

### Umschalten (Slider 0 → 1)

1. `SetUBE(true)`: Bei nicht unterstützter Rasse passiert nichts.
2. State: Das Flag wird gesetzt.
3. BodySwap: Skin der Spieler-Basis = `00UBE_SkinNaked`. Alle Headparts werden durch die
   Standard-Headparts der zugeordneten UBE-Rasse für das Geschlecht des Spielers ersetzt.
   Die Gesichts-Morphs werden zurückgesetzt.
4. TintSwap: Die Tint-Layer werden aus der UBE-Liste neu aufgebaut. Der Hautton wird übernommen.
5. Das 3D wird neu aufgebaut, die Rüstungen laden über ArmorSelect.
6. RaceMenu liest Headparts und Tints neu ein (Prüfpunkt P3).

Slider 1 → 0 läuft symmetrisch: Skin entfernen (also Rassen-Standard), Vanilla-Headparts,
Vanilla-Tints.

### Spielstand laden

Das Co-Save wird vor dem 3D des Spielers gelesen; ArmorSelect kennt den Modus ab dem ersten
Mesh. Headparts und Tint-Layer stehen im Spielstand. Den Skin setzt das Plugin nach dem Laden
erneut (idempotent).

### Rassenwechsel im Spiel

Erkannt über das Engine-Event nach jedem Rassenwechsel.

| Fall | Verhalten |
|---|---|
| Unterstützte Rasse, z. B. Vampir | Headparts, die nicht zu UBE passen, werden durch die UBE-Variante der neuen zugeordneten Rasse ersetzt. |
| Nicht unterstützte Rasse im Spiel (Werwolf, Vampirfürst) | Der Skin der Basis wird entfernt, sonst trägt die Bestie den UBE-Körper. Das Flag bleibt bestehen. Bei Rückkehr in eine unterstützte Rasse wird der Skin wieder gesetzt. |
| Wechsel in RaceMenu auf eine nicht unterstützte Rasse | Das Flag wird auf `false` gesetzt. |

### Deinstallation

Vorher den Slider auf 0 stellen, sonst bleiben UBE-Skin und UBE-Headparts im Spielstand.
Das steht in der Doku.

## ArmorSelect

Gilt nur für den Spieler-Actor im UBE-Modus. Alle anderen Actors laufen durch den
Original-Code. Gilt für alle Rüstungen inklusive Helme und Schmuck.

1. **AA der UBE-Rasse:** Bei der AA-Auswahl wird die zugeordnete UBE-Rasse eingesetzt.
   Rüstungen mit UBE-AA (aus Conversion-ESPs oder dem UBE-xEdit-Patcher) verhalten sich wie heute.
2. **Pfad-Weiche, Handarbeit:** Landet die Auswahl beim normalen AA, wird für dessen Mesh-Pfad
   `X` geprüft, ob `meshes\!UBE\X` existiert (lose Datei oder BSA); falls ja, wird diese Datei
   geladen. Gilt für Third- und First-Person-Meshes. Das Ergebnis wird pro normalisiertem Pfad
   (Kleinschreibung, `\`, ohne führendes `meshes\`) gecacht. Pfade, die schon mit `!UBE\` oder
   `!UBEGen\` beginnen, werden nicht umgeleitet.
3. **Pfad-Weiche, erzeugt:** Sonst wird `meshes\!UBEGen\X` geprüft (Ausgabe von B). Der eigene
   Ordner sorgt dafür, dass eine später installierte Handarbeit unter `!UBE\` immer gewinnt, auch
   wenn MO2 die erzeugten Dateien im hoch priorisierten Overwrite-Ordner ablegt.
4. **Original-Mesh:** Die Rüstung ist sichtbar, passt aber nicht. Jede solche Rüstung wird einmal in
   `UBEComp_Unconverted.txt` geschrieben (Plugin, FormID, Name, Mesh-Pfad), und B bekommt einen
   Konvertierungs-Auftrag.

Nebeneffekt: Das bekannte UBE-Problem „unsichtbarer Körper bei neuem Spiel“ (Gefängniskleidung
ohne UBE-Conversion) tritt nicht auf, weil Stufe 4 immer ein Mesh liefert.

**Slot 53 (Prüfpunkt P1):** Falls ein Slot-32-Teil den UBE-Torso (Slots 32 + 53) nicht
ausblendet, behandelt ArmorSelect im UBE-Modus jede Rüstung mit Slot 32 so, als belege sie
auch Slot 53. Das passiert im Speicher und nur für den Spieler.

## TintSwap

Die Tint-Liste der Rasse wird nur in RaceMenu und beim Neuaufbau der Spieler-Layer gelesen.
NPCs nutzen vorgebackene FaceGen-Tints.

1. RaceMenu öffnet sich im UBE-Modus: Die Tint-Liste der Vanilla-Rasse wird gegen die Liste der
   zugeordneten UBE-Rasse getauscht. Das Spiel ist pausiert.
2. RaceMenu schließt sich: Die Original-Liste wird zurückgesetzt, garantiert auch bei Abbruch,
   und nie doppelt getauscht.
3. Beim Umschalten des Toggles werden die Tint-Layer des Spielers aus der neuen Liste aufgebaut.
   Der Hautton wird übernommen, alle anderen Layer starten leer.

Fehlt die UBE-Rasse, wird nicht getauscht und ein Log-Eintrag geschrieben.

**Prüfpunkt P2:** Speichert ein Tint-Layer im Spielstand seine Textur direkt, oder wird sie
beim Laden über den Index der Rassen-Liste aufgelöst? Im zweiten Fall tauscht das Plugin die
Liste zusätzlich kurz während des Ladens, bevor die Gesichts-Textur erzeugt wird.

## Fehlerbehandlung

| Situation | Reaktion |
|---|---|
| `UBE_AllRace.esp`, `00UBE_SkinNaked` oder alle UBE-Rassen fehlen | Plugin schaltet sich ab: keine Hooks, Slider ausgeblendet, Log-Eintrag und eine einmalige Meldung im Spiel. |
| Hook lässt sich nicht installieren | Betroffene Funktion wird deaktiviert, mit Log-Eintrag. Ohne ArmorSelect bleibt der Toggle gesperrt. |
| UBE-Headpart für Rasse oder Geschlecht fehlt | Dieser Headpart wird übersprungen, der Rest wird getauscht, mit Log-Eintrag. |
| Co-Save mit unbekannter Version | Unbekannte Daten werden ignoriert, Standard ist „aus“. |

Logs: `UBEComp.log` und `UBEComp_Unconverted.txt` im SKSE-Log-Ordner.

## Tests

**Automatisch (ohne Spiel):** ein Test-Programm mit Asserts, ohne Framework, für
- EDID-Zuordnung (inklusive Vampir-Varianten, nicht unterstützte Rassen),
- Pfad-Weiche (Normalisierung, Groß-/Kleinschreibung, kein doppeltes `!UBE\`, First-Person-Pfade),
- Slot-53-Regel.

**Manuell im Spiel** (Checkliste in der Doku):
1. Umschalten an/aus in RaceMenu: Körper, Kopf, Gesichts-Slider, Tints
2. Speichern und Laden in beiden Modi (P2)
3. Rüstung auf jeder Stufe: Conversion-ESP, nur `!UBE`-NIF, ohne Conversion (Eintrag in der Liste)
4. Slot 53 mit Brustpanzer und freizügigem Outfit (P1)
5. Vampir werden und heilen, Werwolf hin und zurück
6. Wechsel in RaceMenu zu Khajiit (Flag geht auf aus)
7. Start ohne UBE (sauberes Abschalten)

## Prüfpunkte für den Bau

| # | Frage | Wird geklärt durch |
|---|---|---|
| P1 | Blendet ein Slot-32-Teil den UBE-Torso aus, oder braucht es Slot 53? | erster Test im Spiel |
| P2 | Wie lösen gespeicherte Tint-Layer ihre Textur beim Laden auf? | Spielstand mit Warpaint |
| P3 | Reicht ein Refresh-Aufruf, damit RaceMenu Headparts und Tints neu liest? | RaceMenu-Quellcode, Test |
| P4 | Löst RaceMenu in `races.ini` einen Pfad über einen anderen Plugin-Ordner hinweg auf? | Test; sonst die Slider-Datei mitliefern |
| P5 | Was tun die `UBE_*RaceController`-Quests? | Decompile der `.pex`-Dateien |
| P6 | Exakte Hook-Punkte für AA-Auswahl, Mesh-Laden und Tint-Erzeugung | Recherche in CommonLibSSE-NG und existierenden Plugins |
| P7 | Verträgt sich der Skin-Tausch mit „Racial Skin Variance – SPID“ (laut UBE-Seite inkompatibel, außer Option „Player Vanilla“)? | Test mit installiertem Mod |

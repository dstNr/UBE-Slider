# UBE-Comp B: Rüstungen automatisch nach UBE konvertieren

Stand: 2026-10-06 · Status: Entwurf zur Freigabe · Baut auf
[`2026-10-05-ube-comp-design.md`](2026-10-05-ube-comp-design.md) (Spec A) auf.

## Ziel

Für Rüstungen ohne UBE-Conversion erzeugt das SKSE-Plugin die Conversion selbst: im Spiel,
im Hintergrund, beim ersten Anlegen. Der Nutzer braucht weder Outfit Studio noch BodySlide.
Das Ergebnis ist eine NIF in UBE-Grundform plus `.tri`-Morphs. Die Rüstung folgt damit dem
RaceMenu- bzw. OBody-Preset des Spielers.

## Umfang v1

- Quell-Body: nur die CBBE-Familie (CBBE, CBBE 3BA), über die Referenz `3BA to UBE 2.0`.
- Eingabe: BodySlide-Projekte (`.osp`) **und** statische NIFs ohne Projekt.
- Zeitpunkt: nur bei Bedarf, beim ersten Anlegen im UBE-Modus (Stufe 4 von ArmorSelect).
- Lizenz des Projekts: GPL-3 (wegen nifly).
- Gilt für jedes ARMO-Mesh mit 3BA-Beleg, egal ob Rüstung, Kleidung oder Körperschmuck
  (Piercings, Ketten, Strumpfbänder).

Nicht abgedeckt, weil es keine 3BA-Meshes an ARMO-Records sind:
- RaceMenu-Overlays und Tattoos: Texturen auf der UV, das ist das Texturthema.
- SMP-Kollisionskörper: UBE bringt eigene mit.

Nicht in v1:
- Vorab-Konvertierung aller Rüstungen
- weitere Quell-Bodies (UNP, BHUNP, TBD; Referenzen dafür liegen bei UBE bei)
- Referenz-Auswahl für Röcke (`3BA Lower Curtain to UBE`)
- Übertragung von Bone-Gewichten
- Zurückrechnen eines Nutzer-Presets
- Kopf-Teile (abhängig von der Messung, siehe unten)

## Befunde

**Zusatzdownload „Conversion references“ (UBE, Misc):**
- Enthält `RefTemplates\UBE 2.0 TBD and 3BA conversion sliders\3BA to UBE 2.0.osp`: eine Shape
  `3BA to UBE` mit genau einem Slider `3ba` (Daten in `ShapeData\3BA to UBE 2.0\3BA to UBE 2.0.osd`).
- Außerdem Referenzen für TBD, BHUNP, Lower Curtain, Heels und Nippel.
- Eine Kopf-Referenz gibt es nicht.

**Hauptarchiv UBE:** Das BodySlide-Projekt `UBE SE 2.0 Release Body` (plus Hands, Feet) enthält
die Grundform und rund 200 Body-Slider.

**Paar Sav'Har Life Hunter (3BA, Nexus 125491) ↔ ZEN UBE (Nexus 126098):** 15 Teile,
darunter Helm, Maske und Kapuze. Die UBE-Projekte:
- enthalten den echten UBE-Body als `BaseShape` (DataFolder `UBE SE 2.0 Release Body`) statt
  eines umgeformten 3BA-Bodys,
- haben 219 Slider,
- schreiben nach `meshes\!UBE\armor\Sav'Har Life Hunter\…`.

Das Paar ist die Grundlage der Qualitätsmessung.

## Komponenten

### `ubeconv` (Bibliothek, C++, nifly, keine Spielabhängigkeit)

| Teil | Aufgabe |
|---|---|
| ShapeRef | Lädt `3BA to UBE 2.0` (Grund-Shape + Slider `3ba`), baut einen Suchindex über die 3BA-Positionen. |
| BodySliders | Lädt `UBE SE 2.0 Release Body`/`Hands`/`Feet` (Grundform + Slider), baut einen Suchindex über die UBE-Positionen. |
| BodyDetect | Erkennt 3BA-Körper-Shapes (Torso, Hände, Füße) in einer NIF. |
| Convert | Quell-NIF + Projektdaten rein, UBE-NIF + `.tri` raus. |
| TriWriter | Schreibt `.tri` im Format, das BodySlide für RaceMenu-Morphs erzeugt. |

Suchindex: nanoflann (Header-only).

### Im SKSE-Plugin (Erweiterung von Spec A)

| Teil | Aufgabe |
|---|---|
| ProjectIndex | Liest beim ersten Bedarf alle `CalienteTools\BodySlide\SliderSets\*.osp` und ordnet jedem Ausgabepfad (OutputPath + OutputFile) sein Projekt zu. |
| ConvertQueue | Ein Worker-Thread mit niedriger Priorität. Aufträge sind pro Quellpfad eindeutig. |
| Manifest | Liest und schreibt `meshes\!UBEGen\UBEComp.manifest`. |
| Anbindung | ArmorSelect Stufe 4 stellt einen Auftrag ein. Ist er fertig, wird der Pfad-Cache für `!UBEGen\X` auf „existiert“ gesetzt und das 3D der Rüstung im Haupt-Thread (SKSE-Task) neu aufgebaut. |

### `ubeconv-cli` (Entwickler-Werkzeug, kein Nutzer-Tool)

Konvertiert einzelne Dateien und misst Abstände gegen ein handgemachtes Paar.

### Laufzeit-Voraussetzungen

Aus den Installationen des Nutzers, nicht von uns ausgeliefert:
- UBE 2.0 (BodySlide-Projekt des Bodys)
- UBE „Conversion references“

## Ablauf pro Rüstung (Mesh-Pfad `X`)

1. **Quelle bestimmen:**
   - Gibt es ein Projekt mit Ausgabe `X`, ist die Quelle die NIF aus dessen ShapeData (Grundform).
   - Sonst ist es die Spiel-NIF `X`, als 3BA-Grundform angenommen und so im Log vermerkt.
2. **Quell-Body prüfen.** Konvertiert wird nur mit Beleg für die CBBE-Familie:
   - Das Projekt nutzt CBBE- bzw. 3BA-Slider, oder
   - die NIF enthält eine 3BA-Body-Shape.
   - Ohne Beleg bleibt das Original, mit Log-Eintrag „Body unbekannt“.
3. **Kopf-Teile** (Slots Haar, Kopf, Diadem) werden übersprungen und protokolliert, bis die
   Messung entschieden hat.
4. **Konvertieren** (siehe Rechnung) und als temporäre Datei schreiben, dann umbenennen nach
   `meshes\!UBEGen\X` bzw. `X_0`/`X_1`, mit `.tri`.
5. **Manifest-Eintrag** schreiben, ArmorSelect benachrichtigen.

## Rechnung

Alle Positionen werden im gemeinsamen Skelett-Raum verglichen (Shape- und
Skin-Transformationen verrechnet, wie in Outfit Studio). 3BA und UBE nutzen dasselbe Skeleton.

1. **Umformen (Rüstungs-Shapes):**
   - Für jeden Vertex `v` die 8 nächsten Vertices der Referenz suchen.
   - Deren `3ba`-Verschiebung nach inversem Abstand gewichtet mitteln. Das ist die Verschiebung von `v`.
   - Ohne Suchradius, damit weit entfernte Teile (Umhang, Waffenhalter) der nächsten
     Körperstelle folgen.
2. **Morphs übertragen:**
   - Für jeden umgeformten Vertex einmal die 8 nächsten Vertices des UBE-Bodys suchen.
   - Mit denselben Gewichten alle Slider-Deltas mitteln. Nur Werte ungleich null werden gespeichert.
3. **Körper-Shapes ersetzen:**
   - **Erkennen** am Diffuse-Texturpfad: `actors\character\female\femalebody` ergibt Torso oder Füße
     (unterschieden über die Höhe des Shape-Schwerpunkts), `femalehands` ergibt Hände.
     Die Vertex-Anzahl taugt nicht, weil eingebaute Bodies oft zugeschnitten sind (z. B.
     `3BA Partitions Cut n Ready with 3p - Cuirass`). Separate Genital-Shapes mit Body-Textur
     zählen zum Torso.
   - Die erkannten 3BA-Shapes werden entfernt.
   - Dafür kommen die UBE-Shapes (Body, Hands, Feet) hinein, mit UBE-Texturen und den Morphs aus
     dem UBE-Projekt.
   - **Zuschnitt übernehmen:** Von der UBE-Shape bleiben nur Dreiecke, deren Vertices alle höchstens
     `cutDistance` (Startwert 1,0 Einheiten, per Messung justierbar) vom umgeformten 3BA-Body
     entfernt sind. Was der Autor am 3BA-Body weggeschnitten hat, fehlt so auch am UBE-Body.
   - So schließen Rüstung und UBE-Skin aus Spec A ohne Naht an und tragen dieselbe Textur.
4. **Aufräumen:**
   - Normalen und Tangenten der umgeformten Shapes neu berechnen.
   - Bone-Gewichte bleiben unverändert.
   - `BODYTRI`-Verweis auf die `.tri` einfügen.

**Gewichtsvarianten `_0`/`_1`:**
- Annahme für v1: Der Nutzer hat den UBE-Body mit „Zeroed Sliders“ plus Morphs gebaut
  (RaceMenu-/OBody-Standard).
- Dann sind `_0` und `_1` in UBE-Grundform gleich und entstehen aus einer Rechnung.
- **Absicherung:** Beim ersten Bedarf wird der gebaute Body des Nutzers
  (`!UBE\Body\femalebody_tangent_0/1.nif`) mit der UBE-Grundform verglichen. Bei Abweichung gibt
  es eine Warnung im Log und einmal im Spiel: Body mit Zeroed Sliders + Morphs bauen.

## Cache

- Ausgabe unter `meshes\!UBEGen\…`, getrennt von Handarbeit unter `meshes\!UBE\…` (siehe
  ArmorSelect-Stufen in Spec A).
- **Manifest** `meshes\!UBEGen\UBEComp.manifest`, eine Zeile pro Ausgabe:
  - Ausgabepfad, Quellpfad
  - Fingerabdruck der Quelle (Größe + Änderungszeit)
  - Konverter-Version
  - Status `ok` oder `failed`
- **Neu erzeugt** wird, wenn sich der Fingerabdruck oder die Konverter-Version ändert.
  `failed` wird erst nach einer Änderung der Quelle erneut versucht.
- **Cache löschen** heißt: Ordner `meshes\!UBEGen` löschen (MO2: im Overwrite-Ordner).

## Fehlerbehandlung

| Situation | Reaktion |
|---|---|
| Referenz oder UBE-Body-Projekt fehlt | B ist aus, Stufe 4 zeigt nur das Original. Log-Eintrag und einmalige Meldung im Spiel mit Hinweis auf den fehlenden Download. |
| NIF nicht lesbar (LE-Format, beschädigt) | Übersprungen, `failed` im Manifest, mit Log-Eintrag. |
| Fehler während der Konvertierung | Der Worker fängt alle Ausnahmen ab, das Spiel stürzt nie wegen B ab. `failed`, mit Log-Eintrag. |
| Spiel endet während des Schreibens | Wird erst in eine temporäre Datei geschrieben und dann umbenannt, halbe Dateien entstehen nie. |
| Schreiben scheitert | Original bleibt, mit Log-Eintrag. |
| Gebauter UBE-Body weicht von der Grundform ab | Warnung (siehe Gewichtsvarianten), die Konvertierung läuft trotzdem. |

## Tests

**Automatisch (Asserts, ohne Framework):**
- Gewichtetes Mitteln: Ein Vertex genau auf einem Referenz-Vertex bekommt exakt dessen Verschiebung.
- `.tri` schreiben und einlesen ergibt dasselbe.
- Manifest: Eine geänderte Quelle oder eine neue Konverter-Version löst eine Neu-Erzeugung aus,
  `failed` ohne Änderung nicht.
- BodyDetect an einer Test-NIF.

**Qualitätsmessung (`ubeconv-cli`, Zen-Paar):**
- Pro Shape der mittlere und maximale Abstand der automatischen Conversion zu Zens Handarbeit.
- **Kontrolle:** derselbe Abstand für die unkonvertierte 3BA-Version. Die Konvertierung gilt nur
  als wirksam, wenn sie deutlich darunter liegt.
- Die ersten Zahlen werden als Basislinie in `docs/` festgehalten.
- Kopf-Teile (Helm, Maske, Kapuze): 3BA gegen UBE direkt gemessen. Bei vernachlässigbarem
  Abstand bleiben Kopf-Teile dauerhaft bei Stufe 4 ohne Auftrag (das Original passt). Sonst bekommen
  sie eine eigene Referenz.

**Manuell im Spiel:**
1. Unkonvertierte 3BA-Rüstung im UBE-Modus anlegen: erst das Original, nach wenigen Sekunden die UBE-Form.
2. Die Rüstung folgt dem OBody- bzw. RaceMenu-Preset.
3. Nach einem Neustart: sofort aus dem Cache.
4. Eine später installierte echte Conversion gewinnt gegen die erzeugte.
5. Freizügiges Outfit, Handschuhe und Stiefel: keine Naht, UBE-Textur.
6. Body mit Preset statt Zeroed gebaut: Die Warnung erscheint.

## Prüfpunkte für den Bau

| # | Frage | Wird geklärt durch |
|---|---|---|
| B1 | Formt der Slider `3ba` von 3BA nach UBE oder umgekehrt? | erster Lauf der CLI |
| B2 | Brauchen Kopf-Teile eine Konvertierung? | Messung am Zen-Paar |
| B3 | Reicht das Behalten der 3BA-Bone-Gewichte? | Messung und Test im Spiel (Bewegung, Physik) |
| B4 | Woran erkennt man 3BA-Projekte und -Body-Shapes verlässlich (Slider-Namen, Vertex-Anzahl)? | Stichprobe verbreiteter 3BA-Rüstungen |
| B5 | `BODYTRI`-Pfadkonvention von BodySlide/RaceMenu (das `.tri`-Format ist bestätigt, siehe unten) | BodySlide-Quellcode, Vergleich mit einer gebauten Rüstung |
| B6 | Sitzen Piercings (vor allem an den Nippeln) mit der Standard-Referenz genau genug, oder braucht es `UBE 2.0 Nipple Piercing ref`? | Test im Spiel mit einem 3BA-Piercing-Mod |
| B7 | Passt `cutDistance` für zugeschnittene Bodies? | Messung am Cuirass des Zen-Paars, Sichtprüfung |

**Bestätigte Formate** (an echten Dateien geprüft):
- `.osd`: `uint32` Magic `0x4F534400`, `uint32` Version 1, `uint32` Anzahl. Pro Eintrag:
  `uint8` Namenslänge, Name (Shape-Name + Slider-Name), `uint16` Anzahl,
  pro Diff `uint16` Index + 3 × `float`.
- `.tri` (BodySlide-Morphs): `PIRT`, `uint16` Shape-Anzahl. Pro Shape: `uint8` Länge + Name,
  `uint16` Morph-Anzahl. Pro Morph: `uint8` Länge + Name, `float` Multiplikator, `uint16` Anzahl,
  pro Vertex `uint16` Index + 3 × `int16` (Wert = int16 × Multiplikator). Am Ende `uint16` 0
  (UV-Morph-Anzahl).

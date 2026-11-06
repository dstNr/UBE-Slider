# Vorab-Umwandlung (prebuild): Design

Stand 2026-11-06. Ergänzt die In-Game-Umwandlung (AutoConvert), ersetzt sie nicht.

## Ziel

Rüstungen, die das Spiel schon einmal umgewandelt hat, werden außerhalb des Spiels neu gerechnet. Das geschieht wie ein
BodySlide-Build, gestartet als Programm in MO2. Im Spiel findet AutoConvert sie als aktuell vor. Es wandelt nur noch
Neues oder Geändertes selbst um.

Damit entfallen für diese Rüstungen die Nachteile der In-Game-Umwandlung:

- kurze Ruckler beim Neuaufbau der Träger;
- die Grenze von 64 Slots je Sitzung und „erst ab dem nächsten Start sichtbar“;
- die Abhängigkeit vom Main-Thread (Lauf 9: Eisa Blackthorn, Timeout während eines Ladebildschirms);
- Dateien in MO2s `overwrite`, die schwer zu pflegen und nicht inventarisierbar sind.

## Entscheidungen (mit dem Nutzer abgestimmt)

| Frage | Entscheidung |
|---|---|
| Umfang | Was die Spiel-Liste (`UBEComp.manifest`) schon kennt, dazu optional `--list <Datei>` oder `--only <Muster>` |
| Ziel | Ein eigener Mod-Ordner, z. B. `UBEComp - Umwandlungen`. Die Projektleitung nimmt ihn in die Modliste auf |
| Start | Programm-Eintrag in MO2, z. B. „UBEComp vorab umwandeln“, von der Projektleitung eingerichtet |
| Ansatz | Gemeinsamer Ablauf für Spiel und Vorab-Lauf, zwei getrennte Listen |

Nicht enthalten:

- Aufräumen alter Dateien in `overwrite`. Das ist ein eigener Schritt, nur nach dem Ja des Nutzers.
- Umwandlung aller Projekte. Eine spätere Option `--all`.

## Hintergrund aus dem Code

- `Logic::PickGenerated` wählt unter allen Dateien eines Namens die mit dem neuesten Zeitstempel. Unter MO2 sieht das
  Spiel die Ordner aller Mods zusammen. Eine neuere Vorab-Datei in einem eigenen Mod-Ordner setzt sich also von selbst
  durch, ohne Prioritäten.
- Die Liste `!UBEGen\UBEComp.manifest` gibt es dagegen nur einmal. Die Fassung in `overwrite` (dorthin schreibt das Spiel)
  verdeckt jede gleichnamige Datei in einem Mod-Ordner. Deshalb bekommt der Vorab-Lauf eine eigene Liste.
- Der Ablauf je Rüstung steht heute doppelt im Code:
  - `plugin/AutoConvert.cpp` `Process` rechnet beide Gewichtsvarianten, mit gebautem UBE-Torso, gebauten Rüstungsteilen
    und dem Material des Spiel-Meshes.
  - `cli/dryrun.cpp` `Run` rechnet nur `_1`, ohne gebauten Torso und ohne Teile-Filter.
  - Der Probelauf weicht also schon heute vom Spiel ab.

## Bausteine

### 1. Gemeinsamer Ablauf (`plugin/Pipeline.h/.cpp`, in Plugin und CLI gebaut wie `Logic`)

Eine Funktion, die für eine angeforderte Rüstung alles bis zur fertigen, veröffentlichten Umwandlung erledigt. Sie hängt
nicht vom Spiel ab. Dateizugriffe laufen über eine kleine Schnittstelle:

```cpp
struct PipelineEnv {
    // Wo eine Datei relativ zu Data liegt (Spiel: Data selbst; CLI: erste MO2-Wurzel, die sie hat), oder leer.
    std::function<std::filesystem::path(const std::filesystem::path& rel)> resolve;
    std::filesystem::path writeMeshes;   // wohin die Ausgaben geschrieben werden (…\meshes)
    const ubeconv::Assets* assets;
    const ProjectIndex* projects;        // Logic::ProjectKey -> Slider-Sets
};
struct PipelineResult {
    enum class Outcome { UpToDate, Converted, Failed, NotLoose, Unsupported, AlreadyUbe, Unknown3BA } outcome;
    Logic::ManifestEntry entry;          // ins Manifest zu schreiben (bei NotLoose, Unknown3BA: nicht schreiben)
    std::vector<std::string> files;      // veröffentlichte Meshes relativ zu meshes, Reihenfolge wie GeneratedOutputs
    std::string tri;
    ubeconv::ConvertReport report;
    std::string detail;                  // für Log und CSV
};
PipelineResult ConvertMesh(const PipelineEnv&, const std::string& normalizedMesh,
                           const std::vector<const Logic::ManifestEntry*>& known, bool convertUnknown, bool force);
```

- **Enthält:** Projekt wählen (`PickProject` mit den Shapes des Spiel-Meshes), die Regel „CBBE-Projekt, aber 3BA-Spiel-Mesh“,
  den Manifest-Eintrag (Quelle, Größe, Zeit, Material) und den Abgleich mit allen `known`-Einträgen. Dazu kommen
  „schon UBE“, die 3BA-Hinweise, die gebauten Rüstungsteile, die Umwandlung je Gewichtsvariante mit
  `BuiltTorso(variant)` sowie das Schreiben nach `.tmp` mit Umbenennen in Stempel-Namen. Alle Schritte laufen wie heute
  gegen Abstürze geschützt (`Guarded`).
- **Bleibt im Plugin:** Slots, `LoadOnMain`, `SetGenerated`/`MarkMissing`, `RemoveStale`, `ResetWearers`, Notify, die
  Warteschlange.
- **CLI `dryrun`:** nutzt `ConvertMesh` mit einem Schreibziel unter `--out` und rechnet dadurch auch beide Varianten
  mit dem gebauten Torso.

### 2. `ubeconv-cli prebuild`

```
ubeconv-cli prebuild --mo2 <Instanz> --profile <Profil> --data <Spiel\Data> --out <Mod-Ordner>
                     [--list <Datei>] [--only <Muster>] [--force]
```

1. **Sicht und Sperre:** Er bildet die Sicht des Spiels mit `Mo2Roots`: `overwrite`, die aktiven Mods, Data. Der
   Zielordner zählt dabei mit, damit seine eigenen früheren Ausgaben sichtbar sind. Läuft `SkyrimSE.exe`, bricht er mit
   Meldung ab.
2. **Vorbereitung:** Er lädt die Referenzen (`LoadAssets`) und indexiert die Slider-Sets, wie heute im Probelauf.
3. **Aufgaben:**
   - Alle Ausgaben der Spiel-Liste, also `UBEComp.manifest` aus der MO2-Sicht. Die angeforderte Mesh ist der
     Ausgabename ohne `!UBEGen\` (`Logic::GeneratedOutputs` rückwärts, Hilfsfunktion in `Logic`).
   - Dazu die Zeilen aus `--list` (je Zeile ein Mesh-Pfad wie im Spiel) und, falls angegeben, die Projekte, deren
     Schlüssel `--only` enthält.
   - Doppelte Einträge werden entfernt.
4. **Umwandlung:** Je Aufgabe ruft er `ConvertMesh` mit `known` auf. Das sind die Einträge aus beiden Listen.
   - Aktuelle Rüstungen überspringt er, außer mit `--force`.
   - Ergebnisse gehen nach `<out>\meshes\!UBEGen\…`.
   - Den Eintrag schreibt er sofort in `<out>\meshes\!UBEGen\UBEComp.prebuild.manifest`, über `.tmp` und Umbenennen.
     Ein abgebrochener Lauf macht so beim nächsten Mal weiter.
5. **Aufräumen:** Ältere Stempel-Dateien desselben Namens entfernt er nur im eigenen Zielordner (`RemoveStale`-Logik).
6. **Bericht:** `<out>\prebuild.csv` mit einer Zeile je Aufgabe (Ergebnis, Mod, Set, ms, Detail) und eine Zusammenfassung
   auf der Konsole.

### 3. Plugin

- `LoadManifest` liest zusätzlich `!UBEGen\UBEComp.prebuild.manifest`, nur lesend.
- `Process` gibt beide Einträge als `known` an `ConvertMesh`.
  - Eine Rüstung gilt als aktuell, wenn einer der Einträge zu Quelle, Material und Version passt und die Dateien da sind.
  - Geschrieben wird nur die eigene Liste. Die Vorab-Liste ändert das Spiel nie.
- `kConverterVersion` bleibt 19. An der Umwandlung selbst ändert sich nichts.

## Datenfluss

```
MO2-Sicht (overwrite, Mods, Data)
   │  UBEComp.manifest (Spiel)  +  --list / --only
   ▼
prebuild ── ConvertMesh ──► <out>\meshes\!UBEGen\…\x.<stempel>_0/_1.nif, .tri
   │                         <out>\meshes\!UBEGen\UBEComp.prebuild.manifest
   ▼                         <out>\prebuild.csv
Spielstart: ArmorSelect wählt je Name die neueste Datei (PickGenerated)
AutoConvert: Eintrag passt (eine der beiden Listen) → „up to date, skipped“
```

## Fehlerfälle

| Fall | Verhalten |
|---|---|
| Absturz oder Ausnahme in nifly bei einer Rüstung | `Guarded`. Eintrag `failed`, weiter mit der nächsten, Zeile im CSV |
| Quelle nur in einer BSA | `NotLoose`, kein Eintrag, Zeile im CSV |
| Unbekannter Körper ohne 3BA-Hinweis | wie im Spiel nach `bConvertUnknown` aus `UBEComp.ini` (MO2-Sicht), sonst `Unknown3BA` |
| Abbruch (Strg+C, Absturz) | Halbe Ausgaben bleiben als `.tmp` und werden beim nächsten Lauf gelöscht. Die Liste ist pro Rüstung gespeichert |
| Skyrim läuft | Abbruch vor dem ersten Schreiben |
| Ziel ist nicht in der Modliste | Warnung im Bericht: „Ausgaben unsichtbar, bis der Ordner aktiv ist“ |
| Gebauter UBE-Körper fehlt oder ist nicht Zeroed | dieselbe Prüfung wie im Spiel (`IsZeroedBuild`), als Warnung |

## Tests

- **Unit (Logic):**
  - Ableitung der angeforderten Mesh aus einem Manifest-Ausgabenamen und zurück.
  - Abgleich mit mehreren `known`-Einträgen: aktuell, wenn einer passt; nicht aktuell, wenn keiner passt; ein
    `failed`-Eintrag wird nur bei einer Änderung neu versucht.
- **Bestehende Tests** laufen unverändert weiter (`ctest`).
- **Offline:**
  - Gotha, Crude Steel und Iron Cuirass: `prebuild --only` gegen einen Plugin-gleichen Lauf (`dryrun --only` nach dem
    Umbau). Beide Varianten müssen gleiche Meshes ergeben, geprüft mit `ubeconv-cli compare`; nur die Stempel
    unterscheiden sich.
  - Ein zweiter `prebuild` meldet alles als `UpToDate`.
  - `--force` rechnet neu.
- **Im Spiel (Prüfpunkt für die Projektleitung):**
  - Nach einem Vorab-Lauf steht bei diesen Rüstungen „up to date (ok), skipped“ im Log, es gibt keine `converted`-Zeile
    und keinen Neuaufbau.
  - Die Meshes kommen aus dem neuen Mod-Ordner. Das zeigt die DIAG-Zeile mit dem Pfad und dem neuen Stempel.

## Rollen

- **UBEComp:**
  - Code, Tests und Doku.
  - Den Vorab-Lauf selbst startet der Nutzer über MO2 oder, nach seinem Ja, UBEComp. Er schreibt nur in den Zielordner.
- **Projektleitung:**
  - Den Zielordner in der Modliste anlegen und aktivieren.
  - Den MO2-Programm-Eintrag einrichten, mit den Argumenten oben.
  - Inventar und Protokoll führen.
- Das Löschen alter Dateien in `overwrite` ist ein eigener, späterer Schritt und braucht das Ja des Nutzers.

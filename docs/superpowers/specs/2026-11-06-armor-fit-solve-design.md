# Rüstungsanpassung durch Lösen (fit Solve): Design

Stand 2026-11-06. Ergänzt das heutige Verfahren (fit Fast), ersetzt es nicht. Setzt den Vorab-Bau
(`2026-11-06-prebuild-design.md`) voraus.

## Ziel

Im Vorab-Bau gibt es keine Zeitgrenze. Dort wird jede umgewandelte Rüstung genauer an den UBE-Körper angepasst als
heute. Zu beheben sind drei Probleme, die der Nutzer genannt hat:

- Haut sticht durch die Rüstung.
- Die Rüstung schwebt über dem Körper.
- An Wölbungen stimmt die Form nicht, etwa an Brust, Po und Schritt.

## Entscheidungen (mit dem Nutzer abgestimmt)

| Frage | Entscheidung |
|---|---|
| Ansatz | B: Optimierung über alle Formen einer Rüstung („ich will es wirklich sauber“) |
| Abstand zur Haut | gemischt nach Lage: innere Lagen eng mit Mindestabstand, äußere Lagen behalten ihre Originalhöhe |
| Ausnahmen | feste Körperzonen, nur am UBE-Körper festgelegt |
| Körper in der Rüstung | bleibt unverändert, angepasst wird nur die Rüstung (Regel des Nutzers) |
| Körpermorphs | Phase 2: je Slider neu lösen |

Nicht enthalten:

- Das Plugin im Spiel. Es behält fit Fast für Rüstungen, die nicht vorab gebaut sind.
- Eine Physiksimulation. Die Lösung ist statisch, mit der Ruhepose als Ausgangslage.
- Exakte Mischungen mehrerer Slider. Die Grenze dafür steht in Abschnitt 4.

## 1. Einordnung

- Neu ist die Wahl `enum class Fit { Fast, Solve }` in `Pipeline::Env`.
  - Das Plugin setzt Fast.
  - `prebuild` und `dryrun` setzen standardmäßig Fast (Entscheidung des Nutzers vom 2026-11-06). `--fit solve`
    stellt auf Solve um.
- `Pipeline::ConvertMesh` bleibt sonst gleich: Manifest, Stempel, Gewichte, Partitionen, Körperkopie mit Schnitten.
  Nur der Schritt, der die Rüstungspunkte vom 3BA- auf den UBE-Körper bringt, wird ausgetauscht.
  - Bei Fast sind das `ReshapeOffset` und `LiftOffBody`.
  - Bei Solve ist es der neue Löser.
- Der eingesetzte UBE-Körper wird nie verformt. Ebenso wenig die Körperkopie, die nur Schnitte bekommt.
- Neue Abhängigkeit ist Eigen 3 über vcpkg (nur Header). Gebraucht werden `SparseMatrix` und `SimplicialLDLT`.
  Eigen wird nur in `ubeconv` gelinkt. Das Plugin enthält den Löser mit, ruft ihn aber nicht auf.
- Das Manifest bekommt am Ende jeder Zeile eine Spalte `fit` (`fast` oder `solve`). Alte Zeilen ohne diese Spalte
  gelten als `fast`.
  - Ein Vorab-Lauf mit Solve behandelt eine Fast-Zeile als veraltet und baut sie neu.
  - Das Spiel nimmt beide Arten als aktuell an. Solve ist das bessere Ergebnis.
  - `kConverterVersion` bleibt 20, solange fit Fast nicht anders rechnet.

## 2. Der Löser je Rüstung

Neue Datei `core/Fit.cpp`, Schnittstelle in `core/ubeconv.h`:

```cpp
struct FitInput {
    std::vector<FitShape> shapes;       // Punkte, Dreiecke und Formname je Rüstungsform
    const SliderBody* ref3ba;           // 3BA-Referenzhaut (Ausgangslage der Rüstung)
    const SliderBody* refUbe;           // UBE-Haut mit derselben Topologie
    const ZoneSet* zones;               // Abschnitt 3, darf leer sein
};
struct FitReport { std::size_t inside, iterations; float meanHeightError, maxStretch, ms; };
std::vector<std::vector<Vector3>> SolveFit(const FitInput& in, FitReport& report);
```

Unbekannt sind die neuen Positionen aller Rüstungspunkte. Alle Formen einer Rüstung werden in einem gemeinsamen System
gelöst. Gelöst wird schrittweise, im Wechsel aus lokalen Drehungen und einem globalen Schritt. Die Matrix wird einmal
zerlegt und so lange wiederverwendet, bis sich die Menge der harten Bindungen ändert.

1. **Form erhalten (ARAP):**
   - Jede Kante behält Länge und örtliche Form, darf sich aber drehen.
   - Gewicht der Kanten: Kotangens, nach unten begrenzt, damit schlechte Dreiecke das System nicht kippen.
   - Starre Teile bleiben dadurch von selbst starr.
2. **Ziel auf der Haut:**
   - Jeder Punkt merkt sich das nächste Dreieck der 3BA-Referenzhaut, seine baryzentrischen Koordinaten und die Höhe
     entlang der interpolierten Normale.
   - Sein Ziel liegt über demselben Dreieck der UBE-Haut.
   - **Lagen:** Eine Form ist innen, wenn ihr mittlerer Hautabstand unter `kInnerLayer = 1.0` liegt.
     - Innere Formen bekommen die Zielhöhe `max(kSolveGap, 0)` mit `kSolveGap = 0.25`.
     - Äußere Formen behalten ihre Originalhöhe.
   - **Bindung:** Das Gewicht fällt mit der Höhe, voll bis 1,0 und null ab `kBindReach = 6.0`, mit glattem Übergang.
     Ferne Punkte wie Rocksaum oder Umhang trägt die Formerhaltung.
3. **Zonen:** siehe Abschnitt 3.
4. **Nicht in die Haut (harte Bedingung, aktive Menge):**
   - Nach jedem globalen Schritt wird jeder Punkt gegen die echte UBE-Haut geprüft.
   - Liegt ein Punkt einer inneren Form näher als `kSolveGap` an der Haut, oder liegt irgendein Punkt in ihr, bekommt
     er eine starke Bindung an seinen Fußpunkt plus `kSolveGap` entlang der Normale. Dann wird neu gelöst.
   - Das wiederholt sich, bis kein Punkt mehr steckt, höchstens `kMaxActive = 20` Runden. Der Bericht nennt den Rest.
   - **Lagenreihenfolge:** Ein Punkt einer äußeren Form darf nicht näher an der Haut liegen als der nächste Punkt der
     inneren Form darunter. Er wird genauso aktiv gebunden.
5. **Nähte:** Punkte verschiedener Formen, die in der Ausgangslage näher als 0,001 beieinanderliegen, werden über
   eine starke Kante zusammengehalten.

Abbruch: Die größte Punktbewegung eines Schritts liegt unter 0,001, oder es sind 50 Schritte erreicht.

Die Zahlen in diesem Abschnitt und in Abschnitt 3 sind Startwerte, außer `kSolveGap` = 0,25 (wie `kLiftGap`). Das
gilt für `kInnerLayer`, `kBindReach`, `kMaxActive`, die Schrittzahlen und die Glättung. Sie stehen als Konstanten in
`core/ubeconv.h` und werden am Referenzsatz eingestellt. Jede Änderung zeigt der Nutzer frei, mit Bildern.

Erwartete Laufzeit: Sekunden je Rüstung.

## 3. Feste Körperzonen

- **Was eine Zone ist:** eine weiche Vertex-Maske (0 bis 1) auf dem UBE-Referenzkörper. Die 3BA-Seite bleibt, wie
  ihr Autor sie gebaut hat.
- **Wo die Masken liegen:** `data/SKSE/Plugins/UBEComp/zones/<zone>.txt`, eine Zeile je Vertex mit
  `Index<TAB>Gewicht`. Sie werden mit dem Mod ausgeliefert und über `env.resolve` gefunden.
  - Eine Regeltabelle `zones.ini` im selben Ordner ordnet jeder Zone eine Regel zu.
  - Neue Zonen brauchen deshalb keine Codeänderung.
- **Zonen und Regeln zum Start:**

  | Zone | Regel |
  |---|---|
  | Brustfalte (zwischen den Brüsten) | überspannen |
  | Unterbrustfalte | überspannen |
  | Pofalte | überspannen |
  | Schritt/Vulva | glatt abdecken |
  | Brustwarzen | glatt abdecken |
  | Bauchnabel | glatt abdecken |

- **Wirkung:**
  - In einer Zone liegt das Ziel einer inneren Lage auf der geglätteten UBE-Haut plus `kSolveGap`. Die Höhe aus dem
    3BA-Original zählt dort nicht.
    - Grund: Wo der Autor die 3BA-Falte schon überspannt, wäre die gemessene Höhe tief in der Falte groß.
  - Geglättet wird mit Laplace-Glättung der UBE-Haut. „Überspannen“ glättet mit 40 Schritten, „glatt abdecken“ mit
    10 Schritten.
  - Die Bindung wird mit `1 − 0.8·Maske` schwächer. Äußere Lagen sind dort nur schwach gebunden, die Formerhaltung
    trägt sie glatt darüber.
  - Die harte Bedingung „nicht in die echte UBE-Haut“ gilt auch in Zonen.
- **Erstellen:**
  - Die Masken werden einmal aus der Geometrie des UBE-Körpers erzeugt: Lage zu den Knochen, Krümmung und Höhe.
  - Der Nutzer sieht sie als Blender-Bilder auf dem Körper und gibt sie frei. Erst dann werden sie committet.
  - Das Werkzeug dafür ist ein Skript in `tools/`, kein Teil der DLL.

## 4. Körpermorphs für Presets (Phase 2)

- **Heute:** Die Gotha-Hose hat 121 Morphs, der Körper 196. Jeder Rüstungspunkt übernimmt die Slider-Verschiebung der
  nächsten Haut.
- **Neu:** Für jeden Slider, den der Körper hat, wird die UBE-Haut mit diesem Slider auf 1 gebaut. Dann wird die
  Rüstung mit demselben Löser neu angepasst.
  - Startwert ist die Grundlösung, die Zerlegung wird wiederverwendet.
  - Der Morph der Rüstung ist „angepasst mit Slider“ minus „angepasst ohne Slider“. Er landet wie heute in der
    `.tri`.
  - Zonen, Lagen und die harte Bedingung gelten so auch je Slider.
- **Grenze:**
  - SKEE addiert die Morphs im Spiel linear und skaliert sie mit dem Slider-Wert.
  - Garantiert sauber ist nur jeder Slider einzeln bei 1. Mischungen und Werte über 1 sind eine Näherung.
- **Laufzeit:** grob 20–100 s je Rüstung.
  - Ein erster Vorab-Lauf über alle 176 Rüstungen dauert damit etwa 1 bis 5 Stunden. Danach wird nur Geändertes
    neu gebaut.
  - Die Option `--sliders used` beschränkt die Slider auf die, die die Presets der Liste benutzen.
- **Prüfung:** 2 bis 3 große Presets aus der Liste, gemessen mit `fitcheck --preset`.

## 5. Test und Messung

- **Unit-Tests** (`tests/test_fit.cpp`) mit kleinen künstlichen Netzen:
  - `SolveFit_KeepsEdgeLengthsOnASphere`: Ein Stoffstück auf einer Kugel behält seine Kantenlängen auf 2 % genau.
  - `SolveFit_NoPointInsideTheSkin`: Nach dem Lösen steckt kein Punkt in der Haut.
  - `SolveFit_KeepsLayerOrder`: Zwei Lagen tauschen nicht.
  - `SolveFit_BridgesAGrooveInAZone`: Eine Rille in einer Zone wird überspannt.
  - `SolveFit_SeamStaysClosed`: Eine Naht zwischen zwei Formen bleibt unter 0,001.
  - `Manifest_FitColumnDefaultsToFast`: Eine alte Manifestzeile ohne Spalte `fit` gilt als `fast`.
- **Messbefehl `ubeconv-cli fitcheck <mesh> [--preset <name>]`** misst:
  - Punkte in der Haut (Ziel 0, auch je Slider);
  - die mittlere Abweichung von der Zielhöhe;
  - die Kantenverzerrung (Mittel und Maximum);
  - die Zeit je Rüstung.
- **Referenzsatz,** alt (v20, Fast) gegen neu (Solve), mit Blender-Bildern von vorne, seitlich und hinten:
  - Gotha, Blue String Bikini, Crude Steel (mit Körperschnitt), Cavaro, Shudad;
  - Warlock Robes (weite Robe);
  - Steel-Kürass (starr).
- **Reihenfolge:**
  1. Den Prebuild-Branch fertigmachen und mergen, mit dem Ja des Nutzers.
  2. Phase 1: fit Solve nur im Vorab-Bau, mit Zonen.
  3. Der Nutzer beurteilt die Bilder des Referenzsatzes.
  4. Phase 2: Morphs je Slider.
  5. Test im Spiel, mit dem Ja des Nutzers zum Einbau und der Ankündigung an die Projektleitung.

## Fehlerfälle

- **Keine 3BA-Referenz für die Rüstung oder unpassende Topologie:** zurück auf Fast, mit einer Zeile in CSV und Log.
- **Löser konvergiert nicht oder Punkte stecken nach `kMaxActive` noch:** Das Ergebnis wird trotzdem geschrieben.
  CSV und `fitcheck` nennen die Zahl.
- **Eine Zonendatei fehlt oder ist kaputt:** Die Zone entfällt, mit einer Warnung. Ohne Zonen läuft der Löser normal.
- **Ausnahme im Löser:** Diese eine Rüstung fällt auf Fast zurück. Der Lauf bricht nicht ab.

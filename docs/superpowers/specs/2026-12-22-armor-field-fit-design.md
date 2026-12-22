# Rüstungsanpassung über ein Feld um die Haut (fit Field): Design

Stand 2026-12-22 · Status: vom Nutzer freigegeben. Baut auf dem Vorab-Bau auf
([`2026-11-06-prebuild-design.md`](2026-11-06-prebuild-design.md)). Der Löser aus
[`2026-11-06-armor-fit-solve-design.md`](2026-11-06-armor-fit-solve-design.md) bleibt geparkt und wird nicht gebraucht.

## Ziel und Grund

Der Vorab-Bau (`ubeconv-cli prebuild`) rechnet heute genau wie das Spiel (fit Fast). Er soll Rüstungen besser von 3BA auf
UBE umrechnen, ausgerichtet an der Haut als Grenze.

Was heute stört, gemessen an der Gotha-Hose und neun weiteren Rüstungen:

- Fast hebt alles um etwa 0,25 von der Haut ab, auch wo es im Original anliegt.
- Fast verzieht den Stoff an Schritt, Pofalte und Säumen und macht dort scharfe Knicke.
- Mit einem Preset wird das stärker (Gotha: 17 neue scharfe Knicke in Ruhe, 95 mit „Lush and Lithe“, Gewicht 70).

**Gelungen ist es, wenn** Rüstungen auf UBE so sitzen wie das Original auf 3BA, auch mit Preset und in Bewegung, und keine
einzige schlechter wird als heute.

Nicht enthalten:

- Die Umrechnung im Spiel. Sie bleibt Fast.
- Änderungen am Körper. Angepasst wird nur die Rüstung (Regel des Nutzers).
- Stoffphysik und handgezeichnete Körperzonen.
- **High-Heel-Schuhe und Kopfbedeckungen.** Sie bleiben bei Fast.
  - High Heels sind um hochgestellte 3BA-Füße gebaut, die Referenz hat nur flache. Erkannt werden sie wie heute
    (`ConvertReport::heels`).
  - Für Köpfe gibt es keine Referenzhaut. Erkannt werden sie daran, dass die meisten Punkte über der Halsnaht liegen.

## Ansätze

| Ansatz | Vorteil | Nachteil |
|---|---|---|
| A: Fast weiter einstellen | wenig Arbeit | Verzug und Grundabstand gehören zum Verfahren |
| **B: Feld um die Haut, danach Grenzprüfung (gewählt)** | hält Form und Lagen, reißt nicht an Falten, keine neue Bibliothek | Bewegung und Lagen brauchen eine eigene Prüfung |
| C: Löser (geparkt) | wenigste Punkte in der Haut | riss den Schrittsaum auf (größte Dehnung 213,6), Spitzen in der Pofalte |

Vorgeschlagen wurde B nach der Probe, der Nutzer hat den Entwurf dazu beauftragt.

## Was die Probe gezeigt hat

Wegwerf-Programm, kein Teil des Mods. Quelltext und Messwerte liegen lokal in
`.superpowers/sdd/2026-12-22-armor-field-fit/` (nicht im Git). Gotha-Hose, heute → neu:

| Messung | heute | neu |
|---|---|---|
| größte Dehnung am vorderen Schrittsaum | 40 % | 8 % |
| neue scharfe Knicke, Ruhe / Preset | 17 / 95 | 2 / 33 |
| zusätzlicher Abstand zur Haut | 0,26 | 0,04 |
| neue Hautflächen, Ruhe / Preset | 0 / 0 | 0 / 0 |
| neue Hautflächen, Preset und Bein angehoben | 20 | 23 |
| neue Hautflächen, Preset und Weichteile bewegt | 0 | 4 |

„Neue Hautfläche“ heißt: Haut kommt durch eine Fläche, durch die sie im 3BA-Original nicht kommt.

- **Neun weitere Rüstungen:** Die größte Dehnung in Ruhe sinkt bei allen. Mit angehobenem Bein ist das Feld bei Eisen
  (38 → 69), Orkisch (19 → 54) und Vampir (13 → 33) schlechter. Bei Eisen und Orkisch tauschen mehr Lagenpunkte die
  Reihenfolge (68 → 108, 86 → 184).
- **Folge:** Nach der Regel „in keinem Punkt schlechter“ (Abschnitt 6) hätte das Feld der Probe nur bei wenigen dieser
  zehn Rüstungen gewonnen. Gotha gehört nicht dazu. Die Abschnitte 3 bis 5 sind der Teil, der das ändern soll.
  Sie sind noch nicht erprobt.
- **Mehr Grundabstand hilft kaum:** 0,2 statt 0,1 ergab mit angehobenem Bein 21 statt 23.
- **Je Regler prüfen ist nötig:** Ohne diese Prüfung kam mit Preset im Schritt Haut durch (21 Flächen, mit Prüfung 0).
- **Versteckte Säume** stecken schon im Original in der Haut. Herausgezogen dehnten sie sich, sie bleiben also dort.

## Ablauf je Rüstung

Alle Formen einer Rüstung werden zusammen gerechnet, je Gewichtsvariante (`_0`, `_1`) gegen den gebauten UBE-Torso
dieser Variante.

### 1. Mitwandern

- Für jeden Rüstungspunkt wird die Verschiebung der 3BA-Haut zur UBE-Haut gemittelt: über die Hautfläche, mit dem
  Gewicht `Fläche / (Abstand² + ε²)²`, ε = 1,0.
- Die Haut wird dafür in Stücke mit Kanten bis 0,8 geteilt. Hautpunkte ohne Eintrag im Referenz-Slider zählen mit
  Verschiebung 0.
- Ein zweites Feld gleicher Art bringt die Punkte vom UBE-Referenzkörper auf den gebauten Torso.
- Es gibt keine Bindung an einen nächsten Punkt. In Falten mitteln sich beide Seiten, statt zu reißen.

### 2. Abstand zur Haut

- Jeder Punkt soll die Höhe behalten, die er im Original über der 3BA-Haut hat, mindestens etwa 0,1.
- Diese Korrektur wirkt voll bis Höhe 2 und läuft bis 4 aus. Sie wird als weiches Feld über alle Formen verteilt.
- Punkte, die im Original tiefer als 0,8 in der Haut stecken, bleiben so tief. Zwischen 0,8 und 0,3 wird
  übergeblendet.
- Über weggeschnittener Haut wird nichts herausgedrückt.

### 3. Harte Teile

- Ein zusammenhängendes Stück (Punkte an gleicher Stelle gelten als verbunden), dessen Hüllquader-Diagonale unter 6
  liegt, ist ein hartes Teil: Schnalle, Niete, Stein.
- Es bekommt nach jedem Schritt die beste gemeinsame Verschiebung und Drehung seiner Punkte statt einer Verformung.
- Bei Reglern ist es eine Verschiebung plus linearisierte Drehung, weil SKEE Morphs linear addiert.

### 4. Gewichte und Regler durch dasselbe Feld

- **Gewichte:** Die Körperknochen-Gewichte eines Rüstungspunkts kommen aus demselben Feld über die UBE-Haut statt aus den
  8 nächsten Hautpunkten. Die übrigen Regeln von `TransferWeights` bleiben: eigene Knochen der Rüstung,
  Auslaufen mit dem Abstand, höchstens 4 Knochen. Die Probe hat die Gewichte von Fast übernommen; ob das Feld hier hilft,
  misst Phase 1. Bringt es am Referenzsatz nichts, bleibt es bei `TransferWeights`.
- **Regler:** Jeder UBE-Regler läuft durch dasselbe Feld mit ε = 0,6. Verschiebungen unter 0,001 entfallen.
- **Eine `.tri` für beide Varianten:** Die Regler werden an `_1` gerechnet. Die Grenzprüfung je Regler läuft gegen beide
  Varianten.

### 5. Grenzprüfung

Geprüft werden ganze Flächen (Ecken, Kantenmitten, Mitte), in diesen Zuständen:

1. **Ruhe.**
2. **Jeder Regler einzeln bei 1 und bei −1.** SKEE rechnet linear: Was bei 1 anhebt, drückt bei −1 hinein.
   „Lush and Lithe“ hat 44 negative Werte.
   - Die Korrektur für 1 landet im Morph dieses Reglers.
   - Wo dadurch bei −1 neue Haut durchkommt, wird sie an diesen Punkten zurückgenommen.
   - Danach wird jedes angegebene Preset als Ganzes geprüft. Was dort noch durchkommt, hebt die Ruheform an.
3. **Bewegungen:** linkes und rechtes Bein 60° nach vorn, Beine gespreizt 30°, Oberkörper 30° gebeugt, Arme 80°
   gehoben, Weichteile verschoben (Brust, Po, Bauch). Die Drehpunkte kommen aus der Bindepose des UBE-Körpers
   (`globalToBone`), die mitbewegten Knochen aus einer Namenstabelle im Code. Die Korrektur wird mit der umgekehrten
   Bewegung in die Ruhelage zurückgerechnet.

Was korrigiert wird:

- **Haut:** Liegt eine Stelle unter der Mindesthöhe und steckte sie im Original nicht in der Haut, wird sie entlang der
  geglätteten Hautnormale angehoben. Der Schub verteilt sich weich (Gauß, Radius 0,8) auf alle Formen in der Nähe.
- **Lagen:** Für Punkte, die im Original höchstens 0,6 von einer anderen Form entfernt liegen, wird gemerkt, auf
  welcher Seite sie liegen. Tauscht ein Punkt die Seite, wird die äußere Lage angehoben, nie die innere hineingedrückt.
  Außen ist die Form, die dort im Original höher über der Haut liegt.

Grenzen: höchstens 12 Runden in Ruhe, 5 je Regler und je Bewegung. Presets und Bewegungen dürfen einen
Punkt zusammen höchstens 0,5 anheben, damit nichts absteht. Was danach übrig ist, zählt in der Messung.

### 6. Nie schlechter als heute

`prebuild` rechnet jede Rüstung mit Fast und mit Field, misst beide gegen das 3BA-Original und behält eine Fassung für die
ganze Rüstung, also beide Varianten und die `.tri`.

**Teile, die zusammen getragen werden** (Entscheidung des Nutzers: gemeinsam): Fast hebt um etwa 0,25 ab, Field um 0,04. Liegt
ein Fast-Höschen unter einem Field-Kleid, kann es durchkommen. Deshalb gilt: Alle Rüstungen aus demselben Mesh-Ordner
bekommen dieselbe Fassung, Field also nur, wenn keine davon schlechter wird. High Heels und Kopfbedeckungen zählen dabei nicht mit.
Der Preis: Ein schlechtes Teil hält das ganze Outfit bei Fast.

| Messwert | Zustände | Field darf höchstens |
|---|---|---|
| neue Hautflächen | Ruhe; Preset; Preset mit jeder Bewegung | den Wert von Fast, je Zustand |
| Kanten mit über 25 % Dehnung | Ruhe, Preset | den Wert von Fast |
| größte Dehnung | Ruhe, Preset | den Wert von Fast |
| neue scharfe Knicke (über 30°) | Ruhe, Preset | den Wert von Fast + 2 |
| Lagenpunkte mit getauschter Reihenfolge | Ruhe | den Wert von Fast |
| Punkte, die über 0,5 abstehen | Ruhe | den Wert von Fast + 0,5 Prozentpunkte |

- Die zwei kleinen Toleranzen sind ein Vorschlag: Sonst entscheidet ein einzelner Knick oder ein paar Punkte.
  Bei Haut gibt es keine Toleranz.
- **„Neu“** ist eine Hautfläche, wenn an ihr im 3BA-Original weder in Ruhe noch in derselben Bewegung Haut durchkommt. Für
  Presets gilt der Vergleich in Ruhe, ein UBE-Preset hat kein 3BA-Gegenstück. Die Probe hat nur mit der Ruhe verglichen, ihre
  Bewegungszahlen sind deshalb nicht direkt vergleichbar.
- Field muss außerdem in mindestens einem Wert besser sein. Bei Gleichstand bleibt Fast.
- Gemessen wird mit anderen Stellen als in der Grenzprüfung (12 zufällige je Fläche, fester Startwert). Sonst benotet
  sich das Verfahren selbst.
- **Beide Varianten** werden gemessen, je Messwert zählt die schlechtere.
- **Preset:** `--preset <xml>:<Gewicht>`, mehrfach möglich, im MO2-Eintrag des Nutzers „Lush and Lithe“ mit 70. Je Messwert
  zählt das schlechteste Preset. Ohne Angabe entfallen die Preset-Zustände, und `prebuild` weist darauf hin.
- **Rüstungen ohne eigenen Körper** (Handschuhe, flache Stiefel, Schmuck) werden gegen den vollständigen 3BA- und
  UBE-Referenzkörper gerechnet und gemessen. Die 3BA-Referenz hat keine Gewichte, für sie zählt auch bei Bewegungen die
  Ruhelage. Die Probe hat diese Rüstungen ausgelassen.

## Einbau

- **Kern:** neue Datei `core/Field.cpp` für Feld, Grenzprüfung und harte Teile, `core/FitMeasure.cpp` für die Messung.
  `Convert` bekommt in `ConvertOptions` die Wahl `Fit { Fast, Field }`, Standard Fast. Alles andere in `Convert` bleibt:
  Körperkopie, Schnitte, Partitionen, Material, starre Brust.
- **Ablauf:** `Pipeline::Env` bekommt dieselbe Wahl. Bei Field rechnet und misst `ConvertMesh` beide Fassungen in
  `.tmp`-Dateien. `prebuild` wählt, sobald alle Rüstungen der Gruppe gemessen sind, und veröffentlicht nur die gewählte Fassung.
  Ein Abbruch mitten in einer Gruppe lässt die alten Dateien stehen, die Gruppe wird beim nächsten Lauf neu gerechnet.
- **CLI:** `prebuild --fit field|fast` (Standard field), `--preset`, `--group <Text>` (nur diese Outfits) und `fitcheck <mesh>`, das die Messwerte
  beider Fassungen für eine Rüstung ausgibt.
- **Plugin:** keine Änderung nötig, es rechnet immer Fast. Eine vorab gebaute Rüstung gilt für das Spiel wie bisher als
  aktuell. Ändert sich ihre Quelle, baut das Spiel sie mit Fast neu, bis `prebuild` wieder läuft.
- **Wann neu gerechnet wird:** eine eigene Datei `!UBEGen\UBEComp.prebuild.field` im Zielordner, je Zeile
  `Ausgabe<TAB>Version<TAB>Prüfsumme der Eingaben<TAB>gewählte Fassung`. Nur `prebuild` liest sie.
  - Die Prüfsumme umfasst Presets mit Gewicht, beide gebauten Torsos und die Rüstungen der Gruppe. Ändert sich
    davon etwas oder die Version, wird neu gerechnet und neu gewählt. `--fit fast` schreibt Version 0.
  - Bei Field zählt nur die eigene Liste von `prebuild` als aktuell, nicht die des Spiels. Sonst bliebe eine vom Spiel mit Fast
    gebaute Rüstung für immer bei Fast. Liegt vom Spiel eine neuere Datei vor als die eigene, wird ebenfalls neu gerechnet.
  - Die Zeile wird auch geschrieben, wenn Fast gewonnen hat, sonst würde jeder Lauf neu rechnen.
  - Das Manifest bleibt unverändert. `ParseManifest` verwirft Zeilen mit einer unbekannten Spalte: Ein schon installiertes
    Plugin würde die vorab gebauten Rüstungen sonst im Spiel mit Fast neu bauen, und die neuere Datei gewinnt.
  - `kConverterVersion` bleibt 22, weil Fast sich nicht ändert.
- **Bericht:** `prebuild.csv` bekommt je Rüstung die gewählte Fassung, alle Messwerte beider Fassungen und den Grund, wenn
  Fast blieb.
- **Bilder:** ein Blender-Skript in `tools/` zeigt für ausgewählte Rüstungen Original, Fast und Field nebeneinander, als
  ganze Figur und als Ausschnitt der Rüstung. Es gehört nicht zum Mod.
- **Keine neue Abhängigkeit.** Gerechnet wird auf mehreren Threads.

## Laufzeit

Die Probe brauchte für Gotha rund 4 s je Variante auf 24 Threads, ohne Bewegungen und ohne Messung. Ein Lauf über alle
Rüstungen ist nicht gemessen; einzelne große Rüstungen brauchten mit allen Messungen über eine Minute. Phase 1 misst das am
Referenzsatz, bevor ein voller Lauf startet. Ein abgebrochener Lauf macht wie bisher weiter.

## Fehlerfälle

| Fall | Verhalten |
|---|---|
| Ausnahme oder Absturz in Field oder in der Messung | Fast wird behalten, Grund in der CSV |
| Gebauter Torso fehlt oder hat eine andere Punktzahl | Field rechnet wie Fast gegen den Torso aus den ShapeData, Hinweis in der CSV |
| Punkte bleiben nach allen Runden unter der Haut | kein Fehler, die Messung entscheidet |
| Knochen einer Bewegung fehlen in der Rüstung | die Bewegung wirkt nur auf die vorhandenen Knochen |

## Tests

Mit kleinen künstlichen Netzen, ohne Spieldaten:

- Feld: Eine überall gleiche Verschiebung kommt genau an. Zwei Wände, die sich gegenläufig bewegen, lassen die Mitte stehen.
- Abstand: Ein anliegender Punkt behält seine Höhe, ein versteckter Saum bleibt versteckt.
- Hartes Teil: Seine Kantenlängen bleiben gleich.
- Regler: Eine Korrektur bei 1 lässt bei −1 keine neue Haut durch.
- Grenzprüfung: Eine Beule, die nur ein Regler oder nur eine Bewegung erzeugt, kommt nicht durch die Fläche.
- Lagen: Zwei enge Lagen tauschen nicht.
- Auswahl: Ist Field in einem Wert schlechter, bleibt Fast, auch für die übrigen Teile der Gruppe. Bei einer Ausnahme bleibt
  Fast.
- Neu rechnen: bei fehlender oder älterer Zeile, anderem Preset oder Torso und nach einem Fast-Bau durch das Spiel. Sonst
  nicht. Das Manifest bleibt im heutigen Format lesbar.
- Fast liefert dieselben Dateien wie vorher.

## Reihenfolge

1. **Messen:** `fitcheck` und die Auswahl, zuerst nur mit Fast.
2. **Phase 1:** Feld, Abstand, harte Teile, Regler, Gewichte und Grenzprüfung. Gemessen am Referenzsatz: die zehn
   Rüstungen der Probe (Gotha, Bandit 1st, Hide Scaled 1st, Iron heavy, Monk Robe 1st, Vampire Royal 2, Silver Desire Top,
   `C_Main`, Orcish, Queen Marika UniBoob), je ein Paar Handschuhe und flache Stiefel, ein mehrteiliges Outfit und die
   Rüstungen, die der Nutzer nennt.
3. **Halt:** Field muss Gotha und mindestens sieben der zehn gewinnen. Sonst geht das Ergebnis erst zurück an den Nutzer,
   ohne weiteren Ausbau. In jedem Fall sieht der Nutzer Zahlen und Bilder.
4. **Phase 2:** voller Vorab-Lauf in einen eigenen Ordner außerhalb der Modliste, Bericht an den Nutzer.
5. **Einbau und Spieltest:** nur mit dem Ja des Nutzers und nach Anmeldung bei der Projektleitung.

## Was der Umsetzung überlassen ist

- Aufteilung in Funktionen, Beschleunigung des Felds (Gitter, Abschneiden ferner Stücke), solange das Ergebnis auf 0,001
  gleich bleibt.
- Die Knochentabelle der Bewegungen.
- Die Zahlen der Abschnitte 1 bis 5 sind Startwerte aus der Probe, die der Bewegungen und Lagen sind geschätzt. Bis zum
  Halt in Schritt 3 dürfen sie am Referenzsatz eingestellt werden. Der Nutzer sieht die Änderungen dort mit Bildern und
  gibt sie frei.

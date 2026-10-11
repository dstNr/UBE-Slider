# Arbeitsstand

Stand: 2026-10-11. Alles hier ist auf `main`. Getestet ist nur, was ausdrücklich als im Spiel
bestätigt markiert ist.

## Erledigt in dieser Runde

| Commit | Inhalt | Im Spiel |
|---|---|---|
| d38dc6f | Eigene Rassen bekommen eine UBE-Rasse über `MorphRace` oder `[Races]` (Spec F) | Zuordnung im Log bestätigt, Rest offen (TESTING.md Abschnitt 9) |
| 29a5198 | AutoConvert rechnet das 3BA-Spiel-Mesh um, wenn nur ein CBBE-Projekt sichtbar ist (ein gleichnamiges `.osp` einer anderen Mod verdeckte das 3BA-Projekt) | umgerechnet, Ergebnis siehe unten |
| 4888d34 | UBE-Haut-Addons bekommen die Vanilla-First-Person-Modelle | bestätigt: Arme in First Person wieder da |
| 8ec74f2 | Head Fit: Teile behalten beim Folgen ihren eigenen Chargen-Morph (`CombineMoves`) | Zurückspringen weg, neues Problem siehe unten |
| e20b6c8, f7bd225, 9f22f3e, 105c31f | CLI: `inspect` (Partitionen, Bounds, Skinning, `.tri` mit größtem Offset), `bones` (Bind-Posen, Gewichte gegen den Körper, optional bis Höhe), `morphclip` (Durchstoßpunkte je Morph oder für ein BodySlide-Preset), `clip` (Höhenbänder, Abstand des Körpers zum Zeroed-3BA) | Werkzeug |

## Offen

### 1. Lumpen: Waden zerlöchert, Kleidung zu kurz (Ursache wahrscheinlich gefunden)

- Befund: Mit UBE aus reicht die Kleidung bis zu den Knöcheln, mit UBE an endet sie an der Wade.
  Mesh, Morphs (auch mit dem Preset des Testers) und Bind-Posen sind sauber (CLI-Messungen).
- Ursache (Hypothese): Das Kleidungs-ARMO belegt nur Slot 32 und 60, das Mesh hat aber eine
  Waden-Partition (Slot 38). Der UBE-Torso (`00UBE_NakedTorso`) belegt 32, 34, 35, 36, 38 **und 53**,
  die Haut der Rasse des Testers dieselben ohne 53. Weil Slot 53 frei bleibt, legt das Spiel im
  UBE-Modus vermutlich den nackten UBE-Torso dazu. Der besetzt dann Slot 38, und die
  Waden-Partition der Kleidung wird ausgeblendet.
- Test läuft: `bSlot53Rule=1` im Test-ini gesetzt (Körperteil mit Slot 32 belegt auch 53).
  Bestätigt sich das, braucht es eine Lösung ohne Einstellung, z.B. den Torso nur dann
  dazulegen, wenn Slot 32 frei ist, oder `bSlot53Rule` als Standard.

### 2. Lumpen: Brust, Bauch, Po clippen in Bewegung

- Die Kleidung behält die 3BA-Knochengewichte, der eingesetzte UBE-Körper hat eigene. Abweichung
  zum Körper nach der Umrechnung etwa doppelt so groß wie im Original (Spine1/2, Pelvis, Breast).
  Waden- und Oberschenkelgewichte sind gleich wie im Original.
- Geplant: Gewichtsübernahme vom UBE-Körper für Körperknochen (wie Outfit Studio „Copy Bone
  Weights"), eigene Knochen wie Rockknochen bleiben. Erst nach Punkt 1, damit die Ursachen
  getrennt bleiben.

### 3. Augenbrauen: Stirn bewegt sich, Braue nicht (Eyebrow Angle)

- Nach 8ec74f2 springt die Braue nicht mehr zurück, folgt aber der Stirn nicht.
- Diagnose-Build ist eingespielt (nicht committet, `plugin/HeadFit.cpp`, Zeilen mit `DIAG`):
  pro Tick im RaceMenu mittlere Länge von eigenem Morph, Kopfbewegung, Ergebnis und Kosinus
  zwischen beiden. Vermutung: eigener Morph und Kopfbewegung zeigen gegeneinander, oder `Base()`
  zieht den Offset falsch ab. Auf die Log-Zeilen des Testers warten, dann gezielt beheben und
  DIAG entfernen.

### 4. Lücken am Hals

- Dunkle Striche an der Halsnaht (Screenshot vom Tester). Offen, ob nackt, nur mit Kleidung oder
  auch mit UBE aus. Verdacht: der in die Kleidung eingesetzte UBE-Körper liegt am Halsrand anders
  als der gebaute Körper.

### 5. Weitere offene Punkte

- Unsichtbarer Körper direkt nach einer Umrechnung, nach Neuladen sichtbar. Die Datei ist sauber;
  vermutlich das Neuladen des Modells direkt nach der Umrechnung (`BodySwap::Rebuild3D`).
- Generierte Dateien in `!UBEGen` werden nicht neu geprüft, wenn sich die Quelle ändert.
- Zeroed-Prüfung: `SkinnyMorph` (small 100, big 0) und `NipplesShowUp` (100/100) gelten auch in
  Zeroed-Builds. Die Prüfung und die Umrechnung sollten diese Standardwerte pro Gewicht einrechnen;
  die Warnung kommt derzeit zu Unrecht.
- Gewichtsregler im RaceMenu wirkt mit Zeroed-Körper nur über OBody. OBody rechnet das Gewicht beim
  Anwenden des Presets ein; danach Preset neu anwenden. Kein Fehler von UBEComp.
- Blick durch den Hals in First Person mit Body In First Person: Kamera-Einstellung dieser Mod
  (Vorwärts-Versatz erhöhen), kein Fehler von UBEComp.
- Ältere Punkte: schwarze Quadrate in fremden Augen, Vanilla-Mund im UBE-Modus, UBE-Wimpern und
  Augen-Mods, Textur-Übertragung für eigene Rassen (Spec F Phase 2), Männer ungetestet,
  SE-Offset für den SliderMorph-Hook.

## Nützliche Befehle

```
ubeconv-cli inspect <nif|tri>
ubeconv-cli bones <nif> [max height]
ubeconv-cli morphclip <nif> <tri> [value | <preset.xml> [weight]]
ubeconv-cli clip --root <BodySlide dir> [--root ...] <3BA nif> [<converted nif>]
```

# Rüstungsanpassung über ein Feld (fit Field) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** `ubeconv-cli prebuild` rechnet jede Rüstung mit dem heutigen Verfahren (Fast) und dem neuen (Field), misst beide und behält Field nur, wenn es für das ganze Outfit in keinem Punkt schlechter ist.

**Architecture:** `Convert` bleibt das einzige Programmstück, das Rüstungs-Dateien schreibt. `FitField` rechnet vorher Punkte, Regler und Gewichte für beide Gewichtsvarianten aus, `Convert` setzt sie statt seiner eigenen ein. `MeasureFit` misst fertige Dateien, `FieldWins` entscheidet, `prebuild` veröffentlicht je Mesh-Ordner eine gemeinsame Fassung. Das Plugin nutzt weiter nur Fast.

**Tech Stack:** C++23, MSVC, CMake/Ninja, nifly, nanoflann, eigenes Test-Framework (`tests/check.h`: `TEST`, `CHECK`, `CHECK_NEAR`), Blender 5.2 mit PyNifly nur für Bilder.

**Spec:** `docs/superpowers/specs/2026-12-22-armor-field-fit-design.md`

## Global Constraints

- **Arbeitsort:** Worktree `H:\UBE-Comp-tint`, Branch `fix/obody-build-defaults`. Nie `H:\UBE-Comp\build.bat` starten (spielt in die Modliste ein).
- **Nichts in `E:\Modlists\NYA` schreiben**, MO2 und Skyrim nie starten, nicht pushen. Alle Läufe schreiben unter `build\fit\`.
- Der Körper wird nie verändert, nur die Rüstung.
- Fast liefert Byte für Byte dieselben Dateien wie vor diesem Plan. `kConverterVersion` bleibt 22. `Logic::FormatManifest` und `ParseManifest` bleiben unverändert.
- Keine neue Abhängigkeit.
- Startwerte aus der Spec, als Konstanten in `core/Field.h`: Feld ε 1,0; Regler ε 0,6; Hautstücke bis 0,8; Mindesthöhe 0,1; Höhenkorrektur voll bis 2, null ab 4; versteckt ab 0,8, Übergang 0,8 bis 0,3; Schubradius (Gauß) 0,8; 12 Runden in Ruhe, 5 je Regler, Preset und Bewegung; höchstens 0,5 Anheben durch Presets und Bewegungen zusammen; Lagenabstand 0,6; hartes Teil unter Diagonale 6; Reglerverschiebungen unter 0,001 entfallen.
- **Bauen und testen** (PowerShell; der Umweg hält Benutzerpfade aus den Binärdateien):
  `$env:TMP=$env:TEMP='H:\UBE-Comp-tint\build\tmp'; $env:_CL_='/d1trimfile:H:\UBE-Comp-tint\'; $env:UBECOMP_TESTDATA='H:\UBE-Comp\testdata'; .\build.bat`
  Erwartet am Ende: `0 failure(s)`, `deploy skipped`, `BUILD_OK`. Im Plan heißt das kurz **Build**. Neue `.cpp` kommen in `CMakeLists.txt`.
- Netz-Zugriffe auf fremde Dateien laufen in `UBEComp::Guarded`.
- Zeilenenden je Datei beibehalten (`Logic.h` und `tests/test_logic.cpp` sind CRLF).
- Vor jedem Commit `sh tools/privacy-check.sh`, nur bei `CLEAN`. Commits auf Englisch, Endzeile `Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>`, immer mit Pfaden (`git commit -- <pfade>`).
- **Harter Halt nach Task 8:** Task 9 und 10 erst nach dem Ja des Nutzers.

## Review Focus

1. **Eine kaputte oder ungewöhnliche Rüstung** (Form ohne Dreiecke, ohne Gewichte, doppelter Formname): Der Lauf geht weiter, diese Rüstung bleibt bei Fast. Tests in Task 3, 5 und 6.
2. **Presets mit negativen Werten:** Field darf die Rüstung dort nicht in die Haut ziehen. Test in Task 4.
3. **Das Spiel hat zwischendurch selbst neu gebaut:** `prebuild` erkennt die neuere Datei und rechnet neu, statt bei Fast zu bleiben. Test in Task 9.
4. **Abbruch mitten in einem Outfit:** keine halb umgestellte Gruppe, der nächste Lauf räumt auf. Test in Task 9.
5. **Pfade mit Leerzeichen, Doppelpunkt und Umlauten in `--preset`:** `E:\…\Lush and Lithe - Nude.xml:70` wird richtig getrennt. Test in Task 2.

## Dateien

| Datei | Aufgabe |
|---|---|
| `core/FitMeasure.{h,cpp}` (neu) | Bewegungen, Messwerte einer fertigen Datei, `FieldWins` |
| `core/Field.{h,cpp}` (neu) | Feld, Abstand, harte Teile, Grenzprüfung, `FitField` |
| `core/Parallel.h` (neu) | `ParallelFor` |
| `core/ubeconv.h`, `core/Convert.cpp` | Haken für ein fertiges `FieldFit`, `gone` im Bericht |
| `plugin/Pipeline.{h,cpp}` | `ConvertMesh` geteilt in `Describe`, `Prepare`, `Publish` |
| `plugin/Logic.{h,cpp}` | Preset-Argument, Gruppe, `.field`-Liste |
| `cli/fitcheck.cpp` (neu), `cli/prebuild.cpp`, `cli/main.cpp` | Befehle |
| `tools/fit_compare.py` (neu) | Vergleichsbilder |
| `tests/meshes.h`, `test_fitmeasure.cpp`, `test_field.cpp` (neu), `test_logic.cpp`, `test_pipeline.cpp` | Tests |

Vorlage für Formeln: `.superpowers/sdd/2026-12-22-armor-field-fit/spike.cpp` (lokal). Es ist ein Wegwerf-Programm: Verfahren nachlesen, Code nicht übernehmen.

---

### Task 1: Messwerte und Entscheidung

**Files:** Create `core/FitMeasure.h`, `core/FitMeasure.cpp`, `core/Parallel.h`, `tests/meshes.h`, `tests/test_fitmeasure.cpp`; Modify `CMakeLists.txt`

**Interfaces — Produces (Namespace `ubeconv`):**

```cpp
void ParallelFor(std::size_t n, const std::function<void(std::size_t)>& f);  // Parallel.h; Ausnahmen kommen beim Aufrufer an

struct FitMesh { std::string name; std::vector<Vector3> verts; std::vector<nifly::Triangle> tris; };
struct FitScore {
    std::map<std::string, int> newSkin;               // Zustand -> Flächen: "rest", "preset", "<Bewegung>"
    std::array<int, 2> stretched{}, creases{};        // [0] Ruhe, [1] Preset
    std::array<float, 2> maxStretch{};
    int swapped = 0;                                  // Lagenpunkte mit getauschter Reihenfolge
    float standOff = 0.0f;                            // Prozent der anliegenden Punkte mit über 0,5 mehr Abstand
};
// Je Fläche: kommt die Haut an einer von 12 zufälligen Stellen (fester Startwert) mehr als 0,05 durch?
std::vector<bool> SkinThrough(const FitMesh& armor, const HeadSurface& skin);
struct EdgeScore { int stretched = 0, creases = 0; float maxStretch = 0.0f; };
EdgeScore MeasureEdges(const FitMesh& from, const FitMesh& to);
int SwappedPoints(const std::vector<FitMesh>& from, const std::vector<FitMesh>& to);
FitScore Worse(const FitScore& a, const FitScore& b);        // je Messwert der schlechtere
// `why`: der erste Messwert, in dem Field schlechter ist, mit beiden Zahlen, oder "no gain".
bool FieldWins(const FitScore& fast, const FitScore& field, std::string& why);
```

Regeln: gedehnt = Kante über 25 % Längenänderung, Kanten unter 0,05 zählen nicht. Knick = Winkel zwischen Nachbarflächen über 30° schärfer als im Original, Nachbarschaft über Punktlage (Raster 0,002), nicht über den Index. Lagen = Punkte mit 0,03 bis 0,6 Abstand zu einer anderen Form, die danach mit über 0,03 auf der anderen Seite liegen.

- [ ] **Step 1: Test-Netze.** `tests/meshes.h` mit `Mesh`, `SphereMesh`, `GridMesh` unverändert aus `git show feature/fit-solve:tests/meshes.h`.
- [ ] **Step 2: Tests schreiben**

```cpp
TEST(SkinThrough_FindsABumpBetweenTheVertices)      // Haut: Gitter 41x41, Schritt 0.1, Beule z=0.3 nur um (2,2) Radius 0.4; Stoff: Gitter 3x3, Schritt 2, z=0.1, Ecken frei
    CHECK(std::ranges::count(SkinThrough(cloth, skin), true) >= 1);
    CHECK(std::ranges::count(SkinThrough(clothAt(0.5f), skin), true) == 0);
TEST(MeasureEdges_CountsStretchAndCreases)
    CHECK(MeasureEdges(grid, grid).stretched == 0 && MeasureEdges(grid, grid).creases == 0);
    CHECK_NEAR(MeasureEdges(grid, grid scaled 1.5 in x).maxStretch, 0.5f, 1e-3f);
    CHECK(MeasureEdges(flat, folded by 45 degrees along x = 2).creases > 0);
TEST(MeasureEdges_SeesCreasesAcrossUvSeams)         // Knick entlang doppelter Punkte an gleicher Stelle
    CHECK(MeasureEdges(seamFlat, seamFolded).creases > 0);
TEST(SwappedPoints_OnlyWhenTheOrderChanges)         // zwei Gitter, Abstand 0.2
    CHECK(SwappedPoints(two, two moved together) == 0);
    CHECK(SwappedPoints(two, lower one moved up by 0.4) > 0);
TEST(FieldWins_NoToleranceForSkin)                  // fast {rest 0}, field {rest 1}, sonst Field besser
    CHECK(!FieldWins(fast, field, why) && why.find("rest") != std::string::npos);
TEST(FieldWins_SmallTolerances)                     // creases +2 und standOff +0.5 verlieren nicht; +3 und +0.6 verlieren
TEST(FieldWins_ATieKeepsFast)
    CHECK(!FieldWins(s, s, why) && why == "no gain");
TEST(Worse_TakesTheWorseOfEachValue)
```

- [ ] **Step 3: Build** — erwartet: Fehler, `FitMeasure.h` fehlt.
- [ ] **Step 4: Umsetzen** nach den Signaturen oben. `HeadSurface::Height` liefert NaN an offenen Kanten: solche Stellen zählen nicht. Formen ohne Dreiecke überspringen.
- [ ] **Step 5: Build** — erwartet: `0 failure(s)`.
- [ ] **Step 6: Commit** `feat(fit): measure how an armor fits and decide between two fits`

---

### Task 2: Bewegungen, ganze Dateien messen, `fitcheck`

**Files:** Create `cli/fitcheck.cpp`; Modify `core/FitMeasure.{h,cpp}`, `plugin/Logic.{h,cpp}`, `cli/main.cpp`, `cli/dryrun.cpp` und `cli/mo2.h` (nur falls Hilfen geteilt werden), `CMakeLists.txt`; Test `tests/test_fitmeasure.cpp`, `tests/test_logic.cpp`

**Interfaces**
- Consumes: Task 1.
- Produces:

```cpp
struct FitPose {
    struct Turn { std::vector<std::string> bones; std::string pivot; Vector3 axis; float degrees; };  // bones: Namensteile
    std::string name;
    std::vector<Turn> turns;
    std::vector<std::pair<std::vector<std::string>, Vector3>> shifts;
};
const std::vector<FitPose>& FitPoses();  // leg_left, leg_right, legs_apart, bend, arms, soft
struct Posed { std::vector<Vector3> verts; std::vector<nifly::Matrix3> turn; };  // turn: gemischte Drehung je Punkt
// pivots: Lage der Gelenke in Ruhe, aus Assets.ube.globalToBone.
Posed PoseVerts(const std::vector<Vector3>& verts, const std::vector<BoneWeights>& weights, const FitPose& pose,
                const std::map<std::string, Vector3>& pivots);
struct FitPreset { std::string name; std::map<std::string, float> values; };
std::vector<FitPreset> LoadFitPresets(const std::filesystem::path& xml, float weight);  // small*(1-w) + big*w, alle Presets der Datei
FitScore MeasureFit(const Assets& a, const std::filesystem::path& source, const std::filesystem::path& outNif,
                    const std::filesystem::path& outTri, const std::vector<FitPreset>& presets);
// Logic
std::optional<std::pair<std::string, float>> Logic::ParsePresetArg(std::string_view arg);  // "<xml>:<0..100>", ohne Gewicht 100
```

- Bewegungen: Bein links und rechts 60° nach vorn, Beine je 30° gespreizt, Oberkörper 30° gebeugt, Arme 80° gehoben, `soft` wie im Spike (Brust, Bauch (0, 1, −1,5), Po (0, −1, −1,5)).
- „Neu“ nach Spec Abschnitt 6: nicht neu, was im Original in Ruhe oder in derselben Bewegung durchkommt. Mit Presets laufen die Bewegungen auf dem Preset, je Messwert zählt das schlechteste. Ohne Presets laufen sie auf der Ruheform, `preset` fehlt in `newSkin`.
- Körper der Ausgabe: Formen mit den Namen `a.torso.shape`, `a.hands.shape`, `a.feet.shape` (`ClassifyShape` erkennt UBE-Körper nicht). Fehlt der Körper in der Datei: vollständige 3BA- und UBE-Referenz, 3BA nur in Ruhe.
- CLI: `ubeconv-cli fitcheck --mo2 <i> --profile <p> --data <d> --out <Ordner> --list <Datei> [--preset <xml>:<Gewicht>]…`. Schreibt je Rüstung `<n>_fast.nif/.tri`, `<n>_fast_preset.nif` (Preset eingerechnet) und eine Zeile in `fitcheck.csv` (Mesh, Fassung, alle Messwerte, ms, Hinweis). Nur unter `--out`.

- [ ] **Step 1: Tests schreiben**

```cpp
TEST(PoseVerts_RaisesOnlyTheLeftLeg)   // Punkt mit Gewicht 1 auf "NPC L Thigh [LThg]" 10 unter dem Gelenk; einer auf "NPC R Thigh [RThg]"
    CHECK_NEAR(p.verts[0].y - pivot.y, 8.66f, 0.01f);  CHECK_NEAR(p.verts[0].z - pivot.z, -5.0f, 0.01f);
    CHECK((p.verts[1] - rest[1]).length() < 1e-4f);
TEST(PoseVerts_TurnsLowerLegWithTheThigh)              // "NPC L Calf [LClf]" und "NPC L Foot [Lft ]" drehen um das Hüftgelenk mit
TEST(PoseVerts_WithoutWeightsStaysPut)
TEST(ParsePresetArg_KeepsTheDriveColon)
    CHECK(*Logic::ParsePresetArg("E:\\a b\\Lush and Lithe - Nude.xml:70") == std::pair<std::string, float>("E:\\a b\\Lush and Lithe - Nude.xml", 0.7f));
    CHECK(Logic::ParsePresetArg("E:\\ä\\x.xml")->second == 1.0f);
    CHECK(!Logic::ParsePresetArg("E:\\x.xml:140") && !Logic::ParsePresetArg(""));
TEST(Integration_MeasureFit_ShlhCuirass)               // Testdaten wie in test_pipeline.cpp, sonst "skipped"
    CHECK(score.newSkin.at("rest") == 0);  CHECK(score.newSkin.contains("leg_left"));  CHECK(!score.newSkin.contains("preset"));
```

- [ ] **Step 2: Build** — erwartet: Übersetzungsfehler wegen fehlender Namen.
- [ ] **Step 3: Umsetzen.** `Matrix3` ist die gewichtete Summe der Drehungen, geteilt durch die Gewichtssumme.
- [ ] **Step 4: Build** — erwartet: `0 failure(s)`.
- [ ] **Step 5: Referenzliste** `docs/measurements/field-fit-reference.txt` anlegen, zuerst die zehn Rüstungen der Probe, dann der Rest:

```
bdo reborn gotha rensa f\gr_main_1.nif
armor\bandit\1stpersonbodyf_1.nif
armor\hide\f\1stpersoncuirassheavy_1.nif
armor\iron\f\cuirassheavy_1.nif
clothes\monk\1stpersonmonkrobes_f_1.nif
dlc01\clothes\vampire\vampirerobesf_v2_1.nif
hwybee\silverdesire\silver desire sfw top_1.nif
bdo reborn nereid\c_main_1.nif
armor\orcish\cuirassf_1.nif
hmmworks\marika_the_eternal\dress_1.nif
# Handschuhe, flache Stiefel, mehrteiliges Outfit
armor\orcish\gauntletsf_1.nif
armor\orcish\bootsf_1.nif
hmmworks\marika_the_eternal\belt_1.nif
hmmworks\marika_the_eternal\panties_1.nif
hmmworks\marika_the_eternal\heels_1.nif
```

- [ ] **Step 6: Gegenprobe.** `fitcheck` über die Liste mit Lush and Lithe `:70`, Ziel `build\fit\t2`. Erwartet: 15 Zeilen, Gotha in Ruhe 0 neue Hautflächen und 17 ± 3 Knicke (Wert der Probe). Weicht es stärker ab, zuerst die Ursache klären.
- [ ] **Step 7: Commit** `feat(cli): fitcheck measures converted armors at rest, with presets and in motion`

---

### Task 3: Feld und Ruheform

**Files:** Create `core/Field.h`, `core/Field.cpp`, `tests/test_field.cpp`; Modify `core/ubeconv.h`, `core/Convert.cpp`, `cli/fitcheck.cpp`, `CMakeLists.txt`

**Interfaces**
- Consumes: `ParallelFor`, `BoneWeights`, `Blend`, `HeadSurface`.
- Produces:

```cpp
class SkinField {
public:
    SkinField(std::vector<Vector3> verts, const std::vector<nifly::Triangle>& tris);  // ohne Dreiecke: std::invalid_argument
    // Gewicht je Hautpunkt, Summe 1; mit Blend() auf jeden Regler anwendbar (fehlende Einträge zählen als 0).
    std::vector<PointIndex::Hit> At(const Vector3& p, float eps) const;
    Vector3 Outward(const Vector3& p, float eps) const;  // geglättete Hautnormale, Länge 1
};
struct FieldShape { std::string name; std::vector<Vector3> from; std::vector<nifly::Triangle> tris; bool shown = true; };
struct FieldFit {                                     // je sichtbarer oder versteckter Rüstungsform, Reihenfolge der nif
    std::vector<std::string> names;
    std::array<std::vector<std::vector<Vector3>>, 2> verts;                // [Variante][Form]
    std::vector<std::map<std::string, SparseDiff>> morphs;                 // [Form], global; leer: wie Fast
    std::vector<std::vector<BoneWeights>> weights;                         // [Form]; leer: TransferWeights
};
struct FieldOptions {
    std::array<std::filesystem::path, 2> builtTorso;   // _0, _1
    std::vector<std::string> armorShapes;              // wie ConvertOptions
    std::vector<bool> gone;                            // ConvertReport::gone des Fast-Laufs
    bool foldBreasts = false;                          // Fast hat die Brüste starr gemacht
    std::vector<FitPreset> presets;
};
FieldFit FitField(const Assets& a, const std::filesystem::path& inNif, const FieldOptions& opt);
// Bausteine, einzeln getestet
float WantedHeight(float original);
std::vector<std::vector<std::uint32_t>> RigidPieces(const FieldShape& shape);
void Rigidify(const std::vector<Vector3>& from, std::vector<Vector3>& to, const std::vector<std::vector<std::uint32_t>>& pieces);
class FieldGuard {                                     // merkt sich Höhen, Lagen und harte Teile des Originals
public:
    FieldGuard(const std::vector<FieldShape>& shapes, const HeadSurface& skin3ba);
    // Verschiebung je Punkt (alle Formen hintereinander), bis Haut und Lagen stimmen oder `rounds` um sind.
    std::vector<Vector3> PushOut(const std::vector<Vector3>& points, const HeadSurface& skin, const SkinField& field,
                                 const std::vector<bool>& gone, int rounds, bool layers) const;
};
// ubeconv.h
struct ConvertOptions { /* neu: */ const struct FieldFit* field = nullptr; int variant = 1; };
struct ConvertReport { /* neu: */ std::vector<bool> gone; };  // weggeschnittene Hautpunkte, Reihenfolge von Assets::ube
```

- [ ] **Step 1: Vergleichsstand sichern.** `Copy-Item build\ubeconv-cli.exe build\fit\baseline-cli.exe`, bevor `Convert.cpp` angefasst wird.
- [ ] **Step 2: Tests schreiben**

```cpp
TEST(SkinField_AUniformMoveArrivesExactly)        // Kugel r=5, jeder Punkt (0.3,-0.2,0.1); Punkt bei r=5.5 und r=9
    CHECK((Blend(f.At(p, 1.0f), moves) - Vector3(0.3f, -0.2f, 0.1f)).length() < 1e-3f);
TEST(SkinField_OpposingWallsCancelInTheMiddle)    // Wände x=±1, Verschiebung (±0.5,0,0); Punkt x=0
    CHECK(Blend(f.At(mid, 1.0f), moves).length() < 0.02f);
TEST(SkinField_MissingSliderEntriesCountAsZero)   // nur eine von zwei gleich nahen Wänden im SparseDiff: halbe Verschiebung ±0.02
TEST(WantedHeight_KeepsFarAndHidden)
    CHECK_NEAR(WantedHeight(1.0f), 1.0f, 0.02f);  CHECK_NEAR(WantedHeight(0.0f), 0.1f, 1e-3f);  CHECK_NEAR(WantedHeight(-1.0f), -1.0f, 1e-4f);
    // streng steigend von -1.5 bis 3 in Schritten von 0.05
TEST(Rigidify_KeepsEveryEdgeOfABuckle)            // Würfel Kante 2, verbogen; alle Kanten danach auf 1e-3 gleich
TEST(Rigidify_FlatAndLinePieces)                  // ebenes Quadrat und drei Punkte auf einer Linie: kein NaN, Kanten gleich
TEST(RigidPieces_JoinsUvSeamsAndSkipsCloth)       // Würfel mit doppelten Eckpunkten: 1 Stück; Gitter 10x10: 0 Stücke
TEST(PushOut_LiftsAFaceOverABump)                 // Netze aus SkinThrough_FindsABump…: danach SkinThrough == 0
TEST(PushOut_LeavesHiddenHemsAndCutSkin)          // Saum bei -1 und Stoff über `gone`: Verschiebung < 1e-4
TEST(PushOut_LiftsTheOuterLayer)                  // innere Lage 0.1, äußere 0.25, Haut drückt innere auf 0.4: SwappedPoints == 0, innere nicht tiefer als vor der Lagenkorrektur
TEST(Integration_FitField_ShlhCuirass)            // Testdaten: Convert mit field; gleiche Punktzahlen, MeasureFit rest == 0, maxStretch[0] <= Fast
TEST(FitField_ShapeWithoutTrianglesStaysWithTheField)  // kein Absturz, Form wandert nur mit
```

- [ ] **Step 3: Build** — erwartet: Übersetzungsfehler.
- [ ] **Step 4: Bausteine umsetzen** (Spec Abschnitte 1, 2, 3, 5). Festgelegt:
  - `WantedHeight(h)`: `u = (h + sqrt(h² + 4·0,1²)) / 2`, `t = clamp((h + 0,8) / 0,5, 0, 1)`, Ergebnis `h + (u − h)·t`.
  - Höhenkorrektur: 4 Runden; je Runde das Defizit je Punkt, begrenzt auf ±1, entlang `Outward`, dann Gauß-Mittel über alle Formen (Radius 1,0 in Runde 1 und 2, danach 0,6).
  - `PushOut`: je Runde alle Stellen unter 0,05 sammeln, die im Original über −0,3 lagen; Schub bis 0,06; je Punkt gewichtetes Gauß-Mittel der Schübe mal größtes Gewicht. Punkte an gleicher Stelle bekommen denselben Schub.
  - Lagen: je Punkt mit 0,03 bis 0,6 Abstand die nächste Stelle der anderen Form (Dreieck, Gewichte, Seite) einmal am Original binden. Danach genügt ein Vorzeichentest, kein neues Suchen.
  - Harte Teile nach jeder Runde mit `Rigidify`.
- [ ] **Step 5: `FitField` und der Haken in `Convert`.** Ruheform für beide Torsos; `Convert` nimmt bei gesetztem `field` dessen Punkte statt `ReshapeOffset` und `LiftOffBody`, sonst gilt jeder bisherige Schritt. Eine gemeinsame Funktion wählt in `Convert` und `FitField` dieselben Rüstungsformen (`armorShapes`-Regel). Passt Name, Anzahl oder Punktzahl nicht, wirft `Convert`. Fehlt ein gebauter Torso oder hat er eine andere Punktzahl, gilt wie bei Fast der Torso aus den ShapeData.
- [ ] **Step 6: `fitcheck` rechnet auch Field** und schreibt `<n>_field.*` und eine zweite CSV-Zeile mit `FieldWins` und Grund.
- [ ] **Step 7: Build** — erwartet: `0 failure(s)`.
- [ ] **Step 8: Fast ist unverändert.** Je ein `ubeconv-cli convert` mit `baseline-cli.exe` und dem neuen Programm für die SHLH-Rüstung und `GR_Main.nif`, dann `cmp` auf `.nif` und `.tri`. Erwartet: keine Unterschiede.
- [ ] **Step 9: Commit** `feat(core): fit armors through a displacement field around the skin`

---

### Task 4: Regler durch das Feld

**Files:** Modify `core/Field.{h,cpp}`, `core/Convert.cpp`; Test `tests/test_field.cpp`

**Interfaces**
- Consumes: `SkinField`, `FieldGuard`, `FieldFit::morphs`.
- Produces: `FieldFit::morphs` gefüllt. Dazu
  `std::vector<Vector3> GuardSlider(const FieldGuard& g, const std::vector<Vector3>& points, const std::vector<Vector3>& morph, const std::vector<Vector3>& skin, const std::vector<nifly::Triangle>& tris, const SparseDiff& slider, const std::vector<bool>& gone)`: der Morph mit Korrektur.

- [ ] **Step 1: Tests schreiben**

```cpp
TEST(GuardSlider_ABumpFromOneSliderStaysUnder)     // Regler hebt Haut um (2,2), Radius 0.4, um 0.6; bei 1: SkinThrough == 0
TEST(GuardSlider_NegativeValueGetsNoWorse)         // Regler, der bei -1 eine zweite Beule hebt: bei -1 nicht mehr Flächen als ohne Korrektur
TEST(FitField_MorphOfARigidPieceKeepsItRigid)      // Regler bei 0.1: Kanten des Würfels auf 1e-2 gleich
TEST(FitField_DropsTinyMorphOffsets)               // kein Eintrag kürzer als 0.001, kein leerer Regler
TEST(FitField_PresetAsAWholeIsClean)               // zwei Regler, einzeln sauber, zusammen nicht: mit Preset in opt == 0 Flächen, Ruheform höchstens 0.5 angehoben
```

- [ ] **Step 2: Build** — erwartet: Übersetzungsfehler.
- [ ] **Step 3: Umsetzen** (Spec Abschnitt 4 und 5.2):
  - Morphs aus `At(p, 0.6f)` an der Ruheform von `_1`. Harte Teile bekommen Verschiebung plus linearisierte Drehung.
  - `GuardSlider` gegen beide Torsos, je Punkt zählt die größere Korrektur. Danach −1 prüfen: Wo dort eine Fläche durchkommt, die ohne Korrektur sauber war, die Korrektur an ihren Punkten auf 0 setzen.
  - Danach jedes Preset als Ganzes mit `PushOut` (mit Lagen) je Variante; die Verschiebung geht in die Ruheform, je Punkt auf 0,5 begrenzt.
  - `Convert` schreibt mit `field->morphs` die `.tri` über `OffsetToSkin`; die Einträge des Körpers bleiben wie heute.
  - Regler parallel rechnen; ein Regler, der Rüstungspunkte um höchstens 0,02 bewegt, braucht keine Prüfung.
- [ ] **Step 4: Build** — erwartet: `0 failure(s)`.
- [ ] **Step 5: `fitcheck`** nach `build\fit\t4`. Erwartet bei Gotha: `preset` 0 neue Hautflächen, Knicke mit Preset unter dem Wert von Fast.
- [ ] **Step 6: Commit** `feat(core): body sliders of field-fitted armors run through the same field`

---

### Task 5: Gewichte und Bewegungen

**Files:** Modify `core/Field.{h,cpp}`, `core/Convert.cpp`, `core/ubeconv.h`; Test `tests/test_field.cpp`

**Interfaces**
- Consumes: `FitPoses`, `PoseVerts`, `FieldGuard::PushOut`.
- Produces: `FieldFit::weights` gefüllt. `TransferWeights` wird geteilt in
  `std::vector<BoneWeights> BodyWeights(nifly::NifFile&, nifly::NiShape*, const std::vector<Vector3>& verts, const Assets&, const std::function<std::vector<PointIndex::Hit>(const Vector3&)>& near)` (leer, wenn nicht übertragbar) und das bisherige Schreiben. Dazu
  `std::vector<Vector3> GuardPose(const FieldGuard& g, const std::vector<Vector3>& points, const std::vector<BoneWeights>& weights, const std::vector<Vector3>& skin, const std::vector<BoneWeights>& skinWeights, const std::vector<nifly::Triangle>& tris, const FitPose& pose, const std::map<std::string, Vector3>& pivots, const std::vector<bool>& gone)`:
  Anhebung je Punkt in der Ruhelage. Der Schub entsteht in der Bewegung und wird mit `Posed::turn` zurückgerechnet.

- [ ] **Step 1: Tests schreiben**

```cpp
TEST(GuardPose_LiftComesBackToTheRestShape)   // Stoff über zwei Knochen, Haut mit anderer Gewichtung: vorher SkinThrough > 0 in der Bewegung, danach 0
TEST(GuardPose_NeverLiftsMoreThanHalfAUnit)   // unlösbarer Fall (Haut 3 durch): jede Anhebung <= 0.5
TEST(GuardPose_SingularTurnIsSkipped)         // gemischte Drehung mit Determinante nahe 0: endliche Werte
TEST(FitField_UnweightedShapeAndDuplicateNames)  // Form ohne Gewichte bleibt in Bewegungen stehen; zwei Formen gleichen Namens behalten je ihre eigenen Punkte
TEST(BodyWeights_FieldKeepsForeignBonesAndFour)  // eigener Rockknochen behält seinen Anteil, höchstens 4 Knochen, Summe 1
```

- [ ] **Step 2: Build** — erwartet: Übersetzungsfehler.
- [ ] **Step 3: Umsetzen.** Reihenfolge in `FitField`: Ruheform, Regler, Presets, Gewichte, Bewegungen (auf dem Preset, ohne Preset auf der Ruheform), zuletzt noch einmal 5 Runden Ruhe ohne Absenken. Die Grenze 0,5 gilt für Presets und Bewegungen zusammen. Bei `foldBreasts` laufen Haut und Rüstung durch `FoldBreasts`, bevor bewegt wird. `Convert` übernimmt `field->weights` statt `TransferWeights`.
- [ ] **Step 4: Build**, danach Schritt 8 aus Task 3 wiederholen (Fast unverändert). Erwartet: `0 failure(s)`, keine Unterschiede.
- [ ] **Step 5: Gewichte entscheiden.** `fitcheck` zweimal: einmal mit Feld-Gewichten, einmal mit den 8 nächsten Punkten. Verglichen wird die Summe von `newSkin` über alle Bewegungen und alle 15 Rüstungen. Sind die Feld-Gewichte nicht besser, werden sie samt ihrem Test wieder entfernt und `FieldFit::weights` kommt aus dem alten Weg. Beide Summen in die Commit-Nachricht.
- [ ] **Step 6: Commit** `feat(core): keep the skin under field-fitted armors in motion`

---

### Task 6: `ConvertMesh` teilen

**Files:** Modify `plugin/Pipeline.{h,cpp}`; Test `tests/test_pipeline.cpp`

**Interfaces — Produces (Namespace `UBEComp::Pipeline`):**

```cpp
struct Described {           // alles, was ohne Umrechnung feststeht
    std::string mesh;
    Logic::GenOutputs outs;
    std::filesystem::path source, material;
    Result result;           // outcome gesetzt, wenn es hier schon endet (NotLoose, AlreadyUbe, …)
    bool done = false;
};
Described Describe(const Env& env, const std::string& normalizedMesh);
struct Prepared {
    Described what;
    std::map<std::string, std::vector<std::filesystem::path>> tmp;  // "fast"/"field" -> Meshes, dann tri
    std::optional<ubeconv::FitScore> fast, field;
    std::string fieldNote;   // warum es Field nicht gibt: Fehlertext, "high heels", "head piece"
    bool excluded = false;   // High Heels, Kopfteil: stimmt bei der Wahl für das Outfit nicht mit
};
Prepared Prepare(const Env& env, Described d, const FieldRequest* field);  // nullptr: nur Fast, ohne Messung
Result Publish(const Env& env, Prepared&& p, bool useField);               // benennt um, löscht die andere Fassung
struct FieldRequest { std::vector<ubeconv::FitPreset> presets; };
```

`ConvertMesh` behält Signatur und Verhalten und ist danach `Describe` + Aktualitätsprüfung + `Prepare(nullptr)` + `Publish(false)`. Die Prüfung „aktuell“ bleibt vor dem Öffnen der Quelle.

- [ ] **Step 1: Tests schreiben**

```cpp
TEST(Prepare_LeavesOnlyTmpFilesUntilPublish)        // Testdaten: vor Publish keine .nif, danach 2 Meshes + 1 tri, keine .tmp
TEST(Prepare_FieldFailureKeepsFast)                 // assets->ref.tris.clear() nach dem Laden: fast da, field leer, fieldNote nicht leer, !excluded, Publish(true) nimmt Fast
TEST(Prepare_HighHeelsAndHeadPiecesGetNoField)      // Testdaten hh/s_shoes_1.nif: fieldNote == "high heels", excluded; Kopfteil: meiste Punkte über der Halsnaht (a.torso.neck)
```

- [ ] **Step 2: Build** — erwartet: Übersetzungsfehler.
- [ ] **Step 3: Umsetzen.** Je Fassung eigener Stempel, damit die `BODYTRI`-Pfade nicht zusammenfallen. Reihenfolge beim Veröffentlichen wie heute: tri, Meshes ab Index 1, zuletzt Mesh 0. `FitField` und `MeasureFit` laufen in `Guarded`. Bewertung je Variante, zusammengefasst mit `Worse`.
- [ ] **Step 4: Build** — erwartet: `0 failure(s)`, auch alle alten Pipeline-Tests ohne Änderung.
- [ ] **Step 5: Commit** `refactor(pipeline): split ConvertMesh so prebuild can choose between two fits`

---

### Task 7: Vergleichsbilder

**Files:** Create `tools/fit_compare.py`

**Interfaces**
- Consumes: Ausgaben von `fitcheck` (`<n>_fast.nif`, `<n>_field.nif`, `<n>_*_preset.nif`) und die Quelle aus `fitcheck.csv`.
- Produces: `blender -b --python tools/fit_compare.py -- <fitcheck-Ordner> <Bildordner> [<Name> …]` schreibt je Rüstung `<n>.png`: Spalten Original, Fast, Field, Field mit Preset; Zeilen ganze Figur vorn, ganze Figur hinten, Ausschnitt.

- [ ] **Step 1: Umsetzen.** Import über PyNifly, Workbench-Ansicht, Rückseiten wie im Spiel ausgeblendet. Der Ausschnitt richtet sich nach dem Hüllquader der Rüstungsformen, nicht nach festen Körperstellen. Zusammensetzen mit `bpy.data.images`, ohne weitere Pakete. Eine Datei, die nicht lädt, wird genannt und übersprungen.
- [ ] **Step 2: Prüfen.** Lauf über `build\fit\t4`. Erwartet: ein Bild je Rüstung, vier beschriftete Spalten; eines davon ansehen.
- [ ] **Step 3: Commit** `tools: side-by-side renders of two armor fits`

---

### Task 8: Einstellen am Referenzsatz, dann Halt

**Files:** Modify `core/Field.h` (nur Zahlen); Create `docs/measurements/field-fit.md`

- [ ] **Step 1: Voller `fitcheck`** nach `build\fit\t8`, mit Laufzeit je Rüstung.
- [ ] **Step 2: Einstellen.** Für jeden Verlust den Grund aus der CSV lesen und zuerst die Ursache klären, dann höchstens die Zahlen in `core/Field.h` ändern. Die Regeln in `FieldWins` werden nicht angepasst. Höchstens fünf Durchgänge.
- [ ] **Step 3: Bericht** `docs/measurements/field-fit.md`: je Rüstung alle Messwerte Fast und Field, Ergebnis und Grund, geänderte Zahlen alt und neu, Laufzeit und Hochrechnung auf alle Rüstungen. Dazu ein eigener Lauf über alle Teile der Ordner `armor\orcish` und `hmmworks\marika_the_eternal`: Wer gewinnt als Outfit, wer als Einzelteil. Die drei schlechtesten Ergebnisse ausdrücklich nennen.
- [ ] **Step 4: Build und Commit** `docs(measurements): field fit against today's fit on the reference armors`
- [ ] **Step 5: HALT.** Zahlen und Bilder an den Nutzer. Ziel: Gotha und mindestens sieben der zehn Proberüstungen gewinnen. Auch bei erreichtem Ziel geht es erst nach dem Ja des Nutzers weiter. Wird das Ziel verfehlt, wird nicht weiter ausgebaut.

---

### Task 9: `prebuild` wählt je Outfit

**Files:** Modify `plugin/Logic.{h,cpp}`, `cli/prebuild.cpp`, `cli/main.cpp`; Test `tests/test_logic.cpp`, `tests/test_pipeline.cpp`

**Interfaces**
- Consumes: Task 6, `FieldWins`, `ParsePresetArg`, `LoadFitPresets`.
- Produces (Namespace `UBEComp::Logic`):

```cpp
inline constexpr std::uint32_t kFieldVersion = 1;    // hochzählen, wenn sich Field oder die Auswahl ändert
struct FieldEntry { std::string output; std::uint32_t version = 0; std::string inputs; std::string picked; };
std::vector<FieldEntry> ParseFieldList(std::string_view text);           // "Ausgabe<TAB>Version<TAB>Prüfsumme<TAB>fast|field"
std::string FormatFieldList(const std::vector<FieldEntry>& entries);
std::string GroupOf(std::string_view normalizedMesh);                    // Ordner von StripPgDups(mesh)
std::string InputsKey(std::vector<std::string> parts);                   // sortiert, FNV-1a 64 Bit, 16 Hex-Stellen
bool FieldUpToDate(const FieldEntry* own, const std::string& inputs, bool ownFileIsNewest);
```

- [ ] **Step 1: Tests schreiben**

```cpp
TEST(FieldList_RoundTripAndMalformedLinesSkipped)
TEST(GroupOf_FolderWithoutPatcherPrefix)
    CHECK(GroupOf("_pgpatcher_dups\\1\\armor\\x\\boots_1.nif") == "armor\\x");  CHECK(GroupOf("helm.nif") == "");
TEST(InputsKey_OrderDoesNotMatterContentDoes)
TEST(FieldUpToDate_RebuildsWhenAnythingChanged)      // fehlend, Version 0, andere Prüfsumme, Spiel-Datei neuer: false; sonst true
TEST(FormatManifest_StillEightFields)                // Zeile hat 7 Tabs: das installierte Plugin verwirft andere Zeilen
TEST(Integration_Prebuild_GroupPicksOneFit)          // zwei Teile, bei einem Field künstlich schlechter: beide Fast
TEST(Integration_Prebuild_AbortLeavesOldFiles)       // Prepare ohne Publish, dann neuer Lauf: alte Dateien blieben, .tmp weg
```

- [ ] **Step 2: Build** — erwartet: Übersetzungsfehler.
- [ ] **Step 3: Umsetzen** (Spec „Wann neu gerechnet wird“):
  - `--fit field|fast` (Standard `field`), `--preset` mehrfach. Neu auch `--group <Text>`: nur Outfits, deren Ordner den Text enthält. `--only` fügt nur hinzu und schränkt nicht ein. Mit `fast` läuft der heutige Weg, geschrieben wird Version 0. Ohne Preset ein deutlicher Hinweis.
  - Aufgaben nach `GroupOf` ordnen. `inputs` je Gruppe aus Presets (Name, Größe, Zeit, Gewicht), beiden Torsos (Größe, Zeit) und den Quellen aller Teile (Ausgabe, Größe, Zeit).
  - Aktuell ist eine Gruppe nur, wenn jedes Teil in der eigenen Vorab-Liste passt und `FieldUpToDate` gilt. Die Liste des Spiels zählt dafür nicht. `ownFileIsNewest`: `Logic::PickGenerated` über alle Wurzeln nennt eine Datei, die unter `--out` liegt.
  - Field für die Gruppe nur, wenn jedes Teil mit Messung `FieldWins` besteht. Teile ohne Field (High Heels, Kopfteile, gescheiterte Umwandlung) stimmen nicht mit und bleiben bei Fast. Ein Teil, bei dem Field mit einer Ausnahme endet, hält die Gruppe bei Fast.
  - Erst alle Teile vorbereiten, dann veröffentlichen, dann `RemoveStale`, Manifest und `!UBEGen\UBEComp.prebuild.field` schreiben (über `.tmp`).
  - `prebuild.csv`: zusätzliche Spalten Gruppe, Fassung, Grund, alle Messwerte von Fast und Field.
- [ ] **Step 4: Build** — erwartet: `0 failure(s)`.
- [ ] **Step 5: Lauf außerhalb der Modliste.** `prebuild --out build\fit\prebuild --group armor\orcish --preset …:70`, zweimal. Erwartet: erster Lauf wandelt um, zweiter meldet alles als aktuell; mit Gewicht 60 wird neu gerechnet. In `E:\Modlists\NYA` ist danach keine Datei neuer als der Start des Laufs, außer wenn das Spiel selbst lief.
- [ ] **Step 6: Commit** `feat(prebuild): choose the better fit per outfit`

---

### Task 10: Doku und voller Lauf

**Files:** Modify `README.md`, `docs/STATUS.md`, `docs/TESTING-pending.md`

- [ ] **Step 1: README:** im Abschnitt „Converting before the game (prebuild)“ `--fit`, `--preset`, `--group`, die gemeinsame Wahl je Ordner, die Datei `UBEComp.prebuild.field` und `fitcheck` beschreiben. Sagen, dass das Spiel selbst weiter mit Fast rechnet.
- [ ] **Step 2: STATUS und TESTING-pending:** Stand und Prüfpunkte im Spiel: Gotha stehend, laufend, hockend; ein mehrteiliges Outfit; ein Outfit, das bei Fast blieb; Log sagt „up to date“ und baut nicht neu.
- [ ] **Step 3: Voller Lauf** über die ganze Spiel-Liste nach `build\fit\prebuild` im Hintergrund. Erwartet: Exit-Code 0, jede Aufgabe hat eine CSV-Zeile, keine `.tmp` übrig.
- [ ] **Step 4: Build, DLL-Prüfung** auf Benutzerpfade wie bei jedem Release, `privacy-check.sh` CLEAN, Commit `docs: field fit in prebuild`.
- [ ] **Step 5: Bericht an den Nutzer** mit Zahl der Field- und Fast-Outfits und Auffälligkeiten. Der Einbau in die Modliste ist ein eigener Schritt: Ja des Nutzers, Anmeldung bei der Projektleitung, MO2 und Spiel geschlossen.

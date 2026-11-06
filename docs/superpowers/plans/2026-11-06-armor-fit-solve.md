# Rüstungsanpassung durch Lösen (fit Solve) Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Der Vorab-Bau (`prebuild`, `dryrun`) passt umgewandelte Rüstungen mit einem Löser an den UBE-Körper an:
Form erhalten, Ziel auf der Haut, Zonen, nie in die Haut. In Phase 2 entstehen die Körpermorphs je Slider durch
erneutes Lösen.

**Architecture:**
- Neues Modul `core/Fit.cpp` mit der Klasse `FitSolver`, ARAP mit Eigen. Es nutzt `HeadSurface` als
  Closest-Point-Fläche für die 3BA-Referenz, die UBE-Referenz und die echte UBE-Haut.
- `Convert` wählt über `ConvertOptions::fit` zwischen dem heutigen Weg (`ReshapeOffset` + `LiftOffBody`) und dem
  Löser. Das Manifest merkt sich die Art in einer neunten Spalte.
- Die CLI bekommt `--fit`, `fitcheck` und `zones`.

**Tech Stack:** C++23, MSVC, CMake/Ninja, vcpkg (neu: `eigen3`), nifly, eigenes Test-Framework (`tests/check.h`).

**Spec:** `docs/superpowers/specs/2026-11-06-armor-fit-solve-design.md`

## Global Constraints

- **Plugin:**
  - Das Plugin im Spiel bleibt bei fit Fast. Solve läuft nur in `prebuild` und `dryrun`, mit `--fit solve`. Der
    Standard dort ist seit der Entscheidung des Nutzers vom 2026-11-06 Fast (Task 8 hatte Solve gesetzt).
  - `kConverterVersion` bleibt 20 (`plugin/Logic.h`).
- **Körper:** Der eingesetzte UBE-Körper und die Körperkopie werden nie verformt. Angepasst werden nur die
  Rüstungsformen.
- **Konstanten:** Alle Startwerte stehen als `inline constexpr` in `core/ubeconv.h`:

  | Konstante | Wert |
  |---|---|
  | `kSolveGap` | 0.25 |
  | `kInnerLayer` | 1.0 |
  | `kBindFull` | 1.0 |
  | `kBindReach` | 6.0 |
  | `kMaxActive` | 20 |
  | `kMaxSteps` | 50 |
  | `kStepTolerance` | 0.001 |
  | `kSeamDistance` | 0.001 |
  | `kSmoothBridge` | 40 |
  | `kSmoothCover` | 10 |
  | `kZoneWeaken` | 0.8 |

  Eine Änderung eines Startwerts braucht die Freigabe des Nutzers, mit Bildern.
- **Manifestzeile:** 9 Spalten, die neunte ist `fast` oder `solve`. Zeilen mit 6 oder 8 Spalten gelten als `fast`.
  - Ein Solve-Lauf baut eine `fast`-Zeile neu. Ein Fast-Lauf nimmt eine `solve`-Zeile als aktuell an.
- **Zonen:**
  - Sie liegen unter `data/SKSE/Plugins/UBEComp/zones/`: `zones.ini` (`[Zones]`, `<name>=bridge|cover`) und je
    Zone `<name>.txt` mit Zeilen `Index<TAB>Gewicht`.
  - Der Index zählt in `Assets::ube` (Torso, dann Hände, dann Füße).
  - Namen: `cleavage`, `underbust`, `buttcrease` (bridge) sowie `crotch`, `nipples`, `navel` (cover).
- **Fallback:** Bei einer Ausnahme im Löser, bei fehlenden Dreiecken der Referenz oder bei mehr als 65535
  Haut-Vertices rechnet diese eine Rüstung mit Fast. `ConvertReport::fit` sagt warum.
- **Repo-Regeln:**
  - Keine absoluten Benutzerpfade in Repo-Dateien.
  - Vor jedem Commit `sh tools/privacy-check.sh`, nur bei `CLEAN` committen.
  - Identität `-c user.name=dstNr -c user.email=325669717+dstNr@users.noreply.github.com`.
  - Der Commit-Text endet mit `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.
  - Backslash-Literale nie per Heredoc oder Python-Inline schreiben, nur mit Edit oder Write.
- **Bauen und testen:** Build-Skript des Projekts (vcvars64, `cmake --build build`,
  `ctest --test-dir build --output-on-failure`). `CHECK`-Fehler stehen auf stderr mit Datei:Zeile.
- **Einbau in die Instanz:** nur mit dem eigenen Ja des Nutzers in der Sitzung, bei `Test-InstanzBelegt` = False und
  nach der Ankündigung an die Projektleitung (Dateien, MD5 alt und neu, Rollback). DLL und CLI werden zusammen
  eingebaut: Eine alte DLL liest 9-spaltige Zeilen nicht.

## Abweichungen von der Spezifikation (Rulings)

1. `FitInput` bekommt zusätzlich `skin`, die echte UBE-Haut mit Dreiecken und Schnittmaske. Die harte Bedingung und
   die Zonen brauchen sie. Die Referenz kommt als `ref` (Assets::ref) plus `refUbe` statt `ref3ba`/`refUbe`, denn
   `ref.base` ist die 3BA-Form.
2. Punkte, die schon im 3BA-Original tiefer als `kLiftDepth` (3.0) in der Haut liegen, sind gewollt versteckt. Sie
   bekommen keine harte Bedingung, wie heute in `LiftOffBody`.
3. Über weggeschnittener Haut (`gone`) gilt keine harte Bedingung, wie heute in `LiftOffBody`.
4. Jeder Punkt hat eine winzige Bindung an seine Startlage (`kAnchor = 1e-6`). So bleibt das System bei Punkten ohne
   Bindung und ohne Kanten lösbar.
5. Weitere Startwerte, die die Spezifikation nicht nennt:
   - `kTargetStiffness = 10`, `kHardStiffness = 1e4`, `kSeamStiffness = 1e4`;
   - `kLayerGap = 0.05` (Mindestabstand zwischen gestapelten Lagen);
   - `kZoneFeather = 1.5` (weicher Zonenrand).
6. Die Zonen erzeugt ein CLI-Befehl `ubeconv-cli zones`, kein Skript in `tools/`. Er braucht den UBE-Körper aus
   `LoadAssets`. Die Bilder für den Nutzer entstehen über Blender aus seiner `.ply`-Ausgabe.

## Review Focus

1. Eine alte DLL liest die 9-spaltige Vorab-Liste nicht und wandelt alles neu um. Erwartet: Die neue DLL liest 6, 8
   und 9 Spalten. DLL und CLI werden nur zusammen eingebaut (Task 1, Task 10).
2. Ein Rüstungspunkt ohne Bindung und ohne Kanten (Umhangspitze weit weg, Formen ohne Dreiecke): Erwartet wird kein
   singuläres System und kein NaN. Der Punkt bleibt, wo er war (Task 3).
3. Ein Punkt jenseits einer offenen Kante der Referenz (Hals, Handgelenk): Erwartet wird ein endliches Ergebnis ohne
   Sprung (Task 3).
4. Gewollt versteckte Punkte tief im Körper und Punkte über weggeschnittener Haut werden nicht nach außen gerissen
   (Task 4).
5. Eine kaputte oder fehlende Zonendatei: Erwartet wird eine Warnung, die Zone entfällt, der Rest läuft (Task 6).

---

### Task 0: Voraussetzung (Haltepunkt, Ja des Nutzers)

- [ ] **Step 1:** Fragen, ob `prebuild` und `fix/tintswap-menu` in `main` gemergt werden. Ohne Ja hier anhalten.
- [ ] **Step 2:** Nach dem Ja mergen und `ctest` laufen lassen. Erwartet: alle Tests grün. Danach Branch
  `feature/fit-solve` von `main`.

### Task 1: Manifest mit Spalte `fit`

**Files:**
- Modify: `plugin/Logic.h` (`ManifestEntry`), `plugin/Logic.cpp` (`ParseManifest`, `FormatManifest`, `NeedsConversion`)
- Test: `tests/test_logic.cpp`

**Interfaces:**
- Produces: `ManifestEntry::solved` (`bool`, Standard `false`). Die Zeile endet mit `\tfast` oder `\tsolve`.
  `NeedsConversion(e, now)` ist zusätzlich wahr, wenn `now.solved && !e->solved`.

- [ ] **Step 1: Tests schreiben**

```cpp
TEST(Manifest_FitColumnDefaultsToFast) {
    const auto old = ParseManifest("!UBEGen\\a_1.nif\tarmor\\a_1.nif\t10\t20\t20\tok\t0\t0\n");
    CHECK(old.size() == 1 && !old[0].solved);
    const auto nine = ParseManifest("!UBEGen\\a_1.nif\tarmor\\a_1.nif\t10\t20\t20\tok\t0\t0\tsolve\n");
    CHECK(nine.size() == 1 && nine[0].solved);
    CHECK(ParseManifest("!UBEGen\\a_1.nif\tarmor\\a_1.nif\t10\t20\t20\tok\t0\t0\tother\n").empty());
    CHECK(FormatManifest(nine).ends_with("\tsolve\n"));
}
TEST(NeedsConversion_SolveRebuildsFastButNotTheOtherWay) {
    ManifestEntry fast{"o", "s", 1, 2, 20, true}, solve = fast;
    solve.solved = true;
    CHECK(NeedsConversion(&fast, solve));
    CHECK(!NeedsConversion(&solve, fast));
    CHECK(!NeedsConversion(&solve, solve));
}
```

Die Backslashes nur mit Edit oder Write schreiben.

- [ ] **Step 2:** Bauen. Erwartet: Kompilierfehler `solved` ist kein Member.
- [ ] **Step 3:** Implementieren. `ParseManifest` nimmt 6, 8 oder 9 Felder; das neunte muss `fast` oder `solve` sein,
  sonst wird die Zeile verworfen. `FormatManifest` schreibt immer 9 Spalten.
- [ ] **Step 4:** Bauen und testen. Erwartet: alles grün, auch die bestehenden Manifest- und Pipeline-Tests.
- [ ] **Step 5:** Commit `feat(manifest): ninth column fit (fast|solve); a solve run rebuilds fast entries`.

### Task 2: Eigen und Testnetze

**Files:**
- Modify: `vcpkg.json` (`"eigen3"` in `dependencies`), `CMakeLists.txt` (`find_package(Eigen3 CONFIG REQUIRED)`,
  `target_link_libraries(ubeconv PRIVATE Eigen3::Eigen)`, `core/Fit.cpp` in `ubeconv`, `tests/test_fit.cpp` in
  `ubeconv-tests`)
- Create: `tests/meshes.h`: `SphereMesh` aus `tests/test_headfit.cpp` hierher verschoben, dazu
  `Mesh GridMesh(int n, float step, const std::function<float(float, float)>& height)` (Gitter in x/y, z = height,
  Normalen nach +z).
- Create: `core/Fit.cpp` (vorerst nur die Includes und `namespace ubeconv {}`), `tests/test_fit.cpp`
- Modify: `tests/test_headfit.cpp` (nutzt `tests/meshes.h`)

- [ ] **Step 1:** Ein Test `GridMesh_HeightAndWinding` prüft:
  - `GridMesh(3, 1.0f, [](float, float) { return 2.0f; })` hat 9 Vertices, alle mit z = 2;
  - es hat 8 Dreiecke;
  - die Normale des ersten Dreiecks zeigt nach +z.
- [ ] **Step 2:** Bauen und testen. Erwartet: grün; die Headfit-Tests laufen unverändert.
- [ ] **Step 3:** Commit `build: eigen3 for the fit solver; shared test meshes`.

### Task 3: FitSolver: Form erhalten und Ziel auf der Haut

**Files:**
- Modify: `core/ubeconv.h` (Abschnitt `// ---- Fit Solve ----`), `core/Fit.cpp`
- Test: `tests/test_fit.cpp`

**Interfaces (Produces):**

```cpp
enum class Fit : std::uint8_t { Fast, Solve };
struct FitShape { std::string name; std::vector<Vector3> verts; std::vector<nifly::Triangle> tris; };
struct FitSkin { std::vector<Vector3> base; std::vector<nifly::Triangle> tris; std::vector<bool> gone; };  // global
enum class ZoneRule : std::uint8_t { Bridge, Cover };
struct Zone { std::string name; ZoneRule rule; std::vector<std::pair<std::uint32_t, float>> mask; };
struct ZoneSet { std::vector<Zone> zones; };
struct FitInput {
    std::vector<FitShape> shapes;      // global, as in the 3BA original
    const SliderBody* ref = nullptr;   // Assets::ref, base = 3BA, needs tris
    std::vector<Vector3> refUbe;       // ref.base + refSign * ref slider: the same topology on UBE
    const FitSkin* skin = nullptr;     // the real UBE skin (built torso, hands, feet)
    const ZoneSet* zones = nullptr;    // may be null
};
struct FitReport {
    std::size_t inside = 0;            // points under the skin after solving (hard condition left unmet)
    int iterations = 0, activeRounds = 0;
    float meanHeightError = 0, meanStretch = 0, maxStretch = 0;  // |h - target h|; |len/len0 - 1|
    double ms = 0;
};
class FitSolver {
public:
    explicit FitSolver(const FitInput& in);  // bindings, layers, seams, ARAP weights; throws std::invalid_argument
    std::vector<std::vector<Vector3>> Solve(const std::vector<Vector3>& refUbe, const FitSkin& skin,
                                            const std::vector<std::vector<Vector3>>* start, FitReport& report);
};
std::vector<std::vector<Vector3>> SolveFit(const FitInput& in, FitReport& report);  // FitSolver(in).Solve(in.refUbe, *in.skin, nullptr, report)
FitReport MeasureFit(const FitInput& in, const std::vector<std::vector<Vector3>>& result);  // without ms/iterations
```

**Algorithmus**, wie in der Spezifikation Abschnitt 2, Punkt 1 und 2:

- **Bindung:** Jeder Punkt wird mit `HeadSurface(ref.base, ref.tris).Bind(p, kBindFull, kBindReach)` an die
  3BA-Referenz gebunden.
  - Höhe h0 = `(p − P).dot(N)`. Dabei ist P der baryzentrische Punkt und N die normalisierte, baryzentrisch
    gemischte Vertexnormale. `Height` liefert an offenen Kanten NaN und wird deshalb nicht benutzt.
  - Bindungsgewicht = `smoothstep(follow)`.
- **Lage:** Eine Form ist innen, wenn ihr mittleres |h0| kleiner als `kInnerLayer` ist. Der Rang einer Form ist ihre
  Position nach mittlerem h0, aufsteigend.
- **Ziel:** P' + N' · h. P' und N' kommen aus `refUbe` über dasselbe Dreieck. h ist `kSolveGap` für innere Formen,
  sonst h0. Vertexnormalen werden flächengewichtet aus den Dreiecken gerechnet.
- **ARAP:**
  - Kotangensgewichte je Form, mindestens `1e-4`.
  - Lokal: Rotation je Vertex über SVD (`Eigen::JacobiSVD<Matrix3f>`, Reflexion korrigiert).
  - Global: `SimplicialLDLT` über `L + diag(kTargetStiffness · w + kAnchor)`, je Achse gelöst.
  - Die Zerlegung wird nur neu gerechnet, wenn sich die Diagonale ändert.
  - Abbruch nach `kMaxSteps` oder bei einer größten Bewegung unter `kStepTolerance`.

- [ ] **Step 1: Tests schreiben**
  - `SolveFit_KeepsEdgeLengthsOnASphere`:
    - Aufbau: `ref` ist eine Kugel mit r = 10 (`SphereMesh(10, 24, 48)`). `refUbe` ist dieselbe Kugel um 30° um z
      gedreht. Die Haut ist `refUbe`.
    - Ein Stoffstück: `SphereMesh(12, 24, 48)` ohne die Vertices mit z < 6. Mittlere Höhe 2, also eine äußere
      Lage.
    - Prüfung: `report.maxStretch < 0.02`. Jeder Punkt liegt höchstens 0.05 neben dem gedrehten Original.
  - `SolveFit_InnerLayerSitsAtTheGap`:
    - Aufbau: Referenz und Haut sind dieselbe Kugel mit r = 10, das Stoffstück liegt bei r = 10.6.
    - Prüfung: mittlere Höhe über der Haut `CHECK_NEAR(…, kSolveGap, 0.05f)`.
  - `SolveFit_IsolatedFarPointStays` (Review Focus 2):
    - Aufbau: eine Form ohne Dreiecke, ein Punkt bei (0, 0, 40).
    - Prüfung: Das Ergebnis ist endlich und höchstens 0.01 vom Start entfernt.
  - `SolveFit_PointBeyondAnOpenEdgeIsFinite` (Review Focus 3):
    - Aufbau: `SphereMesh(10, 24, 48, false, true)` als Referenz und Haut, ein Punkt bei (0, 0, −10.5) unter der
      offenen Kappe.
    - Prüfung: Das Ergebnis ist endlich.
- [ ] **Step 2:** Bauen. Erwartet: Kompilierfehler, `SolveFit` fehlt.
- [ ] **Step 3:** `FitSolver`, `SolveFit` und `MeasureFit` implementieren. Harte Bedingung, Lagenreihenfolge, Nähte
  und Zonen kommen in Task 4 bis 6.
- [ ] **Step 4:** Bauen und testen. Erwartet: die vier Tests grün, der Rest grün.
- [ ] **Step 5:** Commit `feat(fit): ARAP solver with skin targets (fit Solve, step 1)`.

### Task 4: Harte Bedingung und Lagenreihenfolge

**Files:** `core/Fit.cpp`, `tests/test_fit.cpp`

**Algorithmus**, wie in der Spezifikation Abschnitt 2, Punkt 4, mit Ruling 2 und 3:

- Nach jedem globalen Schritt wird jeder Punkt gegen `HeadSurface(skin.base, skin.tris)` geprüft.
- Ein Punkt kommt in die aktive Menge, wenn er in der Haut liegt (h < 0) oder zu einer inneren Form gehört und h kleiner
  als `kSolveGap` ist. Ausnahmen:
  - sein h0 war kleiner als −`kLiftDepth`;
  - ein Eckpunkt seines nächsten Hautdreiecks ist `gone`.
- Ein aktiver Punkt bekommt `kHardStiffness` auf Fußpunkt + N · `kSolveGap`. Aktive Punkte bleiben bis zum Ende aktiv.
- Eine neue Runde beginnt, solange neue Punkte aktiv werden, höchstens `kMaxActive` Runden.
- **Lagenreihenfolge:** Ein Punkt einer Form mit höherem Rang darf nicht tiefer liegen als die Höhe des nächsten Punkts
  einer Form mit niedrigerem Rang (`PointIndex`, gesucht im Umkreis 2.0) plus `kLayerGap`. Liegt er tiefer, wird er
  genauso aktiv gebunden, mit dieser Höhe.
- `report.inside` zählt am Ende die Punkte mit h < 0, ohne die Ausnahmen.

- [ ] **Step 1: Tests schreiben**
  - `SolveFit_NoPointInsideTheSkin`:
    - Aufbau: Die Referenz ist eine glatte Kugel mit r = 10. Die Haut ist dieselbe Kugel mit einem Höcker: Vertices
      mit z > 9 werden radial um `1.5 · (z − 9)` verschoben.
    - Das Stoffstück ist eine innere Lage bei r = 10.3.
    - Prüfung: `report.inside == 0`, und kein Punkt liegt tiefer als `kSolveGap − 0.02` über der Haut.
  - `SolveFit_KeepsLayerOrder`:
    - Aufbau: zwei innere Formen bei r = 10.3 (Rang 0) und r = 10.5 (Rang 1).
    - Prüfung: Für jeden Punkt der Rang-1-Form gilt: Höhe ≥ Höhe des nächsten Rang-0-Punkts + `kLayerGap` − 0.01.
  - `SolveFit_DeepHiddenPointsStayInside` (Review Focus 4):
    - Aufbau: ein Punkt bei r = 6.5 in einer Kugel mit r = 10.
    - Prüfung: Er bleibt innen (r < 8).
  - `SolveFit_NoPushOverCutSkin` (Review Focus 4):
    - Aufbau: Haut-Vertices mit z > 8 sind `gone`, ein Punkt bei (0, 0, 9.8).
    - Prüfung: `report.inside` zählt ihn nicht, und er wird nicht über r = 10 geschoben.
- [ ] **Step 2:** Testen. Erwartet: `NoPointInsideTheSkin` und `KeepsLayerOrder` schlagen fehl.
- [ ] **Step 3:** Implementieren.
- [ ] **Step 4:** Bauen und testen. Erwartet: alles grün.
- [ ] **Step 5:** Commit `feat(fit): never inside the skin, layers keep their order (active set)`.

### Task 5: Nähte

**Files:** `core/Fit.cpp`, `tests/test_fit.cpp`

- Punkte verschiedener Formen, die beim Start näher als `kSeamDistance` beieinanderliegen, werden mit
  `kSeamStiffness` gekoppelt: ein Laplace-Term zwischen den beiden Unbekannten.
- [ ] **Step 1:** Test `SolveFit_SeamStaysClosed` schreiben:
  - Aufbau: zwei Stoffhälften auf der Kugel mit r = 10, mit gemeinsamer Kante (doppelte Vertices). Hälfte A bei
    r = 10.4 (innen), Hälfte B bei r = 10.4 bis 11.6 (mittlere Höhe 1.0 → außen).
  - Prüfung: Jedes Nahtpaar ist nach dem Lösen weniger als `kSeamDistance` auseinander.
- [ ] **Step 2:** Testen. Erwartet: FAIL, die Hälften driften auseinander.
- [ ] **Step 3:** Implementieren.
- [ ] **Step 4:** Bauen und testen. Erwartet: alles grün.
- [ ] **Step 5:** Commit `feat(fit): seams between shapes stay closed`.

### Task 6: Zonen

**Files:** `core/ubeconv.h`, `core/Fit.cpp`, `tests/test_fit.cpp`

**Interfaces (Produces):**

```cpp
ZoneSet LoadZones(const std::filesystem::path& dir, std::vector<std::string>& warnings);  // zones.ini + <name>.txt
std::vector<Vector3> SmoothSkin(const FitSkin& skin, int steps);  // uniform Laplace, factor 0.5 per step, open edges fixed
```

- **Laden:**
  - Fehlt `zones.ini`: leeres Set mit einer Warnung.
  - Eine fehlende oder kaputte `<name>.txt` lässt nur diese Zone wegfallen, mit Warnung.
  - Gewichte werden auf 0 bis 1 begrenzt. Indizes außerhalb der Haut werden verworfen.
- **Wirkung**, wie in der Spezifikation Abschnitt 3:
  - Je Hautvertex gilt das größte Zonengewicht m und dessen Regel.
  - Für einen Punkt zählt m des nächsten Hautvertex.
  - Ist m > 0, liegt das Ziel einer inneren Form auf `SmoothSkin` (`kSmoothBridge` bzw. `kSmoothCover`) plus
    N · `kSolveGap`, gemischt mit dem Ziel aus Task 3 über m.
  - Das Bindungsgewicht wird mit `1 − kZoneWeaken · m` multipliziert.
  - Die harte Bedingung bleibt gegen die echte Haut.

- [ ] **Step 1: Tests schreiben**
  - `SolveFit_BridgesAGrooveInAZone`:
    - Aufbau: Die Haut ist `GridMesh(41, 0.5, …)` mit einer Rille: z = −2 für |x| < 1, sonst 0. Referenz und
      `refUbe` sind dieselbe Fläche. Das Stoffgitter liegt flach bei z = 0.25.
    - Ohne Zonen: Die Punkte über der Rillenmitte sinken unter z = −1.
    - Mit einer Bridge-Zone über die ganze Rille: Die Punkte über der Rillenmitte bleiben über z = −0.5.
  - `LoadZones_ReadsRulesAndSkipsBrokenFiles` (Review Focus 5):
    - Aufbau: In einem Temp-Ordner liegen `zones.ini` mit `a=bridge`, `b=cover` und `c=cover`, dazu `a.txt` mit
      `3\t0.5` und `b.txt` mit `x\ty`. `c.txt` fehlt.
    - Prüfung: genau eine Zone `a` mit Mask `{{3, 0.5f}}` und Regel Bridge, dazu zwei Warnungen.
- [ ] **Step 2:** Testen. Erwartet: FAIL bzw. Kompilierfehler.
- [ ] **Step 3:** Implementieren.
- [ ] **Step 4:** Bauen und testen. Erwartet: alles grün.
- [ ] **Step 5:** Commit `feat(fit): body zones bridge folds and cover bulges`.

### Task 7: Solve in Convert, mit Fallback

**Files:** `core/ubeconv.h` (`ConvertOptions`, `ConvertReport`), `core/Convert.cpp`, `tests/test_convert.cpp`

**Interfaces (Produces):**
- `ConvertOptions::fit` (`Fit`, Standard `Fit::Fast`)
- `ConvertOptions::zones` (`const ZoneSet*`, Standard `nullptr`)
- `ConvertReport::fit` (`std::string`: `"fast"`, `"solve"` oder `"fast (solve failed: …)"`)
- `ConvertReport::fitReport` (`FitReport`)

**Ablauf in `Convert`:**
- Bei Solve behalten die Rüstungsformen ihre Original-Vertices: kein `ReshapeOffset` für Rüstungsformen.
  Körperformen werden weiter umgeformt, für die Schnitte.
- Nach dem Schnitt (`gone`) wird `FitSkin` aus `skin.base` gebaut. Die Dreiecke kommen aus `a.torso`, `a.hands` und
  `a.feet`, verschoben um ihren Offset in `a.ube`.
- `SolveFit` ersetzt `LiftOffBody`.
- Bei einer Ausnahme, bei `a.ref.tris` leer oder bei mehr als 65535 Haut-Vertices rechnet diese Rüstung mit
  ReshapeOffset und LiftOffBody, wie heute.
- Die Morphs entstehen in Phase 1 weiter über `MorphsFor`.

- [ ] **Step 1: Tests schreiben**
  - `Integration_SolveCuirassHasNoPointInside`:
    - Aufbau wie `Integration_CuirassKeepsClearance`, mit `opt.fit = Fit::Solve`. Ohne `UBECOMP_TESTDATA` wird der
      Test übersprungen.
    - Prüfung: `r.fit == "solve"`, `r.fitReport.inside == 0`, Morphs vorhanden.
  - `Convert_SolveFallsBackWithoutReferenceTriangles`:
    - Aufbau: dasselbe mit einer Assets-Kopie, deren `ref.tris` geleert ist.
    - Prüfung: `r.fit` beginnt mit `"fast (solve failed"`.
- [ ] **Step 2:** Testen, mit gesetztem `UBECOMP_TESTDATA`. Erwartet: Kompilierfehler, dann FAIL.
- [ ] **Step 3:** Implementieren.
- [ ] **Step 4:** Bauen und testen. Erwartet: alles grün. Ohne Testdaten melden die Integrationstests „skipped“.
- [ ] **Step 5:** Commit `feat(convert): fit Solve replaces reshape and lift for armor shapes, falls back to Fast`.

### Task 8: Pipeline und CLI-Option `--fit`

**Files:** `plugin/Pipeline.h` und `.cpp` (`Env::fit`, `Env::zones`), `cli/mo2.h` und `cli/mo2.cpp` bzw. wo `MakeEnv`
steht, `cli/prebuild.cpp`, `cli/dryrun.cpp`, `cli/main.cpp` (Hilfetext), `tests/test_pipeline.cpp`

- **`Env`:**
  - `Env::fit` (`ubeconv::Fit`, Standard Fast) geht an `ConvertOptions::fit`.
  - `r.entry.solved` ist `true`, wenn `report.fit == "solve"` war, für beide Varianten.
- **`prebuild` und `dryrun`:**
  - `--fit fast|solve`, Standard `solve` (seit 2026-11-06 `fast`, Entscheidung des Nutzers).
  - Die Zonen werden über `env.resolve("SKSE/Plugins/UBEComp/zones/zones.ini")` gefunden und mit `LoadZones` geladen.
    Warnungen gehen auf stderr.
  - Die CSV bekommt am Ende die Spalten `fit` und `inside`.
- [ ] **Step 1:** Test `ConvertMesh_FitSolveMarksTheEntry` schreiben, nach dem Muster von
  `Integration_ConvertMeshPublishesBothVariantsAndSkipsAfter` (Testdaten nötig):
  - Mit `env.fit = Solve` gilt `r.entry.solved`.
  - Ein zweiter Lauf mit Fast und dem gespeicherten Eintrag ergibt `UpToDate`.
  - Ein Lauf mit Solve gegen einen Fast-Eintrag ergibt `Converted`.
- [ ] **Step 2:** Testen. Erwartet: FAIL.
- [ ] **Step 3:** Implementieren.
- [ ] **Step 4:** Bauen und testen. Erwartet: alles grün. Danach von Hand prüfen:
  - `ubeconv-cli dryrun … --only <Gotha> --fit solve` läuft und meldet `fit=solve`.
  - Beim Lauf ohne `--fit` erscheint ebenfalls `solve`.
- [ ] **Step 5:** Commit `feat(cli): --fit for prebuild and dryrun (default solve), zones from the mod data`.

### Task 9: Messbefehl `fitcheck`

**Files:** Create `cli/fitcheck.cpp`; Modify `cli/main.cpp`, `CMakeLists.txt` (`ubeconv-cli`-Quellen)

- **Aufruf:** `ubeconv-cli fitcheck <quelle.nif> (--mo2 <dir> --profile <name> | --data <dir> ...) [--fit fast|solve|both] [--preset <xml> --name <preset>]`
- **Ablauf:** wandelt `quelle.nif` in einen Temp-Ordner um, je gewählter Art.
- **Ausgabe:** eine Zeile je Art: `fit inside meanHeightError meanStretch maxStretch ms`. Grundlage ist `MeasureFit`
  über die Rüstungsformen der Ausgabe gegen die Haut.
- **Mit `--preset`** (`ReadPresets`):
  - Die Haut bekommt Σ Wert · Slider-Diff, die Rüstung Σ Wert · Morph aus der `.tri`.
  - Gezählt werden nur `inside` je Art, dazu die Zahl der Punkte in der Haut je Slider bei Wert 1, sortiert, die 10
    schlechtesten.
- **Ohne gemeinsame Topologie mit dem Original** (Fast schneidet nichts aus Rüstungsformen): Die Rüstungspunkte werden
  über den Formnamen und den Vertexindex zugeordnet.
- [ ] **Step 1:** Ein Testlauf von Hand mit Gotha:
  - Erwartet für `solve`: `inside` = 0, `maxStretch` < 0.2.
  - Erwartet für `fast`: eine Zeile mit Werten.
  - Das Ergebnis kommt ins Ledger.
- [ ] **Step 2:** Commit `feat(cli): fitcheck measures inside points, height error and stretch per fit`.

### Task 10: Zonen erzeugen (Haltepunkt, Freigabe des Nutzers)

**Files:** Create `cli/zones.cpp`; Modify `cli/main.cpp`, `CMakeLists.txt`; Create
`data/SKSE/Plugins/UBEComp/zones/*` (erst nach der Freigabe)

**Aufruf:** `ubeconv-cli zones (--mo2 … --profile … | --data …) --out <dir> [--ply <file>]`. Er schreibt `zones.ini` und
die sechs `.txt`. `--ply` schreibt die Haut mit Vertexfarbe gleich dem größten Zonengewicht für die Bilder.

**Begriffe:**
- Konkavität k_i = (Mittel der Nachbarn − v_i) · n_i.
- Brustgewicht = Summe der Gewichte auf `L/R Breast01–03`.
- Vorne heißt n.y < −0.5, hinten n.y > 0.3 (Skyrim: −y ist vorne).

**Startregeln** (Kern = Gewicht 1; Rand linear auf 0 über `kZoneFeather`, euklidisch):

| Zone | Kern |
|---|---|
| `cleavage` | \|x\| ≤ 3, vorne, k > 0, z zwischen dem tiefsten und dem höchsten Vertex mit Brustgewicht ≥ 0.3 |
| `underbust` | Brustgewicht 0.05–0.6, z unter dem gewichteten Brustschwerpunkt − 2, vorne, k > 0.02 |
| `buttcrease` | \|x\| ≤ 2.5, Gewicht auf `NPC L/R Butt` ≥ 0.1, hinten, k > 0 |
| `crotch` | Gewicht auf `NPC L/R Pussy02`, `Clitoral1` oder `VaginaB1` ≥ 0.05 |
| `nipples` | je Seite der vorderste Vertex (kleinstes y) mit Brustgewicht ≥ 0.5, Kern im Radius 1.5 |
| `navel` | unter den Vertices mit `NPC Belly` ≥ 0.3, \|x\| ≤ 1.5 und vorne der mit dem größten k, Kern im Radius 1.2 |

- [ ] **Step 1:** Befehl schreiben und laufen lassen. Erwartet: sechs Dateien, jede mit mehr als 0 Vertices.
  Vertexzahl je Zone ins Ledger.
- [ ] **Step 2:** Mit der Blender-MCP die `.ply` einfärben und je Zone von vorne, seitlich und hinten rendern. Die
  Bilder schickt `SendUserFile` dem Nutzer.
- [ ] **Step 3: Haltepunkt.** Freigabe oder Änderungswünsche des Nutzers abwarten. Änderungen gehen in die Kernregeln,
  dann zurück zu Step 1.
- [ ] **Step 4:** Nach der Freigabe die Dateien nach `data/SKSE/Plugins/UBEComp/zones/` legen.
- [ ] **Step 5:** Commit `feat(zones): generated UBE body zones, approved by the user`.

### Task 11: Referenzsatz (Haltepunkt, Urteil des Nutzers)

- [ ] **Step 1:** `dryrun --only` je Rüstung mit `--fit fast` und `--fit solve` in zwei Temp-Ordner. Rüstungen: Gotha,
  Blue String Bikini, Crude Steel, Cavaro, Shudad, Warlock Robes, Steel-Kürass. Alles unter `--out`, nichts in der
  Instanz.
- [ ] **Step 2:** `fitcheck` für jede Rüstung, als Tabelle ins Ledger.
- [ ] **Step 3:** Blender-Bilder alt gegen neu, von vorne, seitlich und hinten, an den Nutzer schicken.
- [ ] **Step 4: Haltepunkt.** Urteil abwarten. Wünscht der Nutzer Änderungen an Startwerten, mit Bildern
  nachweisen, dann zurück zu Step 1. Erst nach dem Ja geht es mit Phase 2 weiter.

### Task 12: Phase 2: Morphs je Slider durch Neulösen

**Files:** `core/ubeconv.h`, `core/Fit.cpp`, `core/Convert.cpp`, `tests/test_fit.cpp`

**Interfaces (Produces):**

```cpp
struct SliderFit { std::string slider; std::vector<SparseDiff> perShape; };  // global offsets per armor shape
std::vector<SliderFit> SolveSliderMorphs(FitSolver& solver, const FitInput& in,
                                         const std::vector<std::vector<Vector3>>& base,
                                         const std::map<std::string, SparseDiff>& skinSliders,  // index into skin.base
                                         const PointIndex& skinIndex, const std::vector<std::string>* only,
                                         FitReport& worst);
```

**Je Slider:**
- **Überspringen:** Kein Hautvertex im Umkreis `kBindReach` um die Rüstung bewegt sich um mehr als 1e-4.
- **Haut:** `skin_s` = `skin.base` + Diff.
- **Referenz:** `refUbe_s` = `refUbe` + `Blend(skinIndex.Query(refUbe[i]), diff)`.
- **Lösen:** `solver.Solve(refUbe_s, skin_s, &base, report)`.
- **Morph:** Lösung minus `base`; Einträge mit |d| > 1e-5.
- **`worst`:** das größte `inside` über alle Slider.

**In `Convert` (nur Solve):**
- Statt `MorphsFor` schreibt `SliderFit` die `.tri`, umgerechnet mit `OffsetToSkin`.
- Gibt `SolveSliderMorphs` eine Ausnahme aus, bleibt `MorphsFor` mit `ConvertReport::fit = "solve (morphs fast)"`.

- [ ] **Step 1: Tests schreiben**
  - `SolveSliderMorphs_FollowsAGrowingRegion`:
    - Aufbau: Haut und Referenz sind eine Kugel mit r = 10. Der Slider `Grow` schiebt Vertices mit z > 5 radial um
      +1. Das Stoffstück ist eine innere Lage über der ganzen Kugel.
    - Prüfung: Der Morph ist an Punkten mit z > 7 radial 1 ± 0.1 und an Punkten mit z < 2 kleiner als 0.05. Mit dem
      Morph addiert liegt kein Punkt in `skin_s`.
  - `SolveSliderMorphs_SkipsSlidersAwayFromTheArmor`:
    - Aufbau: Der Slider bewegt nur Vertices mit z < −8, das Stoffstück liegt bei z > 5.
    - Prüfung: Für diesen Slider gibt es kein Ergebnis.
- [ ] **Step 2:** Testen. Erwartet: Kompilierfehler.
- [ ] **Step 3:** Implementieren, zuerst in `Fit.cpp`, dann der Einbau in `Convert`.
- [ ] **Step 4:** Bauen und testen, auch `Integration_SolveCuirassHasNoPointInside`. Erwartet: alles grün, und die
  `.tri` hat Morphs für BaseShape und Cuirass.
- [ ] **Step 5:** Commit `feat(fit): body morphs by refitting per slider (phase 2)`.

### Task 13: `--sliders used` und Preset-Prüfung

**Files:** `cli/prebuild.cpp`, `cli/dryrun.cpp`, `plugin/Pipeline.h` (`Env::sliders`: `std::optional<std::vector<std::string>>`)

- `--sliders used`: Die Sliders kommen aus allen Presets in `CalienteTools\BodySlide\SliderPresets\*.xml` der
  Wurzeln (`ReadPresets`). Es zählen nur Werte ≠ 0, und nur Presets, deren Set den UBE-Körper nennt. Die Liste geht
  über `ConvertOptions` an `SolveSliderMorphs` (`only`).
- [ ] **Step 1:** Ein Lauf von Hand mit Gotha, mit und ohne `--sliders used`. Laufzeit und die Zahl der Morphs ins
  Ledger.
- [ ] **Step 2:** `fitcheck --preset` mit 2 bis 3 großen Presets aus der Liste, Ergebnis ins Ledger. Erwartet:
  `inside` bei Solve nicht schlechter als bei Fast, sonst als Befund an den Nutzer.
- [ ] **Step 3:** Commit `feat(cli): --sliders used limits the refit to sliders the presets use`.

### Task 14: Doku

**Files:** `docs/STATUS.md` (neuer Eintrag „Rüstungsanpassung durch Lösen“), `README.md` (Abschnitt prebuild:
`--fit`, `--sliders used`, `fitcheck`, `zones`, Zonenordner), `docs/TESTING.md` (Abschnitt Referenzsatz und
In-Game-Prüfpunkte)

- **In-Game-Prüfpunkte:**
  - Gotha, Bikini und Crude Steel nach einem Solve-Vorab-Lauf: keine Haut durch den Stoff, kein Schweben.
  - Brust- und Pofalte überspannt.
  - Mit dem Preset des Nutzers bewegen: kein Durchstechen.
- [ ] **Step 1:** Schreiben.
- [ ] **Step 2:** Commit `docs: fit Solve in STATUS, README and TESTING`.
- [ ] **Step 3:** Den Einbau nur nach den Regeln in Global Constraints anbieten: DLL und CLI zusammen, Ja des
  Nutzers, Ankündigung an die Projektleitung.

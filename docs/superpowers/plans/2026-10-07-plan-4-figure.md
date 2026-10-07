# Plan 4: Figur auf dem UBE-Körper (Spec D)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Im UBE-Modus wird die jeweils gesetzte 3BA- oder CBBE-Figur des Spielers laufend in UBE-Slider-Morphs umgerechnet und angewendet. Das gilt für OBody, RaceMenu und Preset-Mods.

**Architecture:**
- **Umrechnungstabelle:** Beim Spielstart baut ein Hintergrund-Thread aus den installierten BodySlide-Projekten eine Tabelle. Sie überträgt die 3BA-Slider über die Referenz `3BA to UBE 2.0` auf den UBE-Körper. Die Tabelle besteht aus `AᵀA` und `AᵀB`.
- **Beobachtung:** Im Hauptthread liest das Plugin etwa einmal pro Sekunde die Body-Morphs des Spielers über die SKEE-Schnittstelle.
- **Umrechnung:** Ändern sich die Werte, löst projiziertes Gauss-Seidel das begrenzte Ausgleichsproblem.
- **Ergebnis:** Die UBE-Werte stehen unter dem eigenen Schlüssel `UBEComp`. Die Mathematik liegt engine-frei in `core/`.

**Tech Stack:** wie Plan 2. Keine neue Abhängigkeit, der Löser ist selbst geschrieben.

**Spec:** `docs/superpowers/specs/2026-10-07-ube-comp-figure-design.md` (D).

## Global Constraints

- Alle Global Constraints aus Plan 1 und Plan 2 gelten:
  - GPL-3
  - Englisch für Persistentes
  - `dstNr`-Identität
  - `bash tools/privacy-check.sh` muss vor jedem Commit und Push genau `CLEAN` ausgeben
  - keine Testdaten im Repo, Testdaten liegen in `%USERPROFILE%\ubecomp-testdata`
  - keine absoluten Nutzerpfade in Repo-Dateien
  - Commits nur aus Bash, Trailer `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`
- **Der Mod muss in jeder Modliste funktionieren.** Keine Mod-Namen, Listen oder Pfade aus einer bestimmten Liste im Code.
  - Erlaubt sind nur die Paketpfade der Bodies selbst: UBE wie in Plan 1, 3BA mit `SliderSets/SE 3BBB Amazing.osp`, Set `CBBE 3BBB Body Amazing`, Shape `3BA`, wenn Task 1 das bestätigt.
  - Gesucht wird über die Data-Ansicht.
- Nur der Spieler, nur im UBE-Modus. Die 3BA-Morphs anderer Mods werden nie verändert. Geschrieben wird nur unter dem Schlüssel `UBEComp`.
- Fehlt die SKEE-Schnittstelle, das 3BA- oder UBE-Projekt oder die Referenz, ist die Funktion aus. Dazu gibt es eine Log-Zeile und keinen Absturz.
- Einstellungen in `UBEComp.ini`, Abschnitt `[Figure]`: `bEnabled`, `fRegularization`, `fMin`, `fMax`.
- Das Spiel darf nie wegen UBEComp abstürzen. Jede Engine-Schicht fängt Ausnahmen ab.
- **Tests im Spiel laufen in diesem Durchgang nicht.** Sie werden als Zeilen in `docs/TESTING.md` übernommen. Ein Task ist fertig bei `BUILD_OK` und bestandener Review.
- Build: PowerShell `cmd /c .\build.bat` im Worktree. Er baut, testet und gibt `BUILD_OK` aus.

## Abweichungen von der Spec (mit dem Plan festgelegt)

- **Kein eigener Hook auf das Schließen von RaceMenu.** Die Sekunden-Prüfung erfasst auch das. `BodySwap::Apply` und `ReapplySkin` stoßen die Prüfung direkt an.
- **Löser:** projiziertes Gauss-Seidel auf `AᵀA + λI` statt Vorab-Inverse plus Gradient. Das ist einfacher und gleich genau. Eine Umrechnung kostet bei etwa 400 UBE-Slidern einige Millisekunden statt Mikrosekunden. Die Spec bekommt in Task 1 diesen Stand.
- **Kalibrierung:** Die Presets werden mit ihren `big`-Werten (Gewicht 1) bewertet. Das sind die weiter ausgreifenden Werte.

## Dateistruktur

| Datei | Verantwortung |
|---|---|
| `core/ubeconv.h`, `core/Figure.cpp` | `BuildFigureTable`, `ConvertFigure`, `FigureError`, 3BA-Konstanten |
| `core/Formats.cpp` | `ReadPresets` (BodySlide-Preset-XML) |
| `tests/test_figure.cpp` | Tests für Tabelle, Löser und Preset-Leser |
| `cli/morphs.cpp`, `cli/main.cpp`, `cli/dryrun.cpp` | Kommando `morphs`; `Mo2Roots` wird geteilt |
| `plugin/Skee.h`, `plugin/Skee.cpp` | SKEE-Schnittstelle: eigene Deklarationen, Austausch |
| `plugin/Figure.h`, `plugin/Figure.cpp` | Tabelle bauen, beobachten, anwenden, löschen |
| `plugin/BodySwap.cpp`, `plugin/main.cpp` | Anbindung |
| `plugin/State.h`, `plugin/State.cpp`, `data/SKSE/Plugins/UBEComp.ini` | `[Figure]`-Einstellungen |
| `docs/research/engine-notes.md` | §11 (Task 1) |
| `docs/TESTING.md`, `README.md` | Prüfzeilen, Kalibrierergebnis, Nutzerhinweis und Grenze |

---

### Task 1: Recherche Morph-Werte und SKEE-Schnittstelle (Gate für Task 4 und 5)

**Files:**
- Modify: `docs/research/engine-notes.md` (neuer Abschnitt §11)
- Modify: `docs/superpowers/specs/2026-10-07-ube-comp-figure-design.md` (Abweichungen nachtragen)

**Interfaces:**
- Produces: §11.1 bis §11.5, jeweils mit Quelle (URL und Commit, Datei und Zeile). Fremder Quellcode wird gelesen, nie kopiert. Übernommen werden nur Fakten wie Methodenreihenfolge, Namen und Konstanten.

- [ ] **Step 1: Fragen beantworten**

§11.1 **BodySlide → RaceMenu-Morph:**
- Quelle: BodySlide-Quellcode, github.com/ousnius/BodySlide-and-Outfit-Studio, `Build Morphs` / TRI-Export.
- Fragen:
  - Welche Offsets enthält ein TRI-Morph pro Slider?
  - Bedeutet Morph-Wert 1.0 genau den OSD-Datensatz des Sliders?
  - Wie werden Slider mit getrennten `small`- und `big`-Datensätzen exportiert?
  - Liest `LoadSliderBody` (`core/Mesh.cpp`) bei mehreren `<Data>`-Einträgen eines Sliders die richtigen Offsets? Es führt alle Einträge in einer Map zusammen.
  - Wie setzt OBody NG (github.com/Aietos/OBody-NG) Preset-Werte in Morph-Werte um, also Prozent/100 und `small + (big − small)·Gewicht`?

§11.2 **SKEE-Schnittstelle:**
- Quelle: RaceMenu-Quellcode, github.com/expired6978/RaceMenu, `skee/IPluginInterface.h`, `skee/BodyMorphInterface.h`.
- Festzuhalten:
  - die Reihenfolge aller virtuellen Methoden von `IPluginInterface`, `IInterfaceMap` und `IBodyMorphInterface` in der Version, die auf 1.6.1170 läuft
  - die Visitor-Klassen
  - die Versionsnummer, ab der `VisitMorphValues` und `ClearBodyMorphKeys` da sind
- Abzugleichen mit der Deklaration in Task 4, Step 1. Weicht etwas ab, gilt §11.2, und Task 4 übernimmt das.

§11.3 **Austausch:**
- Empfängername (`"skee"`?), Nachrichtentyp `0x9E3779B9`, Aufbau der Nachricht.
- Zeitpunkt: `kPostPostLoad`?
- Ist der Aufruf von `VisitMorphValues`, `SetMorph`, `ClearBodyMorphKeys` und `ApplyBodyMorphs` aus einer SKSE-Task (Hauptthread) sicher?

§11.4 **3BA-Projekt:**
- Ist `CalienteTools\BodySlide\SliderSets\SE 3BBB Amazing.osp` mit Set `CBBE 3BBB Body Amazing` und Shape `3BA` der Pfad aus dem offiziellen 3BA-Paket (Nexus 30174)? Gibt es Paketvarianten mit anderem Namen?
- Befund aus einer großen Liste: 163 Slider, keiner `invert="true"`. Gemeinsame Namen mit dem UBE-Körper: `ForearmSize`, `NippleLength`, `PregnancyBelly`.

§11.5 **UBE-Slider `... n|p`:** Sind das zweiseitige Slider, bei denen negative Morph-Werte sinnvoll sind? Der Plan setzt für sie die Grenzen `[-fMax, fMax]`.

- [ ] **Step 2: Spec nachtragen**

In `2026-10-07-ube-comp-figure-design.md` ändern:
- Abschnitt „1. Umrechnungstabelle“: Löser ist projiziertes Gauss-Seidel auf `AᵀA + λI`, Kosten einige Millisekunden pro Umrechnung.
- Abschnitt „2. Beobachten“: Das Schließen von RaceMenu fängt die Sekunden-Prüfung ab.
- Abschnitt „4. Kalibrierung“: Bewertet wird mit den `big`-Werten.

- [ ] **Step 3: Commit**

```bash
bash tools/privacy-check.sh
git add docs/research/engine-notes.md docs/superpowers/specs/2026-10-07-ube-comp-figure-design.md
git commit -m "docs(research): BodySlide morph values and the SKEE body morph interface"
```

---

### Task 2: Umrechnung in `core`

**Files:**
- Modify: `core/ubeconv.h`
- Create: `core/Figure.cpp`
- Create: `tests/test_figure.cpp`
- Modify: `CMakeLists.txt` (`core/Figure.cpp` in `ubeconv`, `tests/test_figure.cpp` in `ubeconv-tests`)

**Interfaces:**
- Consumes: `SliderBody`, `SparseDiff`, `PointIndex`, `Blend` (vorhanden). §11.1 und §11.5.
- Produces:
  - `ubeconv::FigureOptions{float regularization; float lo; float hi; std::size_t k;}`
  - `ubeconv::FigureTable{ube, src, h, c, lo, hi, transferred}`
  - `FigureTable BuildFigureTable(const SliderBody& ube, const SliderBody& src, const SliderBody& ref, const SparseDiff& refOffsets, float refSign, const FigureOptions&)`
  - `std::map<std::string, float> ConvertFigure(const FigureTable&, const std::map<std::string, float>& input, int iterations = 200)`
  - `FigureErrorStat FigureError(const FigureTable&, const SliderBody& ube, const std::map<std::string, float>& input, const std::map<std::string, float>& output)`
  - die Konstanten `k3BAOsp`, `k3BASet`, `k3BAShape`

- [ ] **Step 1: Failing tests** (`tests/test_figure.cpp`)

```cpp
#include "check.h"
#include "ubeconv.h"

using namespace ubeconv;

namespace {
    // Four far-apart vertices; the reference is the identity (same points, no offsets).
    SliderBody Body(std::map<std::string, SparseDiff> sliders) {
        SliderBody b;
        b.base = {{0, 0, 0}, {10, 0, 0}, {0, 10, 0}, {0, 0, 10}};
        b.normals.assign(4, Vector3(0, 0, 1));
        b.sliders = std::move(sliders);
        return b;
    }

    FigureTable Table(const SliderBody& ube, const SliderBody& src) {
        FigureOptions o;
        o.regularization = 1e-6f;
        const auto ref = Body({});
        return BuildFigureTable(ube, src, ref, {}, 1.0f, o);
    }

    float Get(const std::map<std::string, float>& m, const std::string& k) {
        const auto it = m.find(k);
        return it == m.end() ? 0.0f : it->second;
    }
}

TEST(Figure_SameShapeMapsOneToOne) {
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}, {"U2", {{1, Vector3(0, 1, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto t = Table(ube, src);
    const auto out = ConvertFigure(t, {{"S1", 0.5f}});
    CHECK_NEAR(Get(out, "U1"), 0.5f, 1e-3f);
    CHECK(!out.contains("U2"));
    const auto err = FigureError(t, ube, {{"S1", 0.5f}}, out);
    CHECK(err.max < 1e-3f);
}

TEST(Figure_BoundsHold) {
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto out = ConvertFigure(Table(ube, src), {{"S1", 3.0f}});
    CHECK_NEAR(Get(out, "U1"), 1.0f, 1e-6f);  // default hi = 1
}

TEST(Figure_TwoSidedSliderGoesNegative) {
    const auto ube = Body({{"Size n|p", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(-1, 0, 0)}}}});
    const auto out = ConvertFigure(Table(ube, src), {{"S1", 0.5f}});
    CHECK_NEAR(Get(out, "Size n|p"), -0.5f, 1e-3f);
}

TEST(Figure_SharedNameIsNotCountedTwice) {
    // The UBE body has "S1" itself: the input already acts on it directly.
    const auto ube = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto out = ConvertFigure(Table(ube, src), {{"S1", 0.5f}});
    CHECK(std::abs(Get(out, "S1")) < 1e-3f);
}

TEST(Figure_UbeOnlyInputIsLeftAlone) {
    // A UBE slider the user set in RaceMenu is not 3BA input and is not subtracted.
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto out = ConvertFigure(Table(ube, src), {{"S1", 0.5f}, {"U1", 0.3f}});
    CHECK_NEAR(Get(out, "U1"), 0.5f, 1e-3f);
}

TEST(Figure_NoInputNoMorphs) {
    const auto ube = Body({{"U1", {{0, Vector3(1, 0, 0)}}}});
    const auto src = Body({{"S1", {{0, Vector3(1, 0, 0)}}}});
    const auto t = Table(ube, src);
    CHECK(ConvertFigure(t, {}).empty());
    CHECK(ConvertFigure(t, {{"Unknown", 1.0f}}).empty());
}

TEST(ReadPresets_BigAndSmallValues) {
    const auto file = std::filesystem::temp_directory_path() / "ubeconv_presets.xml";
    {
        std::ofstream out(file);
        out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<SliderPresets>\n"
               "  <Preset name=\"P\" set=\"CBBE 3BBB Body Amazing\">\n"
               "    <Group name=\"3BA\"/>\n"
               "    <SetSlider name=\"Breasts\" size=\"small\" value=\"20\"/>\n"
               "    <SetSlider name=\"Breasts\" size=\"big\" value=\"40\"/>\n"
               "  </Preset>\n</SliderPresets>\n";
    }
    const auto presets = ReadPresets(file);
    CHECK(presets.size() == 1);
    CHECK(presets[0].name == "P");
    CHECK(presets[0].set == "CBBE 3BBB Body Amazing");
    CHECK_NEAR(presets[0].small.at("Breasts"), 0.2f, 1e-6f);
    CHECK_NEAR(presets[0].big.at("Breasts"), 0.4f, 1e-6f);
    std::filesystem::remove(file);
}
```
Includes am Dateianfang ergänzen: `<filesystem>`, `<fstream>`, `<cmath>`.

Run: `cmd /c .\build.bat`. Expected: Build-Fehler, `BuildFigureTable` ist nicht deklariert.

- [ ] **Step 2: Deklarationen** (`core/ubeconv.h`)

Unter `std::vector<OspSet> ReadOsp(...)`:
```cpp
// ---- BodySlide presets (SliderPresets\*.xml) ----
struct BodyPreset {
    std::string name, set;
    std::map<std::string, float> small, big;  // slider -> value / 100
};
std::vector<BodyPreset> ReadPresets(const std::filesystem::path& file);
```
Vor dem Namespace-Ende:
```cpp
// ---- Figure: 3BA body morphs -> UBE body morphs (Spec D) ----
// The 3BA body as the official 3BA package installs it (engine notes §11.4).
inline constexpr const char* k3BAOsp = "SliderSets/SE 3BBB Amazing.osp";
inline constexpr const char* k3BASet = "CBBE 3BBB Body Amazing";
inline constexpr const char* k3BAShape = "3BA";

struct FigureOptions {
    float regularization = 0.01f;  // lambda relative to the mean diagonal of A^T A
    float lo = 0.0f;               // UBE slider bounds; "n|p" sliders get [-hi, hi] (engine notes §11.5)
    float hi = 1.0f;
    std::size_t k = 8;             // neighbours for the transfer through the reference
};
struct FigureTable {
    std::vector<std::string> ube;  // UBE slider names, sorted
    std::vector<std::string> src;  // 3BA slider names, sorted
    std::vector<double> h;         // ube x ube, row-major: A^T A + lambda I
    std::vector<double> c;         // ube x src, row-major: A^T B
    std::vector<float> lo, hi;     // per UBE slider
    // 3BA sliders as offsets on the UBE body's vertices; only FigureError needs them, the plugin clears them.
    std::map<std::string, SparseDiff> transferred;
};
// `ube`: the UBE torso; `src`: the 3BA body; `ref`, `refOffsets`, `refSign`: the "3BA to UBE" reference as in Assets.
FigureTable BuildFigureTable(const SliderBody& ube, const SliderBody& src, const SliderBody& ref, const SparseDiff& refOffsets,
                             float refSign, const FigureOptions& options);
// `input`: morph name -> value summed over all keys but the plugin's own; only 3BA slider names count.
// Returns the values to set under the plugin's own key: the UBE slider totals, minus the input for names
// the UBE body has itself (those already act directly). Values below 1e-4 are left out.
std::map<std::string, float> ConvertFigure(const FigureTable& table, const std::map<std::string, float>& input, int iterations = 200);
struct FigureErrorStat {
    float mean = 0.0f;         // per UBE vertex, game units
    float max = 0.0f;
    std::size_t atBound = 0;   // UBE sliders whose total sits on a bound
};
FigureErrorStat FigureError(const FigureTable& table, const SliderBody& ube, const std::map<std::string, float>& input,
                            const std::map<std::string, float>& output);
```

- [ ] **Step 3: `core/Figure.cpp`**

```cpp
#include "ubeconv.h"

#include <algorithm>
#include <cmath>

namespace ubeconv {

namespace {
    bool TwoSided(const std::string& name) { return name.find("n|p") != std::string::npos; }
    bool Has(const std::vector<std::string>& sorted, const std::string& name) { return std::ranges::binary_search(sorted, name); }
}

FigureTable BuildFigureTable(const SliderBody& ube, const SliderBody& src, const SliderBody& ref, const SparseDiff& refOffsets,
                             float refSign, const FigureOptions& o) {
    FigureTable t;
    for (const auto& [name, diff] : ube.sliders)
        if (!diff.empty()) t.ube.push_back(name);
    std::vector<const SparseDiff*> srcDiffs;
    for (const auto& [name, diff] : src.sliders) {
        if (diff.empty()) continue;
        t.src.push_back(name);
        srcDiffs.push_back(&diff);
    }

    // A UBE vertex's 3BA-space position: the unmoved reference blended over its neighbours in the moved one.
    std::vector<Vector3> moved = ref.base;
    for (const auto& [i, d] : refOffsets)
        if (i < moved.size()) moved[i] += d * refSign;
    const PointIndex movedIndex(moved);
    const PointIndex srcIndex(src.base);
    std::vector<SparseDiff*> out;
    for (const auto& name : t.src) out.push_back(&t.transferred[name]);
    for (std::uint32_t u = 0; u < ube.base.size(); ++u) {
        Vector3 p;
        for (const auto& h : movedIndex.Query(ube.base[u], o.k)) p += ref.base[h.index] * h.weight;
        const auto hits = srcIndex.Query(p, o.k);
        for (std::size_t k = 0; k < srcDiffs.size(); ++k) {
            const auto d = Blend(hits, *srcDiffs[k]);
            if (d.length() > 1e-6f) (*out[k])[u] = d;
        }
    }

    // Normal equations, accumulated per vertex over the sliders that move it.
    const std::size_t n = t.ube.size(), m = t.src.size();
    std::vector<std::vector<std::pair<std::uint32_t, Vector3>>> a(ube.base.size()), b(ube.base.size());
    for (std::uint32_t j = 0; j < n; ++j)
        for (const auto& [v, d] : ube.sliders.at(t.ube[j]))
            if (v < a.size()) a[v].emplace_back(j, d);
    for (std::uint32_t k = 0; k < m; ++k)
        for (const auto& [v, d] : *out[k]) b[v].emplace_back(k, d);
    t.h.assign(n * n, 0.0);
    t.c.assign(n * m, 0.0);
    for (std::size_t v = 0; v < a.size(); ++v) {
        for (const auto& [i, di] : a[v]) {
            for (const auto& [j, dj] : a[v]) t.h[i * n + j] += di.dot(dj);
            for (const auto& [k, dk] : b[v]) t.c[i * m + k] += di.dot(dk);
        }
    }
    double diag = 0.0;
    for (std::size_t i = 0; i < n; ++i) diag += t.h[i * n + i];
    const double lambda = n ? o.regularization * diag / static_cast<double>(n) : 0.0;
    for (std::size_t i = 0; i < n; ++i) t.h[i * n + i] += lambda;
    for (const auto& name : t.ube) {
        t.lo.push_back(TwoSided(name) ? -o.hi : o.lo);
        t.hi.push_back(o.hi);
    }
    return t;
}

std::map<std::string, float> ConvertFigure(const FigureTable& t, const std::map<std::string, float>& input, int iterations) {
    const std::size_t n = t.ube.size(), m = t.src.size();
    std::vector<double> v(m, 0.0);
    bool any = false;
    for (std::size_t k = 0; k < m; ++k) {
        if (const auto it = input.find(t.src[k]); it != input.end()) {
            v[k] = it->second;
            any = any || it->second != 0.0f;
        }
    }
    std::map<std::string, float> result;
    if (!any) return result;
    std::vector<double> rhs(n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t k = 0; k < m; ++k) rhs[i] += t.c[i * m + k] * v[k];
    // ponytail: projected Gauss-Seidel, O(n^2) per sweep with n ~ 400 UBE sliders; warm-start from the last
    // result if a figure mod that changes morphs every frame makes this show up.
    std::vector<double> x(n, 0.0);
    for (int it = 0; it < iterations; ++it) {
        for (std::size_t i = 0; i < n; ++i) {
            const double hii = t.h[i * n + i];
            if (hii <= 0.0) continue;
            double r = rhs[i];
            for (std::size_t j = 0; j < n; ++j)
                if (j != i) r -= t.h[i * n + j] * x[j];
            x[i] = std::clamp(r / hii, static_cast<double>(t.lo[i]), static_cast<double>(t.hi[i]));
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        auto w = static_cast<float>(x[i]);
        if (Has(t.src, t.ube[i])) {
            if (const auto it = input.find(t.ube[i]); it != input.end()) w -= it->second;
        }
        if (std::abs(w) > 1e-4f) result[t.ube[i]] = w;
    }
    return result;
}

FigureErrorStat FigureError(const FigureTable& t, const SliderBody& ube, const std::map<std::string, float>& input,
                            const std::map<std::string, float>& output) {
    FigureErrorStat s;
    std::vector<Vector3> diff(ube.base.size());
    for (std::size_t i = 0; i < t.ube.size(); ++i) {
        const auto& name = t.ube[i];
        float total = 0.0f;
        if (const auto it = output.find(name); it != output.end()) total += it->second;
        if (Has(t.src, name)) {
            if (const auto it = input.find(name); it != input.end()) total += it->second;
        }
        if (total == 0.0f) continue;
        if (total <= t.lo[i] + 1e-4f || total >= t.hi[i] - 1e-4f) ++s.atBound;
        for (const auto& [v, d] : ube.sliders.at(name))
            if (v < diff.size()) diff[v] += d * total;
    }
    for (const auto& [name, value] : input) {
        const auto it = t.transferred.find(name);
        if (it == t.transferred.end()) continue;
        for (const auto& [v, d] : it->second) diff[v] -= d * value;
    }
    double sum = 0.0;
    for (const auto& d : diff) {
        const float len = d.length();
        sum += len;
        s.max = std::max(s.max, len);
    }
    if (!diff.empty()) s.mean = static_cast<float>(sum / static_cast<double>(diff.size()));
    return s;
}

}  // namespace ubeconv
```
Falls §11.1 zeigt, dass Morph-Wert 1.0 nicht dem OSD-Datensatz entspricht, wird die Skalierung beim Aufbau von `transferred` und `a` entsprechend angepasst und im Report begründet. Die Tests bleiben gleich.

- [ ] **Step 4: `ReadPresets`** (`core/Formats.cpp`, nach `ReadOsp`)

```cpp
std::vector<BodyPreset> ReadPresets(const std::filesystem::path& file) {
    FILE* fp = _wfopen(file.c_str(), L"rb");
    if (!fp) throw std::runtime_error("cannot open " + PathText(file));
    tinyxml2::XMLDocument doc;
    const auto err = doc.LoadFile(fp);
    std::fclose(fp);
    if (err != tinyxml2::XML_SUCCESS) throw std::runtime_error("invalid XML: " + PathText(file));
    const auto* root = doc.FirstChildElement("SliderPresets");
    if (!root) throw std::runtime_error("no SliderPresets: " + PathText(file));
    std::vector<BodyPreset> presets;
    for (auto* e = root->FirstChildElement("Preset"); e; e = e->NextSiblingElement("Preset")) {
        BodyPreset p;
        if (const char* a = e->Attribute("name")) p.name = a;
        if (const char* a = e->Attribute("set")) p.set = a;
        for (auto* s = e->FirstChildElement("SetSlider"); s; s = s->NextSiblingElement("SetSlider")) {
            const char* name = s->Attribute("name");
            const char* size = s->Attribute("size");
            if (!name || !size) continue;
            const float value = s->FloatAttribute("value") / 100.0f;
            (std::string_view(size) == "small" ? p.small : p.big)[name] = value;
        }
        presets.push_back(std::move(p));
    }
    return presets;
}
```

`CMakeLists.txt`: `core/Figure.cpp` unter `core/Compare.cpp` in `ubeconv`, `tests/test_figure.cpp` in `ubeconv-tests`. Falls Plan 3 schon `core/UVMatch.cpp` / `tests/test_uvmatch.cpp` eingetragen hat, kommen die neuen Zeilen dahinter.

- [ ] **Step 5: Tests laufen lassen**

Run: `cmd /c .\build.bat`
Expected: `PASS Figure_...` (6×), `PASS ReadPresets_BigAndSmallValues`, `0 failure(s)`, `BUILD_OK`.

- [ ] **Step 6: Commit**

```bash
bash tools/privacy-check.sh
git add core/ubeconv.h core/Figure.cpp core/Formats.cpp tests/test_figure.cpp CMakeLists.txt
git commit -m "feat(core): convert 3BA body morphs to UBE slider morphs"
```

---

### Task 3: CLI-Kommando `morphs` und Kalibrierung

**Files:**
- Create: `cli/morphs.cpp`
- Modify:
  - `cli/dryrun.cpp` (`Mo2Roots` aus dem anonymen Namespace nehmen)
  - `cli/main.cpp`
  - `CMakeLists.txt` (`cli/morphs.cpp` in `ubeconv-cli`)
  - `docs/TESTING.md`
  - `data/SKSE/Plugins/UBEComp.ini`

**Interfaces:**
- Consumes: Task 2, `LoadAssets`, `LoadSliderBody`, `Mo2Roots`.
- Produces:
  - `ubeconv-cli morphs --mo2 <instance> --profile <name> --data <game Data> --out <csv> [--extra <dir> ...] [--reg R] [--min L] [--max H]`
  - CSV-Kopfzeile `file,preset,set,inputs,meanError,maxError,atBound`
  - eine Abschlusszeile auf stdout
  - kalibrierte Standardwerte für `[Figure]`

- [ ] **Step 1: `Mo2Roots` teilen**

In `cli/dryrun.cpp` die Funktion `Mo2Roots` unverändert vor `namespace {` verschieben (also nicht mehr intern). `Utf8Path` bleibt im anonymen Namespace. Wenn `Mo2Roots` es braucht, wandert die Funktion mit, direkt danach unterhalb des anonymen Namespace oder mit eigener Vorwärtsdeklaration.

- [ ] **Step 2: `cli/morphs.cpp`**

```cpp
// Calibration for Spec D: converts every 3BA/CBBE BodySlide preset of an MO2 profile and reports the fit.
#include "ubeconv.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using namespace ubeconv;

std::vector<fs::path> Mo2Roots(const fs::path& mo2, const std::string& profile, const fs::path& gameData);  // dryrun.cpp

namespace {
    std::string Quote(const std::string& s) {
        std::string q = "\"";
        for (const char c : s) q += c == '"' ? std::string("\"\"") : std::string(1, c);
        return q + "\"";
    }
}

int Morphs(int argc, char** argv) {
    fs::path mo2, gameData, out;
    std::string profile;
    std::vector<fs::path> data;  // --extra folders first, above every mod
    FigureOptions opt;
    for (int i = 2; i + 1 < argc; i += 2) {
        if (!std::strcmp(argv[i], "--mo2")) mo2 = argv[i + 1];
        else if (!std::strcmp(argv[i], "--profile")) profile = argv[i + 1];
        else if (!std::strcmp(argv[i], "--data")) gameData = argv[i + 1];
        else if (!std::strcmp(argv[i], "--out")) out = argv[i + 1];
        else if (!std::strcmp(argv[i], "--extra")) data.emplace_back(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--reg")) opt.regularization = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--min")) opt.lo = std::stof(argv[i + 1]);
        else if (!std::strcmp(argv[i], "--max")) opt.hi = std::stof(argv[i + 1]);
        else throw std::runtime_error(std::string("unknown option ") + argv[i]);
    }
    if (mo2.empty() || profile.empty() || gameData.empty() || out.empty())
        throw std::runtime_error("morphs needs --mo2, --profile, --data and --out");
    for (auto& r : Mo2Roots(mo2, profile, gameData)) data.push_back(std::move(r));
    std::vector<fs::path> bodySlide;
    for (const auto& r : data) bodySlide.push_back(r / "CalienteTools" / "BodySlide");

    const auto start = std::chrono::steady_clock::now();
    const auto assets = LoadAssets(bodySlide);
    const auto src = LoadSliderBody(bodySlide, k3BAOsp, k3BASet, k3BAShape);
    const auto table = BuildFigureTable(assets->torso, src, assets->ref, assets->ref.sliders.at(assets->refSlider),
                                        assets->refSign, opt);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("table: %zu 3BA sliders -> %zu UBE sliders, %.1f s\n", table.src.size(), table.ube.size(), seconds);

    std::ofstream csv(out);
    if (!csv) throw std::runtime_error("cannot write " + PathText(out));
    csv << "file,preset,set,inputs,meanError,maxError,atBound\n";
    std::set<fs::path> seen;  // first root wins, as in the game's Data view
    std::size_t count = 0;
    double meanSum = 0.0;
    float worst = 0.0f;
    for (const auto& r : bodySlide) {
        std::error_code ec;
        for (const auto& e : fs::directory_iterator(r / "SliderPresets", ec)) {
            if (e.path().extension() != ".xml" || !seen.insert(e.path().filename()).second) continue;
            std::vector<BodyPreset> presets;
            try {
                presets = ReadPresets(e.path());
            } catch (const std::exception& ex) {
                std::fprintf(stderr, "skip %s: %s\n", PathText(e.path().filename()).c_str(), ex.what());
                continue;
            }
            for (const auto& p : presets) {
                std::map<std::string, float> input;
                for (const auto& [name, value] : p.big)
                    if (std::ranges::binary_search(table.src, name)) input[name] = value;
                if (input.empty()) continue;
                const auto output = ConvertFigure(table, input);
                const auto err = FigureError(table, assets->torso, input, output);
                csv << Quote(PathText(e.path().filename())) << ',' << Quote(p.name) << ',' << Quote(p.set) << ','
                    << input.size() << ',' << err.mean << ',' << err.max << ',' << err.atBound << '\n';
                ++count;
                meanSum += err.mean;
                worst = std::max(worst, err.max);
            }
        }
    }
    std::printf("%zu presets, mean error %.4f, worst %.4f\n", count, count ? meanSum / count : 0.0, worst);
    return 0;
}
```

`cli/main.cpp`:
- `int Morphs(int argc, char** argv);  // morphs.cpp` neben der `DryRun`-Deklaration.
- Usage-Zeile `"  ubeconv-cli morphs --mo2 <instance> --profile <name> --data <game Data> --out <csv> [--extra <dir> ...] [--reg R] [--min L] [--max H]\n"`.
- Im Dispatch unter `if (cmd == "dryrun") return DryRun(argc, argv);` die Zeile `if (cmd == "morphs") return Morphs(argc, argv);`.

`CMakeLists.txt`: `add_executable(ubeconv-cli cli/main.cpp cli/dryrun.cpp cli/morphs.cpp)`.

- [ ] **Step 3: Bauen und Kalibrierung laufen lassen**

Run: `cmd /c .\build.bat` → `BUILD_OK`.

Dann (PowerShell; die Pfade zur MO2-Instanz und zu UBE stehen nur in der Kommandozeile, nie in Repo-Dateien):
`build\ubeconv-cli.exe morphs --mo2 <NYA-Instanz> --profile "N.Y.A NSFW Skyrim" --data "<game root>\Data" --extra "%USERPROFILE%\ubecomp-testdata\ube\0base" --out "%USERPROFILE%\ubecomp-testdata\morphs\morphs.csv"`

- Danach dasselbe mit `--reg 0.001` und `--reg 0.1` sowie mit `--max 1.5`.
- Gewählt wird die Kombination mit dem kleinsten mittleren Fehler, bei der `atBound` im Mittel klein bleibt (unter 5 % der UBE-Slider).
- Die Auswertung der CSVs bei Bedarf an Hermes delegieren (`-t file,terminal`, nur das Fazit zurück).

- [ ] **Step 4: Ergebnis festhalten**

- `data/SKSE/Plugins/UBEComp.ini`, am Ende anhängen (mit den kalibrierten Werten statt der Standardwerte):
```ini

[Figure]
; 1 = in UBE mode the player's 3BA/CBBE figure (OBody, RaceMenu presets) is converted to UBE morphs.
bEnabled=1
; Smoothing of the conversion (calibrated, see docs/TESTING.md).
fRegularization=0.01
; Bounds of a UBE slider value; two-sided "n|p" sliders use -fMax..fMax.
fMin=0.0
fMax=1.0
```
- `docs/TESTING.md`: neuer Abschnitt „Offline figure calibration“ mit Kommando, Datum, Tabellengröße und -zeit, Preset-Zahl, mittlerem und schlechtestem Fehler je Einstellung und den gewählten Werten.

- [ ] **Step 5: Commit**

```bash
bash tools/privacy-check.sh
git add cli/morphs.cpp cli/dryrun.cpp cli/main.cpp CMakeLists.txt data/SKSE/Plugins/UBEComp.ini docs/TESTING.md
git commit -m "feat(cli): morphs command; calibrated figure conversion settings"
```

---

### Task 4: SKEE-Schnittstelle

**Files:**
- Create: `plugin/Skee.h`, `plugin/Skee.cpp`
- Modify:
  - `plugin/main.cpp` (Austausch bei `kPostPostLoad`)
  - `CMakeLists.txt` (`plugin/Skee.cpp` in `UBEComp`)

**Interfaces:**
- Consumes: §11.2, §11.3.
- Produces:
  - `UBEComp::Skee::IBodyMorphInterface` mit `MorphValueVisitor`
  - `void UBEComp::Skee::Exchange()` (bei `kPostPostLoad`)
  - `UBEComp::Skee::IBodyMorphInterface* UBEComp::Skee::BodyMorphs()` (nullptr, wenn nicht da)

- [ ] **Step 1: `plugin/Skee.h`**

Eigene Deklarationen. Methodenreihenfolge und Versionen nach §11.2. Die folgende Fassung gilt, sofern §11.2 nichts anderes belegt. Weicht §11.2 ab, wird die Fassung aus §11.2 übernommen und die Abweichung im Report genannt.

```cpp
#pragma once
// RaceMenu's (skee) plugin interfaces, declared from their published layout (engine notes §11.2, §11.3).

namespace UBEComp::Skee {
    class IPluginInterface {
    public:
        virtual ~IPluginInterface() = default;
        virtual std::uint32_t GetVersion() = 0;
        virtual void Revert() = 0;
    };

    class IInterfaceMap {
    public:
        virtual IPluginInterface* QueryInterface(const char* name) = 0;
        virtual bool AddInterface(const char* name, IPluginInterface* pluginInterface) = 0;
        virtual IPluginInterface* RemoveInterface(const char* name) = 0;
    };

    struct InterfaceExchangeMessage {
        static constexpr std::uint32_t kExchangeInterface = 0x9E3779B9;
        IInterfaceMap* interfaceMap = nullptr;
    };

    class IBodyMorphInterface : public IPluginInterface {
    public:
        class MorphKeyVisitor {
        public:
            virtual void Visit(const char* key, float value) = 0;
        };
        class StringVisitor {
        public:
            virtual void Visit(const char* text) = 0;
        };
        class ActorVisitor {
        public:
            virtual void Visit(RE::TESObjectREFR* ref) = 0;
        };
        class MorphValueVisitor {
        public:
            virtual void Visit(RE::TESObjectREFR* ref, const char* name, const char* key, float value) = 0;
        };
        class MorphVisitor {
        public:
            virtual void Visit(RE::TESObjectREFR* ref, const char* name) = 0;
        };

        virtual void SetMorph(RE::TESObjectREFR* ref, const char* name, const char* key, float value) = 0;
        virtual float GetMorph(RE::TESObjectREFR* ref, const char* name, const char* key) = 0;
        virtual void ClearMorph(RE::TESObjectREFR* ref, const char* name, const char* key) = 0;
        virtual float GetBodyMorphs(RE::TESObjectREFR* ref, const char* name) = 0;
        virtual void ClearBodyMorphNames(RE::TESObjectREFR* ref, const char* name) = 0;
        virtual void VisitMorphs(RE::TESObjectREFR* ref, MorphVisitor& visitor) = 0;
        virtual void VisitKeys(RE::TESObjectREFR* ref, const char* name, MorphKeyVisitor& visitor) = 0;
        virtual void VisitMorphValues(RE::TESObjectREFR* ref, MorphValueVisitor& visitor) = 0;
        virtual void ClearMorphs(RE::TESObjectREFR* ref) = 0;
        virtual void ApplyVertexDiff(RE::TESObjectREFR* ref, RE::NiAVObject* root, bool erase) = 0;
        virtual void ApplyBodyMorphs(RE::TESObjectREFR* ref, bool deferUpdate) = 0;
        virtual void UpdateModelWeight(RE::TESObjectREFR* ref, bool immediate) = 0;
        virtual void SetCacheLimit(std::size_t limit) = 0;
        virtual bool HasMorphs(RE::TESObjectREFR* ref) = 0;
        virtual std::uint32_t EvaluateBodyMorphs(RE::TESObjectREFR* ref) = 0;
        virtual bool HasBodyMorph(RE::TESObjectREFR* ref, const char* name, const char* key) = 0;
        virtual bool HasBodyMorphName(RE::TESObjectREFR* ref, const char* name) = 0;
        virtual bool HasBodyMorphKey(RE::TESObjectREFR* ref, const char* key) = 0;
        virtual void ClearBodyMorphKeys(RE::TESObjectREFR* ref, const char* key) = 0;
        virtual void VisitStrings(StringVisitor& visitor) = 0;
        virtual void VisitActors(ActorVisitor& visitor) = 0;
        virtual std::size_t ClearMorphCache() = 0;
    };

    // kPostPostLoad: asks skee for its interface map and keeps the body morph interface.
    void Exchange();
    // nullptr if skee is missing or too old (engine notes §11.2: minimum version).
    IBodyMorphInterface* BodyMorphs();
}
```

- [ ] **Step 2: `plugin/Skee.cpp`**

```cpp
#include "Skee.h"

namespace UBEComp::Skee {

    namespace {
        // Engine notes §11.2: VisitMorphValues and ClearBodyMorphKeys exist from this interface version on.
        constexpr std::uint32_t kMinVersion = 4;
        IBodyMorphInterface* g_bodyMorphs = nullptr;
    }

    void Exchange() {
        try {
            InterfaceExchangeMessage msg;
            SKSE::GetMessagingInterface()->Dispatch(InterfaceExchangeMessage::kExchangeInterface, &msg, sizeof(msg), "skee");
            if (!msg.interfaceMap) {
                logger::warn("Skee: no interface map (RaceMenu missing?)");
                return;
            }
            auto* morphs = static_cast<IBodyMorphInterface*>(msg.interfaceMap->QueryInterface("BodyMorph"));
            if (!morphs) {
                logger::warn("Skee: no body morph interface");
                return;
            }
            const auto version = morphs->GetVersion();
            if (version < kMinVersion) {
                logger::warn("Skee: body morph interface version {} too old, need {}", version, kMinVersion);
                return;
            }
            g_bodyMorphs = morphs;
            logger::info("Skee: body morph interface version {}", version);
        } catch (...) {
            logger::error("Skee: exception during interface exchange");
        }
    }

    IBodyMorphInterface* BodyMorphs() { return g_bodyMorphs; }
}
```
`kMinVersion`, den Empfängernamen und den Interface-Namen `"BodyMorph"` an §11.2 und §11.3 angleichen.

`plugin/main.cpp`: `#include "Skee.h"`. In `OnMessage` als erste Anweisung, vor `if (m->type == SKSE::MessagingInterface::kDataLoaded)`:
```cpp
        if (m->type == SKSE::MessagingInterface::kPostPostLoad) {
            UBEComp::Skee::Exchange();
            return;
        }
```
`CMakeLists.txt`: `plugin/Skee.cpp` in `add_library(UBEComp ...)`.

- [ ] **Step 3: Bauen**

Run: `cmd /c .\build.bat` → `BUILD_OK`.

- [ ] **Step 4: Commit**

```bash
bash tools/privacy-check.sh
git add plugin/Skee.h plugin/Skee.cpp plugin/main.cpp CMakeLists.txt
git commit -m "feat(plugin): SKEE body morph interface exchange"
```

---

### Task 5: Figur im Plugin

**Files:**
- Create: `plugin/Figure.h`, `plugin/Figure.cpp`
- Modify:
  - `plugin/BodySwap.cpp`
  - `plugin/main.cpp`
  - `plugin/State.h`, `plugin/State.cpp`
  - `CMakeLists.txt` (`plugin/Figure.cpp` in `UBEComp`)

**Interfaces:**
- Consumes:
  - `Skee::BodyMorphs()` (Task 4)
  - `BuildFigureTable`, `ConvertFigure`, `k3BA*` (Task 2)
  - `LoadAssets`, `LoadSliderBody`
  - `Records::UbeFor`, `State::IsUBE`
- Produces:
  - `void UBEComp::Figure::Install()`: bei `kDataLoaded` im aktivierten Zweig. Startet den Tabellenbau und den Sekundentakt.
  - `void UBEComp::Figure::Refresh()`: aus beliebigem Thread. Stößt eine Prüfung im Hauptthread an.
  - `void UBEComp::Figure::Clear()`: aus beliebigem Thread. Löscht im Hauptthread alle Morphs unter `UBEComp`.
  - `State::Settings`-Felder `figure` (bool), `figureRegularization`, `figureMin`, `figureMax` (float)

- [ ] **Step 1: Einstellungen**

`plugin/State.h`, in `Settings`:
```cpp
        bool figure = true;                  // [Figure] bEnabled: 3BA/CBBE figure converted to UBE morphs (Spec D)
        float figureRegularization = 0.01f;  // [Figure] fRegularization
        float figureMin = 0.0f;              // [Figure] fMin
        float figureMax = 1.0f;              // [Figure] fMax
```
Die Standardwerte gleich den in Task 3 kalibrierten ini-Werten setzen.

`plugin/State.cpp`, in `LoadSettings`:
```cpp
        g_settings.figure = ini.GetBoolValue("Figure", "bEnabled", g_settings.figure);
        g_settings.figureRegularization = static_cast<float>(ini.GetDoubleValue("Figure", "fRegularization", g_settings.figureRegularization));
        g_settings.figureMin = static_cast<float>(ini.GetDoubleValue("Figure", "fMin", g_settings.figureMin));
        g_settings.figureMax = static_cast<float>(ini.GetDoubleValue("Figure", "fMax", g_settings.figureMax));
```
Die `Settings:`-Log-Zeile bekommt `, figure {}` mit dem bool.

- [ ] **Step 2: `plugin/Figure.h`**

```cpp
#pragma once

namespace UBEComp::Figure {
    // kDataLoaded, UBEComp enabled: builds the conversion table on a worker and starts the one-second check.
    void Install();
    // Any thread: re-converts the player's figure on the main thread (UBE switched on, game loaded).
    void Refresh();
    // Any thread: removes the plugin's own morphs on the main thread (UBE switched off).
    void Clear();
}
```

- [ ] **Step 3: `plugin/Figure.cpp`**

```cpp
#include "Figure.h"

#include "Records.h"
#include "Skee.h"
#include "State.h"

#include <atomic>
#include <chrono>
#include <thread>
#include <unordered_set>

namespace UBEComp::Figure {

    namespace {
        namespace fs = std::filesystem;
        using Clock = std::chrono::steady_clock;
        constexpr const char* kKey = "UBEComp";

        std::atomic<const ubeconv::FigureTable*> g_table = nullptr;  // set once by the worker, never freed

        // Main thread only.
        std::map<std::string, float> g_last;   // 3BA input of the last conversion
        bool g_applied = false;                // the morphs under kKey match g_last
        bool g_logNext = true;                 // log the next conversion (after a toggle or load)
        Clock::time_point g_lastApply{};
        std::unordered_set<std::string> g_unknown;

        struct Collect : Skee::IBodyMorphInterface::MorphValueVisitor {
            std::map<std::string, float> values;
            void Visit(RE::TESObjectREFR*, const char* name, const char* key, float value) override {
                if (!name || !key || std::string_view(key) == kKey) return;
                values[name] += value;
            }
        };

        void Build() {
            try {
                const auto start = Clock::now();
                const std::vector<fs::path> roots{fs::current_path() / "Data" / "CalienteTools" / "BodySlide"};
                const auto assets = ubeconv::LoadAssets(roots);
                const auto src = ubeconv::LoadSliderBody(roots, ubeconv::k3BAOsp, ubeconv::k3BASet, ubeconv::k3BAShape);
                const auto& s = State::GetSettings();
                ubeconv::FigureOptions o;
                o.regularization = s.figureRegularization;
                o.lo = s.figureMin;
                o.hi = s.figureMax;
                auto table = ubeconv::BuildFigureTable(assets->torso, src, assets->ref, assets->ref.sliders.at(assets->refSlider),
                                                       assets->refSign, o);
                table.transferred.clear();
                const auto seconds = std::chrono::duration<double>(Clock::now() - start).count();
                logger::info("Figure: conversion table ready, {} 3BA sliders -> {} UBE sliders, {:.1f} s", table.src.size(),
                             table.ube.size(), seconds);
                g_table = new ubeconv::FigureTable(std::move(table));
                Refresh();
            } catch (const std::exception& e) {
                logger::error("Figure: conversion table not built ({}), figure conversion off", e.what());
            } catch (...) {
                logger::error("Figure: conversion table not built, figure conversion off");
            }
        }

        void Check() {
            try {
                const auto* table = g_table.load();
                auto* morphs = Skee::BodyMorphs();
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!table || !morphs || !player || !State::IsUBE() || !Records::UbeFor(player->GetRace())) return;
                Collect c;
                morphs->VisitMorphValues(player, c);
                std::map<std::string, float> input;
                for (const auto& [name, value] : c.values) {
                    if (std::ranges::binary_search(table->src, name)) {
                        input[name] = value;
                    } else if (!std::ranges::binary_search(table->ube, name) && g_unknown.insert(name).second) {
                        logger::info("Figure: morph {} is neither a 3BA nor a UBE slider, ignored", name);
                    }
                }
                if (g_applied && input == g_last) return;
                const auto now = Clock::now();
                if (g_applied && now - g_lastApply < std::chrono::seconds(1)) return;  // the next tick catches up
                const auto out = ubeconv::ConvertFigure(*table, input);
                morphs->ClearBodyMorphKeys(player, kKey);
                for (const auto& [name, value] : out) morphs->SetMorph(player, name.c_str(), kKey, value);
                morphs->ApplyBodyMorphs(player, true);
                if (g_logNext) logger::info("Figure: {} 3BA morphs -> {} UBE morphs", input.size(), out.size());
                g_logNext = false;
                g_last = std::move(input);
                g_applied = true;
                g_lastApply = now;
            } catch (...) {
                logger::error("Figure: exception during conversion, morphs left as they were");
            }
        }

        void DoClear() {
            try {
                auto* morphs = Skee::BodyMorphs();
                auto* player = RE::PlayerCharacter::GetSingleton();
                g_applied = false;
                g_last.clear();
                if (!morphs || !player || !morphs->HasBodyMorphKey(player, kKey)) return;
                morphs->ClearBodyMorphKeys(player, kKey);
                morphs->ApplyBodyMorphs(player, true);
                logger::info("Figure: UBE morphs removed");
            } catch (...) {
                logger::error("Figure: exception while removing morphs");
            }
        }
    }  // namespace

    void Install() {
        if (!State::GetSettings().figure) {
            logger::info("Figure: off (bEnabled=0)");
            return;
        }
        if (!Skee::BodyMorphs()) {
            logger::info("Figure: SKEE body morph interface unavailable, figure conversion off");
            return;
        }
        std::thread(Build).detach();
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::seconds(1));
                SKSE::GetTaskInterface()->AddTask(Check);
            }
        }).detach();
        logger::info("Figure: started");
    }

    void Refresh() {
        SKSE::GetTaskInterface()->AddTask([] {
            g_applied = false;
            g_logNext = true;
            Check();
        });
    }

    void Clear() { SKSE::GetTaskInterface()->AddTask(DoClear); }
}
```

- [ ] **Step 4: Anbindung**

`plugin/main.cpp`: `#include "Figure.h"`. Im `kDataLoaded`-Zweig nach `TryInstall("RaceEvents", ...)` (und nach `Eyes`, falls Plan 3 schon umgesetzt ist):
```cpp
                TryInstall("Figure", UBEComp::Figure::Install);
```

`plugin/BodySwap.cpp`: `#include "Figure.h"`.
- In `Apply` nach `Rebuild3D();`:
```cpp
            on ? Figure::Refresh() : Figure::Clear();
```
- In `ReapplySkin` direkt nach `Records::FilterRaceMenu(State::IsUBE());`:
```cpp
        State::IsUBE() ? Figure::Refresh() : Figure::Clear();  // a save made in the other state carries the other morphs
```

`Refresh` und `Clear` sind gefahrlos, auch wenn `Figure::Install` die Funktion abgeschaltet hat:
- Ohne Tabelle kehrt `Check` sofort zurück.
- Ohne Schnittstelle kehrt `DoClear` sofort zurück.

`CMakeLists.txt`: `plugin/Figure.cpp` in `add_library(UBEComp ...)`.

- [ ] **Step 5: Bauen**

Run: `cmd /c .\build.bat` → `BUILD_OK`.

- [ ] **Step 6: Commit**

```bash
bash tools/privacy-check.sh
git add plugin/Figure.h plugin/Figure.cpp plugin/BodySwap.cpp plugin/main.cpp plugin/State.h plugin/State.cpp CMakeLists.txt
git commit -m "feat(plugin): keep the player's 3BA/CBBE figure on the UBE body"
```

---

### Task 6: Prüfpunkte und Nutzerhinweis

**Files:**
- Modify: `docs/TESTING.md`, `README.md`

- [ ] **Step 1: `docs/TESTING.md`**

In Abschnitt 0 die erwarteten Log-Zeilen ergänzen:
- `Skee: body morph interface version N`
- `Figure: started`
- `Figure: conversion table ready, N 3BA sliders -> M UBE sliders, T s`

Neuer Abschnitt „6. Figure on the UBE body“ in der Tabellenform (Do / Expected / Result / Id):

| Do | Expected |
|---|---|
| OBody: 3BA-Preset wählen, dann UBE an. | UBE-Körper mit ähnlicher Figur. Log `Figure: N 3BA morphs -> M UBE morphs`. |
| UBE an, in OBody ein anderes 3BA-Preset wählen. | Figur folgt innerhalb von etwa 1 s. |
| UBE an, in OBody ein CBBE-Preset wählen. | Figur folgt. Unbekannte Namen höchstens einmal im Log. |
| UBE an, RaceMenu: BodySlide-Preset laden (Body Morphs), RaceMenu schließen. | Figur folgt. |
| UBE an, UBE-Slider in RaceMenu verstellen. | Wirkt zusätzlich zur umgerechneten Figur. |
| UBE aus. | 3BA-Figur sofort wieder da. Log `Figure: UBE morphs removed`. |
| Speichern und Laden mit UBE an und mit UBE aus. | Figur stimmt in beiden Fällen. |
| Umgewandelte Rüstung anlegen (Abschnitt 5). | Rüstung folgt der Figur. |
| Werwolf und zurück. | Danach wieder die umgerechnete Figur. |
| Ohne RaceMenu/skee starten. | `Figure: SKEE body morph interface unavailable ...`, sonst keine Wirkung. |

- [ ] **Step 2: `README.md`**

Ein Absatz „Figure“:
- Im UBE-Modus wird die 3BA- oder CBBE-Figur aus OBody, RaceMenu oder Preset-Mods automatisch auf den UBE-Körper übertragen und folgt jeder Änderung. Abschaltbar über `[Figure] bEnabled=0`.
- Voraussetzungen:
  - 3BA installiert, mit dem BodySlide-Projekt `CBBE 3BBB Body Amazing`
  - UBE-Körper mit Zeroed Sliders + Build Morphs gebaut
- Grenze: Eine fest ins 3BA-Mesh gebaute Figur (BodySlide-Build mit Preset statt Zeroed Sliders) liegt nicht als Morphs vor und wird nicht übertragen.

- [ ] **Step 3: Commit**

```bash
bash tools/privacy-check.sh
git add docs/TESTING.md README.md
git commit -m "docs: figure conversion checks and user notes"
```

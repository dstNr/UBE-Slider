# Plan 5: Fremde Kopfteile auf dem UBE-Kopf (Spec E, Head Fit)

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Im UBE-Modus werden Haare, Haaransätze, Brauen, Narben und Zusatzteile aus Mods für den Spieler so verformt, dass sie auf dem UBE-Kopf sitzen. RaceMenu zeigt diese Kopfteile dann auch im UBE-Modus.

**Architecture:**
- **Feld (Kern):** Ein Verschiebungsfeld vom Vanilla-Kopf zum UBE-Kopf wird engine-frei in `core/` berechnet (`ubeconv::HeadFit`). Je Vanilla-Vertex wird der Abstand zum nächsten UBE-Vertex bestimmt und geglättet. Mit dem Abstand zum Kopf wird die Verschiebung ausgeblendet.
- **Kalibrierung:** Das CLI-Kommando `headfit` passt ein Kopfteil offline an. So werden `fFadeStart` und `fFadeEnd` festgelegt.
- **Plugin:** Bei `kDataLoaded` wird je Paar aus weiblichem Vanilla- und UBE-Kopf-Mesh ein Feld gebaut. Ein Takt alle 0,5 s addiert die Verschiebung auf `FOD::vertexData` der passenden Kopfteil-Shapes des Spielers und ruft `UpdateModelFace` auf (engine-notes §12.4).
- **Filter:** `HideInRaceMenu` zeigt im UBE-Modus fremde Kopfteile, sobald Head Fit aktiv ist. Fremde Gesichter bleiben ausgeblendet, fremde Augen erscheinen nur, wenn sie kompatibel sind.

**Tech Stack:** wie Plan 2 (CommonLibSSE-NG v7.5.4, nifly, nanoflann, MSVC/CMake/Ninja/vcpkg).

**Spec:** `docs/superpowers/specs/2026-10-09-ube-comp-headfit-design.md` (E). Recherche: `docs/research/engine-notes.md` §12.

## Global Constraints

- Alle Global Constraints aus Plan 1 und Plan 2 gelten. Das betrifft:
  - GPL-3
  - Englisch für Persistentes (Code, Kommentare, Logs, README, TESTING)
  - `dstNr`-Identität, die git-Konfiguration bleibt unverändert
  - `bash tools/privacy-check.sh` muss vor jedem Commit genau `CLEAN` ausgeben
  - keine Testdaten im Repo, Testdaten liegen im git-ignorierten `<repo>\testdata`
  - keine absoluten Nutzerpfade in Repo-Dateien
  - Commits nur aus Bash, Trailer `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`
- **Der Mod muss in jeder Modliste funktionieren.** Keine Mod-Namen, Listen oder Pfade aus einer bestimmten Liste im Code. Die Referenzköpfe kommen aus den Face-Daten der Rassen.
- Nur der Spieler, nur wenn `BodySwap::UbeHead()` gilt (UBE-Modus, Frau). NPCs und Datensätze bleiben unverändert.
- Angepasst werden alle Kopfteile des Spielers samt `extraParts`, die nicht aus `UBE_AllRace.esp` stammen (`Records::UbeMade`). Ausgenommen sind Typ Gesicht (1) und Augen (2).
- Schreibweg nach engine-notes §12.4:
  - nur `FOD::vertexData`, in Shape-Vertex-Koordinaten
  - danach `UpdateModelFace(shape)`, `RELOCATION_ID(26458, 27044)`, Signatur `std::uint32_t(RE::NiAVObject*)`
  - nur auf dem Hauptthread
  - **Nie** in die Geometrie des geteilten `BSFaceGenModel` (FMD) schreiben.
  - Nie die dynamischen Vertexdaten direkt schreiben.
- Zielversionen 1.6.1170 und 1.5.97. Einzige neue Adresse ist `UpdateModelFace`; kein Hook.
- Das Spiel darf nie wegen UBEComp abstürzen. Jede Engine-Schicht fängt Ausnahmen ab.
- Einstellungen in `UBEComp.ini`, Abschnitt `[HeadFit]`: `bEnabled`, `fFadeStart`, `fFadeEnd`.
- **Tests im Spiel laufen in diesem Durchgang nicht.** Sie werden als Zeilen in `docs/TESTING.md` übernommen. Ein Task ist fertig, wenn der Build mit `BUILD_OK` endet und die Review besteht.
- Build: PowerShell `cmd /c .\build.bat` im Repo bzw. Worktree. Aus Bash: `cmd //c "<absoluter Pfad>\\build.bat"`. Er baut, testet (`ubeconv-tests`) und gibt `BUILD_OK` aus.

## Abweichung von der Spec (mit dem Plan festgelegt)

- **Prüfsumme statt Markierung.** Die Spec sah `NiIntegerExtraData "UBEComp_Fit"` an der Shape vor. Laut engine-notes §12.2 kann die Engine `FOD` neu aufbauen, ohne die Shape zu ersetzen (RaceMenu-Regler). Eine Markierung an der Shape bliebe dann stehen, und der Versatz wäre weg. Der Takt merkt sich deshalb je Shape den `vertexData`-Zeiger und eine Prüfsumme des Inhalts nach dem Schreiben. Weicht eines davon ab, wird neu angepasst.
- **Schreibweg.** Die Spec sah `FOD` plus direkte dynamische Daten unter Lock vor. Laut §12.2 überschreibt der Gesichts-Morph-Pass der Engine die dynamischen Daten. Geschrieben wird darum nur `FOD`, danach wird `UpdateModelFace` aufgerufen.
- **Felder beim Laden der Daten.** Die Felder für alle Rassenpaare entstehen bei `kDataLoaded` synchron, wie die Augen-Einstufung in Plan 3. Damit weiß der RaceMenu-Filter von Anfang an, ob Head Fit aktiv ist.
- **Kopfknochen-Raum.** Gemeinsamer Raum von Köpfen und Kopfteilen ist der Raum des Kopfknochens `NPC Head [Head]` (Skin-to-Bone), nicht der globale Raum der .nif. Die Kalibrierung zeigte Mod-Brauen mit gespeicherter Identität als Global-to-Skin, deren Vertices im Kopfknochen-Raum liegen (engine-notes §12.3, `docs/TESTING.md`). Kopfteile ohne diesen Knochen werden übersprungen.
- **Raumprüfung.** Bevor der erste Teil angepasst wird, vergleicht der Takt einmal je Feld den UBE-Kopf des Spielers (FOD, in den Skin-Raum umgerechnet) mit dem UBE-Referenzkopf. Ist der mittlere Abstand ≥ 1,0, ist die Funktion aus. Das fängt einen falschen Koordinatenraum ab (§12.3, [I]).

Task 4 trägt diese Punkte in die Spec nach (fünf Punkte, inklusive Kopfknochen-Raum).

## Dateistruktur

| Datei | Verantwortung |
|---|---|
| `core/ubeconv.h`, `core/Interp.cpp` | `PointIndex::Nearest` |
| `core/ubeconv.h`, `core/HeadFit.cpp` (neu) | `HeadFit`, `LargestShape` |
| `tests/test_headfit.cpp` (neu) | Kugel-Tests für das Feld |
| `cli/main.cpp` | Kommando `headfit` |
| `plugin/GameFiles.h`, `plugin/GameFiles.cpp` (neu) | `.nif` über den Engine-Stream laden (aus `Eyes.cpp` herausgelöst) |
| `plugin/Eyes.cpp` | nutzt `GameFiles::LoadNif` |
| `plugin/Records.h`, `plugin/Records.cpp` | `VanillaRaces()`, `DefaultFaceModel()` |
| `plugin/HeadFit.h`, `plugin/HeadFit.cpp` (neu) | Felder, Takt, Raumprüfung, Schreiben |
| `plugin/State.h`, `plugin/State.cpp`, `data/SKSE/Plugins/UBEComp.ini` | `[HeadFit]` |
| `plugin/main.cpp` | `HeadFit::Install` |
| `plugin/BodySwap.h`, `plugin/BodySwap.cpp`, `plugin/TintSwap.cpp` | Diagnose `LogHead` entfernen |
| `plugin/Logic.h`, `plugin/Logic.cpp`, `tests/test_logic.cpp` | `HideInRaceMenu(..., headFit)` |
| `CMakeLists.txt` | neue Dateien |
| `docs/TESTING.md`, `README.md`, Spec E | Kalibrierung, Prüfzeilen, Nutzerhinweis, Abweichungen |

---

### Task 1: Verschiebungsfeld im Kern

**Files:**
- Modify: `core/ubeconv.h` (in `class PointIndex` nach `NearestDistance`; neuer Abschnitt nach `Clearance`)
- Modify: `core/Interp.cpp` (nach `PointIndex::NearestDistance`)
- Create: `core/HeadFit.cpp`
- Create: `tests/test_headfit.cpp`
- Modify: `CMakeLists.txt` (`add_library(ubeconv ...)` und `add_executable(ubeconv-tests ...)`)

**Interfaces:**
- Consumes: `ubeconv::PointIndex`, `GlobalVerts`, `nifly::Vector3` (`ubeconv::Vector3`)
- Produces:
  - `std::vector<std::uint32_t> PointIndex::Nearest(const Vector3& p, std::size_t k) const`
  - `class ubeconv::HeadFit` mit `HeadFit(std::vector<Vector3> vanillaHead, const std::vector<Vector3>& ubeHead, std::size_t smoothK = 16)` und `Vector3 Offset(const Vector3& p, float fadeStart, float fadeEnd) const`
  - `nifly::NiShape* ubeconv::LargestShape(nifly::NifFile& nif)`

- [ ] **Step 1: Failing tests schreiben**

`tests/test_headfit.cpp`:

```cpp
#include "check.h"

#include "ubeconv.h"

#include <cmath>

using namespace ubeconv;

namespace {
    // Fibonacci sphere: n evenly spread points of radius r around the origin.
    std::vector<Vector3> Sphere(std::size_t n, float r) {
        std::vector<Vector3> out;
        const float golden = 2.39996323f;
        for (std::size_t i = 0; i < n; ++i) {
            const float y = 1.0f - 2.0f * (static_cast<float>(i) + 0.5f) / static_cast<float>(n);
            const float s = std::sqrt(1.0f - y * y);
            const float a = golden * static_cast<float>(i);
            out.emplace_back(r * s * std::cos(a), r * y, r * s * std::sin(a));
        }
        return out;
    }
    float Length(const Vector3& v) { return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z); }
}  // namespace

TEST(PointIndex_NearestKeepsExactHitAndNeighbours) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(1, 0, 0), Vector3(5, 0, 0)});
    const auto n = idx.Nearest(Vector3(0, 0, 0), 2);
    CHECK(n.size() == 2);
    CHECK(n[0] == 0);
    CHECK(n[1] == 1);
}

TEST(HeadFit_SurfacePointMovesOntoTheUbeHead) {
    const HeadFit fit(Sphere(500, 10.0f), Sphere(8000, 11.0f));
    const Vector3 p(0.0f, 0.0f, 10.0f);  // on the vanilla sphere, between vertices
    CHECK_NEAR(Length(p + fit.Offset(p, 2.0f, 6.0f)), 11.0f, 0.15f);
}

TEST(HeadFit_FarPointStays) {
    const HeadFit fit(Sphere(500, 10.0f), Sphere(8000, 11.0f));
    const auto o = fit.Offset(Vector3(0.0f, 0.0f, 17.0f), 2.0f, 6.0f);
    CHECK(o.x == 0.0f && o.y == 0.0f && o.z == 0.0f);
}

TEST(HeadFit_FadeHalfwayGivesHalf) {
    const HeadFit fit(Sphere(500, 10.0f), Sphere(8000, 11.0f));
    // About 4 units off the vanilla sphere: halfway between fadeStart 2 and fadeEnd 6.
    CHECK_NEAR(Length(fit.Offset(Vector3(0.0f, 0.0f, 14.0f), 2.0f, 6.0f)), 0.5f, 0.1f);
}

TEST(HeadFit_SmoothingLimitsJumps) {
    const auto vanilla = Sphere(500, 10.0f);
    auto ube = Sphere(8000, 11.0f);
    ube.push_back(vanilla[0] * 1.05f);  // one UBE vertex just above vanilla vertex 0: raw offset 0.5 there, ~1 elsewhere
    const HeadFit sharp(vanilla, ube, 1);
    const HeadFit smooth(vanilla, ube, 16);
    CHECK(Length(sharp.Offset(vanilla[0], 2.0f, 6.0f)) < 0.6f);
    CHECK(Length(smooth.Offset(vanilla[0], 2.0f, 6.0f)) > 0.85f);
}
```

In `CMakeLists.txt` `tests/test_headfit.cpp` in `add_executable(ubeconv-tests ...)` nach `tests/test_figure.cpp` eintragen.

- [ ] **Step 2: Build, Fehlschlag prüfen**

Run: `cmd /c .\build.bat`
Expected: Kompilierfehler, `Nearest` und `HeadFit` sind unbekannt.

- [ ] **Step 3: Implementieren**

`core/ubeconv.h`, in `class PointIndex` direkt nach `float NearestDistance(const Vector3& p) const;`:

```cpp
    // Indices of the k nearest points, nearest first, unweighted (an exact hit is simply the first).
    std::vector<std::uint32_t> Nearest(const Vector3& p, std::size_t k) const;
```

`core/Interp.cpp`, nach `PointIndex::NearestDistance`:

```cpp
std::vector<std::uint32_t> PointIndex::Nearest(const Vector3& p, std::size_t k) const {
    k = std::min(k, impl_->cloud.pts.size());
    std::vector<std::uint32_t> idx(k);
    if (k == 0) return idx;
    std::vector<float> d2(k);
    const float q[3]{p.x, p.y, p.z};
    idx.resize(impl_->tree.knnSearch(q, k, idx.data(), d2.data()));
    return idx;
}
```

`core/ubeconv.h`, neuer Abschnitt direkt nach der Deklaration von `Clearance(...)`:

```cpp
// ---- Head fit (Spec E) ----
// Moves points modelled for the vanilla head onto the UBE head. Both heads and all points in the same (global) space.
class HeadFit {
public:
    // Per vanilla vertex: the nearest UBE vertex minus it, averaged over its `smoothK` nearest vanilla vertices
    // (itself included). Throws std::invalid_argument if a head is empty.
    HeadFit(std::vector<Vector3> vanillaHead, const std::vector<Vector3>& ubeHead, std::size_t smoothK = 16);
    // IDW of the 8 nearest vanilla vertices' offsets, times a fade over the distance d from p to the vanilla
    // head: 1 for d <= fadeStart, linear to 0 at d >= fadeEnd.
    Vector3 Offset(const Vector3& p, float fadeStart, float fadeEnd) const;

private:
    PointIndex vanilla_;
    std::vector<Vector3> field_;  // per vanilla vertex
};
// The shape with the most vertices (a head nif's head shape); nullptr if the nif has none.
nifly::NiShape* LargestShape(nifly::NifFile& nif);
```

`core/HeadFit.cpp`:

```cpp
#include "ubeconv.h"

#include <stdexcept>

namespace ubeconv {

HeadFit::HeadFit(std::vector<Vector3> vanillaHead, const std::vector<Vector3>& ubeHead, std::size_t smoothK)
    : vanilla_(std::move(vanillaHead)) {
    const auto& v = vanilla_.Points();
    if (v.empty() || ubeHead.empty()) throw std::invalid_argument("HeadFit: empty head");
    const PointIndex ube(ubeHead);
    std::vector<Vector3> raw(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) raw[i] = ubeHead[ube.Nearest(v[i], 1)[0]] - v[i];
    field_.resize(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        const auto near = vanilla_.Nearest(v[i], smoothK);
        Vector3 sum;
        for (const auto j : near) sum += raw[j];
        field_[i] = sum * (1.0f / static_cast<float>(near.size()));
    }
}

Vector3 HeadFit::Offset(const Vector3& p, float fadeStart, float fadeEnd) const {
    const float d = vanilla_.NearestDistance(p);
    const float fade = d <= fadeStart ? 1.0f : d >= fadeEnd ? 0.0f : (fadeEnd - d) / (fadeEnd - fadeStart);
    if (fade == 0.0f) return {};
    Vector3 r;
    for (const auto& h : vanilla_.Query(p, 8)) r += field_[h.index] * h.weight;
    return r * fade;
}

nifly::NiShape* LargestShape(nifly::NifFile& nif) {
    nifly::NiShape* best = nullptr;
    std::size_t most = 0;
    for (auto* s : nif.GetShapes()) {
        const auto* verts = nif.GetVertsForShape(s);
        if (verts && verts->size() > most) {
            most = verts->size();
            best = s;
        }
    }
    return best;
}

}  // namespace ubeconv
```

In `CMakeLists.txt` `core/HeadFit.cpp` in `add_library(ubeconv STATIC ...)` nach `core/Figure.cpp` eintragen.

- [ ] **Step 4: Build, Tests grün**

Run: `cmd /c .\build.bat`
Expected: `BUILD_OK`, die fünf neuen Tests laufen ohne `failed`-Zeile.

- [ ] **Step 5: Commit**

```bash
bash tools/privacy-check.sh   # muss CLEAN ausgeben
git add core/ubeconv.h core/Interp.cpp core/HeadFit.cpp tests/test_headfit.cpp CMakeLists.txt
git commit -m "feat(core): head fit field from the vanilla to the UBE head

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
```

---

### Task 2: CLI `headfit` und Kalibrierung

> **Nachtrag nach der Umsetzung:** Die erste Kalibrierung zählte Vertices unter der Kopfoberfläche. Das Maß reagierte nicht auf die Ausblendung und übersah, dass Mod-Brauen im globalen Raum der .nif weit vom Kopf lagen. Umgesetzt wurde deshalb:
> - Kopfknochen-Raum statt globalem Raum: `ubeconv::kHeadBone`, `HeadBoneVerts`, `SetHeadBoneVerts` im Kern
> - Sitzfehler `sitErr` statt Zählung
> - `smoothK=4` statt 16, `fFadeStart=2`, `fFadeEnd=6`
>
> Ergebnisse: `docs/TESTING.md`, "Offline head fit calibration". Der Code unten zeigt den ersten Stand.

**Files:**
- Modify: `cli/main.cpp` (`Usage`, neue Funktion nach `ClipCmd`, Dispatch in `main`)
- Modify: `docs/TESTING.md` (neuer Abschnitt nach "Offline eye calibration (no game needed)")

**Interfaces:**
- Consumes: `HeadFit`, `LargestShape` (Task 1), `GlobalVerts`, `GlobalNormals`, `SignedDistances`, `SetGlobalVerts`, `kInsideTolerance`, in `cli/main.cpp` `Stat(const std::vector<float>&)` mit `.inside`
- Produces: die kalibrierten Werte `fFadeStart` und `fFadeEnd` in `docs/TESTING.md`, Abschnitt "Offline head fit calibration". Task 3 übernimmt sie als Standardwerte.

Testdaten (git-ignoriert, vom Controller bereits abgelegt) in `testdata/headfit/`:
- `femalehead.nif`: Vanilla-Frauenkopf, 996 Vertices
- `ubehead.nif`: UBE-Frauenkopf, 11498 Vertices
- `hair60.nif`, `hairline60.nif`: eine Mod-Frisur und ihr Haaransatz
- `femalebrows.nif`: Mod-Brauen

`ubeconv-cli compare femalehead.nif ubehead.nif` ergibt einen mittleren Abstand von 0,1966 und ein Maximum von 1,5793.

- [ ] **Step 1: Kommando schreiben**

In `Usage()` nach der `eyes`-Zeile ergänzen:

```cpp
                     "  ubeconv-cli headfit <vanilla head.nif> <ube head.nif> <part.nif> <out.nif> [<fadeStart> <fadeEnd>]\n"
```

Nach `ClipCmd` (dort sind `Stat` und `ClipStat` schon definiert):

```cpp
    // Calibration for Spec E: fits every shape of a head part nif from the vanilla head onto the UBE head and writes it.
    // inside = vertices more than kInsideTolerance below the head surface.
    int HeadFitCmd(const Args& a) {
        if (a.positional.size() != 4 && a.positional.size() != 6) return Usage();
        const float fadeStart = a.positional.size() == 6 ? std::stof(a.positional[4]) : 2.0f;
        const float fadeEnd = a.positional.size() == 6 ? std::stof(a.positional[5]) : 6.0f;
        nifly::NifFile vanillaNif, ubeNif, part;
        for (auto [nif, path] : {std::pair{&vanillaNif, &a.positional[0]}, std::pair{&ubeNif, &a.positional[1]},
                                 std::pair{&part, &a.positional[2]}}) {
            if (nif->Load(*path) != 0) throw std::runtime_error("cannot load " + *path);
        }
        auto* vs = LargestShape(vanillaNif);
        auto* us = LargestShape(ubeNif);
        if (!vs || !us) throw std::runtime_error("a head nif has no shape");
        const auto vanillaVerts = GlobalVerts(vanillaNif, vs);
        const auto vanillaNormals = GlobalNormals(vanillaNif, vs);
        const auto ubeVerts = GlobalVerts(ubeNif, us);
        const auto ubeNormals = GlobalNormals(ubeNif, us);
        const HeadFit fit(vanillaVerts, ubeVerts);
        std::printf("fade %.2f..%.2f\n%-40s %7s %12s %12s %12s %10s\n", fadeStart, fadeEnd, "shape", "verts",
                    "in(vanilla)", "in(ube)", "in(fitted)", "maxOffset");
        for (auto* s : part.GetShapes()) {
            auto verts = GlobalVerts(part, s);
            if (verts.empty()) continue;
            const auto onVanilla = Stat(SignedDistances(verts, vanillaVerts, vanillaNormals)).inside;
            const auto onUbe = Stat(SignedDistances(verts, ubeVerts, ubeNormals)).inside;
            float maxOffset = 0.0f;
            for (auto& v : verts) {
                const auto o = fit.Offset(v, fadeStart, fadeEnd);
                maxOffset = std::max(maxOffset, o.length());
                v += o;
            }
            const auto fitted = Stat(SignedDistances(verts, ubeVerts, ubeNormals)).inside;
            std::printf("%-40s %7zu %12zu %12zu %12zu %10.4f\n", s->name.get().c_str(), verts.size(), onVanilla, onUbe,
                        fitted, maxOffset);
            SetGlobalVerts(part, s, verts);
        }
        if (part.Save(a.positional[3]) != 0) throw std::runtime_error("cannot save " + a.positional[3]);
        return 0;
    }
```

Falls `<algorithm>`, `<stdexcept>` oder `<utility>` fehlen, oben in `cli/main.cpp` ergänzen. In `main` nach `if (cmd == "clip") ...`:

```cpp
        if (cmd == "headfit") return HeadFitCmd(args);
```

- [ ] **Step 2: Build**

Run: `cmd /c .\build.bat`
Expected: `BUILD_OK`

- [ ] **Step 3: Gegenprobe**

Run (aus dem Repo-Stamm):
```
build\ubeconv-cli.exe headfit testdata\headfit\femalehead.nif testdata\headfit\ubehead.nif testdata\headfit\femalehead.nif %TEMP%\fit-self.nif
```
Expected: In der Zeile `FemaleHead` ist `in(fitted)` deutlich kleiner als `in(ube)`, und `maxOffset` liegt nahe 1,58. Der Vanilla-Kopf selbst wird so auf den UBE-Kopf gezogen.

- [ ] **Step 4: Kalibrieren**

Für jedes Paar `fadeStart ∈ {1, 2, 3}` × `fadeEnd ∈ {4, 6, 8, 12}` (mit `fadeEnd > fadeStart`) `headfit` auf `hair60.nif`, `hairline60.nif` und `femalebrows.nif` laufen lassen. Ausgabe nach `%TEMP%` schreiben, nicht ins Repo.

Auswahlregel:
1. Kandidaten sind die Paare, bei denen für alle drei Teile `in(fitted) ≤ in(vanilla) + 1 % der Vertices` gilt. Das Teil soll auf dem UBE-Kopf höchstens so viel einsinken wie auf dem Vanilla-Kopf.
2. Unter den Kandidaten das kleinste `fadeEnd` nehmen, dann das kleinste `fadeStart`. So wird langes Haar möglichst wenig verformt.
3. Erfüllt kein Paar Regel 1, das Paar mit der kleinsten Summe `in(fitted)` nehmen und das im Bericht vermerken.

- [ ] **Step 5: Ergebnis dokumentieren**

In `docs/TESTING.md` nach dem Abschnitt "Offline eye calibration (no game needed)" einen Abschnitt `## Offline head fit calibration (no game needed)` einfügen, im Stil des Augen-Abschnitts:
- Was das Kommando misst: die Spalten und die Ausblendung.
- Ein Codeblock mit der Aufrufzeile:
  `build\ubeconv-cli.exe headfit <vanilla femalehead.nif> <UBE femalehead.nif> <part.nif> <out.nif> [<fadeStart> <fadeEnd>]`
- Eine Tabelle mit den gemessenen Paaren: Spalten `fadeStart`, `fadeEnd`, und für jedes der drei Teile `in(vanilla)/in(ube)/in(fitted)`. Die Teile heißen dort "a mod hair", "its hairline", "mod brows". Keine Mod-Namen und keine Pfade.
- Den gewählten Wert und die Begründung nach der Auswahlregel, z.B. `Chosen: fFadeStart=2, fFadeEnd=6, ...`.
- Hinweis: `out.nif` lässt sich zur Sichtprüfung in Outfit Studio über den UBE-Kopf legen.

- [ ] **Step 6: Commit**

```bash
bash tools/privacy-check.sh   # muss CLEAN ausgeben
git add cli/main.cpp docs/TESTING.md
git commit -m "feat(cli): headfit command and fade calibration

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
```

---

### Task 3: Plugin-Modul HeadFit

**Files:**
- Create: `plugin/GameFiles.h`, `plugin/GameFiles.cpp`
- Modify: `plugin/Eyes.cpp` (`ReadLayout` nutzt `GameFiles::LoadNif`)
- Modify: `plugin/Records.h`, `plugin/Records.cpp` (zwei Funktionen)
- Create: `plugin/HeadFit.h`, `plugin/HeadFit.cpp`
- Modify: `plugin/State.h`, `plugin/State.cpp`, `data/SKSE/Plugins/UBEComp.ini`
- Modify: `plugin/main.cpp` (`TryInstall("HeadFit", ...)` nach `Figure`)
- Modify: `plugin/BodySwap.h`, `plugin/BodySwap.cpp`, `plugin/TintSwap.cpp` (`LogHead` entfernen)
- Modify: `CMakeLists.txt` (Plugin-Quellen)

**Interfaces:**
- Consumes:
  - `ubeconv::HeadFit`, `ubeconv::LargestShape` (Task 1)
  - `ubeconv::HeadBoneVerts`, `ubeconv::kHeadBone` (Task 2, Kopfknochen-Raum), die Werte `fFadeStart=2`, `fFadeEnd=6` (Task 2)
  - `BodySwap::UbeHead()`, `Records::UbeFor`, `Records::UbeMade`, `Logic::NormalizeMeshPath`, `Guarded` (`plugin/Seh.h`)
- Produces:
  - `bool UBEComp::HeadFit::Active()`: Funktion an, und mindestens ein Feld gebaut, und die Raumprüfung ist nicht gescheitert. Task 4 nutzt das im RaceMenu-Filter.
  - `bool UBEComp::GameFiles::LoadNif(const std::string& key, nifly::NifFile& nif, std::string& error)`

Hinweis: Das Modul und die Kern-Klasse heißen beide `HeadFit` (`UBEComp::HeadFit` gegen `ubeconv::HeadFit`). Im Plugin die Kern-Klasse immer voll qualifizieren, kein `using namespace ubeconv`.

- [ ] **Step 1: Stream-Lesen herauslösen**

`plugin/GameFiles.h`:

```cpp
#pragma once

#include <NifFile.hpp>

#include <string>

namespace UBEComp::GameFiles {
    // A .nif through the game's file system (loose or BSA, engine notes §10.4); `key` is relative to meshes\
    // (Logic::NormalizeMeshPath). False with `error` set if missing, over 16 MiB or not a nif.
    bool LoadNif(const std::string& key, nifly::NifFile& nif, std::string& error);
}
```

`plugin/GameFiles.cpp`:

```cpp
#include "GameFiles.h"

#include "Seh.h"

#include <sstream>
#include <stdexcept>
#include <vector>

namespace UBEComp::GameFiles {
    // `binary_read` is protected in CommonLib: `read` reports only success, so the byte count comes from tell().
    bool LoadNif(const std::string& key, nifly::NifFile& nif, std::string& error) {
        RE::BSResourceNiBinaryStream stream("meshes\\" + key);
        if (!stream.good()) {
            error = "not found";
            return false;
        }
        std::string bytes;
        std::vector<char> buffer(64 * 1024);
        for (;;) {
            const auto before = stream.tell();
            stream.read(buffer.data(), static_cast<std::uint32_t>(buffer.size()));
            const auto n = stream.tell() - before;
            if (n == 0) break;  // engine notes §10.4 marks "0 at EOF" as inferred
            if (n > buffer.size() || bytes.size() + n > (16u << 20)) {
                error = "read size implausible";
                return false;
            }
            bytes.append(buffer.data(), n);
        }
        return Guarded(
            [&] {
                std::istringstream in(bytes);
                if (nif.Load(in) != 0) throw std::runtime_error("not a nif");
            },
            error);
    }
}
```

Prüfen, in welchem Namespace `Guarded` in `plugin/Seh.h` liegt, und den Aufruf passend qualifizieren.

In `plugin/Eyes.cpp` die Funktion `ReadLayout` ersetzen und `#include "GameFiles.h"` ergänzen:

```cpp
        // `key` is the normalized mesh path (Logic::NormalizeMeshPath). nullopt if missing or unreadable.
        std::optional<ubeconv::UVLayout> ReadLayout(const std::string& key) {
            nifly::NifFile nif;
            std::string error;
            ubeconv::UVLayout layout;
            if (!GameFiles::LoadNif(key, nif, error) || !Guarded([&] { layout = ubeconv::ShapeLayout(nif); }, error)) {
                logger::warn("Eyes: {}: {}", key, error);
                return std::nullopt;
            }
            return layout;
        }
```

Includes, die `Eyes.cpp` danach nicht mehr braucht (`<sstream>`, `<stdexcept>`), entfernen.

- [ ] **Step 2: Records-Hilfen**

`plugin/Records.h`, nach `VanillaDefaultEyeMeshes`:

```cpp
    // Every mapped vanilla race.
    std::vector<RE::TESRace*> VanillaRaces();
    // Model path of the race's default face head part for `sex`; nullptr if none. Call at data load: TintSwap may
    // swap a race's face data later.
    const char* DefaultFaceModel(const RE::TESRace* race, RE::SEX sex);
```

`plugin/Records.cpp`, nach `VanillaDefaultEyeMeshes`:

```cpp
    std::vector<RE::TESRace*> VanillaRaces() {
        std::vector<RE::TESRace*> out;
        for (const auto& m : g_map) out.push_back(m.first);
        return out;
    }

    const char* DefaultFaceModel(const RE::TESRace* race, RE::SEX sex) {
        const auto* face = race && sex < RE::SEX::kTotal ? race->faceRelatedData[sex] : nullptr;
        if (!face || !face->headParts) return nullptr;
        for (const auto* part : *face->headParts) {
            if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kFace) {
                const char* model = part->GetModel();
                return model && *model ? model : nullptr;
            }
        }
        return nullptr;
    }
```

- [ ] **Step 3: Einstellungen**

`plugin/State.h`, in `Settings` nach den `figure`-Feldern (Werte aus der Kalibrierung, `docs/TESTING.md`):

```cpp
        bool headFit = true;             // [HeadFit] bEnabled: foreign head parts fitted to the UBE head (Spec E)
        float headFitFadeStart = 2.0f;   // [HeadFit] fFadeStart: full offset up to this distance from the head (calibrated)
        float headFitFadeEnd = 6.0f;     // [HeadFit] fFadeEnd: no offset from this distance on (calibrated)
```

`plugin/State.cpp`, nach den `Figure`-Zeilen:

```cpp
        g_settings.headFit = ini.GetBoolValue("HeadFit", "bEnabled", g_settings.headFit);
        g_settings.headFitFadeStart = static_cast<float>(ini.GetDoubleValue("HeadFit", "fFadeStart", g_settings.headFitFadeStart));
        g_settings.headFitFadeEnd = static_cast<float>(ini.GetDoubleValue("HeadFit", "fFadeEnd", g_settings.headFitFadeEnd));
```

Das `logger::info("Settings: ...")` um `headFit {} ({}..{})` mit den drei Werten erweitern.

`data/SKSE/Plugins/UBEComp.ini`, am Ende:

```ini

[HeadFit]
; 1 = in UBE mode hair, brows, scars and other head parts from mods are fitted to the UBE head (player only).
bEnabled=1
; Full fit up to this distance from the head, none from fFadeEnd on, so long hair keeps its fall (calibrated, see docs/TESTING.md).
fFadeStart=2
fFadeEnd=6
```

- [ ] **Step 4: Modul schreiben**

`plugin/HeadFit.h`:

```cpp
#pragma once

namespace UBEComp::HeadFit {
    // kDataLoaded, after Records::Init: builds one fit per vanilla/UBE female head mesh pair and starts the half-second tick.
    void Install();
    // Foreign head parts are fitted in UBE mode: on, at least one fit built, the space check has not failed.
    bool Active();
}
```

`plugin/HeadFit.cpp`:

```cpp
#include "HeadFit.h"

#include "BodySwap.h"
#include "GameFiles.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"

#include <atomic>
#include <chrono>
#include <memory>
#include <optional>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <unordered_set>

namespace UBEComp::HeadFit {

    namespace {
        struct Fit {
            ubeconv::HeadFit field;
            ubeconv::PointIndex ube;  // the UBE head, for the space check
            bool checked = false;     // main thread: the player's UBE head was compared with `ube`
        };
        std::unordered_map<const RE::TESRace*, std::shared_ptr<Fit>> g_fits;  // vanilla race -> fit of its female heads
        std::atomic_bool g_off = false;                                       // the space check failed

        // Main thread only.
        struct Done {
            const RE::NiPoint3* data = nullptr;
            std::uint64_t sum = 0;
        };
        std::unordered_map<const RE::BSGeometry*, Done> g_done;  // shape -> its FOD after our last write (engine notes §12.4)
        std::unordered_set<std::string> g_skipLogged;

        using UpdateModelFace = std::uint32_t(RE::NiAVObject*);  // engine notes §12.2

        std::vector<ubeconv::Vector3> HeadVerts(const char* model) {
            const auto key = Logic::NormalizeMeshPath(model);
            nifly::NifFile nif;
            std::string error;
            if (!GameFiles::LoadNif(key, nif, error)) {
                logger::error("HeadFit: {}: {}", key, error);
                return {};
            }
            auto* shape = ubeconv::LargestShape(nif);
            auto verts = shape ? ubeconv::HeadBoneVerts(nif, shape) : std::vector<ubeconv::Vector3>{};
            if (verts.empty()) logger::error("HeadFit: {}: no shape skinned to the head bone", key);
            return verts;
        }

        std::uint64_t Checksum(const RE::NiPoint3* data, std::uint32_t count) {
            std::uint64_t h = 1469598103934665603ull;  // FNV-1a
            const auto* bytes = reinterpret_cast<const unsigned char*>(data);
            for (std::size_t i = 0; i < count * sizeof(RE::NiPoint3); ++i) h = (h ^ bytes[i]) * 1099511628211ull;
            return h;
        }

        // The player's head parts by EditorID, which is the shape name (engine notes §10.1); extra parts included.
        void Collect(RE::BGSHeadPart* part, std::unordered_map<std::string_view, RE::BGSHeadPart*>& out) {
            if (!part || !out.emplace(part->formEditorID.c_str(), part).second) return;
            for (auto* extra : part->extraParts) Collect(extra, out);
        }

        // Shape vertex space -> head-bone space: the skin-to-bone transform of ubeconv::kHeadBone, as
        // ubeconv::HeadBoneVerts does offline (engine notes §12.3). nullopt if the shape is not skinned to the head bone.
        std::optional<RE::NiTransform> ToHeadBone(RE::BSGeometry* geo) {
            auto* skin = geo->GetGeometryRuntimeData().skinInstance.get();
            auto* data = skin ? skin->skinData.get() : nullptr;
            if (!data || !skin->bones) return std::nullopt;
            for (std::uint32_t i = 0; i < data->GetBoneCount(); ++i) {
                const auto* bone = skin->bones[i];
                if (bone && bone->name == ubeconv::kHeadBone) {
                    return reinterpret_cast<const RE::NiSkinData::BoneData*>(data->GetBoneDataAddress(i))->skinToBone;
                }
            }
            return std::nullopt;
        }

        // FOD whose counts match the shape (engine notes §12.1), else nullptr.
        RE::BSFaceGenBaseMorphExtraData* UsableFod(RE::BSGeometry* geo) {
            auto* tri = geo->AsTriShape();
            auto* fod = geo->GetExtraData<RE::BSFaceGenBaseMorphExtraData>("FOD");
            if (!tri || !fod || !fod->vertexData) return nullptr;
            const std::uint32_t count = tri->GetTrishapeRuntimeData().vertexCount;
            return fod->vertexCount == count && fod->modelVertexCount == count ? fod : nullptr;
        }

        // The player's UBE head in head-bone space must lie on the UBE reference head, else the spaces differ.
        // 1.0: chargen morphs and sculpt move single regions by a few units, not the whole head.
        bool SpaceMatches(const RE::NiTransform& toBone, const RE::BSFaceGenBaseMorphExtraData* fod, const ubeconv::PointIndex& ube) {
            double sum = 0.0;
            for (std::uint32_t i = 0; i < fod->vertexCount; ++i) {
                const auto b = toBone * fod->vertexData[i];
                sum += ube.NearestDistance({b.x, b.y, b.z});
            }
            const double mean = sum / fod->vertexCount;
            logger::info("HeadFit: player head against the UBE reference, mean distance {:.3f}", mean);
            return mean < 1.0;
        }

        void Apply(const RE::NiTransform& toBone, RE::BSFaceGenBaseMorphExtraData* fod, const ubeconv::HeadFit& field) {
            const auto& s = State::GetSettings();
            const auto toShape = toBone.Invert();
            for (std::uint32_t i = 0; i < fod->vertexCount; ++i) {
                const auto b = toBone * fod->vertexData[i];
                const auto o = field.Offset({b.x, b.y, b.z}, s.headFitFadeStart, s.headFitFadeEnd);
                fod->vertexData[i] += toShape.rotate * (RE::NiPoint3(o.x, o.y, o.z) * toShape.scale);
            }
        }

        void Tick() {
            try {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* npc = player ? player->GetActorBase() : nullptr;
                const auto fit = g_off || !npc || !BodySwap::UbeHead() ? g_fits.end() : g_fits.find(player->GetRace());
                auto* face = fit != g_fits.end() ? player->GetFaceNode() : nullptr;
                if (!face) {
                    g_done.clear();
                    return;
                }
                std::unordered_map<std::string_view, RE::BGSHeadPart*> parts;
                for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) Collect(npc->headParts[i], parts);

                // Pass 1: the space check, once per fit, on the player's UBE head.
                auto& ref = *fit->second;
                for (auto& child : face->GetChildren()) {
                    if (ref.checked) break;
                    auto* geo = child ? child->AsDynamicTriShape() : nullptr;
                    const auto it = geo ? parts.find(geo->name.c_str()) : parts.end();
                    if (it == parts.end() || !Records::UbeMade(it->second) ||
                        it->second->type.get() != RE::BGSHeadPart::HeadPartType::kFace) {
                        continue;
                    }
                    const auto toBone = ToHeadBone(geo);
                    if (const auto* fod = UsableFod(geo); fod && toBone) {
                        ref.checked = true;
                        if (!SpaceMatches(*toBone, fod, ref.ube)) {
                            logger::error("HeadFit: head parts are not in the reference space, fitting off");
                            g_off = true;
                            return;
                        }
                    }
                }
                if (!ref.checked) return;  // no UBE head yet (the head is still being built)

                // Pass 2: fit every eligible shape whose FOD changed since our last write.
                static const REL::Relocation<UpdateModelFace> updateModelFace{RELOCATION_ID(26458, 27044)};
                std::unordered_map<const RE::BSGeometry*, Done> done;
                std::size_t fitted = 0;
                for (auto& child : face->GetChildren()) {
                    auto* geo = child ? child->AsDynamicTriShape() : nullptr;
                    const auto it = geo ? parts.find(geo->name.c_str()) : parts.end();
                    if (it == parts.end() || Records::UbeMade(it->second)) continue;
                    const auto type = it->second->type.get();
                    if (type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes) continue;
                    auto* fod = UsableFod(geo);
                    const auto toBone = ToHeadBone(geo);
                    if (!fod || !toBone) {
                        if (g_skipLogged.emplace(geo->name.c_str()).second) {
                            logger::warn("HeadFit: {} skipped, {}", geo->name.c_str(),
                                         fod ? "not skinned to the head bone" : "no FOD matching its vertex count");
                        }
                        continue;
                    }
                    const auto last = g_done.find(geo);
                    if (last != g_done.end() && last->second.data == fod->vertexData &&
                        last->second.sum == Checksum(fod->vertexData, fod->vertexCount)) {
                        done.emplace(geo, last->second);
                        continue;
                    }
                    Apply(*toBone, fod, ref.field);
                    updateModelFace(geo);
                    done.emplace(geo, Done{fod->vertexData, Checksum(fod->vertexData, fod->vertexCount)});
                    ++fitted;
                }
                g_done = std::move(done);
                if (fitted) logger::info("HeadFit: {} head part shapes fitted", fitted);
            } catch (const std::exception& e) {
                logger::error("HeadFit: exception in tick: {}", e.what());
            } catch (...) {
                logger::error("HeadFit: unknown exception in tick");
            }
        }
    }  // namespace

    void Install() {
        if (!State::GetSettings().headFit) {
            logger::info("HeadFit: off (bEnabled=0)");
            return;
        }
        const auto start = std::chrono::steady_clock::now();
        std::unordered_map<std::string, std::shared_ptr<Fit>> byPair;  // "vanilla|ube" mesh keys
        for (auto* vanilla : Records::VanillaRaces()) {
            const char* from = Records::DefaultFaceModel(vanilla, RE::SEX::kFemale);
            const char* to = Records::DefaultFaceModel(Records::UbeFor(vanilla), RE::SEX::kFemale);
            if (!from || !to) continue;
            const auto key = Logic::NormalizeMeshPath(from) + "|" + Logic::NormalizeMeshPath(to);
            auto it = byPair.find(key);
            if (it == byPair.end()) {
                auto vanillaHead = HeadVerts(from);
                auto ubeHead = HeadVerts(to);
                std::shared_ptr<Fit> fit;
                if (!vanillaHead.empty() && !ubeHead.empty()) {
                    fit.reset(new Fit{ubeconv::HeadFit(std::move(vanillaHead), ubeHead), ubeconv::PointIndex(ubeHead)});
                }
                it = byPair.emplace(key, std::move(fit)).first;
            }
            if (it->second) g_fits.emplace(vanilla, it->second);
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        if (g_fits.empty()) {
            logger::error("HeadFit: no readable head pair, foreign head parts stay hidden in UBE mode");
            return;
        }
        logger::info("HeadFit: {} head mesh pairs, {} races ({} ms)", byPair.size(), g_fits.size(), ms);
        std::thread([] {
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
                SKSE::GetTaskInterface()->AddTask(Tick);
            }
        }).detach();
    }

    bool Active() { return !g_fits.empty() && !g_off; }
}
```

Beim Kompilieren prüfen, nicht raten:
- `RE::NiTransform::Invert()`, `operator*(const NiPoint3&)`, `NiMatrix3 * NiPoint3`, `NiPoint3 * float` und `NiPoint3 +=` gibt es in CommonLib (`RE/N/NiTransform.h`, `NiMatrix3.h`, `NiPoint3.h`).
- `RE::NiSkinInstance::skinData`, `RE::NiSkinInstance::bones`, `RE::NiSkinData::GetBoneCount()`, `GetBoneDataAddress(i)` und `RE::NiSkinData::BoneData::skinToBone` (`RE/N/NiSkinInstance.h`, `NiSkinData.h`). `GetBoneDataAddress` statt `boneData[i]`, weil die Schrittweite zwischen Versionen abweicht.
- `bone->name == ubeconv::kHeadBone` vergleicht `BSFixedString` mit `const char*`; falls das nicht kompiliert, `std::string_view(bone->name.c_str()) == ubeconv::kHeadBone`.
- Weicht ein Name ab, den aus dem Header nehmen und im Bericht nennen.

- [ ] **Step 5: Verdrahten, Diagnose entfernen**

`plugin/main.cpp`: `#include "HeadFit.h"`, und nach `TryInstall("Figure", UBEComp::Figure::Install);`:

```cpp
                TryInstall("HeadFit", UBEComp::HeadFit::Install);
```

Die Diagnose `LogHead` entfernen:
- `plugin/BodySwap.cpp`: die ganze Funktion `void LogHead() { ... }` löschen
- `plugin/BodySwap.h`: die Deklaration `void LogHead();` samt Kommentar löschen
- `plugin/TintSwap.cpp`: die Zeile `BodySwap::LogHead();  // diagnostic: hair fitting` löschen

`CMakeLists.txt`, in der Plugin-Quellenliste alphabetisch einfügen:
- `plugin/GameFiles.cpp` und `plugin/GameFiles.h` nach `plugin/Figure.h`
- `plugin/HeadFit.cpp` und `plugin/HeadFit.h` danach

- [ ] **Step 6: Build**

Run: `cmd /c .\build.bat`
Expected: `BUILD_OK`. `grep -rn LogHead plugin` findet nichts mehr.

- [ ] **Step 7: Commit**

```bash
bash tools/privacy-check.sh   # muss CLEAN ausgeben
git add plugin/GameFiles.h plugin/GameFiles.cpp plugin/Eyes.cpp plugin/Records.h plugin/Records.cpp plugin/HeadFit.h plugin/HeadFit.cpp plugin/State.h plugin/State.cpp data/SKSE/Plugins/UBEComp.ini plugin/main.cpp plugin/BodySwap.h plugin/BodySwap.cpp plugin/TintSwap.cpp CMakeLists.txt
git commit -m "feat(headfit): fit the player's foreign head parts to the UBE head

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
```

---

### Task 4: RaceMenu-Filter und Dokumentation

**Files:**
- Modify: `plugin/Logic.h`, `plugin/Logic.cpp` (`HideInRaceMenu`)
- Modify: `tests/test_logic.cpp` (die beiden `HideInRaceMenu`-Tests, ein neuer)
- Modify: `plugin/Records.cpp` (`FilterRaceMenu`)
- Modify: `README.md`, `docs/TESTING.md`, `docs/superpowers/specs/2026-10-09-ube-comp-headfit-design.md`

**Interfaces:**
- Consumes: `UBEComp::HeadFit::Active()` (Task 3), `Eyes::UbeCompatible` (vorhanden)
- Produces: `bool Logic::HideInRaceMenu(bool ubeMode, std::uint32_t headPartType, bool ubeMade, bool ubeCompatible, bool headFit)`

- [ ] **Step 1: Tests anpassen und ergänzen**

In `tests/test_logic.cpp` bekommen alle Aufrufe in `HideInRaceMenu_OnlyTheActiveHeadInTheLists` und `HideInRaceMenu_CompatibleForeignEyesShowInUbeMode` ein fünftes Argument `false`. Diese Tests beschreiben damit das Verhalten ohne Head Fit, und das bleibt gleich. Danach anfügen:

```cpp
TEST(HideInRaceMenu_HeadFitShowsForeignPartsButFacesAndEyes) {
    constexpr std::uint32_t kFace = 1, kEyes = 2, kHair = 3, kFacialHair = 4, kScar = 5, kBrows = 6;
    CHECK(!HideInRaceMenu(true, kBrows, false, false, true));       // UBE on + head fit: foreign brows shown
    CHECK(!HideInRaceMenu(true, kScar, false, false, true));
    CHECK(!HideInRaceMenu(true, kFacialHair, false, false, true));
    CHECK(!HideInRaceMenu(true, kHair, false, false, true));
    CHECK(HideInRaceMenu(true, kFace, false, false, true));         // foreign faces never on the UBE head
    CHECK(HideInRaceMenu(true, kEyes, false, false, true));         // foreign eyes only if compatible (Spec C)
    CHECK(!HideInRaceMenu(true, kEyes, false, true, true));
    CHECK(!HideInRaceMenu(true, kBrows, true, false, true));        // UBE parts shown
    CHECK(HideInRaceMenu(false, kBrows, true, false, true));        // UBE off: unchanged
    CHECK(!HideInRaceMenu(false, kBrows, false, false, true));
}
```

- [ ] **Step 2: Build, Fehlschlag prüfen**

Run: `cmd /c .\build.bat`
Expected: Kompilierfehler, weil `HideInRaceMenu` nur vier Parameter hat.

- [ ] **Step 3: Implementieren**

`plugin/Logic.h`, Kommentar und Deklaration ersetzen:

```cpp
    // RaceMenu lists playable head parts only. UBE off: UBE-made parts are hidden. UBE on: UBE-made parts show; of the
    // foreign ones, faces stay hidden and eyes show only if `ubeCompatible` (Spec C). The other foreign types show if
    // `headFit` (Spec E fits them to the UBE head), else only hair (UBE makes vanilla hair valid for its races on purpose).
    // `ubeMade`: originally valid for a UBE race and for none of the mapped vanilla races.
    bool HideInRaceMenu(bool ubeMode, std::uint32_t headPartType, bool ubeMade, bool ubeCompatible, bool headFit);
```

`plugin/Logic.cpp`, Funktion ersetzen:

```cpp
    bool HideInRaceMenu(bool ubeMode, std::uint32_t headPartType, bool ubeMade, bool ubeCompatible, bool headFit) {
        constexpr std::uint32_t kFace = 1, kEyes = 2, kHair = 3;
        if (!ubeMode) return ubeMade;
        if (ubeMade) return false;
        if (headPartType == kFace) return true;
        if (headPartType == kEyes) return !ubeCompatible;
        return !headFit && headPartType != kHair;
    }
```

`plugin/Records.cpp`: `#include "HeadFit.h"` und in `FilterRaceMenu`:

```cpp
            const bool hide = Logic::HideInRaceMenu(ube, part->type.underlying(), ubeMade, Eyes::UbeCompatible(part),
                                                    HeadFit::Active());
```

Den Kommentar zu `FilterRaceMenu` in `plugin/Records.h` anpassen: "UBE on, UBE-made ones, all hair, and with head fit the other foreign parts except faces and incompatible eyes".

- [ ] **Step 4: Build, Tests grün**

Run: `cmd /c .\build.bat`
Expected: `BUILD_OK`

- [ ] **Step 5: Dokumentation**

`README.md`:
- In "Usage" nach der `[Eyes] bEnabled`-Zeile ergänzen:
  `- [HeadFit] bEnabled - 1: hair, brows, scars and other head parts from mods are fitted to the UBE head (default: 1).`
- Nach dem Abschnitt `## Eyes` einen Abschnitt einfügen:

```markdown
## Head parts from mods

In UBE mode RaceMenu also lists hair, hairlines, brows, scars and other head parts from mods. They are made for the
vanilla head; UBEComp moves them onto the UBE head for the player within about half a second (extra parts such as
lashes on eye mods included). Parts close to the head follow it fully; from `[HeadFit] fFadeStart` to `fFadeEnd`
(distance from the head) the fit fades out, so long hair keeps its fall. NPCs and the mod files stay unchanged. Faces
from mods stay hidden in UBE mode; eye mods follow the rules above. Turn it off with `[HeadFit] bEnabled=0`; then UBE
mode lists only UBE's own parts and hair, as before.
```

`docs/TESTING.md`: nach Abschnitt "7. Foreign eyes in UBE mode" einen Abschnitt `## 8. Head parts from mods in UBE mode` mit Einleitungssatz und Tabelle im Stil von Abschnitt 7 (`| Do | Expected | Result | Id |`), Ids H1 bis H9:

| Do | Expected | Id |
|---|---|---|
| Start the game, read the log. | `HeadFit: N head mesh pairs, M races (… ms)`; no `HeadFit:` error. | H1 |
| Female, UBE on, RaceMenu: pick a mod hair where the scalp showed through before. | Hair sits on the UBE head, no scalp through it; log `HeadFit: player head against the UBE reference, mean distance …` below 1.0 and `HeadFit: K head part shapes fitted`. | H1 |
| Pick mod brows and a mod scar. | Listed in UBE mode; sit on the skin, neither float nor sink in. | H2 |
| Pick an eye mod with a lash extra part. | Lashes sit on the UBE eyelids. | H2 |
| Talk to an NPC (lip sync), blink. | Hairline and brows stay on the head (engine notes §12, G1). | H3 |
| Move a face slider in RaceMenu (nose, forehead). | Hair stays on the head and does not drift outward; the log shows the refit once, not every half second (engine notes §12, G2). | H4 |
| Change the hairstyle several times in RaceMenu. | Every hairstyle fits. | H5 |
| Save, load. UBE off, then on again. | Fit back after the load; UBE off: vanilla head with the unfitted parts; on again: fitted. | H6 |
| A hair with SMP physics. | Fits and still moves (engine notes §12, G3). | H7 |
| An NPC with the same hairstyle. | Unchanged (no fit). | H8 |
| `[HeadFit] bEnabled=0`. | Log `HeadFit: off (bEnabled=0)`; UBE mode lists only UBE parts and hair, as before. | H9 |

Die `Result`-Spalte bleibt leer.

Spec E (`docs/superpowers/specs/2026-10-09-ube-comp-headfit-design.md`): einen Abschnitt `## Abweichungen (Plan 5)` vor "Offene Punkte für den Plan" einfügen. Er übernimmt die fünf Punkte aus dem Plan-Abschnitt "Abweichung von der Spec" in Kurzform:
- Kopfknochen-Raum
- Prüfsumme statt Markierung
- nur FOD plus `UpdateModelFace`
- Felder bei `kDataLoaded`
- Raumprüfung

Der Status-Kopf der Spec bleibt.

- [ ] **Step 6: Commit**

```bash
bash tools/privacy-check.sh   # muss CLEAN ausgeben
git add plugin/Logic.h plugin/Logic.cpp tests/test_logic.cpp plugin/Records.h plugin/Records.cpp README.md docs/TESTING.md docs/superpowers/specs/2026-10-09-ube-comp-headfit-design.md
git commit -m "feat(racemenu): show fitted foreign head parts in UBE mode

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>"
```

---

## Bekannte Grenzen (ponytail)

- Nach dem ersten Spieltest ersetzt eine Höhen-Projektion das Verschiebungsfeld (Spec, Abweichungen). Code und Tests oben zeigen noch das Feld.

- In-place-Änderungen am FOD (Sculpt, relative Morphs) erkennt der Takt am Vergleich mit dem zuletzt angepassten Stand und nimmt den alten Offset vor dem erneuten Anpassen heraus. Grenze: die Entscheidung ist eine Nächster-von-zwei-Heuristik.

# Plan 1: ubeconv – Kernbibliothek, CLI, Qualitätsmessung

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Eine C++-Bibliothek `ubeconv`, die eine an 3BA angepasste NIF in eine UBE-NIF plus `.tri`-Morphs umrechnet, dazu ein Entwickler-CLI und die Qualitätsmessung am Zen-Paar.

**Architecture:** Reine C++23-Bibliothek ohne Spielabhängigkeit. nifly liest und schreibt NIFs, nanoflann sucht nächste Nachbarn, tinyxml2 liest BodySlide-Projekte. Alle Geometrie wird im gemeinsamen Skelett-Raum („global“) verglichen. Plan 2 bindet dieselbe Bibliothek ins SKSE-Plugin ein.

**Tech Stack:** MSVC 14.44 (VS 2022 BuildTools), CMake 3.31 + Ninja aus den BuildTools, vcpkg (`%USERPROFILE%\vcpkg`), nifly (Git-Submodul, GPL-3), nanoflann, tinyxml2.

**Specs:** `docs/superpowers/specs/2026-10-06-ube-comp-autoconvert-design.md` (B), `docs/superpowers/specs/2026-10-05-ube-comp-design.md` (A).

## Global Constraints

- Lizenz: GPL-3.0-or-later (nifly ist GPL-3). `LICENSE` im Repo-Root.
- Persistentes ist **Englisch**: Code, Kommentare, Commit-Messages, Messprotokolle. Mit dem Nutzer wird Deutsch gesprochen.
- Commit-Identität ist repo-lokal `dstNr <325669717+dstNr@users.noreply.github.com>`. Nie die globale Identität verwenden.
- **Privacy:** Der echte Name des Autors darf nirgends auftauchen: nicht in Dateien, Commits, Pfaden in Doku oder Code, und nicht in Binärdateien. Vor **jedem** Commit und Push gilt:
  `out=$(bash tools/privacy-check.sh); [ "$out" = "CLEAN" ] && git commit ...`.
  Bei jeder anderen Ausgabe wird nicht committet. Commits laufen aus der Bash, nie aus PowerShell.
- Keine absoluten Benutzerpfade in Repo-Dateien. Stattdessen `%USERPROFILE%` bzw. Umgebungsvariablen verwenden.
- Testdaten (UBE, Referenzen, Zen-Paar) kommen **nie** ins Repo (fremde Rechte). Sie liegen unter `%UBECOMP_TESTDATA%`.
- v1 betrifft nur die weiblichen UBE-SliderSets (`UBE SE 2.0 Release Body`/`Hands`/`Feet`, nicht die `… Male`-Sets).
- Bestätigte Dateiformate (Spec B, Abschnitt „Bestätigte Formate“): `.osd` mit Magic `0x4F534400` und Version 1; `.tri` mit `PIRT`, `int16`-Komponenten × `float`-Multiplikator und abschließendem `uint16` 0.
- Kein Test-Framework. Tests sind ein eigenes Executable mit `CHECK`-Makro (aktiv auch in Release-Builds).

## Dateistruktur

| Datei | Verantwortung |
|---|---|
| `CMakeLists.txt` | Targets `ubeconv` (static lib), `ubeconv-cli`, `ubeconv-tests` |
| `vcpkg.json`, `vcpkg-configuration.json` | nanoflann, tinyxml2 |
| `build.bat` | vcvars, Configure, Build, ctest (reines ASCII) |
| `tools/privacy-check.sh` | Prüfung auf den echten Namen (fail-closed) |
| `extern/nifly` | Submodul |
| `core/ubeconv.h` | gesamte öffentliche API der Bibliothek |
| `core/Formats.cpp` | `.osd` lesen/schreiben, `.osp` lesen, `.tri` lesen/schreiben |
| `core/Interp.cpp` | `PointIndex` (k-NN + inverse Abstandsgewichte), `Blend`, `DetectRefSign`, `KeepMap` |
| `core/Mesh.cpp` | Skelett-Raum-Transformationen, `LoadSliderBody`, `MergeBodies`, `ClassifyTexture`/`ClassifyShape` |
| `core/Convert.cpp` | `LoadAssets`, `Convert` |
| `core/Compare.cpp` | `Compare` (Abstände zweier NIFs pro Shape) |
| `cli/main.cpp` | `inspect`, `refsign`, `convert`, `compare` |
| `tests/check.h`, `tests/main.cpp` | Mini-Testrunner |
| `tests/test_formats.cpp`, `tests/test_interp.cpp`, `tests/test_mesh.cpp`, `tests/test_convert.cpp` | Tests |
| `docs/measurements/baseline.md` | Messergebnisse (Task 8) |

---

### Task 1: Repo-Gerüst, Privacy-Check, Build mit leerem Test

**Files:**
- Create: `tools/privacy-check.sh`, `.gitignore`, `.gitattributes`, `LICENSE` (Kopie aus nifly), `CMakeLists.txt`, `vcpkg.json`, `vcpkg-configuration.json`, `build.bat`, `core/ubeconv.h`, `core/Formats.cpp`, `tests/check.h`, `tests/main.cpp`, `tests/test_formats.cpp`
- Submodule: `extern/nifly`

**Interfaces:**
- Produces: `tools/privacy-check.sh` (gibt exakt `CLEAN` aus oder verweigert), Target `ubeconv`, Testrunner mit `TEST(name)`, `CHECK(cond)`, `CHECK_NEAR(a, b, eps)`.

- [ ] **Step 1: Privacy-Check anlegen**

`tools/privacy-check.sh`:

```sh
#!/bin/sh
# Prints CLEAN and exits 0 only when neither tracked content nor git metadata contains the
# author's real name. The name is read from the JADEGATE_REAL_NAME user environment variable
# and is never printed. Every error refuses (fail closed).
name="$(powershell -NoProfile -c "[Environment]::GetEnvironmentVariable('JADEGATE_REAL_NAME','User')" | tr -d '\r')"
[ -n "$name" ] || { echo "REFUSED: JADEGATE_REAL_NAME is not set"; exit 1; }
pat="$(printf '%s' "$name" | tr -s ' ' '|')"

git grep --cached -I -i -q -E "$pat"; rc=$?
[ "$rc" -eq 1 ] || { echo "REFUSED: tracked content (rc=$rc)"; exit 1; }

meta="$(git log --all --format='%an %ae %cn %ce %B' 2>/dev/null; git config user.name; git config user.email)"
printf '%s\n' "$meta" | grep -i -q -E "$pat"; rc=$?
[ "$rc" -eq 1 ] || { echo "REFUSED: git metadata (rc=$rc)"; exit 1; }

echo CLEAN
```

- [ ] **Step 2: Den Check einmal scheitern lassen (Negativkontrolle)**

```bash
cd /h/UBE-Comp
first="$(powershell -NoProfile -c "[Environment]::GetEnvironmentVariable('JADEGATE_REAL_NAME','User')" | tr -d '\r' | cut -d' ' -f1)"
printf '%s\n' "$first" > ctl.txt && git add ctl.txt
bash tools/privacy-check.sh; echo "exit=$?"
git rm -q --cached ctl.txt && rm ctl.txt
bash tools/privacy-check.sh; echo "exit=$?"
```

Expected: zuerst `REFUSED: tracked content (rc=0)` und `exit=1`, danach `CLEAN` und `exit=0`. Den Namen nie ausgeben.

- [ ] **Step 3: nifly als Submodul einbinden und Lizenz übernehmen**

```bash
cd /h/UBE-Comp
git submodule add https://github.com/ousnius/nifly.git extern/nifly
git -C extern/nifly log -1 --format='%H %ad'
head -3 extern/nifly/LICENSE
cp extern/nifly/LICENSE LICENSE
```

Expected: Die erste Zeile von `LICENSE` enthält `GNU GENERAL PUBLIC LICENSE`. Den Commit-Hash im Commit-Text nennen (Pinning).

- [ ] **Step 4: Build-Dateien schreiben**

`.gitignore`:

```
build/
*.user
.vs/
```

`.gitattributes`:

```
*.bat text eol=crlf
*.sh  text eol=lf
```

`vcpkg.json`:

```json
{
  "name": "ube-comp",
  "version-string": "0.1.0",
  "dependencies": ["nanoflann", "tinyxml2"],
  "builtin-baseline": "cf1c7380e710d5d2b483b0645eaf442704971bac"
}
```

`vcpkg-configuration.json`:

```json
{
  "default-registry": {
    "kind": "git",
    "repository": "https://github.com/microsoft/vcpkg",
    "baseline": "cf1c7380e710d5d2b483b0645eaf442704971bac"
  },
  "registries": []
}
```

`CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.21)
project(UBEComp VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# nifly: NIF read/write, GPL-3 (the reason this project is GPL-3). Its own tests stay out.
add_subdirectory(extern/nifly EXCLUDE_FROM_ALL)
find_package(nanoflann CONFIG REQUIRED)
find_package(tinyxml2 CONFIG REQUIRED)

add_library(ubeconv STATIC
    core/ubeconv.h
    core/Formats.cpp
)
target_include_directories(ubeconv PUBLIC core)
target_link_libraries(ubeconv PUBLIC nifly PRIVATE nanoflann::nanoflann tinyxml2::tinyxml2)

enable_testing()
add_executable(ubeconv-tests
    tests/check.h
    tests/main.cpp
    tests/test_formats.cpp
)
target_link_libraries(ubeconv-tests PRIVATE ubeconv)
add_test(NAME ubeconv-tests COMMAND ubeconv-tests)

if (MSVC)
    foreach(t ubeconv ubeconv-tests)
        target_compile_options(${t} PRIVATE /permissive- /Zc:preprocessor /utf-8)
    endforeach()
    # Privacy: keep the build path (which contains the user folder) out of every binary.
    target_link_options(ubeconv-tests PRIVATE /PDBALTPATH:%_PDB%)
endif()
```

`build.bat` (reines ASCII):

```bat
@echo off
REM Configure, build and test UBE-Comp. Keep this file pure ASCII.
call "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1
set "VS_CMAKE=C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\Common7\IDE\CommonExtensions\Microsoft\CMake"
set "PATH=%VS_CMAKE%\CMake\bin;%VS_CMAKE%\Ninja;%PATH%"
if not defined VCPKG_ROOT set "VCPKG_ROOT=%USERPROFILE%\vcpkg"

cmake -S "%~dp0." -B "%~dp0build" -G Ninja ^
  -DCMAKE_BUILD_TYPE=RelWithDebInfo ^
  -DVCPKG_TARGET_TRIPLET=x64-windows-static-md ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake"
if errorlevel 1 exit /b 1
cmake --build "%~dp0build"
if errorlevel 1 exit /b 1
ctest --test-dir "%~dp0build" --output-on-failure
if errorlevel 1 exit /b 1
echo BUILD_OK
```

- [ ] **Step 5: Testrunner und leere Bibliothek**

`tests/check.h`:

```cpp
#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>
#include <vector>

inline int g_failures = 0;

inline std::vector<std::pair<const char*, std::function<void()>>>& TestRegistry() {
    static std::vector<std::pair<const char*, std::function<void()>>> r;
    return r;
}

struct TestRegistrar {
    TestRegistrar(const char* name, std::function<void()> fn) { TestRegistry().emplace_back(name, std::move(fn)); }
};

#define TEST(name)                                          \
    static void name();                                     \
    static TestRegistrar registrar_##name(#name, name);     \
    static void name()

// Active in every build type, unlike assert().
#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::fprintf(stderr, "%s:%d CHECK(%s) failed\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                                \
        }                                                                                \
    } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
```

`tests/main.cpp`:

```cpp
#include "check.h"

#include <exception>

int main() {
    for (auto& [name, fn] : TestRegistry()) {
        const int before = g_failures;
        try {
            fn();
        } catch (const std::exception& e) {
            std::fprintf(stderr, "%s threw: %s\n", name, e.what());
            ++g_failures;
        }
        std::printf("%s %s\n", g_failures == before ? "PASS" : "FAIL", name);
    }
    std::printf("%d failure(s)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
```

`core/ubeconv.h` (Anfang, wird in den folgenden Tasks erweitert):

```cpp
#pragma once

#include <NifFile.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ubeconv {

using nifly::Vector3;

// Sparse per-vertex offsets keyed by vertex index. 32-bit keys so merged point clouds can
// exceed 65535; the BodySlide file formats themselves are limited to uint16 (checked on IO).
using SparseDiff = std::unordered_map<std::uint32_t, Vector3>;

}  // namespace ubeconv
```

`core/Formats.cpp`:

```cpp
#include "ubeconv.h"
```

`tests/test_formats.cpp`:

```cpp
#include "check.h"

#include "ubeconv.h"

TEST(Runner_Works) { CHECK(1 + 1 == 2); }
```

- [ ] **Step 6: Bauen und Tests laufen lassen**

Run: `cmd //c build.bat`
Expected: `PASS Runner_Works`, `0 failure(s)`, `BUILD_OK`. Der erste Lauf baut vcpkg-Pakete, das dauert ein paar Minuten.

Falls `add_subdirectory(extern/nifly)` kein Target `nifly` erzeugt: den Target-Namen aus `extern/nifly/CMakeLists.txt` (`add_library(...)`) übernehmen und in `target_link_libraries` einsetzen.

- [ ] **Step 7: Commit**

```bash
cd /h/UBE-Comp && git add -A
out=$(bash tools/privacy-check.sh); echo "$out"
[ "$out" = "CLEAN" ] && git commit -q -F - <<'EOF'
build: scaffold ubeconv library, test runner and privacy check

nifly pinned as submodule at <hash from step 3>. License GPL-3.0 taken from nifly.

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
EOF
```

---

### Task 2: BodySlide-Formate (`.osd`, `.osp`, `.tri`)

**Files:**
- Modify: `core/ubeconv.h`, `core/Formats.cpp`
- Test: `tests/test_formats.cpp`

**Interfaces:**
- Consumes: `SparseDiff` (Task 1).
- Produces:
  - `std::map<std::string, SparseDiff> ReadOsd(const std::filesystem::path&)`
  - `void WriteOsd(const std::filesystem::path&, const std::map<std::string, SparseDiff>&)`
  - `struct OspData { std::string name, target; bool local; std::string osdFile, entry; }`
  - `struct OspSlider { std::string name; float small, big; bool invert; std::vector<OspData> data; }`
  - `struct OspShape { std::string name, dataFolder; }`
  - `struct OspSet { std::string name, dataFolder, sourceFile, outputPath, outputFile; std::vector<OspShape> shapes; std::vector<OspSlider> sliders; }`
  - `std::vector<OspSet> ReadOsp(const std::filesystem::path&)`
  - `struct TriMorph { std::string name; SparseDiff diff; }`, `struct TriShape { std::string name; std::vector<TriMorph> morphs; }`
  - `void WriteTri(const std::filesystem::path&, const std::vector<TriShape>&)`, `std::vector<TriShape> ReadTri(const std::filesystem::path&)`

- [ ] **Step 1: Failing Tests schreiben**

`tests/test_formats.cpp` ersetzt den Platzhalter-Test komplett:

```cpp
#include "check.h"

#include "ubeconv.h"

#include <cstdio>
#include <fstream>

using namespace ubeconv;

namespace {
    std::filesystem::path Temp(const char* name) { return std::filesystem::temp_directory_path() / name; }
}

TEST(Osd_RoundTrip) {
    std::map<std::string, SparseDiff> data;
    data["BaseShapeSkinny"][0] = Vector3(1.0f, 2.0f, 3.0f);
    data["BaseShapeSkinny"][65535] = Vector3(-0.5f, 0.0f, 0.25f);
    data["BaseShapeEmpty"];
    const auto file = Temp("ubeconv_test.osd");
    WriteOsd(file, data);
    const auto back = ReadOsd(file);
    CHECK(back.size() == 2);
    CHECK(back.at("BaseShapeSkinny").size() == 2);
    CHECK_NEAR(back.at("BaseShapeSkinny").at(65535).z, 0.25f, 1e-6f);
    CHECK(back.at("BaseShapeEmpty").empty());
}

TEST(Osd_RejectsWrongMagic) {
    const auto file = Temp("ubeconv_bad.osd");
    std::ofstream(file, std::ios::binary) << "NOPE";
    bool threw = false;
    try { ReadOsd(file); } catch (const std::exception&) { threw = true; }
    CHECK(threw);
}

TEST(Osp_ParsesSetsShapesSlidersData) {
    const auto file = Temp("ubeconv_test.osp");
    std::ofstream(file) << R"(<?xml version="1.0" encoding="UTF-8"?>
<SliderSetInfo version="1">
    <SliderSet name="UBE SE 2.0 Release Body">
        <DataFolder>UBE SE 2.0 Release Body</DataFolder>
        <SourceFile>UBE SE 2.0 Release Body.nif</SourceFile>
        <OutputPath>Meshes\!UBE\Body</OutputPath>
        <OutputFile GenWeights="true">femalebody_tangent</OutputFile>
        <Shape target="BaseShape" DataFolder="UBE SE 2.0 Release Body">BaseShape</Shape>
        <Slider name="NeckSize__HEAD&gt;" invert="false" small="100" big="0">
            <Data name="BaseShapeNeckSize__HEAD&gt;" target="BaseShape" local="true">UBE SE 2.0 Release Body.osd\BaseShapeNeckSize__HEAD&gt;</Data>
        </Slider>
    </SliderSet>
    <SliderSet name="Male">
        <DataFolder>X</DataFolder>
        <SourceFile>X.nif</SourceFile>
        <Shape target="BaseShape">BaseShape</Shape>
    </SliderSet>
</SliderSetInfo>)";
    const auto sets = ReadOsp(file);
    CHECK(sets.size() == 2);
    const auto& s = sets[0];
    CHECK(s.name == "UBE SE 2.0 Release Body");
    CHECK(s.outputPath == "Meshes\\!UBE\\Body");
    CHECK(s.outputFile == "femalebody_tangent");
    CHECK(s.shapes.size() == 1 && s.shapes[0].dataFolder == "UBE SE 2.0 Release Body");
    CHECK(s.sliders.size() == 1);
    CHECK(s.sliders[0].name == "NeckSize__HEAD>");
    CHECK_NEAR(s.sliders[0].small, 100.0f, 1e-6f);
    const auto& d = s.sliders[0].data.at(0);
    CHECK(d.local && d.target == "BaseShape");
    CHECK(d.osdFile == "UBE SE 2.0 Release Body.osd");
    CHECK(d.entry == "BaseShapeNeckSize__HEAD>");
    CHECK(sets[1].shapes[0].dataFolder.empty());
}

TEST(Tri_RoundTripWithinQuantisation) {
    std::vector<TriShape> shapes(1);
    shapes[0].name = "Cuirass";
    shapes[0].morphs.push_back({"Breasts", {}});
    shapes[0].morphs[0].diff[3] = Vector3(0.5f, -1.0f, 0.0f);
    shapes[0].morphs[0].diff[7] = Vector3(0.0f, 0.0f, 2.0f);
    const auto file = Temp("ubeconv_test.tri");
    WriteTri(file, shapes);
    const auto back = ReadTri(file);
    CHECK(back.size() == 1 && back[0].name == "Cuirass");
    CHECK(back[0].morphs.size() == 1 && back[0].morphs[0].name == "Breasts");
    const float step = 2.0f / 32767.0f;  // largest component / int16 range
    CHECK_NEAR(back[0].morphs[0].diff.at(3).y, -1.0f, step);
    CHECK_NEAR(back[0].morphs[0].diff.at(7).z, 2.0f, step);
    // Header "PIRT", trailing uint16 0 (UV morph count) as BodySlide writes it.
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    const auto size = static_cast<std::size_t>(in.tellg());
    in.seekg(static_cast<std::streamoff>(size - 2));
    std::uint16_t tail = 1;
    in.read(reinterpret_cast<char*>(&tail), 2);
    CHECK(tail == 0);
}
```

- [ ] **Step 2: Bauen, Fehlschlag prüfen**

Run: `cmd //c build.bat`
Expected: Compile-Fehler, `ReadOsd`, `ReadOsp`, `WriteTri` und so weiter sind nicht deklariert.

- [ ] **Step 3: API in `core/ubeconv.h` ergänzen** (vor der schließenden `}` des Namespace)

```cpp
// ---- BodySlide slider data (.osd) ----
// Key: entry name as stored in the file (shape name + slider name, e.g. "3BA to UBE3ba").
std::map<std::string, SparseDiff> ReadOsd(const std::filesystem::path& file);
void WriteOsd(const std::filesystem::path& file, const std::map<std::string, SparseDiff>& data);

// ---- BodySlide project (.osp) ----
struct OspData {
    std::string name;     // data name, e.g. "BaseShapeSkinnyMorph"
    std::string target;   // shape name
    bool local = false;   // true: osd in the set's DataFolder; false: in the shape's DataFolder
    std::string osdFile;  // e.g. "UBE SE 2.0 Release Body.osd"
    std::string entry;    // entry name inside the osd
};
struct OspSlider {
    std::string name;
    float small = 0.0f;  // percent 0..100, used for the _0 mesh
    float big = 0.0f;    // percent 0..100, used for the _1 mesh
    bool invert = false;
    std::vector<OspData> data;
};
struct OspShape {
    std::string name;
    std::string dataFolder;  // set only for shared reference shapes such as a body
};
struct OspSet {
    std::string name, dataFolder, sourceFile, outputPath, outputFile;
    std::vector<OspShape> shapes;
    std::vector<OspSlider> sliders;
};
std::vector<OspSet> ReadOsp(const std::filesystem::path& file);

// ---- RaceMenu body morphs (.tri as BodySlide writes it) ----
struct TriMorph {
    std::string name;
    SparseDiff diff;
};
struct TriShape {
    std::string name;
    std::vector<TriMorph> morphs;
};
void WriteTri(const std::filesystem::path& file, const std::vector<TriShape>& shapes);
std::vector<TriShape> ReadTri(const std::filesystem::path& file);
```

- [ ] **Step 4: `core/Formats.cpp` implementieren**

```cpp
#include "ubeconv.h"

#include <tinyxml2.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace ubeconv {

namespace {
    constexpr std::uint32_t kOsdMagic = 0x4F534400;
    constexpr std::uint32_t kOsdVersion = 1;

    template <class T>
    T Read(std::istream& in) {
        T v{};
        in.read(reinterpret_cast<char*>(&v), sizeof(T));
        if (!in) throw std::runtime_error("unexpected end of file");
        return v;
    }
    template <class T>
    void Write(std::ostream& out, T v) { out.write(reinterpret_cast<const char*>(&v), sizeof(T)); }

    std::string ReadName8(std::istream& in) {
        const auto len = Read<std::uint8_t>(in);
        std::string s(len, '\0');
        in.read(s.data(), len);
        if (!in) throw std::runtime_error("unexpected end of file");
        return s;
    }
    void WriteName8(std::ostream& out, const std::string& s) {
        if (s.size() > 255) throw std::runtime_error("name longer than 255 bytes: " + s);
        Write<std::uint8_t>(out, static_cast<std::uint8_t>(s.size()));
        out.write(s.data(), static_cast<std::streamsize>(s.size()));
    }
    std::uint16_t Checked16(std::size_t v, const char* what) {
        if (v > 0xFFFF) throw std::runtime_error(std::string(what) + " exceeds 65535");
        return static_cast<std::uint16_t>(v);
    }
    std::vector<std::pair<std::uint32_t, Vector3>> Sorted(const SparseDiff& d) {
        std::vector<std::pair<std::uint32_t, Vector3>> v(d.begin(), d.end());
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        return v;
    }

    std::string Text(const tinyxml2::XMLElement* parent, const char* child) {
        const auto* e = parent->FirstChildElement(child);
        const char* t = e ? e->GetText() : nullptr;
        return t ? t : "";
    }
    std::string Attr(const tinyxml2::XMLElement* e, const char* name) {
        const char* a = e->Attribute(name);
        return a ? a : "";
    }
}  // namespace

std::map<std::string, SparseDiff> ReadOsd(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + file.string());
    if (Read<std::uint32_t>(in) != kOsdMagic) throw std::runtime_error("not an OSD file: " + file.string());
    if (Read<std::uint32_t>(in) != kOsdVersion) throw std::runtime_error("unsupported OSD version: " + file.string());
    const auto count = Read<std::uint32_t>(in);
    std::map<std::string, SparseDiff> result;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& diff = result[ReadName8(in)];
        const auto n = Read<std::uint16_t>(in);
        for (std::uint16_t j = 0; j < n; ++j) {
            const auto index = Read<std::uint16_t>(in);
            const auto x = Read<float>(in), y = Read<float>(in), z = Read<float>(in);
            diff[index] = Vector3(x, y, z);
        }
    }
    return result;
}

void WriteOsd(const std::filesystem::path& file, const std::map<std::string, SparseDiff>& data) {
    std::ofstream out(file, std::ios::binary);
    if (!out) throw std::runtime_error("cannot write " + file.string());
    Write(out, kOsdMagic);
    Write(out, kOsdVersion);
    Write<std::uint32_t>(out, static_cast<std::uint32_t>(data.size()));
    for (const auto& [name, diff] : data) {
        WriteName8(out, name);
        Write(out, Checked16(diff.size(), "OSD diff count"));
        for (const auto& [index, v] : Sorted(diff)) {
            Write(out, Checked16(index, "OSD vertex index"));
            Write(out, v.x);
            Write(out, v.y);
            Write(out, v.z);
        }
    }
}

std::vector<OspSet> ReadOsp(const std::filesystem::path& file) {
    // _wfopen so non-ASCII project paths load; tinyxml2 strips the UTF-8 BOM itself.
    FILE* fp = _wfopen(file.c_str(), L"rb");
    if (!fp) throw std::runtime_error("cannot open " + file.string());
    tinyxml2::XMLDocument doc;
    const auto err = doc.LoadFile(fp);
    std::fclose(fp);
    if (err != tinyxml2::XML_SUCCESS) throw std::runtime_error("invalid XML: " + file.string());
    const auto* root = doc.FirstChildElement("SliderSetInfo");
    if (!root) throw std::runtime_error("no SliderSetInfo: " + file.string());

    std::vector<OspSet> sets;
    for (auto* e = root->FirstChildElement("SliderSet"); e; e = e->NextSiblingElement("SliderSet")) {
        OspSet set;
        set.name = Attr(e, "name");
        set.dataFolder = Text(e, "DataFolder");
        set.sourceFile = Text(e, "SourceFile");
        set.outputPath = Text(e, "OutputPath");
        set.outputFile = Text(e, "OutputFile");
        for (auto* s = e->FirstChildElement("Shape"); s; s = s->NextSiblingElement("Shape")) {
            set.shapes.push_back({s->GetText() ? s->GetText() : "", Attr(s, "DataFolder")});
        }
        for (auto* sl = e->FirstChildElement("Slider"); sl; sl = sl->NextSiblingElement("Slider")) {
            OspSlider slider;
            slider.name = Attr(sl, "name");
            slider.small = sl->FloatAttribute("small", 0.0f);
            slider.big = sl->FloatAttribute("big", 0.0f);
            slider.invert = Attr(sl, "invert") == "true";
            for (auto* d = sl->FirstChildElement("Data"); d; d = d->NextSiblingElement("Data")) {
                OspData data;
                data.name = Attr(d, "name");
                data.target = Attr(d, "target");
                data.local = Attr(d, "local") == "true";
                const std::string ref = d->GetText() ? d->GetText() : "";
                const auto pos = ref.find(".osd\\");
                if (pos != std::string::npos) {
                    data.osdFile = ref.substr(0, pos + 4);
                    data.entry = ref.substr(pos + 5);
                }
                slider.data.push_back(std::move(data));
            }
            set.sliders.push_back(std::move(slider));
        }
        sets.push_back(std::move(set));
    }
    return sets;
}

void WriteTri(const std::filesystem::path& file, const std::vector<TriShape>& shapes) {
    std::ofstream out(file, std::ios::binary);
    if (!out) throw std::runtime_error("cannot write " + file.string());
    out.write("PIRT", 4);
    Write(out, Checked16(shapes.size(), "TRI shape count"));
    for (const auto& shape : shapes) {
        WriteName8(out, shape.name);
        Write(out, Checked16(shape.morphs.size(), "TRI morph count"));
        for (const auto& morph : shape.morphs) {
            WriteName8(out, morph.name);
            float maxAbs = 0.0f;
            for (const auto& [i, v] : morph.diff) {
                maxAbs = std::max({maxAbs, std::abs(v.x), std::abs(v.y), std::abs(v.z)});
            }
            const float mult = maxAbs > 0.0f ? maxAbs / 32767.0f : 1.0f;
            Write(out, mult);
            Write(out, Checked16(morph.diff.size(), "TRI vertex count"));
            for (const auto& [index, v] : Sorted(morph.diff)) {
                Write(out, Checked16(index, "TRI vertex index"));
                Write(out, static_cast<std::int16_t>(std::lround(v.x / mult)));
                Write(out, static_cast<std::int16_t>(std::lround(v.y / mult)));
                Write(out, static_cast<std::int16_t>(std::lround(v.z / mult)));
            }
        }
    }
    Write<std::uint16_t>(out, 0);  // UV morph count, always 0 here
}

std::vector<TriShape> ReadTri(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + file.string());
    char magic[4]{};
    in.read(magic, 4);
    if (!in || std::string(magic, 4) != "PIRT") throw std::runtime_error("not a TRI file: " + file.string());
    std::vector<TriShape> shapes(Read<std::uint16_t>(in));
    for (auto& shape : shapes) {
        shape.name = ReadName8(in);
        shape.morphs.resize(Read<std::uint16_t>(in));
        for (auto& morph : shape.morphs) {
            morph.name = ReadName8(in);
            const auto mult = Read<float>(in);
            const auto n = Read<std::uint16_t>(in);
            for (std::uint16_t j = 0; j < n; ++j) {
                const auto index = Read<std::uint16_t>(in);
                const auto x = Read<std::int16_t>(in), y = Read<std::int16_t>(in), z = Read<std::int16_t>(in);
                morph.diff[index] = Vector3(x * mult, y * mult, z * mult);
            }
        }
    }
    return shapes;
}

}  // namespace ubeconv
```

- [ ] **Step 5: Bauen und testen**

Run: `cmd //c build.bat`
Expected: `PASS Osd_RoundTrip`, `PASS Osd_RejectsWrongMagic`, `PASS Osp_ParsesSetsShapesSlidersData`, `PASS Tri_RoundTripWithinQuantisation`, `BUILD_OK`.

- [ ] **Step 6: Commit** (mit Privacy-Check wie in Task 1, Message `feat(core): read and write BodySlide osd, osp and tri files`)

---

### Task 3: Nachbarsuche und Gewichte (`PointIndex`, `Blend`, `DetectRefSign`, `KeepMap`)

**Files:**
- Create: `core/Interp.cpp`, `tests/test_interp.cpp`
- Modify: `core/ubeconv.h`, `CMakeLists.txt` (beide Dateien in die Targets aufnehmen)

**Interfaces:**
- Consumes: `SparseDiff`, `Vector3`.
- Produces:
  - `class PointIndex { explicit PointIndex(std::vector<Vector3>); struct Hit { std::uint32_t index; float weight; }; std::vector<Hit> Query(const Vector3&, std::size_t k = 8) const; float NearestDistance(const Vector3&) const; const std::vector<Vector3>& Points() const; }`
  - `Vector3 Blend(const std::vector<PointIndex::Hit>&, const SparseDiff&)`
  - `float DetectRefSign(const std::vector<Vector3>& refBase, const SparseDiff& refOffsets, const PointIndex& target)`, Ergebnis `+1.0f` oder `-1.0f`
  - `std::vector<std::int32_t> KeepMap(std::size_t count, const std::vector<std::uint32_t>& dropped)`: neuer Index pro altem Index oder -1

- [ ] **Step 1: Failing Tests**

`tests/test_interp.cpp`:

```cpp
#include "check.h"

#include "ubeconv.h"

using namespace ubeconv;

TEST(PointIndex_ExactHitTakesThatPointOnly) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(10, 0, 0), Vector3(0, 10, 0)});
    const auto hits = idx.Query(Vector3(10, 0, 0), 8);
    CHECK(hits.size() == 1);
    CHECK(hits[0].index == 1);
    CHECK_NEAR(hits[0].weight, 1.0f, 1e-6f);
}

TEST(PointIndex_MidpointSplitsEvenly) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(2, 0, 0)});
    const auto hits = idx.Query(Vector3(1, 0, 0), 2);
    CHECK(hits.size() == 2);
    CHECK_NEAR(hits[0].weight, 0.5f, 1e-5f);
    CHECK_NEAR(hits[1].weight, 0.5f, 1e-5f);
}

TEST(PointIndex_KLargerThanCloud) {
    PointIndex idx({Vector3(0, 0, 0), Vector3(1, 0, 0)});
    CHECK(idx.Query(Vector3(0.3f, 0, 0), 8).size() == 2);
}

TEST(Blend_WeightsSparseOffsets) {
    SparseDiff d;
    d[0] = Vector3(0, 0, 2);  // index 1 has no entry: counts as zero
    const std::vector<PointIndex::Hit> hits{{0, 0.25f}, {1, 0.75f}};
    CHECK_NEAR(Blend(hits, d).z, 0.5f, 1e-6f);
}

TEST(DetectRefSign_PicksDirectionTowardsTarget) {
    std::vector<Vector3> base;
    SparseDiff up;
    std::vector<Vector3> above, below;
    for (int i = 0; i < 64; ++i) {
        const float x = static_cast<float>(i % 8), y = static_cast<float>(i / 8);
        base.emplace_back(x, y, 0.0f);
        up[static_cast<std::uint32_t>(i)] = Vector3(0, 0, 1);
        above.emplace_back(x, y, 1.0f);
        below.emplace_back(x, y, -1.0f);
    }
    CHECK(DetectRefSign(base, up, PointIndex(above)) > 0.0f);
    CHECK(DetectRefSign(base, up, PointIndex(below)) < 0.0f);
}

TEST(KeepMap_RenumbersSurvivors) {
    const auto map = KeepMap(5, {1, 3});
    CHECK(map.size() == 5);
    CHECK(map[0] == 0 && map[1] == -1 && map[2] == 1 && map[3] == -1 && map[4] == 2);
}
```

In `CMakeLists.txt` `core/Interp.cpp` zu `ubeconv` und `tests/test_interp.cpp` zu `ubeconv-tests` hinzufügen.

- [ ] **Step 2: Bauen, Fehlschlag prüfen**

Run: `cmd //c build.bat`
Expected: Compile-Fehler, `PointIndex` ist unbekannt.

- [ ] **Step 3: API ergänzen** (`core/ubeconv.h`, `#include <memory>` oben ergänzen)

```cpp
// ---- Nearest-neighbour interpolation ----
// k nearest points with inverse-square-distance weights summing to 1.
class PointIndex {
public:
    struct Hit {
        std::uint32_t index;
        float weight;
    };

    explicit PointIndex(std::vector<Vector3> points);
    ~PointIndex();
    PointIndex(PointIndex&&) noexcept;
    PointIndex& operator=(PointIndex&&) noexcept;

    // An exact hit (distance < 1e-6) returns that single point with weight 1, so a vertex
    // sitting on a reference vertex receives exactly that vertex's offset.
    std::vector<Hit> Query(const Vector3& p, std::size_t k = 8) const;
    float NearestDistance(const Vector3& p) const;
    const std::vector<Vector3>& Points() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

Vector3 Blend(const std::vector<PointIndex::Hit>& hits, const SparseDiff& offsets);

// The reference's single slider is stored either as 3BA->UBE or UBE->3BA. Returns +1 or -1:
// the sign whose moved reference lies closer to `target` (the UBE body) on average.
float DetectRefSign(const std::vector<Vector3>& refBase, const SparseDiff& refOffsets, const PointIndex& target);

// For `count` vertices of which `dropped` are removed: new index per old index, -1 if removed.
std::vector<std::int32_t> KeepMap(std::size_t count, const std::vector<std::uint32_t>& dropped);
```

- [ ] **Step 4: `core/Interp.cpp` implementieren**

```cpp
#include "ubeconv.h"

#include <nanoflann.hpp>

#include <algorithm>
#include <cmath>

namespace ubeconv {

namespace {
    struct Cloud {
        std::vector<Vector3> pts;
        std::size_t kdtree_get_point_count() const { return pts.size(); }
        float kdtree_get_pt(std::size_t i, std::size_t dim) const {
            return dim == 0 ? pts[i].x : dim == 1 ? pts[i].y : pts[i].z;
        }
        template <class BBox>
        bool kdtree_get_bbox(BBox&) const { return false; }
    };
    using Tree = nanoflann::KDTreeSingleIndexAdaptor<nanoflann::L2_Simple_Adaptor<float, Cloud>, Cloud, 3, std::uint32_t>;
}  // namespace

struct PointIndex::Impl {
    Cloud cloud;
    Tree tree;
    // nanoflann builds the index in its constructor; an empty cloud is legal and simply finds nothing.
    explicit Impl(std::vector<Vector3> p) : cloud{std::move(p)}, tree(3, cloud, nanoflann::KDTreeSingleIndexAdaptorParams(10)) {}
};

PointIndex::PointIndex(std::vector<Vector3> points) : impl_(std::make_unique<Impl>(std::move(points))) {}
PointIndex::~PointIndex() = default;
PointIndex::PointIndex(PointIndex&&) noexcept = default;
PointIndex& PointIndex::operator=(PointIndex&&) noexcept = default;

const std::vector<Vector3>& PointIndex::Points() const { return impl_->cloud.pts; }

std::vector<PointIndex::Hit> PointIndex::Query(const Vector3& p, std::size_t k) const {
    k = std::min(k, impl_->cloud.pts.size());
    std::vector<Hit> hits;
    if (k == 0) return hits;
    std::vector<std::uint32_t> idx(k);
    std::vector<float> d2(k);
    const float q[3]{p.x, p.y, p.z};
    k = impl_->tree.knnSearch(q, k, idx.data(), d2.data());
    if (k == 0) return hits;
    if (d2[0] < 1e-12f) return {{idx[0], 1.0f}};
    float sum = 0.0f;
    for (std::size_t i = 0; i < k; ++i) {
        const float w = 1.0f / d2[i];
        hits.push_back({idx[i], w});
        sum += w;
    }
    for (auto& h : hits) h.weight /= sum;
    return hits;
}

float PointIndex::NearestDistance(const Vector3& p) const {
    if (impl_->cloud.pts.empty()) return INFINITY;
    std::uint32_t i = 0;
    float d2 = 0.0f;
    const float q[3]{p.x, p.y, p.z};
    if (impl_->tree.knnSearch(q, 1, &i, &d2) == 0) return INFINITY;
    return std::sqrt(d2);
}

Vector3 Blend(const std::vector<PointIndex::Hit>& hits, const SparseDiff& offsets) {
    Vector3 r;
    for (const auto& h : hits) {
        const auto it = offsets.find(h.index);
        if (it != offsets.end()) r += it->second * h.weight;
    }
    return r;
}

float DetectRefSign(const std::vector<Vector3>& refBase, const SparseDiff& refOffsets, const PointIndex& target) {
    double plus = 0.0, minus = 0.0;
    for (const auto& [i, d] : refOffsets) {
        if (i >= refBase.size()) continue;
        plus += target.NearestDistance(refBase[i] + d);
        minus += target.NearestDistance(refBase[i] - d);
    }
    return plus <= minus ? 1.0f : -1.0f;
}

std::vector<std::int32_t> KeepMap(std::size_t count, const std::vector<std::uint32_t>& dropped) {
    std::vector<bool> gone(count, false);
    for (auto d : dropped) {
        if (d < count) gone[d] = true;
    }
    std::vector<std::int32_t> map(count, -1);
    std::int32_t next = 0;
    for (std::size_t i = 0; i < count; ++i) {
        if (!gone[i]) map[i] = next++;
    }
    return map;
}

}  // namespace ubeconv
```

Falls `Vector3` in nifly `operator+`, `operator-`, `operator+=` oder `operator*(float)` nicht anbietet: in `extern/nifly/include/BasicTypes.hpp` bzw. `Geometry.hpp` nachsehen und die vorhandenen Methoden nutzen. Keine eigenen Operatoren in den Namespace `nifly` hängen.

- [ ] **Step 5: Bauen und testen**

Run: `cmd //c build.bat`
Expected: alle sechs neuen Tests `PASS`, `BUILD_OK`.

- [ ] **Step 6: Commit** (Privacy-Check, Message `feat(core): k-nearest inverse-distance interpolation and reference sign detection`)

---

### Task 4: NIF-Geometrie und Slider-Bodies (`Mesh.cpp`)

**Files:**
- Create: `core/Mesh.cpp`, `tests/test_mesh.cpp`
- Modify: `core/ubeconv.h`, `CMakeLists.txt`

**Interfaces:**
- Consumes: `ReadOsp`, `ReadOsd` (Task 2), `PointIndex` (Task 3).
- Produces:
  - `nifly::NiShape* FindShape(nifly::NifFile&, const std::string& name)` (nullptr, falls nicht vorhanden)
  - `std::vector<Vector3> GlobalVerts(nifly::NifFile&, nifly::NiShape*)`
  - `void SetGlobalVerts(nifly::NifFile&, nifly::NiShape*, const std::vector<Vector3>&)`
  - `Vector3 OffsetToGlobal(nifly::NifFile&, nifly::NiShape*, const Vector3&)`, `Vector3 OffsetToSkin(nifly::NifFile&, nifly::NiShape*, const Vector3&)`
  - `std::filesystem::path Resolve(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& rel)` (wirft, wenn nicht gefunden)
  - `struct SliderBody { std::filesystem::path nif; std::string shape; std::vector<Vector3> base; std::map<std::string, SparseDiff> sliders; }` (alles global)
  - `SliderBody LoadSliderBody(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& ospRel, const std::string& setName, const std::string& shapeName)`
  - `SliderBody MergeBodies(const std::vector<const SliderBody*>&)`
  - `enum class PartKind { Armor, Torso, Hands, Feet }`
  - `PartKind ClassifyTexture(std::string diffusePath, float centroidZ)`, `PartKind ClassifyShape(nifly::NifFile&, nifly::NiShape*)`
  - `constexpr float kFeetMaxZ = 20.0f`

`roots` sind BodySlide-Wurzeln, also Ordner, die `SliderSets`, `ShapeData` und `RefTemplates` enthalten, z. B. `…\CalienteTools\BodySlide`. Relative Pfade werden in der Reihenfolge der Wurzeln aufgelöst, die erste gewinnt.

- [ ] **Step 1: Failing Tests für die reinen Funktionen**

`tests/test_mesh.cpp`:

```cpp
#include "check.h"

#include "ubeconv.h"

#include <fstream>

using namespace ubeconv;

TEST(ClassifyTexture_BodyHandsFeetArmor) {
    CHECK(ClassifyTexture("textures\\actors\\character\\female\\femalebody_1.dds", 90.0f) == PartKind::Torso);
    CHECK(ClassifyTexture("Textures/Actors/Character/Female/FemaleBody_1.dds", 5.0f) == PartKind::Feet);
    CHECK(ClassifyTexture("textures\\actors\\character\\female\\femalehands_1.dds", 80.0f) == PartKind::Hands);
    CHECK(ClassifyTexture("textures\\armor\\shlh\\cuirass_d.dds", 90.0f) == PartKind::Armor);
    // Already UBE: never treated as a 3BA body.
    CHECK(ClassifyTexture("textures\\!UBE\\Body\\femalebody_1_d.dds", 90.0f) == PartKind::Armor);
}

TEST(MergeBodies_OffsetsIndicesAndUnionsSliders) {
    SliderBody a, b;
    a.base = {Vector3(0, 0, 0), Vector3(1, 0, 0)};
    a.sliders["Breasts"][1] = Vector3(0, 1, 0);
    b.base = {Vector3(5, 0, 0)};
    b.sliders["BiggerHands"][0] = Vector3(1, 0, 0);
    const auto m = MergeBodies({&a, &b});
    CHECK(m.base.size() == 3);
    CHECK(m.sliders.at("Breasts").count(1) == 1);
    CHECK(m.sliders.at("BiggerHands").count(2) == 1);
}

TEST(Resolve_FirstRootWins) {
    const auto r1 = std::filesystem::temp_directory_path() / "ubeconv_root1";
    const auto r2 = std::filesystem::temp_directory_path() / "ubeconv_root2";
    std::filesystem::remove_all(r1);
    std::filesystem::remove_all(r2);
    std::filesystem::create_directories(r1 / "SliderSets");
    std::filesystem::create_directories(r2 / "SliderSets");
    std::ofstream(r2 / "SliderSets" / "a.osp") << "x";
    CHECK(Resolve({r1, r2}, "SliderSets/a.osp") == r2 / "SliderSets" / "a.osp");
    std::ofstream(r1 / "SliderSets" / "a.osp") << "x";
    CHECK(Resolve({r1, r2}, "SliderSets/a.osp") == r1 / "SliderSets" / "a.osp");
    std::filesystem::remove_all(r1);
    std::filesystem::remove_all(r2);
}
```

`core/Mesh.cpp` und `tests/test_mesh.cpp` in `CMakeLists.txt` eintragen.

- [ ] **Step 2: Bauen, Fehlschlag prüfen**

Run: `cmd //c build.bat`
Expected: Compile-Fehler, `ClassifyTexture` ist unbekannt.

- [ ] **Step 3: API ergänzen** (`core/ubeconv.h`)

```cpp
// ---- NIF geometry in global (skeleton) space ----
nifly::NiShape* FindShape(nifly::NifFile& nif, const std::string& name);
std::vector<Vector3> GlobalVerts(nifly::NifFile& nif, nifly::NiShape* shape);
void SetGlobalVerts(nifly::NifFile& nif, nifly::NiShape* shape, const std::vector<Vector3>& verts);
Vector3 OffsetToGlobal(nifly::NifFile& nif, nifly::NiShape* shape, const Vector3& offset);
Vector3 OffsetToSkin(nifly::NifFile& nif, nifly::NiShape* shape, const Vector3& offset);

// First existing `root / rel`; throws if none exists.
std::filesystem::path Resolve(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& rel);

// A body-like shape with its BodySlide sliders, everything in global space.
struct SliderBody {
    std::filesystem::path nif;  // the ShapeData nif the shape was read from
    std::string shape;
    std::vector<Vector3> base;
    std::map<std::string, SparseDiff> sliders;
};
SliderBody LoadSliderBody(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& ospRel,
                          const std::string& setName, const std::string& shapeName);
// Concatenates point clouds; slider indices are shifted by the preceding bodies' sizes.
SliderBody MergeBodies(const std::vector<const SliderBody*>& bodies);

// ---- Which shapes of an armor are a built-in 3BA body ----
enum class PartKind { Armor, Torso, Hands, Feet };
inline constexpr float kFeetMaxZ = 20.0f;  // centroid height below which a body-textured shape is feet
// By diffuse texture, not vertex count: built-in bodies are often cut.
PartKind ClassifyTexture(std::string diffusePath, float centroidZ);
PartKind ClassifyShape(nifly::NifFile& nif, nifly::NiShape* shape);
```

- [ ] **Step 4: `core/Mesh.cpp` implementieren**

```cpp
#include "ubeconv.h"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace ubeconv {

namespace {
    // Skin space -> global. Unskinned shapes have no such transform; their vertices are
    // treated as global (true for the body and armor meshes BodySlide produces).
    nifly::MatTransform SkinToGlobal(nifly::NifFile& nif, nifly::NiShape* shape) {
        nifly::MatTransform globalToSkin;
        if (!nif.GetShapeTransformGlobalToSkin(shape, globalToSkin)) return nifly::MatTransform();
        return globalToSkin.InverseTransform();
    }
    Vector3 Linear(const nifly::MatTransform& t, const Vector3& v) {
        return t.ApplyTransform(v) - t.ApplyTransform(Vector3());
    }
    std::string Lower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        std::replace(s.begin(), s.end(), '/', '\\');
        return s;
    }
}  // namespace

nifly::NiShape* FindShape(nifly::NifFile& nif, const std::string& name) {
    for (auto* s : nif.GetShapes()) {
        if (s->name.get() == name) return s;
    }
    return nullptr;
}

std::vector<Vector3> GlobalVerts(nifly::NifFile& nif, nifly::NiShape* shape) {
    std::vector<Vector3> out;
    const auto* verts = nif.GetVertsForShape(shape);
    if (!verts) return out;
    const auto t = SkinToGlobal(nif, shape);
    out.reserve(verts->size());
    for (const auto& v : *verts) out.push_back(t.ApplyTransform(v));
    return out;
}

void SetGlobalVerts(nifly::NifFile& nif, nifly::NiShape* shape, const std::vector<Vector3>& verts) {
    const auto t = SkinToGlobal(nif, shape).InverseTransform();
    std::vector<Vector3> local;
    local.reserve(verts.size());
    for (const auto& v : verts) local.push_back(t.ApplyTransform(v));
    nif.SetVertsForShape(shape, local);
}

Vector3 OffsetToGlobal(nifly::NifFile& nif, nifly::NiShape* shape, const Vector3& offset) {
    return Linear(SkinToGlobal(nif, shape), offset);
}

Vector3 OffsetToSkin(nifly::NifFile& nif, nifly::NiShape* shape, const Vector3& offset) {
    return Linear(SkinToGlobal(nif, shape).InverseTransform(), offset);
}

std::filesystem::path Resolve(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& rel) {
    for (const auto& root : roots) {
        const auto p = root / rel;
        if (std::filesystem::exists(p)) return p;
    }
    throw std::runtime_error("not found in any BodySlide root: " + rel.string());
}

SliderBody LoadSliderBody(const std::vector<std::filesystem::path>& roots, const std::filesystem::path& ospRel,
                          const std::string& setName, const std::string& shapeName) {
    const auto sets = ReadOsp(Resolve(roots, ospRel));
    const auto set = std::find_if(sets.begin(), sets.end(), [&](const OspSet& s) { return s.name == setName; });
    if (set == sets.end()) throw std::runtime_error("slider set not found: " + setName);
    const auto shapeDef = std::find_if(set->shapes.begin(), set->shapes.end(),
                                       [&](const OspShape& s) { return s.name == shapeName; });
    const std::string shapeFolder = shapeDef != set->shapes.end() ? shapeDef->dataFolder : "";

    SliderBody body;
    body.shape = shapeName;
    body.nif = Resolve(roots, std::filesystem::path("ShapeData") / set->dataFolder / set->sourceFile);
    nifly::NifFile nif;
    if (nif.Load(body.nif) != 0) throw std::runtime_error("cannot load " + body.nif.string());
    auto* shape = FindShape(nif, shapeName);
    if (!shape) throw std::runtime_error("shape not found: " + shapeName + " in " + body.nif.string());
    body.base = GlobalVerts(nif, shape);

    std::map<std::filesystem::path, std::map<std::string, SparseDiff>> osdCache;
    for (const auto& slider : set->sliders) {
        for (const auto& data : slider.data) {
            if (data.target != shapeName || data.osdFile.empty()) continue;
            const std::string folder = data.local || shapeFolder.empty() ? set->dataFolder : shapeFolder;
            const auto osdPath = Resolve(roots, std::filesystem::path("ShapeData") / folder / data.osdFile);
            auto it = osdCache.find(osdPath);
            if (it == osdCache.end()) it = osdCache.emplace(osdPath, ReadOsd(osdPath)).first;
            auto& osd = it->second;
            const auto entry = osd.find(data.entry);
            if (entry == osd.end()) continue;
            auto& out = body.sliders[slider.name];
            for (const auto& [i, d] : entry->second) out[i] = OffsetToGlobal(nif, shape, d);
        }
    }
    return body;
}

SliderBody MergeBodies(const std::vector<const SliderBody*>& bodies) {
    SliderBody merged;
    std::uint32_t offset = 0;
    for (const auto* b : bodies) {
        merged.base.insert(merged.base.end(), b->base.begin(), b->base.end());
        for (const auto& [name, diff] : b->sliders) {
            auto& out = merged.sliders[name];
            for (const auto& [i, d] : diff) out[i + offset] = d;
        }
        offset += static_cast<std::uint32_t>(b->base.size());
    }
    return merged;
}

PartKind ClassifyTexture(std::string diffusePath, float centroidZ) {
    const auto p = Lower(std::move(diffusePath));
    if (p.find("!ube\\") != std::string::npos) return PartKind::Armor;
    if (p.find("femalehands") != std::string::npos) return PartKind::Hands;
    if (p.find("actors\\character\\female\\femalebody") != std::string::npos) {
        return centroidZ < kFeetMaxZ ? PartKind::Feet : PartKind::Torso;
    }
    return PartKind::Armor;
}

PartKind ClassifyShape(nifly::NifFile& nif, nifly::NiShape* shape) {
    std::string tex;
    nif.GetTextureSlot(shape, tex, 0);
    const auto verts = GlobalVerts(nif, shape);
    float z = 0.0f;
    for (const auto& v : verts) z += v.z;
    if (!verts.empty()) z /= static_cast<float>(verts.size());
    return ClassifyTexture(tex, z);
}

}  // namespace ubeconv
```

Falls `MatTransform::InverseTransform` oder `ApplyTransform` in nifly anders heißen: in `extern/nifly/include/Object3d.hpp` nachsehen (`struct MatTransform`) und die vorhandenen Namen verwenden. Die Bedeutung bleibt: Inverse der Transformation, Transformation auf einen Punkt anwenden.

- [ ] **Step 5: Bauen und testen**

Run: `cmd //c build.bat`
Expected: drei neue Tests `PASS`, `BUILD_OK`.

- [ ] **Step 6: Commit** (Privacy-Check, Message `feat(core): global-space geometry, slider bodies and body-shape classification`)

---

### Task 5: Konvertierung (`LoadAssets`, `Convert`)

**Files:**
- Create: `core/Convert.cpp`, `tests/test_convert.cpp`
- Modify: `core/ubeconv.h`, `CMakeLists.txt`

**Interfaces:**
- Consumes: alles aus Task 2 bis 4.
- Produces:
  - `struct Assets { SliderBody ref; std::string refSlider; float refSign; SliderBody torso, hands, feet, ube; PointIndex refIndex, ubeIndex; }`
  - `std::unique_ptr<Assets> LoadAssets(const std::vector<std::filesystem::path>& roots)`
  - `struct ConvertOptions { std::size_t k = 8; float cutDistance = 1.0f; std::string bodyTriPath; }`
  - `struct ConvertReport { std::vector<std::string> converted, replacedBody; float refSign; }`
  - `ConvertReport Convert(const Assets&, const std::filesystem::path& inNif, const std::filesystem::path& outNif, const std::filesystem::path& outTri, const ConvertOptions&)`
  - `TriShape MorphsFor(const std::string& shapeName, const std::vector<std::vector<PointIndex::Hit>>& hits, const std::map<std::string, SparseDiff>& sliders, const std::function<Vector3(const Vector3&)>& toSkin)`

Feste Pfade relativ zur BodySlide-Wurzel (aus den UBE-Dateien bestätigt):

| Teil | `.osp` | Set | Shape |
|---|---|---|---|
| Referenz | `RefTemplates/UBE 2.0 TBD and 3BA conversion sliders/3BA to UBE 2.0.osp` | `3BA to UBE 2.0` | `3BA to UBE` (Slider `3ba`) |
| Torso | `SliderSets/UBE SE 2.0 Release Body.osp` | `UBE SE 2.0 Release Body` | `BaseShape` |
| Hände | `SliderSets/UBE SE 2.0 Release Hands.osp` | `UBE SE 2.0 Release Hands` | `Hands` |
| Füße | `SliderSets/UBE SE 2.0 Release Feet.osp` | `UBE SE 2.0 Release Feet` | `Feet` |

- [ ] **Step 1: Failing Test für `MorphsFor` (reine Funktion)**

`tests/test_convert.cpp`:

```cpp
#include "check.h"

#include "ubeconv.h"

using namespace ubeconv;

TEST(MorphsFor_BlendsAndDropsNegligible) {
    std::map<std::string, SparseDiff> sliders;
    sliders["Breasts"][0] = Vector3(0, 0, 1);
    sliders["Tiny"][0] = Vector3(0, 0, 1e-7f);
    // vertex 0 sits fully on body point 0, vertex 1 has no neighbour with an offset
    const std::vector<std::vector<PointIndex::Hit>> hits{{{0, 1.0f}}, {{5, 1.0f}}};
    const auto ts = MorphsFor("Cuirass", hits, sliders, [](const Vector3& v) { return v; });
    CHECK(ts.name == "Cuirass");
    CHECK(ts.morphs.size() == 1);
    CHECK(ts.morphs[0].name == "Breasts");
    CHECK(ts.morphs[0].diff.size() == 1);
    CHECK_NEAR(ts.morphs[0].diff.at(0).z, 1.0f, 1e-6f);
}
```

`core/Convert.cpp` und `tests/test_convert.cpp` in `CMakeLists.txt` eintragen.

- [ ] **Step 2: Bauen, Fehlschlag prüfen**

Run: `cmd //c build.bat`
Expected: Compile-Fehler, `MorphsFor` ist unbekannt.

- [ ] **Step 3: API ergänzen** (`core/ubeconv.h`, `#include <functional>` oben ergänzen)

```cpp
// ---- Conversion 3BA -> UBE ----
struct Assets {
    SliderBody ref;  // "3BA to UBE" with its single slider
    std::string refSlider = "3ba";
    float refSign = 1.0f;  // detected at load, see DetectRefSign
    SliderBody torso, hands, feet;  // UBE parts that replace built-in 3BA bodies
    SliderBody ube;                 // torso + hands + feet merged, source of morphs
    PointIndex refIndex{std::vector<Vector3>{}};
    PointIndex ubeIndex{std::vector<Vector3>{}};
};
std::unique_ptr<Assets> LoadAssets(const std::vector<std::filesystem::path>& roots);

struct ConvertOptions {
    std::size_t k = 8;
    float cutDistance = 1.0f;  // UBE body vertices farther than this from the converted 3BA body are cut away
    std::string bodyTriPath;   // BODYTRI value, relative to Data\meshes (see Spec B, B5)
};
struct ConvertReport {
    std::vector<std::string> converted;     // armor shapes moved to UBE
    std::vector<std::string> replacedBody;  // built-in 3BA body shapes removed
    float refSign = 1.0f;
};
ConvertReport Convert(const Assets& assets, const std::filesystem::path& inNif, const std::filesystem::path& outNif,
                      const std::filesystem::path& outTri, const ConvertOptions& options);

// Morphs for one shape: per vertex the same neighbour weights for every slider; offsets
// shorter than 1e-5 are dropped. `toSkin` maps a global offset into the shape's skin space.
TriShape MorphsFor(const std::string& shapeName, const std::vector<std::vector<PointIndex::Hit>>& hits,
                   const std::map<std::string, SparseDiff>& sliders, const std::function<Vector3(const Vector3&)>& toSkin);
```

- [ ] **Step 4: `core/Convert.cpp` implementieren**

```cpp
#include "ubeconv.h"

#include <array>
#include <stdexcept>

namespace ubeconv {

namespace {
    const std::filesystem::path kRefOsp = "RefTemplates/UBE 2.0 TBD and 3BA conversion sliders/3BA to UBE 2.0.osp";

    struct PartSpec {
        const char* osp;
        const char* set;
        const char* shape;
    };
    constexpr PartSpec kTorso{"SliderSets/UBE SE 2.0 Release Body.osp", "UBE SE 2.0 Release Body", "BaseShape"};
    constexpr PartSpec kHands{"SliderSets/UBE SE 2.0 Release Hands.osp", "UBE SE 2.0 Release Hands", "Hands"};
    constexpr PartSpec kFeet{"SliderSets/UBE SE 2.0 Release Feet.osp", "UBE SE 2.0 Release Feet", "Feet"};

    SliderBody LoadPart(const std::vector<std::filesystem::path>& roots, const PartSpec& p) {
        return LoadSliderBody(roots, p.osp, p.set, p.shape);
    }

    // Splices the UBE part into `nif`, cut to where the converted 3BA body was, and returns its morphs.
    TriShape SpliceBody(nifly::NifFile& nif, const SliderBody& part, std::vector<Vector3> cutCloud, float cutDistance) {
        nifly::NifFile src;
        if (src.Load(part.nif) != 0) throw std::runtime_error("cannot load " + part.nif.string());
        auto* srcShape = FindShape(src, part.shape);
        if (!srcShape) throw std::runtime_error("UBE shape missing: " + part.shape);
        auto* shape = nif.CloneShape(srcShape, part.shape, &src);
        if (!shape) throw std::runtime_error("cloning UBE shape failed: " + part.shape);

        const PointIndex cut(std::move(cutCloud));
        std::vector<std::uint32_t> dropped;
        for (std::uint32_t i = 0; i < part.base.size(); ++i) {
            if (cut.NearestDistance(part.base[i]) > cutDistance) dropped.push_back(i);
        }
        const auto keep = KeepMap(part.base.size(), dropped);
        if (!dropped.empty()) {
            std::vector<std::uint16_t> idx(dropped.begin(), dropped.end());
            nif.DeleteVertsForShape(shape, idx);
        }

        TriShape ts{part.shape, {}};
        for (const auto& [name, diff] : part.sliders) {
            TriMorph m{name, {}};
            for (const auto& [i, d] : diff) {
                if (i < keep.size() && keep[i] >= 0) m.diff[static_cast<std::uint32_t>(keep[i])] = OffsetToSkin(nif, shape, d);
            }
            if (!m.diff.empty()) ts.morphs.push_back(std::move(m));
        }
        return ts;
    }
}  // namespace

std::unique_ptr<Assets> LoadAssets(const std::vector<std::filesystem::path>& roots) {
    auto a = std::make_unique<Assets>();
    a->ref = LoadSliderBody(roots, kRefOsp, "3BA to UBE 2.0", "3BA to UBE");
    if (!a->ref.sliders.contains(a->refSlider)) throw std::runtime_error("reference slider '3ba' missing");
    a->torso = LoadPart(roots, kTorso);
    a->hands = LoadPart(roots, kHands);
    a->feet = LoadPart(roots, kFeet);
    a->ube = MergeBodies({&a->torso, &a->hands, &a->feet});
    a->refIndex = PointIndex(a->ref.base);
    a->ubeIndex = PointIndex(a->ube.base);
    a->refSign = DetectRefSign(a->ref.base, a->ref.sliders.at(a->refSlider), PointIndex(a->torso.base));
    return a;
}

TriShape MorphsFor(const std::string& shapeName, const std::vector<std::vector<PointIndex::Hit>>& hits,
                   const std::map<std::string, SparseDiff>& sliders, const std::function<Vector3(const Vector3&)>& toSkin) {
    TriShape ts{shapeName, {}};
    for (const auto& [name, diff] : sliders) {
        TriMorph m{name, {}};
        for (std::uint32_t i = 0; i < hits.size(); ++i) {
            const auto d = Blend(hits[i], diff);
            if (d.length() > 1e-5f) m.diff[i] = toSkin(d);
        }
        if (!m.diff.empty()) ts.morphs.push_back(std::move(m));
    }
    return ts;
}

ConvertReport Convert(const Assets& a, const std::filesystem::path& inNif, const std::filesystem::path& outNif,
                      const std::filesystem::path& outTri, const ConvertOptions& opt) {
    nifly::NifFile nif;
    if (nif.Load(inNif) != 0) throw std::runtime_error("cannot load " + inNif.string());

    ConvertReport report;
    report.refSign = a.refSign;
    std::vector<TriShape> tri;
    std::array<std::vector<nifly::NiShape*>, 4> bodyShapes;  // indexed by PartKind
    std::array<std::vector<Vector3>, 4> cutClouds;
    const auto& refOffsets = a.ref.sliders.at(a.refSlider);

    for (auto* shape : nif.GetShapes()) {
        const auto kind = ClassifyShape(nif, shape);
        auto verts = GlobalVerts(nif, shape);
        // Step 1: move from 3BA shape to UBE shape.
        for (auto& v : verts) v += Blend(a.refIndex.Query(v, opt.k), refOffsets) * a.refSign;

        if (kind != PartKind::Armor) {
            const auto k = static_cast<std::size_t>(kind);
            bodyShapes[k].push_back(shape);
            cutClouds[k].insert(cutClouds[k].end(), verts.begin(), verts.end());
            continue;
        }

        SetGlobalVerts(nif, shape, verts);
        nif.CalcNormalsForShape(shape);
        nif.CalcTangentsForShape(shape);

        // Step 2: carry the UBE body sliders over as morphs.
        std::vector<std::vector<PointIndex::Hit>> hits(verts.size());
        for (std::size_t i = 0; i < verts.size(); ++i) hits[i] = a.ubeIndex.Query(verts[i], opt.k);
        auto ts = MorphsFor(shape->name.get(), hits, a.ube.sliders,
                            [&](const Vector3& d) { return OffsetToSkin(nif, shape, d); });
        if (!ts.morphs.empty()) tri.push_back(std::move(ts));
        report.converted.push_back(shape->name.get());
    }

    // Step 3: replace built-in 3BA body parts with the UBE ones, cut like the originals.
    const std::array<std::pair<PartKind, const SliderBody*>, 3> parts{
        {{PartKind::Torso, &a.torso}, {PartKind::Hands, &a.hands}, {PartKind::Feet, &a.feet}}};
    for (const auto& [kind, part] : parts) {
        const auto k = static_cast<std::size_t>(kind);
        if (bodyShapes[k].empty()) continue;
        for (auto* s : bodyShapes[k]) {
            report.replacedBody.push_back(s->name.get());
            nif.DeleteShape(s);
        }
        tri.push_back(SpliceBody(nif, *part, std::move(cutClouds[k]), opt.cutDistance));
    }

    // Step 4: point RaceMenu/OBody at the morphs. 3BA inputs usually carry their own BODYTRI:
    // SetBodyTri overwrites it (or removes it for an empty path) instead of adding a second one.
    SetBodyTri(nif, opt.bodyTriPath);

    std::filesystem::create_directories(outNif.parent_path());
    if (nif.Save(outNif) != 0) throw std::runtime_error("cannot save " + outNif.string());
    WriteTri(outTri, tri);
    return report;
}

}  // namespace ubeconv
```

Bekannte API-Unsicherheiten in nifly, beim Kompilieren gegen `extern/nifly/include` prüfen. Die Semantik bleibt, nur die Namen können abweichen:
- `DeleteVertsForShape(NiShape*, const std::vector<uint16_t>&)` (entfernt Vertices und alle Dreiecke daran)
- `NiStringExtraData::stringData`
- `NiExtraData::name`
- `Vector3::length()`

Umgesetzt (nach Review): `void SetBodyTri(nifly::NifFile&, const std::string& path)` in `ubeconv.h` überschreibt einen vorhandenen Root-`BODYTRI`, hängt sonst einen an und entfernt ihn bei leerem Pfad; Test `SetBodyTri_ReplacesAndRemoves`. `SpliceBody` wirft, wenn der Zuschnitt die ganze UBE-Shape entfernt.

`DeleteShape` vor `CloneShape` ist gewollt: Der Name der UBE-Shape (`BaseShape`, `Hands`, `Feet`) kann nicht mit einer verbleibenden Shape kollidieren.

- [ ] **Step 5: Bauen und testen**

Run: `cmd //c build.bat`
Expected: `PASS MorphsFor_BlendsAndDropsNegligible`, alle älteren Tests weiter `PASS`, `BUILD_OK`.

- [ ] **Step 6: Commit** (Privacy-Check, Message `feat(core): convert 3BA meshes to UBE with morphs and body replacement`)

---

### Task 6: Vergleich (`Compare`)

**Files:**
- Create: `core/Compare.cpp`
- Modify: `core/ubeconv.h`, `CMakeLists.txt`, `tests/test_convert.cpp`

**Interfaces:**
- Consumes: `GlobalVerts`, `FindShape`, `PointIndex`.
- Produces:
  - `struct ShapeDistance { std::string shape; std::size_t verts; bool byIndex; float mean, max; }`
  - `std::vector<ShapeDistance> Compare(const std::filesystem::path& a, const std::filesystem::path& b)`
  - `ShapeDistance DistanceOf(const std::string& shape, const std::vector<Vector3>& a, const std::vector<Vector3>& b)` (reine Funktion)

Regel: Shapes werden über den Namen zugeordnet. Bei gleicher Vertex-Anzahl wird pro Index verglichen (`byIndex = true`), sonst über den Abstand jedes Vertex von `a` zum nächsten Vertex in `b`. Shapes, die nur in `a` vorkommen, fehlen im Ergebnis.

- [ ] **Step 1: Failing Test** (an `tests/test_convert.cpp` anhängen)

```cpp
TEST(DistanceOf_ByIndexAndNearest) {
    const std::vector<Vector3> a{Vector3(0, 0, 0), Vector3(1, 0, 0)};
    const std::vector<Vector3> same{Vector3(0, 0, 1), Vector3(1, 0, 3)};
    const auto r = DistanceOf("S", a, same);
    CHECK(r.byIndex);
    CHECK_NEAR(r.mean, 2.0f, 1e-5f);
    CHECK_NEAR(r.max, 3.0f, 1e-5f);
    const std::vector<Vector3> other{Vector3(0, 0, 0.5f), Vector3(5, 5, 5), Vector3(9, 9, 9)};
    const auto n = DistanceOf("S", a, other);
    CHECK(!n.byIndex);
    CHECK_NEAR(n.max, 1.118034f, 1e-4f);  // (1,0,0) -> (0,0,0.5)
}
```

- [ ] **Step 2: Bauen, Fehlschlag prüfen**

Run: `cmd //c build.bat`
Expected: Compile-Fehler, `DistanceOf` ist unbekannt.

- [ ] **Step 3: API und Implementierung**

`core/ubeconv.h`:

```cpp
// ---- Measuring ----
struct ShapeDistance {
    std::string shape;
    std::size_t verts = 0;
    bool byIndex = false;  // same topology: vertex i against vertex i; else nearest vertex
    float mean = 0.0f;
    float max = 0.0f;
};
ShapeDistance DistanceOf(const std::string& shape, const std::vector<Vector3>& a, const std::vector<Vector3>& b);
// Shapes matched by name, both in global space.
std::vector<ShapeDistance> Compare(const std::filesystem::path& a, const std::filesystem::path& b);
```

`core/Compare.cpp`:

```cpp
#include "ubeconv.h"

#include <algorithm>
#include <stdexcept>

namespace ubeconv {

ShapeDistance DistanceOf(const std::string& shape, const std::vector<Vector3>& a, const std::vector<Vector3>& b) {
    ShapeDistance r;
    r.shape = shape;
    r.verts = a.size();
    r.byIndex = a.size() == b.size();
    if (a.empty() || b.empty()) return r;
    const PointIndex index(r.byIndex ? std::vector<Vector3>{} : b);
    double sum = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const float d = r.byIndex ? a[i].DistanceTo(b[i]) : index.NearestDistance(a[i]);
        sum += d;
        r.max = std::max(r.max, d);
    }
    r.mean = static_cast<float>(sum / static_cast<double>(a.size()));
    return r;
}

std::vector<ShapeDistance> Compare(const std::filesystem::path& a, const std::filesystem::path& b) {
    nifly::NifFile na, nb;
    if (na.Load(a) != 0) throw std::runtime_error("cannot load " + a.string());
    if (nb.Load(b) != 0) throw std::runtime_error("cannot load " + b.string());
    std::vector<ShapeDistance> out;
    for (auto* s : na.GetShapes()) {
        auto* t = FindShape(nb, s->name.get());
        if (!t) continue;
        out.push_back(DistanceOf(s->name.get(), GlobalVerts(na, s), GlobalVerts(nb, t)));
    }
    return out;
}

}  // namespace ubeconv
```

`core/Compare.cpp` in `CMakeLists.txt` eintragen. Falls `Vector3::DistanceTo` nicht existiert: `(a[i] - b[i]).length()`.

- [ ] **Step 4: Bauen und testen**

Run: `cmd //c build.bat`
Expected: `PASS DistanceOf_ByIndexAndNearest`, `BUILD_OK`.

- [ ] **Step 5: Commit** (Privacy-Check, Message `feat(core): per-shape distance comparison between two nifs`)

---

### Task 7: Entwickler-CLI `ubeconv-cli`

**Files:**
- Create: `cli/main.cpp`
- Modify: `CMakeLists.txt`

**Interfaces:**
- Consumes: `LoadAssets`, `Convert`, `Compare`, `ClassifyShape`, `GlobalVerts`, `DistanceOf`.
- Produces: die Kommandos (Wurzeln jeweils als `--root <BodySlide-Ordner>`, wiederholbar):
  - `ubeconv-cli inspect <nif>`: pro Shape Name, Vertex-Anzahl, `PartKind`, Diffuse-Textur
  - `ubeconv-cli refsign --root R...`: erkanntes Vorzeichen und mittlere Abstände für +1 und -1
  - `ubeconv-cli convert --root R... <in.nif> <out.nif> <out.tri> <bodyTriPath> [--cut D]`
  - `ubeconv-cli compare <a.nif> <b.nif>`: Tabelle `shape verts mode mean max`

- [ ] **Step 1: `cli/main.cpp` schreiben**

```cpp
// Developer tool: inspect, convert and measure nifs outside the game.
#include "ubeconv.h"

#include <cstdio>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

using namespace ubeconv;

namespace {
    const char* KindName(PartKind k) {
        switch (k) {
            case PartKind::Torso: return "torso";
            case PartKind::Hands: return "hands";
            case PartKind::Feet: return "feet";
            default: return "armor";
        }
    }

    struct Args {
        std::vector<std::filesystem::path> roots;
        std::vector<std::string> positional;
        float cut = 1.0f;
    };

    Args Parse(int argc, char** argv) {
        Args a;
        for (int i = 2; i < argc; ++i) {
            if (!std::strcmp(argv[i], "--root") && i + 1 < argc) {
                a.roots.emplace_back(argv[++i]);
            } else if (!std::strcmp(argv[i], "--cut") && i + 1 < argc) {
                a.cut = std::stof(argv[++i]);
            } else {
                a.positional.emplace_back(argv[i]);
            }
        }
        return a;
    }

    int Usage() {
        std::fprintf(stderr,
                     "usage:\n"
                     "  ubeconv-cli inspect <nif>\n"
                     "  ubeconv-cli refsign --root <BodySlide dir> [--root ...]\n"
                     "  ubeconv-cli convert --root <dir> [--root ...] <in.nif> <out.nif> <out.tri> <bodyTriPath> [--cut D]\n"
                     "  ubeconv-cli compare <a.nif> <b.nif>\n");
        return 2;
    }

    int Inspect(const Args& a) {
        if (a.positional.size() != 1) return Usage();
        nifly::NifFile nif;
        if (nif.Load(a.positional[0]) != 0) throw std::runtime_error("cannot load " + a.positional[0]);
        for (auto* s : nif.GetShapes()) {
            std::string tex;
            nif.GetTextureSlot(s, tex, 0);
            std::printf("%-48s %7zu %-6s %s\n", s->name.get().c_str(), GlobalVerts(nif, s).size(),
                        KindName(ClassifyShape(nif, s)), tex.c_str());
        }
        return 0;
    }

    int RefSign(const Args& a) {
        if (a.roots.empty()) return Usage();
        const auto assets = LoadAssets(a.roots);
        const auto& off = assets->ref.sliders.at(assets->refSlider);
        const PointIndex torso(assets->torso.base);
        double plus = 0.0, minus = 0.0;
        for (const auto& [i, d] : off) {
            plus += torso.NearestDistance(assets->ref.base[i] + d);
            minus += torso.NearestDistance(assets->ref.base[i] - d);
        }
        std::printf("sign %+.0f  mean(+1) %.4f  mean(-1) %.4f  entries %zu\n", assets->refSign,
                    plus / off.size(), minus / off.size(), off.size());
        return 0;
    }

    int ConvertCmd(const Args& a) {
        if (a.roots.empty() || a.positional.size() != 4) return Usage();
        const auto assets = LoadAssets(a.roots);
        ConvertOptions opt;
        opt.cutDistance = a.cut;
        opt.bodyTriPath = a.positional[3];
        const auto r = Convert(*assets, a.positional[0], a.positional[1], a.positional[2], opt);
        std::printf("refSign %+.0f\n", r.refSign);
        for (const auto& s : r.converted) std::printf("converted  %s\n", s.c_str());
        for (const auto& s : r.replacedBody) std::printf("body       %s\n", s.c_str());
        return 0;
    }

    int CompareCmd(const Args& a) {
        if (a.positional.size() != 2) return Usage();
        std::printf("%-48s %7s %-7s %10s %10s\n", "shape", "verts", "mode", "mean", "max");
        for (const auto& d : Compare(a.positional[0], a.positional[1])) {
            std::printf("%-48s %7zu %-7s %10.4f %10.4f\n", d.shape.c_str(), d.verts, d.byIndex ? "index" : "nearest",
                        d.mean, d.max);
        }
        return 0;
    }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return Usage();
    try {
        const auto args = Parse(argc, argv);
        const std::string cmd = argv[1];
        if (cmd == "inspect") return Inspect(args);
        if (cmd == "refsign") return RefSign(args);
        if (cmd == "convert") return ConvertCmd(args);
        if (cmd == "compare") return CompareCmd(args);
        return Usage();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
```

`CMakeLists.txt` ergänzen:

```cmake
add_executable(ubeconv-cli cli/main.cpp)
target_link_libraries(ubeconv-cli PRIVATE ubeconv)
if (MSVC)
    target_compile_options(ubeconv-cli PRIVATE /permissive- /Zc:preprocessor /utf-8)
    target_link_options(ubeconv-cli PRIVATE /PDBALTPATH:%_PDB%)
endif()
```

- [ ] **Step 2: Bauen und Usage prüfen**

Run: `cmd //c build.bat && build\\ubeconv-cli.exe`
Expected: `BUILD_OK`, dann der Usage-Text und Exit-Code 2.

- [ ] **Step 3: Commit** (Privacy-Check, Message `feat(cli): inspect, refsign, convert and compare commands`)

---

### Task 8a: Clipping-Messung (nachträglich, Entscheidung des Nutzers vom 2026-10-06)

Anlass: In Task 8 Step 4 lag unsere Cuirass-Konvertierung nicht näher an Zens Handarbeit als das Original (Kontrolle 0,25 / ours 0,33 Mittel). Die Diagnose zeigte: Unsere Konvertierung hält den Abstand jeder Rüstungs-Shape zum Körper fast exakt (Änderung 0,01–0,03), Zen hat dagegen von Hand mehr Luft gelassen, starre Teile stehen gelassen und am Hals sogar gegenläufig verschoben. „Näher an Zen“ ist für dieses Paar kein brauchbarer Maßstab. Neuer Maßstab: **kein zusätzliches Clipping und erhaltener Abstand zum Körper**, dazu die Sichtprüfung des Nutzers. Der Zen-Vergleich bleibt als Info in der Basislinie.

**Files:**
- Modify: `core/ubeconv.h`, `core/Mesh.cpp` (`IsBodyTexture`), `core/Compare.cpp`, `cli/main.cpp`, `tests/test_convert.cpp`

**Interfaces:**
- Consumes: `PointIndex`, `GlobalVerts`, `FindShape`, `ClassifyShape`-Muster (Diffuse-Textur über `GetTextureSlot(shape, tex, 0)`).
- Produces:
  - `bool IsBodyTexture(std::string diffusePath)`: wahr, wenn der kleingeschriebene Pfad mit `\` als Trenner `femalebody` oder `femalehands` enthält, **auch** unter `!ube\` (anders als `ClassifyTexture`, die UBE-Bodies absichtlich als Armor führt).
  - `std::vector<float> SignedDistances(const std::vector<Vector3>& points, const std::vector<Vector3>& bodyPoints, const std::vector<Vector3>& bodyNormals)`: pro Punkt `dot(p - b, n)` mit `b` = nächster Körper-Vertex und `n` = dessen Normale (Einheitslänge). Positiv = außerhalb, negativ = im Körper. Leerer Körper: leeres Ergebnis.
  - `struct ShapeClearance { std::string shape; std::vector<float> distances; }`
  - `std::vector<ShapeClearance> Clearance(const std::filesystem::path& nif, const SliderBody& body)`: misst jede Shape der NIF ohne `IsBodyTexture` gegen den **vollständigen** Körper `body` (`base` + `normals`). Körper-Shapes in der NIF werden übersprungen, denn sie sind unter der Rüstung weggeschnitten (Review-Befund: Messung gegen sie ergab nur Lochrand-Rauschen). `SliderBody` hat dafür `normals` (global, Einheitslänge), gefüllt von `LoadSliderBody` über `GlobalNormals`; `MergeBodies` hängt sie in `base`-Reihenfolge an.
  - `inline constexpr float kInsideTolerance = 0.1f;` ein Vertex zählt als „im Körper“, wenn sein Abstand `< -kInsideTolerance` ist.
  - CLI `ubeconv-cli clip --root R... <a.nif> [<b.nif>]`: `a` (3BA-Quelle) gegen `assets->ref` (vollständiger 3BA-Referenzkörper), `b` (konvertiert) gegen `assets->ube` (UBE Torso+Hände+Füße). Tabelle `shape verts inside(a) mean(a)` und mit `b` zusätzlich `inside(b) mean(b) mean|Δ|`; `mean|Δ|` pro Index bei gleicher Vertex-Anzahl, sonst `-`.

- [ ] **Step 1: Failing Test** (an `tests/test_convert.cpp` anhängen)

```cpp
TEST(SignedDistances_PlaneInsideOutside) {
    std::vector<Vector3> body, normals;
    for (int i = 0; i < 25; ++i) {
        body.emplace_back(static_cast<float>(i % 5), static_cast<float>(i / 5), 0.0f);
        normals.emplace_back(0.0f, 0.0f, 1.0f);
    }
    const auto d = SignedDistances({Vector3(2, 2, 1.0f), Vector3(2, 2, -0.5f), Vector3(1, 3, 0.0f)}, body, normals);
    CHECK(d.size() == 3);
    CHECK_NEAR(d[0], 1.0f, 1e-5f);
    CHECK_NEAR(d[1], -0.5f, 1e-5f);
    CHECK_NEAR(d[2], 0.0f, 1e-5f);
    CHECK(SignedDistances({Vector3(0, 0, 0)}, {}, {}).empty());
}

TEST(IsBodyTexture_IncludesUbe) {
    CHECK(IsBodyTexture("textures\\actors\\character\\female\\femalebody_1.dds"));
    CHECK(IsBodyTexture("Textures/!UBE/Body/FemaleBody_1_d.dds"));
    CHECK(IsBodyTexture("textures\\!ube\\body\\femalehands_1_d.dds"));
    CHECK(!IsBodyTexture("textures\\armor\\shlh\\cuirass_d.dds"));
}
```

- [ ] **Step 2: Bauen, Fehlschlag prüfen.** Run: `cmd //c build.bat`. Expected: Compile-Fehler, `SignedDistances` ist unbekannt.

- [ ] **Step 3: Implementieren** (API wie oben in `core/ubeconv.h`; `IsBodyTexture` in `core/Mesh.cpp` mit dem dortigen `Lower`; `SignedDistances`, `Clearance` in `core/Compare.cpp`; CLI-Kommando `clip` in `cli/main.cpp` samt Usage-Zeile). `SignedDistances` nutzt `PointIndex(bodyPoints).Query(p, 1)` bzw. den nächsten Index; `bodyNormals.size()` muss `bodyPoints.size()` entsprechen, sonst `std::invalid_argument`.

- [ ] **Step 4: Bauen und testen.** Expected: beide neuen Tests `PASS`, `BUILD_OK`; `build/ubeconv-cli.exe` zeigt die `clip`-Zeile in der Usage.

- [ ] **Step 5: Commit** (Privacy-Check, Message `feat(core): signed clearance of armor shapes to the body`)

---

### Task 8: Testdaten, Messung am Zen-Paar, Basislinie

**Files:**
- Create: `docs/measurements/baseline.md`
- Modify: `tests/test_convert.cpp` (Integrationstest, nur mit `UBECOMP_TESTDATA`)

**Interfaces:**
- Consumes: CLI aus Task 7, `LoadAssets`/`Convert`/`Compare`.
- Produces: Antworten auf B1 (Richtung), B2 (Kopf-Teile), B7 (`cutDistance`, erster Wert) und eine Basislinie für spätere Änderungen.

- [ ] **Step 1: Testdaten außerhalb des Repos entpacken**

In der Bash (die Downloads liegen im Download-Ordner des Nutzers, die Namen stammen aus dem Brainstorming):

```bash
D="$USERPROFILE/ubecomp-testdata"; Z="/c/Program Files/7-Zip/7z.exe"; DL="$USERPROFILE/Downloads"
"$Z" x -y -o"$D/ube"     "$DL/UBE 2.0 U. 0.7-92989-U-0-7-1752249424.rar" -x'!*.dds' >/dev/null
"$Z" x -y -o"$D/refs"    "$DL/Conversion references with feet reference fix-92989-U-0-7-1775132081.rar" -x'!*.dds' >/dev/null
"$Z" x -y -o"$D/shlh3ba" "$DL/Sav'Har Life Hunter 2K-125491-1-2-1722601344.rar" -x'!*.dds' >/dev/null
"$Z" x -y -o"$D/shlhube" "$DL/ZEN UBE-126098-v2-1723363498.7z" -x'!*.dds' >/dev/null
ls "$D/ube/0base/CalienteTools/Bodyslide/SliderSets" | head -3; ls "$D/refs/CalienteTools/Bodyslide/RefTemplates"
```

Expected: `UBE SE 2.0 Release Body.osp` und weitere Dateien, außerdem die Ordner `UBE 2.0` und `UBE 2.0 TBD and 3BA conversion sliders`. Für die Session `export UBECOMP_TESTDATA="$D"` setzen. Der Pfad kommt in keine Repo-Datei.

- [ ] **Step 2: B1, Richtung der Referenz**

```bash
R1="$UBECOMP_TESTDATA/ube/0base/CalienteTools/Bodyslide"; R2="$UBECOMP_TESTDATA/refs/CalienteTools/Bodyslide"
build/ubeconv-cli.exe refsign --root "$R1" --root "$R2"
```

Expected: eine Zeile `sign ±1 mean(+1) … mean(-1) …`. Der gewählte Mittelwert muss **deutlich** kleiner sein als der andere, mindestens Faktor 2. Ist er das nicht, ist die Annahme falsch, dass die Referenz-Shape genau auf einem der beiden Bodies liegt. Dann **stoppen** und dem Nutzer berichten, statt weiterzumachen.

- [ ] **Step 3: Struktur prüfen (`inspect`)**

```bash
S3="$UBECOMP_TESTDATA/shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData"
SU="$UBECOMP_TESTDATA/shlhube/CalienteTools/BodySlide/ShapeData"
build/ubeconv-cli.exe inspect "$S3/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif"
build/ubeconv-cli.exe inspect "$SU/UBE [Zen] - SHLH Cuirass v2/UBE [Zen] - SHLH Cuirass v2.nif"
```

Expected (3BA): `3BA Partitions Cut n Ready with 3p - Cuirass`, `3BA_Anus` und `3BA_Vagina` als `torso`, alle anderen als `armor`. Wird eine Body-Shape als `armor` erkannt, die Texturpfade aus der Ausgabe ansehen und `ClassifyTexture` samt Test in Task 4 nachziehen, bevor es weitergeht.

- [ ] **Step 4: Konvertieren und messen (Cuirass, Kontrolle zuerst)**

```bash
OUT="$UBECOMP_TESTDATA/out"; mkdir -p "$OUT"
A3="$S3/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif"
AU="$SU/UBE [Zen] - SHLH Cuirass v2/UBE [Zen] - SHLH Cuirass v2.nif"
echo "== control: unconverted 3BA vs Zen UBE";  build/ubeconv-cli.exe compare "$A3" "$AU"
build/ubeconv-cli.exe convert --root "$R1" --root "$R2" "$A3" "$OUT/cuirass.nif" "$OUT/cuirass.tri" "armor\\Sav'Har Life Hunter\\shlh_cuirass.tri"
echo "== ours: converted vs Zen UBE";             build/ubeconv-cli.exe compare "$OUT/cuirass.nif" "$AU"
echo "== clearance: 3BA armor on 3BA body (a) vs ours on UBE body (b)"; build/ubeconv-cli.exe clip --root "$R1" --root "$R2" "$A3" "$OUT/cuirass.nif"
```

Expected (Maßstab seit Task 8a): Für jede Rüstungs-Shape gilt `inside(b) ≤ inside(a) + max(5, 1 % der Vertices)` und (`mean|Δ| < 0,1` oder `mean|Δ| < 5 % von mean(a)` oder `inside(b) < inside(a)`; der relative Teil erlaubt weit abstehenden starren Teilen wie Klingen etwas mehr Bewegung; im letzten Fall ist die Abweichung eine Verbesserung und kommt auf die Liste der Sichtprüfung). Verletzt eine Shape das: stoppen und berichten. Der Zen-Vergleich (`compare`) ist nur Info für die Basislinie und kein Abbruchgrund mehr; Zen hat von Hand mehr Luft gelassen (siehe Task 8a).

Die Shape `BaseShape` hat bei uns einen zugeschnittenen UBE-Body und bei Zen einen ganzen. Ihr Vergleich läuft über `nearest` und dient nur der Sichtprüfung.

- [ ] **Step 5: Weitere Teile und Kopf-Frage (B2)**

Step 4 für `Boots`, `Gloves`, `Pants`, `Shirt` wiederholen (gleiches Schema, Ordner- und Dateiname `[Zen] - SHLH <Teil>` bzw. `UBE [Zen] - SHLH <Teil>`). Für den Kopf zuerst nur die Kontrolle:

```bash
for p in Helmet Hood Mask; do echo "== $p 3BA vs UBE"; build/ubeconv-cli.exe compare "$S3/[Zen] - SHLH $p/[Zen] - SHLH $p.nif" "$SU/UBE [Zen] - SHLH $p/UBE [Zen] - SHLH $p.nif"; done
```

Entscheidungsregel für B2:
- Liegt der mittlere Abstand der Kopf-Teile 3BA ↔ UBE unter **0,1 Einheiten** (rund 1,4 mm), passt das Original. Kopf-Teile bleiben in Plan 2 ohne Konvertierung.
- Sonst brauchen Kopf-Teile eine eigene Referenz. Das wird dem Nutzer als neues Thema gemeldet und nicht in diesem Plan gelöst.
- Entscheidung des Nutzers (2026-10-06): Die Messung verfehlte die Regel (Helmschale bis 0,25, Maske 0,14), ist aber durch Zens Handarbeit verzerrt. Kopf-Teile bleiben in v1 unkonvertiert, Prüfung bei der Sichtprüfung bzw. im Spiel; eine eigene Kopf-Referenz kommt nur, wenn es sichtbar clippt.

- [ ] **Step 6: Sichtprüfung durch den Nutzer**

Dem Nutzer `"$OUT/cuirass.nif"` zum Öffnen in Outfit Studio nennen (die BodySlide-Version liegt im Download-Ordner) und fragen:
1. Lädt die Datei?
2. Sitzt der Cuirass auf dem UBE-Body?
3. Fehlt der Body dort, wo der 3BA-Body zugeschnitten war (B7)?
4. Sind Bones und Gewichte vorhanden?

Bei einem Fehler im Zuschnitt `--cut` variieren (0,5 / 1,0 / 2,0) und den besten Wert festhalten. Nicht weitermachen, bevor der Nutzer geantwortet hat.

- [ ] **Step 7: Basislinie schreiben**

`docs/measurements/baseline.md`, auf Englisch, nur Zahlen und Entscheidungen, ohne lokale Pfade:

```markdown
# Conversion baseline (Zen pair: Sav'Har Life Hunter 3BA vs ZEN UBE)

Converter: <git short hash>. Reference: "3BA to UBE 2.0" (UBE Conversion references, U 0.7).

## Reference direction (B1)
refsign: sign <+1|-1>, mean(+1) <value>, mean(-1) <value>

## Clearance to the body (acceptance criterion)
| Part | Shape | verts | inside 3BA/3BA body | inside ours/UBE body | mean clearance 3BA / ours | mean abs change |
|---|---|---|---|---|---|---|
| Cuirass | Cuirass | <n> | <n> | <n> | <a> / <b> | <d> |

## Distance to Zen's hand conversion (info only, mean / max, game units)
| Part | Shape | Control (3BA vs Zen) | Ours (converted vs Zen) |
|---|---|---|---|
| Cuirass | Cuirass | <mean> / <max> | <mean> / <max> |

## Head items (B2)
| Part | Shape | 3BA vs Zen UBE mean / max |
|---|---|---|

Decision: <head items unconverted | need own reference>.

## Body cut (B7)
cutDistance = <value>, chosen after visual check: <one sentence>.
```

Jeden Platzhalter in spitzen Klammern durch den gemessenen Wert ersetzen. Die Datei enthält danach keine spitzen Klammern mehr.

- [ ] **Step 8: Integrationstest (nur mit Testdaten)**

An `tests/test_convert.cpp` anhängen:

```cpp
#include <cstdlib>

// Runs only where the (non-redistributable) test data is unpacked; see docs/measurements/baseline.md.
TEST(Integration_CuirassKeepsClearance) {
    const char* root = std::getenv("UBECOMP_TESTDATA");
    if (!root) {
        std::printf("  skipped: UBECOMP_TESTDATA not set\n");
        return;
    }
    const std::filesystem::path d(root);
    const std::vector<std::filesystem::path> roots{d / "ube/0base/CalienteTools/Bodyslide", d / "refs/CalienteTools/Bodyslide"};
    const auto src = d / "shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif";
    const auto out = std::filesystem::temp_directory_path() / "ubeconv_it_cuirass.nif";
    const auto assets = LoadAssets(roots);
    Convert(*assets, src, out, std::filesystem::path(out).replace_extension(".tri"), ConvertOptions{});
    const auto before = Clearance(src, assets->ref);
    const auto after = Clearance(out, assets->ube);
    const auto find = [](const std::vector<ShapeClearance>& v) -> const ShapeClearance* {
        for (const auto& c : v) if (c.shape == "Cuirass") return &c;
        return nullptr;
    };
    const auto* a = find(before);
    const auto* b = find(after);
    CHECK(a && b && a->distances.size() == b->distances.size() && !a->distances.empty());
    if (!a || !b || a->distances.size() != b->distances.size()) return;
    std::size_t insideA = 0, insideB = 0;
    double change = 0.0;
    for (std::size_t i = 0; i < a->distances.size(); ++i) {
        insideA += a->distances[i] < -kInsideTolerance;
        insideB += b->distances[i] < -kInsideTolerance;
        change += std::abs(a->distances[i] - b->distances[i]);
    }
    const std::size_t slack = std::max<std::size_t>(5, a->distances.size() / 100);
    CHECK(insideB <= insideA + slack);
    CHECK(change / static_cast<double>(a->distances.size()) < 0.1);
}
```

Run: `cmd //c build.bat` einmal ohne und einmal mit gesetzter Variable (`set UBECOMP_TESTDATA=%USERPROFILE%\ubecomp-testdata` in `cmd` vor `build.bat`).
Expected: ohne Variable `skipped` und `PASS`, mit Variable `PASS`.

- [ ] **Step 9: Commit und Push**

```bash
cd /h/UBE-Comp && git add -A
out=$(bash tools/privacy-check.sh); echo "$out"
[ "$out" = "CLEAN" ] && git commit -q -F - <<'EOF'
test: baseline measurement against the Zen pair and integration test

Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
EOF
out=$(bash tools/privacy-check.sh); [ "$out" = "CLEAN" ] && git push
```

Danach dem Nutzer die Basislinie zusammenfassen: Clipping und Abstand (Maßstab), Zen-Vergleich (Info), B1, B2, B7.

#include "check.h"

#include "Logic.h"
#include "Pipeline.h"
#include "mo2.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

using namespace UBEComp;
namespace fs = std::filesystem;

namespace {
    // No file anywhere: every lookup misses.
    Pipeline::Env EmptyEnv(const Pipeline::ProjectIndex& projects, const fs::path& write) {
        Pipeline::Env env;
        env.resolve = [](const fs::path&) { return fs::path(); };
        env.list = [](const fs::path&) { return std::vector<std::string>{}; };
        env.writeMeshes = write;
        env.projects = &projects;
        return env;
    }
}

TEST(ConvertMesh_UnsupportedPath) {
    const Pipeline::ProjectIndex none;
    const auto r = Pipeline::ConvertMesh(EmptyEnv(none, fs::temp_directory_path()), "..\\x.nif", {}, false);
    CHECK(r.outcome == Pipeline::Outcome::Unsupported);
}

TEST(ConvertMesh_MissingSourceIsNotLoose) {
    const Pipeline::ProjectIndex none;
    const auto r = Pipeline::ConvertMesh(EmptyEnv(none, fs::temp_directory_path()), "armor\\gone\\cuirass_1.nif", {}, false);
    CHECK(r.outcome == Pipeline::Outcome::NotLoose);
    CHECK(r.files.empty());
}

// Runs only where the (non-redistributable) test data is unpacked; see docs/TESTING-pending.md (test-data layout).
TEST(Integration_ConvertMeshPublishesBothVariantsAndSkipsAfter) {
    const char* root = std::getenv("UBECOMP_TESTDATA");
    if (!root) {
        std::printf("  skipped: UBECOMP_TESTDATA not set\n");
        return;
    }
    const fs::path d(root);
    const auto assets = ubeconv::LoadAssets({d / "ube/0base/CalienteTools/Bodyslide", d / "refs/CalienteTools/Bodyslide"});
    const fs::path rel = "shlh/[Zen] - SHLH Cuirass v2.nif";
    const auto src = d / "shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif";
    Pipeline::ProjectIndex projects;
    projects[Logic::ProjectKeyForMesh("armor\\test\\cuirass_1.nif")].push_back({src, rel, "test", "SHLH Cuirass", true, {}});
    const auto write = fs::temp_directory_path() / "ubeconv_it_pipeline" / "meshes";
    std::error_code ec;
    fs::remove_all(write.parent_path(), ec);
    auto env = EmptyEnv(projects, write);
    env.assets = assets.get();
    // Only what this test wrote is there.
    env.list = [&](const fs::path& relDir) {
        std::vector<std::string> out;
        std::error_code e;
        for (fs::directory_iterator it(write.parent_path() / relDir, e), end; !e && it != end; it.increment(e))
            out.push_back(it->path().filename().string());
        return out;
    };

    const auto r = Pipeline::ConvertMesh(env, "armor\\test\\cuirass_1.nif", {}, false);
    CHECK(r.outcome == Pipeline::Outcome::Converted);
    CHECK(r.files.size() == 2);
    for (std::size_t i = 0; i < r.files.size(); ++i) {
        CHECK(fs::is_regular_file(write / r.files[i]));
        CHECK(Logic::IsGeneratedOf(fs::path(Logic::GeneratedOutputs("armor\\test\\cuirass_1.nif")->meshes[i]).filename().string(),
                                   fs::path(r.files[i]).filename().string()));
    }
    CHECK(fs::is_regular_file(write / r.tri));
    bool tmp = false;
    for (fs::recursive_directory_iterator it(write, ec), end; !ec && it != end; it.increment(ec)) tmp |= it->path().extension() == ".tmp";
    CHECK(!tmp);
    CHECK(r.entry.ok);
    CHECK(r.entry.converterVersion == Logic::kConverterVersion);
    CHECK(r.entry.source == rel.string());

    const Logic::ManifestEntry* known[]{&r.entry};
    CHECK(Pipeline::ConvertMesh(env, "armor\\test\\cuirass_1.nif", known, false).outcome == Pipeline::Outcome::UpToDate);
    CHECK(Pipeline::ConvertMesh(env, "armor\\test\\cuirass_1.nif", known, true).outcome == Pipeline::Outcome::Converted);
}

// Env::fit reaches the conversion and the manifest entry: a solve entry is up to date for a fast run, a fast entry is
// rebuilt by a solve run. Same test data as above.
TEST(ConvertMesh_FitSolveMarksTheEntry) {
    const char* root = std::getenv("UBECOMP_TESTDATA");
    if (!root) {
        std::printf("  skipped: UBECOMP_TESTDATA not set\n");
        return;
    }
    const fs::path d(root);
    const auto assets = ubeconv::LoadAssets({d / "ube/0base/CalienteTools/Bodyslide", d / "refs/CalienteTools/Bodyslide"});
    const fs::path rel = "shlh/[Zen] - SHLH Cuirass v2.nif";
    const auto src = d / "shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData/[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif";
    Pipeline::ProjectIndex projects;
    projects[Logic::ProjectKeyForMesh("armor\\test\\cuirass_1.nif")].push_back({src, rel, "test", "SHLH Cuirass", true, {}});
    const auto write = fs::temp_directory_path() / "ubeconv_it_pipeline_solve" / "meshes";
    std::error_code ec;
    fs::remove_all(write.parent_path(), ec);
    auto env = EmptyEnv(projects, write);
    env.assets = assets.get();
    env.list = [&](const fs::path& relDir) {
        std::vector<std::string> out;
        std::error_code e;
        for (fs::directory_iterator it(write.parent_path() / relDir, e), end; !e && it != end; it.increment(e))
            out.push_back(it->path().filename().string());
        return out;
    };

    env.fit = ubeconv::Fit::Solve;
    const auto r = Pipeline::ConvertMesh(env, "armor\\test\\cuirass_1.nif", {}, false);
    CHECK(r.outcome == Pipeline::Outcome::Converted);
    CHECK(r.report.fit == "solve");
    CHECK(r.entry.ok);
    CHECK(r.entry.solved);

    env.fit = ubeconv::Fit::Fast;
    const Logic::ManifestEntry* solved[]{&r.entry};
    CHECK(Pipeline::ConvertMesh(env, "armor\\test\\cuirass_1.nif", solved, false).outcome == Pipeline::Outcome::UpToDate);

    auto fastEntry = r.entry;
    fastEntry.solved = false;
    const Logic::ManifestEntry* fast[]{&fastEntry};
    env.fit = ubeconv::Fit::Solve;
    const auto again = Pipeline::ConvertMesh(env, "armor\\test\\cuirass_1.nif", fast, false);
    CHECK(again.outcome == Pipeline::Outcome::Converted);
    CHECK(again.entry.solved);
    fs::remove_all(write.parent_path(), ec);
}

// Armor records name either weight variant (vanilla Elven gauntlets: "_0"); the game and prebuild must compute the
// same manifest entry for one armor, else the game converts again what prebuild converted.
TEST(ConvertMesh_BothVariantRequestsGiveTheSameEntry) {
    const auto dir = fs::temp_directory_path() / "ubeconv_variants";
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "meshes" / "armor" / "v");
    {
        std::FILE* f = std::fopen((dir / "meshes/armor/v/gloves_0.nif").string().c_str(), "wb");
        std::fputs("zero", f);
        std::fclose(f);
        f = std::fopen((dir / "meshes/armor/v/gloves_1.nif").string().c_str(), "wb");
        std::fputs("one, longer", f);
        std::fclose(f);
    }
    const Pipeline::ProjectIndex none;
    auto env = EmptyEnv(none, dir / "out");
    env.resolve = [&](const fs::path& rel) { return fs::is_regular_file(dir / rel) ? dir / rel : fs::path(); };
    env.convertUnknown = true;
    const auto r0 = Pipeline::ConvertMesh(env, "armor\\v\\gloves_0.nif", {}, false);
    const auto r1 = Pipeline::ConvertMesh(env, "armor\\v\\gloves_1.nif", {}, false);
    CHECK(r0.outcome != Pipeline::Outcome::NotLoose && r1.outcome != Pipeline::Outcome::NotLoose);
    CHECK(!r0.entry.output.empty());
    CHECK(r0.entry.output == r1.entry.output);
    CHECK(r0.entry.source == r1.entry.source);
    CHECK(r0.entry.size == r1.entry.size);
    CHECK(r0.entry.mtime == r1.entry.mtime);
    fs::remove_all(dir, ec);
}

// fitcheck --mo2 finds the game's Data through gamePath in [General] of ModOrganizer.ini, in each form Qt writes.
TEST(Mo2GameData_ReadsGamePathOfGeneral) {
    const auto dir = fs::temp_directory_path() / "ubeconv_mo2_ini";
    fs::create_directories(dir);
    const auto read = [&](const std::string& ini, std::string* error = nullptr) {
        std::ofstream(dir / "ModOrganizer.ini", std::ios::binary | std::ios::trunc) << ini;
        try {
            return Mo2GameData(dir);
        } catch (const std::runtime_error& e) {
            if (error) *error = e.what();
            return fs::path();
        }
    };
    const fs::path want(R"(E:\Games\Skyrim\Data)");
    CHECK(read("[General]\r\ngamePath=E:\\\\Games\\\\Skyrim\r\n") == want);                    // plain
    CHECK(read("[General]\ngamePath=@ByteArray(E:\\\\Games\\\\Skyrim)\n") == want);             // Qt byte array
    CHECK(read("[General]\ngamePath=\"@ByteArray(E:\\\\Games\\\\Skyrim)\"\n") == want);         // quoted
    CHECK(read("[Settings]\ngamePath=X:\\\\Other\n[General]\ngamePath=E:\\\\Games\\\\Skyrim\n") == want);  // [General] only
    std::string error;
    CHECK(read("[General]\nversion=2.5\n[Settings]\ngamePath=E:\\\\Games\n", &error).empty());  // missing in [General]
    CHECK(error.find("no gamePath") != std::string::npos);
    error.clear();
    CHECK(read("[General]\ngamePath=@Variant(\\0\\0)\n", &error).empty());  // a form this does not read
    CHECK(error.find("@Variant") != std::string::npos);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

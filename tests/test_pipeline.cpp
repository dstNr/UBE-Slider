#include "check.h"

#include "Logic.h"
#include "Pipeline.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>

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

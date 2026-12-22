#include "check.h"

#include "Logic.h"
#include "Pipeline.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>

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

namespace {
    // The test data's armor `source` as slider set of armor\\test\\x_1.nif, writing below a temp folder.
    struct Bench {
        fs::path write;
        std::unique_ptr<ubeconv::Assets> assets;
        Pipeline::ProjectIndex projects;
        Pipeline::Env env;
        Bench(const fs::path& data, const fs::path& source, const std::string& name)
            : write(fs::temp_directory_path() / ("ubeconv_prepare_" + name) / "meshes"),
              assets(ubeconv::LoadAssets({data / "ube/0base/CalienteTools/Bodyslide", data / "refs/CalienteTools/Bodyslide"})) {
            std::error_code ec;
            fs::remove_all(write.parent_path(), ec);
            projects[Logic::ProjectKeyForMesh("armor\\test\\x_1.nif")].push_back({data / source, source, "test", "test", true, {}});
            env = EmptyEnv(projects, write);
            env.assets = assets.get();
        }
        std::map<std::string, int> Files() const {  // by extension
            std::map<std::string, int> n;
            std::error_code ec;
            for (fs::recursive_directory_iterator it(write, ec), end; !ec && it != end; it.increment(ec))
                if (it->is_regular_file()) ++n[it->path().extension().string()];
            return n;
        }
        Pipeline::Prepared Both(const Pipeline::FieldRequest& request = {}) const {
            return Pipeline::Prepare(env, Pipeline::Describe(env, "armor\\test\\x_1.nif"), &request);
        }
    };
    const fs::path kZen = "shlh3ba/Sav'Har Life Hunter 2K/CalienteTools/BodySlide/ShapeData";
    const char* TestData() {
        const char* root = std::getenv("UBECOMP_TESTDATA");
        if (!root) std::printf("  skipped: UBECOMP_TESTDATA not set\n");
        return root;
    }
}

TEST(Prepare_LeavesOnlyTmpFilesUntilPublish) {
    const char* root = TestData();
    if (!root) return;
    const Bench b(root, kZen / "[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif", "both");
    auto p = b.Both();
    CHECK(!p.what.done && p.field && p.fieldNote.empty() && !p.excluded);
    CHECK(p.fast.score && p.field->score);
    CHECK(p.fast.tri != p.field->tri);  // BODYTRI names it: two versions must not share one
    CHECK(b.Files() == (std::map<std::string, int>{{".tmp", 6}}));
    const auto tri = p.field->tri;
    const auto r = Pipeline::Publish(b.env, std::move(p), true);
    CHECK(r.outcome == Pipeline::Outcome::Converted && r.tri == tri && r.entry.ok);
    CHECK(b.Files() == (std::map<std::string, int>{{".nif", 2}, {".tri", 1}}));
}

TEST(Prepare_TriesOtherSettingsUntilOneIsNowhereWorse) {
    const char* root = TestData();
    if (!root) return;
    const Bench b(root, kZen / "[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif", "tries");
    // The first loses by a hair, the second wins, the third is not looked at.
    const auto alone = b.Both({.tries = {{}}}), second = b.Both({.tries = {{}, {.eps = 2.0f, .heights = false}, {.eps = 8.0f}}});
    const auto wins = [](const Pipeline::Prepared& p) {
        std::string why;
        return p.field && ubeconv::FieldWins(*p.fast.score, *p.field->score, why);
    };
    CHECK(alone.field && !wins(alone));
    CHECK(wins(second));
    const auto none = b.Both({.tries = {{}, {.eps = 8.0f}}});
    CHECK(none.field && none.field->score->maxStretch == alone.field->score->maxStretch);  // the first speaks for all
    CHECK(b.Files() == (std::map<std::string, int>{{".tmp", 18}}));  // two versions of each, nothing of the others
}

TEST(Prepare_FieldFailureKeepsFast) {
    const char* root = TestData();
    if (!root) return;
    const Bench b(root, kZen / "[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif", "fail");
    b.assets->ref.tris.clear();
    auto p = b.Both();
    CHECK(!p.field && !p.fieldNote.empty() && !p.excluded);
    CHECK(b.Files() == (std::map<std::string, int>{{".tmp", 3}}));
    CHECK(Pipeline::Publish(b.env, std::move(p), true).outcome == Pipeline::Outcome::Converted);
    CHECK(b.Files() == (std::map<std::string, int>{{".nif", 2}, {".tri", 1}}));
}

// The field works on helper threads, where a crash would end the program. (nifly drops triangles without a vertex.)
TEST(Prepare_AVertexNowhereGetsNoField) {
    const char* root = TestData();
    if (!root) return;
    const auto good = kZen / "[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif";
    const auto damaged = fs::temp_directory_path() / "ubeconv_damaged.nif";
    {
        nifly::NifFile nif;
        CHECK(nif.Load(fs::path(root) / good) == 0);
        auto* s = ubeconv::KeptArmorShapes(nif, {}).front();
        auto verts = *nif.GetVertsForShape(s);
        verts[verts.size() / 2].x = std::numeric_limits<float>::quiet_NaN();
        nif.SetVertsForShape(s, verts);
        CHECK(nif.Save(damaged) == 0);
        nifly::NifFile again;
        CHECK(again.Load(damaged) == 0);
        verts = *again.GetVertsForShape(ubeconv::KeptArmorShapes(again, {}).front());
        CHECK(std::ranges::any_of(verts, [](const auto& v) { return std::isnan(v.x); }));
    }
    const Bench b(root, damaged, "damaged");  // an absolute path replaces the root
    const auto p = b.Both();
    CHECK(!p.what.done && !p.field && p.fieldNote.contains("damaged"));
}

TEST(Prepare_HighHeelsAndHeadPiecesGetNoField) {
    const char* root = TestData();
    if (!root) return;
    for (const auto& [source, note] : {std::pair{fs::path("hh/s_shoes_1.nif"), "high heels"},
                                       std::pair{kZen / "[Zen] - SHLH Helmet/[Zen] - SHLH Helmet.nif", "head piece"}}) {
        const Bench b(root, source, "excluded");
        const auto p = b.Both();
        CHECK(!p.what.done);
        CHECK(p.excluded && !p.field && p.fieldNote == note);
    }
}

TEST(TakesField_NoPieceMayLose) {
    const auto piece = [](int fast, int field) {
        Pipeline::Prepared p;
        p.fast.score.emplace().swapped = fast;
        p.field.emplace().score.emplace().swapped = field;
        return p;
    };
    std::string why;
    std::vector<Pipeline::Prepared> outfit;
    CHECK(!Pipeline::TakesField(outfit, why));
    outfit.push_back(piece(5, 2));
    CHECK(Pipeline::TakesField(outfit, why) && why.empty());
    outfit.push_back(piece(3, 3));  // equal: not worse, so it goes along
    CHECK(Pipeline::TakesField(outfit, why));
    outfit.emplace_back().excluded = true;  // high heels, head pieces
    outfit.emplace_back().what.done = true;  // nothing converted
    CHECK(Pipeline::TakesField(outfit, why));
    outfit.push_back(piece(3, 4));
    outfit.back().what.result.entry.output = "worse.nif";
    CHECK(!Pipeline::TakesField(outfit, why) && why.find("worse.nif") != std::string::npos);
    outfit.pop_back();
    outfit.emplace_back().fieldNote = "crashed";  // measured nothing: the outfit stays
    CHECK(!Pipeline::TakesField(outfit, why) && why.find("crashed") != std::string::npos);
    CHECK(!Pipeline::TakesField(std::vector{piece(3, 3)}, why) && why == "no gain");
}

TEST(Integration_Prebuild_GroupPicksOneFit) {
    const char* root = TestData();
    if (!root) return;
    const Bench b(root, kZen / "[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif", "group");
    for (const bool spoil : {false, true}) {
        std::vector<Pipeline::Prepared> outfit;
        outfit.push_back(b.Both());
        outfit.push_back(b.Both());
        CHECK(outfit[0].field && outfit[1].field);
        if (!outfit[0].field || !outfit[1].field) return;
        for (auto& p : outfit) p.field->score = p.fast.score, p.fast.score->swapped += 1;
        if (spoil) outfit[1].field->score->swapped += 2;
        const std::vector want{spoil ? outfit[0].fast.tri : outfit[0].field->tri, spoil ? outfit[1].fast.tri : outfit[1].field->tri};
        const auto r = Pipeline::PublishOutfit(b.env, std::move(outfit));
        CHECK(r.size() == 2 && r[0].tri == want[0] && r[1].tri == want[1]);
        CHECK(r[0].usesField == !spoil && r[1].usesField == !spoil);
        CHECK(r[0].fast && r[0].field);
        CHECK(!b.Files().contains(".tmp"));
    }
}

// One piece that cannot be published takes the outfit's others back: no mix of two fits.
TEST(Integration_Prebuild_FailedPublishKeepsTheOldOutfit) {
    const char* root = TestData();
    if (!root) return;
    const Bench b(root, kZen / "[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif", "publish");
    std::vector<Pipeline::Prepared> outfit;
    outfit.push_back(b.Both());
    outfit.push_back(b.Both());
    for (const auto* v : {&outfit[1].fast, &*outfit[1].field}) fs::remove(b.write / (v->files.front() + ".tmp"));
    const auto r = Pipeline::PublishOutfit(b.env, std::move(outfit));
    CHECK(r.size() == 2 && r[0].outcome == Pipeline::Outcome::PublishFailed && r[1].outcome == Pipeline::Outcome::PublishFailed);
    CHECK(b.Files().empty());
}

TEST(Integration_Prebuild_AbortLeavesOldFiles) {
    const char* root = TestData();
    if (!root) return;
    const Bench b(root, kZen / "[Zen] - SHLH Cuirass v2/[Zen] - SHLH Cuirass v2.nif", "abort");
    CHECK(Pipeline::Publish(b.env, b.Both(), false).outcome == Pipeline::Outcome::Converted);
    const std::map<std::string, int> done{{".nif", 2}, {".tri", 1}};
    (void)b.Both();  // killed before the choice
    CHECK(b.Files().contains(".tmp"));
    CHECK(Pipeline::RemoveLeftovers(b.write) == 6);
    CHECK(b.Files() == done);
}

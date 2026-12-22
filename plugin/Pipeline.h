#pragma once
// The per-armor conversion shared by the plugin (AutoConvert), the CLI dry run and the CLI prebuild. No game code:
// file lookups go through Env, so the plugin sees Data and the CLI sees the MO2 roots.

#include "Field.h"
#include "Logic.h"
#include "ubeconv.h"

#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace UBEComp::Pipeline {

    struct Project {
        std::filesystem::path source;  // ShapeData nif, empty if no root has it
        std::filesystem::path rel;     // the same relative to Data (ManifestEntry::source)
        std::string mod, set;          // for reports: the mod folder holding the slider set, the set's name
        bool evidence = false;         // Logic::Has3BAEvidence
        std::vector<std::string> shapes;
    };
    using ProjectIndex = std::unordered_map<std::string, std::vector<Project>>;  // Logic::ProjectKey -> slider sets

    // Slider sets of all roots (each ...\CalienteTools\BodySlide, highest priority first); a set file in an earlier root
    // hides same-named ones below (VFS). ShapeData resolves over all roots, first hit wins.
    ProjectIndex IndexProjects(const std::vector<std::filesystem::path>& bodySlideRoots, std::size_t& sets, std::size_t& bad);

    struct Env {
        // A file relative to Data as the game sees it: full path, or empty if no root has it.
        std::function<std::filesystem::path(const std::filesystem::path& rel)> resolve;
        // File names in a folder relative to Data, all roots merged.
        std::function<std::vector<std::string>(const std::filesystem::path& relDir)> list;
        std::filesystem::path writeMeshes;  // outputs go below (...\meshes)
        const ubeconv::Assets* assets = nullptr;
        const ProjectIndex* projects = nullptr;
        bool convertUnknown = false;
    };

    enum class Outcome { UpToDate, Converted, Failed, NotLoose, Unsupported, AlreadyUbe, Unknown3BA, PublishFailed };
    // Converted, Failed and AlreadyUbe go into the manifest; the others are retried next time.
    bool Recorded(Outcome o);
    const char* OutcomeText(Outcome o);

    struct Result {
        Outcome outcome = Outcome::Failed;
        Logic::ManifestEntry entry;
        std::vector<std::string> files;  // published meshes relative to meshes, order of GeneratedOutputs::meshes
        std::string tri;                 // published tri relative to meshes
        ubeconv::ConvertReport report;
        std::string detail;              // log/CSV text
        // Of a PublishOutfit:
        std::optional<ubeconv::FitScore> fast, field;  // as measured
        bool usesField = false;
        std::string choice;  // why the outfit stays with fast
        long long ms = 0;    // both fits and their measuring
    };

    // The steps of ConvertMesh, apart so that prebuild can measure two versions of an outfit before choosing one.
    // 1. What is known without opening the source.
    struct Described {
        Logic::GenOutputs outs;
        std::filesystem::path source, material;  // material: the game mesh, when the source is a ShapeData nif
        bool evidence = false;  // the slider set says 3BA
        Result result;
        bool done = false;      // nothing to convert, `result` says why
    };
    Described Describe(const Env& env, const std::string& normalizedMesh);
    // The "up to date" result when one of the `known` manifest entries (null = none) still holds and the outputs are there.
    std::optional<Result> StillUpToDate(const Env& env, const Described& d, std::span<const Logic::ManifestEntry* const> known);

    // 2. The converted files, still named .tmp.
    struct Version {
        std::vector<std::string> files;  // relative to meshes, order of GeneratedOutputs::meshes, without .tmp
        std::string tri;
        ubeconv::ConvertReport report;
        std::optional<ubeconv::FitScore> score;  // the worse of both weight variants; only with a FieldRequest
        long long ms = 0, msMeasure = 0;
    };
    struct FieldRequest {
        std::vector<ubeconv::FitPreset> presets;
        // One after the other until one is nowhere worse than fast.
        std::vector<ubeconv::FieldSettings> tries{ubeconv::kFieldTries.begin(), ubeconv::kFieldTries.end()};
    };
    struct Prepared {
        Described what;
        Version fast;
        std::optional<Version> field;
        std::string fieldNote;  // why there is no field version
        bool excluded = false;  // high heels or a head piece: no field version by design, no say in the outfit's choice
    };
    // With `request` also the version through core/Field.h, both measured; when that fails, `fast` stays.
    Prepared Prepare(const Env& env, Described what, const FieldRequest* request);

    // 3. Gives one version its real names (`useField` without a field version: fast) and removes the other.
    Result Publish(const Env& env, Prepared p, bool useField);

    // Whether an outfit (armors worn together) takes its field versions: none of them worse than fast, one better. High
    // heels, head pieces and what was not converted have no say. `why`: what speaks against it.
    bool TakesField(std::span<const Prepared> outfit, std::string& why);
    // Publishes all pieces with the same fit; when one fails, the others are taken back and the old files stay.
    std::vector<Result> PublishOutfit(const Env& env, std::vector<Prepared> outfit);
    // Deletes the .tmp files a killed run left below `folder`; how many.
    std::size_t RemoveLeftovers(const std::filesystem::path& folder);

    // Converts the armor the game requests as `normalizedMesh` (both weight variants, the user's built torso, the
    // armor shapes and material of the game mesh), publishes the stamped files below env.writeMeshes and returns the
    // manifest entry. `known`: manifest entries for its output (null = none); up to date when one matches and the
    // outputs are there, unless `force`. Crashes in nifly are caught (UBEComp::Guarded).
    Result ConvertMesh(const Env& env, const std::string& normalizedMesh, std::span<const Logic::ManifestEntry* const> known,
                       bool force);
}

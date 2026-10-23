#pragma once

#include <functional>
#include <string>

namespace UBEComp::ArmorSelect {
    bool Install();    // kDataLoaded, after Records::Init
    bool Installed();  // stage 1 and the skin site are active
    // A generated mesh name ("!ubegen\...", normalized, Logic::GeneratedOutputs) now lives in `file` (after AutoConvert
    // wrote it, Logic::StampedName).
    void SetGenerated(const std::string& name, const std::string& file);
    // Treat a generated mesh name as absent for the rest of the session (the engine could not load it).
    void MarkMissing(const std::string& name);
    // Stage 4: called once per unconverted normalized mesh path, possibly from a loader thread.
    using ConvertCallback = std::function<void(const std::string& normalizedMesh, RE::TESObjectARMO* armor)>;
    void SetConvertCallback(ConvertCallback cb);
}

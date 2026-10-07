#pragma once

#include <functional>
#include <string>

namespace UBEComp::ArmorSelect {
    bool Install();    // kDataLoaded, after Records::Init
    bool Installed();  // stage 1 and the skin site are active
    // Forget the cached existence result of a normalized mesh path (after AutoConvert wrote it).
    void InvalidatePath(const std::string& normalized);
    // Stage 4: called once per unconverted normalized mesh path, possibly from a loader thread.
    using ConvertCallback = std::function<void(const std::string& normalizedMesh, RE::TESObjectARMO* armor)>;
    void SetConvertCallback(ConvertCallback cb);
}

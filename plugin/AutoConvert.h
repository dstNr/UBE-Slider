#pragma once

#include <cstdint>
#include <string>

namespace UBEComp::AutoConvert {
    // Bump whenever the conversion maths or an output format in core/ changes: every "ok" output is rebuilt.
    inline constexpr std::uint32_t kConverterVersion = 15;

    // kDataLoaded, after ArmorSelect::Install: registers Request and starts the worker (no file I/O here).
    void Install();
    // ArmorSelect's stage-4 callback, possibly on a loader thread: queues one job per project key.
    void Request(const std::string& normalizedMesh, RE::TESObjectARMO* armor);
}

#pragma once

#include <format>
#include <span>
#include <string>
#include <string_view>

namespace UBEComp::Hook {
    // For the log when a site holds unexpected code.
    inline std::string HexDump(std::span<const std::uint8_t> bytes) {
        std::string s;
        for (const auto b : bytes) s += std::format("{:02X} ", b);
        return s;
    }

    // Replaces the 5-byte E8 call at `site` with a call to `thunk` through the SKSE trampoline.
    // Returns the original callee, or 0 (logged) if the site holds no E8 call: never patch blind
    // (engine notes §1; 1.6.1170 could not be checked on disk).
    inline std::uintptr_t WriteCallChecked(std::uintptr_t site, std::uintptr_t thunk, std::string_view name) {
        if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8) {
            logger::error("Hook {}: no call instruction at {:X}, skipped", name, site - REL::Module::get().base());
            return 0;
        }
        const auto original = SKSE::GetTrampoline().write_call<5>(site, thunk);
        logger::info("Hook {}: installed", name);
        return original;
    }
}

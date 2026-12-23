#pragma once

#include <string>

// Tattoos, makeup and warpaint made for the normal body, shown in UBE's texture layout on the player (TEST BUILD, off by
// default): docs/superpowers/specs/2026-12-23-paints-design.md. Converts nothing itself.
namespace UBEComp::Paints {
    // kDataLoaded, after TintSwap: starts the check. With [Paints] bEnabled=0 it only gives makeup layers left on a
    // converted paint their originals.
    void Install();
    // Main thread. `path`, relative to textures\, exists loose or in a BSA. Remembered for the session.
    bool Exists(const std::string& path);
}

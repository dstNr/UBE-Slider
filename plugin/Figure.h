#pragma once

namespace UBEComp::Figure {
    // kDataLoaded, UBESlider enabled: builds the conversion table on a worker and starts the check (player in UBE mode,
    // loaded women of a fixed UBE race).
    void Install();
    // Any thread: re-converts the player's figure on the main thread (UBE switched on, game loaded).
    void Refresh();
    // Any thread: removes the plugin's own morphs on the main thread (UBE switched off).
    void Clear();
}

#pragma once

namespace UBEComp::Preload {
    // Reads the morph files (.tri) of an armor into RaceMenu's cache on a side thread, so that putting the armor on does
    // not read them on the main thread. Asked for with the mod event "UBESlider_Preload", sender = the armor, one event
    // per piece; asking again for a piece that is still cached costs next to nothing.
    void Install();  // kDataLoaded
    // The game is about to load or save, or just did: waits for a file being read (at most a second) and starts no
    // other for a while. Main thread.
    void Hold();
}

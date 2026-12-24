#pragma once

namespace UBEComp::HeadFit {
    // kDataLoaded, after Records::Init: builds one fit per vanilla/UBE female head mesh pair and starts the
    // ticker thread: a check every 100 ms on the main thread, the fit itself on the ticker thread.
    void Install();
    // Foreign head parts are fitted in UBE mode: on, at least one fit built, the space check has not failed.
    bool Active();
    // Any thread: the player's 3D was just rebuilt. "UBESlider_HeadReady" follows, 0.5 s after it at the earliest, also
    // if the new head looks the same as the old one.
    void Rebuilt();
}

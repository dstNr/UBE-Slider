#pragma once

namespace UBEComp::HeadFit {
    // kDataLoaded, after Records::Init: builds one fit per vanilla/UBE female head mesh pair and starts the
    // ticker thread: a check every 100 ms on the main thread, the fit itself on the ticker thread.
    void Install();
    // Foreign head parts are fitted in UBE mode: on, at least one fit built, the space check has not failed.
    bool Active();
}

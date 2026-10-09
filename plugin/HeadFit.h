#pragma once

namespace UBEComp::HeadFit {
    // kDataLoaded, after Records::Init: builds one fit per vanilla/UBE female head mesh pair and starts the half-second tick.
    void Install();
    // Foreign head parts are fitted in UBE mode: on, at least one fit built, the space check has not failed.
    bool Active();
}

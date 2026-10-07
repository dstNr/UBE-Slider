#pragma once

namespace UBEComp::Eyes {
    // kDataLoaded, after Records::Init: classifies foreign eye meshes by UV layout.
    void Install();
    // A foreign eye head part shown and worn on the UBE head: its mesh has the UBE eyes' UV layout.
    // False for everything else, including UBE-made parts.
    bool UbeCompatible(const RE::BGSHeadPart* part);
}

#pragma once

namespace UBEComp::Eyes {
    // kDataLoaded, after Records::Init: classifies foreign eye meshes by UV layout.
    void Install();
    // A foreign eye head part shown and worn on the UBE head: its mesh has the UBE eyes' UV layout.
    // False for everything else, including UBE-made parts.
    bool UbeCompatible(const RE::BGSHeadPart* part);

    // Points every compatible foreign eye part at the model and TRI paths of the default eyes of the player's
    // UBE race and sex while UBE mode is on, else back at its own paths. Call before a 3D rebuild of the player.
    // True if the paths changed and the player wears such a part (the head needs a rebuild).
    bool Sync();

    // Before a save loads: writes every original path back, so the load builds with the originals.
    void Reset();
}

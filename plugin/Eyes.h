#pragma once

namespace UBEComp::Eyes {
    // kDataLoaded, after Records::Init: classifies foreign eye and brow meshes, and base-game eye meshes, by UV layout.
    void Install();
    // A foreign eye or brow head part shown and worn on the UBE head: its mesh has the UV layout of the vanilla eyes
    // (eyes) or the UBE brows (brows, with a texture set). False for everything else, including UBE-made parts and the
    // base-game eyes that only the player's worn parts consult (STATUS.md item 39). RaceMenu lists and race changes.
    bool UbeCompatible(const RE::BGSHeadPart* part);
    // A compatible part the player wears that carries the model and TRI paths of the UBE default part now.
    bool OnUbeMesh(const RE::BGSHeadPart* part);

    // STATUS.md item 39 (replaces the runtime copies of item 32): while the player has the UBE head, each compatible
    // (foreign or base-game) eye and brow record she wears carries the model and TRI paths of the default eyes/brows of her UBE race and sex;
    // a record she no longer wears, and every record without the UBE head, gets its own paths back. The worn part keeps
    // its plugin FormID, so a CharGen preset stores it. NPCs without FaceGen wearing the same record see it on the UBE
    // mesh meanwhile. Call before a 3D rebuild of the player. True if a worn part changed paths (the head needs a
    // rebuild). Saves need nothing: they store the head part FormIDs, never a part's paths.
    bool Sync();
    // Main thread, each HeadFit tick: a part chosen in RaceMenu or by a CharGen preset has its own paths; true if it
    // took the UBE paths (the head needs a rebuild).
    bool Poll();
    // The same right before the player's 3D is rebuilt, any thread and without Poll's limit of one change per second (no
    // extra rebuild follows). Does nothing while another thread is at it. True if a worn part changed paths.
    bool BeforeRebuild();

    // Before a save loads: every written record gets its own paths back, the next Sync decides again.
    void Reset();
}

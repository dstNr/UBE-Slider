#pragma once

#include <string>
#include <unordered_map>

namespace UBEComp::State {
    bool IsUBE();
    void SetUBE(bool on);  // flag only; BodySwap applies it
    void Install();        // registers the co-save callbacks

    // Data\SKSE\Plugins\UBESlider.ini, read once at plugin load.
    struct Settings {
        bool slot53Rule = false;     // [General] bSlot53Rule: body armor also hides slot 53 (fallback for P1)
        bool autoConvert = true;     // [AutoConvert] bEnabled
        bool convertUnknown = true;  // [AutoConvert] bConvertUnknown: convert parts without 3BA evidence
        bool eyes = true;                // [Eyes] bEnabled: foreign eyes on the UBE head (Spec C)
        float eyesUVIoU = 0.6f;          // [Eyes] fUVIoU: UV layout overlap with the vanilla eyes (calibrated)
        bool brows = true;               // [Brows] bEnabled: foreign brows on the UBE brow mesh (STATUS.md item 26)
        float browsUVIoU = 0.6f;         // [Brows] fUVIoU: UV layout overlap with the UBE brows
        bool figure = true;                  // [Figure] bEnabled: 3BA/CBBE figure converted to UBE morphs (Spec D)
        bool figureNpcs = true;              // [Figure] bNpcs: also for NPCs with a fixed UBE race
        float figureRegularization = 0.01f;  // [Figure] fRegularization
        float figureMin = -2.0f;             // [Figure] fMin
        float figureMax = 2.0f;              // [Figure] fMax
        bool headFit = true;             // [HeadFit] bEnabled: foreign head parts fitted to the UBE head (Spec E)
        float headFitFadeStart = 2.0f;   // [HeadFit] fFadeStart: full offset up to this distance from the head (calibrated)
        float headFitFadeEnd = 6.0f;     // [HeadFit] fFadeEnd: no offset from this distance on (calibrated)
        int headFitHairSmooth = 30;      // [HeadFit] iHairSmooth: smoothing rounds for hair (ubeconv::FitPart), 0 = off
        bool paints = false;             // [Paints] bEnabled: converted tattoos, makeup and warpaint (test build)
        bool preload = true;             // [Preload] bEnabled: armor morph files read ahead on request (Preload.h)
        bool diag = false;               // [Debug] bDiag: the "DIAG ..." log lines (face parts, NPC morphs, armor rebuilds)
        // [Races] race EditorID (lowercase) -> UBE race EditorID or "none" (Spec F)
        std::unordered_map<std::string, std::string> races;
    };
    const Settings& GetSettings();
    void LoadSettings();
}

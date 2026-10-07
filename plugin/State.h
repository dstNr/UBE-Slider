#pragma once

namespace UBEComp::State {
    bool IsUBE();
    void SetUBE(bool on);  // flag only; BodySwap applies it
    void Install();        // registers the co-save callbacks

    // Data\SKSE\Plugins\UBEComp.ini, read once at plugin load.
    struct Settings {
        bool slot53Rule = false;     // [General] bSlot53Rule: body armor also hides slot 53 (fallback for P1)
        bool autoConvert = true;     // [AutoConvert] bEnabled
        bool convertUnknown = true;  // [AutoConvert] bConvertUnknown: convert parts without 3BA evidence
        bool eyes = true;                // [Eyes] bEnabled: foreign eyes on the UBE head (Spec C)
        float eyesUVDistance = 0.002f;   // [Eyes] fUVDistance: UV distance for a matching point
        float eyesUVShare = 0.98f;       // [Eyes] fUVShare: share of matching points, both directions
        bool figure = true;                  // [Figure] bEnabled: 3BA/CBBE figure converted to UBE morphs (Spec D)
        float figureRegularization = 0.01f;  // [Figure] fRegularization
        float figureMin = -2.0f;             // [Figure] fMin
        float figureMax = 2.0f;              // [Figure] fMax
    };
    const Settings& GetSettings();
    void LoadSettings();
}

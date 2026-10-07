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
    };
    const Settings& GetSettings();
    void LoadSettings();
}

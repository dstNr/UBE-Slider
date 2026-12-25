#include "State.h"

#include "BodySwap.h"
#include "Logic.h"
#include "TintSwap.h"

#include <SimpleIni.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <span>
#include <vector>

namespace UBEComp::State {

    namespace {
        constexpr std::uint32_t kUniqueId = 'UBEC';
        constexpr std::uint32_t kRecord = 'STAT';
        constexpr std::uint32_t kVersion = 1;
        // TintSwap's remembered makeup per head (Logic::EncodeMakeup).
        constexpr std::uint32_t kMakeupVanilla = 'TMKV';
        constexpr std::uint32_t kMakeupUbe = 'TMKU';
        constexpr std::uint32_t kMakeupVersion = 1;
        // BodySwap's remembered head parts per head (Logic::EncodeHeadParts).
        constexpr std::uint32_t kPartsVanilla = 'THPV';
        constexpr std::uint32_t kPartsUbe = 'THPU';
        constexpr std::uint32_t kPartsVersion = 1;

        // FormIDs of the save resolved for this load order; a race or part that no longer exists is dropped.
        void LoadParts(SKSE::SerializationInterface* a, bool ube, std::span<const std::uint8_t> data) {
            const auto memory = Logic::DecodeHeadParts(data);
            RE::FormID race = 0;
            if (!memory || !a->ResolveFormID(memory->race, race)) {
                logger::warn("State: remembered head parts of the {} head unreadable or of a missing race, dropped",
                             ube ? "UBE" : "vanilla");
                return;
            }
            std::vector<RE::FormID> parts;
            for (const auto id : memory->parts) {
                RE::FormID resolved = 0;
                if (a->ResolveFormID(id, resolved)) parts.push_back(resolved);
            }
            BodySwap::LoadHeadParts(ube, race, parts);
        }

        // Read on the main thread and by the loader thread that builds biped models.
        std::atomic<bool> g_ube{false};

        void OnSave(SKSE::SerializationInterface* a) {
            if (!a->OpenRecord(kRecord, kVersion)) {
                logger::error("State: cannot open co-save record");
                return;
            }
            const std::uint8_t v = g_ube ? 1 : 0;
            a->WriteRecordData(v);
            for (const bool ube : {false, true}) {
                const auto data = TintSwap::SaveMakeup(ube);
                if (!a->OpenRecord(ube ? kMakeupUbe : kMakeupVanilla, kMakeupVersion) ||
                    !a->WriteRecordData(data.data(), static_cast<std::uint32_t>(data.size()))) {
                    logger::error("State: cannot write the remembered makeup of the {} head", ube ? "UBE" : "vanilla");
                }
                const auto parts = BodySwap::SaveHeadParts(ube);
                if (!a->OpenRecord(ube ? kPartsUbe : kPartsVanilla, kPartsVersion) ||
                    !a->WriteRecordData(parts.data(), static_cast<std::uint32_t>(parts.size()))) {
                    logger::error("State: cannot write the remembered head parts of the {} head", ube ? "UBE" : "vanilla");
                }
            }
        }

        void OnLoad(SKSE::SerializationInterface* a) {
            g_ube = false;
            TintSwap::ClearMakeup();
            BodySwap::ClearHeadParts();
            std::uint32_t type = 0, version = 0, length = 0;
            while (a->GetNextRecordInfo(type, version, length)) {
                if (type == kPartsVanilla || type == kPartsUbe) {
                    if (version != kPartsVersion) {
                        logger::warn("State: unknown head part record version {}, dropped", version);
                        continue;
                    }
                    std::vector<std::uint8_t> data(length);
                    if (a->ReadRecordData(data.data(), length) == length) LoadParts(a, type == kPartsUbe, data);
                    continue;
                }
                if (type == kMakeupVanilla || type == kMakeupUbe) {
                    if (version != kMakeupVersion) {
                        logger::warn("State: unknown makeup record version {}, dropped", version);
                        continue;
                    }
                    std::vector<std::uint8_t> data(length);
                    if (a->ReadRecordData(data.data(), length) == length) TintSwap::LoadMakeup(type == kMakeupUbe, data);
                    continue;
                }
                if (type != kRecord) continue;
                if (version != kVersion) {
                    logger::warn("State: unknown co-save version {}, defaulting to off", version);
                    continue;
                }
                std::uint8_t v = 0;
                if (a->ReadRecordData(v)) g_ube = v != 0;
            }
            logger::info("State: loaded, UBE {}", g_ube ? "on" : "off");
        }

        void OnRevert(SKSE::SerializationInterface*) {
            g_ube = false;
            TintSwap::ClearMakeup();
            BodySwap::ClearHeadParts();
        }

        Settings g_settings;
    }  // namespace

    bool IsUBE() { return g_ube; }
    void SetUBE(bool on) { g_ube = on; }

    const Settings& GetSettings() { return g_settings; }

    void LoadSettings() {
        CSimpleIniA ini;
        // A missing file keeps the defaults; the shipped ini only documents them.
        if (ini.LoadFile("Data/SKSE/Plugins/UBESlider.ini") < 0) {
            logger::info("Settings: UBESlider.ini not found, using defaults");
        }
        g_settings.slot53Rule = ini.GetBoolValue("General", "bSlot53Rule", g_settings.slot53Rule);
        g_settings.autoConvert = ini.GetBoolValue("AutoConvert", "bEnabled", g_settings.autoConvert);
        g_settings.convertUnknown = ini.GetBoolValue("AutoConvert", "bConvertUnknown", g_settings.convertUnknown);
        g_settings.eyes = ini.GetBoolValue("Eyes", "bEnabled", g_settings.eyes);
        g_settings.eyesUVIoU = static_cast<float>(ini.GetDoubleValue("Eyes", "fUVIoU", g_settings.eyesUVIoU));
        g_settings.brows = ini.GetBoolValue("Brows", "bEnabled", g_settings.brows);
        g_settings.browsUVIoU = static_cast<float>(ini.GetDoubleValue("Brows", "fUVIoU", g_settings.browsUVIoU));
        g_settings.figure = ini.GetBoolValue("Figure", "bEnabled", g_settings.figure);
        g_settings.figureNpcs = ini.GetBoolValue("Figure", "bNpcs", g_settings.figureNpcs);
        g_settings.figureRegularization = static_cast<float>(ini.GetDoubleValue("Figure", "fRegularization", g_settings.figureRegularization));
        g_settings.figureMin = static_cast<float>(ini.GetDoubleValue("Figure", "fMin", g_settings.figureMin));
        g_settings.figureMax = static_cast<float>(ini.GetDoubleValue("Figure", "fMax", g_settings.figureMax));
        g_settings.headFit = ini.GetBoolValue("HeadFit", "bEnabled", g_settings.headFit);
        g_settings.headFitFadeStart = static_cast<float>(ini.GetDoubleValue("HeadFit", "fFadeStart", g_settings.headFitFadeStart));
        g_settings.headFitFadeEnd = static_cast<float>(ini.GetDoubleValue("HeadFit", "fFadeEnd", g_settings.headFitFadeEnd));
        g_settings.headFitHairSmooth = std::max(0, static_cast<int>(ini.GetLongValue("HeadFit", "iHairSmooth", g_settings.headFitHairSmooth)));
        g_settings.paints = ini.GetBoolValue("Paints", "bEnabled", g_settings.paints);
        g_settings.preload = ini.GetBoolValue("Preload", "bEnabled", g_settings.preload);
        g_settings.diag = ini.GetBoolValue("Debug", "bDiag", g_settings.diag);
        CSimpleIniA::TNamesDepend races;
        ini.GetAllKeys("Races", races);
        for (const auto& key : races) {
            std::string edid = key.pItem;
            std::ranges::transform(edid, edid.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            g_settings.races[edid] = ini.GetValue("Races", key.pItem, "");
        }
        logger::info("Settings: slot53Rule {}, autoConvert {}, convertUnknown {}, eyes {} ({}), brows {} ({}), figure {} (NPCs {}), headFit {} ({}..{}, hair smooth {}), diag {}",
                     g_settings.slot53Rule, g_settings.autoConvert, g_settings.convertUnknown, g_settings.eyes,
                     g_settings.eyesUVIoU, g_settings.brows, g_settings.browsUVIoU, g_settings.figure, g_settings.figureNpcs, g_settings.headFit,
                     g_settings.headFitFadeStart, g_settings.headFitFadeEnd, g_settings.headFitHairSmooth, g_settings.diag);
        if (!g_settings.races.empty()) logger::info("Settings: {} [Races] entries", g_settings.races.size());
    }

    void Install() {
        auto* s = SKSE::GetSerializationInterface();
        s->SetUniqueID(kUniqueId);
        s->SetSaveCallback(OnSave);
        s->SetLoadCallback(OnLoad);
        s->SetRevertCallback(OnRevert);
    }
}

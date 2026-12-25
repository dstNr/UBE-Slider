#include "ArmorSelect.h"
#include "AutoConvert.h"
#include "BodySwap.h"
#include "Eyes.h"
#include "Figure.h"
#include "HeadFit.h"
#include "Paints.h"
#include "Preload.h"
#include "RaceEvents.h"
#include "Records.h"
#include "Skee.h"
#include "State.h"
#include "TintSwap.h"

namespace {
    // Without a log file the plugin still runs. The stream takes the wide path: path::string() and
    // spdlog's narrow file sink fail outside the ANSI code page (e.g. a non-ASCII Documents folder).
    void InitLogger() {
        try {
            auto path = SKSE::log::log_directory();
            if (!path) return;
            *path /= "UBESlider.log";
            // Leaked on purpose: spdlog's registry outlives static teardown and still holds the stream.
            auto& file = *new std::ofstream(*path, std::ios::trunc);
            if (!file) return;
            auto sink = std::make_shared<spdlog::sinks::ostream_sink_mt>(file, true);
            auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
            log->set_level(spdlog::level::info);
            log->flush_on(spdlog::level::info);
            spdlog::set_default_logger(std::move(log));
            spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
        } catch (...) {
        }
    }

    // One installer per call: a failure is logged and the next one still runs.
    template <class F>
    void TryInstall(const char* name, F&& install) {
        try {
            install();
        } catch (const std::exception& e) {
            logger::error("{}: exception during install: {}", name, e.what());
        } catch (...) {
            logger::error("{}: unknown exception during install", name);
        }
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (m->type == SKSE::MessagingInterface::kPostPostLoad) {
            UBEComp::Skee::Exchange();
            return;
        }
        if (m->type == SKSE::MessagingInterface::kDataLoaded) {
            logger::info("data loaded");
            bool enabled = false;
            TryInstall("Records", [&] { enabled = UBEComp::Records::Init(); });
            if (enabled) {
                logger::info("Records: UBESlider enabled");
                // The callback is set before the armor hooks go live; if this fails, ArmorSelect runs without one.
                TryInstall("AutoConvert", UBEComp::AutoConvert::Install);
                // A throw leaves ArmorSelect::Installed() false, so BodySwap refuses UBE as with missing hooks.
                TryInstall("ArmorSelect", [] {
                    logger::info("ArmorSelect: {}", UBEComp::ArmorSelect::Install() ? "installed" : "not installed");
                });
                TryInstall("TintSwap", UBEComp::TintSwap::Install);
                TryInstall("RaceEvents", UBEComp::RaceEvents::Install);
                TryInstall("Eyes", UBEComp::Eyes::Install);
                TryInstall("BodySwap", UBEComp::BodySwap::Install);
                TryInstall("Figure", UBEComp::Figure::Install);
                TryInstall("HeadFit", UBEComp::HeadFit::Install);
                TryInstall("Paints", UBEComp::Paints::Install);
                TryInstall("Preload", UBEComp::Preload::Install);
            }
        } else if (m->type == SKSE::MessagingInterface::kPostLoadGame ||
                   m->type == SKSE::MessagingInterface::kNewGame) {
            UBEComp::Preload::Hold();
            // TintSwap functions catch their own exceptions.
            if (m->type == SKSE::MessagingInterface::kNewGame) {
                UBEComp::TintSwap::RestoreMenuSwap();
                UBEComp::TintSwap::BeforeLoad();
            }
            try {
                UBEComp::BodySwap::ReapplySkin();
            } catch (const std::exception& e) {
                logger::error("BodySwap: exception in ReapplySkin: {}", e.what());
            } catch (...) {
                logger::error("BodySwap: unknown exception in ReapplySkin");
            }
            if (m->type == SKSE::MessagingInterface::kPostLoadGame && UBEComp::BodySwap::UbeHead()) {
                UBEComp::TintSwap::RemapAfterLoad();
                UBEComp::TintSwap::RegenerateFace();
            }
        } else if (m->type == SKSE::MessagingInterface::kSaveGame) {
            UBEComp::Preload::Hold();
            // Eyes needs no save window (STATUS.md item 39): the save stores the worn records' FormIDs, not their paths.
            UBEComp::TintSwap::BeforeSave();
        } else if (m->type == SKSE::MessagingInterface::kPreLoadGame) {
            UBEComp::Preload::Hold();
            UBEComp::TintSwap::RestoreMenuSwap();
            UBEComp::TintSwap::BeforeLoad();
            // Records that carry UBE paths get their own back; ReapplySkin writes them again for the loaded player.
            try {
                UBEComp::Eyes::Reset();
            } catch (...) {
                logger::error("Eyes: exception in Reset");
            }
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    // Nothing may escape into SKSE's loader. On an exception the plugin stays loaded but degraded: steps
    // after the throw are skipped (no listener means Records never enables, so no hook is written).
    // Returning false instead could unload the DLL with callbacks already registered by earlier steps.
    try {
        // CommonLib's own log is off: its Init is noexcept and its narrow file sink throws on a non-ANSI
        // Documents path, which would terminate. InitLogger provides the log instead.
        SKSE::Init(a_skse, { .log = false });
        InitLogger();
        logger::info("UBESlider loaded, runtime {}", a_skse->RuntimeVersion().string());
        SKSE::AllocTrampoline(1 << 8);  // 14 bytes per hooked call site (Tasks 6 and 7), with reserve
        UBEComp::State::LoadSettings();
        UBEComp::State::Install();
        UBEComp::BodySwap::RegisterPapyrus();
        SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    } catch (const std::exception& e) {
        logger::error("UBESlider: exception during plugin load, running degraded: {}", e.what());
    } catch (...) {
        logger::error("UBESlider: unknown exception during plugin load, running degraded");
    }
    return true;
}

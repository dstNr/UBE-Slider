#include "ArmorSelect.h"
#include "AutoConvert.h"
#include "BodySwap.h"
#include "RaceEvents.h"
#include "Records.h"
#include "State.h"
#include "TintSwap.h"

namespace {
    void InitLogger() {
        auto path = SKSE::log::log_directory();
        if (!path) return;
        *path /= "UBEComp.log";
        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
        auto log = std::make_shared<spdlog::logger>("global", std::move(sink));
        log->set_level(spdlog::level::info);
        log->flush_on(spdlog::level::info);
        spdlog::set_default_logger(std::move(log));
        spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
    }

    void OnMessage(SKSE::MessagingInterface::Message* m) {
        if (m->type == SKSE::MessagingInterface::kDataLoaded) {
            logger::info("data loaded");
            try {
                if (UBEComp::Records::Init()) {
                    logger::info("Records: UBEComp enabled");
                    UBEComp::AutoConvert::Install();  // callback set before the armor hooks go live
                    const bool hooks = UBEComp::ArmorSelect::Install();
                    logger::info("ArmorSelect: {}", hooks ? "installed" : "not installed");
                    UBEComp::TintSwap::Install();
                    UBEComp::RaceEvents::Install();
                }
            } catch (const std::exception& e) {
                logger::error("Records: exception during init: {}", e.what());
            } catch (...) {
                logger::error("Records: unknown exception during init");
            }
        } else if (m->type == SKSE::MessagingInterface::kPostLoadGame ||
                   m->type == SKSE::MessagingInterface::kNewGame) {
            // TintSwap functions catch their own exceptions.
            if (m->type == SKSE::MessagingInterface::kNewGame) UBEComp::TintSwap::RestoreMenuSwap();
            try {
                UBEComp::BodySwap::ReapplySkin();
            } catch (const std::exception& e) {
                logger::error("BodySwap: exception in ReapplySkin: {}", e.what());
            } catch (...) {
                logger::error("BodySwap: unknown exception in ReapplySkin");
            }
            if (m->type == SKSE::MessagingInterface::kPostLoadGame && UBEComp::State::IsUBE()) {
                UBEComp::TintSwap::RemapAfterLoad();
                UBEComp::TintSwap::RegenerateFace();
            }
        } else if (m->type == SKSE::MessagingInterface::kPreLoadGame) {
            UBEComp::TintSwap::RestoreMenuSwap();
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    SKSE::Init(a_skse);
    InitLogger();
    logger::info("UBEComp loaded, runtime {}", a_skse->RuntimeVersion().string());
    SKSE::AllocTrampoline(1 << 8);  // 14 bytes per hooked call site (Tasks 6 and 7), with reserve
    UBEComp::State::LoadSettings();
    UBEComp::State::Install();
    UBEComp::BodySwap::RegisterPapyrus();
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}

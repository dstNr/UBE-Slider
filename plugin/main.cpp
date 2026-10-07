#include "Records.h"
#include "State.h"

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
                if (UBEComp::Records::Init()) logger::info("Records: UBEComp enabled");
            } catch (const std::exception& e) {
                logger::error("Records: exception during init: {}", e.what());
            } catch (...) {
                logger::error("Records: unknown exception during init");
            }
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse) {
    SKSE::Init(a_skse);
    InitLogger();
    logger::info("UBEComp loaded, runtime {}", a_skse->RuntimeVersion().string());
    UBEComp::State::LoadSettings();
    UBEComp::State::Install();
    SKSE::GetMessagingInterface()->RegisterListener(OnMessage);
    return true;
}

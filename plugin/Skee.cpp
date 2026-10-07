#include "Skee.h"

namespace UBEComp::Skee {

    namespace {
        // Engine notes §11.2: VisitMorphValues and ClearBodyMorphKeys exist from this interface version on.
        constexpr std::uint32_t kMinVersion = 4;
        IBodyMorphInterface* g_bodyMorphs = nullptr;
    }

    void Exchange() {
        try {
            InterfaceExchangeMessage msg;
            SKSE::GetMessagingInterface()->Dispatch(InterfaceExchangeMessage::kExchangeInterface, &msg, sizeof(msg), "skee");
            if (!msg.interfaceMap) {
                logger::warn("Skee: no interface map (RaceMenu missing?)");
                return;
            }
            auto* morphs = static_cast<IBodyMorphInterface*>(msg.interfaceMap->QueryInterface("BodyMorph"));
            if (!morphs) {
                logger::warn("Skee: no body morph interface");
                return;
            }
            const auto version = morphs->GetVersion();
            if (version < kMinVersion) {
                logger::warn("Skee: body morph interface version {} too old, need {}", version, kMinVersion);
                return;
            }
            g_bodyMorphs = morphs;
            logger::info("Skee: body morph interface version {}", version);
        } catch (...) {
            logger::error("Skee: exception during interface exchange");
        }
    }

    IBodyMorphInterface* BodyMorphs() { return g_bodyMorphs; }
}

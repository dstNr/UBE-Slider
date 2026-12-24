#include "Skee.h"

namespace UBEComp::Skee {

    namespace {
        // Engine notes §11.2: VisitMorphValues and ClearBodyMorphKeys exist from this interface version on.
        constexpr std::uint32_t kMinBodyMorph = 4;
        constexpr std::uint32_t kMinOverlay = 2;  // version 1 had no wrapper interface
        IBodyMorphInterface* g_bodyMorphs = nullptr;
        IOverlayInterface* g_overlays = nullptr;
        IOverrideInterface* g_overrides = nullptr;
        IActorUpdateManager* g_actorUpdates = nullptr;

        template <class T>
        T* Query(IInterfaceMap* map, const char* name, std::uint32_t minVersion) {
            auto* found = map->QueryInterface(name);
            if (!found) {
                logger::warn("Skee: no {} interface", name);
                return nullptr;
            }
            const auto version = found->GetVersion();
            if (version < minVersion) {
                logger::warn("Skee: {} interface version {} too old, need {}", name, version, minVersion);
                return nullptr;
            }
            logger::info("Skee: {} interface version {}", name, version);
            return static_cast<T*>(found);
        }
    }

    void Exchange() {
        try {
            InterfaceExchangeMessage msg;
            SKSE::GetMessagingInterface()->Dispatch(InterfaceExchangeMessage::kExchangeInterface, &msg, sizeof(msg), "skee");
            if (!msg.interfaceMap) {
                logger::warn("Skee: no interface map (RaceMenu missing?)");
                return;
            }
            g_bodyMorphs = Query<IBodyMorphInterface>(msg.interfaceMap, "BodyMorph", kMinBodyMorph);
            g_overlays = Query<IOverlayInterface>(msg.interfaceMap, "Overlay", kMinOverlay);
            g_overrides = Query<IOverrideInterface>(msg.interfaceMap, "Override", kMinOverlay);
            g_actorUpdates = Query<IActorUpdateManager>(msg.interfaceMap, "ActorUpdateManager", 1);
        } catch (...) {
            logger::error("Skee: exception during interface exchange");
        }
    }

    IBodyMorphInterface* BodyMorphs() { return g_bodyMorphs; }
    IOverlayInterface* Overlays() { return g_overlays; }
    IOverrideInterface* Overrides() { return g_overrides; }
    IActorUpdateManager* ActorUpdates() { return g_actorUpdates; }
}

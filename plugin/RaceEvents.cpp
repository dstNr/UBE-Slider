#include "RaceEvents.h"

#include "BodySwap.h"
#include "Records.h"
#include "State.h"

namespace UBEComp::RaceEvents {

    namespace {
        class Sink final : public RE::BSTEventSink<RE::TESSwitchRaceCompleteEvent> {
        public:
            RE::BSEventNotifyControl ProcessEvent(const RE::TESSwitchRaceCompleteEvent* e,
                                                  RE::BSTEventSource<RE::TESSwitchRaceCompleteEvent>*) override {
                try {
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    if (!e || !player || e->subject.get() != player || !State::IsUBE())
                        return RE::BSEventNotifyControl::kContinue;
                    auto* npc = player->GetActorBase();
                    auto* race = player->GetRace();
                    auto* ui = RE::UI::GetSingleton();
                    const bool menuOpen = ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
                    if (npc && Records::UbeFor(race)) {
                        // e.g. Nord -> Nord vampire: UBE again; the face stays (user decision, final review F1)
                        BodySwap::ReapplyForRace();
                    } else if (menuOpen) {
                        // chose an unsupported race in RaceMenu: switch off for good
                        BodySwap::Apply(false);
                    } else if (npc) {
                        // werewolf / vampire lord: keep the flag, give the beast its own skin
                        npc->skin = nullptr;
                        logger::info("RaceEvents: beast form {}, UBE skin suspended",
                                     race ? race->GetFormEditorID() : "?");
                    }
                } catch (const std::exception& ex) {
                    logger::error("RaceEvents: {}", ex.what());
                } catch (...) {
                    logger::error("RaceEvents: unknown exception");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }  // namespace

    void Install() {
        static Sink sink;
        RE::ScriptEventSourceHolder::GetSingleton()->AddEventSink<RE::TESSwitchRaceCompleteEvent>(&sink);
        logger::info("RaceEvents: installed");
    }
}

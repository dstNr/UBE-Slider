#include "Preload.h"

#include "ArmorSelect.h"
#include "GameFiles.h"
#include "Logic.h"
#include "Records.h"
#include "Skee.h"
#include "State.h"

#include <ubeconv.h>

#include <Windows.h>

#include <atomic>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <future>
#include <mutex>
#include <set>
#include <thread>
#include <unordered_map>

namespace UBEComp::Preload {

    namespace {
        using Clock = std::chrono::steady_clock;
        constexpr auto kQuiet = std::chrono::seconds(5);         // since the last load, save, cell change or menu
        constexpr auto kPause = std::chrono::milliseconds(500);  // between two files
        constexpr auto kRetry = std::chrono::seconds(1);

        // RaceMenu 0.4.20 for 1.6.1170, the only build whose code was read (engine notes §11.6): its cache takes a lock
        // around lookup, reading and use, so another thread may fill it. Any other build, or a hook on it: off.
        constexpr std::uint32_t kTimeStamp = 0x69E40A71, kImageSize = 0x274000;
        constexpr std::size_t kApplyMorphs = 0x1CFA0;     // MorphCache::ApplyMorphs
        constexpr std::size_t kApplyVertexDiff = 0x14970;  // BodyMorphInterface::ApplyVertexDiff, calls it for this + kCache
        constexpr std::size_t kVertexDiffSlot = 12;
        constexpr std::size_t kCache = 0x58, kLimit = kCache + 0x48, kUsed = kCache + 0x50;
        constexpr std::uint8_t kCode[]{0x48, 0x89, 0x5C, 0x24, 0x10, 0x48, 0x89, 0x6C, 0x24, 0x18, 0x56, 0x57, 0x41,
                                       0x56, 0x48, 0x81, 0xEC, 0x90, 0x00, 0x00, 0x00, 0x41, 0x0F, 0xB6, 0xF1};

        std::mutex g_lock;
        std::condition_variable g_cv;
        std::deque<RE::FormID> g_pieces;

        std::atomic<bool> g_busy = false;  // set by the main thread's go for one mesh, cleared once that is read

        std::atomic<Clock::time_point> g_unrest{};
        RE::TESObjectCELL* g_cell = nullptr;  // main thread only

        std::size_t Field(std::size_t offset) {
            return *reinterpret_cast<const volatile std::size_t*>(reinterpret_cast<std::uintptr_t>(Skee::BodyMorphs()) + offset);
        }

        const char* WhyNot() {
            auto* morphs = Skee::BodyMorphs();
            const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(L"skee64.dll"));
            if (!morphs || !base) return "no RaceMenu";
            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
            if (nt->FileHeader.TimeDateStamp != kTimeStamp || nt->OptionalHeader.SizeOfImage != kImageSize)
                return "another RaceMenu than 0.4.20 for 1.6.1170";
            if (std::memcmp(reinterpret_cast<const void*>(base + kApplyMorphs), kCode, sizeof kCode) != 0 ||
                (*reinterpret_cast<const std::uintptr_t* const*>(morphs))[kVertexDiffSlot] != base + kApplyVertexDiff)
                return "RaceMenu's code is changed by another plugin";
            return nullptr;
        }

        // Main thread. A paused game counts as unrest too: whoever quits does it from a menu, where nothing new starts.
        bool Calm() {
            auto* ui = RE::UI::GetSingleton();
            auto* main = RE::Main::GetSingleton();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!ui || !main || !player) return false;
            const auto now = Clock::now();
            auto* cell = player->GetParentCell();
            if (std::exchange(g_cell, cell) != cell || !cell || !player->Get3D(false) || main->GetRuntimeData().quitGame ||
                ui->GameIsPaused() || ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) || ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME))
                g_unrest = now;
            return now - g_unrest.load() >= kQuiet;
        }

        // Runs `fn` on the main thread and waits. When the game quits no task runs any more: the worker stays here.
        template <class F>
        auto OnMain(F fn) {
            auto result = std::make_shared<std::promise<decltype(fn())>>();
            auto future = result->get_future();
            SKSE::GetTaskInterface()->AddTask([result, fn = std::move(fn)] {
                try {
                    result->set_value(fn());
                } catch (...) {
                    result->set_exception(std::current_exception());
                }
            });
            return future.get();
        }

        // Returns with g_busy set: from here to its end Hold waits.
        void WaitForGo() {
            while (!OnMain([] { return Calm() && (g_busy = true); })) std::this_thread::sleep_for(kRetry);
        }

        // The meshes the player would wear of this armor, in both views. Main thread.
        std::set<std::string> MeshesOf(RE::FormID id) {
            std::set<std::string> out;
            auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(id);
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            auto* race = player ? player->GetRace() : nullptr;
            if (!armor || !npc || !race) return out;
            const bool ube = State::IsUBE();
            auto* ubeRace = ube ? Records::UbeFor(race) : nullptr;
            const auto fits = [&](const RE::TESObjectARMA* aa) {
                return aa && (aa->IsValidRace(race) || (ubeRace && aa->IsValidRace(ubeRace)));
            };
            // Worn in the other form only, with a race of its own: then every addon.
            const bool any = std::ranges::any_of(armor->armorAddons, fits);
            for (auto* aa : armor->armorAddons) {
                if (!aa || (any && !fits(aa))) continue;
                for (const auto* model : {&aa->bipedModels[npc->GetSex()], &aa->bipedModel1stPersons[npc->GetSex()]}) {
                    auto mesh = Logic::NormalizeMeshPath(model->GetModel() ? model->GetModel() : "");
                    if (mesh.empty()) continue;
                    out.insert(ubeRace && !Records::IsUbeAddon(aa) ? ArmorSelect::UbeMesh(mesh) : mesh);
                }
            }
            return out;
        }

        // The morph file a mesh names, empty without one. Worker only.
        const std::string& TriOf(const std::string& mesh) {
            static std::unordered_map<std::string, std::string> known;
            const auto [it, added] = known.try_emplace(mesh);
            if (added) {
                nifly::NifFile nif;
                std::string error;
                if (GameFiles::LoadNif(mesh, nif, error)) it->second = ubeconv::BodyTri(nif);  // as it stands: SKEE's key
                else logger::warn("Preload: {}: {}", mesh, error);
            }
            return it->second;
        }

        // Has SKEE cache `tri`: a node that names it but holds no shape, so nothing gets morphed. False: left out.
        bool Read(const std::string& tri) {
            const auto size = [&]() -> std::size_t {
                RE::BSResourceNiBinaryStream stream("meshes\\" + tri);
                return stream.good() && stream.stream ? stream.stream->totalSize : 0;
            }();
            if (!size) return false;
            const auto limit = Field(kLimit);
            if (const auto used = Field(kUsed); !Logic::PreloadFits(used, limit, size)) {
                static std::set<std::string> told;
                if (told.insert(tri).second)
                    logger::info("Preload: {} ({} MB): no room to read it ahead if it is not cached yet, RaceMenu's cache {} of {} MB", tri,
                                 size >> 20, used >> 20, limit >> 20);
                return false;
            }
            auto* extra = RE::NiExtraData::Create<RE::NiStringExtraData>();
            const RE::NiPointer<RE::NiExtraData> held(extra);
            extra->SetName("BODYTRI");
            const RE::NiPointer<RE::NiNode> node(RE::NiNode::Create(0));
            node->AddExtraData(extra);
            std::string value = tri;
            extra->value = value.data();
            const struct Unset {  // the text is ours, the engine must not free it
                RE::NiStringExtraData* extra;
                ~Unset() { extra->value = nullptr; }
            } unset{extra};

            const auto before = Field(kUsed);
            const auto start = Clock::now();
            Skee::BodyMorphs()->ApplyVertexDiff(RE::PlayerCharacter::GetSingleton(), node.get(), true);
            const auto used = Field(kUsed);
            if (used == before) return false;  // still cached
            logger::info("Preload: {} read ahead in {} ms ({} MB, RaceMenu's cache {} of {} MB)", tri,
                         std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count(), size >> 20, used >> 20,
                         limit >> 20);
            return true;
        }

        // Detached and never stopped, as AutoConvert's. Normal priority: the main thread may wait for a file being read.
        void Run() {
            for (;;) {
                try {
                    RE::FormID id = 0;
                    {
                        std::unique_lock lock(g_lock);
                        g_cv.wait(lock, [] { return !g_pieces.empty(); });
                        id = g_pieces.front();
                        g_pieces.pop_front();
                    }
                    std::set<std::string> done;
                    for (const auto& mesh : OnMain([id] {
                             g_unrest = Clock::now();  // nobody watched the cell while nothing was asked for
                             return MeshesOf(id);
                         })) {
                        bool read = false;
                        {
                            WaitForGo();
                            const struct Done {
                                ~Done() { g_busy = false; }
                            } whenDone;
                            const auto& tri = TriOf(mesh);
                            read = !tri.empty() && done.insert(tri).second && Read(tri);
                        }
                        if (read) std::this_thread::sleep_for(kPause);
                    }
                } catch (const std::exception& e) {
                    logger::error("Preload: {}", e.what());
                } catch (...) {
                    logger::error("Preload: unknown exception");
                }
            }
        }

        // From the sender's thread: only notes the piece.
        struct Sink final : RE::BSTEventSink<SKSE::ModCallbackEvent> {
            RE::BSEventNotifyControl ProcessEvent(const SKSE::ModCallbackEvent* e, RE::BSTEventSource<SKSE::ModCallbackEvent>*) override {
                try {
                    if (e && e->sender && e->sender->Is(RE::FormType::Armor) && e->eventName == "UBESlider_Preload"sv) {
                        const auto id = e->sender->GetFormID();
                        std::lock_guard lock(g_lock);
                        if (std::ranges::find(g_pieces, id) == g_pieces.end()) g_pieces.push_back(id);
                        g_cv.notify_one();
                    }
                } catch (...) {
                    // bad_alloc at most: the piece is read when it is put on
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }  // namespace

    void Install() {
        if (!State::GetSettings().preload) {
            logger::info("Preload: off (bEnabled=0)");
            return;
        }
        if (const char* why = WhyNot()) {
            logger::info("Preload: off ({})", why);
            return;
        }
        static Sink sink;
        std::thread(Run).detach();
        SKSE::GetModCallbackEventSource()->AddEventSink(&sink);
        logger::info("Preload: ready, RaceMenu's cache holds {} MB", Field(kLimit) >> 20);
    }

    void Hold() {
        const auto now = Clock::now();
        g_unrest = now;
        for (const auto end = now + std::chrono::seconds(1); g_busy && Clock::now() < end;)
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
}

#include "Paints.h"

#include "BodySwap.h"
#include "Logic.h"
#include "Records.h"
#include "Skee.h"
#include "State.h"
#include "TintSwap.h"

#include <atomic>
#include <chrono>
#include <format>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace UBEComp::Paints {

    namespace {
        using Clock = std::chrono::steady_clock;
        using Overlay = Skee::IOverlayInterface;
        using Override = Skee::IOverrideInterface;

        struct Text final : Override::GetVariant {
            std::string value;
            void Int(std::int32_t) override {}
            void Float(float) override {}
            void String(const char* text) override { value = text ? text : ""; }  // only valid during the call
            void Bool(bool) override {}
            void TextureSet(const RE::BGSTextureSet*) override {}
        };
        struct Path final : Override::SetVariant {
            explicit Path(const std::string& text) : value(text) {}
            const std::string& value;
            Type GetType() override { return Type::String; }
            const char* String() override { return value.c_str(); }
        };

        struct Node {
            std::string name;
            Logic::PaintArea area;
        };
        std::vector<Node> g_nodes;  // filled once by Install

        // Main thread from here on.
        std::unordered_map<std::string, bool> g_exists;
        std::unordered_set<std::string> g_missing;  // original paths already logged as not converted
        int g_lines = 0;
        constexpr int kMaxLines = 500;  // someone writing the originals back all the time must not flood the log

        Clock::time_point g_statsSince{};
        std::uint64_t g_ticks = 0;
        std::chrono::microseconds g_sum{}, g_longest{};

        std::atomic_bool g_queued = false;

        void Overlays(RE::PlayerCharacter* player, bool ube) {
            auto* overrides = Skee::Overrides();
            for (const bool firstPerson : {false, true}) {
                for (const auto& [node, area] : g_nodes) {
                    Text live;
                    if (!overrides->GetNodeProperty(player, firstPerson, node.c_str(), Override::kShaderTexture, 0, live)) continue;
                    const auto want = Logic::PaintRedirect(live.value, area, ube, Exists);
                    if (!want) {
                        if (ube && !live.value.empty()) {
                            const auto original = Logic::PaintOriginal(live.value);
                            if (original == Logic::NormalizeTexturePath(live.value) && !original.ends_with("\\overlays\\default.dds") &&
                                g_missing.insert(original).second && g_lines++ < kMaxLines)
                                logger::info("Paints: no converted file for {} {}", node, original);
                        }
                        continue;
                    }
                    const auto start = Clock::now();
                    Path path(*want);
                    overrides->SetNodeProperty(player, firstPerson, node.c_str(), Override::kShaderTexture, 0, path, true);
                    if (g_lines++ >= kMaxLines) continue;
                    logger::info("Paints: {} ({} person) {} -> {} ({:.1f} ms)", node, firstPerson ? "first" : "third", live.value, *want,
                                 std::chrono::duration<double, std::milli>(Clock::now() - start).count());
                    // Not in RaceMenu: skee hands out the stored value without its lock, and picking a paint replaces it.
                    if (auto* ui = RE::UI::GetSingleton(); !ui || ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) continue;
                    Text stored;
                    if (!overrides->GetNodeOverride(player, true, node.c_str(), Override::kShaderTexture, 0, stored)) continue;
                    if (Logic::PaintOriginal(stored.value) != Logic::NormalizeTexturePath(stored.value)) {
                        logger::warn("Paints: {} stored path is a converted one: {}", node, stored.value);
                    } else {
                        logger::info("Paints: {} stored path stays {}", node, stored.value);
                    }
                }
            }
        }

        void Tick() {
            g_queued = false;
            try {
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || !player->Is3DLoaded()) return;
                const auto start = Clock::now();
                const bool mapped = Records::UbeFor(player->GetRace()) != nullptr;
                const bool ube = State::GetSettings().paints && mapped && BodySwap::UbeHead();
                if (Skee::Overrides() && !g_nodes.empty()) Overlays(player, ube);
                // Not in a beast form: it has no face to rebuild.
                if (const auto layers = mapped ? TintSwap::RedirectPaints(ube, Exists) : 0) {
                    logger::info("Paints: {} makeup layers changed, face rebuilt", layers);
                    TintSwap::RegenerateFace();
                }
                const auto now = Clock::now();
                const auto took = std::chrono::duration_cast<std::chrono::microseconds>(now - start);
                if (g_ticks++ == 0) g_statsSince = start;
                g_sum += took;
                g_longest = std::max(g_longest, took);
                if (State::GetSettings().paints && now - g_statsSince >= std::chrono::seconds(60)) {
                    logger::info("Paints: {} checks, mean {} us, longest {} us", g_ticks, g_sum.count() / static_cast<std::int64_t>(g_ticks),
                                 g_longest.count());
                    g_ticks = 0;
                    g_sum = g_longest = {};
                }
            } catch (const std::exception& e) {
                if (g_lines++ < kMaxLines) logger::error("Paints: exception in the check: {}", e.what());
            } catch (...) {
                if (g_lines++ < kMaxLines) logger::error("Paints: unknown exception in the check");
            }
        }
    }  // namespace

    bool Exists(const std::string& path) {
        const auto [it, fresh] = g_exists.try_emplace(path, false);
        if (fresh) it->second = RE::BSResourceNiBinaryStream("textures\\" + path).good();
        return it->second;
    }

    void Install() {
        const bool on = State::GetSettings().paints;
        if (!on) {
            // Off heals too: a RaceMenu preset saved while it was on may still name converted makeup.
            logger::info("Paints: off (bEnabled=0), makeup layers left on converted paints get their originals");
        } else if (auto* overlays = Skee::Overlays(); overlays && Skee::Overrides()) {
            using Location = Overlay::OverlayLocation;
            for (const auto& [location, name, area] : {std::tuple{Location::Body, "Body", Logic::PaintArea::kBody},
                                                       std::tuple{Location::Feet, "Feet", Logic::PaintArea::kBody},
                                                       std::tuple{Location::Hand, "Hands", Logic::PaintArea::kHands},
                                                       std::tuple{Location::Face, "Face", Logic::PaintArea::kFace}}) {
                const auto count = overlays->GetOverlayCount(Overlay::OverlayType::Normal, location);
                if (count > 127) {  // RaceMenu's own limit is 127 per area
                    logger::error("Paints: implausible number of {} overlays ({}), overlays off", name, count);
                    g_nodes.clear();
                    break;
                }
                for (std::uint32_t i = 0; i < count; ++i) g_nodes.push_back({std::format("{} [Ovl{}]", name, i), area});
            }
        } else {
            logger::warn("Paints: RaceMenu's overlay interfaces unavailable, only makeup layers are swapped");
        }
        std::thread([interval = std::chrono::milliseconds(on ? 250 : 2000)] {
            for (;;) {
                std::this_thread::sleep_for(interval);
                if (!g_queued.exchange(true)) SKSE::GetTaskInterface()->AddTask(Tick);
            }
        }).detach();
        if (on) logger::info("Paints: TEST BUILD, {} overlay slots checked four times a second", g_nodes.size());
    }
}

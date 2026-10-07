#include "Figure.h"

#include "Records.h"
#include "Skee.h"
#include "State.h"
#include "ubeconv.h"

#include <atomic>
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <map>
#include <thread>
#include <unordered_set>

namespace UBEComp::Figure {

    namespace {
        namespace fs = std::filesystem;
        using Clock = std::chrono::steady_clock;
        constexpr const char* kKey = "UBEComp";

        std::atomic<const ubeconv::FigureTable*> g_table = nullptr;  // set once by the worker, never freed
        std::atomic<bool> g_off = false;                             // feature off or failed: Refresh clears stale morphs

        // Main thread only.
        std::map<std::string, float> g_last;   // 3BA input of the last conversion
        bool g_applied = false;                // the morphs under kKey match g_last
        bool g_logNext = true;                 // log the next conversion (after a toggle or load)
        Clock::time_point g_lastApply{};
        std::unordered_set<std::string> g_unknown;

        struct Collect : Skee::IBodyMorphInterface::MorphValueVisitor {
            std::map<std::string, float> values;
            void Visit(RE::TESObjectREFR*, const char* name, const char* key, float value) override {
                if (!name || !key || std::string_view(key) == kKey) return;
                values[name] += value;
            }
        };

        void Check();

        void Build() {
            try {
                const auto start = Clock::now();
                const std::vector<fs::path> roots{fs::current_path() / "Data" / "CalienteTools" / "BodySlide"};
                const auto assets = ubeconv::LoadAssets(roots);
                const auto src = ubeconv::LoadSliderBody(roots, ubeconv::k3BAOsp, ubeconv::k3BASet, ubeconv::k3BAShape);
                const auto& s = State::GetSettings();
                ubeconv::FigureOptions o;
                o.regularization = s.figureRegularization;
                o.lo = s.figureMin;
                o.hi = s.figureMax;
                auto table = ubeconv::BuildFigureTable(assets->torso, src, assets->ref, assets->ref.sliders.at(assets->refSlider),
                                                       assets->refSign, o);
                table.transferred.clear();
                const auto seconds = std::chrono::duration<double>(Clock::now() - start).count();
                logger::info("Figure: conversion table ready, {} 3BA sliders -> {} UBE sliders, {:.1f} s", table.src.size(),
                             table.ube.size(), seconds);
                g_table = new ubeconv::FigureTable(std::move(table));
                Refresh();
                for (;;) {  // the one-second check, on this worker
                    std::this_thread::sleep_for(std::chrono::seconds(1));
                    SKSE::GetTaskInterface()->AddTask(Check);
                }
            } catch (const std::exception& e) {
                logger::error("Figure: conversion table not built ({}), figure conversion off", e.what());
                g_off = true;
                Refresh();
            } catch (...) {
                logger::error("Figure: conversion table not built, figure conversion off");
                g_off = true;
                Refresh();
            }
        }

        void Check() {
            try {
                const auto* table = g_table.load();
                auto* morphs = Skee::BodyMorphs();
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!table || !morphs || !player || !State::IsUBE() || !Records::UbeFor(player->GetRace())) return;
                Collect c;
                morphs->VisitMorphValues(player, c);
                std::map<std::string, float> input;
                for (const auto& [name, value] : c.values) {
                    if (std::ranges::binary_search(table->src, name)) {
                        input[name] = value;
                    } else if (!std::ranges::binary_search(table->ube, name) && g_unknown.insert(name).second) {
                        logger::info("Figure: morph {} cannot be converted, ignored", name);
                    }
                }
                if (g_applied && input == g_last) return;
                const auto now = Clock::now();
                if (g_applied && now - g_lastApply < std::chrono::seconds(1)) return;  // the next tick catches up
                const auto out = ubeconv::ConvertFigure(*table, input);
                morphs->ClearBodyMorphKeys(player, kKey);
                for (const auto& [name, value] : out) morphs->SetMorph(player, name.c_str(), kKey, value);
                morphs->ApplyBodyMorphs(player, true);
                if (g_logNext) logger::info("Figure: {} 3BA morphs -> {} UBE morphs", input.size(), out.size());
                g_logNext = false;
                g_last = std::move(input);
                g_applied = true;
                g_lastApply = now;
            } catch (...) {
                logger::error("Figure: exception during conversion, morphs left as they were");
            }
        }

        void DoClear() {
            try {
                auto* morphs = Skee::BodyMorphs();
                auto* player = RE::PlayerCharacter::GetSingleton();
                g_applied = false;
                g_last.clear();
                if (!morphs || !player || !morphs->HasBodyMorphKey(player, kKey)) return;
                morphs->ClearBodyMorphKeys(player, kKey);
                morphs->ApplyBodyMorphs(player, true);
                logger::info("Figure: UBE morphs removed");
            } catch (...) {
                logger::error("Figure: exception while removing morphs");
            }
        }
    }  // namespace

    void Install() {
        if (!State::GetSettings().figure) {
            logger::info("Figure: off (bEnabled=0)");
            g_off = true;
            return;
        }
        if (!Skee::BodyMorphs()) {
            logger::info("Figure: SKEE body morph interface unavailable, figure conversion off");
            g_off = true;
            return;
        }
        std::thread(Build).detach();
        logger::info("Figure: started");
    }

    void Refresh() {
        if (g_off) {
            SKSE::GetTaskInterface()->AddTask(DoClear);
            return;
        }
        SKSE::GetTaskInterface()->AddTask([] {
            g_applied = false;
            g_logNext = true;
            Check();
        });
    }

    void Clear() { SKSE::GetTaskInterface()->AddTask(DoClear); }
}

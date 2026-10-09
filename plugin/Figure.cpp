#include "Figure.h"

#include "Records.h"
#include "Seh.h"
#include "Skee.h"
#include "State.h"
#include "ubeconv.h"

#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <map>
#include <memory>
#include <thread>
#include <unordered_set>
#include <vector>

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
        bool g_native = false;                 // the last check found a preset made for UBE
        Clock::time_point g_lastApply{};
        std::unordered_set<std::string> g_unknown;

        // Names only, copied out: skee does not lock while visiting (engine notes §11.3).
        struct Names : Skee::IBodyMorphInterface::MorphValueVisitor {
            std::vector<std::string> names;
            void Visit(RE::TESObjectREFR*, const char* name, const char* key, float) override {
                if (name && key && std::string_view(key) != kKey) names.emplace_back(name);
            }
        };

        // The player if the conversion applies to it now, else nullptr.
        RE::PlayerCharacter* Target(const ubeconv::FigureTable* table, Skee::IBodyMorphInterface* morphs) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return table && morphs && player && State::IsUBE() && Records::UbeFor(player->GetRace()) ? player : nullptr;
        }

        // Equal up to float noise: "sum minus our own value" is not bit-exact once our value changed.
        bool Same(const std::map<std::string, float>& a, const std::map<std::string, float>& b) {
            return std::ranges::equal(a, b, [](const auto& x, const auto& y) {
                return x.first == y.first && std::abs(x.second - y.second) <= 1e-5f;
            });
        }

        void Check();

        void Build() {
            const auto start = Clock::now();
            const auto& s = State::GetSettings();
            std::unique_ptr<ubeconv::FigureTable> table;
            std::string error;
            // nifly on user-installed files: a crash in there must not take the game down (as in AutoConvert).
            const bool built = Guarded(
                [&] {
                    const std::vector<fs::path> roots{fs::current_path() / "Data" / "CalienteTools" / "BodySlide"};
                    const auto assets = ubeconv::LoadAssets(roots);
                    const auto src = ubeconv::LoadSliderBody(roots, ubeconv::k3BAOsp, ubeconv::k3BASet, ubeconv::k3BAShape);
                    ubeconv::FigureOptions o;
                    o.regularization = s.figureRegularization;
                    o.lo = s.figureMin;
                    o.hi = s.figureMax;
                    table = std::make_unique<ubeconv::FigureTable>(ubeconv::BuildFigureTable(
                        assets->torso, src, assets->ref, assets->ref.sliders.at(assets->refSlider), assets->refSign, o));
                    table->transferred.clear();
                },
                error);
            if (!built) {
                logger::error("Figure: conversion table not built ({}), figure conversion off", error);
                g_off = true;
                Refresh();
                return;
            }
            const auto seconds = std::chrono::duration<double>(Clock::now() - start).count();
            logger::info("Figure: conversion table ready, {} 3BA sliders -> {} UBE sliders, {:.1f} s", table->src.size(),
                         table->ube.size(), seconds);
            g_table = table.release();
            Refresh();
            for (;;) {  // the one-second check, on this worker
                std::this_thread::sleep_for(std::chrono::seconds(1));
                SKSE::GetTaskInterface()->AddTask(Check);
            }
        }

        // From Refresh only, not every second: keeps the unlocked visit off the hot path (engine notes §11.3).
        void LogUnknown() {
            try {
                const auto* table = g_table.load();
                auto* morphs = Skee::BodyMorphs();
                auto* player = Target(table, morphs);
                if (!player) return;
                Names v;
                morphs->VisitMorphValues(player, v);
                for (const auto& name : v.names) {
                    if (!std::ranges::binary_search(table->src, name) && !std::ranges::binary_search(table->ube, name) &&
                        g_unknown.insert(name).second) {
                        logger::info("Figure: morph {} cannot be converted, ignored", name);
                    }
                }
            } catch (...) {
                logger::error("Figure: exception while listing morphs");
            }
        }

        void Check() {
            try {
                const auto* table = g_table.load();
                auto* morphs = Skee::BodyMorphs();
                auto* player = Target(table, morphs);
                if (!player) return;
                // Locked reads only (engine notes §11.3): per 3BA name the sum over all keys, minus our own key where
                // the name is a UBE slider too. Assumes skee's sum mode (iBodyMorphMode=0, §11.1).
                std::map<std::string, float> input;
                for (const auto& name : table->src) {
                    float value = morphs->GetBodyMorphs(player, name.c_str());
                    if (std::ranges::binary_search(table->ube, name)) value -= morphs->GetMorph(player, name.c_str(), kKey);
                    if (std::abs(value) > 1e-6f) input[name] = value;
                }
                // A preset made for UBE already fits the UBE body: nothing to convert, our morphs go.
                auto all = input;
                for (const auto& name : table->ube) {
                    if (std::ranges::binary_search(table->src, name)) continue;
                    const float value = morphs->GetBodyMorphs(player, name.c_str()) - morphs->GetMorph(player, name.c_str(), kKey);
                    if (std::abs(value) > 1e-6f) all[name] = value;
                }
                const bool native = ubeconv::UbeNative(*table, all);
                if (native != g_native || (native && g_logNext)) {
                    if (native) logger::info("Figure: the body morphs come from a preset made for UBE, not converted");
                    else logger::info("Figure: the body morphs come from a 3BA/CBBE preset again, converted");
                }
                g_native = native;
                if (native) input.clear();
                if (g_applied && Same(input, g_last)) return;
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
                g_applied = false;  // retry on the next tick
                logger::error("Figure: exception during conversion, conversion aborted, retried on the next check");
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
            LogUnknown();
            Check();
        });
    }

    void Clear() { SKSE::GetTaskInterface()->AddTask(DoClear); }
}

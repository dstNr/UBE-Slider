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
#include <format>
#include <set>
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
        constexpr const char* kClotheKey = "OClothe";  // OBody's clothed refit (ORefit), 3BA sliders

        std::atomic<const ubeconv::FigureTable*> g_table = nullptr;  // set once by the worker, never freed
        std::atomic<bool> g_off = false;                             // feature off or failed: Refresh clears stale morphs

        // Main thread only.
        std::map<std::string, float> g_last;   // 3BA input of the last conversion
        std::map<std::string, float> g_seen;   // 3BA input of the last check
        bool g_applied = false;                // the morphs under kKey match g_last
        std::size_t g_lastCount = 0;           // UBE morphs set by the last conversion
        bool g_logNext = true;                 // log the next conversion (after a toggle or load)
        bool g_native = false;                 // the last check found a preset made for UBE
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
                        assets->ube, src, assets->ref, assets->ref.sliders.at(assets->refSlider), assets->refSign, o));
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
            for (;;) {  // the check, on this worker
                std::this_thread::sleep_for(std::chrono::milliseconds(250));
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

        // DIAG (STATUS.md item 6): what SKEE sees, the worn biped objects (BipedAnim::objects[].partClone), with a
        // linear extra data search like SKEE's NifUtils::GetExtraData (the engine's lookup is a binary search and can
        // miss), and per shape whether SKEE morphed it (it adds "SHAPEDATA" on the first morph). Logged when it changes.
        std::string g_diagMorph;
        const char* DiagExtra(RE::NiObjectNET* o, std::string_view name, bool string) {
            for (std::uint16_t i = 0; i < o->extraDataSize; ++i) {
                auto* e = o->extra[i];
                if (!e || e->GetName() != name) continue;
                if (!string) return "";
                auto* s = netimmerse_cast<RE::NiStringExtraData*>(e);
                return s && s->value ? s->value : "";
            }
            return nullptr;
        }
        void DiagMorphs() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return;
            const auto& biped = player->GetBiped(false);
            if (!biped) return;
            std::string line;
            std::set<RE::NiAVObject*> seen;
            for (auto& o : biped->objects) {
                auto* obj = o.partClone.get();
                if (!obj || !seen.insert(obj).second) continue;
                line += std::format(" | {:08X}/{:08X} '{}' [{} x{} p{}]", o.item ? o.item->GetFormID() : 0, o.addon ? o.addon->GetFormID() : 0,
                                    obj->name.c_str(), obj->AsNode() ? "node" : "geo", obj->extraDataSize, obj->parent ? "+" : "-");
                RE::BSVisit::TraverseScenegraphObjects(obj, [&](RE::NiAVObject* x) {
                    if (const char* tri = DiagExtra(x, "BODYTRI", true)) line += std::format(" TRI@'{}'={}", x->name.c_str(), tri);
                    if (auto* g = x->AsGeometry()) line += std::format(" '{}'{}", g->name.c_str(), DiagExtra(g, "SHAPEDATA", false) ? "+" : "-");
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            auto* morphs = Skee::BodyMorphs();
            line += std::format(" | skee has morphs {}", morphs && morphs->HasMorphs(player));
            if (line != g_diagMorph) {
                g_diagMorph = line;
                logger::info("DIAG morphs:{}", line);
            }
        }

        // Off the main thread, as OBody does: applied from the main thread the body stayed wrinkled until OBody applied
        // again (STATUS.md item 10). SKEE writes the vertices at once on the main thread, queues them from any other.
        void Apply() {
            std::thread([] {
                auto* morphs = Skee::BodyMorphs();
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (morphs && player && player->Is3DLoaded()) morphs->ApplyBodyMorphs(player, true);
            }).detach();
        }

        // An OBody preset change rebuilds the player's 3D; the new shapes appear unmorphed and SKEE morphs them on attach
        // a few hundred ms later. Our apply in between left the body wrinkled until the next OBody apply (STATUS.md item
        // 10, log 2026-10-27: wrinkled exactly when the conversion came before SKEE's attach). Ready when every shape that
        // carries its own BODYTRI has SKEE's SHAPEDATA, or the shapes stayed the same for kSettle (no morph of its tri
        // applies, so SKEE never adds SHAPEDATA to it).
        constexpr auto kSettle = std::chrono::seconds(1);
        std::set<RE::NiAVObject*> g_shapes;
        Clock::time_point g_shapesSince{};
        Clock::time_point g_waitSince{};
        bool g_waiting = false;

        bool BodyReady(RE::PlayerCharacter* player) {
            std::set<RE::NiAVObject*> shapes;
            bool unmorphed = false;
            if (const auto& biped = player->GetBiped(false)) {
                for (auto& o : biped->objects) {
                    if (auto* obj = o.partClone.get()) {
                        RE::BSVisit::TraverseScenegraphObjects(obj, [&](RE::NiAVObject* x) {
                            if (x->AsGeometry() && DiagExtra(x, "BODYTRI", false)) {
                                shapes.insert(x);
                                if (!DiagExtra(x, "SHAPEDATA", false)) unmorphed = true;
                            }
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                    }
                }
            }
            const auto now = Clock::now();
            if (shapes != g_shapes) {
                g_shapes = std::move(shapes);
                g_shapesSince = now;
            }
            const bool ready = !unmorphed || now - g_shapesSince >= kSettle;
            if (!ready && !g_waiting) {
                g_waiting = true;
                g_waitSince = now;
            } else if (ready && g_waiting) {
                g_waiting = false;
                logger::info("Figure: waited {} ms for SKEE to morph the new body 3D",
                             std::chrono::duration_cast<std::chrono::milliseconds>(now - g_waitSince).count());
            }
            return ready;
        }

        void Check() {
            try {
                DiagMorphs();  // DIAG
                const auto* table = g_table.load();
                auto* morphs = Skee::BodyMorphs();
                auto* player = Target(table, morphs);
                if (!player) return;
                // Locked reads only (engine notes §11.3): per 3BA name the sum over all keys, minus our own key where
                // the name is a UBE slider too. Assumes skee's sum mode (iBodyMorphMode=0, §11.1).
                std::map<std::string, float> input, clothe;
                for (const auto& name : table->src) {
                    float value = morphs->GetBodyMorphs(player, name.c_str());
                    if (std::ranges::binary_search(table->ube, name)) value -= morphs->GetMorph(player, name.c_str(), kKey);
                    if (std::abs(value) > 1e-6f) input[name] = value;
                    const float refit = morphs->GetMorph(player, name.c_str(), kClotheKey);
                    if (std::abs(refit) > 1e-6f) clothe[name] = refit;
                }
                // A preset made for UBE already fits the UBE body: only OBody's clothed refit (3BA sliders) is
                // converted. The refit does not count when telling the preset apart.
                auto all = input;
                for (const auto& [name, refit] : clothe) {
                    if (std::abs(all[name] -= refit) <= 1e-6f) all.erase(name);
                }
                for (const auto& name : table->ube) {
                    if (std::ranges::binary_search(table->src, name)) continue;
                    const float value = morphs->GetBodyMorphs(player, name.c_str()) - morphs->GetMorph(player, name.c_str(), kKey);
                    if (std::abs(value) > 1e-6f) all[name] = value;
                }
                const bool native = ubeconv::UbeNative(*table, all);
                if (native != g_native || (native && g_logNext)) {
                    if (native) logger::info("Figure: the body morphs come from a preset made for UBE, only OBody's clothed refit converted");
                    else logger::info("Figure: the body morphs come from a 3BA/CBBE preset again, converted");
                }
                g_native = native;
                if (native) input = std::move(clothe);
                // DIAG (STATUS.md item 10): BodyFitPhysics read no UBE morphs after picking the same preset again.
                if (g_applied && g_lastCount > 0 && !morphs->HasBodyMorphKey(player, kKey)) {
                    logger::info("Figure: the UBE morphs were removed by someone else, converted again");
                    g_applied = false;
                    g_seen = input;  // the input itself did not change
                }
                if (g_applied && Same(input, g_last)) return;
                // OBody sets a preset slider by slider on its own thread: convert only what held still for one check,
                // never a half-set preset.
                if (!Same(input, g_seen)) {
                    g_seen = input;
                    return;
                }
                if (!BodyReady(player)) return;
                const auto out = ubeconv::ConvertFigure(*table, input);
                morphs->ClearBodyMorphKeys(player, kKey);
                for (const auto& [name, value] : out) morphs->SetMorph(player, name.c_str(), kKey, value);
                Apply();
                logger::info("Figure: {} 3BA morphs -> {} UBE morphs", input.size(), out.size());
                g_logNext = false;
                g_last = std::move(input);
                g_lastCount = out.size();
                g_applied = true;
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
                Apply();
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

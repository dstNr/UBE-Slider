#include "Figure.h"

#include "Logic.h"
#include "Records.h"
#include "Seh.h"
#include "Skee.h"
#include "State.h"
#include "ubeconv.h"

#include <atomic>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <filesystem>
#include <format>
#include <set>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
#include <unordered_set>
#include <vector>

namespace UBEComp::Figure {

    namespace {
        namespace fs = std::filesystem;
        using Clock = std::chrono::steady_clock;
        constexpr const char* kKey = "UBEComp";  // kept from the old name: BodyFitPhysics and saved presets read this key
        constexpr const char* kClotheKey = "OClothe";  // OBody's clothed refit (ORefit), 3BA sliders

        std::atomic<const ubeconv::FigureTable*> g_table = nullptr;  // set once by the worker, never freed
        std::atomic<bool> g_off = false;                             // feature off or failed: Refresh clears stale morphs

        // The conversion state of one body. Main thread only.
        struct Body {
            std::map<std::string, float> last;  // 3BA input of the last conversion
            std::map<std::string, float> seen;  // 3BA input of the last check
            bool applied = false;               // the morphs under kKey match last
            std::size_t lastCount = 0;          // UBE morphs set by the last conversion
            bool native = false;               // the last check found a preset made for UBE
            unsigned job = 0;                   // the reading or conversion under way (Job::id), 0: none
            // BodyReady
            std::set<RE::NiAVObject*> shapes;
            Clock::time_point shapesSince{};
            Clock::time_point waitSince{};
            bool waiting = false;
        };
        Body g_player;
        // NPCs with a fixed UBE race (STATUS.md item 24), by reference FormID. The state needs no reset on a load:
        // the morphs come with the save, a changed input converts again, a missing key too.
        std::unordered_map<RE::FormID, Body> g_npcs;
        std::vector<RE::FormID> g_npcQueue;  // still to check in this round
        constexpr std::size_t kNpcsPerCheck = 2;
        std::unordered_set<std::string> g_unknown;
        // The "preset made for UBE" line, once per actor per load or toggle (run 20: the first check after a load and
        // the load's Refresh both logged it; an NPC back in range is a new Body). Refresh counts up synchronously, so
        // a check that runs before Refresh's task already belongs to the new epoch. Main thread only, except g_epoch.
        std::atomic<unsigned> g_epoch = 1;
        std::unordered_map<RE::FormID, unsigned> g_nativeLogged;  // actor -> epoch of its last line

        // The tasks for one body, each asked for on the main thread and handed through the worker:
        // kRead: CheckBody -> Read -> Decide, some thousand calls of SKEE, on the main thread in portions; the worker only
        // passes the job on to the next frame. kConvert: Decide -> Commit, about 5 ms on the worker.
        // kApply: Apply -> Touch, Repair -> Compare; SKEE morphs every worn mesh, on the worker.
        struct Job {
            enum class Kind { kRead, kConvert, kApply } kind = Kind::kRead;
            RE::NiPointer<RE::Actor> actor;
            unsigned id = 0;
            float weight = 0.0f;
            std::map<std::string, float> input, out;
            std::map<std::string, float> clothe, own;  // kRead: OBody's refit, and the UBE sliders that are no 3BA slider
            std::size_t at = 0;                        // kRead: the next name
            bool native = false;
            bool failed = false;
            std::vector<std::pair<RE::NiPointer<RE::BSGeometry>, std::vector<RE::NiPoint3>>> before;  // kApply from Repair
        };
        std::mutex g_jobLock;  // g_jobs
        std::condition_variable g_jobReady;
        std::vector<std::shared_ptr<Job>> g_jobs;
        unsigned g_jobId = 0;  // main thread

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

        // A loaded woman of a UBE race that is not the player: OBody gives her 3BA/CBBE presets like anyone else.
        bool NpcTarget(RE::Actor* actor, Skee::IBodyMorphInterface* morphs) {
            auto* base = actor ? actor->GetActorBase() : nullptr;
            return base && !actor->IsPlayerRef() && actor->Is3DLoaded() && !actor->IsChild() && base->GetSex() == RE::SEX::kFemale &&
                   Records::VanillaFor(actor->GetRace()) && morphs->HasMorphs(actor);
        }

        // Log prefix: nothing for the player, "Name (FormID): " for an NPC.
        std::string Who(RE::Actor* actor) {
            return actor->IsPlayerRef() ? std::string() : std::format("{} ({:08X}): ", actor->GetName(), actor->GetFormID());
        }

        // Equal up to float noise: "sum minus our own value" is not bit-exact once our value changed.
        bool Same(const std::map<std::string, float>& a, const std::map<std::string, float>& b) {
            return std::ranges::equal(a, b, [](const auto& x, const auto& y) {
                return x.first == y.first && std::abs(x.second - y.second) <= 1e-5f;
            });
        }

        void Post(std::shared_ptr<Job> job) {
            {
                std::scoped_lock lock(g_jobLock);
                g_jobs.push_back(std::move(job));
            }
            g_jobReady.notify_one();
        }

        // Never on the main thread, as OBody does: applied there the body stayed wrinkled until OBody applied again
        // (STATUS.md item 10). SKEE writes the vertices at once on the main thread, queues them from any other.
        void ApplyMorphs(RE::Actor* actor) {
            auto* morphs = Skee::BodyMorphs();
            if (morphs && actor && actor->Is3DLoaded()) morphs->ApplyBodyMorphs(actor, true);
        }

        // On the worker, so two applies of ours never run at once; with the feature off there is none.
        void Apply(RE::Actor* actor) {
            RE::NiPointer<RE::Actor> hold(actor);
            if (g_off) {
                std::thread([hold] { ApplyMorphs(hold.get()); }).detach();
                return;
            }
            auto job = std::make_shared<Job>();
            job->kind = Job::Kind::kApply;
            job->actor = std::move(hold);
            Post(std::move(job));
        }

        void Check();
        void ReadOn(const std::shared_ptr<Job>& job);
        void Decide(const std::shared_ptr<Job>& job);
        void Commit(const Job& job);
        void Compare(const Job& job);
        void Touch(RE::FormID actor);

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
            for (auto next = Clock::now();;) {  // the jobs, on this worker, and a check every 250 ms
                std::vector<std::shared_ptr<Job>> jobs;
                {
                    std::unique_lock lock(g_jobLock);
                    g_jobReady.wait_until(lock, next, [] { return !g_jobs.empty(); });
                    jobs.swap(g_jobs);
                }
                for (auto& job : jobs) {
                    try {
                        if (job->kind == Job::Kind::kConvert) job->out = ubeconv::ConvertFigure(*g_table.load(), job->input);
                        else if (job->kind == Job::Kind::kApply) ApplyMorphs(job->actor.get());
                    } catch (...) {
                        job->failed = true;
                    }
                    // Moved: the last reference to the actor and its shapes goes on the main thread.
                    SKSE::GetTaskInterface()->AddTask([job = std::move(job)] {
                        if (job->kind == Job::Kind::kRead) ReadOn(job);
                        else if (job->kind == Job::Kind::kConvert) Commit(*job);
                        else if (!job->before.empty()) Compare(*job);
                        else Touch(job->actor->GetFormID());  // our own apply may have come before an attach
                    });
                }
                if (Clock::now() < next) continue;
                next = Clock::now() + std::chrono::milliseconds(250);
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

        // DIAG (STATUS.md item 29): YI NPCs show naked. Per worn biped slot of an NPC the item, the addon, the model the
        // slot points at and its loaded 3D with every shape (c = culled). Logged when it changes.
        std::unordered_map<RE::FormID, std::string> g_diagNpc;
        void DiagNpc(RE::Actor* actor) {
            const auto& biped = actor->GetBiped(false);
            if (!biped) return;
            std::string line;
            for (std::size_t i = 0; i < std::size(biped->objects); ++i) {
                auto& o = biped->objects[i];
                if (!o.item) continue;
                line += std::format(" | s{} {:08X}/{:08X} '{}'", i, o.item->GetFormID(), o.addon ? o.addon->GetFormID() : 0,
                                    o.part ? o.part->GetModel() : "-");
                auto* obj = o.partClone.get();
                if (!obj) {
                    line += " no 3D";
                    continue;
                }
                line += std::format(" 3D '{}'{}{}", obj->name.c_str(), obj->parent ? "" : " unattached", obj->GetAppCulled() ? " c" : "");
                RE::BSVisit::TraverseScenegraphObjects(obj, [&](RE::NiAVObject* x) {
                    if (auto* g = x->AsGeometry()) line += std::format(" '{}'{}", g->name.c_str(), g->GetAppCulled() ? " c" : "");
                    return RE::BSVisit::BSVisitControl::kContinue;
                });
            }
            auto& last = g_diagNpc[actor->GetFormID()];
            if (line != last) {
                last = line;
                logger::info("DIAG npc {}race {}:{}", Who(actor), actor->GetRace() ? actor->GetRace()->GetFormEditorID() : "?", line);
            }
        }

        // SKSE mod event "UBEComp_FigureChanged" (old name kept, BodyFitPhysics listens for it) (sender: the actor, numArg: UBE morphs now under kKey, 0 when removed),
        // sent right after the morphs changed. Readers of the morphs (BodyFitPhysics) need not poll for the late write.
        void Announce(RE::Actor* actor, std::size_t count) {
            SKSE::ModCallbackEvent e{"UBEComp_FigureChanged", "", static_cast<float>(count), actor};
            if (auto* source = SKSE::GetModCallbackEventSource()) source->SendEvent(&e);
        }

        // The wrinkled body (STATUS.md item 10): SKEE keeps a shape's unmorphed points in SHAPEDATA and starts every apply
        // from them, but not the one when a mesh is attached: that one adds the morphs to the shape as it is. Whoever
        // applies between the building of a new body and its attach (OBody or we, from another thread) gets the morphs in
        // twice, and nothing puts it right until the next apply. So every body gets one more apply once no mesh was attached
        // and no conversion applied for kQuiet; that one starts from SHAPEDATA.
        constexpr auto kQuiet = std::chrono::milliseconds(200);
        std::mutex g_touchedLock;  // g_touched: SKEE may attach on another thread
        std::unordered_map<RE::FormID, Clock::time_point> g_touched;

        void Touch(RE::FormID actor) {
            std::scoped_lock lock(g_touchedLock);
            g_touched[actor] = Clock::now();
        }

        struct AttachObserver : Skee::IAddonAttachmentInterface {
            void OnAttach(RE::TESObjectREFR* ref, RE::TESObjectARMO*, RE::TESObjectARMA*, RE::NiAVObject*, bool, RE::NiNode*,
                          RE::NiNode*) override {
                try {
                    if (ref && ref->Is(RE::FormType::ActorCharacter)) Touch(ref->GetFormID());
                } catch (...) {
                }
            }
        };
        AttachObserver g_attachObserver;

        // Every 16th point of each worn shape SKEE has morphed.
        std::vector<RE::NiPoint3> SamplePoints(RE::BSGeometry* g) {
            std::vector<RE::NiPoint3> out;
            const auto& skin = g->GetGeometryRuntimeData().skinInstance;
            const auto* part = skin ? skin->skinPartition.get() : nullptr;
            const auto* data = part && part->numPartitions ? part->partitions[0].buffData : nullptr;
            if (!data || !data->rawVertexData) return out;
            auto desc = data->vertexDesc;
            const std::size_t size = desc.GetSize();
            if (!desc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX) || size < sizeof(RE::NiPoint3)) return out;
            for (std::size_t v = 0; v < part->vertexCount; v += 16) {
                RE::NiPoint3 p;
                std::memcpy(&p, data->rawVertexData + v * size, sizeof(p));  // the position comes first, full precision
                out.push_back(p);
            }
            return out;
        }

        // Main thread: the extra apply for every body that came to rest.
        void Repair(const ubeconv::FigureTable* table, Skee::IBodyMorphInterface* morphs) {
            std::vector<std::uint32_t> due;
            {
                std::scoped_lock lock(g_touchedLock);
                due = Logic::TakeQuiet(g_touched, Clock::now(), kQuiet);
            }
            for (const auto id : due) {
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (!actor || !(actor->IsPlayerRef() ? Target(table, morphs) != nullptr
                                                     : State::GetSettings().figureNpcs && NpcTarget(actor, morphs)))
                    continue;
                const auto& biped = actor->GetBiped(false);
                if (!biped) continue;
                auto job = std::make_shared<Job>();
                job->kind = Job::Kind::kApply;
                job->actor.reset(actor);
                for (auto& o : biped->objects) {
                    if (auto* obj = o.partClone.get()) {
                        RE::BSVisit::TraverseScenegraphGeometries(obj, [&](RE::BSGeometry* g) {
                            if (DiagExtra(g, "SHAPEDATA", false)) job->before.emplace_back(g, SamplePoints(g));
                            return RE::BSVisit::BSVisitControl::kContinue;
                        });
                    }
                }
                if (!job->before.empty()) Post(std::move(job));
            }
        }

        // Main thread, after SKEE's queued writes of the extra apply: says so when the body did not match its morphs before.
        void Compare(const Job& job) {
            try {
                float most = 0.0f;
                std::string where;
                for (const auto& [g, before] : job.before) {
                    const auto after = SamplePoints(g.get());
                    for (std::size_t i = 0; i < before.size() && i < after.size(); ++i) {
                        const float d = (after[i] - before[i]).Length();
                        if (d > most) most = d, where = g->name.c_str();
                    }
                }
                if (most > 0.01f)
                    logger::info("Figure: {}the body did not match its morphs (up to {:.2f} units off, {}), applied again",
                                 Who(job.actor.get()), most, where);
            } catch (...) {
                logger::error("Figure: exception while comparing the body");
            }
        }

        // An OBody preset change rebuilds the player's 3D; the new shapes appear unmorphed and SKEE morphs them on attach
        // a few hundred ms later. Our apply in between left the body wrinkled until the next OBody apply (STATUS.md item
        // 10, log 2026-10-27: wrinkled exactly when the conversion came before SKEE's attach). Ready when every shape that
        // carries its own BODYTRI has SKEE's SHAPEDATA, or the shapes stayed the same for kSettle (no morph of its tri
        // applies, so SKEE never adds SHAPEDATA to it).
        constexpr auto kSettle = std::chrono::seconds(1);

        bool BodyReady(RE::Actor* actor, Body& b) {
            std::set<RE::NiAVObject*> shapes;
            bool unmorphed = false;
            if (const auto& biped = actor->GetBiped(false)) {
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
            if (shapes != b.shapes) {
                b.shapes = std::move(shapes);
                b.shapesSince = now;
            }
            const bool ready = !unmorphed || now - b.shapesSince >= kSettle;
            if (!ready && !b.waiting) {
                b.waiting = true;
                b.waitSince = now;
            } else if (ready && b.waiting) {
                b.waiting = false;
                logger::info("Figure: {}waited {} ms for SKEE to morph the new body 3D", Who(actor),
                             std::chrono::duration_cast<std::chrono::milliseconds>(now - b.waitSince).count());
            }
            return ready;
        }

        // The body `job` is about, if the job is still wanted: UBE was not switched and no save loaded meanwhile (Refresh,
        // DoClear), and the actor is still one to convert.
        Body* Wanted(const Job& job, Skee::IBodyMorphInterface* morphs) {
            auto* actor = job.actor.get();
            const auto npc = g_npcs.find(actor->GetFormID());
            Body* b = actor->IsPlayerRef() ? &g_player : npc != g_npcs.end() ? &npc->second : nullptr;
            if (!b || b->job != job.id) return nullptr;
            b->job = 0;
            return morphs && (actor->IsPlayerRef() ? Target(g_table.load(), morphs) != nullptr : NpcTarget(actor, morphs)) ? b : nullptr;
        }

        // Main thread: has the morphs of `actor` read, unless a job for that body is under way.
        void CheckBody(RE::Actor* actor, Body& b) {
            if (State::GetSettings().diag && !actor->IsPlayerRef()) DiagNpc(actor);  // DIAG
            if (b.job) return;
            auto job = std::make_shared<Job>();
            job->actor.reset(actor);
            job->id = b.job = ++g_jobId;
            const auto* base = actor->GetActorBase();
            job->weight = base ? std::clamp(base->weight / 100.0f, 0.0f, 1.0f) : 0.0f;
            Post(std::move(job));
        }

        // Main thread only: the locked reads crash inside SKEE when another thread is in VisitKeys, which does not lock
        // (engine notes §11.3); BodyFitPhysics calls that on the main thread for the same names.
        // Reads on for at most kReadBudget; true once job.input is complete, the 3BA/CBBE morphs to convert. Values that
        // change between two portions are caught by Decide: only an input that came out the same twice is converted.
        constexpr auto kReadBudget = std::chrono::microseconds(500);

        bool Read(const ubeconv::FigureTable& table, Job& job) {
            auto* morphs = Skee::BodyMorphs();
            auto* actor = job.actor.get();
            // Per 3BA name the sum over all keys, minus our own key where the name is a UBE slider too. Assumes skee's sum
            // mode (iBodyMorphMode=0, §11.1).
            const auto read = [&](std::size_t i) {
                const bool src = i < table.src.size();
                const auto& name = src ? table.src[i] : table.ube[i - table.src.size()];
                if (!src && std::ranges::binary_search(table.src, name)) return;
                float value = morphs->GetBodyMorphs(actor, name.c_str());
                if (!src || std::ranges::binary_search(table.ube, name)) value -= morphs->GetMorph(actor, name.c_str(), kKey);
                if (std::abs(value) > 1e-6f) (src ? job.input : job.own)[name] = value;
                if (!src) return;
                const float refit = morphs->GetMorph(actor, name.c_str(), kClotheKey);
                if (std::abs(refit) > 1e-6f) job.clothe[name] = refit;
            };
            if (!Logic::Portion(job.at, table.src.size() + table.ube.size(), kReadBudget, read)) return false;
            // A preset made for UBE already fits the UBE body: only OBody's clothed refit (3BA sliders) is
            // converted. The refit does not count when telling the preset apart.
            auto all = job.input;
            for (const auto& [name, refit] : job.clothe) {
                if (std::abs(all[name] -= refit) <= 1e-6f) all.erase(name);
            }
            all.merge(job.own);
            job.native = ubeconv::UbeNative(table, all);
            // A 3BA preset: the AnkleSize/WristSize defaults OBody NG 5.3.3 subtracts come back (the 3BA body has them
            // built in, the zeroed UBE body does not), blended by weight as between the _0 and _1 mesh.
            job.input = job.native ? std::move(job.clothe) : ubeconv::WithBuildDefaults(table, std::move(job.input), job.weight);
            return true;
        }

        // Main thread: the next portion of a reading. The rest goes through the worker: a task added here would still run
        // in this frame.
        void ReadOn(const std::shared_ptr<Job>& job) {
            try {
                if (!Read(*g_table.load(), *job)) return Post(job);
            } catch (...) {
                job->failed = true;
            }
            Decide(job);
        }

        // Main thread: has the worker convert what was read once it held still for one check.
        void Decide(const std::shared_ptr<Job>& job) {
            auto* morphs = Skee::BodyMorphs();
            auto* actor = job->actor.get();
            Body* found = Wanted(*job, morphs);
            if (!found) return;
            auto& b = *found;
            auto& input = job->input;
            try {
                if (job->failed) throw std::runtime_error("Read");
                const bool native = job->native;
                if (native) {
                    if (auto& epoch = g_nativeLogged[actor->GetFormID()]; epoch != g_epoch.load()) {
                        logger::info("Figure: {}the body morphs come from a preset made for UBE, only OBody's clothed refit converted", Who(actor));
                        epoch = g_epoch.load();
                    }
                } else if (b.native) {
                    logger::info("Figure: {}the body morphs come from a 3BA/CBBE preset again, converted", Who(actor));
                    g_nativeLogged.erase(actor->GetFormID());  // back to a UBE preset logs again
                }
                b.native = native;
                // OBody applying the same preset again removed our key, the input stayed the same (STATUS.md item 10).
                if (b.applied && b.lastCount > 0 && !morphs->HasBodyMorphKey(actor, kKey)) {
                    logger::info("Figure: {}the UBE morphs were removed by someone else, converted again", Who(actor));
                    // The input must still hold still for one check: whoever removed them may be setting a preset
                    // (2026-10-31 08:58:54: a half-set UBE preset was taken for a 3BA one and converted).
                    b.applied = false;
                }
                if (b.applied && Same(input, b.last)) return;
                // OBody sets a preset slider by slider on its own thread: convert only what held still for one check,
                // never a half-set preset.
                if (!Same(input, b.seen)) {
                    b.seen = input;
                    return;
                }
                if (!BodyReady(actor, b)) return;
                if (input.empty() && !morphs->HasBodyMorphKey(actor, kKey)) {  // nothing to convert, nothing of ours to remove
                    b.last.clear();
                    b.lastCount = 0;
                    b.applied = true;
                    return;
                }
                job->kind = Job::Kind::kConvert;
                job->id = b.job = ++g_jobId;
                Post(job);
            } catch (...) {
                b.applied = false;  // retry on the next check
                logger::error("Figure: exception while checking the body morphs, retried on the next check");
            }
        }

        // Main thread: sets the UBE morphs of a finished conversion. Dropped, and converted again by a later check, if the
        // job is no longer wanted or the body is rebuilt.
        void Commit(const Job& job) {
            auto* morphs = Skee::BodyMorphs();
            auto* actor = job.actor.get();
            Body* b = Wanted(job, morphs);
            if (!b) return;
            try {
                if (job.failed) throw std::runtime_error("ConvertFigure");
                if (!BodyReady(actor, *b)) return;
                morphs->ClearBodyMorphKeys(actor, kKey);
                for (const auto& [name, value] : job.out) morphs->SetMorph(actor, name.c_str(), kKey, value);
                Apply(actor);
                Announce(actor, job.out.size());
                logger::info("Figure: {}{} 3BA morphs -> {} UBE morphs, weight {:.0f}", Who(actor), job.input.size(), job.out.size(),
                             job.weight * 100.0f);
                b->last = job.input;
                b->lastCount = job.out.size();
                b->applied = true;
            } catch (...) {
                b->applied = false;  // retry on the next check
                logger::error("Figure: exception during conversion, conversion aborted, retried on the next check");
            }
        }

        // A few NPCs per check, round robin over the loaded ones: each read costs some hundred SKEE calls.
        void CheckNpcs(Skee::IBodyMorphInterface* morphs) {
            if (!State::GetSettings().figureNpcs) return;
            if (g_npcQueue.empty()) {
                std::unordered_set<RE::FormID> loaded;
                if (auto* lists = RE::ProcessLists::GetSingleton()) {
                    for (auto* handles : {&lists->highActorHandles, &lists->middleHighActorHandles})
                        for (auto& h : *handles)
                            if (auto actor = h.get(); actor && NpcTarget(actor.get(), morphs)) loaded.insert(actor->GetFormID());
                }
                std::erase_if(g_npcs, [&](const auto& e) { return !loaded.contains(e.first); });
                g_npcQueue.assign(loaded.begin(), loaded.end());
            }
            for (std::size_t n = 0; n < kNpcsPerCheck && !g_npcQueue.empty(); ++n) {
                const auto id = g_npcQueue.back();
                g_npcQueue.pop_back();
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
                if (actor && NpcTarget(actor, morphs)) CheckBody(actor, g_npcs[id]);
            }
        }

        void Check() {
            try {
                if (State::GetSettings().diag) DiagMorphs();  // DIAG
            } catch (...) {
            }
            const auto* table = g_table.load();
            auto* morphs = Skee::BodyMorphs();
            if (!table || !morphs) return;
            if (auto* player = Target(table, morphs)) CheckBody(player, g_player);
            try {
                CheckNpcs(morphs);
            } catch (...) {
                g_npcQueue.clear();
                logger::error("Figure: exception while checking NPCs, retried on the next check");
            }
            try {
                Repair(table, morphs);
            } catch (...) {
                logger::error("Figure: exception while applying the morphs again");
            }
        }

        void DoClear() {
            try {
                auto* morphs = Skee::BodyMorphs();
                auto* player = RE::PlayerCharacter::GetSingleton();
                g_player.applied = false;
                g_player.last.clear();
                g_player.job = 0;
                if (!morphs || !player || !morphs->HasBodyMorphKey(player, kKey)) return;
                morphs->ClearBodyMorphKeys(player, kKey);
                Apply(player);
                Announce(player, 0);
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
        if (auto* updates = Skee::ActorUpdates()) updates->AddInterface(&g_attachObserver);
        else logger::warn("Figure: SKEE does not tell when a body is attached, a body morphed twice stays wrinkled");
        std::thread(Build).detach();
        logger::info("Figure: started");
    }

    void Refresh() {
        if (g_off) {
            SKSE::GetTaskInterface()->AddTask(DoClear);
            return;
        }
        ++g_epoch;
        SKSE::GetTaskInterface()->AddTask([] {
            g_player.applied = false;
            g_player.job = 0;
            for (auto& [id, body] : g_npcs) body.job = 0;
            LogUnknown();
            Check();
        });
    }

    void Clear() { SKSE::GetTaskInterface()->AddTask(DoClear); }
}

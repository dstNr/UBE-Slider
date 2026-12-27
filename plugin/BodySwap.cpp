#include "BodySwap.h"

#include "ArmorSelect.h"
#include "Eyes.h"
#include "Figure.h"
#include "HeadFit.h"
#include "Hook.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"
#include "TintSwap.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <mutex>
#include <span>
#include <unordered_set>
#include <vector>

namespace UBEComp::BodySwap {

    namespace {
        // Vanilla chargen morphs and presets; RaceMenu's sculpt data has no API and stays (README).
        void ResetFaceMorphs(RE::TESNPC* npc) {
            if (!npc->faceData) return;
            std::ranges::fill(npc->faceData->morphs, 0.0f);
            std::ranges::fill(npc->faceData->parts, 0);
        }

        std::span<RE::BGSTextureSet* const> FaceTextures(const RE::TESRace::FaceRelatedData* face) {
            if (!face || !face->faceDetailsTextureSets) return {};
            return {face->faceDetailsTextureSets->data(), face->faceDetailsTextureSets->size()};
        }

        // The face texture set (RaceMenu "Complexion") is mapped by its index in the race's list: vanilla textures
        // on the UBE head (own UV layout) look glossy and deformed. On: any non-UBE set, also another race's (a CharGen
        // preset's, STATUS.md item 39), takes its UBE counterpart or the UBE default (Logic::UbeFaceTexture). Off: a
        // UBE set (also one of another UBE race) takes its vanilla counterpart. Returns true if it changed.
        bool SyncFaceTexture(RE::TESNPC* npc, bool on) {
            const auto sex = npc->GetSex();
            auto* ube = Records::UbeFor(npc->race);
            if (!ube || sex >= RE::SEX::kTotal) return false;
            auto* vanilla = TintSwap::RealFaceData(npc->race, sex);
            auto* ubeFace = ube->faceRelatedData[sex];  // UBE races are never swapped by TintSwap
            if (!vanilla || !ubeFace) return false;
            auto* current = npc->headRelatedData ? npc->headRelatedData->faceDetails : nullptr;
            const auto ubeSets = FaceTextures(ubeFace);
            const bool ubeMade = Records::UbeMade(current);
            if (on) {
                auto* next = Logic::UbeFaceTexture(current, ubeMade, FaceTextures(vanilla), ubeSets, ubeFace->defaultFaceDetailsTextureSet);
                if (!next) return false;
                npc->SetFaceTexture(next);
                return true;
            }
            const auto next = Logic::VanillaFaceTexture(current, ubeMade, ubeSets, FaceTextures(vanilla),
                                                        ubeFace->defaultFaceDetailsTextureSet,
                                                        vanilla->defaultFaceDetailsTextureSet);
            if (!next) return false;  // not a UBE set, or already its own vanilla counterpart
            if (*next) {
                npc->SetFaceTexture(*next);
            } else {
                npc->headRelatedData->faceDetails = nullptr;  // vanilla race without a default: the engine's default
            }
            return true;
        }

        std::chrono::steady_clock::time_point g_lastFaceCheck;  // main thread (PollHead)

        // STATUS.md item 39: PollHead (main thread) and Update3DHook (the game's job thread) read the UBE state and correct
        // eyes, head parts and face texture set; Apply (Papyrus VM) and ReapplyForRace switch state, head parts and set;
        // HeadFit reads the head parts (HeadParts). Held from the state check or switch through
        // SyncFaceTexture, never across RebuildPlayerLayers. Lock order: g_faceLock first, then Eyes' g_mutex
        // (FilterRaceMenu) or TintSwap's locks (ReleaseMenuHold; RealFaceData takes g_lock); never the reverse.
        std::mutex g_faceLock;

        // Run 15 (2026-11-12): UBE on/off put the race's default parts on, so the chosen lashes (00UBE_EyeLashesBrit),
        // the eye wetness and the hair were lost, and a scar of the vanilla head stayed on the UBE head. Each head keeps
        // the parts it wore when the player last left it: [0] vanilla, [1] UBE. Guarded by g_faceLock; co-save (State).
        struct HeadMemory {
            RE::FormID race = 0;
            std::vector<RE::BGSHeadPart*> parts;  // never nullptr
        };
        std::array<HeadMemory, 2> g_heads;

        constexpr RE::FormID kNoScarFemale = 0x000EC1B2;  // MarksFemaleHumanoid00NoGash (Skyrim.esm), no model

        std::vector<RE::BGSHeadPart*> WornParts(const RE::TESNPC* npc) {
            std::vector<RE::BGSHeadPart*> out;
            for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i)
                if (npc->headParts[i]) out.push_back(npc->headParts[i]);
            return out;
        }

        // Eyes::Sync may shorten the player's head part list. Caller does not hold g_faceLock.
        bool SyncEyes() {
            const std::scoped_lock lock(g_faceLock);
            return Eyes::Sync();
        }

        void Remember(const RE::TESNPC* npc, bool ube) {
            g_heads[ube] = {npc->race ? npc->race->GetFormID() : 0, WornParts(npc)};
            logger::info("BodySwap: {} head parts of the {} head remembered", g_heads[ube].parts.size(), ube ? "UBE" : "vanilla");
        }

        // Puts the remembered parts of that head back (Logic::UsableHeadMemory); false if there are none to use.
        bool PutBack(RE::TESNPC* npc, bool ube) {
            const auto& memory = g_heads[ube];
            std::vector<Logic::RememberedPart> views;
            for (auto* part : memory.parts) views.push_back({part->type.underlying(), Records::UbeMade(part)});
            const bool sameRace = npc->race && memory.race == npc->race->GetFormID();
            if (!Logic::UsableHeadMemory(sameRace, ube, views)) return false;
            SetHeadParts(npc, memory.parts);
            logger::info("BodySwap: {} remembered head parts of the {} head put back", memory.parts.size(), ube ? "UBE" : "vanilla");
            return true;
        }

        // The hair is the same on both heads (HeadFit fits a foreign hair to the UBE head); a UBE-made hair stays with
        // the UBE head.
        RE::BGSHeadPart* SharedHair(const RE::TESNPC* npc) {
            for (auto* part : WornParts(npc)) {
                if (part->type.get() == RE::BGSHeadPart::HeadPartType::kHair && !Records::UbeMade(part)) return part;
            }
            return nullptr;
        }

        // Logic::NeedsScarPlaceholder: a female head without a scar gets the model-less "no scar" part. True if added.
        bool KeepScarSlot(RE::TESNPC* npc, bool ube) {
            auto parts = WornParts(npc);
            std::vector<std::uint32_t> types;
            for (auto* part : parts) types.push_back(part->type.underlying());
            if (!Logic::NeedsScarPlaceholder(types)) return false;
            auto* none = RE::TESForm::LookupByID<RE::BGSHeadPart>(kNoScarFemale);
            if (!none) return false;
            parts.push_back(none);
            SetHeadParts(npc, parts);
            logger::info("BodySwap: {} put on the {} head (no scar)", none->formEditorID.c_str(), ube ? "UBE" : "vanilla");
            return true;
        }

        // Logic::LeftoverOnUbeHead: the vanilla head's scar and loose misc parts come off the UBE head. Extra parts are
        // collected through all levels (a hair's hairline). True if the list changed.
        bool DropLeftovers(RE::TESNPC* npc) {
            const auto parts = WornParts(npc);
            std::unordered_set<const RE::BGSHeadPart*> extras;
            std::vector<const RE::BGSHeadPart*> open(parts.begin(), parts.end());
            while (!open.empty()) {
                const auto* part = open.back();
                open.pop_back();
                for (auto* extra : part->extraParts) {
                    if (extra && extras.insert(extra).second) open.push_back(extra);
                }
            }
            std::vector<RE::BGSHeadPart*> kept;
            for (auto* part : parts) {
                if (Logic::LeftoverOnUbeHead({.type = part->type.underlying(),
                                              .ubeMade = Records::UbeMade(part),
                                              .extraOfWornPart = extras.contains(part),
                                              .hasModel = part->GetModel() && *part->GetModel()})) {
                    logger::info("BodySwap: {} ({:08X}) taken off the UBE head (part of the vanilla head)",
                                 part->formEditorID.c_str(), part->GetFormID());
                    continue;
                }
                kept.push_back(part);
            }
            if (kept.size() == parts.size()) return false;
            SetHeadParts(npc, kept);
            return true;
        }

        // Logic::NeedsUbeMouth: the race's UBE mouth goes back on the UBE head when a preset's foreign mouth replaced it
        // and came off as a leftover (no teeth). True if added.
        bool KeepUbeMouth(RE::TESNPC* npc) {
            auto* mouth = Records::UbeDefaultPart(Records::UbeFor(npc->race), npc->GetSex(), RE::BGSHeadPart::HeadPartType::kMisc);
            if (!mouth || !mouth->GetModel()) return false;
            auto parts = WornParts(npc);
            std::vector<std::string_view> models;
            for (auto* part : parts) {
                if (Records::UbeMade(part) && part->GetModel()) models.emplace_back(part->GetModel());
            }
            if (!Logic::NeedsUbeMouth(models, mouth->GetModel())) return false;
            parts.push_back(mouth);
            SetHeadParts(npc, parts);
            logger::info("BodySwap: {} ({:08X}) put back on the UBE head (no UBE mouth)", mouth->formEditorID.c_str(), mouth->GetFormID());
            return true;
        }

        // The UBE head (female): leftovers off, the UBE mouth and the scar slot kept so RaceMenu does not fill the slot
        // with the first scar of its list. Run 17: DaedraSeducer loads its CharGen preset when RaceMenu opens, which put
        // the vanilla scar and mouth back. Caller holds g_faceLock. True if the list changed.
        bool CleanUbeHead(RE::TESNPC* npc) {
            const bool dropped = DropLeftovers(npc);
            const bool mouth = KeepUbeMouth(npc);
            return KeepScarSlot(npc, true) || mouth || dropped;
        }

        // The RaceMenu slider callback: the full reset only on a real toggle (RaceMenu re-sends the value).
        bool SetUBE(RE::StaticFunctionTag*, bool on) { return on == State::IsUBE() || Apply(on); }
        bool IsUBE(RE::StaticFunctionTag*) { return State::IsUBE(); }
        bool IsSupported(RE::StaticFunctionTag*) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return Records::Enabled() && ArmorSelect::Installed() && player && Records::UbeFor(player->GetRace());
        }

        // RaceMenu's RSM_AddSliders only appends; the game's own SetOptionSliders empties the list and asks the scripts anew
        // half a second later. A script that answers late, after the next emptying, is listed twice (STATUS.md item 21).
        // SKSE runs UI.Invoke and UI tasks from one queue in order, so this sees the entry the script has just sent.
        void KeepOneSlider(RE::StaticFunctionTag*, RE::BSFixedString callback) {
            SKSE::GetTaskInterface()->AddUITask([callback] {
                try {
                    auto* ui = RE::UI::GetSingleton();
                    const auto view = ui ? ui->GetMovieView(RE::RaceSexMenu::MENU_NAME) : nullptr;
                    if (!view) return;  // closed meanwhile
                    RE::GFxValue list, entries;
                    if (!view->GetVariable(&list, "_root.RaceSexMenuBaseInstance.RaceSexPanelsInstance.itemList") ||
                        !list.IsObject() || !list.GetMember("_entryList", &entries) || !entries.IsArray()) {
                        logger::warn("RaceMenu: slider list not found, {} not checked", callback.c_str());
                        return;
                    }
                    std::vector<std::string> names(entries.GetArraySize());
                    for (std::uint32_t i = 0; i < names.size(); ++i) {
                        RE::GFxValue entry, name;
                        if (entries.GetElement(i, &entry) && entry.IsObject() && entry.GetMember("callbackName", &name) && name.IsString()) {
                            names[i] = name.GetString();
                        }
                    }
                    // customSliders keeps its entries: RaceMenu counts them for the next slider's ID and looks up the first.
                    const auto repeated = Logic::RepeatedEntries(names, callback.c_str());
                    for (const auto i : repeated) entries.RemoveElement(i);
                    if (!repeated.empty()) list.Invoke("requestInvalidate");
                    logger::info("RaceMenu: {} sent, {} repeated entries taken out", callback.c_str(), repeated.size());
                } catch (...) {
                    logger::error("RaceMenu: exception while checking the slider list");
                }
            });
        }
    }  // namespace

    void SetHeadParts(RE::TESNPC* npc, const std::vector<RE::BGSHeadPart*>& parts) {
        constexpr std::size_t kMost = 127;  // numHeadParts is an int8: full size, whatever count a reader still holds
        const auto count = static_cast<std::int8_t>(std::min(parts.size(), kMost));
        if (count > 0) {
            auto* array = static_cast<RE::BGSHeadPart**>(RE::malloc(sizeof(RE::BGSHeadPart*) * kMost));
            if (!array) return;
            std::fill(std::copy_n(parts.begin(), count, array), array + kMost, parts[count - 1]);
            std::atomic_ref(npc->headParts).store(array, std::memory_order_release);
        }
        std::atomic_ref(npc->numHeadParts).store(count, std::memory_order_release);
    }

    void SwapHeadParts(RE::TESNPC* npc, RE::TESRace* race) {
        const auto sex = npc->GetSex();
        auto* face = race && sex < RE::SEX::kTotal ? TintSwap::RealFaceData(race, sex) : nullptr;
        if (!face || !face->headParts) {
            logger::warn("BodySwap: race {} has no default head parts", race ? race->GetFormEditorID() : "?");
            return;
        }
        // ChangeHeadPart replaces the part of the same type. Extra parts (scars, beards) stay;
        // Records::PatchHeadParts made the UBE parts valid for the vanilla race.
        for (auto* part : *face->headParts) {
            if (part) npc->ChangeHeadPart(part);
        }
    }

    // UBE parts of a type the vanilla defaults lack (UBE's lashes are facial hair) would stay on the vanilla head.
    void RemoveUbeParts(RE::TESNPC* npc) {
        auto parts = WornParts(npc);
        if (std::erase_if(parts, [](auto* part) { return Records::UbeMade(part); })) SetHeadParts(npc, parts);
    }

    bool UbeHead() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* npc = player ? player->GetActorBase() : nullptr;
        return State::IsUBE() && npc && npc->GetSex() == RE::SEX::kFemale;
    }

    namespace {
        // PollHead's and Update3DHook's check. Any thread. Caller holds g_faceLock.
        bool CheckFace() {
            try {
                if (!Records::Enabled()) return false;
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* npc = player ? player->GetActorBase() : nullptr;
                if (!npc) return false;
                // UBE on: the UBE head (female). UBE off, female: a preset's UBE set (Daedra form) on the vanilla head goes
                // back to its vanilla counterpart, as a toggle would. Males are left alone either way.
                const bool on = UbeHead();
                if (!on && (State::IsUBE() || npc->GetSex() != RE::SEX::kFemale)) return false;
                // The same preset brings the vanilla head's scar and mouth (run 17); not in beast form.
                const bool cleaned = on && Records::UbeFor(player->GetRace()) && CleanUbeHead(npc);
                if (cleaned) npc->AddChange(RE::TESNPC::ChangeFlags::kFace);
                const auto* before = npc->headRelatedData ? npc->headRelatedData->faceDetails : nullptr;
                if (!SyncFaceTexture(npc, on)) return cleaned;  // also false for a race without a UBE race
                const auto* after = npc->headRelatedData ? npc->headRelatedData->faceDetails : nullptr;
                npc->AddChange(RE::TESNPC::ChangeFlags::kFace);  // as Apply: the save keeps the corrected set
                logger::info("BodySwap: face texture {} ({:08X}) on the {} head replaced by {} ({:08X}) after an outside change",
                             before ? before->GetFormEditorID() : "none", before ? before->GetFormID() : 0, on ? "UBE" : "vanilla",
                             after ? after->GetFormEditorID() : "none", after ? after->GetFormID() : 0);
                return true;
            } catch (const std::exception& e) {
                logger::error("BodySwap: exception in CheckFace: {}", e.what());
            } catch (...) {
                logger::error("BodySwap: unknown exception in CheckFace");
            }
            return false;
        }

        using Update3D = void(RE::AIProcess*, RE::Actor*);
        Update3D* g_update3D = nullptr;

        // True once the main thread waits for the game's job run, for the rest of that run (engine notes §10.2). On the job
        // that rebuilds actors this is the only moment the player's record may change: before it the main thread may be
        // saving, and TESNPC::SaveGame reads the number of head parts again for each part it writes. Waits for it at most
        // 50 ms, in case the main thread needs something this thread holds. Offsets seen on 1.6.1170.
        bool MainThreadWaits() {
            static const REL::Relocation<const std::byte**> manager{REL::ID(403107)};
            const auto* jobs = *manager;
            if (!jobs) return false;
            const auto at = [jobs](std::size_t offset) {
                return *reinterpret_cast<const volatile std::uint32_t*>(jobs + offset);
            };
            const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
            while (at(0x6C) == 1) {              // a job run is under way
                if (at(0x68) == 0) return true;  // set by the main thread right before it waits (AE 35409)
                if (std::chrono::steady_clock::now() > end) return false;
                std::this_thread::yield();
            }
            return false;
        }

        // Inside Actor::DoReset3D, before it builds the new 3D. A CharGen preset (Daedra Seducers' form change) has put its
        // eyes, mouth and face texture on the player by now: put right here, the game builds the UBE head once. Found by the
        // next poll instead, each of them cost a second and third rebuild. Normally on the game's job thread (engine notes
        // §10.2): everything of ours that touches the same data holds g_faceLock, and nothing here calls SKEE or touches 3D.
        // Left to the next poll: a main thread that is not waiting, a busy lock (never waited for) and a race switch under way
        // (ReapplyForRace has not run yet, the face texture belongs to the new race).
        void Update3DHook(RE::AIProcess* process, RE::Actor* actor) {
            if (!actor || !actor->IsPlayerRef()) return g_update3D(process, actor);
            const auto start = std::chrono::steady_clock::now();
            bool corrected = false;
            const auto* npc = actor->GetActorBase();
            const auto* main = RE::Main::GetSingleton();
            const bool alone = (main && main->threadID == GetCurrentThreadId()) || MainThreadWaits();
            const char* skipped = !npc || npc->race != actor->GetRace() ? "race switch" : !alone ? "main thread at work" : nullptr;
            if (!skipped) {
                const std::unique_lock lock(g_faceLock, std::try_to_lock);  // not held across the build
                if (lock) corrected = Eyes::BeforeRebuild() | CheckFace();  // no short-circuit between the two
                else skipped = "busy";
            }
            const auto build = std::chrono::steady_clock::now();
            g_update3D(process, actor);
            HeadFit::Rebuilt();
            const auto ms = [](auto d) { return std::chrono::duration<double, std::milli>(d).count(); };
            logger::info("BodySwap: 3D of the player rebuilt in {:.1f} ms, checked before in {:.1f} ms{}",
                         ms(std::chrono::steady_clock::now() - build), ms(build - start),
                         skipped ? std::format(", eyes and face are left to the next poll ({})", skipped)
                                 : std::string(corrected ? ", eyes or face put right" : ""));
        }
    }  // namespace

    bool PollHead() {
        const std::scoped_lock lock(g_faceLock);
        const bool eyes = Eyes::Poll();
        const auto now = std::chrono::steady_clock::now();
        if (now - g_lastFaceCheck < std::chrono::seconds(1)) return eyes;
        g_lastFaceCheck = now;
        return CheckFace() || eyes;
    }

    std::vector<RE::BGSHeadPart*> HeadParts(const RE::TESNPC* npc) {
        const std::scoped_lock lock(g_faceLock);
        return WornParts(npc);
    }

    std::chrono::steady_clock::time_point LastFaceCheck() { return g_lastFaceCheck; }

    void Install() {
        if (!REL::Module::IsAE()) {
            logger::info("Hook Update3D: no SE offset known, eyes and face are put right by the next poll");
            return;
        }
        const auto site = REL::ID(40255).address() + 0x197;  // engine notes §10.2
        const auto* code = reinterpret_cast<const std::uint8_t*>(site);
        const auto target = site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1);
        const auto exe = REL::Module::get().segment(REL::Segment::textx);
        // SKSE has put its own call here (NiNodeUpdate event), which then calls the game's: ours goes before it.
        if (code[0] != 0xE8 || !Logic::MayHookCall(target, REL::ID(39395).address(), exe.address(), exe.address() + exe.size())) {
            logger::error("Hook Update3D: unexpected code at {:X} ({}), skipped", site - REL::Module::get().base(),
                          Hook::HexDump({code, 5}));
            return;
        }
        g_update3D = reinterpret_cast<Update3D*>(target);  // before the call site changes: another thread may be there
        Hook::WriteCallChecked(site, reinterpret_cast<std::uintptr_t>(&Update3DHook), "Update3D");
    }

    void Rebuild3D() {
        SKSE::GetTaskInterface()->AddTask([] {
            try {
                if (auto* player = RE::PlayerCharacter::GetSingleton()) player->DoReset3D(true);
            } catch (...) {
                logger::error("BodySwap: exception in 3D rebuild");
            }
        });
    }

    bool Apply(bool on) {
        try {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            if (!Records::Enabled() || !npc) return false;
            auto* race = player->GetRace();
            auto* ube = Records::UbeFor(race);
            if (on && !ube) {
                logger::info("BodySwap: race {} has no UBE counterpart", race ? race->GetFormEditorID() : "?");
                return false;
            }
            if (on && !ArmorSelect::Installed()) {
                logger::error("BodySwap: armor hooks missing, UBE refused");
                return false;
            }
            std::unique_lock faceLock(g_faceLock);  // through SyncFaceTexture, not across RebuildPlayerLayers
            State::SetUBE(on);
            Records::FilterRaceMenu(UbeHead());
            // Off: the open menu's swap points the vanilla slot at the UBE face data; drop it before the
            // vanilla defaults are read, also when the race is unsupported (RebuildPlayerLayers returns early).
            if (!on) TintSwap::ReleaseMenuHold();
            npc->skin = on ? Records::UbeSkin() : nullptr;  // nullptr: race default skin
            // Males keep their head; off also repairs a male save that got the UBE head before the female-only rule.
            const bool wearsUbeParts = npc->headParts &&
                std::any_of(npc->headParts, npc->headParts + npc->numHeadParts, Records::UbeMade);
            if (on ? UbeHead() : npc->GetSex() == RE::SEX::kFemale || wearsUbeParts) {
                // The head being left keeps its parts for the switch back; the other head gets its own back, or the
                // race defaults the first time. The hair goes along.
                if (on != wearsUbeParts) Remember(npc, wearsUbeParts);
                auto* hair = SharedHair(npc);
                if (!PutBack(npc, on)) {
                    // Off: the NPC's own race, so a save made in beast form gets the vanilla race defaults back.
                    SwapHeadParts(npc, on ? ube : npc->race);
                    if (!on) {
                        RemoveUbeParts(npc);
                    } else if (auto* eyes = Records::UbeDefaultEyes(ube, npc->GetSex())) {
                        npc->ChangeHeadPart(eyes);  // races without UBE default eyes would keep the vanilla eyes
                    }
                }
                if (hair && SharedHair(npc) != hair) npc->ChangeHeadPart(hair);  // replaces the hair and its extra parts
                if (on) CleanUbeHead(npc);  // also cleans a UBE memory saved before run 16
                if (!on && npc->GetSex() == RE::SEX::kFemale) KeepScarSlot(npc, false);
                SyncFaceTexture(npc, on);
                faceLock.unlock();
                TintSwap::RebuildPlayerLayers(on ? ube : npc->race);
                TintSwap::RegenerateFace();
                ResetFaceMorphs(npc);
                npc->AddChange(RE::TESNPC::ChangeFlags::kFace);  // RaceMenu: MarkChanged(0x800), saves head parts
            }
            if (faceLock.owns_lock()) faceLock.unlock();
            SyncEyes();
            Rebuild3D();
            on ? Figure::Refresh() : Figure::Clear();
            logger::info("BodySwap: UBE {}", on ? "on" : "off");
            return true;
        } catch (const std::exception& e) {
            logger::error("BodySwap: exception in Apply: {}", e.what());
        } catch (...) {
            logger::error("BodySwap: unknown exception in Apply");
        }
        return false;
    }

    std::vector<std::uint8_t> SaveHeadParts(bool ube) {
        const std::scoped_lock lock(g_faceLock);
        Logic::HeadPartMemory memory{g_heads[ube].race, {}};
        for (auto* part : g_heads[ube].parts) memory.parts.push_back(part->GetFormID());
        return Logic::EncodeHeadParts(memory);
    }

    void LoadHeadParts(bool ube, RE::FormID race, std::span<const RE::FormID> parts) {
        const std::scoped_lock lock(g_faceLock);
        auto& memory = g_heads[ube];
        memory = {race, {}};
        for (const auto id : parts) {
            if (auto* part = RE::TESForm::LookupByID<RE::BGSHeadPart>(id)) memory.parts.push_back(part);
        }
        logger::info("BodySwap: {} of {} remembered head parts of the {} head loaded", memory.parts.size(), parts.size(),
                     ube ? "UBE" : "vanilla");
    }

    void ClearHeadParts() {
        const std::scoped_lock lock(g_faceLock);
        g_heads = {};
    }

    void ReapplyForRace() {
        try {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            auto* race = player ? player->GetRace() : nullptr;
            auto* ube = Records::UbeFor(race);
            if (!Records::Enabled() || !npc || !ube) return;
            std::unique_lock faceLock(g_faceLock);  // through SyncFaceTexture, not across RemapAfterLoad
            npc->skin = Records::UbeSkin();
            if (!UbeHead()) {  // male: body only
                faceLock.unlock();
                Rebuild3D();
                logger::info("BodySwap: UBE body reapplied for {}", race->GetFormEditorID());
                return;
            }

            // Only parts the new race cannot use (e.g. eyes on becoming a vampire) take the UBE race's
            // default; head mesh and eyes must list the UBE race, other parts the vanilla or the UBE race. UBE races are never
            // swapped by TintSwap, so their face data is read directly.
            auto* face = ube->faceRelatedData[npc->GetSex()];
            std::vector<RE::BGSHeadPart*> defaults;
            if (face && face->headParts) {
                for (auto* part : *face->headParts)
                    if (part) defaults.push_back(part);
            }
            const auto isEyes = [](const RE::BGSHeadPart* p) { return p->type.get() == RE::BGSHeadPart::HeadPartType::kEyes; };
            if (std::ranges::none_of(defaults, isEyes)) {
                if (auto* eyes = Records::UbeDefaultEyes(ube, npc->GetSex())) defaults.push_back(eyes);
            }
            std::vector<Logic::HeadPartRef> current;
            // A custom race (DaedraSeducerRace -> 00UBE_NordRace) is offered the parts of the UBE race's vanilla
            // counterpart (NordRace); for a vanilla race the counterpart is the race itself.
            const auto* counterpart = Records::VanillaFor(ube);
            for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) {
                auto* part = npc->headParts[i];
                if (!part) continue;
                const auto* valid = part->validRaces;
                // Head mesh and eyes must belong to the UBE race: Records adds the vanilla race to UBE lists,
                // so "lists the vanilla race" would accept the vanilla defaults RaceMenu installs on a race change.
                // Compatible foreign eyes (Spec C) stay too. Base-game eyes are not in that set (STATUS.md item 39):
                // they take the UBE default as before.
                const bool usable = Logic::ValidAfterRaceSwitch(
                    {.type = part->type.underlying(),
                     .hasList = valid != nullptr,
                     .listsUbe = valid && valid->HasForm(ube),
                     .listsRace = valid && valid->HasForm(race),
                     .listsCounterpart = valid && counterpart && valid->HasForm(counterpart),
                     .ubeCompatible = part->type.get() == RE::BGSHeadPart::HeadPartType::kEyes && Eyes::UbeCompatible(part),
                     .hasModel = part->GetModel() && *part->GetModel()});
                if (!usable) {
                    logger::info("BodySwap: {} ({:08X}) not valid for {} after the race switch", part->formEditorID.c_str(),
                                 part->GetFormID(), race->GetFormEditorID());
                }
                current.push_back({part->type.underlying(), usable});
            }
            std::vector<std::uint32_t> defaultTypes;
            for (auto* part : defaults) defaultTypes.push_back(part->type.underlying());
            const auto replace = Logic::HeadPartsToReplace(current, defaultTypes);
            for (const auto pos : replace) npc->ChangeHeadPart(defaults[pos]);  // replaces the part of its type
            // A CharGen preset (DS form switch) can bring the vanilla head's scar and mouth along.
            const bool dropped = CleanUbeHead(npc);
            // A race change sets the new vanilla race's face texture.
            if (SyncFaceTexture(npc, true) || !replace.empty() || dropped) npc->AddChange(RE::TESNPC::ChangeFlags::kFace);
            faceLock.unlock();

            // Tints keep their alpha; masks the engine put on vanilla assets move to the UBE race.
            TintSwap::RemapAfterLoad();
            TintSwap::RegenerateFace();
            SyncEyes();
            Rebuild3D();
            logger::info("BodySwap: UBE reapplied for {}, {} head parts replaced", race->GetFormEditorID(), replace.size());
        } catch (const std::exception& e) {
            logger::error("BodySwap: exception in ReapplyForRace: {}", e.what());
        } catch (...) {
            logger::error("BodySwap: unknown exception in ReapplyForRace");
        }
    }

    void ReapplySkin() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* npc = player ? player->GetActorBase() : nullptr;
        if (!npc) return;
        if (!Records::Enabled()) {
            // UBE_AllRace.esp missing: Figure never started, but a save made with UBE on still carries its morphs,
            // and the shared names (PregnancyBelly, ...) would act on the 3BA body. Clear needs no table.
            Figure::Clear();
            return;
        }
        Records::FilterRaceMenu(UbeHead());  // the loaded save or new game decides the lists
        // The loaded save decides which eye mesh compatible parts use; saves from before the face texture sync carry
        // a vanilla face texture in UBE mode. Both run (no short-circuit).
        const bool face = [npc, player] {
            const std::scoped_lock lock(g_faceLock);
            // Saves from before run 16 carry the vanilla head's scar and mouth on the UBE head (not in beast form).
            const bool dropped = UbeHead() && Records::UbeFor(player->GetRace()) && CleanUbeHead(npc);
            if (dropped) npc->AddChange(RE::TESNPC::ChangeFlags::kFace);
            return SyncFaceTexture(npc, UbeHead()) | dropped;
        }();
        if (SyncEyes() | face) Rebuild3D();
        State::IsUBE() ? Figure::Refresh() : Figure::Clear();  // a save made in the other state carries the other morphs
        if (State::IsUBE() && !ArmorSelect::Installed()) {
            // Saved with UBE on, but the armor hooks are unavailable now (e.g. DDNG added): the slider
            // is hidden, so switch the body back instead of leaving the player half UBE.
            logger::error("BodySwap: armor hooks unavailable, switching UBE off");
            if (Apply(false)) {
                RE::SendHUDMessage::ShowHUDMessage("UBE Slider: armor hooks unavailable - UBE body switched off");
            } else {
                logger::error("BodySwap: switching UBE off failed");
            }
            return;
        }
        if (!State::IsUBE()) {
            // npc->skin is not saved: clear a UBE skin left over from a previous save or game.
            if (npc->skin == Records::UbeSkin()) {
                npc->skin = nullptr;
                Rebuild3D();
            }
            return;
        }
        if (!Records::UbeFor(player->GetRace())) return;  // beast form: RaceEvents handles it
        if (npc->skin != Records::UbeSkin()) {
            npc->skin = Records::UbeSkin();
            Rebuild3D();
        }
    }

    void RegisterPapyrus() {
        const bool ok = SKSE::GetPapyrusInterface()->Register([](RE::BSScript::IVirtualMachine* vm) {
            vm->RegisterFunction("SetUBE"sv, "UBESlider"sv, SetUBE);
            vm->RegisterFunction("IsUBE"sv, "UBESlider"sv, IsUBE);
            vm->RegisterFunction("IsSupported"sv, "UBESlider"sv, IsSupported);
            vm->RegisterFunction("KeepOneSlider"sv, "UBESlider"sv, KeepOneSlider);
            return true;
        });
        if (!ok) logger::error("BodySwap: Papyrus registration failed");
    }
}

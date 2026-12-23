#include "TintSwap.h"

#include "BodySwap.h"
#include "Hook.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <format>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace UBEComp::TintSwap {

    namespace {
        using FaceData = RE::TESRace::FaceRelatedData;

        // The swap of a vanilla race's faceRelatedData[sex] to the UBE race's pointer. Two holders: the open
        // RaceSexMenu (rule 2) and face-data site 2 while its callee runs (rule 1). The menu sink runs on the
        // UI thread, BodySwap on the Papyrus VM, the listener on the main thread and site 2 possibly on loader
        // threads, so one record under one lock. The lock guards only reads and writes of the record and the
        // slot; lookups, engine calls and logging happen outside it. The slot gets its
        // original pointer back when no holder is left; the original is recorded once, never re-read from
        // a swapped slot.
        struct Swap {
            RE::TESRace* race = nullptr;
            RE::SEX sex = RE::SEX::kMale;
            FaceData* original = nullptr;
            bool menu = false;  // held by the open RaceSexMenu
            int calls = 0;      // site 2 callees running
        };
        std::mutex g_lock;
        Swap g_swap;
        bool g_menuOpen = false;
        // Face data site 1 installed (AE only). Without it the engine builds the face from the vanilla data,
        // so moving masks to UBE assets would leave the player half switched: TintSwap stays off entirely.
        // Written once at kDataLoaded before any reader runs.
        bool g_active = false;

        // g_lock held. False if another race or sex is swapped.
        bool HoldLocked(RE::TESRace* race, RE::SEX sex, FaceData* ube) {
            if (!g_swap.race) {
                g_swap = {race, sex, race->faceRelatedData[sex]};
            } else if (g_swap.race != race || g_swap.sex != sex) {
                return false;
            }
            race->faceRelatedData[sex] = ube;
            return true;
        }

        // g_lock held.
        void ReleaseLocked() {
            if (!g_swap.race || g_swap.menu || g_swap.calls > 0) return;
            g_swap.race->faceRelatedData[g_swap.sex] = g_swap.original;
            g_swap = {};
        }

        // The race's own face data, also while it is swapped (rule 3).
        FaceData* RealFace(RE::TESRace* race, RE::SEX sex) {
            std::scoped_lock lock(g_lock);
            return g_swap.race == race && g_swap.sex == sex ? g_swap.original : race->faceRelatedData[sex];
        }

        RE::TESNPC* PlayerBase() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player ? player->GetActorBase() : nullptr;
        }

        // UBE face data for the player's base `npc` in UBE mode; nullptr if there is none.
        FaceData* UbeFace(RE::TESNPC* npc, RE::SEX sex) {
            if (sex >= RE::SEX::kTotal || !npc->race || !BodySwap::UbeHead()) return nullptr;
            auto* ube = Records::UbeFor(npc->race);
            return ube ? ube->faceRelatedData[sex] : nullptr;
        }

        const char* Name(RE::TESRace* race) { return race ? race->GetFormEditorID() : "?"; }

        // The player's tint lists: the base `tintMasks` and, if present, the overlay that
        // PlayerCharacter::GetTintList prefers (engine notes §4). Read directly: CommonLib compiles
        // GetTintList out when VR is enabled, as here. Both are remapped so a toggle survives the engine
        // dropping the overlay; pointer matching makes the second pass a no-op for shared masks.
        std::vector<RE::BSTArray<RE::TintMask*>*> TintLists(RE::PlayerCharacter* player) {
            if (REL::Module::IsVR()) return {};
            std::vector<RE::BSTArray<RE::TintMask*>*> lists{
                &REL::RelocateMemberIfNewer<RE::BSTArray<RE::TintMask*>>(SKSE::RUNTIME_SSE_1_6_629, player, 0xB10, 0xB18)};
            auto* overlay = REL::RelocateMemberIfNewer<RE::BSTArray<RE::TintMask*>*>(SKSE::RUNTIME_SSE_1_6_629, player,
                                                                                      0xB28, 0xB30);
            if (overlay && overlay != lists.front()) lists.push_back(overlay);
            return lists;
        }

        // Diagnostics (engine notes §4, RaceMenu aliasing): the tint asset paths of every race TintSwap maps (vanilla
        // and UBE, both sexes) as loaded. SetNthTintMaskTexturePath writes through a player mask into whichever asset
        // it points at. Written at kDataLoaded; the dumps run on the UI, main and VM threads, so one lock. Lock order:
        // g_moveLock, then g_privLock, then g_diagLock, then g_lock (RealFace), never the reverse.
        struct RecordedAssets {
            RE::TESRace* race = nullptr;
            RE::SEX sex = RE::SEX::kMale;
            std::vector<std::string> paths;
            std::vector<std::string> reported;  // live path last logged as rewritten; empty: none
            std::vector<RE::TESTexture*> files;  // &TintAsset::texture.file per position; null for a null asset
        };
        std::mutex g_diagLock;
        std::vector<RecordedAssets> g_recorded;

        // T4 (STATUS.md item 38): the player's tint masks point at player-owned copies of the race tint assets
        // (Logic::PrivateTextures), so RaceMenu's SetNthTintMaskTexturePath (`mask->texture->str = path`) writes
        // there and not into data every actor of the race shares. The masks are touched from the UI thread (menu
        // sink), the VM (BodySwap) and main-thread tasks (load, close remap, save window).
        // - g_moveLock: every writer of mask->texture (MoveMasks plus PrivatizeMasks in RebuildPlayerLayers and
        //   RemapAfterLoad, the save window) holds it, so a privatize pass never writes back a pointer MoveMasks
        //   changed under it.
        // - g_privLock: the pool, the save window, the keep-alive list and every privatize step.
        // Lock order: g_moveLock, then g_privLock, then g_diagLock, then g_lock (RealFace), never the reverse;
        // DumpMasks is never called with g_privLock held.
        std::mutex g_moveLock;
        std::mutex g_privLock;
        Logic::PrivateTextures g_pool;
        Logic::SaveWindow g_window;
        // Engine notes §10.3: a path read on other threads (face builds, RaceMenu on the VM) keeps its old pool entry
        // alive when it is replaced, so a reader holding the old pointer never sees it freed. One reference per
        // distinct string, so it stays small (one per path the player's masks or the restored assets ever had).
        std::vector<RE::BSFixedString> g_keepAlive;

        // FaceRelatedData::TintAsset::TintLayer::SkinTone (TINP), same numbering as TintMask::Type.
        constexpr std::array<std::string_view, 15> kTintTypes{"none",  "lips",       "cheeks",      "eyeliner", "upper socket",
                                                              "lower socket", "skin tone", "paint", "laugh lines",
                                                              "lower cheeks", "nose",      "chin",  "neck",
                                                              "forehead",     "dirt"};
        std::string_view TintTypeName(std::uint32_t type) { return type < kTintTypes.size() ? kTintTypes[type] : "?"; }

        const char* SexName(RE::SEX sex) { return sex == RE::SEX::kFemale ? "female" : "male"; }

        // Copies: the engine's strings change under us when a path is rewritten.
        std::vector<std::string> AssetPaths(const FaceData* face) {
            std::vector<std::string> out;
            if (!face || !face->tintMasks) return out;
            for (auto* asset : *face->tintMasks) out.emplace_back(asset ? asset->texture.file.textureName.c_str() : "");
            return out;
        }

        std::vector<std::string_view> Views(const std::vector<std::string>& strings) {
            return {strings.begin(), strings.end()};
        }

        void RecordAssets() {
            std::vector<RE::TESRace*> races;
            for (auto* race : Records::MappedRaces()) {
                for (auto* r : {race, Records::UbeFor(race)}) {
                    if (r && std::ranges::find(races, r) == races.end()) races.push_back(r);
                }
            }
            std::scoped_lock lock(g_diagLock);
            g_recorded.clear();
            for (auto* race : races) {
                for (const auto sex : {RE::SEX::kMale, RE::SEX::kFemale}) {
                    auto* face = RealFace(race, sex);
                    const auto paths = AssetPaths(face);
                    if (paths.empty()) continue;
                    std::vector<RE::TESTexture*> files;
                    for (auto* asset : *face->tintMasks) files.push_back(asset ? &asset->texture.file : nullptr);
                    g_recorded.push_back({race, sex, paths, std::vector<std::string>(paths.size()), std::move(files)});
                }
            }
            logger::info("TintSwap: tint asset paths recorded for {} races ({} lists)", races.size(), g_recorded.size());
        }

        // Logs each race tint asset whose path differs from the one recorded at data load, once per new path.
        void CheckAssetPaths() {
            std::scoped_lock lock(g_diagLock);
            for (auto& rec : g_recorded) {
                auto* face = RealFace(rec.race, rec.sex);
                const auto live = AssetPaths(face);
                const auto rewritten = Logic::RewrittenAssets(Views(rec.paths), Views(live));
                for (std::size_t k = 0; k < rec.reported.size(); ++k) {
                    if (std::ranges::find(rewritten, k) == rewritten.end()) {
                        rec.reported[k].clear();  // back to the recorded path: a later rewrite is logged again
                    } else if (rec.reported[k] != live[k]) {
                        rec.reported[k] = live[k];
                        const auto* asset = (*face->tintMasks)[static_cast<std::uint32_t>(k)];
                        logger::warn("TintSwap: asset path rewritten: {} idx {} {} -> {} ({}, slot {})", Name(rec.race),
                                     asset ? asset->texture.index : 0, rec.paths[k], live[k], SexName(rec.sex), k);
                    }
                }
            }
        }

        // The race asset a mask's texture stands for: a private texture's origin, anything else itself. Takes
        // g_privLock: never call it with g_privLock held.
        const RE::TESTexture* Resolved(const RE::TESTexture* texture, bool& isPrivate) {
            std::scoped_lock lock(g_privLock);
            isPrivate = g_pool.IsPrivate(texture);
            return static_cast<const RE::TESTexture*>(g_pool.Resolve(texture));
        }

        // "vanilla[k] tini N paint", "ube[k] ..." or "foreign": the asset of the player's race or its UBE race the
        // mask points at; a private texture as "private(ube[k]) tini N paint" after its origin.
        std::string Owner(const RE::TESTexture* texture, const FaceData* vanilla, const FaceData* ube) {
            bool isPrivate = false;
            const auto* origin = Resolved(texture, isPrivate);
            const auto wrap = [&](const std::string& label) { return isPrivate ? std::format("private({})", label) : label; };
            for (const auto& [face, label] : {std::pair{vanilla, "vanilla"}, std::pair{ube, "ube"}}) {
                if (!face || !face->tintMasks) continue;
                for (std::uint32_t k = 0; k < face->tintMasks->size(); ++k) {
                    const auto* asset = (*face->tintMasks)[k];
                    if (asset && origin == &asset->texture.file) {
                        return std::format("{} tini {} {}", wrap(std::format("{}[{}]", label, k)), asset->texture.index,
                                           TintTypeName(asset->texture.skinTone.underlying()));
                    }
                }
            }
            return wrap("foreign");
        }

        // One line per player tint mask (alpha > 0 at info, the rest at debug), then the race asset check.
        void DumpMasks(const char* when) {
            try {
                auto* player = RE::PlayerCharacter::GetSingleton();
                auto* npc = PlayerBase();
                if (!player || !npc || npc->GetSex() >= RE::SEX::kTotal) return;
                const auto sex = npc->GetSex();
                auto* ubeRace = Records::UbeFor(npc->race);
                auto* vanilla = npc->race ? RealFace(npc->race, sex) : nullptr;
                auto* ube = ubeRace ? RealFace(ubeRace, sex) : nullptr;
                const auto lists = TintLists(player);
                logger::info("TintSwap: tint masks {} ({}, {} lists; alpha 0 at debug level)", when, Name(npc->race),
                             lists.size());
                for (std::size_t l = 0; l < lists.size(); ++l) {
                    const auto& list = *lists[l];
                    for (std::uint32_t i = 0; i < list.size(); ++i) {
                        const auto* mask = list[i];
                        if (!mask) {
                            logger::debug("TintSwap:   list {} mask {}: null", l, i);
                            continue;
                        }
                        const auto line = std::format(
                            "TintSwap:   list {} mask {}: type {} alpha {:.2f} colour #{:02X}{:02X}{:02X} {} {}", l, i,
                            TintTypeName(mask->type.underlying()), mask->alpha, mask->color.red, mask->color.green,
                            mask->color.blue, mask->texture ? mask->texture->textureName.c_str() : "<no texture>",
                            Owner(mask->texture, vanilla, ube));
                        if (mask->alpha > 0.0f) {
                            logger::info("{}", line);
                        } else {
                            logger::debug("{}", line);
                        }
                    }
                }
                CheckAssetPaths();
            } catch (const std::exception& e) {
                logger::error("TintSwap: exception in DumpMasks: {}", e.what());
            } catch (...) {
                logger::error("TintSwap: unknown exception in DumpMasks");
            }
        }

        // Site 1 (RaceSwapper's GetFaceRelatedDataHook): the engine computes
        // r14 = npc->race->faceRelatedData[GetSex(npc)] inline. The call to GetSex becomes a call to this
        // thunk, which returns the face data in rax, and `mov r14,rax` + NOPs replace the indexed load.
        struct FaceSite1 {
            static FaceData* thunk(RE::TESNPC* npc) {
                const auto sex = getSex(npc);  // the engine's own call: 0, 1, or -1 for a non-NPC form
                try {
                    if (sex == 0 || sex == 1) {
                        if (npc == PlayerBase()) {
                            if (auto* ube = UbeFace(npc, static_cast<RE::SEX>(sex))) return ube;
                        } else {
                            // Other NPCs never see a swapped slot (menu or site 2): the recorded original.
                            return RealFace(npc->race, static_cast<RE::SEX>(sex));
                        }
                    }
                } catch (...) {
                }
                // The replaced load, including the engine's unchecked index (the jz before the site
                // guarantees a race).
                return (&npc->race->faceRelatedData[0])[sex];
            }
            static inline std::int32_t (*getSex)(RE::TESNPC*) = nullptr;
        };

        // Site 2 (RaceSwapper's GetFaceRelatedDataHook2): the callee reads race->faceRelatedData[sex]
        // itself, so the slot is swapped while it runs. Signature from RaceSwapper; the fourth argument
        // is only dereferenced after it compared equal to the player's base.
        bool HoldForCall(RE::TESNPC* npc) noexcept {
            try {
                if (!npc || npc != PlayerBase()) return false;
                const auto sex = npc->GetSex();
                auto* ube = UbeFace(npc, sex);
                if (!ube) return false;
                std::scoped_lock lock(g_lock);
                if (!HoldLocked(npc->race, sex, ube)) return false;
                ++g_swap.calls;
                return true;
            } catch (...) {
                return false;
            }
        }

        void ReleaseCall() noexcept {
            try {
                std::scoped_lock lock(g_lock);
                --g_swap.calls;
                ReleaseLocked();
            } catch (...) {
            }
        }

        struct FaceSite2 {
            static std::uint64_t thunk(std::uint64_t a, std::uint64_t b, std::uint64_t c, RE::TESNPC* npc) {
                const bool held = HoldForCall(npc);
                const auto result = original(a, b, c, npc);
                if (held) ReleaseCall();
                return result;
            }
            static inline std::uint64_t (*original)(std::uint64_t, std::uint64_t, std::uint64_t, RE::TESNPC*) = nullptr;
        };

        // Callee of the E8 at `site`; read before the write so the thunk never sees a null original.
        std::uintptr_t CallTarget(std::uintptr_t site) {
            return site + 5 + *reinterpret_cast<const std::int32_t*>(site + 1);
        }

        bool InstallSite1() {
            if (!REL::Module::IsAE()) {
                logger::error("TintSwap: face data site 1 is known for AE only");
                return false;
            }
            const auto site = RELOCATION_ID(24226, 24730).address() + REL::VariantOffset(0x8B, 0x5A, 0x8B).offset();
            const std::span<const std::uint8_t, 0x23> code(reinterpret_cast<const std::uint8_t*>(site - 0x13), 0x23);
            if (!Logic::MatchFaceDataSite(code)) {
                logger::error("TintSwap: face data site 1 holds unknown code: {}", Hook::HexDump(code));
                return false;
            }
            FaceSite1::getSex = reinterpret_cast<std::int32_t (*)(RE::TESNPC*)>(CallTarget(site));
            if (!Hook::WriteCallChecked(site, reinterpret_cast<std::uintptr_t>(&FaceSite1::thunk), "FaceData1")) {
                return false;
            }
            // Between the two writes the old load would index with a pointer; at kDataLoaded no actor's
            // face is built yet (RaceSwapper patches the same way).
            constexpr std::array<std::uint8_t, 11> tail{0x49, 0x89, 0xC6,  // mov r14,rax
                                                        0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90, 0x90};
            REL::safe_write(site + 5, tail.data(), tail.size());
            return true;
        }

        bool InstallSite2() {
            const auto site = RELOCATION_ID(26258, 26837).address() + REL::VariantOffset(0x95, 0x7D, 0x95).offset();
            if (*reinterpret_cast<const std::uint8_t*>(site) == 0xE8) {
                FaceSite2::original = reinterpret_cast<decltype(FaceSite2::original)>(CallTarget(site));
            }
            return Hook::WriteCallChecked(site, reinterpret_cast<std::uintptr_t>(&FaceSite2::thunk), "FaceData2") != 0;
        }

        // Drops the menu's hold; true if it had one. Does not touch g_menuOpen.
        bool ReleaseMenu() {
            std::scoped_lock lock(g_lock);
            if (!g_swap.menu) return false;
            g_swap.menu = false;
            ReleaseLocked();
            return true;
        }

        // Rule 2: RaceMenu's lists (tints, hair, brows) read the vanilla race's face data. Only while the
        // menu is open: checked under the lock, so a close in between cannot leave the swap active.
        void SwapForMenu() {
            auto* npc = PlayerBase();
            if (!npc || !npc->race) return;
            const auto sex = npc->GetSex();
            auto* ube = UbeFace(npc, sex);
            // The menu reads the swapped tint assets in parallel to the player's tint lists; after a race
            // change in the menu the engine built them for the vanilla race (crash 2026-11-06).
            std::vector<std::size_t> listSizes;
            if (auto* player = RE::PlayerCharacter::GetSingleton()) {
                for (auto* list : TintLists(player)) listSizes.push_back(list->size());
            }
            const std::size_t ubeAssets = ube && ube->tintMasks ? ube->tintMasks->size() : 0;
            const bool fits = Logic::MenuSwapFits(listSizes, ubeAssets);
            enum class Result { Closed, NoUbe, Unfit, Busy, Swapped } result;
            RE::TESRace* busy = nullptr;
            {
                std::scoped_lock lock(g_lock);
                g_swap.menu = false;  // restore before every new swap
                ReleaseLocked();
                if (!g_menuOpen) {
                    result = Result::Closed;
                } else if (!ube) {
                    result = Result::NoUbe;
                } else if (!fits) {
                    result = Result::Unfit;
                } else if (!HoldLocked(npc->race, sex, ube)) {
                    result = Result::Busy;
                    busy = g_swap.race;
                } else {
                    g_swap.menu = true;
                    result = Result::Swapped;
                }
            }
            if (result == Result::NoUbe) {
                logger::warn("TintSwap: no UBE face data for {}, RaceMenu lists unchanged", Name(npc->race));
            } else if (result == Result::Unfit) {
                logger::warn("TintSwap: player tint list built for {} ({} masks), UBE race has {} tint assets; RaceMenu "
                             "lists stay vanilla",
                             Name(npc->race), listSizes.empty() ? 0 : *std::ranges::min_element(listSizes), ubeAssets);
            } else if (result == Result::Busy) {
                logger::warn("TintSwap: face data of {} still swapped, RaceMenu lists unchanged", Name(busy));
            } else if (result == Result::Swapped) {
                logger::info("TintSwap: RaceMenu shows the UBE face data for {}", Name(npc->race));
            }
        }

        void PrivatizeMasks(const char* when);  // below, with the T4 pool
        void RestorePaints();                   // below, with RedirectPaints

        struct MenuSink final : RE::BSTEventSink<RE::MenuOpenCloseEvent> {
            RE::BSEventNotifyControl ProcessEvent(const RE::MenuOpenCloseEvent* e,
                                                  RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override {
                try {
                    if (e && e->menuName == RE::RaceSexMenu::MENU_NAME) {
                        if (!e->opening) {
                            RestorePaints();  // first: RaceMenu's script reads the paths once the menu is closed
                            RestoreMenuSwap();  // also clears g_menuOpen
                            if (BodySwap::UbeHead()) {
                                DumpMasks("at RaceMenu close");
                                // The menu shows the vanilla assets whenever the player's list was built for
                                // the vanilla race (SwapForMenu "unfit"); a tint edit then puts a vanilla asset on
                                // the UBE head. Masks on vanilla assets move back, masks on UBE assets stay. On the
                                // main thread, like the load remap; UbeHead is checked again there.
                                SKSE::GetTaskInterface()->AddTask([] {
                                    try {
                                        if (!BodySwap::UbeHead()) return;
                                        logger::info("TintSwap: remap after RaceMenu close");
                                        RemapAfterLoad();
                                        RegenerateFace();
                                    } catch (...) {
                                        logger::error("TintSwap: exception in the remap after RaceMenu close");
                                    }
                                });
                            } else if (auto* npc = PlayerBase(); npc && Records::UbeFor(npc->race)) {
                                // Vanilla head: RaceMenu may have written UBE makeup paths into the race's assets
                                // (UBE switched off in the menu, run 14 DS-4a). The privatize pass moves them into
                                // the private textures and gives the assets their own paths back.
                                SKSE::GetTaskInterface()->AddTask([] {
                                    try {
                                        if (BodySwap::UbeHead()) return;
                                        {
                                            std::scoped_lock moving(g_moveLock);
                                            PrivatizeMasks("after RaceMenu close");
                                        }
                                        RegenerateFace();
                                    } catch (...) {
                                        logger::error("TintSwap: exception in the privatize pass after RaceMenu close");
                                    }
                                });
                            }
                        } else {
                            {
                                std::scoped_lock lock(g_lock);
                                g_menuOpen = true;
                            }
                            if (BodySwap::UbeHead()) {
                                SwapForMenu();
                                DumpMasks("at RaceMenu open");
                            }
                        }
                    }
                } catch (const std::exception& ex) {
                    logger::error("TintSwap: exception in menu sink: {}", ex.what());
                } catch (...) {
                    logger::error("TintSwap: unknown exception in menu sink");
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        // Rules 3/4: each player tint mask on an asset of `from` moves to the asset of `to` of the same mask type
        // (ordinary layers) or the same TintLayer index and type (Paint, Dirt, none); visible Paint and none-type
        // layers stay (Logic::PlanTintMoves). Unexpected data leaves every mask untouched.
        void MoveMasks(RE::TESRace* from, RE::TESRace* to, RE::SEX sex, bool clearNonSkin) {
            // Callers run on the main thread (load, menu close) and the VM (race switch, toggle) and hold g_moveLock:
            // one move at a time, never beside a privatize pass or the save window. Lock order: g_moveLock, then
            // g_privLock (Resolve, Owner), then g_diagLock (DumpMasks), then g_lock (RealFace).
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto lists = player ? TintLists(player) : std::vector<RE::BSTArray<RE::TintMask*>*>{};
            auto* fromFace = RealFace(from, sex);
            auto* toFace = RealFace(to, sex);
            if (lists.empty() || !fromFace || !toFace || !fromFace->tintMasks || !toFace->tintMasks) {
                logger::warn("TintSwap: tint lists missing ({} -> {}), tints untouched", Name(from), Name(to));
                return;
            }
            const auto& fromAssets = *fromFace->tintMasks;
            const auto& toAssets = *toFace->tintMasks;
            // Index and mask type (TINP) per asset.
            const auto keys = [](const RE::BSTArray<FaceData::TintAsset*>& assets) {
                std::vector<Logic::TintAssetRef> out;
                for (auto* asset : assets) {
                    if (!asset) return std::optional<std::vector<Logic::TintAssetRef>>{};
                    out.push_back({asset->texture.index, static_cast<Logic::TintType>(asset->texture.skinTone.underlying())});
                }
                return std::optional(std::move(out));
            };
            const auto fromKeys = keys(fromAssets);
            const auto toKeys = keys(toAssets);
            if (!fromKeys || !toKeys) {
                logger::warn("TintSwap: null tint asset in {}, tints untouched", Name(fromKeys ? to : from));
                return;
            }

            std::vector<const void*> fromTextures;
            for (auto* asset : fromAssets) fromTextures.push_back(&asset->texture.file);

            int moved = 0, kept = 0, otherType = 0, designs = 0, foreign = 0;
            for (auto* list : lists) {
                std::vector<Logic::TintMaskRef> refs(list->size());
                {
                    // A private texture counts as its origin, else a privatized mask would never be "from" its race.
                    // A moved mask points at the race asset until PrivatizeMasks adopts it again (path copied).
                    std::scoped_lock lock(g_privLock);
                    for (std::uint32_t i = 0; i < list->size(); ++i) {
                        auto* mask = (*list)[i];
                        if (!mask) continue;
                        refs[i] = {Logic::TintSlot(g_pool.Resolve(mask->texture), fromTextures),
                                   static_cast<Logic::TintType>(mask->type.underlying()), mask->alpha};
                    }
                }

                const auto plan = Logic::PlanTintMoves(refs, *fromKeys, *toKeys, clearNonSkin);
                for (std::uint32_t i = 0; i < list->size(); ++i) {
                    auto* mask = (*list)[i];
                    if (!refs[i].slot) {
                        ++foreign;
                        continue;
                    }
                    const auto& source = (*fromKeys)[*refs[i].slot];
                    const auto type = TintTypeName(static_cast<std::uint32_t>(source.type));
                    if (plan[i].to) {
                        mask->texture = &toAssets[static_cast<std::uint32_t>(*plan[i].to)]->texture.file;
                        ++moved;
                    } else if (plan[i].kept == Logic::TintKeep::kVisibleDesign) {
                        ++designs;
                        // Index is not content: the target race may hold another design at this index.
                        logger::info("TintSwap: tint index {} ({}, alpha {:.2f}) {} in {}: visible design, not moved",
                                     source.index, type, mask->alpha, plan[i].clear ? "cleared" : "keeps its asset",
                                     Name(from));
                    } else if (plan[i].kept == Logic::TintKeep::kOtherType) {
                        ++otherType;
                        logger::debug("TintSwap: tint index {} ({}) has another mask type in {}", source.index, type,
                                      Name(to));
                    } else {
                        ++kept;
                        logger::debug("TintSwap: tint index {} ({}) has no counterpart in {}", source.index, type,
                                      Name(to));
                    }
                    if (plan[i].clear) mask->alpha = 0.0f;
                }
            }
            logger::info("TintSwap: {} -> {} ({} lists): {} masks moved, {} without counterpart, {} of another type, {} "
                         "visible designs not moved, {} not from {}",
                         Name(from), Name(to), lists.size(), moved, kept, otherType, designs, foreign, Name(from));
            DumpMasks(std::format("after {} -> {}", Name(from), Name(to)).c_str());
        }

        // A player-owned TESTexture for `origin` (a race's TintAsset::texture.file). CommonLib declares TESTexture's
        // virtuals without defining them, so it cannot be constructed in C++. The block comes from the game heap
        // (TES_HEAP_REDEFINE_NEW), takes the engine's vtable pointer from `origin` (a TESTexture member, so exactly that
        // class) and gets its own empty BSFixedString; the path is set by the caller. Never freed: the engine and
        // RaceMenu may hold the pointer.
        RE::TESTexture* MakePrivate(const RE::TESTexture* origin) {
            auto* texture = static_cast<RE::TESTexture*>(RE::malloc(sizeof(RE::TESTexture)));
            if (!texture) return nullptr;
            std::memcpy(static_cast<void*>(texture), static_cast<const void*>(origin), sizeof(void*));
            std::construct_at(&texture->textureName);
            return texture;
        }

        RE::TESTexture* Mutable(const void* texture) { return const_cast<RE::TESTexture*>(static_cast<const RE::TESTexture*>(texture)); }

        // Each mask's texture pointer (null for a null mask), as Logic reads and writes them.
        std::vector<const void*> Textures(const RE::BSTArray<RE::TintMask*>& list) {
            std::vector<const void*> out;
            for (auto* mask : list) out.push_back(mask ? mask->texture : nullptr);
            return out;
        }

        void WriteBack(RE::BSTArray<RE::TintMask*>& list, std::span<const void* const> textures) {
            for (std::uint32_t i = 0; i < list.size() && i < textures.size(); ++i) {
                if (auto* mask = list[i]; mask && mask->texture != textures[i]) mask->texture = Mutable(textures[i]);
            }
        }

        using TintListPtrs = std::vector<RE::BSTArray<RE::TintMask*>*>;

        TintListPtrs PlayerTintLists() {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return player ? TintLists(player) : TintListPtrs{};
        }

        std::vector<std::vector<const void*>> AllTextures(const TintListPtrs& lists) {
            std::vector<std::vector<const void*>> out;
            for (auto* list : lists) out.push_back(Textures(*list));
            return out;
        }

        void WriteBackAll(const TintListPtrs& lists, const std::vector<std::vector<const void*>>& textures) {
            for (std::size_t l = 0; l < lists.size() && l < textures.size(); ++l) WriteBack(*lists[l], textures[l]);
        }

        // g_moveLock and g_privLock held. Closes an open save window (masks back on their private textures, paths
        // untouched); returns how many masks came back.
        std::size_t CloseSaveWindow() {
            if (!g_window.IsOpen()) return 0;
            const auto lists = PlayerTintLists();
            auto textures = AllTextures(lists);
            const auto back = g_window.Close(g_pool, textures);
            WriteBackAll(lists, textures);
            return back;
        }

        // g_privLock held. Replaces a path that other threads may be reading; the old pool entry stays referenced.
        template <class T>
        void SetPath(RE::BSFixedString& field, const T& path) {
            if (!field.empty() && std::ranges::find(g_keepAlive, field) == g_keepAlive.end()) g_keepAlive.push_back(field);
            field = path;
        }

        // T4: every player mask on a race asset moves to its private texture of (list, index), with the asset's
        // current path (that may be RaceMenu's makeup) and the asset as origin; masks already private keep path and
        // origin. Then every recorded race asset gets its data-load path back. Not while RaceSexMenu is open: an
        // in-menu race change rebuilds the list on race assets and RaceMenu writes into them until the close remap.
        // The caller holds g_moveLock (together with its MoveMasks call).
        void PrivatizeMasks(const char* when) {
            if (!g_active) return;
            Logic::PrivatizeCounts counts;
            std::size_t restored = 0, total = 0, lists = 0;
            bool menuOpen = false;
            {
                std::scoped_lock privatizing(g_privLock);
                // A toggle or race change between kSaveGame and the after-save task: the masks get their private
                // textures back first, else this pass would adopt the origins' data-load paths and lose the makeup.
                if (const auto back = CloseSaveWindow()) {
                    logger::info("TintSwap: save window closed before privatize, {} tint masks back on their private "
                                 "textures",
                                 back);
                }
                {
                    std::scoped_lock lock(g_lock);
                    menuOpen = g_menuOpen;
                }
                if (menuOpen) {
                    logger::info("TintSwap: RaceMenu open, tint masks not privatized ({})", when);
                    return;
                }
                const auto tintLists = PlayerTintLists();
                lists = tintLists.size();
                std::scoped_lock diag(g_diagLock);
                std::vector<const void*> raceAssets;
                for (const auto& rec : g_recorded) {
                    for (auto* file : rec.files) {
                        if (file) raceAssets.push_back(file);
                    }
                }
                const auto make = [](const void* origin) -> const void* {
                    return MakePrivate(static_cast<const RE::TESTexture*>(origin));
                };
                const auto copyPath = [](const void* slot, const void* origin) {
                    SetPath(Mutable(slot)->textureName, static_cast<const RE::TESTexture*>(origin)->textureName);
                };
                for (std::size_t l = 0; l < tintLists.size(); ++l) {
                    auto textures = Textures(*tintLists[l]);
                    const auto c = Logic::Privatize(g_pool, l, textures, raceAssets, make, copyPath);
                    WriteBack(*tintLists[l], textures);
                    counts.adopted += c.adopted;
                    counts.kept += c.kept;
                    counts.created += c.created;
                    counts.failed += c.failed;
                }
                total = g_pool.Size();
                // Shared race assets back to their data-load paths: RaceMenu's writes before this pass (load, in-menu
                // race change) live on in the private textures copied above.
                for (auto& rec : g_recorded) {
                    std::vector<std::string> live;
                    for (auto* file : rec.files) live.emplace_back(file ? file->textureName.c_str() : "");
                    for (const auto& r : Logic::AssetsToRestore(Views(rec.paths), Views(live))) {
                        if (!rec.files[r.pos]) continue;
                        SetPath(rec.files[r.pos]->textureName, rec.paths[r.pos].c_str());
                        rec.reported[r.pos].clear();  // a later rewrite is logged again
                        ++restored;
                    }
                }
            }
            logger::info("TintSwap: tint masks privatized {} ({} lists): {} adopted, {} already private, {} private "
                         "textures made ({} in all), {} failed; {} race asset paths restored",
                         when, lists, counts.adopted, counts.kept, counts.created, total, counts.failed, restored);
            if (counts.adopted || restored) DumpMasks(std::format("after privatize {}", when).c_str());
        }

        // Makeup per UBE state (user decision 2026-11-07, replaces spec tint rule 3): [0] the vanilla head, [1] the UBE
        // head. Taken when the toggle leaves a state, put back when it enters it again, kept in the co-save. Lock
        // order: g_moveLock, g_privLock, then g_makeupLock.
        std::mutex g_makeupLock;
        std::array<std::vector<Logic::MakeupLayer>, 2> g_makeup;

        std::uint32_t PackColor(const RE::Color& c) {
            return static_cast<std::uint32_t>(c.red) | static_cast<std::uint32_t>(c.green) << 8 |
                   static_cast<std::uint32_t>(c.blue) << 16 | static_cast<std::uint32_t>(c.alpha) << 24;
        }

        RE::Color UnpackColor(std::uint32_t v) {
            return RE::Color(static_cast<std::uint8_t>(v), static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v >> 16),
                             static_cast<std::uint8_t>(v >> 24));
        }

        std::vector<Logic::TintMaskView> MaskViews(const RE::BSTArray<RE::TintMask*>& list) {
            std::vector<Logic::TintMaskView> out;
            for (auto* mask : list) {
                if (!mask) {
                    out.emplace_back();
                    continue;
                }
                out.push_back({true, static_cast<Logic::TintType>(mask->type.underlying()), PackColor(mask->color), mask->alpha,
                               mask->texture ? std::string(mask->texture->textureName.c_str()) : std::string()});
            }
            return out;
        }

        // The original of a converted paint's path, nullopt for any other path.
        std::optional<std::string> OriginalPaint(std::string_view path) {
            return Logic::PaintRedirect(path, Logic::PaintArea::kFace, false, [](const std::string&) { return false; });
        }

        // g_moveLock held. Remembers the visible layers of the state the toggle leaves, wherever RaceMenu pointed them.
        void TakeMakeup(bool ube) {
            std::vector<Logic::MakeupLayer> stash;
            const auto lists = PlayerTintLists();
            for (std::size_t l = 0; l < lists.size(); ++l) {
                auto layers = Logic::SnapshotMakeup(static_cast<std::uint32_t>(l), MaskViews(*lists[l]));
                for (auto& layer : layers) {  // the co-save keeps originals, never a converted paint
                    if (auto original = OriginalPaint(layer.path)) layer.path = std::move(*original);
                }
                stash.insert(stash.end(), std::make_move_iterator(layers.begin()), std::make_move_iterator(layers.end()));
            }
            logger::info("TintSwap: {} makeup layers of the {} head remembered", stash.size(), ube ? "UBE" : "vanilla");
            std::scoped_lock lock(g_makeupLock);
            g_makeup[ube ? 1 : 0] = std::move(stash);
        }

        // g_moveLock held. Every layer but the skin tone empty. MoveMasks clears only masks on the old race's assets;
        // with RaceMenu open the menu may have put them on the other race's assets (run 14 DS-4a: 33 "not from
        // 00UBE_NordRace", the UBE makeup stayed on the vanilla head).
        std::size_t ClearLayers() {
            std::size_t cleared = 0;
            for (auto* list : PlayerTintLists()) {
                for (auto* mask : *list) {
                    if (!mask || mask->type.underlying() == static_cast<std::uint32_t>(Logic::TintType::kSkinTone) ||
                        !(mask->alpha > 0.0f))
                        continue;
                    mask->alpha = 0.0f;
                    ++cleared;
                }
            }
            return cleared;
        }

        // g_moveLock held, after PrivatizeMasks. Puts back the remembered layers of the state the toggle enters. A path
        // goes into the mask's private texture, or with RaceMenu open into the asset the menu put the mask on: the
        // close pass adopts it and gives the asset its own path back.
        void PutBackMakeup(bool ube) {
            std::vector<Logic::MakeupLayer> stash;
            {
                std::scoped_lock lock(g_makeupLock);
                stash = std::exchange(g_makeup[ube ? 1 : 0], {});
            }
            if (stash.empty()) return;
            bool menuOpen = false;
            {
                std::scoped_lock lock(g_lock);
                menuOpen = g_menuOpen;
            }
            std::size_t back = 0;
            {
                std::scoped_lock privatizing(g_privLock);
                const auto lists = PlayerTintLists();
                for (std::size_t l = 0; l < lists.size(); ++l) {
                    auto& list = *lists[l];
                    for (const auto pos : Logic::RestorableMakeup(stash, static_cast<std::uint32_t>(l), MaskViews(list))) {
                        const auto& layer = stash[pos];
                        auto* mask = list[layer.index];
                        if (!mask->texture || (!menuOpen && !g_pool.IsPrivate(mask->texture))) continue;
                        SetPath(mask->texture->textureName, layer.path.c_str());
                        mask->color = UnpackColor(layer.color);
                        mask->alpha = layer.alpha;
                        ++back;
                    }
                }
            }
            logger::info("TintSwap: {} of {} remembered makeup layers of the {} head put back{}", back, stash.size(),
                         ube ? "UBE" : "vanilla", menuOpen ? " (RaceMenu open)" : "");
            DumpMasks(std::format("after makeup put back ({})", ube ? "UBE" : "vanilla").c_str());
        }
    }  // namespace

    void Install() {
        if (!InstallSite1()) {
            logger::error("TintSwap: disabled, face data site 1 not installed (tints, face data and RaceMenu lists "
                          "stay vanilla)");
            return;
        }
        g_active = true;
        try {
            RecordAssets();  // diagnostics only: a failure must not cost the hooks
        } catch (...) {
            logger::error("TintSwap: exception while recording tint asset paths");
        }
        if (!InstallSite2()) logger::error("TintSwap: face data hook site 2 not installed");
        if (auto* ui = RE::UI::GetSingleton()) {
            static MenuSink sink;
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&sink);
        } else {
            logger::error("TintSwap: no UI, RaceMenu swap not installed");
        }
    }

    void RebuildPlayerLayers(RE::TESRace* target) {
        if (!g_active) return;
        try {
            auto* npc = PlayerBase();
            auto* vanilla = npc ? npc->race : nullptr;
            auto* ube = Records::UbeFor(vanilla);
            if (!target || !ube || (target != vanilla && target != ube)) {
                logger::warn("TintSwap: target {} is neither {} nor its UBE race, tints untouched", Name(target),
                             Name(vanilla));
                return;
            }
            const bool on = target == ube;
            {
                std::scoped_lock moving(g_moveLock);
                TakeMakeup(!on);
                MoveMasks(on ? vanilla : ube, target, npc->GetSex(), true);
                if (const auto cleared = ClearLayers()) {
                    logger::info("TintSwap: {} more layers emptied (not on assets of {})", cleared, Name(on ? vanilla : ube));
                }
                PrivatizeMasks(on ? "after UBE on" : "after UBE off");
                PutBackMakeup(on);
            }
            // Match the menu swap to the new state; SwapForMenu does nothing while the menu is closed.
            if (on) {
                SwapForMenu();
            } else if (ReleaseMenu()) {
                logger::info("TintSwap: RaceMenu face data swap restored");
            }
        } catch (const std::exception& e) {
            logger::error("TintSwap: exception in RebuildPlayerLayers: {}", e.what());
        } catch (...) {
            logger::error("TintSwap: unknown exception in RebuildPlayerLayers");
        }
    }

    void RemapAfterLoad() {
        if (!g_active) return;
        try {
            auto* npc = PlayerBase();
            auto* vanilla = npc ? npc->race : nullptr;
            auto* ube = Records::UbeFor(vanilla);
            if (!ube) {
                logger::info("TintSwap: {} has no UBE race, tints not remapped", Name(vanilla));
                return;
            }
            {
                std::scoped_lock moving(g_moveLock);
                DumpMasks("before remap");
                MoveMasks(vanilla, ube, npc->GetSex(), false);
                PrivatizeMasks("after remap");  // load, race change and the close remap
            }
            // A race switch inside RaceMenu: the swap follows the new race. No-op while the menu is closed.
            SwapForMenu();
        } catch (const std::exception& e) {
            logger::error("TintSwap: exception in RemapAfterLoad: {}", e.what());
        } catch (...) {
            logger::error("TintSwap: unknown exception in RemapAfterLoad");
        }
    }

    void RegenerateFace() {
        if (!g_active) return;
        try {
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            if (!vm) {
                logger::warn("TintSwap: no Papyrus VM, face not regenerated");
                return;
            }
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback;
            if (!vm->DispatchStaticCall("Game"sv, "UpdateTintMaskColors"sv, RE::MakeFunctionArguments(), callback)) {
                logger::warn("TintSwap: Game.UpdateTintMaskColors could not be dispatched");
            }
        } catch (const std::exception& e) {
            logger::error("TintSwap: exception in RegenerateFace: {}", e.what());
        } catch (...) {
            logger::error("TintSwap: unknown exception in RegenerateFace");
        }
    }

    void RestoreMenuSwap() {
        try {
            {
                // Menu closed, game loading or new game: no later SwapForMenu may swap again.
                std::scoped_lock lock(g_lock);
                g_menuOpen = false;
            }
            if (ReleaseMenu()) logger::info("TintSwap: RaceMenu face data swap restored");
        } catch (const std::exception& e) {
            logger::error("TintSwap: exception in RestoreMenuSwap: {}", e.what());
        } catch (...) {
            logger::error("TintSwap: unknown exception in RestoreMenuSwap");
        }
    }

    void ReleaseMenuHold() {
        try {
            if (ReleaseMenu()) logger::info("TintSwap: RaceMenu face data swap released");
        } catch (const std::exception& e) {
            logger::error("TintSwap: exception in ReleaseMenuHold: {}", e.what());
        } catch (...) {
            logger::error("TintSwap: unknown exception in ReleaseMenuHold");
        }
    }

    FaceData* RealFaceData(RE::TESRace* race, RE::SEX sex) { return RealFace(race, sex); }

    namespace {
        // Paints: RaceMenu's script stores every layer's path after its menu closed (SaveTints); until then the layers
        // keep the originals. Milliseconds of steady_clock.
        std::atomic<std::int64_t> g_paintsHold = 0;
        constexpr std::int64_t kPaintsHoldMs = 3000;

        std::int64_t NowMs() {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        struct PaintLayer {
            RE::TESTexture* texture = nullptr;  // private or a race asset: neither is ever freed
            std::string path;
            std::size_t list = 0;
            std::uint32_t index = 0, type = 0;
            bool visible = false;
            std::string want;
        };

        // g_moveLock and g_privLock held: the layers whose path may be written (Logic::PaintWritable).
        std::vector<PaintLayer> PaintLayers() {
            std::vector<PaintLayer> out;
            if (g_window.IsOpen()) return out;
            bool menuOpen = false;
            {
                std::scoped_lock lock(g_lock);
                menuOpen = g_menuOpen;
            }
            const auto lists = PlayerTintLists();
            for (std::size_t l = 0; l < lists.size(); ++l) {
                for (std::uint32_t i = 0; i < lists[l]->size(); ++i) {
                    auto* mask = (*lists[l])[i];
                    if (!mask || !mask->texture ||
                        mask->type.underlying() == static_cast<std::uint32_t>(Logic::TintType::kSkinTone) ||
                        !Logic::PaintWritable(mask->texture->textureName.c_str(), g_pool.IsPrivate(mask->texture), menuOpen) ||
                        std::ranges::find(out, mask->texture, &PaintLayer::texture) != out.end())
                        continue;
                    out.push_back({mask->texture, mask->texture->textureName.c_str(), l, i, mask->type.underlying(),
                                   mask->alpha > 0.0f, {}});
                }
            }
            return out;
        }

        // UI thread, RaceMenu closing.
        void RestorePaints() {
            if (!g_active || !State::GetSettings().paints) return;
            g_paintsHold = NowMs() + kPaintsHoldMs;
            std::size_t restored = 0;
            {
                std::scoped_lock moving(g_moveLock);
                std::scoped_lock privatizing(g_privLock);
                for (const auto& layer : PaintLayers()) {
                    const auto original = OriginalPaint(layer.path);
                    if (!original) continue;
                    SetPath(layer.texture->textureName, original->c_str());
                    ++restored;
                }
            }
            logger::info("TintSwap: {} converted makeup layers back on their originals while RaceMenu saves", restored);
        }
    }

    std::size_t RedirectPaints(bool ube, const std::function<bool(const std::string&)>& exists) {
        if (!g_active || NowMs() < g_paintsHold) return 0;
        // Never waits: the main thread tries again on the next check. Same order as everywhere (g_moveLock, g_privLock).
        const auto collect = [](std::vector<PaintLayer>& layers) {
            std::unique_lock moving(g_moveLock, std::try_to_lock);
            if (!moving) return;
            std::unique_lock privatizing(g_privLock, std::try_to_lock);
            if (privatizing) layers = PaintLayers();
        };
        std::vector<PaintLayer> layers;
        collect(layers);
        // The file lookup runs without a lock.
        std::erase_if(layers, [&](PaintLayer& layer) {
            auto want = Logic::PaintRedirect(layer.path, Logic::PaintArea::kFace, ube && layer.visible, exists);
            if (want) layer.want = std::move(*want);
            return !want;
        });
        if (layers.empty()) return 0;

        std::unique_lock moving(g_moveLock, std::try_to_lock);
        if (!moving) return 0;
        std::unique_lock privatizing(g_privLock, std::try_to_lock);
        if (!privatizing || NowMs() < g_paintsHold) return 0;
        const auto now = PaintLayers();
        std::size_t changed = 0;
        for (const auto& layer : layers) {
            const auto it = std::ranges::find(now, layer.texture, &PaintLayer::texture);
            if (it == now.end() || it->path != layer.path) continue;  // changed meanwhile: the next check sees it
            SetPath(layer.texture->textureName, layer.want.c_str());
            logger::info("TintSwap: paint list {} mask {} ({}) {} -> {}", layer.list, layer.index, TintTypeName(layer.type),
                         layer.path, layer.want);
            ++changed;
        }
        return changed;
    }

    std::vector<std::uint8_t> SaveMakeup(bool ube) {
        std::scoped_lock lock(g_makeupLock);
        return Logic::EncodeMakeup(g_makeup[ube ? 1 : 0]);
    }

    void LoadMakeup(bool ube, std::span<const std::uint8_t> data) {
        auto stash = Logic::DecodeMakeup(data);
        if (!stash) logger::warn("TintSwap: remembered makeup of the {} head unreadable, dropped", ube ? "UBE" : "vanilla");
        std::scoped_lock lock(g_makeupLock);
        g_makeup[ube ? 1 : 0] = stash ? std::move(*stash) : std::vector<Logic::MakeupLayer>{};
        if (!g_makeup[ube ? 1 : 0].empty()) {
            logger::info("TintSwap: {} remembered makeup layers of the {} head loaded", g_makeup[ube ? 1 : 0].size(),
                         ube ? "UBE" : "vanilla");
        }
    }

    void ClearMakeup() {
        std::scoped_lock lock(g_makeupLock);
        for (auto& stash : g_makeup) stash.clear();
    }

    void BeforeSave() {
        if (!g_active) return;
        Logic::SaveWindow::BeginResult begun;
        try {
            std::scoped_lock moving(g_moveLock);
            std::scoped_lock lock(g_privLock);
            const auto lists = PlayerTintLists();
            auto textures = AllTextures(lists);
            begun = g_window.Begin(g_pool, textures);
            if (begun.state == Logic::SaveWindow::Begun::kOpened) WriteBackAll(lists, textures);
        } catch (...) {
            logger::error("TintSwap: exception before the save");
            return;
        }
        if (begun.state == Logic::SaveWindow::Begun::kAlreadyOpen) {
            // A second save before the after-save task: the masks are still on their race assets, and the task already
            // queued brings them back.
            logger::info("TintSwap: save window already open, its after-save task is queued");
            return;
        }
        if (begun.state != Logic::SaveWindow::Begun::kOpened) return;
        const auto onOrigin = begun.onOrigin;
        // Whether the save looks a mask's asset up by pointer is unverified: it gets the race assets it knows. Their
        // paths are the data-load paths in the window; RaceMenu re-applies its own paths on reload.
        logger::info("TintSwap: {} tint masks on their race assets for the save", onOrigin);
        const auto start = std::chrono::steady_clock::now();
        // [I] SKSE sends kSaveGame before the game writes the save (skse64 Hooks_SaveLoad.cpp, SaveGame_Hook), and the
        // game writes the player's change form within that call; the task runs a frame later, so the private textures
        // come back after the save. The face keeps its built tint texture in between.
        try {
            SKSE::GetTaskInterface()->AddTask([start] {
                try {
                    std::size_t back = 0;
                    {
                        std::scoped_lock moving(g_moveLock);
                        std::scoped_lock lock(g_privLock);
                        // Closed already: a load in between (BeforeLoad; RemapAfterLoad privatizes the new masks) or
                        // a privatize pass that closed it first.
                        if (!g_window.IsOpen()) return;
                        back = CloseSaveWindow();
                    }
                    logger::info("TintSwap: {} tint masks back on their private textures after the save ({} ms)", back,
                                 std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start)
                                     .count());
                } catch (...) {
                    logger::error("TintSwap: exception after the save");
                }
            });
        } catch (...) {
            logger::error("TintSwap: after-save task not queued, tint masks stay on their race assets until the next "
                          "remap");
        }
    }

    void BeforeLoad() {
        try {
            std::scoped_lock lock(g_privLock);
            g_window.Drop();
        } catch (...) {
            logger::error("TintSwap: exception in BeforeLoad");
        }
    }
}

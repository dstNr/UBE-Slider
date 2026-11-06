#include "check.h"

#include "Logic.h"

#include <algorithm>
#include <array>

using namespace UBEComp::Logic;

TEST(UbeRaceEditorId_MapsSupportedAndVampire) {
    CHECK(UbeRaceEditorId("NordRace") == std::optional<std::string>("00UBE_NordRace"));
    CHECK(UbeRaceEditorId("DarkElfRaceVampire") == std::optional<std::string>("00UBE_DarkElfRaceVampire"));
    CHECK(!UbeRaceEditorId("KhajiitRace"));
    CHECK(!UbeRaceEditorId("WerewolfBeastRace"));
    CHECK(!UbeRaceEditorId("00UBE_NordRace"));
}

TEST(UbeRaceCandidates_IniThenNameThenMorphRace) {
    using V = std::vector<std::string>;
    // Vanilla rule; MorphRace is not consulted.
    CHECK(UbeRaceCandidates("NordRace", "", "", true) == V{"00UBE_NordRace"});
    // Custom race on a vanilla MorphRace.
    CHECK(UbeRaceCandidates("MyCustomRace", "NordRace", "", true) == V{"00UBE_NordRace"});
    // Vampire variant: the UBE vampire race first, the plain one as fallback.
    CHECK(UbeRaceCandidates("MyCustomRaceVampire", "NordRace", "", true) == V({"00UBE_NordRaceVampire", "00UBE_NordRace"}));
    CHECK(UbeRaceCandidates("MyCustomRaceVAMPIRE", "NordRaceVampire", "", true) == V{"00UBE_NordRaceVampire"});
    // No usable MorphRace.
    CHECK(UbeRaceCandidates("MyCustomRace", "DefaultRace", "", true).empty());
    CHECK(UbeRaceCandidates("MyCustomRace", "", "", true).empty());
    // The ini entry comes first; the rules stay as fallback for a target that does not exist.
    CHECK(UbeRaceCandidates("MyCustomRace", "NordRace", "00UBE_DarkElfRace", true) == V({"00UBE_DarkElfRace", "00UBE_NordRace"}));
    CHECK(UbeRaceCandidates("MyCustomRace", "DefaultRace", "00UBE_DarkElfRace", true) == V{"00UBE_DarkElfRace"});
    // NPC-only races (not playable, no vampire of a playable race) only through the ini.
    CHECK(UbeRaceCandidates("MyNpcRace", "NordRace", "", false).empty());
    CHECK(UbeRaceCandidates("MyNpcRace", "NordRace", "00UBE_NordRace", false) == V{"00UBE_NordRace"});
    CHECK(UbeRaceCandidates("NordRace", "", "", false) == V{"00UBE_NordRace"});
    // "none" excludes, also a vanilla race.
    CHECK(UbeRaceCandidates("MyCustomRace", "NordRace", "None", true).empty());
    CHECK(UbeRaceCandidates("NordRace", "", "none", true).empty());
}

TEST(NormalizeMeshPath_LowerBackslashNoPrefix) {
    CHECK(NormalizeMeshPath("Meshes/Armor/Iron/Cuirass_1.nif") == "armor\\iron\\cuirass_1.nif");
    CHECK(NormalizeMeshPath("armor\\iron\\cuirass_1.nif") == "armor\\iron\\cuirass_1.nif");
}

TEST(PickRedirect_HandMadeBeatsGenerated) {
    const std::string p = "armor\\iron\\cuirass_1.nif";
    auto both = [](const std::string&) { return true; };
    auto genOnly = [](const std::string& s) { return s.starts_with("!ubegen\\"); };
    auto none = [](const std::string&) { return false; };
    CHECK(PickRedirect(p, both) == Redirect::HandMade);
    CHECK(PickRedirect(p, genOnly) == Redirect::Generated);
    CHECK(PickRedirect(p, none) == Redirect::None);
    CHECK(PickRedirect("!ube\\armor\\x.nif", both) == Redirect::None);
    CHECK(PickRedirect("!ubegen\\armor\\x.nif", both) == Redirect::None);
}

TEST(EffectiveSlots_AddsSlot53OnlyWithBodySlot) {
    constexpr std::uint32_t k32 = 1u << 2, k53 = 1u << 23, k33 = 1u << 3;
    CHECK(EffectiveSlots(k32, true) == (k32 | k53));
    CHECK(EffectiveSlots(k32, false) == k32);
    CHECK(EffectiveSlots(k33, true) == k33);
}

TEST(Manifest_RoundTripAndStaleness) {
    std::vector<ManifestEntry> m{{"!ubegen\\armor\\a_1.nif", "armor\\a_1.nif", 100, 200, 1, true, 300, 400},
                                 {"!ubegen\\armor\\b_1.nif", "armor\\b_1.nif", 5, 6, 1, false}};
    const auto back = ParseManifest(FormatManifest(m));
    CHECK(back.size() == 2 && back[0].source == "armor\\a_1.nif" && back[0].ok && !back[1].ok);
    CHECK(back[0].materialSize == 300 && back[0].materialMtime == 400 && back[1].materialSize == 0);
    const auto now = [](std::uint64_t size, std::uint64_t mtime, std::uint32_t version, std::uint64_t matSize = 0,
                        std::uint64_t matMtime = 0) { return ManifestEntry{"", "", size, mtime, version, false, matSize, matMtime}; };
    CHECK(!NeedsConversion(&back[0], now(100, 200, 1, 300, 400)));  // unchanged
    CHECK(NeedsConversion(&back[0], now(101, 200, 1, 300, 400)));   // source changed
    CHECK(NeedsConversion(&back[0], now(100, 200, 2, 300, 400)));   // converter upgraded
    CHECK(NeedsConversion(&back[0], now(100, 200, 1, 300, 401)));   // game mesh repatched (PGPatcher)
    CHECK(NeedsConversion(&back[0], now(100, 200, 1)));             // game mesh gone
    CHECK(!NeedsConversion(&back[1], now(5, 6, 1)));      // failed, source unchanged: no retry loop
    CHECK(NeedsConversion(&back[1], now(5, 7, 1)));       // failed, source changed: retry
    CHECK(NeedsConversion(&back[1], now(5, 6, 2)));       // failed, converter upgraded: the new one may succeed
    CHECK(NeedsConversion(nullptr, now(1, 1, 1)));
    CHECK(ParseManifest("a\tb\t-5\t6\t1\tok\n").empty());  // negative numbers are malformed, not wrapped
    // Converter 16 and older: six fields, no game mesh.
    const auto old = ParseManifest("a\tb\t1\t2\t16\tok\n");
    CHECK(old.size() == 1 && old[0].converterVersion == 16 && old[0].materialSize == 0 && old[0].materialMtime == 0);
    CHECK(ParseManifest("a\tb\t1\t2\t16\tok\t3\n").empty());
    CHECK(ParseManifest("a\tb\t1\t2\t16\tok\t3\tx\n").empty());
}

TEST(StripPgDups_OnlyTheNumberedPrefix) {
    CHECK(StripPgDups("_pgpatcher_dups\\1\\armor\\x\\cuirass_1.nif") == "armor\\x\\cuirass_1.nif");
    CHECK(StripPgDups("_pgpatcher_dups\\12\\armor\\x.nif") == "armor\\x.nif");
    CHECK(StripPgDups("armor\\x\\cuirass_1.nif") == "armor\\x\\cuirass_1.nif");
    CHECK(StripPgDups("_pgpatcher_dups\\a\\armor\\x.nif") == "_pgpatcher_dups\\a\\armor\\x.nif");
    CHECK(StripPgDups("_pgpatcher_dups\\\\armor\\x.nif") == "_pgpatcher_dups\\\\armor\\x.nif");
    CHECK(StripPgDups("_pgpatcher_dups\\1") == "_pgpatcher_dups\\1");
    // A hand-made UBE mesh serves the copies; generated ones stay per copy.
    const std::string dup = "_pgpatcher_dups\\1\\armor\\x.nif";
    CHECK(PickRedirect(dup, [](const std::string& s) { return s == "!ube\\armor\\x.nif"; }) == Redirect::HandMade);
    CHECK(PickRedirect(dup, [&](const std::string& s) { return s == "!ubegen\\" + dup; }) == Redirect::Generated);
    CHECK(PickRedirect(dup, [](const std::string& s) { return s == "!ubegen\\armor\\x.nif"; }) == Redirect::None);
}

TEST(ProjectKey_MatchesGameMeshPaths) {
    CHECK(ProjectKey("meshes\\armor\\Sav'Har Life Hunter", "shlh_cuirass") == "armor\\sav'har life hunter\\shlh_cuirass");
    CHECK(ProjectKeyForMesh("armor\\sav'har life hunter\\shlh_cuirass_1.nif") == "armor\\sav'har life hunter\\shlh_cuirass");
    CHECK(ProjectKeyForMesh("armor\\x\\boots_0.nif") == "armor\\x\\boots");
    CHECK(ProjectKeyForMesh("armor\\x\\ring.nif") == "armor\\x\\ring");
    // Slider sets with a trailing separator in OutputPath (seen in real lists) still match the game path.
    CHECK(ProjectKey("meshes\\coco\\pandora\\", "necklace") == "coco\\pandora\\necklace");
    CHECK(ProjectKey("meshes/coco//pandora/", "necklace") == "coco\\pandora\\necklace");
    CHECK(NormalizeMeshPath("Meshes\\Coco\\\\Pandora\\necklace_1.nif") == "coco\\pandora\\necklace_1.nif");
}

TEST(IsZeroedBuild_Tolerance) {
    const std::vector<ubeconv::Vector3> base{{0, 0, 0}, {1, 1, 1}};
    CHECK(IsZeroedBuild({{0, 0, 0.01f}, {1, 1, 1}}, base, 0.05f));
    CHECK(!IsZeroedBuild({{0, 0, 0.5f}, {1, 1, 1}}, base, 0.05f));
    CHECK(!IsZeroedBuild({{0, 0, 0}}, base, 0.05f));  // different vertex count
}

TEST(IsHeadItem_HeadSlotsWithoutBody) {
    constexpr std::uint32_t k30 = 1u << 0, k31 = 1u << 1, k32 = 1u << 2, k35 = 1u << 5, k43 = 1u << 13;
    CHECK(IsHeadItem(k30 | k31));    // helmet
    CHECK(IsHeadItem(k43));          // ears
    CHECK(!IsHeadItem(k31 | k32));   // hooded robe: body item
    CHECK(!IsHeadItem(k35));         // amulet
}

TEST(Has3BAEvidence_ShapeNameVertexCountOrSlider) {
    CHECK(Has3BAEvidence({{"3BA_Vagina", 10}}, {}));
    CHECK(Has3BAEvidence({{"Body", 18436}}, {}));
    CHECK(Has3BAEvidence({{"Cuirass", 900}}, {"Breasts", "ClitSwell_v2"}));
    CHECK(!Has3BAEvidence({{"CBBE", 13554}}, {"Breasts", "MuscleBack_v2"}));
    CHECK(!Has3BAEvidence({}, {}));
}

TEST(PickProject_BuiltShapesThen3BAThenFirst) {
    const ProjectCandidate vanilla3ba{true, true, {"3BA", "Studded", "StuddedFur", "StuddedShoulder"}};
    const ProjectCandidate cbbe{true, false, {"CBBE", "Studded", "StuddedFur", "StuddedShoulder"}};
    const ProjectCandidate replacer{true, true, {"3BA", "Jacket", "Trousers", "Belt"}};
    // A replacer's 3BA project and 3BA Vanilla's build the same leather armor: the game mesh tells which was built.
    CHECK(PickProject({vanilla3ba, cbbe, replacer}, {"3BA", "jacket", "Trousers", "Belt"}) == std::optional<std::size_t>(2));
    CHECK(PickProject({vanilla3ba, cbbe, replacer}, {"3BA", "Studded", "StuddedFur", "StuddedShoulder"}) == std::optional<std::size_t>(0));
    // No loose game mesh: 3BA ones first, else the first.
    CHECK(PickProject({cbbe, replacer, vanilla3ba}, {}) == std::optional<std::size_t>(1));
    CHECK(PickProject({cbbe}, {}) == std::optional<std::size_t>(0));
    // Missing ShapeData never counts.
    CHECK(PickProject({ProjectCandidate{false, true, replacer.shapes}, vanilla3ba}, {"Jacket"}) == std::optional<std::size_t>(1));
    CHECK(!PickProject({ProjectCandidate{false, true, {}}}, {}).has_value());
}

TEST(MatchDavPatch_BothMovEncodingsAndTail) {
    const std::array<std::uint8_t, 0x17> xbyak{0x4C, 0x89, 0xEA, 0x48, 0x89, 0xE9, 0x48, 0xB8, 0x88, 0x77, 0x66, 0x55,
                                               0x44, 0x33, 0x22, 0x11, 0xFF, 0xD0, 0x90, 0x90, 0x90, 0x90, 0x90};
    CHECK(MatchDavPatch(xbyak) == std::optional<std::uintptr_t>(0x1122334455667788));
    auto other = xbyak;
    const std::array<std::uint8_t, 6> movs8B{0x49, 0x8B, 0xD5, 0x48, 0x8B, 0xCD};
    std::copy(movs8B.begin(), movs8B.end(), other.begin());
    CHECK(MatchDavPatch(other) == std::optional<std::uintptr_t>(0x1122334455667788));
    auto badTail = xbyak;
    badTail[0x16] = 0xCC;
    CHECK(!MatchDavPatch(badTail));
    auto badMov = xbyak;
    badMov[2] = 0xEB;
    CHECK(!MatchDavPatch(badMov));
    auto noTarget = xbyak;
    std::fill(noTarget.begin() + 8, noTarget.begin() + 16, std::uint8_t{0});
    CHECK(!MatchDavPatch(noTarget));
}

TEST(OriginalInitWornBytes_ReproducesEngineBytes) {
    // Engine notes §1, 1.7.104: 24736+0x2F0 at rva 0x3C4370, its call at +0x12 targets rva 0x27EAE0 (ID 17792).
    constexpr std::uintptr_t base = 0x140000000;
    const std::array<std::uint8_t, 0x17> expected{0x44, 0x8b, 0x49, 0x38, 0x41, 0x83, 0xe1, 0x01, 0x48, 0x8b, 0x91, 0x58,
                                                  0x01, 0x00, 0x00, 0x48, 0x8b, 0xcd, 0xe8, 0x59, 0xa7, 0xeb, 0xff};
    CHECK(OriginalInitWornBytes(base + 0x3C4370, base + 0x27EAE0) == std::optional(expected));
    CHECK(!OriginalInitWornBytes(base, base + 0x100000000ull));
}

TEST(MatchFaceDataSite_AcceptsEngineBytesOnly) {
    // Engine notes §4, 1.7.104: 24730+0x5A minus 0x13; the jz and call rel32 are wildcards.
    const std::array<std::uint8_t, 0x23> engine{0x4c, 0x8b, 0xb3, 0x58, 0x01, 0x00, 0x00, 0x4d, 0x85, 0xf6, 0x0f, 0x84,
                                                0x34, 0x01, 0x00, 0x00, 0x48, 0x8b, 0xcb, 0xe8, 0x91, 0xc4, 0xfe, 0xff,
                                                0x48, 0x63, 0xc8, 0x4d, 0x8b, 0xb4, 0xce, 0xa8, 0x04, 0x00, 0x00};
    CHECK(MatchFaceDataSite(engine));
    auto otherRel = engine;
    otherRel[0x14] = 0x00;
    CHECK(MatchFaceDataSite(otherRel));
    auto patched = engine;  // RaceSwapper's patch: call; mov r14,rax; nop
    patched[0x18] = 0x49;
    patched[0x19] = 0x89;
    patched[0x1A] = 0xC6;
    CHECK(!MatchFaceDataSite(patched));
    auto otherReg = engine;  // mov rcx,rsi: the callee would not get the NPC
    otherReg[0x12] = 0xCE;
    CHECK(!MatchFaceDataSite(otherReg));
}

TEST(PlanTintMoves_ByIndexSkinToneKeepsAlpha) {
    using enum TintType;
    const std::array<TintAssetRef, 4> from{{{24, kLips}, {26, kSkinTone}, {54, kDirt}, {1214, kPaint}}};
    const std::array<TintAssetRef, 5> to{{{26, kSkinTone}, {24, kLips}, {1214, kPaint}, {1214, kPaint}, {99, kNone}}};
    const std::array<TintMaskRef, 6> masks{
        {{0, kLips, 1.0f}, {1, kSkinTone, 1.0f}, {2, kDirt, 0.5f}, {3, kPaint, 0.0f}, {std::nullopt, kNone, 0.0f}, {9, kNone, 0.0f}}};
    const auto p = PlanTintMoves(masks, from, to, true);
    CHECK(p.size() == masks.size());
    CHECK(p[0].to == std::optional<std::size_t>(1) && p[0].clear);
    CHECK(p[1].to == std::optional<std::size_t>(0) && !p[1].clear);  // skin tone keeps colour and alpha
    CHECK(!p[2].to && p[2].clear);                                    // no counterpart: pointer stays, layer empty
    CHECK(!p[3].to && p[3].clear);                                    // index twice in the target: ambiguous
    CHECK(!p[4].to && !p[4].clear);                                   // not from the old race: untouched
    CHECK(!p[5].to && !p[5].clear);                                   // slot out of range: untouched
    const auto load = PlanTintMoves(masks, from, to, false);
    CHECK(load[0].to == std::optional<std::size_t>(1) && !load[0].clear);
    CHECK(!load[2].to && !load[2].clear);
}

TEST(PlanTintMoves_SecondPassIsNoOp) {
    // The remap after RaceMenu closes runs on top of the load remap: masks already on UBE assets stay.
    using enum TintType;
    const std::array<TintAssetRef, 4> from{{{24, kLips}, {26, kSkinTone}, {54, kDirt}, {70, kNone}}};
    const std::array<TintAssetRef, 3> to{{{26, kSkinTone}, {24, kLips}, {70, kNone}}};
    std::array<TintMaskRef, 5> masks{
        {{0, kLips, 1.0f}, {1, kSkinTone, 1.0f}, {2, kDirt, 0.0f}, {3, kNone, 0.0f}, {std::nullopt, kNone, 0.0f}}};
    const auto first = PlanTintMoves(masks, from, to, false);
    CHECK(first[0].to && first[1].to && !first[2].to && first[3].to);
    // A moved mask points at a UBE asset now, which the vanilla pass sees as foreign.
    for (std::size_t i = 0; i < masks.size(); ++i) {
        if (first[i].to) masks[i].slot.reset();
    }
    const auto second = PlanTintMoves(masks, from, to, false);
    CHECK(second.size() == masks.size());
    CHECK(std::ranges::all_of(second, [](const TintMove& m) { return !m.to && !m.clear; }));
}

TEST(PlanTintMoves_TypeMismatchDoesNotMove) {
    // Run 12: vanilla 70 (BothiahTattoo_01, no mask type) against COR 70 (Warpaint_Female_16, Paint).
    using enum TintType;
    const std::array<TintAssetRef, 1> from{{{70, kNone}}};
    const std::array<TintAssetRef, 1> to{{{70, kPaint}}};
    const std::array<TintMaskRef, 1> masks{{{0, kNone, 0.0f}}};
    const auto load = PlanTintMoves(masks, from, to, false);
    CHECK(!load[0].to && !load[0].clear && load[0].kept == TintKeep::kOtherType);
    const auto toggle = PlanTintMoves(masks, from, to, true);
    CHECK(!toggle[0].to && toggle[0].clear);
}

TEST(PlanTintMoves_VisiblePaintKeepsDesign) {
    // The same index holds another design in the UBE race (FemaleHeadWarPaint_01 -> Warpaint_Female_01).
    using enum TintType;
    const std::array<TintAssetRef, 3> from{{{44, kPaint}, {73, kNone}, {26, kSkinTone}}};
    const std::array<TintAssetRef, 3> to{{{26, kSkinTone}, {44, kPaint}, {73, kNone}}};
    const std::array<TintMaskRef, 3> masks{{{0, kPaint, 0.8f}, {1, kNone, 0.5f}, {2, kSkinTone, 1.0f}}};
    const auto load = PlanTintMoves(masks, from, to, false);  // load: the visible design keeps its pointer
    CHECK(!load[0].to && !load[0].clear && load[0].kept == TintKeep::kVisibleDesign);
    CHECK(!load[1].to && !load[1].clear && load[1].kept == TintKeep::kVisibleDesign);
    CHECK(load[2].to == std::optional<std::size_t>(0) && !load[2].clear);  // a visible skin tone moves
    const auto toggle = PlanTintMoves(masks, from, to, true);  // toggle: cleared instead
    CHECK(!toggle[0].to && toggle[0].clear);
    CHECK(!toggle[1].to && toggle[1].clear);
    CHECK(toggle[2].to == std::optional<std::size_t>(0) && !toggle[2].clear);
}

TEST(PlanTintMoves_InvisiblePaintMoves) {
    using enum TintType;
    const std::array<TintAssetRef, 2> from{{{44, kPaint}, {73, kNone}}};
    const std::array<TintAssetRef, 2> to{{{73, kNone}, {44, kPaint}}};
    const std::array<TintMaskRef, 2> masks{{{0, kPaint, 0.0f}, {1, kNone, 0.0f}}};
    const auto load = PlanTintMoves(masks, from, to, false);
    CHECK(load[0].to == std::optional<std::size_t>(1) && !load[0].clear && load[0].kept == TintKeep::kNone);
    CHECK(load[1].to == std::optional<std::size_t>(0) && !load[1].clear);
    const auto toggle = PlanTintMoves(masks, from, to, true);
    CHECK(toggle[0].to == std::optional<std::size_t>(1) && toggle[0].clear);
}

TEST(RewrittenAssets_FlagsChangedPathsOnly) {
    using V = std::vector<std::size_t>;
    const std::array<std::string_view, 4> recorded{"Actors\\Character\\Character Assets\\TintMasks\\FemaleHeadDirt_01.dds",
                                                   "actors\\character\\a.dds", "!COR\\Warpaints\\Warpaint_Female_17.dds", ""};
    // Case and slash differences name the same file.
    const std::array<std::string_view, 4> same{"actors/character/character assets/tintmasks/femaleheaddirt_01.dds",
                                               "ACTORS\\CHARACTER\\A.DDS", "!cor/warpaints/warpaint_female_17.dds", ""};
    CHECK(RewrittenAssets(recorded, same).empty());
    // RaceMenu's LoadTints wrote a vanilla path through a mask into the UBE asset; an empty path got one.
    const std::array<std::string_view, 4> rewritten{"actors\\character\\character assets\\tintmasks\\femaleheaddirt_01.dds",
                                                    "actors\\character\\a.dds",
                                                    "Actors\\Character\\Character Assets\\TintMasks\\BlackBloodTattoo_02.dds",
                                                    "x.dds"};
    CHECK(RewrittenAssets(recorded, rewritten) == V({2, 3}));
    // A prefix of the path is a different path.
    const std::array<std::string_view, 1> prefix{"actors\\character\\a"};
    CHECK(RewrittenAssets(std::span(recorded).subspan(1, 1), prefix) == V{0});
    // Unequal lengths: only the common prefix is compared.
    const std::array<std::string_view, 2> shortLive{"x", "actors/character/a.dds"};
    CHECK(RewrittenAssets(recorded, shortLive) == V{0});
    CHECK(RewrittenAssets(std::span(recorded).first(1), rewritten).empty());
    CHECK(RewrittenAssets(std::span<const std::string_view>{}, rewritten).empty());
}

TEST(MenuSwapFits_EveryTintListCoversTheUbeAssets) {
    // Crash 2026-11-06: tint list built for DaedraSeducerRace (33) against 00UBE_NordRace (108 assets).
    const std::array<std::size_t, 1> vanillaBuilt{33};
    CHECK(!MenuSwapFits(vanillaBuilt, 108));
    const std::array<std::size_t, 1> ubeBuilt{108};
    CHECK(MenuSwapFits(ubeBuilt, 108));
    const std::array<std::size_t, 1> longer{120};
    CHECK(MenuSwapFits(longer, 108));
    const std::array<std::size_t, 2> overlayShort{108, 33};  // the menu may read either list
    CHECK(!MenuSwapFits(overlayShort, 108));
    CHECK(!MenuSwapFits(std::span<const std::size_t>{}, 108));  // no list to check: no swap
}

TEST(GeneratedOutputs_VariantsAndBodyTri) {
    const auto v = GeneratedOutputs("armor\\x\\cuirass_1.nif");
    CHECK(v && v->meshes == (std::vector<std::string>{"!UBEGen\\armor\\x\\cuirass_0.nif", "!UBEGen\\armor\\x\\cuirass_1.nif"}));
    CHECK(v && v->tri == "!UBEGen\\armor\\x\\cuirass.tri");
    const auto v0 = GeneratedOutputs("armor\\x\\cuirass_0.nif");
    CHECK(v && v0 && v0->meshes == v->meshes);
    const auto ring = GeneratedOutputs("clothes\\ring\\ring.nif");
    CHECK(ring && ring->meshes == std::vector<std::string>{"!UBEGen\\clothes\\ring\\ring.nif"});
    CHECK(ring && ring->tri == "!UBEGen\\clothes\\ring\\ring.tri");
    // Never outside meshes\!UBEGen.
    CHECK(!GeneratedOutputs("..\\..\\skse\\plugins\\x_1.nif"));
    CHECK(!GeneratedOutputs("armor\\..\\..\\x.nif"));
    CHECK(!GeneratedOutputs("c:\\x.nif"));
    CHECK(!GeneratedOutputs("\\x.nif"));
    CHECK(!GeneratedOutputs("armor\\x.dds"));
    CHECK(!GeneratedOutputs(""));
}

TEST(StampedName_WeightSuffixStaysLast) {
    CHECK(StampedName("!UBEGen\\armor\\x\\cuirass_1.nif", 0x1dd62d46894f1b3) == "!UBEGen\\armor\\x\\cuirass.01dd62d46894f1b3_1.nif");
    CHECK(StampedName("!UBEGen\\armor\\x\\cuirass_0.nif", 0xab) == "!UBEGen\\armor\\x\\cuirass.00000000000000ab_0.nif");
    CHECK(StampedName("!UBEGen\\x\\halo.nif", 0xab) == "!UBEGen\\x\\halo.00000000000000ab.nif");
    CHECK(StampedName("!UBEGen\\x\\cuirass.tri", 0xab) == "!UBEGen\\x\\cuirass.00000000000000ab.tri");
}

TEST(PickGenerated_NewestStampElsePlain) {
    const std::vector<std::string> names{"cuirass_0.nif", "cuirass_1.nif", "Cuirass.00000000000000AB_1.nif",
                                         "cuirass.00000000000000ac_1.nif", "cuirass.00000000000000ff.tri",
                                         "cuirass.00000000000000ff_0.nif", "halo.nif", "ring.00000000000000ff_1.nif"};
    CHECK(PickGenerated("cuirass_1.nif", names) == std::optional<std::string>("cuirass.00000000000000ac_1.nif"));
    CHECK(PickGenerated("cuirass_0.nif", names) == std::optional<std::string>("cuirass.00000000000000ff_0.nif"));
    CHECK(PickGenerated("Halo.nif", names) == std::optional<std::string>("halo.nif"));
    CHECK(!PickGenerated("ring_0.nif", names));
    CHECK(!PickGenerated("cuirass.nif", names));  // "cuirass.<hex>_1.nif" is the weighted mesh, not this one
    CHECK(IsGeneratedOf("cuirass.tri", "cuirass.00000000000000ff.tri"));
    CHECK(IsGeneratedOf("cuirass.tri", "cuirass.tri"));
    CHECK(!IsGeneratedOf("cuirass.tri", "cuirass.000000000000fff.tri"));  // 15 hex digits
    CHECK(!IsGeneratedOf("cuirass.tri", "cuirass.00000000000000fg.tri"));
    CHECK(!IsGeneratedOf("cuirass_1.nif", "cuirass_0.nif"));
}

TEST(HeadPartsToReplace_OnlyPartsInvalidForTheNewRace) {
    // Types as BGSHeadPart::HeadPartType: 1 face, 2 eyes, 3 hair, 4 facial hair, 6 brows.
    const std::array<HeadPartRef, 4> vampire{{{1, true}, {2, false}, {3, true}, {6, true}}};
    const std::array<std::uint32_t, 5> defaults{1, 2, 3, 6, 2};
    CHECK(HeadPartsToReplace(vampire, defaults) == std::vector<std::size_t>{1});  // eyes only, first of the type
    const std::array<HeadPartRef, 3> allValid{{{1, true}, {2, true}, {3, true}}};
    CHECK(HeadPartsToReplace(allValid, defaults).empty());
    const std::array<HeadPartRef, 2> noDefault{{{4, false}, {3, false}}};  // invalid beard, no default beard: kept
    CHECK(HeadPartsToReplace(noDefault, defaults) == std::vector<std::size_t>{2});
    CHECK(HeadPartsToReplace(vampire, std::span<const std::uint32_t>{}).empty());
}

TEST(PlayerPartChanges_CopiesOnlyWithTheUbeHead) {
    using enum WornPart;
    const std::array<WornPart, 4> worn{kOther, kCompatible, kCopy, kCompatible};
    CHECK(PlayerPartChanges(worn, true) ==
          (std::vector<PartChange>{{1, PartSwap::kToCopy}, {3, PartSwap::kToCopy}}));
    CHECK(PlayerPartChanges(worn, false) == (std::vector<PartChange>{{2, PartSwap::kToOriginal}}));
    const std::array<WornPart, 1> none{kOther};
    CHECK(PlayerPartChanges(none, true).empty());
}

TEST(HideInRaceMenu_OnlyTheActiveHeadInTheLists) {
    constexpr std::uint32_t kEyes = 2, kHair = 3, kBrows = 6;
    CHECK(HideInRaceMenu(true, kBrows, false, false, false));   // UBE on: HPH brows hidden
    CHECK(!HideInRaceMenu(true, kBrows, true, false, false));   // UBE on: UBE brows shown
    CHECK(HideInRaceMenu(true, kEyes, false, false, false));
    CHECK(!HideInRaceMenu(true, kHair, false, false, false));   // UBE on: all hair stays
    CHECK(!HideInRaceMenu(true, kHair, true, false, false));
    CHECK(HideInRaceMenu(false, kBrows, true, false, false));   // UBE off: UBE parts hidden
    CHECK(HideInRaceMenu(false, kHair, true, false, false));
    CHECK(!HideInRaceMenu(false, kEyes, false, false, false));  // UBE off: vanilla/HPH parts shown
}

TEST(HideInRaceMenu_CompatibleForeignEyesShowInUbeMode) {
    constexpr std::uint32_t kEyes = 2;
    CHECK(!HideInRaceMenu(true, kEyes, false, true, false));   // UBE on: compatible foreign eyes shown
    CHECK(HideInRaceMenu(true, kEyes, false, false, false));   // UBE on: other foreign eyes hidden
    CHECK(!HideInRaceMenu(false, kEyes, false, true, false));  // UBE off: shown as before
    CHECK(HideInRaceMenu(false, kEyes, true, false, false));   // UBE off: UBE eyes hidden as before
}

TEST(HideInRaceMenu_CompatibleForeignBrowsShowWithoutHeadFit) {
    constexpr std::uint32_t kBrows = 6;
    CHECK(!HideInRaceMenu(true, kBrows, false, true, false));  // UBE on: brows on the UBE brow mesh shown
    CHECK(HideInRaceMenu(true, kBrows, false, false, false));  // UBE on, no head fit: other foreign brows hidden
    CHECK(!HideInRaceMenu(false, kBrows, false, true, false)); // UBE off: shown as before
}

TEST(HideInRaceMenu_HeadFitShowsForeignPartsButFacesAndEyes) {
    constexpr std::uint32_t kFace = 1, kEyes = 2, kHair = 3, kFacialHair = 4, kScar = 5, kBrows = 6;
    CHECK(!HideInRaceMenu(true, kBrows, false, false, true));       // UBE on + head fit: foreign brows shown
    CHECK(!HideInRaceMenu(true, kScar, false, false, true));
    CHECK(!HideInRaceMenu(true, kFacialHair, false, false, true));
    CHECK(!HideInRaceMenu(true, kHair, false, false, true));
    CHECK(HideInRaceMenu(true, kFace, false, false, true));         // foreign faces never on the UBE head
    CHECK(HideInRaceMenu(true, kEyes, false, false, true));         // foreign eyes only if compatible (Spec C)
    CHECK(!HideInRaceMenu(true, kEyes, false, true, true));
    CHECK(!HideInRaceMenu(true, kBrows, true, false, true));        // UBE parts shown
    CHECK(HideInRaceMenu(false, kBrows, true, false, true));        // UBE off: unchanged
    CHECK(!HideInRaceMenu(false, kBrows, false, false, true));
}

TEST(ModelCacheKey_SourceAndPath) {
    CHECK(ModelCacheKey(0x10, "!ube\\a.nif") == ModelCacheKey(0x10, "!ube\\a.nif"));
    CHECK(ModelCacheKey(0x10, "!ube\\a.nif") != ModelCacheKey(0x20, "!ube\\a.nif"));  // shared mesh, own textures
    CHECK(ModelCacheKey(0x10, "!ube\\a.nif") != ModelCacheKey(0x10, "!ubegen\\a.nif"));
}

TEST(Counterpart_SameIndexElseFallback) {
    int a = 0, b = 0, c = 0, x = 0, y = 0, d = 0;
    const std::array<int*, 3> from{&a, &b, &c};
    const std::array<int*, 2> to{&x, &y};
    CHECK(Counterpart<int>(from, to, &b, &d) == &y);
    CHECK(Counterpart<int>(from, to, &c, &d) == &d);  // `to` too short
    CHECK(Counterpart<int>(from, to, &x, &d) == &d);  // not in `from`
    CHECK(Counterpart<int>(from, to, nullptr, &d) == &d);
}

TEST(RequestedMesh_MapsOutputsBackToTheGameMesh) {
    CHECK(RequestedMesh("!UBEGen\\armor\\iron\\f\\cuirassheavy_0.nif") == "armor\\iron\\f\\cuirassheavy_1.nif");
    CHECK(RequestedMesh("!ubegen\\armor\\iron\\f\\cuirassheavy_1.nif") == "armor\\iron\\f\\cuirassheavy_1.nif");
    CHECK(RequestedMesh("!UBEGen\\armor\\iron\\shield.nif") == "armor\\iron\\shield.nif");
    CHECK(!RequestedMesh("armor\\iron\\shield.nif"));
    CHECK(!RequestedMesh("!UBEGen\\armor\\x.tri"));
    const auto outs = GeneratedOutputs(*RequestedMesh("!UBEGen\\a\\b_0.nif"));
    CHECK(outs && outs->meshes.front() == "!UBEGen\\a\\b_0.nif");
}

// Prebuild keeps converting its own armors when the game's list is gone (overwrite cleaned up): an armor up to date
// through prebuild is never recorded by the game.
TEST(PrebuildTasks_GameListThenOwnListWithoutDuplicates) {
    std::vector<ManifestEntry> game{{"!UBEGen\\a\\b_0.nif"}, {"!UBEGen\\a\\shield.nif"}};
    std::vector<ManifestEntry> own{{"!UBEGen\\a\\b_0.nif"}, {"!UBEGen\\c\\d_0.nif"}, {"armor\\bad.nif"}};
    CHECK((PrebuildTasks(game, own) == std::vector<std::string>{"a\\b_1.nif", "a\\shield.nif", "c\\d_1.nif"}));
    CHECK((PrebuildTasks({}, own) == std::vector<std::string>{"a\\b_1.nif", "c\\d_1.nif"}));
}

TEST(UpToDate_AnyMatchingEntryCounts) {
    ManifestEntry now{"!UBEGen\\a_0.nif", "s", 10, 20, 19, false, 0, 0};
    auto old = now;
    old.converterVersion = 18;
    auto same = now;
    same.ok = true;
    const ManifestEntry* none[]{nullptr, &old};
    const ManifestEntry* one[]{&old, &same};
    CHECK(!UpToDate(none, now));
    CHECK(UpToDate(one, now));
    CHECK(!UpToDate({}, now));
}

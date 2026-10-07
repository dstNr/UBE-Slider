#include "check.h"

#include "Logic.h"

using namespace UBEComp::Logic;

TEST(UbeRaceEditorId_MapsSupportedAndVampire) {
    CHECK(UbeRaceEditorId("NordRace") == std::optional<std::string>("00UBE_NordRace"));
    CHECK(UbeRaceEditorId("DarkElfRaceVampire") == std::optional<std::string>("00UBE_DarkElfRaceVampire"));
    CHECK(!UbeRaceEditorId("KhajiitRace"));
    CHECK(!UbeRaceEditorId("WerewolfBeastRace"));
    CHECK(!UbeRaceEditorId("00UBE_NordRace"));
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
    std::vector<ManifestEntry> m{{"!ubegen\\armor\\a_1.nif", "armor\\a_1.nif", 100, 200, 1, true},
                                 {"!ubegen\\armor\\b_1.nif", "armor\\b_1.nif", 5, 6, 1, false}};
    const auto back = ParseManifest(FormatManifest(m));
    CHECK(back.size() == 2 && back[0].source == "armor\\a_1.nif" && back[0].ok && !back[1].ok);
    CHECK(!NeedsConversion(&back[0], 100, 200, 1));  // unchanged
    CHECK(NeedsConversion(&back[0], 101, 200, 1));   // source changed
    CHECK(NeedsConversion(&back[0], 100, 200, 2));   // converter upgraded
    CHECK(!NeedsConversion(&back[1], 5, 6, 1));      // failed, source unchanged: no retry loop
    CHECK(NeedsConversion(&back[1], 5, 7, 1));       // failed, source changed: retry
    CHECK(NeedsConversion(nullptr, 1, 1, 1));
}

TEST(ProjectKey_MatchesGameMeshPaths) {
    CHECK(ProjectKey("meshes\\armor\\Sav'Har Life Hunter", "shlh_cuirass") == "armor\\sav'har life hunter\\shlh_cuirass");
    CHECK(ProjectKeyForMesh("armor\\sav'har life hunter\\shlh_cuirass_1.nif") == "armor\\sav'har life hunter\\shlh_cuirass");
    CHECK(ProjectKeyForMesh("armor\\x\\boots_0.nif") == "armor\\x\\boots");
    CHECK(ProjectKeyForMesh("armor\\x\\ring.nif") == "armor\\x\\ring");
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

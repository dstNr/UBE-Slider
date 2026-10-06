#include "check.h"

#include "ubeconv.h"

#include <fstream>

using namespace ubeconv;

TEST(ClassifyTexture_BodyHandsFeetArmor) {
    CHECK(ClassifyTexture("textures\\actors\\character\\female\\femalebody_1.dds", 90.0f) == PartKind::Torso);
    CHECK(ClassifyTexture("Textures/Actors/Character/Female/FemaleBody_1.dds", 5.0f) == PartKind::Feet);
    CHECK(ClassifyTexture("textures\\actors\\character\\female\\femalehands_1.dds", 80.0f) == PartKind::Hands);
    CHECK(ClassifyTexture("textures\\armor\\shlh\\cuirass_d.dds", 90.0f) == PartKind::Armor);
    // Already UBE: never treated as a 3BA body.
    CHECK(ClassifyTexture("textures\\!UBE\\Body\\femalebody_1_d.dds", 90.0f) == PartKind::Armor);
}

TEST(MergeBodies_OffsetsIndicesAndUnionsSliders) {
    SliderBody a, b;
    a.base = {Vector3(0, 0, 0), Vector3(1, 0, 0)};
    a.sliders["Breasts"][1] = Vector3(0, 1, 0);
    b.base = {Vector3(5, 0, 0)};
    b.sliders["BiggerHands"][0] = Vector3(1, 0, 0);
    const auto m = MergeBodies({&a, &b});
    CHECK(m.base.size() == 3);
    CHECK(m.sliders.at("Breasts").count(1) == 1);
    CHECK(m.sliders.at("BiggerHands").count(2) == 1);
}

TEST(Resolve_FirstRootWins) {
    const auto r1 = std::filesystem::temp_directory_path() / "ubeconv_root1";
    const auto r2 = std::filesystem::temp_directory_path() / "ubeconv_root2";
    std::filesystem::remove_all(r1);
    std::filesystem::remove_all(r2);
    std::filesystem::create_directories(r1 / "SliderSets");
    std::filesystem::create_directories(r2 / "SliderSets");
    std::ofstream(r2 / "SliderSets" / "a.osp") << "x";
    CHECK(Resolve({r1, r2}, "SliderSets/a.osp") == r2 / "SliderSets" / "a.osp");
    std::ofstream(r1 / "SliderSets" / "a.osp") << "x";
    CHECK(Resolve({r1, r2}, "SliderSets/a.osp") == r1 / "SliderSets" / "a.osp");
    std::filesystem::remove_all(r1);
    std::filesystem::remove_all(r2);
}

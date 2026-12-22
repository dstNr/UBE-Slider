#include "check.h"

#include "../cli/mo2.h"

#include <Windows.h>
#include <shellapi.h>

#include <fstream>

namespace fs = std::filesystem;

namespace {
    struct Folder {
        fs::path at = fs::temp_directory_path() / "ubeconv_mo2";
        Folder() { fs::remove_all(at); }
        ~Folder() {
            std::error_code ec;
            fs::remove_all(at, ec);
        }
        void Write(const fs::path& rel, const std::string& text) const {
            fs::create_directories((at / rel).parent_path());
            std::ofstream(at / rel, std::ios::binary) << text;
        }
    };
}

TEST(IniText_UndoesQtsEscapes) {
    CHECK(IniText("@ByteArray(E:\\\\Mod lists\\\\Game Root)") == "E:\\Mod lists\\Game Root");
    CHECK(IniText("@ByteArray(\\xc3\\xa4 b)") == "\xc3\xa4 b");
    CHECK(IniText("\"a, b\"") == "a, b");
    CHECK(IniText("Default") == "Default");
    CHECK(IniText("@ByteArray()").empty());
}

TEST(FindMo2_PortableInstanceAboveTheProgram) {
    const Folder f;
    f.Write("My MO2/ModOrganizer.ini", "[General]\r\nselected_profile=@ByteArray(Two)\r\ngamePath=@ByteArray(C:\\\\Games\\\\Skyrim)\r\n[Other]\r\ngamePath=wrong\r\n");
    f.Write("My MO2/profiles/Two/modlist.txt", "");
    fs::create_directories(f.at / "My MO2/mods/UBE Slider/tools");
    const auto i = FindMo2(f.at / "My MO2/mods/UBE Slider/tools", f.at / "nothing");
    CHECK(i.has_value());
    if (!i) return;
    CHECK(i->base == f.at / "My MO2" && i->data == fs::path("C:\\Games\\Skyrim\\Data"));
    CHECK(i->profile == "Two");
    CHECK(!FindMo2(f.at, f.at / "nothing"));
}

// Another profile's mods would give wrong armors: better none.
TEST(FindMo2_NeedsTheSelectedProfile) {
    const Folder f;
    f.Write("MO2/ModOrganizer.ini", "[General]\nselected_profile=Gone\ngamePath=C:/Skyrim\n");
    f.Write("MO2/profiles/Other/modlist.txt", "");
    fs::create_directories(f.at / "MO2/mods");
    CHECK(!FindMo2(f.at / "MO2/mods", f.at / "nothing"));
}

// A global instance keeps its ini under %LOCALAPPDATA% and may keep mods and profiles on another drive.
TEST(FindMo2_GlobalInstanceWithItsOwnFolder) {
    const Folder f;
    auto base = (f.at / "Mods here").generic_string();
    f.Write("local/ModOrganizer/Other/ModOrganizer.ini", "[General]\ngamePath=x\n[Settings]\nbase_directory=C:/elsewhere\n");
    f.Write("local/ModOrganizer/Skyrim/ModOrganizer.ini", "[General]\nselected_profile=Default\ngamePath=@ByteArray(D:\\\\S)\n[Settings]\nbase_directory=" + base + "\n");
    f.Write("Mods here/profiles/Default/modlist.txt", "");
    fs::create_directories(f.at / "Mods here/mods/UBE Slider/tools");
    const auto i = FindMo2(f.at / "Mods here/mods/UBE Slider/tools", f.at / "local");
    CHECK(i && fs::equivalent(i->base, f.at / "Mods here") && i->data == fs::path("D:\\S\\Data") && i->profile == "Default");
}

TEST(CommandLine_ComesBackAsGiven) {
    const std::vector<std::wstring> args{L"C:\\a b\\x.exe", L"plain", L"", L"with space\\", L"quo\"te", L"back\\\"slash", L"E:\\x\\", L"armor\\ir\u00f6n"};
    int n = 0;
    auto** back = CommandLineToArgvW(CommandLine(args).c_str(), &n);
    CHECK(n == static_cast<int>(args.size()));
    for (int i = 0; i < n && i < static_cast<int>(args.size()); ++i) CHECK(back[i] == args[i]);
    LocalFree(back);
}

#pragma once
// Shared by the CLI commands that look at a Mod Organizer 2 instance from outside the game.

#include "Pipeline.h"
#include "ubeconv.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The game's view of Data under MO2, highest priority first: overwrite, enabled mods, the game's own Data folder.
std::vector<std::filesystem::path> Mo2Roots(const std::filesystem::path& mo2, const std::string& profile,
                                            const std::filesystem::path& gameData);
// A Mod Organizer 2 instance as its ModOrganizer.ini describes it.
struct Mo2Instance {
    std::filesystem::path base;  // holds mods, profiles and overwrite
    std::filesystem::path data;  // the game's own Data folder
    std::string profile;         // the selected one
};
// The instance whose mods folder `inside` lies in: a portable one, or a global one of `localAppData`. nullopt if there is
// none, or it lacks a game path or its selected profile is gone.
std::optional<Mo2Instance> FindMo2(const std::filesystem::path& inside, const std::filesystem::path& localAppData);
// A value of that ini (Qt's QSettings): "@ByteArray(E:\\\\x)" -> "E:\\x", as UTF-8.
std::string IniText(std::string value);
// One command line for CreateProcess that main() splits into `args` again.
std::wstring CommandLine(const std::vector<std::wstring>& args);
// The roots' CalienteTools\BodySlide folders, same order.
std::vector<std::filesystem::path> BodySlideRoots(const std::vector<std::filesystem::path>& roots);
// The meshes of a list file, one per line, normalized; empty lines and # comments are skipped.
std::vector<std::string> ReadMeshList(const std::filesystem::path& file);
// Files resolve over `data` (first root wins), folders list all roots merged; outputs go below `outMeshes`.
UBEComp::Pipeline::Env MakeEnv(const std::vector<std::filesystem::path>& data, const std::filesystem::path& outMeshes,
                               const ubeconv::Assets& assets, const UBEComp::Pipeline::ProjectIndex& projects);
// The measured values of a FitScore as CSV columns; empty cells without a score.
std::vector<std::string> FitColumns();
std::string FitCells(const ubeconv::FitScore* score);
// Prints whether the user's built UBE torsos are zeroed builds (the plugin's CheckZeroed).
void ZeroedCheck(const ubeconv::Assets& assets, const std::vector<std::filesystem::path>& data);

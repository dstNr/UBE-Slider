#pragma once
// Shared by the CLI commands that look at a Mod Organizer 2 instance from outside the game.

#include "Pipeline.h"
#include "ubeconv.h"

#include <filesystem>
#include <string>
#include <vector>

// The game's view of Data under MO2, highest priority first: overwrite, enabled mods, the game's own Data folder.
std::vector<std::filesystem::path> Mo2Roots(const std::filesystem::path& mo2, const std::string& profile,
                                            const std::filesystem::path& gameData);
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

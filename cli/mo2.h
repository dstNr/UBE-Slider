#pragma once
// Shared by the CLI commands that look at a Mod Organizer 2 instance from outside the game (dryrun.cpp, Mo2GameData in
// mo2.cpp).

#include "Pipeline.h"
#include "ubeconv.h"

#include <filesystem>
#include <string>
#include <vector>

// The game's view of Data under MO2, highest priority first: overwrite, enabled mods, the game's own Data folder.
std::vector<std::filesystem::path> Mo2Roots(const std::filesystem::path& mo2, const std::string& profile,
                                            const std::filesystem::path& gameData);
// The game's Data folder of an MO2 instance: gamePath in ModOrganizer.ini plus Data; throws without gamePath.
std::filesystem::path Mo2GameData(const std::filesystem::path& mo2);
// Files resolve over `data` (first root wins), folders list all roots merged; outputs go below `outMeshes`.
UBEComp::Pipeline::Env MakeEnv(const std::vector<std::filesystem::path>& data, const std::filesystem::path& outMeshes,
                               const ubeconv::Assets& assets, const UBEComp::Pipeline::ProjectIndex& projects);
// Prints whether the user's built UBE torsos are zeroed builds (the plugin's CheckZeroed).
void ZeroedCheck(const ubeconv::Assets& assets, const std::vector<std::filesystem::path>& data);
// The value of --fit: "fast" or "solve"; throws for anything else.
ubeconv::Fit ParseFit(const std::string& value);
// The fixed body zones of the mod data (SKSE\Plugins\UBEComp\zones\zones.ini, found through env.resolve). Warnings go
// to stderr; without zones.ini: none.
ubeconv::ZoneSet ModZones(const UBEComp::Pipeline::Env& env);

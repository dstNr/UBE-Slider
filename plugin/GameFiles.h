#pragma once

#include <NifFile.hpp>

#include <string>

namespace UBEComp::GameFiles {
    // A .nif through the game's file system (loose or BSA, engine notes §10.4); `key` is relative to meshes\
    // (Logic::NormalizeMeshPath). False with `error` set if missing, over 16 MiB or not a nif.
    bool LoadNif(const std::string& key, nifly::NifFile& nif, std::string& error);
}

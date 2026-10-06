#pragma once

#include <NifFile.hpp>

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace ubeconv {

using nifly::Vector3;

// Sparse per-vertex offsets keyed by vertex index. 32-bit keys so merged point clouds can
// exceed 65535; the BodySlide file formats themselves are limited to uint16 (checked on IO).
using SparseDiff = std::unordered_map<std::uint32_t, Vector3>;

}  // namespace ubeconv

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

// ---- BodySlide slider data (.osd) ----
// Key: entry name as stored in the file (shape name + slider name, e.g. "3BA to UBE3ba").
std::map<std::string, SparseDiff> ReadOsd(const std::filesystem::path& file);
void WriteOsd(const std::filesystem::path& file, const std::map<std::string, SparseDiff>& data);

// ---- BodySlide project (.osp) ----
struct OspData {
    std::string name;     // data name, e.g. "BaseShapeSkinnyMorph"
    std::string target;   // shape name
    bool local = false;   // true: osd in the set's DataFolder; false: in the shape's DataFolder
    std::string osdFile;  // e.g. "UBE SE 2.0 Release Body.osd"
    std::string entry;    // entry name inside the osd
};
struct OspSlider {
    std::string name;
    float small = 0.0f;  // percent 0..100, used for the _0 mesh
    float big = 0.0f;    // percent 0..100, used for the _1 mesh
    bool invert = false;
    std::vector<OspData> data;
};
struct OspShape {
    std::string name;
    std::string dataFolder;  // set only for shared reference shapes such as a body
};
struct OspSet {
    std::string name, dataFolder, sourceFile, outputPath, outputFile;
    std::vector<OspShape> shapes;
    std::vector<OspSlider> sliders;
};
std::vector<OspSet> ReadOsp(const std::filesystem::path& file);

// ---- RaceMenu body morphs (.tri as BodySlide writes it) ----
struct TriMorph {
    std::string name;
    SparseDiff diff;
};
struct TriShape {
    std::string name;
    std::vector<TriMorph> morphs;
};
void WriteTri(const std::filesystem::path& file, const std::vector<TriShape>& shapes);
std::vector<TriShape> ReadTri(const std::filesystem::path& file);

}  // namespace ubeconv

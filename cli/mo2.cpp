// The parts of mo2.h that need no pipeline run; built into the CLI and the tests.
#include "mo2.h"

#include <fstream>
#include <stdexcept>
#include <string>

namespace fs = std::filesystem;
using namespace ubeconv;

// Qt writes gamePath into [General] as gamePath=@ByteArray(E:\\Games\\Skyrim): backslashes doubled, sometimes in
// quotes, sometimes without the @ByteArray wrapper.
fs::path Mo2GameData(const fs::path& mo2) {
    const auto file = mo2 / "ModOrganizer.ini";
    std::ifstream in(file);
    if (!in) throw std::runtime_error("cannot read " + PathText(file));
    const std::string key = "gamePath=";
    std::string line, section;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.starts_with('[')) {
            section = line;
            continue;
        }
        if (section != "[General]" || !line.starts_with(key)) continue;
        const auto raw = line.substr(key.size());
        auto value = raw;
        if (value.size() >= 2 && value.front() == '"' && value.back() == '"') value = value.substr(1, value.size() - 2);
        if (value.starts_with("@ByteArray(") && value.ends_with(")")) value = value.substr(11, value.size() - 12);
        if (value.empty() || value.starts_with('@'))
            throw std::runtime_error("unsupported gamePath value '" + raw + "' in " + PathText(file));
        std::string path;
        for (std::size_t i = 0; i < value.size(); ++i) {
            path += value[i];
            if (value[i] == '\\' && i + 1 < value.size() && value[i + 1] == '\\') ++i;
        }
        return fs::path(std::u8string(path.begin(), path.end())) / "Data";
    }
    throw std::runtime_error("no gamePath in [General] of " + PathText(file));
}

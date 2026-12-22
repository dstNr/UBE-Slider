#include "mo2.h"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;

namespace {
    fs::path Utf8Path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }

    // Value of `key` in [section]; empty without one.
    std::string IniValue(const fs::path& file, const std::string& section, const std::string& key) {
        std::ifstream in(file);
        std::string line, at;
        while (std::getline(in, line)) {
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.starts_with('[')) at = line;
            else if (at == '[' + section + ']' && line.starts_with(key + '=')) return IniText(line.substr(key.size() + 1));
        }
        return {};
    }

    std::optional<Mo2Instance> Read(const fs::path& ini, const fs::path& base) {
        const auto game = IniValue(ini, "General", "gamePath");
        if (game.empty()) return std::nullopt;
        Mo2Instance out{base, Utf8Path(game) / "Data", IniValue(ini, "General", "selected_profile")};
        std::error_code ec;
        if (out.profile.empty() || !fs::is_regular_file(base / "profiles" / Utf8Path(out.profile) / "modlist.txt", ec)) return std::nullopt;
        return out;
    }
}

std::string IniText(std::string v) {
    if (v.size() > 1 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
    if (v.starts_with("@ByteArray(") && v.ends_with(')')) v = v.substr(11, v.size() - 12);
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '\\' || i + 1 == v.size()) {
            out += v[i];
        } else if (v[++i] == 'x') {
            std::size_t n = 0;
            while (n < 2 && i + 1 + n < v.size() && std::isxdigit(static_cast<unsigned char>(v[i + 1 + n]))) ++n;
            if (n > 0) out += static_cast<char>(std::stoi(v.substr(i + 1, n), nullptr, 16));
            i += n;
        } else {
            out += v[i];
        }
    }
    return out;
}

std::optional<Mo2Instance> FindMo2(const fs::path& inside, const fs::path& localAppData) {
    std::error_code ec;
    for (auto at = inside; at.has_relative_path(); at = at.parent_path()) {
        if (!fs::is_directory(at / "mods", ec) || !fs::is_directory(at / "profiles", ec)) continue;
        if (fs::is_regular_file(at / "ModOrganizer.ini", ec)) return Read(at / "ModOrganizer.ini", at);
        for (fs::directory_iterator it(localAppData / "ModOrganizer", ec), end; !ec && it != end; it.increment(ec)) {
            const auto ini = it->path() / "ModOrganizer.ini";
            const auto base = IniValue(ini, "Settings", "base_directory");
            std::error_code e;
            if (!base.empty() && fs::equivalent(Utf8Path(base), at, e)) return Read(ini, at);
        }
    }
    return std::nullopt;
}

std::wstring CommandLine(const std::vector<std::wstring>& args) {
    std::wstring out;
    for (const auto& a : args) {
        if (!out.empty()) out += L' ';
        out += L'"';
        std::size_t slashes = 0;
        for (const auto c : a) {
            // Backslashes count only in front of a quote.
            if (c == L'"') out.append(slashes + 1, L'\\');
            slashes = c == L'\\' ? slashes + 1 : 0;
            out += c;
        }
        out.append(slashes, L'\\');
        out += L'"';
    }
    return out;
}

// The game's view of Data under MO2, highest priority first: overwrite, enabled mods (modlist.txt
// lists the highest priority first), then the game's own Data folder.
std::vector<fs::path> Mo2Roots(const fs::path& mo2, const std::string& profile, const fs::path& gameData) {
    std::vector<fs::path> roots{mo2 / "overwrite"};
    std::ifstream in(mo2 / "profiles" / Utf8Path(profile) / "modlist.txt");
    if (!in) throw std::runtime_error("cannot read modlist.txt of profile " + profile);
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 2 || line[0] != '+') continue;
        auto dir = mo2 / "mods" / Utf8Path(line.substr(1));
        std::error_code ec;
        if (fs::is_directory(dir, ec)) roots.push_back(std::move(dir));
    }
    roots.push_back(gameData);
    return roots;
}

std::vector<fs::path> BodySlideRoots(const std::vector<fs::path>& roots) {
    std::vector<fs::path> out;
    for (const auto& r : roots) {
        std::error_code ec;
        if (fs::is_directory(r / "CalienteTools" / "BodySlide", ec)) out.push_back(r / "CalienteTools" / "BodySlide");
    }
    return out;
}

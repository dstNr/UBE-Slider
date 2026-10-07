#include "ubeconv.h"

#include <tinyxml2.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <stdexcept>

namespace ubeconv {

namespace {
    constexpr std::uint32_t kOsdMagic = 0x4F534400;
    constexpr std::uint32_t kOsdVersion = 1;

    template <class T>
    T Read(std::istream& in) {
        T v{};
        in.read(reinterpret_cast<char*>(&v), sizeof(T));
        if (!in) throw std::runtime_error("unexpected end of file");
        return v;
    }
    template <class T>
    void Write(std::ostream& out, T v) { out.write(reinterpret_cast<const char*>(&v), sizeof(T)); }

    std::string ReadName8(std::istream& in) {
        const auto len = Read<std::uint8_t>(in);
        std::string s(len, '\0');
        in.read(s.data(), len);
        if (!in) throw std::runtime_error("unexpected end of file");
        return s;
    }
    void WriteName8(std::ostream& out, const std::string& s) {
        if (s.size() > 255) throw std::runtime_error("name longer than 255 bytes: " + s);
        Write<std::uint8_t>(out, static_cast<std::uint8_t>(s.size()));
        out.write(s.data(), static_cast<std::streamsize>(s.size()));
    }
    std::uint16_t Checked16(std::size_t v, const char* what) {
        if (v > 0xFFFF) throw std::runtime_error(std::string(what) + " exceeds 65535");
        return static_cast<std::uint16_t>(v);
    }
    std::vector<std::pair<std::uint32_t, Vector3>> Sorted(const SparseDiff& d) {
        std::vector<std::pair<std::uint32_t, Vector3>> v(d.begin(), d.end());
        std::sort(v.begin(), v.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        return v;
    }

    std::string Text(const tinyxml2::XMLElement* parent, const char* child) {
        const auto* e = parent->FirstChildElement(child);
        const char* t = e ? e->GetText() : nullptr;
        return t ? t : "";
    }
    std::string Attr(const tinyxml2::XMLElement* e, const char* name) {
        const char* a = e->Attribute(name);
        return a ? a : "";
    }
}  // namespace

std::map<std::string, SparseDiff> ReadOsd(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + PathText(file));
    if (Read<std::uint32_t>(in) != kOsdMagic) throw std::runtime_error("not an OSD file: " + PathText(file));
    if (Read<std::uint32_t>(in) != kOsdVersion) throw std::runtime_error("unsupported OSD version: " + PathText(file));
    const auto count = Read<std::uint32_t>(in);
    std::map<std::string, SparseDiff> result;
    for (std::uint32_t i = 0; i < count; ++i) {
        auto& diff = result[ReadName8(in)];
        const auto n = Read<std::uint16_t>(in);
        for (std::uint16_t j = 0; j < n; ++j) {
            const auto index = Read<std::uint16_t>(in);
            const auto x = Read<float>(in), y = Read<float>(in), z = Read<float>(in);
            diff[index] = Vector3(x, y, z);
        }
    }
    return result;
}

void WriteOsd(const std::filesystem::path& file, const std::map<std::string, SparseDiff>& data) {
    std::ofstream out(file, std::ios::binary);
    if (!out) throw std::runtime_error("cannot write " + PathText(file));
    Write(out, kOsdMagic);
    Write(out, kOsdVersion);
    Write<std::uint32_t>(out, static_cast<std::uint32_t>(data.size()));
    for (const auto& [name, diff] : data) {
        WriteName8(out, name);
        Write(out, Checked16(diff.size(), "OSD diff count"));
        for (const auto& [index, v] : Sorted(diff)) {
            Write(out, Checked16(index, "OSD vertex index"));
            Write(out, v.x);
            Write(out, v.y);
            Write(out, v.z);
        }
    }
    out.close();
    if (!out) throw std::runtime_error("write failed: " + PathText(file));
}

std::vector<OspSet> ReadOsp(const std::filesystem::path& file) {
    // _wfopen so non-ASCII project paths load; tinyxml2 strips the UTF-8 BOM itself.
    FILE* fp = _wfopen(file.c_str(), L"rb");
    if (!fp) throw std::runtime_error("cannot open " + PathText(file));
    tinyxml2::XMLDocument doc;
    const auto err = doc.LoadFile(fp);
    std::fclose(fp);
    if (err != tinyxml2::XML_SUCCESS) throw std::runtime_error("invalid XML: " + PathText(file));
    const auto* root = doc.FirstChildElement("SliderSetInfo");
    if (!root) throw std::runtime_error("no SliderSetInfo: " + PathText(file));

    std::vector<OspSet> sets;
    for (auto* e = root->FirstChildElement("SliderSet"); e; e = e->NextSiblingElement("SliderSet")) {
        OspSet set;
        set.name = Attr(e, "name");
        set.dataFolder = Text(e, "DataFolder");
        set.sourceFile = Text(e, "SourceFile");
        set.outputPath = Text(e, "OutputPath");
        set.outputFile = Text(e, "OutputFile");
        for (auto* s = e->FirstChildElement("Shape"); s; s = s->NextSiblingElement("Shape")) {
            set.shapes.push_back({s->GetText() ? s->GetText() : "", Attr(s, "DataFolder")});
        }
        for (auto* sl = e->FirstChildElement("Slider"); sl; sl = sl->NextSiblingElement("Slider")) {
            OspSlider slider;
            slider.name = Attr(sl, "name");
            slider.smallValue = sl->FloatAttribute("small", 0.0f);
            slider.big = sl->FloatAttribute("big", 0.0f);
            slider.invert = Attr(sl, "invert") == "true";
            slider.uv = Attr(sl, "uv") == "true";
            for (auto* d = sl->FirstChildElement("Data"); d; d = d->NextSiblingElement("Data")) {
                OspData data;
                data.name = Attr(d, "name");
                data.target = Attr(d, "target");
                data.local = Attr(d, "local") == "true";
                const std::string ref = d->GetText() ? d->GetText() : "";
                const auto pos = ref.find(".osd\\");
                if (pos != std::string::npos) {
                    data.osdFile = ref.substr(0, pos + 4);
                    data.entry = ref.substr(pos + 5);
                }
                slider.data.push_back(std::move(data));
            }
            set.sliders.push_back(std::move(slider));
        }
        sets.push_back(std::move(set));
    }
    return sets;
}

std::vector<BodyPreset> ReadPresets(const std::filesystem::path& file) {
    FILE* fp = _wfopen(file.c_str(), L"rb");
    if (!fp) throw std::runtime_error("cannot open " + PathText(file));
    tinyxml2::XMLDocument doc;
    const auto err = doc.LoadFile(fp);
    std::fclose(fp);
    if (err != tinyxml2::XML_SUCCESS) throw std::runtime_error("invalid XML: " + PathText(file));
    const auto* root = doc.FirstChildElement("SliderPresets");
    if (!root) throw std::runtime_error("no SliderPresets: " + PathText(file));
    std::vector<BodyPreset> presets;
    for (auto* e = root->FirstChildElement("Preset"); e; e = e->NextSiblingElement("Preset")) {
        BodyPreset p;
        if (const char* a = e->Attribute("name")) p.name = a;
        if (const char* a = e->Attribute("set")) p.set = a;
        for (auto* s = e->FirstChildElement("SetSlider"); s; s = s->NextSiblingElement("SetSlider")) {
            const char* name = s->Attribute("name");
            const char* size = s->Attribute("size");
            if (!name || !size) continue;
            const float value = s->FloatAttribute("value") / 100.0f;
            (std::string_view(size) == "small" ? p.smallValues : p.bigValues)[name] = value;
        }
        presets.push_back(std::move(p));
    }
    return presets;
}

void WriteTri(const std::filesystem::path& file, const std::vector<TriShape>& shapes) {
    std::ofstream out(file, std::ios::binary);
    if (!out) throw std::runtime_error("cannot write " + PathText(file));
    out.write("PIRT", 4);
    Write(out, Checked16(shapes.size(), "TRI shape count"));
    for (const auto& shape : shapes) {
        WriteName8(out, shape.name);
        Write(out, Checked16(shape.morphs.size(), "TRI morph count"));
        for (const auto& morph : shape.morphs) {
            WriteName8(out, morph.name);
            float maxAbs = 0.0f;
            for (const auto& [i, v] : morph.diff) {
                maxAbs = std::max({maxAbs, std::abs(v.x), std::abs(v.y), std::abs(v.z)});
            }
            const float mult = maxAbs > 0.0f ? maxAbs / 32767.0f : 1.0f;
            Write(out, mult);
            Write(out, Checked16(morph.diff.size(), "TRI vertex count"));
            for (const auto& [index, v] : Sorted(morph.diff)) {
                Write(out, Checked16(index, "TRI vertex index"));
                Write(out, static_cast<std::int16_t>(std::lround(v.x / mult)));
                Write(out, static_cast<std::int16_t>(std::lround(v.y / mult)));
                Write(out, static_cast<std::int16_t>(std::lround(v.z / mult)));
            }
        }
    }
    Write<std::uint16_t>(out, 0);  // UV morph count, always 0 here
    out.close();
    if (!out) throw std::runtime_error("write failed: " + PathText(file));
}

std::vector<TriShape> ReadTri(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error("cannot open " + PathText(file));
    char magic[4]{};
    in.read(magic, 4);
    if (!in || std::string(magic, 4) != "PIRT") throw std::runtime_error("not a TRI file: " + PathText(file));
    std::vector<TriShape> shapes(Read<std::uint16_t>(in));
    for (auto& shape : shapes) {
        shape.name = ReadName8(in);
        shape.morphs.resize(Read<std::uint16_t>(in));
        for (auto& morph : shape.morphs) {
            morph.name = ReadName8(in);
            const auto mult = Read<float>(in);
            const auto n = Read<std::uint16_t>(in);
            for (std::uint16_t j = 0; j < n; ++j) {
                const auto index = Read<std::uint16_t>(in);
                const auto x = Read<std::int16_t>(in), y = Read<std::int16_t>(in), z = Read<std::int16_t>(in);
                morph.diff[index] = Vector3(x * mult, y * mult, z * mult);
            }
        }
    }
    return shapes;
}

}  // namespace ubeconv

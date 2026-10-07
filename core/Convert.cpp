#include <fstream>
#include "ubeconv.h"

#include <array>
#include <stdexcept>

namespace ubeconv {

namespace {
    const std::filesystem::path kRefOsp = "RefTemplates/UBE 2.0 TBD and 3BA conversion sliders/3BA to UBE 2.0.osp";

    struct PartSpec {
        const char* osp;
        const char* set;
        const char* shape;
    };
    constexpr PartSpec kTorso{"SliderSets/UBE SE 2.0 Release Body.osp", "UBE SE 2.0 Release Body", "BaseShape"};
    constexpr PartSpec kHands{"SliderSets/UBE SE 2.0 Release Hands.osp", "UBE SE 2.0 Release Hands", "Hands"};
    constexpr PartSpec kFeet{"SliderSets/UBE SE 2.0 Release Feet.osp", "UBE SE 2.0 Release Feet", "Feet"};

    SliderBody LoadPart(const std::vector<std::filesystem::path>& roots, const PartSpec& p) {
        return LoadSliderBody(roots, p.osp, p.set, p.shape);
    }

    // Splices the UBE part into `nif`, cut to where the converted 3BA body was, and returns its morphs.
    TriShape SpliceBody(nifly::NifFile& nif, const SliderBody& part, std::vector<Vector3> cutCloud, float cutDistance) {
        nifly::NifFile src;
        if (src.Load(part.nif) != 0) throw std::runtime_error("cannot load " + PathText(part.nif));
        auto* srcShape = FindShape(src, part.shape);
        if (!srcShape) throw std::runtime_error("UBE shape missing: " + part.shape);
        auto* shape = nif.CloneShape(srcShape, part.shape, &src);
        if (!shape) throw std::runtime_error("cloning UBE shape failed: " + part.shape);

        const PointIndex cut(std::move(cutCloud));
        std::vector<std::uint32_t> dropped;
        for (std::uint32_t i = 0; i < part.base.size(); ++i) {
            if (cut.NearestDistance(part.base[i]) > cutDistance) dropped.push_back(i);
        }
        const auto keep = KeepMap(part.base.size(), dropped);
        if (!dropped.empty()) {
            std::vector<std::uint16_t> idx(dropped.begin(), dropped.end());
            if (nif.DeleteVertsForShape(shape, idx)) throw std::runtime_error("cut removed the whole UBE shape: " + part.shape);
        }

        TriShape ts{part.shape, {}};
        for (const auto& [name, diff] : part.sliders) {
            TriMorph m{name, {}};
            for (const auto& [i, d] : diff) {
                if (i < keep.size() && keep[i] >= 0) m.diff[static_cast<std::uint32_t>(keep[i])] = OffsetToSkin(nif, shape, d);
            }
            if (!m.diff.empty()) ts.morphs.push_back(std::move(m));
        }
        return ts;
    }
}  // namespace

std::unique_ptr<Assets> LoadAssets(const std::vector<std::filesystem::path>& roots) {
    auto a = std::make_unique<Assets>();
    a->ref = LoadSliderBody(roots, kRefOsp, "3BA to UBE 2.0", "3BA to UBE");
    if (!a->ref.sliders.contains(a->refSlider)) throw std::runtime_error("reference slider '3ba' missing");
    a->torso = LoadPart(roots, kTorso);
    a->hands = LoadPart(roots, kHands);
    a->feet = LoadPart(roots, kFeet);
    a->ube = MergeBodies({&a->torso, &a->hands, &a->feet});
    a->refIndex = PointIndex(a->ref.base);
    a->ubeIndex = PointIndex(a->ube.base);
    a->refSign = DetectRefSign(a->ref.base, a->ref.sliders.at(a->refSlider), a->ubeIndex);
    return a;
}

TriShape MorphsFor(const std::string& shapeName, const std::vector<std::vector<PointIndex::Hit>>& hits,
                   const std::map<std::string, SparseDiff>& sliders, const std::function<Vector3(const Vector3&)>& toSkin) {
    TriShape ts{shapeName, {}};
    for (const auto& [name, diff] : sliders) {
        TriMorph m{name, {}};
        for (std::uint32_t i = 0; i < hits.size(); ++i) {
            const auto d = Blend(hits[i], diff);
            if (d.length() > 1e-5f) m.diff[i] = toSkin(d);
        }
        if (!m.diff.empty()) ts.morphs.push_back(std::move(m));
    }
    return ts;
}

ConvertReport Convert(const Assets& a, const std::filesystem::path& inNif, const std::filesystem::path& outNif,
                      const std::filesystem::path& outTri, const ConvertOptions& opt) {
    nifly::NifFile nif;
    if (nif.Load(inNif) != 0) throw std::runtime_error("cannot load " + PathText(inNif));

    ConvertReport report;
    report.refSign = a.refSign;
    std::vector<TriShape> tri;
    std::array<std::vector<nifly::NiShape*>, 4> bodyShapes;  // indexed by PartKind
    std::array<std::vector<Vector3>, 4> cutClouds;
    const auto& refOffsets = a.ref.sliders.at(a.refSlider);

    for (auto* shape : nif.GetShapes()) {
        const auto kind = ClassifyShape(nif, shape);
        auto verts = GlobalVerts(nif, shape);
        // Step 1: move from 3BA shape to UBE shape.
        for (auto& v : verts) v += Blend(a.refIndex.Query(v, opt.k), refOffsets) * a.refSign;

        if (kind != PartKind::Armor) {
            const auto k = static_cast<std::size_t>(kind);
            bodyShapes[k].push_back(shape);
            cutClouds[k].insert(cutClouds[k].end(), verts.begin(), verts.end());
            continue;
        }

        SetGlobalVerts(nif, shape, verts);
        nif.CalcNormalsForShape(shape);
        nif.CalcTangentsForShape(shape);

        // Step 2: carry the UBE body sliders over as morphs.
        std::vector<std::vector<PointIndex::Hit>> hits(verts.size());
        for (std::size_t i = 0; i < verts.size(); ++i) hits[i] = a.ubeIndex.Query(verts[i], opt.k);
        auto ts = MorphsFor(shape->name.get(), hits, a.ube.sliders,
                            [&](const Vector3& d) { return OffsetToSkin(nif, shape, d); });
        if (!ts.morphs.empty()) tri.push_back(std::move(ts));
        report.converted.push_back(shape->name.get());
    }

    // Step 3: replace built-in 3BA body parts with the UBE ones, cut like the originals.
    const std::array<std::pair<PartKind, const SliderBody*>, 3> parts{
        {{PartKind::Torso, &a.torso}, {PartKind::Hands, &a.hands}, {PartKind::Feet, &a.feet}}};
    for (const auto& [kind, part] : parts) {
        const auto k = static_cast<std::size_t>(kind);
        if (bodyShapes[k].empty()) continue;
        for (auto* s : bodyShapes[k]) {
            report.replacedBody.push_back(s->name.get());
            nif.DeleteShape(s);
        }
        tri.push_back(SpliceBody(nif, *part, std::move(cutClouds[k]), opt.cutDistance));
    }

    // Step 4: point RaceMenu/OBody at the morphs.
    SetBodyTri(nif, opt.bodyTriPath);

    for (const auto& p : {outTri, outNif}) {
        if (!p.parent_path().empty()) std::filesystem::create_directories(p.parent_path());
    }
    WriteTri(outTri, tri);
    std::ofstream f(outNif, std::ios::binary);
    if (!f || nif.Save(f) != 0) throw std::runtime_error("cannot save " + PathText(outNif));
    f.close();
    if (!f) throw std::runtime_error("write failed: " + PathText(outNif));
    return report;
}

void SetBodyTri(nifly::NifFile& nif, const std::string& path) {
    auto* root = nif.GetRootNode();
    if (!root) throw std::runtime_error("nif has no root node");
    nifly::NiStringExtraData* found = nullptr;
    for (auto& ref : root->extraDataRefs) {
        auto* e = nif.GetHeader().GetBlock<nifly::NiStringExtraData>(ref);
        if (e && e->name.get() == "BODYTRI") {
            found = e;
            if (path.empty()) ref.Clear();  // stale morphs must not survive
        }
    }
    if (path.empty()) {
        if (found) nif.DeleteUnreferencedBlocks<nifly::NiStringExtraData>();
        return;
    }
    if (!found) {
        auto extra = std::make_unique<nifly::NiStringExtraData>();
        extra->name.get() = "BODYTRI";
        found = extra.get();
        nif.AssignExtraData(root, std::move(extra));
    }
    found->stringData.get() = path;
}

}  // namespace ubeconv

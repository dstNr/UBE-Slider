// Developer tool: inspect, convert and measure nifs outside the game.
#include "ubeconv.h"

#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <exception>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace ubeconv;

int DryRun(int argc, char** argv);  // dryrun.cpp
int Morphs(int argc, char** argv);  // morphs.cpp

namespace {
    const char* KindName(PartKind k) {
        switch (k) {
            case PartKind::Torso: return "torso";
            case PartKind::Hands: return "hands";
            case PartKind::Feet: return "feet";
            default: return "armor";
        }
    }

    struct Args {
        std::vector<std::filesystem::path> roots;
        std::vector<std::string> positional;
        float cut = 1.0f;
    };

    Args Parse(int argc, char** argv) {
        Args a;
        for (int i = 2; i < argc; ++i) {
            if (!std::strcmp(argv[i], "--root") && i + 1 < argc) {
                a.roots.emplace_back(argv[++i]);
            } else if (!std::strcmp(argv[i], "--cut") && i + 1 < argc) {
                a.cut = std::stof(argv[++i]);
            } else {
                a.positional.emplace_back(argv[i]);
            }
        }
        return a;
    }

    int Usage() {
        std::fprintf(stderr,
                     "usage:\n"
                     "  ubeconv-cli inspect <nif>\n"
                     "  ubeconv-cli refsign --root <BodySlide dir> [--root ...]\n"
                     "  ubeconv-cli convert --root <dir> [--root ...] <in.nif> <out.nif> <out.tri> <bodyTriPath> [--cut D]\n"
                     "  ubeconv-cli compare <a.nif> <b.nif>\n"
                     "  ubeconv-cli eyes <reference.nif> <nif> [<nif> ...]\n"
                     "  ubeconv-cli headfit <vanilla head.nif> <ube head.nif> <part.nif> <out.nif> [<fadeStart> <fadeEnd>]\n"
                     "  ubeconv-cli clip --root <dir> [--root ...] <a.nif> [<b.nif>]\n"
                     "  ubeconv-cli dryrun --mo2 <instance> --profile <name> --data <game Data> --out <dir>"
                     " [--extra <Data-like dir> ...] [--limit N] [--only <path part>]\n"
                     "  ubeconv-cli morphs --mo2 <instance> --profile <name> --data <game Data> --out <csv>"
                     " [--extra <dir> ...] [--reg R] [--min L] [--max H]\n");
        return 2;
    }

    int Inspect(const Args& a) {
        if (a.positional.size() != 1) return Usage();
        nifly::NifFile nif;
        if (nif.Load(a.positional[0]) != 0) throw std::runtime_error("cannot load " + a.positional[0]);
        for (auto* s : nif.GetShapes()) {
            std::string tex;
            nif.GetTextureSlot(s, tex, 0);
            std::printf("%-48s %7zu %-6s %s\n", s->name.get().c_str(), GlobalVerts(nif, s).size(),
                        KindName(ClassifyShape(nif, s)), tex.c_str());
        }
        return 0;
    }

    int RefSign(const Args& a) {
        if (a.roots.empty()) return Usage();
        const auto assets = LoadAssets(a.roots);
        const auto& off = assets->ref.sliders.at(assets->refSlider);
        const auto& ube = assets->ubeIndex;  // torso + hands + feet, like the reference shape
        double plus = 0.0, minus = 0.0;
        for (const auto& [i, d] : off) {
            plus += ube.NearestDistance(assets->ref.base[i] + d);
            minus += ube.NearestDistance(assets->ref.base[i] - d);
        }
        std::printf("sign %+.0f  mean(+1) %.4f  mean(-1) %.4f  entries %zu\n", assets->refSign,
                    plus / off.size(), minus / off.size(), off.size());
        return 0;
    }

    int ConvertCmd(const Args& a) {
        if (a.roots.empty() || a.positional.size() != 4) return Usage();
        const auto assets = LoadAssets(a.roots);
        ConvertOptions opt;
        opt.cutDistance = a.cut;
        opt.bodyTriPath = a.positional[3];
        const auto r = Convert(*assets, a.positional[0], a.positional[1], a.positional[2], opt);
        std::printf("refSign %+.0f\n", r.refSign);
        for (const auto& s : r.converted) std::printf("converted  %s\n", s.c_str());
        for (const auto& s : r.replacedBody) std::printf("body       %s\n", s.c_str());
        return 0;
    }

    int CompareCmd(const Args& a) {
        if (a.positional.size() != 2) return Usage();
        std::printf("%-48s %7s %-7s %10s %10s\n", "shape", "verts", "mode", "mean", "max");
        for (const auto& d : Compare(a.positional[0], a.positional[1])) {
            std::printf("%-48s %7zu %-7s %10.4f %10.4f\n", d.shape.c_str(), d.verts, d.byIndex ? "index" : "nearest",
                        d.mean, d.max);
        }
        return 0;
    }

    // Calibration for Spec C: UV layout overlap (IoU) of each mesh with the reference eye mesh (first positional).
    int EyesCmd(const Args& a) {
        if (a.positional.size() < 2) return Usage();
        nifly::NifFile target;
        if (target.Load(a.positional[0]) != 0) throw std::runtime_error("cannot load " + a.positional[0]);
        const auto ref = ShapeLayout(target);
        std::printf("mesh,uvs,tris,iou\n");
        for (std::size_t i = 1; i < a.positional.size(); ++i) {
            const auto& path = a.positional[i];
            nifly::NifFile nif;
            if (nif.Load(path) != 0) {
                std::printf("%s,-,-,cannot load\n", path.c_str());
                continue;
            }
            const auto layout = ShapeLayout(nif);
            std::printf("%s,%zu,%zu,%.4f\n", path.c_str(), layout.uvs.size(), layout.tris.size(), UVLayoutIoU(layout, ref));
        }
        return 0;
    }
    struct ClipStat {
        std::size_t verts = 0, inside = 0;
        double mean = 0.0;
    };
    ClipStat Stat(const std::vector<float>& d) {
        ClipStat s;
        s.verts = d.size();
        for (const float x : d) {
            s.mean += x;
            if (x < -kInsideTolerance) ++s.inside;
        }
        if (!d.empty()) s.mean /= static_cast<double>(d.size());
        return s;
    }

    int ClipCmd(const Args& a) {
        if (a.roots.empty() || a.positional.empty() || a.positional.size() > 2) return Usage();
        const auto assets = LoadAssets(a.roots);
        const auto ca = Clearance(a.positional[0], assets->ref);  // 3BA source vs full 3BA reference
        std::vector<ShapeClearance> cb;
        if (a.positional.size() == 2) cb = Clearance(a.positional[1], assets->ube);  // converted vs UBE body
        std::printf("%-40s %7s %9s %9s", "shape", "verts", "inside(a)", "mean(a)");
        if (!cb.empty()) std::printf(" %9s %9s %9s", "inside(b)", "mean(b)", "mean|d|");
        std::printf("\n");
        for (const auto& s : ca) {
            const auto sa = Stat(s.distances);
            std::printf("%-40s %7zu %9zu %9.4f", s.shape.c_str(), sa.verts, sa.inside, sa.mean);
            if (!cb.empty()) {
                const ShapeClearance* o = nullptr;
                for (const auto& t : cb) {
                    if (t.shape == s.shape) o = &t;
                }
                if (!o) {
                    std::printf(" %9s %9s %9s", "-", "-", "-");
                } else {
                    const auto sb = Stat(o->distances);
                    std::printf(" %9zu %9.4f", sb.inside, sb.mean);
                    if (o->distances.size() == s.distances.size() && !s.distances.empty()) {
                        double d = 0.0;
                        for (std::size_t i = 0; i < s.distances.size(); ++i) d += std::fabs(s.distances[i] - o->distances[i]);
                        std::printf(" %9.4f", d / static_cast<double>(s.distances.size()));
                    } else {
                        std::printf(" %9s", "-");
                    }
                }
            }
            std::printf("\n");
        }
        return 0;
    }
    // Head-bone space normals (engine notes §12.3), recalculated if the shape has none.
    std::vector<Vector3> HeadBoneNormals(nifly::NifFile& nif, nifly::NiShape* shape) {
        nifly::MatTransform toBone;
        if (!nif.GetShapeTransformSkinToBone(shape, kHeadBone, toBone)) return {};
        if (const auto* n = nif.GetNormalsForShape(shape); !n || n->empty()) nif.CalcNormalsForShape(shape, true);
        const auto* normals = nif.GetNormalsForShape(shape);
        std::vector<Vector3> out;
        if (!normals) return out;
        for (const auto& n : *normals) {
            auto d = toBone.ApplyTransformToDir(n);
            d.Normalize();
            out.push_back(d);
        }
        return out;
    }

    // Calibration for Spec E: fits every shape of a head part nif from the vanilla head onto the UBE head and writes it.
    // Everything in head-bone space. near = vertices closer than fadeEnd to the vanilla head; sitErr = mean over them
    // of |distance to the UBE head - distance to the vanilla head before the fit|: 0 means the part sits on the UBE
    // head exactly as on the vanilla head.
    int HeadFitCmd(const Args& a) {
        if (a.positional.size() != 4 && a.positional.size() != 6) return Usage();
        const float fadeStart = a.positional.size() == 6 ? std::stof(a.positional[4]) : 2.0f;
        const float fadeEnd = a.positional.size() == 6 ? std::stof(a.positional[5]) : 6.0f;
        nifly::NifFile vanillaNif, ubeNif, part;
        for (auto [nif, path] : {std::pair{&vanillaNif, &a.positional[0]}, std::pair{&ubeNif, &a.positional[1]},
                                 std::pair{&part, &a.positional[2]}}) {
            if (nif->Load(*path) != 0) throw std::runtime_error("cannot load " + *path);
        }
        auto* vs = LargestShape(vanillaNif);
        auto* us = LargestShape(ubeNif);
        if (!vs || !us) throw std::runtime_error("a head nif has no shape");
        const auto vanillaVerts = HeadBoneVerts(vanillaNif, vs);
        const auto vanillaNormals = HeadBoneNormals(vanillaNif, vs);
        const auto ubeVerts = HeadBoneVerts(ubeNif, us);
        const auto ubeNormals = HeadBoneNormals(ubeNif, us);
        if (vanillaVerts.empty() || ubeVerts.empty()) throw std::runtime_error("a head is not skinned to the head bone");
        const HeadFit fit(vanillaVerts, ubeVerts);
        const PointIndex vanillaIndex(vanillaVerts);
        std::printf("fade %.2f..%.2f\n%-40s %7s %7s %12s %12s %10s\n", fadeStart, fadeEnd, "shape", "verts", "near",
                    "sitErr(ube)", "sitErr(fit)", "maxOffset");
        for (auto* s : part.GetShapes()) {
            auto verts = HeadBoneVerts(part, s);
            if (verts.empty()) {
                std::printf("%-40s not skinned to the head bone, skipped\n", s->name.get().c_str());
                continue;
            }
            const auto onVanilla = SignedDistances(verts, vanillaVerts, vanillaNormals);
            const auto onUbe = SignedDistances(verts, ubeVerts, ubeNormals);
            std::vector<bool> near(verts.size());
            float maxOffset = 0.0f;
            for (std::size_t i = 0; i < verts.size(); ++i) {
                near[i] = vanillaIndex.NearestDistance(verts[i]) < fadeEnd;
                const auto o = fit.Offset(verts[i], fadeStart, fadeEnd);
                maxOffset = std::max(maxOffset, o.length());
                verts[i] += o;
            }
            const auto fitted = SignedDistances(verts, ubeVerts, ubeNormals);
            std::size_t n = 0;
            double before = 0.0, after = 0.0;
            for (std::size_t i = 0; i < verts.size(); ++i) {
                if (!near[i]) continue;
                ++n;
                before += std::fabs(onUbe[i] - onVanilla[i]);
                after += std::fabs(fitted[i] - onVanilla[i]);
            }
            std::printf("%-40s %7zu %7zu %12.4f %12.4f %10.4f\n", s->name.get().c_str(), verts.size(), n,
                        n ? before / n : 0.0, n ? after / n : 0.0, maxOffset);
            SetHeadBoneVerts(part, s, verts);
        }
        if (part.Save(a.positional[3]) != 0) throw std::runtime_error("cannot save " + a.positional[3]);
        return 0;
    }
}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) return Usage();
    try {
        const auto args = Parse(argc, argv);
        const std::string cmd = argv[1];
        if (cmd == "inspect") return Inspect(args);
        if (cmd == "refsign") return RefSign(args);
        if (cmd == "convert") return ConvertCmd(args);
        if (cmd == "compare") return CompareCmd(args);
        if (cmd == "eyes") return EyesCmd(args);
        if (cmd == "clip") return ClipCmd(args);
        if (cmd == "headfit") return HeadFitCmd(args);
        if (cmd == "dryrun") return DryRun(argc, argv);
        if (cmd == "morphs") return Morphs(argc, argv);
        return Usage();
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}

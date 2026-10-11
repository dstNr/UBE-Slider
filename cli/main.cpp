// Developer tool: inspect, convert and measure nifs outside the game.
#include "ubeconv.h"

#include <cmath>
#include <cstdio>
#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <limits>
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
                     "  ubeconv-cli inspect <nif|tri>\n"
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
        if (a.positional[0].ends_with(".tri")) {
            for (const auto& shape : ReadTri(a.positional[0])) {
                std::uint32_t maxIndex = 0;
                float maxLen = 0;
                std::string maxMorph;
                for (const auto& m : shape.morphs)
                    for (const auto& [i, d] : m.diff) {
                        maxIndex = std::max(maxIndex, static_cast<std::uint32_t>(i));
                        if (d.length() > maxLen) maxLen = d.length(), maxMorph = m.name;
                    }
                std::printf("%-48s %5zu morphs  max vertex index %u  max offset %.2f (%s)\n", shape.name.c_str(),
                            shape.morphs.size(), maxIndex, maxLen, maxMorph.c_str());
            }
            return 0;
        }
        nifly::NifFile nif;
        if (nif.Load(a.positional[0]) != 0) throw std::runtime_error("cannot load " + a.positional[0]);
        for (auto* s : nif.GetShapes()) {
            std::string tex;
            nif.GetTextureSlot(s, tex, 0);
            const auto verts = GlobalVerts(nif, s);
            const auto b = s->GetBounds();
            std::printf("%-48s %7zu %-6s %s  bounds (%.1f %.1f %.1f) r %.1f\n", s->name.get().c_str(), verts.size(),
                        KindName(ClassifyShape(nif, s)), tex.c_str(), b.center.x, b.center.y, b.center.z, b.radius);
            // Skinning blocks the renderer reads: skeleton root, bones, SSE partition vertex data.
            if (const auto* ref = s->SkinInstanceRef()) {
                const auto& hdr = nif.GetHeader();
                if (auto* skin = hdr.GetBlock<nifly::NiSkinInstance>(*ref)) {
                    std::size_t nullBones = 0;
                    for (auto& bone : skin->boneRefs) nullBones += hdr.GetBlock(bone) ? 0 : 1;
                    const auto* target = hdr.GetBlock<nifly::NiNode>(skin->targetRef);
                    std::printf("  skin: root '%s' (block %u), %zu bones, %zu missing\n",
                                target ? target->name.get().c_str() : "?", skin->targetRef.index, static_cast<std::size_t>(skin->boneRefs.GetSize()), nullBones);
                    if (const auto* part = hdr.GetBlock<nifly::NiSkinPartition>(skin->skinPartitionRef)) {
                        std::size_t tris = 0;
                        for (const auto& p : part->partitions) tris += p.triangles.size();
                        std::printf("  skin partition: %zu vert data, %u verts, data size %u, vertex size %u, %zu tris in %zu parts\n",
                                    part->vertData.size(), part->numVertices, part->dataSize, part->vertexSize, tris,
                                    part->partitions.size());
                    }
                }
            }
            // Dismember partitions: the engine draws a partition only if its slot is in the armor addon's slots.
            nifly::NiVector<nifly::BSDismemberSkinInstance::PartitionInfo> parts;
            std::vector<int> triParts;
            std::vector<nifly::Triangle> tris;
            if (!nif.GetShapePartitions(s, parts, triParts) || !s->GetTriangles(tris)) continue;
            for (std::size_t p = 0; p < parts.size(); ++p) {
                std::size_t count = 0;
                float lo = std::numeric_limits<float>::max(), hi = std::numeric_limits<float>::lowest();
                for (std::size_t t = 0; t < tris.size() && t < triParts.size(); ++t) {
                    if (triParts[t] != static_cast<int>(p)) continue;
                    ++count;
                    for (const auto v : {tris[t].p1, tris[t].p2, tris[t].p3}) {
                        lo = std::min(lo, verts[v].z);
                        hi = std::max(hi, verts[v].z);
                    }
                }
                std::printf("  partition %3u  %7zu tris  z %.2f..%.2f\n", parts[p].partID, count, count ? lo : 0.0f, count ? hi : 0.0f);
            }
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
    // Head-bone space surface of a head nif's largest shape.
    HeadSurface Surface(nifly::NifFile& nif) {
        auto* shape = LargestShape(nif);
        std::vector<nifly::Triangle> tris;
        if (!shape || !shape->GetTriangles(tris)) throw std::runtime_error("a head nif has no triangle shape");
        auto verts = HeadBoneVerts(nif, shape);
        if (verts.empty()) throw std::runtime_error("a head is not skinned to the head bone");
        return HeadSurface(std::move(verts), tris);
    }

    // Calibration for Spec E: fits every shape of a head part nif from the vanilla head onto the UBE head and writes it.
    // Everything in head-bone space. near = vertices closer than fadeEnd to the vanilla head; sitErr = mean over them
    // of |height over the UBE head - height over the vanilla head|: 0 means the part sits on the UBE head exactly as
    // on the vanilla head.
    int HeadFitCmd(const Args& a) {
        if (a.positional.size() != 4 && a.positional.size() != 6) return Usage();
        const float fadeStart = a.positional.size() == 6 ? std::stof(a.positional[4]) : 2.0f;
        const float fadeEnd = a.positional.size() == 6 ? std::stof(a.positional[5]) : 6.0f;
        nifly::NifFile vanillaNif, ubeNif, part;
        for (auto [nif, path] : {std::pair{&vanillaNif, &a.positional[0]}, std::pair{&ubeNif, &a.positional[1]},
                                 std::pair{&part, &a.positional[2]}}) {
            if (nif->Load(*path) != 0) throw std::runtime_error("cannot load " + *path);
        }
        const auto vanilla = Surface(vanillaNif);
        auto clock = std::chrono::steady_clock::now();
        const auto ms = [&clock] {
            const auto now = std::chrono::steady_clock::now();
            const double d = std::chrono::duration<double, std::milli>(now - clock).count();
            clock = now;
            return d;
        };
        const auto ube = Surface(ubeNif);
        std::printf("UBE head surface %.1f ms\n", ms());
        std::printf("fade %.2f..%.2f\n%-40s %7s %7s %12s %12s %10s\n", fadeStart, fadeEnd, "shape", "verts", "near",
                    "sitErr(ube)", "sitErr(fit)", "maxOffset");
        for (auto* s : part.GetShapes()) {
            auto verts = HeadBoneVerts(part, s);
            if (verts.empty()) {
                std::printf("%-40s not skinned to the head bone, skipped\n", s->name.get().c_str());
                continue;
            }
            std::vector<nifly::Triangle> tris;
            s->GetTriangles(tris);
            const auto measured = MeasurePart(vanilla, verts, tris);
            ms();
            const auto offsets = FitPart(ube, measured, verts, fadeStart, fadeEnd);
            const double fitMs = ms();
            const auto original = verts;
            std::size_t n = 0;
            double before = 0.0, after = 0.0;
            float maxOffset = 0.0f;
            for (std::size_t i = 0; i < verts.size(); ++i) {
                const float h = measured.verts[i];
                const float unfitted = ube.Height(verts[i]);
                maxOffset = std::max(maxOffset, offsets[i].length());
                verts[i] += offsets[i];
                if (std::isnan(h) || std::isnan(unfitted) || std::fabs(h) >= fadeEnd) continue;  // open edges stay
                ++n;
                before += std::fabs(unfitted - h);
                const float fitted = ube.Height(verts[i]);
                after += std::isnan(fitted) ? 0.0 : std::fabs(fitted - h);
            }
            // poke: points inside the triangles (a 1/5 barycentric grid, other points than the fit's) less than
            // fadeStart above the vanilla head that end up under the UBE skin.
            std::size_t above = 0, poked = 0;
            for (const auto& t : tris) {
                for (int i = 0; i <= 5; ++i) {
                    for (int j = 0; i + j <= 5; ++j) {
                        const int k = 5 - i - j;
                        if (i == 5 || j == 5 || k == 5) continue;
                        const auto at = [&](const std::vector<Vector3>& p) {
                            return (p[t.p1] * static_cast<float>(i) + p[t.p2] * static_cast<float>(j) + p[t.p3] * static_cast<float>(k)) / 5.0f;
                        };
                        const float h = vanilla.Height(at(original));
                        if (!(h > 0.0f && h < fadeStart)) continue;
                        ++above;
                        if (ube.Height(at(verts)) < 0.0f) ++poked;
                    }
                }
            }
            std::printf("%-40s %7zu %7zu %12.4f %12.4f %10.4f  poke %zu/%zu  fit %.1f ms\n", s->name.get().c_str(), verts.size(),
                        n, n ? before / n : 0.0, n ? after / n : 0.0, maxOffset, poked, above, fitMs);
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

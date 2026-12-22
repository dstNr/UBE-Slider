#include "Pipeline.h"

#include "Seh.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cwctype>
#include <stdexcept>

namespace UBEComp::Pipeline {

    namespace {
        namespace fs = std::filesystem;
        using ubeconv::PathText;

        fs::path Utf8Path(const std::string& s) { return fs::path(std::u8string(s.begin(), s.end())); }
        fs::path Tmp(fs::path p) { return p += ".tmp"; }
        std::uint64_t Mtime(const fs::path& p) {
            return static_cast<std::uint64_t>(fs::last_write_time(p).time_since_epoch().count());
        }

        long long Since(std::chrono::steady_clock::time_point t0) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        }

        // The shapes of a nif; empty if missing or unreadable.
        std::vector<Logic::ShapeInfo> Shapes(const fs::path& file) {
            std::vector<Logic::ShapeInfo> shapes;
            if (file.empty()) return shapes;
            std::string error;
            const bool read = Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(file) != 0) throw std::runtime_error("cannot load");
                    for (auto* s : nif.GetShapes()) shapes.push_back({s->name.get(), s->GetNumVertices()});
                },
                error);
            return read ? shapes : std::vector<Logic::ShapeInfo>{};
        }

        // The slider set that built this mesh (Logic::PickProject against the game mesh `built`).
        const Project* PickProject(const ProjectIndex& projects, const std::string& key, const std::vector<Logic::ShapeInfo>& built) {
            const auto it = projects.find(key);
            if (it == projects.end()) return nullptr;
            std::vector<Logic::ProjectCandidate> candidates;
            for (const auto& p : it->second) {
                std::error_code ec;
                candidates.push_back({!p.source.empty() && fs::is_regular_file(p.source, ec), p.evidence, p.shapes});
            }
            std::vector<std::string> names;
            for (const auto& s : built) names.push_back(s.name);
            const auto pick = Logic::PickProject(candidates, names);
            return pick ? &it->second[*pick] : nullptr;
        }

        // Where a GeneratedOutputs name (relative to meshes) lives now among all roots (Logic::PickGenerated).
        bool There(const Env& env, const std::string& name) {
            const fs::path rel = fs::path("meshes") / fs::path(name);
            return Logic::PickGenerated(rel.filename().string(), env.list(rel.parent_path())).has_value();
        }
    }

    bool Recorded(Outcome o) { return o == Outcome::Converted || o == Outcome::Failed || o == Outcome::AlreadyUbe; }

    const char* OutcomeText(Outcome o) {
        switch (o) {
            case Outcome::UpToDate: return "up to date";
            case Outcome::Converted: return "converted";
            case Outcome::Failed: return "failed";
            case Outcome::NotLoose: return "source not loose";
            case Outcome::Unsupported: return "unsupported mesh path";
            case Outcome::AlreadyUbe: return "already UBE";
            case Outcome::Unknown3BA: return "body unknown, not converted";
            case Outcome::PublishFailed: return "publishing failed";
        }
        return "?";
    }

    ProjectIndex IndexProjects(const std::vector<fs::path>& bs, std::size_t& sets, std::size_t& bad) {
        ProjectIndex projects;
        std::vector<std::wstring> seen;
        for (const auto& root : bs) {
            std::error_code ec;
            for (fs::directory_iterator it(root / "SliderSets", ec), end; !ec && it != end; it.increment(ec)) {
                auto name = it->path().filename().wstring();
                std::ranges::transform(name, name.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
                if (!name.ends_with(L".osp") || std::ranges::find(seen, name) != seen.end()) continue;
                seen.push_back(name);
                try {
                    for (const auto& s : ubeconv::ReadOsp(it->path())) {
                        std::vector<Logic::ShapeInfo> shapes;
                        std::vector<std::string> names;
                        for (const auto& sh : s.shapes) {
                            shapes.push_back({sh.name, 0});
                            names.push_back(sh.name);
                        }
                        std::vector<std::string> sliders;
                        for (const auto& sl : s.sliders) sliders.push_back(sl.name);
                        const auto shapeData = fs::path("ShapeData") / Utf8Path(s.dataFolder) / Utf8Path(s.sourceFile);
                        fs::path source;
                        for (const auto& r : bs) {
                            std::error_code e;
                            if (fs::is_regular_file(r / shapeData, e)) {
                                source = r / shapeData;
                                break;
                            }
                        }
                        projects[Logic::ProjectKey(s.outputPath, s.outputFile)].push_back(
                            {source, fs::path("CalienteTools") / "BodySlide" / shapeData,
                             PathText(root.parent_path().parent_path().filename()), s.name, Logic::Has3BAEvidence(shapes, sliders),
                             std::move(names)});
                        ++sets;
                    }
                } catch (...) {
                    ++bad;
                }
            }
        }
        return projects;
    }

    Described Describe(const Env& env, const std::string& mesh) {
        Described d;
        auto& r = d.result;
        d.done = true;
        const auto outs = Logic::GeneratedOutputs(mesh);
        if (!outs) {
            r.outcome = Outcome::Unsupported;
            return d;
        }
        d.outs = *outs;
        // Records name either weight variant (vanilla Elven gauntlets: "_0"). Both convert from the same game mesh, the
        // "_1" one where it exists, so a request for either computes the same manifest entry (plugin and prebuild).
        fs::path gameRel = fs::path("meshes") / fs::path(mesh);
        auto game = env.resolve(gameRel);
        if (mesh.ends_with("_0.nif")) {
            const auto heavy = fs::path("meshes") / fs::path(mesh.substr(0, mesh.size() - 6) + "_1.nif");
            if (auto h = env.resolve(heavy); !h.empty()) gameRel = heavy, game = std::move(h);
        }
        const auto gameShapes = Shapes(game);
        const Project* project =
            env.projects ? PickProject(*env.projects, Logic::ProjectKeyForMesh(Logic::StripPgDups(mesh)), gameShapes) : nullptr;
        // Only projects for another body (CBBE) found, but the game mesh has a 3BA body: the 3BA project is hidden,
        // e.g. by another mod's slider set file of the same name. Convert what the game shows.
        if (project && !project->evidence && Logic::Has3BAEvidence(gameShapes, {})) {
            r.detail += "no 3BA BodySlide project found, converting the 3BA game mesh; ";
            project = nullptr;
        }
        d.source = project ? project->source : game;
        d.evidence = project && project->evidence;
        std::error_code ec;
        if (d.source.empty() || !fs::is_regular_file(d.source, ec)) {
            r.outcome = Outcome::NotLoose;  // the file may become loose later (no BSA reading)
            r.detail += PathText(project ? project->rel : gameRel);
            return d;
        }
        // Relative to Data: the manifest travels with a shared !UBEGen and must not carry the install path.
        r.entry = {outs->meshes.front(), PathText(project ? project->rel : gameRel), fs::file_size(d.source), Mtime(d.source),
                   Logic::kConverterVersion, false};
        // From ShapeData the material comes from the game mesh, which a patcher (PGPatcher TruePBR) may have changed; a
        // rebuild in BodySlide changes it too, and with it the zapped shapes.
        if (project && !game.empty()) {
            d.material = game;
            r.entry.materialSize = fs::file_size(game);
            r.entry.materialMtime = Mtime(game);
        }
        d.done = false;
        return d;
    }

    namespace {
        // Every file of a version, tri first; mesh 0 last: it is the one the plugin looks for.
        std::vector<std::string> InOrder(const Version& v) {
            std::vector<std::string> out{v.tri};
            for (std::size_t i = 1; i < v.files.size(); ++i) out.push_back(v.files[i]);
            out.push_back(v.files.front());
            return out;
        }

        void RemoveTemps(const Env& env, const Version& v) {
            std::error_code ec;
            for (const auto& f : InOrder(v)) fs::remove(Tmp(env.writeMeshes / fs::path(f)), ec);
        }

        int WeightVariant(const std::string& output) { return output.ends_with("_0.nif") ? 0 : 1; }

        fs::path BuiltTorso(const Env& env, int variant) {
            return env.resolve(fs::path("meshes") / "!UBE" / "Body" / ("femalebody_tangent_" + std::to_string(variant) + ".nif"));
        }

        // Fresh file names per conversion (Logic::StampedName): the engine keeps models and SKEE tri files by path for
        // the session. An old tri on the rebuilt mesh, or a held old weight variant blended with the new one, stretches
        // it into spikes.
        Version Named(const Described& d, std::uint64_t stamp) {
            Version v;
            for (const auto& m : d.outs.meshes) v.files.push_back(Logic::StampedName(m, stamp));
            v.tri = Logic::StampedName(d.outs.tri, stamp);
            return v;
        }

        // One conversion per weight variant: the spliced torso is the user's built one of that weight, so the neck seam
        // meets the head. The .tri is the same for all. Throws; nifly may also crash (Guarded).
        void Write(const Env& env, const Described& d, const std::vector<std::string>& built, const ubeconv::FieldFit* field, Version& v) {
            const auto t0 = std::chrono::steady_clock::now();
            for (std::size_t i = 0; i < v.files.size(); ++i) {
                ubeconv::ConvertOptions options;
                options.bodyTriPath = v.tri;
                options.variant = WeightVariant(d.outs.meshes[i]);
                options.builtTorso = BuiltTorso(env, options.variant);
                options.armorShapes = built;
                options.materialSource = d.material;
                options.field = field;
                v.report = ubeconv::Convert(*env.assets, d.source, Tmp(env.writeMeshes / fs::path(v.files[i])),
                                            Tmp(env.writeMeshes / fs::path(v.tri)), options);
            }
            v.ms += Since(t0);
        }

        void Measure(const Env& env, const Described& d, const FieldRequest& request, Version& v) {
            const auto t0 = std::chrono::steady_clock::now();
            ubeconv::FitScore score;
            for (std::size_t i = 0; i < v.files.size(); ++i)
                score = ubeconv::Worse(score, ubeconv::MeasureFit(*env.assets, d.source, Tmp(env.writeMeshes / fs::path(v.files[i])),
                                                                  Tmp(env.writeMeshes / fs::path(v.tri)), request.presets,
                                                                  BuiltTorso(env, WeightVariant(d.outs.meshes[i])), v.report.gone));
            v.score = std::move(score);
            v.msMeasure = Since(t0);
        }

        // Measure and FitField work on helper threads, where Guarded does not catch a crash.
        void RequireWhole(const fs::path& mesh) {
            nifly::NifFile nif;
            if (nif.Load(mesh) != 0) throw std::runtime_error("cannot load " + PathText(mesh));
            for (auto* s : nif.GetShapes())
                for (const auto& v : ubeconv::GlobalVerts(nif, s))
                    if (!std::isfinite(v.x) || !std::isfinite(v.y) || !std::isfinite(v.z))
                        throw std::runtime_error("damaged mesh: a vertex of " + s->name.get() + " has no position");
        }

        // Most of the armor lies above the neck seam: there is no reference skin for heads.
        bool HeadPiece(const Env& env, const Described& d, const std::vector<std::string>& built) {
            const auto& torso = env.assets->torso;
            if (torso.neck.empty()) return false;
            float neck = 0.0f;
            for (const auto i : torso.neck) neck += torso.base[i].z / static_cast<float>(torso.neck.size());
            nifly::NifFile nif;
            if (nif.Load(d.source) != 0) throw std::runtime_error("cannot load " + PathText(d.source));
            std::size_t above = 0, all = 0;
            for (auto* s : ubeconv::KeptArmorShapes(nif, built))
                for (const auto& v : ubeconv::GlobalVerts(nif, s)) ++all, above += v.z > neck;
            return above * 2 > all;
        }
    }

    Prepared Prepare(const Env& env, Described what, const FieldRequest* request) {
        Prepared p;
        p.what = std::move(what);
        auto& d = p.what;
        auto& r = d.result;
        if (d.done) return p;
        d.done = true;  // until the conversion succeeded

        // Shapes for the "already UBE" and 3BA-evidence checks.
        std::vector<Logic::ShapeInfo> shapes;
        bool alreadyUbe = false;
        std::string error;
        if (!Guarded(
                [&] {
                    nifly::NifFile nif;
                    if (nif.Load(d.source) != 0) throw std::runtime_error("cannot load " + PathText(d.source));
                    for (auto* s : nif.GetShapes()) {
                        shapes.push_back({s->name.get(), s->GetNumVertices()});
                        std::string tex;
                        nif.GetTextureSlot(s, tex, 0);
                        // A body texture that is no built-in 3BA part is a UBE body (centroid irrelevant here).
                        if (ubeconv::IsBodyTexture(tex) && ubeconv::ClassifyTexture(tex, 0.0f) == ubeconv::PartKind::Armor)
                            alreadyUbe = true;
                    }
                },
                error)) {
            r.outcome = Outcome::Failed;
            r.detail += error;
            return p;
        }
        if (alreadyUbe) {
            r.outcome = Outcome::AlreadyUbe;
            return p;
        }
        if (!Logic::Has3BAEvidence(shapes, {}) && !d.evidence) {
            if (!env.convertUnknown) {
                r.outcome = Outcome::Unknown3BA;  // not recorded: switching bConvertUnknown on later converts it
                return p;
            }
            r.detail += "no 3BA evidence, assumed 3BA; ";
        }
        if (!env.assets) {
            r.outcome = Outcome::Failed;
            r.detail += "conversion references not loaded";
            return p;
        }

        // The armor shapes the user's build kept; a zapped bra stays in the ShapeData.
        std::vector<std::string> built;
        for (const auto& s : Shapes(d.material)) built.push_back(s.name);

        const auto stamp = static_cast<std::uint64_t>(fs::file_time_type::clock::now().time_since_epoch().count());
        p.fast = Named(d, stamp);
        std::error_code ec;
        fs::create_directories((env.writeMeshes / fs::path(p.fast.tri)).parent_path(), ec);
        if (!Guarded([&] { Write(env, d, built, nullptr, p.fast); }, error)) {
            RemoveTemps(env, p.fast);
            r.outcome = Outcome::Failed;
            r.detail += error;
            return p;
        }
        d.done = false;
        if (!request) return p;

        std::vector<Version> fields;  // the first for its verdict, then one that is nowhere worse
        const bool ok = Guarded(
            [&] {
                RequireWhole(d.source);
                if (p.fast.report.heels) p.fieldNote = "high heels";
                else if (HeadPiece(env, d, built)) p.fieldNote = "head piece";
                p.excluded = !p.fieldNote.empty();
                Measure(env, d, *request, p.fast);
                if (p.excluded) return;
                ubeconv::FieldOptions options;
                options.builtTorso = {BuiltTorso(env, 0), BuiltTorso(env, 1)};
                options.armorShapes = built;
                options.gone = p.fast.report.gone;
                options.foldBreasts = !p.fast.report.folded.empty();
                options.presets = request->presets;
                for (std::size_t i = 0; i < request->tries.size(); ++i) {
                    const auto t0 = std::chrono::steady_clock::now();
                    options.how = request->tries[i];
                    auto& field = fields.emplace_back(Named(d, stamp + 1 + i));
                    const auto fit = ubeconv::FitField(*env.assets, d.source, options);
                    field.ms = Since(t0);
                    Write(env, d, built, &fit, field);
                    Measure(env, d, *request, field);
                    std::string why;
                    const bool fits = ubeconv::FieldWins(*p.fast.score, *field.score, why) || why == ubeconv::kNoGain;
                    if (i > 0) {
                        if (fits) std::swap(fields.front(), field);
                        RemoveTemps(env, field);
                        fields.pop_back();
                    }
                    if (fits) break;
                }
            },
            error);
        if (ok && !p.excluded) {
            p.field = std::move(fields.front());
        } else if (!ok) {
            for (const auto& v : fields) RemoveTemps(env, v);
            p.fieldNote = error.empty() ? "failed" : error;
        }
        return p;
    }

    Result Publish(const Env& env, Prepared p, bool useField) {
        auto r = std::move(p.what.result);
        if (p.what.done) return r;
        const bool field = useField && p.field;
        auto& chosen = field ? *p.field : p.fast;
        if (field) RemoveTemps(env, p.fast);
        else if (p.field) RemoveTemps(env, *p.field);
        r.report = std::move(chosen.report);
        std::vector<fs::path> renamed;
        try {
            for (const auto& f : InOrder(chosen)) {
                const auto to = env.writeMeshes / fs::path(f);
                fs::rename(Tmp(to), to);
                renamed.push_back(to);
            }
        } catch (const std::exception& e) {
            // Environmental (locked file, disk full): not recorded, retried next time. Half a set would win by its stamp.
            RemoveTemps(env, chosen);
            std::error_code ec;
            for (const auto& f : renamed) fs::remove(f, ec);
            r.outcome = Outcome::PublishFailed;
            r.detail += e.what();
            return r;
        }
        r.entry.ok = true;
        r.outcome = Outcome::Converted;
        r.files = std::move(chosen.files);
        r.tri = std::move(chosen.tri);
        return r;
    }

    bool TakesField(std::span<const Prepared> outfit, std::string& why) {
        why.clear();
        bool gain = false;
        for (const auto& p : outfit) {
            if (p.what.done || p.excluded) continue;
            std::string reason;
            if (!p.field || !p.fast.score || !p.field->score) reason = p.fieldNote.empty() ? "not measured" : p.fieldNote;
            else if (ubeconv::FieldWins(*p.fast.score, *p.field->score, reason)) gain = true;
            else if (reason == ubeconv::kNoGain) reason.clear();
            if (!reason.empty()) {
                why = p.what.result.entry.output + ": " + reason;
                return false;
            }
        }
        if (!gain) why = ubeconv::kNoGain;
        return gain;
    }

    std::vector<Result> PublishOutfit(const Env& env, std::vector<Prepared> outfit) {
        std::string why;
        const bool take = TakesField(outfit, why);
        std::vector<Result> out;
        for (auto& p : outfit) {
            const bool own = take && p.field;
            auto choice = !p.fieldNote.empty() ? p.fieldNote : why;
            auto fast = p.fast.score;
            auto field = p.field ? p.field->score : std::nullopt;
            const auto ms = p.fast.ms + p.fast.msMeasure + (p.field ? p.field->ms + p.field->msMeasure : 0);
            auto r = Publish(env, std::move(p), take);
            r.ms = ms;
            r.fast = std::move(fast), r.field = std::move(field), r.usesField = own, r.choice = std::move(choice);
            out.push_back(std::move(r));
        }
        if (std::ranges::none_of(out, [](const Result& r) { return r.outcome == Outcome::PublishFailed; })) return out;
        for (auto& r : out) {
            if (r.outcome != Outcome::Converted) continue;
            std::error_code ec;
            for (const auto& f : r.files) fs::remove(env.writeMeshes / fs::path(f), ec);
            fs::remove(env.writeMeshes / fs::path(r.tri), ec);
            r.outcome = Outcome::PublishFailed;
            r.detail += "another piece of the outfit could not be written";
        }
        return out;
    }

    std::size_t RemoveLeftovers(const fs::path& folder) {
        std::vector<fs::path> temps;
        std::error_code ec;
        for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec))
            if (it->path().extension() == ".tmp") temps.push_back(it->path());
        for (const auto& t : temps) fs::remove(t, ec);
        return temps.size();
    }

    Result ConvertMesh(const Env& env, const std::string& mesh, std::span<const Logic::ManifestEntry* const> known, bool force) {
        auto d = Describe(env, mesh);
        if (d.done) return d.result;
        if (!force)
            if (auto r = StillUpToDate(env, d, known)) return *r;
        return Publish(env, Prepare(env, std::move(d), nullptr), false);
    }

    std::optional<Result> StillUpToDate(const Env& env, const Described& d, std::span<const Logic::ManifestEntry* const> known) {
        const bool outputsThere = std::ranges::all_of(d.outs.meshes, [&](const std::string& m) { return There(env, m); });
        std::vector<const Logic::ManifestEntry*> usable;
        for (const auto* e : known) usable.push_back(e && e->ok && !outputsThere ? nullptr : e);
        if (!Logic::UpToDate(usable, d.result.entry)) return std::nullopt;
        const bool ok = std::ranges::any_of(usable, [&](const auto* e) { return e && e->ok && !Logic::NeedsConversion(e, d.result.entry); });
        auto r = d.result;
        r.outcome = Outcome::UpToDate;
        r.detail += ok ? "ok" : "failed before";
        return r;
    }
}

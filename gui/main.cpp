// UBESliderPrebuild.exe: the window around `ubeconv-cli prebuild`. Started from Mod Organizer 2 it finds the instance, the
// profile and the armors by itself; one button converts. The work runs in ubeconv-cli.exe next to it, so
// a cancel or a crash there leaves the window alone and the next run goes on where this one stopped.
#include "../cli/mo2.h"
#include "Logic.h"

#include <Windows.h>
#include <CommCtrl.h>
#include <dwmapi.h>
#include <objidl.h>
#include <ShlObj.h>
#include <shellapi.h>
#include <uxtheme.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <format>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <thread>
#include <utility>

namespace Gdiplus {  // its headers expect the macros of Windows.h
    using std::max;
    using std::min;
}
#include <gdiplus.h>

namespace fs = std::filesystem;
namespace Logic = UBEComp::Logic;

namespace {
    constexpr UINT_PTR kTick = 1;
    constexpr wchar_t kOutMod[] = L"UBE Slider - Prebuilt Armour";
    enum : int { kList = 100, kAll, kNone, kForce, kReport, kPatch, kProgress, kStatus, kTitle, kIntro, kPicked };
    enum : UINT { kLoaded = WM_APP + 1, kLine, kEnded };

    std::wstring Wide(const std::string& s) {
        std::wstring out(MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), static_cast<int>(out.size()));
        return out;
    }

    std::string ReadText(const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        std::stringstream text;
        if (in) text << in.rdbuf();
        return text.str();
    }

    struct Outfit {
        std::string folder;
        int pieces = 0;
        std::set<std::string> fits;  // what the last runs chose
    };
    // What a profile offers.
    struct Offer {
        std::vector<Outfit> outfits;
        fs::path out;
        bool enabled = false;  // `out` is an enabled mod of the profile
        std::wstring error;
        int load = 0;
    };

    Offer LoadOffer(const Mo2Instance& mo2) {
        Offer offer;
        const auto roots = Mo2Roots(mo2.base, mo2.profile, mo2.data);
        std::error_code ec;
        const auto gen = fs::path("meshes") / "!UBEGen";
        offer.out = mo2.base / "mods" / kOutMod;
        for (std::size_t i = 1; i + 1 < roots.size(); ++i) {
            const bool ours = fs::is_regular_file(roots[i] / gen / "UBEComp.prebuild.manifest", ec);
            if (ours) offer.out = roots[i];
            if (ours || fs::equivalent(roots[i], offer.out, ec)) {
                offer.enabled = true;
                break;
            }
        }
        std::vector<Logic::ManifestEntry> game;
        for (const auto& r : roots) {
            if (fs::equivalent(r, offer.out, ec) || !fs::is_regular_file(r / gen / "UBEComp.manifest", ec)) continue;
            game = Logic::ParseManifest(ReadText(r / gen / "UBEComp.manifest"));
            break;
        }
        std::map<std::string, Outfit> outfits;
        const auto choices = Logic::ParseFieldList(ReadText(offer.out / gen / "UBEComp.prebuild.field"));
        for (const auto& mesh : Logic::PrebuildTasks(game, Logic::ParseManifest(ReadText(offer.out / gen / "UBEComp.prebuild.manifest"))))
            ++outfits[Logic::GroupOf(mesh)].pieces;
        for (const auto& c : choices)
            if (const auto mesh = Logic::RequestedMesh(c.output))
                if (const auto it = outfits.find(Logic::GroupOf(*mesh)); it != outfits.end()) it->second.fits.insert(c.picked);
        for (auto& [folder, o] : outfits) o.folder = folder, offer.outfits.push_back(std::move(o));
        return offer;
    }

    // Night sky and cold steel; the ember is kept for what patches.
    constexpr COLORREF kNight = RGB(0x1A, 0x24, 0x30), kWell = RGB(0x12, 0x1A, 0x24), kRaised = RGB(0x27, 0x34, 0x43), kSteel = RGB(0x4A, 0x5B, 0x6C),
                       kMist = RGB(0x9F, 0xAE, 0xBC), kSnow = RGB(0xEA, 0xEE, 0xF1), kEmber = RGB(0xE6, 0xA0, 0x44);

    HWND window;
    HFONT font, bold, title;
    HBRUSH night;
    int dpi = 96;
    std::optional<Mo2Instance> mo2;
    Offer offer;
    int loads = 0;
    HANDLE child = nullptr, job = nullptr;
    bool cancelled = false, filling = false, keepStatus = false, working = false;  // the list is being filled; the text of a run stays over a reload; no count yet
    std::chrono::steady_clock::time_point started;
    std::string output;                       // of the running child
    std::map<std::string, int> summary;       // its last lines: "converted" -> 12
    std::jthread loader, reader;

    int Px(int v) { return MulDiv(v, dpi, 96); }
    HWND Item(int id) { return GetDlgItem(window, id); }
    void Status(const std::wstring& text) { SetWindowTextW(Item(kStatus), text.c_str()); }

    std::wstring Text(HWND h) {
        std::wstring s(GetWindowTextLengthW(h), L'\0');
        GetWindowTextW(h, s.data(), static_cast<int>(s.size()) + 1);
        return s;
    }

    int Checked() {
        int n = 0;
        for (int i = 0; i < ListView_GetItemCount(Item(kList)); ++i) n += ListView_GetCheckState(Item(kList), i) != 0;
        return n;
    }

    void Enable() {
        const bool ready = !child && offer.load == loads && offer.error.empty();
        for (const int id : {kAll, kNone, kForce}) EnableWindow(Item(id), ready);
        InvalidateRect(Item(kList), nullptr, FALSE);  // locked during a run (LVN_ITEMCHANGING): a disabled one turns white
        EnableWindow(Item(kPatch), child || (ready && Checked() > 0));
        SetWindowTextW(Item(kPatch), child ? L"Cancel" : L"Patch armors");
        const auto all = ListView_GetItemCount(Item(kList));
        SetWindowTextW(Item(kPicked), all ? std::format(L"MO2 profile {}: {} of {} outfits selected", Wide(mo2->profile), Checked(), all).c_str() : L"");
        std::error_code ec;
        EnableWindow(Item(kReport), !child && fs::is_regular_file(offer.out / "prebuild.csv", ec));
    }

    void Reload() {
        const int load = ++loads;
        Status(L"Reading armors…");
        Enable();
        loader = std::jthread([load, instance = *mo2] {
            auto* found = new Offer;
            try {
                *found = LoadOffer(instance);
            } catch (const std::exception& e) {
                found->error = Wide(e.what());
            }
            found->load = load;
            if (!PostMessageW(window, kLoaded, 0, reinterpret_cast<LPARAM>(found))) delete found;
        });
    }

    std::wstring PiecesText(const Outfit& o) { return std::format(L"{} {}", o.pieces, o.pieces == 1 ? L"piece" : L"pieces"); }

    const wchar_t* FitText(const Outfit& o) {
        if (o.fits.contains("field")) return L"Patched, skin fit";
        if (o.fits.contains("fast")) return L"Patched, standard fit";
        if (o.fits.contains("none")) return L"Nothing to patch";
        return L"Not patched yet";
    }

    void ShowOffer(Offer found) {
        // Keep what is unticked over a reload after a run.
        std::set<std::string> off;
        for (int i = 0; i < ListView_GetItemCount(Item(kList)); ++i)
            if (!ListView_GetCheckState(Item(kList), i)) off.insert(offer.outfits[i].folder);
        offer = std::move(found);
        const HWND list = Item(kList);
        filling = true;
        SendMessageW(list, WM_SETREDRAW, FALSE, 0);
        ListView_DeleteAllItems(list);
        for (int i = 0; i < static_cast<int>(offer.outfits.size()); ++i) {
            const auto& o = offer.outfits[i];
            auto row = std::format(L"{}, {}, {}", o.folder.empty() ? L"meshes" : Wide(o.folder), PiecesText(o), FitText(o));  // for screen readers, see DrawRow
            LVITEMW item{LVIF_TEXT, i};
            item.pszText = row.data();
            ListView_InsertItem(list, &item);
            ListView_SetCheckState(list, i, !off.contains(o.folder));
        }
        SendMessageW(list, WM_SETREDRAW, TRUE, 0);
        InvalidateRect(list, nullptr, TRUE);
        filling = false;
        Enable();
    }

    void ShowReady() {
        if (!offer.error.empty()) return Status(offer.error);
        if (offer.outfits.empty())
            return Status(L"No armors known yet. Start the game, put the armors on once, and they show up here.");
        int fresh = 0;
        const auto outfits = offer.outfits.size();
        for (const auto& o : offer.outfits) fresh += o.fits.empty();
        Status(std::vformat(L"{} of {} outfits are not patched yet. Finished ones are skipped.",
                            std::make_wformat_args(fresh, outfits)));
    }

    // The glow wanders while there is no count yet.
    void Working(bool on) {
        working = on;
        if (on) SetTimer(window, kTick, 40, nullptr);
        else KillTimer(window, kTick);
        InvalidateRect(Item(kProgress), nullptr, FALSE);
    }

    void Start() {
        wchar_t self[MAX_PATH]{};
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        const auto cli = fs::path(self).parent_path() / "ubeconv-cli.exe";
        std::vector<std::wstring> args{cli.wstring(), L"prebuild", L"--mo2", mo2->base.wstring(), L"--profile", Wide(mo2->profile),
                                       L"--data", mo2->data.wstring(), L"--out", offer.out.wstring()};
        if (Checked() < static_cast<int>(offer.outfits.size()))
            for (int i = 0; i < static_cast<int>(offer.outfits.size()); ++i)
                if (ListView_GetCheckState(Item(kList), i)) args.insert(args.end(), {L"--group", Wide(offer.outfits[i].folder)});
        if (SendMessageW(Item(kForce), BM_GETCHECK, 0, 0) == BST_CHECKED) args.push_back(L"--force");
        SECURITY_ATTRIBUTES inherit{sizeof(inherit), nullptr, TRUE};
        HANDLE read = nullptr, write = nullptr;
        CreatePipe(&read, &write, &inherit, 0);
        SetHandleInformation(read, HANDLE_FLAG_INHERIT, 0);
        STARTUPINFOW start{sizeof(start)};
        start.dwFlags = STARTF_USESTDHANDLES;
        start.hStdOutput = start.hStdError = write;
        PROCESS_INFORMATION process{};
        auto line = CommandLine(args);
        const bool ok = line.size() < 32767 && CreateProcessW(cli.c_str(), line.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED,
                                                              nullptr, nullptr, &start, &process);
        CloseHandle(write);
        if (!ok) {
            CloseHandle(read);
            return Status(line.size() < 32767 ? std::wstring(L"Cannot start ubeconv-cli.exe. It must lie next to this program.")
                                              : L"Too many single outfits picked. Take all or fewer.");
        }
        AssignProcessToJobObject(job, process.hProcess);  // ends with this window
        ResumeThread(process.hThread);
        CloseHandle(process.hThread);
        child = process.hProcess;
        cancelled = false;
        output.clear(), summary.clear();
        started = std::chrono::steady_clock::now();
        SendMessageW(Item(kProgress), PBM_SETPOS, 0, 0);
        Working(true);
        Status(L"Reading bodies and slider sets…");
        Enable();
        reader = std::jthread([read] {
            std::string rest;
            char buffer[4096];
            for (DWORD n = 0; ReadFile(read, buffer, sizeof(buffer), &n, nullptr) && n > 0;) {
                rest.append(buffer, n);
                for (std::size_t end; (end = rest.find('\n')) != std::string::npos; rest.erase(0, end + 1))
                    PostMessageW(window, kLine, 0, reinterpret_cast<LPARAM>(new std::string(rest.substr(0, end))));
            }
            CloseHandle(read);
            PostMessageW(window, kEnded, 0, 0);
        });
    }

    void Line(std::string line) {
        while (!line.empty() && line.back() == '\r') line.pop_back();
        output += line + '\n';
        if (output.size() > 20000) output.erase(0, 10000);
        int done = 0, all = 0, at = 0, n = 0;
        char what[64]{};
        if (std::sscanf(line.c_str(), "[%d/%d] %n", &done, &all, &at) == 2 && at > 0) {
            Working(false);
            // The list now knows what is left: after a cancel the next press goes on instead of starting over.
            SendMessageW(Item(kForce), BM_SETCHECK, BST_UNCHECKED, 0);
            SendMessageW(Item(kProgress), PBM_SETRANGE32, 0, all);
            SendMessageW(Item(kProgress), PBM_SETPOS, done, 0);
            const auto spent = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            const int left = done > 0 ? static_cast<int>(spent / done * (all - done) / 60 + 1) : 0;
            const auto outfit = Wide(line.substr(at));
            Status(std::vformat(L"{} of {} armors patched, about {} min left. Last: {}",
                                std::make_wformat_args(done, all, left, outfit)));
        } else if (std::sscanf(line.c_str(), "  %60[a-zA-Z ] %d", what, &n) == 2 && line.find('\\') == std::string::npos) {
            std::string key = what;  // a line of the summary: words, spaces, a number
            while (!key.empty() && key.back() == ' ') key.pop_back();
            summary[key] = n;
        }
    }

    void Ended() {
        WaitForSingleObject(child, INFINITE);
        DWORD code = 1;
        GetExitCodeProcess(child, &code);
        CloseHandle(child);
        child = nullptr;
        Working(false);
        SendMessageW(Item(kProgress), PBM_SETPOS, 0, 0);
        const bool firstTime = !offer.enabled;
        const auto count = [](const char* key) { return summary.contains(key) ? summary.at(key) : 0; };
        std::wstring text;
        if (cancelled) {
            text = L"Cancelled. Finished outfits stay patched.";
        } else if (code == 2 && output.find("Skyrim is running") != std::string::npos) {
            text = L"Skyrim is running. Quit the game, then patch again.";
        } else if (code == 3) {
            text = L"Stopped because Skyrim was started. Finished outfits stay patched.";
        } else if (code != 0) {
            text = L"Patching failed: ";
            const auto at = output.find("error: ");
            text += at == std::string::npos ? std::to_wstring(code) : Wide(output.substr(at + 7, output.find('\n', at) - at - 7));
        } else {
            const int converted = count("converted"), field = count("fit field"), skipped = count("up to date"), failed = count("failed") + count("publishing failed");
            text = std::vformat(L"Done. Patched now: {}, already patched: {}, failed: {}. Armors with the skin fit: {}.",
                                std::make_wformat_args(converted, skipped, failed, field));
            if (firstTime && converted > 0)
                text += std::wstring(L"\nNow press F5 in MO2 and enable the mod “") +
                        offer.out.filename().wstring() + L"”.";
        }
        Reload();
        Status(text);
        keepStatus = true;
    }

    HWND Add(const wchar_t* type, const wchar_t* text, DWORD style, int id, DWORD ex = 0) {
        const HWND h = CreateWindowExW(ex, type, text, WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                       GetModuleHandleW(nullptr), nullptr);
        SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
        return h;
    }

    

    using Gdiplus::REAL;
    Gdiplus::Color Paint(COLORREF c, int alpha = 255) {
        return {static_cast<BYTE>(alpha), GetRValue(c), GetGValue(c), GetBValue(c)};
    }

    void Write(HDC dc, const std::wstring& text, RECT r, COLORREF color, UINT how, HFONT with = nullptr) {
        const auto old = SelectObject(dc, with ? with : font);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        DrawTextW(dc, text.c_str(), static_cast<int>(text.size()), &r, how | DT_NOPREFIX);
        SelectObject(dc, old);
    }

    void Box(HDC dc, const RECT& r, COLORREF fill, COLORREF line) {
        const auto pen = CreatePen(PS_SOLID, 1, line);
        const auto brush = CreateSolidBrush(fill);
        const auto oldPen = SelectObject(dc, pen), oldBrush = SelectObject(dc, brush);
        Rectangle(dc, r.left, r.top, r.right, r.bottom);
        SelectObject(dc, oldPen), SelectObject(dc, oldBrush);
        DeleteObject(pen), DeleteObject(brush);
    }

    void Tick(HDC dc, int x, int y, bool on, bool enabled) {
        const int s = Px(16);
        const COLORREF color = enabled ? kMist : kSteel;
        Box(dc, {x, y, x + s, y + s}, on ? color : kWell, color);
        if (!on) return;
        Gdiplus::Graphics g(dc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        Gdiplus::Pen pen(Paint(kWell), static_cast<REAL>(s) / 8);
        const Gdiplus::PointF at[]{{x + s * 0.24f, y + s * 0.52f}, {x + s * 0.43f, y + s * 0.71f}, {x + s * 0.77f, y + s * 0.30f}};
        g.DrawLines(&pen, at, 3);
    }

    LRESULT DrawButton(const NMCUSTOMDRAW& d) {
        if (d.dwDrawStage != CDDS_PREPAINT) return CDRF_DODEFAULT;
        const int id = static_cast<int>(d.hdr.idFrom);
        const bool off = !IsWindowEnabled(d.hdr.hwndFrom), hot = d.uItemState & CDIS_HOT, down = d.uItemState & CDIS_SELECTED;
        const bool focus = GetFocus() == d.hdr.hwndFrom && !(SendMessageW(d.hdr.hwndFrom, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS);
        RECT r = d.rc;
        FillRect(d.hdc, &r, night);
        const auto text = Text(d.hdr.hwndFrom);
        if (id == kForce) {
            Tick(d.hdc, r.left, r.top + Px(2), SendMessageW(d.hdr.hwndFrom, BM_GETCHECK, 0, 0) == BST_CHECKED, !off);
            r.left += Px(26);
            Write(d.hdc, text, r, off ? kSteel : hot ? kSnow : kMist, DT_WORDBREAK);
            if (focus) DrawFocusRect(d.hdc, &r);
            return CDRF_SKIPDEFAULT;
        }
        const bool ember = id == kPatch && !child && !off;
        const COLORREF fill = ember ? (down ? RGB(0xC9, 0x84, 0x2E) : hot ? RGB(0xF4, 0xB8, 0x66) : kEmber) : down ? kWell : hot && !off ? kRaised : kNight;
        Box(d.hdc, r, fill, ember ? fill : focus ? kSnow : off ? kRaised : kSteel);
        if (focus && ember) {
            InflateRect(&r, -Px(3), -Px(3));
            Box(d.hdc, r, fill, kWell);
        }
        Write(d.hdc, text, d.rc, off ? kSteel : ember ? kWell : kSnow, DT_CENTER | DT_VCENTER | DT_SINGLELINE, id == kPatch ? bold : font);
        return CDRF_SKIPDEFAULT;
    }

    LRESULT DrawRow(const NMLVCUSTOMDRAW& d) {
        if (d.nmcd.dwDrawStage == CDDS_PREPAINT) return CDRF_NOTIFYITEMDRAW;
        if (d.nmcd.dwDrawStage != CDDS_ITEMPREPAINT) return CDRF_DODEFAULT;
        const HWND list = d.nmcd.hdr.hwndFrom;
        const int i = static_cast<int>(d.nmcd.dwItemSpec);
        if (i >= static_cast<int>(offer.outfits.size())) return CDRF_DODEFAULT;
        const auto& o = offer.outfits[i];
        const bool off = child, on = ListView_GetCheckState(list, i);
        RECT r;
        ListView_GetItemRect(list, i, &r, LVIR_BOUNDS);
        const bool focus = GetFocus() == list && ListView_GetItemState(list, i, LVIS_FOCUSED);
        const HDC dc = d.nmcd.hdc;
        SetDCBrushColor(dc, focus ? kRaised : kWell);
        FillRect(dc, &r, static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
        Tick(dc, r.left + Px(10), (r.top + r.bottom - Px(16)) / 2, on, !off);
        constexpr UINT how = DT_VCENTER | DT_SINGLELINE;
        RECT fit = r, pieces = r, name = r;
        fit.left = r.right - Px(160), pieces.right = fit.left - Px(18), pieces.left = pieces.right - Px(74);
        name.left += Px(36), name.right = pieces.left - Px(8);
        const auto patched = o.fits.contains("field") || o.fits.contains("fast");
        Write(dc, FitText(o), fit, off ? kSteel : patched ? kSnow : kMist, how);
        Write(dc, PiecesText(o), pieces, off ? kSteel : kMist, how | DT_RIGHT);
        // "armor\" and "clothes\" step back behind the name.
        const auto folder = o.folder.empty() ? std::wstring(L"meshes") : Wide(o.folder);
        const auto cut = folder.find(L'\\') == std::wstring::npos ? 0 : folder.find(L'\\') + 1;
        RECT size{};
        const auto old = SelectObject(dc, font);
        DrawTextW(dc, folder.c_str(), static_cast<int>(cut), &size, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, old);
        if (cut) Write(dc, folder.substr(0, cut), name, off ? kSteel : RGB(0x7C, 0x8D, 0x9D), how);
        name.left += size.right;
        Write(dc, folder.substr(cut), name, off ? kSteel : on ? kSnow : kMist, how | DT_PATH_ELLIPSIS);
        return CDRF_SKIPDEFAULT;
    }

    // A blade in the forge: it heats up from the hilt to the tip.
    void DrawBlade(HWND h, HDC target) {
        RECT r;
        GetClientRect(h, &r);
        const int w = r.right, t = r.bottom;
        const HDC dc = CreateCompatibleDC(target);
        const auto bitmap = CreateCompatibleBitmap(target, w, t);
        const auto old = SelectObject(dc, bitmap);
        FillRect(dc, &r, night);
        {
            using namespace Gdiplus;
            Graphics g(dc);
            g.SetSmoothingMode(SmoothingModeAntiAlias);
            const REAL mid = t / 2.0f, half = t / 2.0f - 1, tip = t * 2.4f;
            const PointF edge[]{{0, mid - half}, {w - tip, mid - half}, {w - 1.0f, mid}, {w - tip, mid + half}, {0, mid + half}};
            GraphicsPath blade;
            blade.AddPolygon(edge, 5);
            const RectF upper(0, 0, static_cast<REAL>(w), mid + 1), lower(0, mid, static_cast<REAL>(w), mid + 1);
            SolidBrush light(Paint(RGB(0x4D, 0x5F, 0x70))), dark(Paint(RGB(0x35, 0x44, 0x53)));
            g.SetClip(&blade);
            g.FillRectangle(&light, upper);
            g.FillRectangle(&dark, lower);
            const int all = static_cast<int>(SendMessageW(h, PBM_GETRANGE, FALSE, 0)), done = static_cast<int>(SendMessageW(h, PBM_GETPOS, 0, 0));
            const REAL glow = static_cast<REAL>(Px(70));
            if (working) {
                BOOL moves = TRUE;
                SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &moves, 0);
                const REAL x = moves ? static_cast<REAL>(GetTickCount64() % 2600) / 2600 * (w + 2 * glow) - glow : w / 2.0f;
                LinearGradientBrush heat(PointF(x - glow, 0), PointF(x + glow, 0), Paint(kEmber, 0), Paint(kEmber, 0));
                const Color colors[]{Paint(kEmber, 0), Paint(kEmber, 200), Paint(kEmber, 0)};
                const REAL at[]{0, 0.5f, 1};
                heat.SetInterpolationColors(colors, at, 3);
                g.FillRectangle(&heat, RectF(x - glow + 1, 0, 2 * glow - 2, static_cast<REAL>(t)));
            } else if (all > 0 && done > 0) {
                const REAL x = static_cast<REAL>(w) * done / all;
                LinearGradientBrush heat(PointF(-1, 0), PointF(x + 1, 0), Paint(0), Paint(0));
                const Color colors[]{Paint(RGB(0x7A, 0x2A, 0x16)), Paint(RGB(0xCF, 0x5A, 0x1E)), Paint(kEmber), Paint(RGB(0xFF, 0xE9, 0xB8))};
                const REAL at[]{0, 0.55f, 0.88f, 1};
                heat.SetInterpolationColors(colors, at, 4);
                g.FillRectangle(&heat, RectF(0, 0, x, static_cast<REAL>(t)));
                LinearGradientBrush fade(PointF(x - 1, 0), PointF(x + glow, 0), Paint(kEmber, 170), Paint(kEmber, 0));
                g.FillRectangle(&fade, RectF(x, 0, glow - 1, static_cast<REAL>(t)));
                SolidBrush shade(Color(46, 0, 0, 0));
                g.FillRectangle(&shade, lower);
            }
        }
        BitBlt(target, 0, 0, w, t, dc, 0, 0, SRCCOPY);
        SelectObject(dc, old);
        DeleteObject(bitmap), DeleteDC(dc);
    }

    LRESULT CALLBACK BladeProc(HWND h, UINT message, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR) {
        if (message == WM_ERASEBKGND) return 1;
        if (message == WM_PAINT) {
            PAINTSTRUCT p;
            DrawBlade(h, BeginPaint(h, &p));
            EndPaint(h, &p);
            return 0;
        }
        const auto result = DefSubclassProc(h, message, wp, lp);
        if (message == PBM_SETPOS || message == PBM_SETRANGE32) InvalidateRect(h, nullptr, FALSE);
        return result;
    }

    void Fonts() {
        for (const auto f : {font, bold, title})
            if (f) DeleteObject(f);
        const auto make = [](int size, int weight, const wchar_t* face) {
            return CreateFontW(-Px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, face);
        };
        font = make(15, FW_NORMAL, L"Bahnschrift");
        bold = make(17, FW_SEMIBOLD, L"Bahnschrift SemiBold");
        title = make(32, FW_LIGHT, L"Bahnschrift Light");
        for (HWND h = GetWindow(window, GW_CHILD); h; h = GetWindow(h, GW_HWNDNEXT)) {
            const int id = GetDlgCtrlID(h);
            SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(id == kTitle ? title : font), TRUE);
        }
        // An empty image is what gives the rows their height.
        const auto rows = ImageList_Create(1, Px(28), ILC_COLOR, 1, 0);
        if (const auto old = ListView_SetImageList(Item(kList), rows, LVSIL_SMALL)) ImageList_Destroy(old);
    }

    void Create() {
        Add(L"STATIC", L"Armor patcher", SS_NOPREFIX, kTitle);
        Add(L"STATIC", L"Builds your armors for the UBE body with zeroed sliders, ready for OBody.", SS_NOPREFIX, kIntro);
        Add(L"BUTTON", L"Patch finished outfits again, for example after building a new body", BS_AUTOCHECKBOX | WS_TABSTOP, kForce);
        Add(L"STATIC", L"", SS_NOPREFIX | SS_ENDELLIPSIS, kPicked);
        Add(L"BUTTON", L"Select all", WS_TABSTOP, kAll);
        Add(L"BUTTON", L"Select none", WS_TABSTOP, kNone);
        const HWND list = Add(WC_LISTVIEWW, L"Outfits", LVS_REPORT | LVS_SINGLESEL | LVS_NOCOLUMNHEADER | WS_TABSTOP, kList);
        ListView_SetExtendedListViewStyle(list, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER);
        ListView_SetBkColor(list, kWell);
        LVCOLUMNW column{};
        ListView_InsertColumn(list, 0, &column);
        Add(PROGRESS_CLASSW, L"Progress", 0, kProgress);
        Add(L"STATIC", L"", SS_NOPREFIX, kStatus);
        Add(L"BUTTON", L"Open report", WS_TABSTOP, kReport);
        Add(L"BUTTON", L"Patch armors", WS_TABSTOP, kPatch);
        Fonts();
        SetWindowSubclass(Item(kProgress), BladeProc, 0, 0);
        SetWindowTheme(list, L"DarkMode_Explorer", nullptr);
        wchar_t self[MAX_PATH]{};
        GetModuleFileNameW(nullptr, self, MAX_PATH);
        PWSTR local = nullptr;
        SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &local);
        const fs::path localAppData = local ? local : L"";
        CoTaskMemFree(local);
        int argc = 0;
        auto** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        mo2 = FindMo2(argc > 1 ? fs::path(argv[1]) : fs::path(self).parent_path(), localAppData);  // an argument: any folder of the instance
        LocalFree(argv);
        if (!mo2) {
            offer.error = L"-";
            Enable();
            return Status(L"No MO2 instance with a selected profile found. Keep this program in the “tools” folder of the UBE Slider mod and start it from MO2.");
        }
        Reload();
    }

    RECT frame;  // around the list

    void Layout() {
        RECT r;
        GetClientRect(window, &r);
        const int m = Px(28), w = r.right - 2 * m;
        const auto put = [](int id, int x, int y, int cx, int cy) { SetWindowPos(Item(id), nullptr, x, y, cx, cy, SWP_NOZORDER); };
        put(kTitle, m, Px(18), w, Px(42));
        put(kIntro, m, Px(62), w, Px(22));
        const int top = Px(106), foot = r.bottom - Px(158);
        put(kPicked, m, top + Px(7), w - Px(230), Px(20));
        put(kAll, r.right - m - Px(212), top + Px(1), Px(100), Px(30)), put(kNone, r.right - m - Px(104), top + Px(1), Px(104), Px(30));
        frame = {m, top + Px(46), r.right - m, foot};
        put(kList, frame.left + 1, frame.top + 1, w - 2, frame.bottom - frame.top - 2);
        put(kForce, m + Px(10), foot + Px(14), Px(560), Px(22));
        const int bar = GetSystemMetricsForDpi(SM_CXVSCROLL, dpi);
        ListView_SetColumnWidth(Item(kList), 0, w - bar - 2);

        put(kProgress, m, foot + Px(56), w, Px(16));
        const int row = r.bottom - Px(62);
        put(kPatch, r.right - m - Px(170), row, Px(170), Px(38));
        put(kReport, r.right - m - Px(296), row, Px(114), Px(38));
        put(kStatus, m, row - Px(1), w - Px(320), Px(40));
        InvalidateRect(window, nullptr, TRUE);
    }

    bool Stop() {
        if (MessageBoxW(window, L"Patching is not finished. Cancel it? Finished outfits stay patched.",
                        L"Armor patcher", MB_YESNO | MB_ICONQUESTION) != IDYES)
            return false;
        cancelled = true;
        if (child) TerminateProcess(child, 1);
        return true;
    }

    LRESULT CALLBACK Proc(HWND h, UINT message, WPARAM wp, LPARAM lp) {
        switch (message) {
        case WM_CREATE:
            window = h;
            dpi = static_cast<int>(GetDpiForWindow(h));
            Create();
            return 0;
        case WM_SIZE:
            Layout();
            return 0;
        case WM_DPICHANGED: {
            dpi = HIWORD(wp);
            Fonts();
            const auto* r = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(h, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER);
            return 0;
        }
        case WM_GETMINMAXINFO:
            reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize = {Px(840), Px(560)};
            return 0;
        case WM_CTLCOLORSTATIC: {
            const int id = GetDlgCtrlID(reinterpret_cast<HWND>(lp));
            SetBkMode(reinterpret_cast<HDC>(wp), TRANSPARENT);
            SetTextColor(reinterpret_cast<HDC>(wp), id == kIntro || id == kPicked ? kMist : kSnow);
            return reinterpret_cast<LRESULT>(night);
        }
        case WM_CTLCOLORBTN:
            return reinterpret_cast<LRESULT>(night);
        case WM_PAINT: {
            PAINTSTRUCT p;
            Box(BeginPaint(h, &p), frame, kWell, kSteel);
            EndPaint(h, &p);
            return 0;
        }
        case WM_TIMER:
            InvalidateRect(Item(kProgress), nullptr, FALSE);
            return 0;
        case WM_COMMAND:
            if (HIWORD(wp) != BN_CLICKED) break;
            else if (LOWORD(wp) == kAll || LOWORD(wp) == kNone) {
                filling = true;
                ListView_SetCheckState(Item(kList), -1, LOWORD(wp) == kAll);
                filling = false;
                Enable();
            }
            else if (LOWORD(wp) == kReport) ShellExecuteW(h, L"open", (offer.out / "prebuild.csv").c_str(), nullptr, nullptr, SW_SHOWNORMAL);
            else if (LOWORD(wp) == kPatch) child ? void(Stop()) : Start();
            return 0;
        case WM_NOTIFY: {
            const auto& n = *reinterpret_cast<const NMHDR*>(lp);
            if (n.code == NM_CUSTOMDRAW) {
                if (n.idFrom == kList) return DrawRow(*reinterpret_cast<const NMLVCUSTOMDRAW*>(lp));
                return DrawButton(*reinterpret_cast<const NMCUSTOMDRAW*>(lp));
            }
            if (n.idFrom != kList) break;
            if (n.code == LVN_ITEMCHANGING) {
                const auto& to = *reinterpret_cast<const NMLISTVIEW*>(lp);
                return child && (to.uChanged & LVIF_STATE) && ((to.uNewState ^ to.uOldState) & LVIS_STATEIMAGEMASK);
            }
            if (n.code == LVN_ITEMCHANGED && (reinterpret_cast<const NMLISTVIEW*>(lp)->uChanged & LVIF_STATE) && !filling) Enable();
            if (n.code == NM_CLICK) {  // the whole row ticks, not only its box
                LVHITTESTINFO at{reinterpret_cast<const NMITEMACTIVATE*>(lp)->ptAction};
                if (ListView_HitTest(n.hwndFrom, &at) >= 0 && !(at.flags & LVHT_ONITEMSTATEICON & ~LVHT_ONITEM))
                    ListView_SetCheckState(n.hwndFrom, at.iItem, !ListView_GetCheckState(n.hwndFrom, at.iItem));
            }
            return 0;
        }
        case kLoaded: {
            const std::unique_ptr<Offer> found(reinterpret_cast<Offer*>(lp));
            if (found->load != loads) return 0;
            ShowOffer(std::move(*found));
            if (!std::exchange(keepStatus, false)) ShowReady();
            return 0;
        }
        case kLine:
            Line(*std::unique_ptr<std::string>(reinterpret_cast<std::string*>(lp)));
            return 0;
        case kEnded:
            Ended();
            return 0;
        case WM_CLOSE:
            if (child && !Stop()) return 0;
            DestroyWindow(h);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
        default: break;
        }
        return DefWindowProcW(h, message, wp, lp);
    }
}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_LISTVIEW_CLASSES | ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);
    job = CreateJobObjectW(nullptr, nullptr);
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
    limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
    ULONG_PTR gdiplus = 0;
    const Gdiplus::GdiplusStartupInput input;
    Gdiplus::GdiplusStartup(&gdiplus, &input, nullptr);
    night = CreateSolidBrush(kNight);
    WNDCLASSW type{};
    type.lpfnWndProc = Proc;
    type.hInstance = instance;
    type.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    type.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    type.hbrBackground = night;
    type.lpszClassName = L"UBESliderPrebuild";
    RegisterClassW(&type);
    const auto screen = static_cast<int>(GetDpiForSystem());
    const HWND h = CreateWindowExW(0, type.lpszClassName, L"UBE Slider - Armor patcher", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                   MulDiv(900, screen, 96), MulDiv(720, screen, 96), nullptr, nullptr, instance, nullptr);
    if (!h) return 1;
    const BOOL dark = TRUE;
    DwmSetWindowAttribute(h, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));
    DwmSetWindowAttribute(h, DWMWA_CAPTION_COLOR, &kNight, sizeof(kNight));  // Windows 11, ignored before
    ShowWindow(h, show);
    for (MSG m; GetMessageW(&m, nullptr, 0, 0) > 0;)
        if (!IsDialogMessageW(h, &m)) TranslateMessage(&m), DispatchMessageW(&m);
    if (loader.joinable()) loader.join();
    if (child) TerminateProcess(child, 1);
    if (reader.joinable()) reader.join();
    return 0;
}

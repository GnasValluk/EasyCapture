#include "common.h"
#include "l10n.h"
#include "recorder.h"
#include "scene.h"
#include "winlist.h"

#include <dwmapi.h>
#include <gdiplus.h>
#include <mfapi.h>
#include <objidl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <memory>
#include <unordered_map>

using namespace Gdiplus;
using namespace ec;

namespace {

const wchar_t* kClassName = L"EasyCaptureMainWindow";
const wchar_t* kHudClassName = L"EasyCaptureHudWindow";
const wchar_t* kWindowTitle = L"EasyCapture";
const wchar_t* kVersion = L"1.3.0";

constexpr int kHotkeyToggle = 1;
constexpr int kHotkeyPause = 2;
constexpr UINT_PTR kTimerRecording = 1;
constexpr UINT_PTR kTimerRefresh = 2;
constexpr UINT_PTR kTimerBlink = 3;
constexpr UINT_PTR kTimerAnim = 4;
constexpr UINT WM_EC_START_DONE = WM_APP + 13;
constexpr UINT WM_EC_STOP_DONE = WM_APP + 14;
constexpr UINT WM_EC_PREVIEW_FRAME = WM_APP + 15;
constexpr UINT WM_EC_TRAY = WM_APP + 16;
constexpr UINT WM_EC_PREVIEW_STATE = WM_APP + 17;

constexpr UINT kTrayId = 1;
constexpr UINT kTrayShow = 1001;
constexpr UINT kTrayRecord = 1002;
constexpr UINT kTrayPause = 1003;
constexpr UINT kTrayFolder = 1004;
constexpr UINT kTraySettings = 1005;
constexpr UINT kTrayExit = 1006;

// Layout metrics in logical pixels (@96 dpi); scaled through App::S().
constexpr int kLogicalWidth = 640;
constexpr int kLogicalHeight = 760;
constexpr int kMinClientWidth = 560;
constexpr int kMinClientHeight = 680;

constexpr int kMargin = 22;
constexpr int kRowHeight = 48;
constexpr int kControlHeight = 32;
constexpr int kButtonHeight = 42;
constexpr int kRadiusCard = 8;
constexpr int kRadiusControl = 5;
constexpr int kRadiusButton = 5;

// Recording HUD: a small floating control bar, excluded from capture.
constexpr int kHudWidth = 300;
constexpr int kHudHeight = 52;
constexpr int kHudShadow = 12;

// Segmented control animation slots.
enum SegSlot {
    SegSource = 0,
    SegAudio = 1,
    SegTheme = 2,
    SegLang = 3,
    SegFps = 4,
    SegQuality = 5,
    SegSettingsAudio = 6,
    SegSwitchMinimize = 7,
    SegSwitchTray = 8,
    SegSceneKey = 9,
    SegSceneAudio = 10,
    SegCount = 11,
};

// Segoe Fluent Icons / Segoe MDL2 Assets glyphs.
constexpr wchar_t kGlyphRefresh[] = L"\uE72C";
constexpr wchar_t kGlyphFolder[] = L"\uE8B7";
constexpr wchar_t kGlyphMonitor[] = L"\uE7F4";
constexpr wchar_t kGlyphPlay[] = L"\uE768";
constexpr wchar_t kGlyphPause[] = L"\uE769";
constexpr wchar_t kGlyphStop[] = L"\uE71A";
constexpr wchar_t kGlyphCheck[] = L"\uE73E";
constexpr wchar_t kGlyphDocument[] = L"\uE8A5";
constexpr wchar_t kGlyphAdd[] = L"\uE710";
constexpr wchar_t kGlyphDelete[] = L"\uE74D";
constexpr wchar_t kGlyphLayers[] = L"\uE81E";
constexpr wchar_t kGlyphEdit[] = L"\uE70F";
constexpr wchar_t kGlyphWindow[] = L"\uE737";
constexpr wchar_t kGlyphVolume[] = L"\uE767";
constexpr wchar_t kGlyphMute[] = L"\uE74F";

#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_TEXT_COLOR
#define DWMWA_TEXT_COLOR 36
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif
#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

std::wstring FormatDuration(UINT64 ms) {
    UINT64 total = ms / 1000;
    UINT64 h = total / 3600;
    UINT64 m = (total % 3600) / 60;
    UINT64 s = total % 60;
    if (h > 0)
        return FormatString(L"%llu:%02llu:%02llu", (unsigned long long)h,
                            (unsigned long long)m, (unsigned long long)s);
    return FormatString(L"%02llu:%02llu", (unsigned long long)m, (unsigned long long)s);
}

std::wstring FileNameOf(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return pos == std::wstring::npos ? path : path.substr(pos + 1);
}

struct Theme {
    bool dark = false;
    Color windowBg;
    Color cardBg;
    Color cardStroke;
    Color divider;
    Color hover;
    Color pressed;
    Color textPrimary;
    Color textSecondary;
    Color textTertiary;
    Color textDisabled;
    Color accent;
    Color accentHover;
    Color accentPressed;
    Color onAccent;
    Color accentSubtle;
    Color accentBorder;
    Color controlBg;
    Color controlBgHover;
    Color controlStroke;
    Color controlStrokeHover;
    Color segmentBg;
    Color segmentSelected;
    Color segmentSelectedStroke;
    Color focus;
    Color danger;
    Color dangerHover;
    Color success;
    Color warning;
};

Color Rgb(BYTE r, BYTE g, BYTE b) { return Color(255, r, g, b); }

Color WithAlpha(const Color& c, BYTE a) {
    return Color(a, c.GetR(), c.GetG(), c.GetB());
}

Color Mix(const Color& a, const Color& b, float t) {
    auto mix = [t](BYTE x, BYTE y) {
        return (BYTE)std::lround((float)x + ((float)y - (float)x) * t);
    };
    return Color(255, mix(a.GetR(), b.GetR()), mix(a.GetG(), b.GetG()),
                 mix(a.GetB(), b.GetB()));
}

Color LerpColor(const Color& a, const Color& b, float t) {
    auto mix = [t](BYTE x, BYTE y) {
        return (BYTE)std::lround((float)x + ((float)y - (float)x) * t);
    };
    return Color(mix(a.GetA(), b.GetA()), mix(a.GetR(), b.GetR()), mix(a.GetG(), b.GetG()),
                 mix(a.GetB(), b.GetB()));
}

float EaseOutCubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv;
}

// Smoothly interpolates a whole palette so theme changes do not flash.
Theme LerpTheme(const Theme& a, const Theme& b, float t) {
    Theme r = a;
    r.dark = t > 0.5f ? b.dark : a.dark;
    r.windowBg = LerpColor(a.windowBg, b.windowBg, t);
    r.cardBg = LerpColor(a.cardBg, b.cardBg, t);
    r.cardStroke = LerpColor(a.cardStroke, b.cardStroke, t);
    r.divider = LerpColor(a.divider, b.divider, t);
    r.hover = LerpColor(a.hover, b.hover, t);
    r.pressed = LerpColor(a.pressed, b.pressed, t);
    r.textPrimary = LerpColor(a.textPrimary, b.textPrimary, t);
    r.textSecondary = LerpColor(a.textSecondary, b.textSecondary, t);
    r.textTertiary = LerpColor(a.textTertiary, b.textTertiary, t);
    r.textDisabled = LerpColor(a.textDisabled, b.textDisabled, t);
    r.accent = LerpColor(a.accent, b.accent, t);
    r.accentHover = LerpColor(a.accentHover, b.accentHover, t);
    r.accentPressed = LerpColor(a.accentPressed, b.accentPressed, t);
    r.onAccent = LerpColor(a.onAccent, b.onAccent, t);
    r.accentSubtle = LerpColor(a.accentSubtle, b.accentSubtle, t);
    r.accentBorder = LerpColor(a.accentBorder, b.accentBorder, t);
    r.controlBg = LerpColor(a.controlBg, b.controlBg, t);
    r.controlBgHover = LerpColor(a.controlBgHover, b.controlBgHover, t);
    r.controlStroke = LerpColor(a.controlStroke, b.controlStroke, t);
    r.controlStrokeHover = LerpColor(a.controlStrokeHover, b.controlStrokeHover, t);
    r.segmentBg = LerpColor(a.segmentBg, b.segmentBg, t);
    r.segmentSelected = LerpColor(a.segmentSelected, b.segmentSelected, t);
    r.segmentSelectedStroke = LerpColor(a.segmentSelectedStroke, b.segmentSelectedStroke, t);
    r.focus = LerpColor(a.focus, b.focus, t);
    r.danger = LerpColor(a.danger, b.danger, t);
    r.dangerHover = LerpColor(a.dangerHover, b.dangerHover, t);
    r.success = LerpColor(a.success, b.success, t);
    r.warning = LerpColor(a.warning, b.warning, t);
    return r;
}

float Luminance(const Color& c) {
    return (0.2126f * c.GetR() + 0.7152f * c.GetG() + 0.0722f * c.GetB()) / 255.0f;
}

DWORD ReadDword(const wchar_t* subKey, const wchar_t* name, DWORD fallback) {
    DWORD value = 0;
    DWORD size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, subKey, name, RRF_RT_REG_DWORD, nullptr, &value,
                     &size) != ERROR_SUCCESS)
        return fallback;
    return value;
}

bool SystemUsesDarkTheme() {
    DWORD light = ReadDword(L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                            L"AppsUseLightTheme", 1);
    return light == 0;
}

Color BrandAccent(bool dark) {
    // Tied to the icon gradient so the window and the logo look like one app.
    return dark ? Rgb(167, 139, 250) : Rgb(124, 58, 237);
}

Theme MakeTheme(bool dark, Color accent) {
    Theme t;
    t.dark = dark;
    if (dark) {
        if (Luminance(accent) < 0.42f) accent = Mix(accent, Rgb(255, 255, 255), 0.45f);
    } else {
        if (Luminance(accent) > 0.70f) accent = Mix(accent, Rgb(0, 0, 0), 0.30f);
    }
    t.accent = accent;
    t.onAccent = Luminance(accent) > 0.45f ? Rgb(16, 16, 16) : Rgb(255, 255, 255);
    t.accentHover = Mix(accent, Rgb(255, 255, 255), dark ? 0.10f : 0.12f);
    t.accentPressed = Mix(accent, Rgb(0, 0, 0), 0.12f);
    t.accentSubtle = WithAlpha(accent, dark ? 46 : 24);
    t.accentBorder = WithAlpha(accent, dark ? 120 : 74);

    if (dark) {
        t.windowBg = Rgb(32, 32, 32);
        t.cardBg = Rgb(41, 41, 41);
        t.cardStroke = Color(24, 255, 255, 255);
        t.divider = Color(22, 255, 255, 255);
        t.hover = Color(18, 255, 255, 255);
        t.pressed = Color(26, 255, 255, 255);
        t.textPrimary = Rgb(255, 255, 255);
        t.textSecondary = Rgb(179, 179, 179);
        t.textTertiary = Rgb(143, 143, 143);
        t.textDisabled = Rgb(105, 105, 105);
        t.controlBg = Rgb(45, 45, 45);
        t.controlBgHover = Rgb(52, 52, 52);
        t.controlStroke = Color(30, 255, 255, 255);
        t.controlStrokeHover = Color(70, 255, 255, 255);
        t.segmentBg = Rgb(24, 24, 24);
        t.segmentSelected = Rgb(62, 62, 62);
        t.segmentSelectedStroke = Color(30, 255, 255, 255);
        t.focus = Rgb(255, 255, 255);
        t.success = Rgb(108, 203, 95);
        t.warning = Rgb(252, 225, 0);
    } else {
        t.windowBg = Rgb(243, 243, 243);
        t.cardBg = Rgb(255, 255, 255);
        t.cardStroke = Color(20, 0, 0, 0);
        t.divider = Color(18, 0, 0, 0);
        t.hover = Color(14, 0, 0, 0);
        t.pressed = Color(24, 0, 0, 0);
        t.textPrimary = Rgb(26, 26, 26);
        t.textSecondary = Rgb(94, 94, 94);
        t.textTertiary = Rgb(135, 135, 135);
        t.textDisabled = Rgb(178, 178, 178);
        t.controlBg = Rgb(255, 255, 255);
        t.controlBgHover = Rgb(246, 246, 246);
        t.controlStroke = Color(28, 0, 0, 0);
        t.controlStrokeHover = Color(70, 0, 0, 0);
        t.segmentBg = Rgb(237, 237, 237);
        t.segmentSelected = Rgb(255, 255, 255);
        t.segmentSelectedStroke = Color(26, 0, 0, 0);
        t.focus = Rgb(26, 26, 26);
        t.success = Rgb(16, 124, 16);
        t.warning = Rgb(157, 93, 0);
    }
    t.danger = Rgb(196, 43, 28);
    t.dangerHover = Rgb(209, 58, 43);
    return t;
}

void AddRoundRect(GraphicsPath& path, const RectF& rc, REAL radius) {
    REAL d = std::min(radius * 2.0f, std::min(rc.Width, rc.Height));
    if (d <= 0.0f) {
        path.AddRectangle(rc);
        return;
    }
    REAL right = rc.X + rc.Width;
    REAL bottom = rc.Y + rc.Height;
    path.AddArc(rc.X, rc.Y, d, d, 180.0f, 90.0f);
    path.AddArc(right - d, rc.Y, d, d, 270.0f, 90.0f);
    path.AddArc(right - d, bottom - d, d, d, 0.0f, 90.0f);
    path.AddArc(rc.X, bottom - d, d, d, 90.0f, 90.0f);
    path.CloseFigure();
}

RectF ToRectF(const RECT& rc) {
    return RectF((REAL)rc.left, (REAL)rc.top, (REAL)(rc.right - rc.left),
                 (REAL)(rc.bottom - rc.top));
}

RectF Inset(const RectF& rc, REAL dx, REAL dy) {
    return RectF(rc.X + dx, rc.Y + dy, std::max(0.0f, rc.Width - dx * 2.0f),
                 std::max(0.0f, rc.Height - dy * 2.0f));
}

void FillRound(Graphics& g, const RECT& rc, int radius, const Color& fill) {
    GraphicsPath path;
    AddRoundRect(path, ToRectF(rc), (REAL)radius);
    SolidBrush brush(fill);
    g.FillPath(&brush, &path);
}

void FillRound(Graphics& g, const RectF& rc, float radius, const Color& fill) {
    GraphicsPath path;
    AddRoundRect(path, rc, radius);
    SolidBrush brush(fill);
    g.FillPath(&brush, &path);
}

void StrokeRound(Graphics& g, const RECT& rc, int radius, const Color& stroke, int width) {
    GraphicsPath path;
    AddRoundRect(path, Inset(ToRectF(rc), (REAL)width / 2.0f, (REAL)width / 2.0f), (REAL)radius);
    Pen pen(stroke, (REAL)width);
    g.DrawPath(&pen, &path);
}

void StrokeRound(Graphics& g, const RectF& rc, float radius, const Color& stroke, float width) {
    GraphicsPath path;
    AddRoundRect(path, Inset(rc, width / 2.0f, width / 2.0f), radius);
    Pen pen(stroke, width);
    g.DrawPath(&pen, &path);
}

void DrawLabel(Graphics& g, const std::wstring& text, const Font* font, const Color& color,
               const RECT& rc, StringAlignment align = StringAlignmentNear,
               StringTrimming trim = StringTrimmingEllipsisCharacter, bool wrap = false) {
    if (!font || text.empty()) return;
    SolidBrush brush(color);
    StringFormat format;
    format.SetAlignment(align);
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetFormatFlags(wrap ? 0 : StringFormatFlagsNoWrap);
    format.SetTrimming(trim);
    g.DrawString(text.c_str(), (INT)text.size(), font, ToRectF(rc), &format, &brush);
}

void DrawLabel(Graphics& g, const wchar_t* text, const Font* font, const Color& color,
               const RECT& rc, StringAlignment align = StringAlignmentNear,
               StringTrimming trim = StringTrimmingEllipsisCharacter, bool wrap = false) {
    if (text) DrawLabel(g, std::wstring(text), font, color, rc, align, trim, wrap);
}

RectF TextBounds(Graphics& g, const std::wstring& text, const Font* font) {
    RectF bounds;
    if (!font || text.empty()) return bounds;
    StringFormat format;
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    g.MeasureString(text.c_str(), (INT)text.size(), font, RectF(0, 0, 10000, 1000), &format,
                    &bounds);
    return bounds;
}

void FillRoundRectStroke(Graphics& g, const RECT& rc, int radius, const Color& fill,
                         const Color& stroke, int width) {
    FillRound(g, rc, radius, fill);
    StrokeRound(g, rc, radius, stroke, width);
}

std::wstring PickFolder(HWND owner, const std::wstring& initial, const wchar_t* title) {
    std::wstring result;
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(&dialog)))) {
        LogLine(L"PickFolder: CoCreateInstance failed");
        return result;
    }

    DWORD options = 0;
    if (SUCCEEDED(dialog->GetOptions(&options))) {
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST |
                           FOS_DONTADDTORECENT);
    }
    dialog->SetTitle(title);

    if (!initial.empty()) {
        ComPtr<IShellItem> item;
        if (SUCCEEDED(SHCreateItemFromParsingName(initial.c_str(), nullptr, IID_PPV_ARGS(&item))))
            dialog->SetFolder(item.Get());
    }

    HWND ownerWindow = IsWindow(owner) ? owner : nullptr;
    HRESULT hr = dialog->Show(ownerWindow);
    if (hr == HRESULT_FROM_WIN32(ERROR_CANCELLED)) return result;
    if (FAILED(hr)) {
        LogLine(L"PickFolder: Show failed: %ls", HResultToString(hr).c_str());
        BROWSEINFOW browse{};
        browse.hwndOwner = ownerWindow;
        browse.lpszTitle = title;
        browse.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_USENEWUI;
        LPITEMIDLIST idl = SHBrowseForFolderW(&browse);
        if (idl) {
            wchar_t path[MAX_PATH * 2]{};
            if (SHGetPathFromIDListW(idl, path)) result = path;
            CoTaskMemFree(idl);
        }
        return result;
    }

    ComPtr<IShellItem> item;
    if (SUCCEEDED(dialog->GetResult(&item))) {
        PWSTR path = nullptr;
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
            result = path;
            CoTaskMemFree(path);
        }
    }
    return result;
}

bool IsDirectoryWritable(const std::wstring& path) { return DirectoryWritable(path); }

int GetEncoderClsid(const WCHAR* mime, CLSID* clsid) {    UINT count = 0, size = 0;
    GetImageEncodersSize(&count, &size);
    if (size == 0) return -1;
    std::vector<BYTE> buffer(size);
    auto* codecs = reinterpret_cast<ImageCodecInfo*>(buffer.data());
    GetImageEncoders(count, size, codecs);
    for (UINT i = 0; i < count; ++i) {
        if (wcscmp(codecs[i].MimeType, mime) == 0) {
            *clsid = codecs[i].Clsid;
            return (int)i;
        }
    }
    return -1;
}

enum class Tab { Record, Scene, Settings };
enum class ThemeMode { System, Light, Dark };

enum class UiId {
    None,
    TabRecord,
    TabScene,
    TabSettings,
    SourceScreen,
    SourceWindow,
    SourceScene,
    Refresh,
    List,
    AudioApp,
    AudioSystem,
    AudioBoth,
    AudioNone,
    SetThemeSystem,
    SetThemeLight,
    SetThemeDark,
    SetLangVi,
    SetLangEn,
    Fps30,
    Fps60,
    QualityStandard,
    QualityHigh,
    Folder,
    MinimizeToggle,
    TrayToggle,
    OpenLog,
    OpenFolder,
    Start,
    Done,
    SceneEdit,
    SceneBgBox,
    SceneAdd,
    SceneChip,
    SceneCanvas,
    SceneOpacity,
    SceneKey,
    SceneTolerance,
    SceneAudio,
    SceneRemove,
    SceneClear,
};

struct Hit {
    UiId id = UiId::None;
    int row = -1;
};

struct SegItem {
    const wchar_t* text;
    UiId id;
};

class App {
public:
    App() = default;
    ~App();

    HRESULT Create(HINSTANCE instance, int showCommand);
    int RunMessageLoop();
    bool SavePreview(const std::wstring& path, int forcedTheme, Lang forcedLang, Tab tab,
                     bool demo);
    bool SaveHudPreview(const std::wstring& path, int forcedTheme, Lang forcedLang, bool paused);

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            App* self = reinterpret_cast<App*>(create->lpCreateParams);
            self->hwnd_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        App* self = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) return self->HandleMessage(message, wParam, lParam);
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

    static LRESULT CALLBACK StaticHudProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
        if (message == WM_NCCREATE) {
            auto* create = reinterpret_cast<CREATESTRUCTW*>(lParam);
            App* self = reinterpret_cast<App*>(create->lpCreateParams);
            self->hud_ = hwnd;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        App* self = reinterpret_cast<App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (self) return self->HandleHudMessage(message, wParam, lParam);
        return DefWindowProcW(hwnd, message, wParam, lParam);
    }

private:
    LRESULT HandleMessage(UINT message, WPARAM wParam, LPARAM lParam);
    LRESULT HandleHudMessage(UINT message, WPARAM wParam, LPARAM lParam);

    int S(int v) const { return MulDiv(v, (int)dpi_, 96); }
    float SF(float v) const { return v * (float)dpi_ / 96.0f; }
    const Strings& L() const { return LocalizedStrings(lang_); }

    void ApplyInitialSize();
    void BuildFonts();
    void ReleaseFonts();
    void ApplyTheme(bool force);
    void ApplyDwmAttributes();
    void Layout();
    void LayoutRecord();
    void LayoutScene();
    void LayoutSettings();
    void LayoutFooter();
    void Paint(Graphics& g);
    void PaintHeader(Graphics& g);
    void PaintTabs(Graphics& g);
    void PaintRecord(Graphics& g);
    void PaintScene(Graphics& g);
    void PaintSettings(Graphics& g);
    void PaintFooter(Graphics& g);
    void PaintPage(Graphics& g);
    void PaintSceneCanvas(Graphics& g);
    void DrawCard(Graphics& g, const RECT& rc);
    void DrawFocusRing(Graphics& g, const RECT& rc, int radius);
    void DrawSegmented(Graphics& g, const RECT& container, const SegItem* items, int count,
                       int selected, bool enabled, int slot);
    void DrawOptionRow(Graphics& g, const RECT& row, const std::wstring& label,
                       const RECT& control, const std::wstring& hint = L"");
    void DrawSwitch(Graphics& g, const RECT& rc, bool on, bool enabled, float hover, int slot);
    void DrawPrimaryButton(Graphics& g, const RECT& rc, const std::wstring& text,
                           const wchar_t* glyph, bool enabled, bool hovered, bool danger);
    void DrawSecondaryButton(Graphics& g, const RECT& rc, const std::wstring& text,
                            const wchar_t* glyph, bool enabled, bool hovered);
    void DrawSlider(Graphics& g, const RECT& rc, float value, bool enabled, float hover);
    void EnsureBackbuffer(HDC reference, int width, int height);
    void EnsurePageBitmap(int width, int height);

    // Lightweight animation helpers: every control fades its hover state and
    // segmented controls slide their selection pill.
    void StartAnimations();
    void TickAnimations();
    bool AnimationsActive() const;
    float HoverT(UiId id) const;
    float SegPos(int slot, float target);
    void PushSceneToRecorder();

    void LoadSettings();
    void SaveSettings();
    void LoadScene();
    void SaveScene() const;
    void RefreshSources(bool force);
    bool RefreshWindowsOnly();
    void EnsureSelection();
    void SetupDemoData();
    void OnTabChanged();
    void ChooseFolder();
    void ChooseSceneBackground();
    void AddSceneLayer();
    void RemoveSelectedLayer();
    void ToggleRecording();
    void StartRecording();
    void StopRecording();
    void TogglePause();
    void UpdateStatusText();
    void UpdateTitle();
    void UpdateHover(Hit hit);
    Hit HitTest(POINT pt) const;
    int SegmentIndex(const RECT& rc, int count, POINT pt) const;
    RECT RectOf(UiId id) const;
    std::vector<UiId> FocusOrder() const;
    void MoveFocus(int direction);
    void HandleArrowKey(int vk);
    void Activate(UiId id);
    void EnsureRowVisible(int index);
    int VisibleRows() const;
    int ItemCount() const;
    int AudioOptionCount() const;
    int AudioOptionMode(int index) const;
    SegItem AudioSegmentItem(int index) const;
    int AudioSelectedIndex() const;
    int AudioDisplaySelected() const;
    SIZE TargetSize() const;
    std::wstring MakeOutputPath() const;
    std::wstring TargetName() const;
    std::wstring SceneBackgroundName() const;
    SIZE SceneAspectSize() const;
    int SelectedLayerIndex() const;
    RECT LayerRectOnCanvas(const SceneLayer& layer) const;
    RECT LayerHandle(int index, int corner) const;
    void ApplyLayerDrag(POINT pt);
    void OpenOutputFolder(bool selectFile) const;
    void OpenLog() const;
    void Cleanup();

    void CreateHud();
    void ShowHud();
    void HideHud();
    void UpdateHud();
    void PaintHud(Graphics& g, int width, int height);
    void PositionHudDefault();
    bool HudHitTest(POINT pt, bool* pauseHit, bool* stopHit) const;

    // Live scene preview inside the Scene tab.
    void UpdatePreview(bool force);
    void StopPreview();
    void StartPreview();
    void RestartPreview();
    void PreviewLoop();
    bool PreviewRunning() const { return previewRunning_; }

    // Notification area icon: keeps the app (and a recording) alive when the
    // window is closed by mistake.
    void CreateTray();
    void DestroyTray();
    void UpdateTrayTip();
    void ShowTrayMenu(POINT pt);
    void HideToTray(bool balloon);
    void ShowFromTray();
    void ExitApplication();

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;

    FontFamily* family_ = nullptr;
    FontFamily* familySemi_ = nullptr;
    FontFamily* familyIcon_ = nullptr;
    std::unique_ptr<Font> fontTitle_, fontSubtitle_, fontSection_, fontBody_, fontBodyStrong_,
        fontSmall_, fontSmallStrong_, fontButton_, fontStatus_, fontIcon_, fontIconSmall_,
        fontIconLarge_, fontTab_, fontHudTimer_, fontHudSmall_;
    bool semiIsFamily_ = false;
    std::unique_ptr<Bitmap> appIcon_;

    HDC memDC_ = nullptr;
    HBITMAP memBmp_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;

    Theme theme_{};
    Tab tab_ = Tab::Record;
    ThemeMode themeMode_ = ThemeMode::System;
    Lang lang_ = Lang::Vi;

    RECT rcHeaderIcon_{}, rcHeaderTitle_{}, rcHeaderSub_{}, rcStatusPill_{}, rcDividerTop_{},
        rcTabBar_{}, rcTabRecord_{}, rcTabScene_{}, rcTabSettings_{}, rcSourceSeg_{}, rcRefresh_{},
        rcListHeader_{}, rcList_{}, rcAudioRow_{}, rcAudioSeg_{}, rcStatus_{},
        rcDividerBottom_{}, rcOpenFolder_{}, rcStart_;

    RECT rcSetThemeRow_{}, rcSetLangRow_{}, rcSetAudioRow_{}, rcSetFpsRow_{}, rcSetQualityRow_{},
        rcSetFolderRow_{}, rcSetMinimizeRow_{}, rcSetLogRow_{}, rcThemeSeg_{}, rcLangSeg_{},
        rcSetAudioSeg_{}, rcSetFpsSeg_{}, rcSetQualitySeg_{}, rcSetFolderBox_{}, rcSetFolderBtn_{},
        rcSetToggle_{}, rcSetLogBtn_{}, rcDone_;

    int contentX_ = 0;
    int contentRight_ = 0;

    bool screenMode_ = false;
    bool sceneMode_ = false;
    HWND selectedWindow_ = nullptr;
    int selectedMonitor_ = 0;
    int audioMode_ = 0;  // 0 = app, 1 = system, 2 = none
    int fps_ = 60;
    bool highQuality_ = true;
    bool minimizeOnStart_ = true;
    std::wstring folder_;

    std::vector<AppWindow> windows_;
    std::vector<MonitorEntry> monitors_;
    int listScroll_ = 0;

    Recorder recorder_;
    std::thread startThread_;
    std::thread stopThread_;
    bool starting_ = false;
    bool recording_ = false;
    bool stopping_ = false;
    bool closeRequested_ = false;
    UINT64 savingStartedMs_ = 0;
    bool paused_ = false;
    bool minimizedByUs_ = false;
    bool blinkOn_ = true;
    std::wstring lastFile_;
    std::wstring statusText_;
    std::wstring pendingMessage_;

    // Offscreen rendering used by --preview / --preview-hud.
    bool previewMode_ = false;
    UINT64 previewMs_ = 0;
    bool demoMode_ = false;

    HWND hud_ = nullptr;
    std::wstring hudTarget_;
    bool hudHoverPause_ = false;
    bool hudHoverStop_ = false;
    bool hudDragging_ = false;
    POINT hudDragOrigin_{};
    POINT hudDragStart_{};

    Hit hover_{};
    UiId focused_ = UiId::None;
    bool mouseTracked_ = false;

    std::wstring settingsPath_;
    bool settingsLoaded_ = false;
    bool settingsDirty_ = false;

    // Custom scene -----------------------------------------------------
    SceneConfig scene_;
    int selectedLayer_ = -1;
    RECT rcSceneEdit_{};
    RECT sceneView_{};
    RECT rcSceneBgRow_{}, rcSceneBgBox_{}, rcSceneBgBtn_{}, rcSceneCanvas_{}, rcSceneChips_{},
        rcSceneAdd_{}, rcSceneClear_{}, rcSceneOpacity_{}, rcSceneKey_{}, rcSceneTolerance_{},
        rcSceneAudio_{}, rcSceneRemove_{}, rcSceneInfo_{};

    // Canvas drag: 0 = none, 1 = move, 2..5 = resize (tl, tr, br, bl).
    int dragLayer_ = -1;
    int dragMode_ = 0;
    POINT dragStartPt_{};
    NormRect dragStartRect_{};
    RECT dragStartCanvas_{};
    bool draggingOpacity_ = false;

    // Live scene preview (separate device and pipeline from the recorder).
    D3DContext previewD3d_;
    ScenePipeline previewPipeline_;
    std::mutex previewMutex_;
    std::mutex previewSceneMutex_;
    std::mutex previewFrameMutex_;
    SceneConfig previewScene_;
    std::thread previewThread_;
    std::atomic<bool> previewRunning_{false};
    std::atomic<UINT> previewGeneration_{0};
    std::atomic<UINT64> previewPostMs_{0};
    std::vector<BYTE> previewPixels_;
    std::unique_ptr<Bitmap> previewBitmap_;
    UINT previewWidth_ = 0;
    UINT previewHeight_ = 0;

    // ---- UI animation ------------------------------------------------------
    Theme themeFrom_{}, themeTo_{};
    float themeT_ = 1.0f;
    float pageT_ = 1.0f;
    float animDt_ = 0.016f;
    UINT64 lastAnimMs_ = 0;
    float segAnim_[SegCount] = {};
    float segTarget_[SegCount] = {};
    bool segInit_[SegCount] = {};
    std::unordered_map<int, float> hoverAnim_;

    // ---- Notification area -------------------------------------------------
    bool trayAdded_ = false;
    bool trayBalloonShown_ = false;
    bool closeToTray_ = true;
    bool exitRequested_ = false;
    HICON trayIcon_ = nullptr;
    bool trayIconOwned_ = false;
    RECT rcSetTrayRow_{}, rcSetTrayToggle_{};
};

App::~App() {
    if (startThread_.joinable()) startThread_.join();
    if (stopThread_.joinable()) stopThread_.join();
    Cleanup();
}

HRESULT App::Create(HINSTANCE instance, int showCommand) {
    instance_ = instance;

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = StaticWndProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kClassName;
    HICON bigIcon =
        (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR);
    HICON smallIcon =
        (HICON)LoadImageW(instance, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR);
    wc.hIcon = bigIcon ? bigIcon : LoadIconW(nullptr, IDI_APPLICATION);
    wc.hIconSm = smallIcon ? smallIcon : wc.hIcon;
    if (!RegisterClassExW(&wc) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return HRESULT_FROM_WIN32(GetLastError());

    WNDCLASSEXW hud{};
    hud.cbSize = sizeof(hud);
    hud.style = 0;
    hud.lpfnWndProc = StaticHudProc;
    hud.hInstance = instance;
    hud.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    hud.lpszClassName = kHudClassName;
    if (!RegisterClassExW(&hud) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        return HRESULT_FROM_WIN32(GetLastError());

    HWND hwnd = CreateWindowExW(0, kClassName, kWindowTitle, WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
                                CW_USEDEFAULT, CW_USEDEFAULT, 700, 760, nullptr, nullptr, instance,
                                this);
    if (!hwnd) return HRESULT_FROM_WIN32(GetLastError());

    ShowWindow(hwnd_, showCommand);
    UpdateWindow(hwnd_);
    return S_OK;
}

int App::RunMessageLoop() {
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}

LRESULT App::HandleMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE: {
        settingsPath_ = GetLocalAppDataDir() + L"\\settings.ini";
        LoadSettings();
        settingsLoaded_ = true;
        if (settingsDirty_) SaveSettings();
        LoadScene();

        dpi_ = GetDpiForWindow(hwnd_);
        BuildFonts();

        HICON icon = (HICON)LoadImageW(instance_, MAKEINTRESOURCEW(1), IMAGE_ICON, 64, 64,
                                       LR_DEFAULTCOLOR);
        if (icon) {
            auto bitmap = std::make_unique<Bitmap>(icon);
            if (bitmap->GetLastStatus() == Ok) appIcon_ = std::move(bitmap);
            DestroyIcon(icon);
        }

        ApplyTheme(true);
        RefreshSources(true);
        ApplyInitialSize();
        Layout();

        SetTimer(hwnd_, kTimerRefresh, 3000, nullptr);
        RegisterHotKey(hwnd_, kHotkeyToggle, MOD_NOREPEAT, VK_F9);
        RegisterHotKey(hwnd_, kHotkeyPause, MOD_NOREPEAT, VK_F8);
        CreateTray();

        UpdateStatusText();
        UpdateTitle();
        return 0;
    }
    case WM_SIZE:
        Layout();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd_, &ps);
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        if (rc.right > 0 && rc.bottom > 0) {
            EnsureBackbuffer(dc, rc.right, rc.bottom);
            if (memDC_) {
                Graphics g(memDC_);
                Paint(g);
                g.Flush();
                BitBlt(dc, 0, 0, rc.right, rc.bottom, memDC_, 0, 0, SRCCOPY);
            }
        }
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        RECT rc{0, 0, S(kMinClientWidth), S(kMinClientHeight)};
        DWORD style = (DWORD)GetWindowLongPtrW(hwnd_, GWL_STYLE);
        DWORD exStyle = (DWORD)GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
        AdjustWindowRectExForDpi(&rc, style, FALSE, exStyle, dpi_);
        info->ptMinTrackSize.x = rc.right - rc.left;
        info->ptMinTrackSize.y = rc.bottom - rc.top;
        return 0;
    }
    case WM_SETFOCUS:
    case WM_KILLFOCUS:
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_MOUSEMOVE: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (dragMode_ > 0 && dragLayer_ >= 0) {
            ApplyLayerDrag(pt);
            return 0;
        }
        if (draggingOpacity_) {
            if (selectedLayer_ >= 0 && selectedLayer_ < (int)scene_.layers.size()) {
                int width = rcSceneOpacity_.right - rcSceneOpacity_.left;
                if (width > 0) {
                    float value = (float)(pt.x - rcSceneOpacity_.left) / (float)width;
                    scene_.layers[selectedLayer_].opacity =
                        std::clamp(value, 0.05f, 1.0f);
                    PushSceneToRecorder();
                    InvalidateRect(hwnd_, nullptr, FALSE);
                }
            }
            return 0;
        }
        UpdateHover(HitTest(pt));
        if (!mouseTracked_) {
            TRACKMOUSEEVENT tme{};
            tme.cbSize = sizeof(tme);
            tme.dwFlags = TME_LEAVE;
            tme.hwndTrack = hwnd_;
            TrackMouseEvent(&tme);
            mouseTracked_ = true;
        }
        return 0;
    }
    case WM_MOUSELEAVE:
        mouseTracked_ = false;
        UpdateHover(Hit{});
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd_, &pt);
            Hit hit = HitTest(pt);
            bool clickable = hit.id != UiId::None;
            SetCursor(LoadCursorW(nullptr, clickable ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd_, &pt);
        if (tab_ == Tab::Record && PtInRect(&rcList_, pt) && !recording_) {
            int count = ItemCount();
            int maxScroll = std::max(0, count - VisibleRows());
            int delta = GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA;
            listScroll_ = std::clamp(listScroll_ - delta * 3, 0, maxScroll);
            InvalidateRect(hwnd_, &rcList_, FALSE);
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        SetFocus(hwnd_);
        Hit hit = HitTest(pt);
        if (hit.id != UiId::None) focused_ = hit.id;
        if (hit.id == UiId::List) {
            if (!recording_ && hit.row >= 0) {
                if (sceneMode_) {
                    if (hit.row < (int)scene_.layers.size()) selectedLayer_ = hit.row;
                } else if (screenMode_) {
                    if (hit.row < (int)monitors_.size()) selectedMonitor_ = hit.row;
                } else {
                    if (hit.row < (int)windows_.size()) selectedWindow_ = windows_[hit.row].hwnd;
                }
                SaveSettings();
            }
        } else if (hit.id == UiId::SceneCanvas) {
            if (!recording_ && !stopping_) {
                int index = hit.row;
                if (index >= 0 && index < (int)scene_.layers.size()) {
                    selectedLayer_ = index;
                    dragLayer_ = index;
                    dragMode_ = 0;
                    for (int corner = 0; corner < 4; ++corner) {
                        RECT handle = LayerHandle(index, corner);
                        if (PtInRect(&handle, pt)) {
                            dragMode_ = 2 + corner;
                            break;
                        }
                    }
                    RECT layerRect = LayerRectOnCanvas(scene_.layers[index]);
                    if (dragMode_ == 0 && PtInRect(&layerRect, pt)) dragMode_ = 1;
                    if (dragMode_ > 0) {
                        dragStartPt_ = pt;
                        dragStartRect_ = scene_.layers[index].rect;
                        dragStartCanvas_ = sceneView_;
                        SetCapture(hwnd_);
                    }
                } else {
                    selectedLayer_ = -1;
                }
            }
        } else if (hit.id == UiId::SceneOpacity) {
            if (!recording_ && selectedLayer_ >= 0 &&
                selectedLayer_ < (int)scene_.layers.size()) {
                draggingOpacity_ = true;
                SetCapture(hwnd_);
                int width = rcSceneOpacity_.right - rcSceneOpacity_.left;
                if (width > 0) {
                    float value = (float)(pt.x - rcSceneOpacity_.left) / (float)width;
                    scene_.layers[selectedLayer_].opacity = std::clamp(value, 0.05f, 1.0f);
                    PushSceneToRecorder();
                }
            }
        } else if (hit.id == UiId::SceneKey) {
            if (!recording_ && selectedLayer_ >= 0 &&
                selectedLayer_ < (int)scene_.layers.size()) {
                RECT keySeg{rcSceneKey_.left + S(92), rcSceneKey_.top, rcSceneKey_.right,
                            rcSceneKey_.bottom};
                int index = SegmentIndex(keySeg, 4, pt);
                scene_.layers[selectedLayer_].key = index;
                SaveScene();
                PushSceneToRecorder();
            }
        } else if (hit.id != UiId::None) {
            Activate(hit.id);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONUP:
        if (dragMode_ > 0 || draggingOpacity_) {
            if (dragMode_ > 0) SaveScene();
            dragMode_ = 0;
            dragLayer_ = -1;
            draggingOpacity_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
            PushSceneToRecorder();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        return 0;
    case WM_CAPTURECHANGED:
        dragMode_ = 0;
        dragLayer_ = -1;
        draggingOpacity_ = false;
        return 0;
    case WM_KEYDOWN: {
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        if (wParam == VK_TAB) {
            MoveFocus(shift ? -1 : 1);
            return 0;
        }
        if (wParam == VK_SPACE || wParam == VK_RETURN) {
            Activate(focused_);
            return 0;
        }
        if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP || wParam == VK_DOWN) {
            HandleArrowKey((int)wParam);
            return 0;
        }
        break;
    }
    case WM_HOTKEY:
        if (wParam == kHotkeyToggle) {
            ToggleRecording();
        } else if (wParam == kHotkeyPause) {
            TogglePause();
        }
        return 0;
    case WM_TIMER:
        if (wParam == kTimerRecording && (recording_ || stopping_)) {
            UpdateStatusText();
            UpdateTitle();
            if (recording_) UpdateHud();
            UpdateWindow(hwnd_);
        } else if (wParam == kTimerBlink && recording_) {
            blinkOn_ = !blinkOn_;
            UpdateHud();
            if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (wParam == kTimerRefresh) {
            if (!recording_ && tab_ == Tab::Record && !screenMode_ && !sceneMode_ &&
                IsWindowVisible(hwnd_) && !IsIconic(hwnd_))
                RefreshWindowsOnly();
            UpdateTrayTip();
        } else if (wParam == kTimerAnim) {
            TickAnimations();
        }
        return 0;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        if (themeMode_ == ThemeMode::System) ApplyTheme(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_DISPLAYCHANGE:
        if (!screenMode_) break;
        RefreshSources(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_EC_START_DONE: {
        if (!starting_) return 0;
        starting_ = false;
        if (startThread_.joinable()) startThread_.join();
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        HRESULT hr = (HRESULT)wParam;
        if (SUCCEEDED(hr) && recorder_.IsRecording()) {
            recording_ = true;
            paused_ = false;
            blinkOn_ = true;
            focused_ = UiId::Start;
            lastFile_.clear();
            SetTimer(hwnd_, kTimerRecording, 200, nullptr);
            SetTimer(hwnd_, kTimerBlink, 500, nullptr);
            hudTarget_ = TargetName();
            CreateHud();
            ShowHud();
            UpdateStatusText();
            UpdateTitle();
            UpdateTrayTip();
            if (minimizeOnStart_) {
                if (IsZoomed(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
                ShowWindow(hwnd_, SW_MINIMIZE);
                minimizedByUs_ = true;
            }
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            statusText_ = L().errStart;
            InvalidateRect(hwnd_, nullptr, FALSE);
            std::wstring error = recorder_.LastError();
            if (error.empty()) error = std::wstring(L().errStart) + L"\n" + HResultToString(FAILED(hr) ? hr : E_FAIL);
            MessageBoxW(hwnd_, error.c_str(), kWindowTitle, MB_OK | MB_ICONERROR);
        }
        if (closeRequested_) {
            closeRequested_ = false;
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        }
        return 0;
    }
    case WM_EC_STOP_DONE: {
        if (stopThread_.joinable()) stopThread_.join();
        stopping_ = false;
        KillTimer(hwnd_, kTimerRecording);

        std::wstring finalizeError = recorder_.LastError();
        lastFile_ = recorder_.OutputPath();
        if (lastFile_.empty() || !FileExists(lastFile_)) lastFile_.clear();

        UpdateStatusText();
        UpdateTitle();
        UpdateTrayTip();
        InvalidateRect(hwnd_, nullptr, FALSE);

        if (!pendingMessage_.empty() || (lastFile_.empty() && !finalizeError.empty())) {
            std::wstring text;
            text.swap(pendingMessage_);
            if (lastFile_.empty() && !finalizeError.empty()) {
                if (!text.empty()) text += L"\n\n";
                text += finalizeError;
            }
            MessageBoxW(hwnd_, text.c_str(), kWindowTitle,
                        lastFile_.empty() ? (MB_OK | MB_ICONERROR) : (MB_OK | MB_ICONINFORMATION));
        }

        if (closeRequested_) {
            closeRequested_ = false;
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
        }
        return 0;
    }
    case WM_EC_CAPTURE_ENDED:
        if (recording_ && !stopping_) {
            std::wstring message = recorder_.LastError();
            pendingMessage_ = message.empty() ? std::wstring(L().errClosed) : message;
            StopRecording();
        }
        return 0;
    case WM_EC_CAPTURE_ERROR:
        if (recording_ && !stopping_) {
            std::wstring message = recorder_.LastError();
            pendingMessage_ = message.empty() ? std::wstring(L().errCapture) : message;
            StopRecording();
        }
        return 0;
    case WM_EC_PREVIEW_FRAME:
        if (tab_ == Tab::Scene && !recording_)
            InvalidateRect(hwnd_, &rcSceneCanvas_, FALSE);
        return 0;
    case WM_EC_PREVIEW_STATE:
        if (tab_ == Tab::Scene) InvalidateRect(hwnd_, &rcSceneCanvas_, FALSE);
        return 0;
    case WM_EC_TRAY: {
        UINT event = LOWORD(lParam);
        if (event == WM_LBUTTONUP || event == WM_LBUTTONDBLCLK ||
            event == NIN_BALLOONUSERCLICK || event == NIN_SELECT) {
            ShowFromTray();
        } else if (event == WM_RBUTTONUP || event == WM_CONTEXTMENU) {
            POINT pt{};
            GetCursorPos(&pt);
            ShowTrayMenu(pt);
        }
        return 0;
    }
    case WM_DPICHANGED: {
        dpi_ = HIWORD(wParam);
        BuildFonts();
        RECT* suggested = reinterpret_cast<RECT*>(lParam);
        SetWindowPos(hwnd_, nullptr, suggested->left, suggested->top,
                     suggested->right - suggested->left, suggested->bottom - suggested->top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        Layout();
        if (hud_ && IsWindowVisible(hud_)) {
            int w = S(kHudWidth) + S(kHudShadow) * 2;
            int h = S(kHudHeight) + S(kHudShadow) * 2;
            SetWindowPos(hud_, nullptr, 0, 0, w, h, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            PositionHudDefault();
            UpdateHud();
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_CLOSE:
        // "Close to tray" is on by default: an accidental close must never end a
        // recording. Quit explicitly from the tray menu (or Settings).
        if (closeToTray_ && !exitRequested_ && trayAdded_) {
            HideToTray(true);
            return 0;
        }
        if (stopping_) {
            // A save is in progress; finishing it is what keeps the file valid.
            // The status bar already shows "Saving video…" with a timer.
            closeRequested_ = true;
            return 0;
        }
        if (starting_) {
            starting_ = false;
            if (startThread_.joinable()) startThread_.join();
            if (recorder_.IsRecording()) recording_ = true;
        }
        if (recording_) {
            if (minimizedByUs_) {
                minimizedByUs_ = false;
                ShowWindow(hwnd_, SW_RESTORE);
                SetForegroundWindow(hwnd_);
            }
            int answer = MessageBoxW(hwnd_, L().confirmStop, kWindowTitle,
                                     MB_YESNO | MB_ICONQUESTION);
            if (answer != IDYES) return 0;
            closeRequested_ = true;
            StopRecording();
            return 0;
        }
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd_, kTimerRecording);
        KillTimer(hwnd_, kTimerRefresh);
        KillTimer(hwnd_, kTimerBlink);
        KillTimer(hwnd_, kTimerAnim);
        UnregisterHotKey(hwnd_, kHotkeyToggle);
        UnregisterHotKey(hwnd_, kHotkeyPause);
        SaveSettings();
        StopPreview();
        if (startThread_.joinable()) startThread_.join();
        if (stopThread_.joinable()) stopThread_.join();
        recorder_.Stop();
        DestroyTray();
        if (hud_) {
            DestroyWindow(hud_);
            hud_ = nullptr;
        }
        Cleanup();
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(hwnd_, message, wParam, lParam);
}

void App::ApplyInitialSize() {
    dpi_ = GetDpiForWindow(hwnd_);
    BuildFonts();

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int workWidth = MulDiv(work.right - work.left, 96, (int)dpi_);
    int workHeight = MulDiv(work.bottom - work.top, 96, (int)dpi_);

    int logicalWidth = std::min(kLogicalWidth, std::max(kMinClientWidth, workWidth - 24));
    int logicalHeight = std::min(kLogicalHeight, std::max(kMinClientHeight, workHeight - 24));

    int clientW = MulDiv(logicalWidth, dpi_, 96);
    int clientH = MulDiv(logicalHeight, dpi_, 96);

    DWORD style = (DWORD)GetWindowLongPtrW(hwnd_, GWL_STYLE);
    DWORD exStyle = (DWORD)GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    RECT windowRect{0, 0, clientW, clientH};
    AdjustWindowRectExForDpi(&windowRect, style, FALSE, exStyle, dpi_);

    int windowW = windowRect.right - windowRect.left;
    int windowH = windowRect.bottom - windowRect.top;
    int x = work.left + ((work.right - work.left) - windowW) / 2;
    int y = work.top + ((work.bottom - work.top) - windowH) / 2;
    SetWindowPos(hwnd_, nullptr, x, y, windowW, windowH, SWP_NOZORDER | SWP_NOACTIVATE);
}

void App::ReleaseFonts() {
    fontTitle_.reset();
    fontSubtitle_.reset();
    fontSection_.reset();
    fontBody_.reset();
    fontBodyStrong_.reset();
    fontSmall_.reset();
    fontSmallStrong_.reset();
    fontButton_.reset();
    fontStatus_.reset();
    fontIcon_.reset();
    fontIconSmall_.reset();
    fontIconLarge_.reset();
    fontTab_.reset();
    fontHudTimer_.reset();
    fontHudSmall_.reset();
    delete family_;
    delete familySemi_;
    delete familyIcon_;
    family_ = nullptr;
    familySemi_ = nullptr;
    familyIcon_ = nullptr;
    semiIsFamily_ = false;
}

void App::BuildFonts() {
    ReleaseFonts();

    family_ = new FontFamily(L"Segoe UI");
    if (family_->GetLastStatus() != Ok) {
        delete family_;
        family_ = new FontFamily(L"Arial");
    }

    familySemi_ = new FontFamily(L"Segoe UI Semibold");
    semiIsFamily_ = familySemi_->GetLastStatus() == Ok;
    if (!semiIsFamily_) {
        delete familySemi_;
        familySemi_ = nullptr;
    }

    familyIcon_ = new FontFamily(L"Segoe Fluent Icons");
    if (familyIcon_->GetLastStatus() != Ok) {
        delete familyIcon_;
        familyIcon_ = new FontFamily(L"Segoe MDL2 Assets");
    }
    if (familyIcon_->GetLastStatus() != Ok) {
        delete familyIcon_;
        familyIcon_ = new FontFamily(L"Segoe UI Symbol");
    }

    auto regular = [&](float px, int style) {
        return std::make_unique<Font>(family_, SF(px), style, UnitPixel);
    };
    auto semi = [&](float px) {
        return semiIsFamily_ ? std::make_unique<Font>(familySemi_, SF(px), FontStyleRegular, UnitPixel)
                             : std::make_unique<Font>(family_, SF(px), FontStyleBold, UnitPixel);
    };
    auto icon = [&](float px) {
        return std::make_unique<Font>(familyIcon_, SF(px), FontStyleRegular, UnitPixel);
    };

    fontTitle_ = semi(19.0f);
    fontSubtitle_ = regular(12.0f, FontStyleRegular);
    fontSection_ = semi(12.0f);
    fontBody_ = regular(14.0f, FontStyleRegular);
    fontBodyStrong_ = semi(14.0f);
    fontSmall_ = regular(12.0f, FontStyleRegular);
    fontSmallStrong_ = semi(12.0f);
    fontButton_ = semi(14.0f);
    fontStatus_ = regular(12.0f, FontStyleRegular);
    fontIcon_ = icon(16.0f);
    fontIconSmall_ = icon(12.0f);
    fontIconLarge_ = icon(20.0f);
    fontTab_ = semi(14.0f);
    fontHudTimer_ = semi(15.0f);
    fontHudSmall_ = regular(11.0f, FontStyleRegular);
}

void App::ApplyTheme(bool force) {
    bool dark = themeMode_ == ThemeMode::Dark ||
                (themeMode_ == ThemeMode::System && SystemUsesDarkTheme());
    if (!force && theme_.dark == dark) return;
    Theme next = MakeTheme(dark, BrandAccent(dark));

    // Animated transition between light and dark. The first theme application
    // (window creation) and no-op switches are instant.
    bool first = theme_.windowBg.GetA() == 0;
    if (first || theme_.dark == dark) {
        theme_ = next;
    } else if (hwnd_) {
        themeFrom_ = theme_;
        themeTo_ = next;
        themeT_ = 0.0f;
        StartAnimations();
    } else {
        theme_ = next;
    }
    ApplyDwmAttributes();
}

void App::ApplyDwmAttributes() {
    if (!hwnd_) return;

    BOOL dark = theme_.dark ? TRUE : FALSE;
    DwmSetWindowAttribute(hwnd_, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    int corner = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd_, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof(corner));

    auto colorRef = [](const Color& c) { return RGB(c.GetR(), c.GetG(), c.GetB()); };
    COLORREF caption = colorRef(theme_.windowBg);
    COLORREF text = colorRef(theme_.textPrimary);
    Color border = Mix(theme_.windowBg, theme_.dark ? Rgb(255, 255, 255) : Rgb(0, 0, 0), 0.12f);
    COLORREF borderColor = colorRef(border);

    DwmSetWindowAttribute(hwnd_, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(hwnd_, DWMWA_TEXT_COLOR, &text, sizeof(text));
    DwmSetWindowAttribute(hwnd_, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));
}

void App::Layout() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return;

    int margin = S(kMargin);
    contentX_ = margin;
    contentRight_ = rc.right - margin;
    int x0 = contentX_;
    int right = contentRight_;

    int y = S(18);
    rcHeaderIcon_ = {x0, y, x0 + S(36), y + S(36)};
    rcHeaderTitle_ = {x0 + S(46), y - S(2), right - S(132), y + S(20)};
    rcHeaderSub_ = {x0 + S(47), y + S(19), right - S(132), y + S(35)};
    rcStatusPill_ = {right - S(118), y + S(4), right, y + S(32)};
    rcDividerTop_ = {x0, y + S(50), right, y + S(51)};

    rcTabBar_ = {x0, rcDividerTop_.bottom + S(6), right, rcDividerTop_.bottom + S(6) + S(38)};
    rcTabRecord_ = {x0, rcTabBar_.top, x0 + S(84), rcTabBar_.bottom};
    rcTabScene_ = {x0 + S(84), rcTabBar_.top, x0 + S(84) + S(96), rcTabBar_.bottom};
    rcTabSettings_ = {rcTabScene_.right, rcTabBar_.top, rcTabScene_.right + S(104),
                      rcTabBar_.bottom};

    LayoutFooter();
    if (tab_ == Tab::Record) {
        LayoutRecord();
    } else if (tab_ == Tab::Scene) {
        LayoutScene();
    } else {
        LayoutSettings();
    }
}

void App::LayoutFooter() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int x0 = contentX_;
    int right = contentRight_;
    int bottom = rc.bottom - S(16);

    if (tab_ == Tab::Settings) {
        rcDone_ = {right - S(104), bottom - S(kButtonHeight), right, bottom};
        rcDividerBottom_ = {x0, bottom - S(kButtonHeight) - S(14), right,
                            bottom - S(kButtonHeight) - S(13)};
        rcStatus_ = {x0, rcDividerBottom_.top - S(24), right - S(120), rcDividerBottom_.top - S(6)};
    } else {
        rcStart_ = {right - S(176), bottom - S(kButtonHeight), right, bottom};
        rcOpenFolder_ = {rcStart_.left - S(8) - S(126), bottom - S(kButtonHeight),
                         rcStart_.left - S(8), bottom};
        rcStatus_ = {x0, rcStart_.top - S(24), right, rcStart_.top - S(6)};
        int divY = rcStatus_.top - S(8);
        rcDividerBottom_ = {x0, divY, right, divY + 1};
    }
}

void App::LayoutRecord() {
    int x0 = contentX_;
    int right = contentRight_;

    int top = rcTabBar_.bottom + S(18);
    rcSourceSeg_ = {x0, top, x0 + S(330), top + S(kControlHeight)};
    rcRefresh_ = {right - S(96), top, right, top + S(kControlHeight)};

    int headerTop = rcSourceSeg_.bottom + S(14);
    rcListHeader_ = {x0, headerTop, right, headerTop + S(18)};
    int listTop = rcListHeader_.bottom + S(6);

    int divY = rcDividerBottom_.top;
    int audioBottom = divY - S(14);
    rcAudioRow_ = {x0, audioBottom - S(kControlHeight), right, audioBottom};
    rcAudioSeg_ = {right - S(330), rcAudioRow_.top, right, rcAudioRow_.bottom};

    int listBottom = rcAudioRow_.top - S(14);
    rcList_ = {x0, listTop, right, std::max(listTop + S(60), listBottom)};
    rcSceneEdit_ = {right - S(150), rcList_.top + S(16), right - S(16), rcList_.top + S(16) + S(34)};
}

void App::LayoutScene() {
    int x0 = contentX_;
    int right = contentRight_;

    int y = rcTabBar_.bottom + S(18);
    rcSceneBgRow_ = {x0, y, right, y + S(kControlHeight)};
    rcSceneBgBox_ = {x0 + S(110), y, right - S(108), y + S(kControlHeight)};
    rcSceneBgBtn_ = {right - S(100), y, right, y + S(kControlHeight)};

    int contentBottom = rcDividerBottom_.top - S(14);
    int actionH = S(34);

    // Bottom action row: Clear / Add window / Remove layer, right aligned.
    rcSceneRemove_ = {right - S(132), contentBottom - actionH, right, contentBottom};
    rcSceneAdd_ = {rcSceneRemove_.left - S(8) - S(126), contentBottom - actionH,
                   rcSceneRemove_.left - S(8), contentBottom};
    rcSceneClear_ = {rcSceneAdd_.left - S(8) - S(96), contentBottom - actionH,
                     rcSceneAdd_.left - S(8), contentBottom};

    // Chroma key row: label + 4-segment control, layer audio switch on the right.
    int keyTop = contentBottom - actionH - S(10) - S(30);
    // Wide enough for the longest segment label ("Xanh dương").
    rcSceneKey_ = {x0, keyTop, x0 + S(440), keyTop + S(30)};
    rcSceneAudio_ = {right - S(150), keyTop, right, keyTop + S(30)};
    rcSceneTolerance_ = {};

    // Opacity row.
    int sliderTop = keyTop - S(10) - S(30);
    rcSceneOpacity_ = {x0 + S(110), sliderTop, right - S(56), sliderTop + S(30)};

    int canvasTop = rcSceneBgRow_.bottom + S(14);
    int canvasBottom = sliderTop - S(14);
    rcSceneCanvas_ = {x0, canvasTop, right, std::max(canvasTop + S(120), canvasBottom)};
    rcSceneChips_ = {};
    rcSceneInfo_ = {};

    // Letterboxed view of the composed scene inside the canvas card. Keeping the
    // background aspect ratio means normalized layer coordinates map 1:1 to the
    // pixels the user drags over.
    int pad = S(10);
    int availW = std::max(S(40), (int)(rcSceneCanvas_.right - rcSceneCanvas_.left) - pad * 2);
    int availH = std::max(S(30), (int)(rcSceneCanvas_.bottom - rcSceneCanvas_.top) - pad * 2);
    SIZE source = SceneAspectSize();
    float aspect = source.cy > 0 ? (float)source.cx / (float)source.cy : 16.0f / 9.0f;
    if (aspect < 0.2f || aspect > 8.0f) aspect = 16.0f / 9.0f;

    int viewW = availW;
    int viewH = (int)std::lround((float)viewW / aspect);
    if (viewH > availH) {
        viewH = availH;
        viewW = (int)std::lround((float)viewH * aspect);
    }
    int viewX = rcSceneCanvas_.left + ((rcSceneCanvas_.right - rcSceneCanvas_.left) - viewW) / 2;
    int viewY = rcSceneCanvas_.top + ((rcSceneCanvas_.bottom - rcSceneCanvas_.top) - viewH) / 2;
    sceneView_ = {viewX, viewY, viewX + viewW, viewY + viewH};
}

void App::LayoutSettings() {
    int x0 = contentX_;
    int right = contentRight_;
    int rowH = S(44);

    int y = rcTabBar_.bottom + S(18) + S(22);
    rcSetThemeRow_ = {x0, y, right, y + rowH};
    rcSetLangRow_ = {x0, rcSetThemeRow_.bottom, right, rcSetThemeRow_.bottom + rowH};
    y = rcSetLangRow_.bottom + S(18) + S(22);
    rcSetAudioRow_ = {x0, y, right, y + rowH};
    rcSetFpsRow_ = {x0, rcSetAudioRow_.bottom, right, rcSetAudioRow_.bottom + rowH};
    rcSetQualityRow_ = {x0, rcSetFpsRow_.bottom, right, rcSetFpsRow_.bottom + rowH};
    rcSetFolderRow_ = {x0, rcSetQualityRow_.bottom, right, rcSetQualityRow_.bottom + rowH};
    rcSetMinimizeRow_ = {x0, rcSetFolderRow_.bottom, right, rcSetFolderRow_.bottom + rowH};
    rcSetTrayRow_ = {x0, rcSetMinimizeRow_.bottom, right, rcSetMinimizeRow_.bottom + rowH};
    y = rcSetTrayRow_.bottom + S(18) + S(22);
    rcSetLogRow_ = {x0, y, right, y + rowH};

    rcThemeSeg_ = {right - S(246), rcSetThemeRow_.top + S(6), right, rcSetThemeRow_.bottom - S(6)};
    rcLangSeg_ = {right - S(206), rcSetLangRow_.top + S(6), right, rcSetLangRow_.bottom - S(6)};
    rcSetAudioSeg_ = {right - S(330), rcSetAudioRow_.top + S(6), right, rcSetAudioRow_.bottom - S(6)};
    rcSetFpsSeg_ = {right - S(146), rcSetFpsRow_.top + S(6), right, rcSetFpsRow_.bottom - S(6)};
    rcSetQualitySeg_ = {right - S(146), rcSetQualityRow_.top + S(6), right,
                        rcSetQualityRow_.bottom - S(6)};
    rcSetFolderBox_ = {x0 + S(160), rcSetFolderRow_.top + S(6), right - S(104),
                       rcSetFolderRow_.bottom - S(6)};
    rcSetFolderBtn_ = {right - S(96), rcSetFolderRow_.top + S(6), right,
                       rcSetFolderRow_.bottom - S(6)};
    rcSetToggle_ = {right - S(46), rcSetMinimizeRow_.top + S(10), right,
                    rcSetMinimizeRow_.top + S(34)};
    rcSetTrayToggle_ = {right - S(46), rcSetTrayRow_.top + S(10), right, rcSetTrayRow_.top + S(34)};
    rcSetLogBtn_ = {right - S(120), rcSetLogRow_.top + S(6), right, rcSetLogRow_.bottom - S(6)};
}

void App::Paint(Graphics& g) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.Clear(theme_.windowBg);

    PaintHeader(g);
    PaintTabs(g);
    PaintPage(g);
    PaintFooter(g);

    if (GetFocus() == hwnd_ && focused_ != UiId::None) {
        RECT rc = RectOf(focused_);
        if (rc.right > rc.left && rc.bottom > rc.top) DrawFocusRing(g, rc, S(kRadiusControl));
    }
}

void App::PaintPage(Graphics& g) {
    if (tab_ == Tab::Record)
        PaintRecord(g);
    else if (tab_ == Tab::Scene)
        PaintScene(g);
    else
        PaintSettings(g);

    // Page change: the new content fades in from the window background.
    float t = EaseOutCubic(std::clamp(pageT_, 0.0f, 1.0f));
    if (t < 0.999f) {
        RECT content{contentX_, rcTabBar_.bottom, contentRight_,
                     std::max(rcTabBar_.bottom, rcDividerBottom_.top)};
        SolidBrush veil(WithAlpha(theme_.windowBg, (BYTE)std::lround((1.0f - t) * 240.0f)));
        g.FillRectangle(&veil, ToRectF(content));
    }
}

void App::DrawCard(Graphics& g, const RECT& rc) {
    FillRound(g, rc, S(kRadiusCard), theme_.cardBg);
    StrokeRound(g, rc, S(kRadiusCard), theme_.cardStroke, S(1));
}

void App::DrawFocusRing(Graphics& g, const RECT& rc, int radius) {
    RECT ring = rc;
    InflateRect(&ring, -S(1), -S(1));
    StrokeRound(g, ring, radius + S(2), theme_.focus, S(2));
}

void App::DrawSegmented(Graphics& g, const RECT& container, const SegItem* items, int count,
                        int selected, bool enabled, int slot) {
    if (count <= 0) return;
    int radius = S(kRadiusControl);
    FillRound(g, container, radius, theme_.segmentBg);
    StrokeRound(g, container, radius, theme_.controlStroke, S(1));

    int width = container.right - container.left;
    float itemWidth = (float)width / (float)count;

    // The selection pill slides from the previous index to the new one.
    float pos = SegPos(slot, (float)selected);
    float pillLeft = (float)container.left + itemWidth * pos;
    RECT pill{(LONG)std::lround(pillLeft) + S(2), container.top + S(2),
              (LONG)std::lround(pillLeft + itemWidth) - S(2), container.bottom - S(2)};
    if (pill.right > pill.left) {
        FillRound(g, pill, radius - S(1), theme_.segmentSelected);
        StrokeRound(g, pill, radius - S(1), theme_.segmentSelectedStroke, S(1));
    }

    for (int i = 0; i < count; ++i) {
        int left = container.left + MulDiv(width, i, count);
        int right = (i == count - 1) ? container.right : container.left + MulDiv(width, i + 1, count);
        RECT item{left, container.top, right, container.bottom};
        bool isSelected = i == selected;
        bool hovered = enabled && hover_.id == items[i].id;
        if (hovered && !isSelected) {
            RECT fill = item;
            InflateRect(&fill, -S(2), -S(2));
            float t = HoverT(items[i].id);
            if (t > 0.01f) FillRound(g, fill, radius - S(1), WithAlpha(Mix(theme_.segmentBg,
                                                                          theme_.hover, 1.0f),
                                                                      (BYTE)std::lround(150.0f * t)));
        }
        Color color = !enabled ? theme_.textDisabled
                               : (isSelected ? theme_.textPrimary : theme_.textSecondary);
        DrawLabel(g, items[i].text, isSelected ? fontSmallStrong_.get() : fontSmall_.get(), color,
                  item, StringAlignmentCenter);
    }
}

void App::DrawOptionRow(Graphics& g, const RECT& row, const std::wstring& label,
                        const RECT& control, const std::wstring&) {
    RECT labelRect{row.left, row.top, control.left - S(14), row.bottom};
    DrawLabel(g, label, fontBody_.get(), theme_.textPrimary, labelRect);
}

void App::DrawSwitch(Graphics& g, const RECT& rc, bool on, bool enabled, float hover, int slot) {
    int h = rc.bottom - rc.top;
    int radius = h / 2;
    Color track = on ? theme_.accent : theme_.segmentBg;
    if (!enabled) track = Mix(track, theme_.windowBg, 0.5f);
    FillRound(g, rc, radius, track);
    StrokeRound(g, rc, radius, on ? WithAlpha(theme_.accent, 140) : theme_.controlStroke, S(1));

    int knob = h - S(6);
    int travel = rc.right - rc.left - S(6) - knob;
    float pos = SegPos(slot, on ? 1.0f : 0.0f);
    int cx = rc.left + S(3) + (int)std::lround((float)travel * std::clamp(pos, 0.0f, 1.0f));
    RECT knobRect{cx, rc.top + S(3), cx + knob, rc.bottom - S(3)};
    Color knobColor = enabled ? Rgb(255, 255, 255) : Rgb(235, 235, 235);
    if (hover > 0.01f && enabled) {
        SolidBrush glow(WithAlpha(Rgb(0, 0, 0), (BYTE)std::lround(20.0f * hover)));
        g.FillEllipse(&glow, knobRect.left - S(2), knobRect.top - S(3), knob + S(4),
                      knob + S(6));
    }
    FillRound(g, knobRect, knob / 2, knobColor);
}

void App::DrawSlider(Graphics& g, const RECT& rc, float value, bool enabled, float hover) {
    int cy = (rc.top + rc.bottom) / 2;
    int knob = S(14);
    int left = rc.left + knob / 2;
    int right = rc.right - knob / 2;
    Color trackColor = enabled ? theme_.segmentBg : WithAlpha(theme_.segmentBg, 120);
    RECT track{left, cy - S(2), right, cy + S(2)};
    FillRound(g, track, S(2), trackColor);

    value = std::clamp(value, 0.0f, 1.0f);
    int fillRight = left + (int)std::lround((float)(right - left) * value);
    RECT fill{left, cy - S(2), std::max(left + 1, fillRight), cy + S(2)};
    FillRound(g, fill, S(2), enabled ? theme_.accent : theme_.textDisabled);

    int cx = fillRight;
    if (hover > 0.0f && enabled) {
        SolidBrush glow(WithAlpha(theme_.accent, (BYTE)std::lround(60.0f * hover)));
        g.FillEllipse(&glow, cx - knob / 2 - S(3), cy - knob / 2 - S(3), knob + S(6),
                      knob + S(6));
    }
    SolidBrush knobBrush(enabled ? (hover > 0.5f ? theme_.accentHover : theme_.accent)
                                 : theme_.textDisabled);
    g.FillEllipse(&knobBrush, cx - knob / 2, cy - knob / 2, knob, knob);
    SolidBrush ring(Rgb(255, 255, 255));
    g.FillEllipse(&ring, cx - S(3), cy - S(3), S(6), S(6));
}

void App::StartAnimations() {
    if (!lastAnimMs_) lastAnimMs_ = GetTickCount64();
    SetTimer(hwnd_, kTimerAnim, 16, nullptr);
}

bool App::AnimationsActive() const {
    if (themeT_ < 1.0f || pageT_ < 1.0f) return true;
    for (int i = 0; i < SegCount; ++i) {
        if (segInit_[i] && std::fabs(segAnim_[i] - segTarget_[i]) > 0.001f) return true;
    }
    for (const auto& entry : hoverAnim_) {
        if (entry.second > 0.01f) return true;
    }
    return false;
}

void App::TickAnimations() {
    UINT64 now = GetTickCount64();
    float dt = lastAnimMs_ ? (float)(now - lastAnimMs_) / 1000.0f : 0.016f;
    lastAnimMs_ = now;
    dt = std::clamp(dt, 0.001f, 0.08f);
    animDt_ = dt;

    bool active = false;

    if (themeT_ < 1.0f) {
        themeT_ = std::min(1.0f, themeT_ + dt / 0.22f);
        theme_ = LerpTheme(themeFrom_, themeTo_, EaseOutCubic(themeT_));
        if (themeT_ >= 1.0f) ApplyDwmAttributes();
        active = true;
    }

    if (pageT_ < 1.0f) {
        pageT_ = std::min(1.0f, pageT_ + dt / 0.16f);
        active = true;
    }

    // Hover fades: every control eases toward 1 while hovered and back to 0.
    int target = (int)hover_.id;
    if (target != (int)UiId::None && hoverAnim_.find(target) == hoverAnim_.end())
        hoverAnim_[target] = 0.0f;
    for (auto& entry : hoverAnim_) {
        float goal = (entry.first == target) ? 1.0f : 0.0f;
        float& v = entry.second;
        if (v < goal)
            v = std::min(goal, v + dt * 9.0f);
        else if (v > goal)
            v = std::max(goal, v - dt * 7.0f);
        if (v > 0.01f || goal > 0.0f) active = true;
    }
    for (auto it = hoverAnim_.begin(); it != hoverAnim_.end();) {
        if (it->second <= 0.005f && it->first != target)
            it = hoverAnim_.erase(it);
        else
            ++it;
    }

    // Segment pills and switch knobs glide to their new position.
    for (int i = 0; i < SegCount; ++i) {
        if (!segInit_[i]) continue;
        float& pos = segAnim_[i];
        float delta = segTarget_[i] - pos;
        if (std::fabs(delta) < 0.001f) {
            pos = segTarget_[i];
        } else {
            pos += delta * std::min(1.0f, dt * 14.0f);
            active = true;
        }
    }

    if (!active) KillTimer(hwnd_, kTimerAnim);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

float App::HoverT(UiId id) const {
    auto it = hoverAnim_.find((int)id);
    if (it == hoverAnim_.end()) return hover_.id == id ? 0.0f : 0.0f;
    return it->second;
}

float App::SegPos(int slot, float target) {
    if (slot < 0 || slot >= SegCount) return target;
    if (!segInit_[slot]) {
        segInit_[slot] = true;
        segAnim_[slot] = target;
        segTarget_[slot] = target;
        return target;
    }
    segTarget_[slot] = target;
    return segAnim_[slot];
}

void App::DrawPrimaryButton(Graphics& g, const RECT& rc, const std::wstring& text,
                            const wchar_t* glyph, bool enabled, bool hovered, bool danger) {
    Color fill = danger ? theme_.danger : theme_.accent;
    if (!enabled)
        fill = Mix(fill, theme_.windowBg, 0.40f);
    else if (hovered)
        fill = danger ? theme_.dangerHover : theme_.accentHover;
    FillRound(g, rc, S(kRadiusButton), fill);

    Color color = danger ? Rgb(255, 255, 255) : theme_.onAccent;
    if (!enabled) color = WithAlpha(color, 160);

    float textWidth = TextBounds(g, text, fontButton_.get()).Width;
    float group = (glyph ? S(15) + S(8) : 0.0f) + textWidth;
    float x = rc.left + ((rc.right - rc.left) - group) / 2.0f;
    if (glyph) {
        RECT iconRect{(LONG)x, rc.top, (LONG)(x + S(15)), rc.bottom};
        DrawLabel(g, glyph, fontIconSmall_.get(), color, iconRect, StringAlignmentCenter);
        x += S(15) + S(8);
    }
    RECT textRect{(LONG)x, rc.top, rc.right - S(8), rc.bottom};
    DrawLabel(g, text, fontButton_.get(), color, textRect);
}

void App::DrawSecondaryButton(Graphics& g, const RECT& rc, const std::wstring& text,
                              const wchar_t* glyph, bool enabled, bool hovered) {
    Color fill = (enabled && hovered) ? theme_.controlBgHover : theme_.controlBg;
    FillRound(g, rc, S(kRadiusButton), fill);
    StrokeRound(g, rc, S(kRadiusButton),
                (enabled && hovered) ? theme_.controlStrokeHover : theme_.controlStroke, S(1));

    Color color = enabled ? theme_.textPrimary : theme_.textDisabled;
    float textWidth = TextBounds(g, text, fontSmallStrong_.get()).Width;
    float group = (glyph ? S(15) + S(6) : 0.0f) + textWidth;
    float x = rc.left + ((rc.right - rc.left) - group) / 2.0f;
    if (glyph) {
        RECT iconRect{(LONG)x, rc.top, (LONG)(x + S(15)), rc.bottom};
        DrawLabel(g, glyph, fontIconSmall_.get(), color, iconRect, StringAlignmentCenter);
        x += S(15) + S(6);
    }
    RECT textRect{(LONG)x, rc.top, rc.right - S(8), rc.bottom};
    DrawLabel(g, text, fontSmallStrong_.get(), color, textRect);
}

void App::PaintHeader(Graphics& g) {
    if (appIcon_) {
        g.DrawImage(appIcon_.get(),
                    RectF((REAL)rcHeaderIcon_.left, (REAL)rcHeaderIcon_.top,
                          (REAL)(rcHeaderIcon_.right - rcHeaderIcon_.left),
                          (REAL)(rcHeaderIcon_.bottom - rcHeaderIcon_.top)));
    }

    DrawLabel(g, kWindowTitle, fontTitle_.get(), theme_.textPrimary, rcHeaderTitle_);
    DrawLabel(g, L().subtitle, fontSubtitle_.get(), theme_.textSecondary, rcHeaderSub_);

    FillRound(g, rcStatusPill_, (rcStatusPill_.bottom - rcStatusPill_.top) / 2,
              theme_.dark ? Color(16, 255, 255, 255) : Color(10, 0, 0, 0));
    StrokeRound(g, rcStatusPill_, (rcStatusPill_.bottom - rcStatusPill_.top) / 2,
                theme_.cardStroke, S(1));

    Color dot = theme_.success;
    bool showDot = true;
    std::wstring text = L().ready;
    if (recording_) {
        if (paused_) {
            dot = theme_.warning;
            text = L().paused;
        } else {
            dot = theme_.danger;
            showDot = blinkOn_;
            text = FormatString(L"%s %s", L().rec, FormatDuration(recorder_.ElapsedMs()).c_str());
        }
    } else if (starting_) {
        dot = theme_.warning;
        text = L().starting;
    } else if (stopping_) {
        dot = theme_.warning;
        text = L().saving;
    }

    int cy = (rcStatusPill_.top + rcStatusPill_.bottom) / 2;
    int cx = rcStatusPill_.left + S(14);
    if (showDot) {
        int r = S(4);
        SolidBrush dotBrush(dot);
        g.FillEllipse(&dotBrush, cx - r, cy - r, r * 2, r * 2);
    }
    RECT textRect{cx + S(10), rcStatusPill_.top, rcStatusPill_.right - S(10), rcStatusPill_.bottom};
    DrawLabel(g, text, recording_ ? fontSmallStrong_.get() : fontSmall_.get(),
              recording_ ? theme_.textPrimary : theme_.textSecondary, textRect);

    SolidBrush divider(theme_.divider);
    g.FillRectangle(&divider, rcDividerTop_.left, rcDividerTop_.top,
                    rcDividerTop_.right - rcDividerTop_.left, 1);
}

void App::PaintTabs(Graphics& g) {
    struct TabPaint {
        RECT rc;
        const wchar_t* text;
        bool selected;
        UiId id;
    };
    TabPaint tabs[3] = {
        {rcTabRecord_, L().tabRecord, tab_ == Tab::Record, UiId::TabRecord},
        {rcTabScene_, L().tabScene, tab_ == Tab::Scene, UiId::TabScene},
        {rcTabSettings_, L().tabSettings, tab_ == Tab::Settings, UiId::TabSettings},
    };

    for (const TabPaint& tab : tabs) {
        float fade = HoverT(tab.id);
        Color color = tab.selected ? theme_.textPrimary
                                   : (fade > 0.0f ? Mix(theme_.textSecondary,
                                                        theme_.textPrimary, fade)
                                                  : theme_.textSecondary);
        if (fade > 0.01f && !tab.selected) {
            RECT hover = tab.rc;
            InflateRect(&hover, -S(4), -S(6));
            FillRound(g, hover, S(6), WithAlpha(theme_.hover, (BYTE)std::lround(120.0f * fade)));
        }
        DrawLabel(g, tab.text, fontTab_.get(), color, tab.rc, StringAlignmentCenter);
        if (tab.selected) {
            float width = TextBounds(g, tab.text, fontTab_.get()).Width + S(20);
            width = std::max(width, (float)S(24));
            float cx = (tab.rc.left + tab.rc.right) / 2.0f;
            RECT bar{(LONG)(cx - width / 2.0f), tab.rc.bottom - S(6), (LONG)(cx + width / 2.0f),
                     tab.rc.bottom - S(3)};
            FillRound(g, bar, S(2), theme_.accent);
        }
    }

    SolidBrush divider(theme_.divider);
    g.FillRectangle(&divider, rcTabBar_.left, rcTabBar_.bottom, rcTabBar_.right - rcTabBar_.left,
                    1);
}

void App::PaintRecord(Graphics& g) {
    SegItem source[3] = {
        {L().sourceScreen, UiId::SourceScreen},
        {L().sourceWindow, UiId::SourceWindow},
        {L().sourceScene, UiId::SourceScene},
    };
    int sourceIndex = sceneMode_ ? 2 : (screenMode_ ? 0 : 1);
    DrawSegmented(g, rcSourceSeg_, source, 3, sourceIndex, !recording_, SegSource);

    if (!screenMode_ && !sceneMode_) {
        bool enabled = !recording_;
        float hover = HoverT(UiId::Refresh);
        if (hover > 0.01f) FillRound(g, rcRefresh_, S(kRadiusControl),
                                     WithAlpha(theme_.hover, (BYTE)std::lround(180.0f * hover)));
        Color color = enabled ? (hover > 0.5f ? theme_.textPrimary : theme_.textSecondary)
                              : theme_.textDisabled;
        std::wstring label = L().refresh;
        float textWidth = TextBounds(g, label, fontSmallStrong_.get()).Width;
        float group = S(15) + S(6) + textWidth;
        float x = rcRefresh_.left + ((rcRefresh_.right - rcRefresh_.left) - group) / 2.0f;
        RECT iconRect{(LONG)x, rcRefresh_.top, (LONG)(x + S(15)), rcRefresh_.bottom};
        DrawLabel(g, kGlyphRefresh, fontIconSmall_.get(), color, iconRect, StringAlignmentCenter);
        RECT textRect{(LONG)(x + S(21)), rcRefresh_.top, rcRefresh_.right, rcRefresh_.bottom};
        DrawLabel(g, label, fontSmallStrong_.get(), color, textRect);
    }

    int count = sceneMode_ ? (int)scene_.layers.size() : ItemCount();
    std::wstring header;
    if (sceneMode_)
        header = FormatString(L().sceneSummaryFmt, count, SceneBackgroundName().c_str());
    else if (screenMode_)
        header = FormatString(L().monitorsFmt, (int)monitors_.size());
    else
        header = FormatString(L().windowsFmt, (int)windows_.size());
    DrawLabel(g, header, fontSmall_.get(), theme_.textSecondary, rcListHeader_);

    SIZE target = TargetSize();
    std::wstring hint;
    if (target.cx > 0 && target.cy > 0) {
        UINT width = (UINT)target.cx & ~1u;
        UINT height = (UINT)target.cy & ~1u;
        UINT bitrate =
            Recorder::ComputeBitrate(width, height, (UINT)fps_, highQuality_ ? Quality::High
                                                                             : Quality::Standard);
        hint = FormatString(L().targetFmt, width, height, bitrate / 1000000);
    } else {
        hint = L().noTarget;
    }
    RECT hintRect{rcListHeader_.left + S(140), rcListHeader_.top, rcListHeader_.right,
                  rcListHeader_.bottom};
    DrawLabel(g, hint, fontSmall_.get(), theme_.textTertiary, hintRect, StringAlignmentFar);

    DrawCard(g, rcList_);

    int cy = (rcList_.top + rcList_.bottom) / 2;
    if (count == 0) {
        if (sceneMode_) {
            RECT title{rcList_.left + S(24), cy - S(40), rcList_.right - S(24), cy - S(4)};
            RECT hint2{rcList_.left + S(24), cy, rcList_.right - S(24), cy + S(28)};
            DrawLabel(g, scene_.HasBackground() ? L().sceneEmpty : L().sceneNoBg,
                      fontBody_.get(), theme_.textSecondary, title, StringAlignmentCenter,
                      StringTrimmingEllipsisCharacter, true);
            DrawLabel(g, L().sceneHint, fontSmall_.get(), theme_.textTertiary, hint2,
                      StringAlignmentCenter);
        } else if (screenMode_) {
            RECT rc{rcList_.left + S(20), cy - S(10), rcList_.right - S(20), cy + S(10)};
            DrawLabel(g, L().noMonitors, fontBody_.get(), theme_.textSecondary, rc,
                      StringAlignmentCenter);
        } else {
            RECT title{rcList_.left + S(20), cy - S(22), rcList_.right - S(20), cy};
            RECT hint2{rcList_.left + S(20), cy, rcList_.right - S(20), cy + S(22)};
            DrawLabel(g, L().noWindows, fontBody_.get(), theme_.textSecondary, title,
                      StringAlignmentCenter);
            DrawLabel(g, L().noWindowsHint, fontSmall_.get(), theme_.textTertiary, hint2,
                      StringAlignmentCenter);
        }
    } else {
        int visible = VisibleRows();
        int scrollMax = std::max(0, count - visible);
        listScroll_ = std::clamp(listScroll_, 0, scrollMax);

        int rowH = S(kRowHeight);
        int rowTop = rcList_.top + S(4);
        int rowRight = rcList_.right - S(12);

        g.SetClip(RectF((REAL)rcList_.left, (REAL)rcList_.top, (REAL)(rcList_.right - rcList_.left),
                        (REAL)(rcList_.bottom - rcList_.top)));

        for (int i = listScroll_; i < std::min(count, listScroll_ + visible); ++i) {
            int index = i - listScroll_;
            RECT row{rcList_.left + S(4), rowTop + index * rowH, rowRight,
                     rowTop + index * rowH + rowH - S(2)};

            bool selected = sceneMode_
                                ? (i == selectedLayer_)
                                : (screenMode_ ? (i == selectedMonitor_)
                                               : (windows_[i].hwnd == selectedWindow_));
            bool hovered = hover_.id == UiId::List && hover_.row == i && !recording_;

            if (selected) {
                FillRound(g, row, S(6), theme_.accentSubtle);
                StrokeRound(g, row, S(6), theme_.accentBorder, S(1));
            } else if (hovered) {
                FillRound(g, row, S(6), theme_.hover);
            }

            int iconSize = S(26);
            int iconX = row.left + S(11);
            int iconY = (row.top + row.bottom) / 2 - iconSize / 2;
            RECT iconRect{iconX, iconY, iconX + iconSize, iconY + iconSize};

            std::wstring title;
            std::wstring subtitle;
            if (sceneMode_) {
                const SceneLayer& layer = scene_.layers[i];
                title = layer.title;
                subtitle = FormatString(L"%s · %d%%",
                                        layer.key == 0 ? L().keyOff
                                                       : (layer.key == 1 ? L().keyGreen
                                                                         : (layer.key == 2
                                                                                ? L().keyMagenta
                                                                                : L().keyBlue)),
                                        (int)std::lround(layer.opacity * 100.0f));
                if (layer.audio) subtitle += std::wstring(L"  ·  ") + L().sceneAudioOn;
                DrawLabel(g, kGlyphLayers, fontIconLarge_.get(),
                          selected ? theme_.accent : theme_.textSecondary, iconRect,
                          StringAlignmentCenter);
            } else if (screenMode_) {
                const MonitorEntry& monitor = monitors_[i];
                title = monitor.name;
                if (lang_ == Lang::En && title.rfind(L"Màn hình", 0) == 0)
                    title = L"Display" + title.substr(8);
                subtitle = FormatString(L"%d × %d", monitor.rect.right - monitor.rect.left,
                                        monitor.rect.bottom - monitor.rect.top);
                if (monitor.refreshRate > 1)
                    subtitle += FormatString(L"  ·  %u Hz", monitor.refreshRate);
                if (monitor.primary) subtitle += std::wstring(L"  ·  ") + L().primaryMonitor;
                DrawLabel(g, kGlyphMonitor, fontIconLarge_.get(),
                          selected ? theme_.accent : theme_.textSecondary, iconRect,
                          StringAlignmentCenter);
            } else {
                const AppWindow& window = windows_[i];
                title = window.title;
                subtitle = window.process;
                if (window.icon) {
                    g.DrawImage(window.icon.get(),
                                RectF((REAL)iconX, (REAL)iconY, (REAL)iconSize, (REAL)iconSize));
                } else {
                    FillRound(g, iconRect, S(6), theme_.hover);
                    std::wstring letter = window.process.empty() ? L"?" : window.process.substr(0, 1);
                    if (!letter.empty() && letter[0] >= L'a' && letter[0] <= L'z')
                        letter[0] = (wchar_t)(letter[0] - L'a' + L'A');
                    DrawLabel(g, letter, fontSmallStrong_.get(), theme_.textSecondary, iconRect,
                              StringAlignmentCenter);
                }
            }

            RECT titleRect{row.left + S(48), row.top + S(5), row.right - S(34), row.top + S(28)};
            RECT subRect{row.left + S(48), row.top + S(26), row.right - S(34), row.top + S(44)};
            Color rowTitle = recording_ ? theme_.textSecondary : theme_.textPrimary;
            Color rowSub = recording_ ? theme_.textTertiary : theme_.textSecondary;
            DrawLabel(g, title, selected ? fontBodyStrong_.get() : fontBody_.get(), rowTitle,
                      titleRect);
            DrawLabel(g, subtitle, fontSmall_.get(), rowSub, subRect);

            if (selected) {
                RECT check{row.right - S(28), row.top, row.right - S(8), row.bottom};
                DrawLabel(g, kGlyphCheck, fontIconSmall_.get(), theme_.accent, check,
                          StringAlignmentCenter);
            }
        }
        g.ResetClip();

        if (count > visible) {
            int trackTop = rcList_.top + S(8);
            int trackBottom = rcList_.bottom - S(8);
            int trackHeight = trackBottom - trackTop;
            int thumbHeight = std::max(S(24), trackHeight * visible / count);
            int available = std::max(1, trackHeight - thumbHeight);
            int thumbTop = trackTop + (scrollMax > 0 ? available * listScroll_ / scrollMax : 0);
            RECT track{rcList_.right - S(8), trackTop, rcList_.right - S(5), trackBottom};
            FillRound(g, track, S(2), Color(0, 0, 0, 0));
            RECT thumb{track.left, thumbTop, track.right, thumbTop + thumbHeight};
            FillRound(g, thumb, S(2), WithAlpha(theme_.textTertiary, 150));
        }
    }

    if (sceneMode_) {
        DrawSecondaryButton(g, rcSceneEdit_, L().sceneEdit, kGlyphEdit, !recording_,
                            HoverT(UiId::SceneEdit) > 0.2f && !recording_);
    }

    RECT audioLabel{rcAudioRow_.left, rcAudioRow_.top, rcAudioRow_.left + S(90), rcAudioRow_.bottom};
    DrawLabel(g, L().audio, fontBody_.get(),
              recording_ ? theme_.textDisabled : theme_.textPrimary, audioLabel);

    int audioCount = AudioOptionCount();
    SegItem audio[4];
    for (int i = 0; i < audioCount; ++i) {
        audio[i] = AudioSegmentItem(i);
    }
    DrawSegmented(g, rcAudioSeg_, audio, audioCount, AudioSelectedIndex(), !recording_, SegAudio);
}

void App::PaintScene(Graphics& g) {
    bool enabled = !recording_ && !stopping_;

    // Background picker row.
    RECT bgLabel{rcSceneBgRow_.left, rcSceneBgRow_.top, rcSceneBgBox_.left - S(12),
                 rcSceneBgRow_.bottom};
    DrawLabel(g, L().sceneBg, fontBody_.get(), theme_.textPrimary, bgLabel);

    bool bgHover = hover_.id == UiId::SceneBgBox;
    FillRound(g, rcSceneBgBox_, S(kRadiusControl), theme_.controlBg);
    StrokeRound(g, rcSceneBgBox_, S(kRadiusControl),
                bgHover ? theme_.controlStrokeHover : theme_.controlStroke, S(1));
    RECT bgGlyph{rcSceneBgBox_.left + S(10), rcSceneBgBox_.top, rcSceneBgBox_.left + S(30),
                 rcSceneBgBox_.bottom};
    DrawLabel(g, scene_.monitorBackground ? kGlyphMonitor : kGlyphWindow, fontIconSmall_.get(),
              theme_.textSecondary, bgGlyph, StringAlignmentCenter);
    RECT bgText{rcSceneBgBox_.left + S(35), rcSceneBgBox_.top, rcSceneBgBox_.right - S(10),
                rcSceneBgBox_.bottom};
    DrawLabel(g, SceneBackgroundName(), fontSmall_.get(),
              scene_.HasBackground() ? theme_.textSecondary : theme_.textTertiary, bgText,
              StringAlignmentNear, StringTrimmingEllipsisPath);
    DrawSecondaryButton(g, rcSceneBgBtn_, L().change, nullptr, enabled,
                        enabled && HoverT(UiId::SceneBgBox) > 0.2f);

    // Composed scene preview.
    FillRound(g, rcSceneCanvas_, S(kRadiusCard), Rgb(8, 8, 10));
    StrokeRound(g, rcSceneCanvas_, S(kRadiusCard), theme_.cardStroke, S(1));
    PaintSceneCanvas(g);

    RECT hint{rcSceneCanvas_.left + S(12), rcSceneCanvas_.bottom - S(22),
              rcSceneCanvas_.right - S(12), rcSceneCanvas_.bottom - S(4)};
    if (!scene_.HasBackground())
        DrawLabel(g, L().sceneNoBg, fontSmall_.get(), theme_.textTertiary, hint,
                  StringAlignmentCenter);
    else if (!scene_.layers.empty())
        DrawLabel(g, L().sceneHint, fontSmall_.get(), theme_.textTertiary, hint,
                  StringAlignmentCenter);

    const SceneLayer* layer = selectedLayer_ >= 0 && selectedLayer_ < (int)scene_.layers.size()
                                  ? &scene_.layers[selectedLayer_]
                                  : nullptr;
    bool hasLayer = layer != nullptr;

    // Opacity of the selected layer.
    RECT opLabel{contentX_, rcSceneOpacity_.top, rcSceneOpacity_.left - S(12),
                 rcSceneOpacity_.bottom};
    DrawLabel(g, L().sceneOpacity, fontBody_.get(),
              hasLayer ? theme_.textPrimary : theme_.textDisabled, opLabel);
    DrawSlider(g, rcSceneOpacity_, hasLayer ? layer->opacity : 0.0f, enabled && hasLayer,
               HoverT(UiId::SceneOpacity));
    RECT opValue{rcSceneOpacity_.right + S(8), rcSceneOpacity_.top, rcSceneOpacity_.right + S(54),
                 rcSceneOpacity_.bottom};
    DrawLabel(g,
              hasLayer ? FormatString(L"%d%%", (int)std::lround(layer->opacity * 100.0f)) : L"—",
              fontSmall_.get(), theme_.textTertiary, opValue);

    // Chroma key of the selected layer.
    RECT keyLabel{rcSceneKey_.left, rcSceneKey_.top, rcSceneKey_.left + S(86),
                  rcSceneKey_.bottom};
    DrawLabel(g, L().sceneKey, fontBody_.get(),
              hasLayer ? theme_.textPrimary : theme_.textDisabled, keyLabel);
    RECT keySeg{rcSceneKey_.left + S(92), rcSceneKey_.top, rcSceneKey_.right, rcSceneKey_.bottom};
    SegItem keys[4] = {
        {L().keyOff, UiId::SceneKey},
        {L().keyGreen, UiId::SceneKey},
        {L().keyMagenta, UiId::SceneKey},
        {L().keyBlue, UiId::SceneKey},
    };
    DrawSegmented(g, keySeg, keys, 4, hasLayer ? std::clamp(layer->key, 0, 3) : 0,
                  enabled && hasLayer, SegSceneKey);

    // Per-layer audio switch.
    RECT audioLabel{rcSceneAudio_.left, rcSceneAudio_.top, rcSceneAudio_.right - S(50),
                    rcSceneAudio_.bottom};
    DrawLabel(g, L().sceneAudio, fontBody_.get(),
              hasLayer ? theme_.textPrimary : theme_.textDisabled, audioLabel);
    RECT audioSwitch{rcSceneAudio_.right - S(44), rcSceneAudio_.top + S(2),
                     rcSceneAudio_.right, rcSceneAudio_.top + S(26)};
    DrawSwitch(g, audioSwitch, hasLayer && layer->audio, enabled && hasLayer,
               HoverT(UiId::SceneAudio), SegSceneAudio);

    // Layer count + bottom actions.
    RECT countRect{contentX_, rcSceneClear_.top, rcSceneClear_.left - S(12),
                   rcSceneClear_.bottom};
    DrawLabel(g, FormatString(L().sceneLayersFmt, (int)scene_.layers.size()), fontSmall_.get(),
              theme_.textSecondary, countRect);
    DrawSecondaryButton(g, rcSceneClear_, L().sceneClear, kGlyphDelete,
                        enabled && !scene_.layers.empty(), HoverT(UiId::SceneClear) > 0.2f);
    DrawSecondaryButton(g, rcSceneAdd_, L().sceneAdd, kGlyphAdd, enabled,
                        HoverT(UiId::SceneAdd) > 0.2f);
    DrawSecondaryButton(g, rcSceneRemove_, L().sceneRemove, kGlyphDelete, enabled && hasLayer,
                        HoverT(UiId::SceneRemove) > 0.2f);
}

void App::PaintSceneCanvas(Graphics& g) {
    if (sceneView_.right <= sceneView_.left || sceneView_.bottom <= sceneView_.top) return;

    g.SetClip(RectF((REAL)rcSceneCanvas_.left, (REAL)rcSceneCanvas_.top,
                    (REAL)(rcSceneCanvas_.right - rcSceneCanvas_.left),
                    (REAL)(rcSceneCanvas_.bottom - rcSceneCanvas_.top)));

    {
        std::lock_guard<std::mutex> lock(previewFrameMutex_);
        if (previewBitmap_) {
            g.DrawImage(previewBitmap_.get(), ToRectF(sceneView_));
        } else {
            RectF view = ToRectF(sceneView_);
            LinearGradientBrush gradient(view, Rgb(48, 40, 78), Rgb(15, 15, 21),
                                         LinearGradientModeBackwardDiagonal);
            g.FillRectangle(&gradient, view);
            if (demoMode_) {
                DrawLabel(g, SceneBackgroundName(), fontBodyStrong_.get(),
                          WithAlpha(Rgb(255, 255, 255), 130), sceneView_,
                          StringAlignmentCenter);
            } else {
                DrawLabel(g, scene_.HasBackground() ? L().starting : L().sceneNoBg,
                          fontSmall_.get(), theme_.textTertiary, sceneView_,
                          StringAlignmentCenter);
            }
        }
    }

    for (int i = 0; i < (int)scene_.layers.size(); ++i) {
        RECT rc = LayerRectOnCanvas(scene_.layers[i]);
        if (rc.right <= rc.left || rc.bottom <= rc.top) continue;
        bool selected = i == selectedLayer_;
        StrokeRound(g, rc, S(3), selected ? theme_.accent : WithAlpha(Rgb(255, 255, 255), 110),
                    S(selected ? 2 : 1));
        if (!selected) continue;

        std::wstring title = scene_.layers[i].title;
        float width = TextBounds(g, title, fontSmallStrong_.get()).Width + S(12);
        width = std::min(width, (float)(rc.right - rc.left));
        RECT chip{rc.left, rc.top - S(20), rc.left + (LONG)std::lround(width), rc.top - S(2)};
        FillRound(g, chip, S(3), theme_.accent);
        RECT chipText = chip;
        chipText.left += S(6);
        DrawLabel(g, title, fontSmallStrong_.get(), theme_.onAccent, chipText);

        int size = S(9);
        POINT corners[4] = {{rc.left, rc.top}, {rc.right, rc.top}, {rc.right, rc.bottom},
                            {rc.left, rc.bottom}};
        for (const POINT& p : corners) {
            RECT h{p.x - size / 2, p.y - size / 2, p.x - size / 2 + size, p.y - size / 2 + size};
            FillRound(g, h, S(2), Rgb(255, 255, 255));
            StrokeRound(g, h, S(2), theme_.accent, S(1));
        }
    }
    g.ResetClip();
}

void App::PaintSettings(Graphics& g) {
    auto section = [&](const RECT& row, const wchar_t* label) {
        RECT rc{row.left, row.top - S(22), row.right, row.top - S(4)};
        DrawLabel(g, label, fontSection_.get(), theme_.textSecondary, rc);
    };
    section(rcSetThemeRow_, L().sectionAppearance);
    section(rcSetAudioRow_, L().sectionRecording);
    section(rcSetLogRow_, L().sectionAbout);

    SegItem themeItems[3] = {
        {L().themeSystem, UiId::SetThemeSystem},
        {L().themeLight, UiId::SetThemeLight},
        {L().themeDark, UiId::SetThemeDark},
    };
    int themeIndex = themeMode_ == ThemeMode::System ? 0 : (themeMode_ == ThemeMode::Light ? 1 : 2);
    DrawOptionRow(g, rcSetThemeRow_, L().theme, rcThemeSeg_);
    DrawSegmented(g, rcThemeSeg_, themeItems, 3, themeIndex, true, SegTheme);

    SegItem langItems[2] = {
        {L().languageVi, UiId::SetLangVi},
        {L().languageEn, UiId::SetLangEn},
    };
    DrawOptionRow(g, rcSetLangRow_, L().language, rcLangSeg_);
    DrawSegmented(g, rcLangSeg_, langItems, 2, lang_ == Lang::En ? 1 : 0, true, SegLang);

    SegItem audioItems[3];
    int audioCount = screenMode_ ? 2 : 3;
    if (screenMode_) {
        audioItems[0] = {L().audioSystem, UiId::AudioSystem};
        audioItems[1] = {L().audioNone, UiId::AudioNone};
    } else {
        audioItems[0] = {L().audioApp, UiId::AudioApp};
        audioItems[1] = {L().audioSystem, UiId::AudioSystem};
        audioItems[2] = {L().audioNone, UiId::AudioNone};
    }
    int audioSelected = screenMode_ ? (audioMode_ == 2 ? 1 : 0) : std::min(audioMode_, 2);
    DrawOptionRow(g, rcSetAudioRow_, L().audio, rcSetAudioSeg_);
    DrawSegmented(g, rcSetAudioSeg_, audioItems, audioCount, audioSelected, !recording_,
                  SegSettingsAudio);

    SegItem fpsItems[2] = {
        {L"30 FPS", UiId::Fps30},
        {L"60 FPS", UiId::Fps60},
    };
    DrawOptionRow(g, rcSetFpsRow_, L().frameRate, rcSetFpsSeg_);
    DrawSegmented(g, rcSetFpsSeg_, fpsItems, 2, fps_ == 60 ? 1 : 0, !recording_, SegFps);

    SegItem qualityItems[2] = {
        {L().qualityStandard, UiId::QualityStandard},
        {L().qualityHigh, UiId::QualityHigh},
    };
    DrawOptionRow(g, rcSetQualityRow_, L().quality, rcSetQualitySeg_);
    DrawSegmented(g, rcSetQualitySeg_, qualityItems, 2, highQuality_ ? 1 : 0, !recording_,
                  SegQuality);

    RECT folderLabel{rcSetFolderRow_.left, rcSetFolderRow_.top, rcSetFolderBox_.left - S(14),
                     rcSetFolderRow_.bottom};
    DrawLabel(g, L().saveFolder, fontBody_.get(), theme_.textPrimary, folderLabel);

    bool folderHover = hover_.id == UiId::Folder;
    FillRound(g, rcSetFolderBox_, S(kRadiusControl), theme_.controlBg);
    StrokeRound(g, rcSetFolderBox_, S(kRadiusControl),
                folderHover ? theme_.controlStrokeHover : theme_.controlStroke, S(1));
    RECT folderGlyph{rcSetFolderBox_.left + S(10), rcSetFolderBox_.top,
                     rcSetFolderBox_.left + S(28), rcSetFolderBox_.bottom};
    DrawLabel(g, kGlyphFolder, fontIconSmall_.get(), theme_.textSecondary, folderGlyph,
              StringAlignmentCenter);
    RECT folderText{rcSetFolderBox_.left + S(33), rcSetFolderBox_.top, rcSetFolderBox_.right - S(10),
                    rcSetFolderBox_.bottom};
    DrawLabel(g, folder_, fontSmall_.get(), theme_.textSecondary, folderText, StringAlignmentNear,
              StringTrimmingEllipsisPath);

    DrawSecondaryButton(g, rcSetFolderBtn_, L().change, nullptr, true, folderHover);

    RECT minLabel{rcSetMinimizeRow_.left, rcSetMinimizeRow_.top, rcSetToggle_.left - S(14),
                  rcSetMinimizeRow_.top + S(24)};
    DrawLabel(g, L().minimizeOnStart, fontBody_.get(), theme_.textPrimary, minLabel);
    RECT minHint{rcSetMinimizeRow_.left, rcSetMinimizeRow_.top + S(22), rcSetToggle_.left - S(14),
                 rcSetMinimizeRow_.bottom - S(2)};
    DrawLabel(g, L().minimizeHint, fontSmall_.get(), theme_.textTertiary, minHint);
    DrawSwitch(g, rcSetToggle_, minimizeOnStart_, true, HoverT(UiId::MinimizeToggle),
               SegSwitchMinimize);

    RECT trayLabel{rcSetTrayRow_.left, rcSetTrayRow_.top, rcSetTrayToggle_.left - S(14),
                   rcSetTrayRow_.top + S(24)};
    DrawLabel(g, L().closeToTray, fontBody_.get(), theme_.textPrimary, trayLabel);
    RECT trayHint{rcSetTrayRow_.left, rcSetTrayRow_.top + S(22), rcSetTrayToggle_.left - S(14),
                  rcSetTrayRow_.bottom - S(2)};
    DrawLabel(g, L().closeToTrayHint, fontSmall_.get(), theme_.textTertiary, trayHint);
    DrawSwitch(g, rcSetTrayToggle_, closeToTray_, true, HoverT(UiId::TrayToggle), SegSwitchTray);

    RECT versionRect{rcSetLogRow_.left, rcSetLogRow_.top, rcSetLogBtn_.left - S(14),
                     rcSetLogRow_.top + S(22)};
    DrawLabel(g, FormatString(L().versionFmt, kVersion), fontBodyStrong_.get(), theme_.textPrimary,
              versionRect);
    RECT hotkeyRect{rcSetLogRow_.left, rcSetLogRow_.top + S(20), rcSetLogBtn_.left - S(14),
                    rcSetLogRow_.bottom - S(2)};
    DrawLabel(g, L().hotkeyInfo, fontSmall_.get(), theme_.textTertiary, hotkeyRect);
    DrawSecondaryButton(g, rcSetLogBtn_, L().openLog, kGlyphDocument, true,
                        HoverT(UiId::OpenLog) > 0.2f);
}

void App::PaintFooter(Graphics& g) {
    SolidBrush divider(theme_.divider);
    g.FillRectangle(&divider, rcDividerBottom_.left, rcDividerBottom_.top,
                    rcDividerBottom_.right - rcDividerBottom_.left, 1);

    if (tab_ == Tab::Record || tab_ == Tab::Scene) {
        int statusCy = (rcStatus_.top + rcStatus_.bottom) / 2;
        RECT statusRect = rcStatus_;
        Color statusColor = theme_.textSecondary;
        if (recording_) {
            bool showDot = paused_ || blinkOn_;
            if (showDot) {
                int r = S(3);
                SolidBrush dot(paused_ ? theme_.warning : theme_.danger);
                g.FillEllipse(&dot, rcStatus_.left + S(1), statusCy - r, r * 2, r * 2);
            }
            statusRect.left += S(14);
            statusColor = theme_.textPrimary;
        } else if (stopping_) {
            statusColor = theme_.textPrimary;
        }
        DrawLabel(g, statusText_, fontStatus_.get(), statusColor, statusRect);

        bool openEnabled = !recording_ && !stopping_ && !folder_.empty();
        DrawSecondaryButton(g, rcOpenFolder_, L().openFolder, kGlyphFolder, openEnabled,
                            openEnabled && HoverT(UiId::OpenFolder) > 0.2f);

        if (starting_) {
            DrawPrimaryButton(g, rcStart_, L().startingButton, nullptr, false, false, false);
        } else if (stopping_) {
            DrawPrimaryButton(g, rcStart_, L().savingButton, nullptr, false, false, false);
        } else if (recording_) {
            DrawPrimaryButton(g, rcStart_, L().stop, kGlyphStop, true,
                              HoverT(UiId::Start) > 0.2f, true);
        } else {
            DrawPrimaryButton(g, rcStart_, L().start, kGlyphPlay, true,
                              HoverT(UiId::Start) > 0.2f, false);
        }
    } else {
        DrawPrimaryButton(g, rcDone_, L().done, nullptr, true, HoverT(UiId::Done) > 0.2f, false);
    }
}

void App::EnsureBackbuffer(HDC reference, int width, int height) {
    if (memDC_ && memWidth_ == width && memHeight_ == height) return;
    if (memDC_) {
        if (memOld_) SelectObject(memDC_, memOld_);
        if (memBmp_) DeleteObject(memBmp_);
        DeleteDC(memDC_);
        memDC_ = nullptr;
        memBmp_ = nullptr;
        memOld_ = nullptr;
    }
    memDC_ = CreateCompatibleDC(reference);
    if (!memDC_) return;
    memBmp_ = CreateCompatibleBitmap(reference, width, height);
    if (!memBmp_) {
        DeleteDC(memDC_);
        memDC_ = nullptr;
        return;
    }
    memOld_ = SelectObject(memDC_, memBmp_);
    memWidth_ = width;
    memHeight_ = height;
}

void App::LoadSettings() {
    std::wstring defaultFolder = GetDefaultRecordDir();
    wchar_t buffer[MAX_PATH * 2]{};
    GetPrivateProfileStringW(L"general", L"folder", defaultFolder.c_str(), buffer,
                             (DWORD)_countof(buffer), settingsPath_.c_str());
    folder_ = buffer;
    if (folder_.empty() || !DirectoryWritable(folder_)) {
        folder_ = defaultFolder;
        settingsDirty_ = true;
    }

    screenMode_ = GetPrivateProfileIntW(L"general", L"screenMode", 0, settingsPath_.c_str()) != 0;
    sceneMode_ = GetPrivateProfileIntW(L"general", L"sceneMode", 0, settingsPath_.c_str()) != 0;
    if (sceneMode_) screenMode_ = false;
    closeToTray_ = GetPrivateProfileIntW(L"ui", L"closeToTray", 1, settingsPath_.c_str()) != 0;
    audioMode_ = GetPrivateProfileIntW(L"general", L"audioMode", 0, settingsPath_.c_str());
    if (audioMode_ < 0 || audioMode_ > 2) audioMode_ = 0;
    fps_ = GetPrivateProfileIntW(L"general", L"fps", 60, settingsPath_.c_str());
    if (fps_ != 30 && fps_ != 60) fps_ = 60;
    highQuality_ =
        GetPrivateProfileIntW(L"general", L"highQuality", 1, settingsPath_.c_str()) != 0;
    selectedMonitor_ = GetPrivateProfileIntW(L"general", L"monitor", 0, settingsPath_.c_str());
    minimizeOnStart_ =
        GetPrivateProfileIntW(L"general", L"minimizeOnStart", 1, settingsPath_.c_str()) != 0;

    int themeValue = GetPrivateProfileIntW(L"ui", L"theme", 0, settingsPath_.c_str());
    themeMode_ = themeValue == 1 ? ThemeMode::Light
                                 : (themeValue == 2 ? ThemeMode::Dark : ThemeMode::System);

    LANGID systemLang = GetUserDefaultUILanguage();
    const wchar_t* defaultLang = PRIMARYLANGID(systemLang) == LANG_VIETNAMESE ? L"vi" : L"en";
    wchar_t lang[16]{};
    GetPrivateProfileStringW(L"ui", L"language", defaultLang, lang, (DWORD)_countof(lang),
                             settingsPath_.c_str());
    lang_ = _wcsicmp(lang, L"en") == 0 ? Lang::En : Lang::Vi;

    if (screenMode_ && audioMode_ == 0) audioMode_ = 1;
}

void App::SaveSettings() {
    if (!settingsLoaded_ || settingsPath_.empty()) return;
    WritePrivateProfileStringW(L"general", L"folder", folder_.c_str(), settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"screenMode", screenMode_ ? L"1" : L"0",
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"audioMode", std::to_wstring(audioMode_).c_str(),
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"fps", std::to_wstring(fps_).c_str(),
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"highQuality", highQuality_ ? L"1" : L"0",
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"monitor", std::to_wstring(selectedMonitor_).c_str(),
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"minimizeOnStart", minimizeOnStart_ ? L"1" : L"0",
                               settingsPath_.c_str());

    int themeValue = themeMode_ == ThemeMode::Light ? 1 : (themeMode_ == ThemeMode::Dark ? 2 : 0);
    WritePrivateProfileStringW(L"ui", L"theme", std::to_wstring(themeValue).c_str(),
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"ui", L"language", lang_ == Lang::En ? L"en" : L"vi",
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"ui", L"closeToTray", closeToTray_ ? L"1" : L"0",
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"sceneMode", sceneMode_ ? L"1" : L"0",
                               settingsPath_.c_str());
    SaveScene();
}

// ---- Custom scene ---------------------------------------------------------

void App::LoadScene() {
    if (settingsPath_.empty()) return;
    auto get = [this](const wchar_t* key, const wchar_t* fallback, std::wstring* out) {
        wchar_t buffer[1024]{};
        GetPrivateProfileStringW(L"scene", key, fallback, buffer, (DWORD)_countof(buffer),
                                 settingsPath_.c_str());
        *out = buffer;
    };
    auto getInt = [this](const wchar_t* key, int fallback) {
        return (int)GetPrivateProfileIntW(L"scene", key, (UINT)fallback, settingsPath_.c_str());
    };
    auto getFloat = [&](const wchar_t* key, float fallback) {
        std::wstring value;
        get(key, L"", &value);
        if (value.empty()) return fallback;
        return (float)_wtof(value.c_str());
    };

    scene_ = SceneConfig{};
    scene_.monitorBackground = getInt(L"monitor", 1) != 0;
    scene_.monitorIndex = std::max(0, getInt(L"monitorIndex", 0));

    std::wstring value;
    get(L"bgHwnd", L"0", &value);
    HWND bg = (HWND)(uintptr_t)wcstoull(value.c_str(), nullptr, 0);
    int bgPid = getInt(L"bgPid", 0);
    if (!scene_.monitorBackground && bg && IsWindow(bg)) {
        DWORD pid = 0;
        GetWindowThreadProcessId(bg, &pid);
        if (bgPid == 0 || (int)pid == bgPid) {
            scene_.hwndBackground = bg;
            get(L"bgName", L"", &scene_.backgroundName);
        } else {
            scene_.monitorBackground = true;
        }
    } else if (!scene_.monitorBackground) {
        scene_.monitorBackground = true;
    }

    int count = std::clamp(getInt(L"count", 0), 0, 8);
    scene_.layers.clear();
    for (int i = 0; i < count; ++i) {
        SceneLayer layer;
        std::wstring key;
        key = FormatString(L"l%dHwnd", i);
        get(key.c_str(), L"0", &value);
        layer.hwnd = (HWND)(uintptr_t)wcstoull(value.c_str(), nullptr, 0);
        key = FormatString(L"l%dPid", i);
        layer.pid = (DWORD)std::max(0, getInt(key.c_str(), 0));
        if (!layer.hwnd || !IsWindow(layer.hwnd)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(layer.hwnd, &pid);
        if (layer.pid != 0 && pid != layer.pid) continue;  // handle reuse

        key = FormatString(L"l%dProcess", i);
        get(key.c_str(), L"", &layer.process);
        // The title changes over time and INI files are ANSI, so a non-Latin
        // title cannot round-trip; read it from the window instead.
        wchar_t title[512]{};
        GetWindowTextW(layer.hwnd, title, (int)_countof(title));
        layer.title = title;
        key = FormatString(L"l%dX", i);
        layer.rect.x = getFloat(key.c_str(), layer.rect.x);
        key = FormatString(L"l%dY", i);
        layer.rect.y = getFloat(key.c_str(), layer.rect.y);
        key = FormatString(L"l%dW", i);
        layer.rect.w = getFloat(key.c_str(), layer.rect.w);
        key = FormatString(L"l%dH", i);
        layer.rect.h = getFloat(key.c_str(), layer.rect.h);
        key = FormatString(L"l%dAspect", i);
        layer.aspect = getFloat(key.c_str(), layer.aspect);
        key = FormatString(L"l%dOpacity", i);
        layer.opacity = std::clamp(getFloat(key.c_str(), 1.0f), 0.05f, 1.0f);
        key = FormatString(L"l%dKey", i);
        layer.key = std::clamp(getInt(key.c_str(), 0), 0, 3);
        key = FormatString(L"l%dTolerance", i);
        layer.tolerance = std::clamp(getFloat(key.c_str(), 0.30f), 0.02f, 0.9f);
        key = FormatString(L"l%dAudio", i);
        layer.audio = getInt(key.c_str(), 1) != 0;
        scene_.layers.push_back(std::move(layer));
    }
    selectedLayer_ = scene_.layers.empty() ? -1 : 0;
}

void App::SaveScene() const {
    if (settingsPath_.empty()) return;
    auto put = [this](const std::wstring& key, const std::wstring& value) {
        WritePrivateProfileStringW(L"scene", key.c_str(), value.c_str(), settingsPath_.c_str());
    };
    put(L"monitor", scene_.monitorBackground ? L"1" : L"0");
    put(L"monitorIndex", std::to_wstring(scene_.monitorIndex));
    put(L"bgHwnd",
        FormatString(L"0x%llx", (unsigned long long)(uintptr_t)scene_.hwndBackground));
    DWORD bgPid = 0;
    if (scene_.hwndBackground) GetWindowThreadProcessId(scene_.hwndBackground, &bgPid);
    put(L"bgPid", std::to_wstring((int)bgPid));
    put(L"bgName", scene_.backgroundName);
    put(L"count", std::to_wstring(scene_.layers.size()));
    for (size_t i = 0; i < scene_.layers.size(); ++i) {
        const SceneLayer& layer = scene_.layers[i];
        std::wstring p = L"l" + std::to_wstring(i);
        put(p + L"Hwnd", FormatString(L"0x%llx", (unsigned long long)(uintptr_t)layer.hwnd));
        put(p + L"Pid", std::to_wstring((int)layer.pid));
        put(p + L"Process", layer.process);
        put(p + L"X", FormatString(L"%.4f", (double)layer.rect.x));
        put(p + L"Y", FormatString(L"%.4f", (double)layer.rect.y));
        put(p + L"W", FormatString(L"%.4f", (double)layer.rect.w));
        put(p + L"H", FormatString(L"%.4f", (double)layer.rect.h));
        put(p + L"Aspect", FormatString(L"%.4f", (double)layer.aspect));
        put(p + L"Opacity", FormatString(L"%.3f", (double)layer.opacity));
        put(p + L"Key", std::to_wstring(layer.key));
        put(p + L"Tolerance", FormatString(L"%.3f", (double)layer.tolerance));
        put(p + L"Audio", layer.audio ? L"1" : L"0");
    }
}

std::wstring App::SceneBackgroundName() const {
    if (!scene_.HasBackground()) return L().sceneNoBg;
    if (scene_.monitorBackground) {
        if (scene_.monitorIndex >= 0 && scene_.monitorIndex < (int)monitors_.size()) {
            std::wstring name = monitors_[scene_.monitorIndex].name;
            if (lang_ == Lang::En && name.rfind(L"Màn hình", 0) == 0)
                name = L"Display" + name.substr(8);
            return name;
        }
        return FormatString(L"Monitor %d", scene_.monitorIndex + 1);
    }
    if (!scene_.backgroundName.empty()) return scene_.backgroundName;
    if (scene_.hwndBackground) {
        wchar_t title[512]{};
        GetWindowTextW(scene_.hwndBackground, title, (int)_countof(title));
        if (title[0]) return title;
    }
    return L().sceneNoBg;
}

SIZE App::SceneAspectSize() const {
    SIZE size{1920, 1080};
    if (scene_.monitorBackground) {
        if (scene_.monitorIndex >= 0 && scene_.monitorIndex < (int)monitors_.size()) {
            const RECT& rc = monitors_[scene_.monitorIndex].rect;
            if (rc.right > rc.left && rc.bottom > rc.top) {
                size.cx = rc.right - rc.left;
                size.cy = rc.bottom - rc.top;
            }
        }
    } else if (scene_.hwndBackground && IsWindow(scene_.hwndBackground)) {
        RECT rc{};
        if (GetWindowRect(scene_.hwndBackground, &rc)) {
            if (rc.right > rc.left && rc.bottom > rc.top) {
                size.cx = rc.right - rc.left;
                size.cy = rc.bottom - rc.top;
            }
        }
    }
    return size;
}

int App::SelectedLayerIndex() const {
    if (scene_.layers.empty()) return -1;
    return std::clamp(selectedLayer_, 0, (int)scene_.layers.size() - 1);
}

RECT App::LayerRectOnCanvas(const SceneLayer& layer) const {
    int width = sceneView_.right - sceneView_.left;
    int height = sceneView_.bottom - sceneView_.top;
    if (width <= 0 || height <= 0) return RECT{};
    RECT rc{};
    rc.left = sceneView_.left + (LONG)std::lround((double)layer.rect.x * width);
    rc.top = sceneView_.top + (LONG)std::lround((double)layer.rect.y * height);
    rc.right = rc.left + (LONG)std::lround((double)layer.rect.w * width);
    rc.bottom = rc.top + (LONG)std::lround((double)layer.rect.h * height);
    return rc;
}

RECT App::LayerHandle(int index, int corner) const {
    if (index < 0 || index >= (int)scene_.layers.size()) return RECT{};
    RECT rc = LayerRectOnCanvas(scene_.layers[index]);
    POINT p{};
    switch (corner) {
    case 0: p = {rc.left, rc.top}; break;
    case 1: p = {rc.right, rc.top}; break;
    case 2: p = {rc.right, rc.bottom}; break;
    default: p = {rc.left, rc.bottom}; break;
    }
    int half = S(7);
    return RECT{p.x - half, p.y - half, p.x + half, p.y + half};
}

void App::ApplyLayerDrag(POINT pt) {
    if (dragLayer_ < 0 || dragLayer_ >= (int)scene_.layers.size() || dragMode_ == 0) return;
    int width = dragStartCanvas_.right - dragStartCanvas_.left;
    int height = dragStartCanvas_.bottom - dragStartCanvas_.top;
    if (width <= 0 || height <= 0) return;

    float dx = (float)(pt.x - dragStartPt_.x) / (float)width;
    float dy = (float)(pt.y - dragStartPt_.y) / (float)height;
    NormRect rect = dragStartRect_;

    if (dragMode_ == 1) {
        rect.x += dx;
        rect.y += dy;
        rect.x = std::clamp(rect.x, 0.02f - rect.w, 0.98f);
        rect.y = std::clamp(rect.y, 0.02f - rect.h, 0.98f);
    } else {
        float left = rect.x;
        float top = rect.y;
        float right = rect.x + rect.w;
        float bottom = rect.y + rect.h;
        if (dragMode_ == 2 || dragMode_ == 5) left += dx;
        if (dragMode_ == 3 || dragMode_ == 4) right += dx;
        if (dragMode_ == 2 || dragMode_ == 3) top += dy;
        if (dragMode_ == 4 || dragMode_ == 5) bottom += dy;
        float minSize = 0.06f;
        rect.x = std::min(left, right);
        rect.y = std::min(top, bottom);
        rect.w = std::max(minSize, std::fabs(right - left));
        rect.h = std::max(minSize, std::fabs(bottom - top));
    }

    scene_.layers[dragLayer_].rect = rect;
    PushSceneToRecorder();
    InvalidateRect(hwnd_, &rcSceneCanvas_, FALSE);
}

void App::PushSceneToRecorder() {
    {
        std::lock_guard<std::mutex> lock(previewSceneMutex_);
        previewScene_ = scene_;
    }
    if (recording_ && recorder_.IsRecording()) recorder_.UpdateScene(scene_);
}

void App::ChooseSceneBackground() {
    if (recording_ || stopping_) return;
    auto monitors = EnumerateMonitors();
    auto windows = EnumerateAppWindows(hwnd_);

    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    std::vector<UINT> commandIds;
    UINT nextId = 1;
    for (size_t i = 0; i < monitors.size() && i < 16; ++i) {
        std::wstring name = monitors[i].name;
        if (lang_ == Lang::En && name.rfind(L"Màn hình", 0) == 0)
            name = L"Display" + name.substr(8);
        AppendMenuW(menu, MF_STRING, nextId, name.c_str());
        commandIds.push_back(nextId++);
    }
    if (!monitors.empty() && !windows.empty()) AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    for (size_t i = 0; i < windows.size() && i < 200; ++i) {
        std::wstring title = windows[i].title;
        if (title.empty()) title = windows[i].process;
        if (title.empty()) continue;
        if (title.size() > 70) title = title.substr(0, 69) + L"…";
        if (!windows[i].process.empty()) title += L"  (" + windows[i].process + L")";
        AppendMenuW(menu, MF_STRING, nextId, title.c_str());
        commandIds.push_back(nextId++);
    }

    RECT anchor = rcSceneBgBtn_;
    MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN,
                                  anchor.left, anchor.bottom, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    if (cmd <= 0) return;

    if (cmd <= (int)monitors.size()) {
        scene_.monitorBackground = true;
        scene_.monitorIndex = cmd - 1;
        scene_.hwndBackground = nullptr;
        std::wstring name = monitors[cmd - 1].name;
        if (lang_ == Lang::En && name.rfind(L"Màn hình", 0) == 0)
            name = L"Display" + name.substr(8);
        scene_.backgroundName = name;
    } else {
        int index = cmd - (int)monitors.size() - 1;
        if (index < 0 || index >= (int)windows.size()) return;
        const AppWindow& window = windows[index];
        scene_.monitorBackground = false;
        scene_.hwndBackground = window.hwnd;
        scene_.backgroundName = window.title;
        scene_.layers.erase(std::remove_if(scene_.layers.begin(), scene_.layers.end(),
                                           [&](const SceneLayer& layer) {
                                               return layer.hwnd == window.hwnd;
                                           }),
                            scene_.layers.end());
    }
    SaveScene();
    Layout();
    UpdatePreview(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::AddSceneLayer() {
    if (recording_ || stopping_) return;
    auto windows = EnumerateAppWindows(hwnd_);
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    std::vector<AppWindow> choices;
    UINT nextId = 1;
    for (const auto& window : windows) {
        if (window.hwnd == scene_.hwndBackground) continue;
        bool already = false;
        for (const auto& layer : scene_.layers) {
            if (layer.hwnd == window.hwnd) already = true;
        }
        if (already) continue;
        std::wstring title = window.title;
        if (title.empty()) title = window.process;
        if (title.empty()) continue;
        if (title.size() > 70) title = title.substr(0, 69) + L"…";
        if (!window.process.empty()) title += L"  (" + window.process + L")";
        AppendMenuW(menu, MF_STRING, nextId, title.c_str());
        choices.push_back(window);
        ++nextId;
    }
    if (choices.empty()) {
        DestroyMenu(menu);
        MessageBoxW(hwnd_, L().noWindows, kWindowTitle, MB_OK | MB_ICONINFORMATION);
        return;
    }

    RECT anchor = rcSceneAdd_;
    MapWindowPoints(hwnd_, nullptr, reinterpret_cast<POINT*>(&anchor), 2);
    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN,
                                  anchor.left, anchor.top, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd_, WM_NULL, 0, 0);
    if (cmd <= 0) return;

    const AppWindow& window = choices[cmd - 1];
    SceneLayer layer;
    layer.hwnd = window.hwnd;
    layer.pid = window.pid;
    layer.process = window.process;
    layer.title = window.title;

    RECT wr{};
    if (GetWindowRect(window.hwnd, &wr) && wr.right > wr.left && wr.bottom > wr.top)
        layer.aspect = (float)(wr.right - wr.left) / (float)(wr.bottom - wr.top);
    if (layer.aspect < 0.1f || layer.aspect > 10.0f) layer.aspect = 16.0f / 9.0f;

    SIZE canvas = SceneAspectSize();
    float canvasAspect = canvas.cy > 0 ? (float)canvas.cx / (float)canvas.cy : 16.0f / 9.0f;
    float w = 0.30f;
    float h = std::clamp(w * canvasAspect / layer.aspect, 0.06f, 0.9f);
    layer.rect = NormRect{0.97f - w, 0.97f - h, w, h};

    scene_.layers.push_back(layer);
    selectedLayer_ = (int)scene_.layers.size() - 1;
    SaveScene();
    UpdatePreview(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::RemoveSelectedLayer() {
    if (recording_ || stopping_) return;
    int index = SelectedLayerIndex();
    if (index < 0) return;
    scene_.layers.erase(scene_.layers.begin() + index);
    selectedLayer_ = scene_.layers.empty() ? -1 : std::min(index, (int)scene_.layers.size() - 1);
    SaveScene();
    UpdatePreview(true);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

// ---- Live scene preview ---------------------------------------------------

void App::UpdatePreview(bool force) {
    if (recording_ || stopping_ || !scene_.HasBackground()) {
        StopPreview();
        return;
    }
    {
        std::lock_guard<std::mutex> lock(previewSceneMutex_);
        previewScene_ = scene_;
    }
    if (!previewRunning_) {
        StartPreview();
    } else if (force) {
        previewGeneration_.fetch_add(1);
    }
}

void App::StartPreview() {
    if (previewRunning_) return;
    if (previewThread_.joinable()) previewThread_.join();
    previewRunning_ = true;
    previewPostMs_ = 0;
    previewThread_ = std::thread([this] { PreviewLoop(); });
}

void App::RestartPreview() {
    if (!previewRunning_)
        StartPreview();
    else
        previewGeneration_.fetch_add(1);
}

void App::PreviewLoop() {
    winrt::init_apartment(winrt::apartment_type::multi_threaded);
    HRESULT init = previewD3d_.Initialize();
    if (FAILED(init)) {
        LogLine(L"Scene preview: device init failed: %ls", HResultToString(init).c_str());
        previewRunning_ = false;
        return;
    }

    constexpr UINT kPreviewFps = 20;
    constexpr UINT kPreviewMaxWidth = 480;

    UINT generation = 0;
    bool ready = false;
    int failures = 0;

    while (previewRunning_) {
        SceneConfig config;
        {
            std::lock_guard<std::mutex> lock(previewSceneMutex_);
            config = previewScene_;
        }
        if (!config.HasBackground()) {
            {
                std::lock_guard<std::mutex> lock(previewMutex_);
                if (ready) {
                    previewPipeline_.Stop();
                    ready = false;
                }
            }
            Sleep(150);
            continue;
        }
        if (ready && generation != previewGeneration_.load()) {
            std::lock_guard<std::mutex> lock(previewMutex_);
            previewPipeline_.Stop();
            ready = false;
        }
        if (!ready) {
            generation = previewGeneration_.load();
            HRESULT hr = E_FAIL;
            {
                std::lock_guard<std::mutex> lock(previewMutex_);
                hr = previewPipeline_.Prepare(previewD3d_, config, kPreviewMaxWidth);
                if (SUCCEEDED(hr)) {
                    hr = previewPipeline_.Begin(kPreviewFps, [this](SceneComposer&, LONGLONG) {
                        UINT64 now = GetTickCount64();
                        UINT64 last = previewPostMs_.load();
                        if (last && now - last < 45) return;
                        UINT width = 0, height = 0;
                        std::vector<BYTE> pixels;
                        if (!previewPipeline_.Readback(&pixels, &width, &height) || width == 0 ||
                            height == 0)
                            return;
                        std::lock_guard<std::mutex> lock(previewFrameMutex_);
                        previewPixels_ = std::move(pixels);
                        previewWidth_ = width;
                        previewHeight_ = height;
                        auto bitmap = std::make_unique<Bitmap>(
                            (INT)width, (INT)height, (INT)(width * 4), PixelFormat32bppARGB,
                            previewPixels_.data());
                        if (bitmap->GetLastStatus() == Ok)
                            previewBitmap_ = std::move(bitmap);
                        else
                            previewBitmap_.reset();
                        previewPostMs_ = now;
                        PostMessageW(hwnd_, WM_EC_PREVIEW_FRAME, 0, 0);
                    });
                }
                if (FAILED(hr)) previewPipeline_.Stop();
            }
            if (SUCCEEDED(hr)) {
                ready = true;
                failures = 0;
                LogLine(L"Scene preview started (%ux%u)", previewPipeline_.OutputWidth(),
                        previewPipeline_.OutputHeight());
            } else {
                ++failures;
                LogLine(L"Scene preview start failed: %ls", HResultToString(hr).c_str());
                Sleep(failures > 4 ? 4000 : 600);
            }
            continue;
        }
        {
            std::lock_guard<std::mutex> lock(previewMutex_);
            if (!previewPipeline_.IsRunning())
                ready = false;
            else
                previewPipeline_.UpdateConfig(config);
        }
        Sleep(80);
    }

    {
        std::lock_guard<std::mutex> lock(previewMutex_);
        previewPipeline_.Stop();
    }
    previewD3d_.Reset();
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex_);
        previewBitmap_.reset();
        previewPixels_.clear();
        previewWidth_ = previewHeight_ = 0;
    }
    previewPostMs_ = 0;
}

void App::StopPreview() {
    previewRunning_ = false;
    if (previewThread_.joinable()) previewThread_.join();
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex_);
        previewBitmap_.reset();
        previewPixels_.clear();
        previewWidth_ = previewHeight_ = 0;
    }
    previewPostMs_ = 0;
}

// ---- Notification area ----------------------------------------------------

void App::CreateTray() {
    if (trayAdded_) return;
    if (!trayIcon_) {
        trayIcon_ = (HICON)LoadImageW(instance_, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16,
                                      LR_DEFAULTCOLOR);
        if (trayIcon_)
            trayIconOwned_ = true;
        else
            trayIcon_ = LoadIconW(nullptr, IDI_APPLICATION);
    }
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = WM_EC_TRAY;
    nid.hIcon = trayIcon_;
    wcscpy_s(nid.szTip, kWindowTitle);
    if (Shell_NotifyIconW(NIM_ADD, &nid)) {
        trayAdded_ = true;
        nid.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &nid);
    }
}

void App::DestroyTray() {
    if (trayAdded_) {
        NOTIFYICONDATAW nid{};
        nid.cbSize = sizeof(nid);
        nid.hWnd = hwnd_;
        nid.uID = kTrayId;
        Shell_NotifyIconW(NIM_DELETE, &nid);
        trayAdded_ = false;
    }
    if (trayIcon_ && trayIconOwned_) DestroyIcon(trayIcon_);
    trayIcon_ = nullptr;
    trayIconOwned_ = false;
}

void App::UpdateTrayTip() {
    if (!trayAdded_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    if (recording_) {
        std::wstring tip = FormatString(L"EasyCapture — REC %s",
                                        FormatDuration(recorder_.ElapsedMs()).c_str());
        wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    } else {
        wcscpy_s(nid.szTip, kWindowTitle);
    }
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void App::HideToTray(bool balloon) {
    if (!trayAdded_) CreateTray();
    ShowWindow(hwnd_, SW_HIDE);
    if (!trayAdded_ || !balloon || trayBalloonShown_) return;
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_INFO;
    wcsncpy_s(nid.szInfoTitle, L().trayBalloonTitle, _TRUNCATE);
    wcsncpy_s(nid.szInfo, L().trayBalloonText, _TRUNCATE);
    nid.dwInfoFlags = NIIF_INFO;
    if (Shell_NotifyIconW(NIM_MODIFY, &nid)) trayBalloonShown_ = true;
}

void App::ShowFromTray() {
    if (IsIconic(hwnd_))
        ShowWindow(hwnd_, SW_RESTORE);
    else
        ShowWindow(hwnd_, SW_SHOW);
    minimizedByUs_ = false;
    SetForegroundWindow(hwnd_);
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::ShowTrayMenu(POINT pt) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kTrayShow, L().trayShow);
    AppendMenuW(menu, MF_STRING, kTrayRecord,
                recording_ ? L().trayStop : L().trayStart);
    if (recording_)
        AppendMenuW(menu, MF_STRING, kTrayPause, paused_ ? L().trayResume : L().trayPause);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayFolder, L().trayFolder);
    AppendMenuW(menu, MF_STRING, kTraySettings, L().tabSettings);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, kTrayExit, L().trayExit);

    SetForegroundWindow(hwnd_);
    int cmd = (int)TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_LEFTALIGN, pt.x,
                                  pt.y, 0, hwnd_, nullptr);
    DestroyMenu(menu);
    PostMessageW(hwnd_, WM_NULL, 0, 0);

    switch (cmd) {
    case kTrayShow:
        ShowFromTray();
        break;
    case kTrayRecord:
        ShowFromTray();
        ToggleRecording();
        break;
    case kTrayPause:
        TogglePause();
        break;
    case kTrayFolder:
        ShowFromTray();
        OpenOutputFolder(!lastFile_.empty());
        break;
    case kTraySettings:
        ShowFromTray();
        if (tab_ != Tab::Settings) {
            tab_ = Tab::Settings;
            OnTabChanged();
        }
        break;
    case kTrayExit:
        ExitApplication();
        break;
    default:
        break;
    }
}

void App::ExitApplication() {
    exitRequested_ = true;
    if (stopping_) {
        closeRequested_ = true;
        return;
    }
    if (recording_) {
        closeRequested_ = true;
        StopRecording();
        return;
    }
    DestroyWindow(hwnd_);
}

bool App::RefreshWindowsOnly() {
    auto list = EnumerateAppWindows(hwnd_);
    bool changed = list.size() != windows_.size();
    if (!changed) {
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].hwnd != windows_[i].hwnd || list[i].title != windows_[i].title) {
                changed = true;
                break;
            }
        }
    }
    if (!changed) return false;

    HWND previous = selectedWindow_;
    windows_ = std::move(list);
    selectedWindow_ = nullptr;
    for (const auto& window : windows_) {
        if (window.hwnd == previous) {
            selectedWindow_ = previous;
            break;
        }
    }
    if (!selectedWindow_ && !windows_.empty()) selectedWindow_ = windows_.front().hwnd;
    int maxScroll = std::max(0, ItemCount() - VisibleRows());
    listScroll_ = std::clamp(listScroll_, 0, maxScroll);
    InvalidateRect(hwnd_, &rcList_, FALSE);
    InvalidateRect(hwnd_, &rcListHeader_, FALSE);
    return true;
}

void App::RefreshSources(bool force) {
    monitors_ = EnumerateMonitors();
    if (selectedMonitor_ >= (int)monitors_.size()) selectedMonitor_ = 0;
    if (!screenMode_) {
        auto list = EnumerateAppWindows(hwnd_);
        bool changed = force || list.size() != windows_.size();
        if (!changed) {
            for (size_t i = 0; i < list.size(); ++i) {
                if (list[i].hwnd != windows_[i].hwnd || list[i].title != windows_[i].title) {
                    changed = true;
                    break;
                }
            }
        }
        if (changed) {
            HWND previous = selectedWindow_;
            windows_ = std::move(list);
            selectedWindow_ = nullptr;
            for (const auto& window : windows_) {
                if (window.hwnd == previous) {
                    selectedWindow_ = previous;
                    break;
                }
            }
        }
    }
    EnsureSelection();
}

void App::EnsureSelection() {
    if (sceneMode_) {
        selectedLayer_ = scene_.layers.empty()
                             ? -1
                             : std::clamp(selectedLayer_ < 0 ? 0 : selectedLayer_, 0,
                                          (int)scene_.layers.size() - 1);
        return;
    }
    if (screenMode_) {
        if (selectedMonitor_ < 0 || selectedMonitor_ >= (int)monitors_.size()) selectedMonitor_ = 0;
    } else {
        bool found = false;
        for (const auto& window : windows_) {
            if (window.hwnd == selectedWindow_) {
                found = true;
                break;
            }
        }
        if (!found) selectedWindow_ = windows_.empty() ? nullptr : windows_.front().hwnd;
    }
}

void App::SetupDemoData() {
    // Neutral, made-up sources so the README screenshots never expose the
    // window titles of whoever generated them.
    auto makeIcon = [](const Color& bg, const wchar_t* letter) {
        auto bitmap = std::make_shared<Bitmap>(64, 64, PixelFormat32bppARGB);
        Graphics g(bitmap.get());
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.Clear(Color(0, 0, 0, 0));
        FillRound(g, RectF(0, 0, 64, 64), 14.0f, bg);
        FontFamily family(L"Segoe UI");
        Font font(&family, 34.0f, FontStyleBold, UnitPixel);
        SolidBrush brush(Rgb(255, 255, 255));
        StringFormat format;
        format.SetAlignment(StringAlignmentCenter);
        format.SetLineAlignment(StringAlignmentCenter);
        g.DrawString(letter, -1, &font, RectF(0, 0, 64, 64), &format, &brush);
        return bitmap;
    };

    struct DemoWindow {
        const wchar_t* title;
        const wchar_t* process;
        Color color;
        const wchar_t* letter;
    };
    const DemoWindow demos[] = {
        {L"Untitled - Notepad", L"notepad", Rgb(43, 124, 211), L"N"},
        {L"YouTube - Microsoft Edge", L"msedge", Rgb(26, 155, 215), L"E"},
        {L"Documents - File Explorer", L"explorer", Rgb(232, 166, 0), L"F"},
        {L"Q4 Report - PowerPoint", L"POWERPNT", Rgb(210, 71, 38), L"P"},
    };

    windows_.clear();
    for (int i = 0; i < (int)_countof(demos); ++i) {
        AppWindow window;
        window.hwnd = (HWND)(uintptr_t)(0xEC0000 + i + 1);
        window.pid = 4000 + i;
        window.title = demos[i].title;
        window.process = demos[i].process;
        window.icon = makeIcon(demos[i].color, demos[i].letter);
        windows_.push_back(std::move(window));
    }
    selectedWindow_ = windows_.front().hwnd;
    screenMode_ = false;
    audioMode_ = 0;
    listScroll_ = 0;
    folder_ = L"D:\\Recordings";
}

void App::OnTabChanged() {
    listScroll_ = 0;
    if (tab_ == Tab::Record) {
        if (screenMode_) {
            if (audioMode_ == 0) audioMode_ = 1;
            monitors_ = EnumerateMonitors();
            EnsureSelection();
        } else if (!sceneMode_) {
            RefreshSources(true);
        }
    }
    if (tab_ == Tab::Scene) {
        if (scene_.monitorBackground || !scene_.HasBackground()) {
            monitors_ = EnumerateMonitors();
            if (scene_.monitorIndex >= (int)monitors_.size()) scene_.monitorIndex = 0;
        }
        UpdatePreview(true);
    } else {
        StopPreview();
    }
    // Page transition: fade the new content in.
    if (!previewMode_) {
        pageT_ = 0.0f;
        StartAnimations();
    }
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int App::VisibleRows() const {
    int available = (rcList_.bottom - rcList_.top) - S(8);
    return std::max(1, available / S(kRowHeight));
}

int App::ItemCount() const {
    if (sceneMode_) return (int)scene_.layers.size();
    return screenMode_ ? (int)monitors_.size() : (int)windows_.size();
}

int App::AudioOptionCount() const {
    if (sceneMode_) return 4;
    return screenMode_ ? 2 : 3;
}

int App::AudioOptionMode(int index) const {
    if (sceneMode_) {
        // 0 = scene audio, 1 = system, 2 = both, 3 = none.
        static const int modes[4] = {0, 1, 3, 2};
        return (index >= 0 && index < 4) ? modes[index] : 2;
    }
    if (screenMode_) return index == 0 ? 1 : 2;
    return index;
}

SegItem App::AudioSegmentItem(int index) const {
    int mode = AudioOptionMode(index);
    switch (mode) {
    case 0:
        return {sceneMode_ ? L().sceneAudio : L().audioApp, UiId::AudioApp};
    case 1:
        return {L().audioSystem, UiId::AudioSystem};
    case 3:
        return {L().audioBoth, UiId::AudioBoth};
    default:
        return {L().audioNone, UiId::AudioNone};
    }
}

int App::AudioSelectedIndex() const {
    for (int i = 0; i < AudioOptionCount(); ++i) {
        if (AudioOptionMode(i) == audioMode_) return i;
    }
    return 0;
}

int App::AudioDisplaySelected() const {
    if (tab_ == Tab::Settings) return audioMode_ < 0 || audioMode_ > 2 ? 0 : audioMode_;
    return AudioSelectedIndex();
}

SIZE App::TargetSize() const {
    if (demoMode_ && !screenMode_) return SIZE{1920, 1080};
    SIZE size{};
    if (sceneMode_) {
        size = SceneAspectSize();
    } else if (screenMode_) {
        if (selectedMonitor_ >= 0 && selectedMonitor_ < (int)monitors_.size()) {
            const RECT& rc = monitors_[selectedMonitor_].rect;
            size.cx = rc.right - rc.left;
            size.cy = rc.bottom - rc.top;
        }
    } else if (selectedWindow_ && IsWindow(selectedWindow_)) {
        RECT rc{};
        if (GetWindowRect(selectedWindow_, &rc)) {
            size.cx = rc.right - rc.left;
            size.cy = rc.bottom - rc.top;
        }
    }
    return size;
}

std::wstring App::TargetName() const {
    if (demoMode_ && !screenMode_) {
        for (const auto& window : windows_) {
            if (window.hwnd == selectedWindow_) return window.title;
        }
        return L"";
    }
    if (sceneMode_) {
        std::wstring name = SceneBackgroundName();
        if (!scene_.layers.empty())
            name = FormatString(L().sceneSummaryFmt, (int)scene_.layers.size(), name.c_str());
        return name;
    }
    if (screenMode_) {
        if (selectedMonitor_ >= 0 && selectedMonitor_ < (int)monitors_.size()) {
            std::wstring name = monitors_[selectedMonitor_].name;
            if (lang_ == Lang::En && name.rfind(L"Màn hình", 0) == 0)
                name = L"Display" + name.substr(8);
            return name;
        }
        return L"";
    }
    if (selectedWindow_ && IsWindow(selectedWindow_)) {
        wchar_t title[512]{};
        GetWindowTextW(selectedWindow_, title, (int)_countof(title));
        return title;
    }
    return L"";
}

std::wstring App::MakeOutputPath() const {
    SYSTEMTIME st{};
    GetLocalTime(&st);
    std::wstring base = FormatString(L"%s\\EasyCapture_%04d%02d%02d_%02d%02d%02d", folder_.c_str(),
                                     st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute,
                                     st.wSecond);
    std::wstring path = base + L".mp4";
    int counter = 1;
    while (FileExists(path)) {
        path = base + L"_" + std::to_wstring(counter++) + L".mp4";
    }
    return path;
}

void App::UpdateStatusText() {
    if (stopping_) {
        UINT64 ms = savingStartedMs_ ? GetTickCount64() - savingStartedMs_ : 0;
        statusText_ = FormatString(L"%s  ·  %.1f s", L().saving, (double)ms / 1000.0);
    } else if (recording_) {
        UINT64 elapsed = recorder_.ElapsedMs();
        if (paused_) {
            statusText_ =
                FormatString(L"%s  ·  %s", L().paused, FormatDuration(elapsed).c_str());
            return;
        }
        UINT64 bytes = recorder_.FileBytes();
        double seconds = (double)std::max<UINT64>(elapsed, 1) / 1000.0;
        double mbps = ((double)bytes * 8.0 / seconds) / 1000000.0;
        UINT width = recorder_.OutputWidth();
        UINT height = recorder_.OutputHeight();
        statusText_ = FormatString(L"%s  ·  %u × %u  ·  %u FPS  ·  %.1f Mbps  ·  %.1f MB",
                                   FormatDuration(elapsed).c_str(), width, height, (UINT)fps_,
                                   bytes > 0 ? mbps : (double)recorder_.Bitrate() / 1000000.0,
                                   (double)bytes / (1024.0 * 1024.0));
    } else if (!lastFile_.empty()) {
        statusText_ = FormatString(L().savedFmt, FileNameOf(lastFile_).c_str());
    } else {
        statusText_ = L().hintIdle;
    }
}

void App::UpdateTitle() {
    std::wstring title = kWindowTitle;
    if (stopping_) {
        title = FormatString(L"%s — EasyCapture", L().saving);
    } else if (recording_) {
        if (paused_)
            title = FormatString(L"❚❚ %s — EasyCapture",
                                 FormatDuration(recorder_.ElapsedMs()).c_str());
        else
            title = FormatString(L"● REC %s — EasyCapture",
                                 FormatDuration(recorder_.ElapsedMs()).c_str());
    }
    SetWindowTextW(hwnd_, title.c_str());
}

void App::UpdateHover(Hit hit) {
    if (hit.id == hover_.id && hit.row == hover_.row) return;
    hover_ = hit;
    StartAnimations();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int App::SegmentIndex(const RECT& rc, int count, POINT pt) const {
    if (count <= 0) return 0;
    int width = rc.right - rc.left;
    if (width <= 0) return 0;
    int index = (pt.x - rc.left) * count / width;
    return std::clamp(index, 0, count - 1);
}

Hit App::HitTest(POINT pt) const {
    if (PtInRect(&rcTabRecord_, pt)) return {UiId::TabRecord, -1};
    if (PtInRect(&rcTabScene_, pt)) return {UiId::TabScene, -1};
    if (PtInRect(&rcTabSettings_, pt)) return {UiId::TabSettings, -1};

    if (tab_ == Tab::Record) {
        if (PtInRect(&rcSourceSeg_, pt)) {
            int index = SegmentIndex(rcSourceSeg_, 3, pt);
            return {index == 0 ? UiId::SourceScreen
                               : (index == 1 ? UiId::SourceWindow : UiId::SourceScene),
                    -1};
        }
        if (!screenMode_ && !sceneMode_ && PtInRect(&rcRefresh_, pt)) return {UiId::Refresh, -1};
        if (sceneMode_ && PtInRect(&rcSceneEdit_, pt)) return {UiId::SceneEdit, -1};
        if (PtInRect(&rcList_, pt)) {
            int rowH = S(kRowHeight);
            int top = rcList_.top + S(4);
            if (pt.y >= top && pt.x <= rcList_.right - S(12)) {
                int index = listScroll_ + (pt.y - top) / rowH;
                int count = ItemCount();
                if (index >= 0 && index < count && index < listScroll_ + VisibleRows())
                    return {UiId::List, index};
            }
            return {UiId::List, -1};
        }
        if (PtInRect(&rcAudioSeg_, pt)) {
            int index = SegmentIndex(rcAudioSeg_, AudioOptionCount(), pt);
            int mode = AudioOptionMode(index);
            return {mode == 0 ? UiId::AudioApp
                              : (mode == 1 ? UiId::AudioSystem
                                           : (mode == 3 ? UiId::AudioBoth : UiId::AudioNone)),
                    -1};
        }
        if (PtInRect(&rcOpenFolder_, pt)) return {UiId::OpenFolder, -1};
        if (PtInRect(&rcStart_, pt)) return {UiId::Start, -1};
    } else if (tab_ == Tab::Scene) {
        if (PtInRect(&rcSceneBgBox_, pt) || PtInRect(&rcSceneBgBtn_, pt))
            return {UiId::SceneBgBox, -1};
        if (PtInRect(&rcSceneAdd_, pt)) return {UiId::SceneAdd, -1};
        if (PtInRect(&rcSceneClear_, pt)) return {UiId::SceneClear, -1};
        if (PtInRect(&rcSceneRemove_, pt)) return {UiId::SceneRemove, -1};
        if (PtInRect(&rcSceneKey_, pt)) return {UiId::SceneKey, -1};
        if (PtInRect(&rcSceneAudio_, pt)) return {UiId::SceneAudio, -1};
        if (PtInRect(&rcSceneOpacity_, pt)) return {UiId::SceneOpacity, -1};
        if (PtInRect(&rcSceneCanvas_, pt)) {
            int layerIndex = -1;
            if (PtInRect(&sceneView_, pt)) {
                for (int i = (int)scene_.layers.size() - 1; i >= 0; --i) {
                    RECT rc = LayerRectOnCanvas(scene_.layers[i]);
                    bool onHandle = false;
                    for (int corner = 0; corner < 4; ++corner) {
                        RECT handle = LayerHandle(i, corner);
                        if (PtInRect(&handle, pt)) onHandle = true;
                    }
                    if (onHandle || PtInRect(&rc, pt)) {
                        layerIndex = i;
                        break;
                    }
                }
            }
            return {UiId::SceneCanvas, layerIndex};
        }
        if (PtInRect(&rcOpenFolder_, pt)) return {UiId::OpenFolder, -1};
        if (PtInRect(&rcStart_, pt)) return {UiId::Start, -1};
    } else {
        if (PtInRect(&rcThemeSeg_, pt)) {
            int index = SegmentIndex(rcThemeSeg_, 3, pt);
            return {index == 0 ? UiId::SetThemeSystem
                               : (index == 1 ? UiId::SetThemeLight : UiId::SetThemeDark),
                    -1};
        }
        if (PtInRect(&rcLangSeg_, pt)) {
            int index = SegmentIndex(rcLangSeg_, 2, pt);
            return {index == 0 ? UiId::SetLangVi : UiId::SetLangEn, -1};
        }
        if (PtInRect(&rcSetAudioSeg_, pt)) {
            int count = screenMode_ ? 2 : 3;
            int index = SegmentIndex(rcSetAudioSeg_, count, pt);
            int mode = screenMode_ ? (index == 0 ? 1 : 2) : index;
            return {mode == 0 ? UiId::AudioApp
                              : (mode == 1 ? UiId::AudioSystem : UiId::AudioNone),
                    -1};
        }
        if (PtInRect(&rcSetFpsSeg_, pt)) {
            int index = SegmentIndex(rcSetFpsSeg_, 2, pt);
            return {index == 0 ? UiId::Fps30 : UiId::Fps60, -1};
        }
        if (PtInRect(&rcSetQualitySeg_, pt)) {
            int index = SegmentIndex(rcSetQualitySeg_, 2, pt);
            return {index == 0 ? UiId::QualityStandard : UiId::QualityHigh, -1};
        }
        if (PtInRect(&rcSetFolderBox_, pt) || PtInRect(&rcSetFolderBtn_, pt))
            return {UiId::Folder, -1};
        if (PtInRect(&rcSetToggle_, pt)) return {UiId::MinimizeToggle, -1};
        if (PtInRect(&rcSetTrayToggle_, pt)) return {UiId::TrayToggle, -1};
        if (PtInRect(&rcSetLogBtn_, pt)) return {UiId::OpenLog, -1};
        if (PtInRect(&rcDone_, pt)) return {UiId::Done, -1};
    }
    return {};
}

RECT App::RectOf(UiId id) const {
    switch (id) {
    case UiId::TabRecord:
        return rcTabRecord_;
    case UiId::TabScene:
        return rcTabScene_;
    case UiId::TabSettings:
        return rcTabSettings_;
    case UiId::SourceScreen:
    case UiId::SourceWindow:
    case UiId::SourceScene:
        return rcSourceSeg_;
    case UiId::Refresh:
        return rcRefresh_;
    case UiId::List:
        return rcList_;
    case UiId::AudioApp:
    case UiId::AudioSystem:
    case UiId::AudioBoth:
    case UiId::AudioNone:
        return tab_ == Tab::Record ? rcAudioSeg_ : rcSetAudioSeg_;
    case UiId::SetThemeSystem:
    case UiId::SetThemeLight:
    case UiId::SetThemeDark:
        return rcThemeSeg_;
    case UiId::SetLangVi:
    case UiId::SetLangEn:
        return rcLangSeg_;
    case UiId::Fps30:
    case UiId::Fps60:
        return rcSetFpsSeg_;
    case UiId::QualityStandard:
    case UiId::QualityHigh:
        return rcSetQualitySeg_;
    case UiId::Folder: {
        RECT rc{rcSetFolderBox_.left, rcSetFolderBox_.top, rcSetFolderBtn_.right,
                rcSetFolderBtn_.bottom};
        return rc;
    }
    case UiId::MinimizeToggle:
        return rcSetToggle_;
    case UiId::TrayToggle:
        return rcSetTrayToggle_;
    case UiId::OpenLog:
        return rcSetLogBtn_;
    case UiId::OpenFolder:
        return rcOpenFolder_;
    case UiId::Start:
        return rcStart_;
    case UiId::Done:
        return rcDone_;
    case UiId::SceneEdit:
        return rcSceneEdit_;
    case UiId::SceneBgBox: {
        RECT rc{rcSceneBgBox_.left, rcSceneBgBox_.top, rcSceneBgBtn_.right,
                rcSceneBgBtn_.bottom};
        return rc;
    }
    case UiId::SceneAdd:
        return rcSceneAdd_;
    case UiId::SceneClear:
        return rcSceneClear_;
    case UiId::SceneRemove:
        return rcSceneRemove_;
    case UiId::SceneOpacity:
        return rcSceneOpacity_;
    case UiId::SceneKey:
        return rcSceneKey_;
    case UiId::SceneAudio:
        return rcSceneAudio_;
    case UiId::SceneCanvas:
        return rcSceneCanvas_;
    default:
        return RECT{};
    }
}

std::vector<UiId> App::FocusOrder() const {
    std::vector<UiId> order{UiId::TabRecord, UiId::TabScene, UiId::TabSettings};
    if (tab_ == Tab::Record) {
        order.push_back(UiId::SourceScreen);
        if (!screenMode_ && !sceneMode_) order.push_back(UiId::Refresh);
        order.push_back(UiId::List);
        if (sceneMode_) order.push_back(UiId::SceneEdit);
        order.push_back(UiId::AudioApp);
        order.push_back(UiId::OpenFolder);
        order.push_back(UiId::Start);
    } else if (tab_ == Tab::Scene) {
        order.push_back(UiId::SceneBgBox);
        order.push_back(UiId::SceneCanvas);
        order.push_back(UiId::SceneAdd);
        order.push_back(UiId::SceneRemove);
        order.push_back(UiId::SceneClear);
        order.push_back(UiId::SceneOpacity);
        order.push_back(UiId::SceneKey);
        order.push_back(UiId::SceneAudio);
        order.push_back(UiId::OpenFolder);
        order.push_back(UiId::Start);
    } else {
        order.push_back(UiId::SetThemeSystem);
        order.push_back(UiId::SetLangVi);
        order.push_back(screenMode_ ? UiId::AudioSystem : UiId::AudioApp);
        order.push_back(UiId::Fps30);
        order.push_back(UiId::QualityStandard);
        order.push_back(UiId::Folder);
        order.push_back(UiId::MinimizeToggle);
        order.push_back(UiId::TrayToggle);
        order.push_back(UiId::OpenLog);
        order.push_back(UiId::Done);
    }
    return order;
}

void App::MoveFocus(int direction) {
    auto order = FocusOrder();
    if (order.empty()) return;
    int count = (int)order.size();
    int index = -1;
    for (int i = 0; i < count; ++i) {
        if (order[i] == focused_) {
            index = i;
            break;
        }
    }
    if (index < 0) index = direction > 0 ? -1 : 0;
    index = ((index + direction) % count + count) % count;
    focused_ = order[index];
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::HandleArrowKey(int vk) {
    if (focused_ == UiId::None) {
        auto order = FocusOrder();
        if (!order.empty()) focused_ = order[0];
    }

    if (focused_ == UiId::TabRecord || focused_ == UiId::TabScene ||
        focused_ == UiId::TabSettings) {
        int current = tab_ == Tab::Record ? 0 : (tab_ == Tab::Scene ? 1 : 2);
        int next = current;
        if (vk == VK_LEFT) next = std::max(0, current - 1);
        else if (vk == VK_RIGHT) next = std::min(2, current + 1);
        if (next == current) return;
        tab_ = next == 0 ? Tab::Record : (next == 1 ? Tab::Scene : Tab::Settings);
        focused_ = next == 0 ? UiId::TabRecord : (next == 1 ? UiId::TabScene : UiId::TabSettings);
        OnTabChanged();
        return;
    }

    if (focused_ == UiId::List) {
        if (vk != VK_UP && vk != VK_DOWN) return;
        int count = ItemCount();
        if (count == 0) return;
        int current = 0;
        if (sceneMode_) {
            current = std::max(0, SelectedLayerIndex());
        } else if (screenMode_) {
            current = selectedMonitor_;
        } else {
            for (int i = 0; i < count; ++i) {
                if (windows_[i].hwnd == selectedWindow_) {
                    current = i;
                    break;
                }
            }
        }
        int next = std::clamp(current + (vk == VK_UP ? -1 : 1), 0, count - 1);
        if (sceneMode_)
            selectedLayer_ = next;
        else if (screenMode_)
            selectedMonitor_ = next;
        else
            selectedWindow_ = windows_[next].hwnd;
        EnsureRowVisible(next);
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (focused_ == UiId::SourceScreen || focused_ == UiId::SourceWindow ||
        focused_ == UiId::SourceScene) {
        int current = sceneMode_ ? 2 : (screenMode_ ? 0 : 1);
        int next = current;
        if (vk == VK_LEFT) next = std::max(0, current - 1);
        else if (vk == VK_RIGHT) next = std::min(2, current + 1);
        if (next == current) return;
        sceneMode_ = next == 2;
        screenMode_ = next == 0;
        if (screenMode_ && audioMode_ == 0) audioMode_ = 1;
        focused_ = next == 0 ? UiId::SourceScreen
                             : (next == 1 ? UiId::SourceWindow : UiId::SourceScene);
        OnTabChanged();
        return;
    }

    if (focused_ == UiId::SceneCanvas) {
        int index = SelectedLayerIndex();
        if (index < 0) return;
        if (vk != VK_LEFT && vk != VK_RIGHT && vk != VK_UP && vk != VK_DOWN) return;
        float step = (GetKeyState(VK_SHIFT) & 0x8000) ? 0.02f : 0.005f;
        NormRect& rect = scene_.layers[index].rect;
        if (vk == VK_LEFT) rect.x -= step;
        if (vk == VK_RIGHT) rect.x += step;
        if (vk == VK_UP) rect.y -= step;
        if (vk == VK_DOWN) rect.y += step;
        rect.x = std::clamp(rect.x, 0.02f - rect.w, 0.98f);
        rect.y = std::clamp(rect.y, 0.02f - rect.h, 0.98f);
        SaveScene();
        PushSceneToRecorder();
        InvalidateRect(hwnd_, &rcSceneCanvas_, FALSE);
        return;
    }

    if (focused_ == UiId::SceneOpacity || focused_ == UiId::SceneKey) {
        if (vk != VK_LEFT && vk != VK_RIGHT) return;
        int index = SelectedLayerIndex();
        if (index < 0) return;
        if (focused_ == UiId::SceneOpacity) {
            float value = scene_.layers[index].opacity + (vk == VK_RIGHT ? 0.05f : -0.05f);
            scene_.layers[index].opacity = std::clamp(value, 0.05f, 1.0f);
        } else {
            int key = scene_.layers[index].key + (vk == VK_RIGHT ? 1 : -1);
            scene_.layers[index].key = (key + 4) % 4;
        }
        SaveScene();
        PushSceneToRecorder();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (focused_ == UiId::SceneAudio) {
        if (vk != VK_LEFT && vk != VK_RIGHT && vk != VK_UP && vk != VK_DOWN) return;
        Activate(UiId::SceneAudio);
        return;
    }

    if (focused_ == UiId::AudioApp || focused_ == UiId::AudioSystem ||
        focused_ == UiId::AudioBoth || focused_ == UiId::AudioNone) {
        if (vk != VK_UP && vk != VK_DOWN && vk != VK_LEFT && vk != VK_RIGHT) return;
        int delta = (vk == VK_UP || vk == VK_LEFT) ? -1 : 1;
        int count = tab_ == Tab::Record ? AudioOptionCount() : (screenMode_ ? 2 : 3);
        int index = tab_ == Tab::Record
                        ? AudioSelectedIndex()
                        : (screenMode_ ? (audioMode_ == 2 ? 1 : 0) : audioMode_);
        int next = std::clamp(index + delta, 0, count - 1);
        if (tab_ == Tab::Record) {
            audioMode_ = AudioOptionMode(next);
        } else {
            audioMode_ = screenMode_ ? (next == 0 ? 1 : 2) : next;
        }
        focused_ = audioMode_ == 0   ? UiId::AudioApp
                   : audioMode_ == 1 ? UiId::AudioSystem
                   : audioMode_ == 3 ? UiId::AudioBoth
                                     : UiId::AudioNone;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (focused_ == UiId::TrayToggle || focused_ == UiId::MinimizeToggle) {
        if (vk == VK_LEFT || vk == VK_RIGHT) Activate(focused_);
        return;
    }

    if (focused_ == UiId::Fps30 || focused_ == UiId::Fps60) {
        if (vk != VK_LEFT && vk != VK_RIGHT) return;
        fps_ = vk == VK_LEFT ? 30 : 60;
        focused_ = fps_ == 60 ? UiId::Fps60 : UiId::Fps30;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (focused_ == UiId::QualityStandard || focused_ == UiId::QualityHigh) {
        if (vk != VK_LEFT && vk != VK_RIGHT) return;
        highQuality_ = vk == VK_RIGHT;
        focused_ = highQuality_ ? UiId::QualityHigh : UiId::QualityStandard;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (focused_ == UiId::SetThemeSystem || focused_ == UiId::SetThemeLight ||
        focused_ == UiId::SetThemeDark) {
        if (vk != VK_LEFT && vk != VK_RIGHT) return;
        int value = themeMode_ == ThemeMode::System ? 0 : (themeMode_ == ThemeMode::Light ? 1 : 2);
        value = std::clamp(value + (vk == VK_LEFT ? -1 : 1), 0, 2);
        themeMode_ = value == 0 ? ThemeMode::System
                                : (value == 1 ? ThemeMode::Light : ThemeMode::Dark);
        focused_ = value == 0 ? UiId::SetThemeSystem
                              : (value == 1 ? UiId::SetThemeLight : UiId::SetThemeDark);
        SaveSettings();
        ApplyTheme(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (focused_ == UiId::SetLangVi || focused_ == UiId::SetLangEn) {
        if (vk != VK_LEFT && vk != VK_RIGHT) return;
        lang_ = vk == VK_LEFT ? Lang::Vi : Lang::En;
        focused_ = lang_ == Lang::En ? UiId::SetLangEn : UiId::SetLangVi;
        SaveSettings();
        UpdateStatusText();
        UpdateHud();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
}

void App::Activate(UiId id) {
    if (stopping_) return;
    if (recording_) {
        switch (id) {
        case UiId::SourceScreen:
        case UiId::SourceWindow:
        case UiId::SourceScene:
        case UiId::Refresh:
        case UiId::List:
        case UiId::AudioApp:
        case UiId::AudioSystem:
        case UiId::AudioBoth:
        case UiId::AudioNone:
        case UiId::Fps30:
        case UiId::Fps60:
        case UiId::QualityStandard:
        case UiId::QualityHigh:
        case UiId::OpenFolder:
        case UiId::SceneBgBox:
        case UiId::SceneAdd:
        case UiId::SceneClear:
        case UiId::SceneRemove:
        case UiId::SceneAudio:
        case UiId::SceneOpacity:
        case UiId::SceneKey:
            return;
        default:
            break;
        }
    }

    switch (id) {
    case UiId::TabRecord:
        if (tab_ != Tab::Record) {
            tab_ = Tab::Record;
            OnTabChanged();
        }
        break;
    case UiId::TabScene:
        if (tab_ != Tab::Scene) {
            tab_ = Tab::Scene;
            OnTabChanged();
        }
        break;
    case UiId::TabSettings:
        if (tab_ != Tab::Settings) {
            tab_ = Tab::Settings;
            OnTabChanged();
        }
        break;
    case UiId::SourceScreen:
        if (!screenMode_ || sceneMode_) {
            screenMode_ = true;
            sceneMode_ = false;
            if (audioMode_ == 0) audioMode_ = 1;
            OnTabChanged();
        }
        break;
    case UiId::SourceWindow:
        if (screenMode_ || sceneMode_) {
            screenMode_ = false;
            sceneMode_ = false;
            OnTabChanged();
        }
        break;
    case UiId::SourceScene:
        if (!sceneMode_) {
            sceneMode_ = true;
            screenMode_ = false;
            OnTabChanged();
        }
        break;
    case UiId::SceneEdit:
        if (!recording_ && tab_ != Tab::Scene) {
            tab_ = Tab::Scene;
            OnTabChanged();
        }
        break;
    case UiId::SceneBgBox:
        ChooseSceneBackground();
        break;
    case UiId::SceneAdd:
        AddSceneLayer();
        break;
    case UiId::SceneClear:
        if (!recording_ && !scene_.layers.empty()) {
            scene_.layers.clear();
            selectedLayer_ = -1;
            SaveScene();
            UpdatePreview(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        break;
    case UiId::SceneRemove:
        RemoveSelectedLayer();
        break;
    case UiId::SceneAudio:
        if (!recording_) {
            int index = SelectedLayerIndex();
            if (index >= 0) {
                scene_.layers[index].audio = !scene_.layers[index].audio;
                SaveScene();
                PushSceneToRecorder();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        break;
    case UiId::Refresh:
        if (!screenMode_ && !sceneMode_) {
            RefreshSources(true);
            listScroll_ = 0;
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        break;
    case UiId::AudioApp:
        audioMode_ = 0;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::AudioSystem:
        audioMode_ = 1;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::AudioBoth:
        audioMode_ = 3;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::AudioNone:
        audioMode_ = 2;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::Fps30:
        fps_ = 30;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::Fps60:
        fps_ = 60;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::QualityStandard:
        highQuality_ = false;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::QualityHigh:
        highQuality_ = true;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::SetThemeSystem:
    case UiId::SetThemeLight:
    case UiId::SetThemeDark:
        themeMode_ = id == UiId::SetThemeSystem ? ThemeMode::System
                     : (id == UiId::SetThemeLight ? ThemeMode::Light : ThemeMode::Dark);
        SaveSettings();
        ApplyTheme(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::SetLangVi:
    case UiId::SetLangEn:
        lang_ = id == UiId::SetLangEn ? Lang::En : Lang::Vi;
        SaveSettings();
        UpdateStatusText();
        UpdateHud();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::Folder:
        ChooseFolder();
        break;
    case UiId::MinimizeToggle:
        minimizeOnStart_ = !minimizeOnStart_;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::TrayToggle:
        closeToTray_ = !closeToTray_;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::SceneCanvas:
    case UiId::SceneOpacity:
    case UiId::SceneKey:
    case UiId::SceneChip:
        break;
    case UiId::OpenLog:
        OpenLog();
        break;
    case UiId::OpenFolder:
        if (!recording_) OpenOutputFolder(!lastFile_.empty());
        break;
    case UiId::Start:
        ToggleRecording();
        break;
    case UiId::Done:
        tab_ = Tab::Record;
        focused_ = UiId::Start;
        OnTabChanged();
        break;
    default:
        break;
    }
}

void App::EnsureRowVisible(int index) {
    int visible = VisibleRows();
    if (index < listScroll_) listScroll_ = index;
    if (index >= listScroll_ + visible) listScroll_ = index - visible + 1;
    int maxScroll = std::max(0, ItemCount() - visible);
    listScroll_ = std::clamp(listScroll_, 0, maxScroll);
}

void App::ChooseFolder() {
    if (recording_ || stopping_) return;
    std::wstring chosen = PickFolder(hwnd_, folder_, L().folderPicker);
    if (chosen.empty()) return;
    if (!IsDirectoryWritable(chosen)) {
        std::wstring message = FormatString(L().errFolderFmt, chosen.c_str());
        MessageBoxW(hwnd_, message.c_str(), kWindowTitle, MB_OK | MB_ICONWARNING);
        return;
    }
    folder_ = chosen;
    SaveSettings();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::OpenLog() const {
    std::wstring path = GetLocalAppDataDir() + L"\\EasyCapture.log";
    if (FileExists(path)) {
        ShellExecuteW(hwnd_, L"open", path.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    } else {
        MessageBoxW(hwnd_, L().logMissing, kWindowTitle, MB_OK | MB_ICONINFORMATION);
    }
}

void App::ToggleRecording() {
    if (stopping_ || starting_) return;
    if (recording_)
        StopRecording();
    else
        StartRecording();
}

void App::StartRecording() {
    if (starting_ || recording_ || stopping_) return;

    // The Scene tab is the scene editor: pressing Start there always records the
    // custom scene, even if the Record tab still points at a screen or window.
    if (tab_ == Tab::Scene) {
        sceneMode_ = true;
        screenMode_ = false;
    }

    // The Scene tab preview captures the same windows; let it go first so the
    // real recording owns the WGC sessions.
    StopPreview();

    if (sceneMode_) {
        if (!scene_.HasBackground()) {
            MessageBoxW(hwnd_, L().errNoSceneBg, kWindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
        if (scene_.monitorBackground) {
            monitors_ = EnumerateMonitors();
            if (scene_.monitorIndex >= (int)monitors_.size()) scene_.monitorIndex = 0;
            if (monitors_.empty()) {
                MessageBoxW(hwnd_, L().errNoScreen, kWindowTitle, MB_OK | MB_ICONWARNING);
                return;
            }
        }
    } else if (screenMode_) {
        if (monitors_.empty()) {
            RefreshSources(true);
            if (monitors_.empty()) {
                MessageBoxW(hwnd_, L().errNoScreen, kWindowTitle, MB_OK | MB_ICONWARNING);
                return;
            }
        }
    } else {
        if (!selectedWindow_ || !IsWindow(selectedWindow_)) {
            MessageBoxW(hwnd_, L().errNoWindow, kWindowTitle, MB_OK | MB_ICONWARNING);
            return;
        }
    }

    if (!IsDirectoryWritable(folder_)) {
        std::wstring message = FormatString(L().errFolderFmt, folder_.c_str());
        MessageBoxW(hwnd_, message.c_str(), kWindowTitle, MB_OK | MB_ICONWARNING);
        return;
    }

    RecordSettings settings;
    settings.fps = (UINT)fps_;
    settings.quality = highQuality_ ? Quality::High : Quality::Standard;
    settings.outputPath = MakeOutputPath();
    settings.audioEnabled = audioMode_ != 2;
    settings.systemAudio = audioMode_ == 1 || audioMode_ == 3;

    if (sceneMode_) {
        settings.sceneMode = true;
        settings.scene = scene_;
        settings.captureWindow = !scene_.monitorBackground;
        settings.hwnd = scene_.monitorBackground ? nullptr : scene_.hwndBackground;
        if (scene_.monitorBackground && scene_.monitorIndex >= 0 &&
            scene_.monitorIndex < (int)monitors_.size())
            settings.monitor = monitors_[scene_.monitorIndex].monitor;
        if (settings.audioEnabled) {
            // Scene audio and Both mix the apps of the layers that have audio on;
            // System audio records the whole desktop.
            for (const SceneLayer& layer : scene_.layers) {
                if (!layer.audio || layer.pid == 0) continue;
                if (std::find(settings.appAudioPids.begin(), settings.appAudioPids.end(),
                              layer.pid) == settings.appAudioPids.end())
                    settings.appAudioPids.push_back(layer.pid);
            }
            // "Scene audio" with every layer muted: record without audio instead
            // of failing to start.
            if (!settings.systemAudio && settings.appAudioPids.empty())
                settings.audioEnabled = false;
        }
    } else {
        // App-only audio needs a target process; full-screen capture has none.
        if (screenMode_ && audioMode_ == 0) audioMode_ = 1;
        settings.captureWindow = !screenMode_;
        if (screenMode_) {
            settings.monitor = monitors_[selectedMonitor_].monitor;
        } else {
            settings.hwnd = selectedWindow_;
        }
    }

    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    starting_ = true;
    statusText_ = L().starting;
    InvalidateRect(hwnd_, nullptr, FALSE);
    UpdateWindow(hwnd_);

    // Recorder::Start() waits for the first captured frame; run it on a worker
    // thread so the window keeps painting, then report back with a message.
    if (startThread_.joinable()) startThread_.join();
    startThread_ = std::thread([this, settings] {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
        HRESULT hr = recorder_.Start(hwnd_, settings);
        PostMessageW(hwnd_, WM_EC_START_DONE, (WPARAM)hr, 0);
    });
}

void App::StopRecording() {
    if (stopping_) return;
    stopping_ = true;
    savingStartedMs_ = GetTickCount64();
    recording_ = false;
    paused_ = false;

    // Keep a low-frequency timer running so the status line shows how long the
    // save is taking; the UI thread stays free while the muxer finalizes.
    SetTimer(hwnd_, kTimerRecording, 200, nullptr);
    KillTimer(hwnd_, kTimerBlink);

    HideHud();
    UpdateStatusText();
    UpdateTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);

    if (minimizedByUs_) {
        minimizedByUs_ = false;
        ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
    }

    // Finalizing a long recording can take seconds (the MP4 index is written
    // and the encoder is drained). Do it on a worker so Windows never thinks
    // the app hung and the user never kills it in the middle of a save.
    if (stopThread_.joinable()) stopThread_.join();
    stopThread_ = std::thread([this] {
        try {
            winrt::init_apartment(winrt::apartment_type::multi_threaded);
            recorder_.Stop();
        } catch (...) {
            LogLine(L"Recorder::Stop threw an exception");
        }
        PostMessageW(hwnd_, WM_EC_STOP_DONE, 0, 0);
    });
}

void App::TogglePause() {
    if (!recording_ || stopping_) return;
    if (paused_)
        recorder_.Resume();
    else
        recorder_.Pause();
    paused_ = recorder_.IsPaused();
    UpdateStatusText();
    UpdateTitle();
    UpdateHud();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::OpenOutputFolder(bool selectFile) const {
    if (selectFile && !lastFile_.empty() && FileExists(lastFile_)) {
        std::wstring args = L"/select,\"" + lastFile_ + L"\"";
        ShellExecuteW(hwnd_, L"open", L"explorer.exe", args.c_str(), nullptr, SW_SHOWNORMAL);
    } else if (!folder_.empty()) {
        ShellExecuteW(hwnd_, L"open", folder_.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

void App::Cleanup() {
    if (memDC_) {
        if (memOld_) SelectObject(memDC_, memOld_);
        if (memBmp_) DeleteObject(memBmp_);
        DeleteDC(memDC_);
        memDC_ = nullptr;
        memBmp_ = nullptr;
        memOld_ = nullptr;
    }
    ReleaseFonts();
    appIcon_.reset();
}

void App::CreateHud() {
    if (hud_) return;
    int w = S(kHudWidth) + S(kHudShadow) * 2;
    int h = S(kHudHeight) + S(kHudShadow) * 2;
    // No owner on purpose: owned windows are hidden when the main window is
    // minimized, and the HUD must stay visible for the whole recording.
    hud_ = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                           kHudClassName, L"", WS_POPUP, 0, 0, w, h, nullptr, nullptr, instance_,
                           this);
    if (!hud_) {
        LogLine(L"CreateHud failed: %lu", GetLastError());
        return;
    }
    // Keep the HUD out of every capture (full screen and window). If the
    // modern flag is unsupported, the older one at least blanks it in captures.
    if (!SetWindowDisplayAffinity(hud_, WDA_EXCLUDEFROMCAPTURE))
        SetWindowDisplayAffinity(hud_, WDA_MONITOR);
}

void App::ShowHud() {
    if (!hud_) return;
    PositionHudDefault();
    UpdateHud();
    ShowWindow(hud_, SW_SHOWNOACTIVATE);
    SetWindowPos(hud_, HWND_TOPMOST, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

void App::HideHud() {
    if (!hud_) return;
    hudDragging_ = false;
    ShowWindow(hud_, SW_HIDE);
}

void App::PositionHudDefault() {
    if (!hud_) return;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int w = S(kHudWidth) + S(kHudShadow) * 2;
    int h = S(kHudHeight) + S(kHudShadow) * 2;
    int x = work.left + ((work.right - work.left) - w) / 2;
    int y = work.bottom - h - S(18);
    SetWindowPos(hud_, HWND_TOPMOST, x, y, w, h, SWP_NOACTIVATE);
}

bool App::HudHitTest(POINT pt, bool* pauseHit, bool* stopHit) const {
    if (pauseHit) *pauseHit = false;
    if (stopHit) *stopHit = false;
    if (!hud_) return false;

    RECT client{};
    GetClientRect(hud_, &client);
    int pad = S(kHudShadow);
    RECT pill{pad, pad, pad + S(kHudWidth), pad + S(kHudHeight)};
    int cy = (pill.top + pill.bottom) / 2;
    RECT pause{pill.right - S(84), cy - S(16), pill.right - S(52), cy + S(16)};
    RECT stop{pill.right - S(44), cy - S(16), pill.right - S(12), cy + S(16)};

    if (PtInRect(&pause, pt)) {
        if (pauseHit) *pauseHit = true;
        return true;
    }
    if (PtInRect(&stop, pt)) {
        if (stopHit) *stopHit = true;
        return true;
    }
    return PtInRect(&pill, pt) != 0;
}

void App::UpdateHud() {
    if (!hud_) return;

    RECT wr{};
    GetWindowRect(hud_, &wr);
    int width = wr.right - wr.left;
    int height = wr.bottom - wr.top;
    if (width <= 0 || height <= 0) return;

    Bitmap bmp(width, height, PixelFormat32bppPARGB);
    {
        Graphics g(&bmp);
        PaintHud(g, width, height);
        g.Flush();
    }

    Rect rc(0, 0, width, height);
    BitmapData data{};
    if (bmp.LockBits(&rc, ImageLockModeRead, PixelFormat32bppPARGB, &data) != Ok) return;

    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    HDC screen = GetDC(nullptr);
    void* bits = nullptr;
    HBITMAP dib = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!dib) {
        bmp.UnlockBits(&data);
        ReleaseDC(nullptr, screen);
        return;
    }
    for (int y = 0; y < height; ++y) {
        memcpy((BYTE*)bits + (size_t)y * width * 4,
               (const BYTE*)data.Scan0 + (size_t)y * data.Stride, (size_t)width * 4);
    }
    bmp.UnlockBits(&data);

    HDC mem = CreateCompatibleDC(screen);
    HBITMAP old = (HBITMAP)SelectObject(mem, dib);
    POINT dst{wr.left, wr.top};
    SIZE size{width, height};
    POINT src{0, 0};
    BLENDFUNCTION blend{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
    UpdateLayeredWindow(hud_, screen, &dst, &size, mem, &src, 0, &blend, ULW_ALPHA);

    SelectObject(mem, old);
    DeleteObject(dib);
    DeleteDC(mem);
    ReleaseDC(nullptr, screen);
}

void App::PaintHud(Graphics& g, int width, int height) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(0, 0, 0, 0));

    int pad = S(kHudShadow);
    RECT pill{pad, pad, pad + S(kHudWidth), pad + S(kHudHeight)};
    int radius = (pill.bottom - pill.top) / 2;

    // Soft shadow around the pill.
    for (int i = pad - 1; i >= 1; --i) {
        RECT sh{pill.left - i, pill.top - i + S(2), pill.right + i, pill.bottom + i + S(2)};
        FillRound(g, sh, radius + i, Color(6, 0, 0, 0));
    }

    Color pillFill(255, 27, 27, 30);
    FillRound(g, pill, radius, pillFill);
    StrokeRound(g, pill, radius, Color(48, 255, 255, 255), S(1));

    int cy = (pill.top + pill.bottom) / 2;
    int dotX = pill.left + S(21);

    bool paused = recording_ && paused_;
    bool showDot = paused || blinkOn_;
    if (showDot) {
        Color dotColor = paused ? Rgb(244, 172, 48) : Rgb(232, 55, 55);
        SolidBrush glow(WithAlpha(dotColor, 55));
        int glowR = S(9);
        g.FillEllipse(&glow, dotX - glowR, cy - glowR, glowR * 2, glowR * 2);
        SolidBrush dot(dotColor);
        int r = S(5);
        g.FillEllipse(&dot, dotX - r, cy - r, r * 2, r * 2);
    }

    RECT pauseBtn{pill.right - S(84), cy - S(16), pill.right - S(52), cy + S(16)};
    RECT stopBtn{pill.right - S(44), cy - S(16), pill.right - S(12), cy + S(16)};

    if (hudHoverPause_) FillRound(g, pauseBtn, S(kRadiusControl), Color(30, 255, 255, 255));
    int pcx = (pauseBtn.left + pauseBtn.right) / 2;
    int pcy = (pauseBtn.top + pauseBtn.bottom) / 2;
    SolidBrush iconBrush(Rgb(255, 255, 255));
    if (paused) {
        GraphicsPath play;
        play.AddPolygon(std::vector<PointF>{
            PointF((REAL)(pcx - S(4)), (REAL)(pcy - S(6))),
            PointF((REAL)(pcx + S(6)), (REAL)pcy),
            PointF((REAL)(pcx - S(4)), (REAL)(pcy + S(6))),
        }.data(), 3);
        g.FillPath(&iconBrush, &play);
    } else {
        int barW = std::max(S(2), S(3));
        int barH = S(13);
        RECT leftBar{pcx - S(4) - barW / 2, pcy - barH / 2, pcx - S(4) + barW / 2,
                     pcy + barH / 2};
        RECT rightBar{pcx + S(4) - barW / 2, pcy - barH / 2, pcx + S(4) + barW / 2,
                      pcy + barH / 2};
        FillRound(g, leftBar, S(1), Rgb(255, 255, 255));
        FillRound(g, rightBar, S(1), Rgb(255, 255, 255));
    }

    bool stopHover = hudHoverStop_;
    Color stopFill = stopHover ? Rgb(214, 64, 67) : Rgb(196, 43, 48);
    FillRound(g, stopBtn, S(kRadiusControl), stopFill);
    RECT square{stopBtn.left + S(11), stopBtn.top + S(11), stopBtn.right - S(11),
                stopBtn.bottom - S(11)};
    FillRound(g, square, S(2), Rgb(255, 255, 255));

    RECT timerRect{dotX + S(15), pill.top + S(6), pauseBtn.left - S(8), pill.top + S(28)};
    std::wstring timer = FormatDuration(previewMode_ ? previewMs_ : recorder_.ElapsedMs());
    DrawLabel(g, timer, fontHudTimer_.get(), Rgb(255, 255, 255), timerRect);

    RECT targetRect{dotX + S(15), pill.top + S(27), pauseBtn.left - S(8), pill.bottom - S(5)};
    std::wstring target = hudTarget_.empty() ? std::wstring(kWindowTitle) : hudTarget_;
    if (paused) target = FormatString(L"%s · %s", L().pausedShort, target.c_str());
    DrawLabel(g, target, fontHudSmall_.get(), Rgb(168, 168, 174), targetRect, StringAlignmentNear,
              StringTrimmingEllipsisCharacter);
}

LRESULT App::HandleHudMessage(UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_MOUSEMOVE: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (hudDragging_) {
            POINT cur{};
            GetCursorPos(&cur);
            int x = hudDragOrigin_.x + (cur.x - hudDragStart_.x);
            int y = hudDragOrigin_.y + (cur.y - hudDragStart_.y);
            SetWindowPos(hud_, HWND_TOPMOST, x, y, 0, 0,
                         SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOZORDER);
            return 0;
        }

        bool pauseHit = false, stopHit = false;
        HudHitTest(pt, &pauseHit, &stopHit);
        if (pauseHit != hudHoverPause_ || stopHit != hudHoverStop_) {
            hudHoverPause_ = pauseHit;
            hudHoverStop_ = stopHit;
            UpdateHud();
        }
        SetCursor(LoadCursorW(nullptr, (pauseHit || stopHit) ? IDC_HAND : IDC_ARROW));

        TRACKMOUSEEVENT tme{};
        tme.cbSize = sizeof(tme);
        tme.dwFlags = TME_LEAVE;
        tme.hwndTrack = hud_;
        TrackMouseEvent(&tme);
        return 0;
    }
    case WM_MOUSELEAVE:
        if (hudHoverPause_ || hudHoverStop_) {
            hudHoverPause_ = false;
            hudHoverStop_ = false;
            UpdateHud();
        }
        return 0;
    case WM_LBUTTONDOWN: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        bool pauseHit = false, stopHit = false;
        bool inside = HudHitTest(pt, &pauseHit, &stopHit);
        if (stopHit) {
            StopRecording();
            return 0;
        }
        if (pauseHit) {
            TogglePause();
            return 0;
        }
        if (inside) {
            hudDragging_ = true;
            SetCapture(hud_);
            GetCursorPos(&hudDragStart_);
            RECT rc{};
            GetWindowRect(hud_, &rc);
            hudDragOrigin_ = POINT{rc.left, rc.top};
        }
        return 0;
    }
    case WM_LBUTTONUP:
        if (hudDragging_) {
            hudDragging_ = false;
            ReleaseCapture();
        }
        return 0;
    case WM_CAPTURECHANGED:
        hudDragging_ = false;
        return 0;
    case WM_PAINT: {
        ValidateRect(hud_, nullptr);
        return 0;
    }
    case WM_ERASEBKGND:
        return 1;
    default:
        break;
    }
    return DefWindowProcW(hud_, message, wParam, lParam);
}

bool App::SavePreview(const std::wstring& path, int forcedTheme, Lang forcedLang, Tab tab,
                      bool demo) {
    if (forcedTheme == 1) {
        themeMode_ = ThemeMode::Light;
        theme_ = MakeTheme(false, BrandAccent(false));
    } else if (forcedTheme == 2) {
        themeMode_ = ThemeMode::Dark;
        theme_ = MakeTheme(true, BrandAccent(true));
    }
    lang_ = forcedLang;
    tab_ = tab;
    if (demo) {
        demoMode_ = true;
        SetupDemoData();
        if (tab == Tab::Scene) {
            // A made-up scene for screenshots: no real windows are captured.
            scene_ = SceneConfig{};
            scene_.monitorBackground = true;
            scene_.monitorIndex = 0;
            scene_.backgroundName =
                forcedLang == Lang::En ? L"Display 1" : L"Màn hình 1";
            SceneLayer avatar;
            avatar.title = forcedLang == Lang::En ? L"Live2D avatar" : L"Nhân vật Live2D";
            avatar.process = L"live2d";
            avatar.aspect = 0.78f;
            avatar.rect = NormRect{0.64f, 0.44f, 0.30f, 0.51f};
            avatar.key = 1;
            SceneLayer chat;
            chat.title = forcedLang == Lang::En ? L"Chat" : L"Khung chat";
            chat.process = L"chat";
            chat.aspect = 1.4f;
            chat.opacity = 0.85f;
            chat.rect = NormRect{0.05f, 0.60f, 0.24f, 0.31f};
            scene_.layers = {avatar, chat};
            selectedLayer_ = 0;
        }
    }
    ApplyDwmAttributes();
    Layout();
    statusText_.clear();
    UpdateStatusText();

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    if (rc.right <= 0 || rc.bottom <= 0) return false;

    Bitmap bitmap(rc.right, rc.bottom, PixelFormat32bppARGB);
    {
        Graphics g(&bitmap);
        Paint(g);
        g.Flush();
    }

    CLSID png{};
    if (GetEncoderClsid(L"image/png", &png) < 0) return false;
    return bitmap.Save(path.c_str(), &png, nullptr) == Ok;
}

bool App::SaveHudPreview(const std::wstring& path, int forcedTheme, Lang forcedLang, bool paused) {
    if (forcedTheme == 1)
        theme_ = MakeTheme(false, BrandAccent(false));
    else if (forcedTheme == 2)
        theme_ = MakeTheme(true, BrandAccent(true));
    lang_ = forcedLang;

    // Paint the HUD exactly as it looks while recording, but transparent and
    // offscreen: display affinity keeps the real HUD out of every screenshot.
    recording_ = true;
    paused_ = paused;
    blinkOn_ = true;
    previewMode_ = true;
    previewMs_ = 12 * 60 * 1000 + 34 * 1000;
    hudTarget_ = lang_ == Lang::En ? L"Display 1" : L"Màn hình 1";

    int width = S(kHudWidth) + S(kHudShadow) * 2;
    int height = S(kHudHeight) + S(kHudShadow) * 2;
    Bitmap bitmap(width, height, PixelFormat32bppARGB);
    {
        Graphics g(&bitmap);
        PaintHud(g, width, height);
        g.Flush();
    }

    CLSID png{};
    if (GetEncoderClsid(L"image/png", &png) < 0) return false;
    return bitmap.Save(path.c_str(), &png, nullptr) == Ok;
}

int RunHeadless(int argc, wchar_t** argv) {
    bool captureWindow = true;
    HWND hwnd = nullptr;
    int monitor = 0;
    int audioMode = 0;  // 0 app, 1 system, 2 none
    UINT fps = 60;
    bool high = true;
    int seconds = 5;
    std::wstring output;
    DWORD processId = 0;
    bool sceneMode = false;
    HWND sceneBackground = nullptr;
    std::vector<HWND> sceneLayers;

    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        auto next = [&](const wchar_t* name) -> std::wstring {
            if (i + 1 >= argc) {
                LogLine(L"Missing value for %s", name);
                return L"";
            }
            return argv[++i];
        };
        if (arg == L"--source") {
            std::wstring value = next(L"--source");
            captureWindow = (value != L"screen");
        } else if (arg == L"--scene") {
            sceneMode = true;
        } else if (arg == L"--layer") {
            std::wstring value = next(L"--layer");
            HWND layer = (HWND)(uintptr_t)wcstoull(value.c_str(), nullptr, 0);
            if (layer) sceneLayers.push_back(layer);
        } else if (arg == L"--bg-hwnd") {
            std::wstring value = next(L"--bg-hwnd");
            sceneBackground = (HWND)(uintptr_t)wcstoull(value.c_str(), nullptr, 0);
        } else if (arg == L"--hwnd") {
            std::wstring value = next(L"--hwnd");
            hwnd = (HWND)(uintptr_t)wcstoull(value.c_str(), nullptr, 0);
        } else if (arg == L"--monitor") {
            monitor = _wtoi(next(L"--monitor").c_str());
        } else if (arg == L"--audio") {
            std::wstring value = next(L"--audio");
            if (value == L"system") audioMode = 1;
            else if (value == L"both") audioMode = 3;
            else if (value == L"none") audioMode = 2;
            else audioMode = 0;
        } else if (arg == L"--fps") {
            fps = (UINT)_wtoi(next(L"--fps").c_str());
            if (fps != 30) fps = 60;
        } else if (arg == L"--quality") {
            std::wstring value = next(L"--quality");
            high = (value != L"std" && value != L"standard");
        } else if (arg == L"--seconds") {
            seconds = _wtoi(next(L"--seconds").c_str());
        } else if (arg == L"--pid") {
            processId = (DWORD)_wtoi(next(L"--pid").c_str());
        } else if (arg == L"--out") {
            output = next(L"--out");
        }
    }

    if (output.empty()) {
        LogLine(L"Headless: missing --out");
        return 2;
    }

    wchar_t full[MAX_PATH * 2]{};
    if (GetFullPathNameW(output.c_str(), (DWORD)_countof(full), full, nullptr)) output = full;

    RecordSettings settings;
    settings.captureWindow = captureWindow;
    settings.hwnd = hwnd;
    settings.processId = processId;
    settings.fps = fps;
    settings.quality = high ? Quality::High : Quality::Standard;
    settings.audioEnabled = audioMode != 2;
    settings.systemAudio = audioMode == 1 || audioMode == 3;
    settings.outputPath = output;

    if (sceneMode) {
        auto monitors = EnumerateMonitors();
        if (monitors.empty()) {
            LogLine(L"Headless: no monitors found");
            return 3;
        }
        settings.sceneMode = true;
        settings.captureWindow = false;
        settings.scene = SceneConfig{};
        if (sceneBackground && IsWindow(sceneBackground)) {
            settings.scene.monitorBackground = false;
            settings.scene.hwndBackground = sceneBackground;
            settings.hwnd = sceneBackground;
            wchar_t title[512]{};
            GetWindowTextW(sceneBackground, title, (int)_countof(title));
            settings.scene.backgroundName = title;
            LogLine(L"Headless scene: background window %p, %zu layers", (void*)sceneBackground,
                    sceneLayers.size());
        } else {
            if (monitor < 0 || monitor >= (int)monitors.size()) {
                LogLine(L"Headless: monitor index %d invalid (%zu monitors)", monitor,
                        monitors.size());
                return 3;
            }
            settings.scene.monitorBackground = true;
            settings.scene.monitorIndex = monitor;
            settings.scene.backgroundName = monitors[monitor].name;
            LogLine(L"Headless scene: background monitor %d, %zu layers", monitor,
                    sceneLayers.size());
        }
        int index = 0;
        for (HWND layerWindow : sceneLayers) {
            if (!IsWindow(layerWindow)) {
                LogLine(L"Headless: layer %p is not a window", (void*)layerWindow);
                continue;
            }
            SceneLayer layer;
            layer.hwnd = layerWindow;
            GetWindowThreadProcessId(layerWindow, &layer.pid);
            wchar_t title[512]{};
            GetWindowTextW(layerWindow, title, (int)_countof(title));
            layer.title = title;
            RECT wr{};
            if (GetWindowRect(layerWindow, &wr) && wr.right > wr.left && wr.bottom > wr.top)
                layer.aspect = (float)(wr.right - wr.left) / (float)(wr.bottom - wr.top);
            float w = 0.32f;
            float h = std::clamp(w * 16.0f / 9.0f / std::max(layer.aspect, 0.1f), 0.1f, 0.8f);
            layer.rect = NormRect{0.04f + index * 0.05f, 0.5f - index * 0.05f, w, h};
            layer.audio = true;
            if ((audioMode == 0 || audioMode == 3) && layer.pid != 0 &&
                std::find(settings.appAudioPids.begin(), settings.appAudioPids.end(),
                          layer.pid) == settings.appAudioPids.end())
                settings.appAudioPids.push_back(layer.pid);
            ++index;
            settings.scene.layers.push_back(layer);
        }
    } else if (!captureWindow) {
        auto monitors = EnumerateMonitors();
        if (monitor < 0 || monitor >= (int)monitors.size()) {
            LogLine(L"Headless: monitor index %d invalid (%zu monitors)", monitor,
                    monitors.size());
            return 3;
        }
        settings.monitor = monitors[monitor].monitor;
    } else if (!hwnd) {
        LogLine(L"Headless: missing --hwnd");
        return 4;
    }

    Recorder recorder;
    HRESULT hr = recorder.Start(nullptr, settings);
    if (FAILED(hr)) {
        LogLine(L"Headless start failed: %ls (%ls)", HResultToString(hr).c_str(),
                recorder.LastError().c_str());
        return 5;
    }

    UINT64 start = GetTickCount64();
    while (GetTickCount64() - start < (UINT64)std::max(seconds, 1) * 1000) {
        if (!recorder.IsRecording()) break;
        Sleep(100);
    }
    recorder.Stop();
    Sleep(250);

    bool ok = FileExists(output) && FileSize(output) > 1000;
    LogLine(L"Headless finished: %ls (%llu bytes, %llu ms, %llu frames, %llu dropped) ok=%d",
            output.c_str(), (unsigned long long)FileSize(output),
            (unsigned long long)recorder.LastDurationMs(),
            (unsigned long long)recorder.FramesWritten(),
            (unsigned long long)recorder.FramesDropped(), ok ? 1 : 0);
    return ok ? 0 : 6;
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int showCommand) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);

    bool headless = false;
    std::wstring previewPath;
    std::wstring previewHudPath;
    bool previewHudPaused = false;
    bool previewDemo = false;
    int previewTheme = 0;
    int previewLang = 0;
    Tab previewTab = Tab::Record;
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (!_wcsicmp(arg.c_str(), L"--record")) {
            headless = true;
        } else if (!_wcsicmp(arg.c_str(), L"--preview") && i + 1 < argc) {
            previewPath = argv[++i];
        } else if (!_wcsicmp(arg.c_str(), L"--preview-hud") && i + 1 < argc) {
            previewHudPath = argv[++i];
        } else if (!_wcsicmp(arg.c_str(), L"--preview-hud-paused")) {
            previewHudPaused = true;
        } else if (!_wcsicmp(arg.c_str(), L"--preview-demo")) {
            previewDemo = true;
        } else if (!_wcsicmp(arg.c_str(), L"--preview-theme") && i + 1 < argc) {
            std::wstring value = argv[++i];
            if (!_wcsicmp(value.c_str(), L"dark")) previewTheme = 2;
            else if (!_wcsicmp(value.c_str(), L"light")) previewTheme = 1;
        } else if (!_wcsicmp(arg.c_str(), L"--preview-lang") && i + 1 < argc) {
            std::wstring value = argv[++i];
            if (!_wcsicmp(value.c_str(), L"vi")) previewLang = 1;
            else if (!_wcsicmp(value.c_str(), L"en")) previewLang = 2;
        } else if (!_wcsicmp(arg.c_str(), L"--preview-tab") && i + 1 < argc) {
            std::wstring value = argv[++i];
            if (!_wcsicmp(value.c_str(), L"settings")) previewTab = Tab::Settings;
            else if (!_wcsicmp(value.c_str(), L"scene")) previewTab = Tab::Scene;
        }
    }

    // The UI thread uses a single-threaded apartment: the Windows file dialogs
    // (folder picker) must be shown from an STA thread. Headless recording runs
    // on the main thread and prefers a free-threaded apartment.
    if (headless) {
        winrt::init_apartment(winrt::apartment_type::multi_threaded);
    } else {
        winrt::init_apartment(winrt::apartment_type::single_threaded);
    }

    GdiplusStartupInput gdiInput;
    ULONG_PTR gdiToken = 0;
    GdiplusStartup(&gdiToken, &gdiInput, nullptr);

    HRESULT mf = MFStartup(MF_VERSION);

    int result = 0;
    if (headless) {
        result = RunHeadless(argc, argv);
    } else if (!previewHudPath.empty()) {
        App app;
        Lang lang = previewLang == 1 ? Lang::Vi : (previewLang == 2 ? Lang::En : Lang::Vi);
        result = (SUCCEEDED(app.Create(instance, SW_HIDE)) &&
                  app.SaveHudPreview(previewHudPath, previewTheme, lang, previewHudPaused))
                     ? 0
                     : 1;
    } else if (!previewPath.empty()) {
        App app;
        Lang lang = previewLang == 1 ? Lang::Vi : (previewLang == 2 ? Lang::En : Lang::Vi);
        result = (SUCCEEDED(app.Create(instance, SW_HIDE)) &&
                  app.SavePreview(previewPath, previewTheme, lang, previewTab, previewDemo))
                     ? 0
                     : 1;
    } else {
        App app;
        if (SUCCEEDED(app.Create(instance, showCommand))) {
            result = app.RunMessageLoop();
        } else {
            MessageBoxW(nullptr, L"Không tạo được cửa sổ ứng dụng.", L"EasyCapture",
                        MB_OK | MB_ICONERROR);
            result = 1;
        }
    }

    if (argv) LocalFree(argv);
    if (SUCCEEDED(mf)) MFShutdown();
    if (gdiToken) GdiplusShutdown(gdiToken);
    winrt::uninit_apartment();
    return result;
}







#include "common.h"
#include "l10n.h"
#include "recorder.h"
#include "winlist.h"

#include <dwmapi.h>
#include <gdiplus.h>
#include <mfapi.h>
#include <objidl.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <memory>

using namespace Gdiplus;
using namespace ec;

namespace {

const wchar_t* kClassName = L"EasyCaptureMainWindow";
const wchar_t* kHudClassName = L"EasyCaptureHudWindow";
const wchar_t* kWindowTitle = L"EasyCapture";
const wchar_t* kVersion = L"1.2.0";

constexpr int kHotkeyToggle = 1;
constexpr int kHotkeyPause = 2;
constexpr UINT_PTR kTimerRecording = 1;
constexpr UINT_PTR kTimerRefresh = 2;
constexpr UINT_PTR kTimerBlink = 3;
constexpr UINT WM_EC_START_DONE = WM_APP + 13;

// Layout metrics in logical pixels (@96 dpi); scaled through App::S().
constexpr int kLogicalWidth = 620;
constexpr int kLogicalHeight = 740;
constexpr int kMinClientWidth = 540;
constexpr int kMinClientHeight = 660;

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

// Segoe Fluent Icons / Segoe MDL2 Assets glyphs.
constexpr wchar_t kGlyphRefresh[] = L"\uE72C";
constexpr wchar_t kGlyphFolder[] = L"\uE8B7";
constexpr wchar_t kGlyphMonitor[] = L"\uE7F4";
constexpr wchar_t kGlyphPlay[] = L"\uE768";
constexpr wchar_t kGlyphPause[] = L"\uE769";
constexpr wchar_t kGlyphStop[] = L"\uE71A";
constexpr wchar_t kGlyphCheck[] = L"\uE73E";
constexpr wchar_t kGlyphDocument[] = L"\uE8A5";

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

enum class Tab { Record, Settings };
enum class ThemeMode { System, Light, Dark };

enum class UiId {
    None,
    TabRecord,
    TabSettings,
    SourceScreen,
    SourceWindow,
    Refresh,
    List,
    AudioApp,
    AudioSystem,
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
    OpenLog,
    OpenFolder,
    Start,
    Done,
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
    void LayoutSettings();
    void Paint(Graphics& g);
    void PaintHeader(Graphics& g);
    void PaintTabs(Graphics& g);
    void PaintRecord(Graphics& g);
    void PaintSettings(Graphics& g);
    void PaintFooter(Graphics& g);
    void DrawCard(Graphics& g, const RECT& rc);
    void DrawFocusRing(Graphics& g, const RECT& rc, int radius);
    void DrawSegmented(Graphics& g, const RECT& container, const SegItem* items, int count,
                       int selected, bool enabled);
    void DrawOptionRow(Graphics& g, const RECT& row, const std::wstring& label,
                       const RECT& control, const std::wstring& hint = L"");
    void DrawSwitch(Graphics& g, const RECT& rc, bool on, bool enabled);
    void DrawPrimaryButton(Graphics& g, const RECT& rc, const std::wstring& text,
                           const wchar_t* glyph, bool enabled, bool hovered, bool danger);
    void DrawSecondaryButton(Graphics& g, const RECT& rc, const std::wstring& text,
                            const wchar_t* glyph, bool enabled, bool hovered);
    void EnsureBackbuffer(HDC reference, int width, int height);

    void LoadSettings();
    void SaveSettings();
    void RefreshSources(bool force);
    bool RefreshWindowsOnly();
    void EnsureSelection();
    void SetupDemoData();
    void OnTabChanged();
    void ChooseFolder();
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
    int AudioSelectedIndex() const;
    int AudioDisplaySelected() const;
    SIZE TargetSize() const;
    std::wstring MakeOutputPath() const;
    std::wstring TargetName() const;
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
        rcTabBar_{}, rcTabRecord_{}, rcTabSettings_{}, rcSourceSeg_{}, rcRefresh_{},
        rcListHeader_{}, rcList_{}, rcAudioRow_{}, rcAudioSeg_{}, rcStatus_{},
        rcDividerBottom_{}, rcOpenFolder_{}, rcStart_;

    RECT rcSetThemeRow_{}, rcSetLangRow_{}, rcSetAudioRow_{}, rcSetFpsRow_{}, rcSetQualityRow_{},
        rcSetFolderRow_{}, rcSetMinimizeRow_{}, rcSetLogRow_{}, rcThemeSeg_{}, rcLangSeg_{},
        rcSetAudioSeg_{}, rcSetFpsSeg_{}, rcSetQualitySeg_{}, rcSetFolderBox_{}, rcSetFolderBtn_{},
        rcSetToggle_{}, rcSetLogBtn_{}, rcDone_;

    int contentX_ = 0;
    int contentRight_ = 0;

    bool screenMode_ = false;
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
    bool starting_ = false;
    bool recording_ = false;
    bool stopping_ = false;
    bool paused_ = false;
    bool minimizedByUs_ = false;
    bool blinkOn_ = true;
    std::wstring lastFile_;
    std::wstring statusText_;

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
};

App::~App() {
    if (startThread_.joinable()) startThread_.join();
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
                if (screenMode_) {
                    if (hit.row < (int)monitors_.size()) selectedMonitor_ = hit.row;
                } else {
                    if (hit.row < (int)windows_.size()) selectedWindow_ = windows_[hit.row].hwnd;
                }
                SaveSettings();
            }
        } else if (hit.id != UiId::None) {
            Activate(hit.id);
        }
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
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
        if (wParam == kTimerRecording && recording_) {
            UpdateStatusText();
            UpdateTitle();
            UpdateHud();
            UpdateWindow(hwnd_);
        } else if (wParam == kTimerBlink && recording_) {
            blinkOn_ = !blinkOn_;
            UpdateHud();
            if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) InvalidateRect(hwnd_, nullptr, FALSE);
        } else if (wParam == kTimerRefresh) {
            if (!recording_ && tab_ == Tab::Record && !screenMode_ && IsWindowVisible(hwnd_) &&
                !IsIconic(hwnd_))
                RefreshWindowsOnly();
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
        return 0;
    }
    case WM_EC_CAPTURE_ENDED:
        if (recording_ && !stopping_) {
            std::wstring message = recorder_.LastError();
            StopRecording();
            if (message.empty()) message = L().errClosed;
            MessageBoxW(hwnd_, message.c_str(), kWindowTitle, MB_OK | MB_ICONINFORMATION);
        }
        return 0;
    case WM_EC_CAPTURE_ERROR:
        if (recording_ && !stopping_) {
            std::wstring message = recorder_.LastError();
            StopRecording();
            if (message.empty()) message = L().errCapture;
            MessageBoxW(hwnd_, message.c_str(), kWindowTitle, MB_OK | MB_ICONERROR);
        }
        return 0;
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
            StopRecording();
        }
        DestroyWindow(hwnd_);
        return 0;
    case WM_DESTROY:
        KillTimer(hwnd_, kTimerRecording);
        KillTimer(hwnd_, kTimerRefresh);
        KillTimer(hwnd_, kTimerBlink);
        UnregisterHotKey(hwnd_, kHotkeyToggle);
        UnregisterHotKey(hwnd_, kHotkeyPause);
        SaveSettings();
        if (startThread_.joinable()) startThread_.join();
        recorder_.Stop();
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
    theme_ = MakeTheme(dark, BrandAccent(dark));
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
    rcTabSettings_ = {x0 + S(84), rcTabBar_.top, x0 + S(84) + S(104), rcTabBar_.bottom};

    if (tab_ == Tab::Record) {
        LayoutRecord();
    } else {
        LayoutSettings();
    }
}

void App::LayoutRecord() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int x0 = contentX_;
    int right = contentRight_;

    int top = rcTabBar_.bottom + S(18);
    rcSourceSeg_ = {x0, top, x0 + S(300), top + S(kControlHeight)};
    rcRefresh_ = {right - S(96), top, right, top + S(kControlHeight)};

    int headerTop = rcSourceSeg_.bottom + S(14);
    rcListHeader_ = {x0, headerTop, right, headerTop + S(18)};
    int listTop = rcListHeader_.bottom + S(6);

    int bottom = rc.bottom - S(16);
    rcStart_ = {right - S(176), bottom - S(kButtonHeight), right, bottom};
    rcOpenFolder_ = {rcStart_.left - S(8) - S(126), bottom - S(kButtonHeight),
                     rcStart_.left - S(8), bottom};
    rcStatus_ = {x0, rcStart_.top - S(24), right, rcStart_.top - S(6)};
    int divY = rcStatus_.top - S(8);
    rcDividerBottom_ = {x0, divY, right, divY + 1};

    int audioBottom = divY - S(14);
    rcAudioRow_ = {x0, audioBottom - S(kControlHeight), right, audioBottom};
    rcAudioSeg_ = {right - S(330), rcAudioRow_.top, right, rcAudioRow_.bottom};

    int listBottom = rcAudioRow_.top - S(14);
    rcList_ = {x0, listTop, right, std::max(listTop + S(60), listBottom)};
}

void App::LayoutSettings() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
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
    y = rcSetMinimizeRow_.bottom + S(18) + S(22);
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
    rcSetLogBtn_ = {right - S(120), rcSetLogRow_.top + S(6), right, rcSetLogRow_.bottom - S(6)};

    int bottom = rc.bottom - S(16);
    rcDone_ = {right - S(104), bottom - S(kButtonHeight), right, bottom};
    rcDividerBottom_ = {x0, bottom - S(kButtonHeight) - S(14), right,
                        bottom - S(kButtonHeight) - S(13)};
    rcStatus_ = {x0, rcDividerBottom_.top - S(24), right - S(120), rcDividerBottom_.top - S(6)};
}

void App::Paint(Graphics& g) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);
    g.Clear(theme_.windowBg);

    PaintHeader(g);
    PaintTabs(g);
    if (tab_ == Tab::Record)
        PaintRecord(g);
    else
        PaintSettings(g);
    PaintFooter(g);

    if (GetFocus() == hwnd_ && focused_ != UiId::None) {
        RECT rc = RectOf(focused_);
        if (rc.right > rc.left && rc.bottom > rc.top) DrawFocusRing(g, rc, S(kRadiusControl));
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
                        int selected, bool enabled) {
    if (count <= 0) return;
    int radius = S(kRadiusControl);
    FillRound(g, container, radius, theme_.segmentBg);
    StrokeRound(g, container, radius, theme_.controlStroke, S(1));

    int width = container.right - container.left;
    for (int i = 0; i < count; ++i) {
        int left = container.left + MulDiv(width, i, count);
        int right = (i == count - 1) ? container.right : container.left + MulDiv(width, i + 1, count);
        RECT item{left, container.top, right, container.bottom};
        bool isSelected = i == selected;
        bool hovered = enabled && hover_.id == items[i].id;
        if (isSelected) {
            RECT fill = item;
            InflateRect(&fill, -S(2), -S(2));
            FillRound(g, fill, radius - S(1), theme_.segmentSelected);
            StrokeRound(g, fill, radius - S(1), theme_.segmentSelectedStroke, S(1));
        } else if (hovered) {
            RECT fill = item;
            InflateRect(&fill, -S(2), -S(2));
            FillRound(g, fill, radius - S(1), theme_.hover);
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

void App::DrawSwitch(Graphics& g, const RECT& rc, bool on, bool enabled) {
    int h = rc.bottom - rc.top;
    int radius = h / 2;
    Color track = on ? theme_.accent : theme_.segmentBg;
    if (!enabled) track = Mix(track, theme_.windowBg, 0.5f);
    FillRound(g, rc, radius, track);
    StrokeRound(g, rc, radius, on ? WithAlpha(theme_.accent, 140) : theme_.controlStroke, S(1));

    int knob = h - S(6);
    int cx = on ? rc.right - S(3) - knob : rc.left + S(3);
    RECT knobRect{cx, rc.top + S(3), cx + knob, rc.bottom - S(3)};
    Color knobColor = enabled ? Rgb(255, 255, 255) : Rgb(235, 235, 235);
    FillRound(g, knobRect, knob / 2, knobColor);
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
    TabPaint tabs[2] = {
        {rcTabRecord_, L().tabRecord, tab_ == Tab::Record, UiId::TabRecord},
        {rcTabSettings_, L().tabSettings, tab_ == Tab::Settings, UiId::TabSettings},
    };

    for (const TabPaint& tab : tabs) {
        bool hovered = hover_.id == tab.id;
        Color color = tab.selected ? theme_.textPrimary
                                   : (hovered ? theme_.textPrimary : theme_.textSecondary);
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
    SegItem source[2] = {
        {L().sourceScreen, UiId::SourceScreen},
        {L().sourceWindow, UiId::SourceWindow},
    };
    DrawSegmented(g, rcSourceSeg_, source, 2, screenMode_ ? 0 : 1, !recording_);

    if (!screenMode_) {
        bool enabled = !recording_;
        bool hovered = enabled && hover_.id == UiId::Refresh;
        if (hovered) FillRound(g, rcRefresh_, S(kRadiusControl), theme_.hover);
        Color color = enabled ? (hovered ? theme_.textPrimary : theme_.textSecondary)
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

    int count = ItemCount();
    std::wstring header =
        screenMode_ ? FormatString(L().monitorsFmt, (int)monitors_.size())
                    : FormatString(L().windowsFmt, (int)windows_.size());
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
        if (screenMode_) {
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
        return;
    }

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

        bool selected = screenMode_ ? (i == selectedMonitor_) : (windows_[i].hwnd == selectedWindow_);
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
        if (screenMode_) {
            const MonitorEntry& monitor = monitors_[i];
            title = monitor.name;
            if (lang_ == Lang::En && title.rfind(L"Màn hình", 0) == 0)
                title = L"Display" + title.substr(8);
            subtitle = FormatString(L"%d × %d", monitor.rect.right - monitor.rect.left,
                                    monitor.rect.bottom - monitor.rect.top);
            if (monitor.refreshRate > 1) subtitle += FormatString(L"  ·  %u Hz", monitor.refreshRate);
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
        DrawLabel(g, title, selected ? fontBodyStrong_.get() : fontBody_.get(), rowTitle, titleRect);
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

    RECT audioLabel{rcAudioRow_.left, rcAudioRow_.top, rcAudioRow_.left + S(90), rcAudioRow_.bottom};
    DrawLabel(g, L().audio, fontBody_.get(),
              recording_ ? theme_.textDisabled : theme_.textPrimary, audioLabel);

    int audioCount = AudioOptionCount();
    SegItem audio[3];
    for (int i = 0; i < audioCount; ++i) {
        int mode = AudioOptionMode(i);
        audio[i].text = mode == 0 ? L().audioApp : (mode == 1 ? L().audioSystem : L().audioNone);
        audio[i].id = mode == 0 ? UiId::AudioApp : (mode == 1 ? UiId::AudioSystem : UiId::AudioNone);
    }
    DrawSegmented(g, rcAudioSeg_, audio, audioCount, AudioDisplaySelected(), !recording_);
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
    DrawSegmented(g, rcThemeSeg_, themeItems, 3, themeIndex, true);

    SegItem langItems[2] = {
        {L().languageVi, UiId::SetLangVi},
        {L().languageEn, UiId::SetLangEn},
    };
    DrawOptionRow(g, rcSetLangRow_, L().language, rcLangSeg_);
    DrawSegmented(g, rcLangSeg_, langItems, 2, lang_ == Lang::En ? 1 : 0, true);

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
    int audioSelected = screenMode_ ? (audioMode_ == 2 ? 1 : 0) : audioMode_;
    DrawOptionRow(g, rcSetAudioRow_, L().audio, rcSetAudioSeg_);
    DrawSegmented(g, rcSetAudioSeg_, audioItems, audioCount, audioSelected, !recording_);

    SegItem fpsItems[2] = {
        {L"30 FPS", UiId::Fps30},
        {L"60 FPS", UiId::Fps60},
    };
    DrawOptionRow(g, rcSetFpsRow_, L().frameRate, rcSetFpsSeg_);
    DrawSegmented(g, rcSetFpsSeg_, fpsItems, 2, fps_ == 60 ? 1 : 0, !recording_);

    SegItem qualityItems[2] = {
        {L().qualityStandard, UiId::QualityStandard},
        {L().qualityHigh, UiId::QualityHigh},
    };
    DrawOptionRow(g, rcSetQualityRow_, L().quality, rcSetQualitySeg_);
    DrawSegmented(g, rcSetQualitySeg_, qualityItems, 2, highQuality_ ? 1 : 0, !recording_);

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
    DrawSwitch(g, rcSetToggle_, minimizeOnStart_, true);

    RECT versionRect{rcSetLogRow_.left, rcSetLogRow_.top, rcSetLogBtn_.left - S(14),
                     rcSetLogRow_.top + S(22)};
    DrawLabel(g, FormatString(L().versionFmt, kVersion), fontBodyStrong_.get(), theme_.textPrimary,
              versionRect);
    RECT hotkeyRect{rcSetLogRow_.left, rcSetLogRow_.top + S(20), rcSetLogBtn_.left - S(14),
                    rcSetLogRow_.bottom - S(2)};
    DrawLabel(g, L().hotkeyInfo, fontSmall_.get(), theme_.textTertiary, hotkeyRect);
    DrawSecondaryButton(g, rcSetLogBtn_, L().openLog, kGlyphDocument, true,
                        hover_.id == UiId::OpenLog);
}

void App::PaintFooter(Graphics& g) {
    SolidBrush divider(theme_.divider);
    g.FillRectangle(&divider, rcDividerBottom_.left, rcDividerBottom_.top,
                    rcDividerBottom_.right - rcDividerBottom_.left, 1);

    if (tab_ == Tab::Record) {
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
        }
        DrawLabel(g, statusText_, fontStatus_.get(), statusColor, statusRect);

        bool openEnabled = !recording_ && !folder_.empty();
        DrawSecondaryButton(g, rcOpenFolder_, L().openFolder, kGlyphFolder, openEnabled,
                            openEnabled && hover_.id == UiId::OpenFolder);

        if (starting_) {
            DrawPrimaryButton(g, rcStart_, L().startingButton, nullptr, false, false, false);
        } else if (recording_) {
            DrawPrimaryButton(g, rcStart_, L().stop, kGlyphStop, true, hover_.id == UiId::Start,
                              true);
        } else {
            DrawPrimaryButton(g, rcStart_, L().start, kGlyphPlay, true, hover_.id == UiId::Start,
                              false);
        }
    } else {
        DrawPrimaryButton(g, rcDone_, L().done, nullptr, true, hover_.id == UiId::Done, false);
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
        } else {
            RefreshSources(true);
        }
    }
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

int App::VisibleRows() const {
    int available = (rcList_.bottom - rcList_.top) - S(8);
    return std::max(1, available / S(kRowHeight));
}

int App::ItemCount() const {
    return screenMode_ ? (int)monitors_.size() : (int)windows_.size();
}

int App::AudioOptionCount() const { return screenMode_ ? 2 : 3; }

int App::AudioOptionMode(int index) const {
    if (screenMode_) return index == 0 ? 1 : 2;
    return index;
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
    if (screenMode_) {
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
    if (recording_) {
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
    if (recording_) {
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
    if (PtInRect(&rcTabSettings_, pt)) return {UiId::TabSettings, -1};

    if (tab_ == Tab::Record) {
        if (PtInRect(&rcSourceSeg_, pt)) {
            int index = SegmentIndex(rcSourceSeg_, 2, pt);
            return {index == 0 ? UiId::SourceScreen : UiId::SourceWindow, -1};
        }
        if (!screenMode_ && PtInRect(&rcRefresh_, pt)) return {UiId::Refresh, -1};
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
                              : (mode == 1 ? UiId::AudioSystem : UiId::AudioNone),
                    -1};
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
        if (PtInRect(&rcSetLogBtn_, pt)) return {UiId::OpenLog, -1};
        if (PtInRect(&rcDone_, pt)) return {UiId::Done, -1};
    }
    return {};
}

RECT App::RectOf(UiId id) const {
    switch (id) {
    case UiId::TabRecord:
        return rcTabRecord_;
    case UiId::TabSettings:
        return rcTabSettings_;
    case UiId::SourceScreen:
    case UiId::SourceWindow:
        return rcSourceSeg_;
    case UiId::Refresh:
        return rcRefresh_;
    case UiId::List:
        return rcList_;
    case UiId::AudioApp:
    case UiId::AudioSystem:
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
    case UiId::OpenLog:
        return rcSetLogBtn_;
    case UiId::OpenFolder:
        return rcOpenFolder_;
    case UiId::Start:
        return rcStart_;
    case UiId::Done:
        return rcDone_;
    default:
        return RECT{};
    }
}

std::vector<UiId> App::FocusOrder() const {
    std::vector<UiId> order{UiId::TabRecord, UiId::TabSettings};
    if (tab_ == Tab::Record) {
        order.push_back(UiId::SourceScreen);
        if (!screenMode_) order.push_back(UiId::Refresh);
        order.push_back(UiId::List);
        order.push_back(UiId::AudioApp);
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

    if (focused_ == UiId::TabRecord || focused_ == UiId::TabSettings) {
        if (vk == VK_LEFT && tab_ == Tab::Settings) {
            tab_ = Tab::Record;
            focused_ = UiId::TabRecord;
            OnTabChanged();
        } else if (vk == VK_RIGHT && tab_ == Tab::Record) {
            tab_ = Tab::Settings;
            focused_ = UiId::TabSettings;
            OnTabChanged();
        }
        return;
    }

    if (focused_ == UiId::List) {
        if (vk != VK_UP && vk != VK_DOWN) return;
        int count = ItemCount();
        if (count == 0) return;
        int current = 0;
        if (screenMode_) {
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
        if (screenMode_)
            selectedMonitor_ = next;
        else
            selectedWindow_ = windows_[next].hwnd;
        EnsureRowVisible(next);
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (focused_ == UiId::SourceScreen || focused_ == UiId::SourceWindow) {
        if (vk == VK_LEFT && !screenMode_) {
            screenMode_ = true;
            if (audioMode_ == 0) audioMode_ = 1;
            focused_ = UiId::SourceScreen;
            OnTabChanged();
        } else if (vk == VK_RIGHT && screenMode_) {
            screenMode_ = false;
            focused_ = UiId::SourceWindow;
            OnTabChanged();
        }
        return;
    }

    if (focused_ == UiId::AudioApp || focused_ == UiId::AudioSystem || focused_ == UiId::AudioNone) {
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
        focused_ = audioMode_ == 0 ? UiId::AudioApp
                                   : (audioMode_ == 1 ? UiId::AudioSystem : UiId::AudioNone);
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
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
    if (recording_) {
        switch (id) {
        case UiId::SourceScreen:
        case UiId::SourceWindow:
        case UiId::Refresh:
        case UiId::List:
        case UiId::AudioApp:
        case UiId::AudioSystem:
        case UiId::AudioNone:
        case UiId::Fps30:
        case UiId::Fps60:
        case UiId::QualityStandard:
        case UiId::QualityHigh:
        case UiId::OpenFolder:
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
    case UiId::TabSettings:
        if (tab_ != Tab::Settings) {
            tab_ = Tab::Settings;
            OnTabChanged();
        }
        break;
    case UiId::SourceScreen:
        if (!screenMode_) {
            screenMode_ = true;
            if (audioMode_ == 0) audioMode_ = 1;
            OnTabChanged();
        }
        break;
    case UiId::SourceWindow:
        if (screenMode_) {
            screenMode_ = false;
            OnTabChanged();
        }
        break;
    case UiId::Refresh:
        if (!screenMode_) {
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
    if (recording_) return;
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
    // App-only audio needs a target process; full-screen capture has none.
    if (screenMode_ && audioMode_ == 0) audioMode_ = 1;

    if (screenMode_) {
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
    settings.captureWindow = !screenMode_;
    if (screenMode_) {
        settings.monitor = monitors_[selectedMonitor_].monitor;
    } else {
        settings.hwnd = selectedWindow_;
    }
    settings.audioEnabled = audioMode_ != 2;
    settings.systemAudio = audioMode_ == 1;
    settings.fps = (UINT)fps_;
    settings.quality = highQuality_ ? Quality::High : Quality::Standard;
    settings.outputPath = MakeOutputPath();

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

    recorder_.Stop();
    recording_ = false;
    paused_ = false;

    KillTimer(hwnd_, kTimerRecording);
    KillTimer(hwnd_, kTimerBlink);
    lastFile_ = recorder_.OutputPath();
    if (lastFile_.empty() || !FileExists(lastFile_)) lastFile_.clear();

    HideHud();

    if (minimizedByUs_) {
        minimizedByUs_ = false;
        ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
    }

    UpdateStatusText();
    UpdateTitle();
    InvalidateRect(hwnd_, nullptr, FALSE);
    stopping_ = false;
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
        } else if (arg == L"--hwnd") {
            std::wstring value = next(L"--hwnd");
            hwnd = (HWND)(uintptr_t)wcstoull(value.c_str(), nullptr, 0);
        } else if (arg == L"--monitor") {
            monitor = _wtoi(next(L"--monitor").c_str());
        } else if (arg == L"--audio") {
            std::wstring value = next(L"--audio");
            if (value == L"system") audioMode = 1;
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
    settings.systemAudio = audioMode == 1;
    settings.outputPath = output;

    if (!captureWindow) {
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







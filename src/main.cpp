#include "common.h"
#include "creds.h"
#include "l10n.h"
#include "recorder.h"
#include "scene.h"
#include "winlist.h"

#include <dwmapi.h>
#include <gdiplus.h>
#include <mfapi.h>
#include <objidl.h>
#include <shellapi.h>
#include <timeapi.h>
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
const wchar_t* kVersion = L"1.5.0";

constexpr int kHotkeyToggle = 1;
constexpr int kHotkeyPause = 2;
constexpr int kHotkeyShow = 3;
constexpr int kHotkeyLive = 4;
constexpr UINT_PTR kTimerRecording = 1;
constexpr UINT_PTR kTimerRefresh = 2;
constexpr UINT_PTR kTimerBlink = 3;
constexpr UINT_PTR kTimerAnim = 4;
constexpr UINT_PTR kTimerSave = 5;
constexpr UINT WM_EC_START_DONE = WM_APP + 13;
constexpr UINT WM_EC_STOP_DONE = WM_APP + 14;
constexpr UINT WM_EC_PREVIEW_FRAME = WM_APP + 15;
constexpr UINT WM_EC_TRAY = WM_APP + 16;
constexpr UINT WM_EC_PREVIEW_STATE = WM_APP + 17;
constexpr UINT WM_EC_SOURCES_READY = WM_APP + 18;
constexpr UINT WM_EC_SETTINGS_SAVED = WM_APP + 19;
// Sent by a second launch of EasyCapture so the already running instance
// restores itself from the tray/minimized instead of opening a second tray icon.
constexpr UINT WM_EC_ACTIVATE = WM_APP + 20;

constexpr UINT kTrayId = 1;
constexpr UINT kTrayShow = 1001;
constexpr UINT kTrayRecord = 1002;
constexpr UINT kTrayPause = 1003;
constexpr UINT kTrayFolder = 1004;
constexpr UINT kTraySettings = 1005;
constexpr UINT kTrayExit = 1006;
constexpr UINT kTrayLive = 1007;

// Launcher layout, logical pixels at 96 dpi. The custom scene (with its live
// preview) is the centerpiece; audio, destination and the two actions sit
// directly under it. Everything else lives behind the gear.
constexpr int kLogicalWidth = 560;
constexpr int kLogicalHeight = 700;
constexpr int kMinClientWidth = 500;
constexpr int kMinClientHeight = 640;

// The scene editor is the one view that needs room. It keeps the same window,
// just a larger client area while it is open.
constexpr int kSceneLogicalWidth = 880;
constexpr int kSceneLogicalHeight = 600;
constexpr int kSceneMinClientWidth = 720;
constexpr int kSceneMinClientHeight = 500;

constexpr int kMargin = 20;
constexpr int kRadiusCard = 8;
constexpr int kRadiusControl = 4;
constexpr int kRowHeight = 40;

// Recording HUD: a small floating control bar, excluded from capture.
constexpr int kHudWidth = 292;
constexpr int kHudHeight = 52;
constexpr int kHudShadow = 18;

enum SegSlot {
    SegAudio = 0,
    SegTheme = 1,
    SegLang = 2,
    SegFps = 3,
    SegQuality = 4,
    SegSwitchMinimize = 5,
    SegSwitchTray = 6,
    SegSceneKey = 7,
    SegSwitchMic = 8,
    SegStreamTarget = 9,
    SegCount = 10,
};

// Segoe Fluent Icons / Segoe MDL2 Assets glyphs.
constexpr wchar_t kGlyphRefresh[] = L"\uE72C";
constexpr wchar_t kGlyphFolder[] = L"\uE8B7";
constexpr wchar_t kGlyphMonitor[] = L"\uE7F4";
constexpr wchar_t kGlyphPlay[] = L"\uE768";
constexpr wchar_t kGlyphPause[] = L"\uE769";
constexpr wchar_t kGlyphStop[] = L"\uE71A";
constexpr wchar_t kGlyphAdd[] = L"\uE710";
constexpr wchar_t kGlyphDelete[] = L"\uE74D";
constexpr wchar_t kGlyphLayers[] = L"\uE81E";
constexpr wchar_t kGlyphWindow[] = L"\uE737";
constexpr wchar_t kGlyphVolume[] = L"\uE767";
constexpr wchar_t kGlyphMute[] = L"\uE74F";
constexpr wchar_t kGlyphClose[] = L"\uE711";
constexpr wchar_t kGlyphSettings[] = L"\uE713";
constexpr wchar_t kGlyphChevron[] = L"\uE76C";
constexpr wchar_t kGlyphBack[] = L"\uE72B";
constexpr wchar_t kGlyphInfo[] = L"\uE946";
constexpr wchar_t kGlyphUp[] = L"\uE74A";
constexpr wchar_t kGlyphDown[] = L"\uE74B";
constexpr wchar_t kGlyphCheck[] = L"\uE73E";
constexpr wchar_t kGlyphMic[] = L"\uE720";
constexpr wchar_t kGlyphWave[] = L"\uE767";
constexpr wchar_t kGlyphVideo[] = L"\uE714";
constexpr wchar_t kGlyphGlobe[] = L"\uE774";
constexpr wchar_t kGlyphCopy[] = L"\uE8C8";
constexpr wchar_t kGlyphCut[] = L"\uE8C6";
constexpr wchar_t kGlyphPaste[] = L"\uE77F";
constexpr wchar_t kGlyphUndo[] = L"\uE7A7";
constexpr wchar_t kGlyphRedo[] = L"\uE7A6";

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

std::wstring DefaultStreamUrl(int target) {
    switch (target) {
    case 0:
        return L"rtmp://a.rtmp.youtube.com/live2";
    case 1:
        return L"rtmp://live.twitch.tv/app";
    default:
        return L"";
    }
}

std::wstring TrimSpaces(const std::wstring& text) {
    size_t start = 0, end = text.size();
    while (start < end && iswspace(text[start])) ++start;
    while (end > start && iswspace(text[end - 1])) --end;
    return text.substr(start, end - start);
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
    Color shadow;
    Color scrim;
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

float EaseOutQuint(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    float inv = 1.0f - t;
    return 1.0f - inv * inv * inv * inv * inv;
}

float EaseInOutCubic(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t < 0.5f ? 4.0f * t * t * t : 1.0f - std::pow(-2.0f * t + 2.0f, 3.0f) / 2.0f;
}

// Critically-damped-ish spring used for hover and panel motion.
struct Spring {
    float value = 0.0f;
    float target = 0.0f;
    float velocity = 0.0f;

    void Reset(float v) {
        value = v;
        target = v;
        velocity = 0.0f;
    }
    void Step(float dt, float stiffness = 420.0f, float damping = 34.0f) {
        float force = (target - value) * stiffness - velocity * damping;
        velocity += force * dt;
        value += velocity * dt;
        if (std::fabs(target - value) < 0.0006f && std::fabs(velocity) < 0.01f) {
            value = target;
            velocity = 0.0f;
        }
    }
    bool Active() const {
        return std::fabs(target - value) > 0.0008f || std::fabs(velocity) > 0.01f;
    }
};

// Smoothly interpolates the whole palette so theme changes do not flash.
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
    r.shadow = LerpColor(a.shadow, b.shadow, t);
    r.scrim = LerpColor(a.scrim, b.scrim, t);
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
        if (Luminance(accent) < 0.40f) accent = Mix(accent, Rgb(255, 255, 255), 0.40f);
    } else {
        if (Luminance(accent) > 0.62f) accent = Mix(accent, Rgb(0, 0, 0), 0.34f);
    }
    t.accent = accent;
    t.onAccent = Luminance(accent) > 0.55f ? Rgb(16, 16, 16) : Rgb(255, 255, 255);
    t.accentHover = dark ? Mix(accent, Rgb(255, 255, 255), 0.10f)
                         : Mix(accent, Rgb(0, 0, 0), 0.06f);
    t.accentPressed = dark ? Mix(accent, Rgb(0, 0, 0), 0.16f)
                           : Mix(accent, Rgb(0, 0, 0), 0.14f);
    t.accentSubtle = WithAlpha(accent, dark ? 30 : 16);
    t.accentBorder = WithAlpha(accent, dark ? 120 : 70);

    if (dark) {
        t.windowBg = Rgb(32, 32, 32);
        t.cardBg = Rgb(43, 43, 43);
        t.cardStroke = Rgb(58, 58, 58);
        t.divider = Rgb(58, 58, 58);
        t.hover = Color(20, 255, 255, 255);
        t.pressed = Color(34, 255, 255, 255);
        t.textPrimary = Rgb(255, 255, 255);
        t.textSecondary = Rgb(205, 205, 205);
        t.textTertiary = Rgb(154, 154, 154);
        t.textDisabled = Rgb(110, 110, 110);
        t.controlBg = Rgb(49, 49, 49);
        t.controlBgHover = Rgb(58, 58, 58);
        t.controlStroke = Rgb(66, 66, 66);
        t.controlStrokeHover = Rgb(92, 92, 92);
        t.segmentBg = Rgb(38, 38, 38);
        t.segmentSelected = Rgb(58, 58, 58);
        t.segmentSelectedStroke = Rgb(80, 80, 80);
        t.focus = accent;
        t.success = Rgb(108, 203, 95);
        t.warning = Rgb(240, 180, 41);
        t.shadow = Color(32, 0, 0, 0);
        t.scrim = Color(120, 0, 0, 0);
    } else {
        t.windowBg = Rgb(243, 243, 243);
        t.cardBg = Rgb(255, 255, 255);
        t.cardStroke = Rgb(229, 229, 229);
        t.divider = Rgb(232, 232, 232);
        t.hover = Color(14, 0, 0, 0);
        t.pressed = Color(24, 0, 0, 0);
        t.textPrimary = Rgb(26, 26, 26);
        t.textSecondary = Rgb(93, 93, 93);
        t.textTertiary = Rgb(138, 138, 138);
        t.textDisabled = Rgb(184, 184, 184);
        t.controlBg = Rgb(251, 251, 251);
        t.controlBgHover = Rgb(245, 245, 245);
        t.controlStroke = Rgb(222, 222, 222);
        t.controlStrokeHover = Rgb(196, 196, 196);
        t.segmentBg = Rgb(237, 237, 237);
        t.segmentSelected = Rgb(255, 255, 255);
        t.segmentSelectedStroke = Rgb(214, 214, 214);
        t.focus = accent;
        t.success = Rgb(15, 123, 15);
        t.warning = Rgb(157, 93, 0);
        t.shadow = Color(20, 0, 0, 0);
        t.scrim = Color(84, 0, 0, 0);
    }
    t.danger = dark ? Rgb(232, 90, 98) : Rgb(196, 43, 52);
    t.dangerHover = dark ? Rgb(244, 110, 118) : Rgb(214, 58, 68);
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
    if (fill.GetA() == 0 || rc.right <= rc.left || rc.bottom <= rc.top) return;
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
    if (stroke.GetA() == 0 || rc.right <= rc.left || rc.bottom <= rc.top) return;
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

// The painters own their fonts in unique_ptr members, so let them pass those
// straight through instead of writing .get() at every call site.
void DrawLabel(Graphics& g, const std::wstring& text, const std::unique_ptr<Font>& font,
               const Color& color, const RECT& rc, StringAlignment align = StringAlignmentNear,
               StringTrimming trim = StringTrimmingEllipsisCharacter, bool wrap = false) {
    DrawLabel(g, text, font.get(), color, rc, align, trim, wrap);
}

void DrawLabel(Graphics& g, const wchar_t* text, const std::unique_ptr<Font>& font,
               const Color& color, const RECT& rc, StringAlignment align = StringAlignmentNear,
               StringTrimming trim = StringTrimmingEllipsisCharacter, bool wrap = false) {
    DrawLabel(g, text, font.get(), color, rc, align, trim, wrap);
}

// Small glyphs are drawn as text in Segoe Fluent Icons, centred in a box. They
// stay perfectly crisp because GDI+ renders them with grid fitting.
void DrawGlyph(Graphics& g, const wchar_t* glyph, const Font* font, const Color& color,
               const RECT& rc) {
    if (!glyph || !*glyph || !font) return;
    SolidBrush brush(color);
    StringFormat format;
    format.SetAlignment(StringAlignmentCenter);
    format.SetLineAlignment(StringAlignmentCenter);
    format.SetFormatFlags(StringFormatFlagsNoWrap);
    g.DrawString(glyph, -1, font, ToRectF(rc), &format, &brush);
}

void DrawGlyph(Graphics& g, const wchar_t* glyph, const std::unique_ptr<Font>& font,
               const Color& color, const RECT& rc) {
    DrawGlyph(g, glyph, font.get(), color, rc);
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

RectF TextBounds(Graphics& g, const std::wstring& text, const std::unique_ptr<Font>& font) {
    return TextBounds(g, text, font.get());
}

void FillCircle(Graphics& g, int cx, int cy, int r, const Color& color) {
    if (r <= 0) return;
    SolidBrush brush(color);
    g.FillEllipse(&brush, cx - r, cy - r, r * 2, r * 2);
}

void StrokeCircle(Graphics& g, int cx, int cy, int r, const Color& color, int width) {
    if (r <= 0) return;
    Pen pen(color, (REAL)width);
    g.DrawEllipse(&pen, cx - r, cy - r, r * 2, r * 2);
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

int GetEncoderClsid(const WCHAR* mime, CLSID* clsid) {
    UINT count = 0, size = 0;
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

// Tab only survives as the --preview-tab selector for documentation shots.
enum class Tab { Record, Scene, Settings, Menu, Stream };
enum class ThemeMode { System, Light, Dark };
enum class View { Home, Scene };

enum class UiId {
    None,
    SettingsButton,
    SettingsPanel,
    SettingsClose,
    SettingsScrim,
    ThemeSystem,
    ThemeLight,
    ThemeDark,
    LangVi,
    LangEn,
    Fps30,
    Fps60,
    QualityStandard,
    QualityHigh,
    Folder,
    MinimizeToggle,
    TrayToggle,
    SceneEdit,
    OpenLog,
    SourceCard,
    MenuRefresh,
    MenuRow,
    MenuSceneEdit,
    MenuScrim,
    AudioApp,
    AudioSystem,
    AudioBoth,
    AudioNone,
    MicToggle,
    Destination,
    Live,
    Record,
    Pause,
    Stop,
    LastFile,
    StreamDialog,
    StreamScrim,
    StreamClose,
    StreamTargetYoutube,
    StreamTargetTwitch,
    StreamTargetCustom,
    StreamUrl,
    StreamKey,
    StreamKeyClear,
    StreamSave,
    StreamCancel,
    Back,
    SceneBg,
    SceneAdd,
    SceneClear,
    SceneLayer,
    SceneCanvas,
    SceneOpacity,
    SceneKey,
    SceneAudio,
    SceneUp,
    SceneDown,
    SceneRemove,
    SceneUndo,
    SceneRedo,
    SceneCopy,
    SceneCut,
    ScenePaste,
    SceneDuplicate,
};

struct Hit {
    UiId id = UiId::None;
    int row = -1;
};

struct SegItem {
    const wchar_t* text;
    UiId id;
};

struct SourceRow {
    int kind = 0;  // 0 = display, 1 = window, 2 = custom scene
    int index = -1;
    std::wstring title;
    std::wstring sub;
};

class App {
public:
    App() = default;
    ~App();

    HRESULT Create(HINSTANCE instance, int showCommand);
    int RunMessageLoop();
    bool SavePreview(const std::wstring& path, int forcedTheme, Lang forcedLang, Tab tab,
                     bool demo, bool recording = false);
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
    // Fonts are sized in whole device pixels: a fractional em (14px at 125% is
    // 17.5px) is one of the reasons GDI+ text looked soft and pixelly.
    float SF(float v) const {
        return (float)std::max(1, (int)std::lround((double)v * (double)dpi_ / 96.0));
    }
    const Strings& L() const { return LocalizedStrings(lang_); }

    void ApplyInitialSize();
    void ResizeForView(bool scene);
    void BuildFonts();
    void ReleaseFonts();
    void ApplyTheme(bool force);
    void ApplyDwmAttributes();

    void Layout();
    void LayoutHome();
    void LayoutScene();
    void LayoutSettings();
    void LayoutSourceMenu();
    void LayoutStreamDialog();

    void Paint(Graphics& g);
    // True when a section of the UI intersects the region currently being
    // repainted. Lets the painters skip work for untouched areas.
    bool ClipHits(const RECT& rc) const;
    RECT paintClip_{};
    void PaintHome(Graphics& g);
    void PaintScene(Graphics& g);
    void PaintSceneInspector(Graphics& g);
    void PaintSettings(Graphics& g);
    void PaintSourceMenu(Graphics& g);
    void PaintStreamDialog(Graphics& g);
    void PaintFooter(Graphics& g);
    void EnsureBackbuffer(HDC reference, int width, int height);

    void DrawFocusRing(Graphics& g, const RECT& rc, int radius);
    void DrawSegmented(Graphics& g, const RECT& container, const SegItem* items, int count,
                       int selected, bool enabled, int slot);
    void DrawSwitch(Graphics& g, const RECT& rc, bool on, bool enabled, int slot);
    void DrawButton(Graphics& g, const RECT& rc, const std::wstring& text, const wchar_t* glyph,
                    const Color& fill, const Color& stroke, const Color& textColor, bool enabled,
                    bool hovered, bool pressed);
    void DrawIconButton(Graphics& g, const RECT& rc, const wchar_t* glyph, bool enabled,
                        bool hovered, bool active);
    void DrawSlider(Graphics& g, const RECT& rc, float value, bool enabled);
    void DrawSectionLabel(Graphics& g, const RECT& rc, const std::wstring& text);
    void DrawMenuRow(Graphics& g, int row, const RECT& rc);


    void StartAnimations();
    void StopAnimations();
    void TickAnimations();
    bool AnimationsActive() const;
    float HoverT(UiId id) const;
    float SegPos(int slot, float target);

    void OnViewChanged();
    void OpenSettings(bool open);
    void OpenSourceMenu(bool open);
    void OpenStreamDialog(bool startOnSave = false);
    void CloseStreamDialog();
    void SelectStreamTarget(int target);
    void SaveStreamDialog();
    void ClearStreamKey();
    void HandleTextChar(wchar_t ch);
    void PasteIntoTextField();
    void BuildSourceMenu();
    void ActivateMenuRow(int row);
    void EnsureMenuRowVisible(int row);
    int MenuVisibleRows() const;

    void LoadSettings();
    void SaveSettings();
    void WriteSettings() const;
    void LoadScene();
    void SaveScene();
    void WriteScene() const;
    void FlushPendingWrites();
    void RefreshSources(bool force);
    void RequestSourceScan(bool force);
    void ScanWindowsAsync();
    void RefreshMonitors();
    void ApplyWindowList(std::vector<AppWindow>&& list);
    void InvalidateOf(UiId id);
    void InvalidateHoverChange(UiId previous, UiId next);
    void TickInvalidateRegion();
    void EnsureSelection();
    void SetupDemoData();
    void ChooseFolder();
    std::vector<AppWindow> SceneWindowChoices();
    void ChooseSceneBackground();
    void AddSceneLayer();
    void RemoveSelectedLayer();
    void MoveSelectedLayer(int delta);
    void ClearSceneLayers();
    void PushUndoSnapshot();
    void RestoreLayerSnapshot(const std::vector<SceneLayer>& layers);
    void UndoLayerEdit();
    void RedoLayerEdit();
    void CopySelectedLayer();
    void CutSelectedLayer();
    void PasteLayer();
    void DuplicateSelectedLayer();
    void PushSceneToRecorder();

    void ToggleRecording();
    void ToggleLive();
    void StartRecording();
    void StartLiveStream();
    bool BeginCapture(bool live);
    void StopRecording();
    void TogglePause();
    bool LiveActive() const { return recording_ && liveMode_; }
    std::wstring CurrentStreamUrl(int target) const;
    std::wstring StreamSecretTarget(int target) const;
    bool StreamHasKey(int target) const;
    const wchar_t* StreamTargetName(int target) const;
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

    int AudioOptionCount() const;
    int AudioOptionMode(int index) const;
    SegItem AudioSegmentItem(int index) const;
    int AudioSelectedIndex() const;
    UiId AudioUiId(int mode) const;

    SIZE TargetSize() const;
    std::wstring TargetName() const;
    std::wstring SceneBackgroundName() const;
    SIZE SceneAspectSize() const;
    int SelectedLayerIndex() const;
    RECT LayerRectOnCanvas(const SceneLayer& layer) const;
    RECT LayerHandle(int index, int corner) const;
    void ApplyLayerDrag(POINT pt);
    std::wstring MakeOutputPath() const;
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

    void CreateTray();
    void DestroyTray();
    void UpdateTrayTip();
    void ShowTrayMenu(POINT pt);
    void HideToTray(bool balloon);
    void ShowFromTray();
    void ExitApplication();

    void UpdatePreview(bool force);
    void UpdatePreviewVisibility();
    void SyncPreviewScene();
    void StopPreview();
    void StartPreview();
    void RestartPreview();
    void PreviewLoop();

    HINSTANCE instance_ = nullptr;
    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;

    FontFamily* family_ = nullptr;
    FontFamily* familySemi_ = nullptr;
    FontFamily* familyIcon_ = nullptr;
    std::unique_ptr<Font> fontBrand_, fontTitle_, fontBody_, fontBodyStrong_, fontSmall_,
        fontSmallStrong_, fontTiny_, fontCaption_, fontButton_, fontIcon_, fontIconSmall_,
        fontIconLarge_, fontTimer_, fontHudTimer_, fontHudSmall_;
    bool semiIsFamily_ = false;
    std::unique_ptr<Bitmap> appIcon_;

    HDC memDC_ = nullptr;
    HBITMAP memBmp_ = nullptr;
    HGDIOBJ memOld_ = nullptr;
    int memWidth_ = 0;
    int memHeight_ = 0;

    Theme theme_{};
    View view_ = View::Home;
    ThemeMode themeMode_ = ThemeMode::System;
    Lang lang_ = Lang::Vi;

    // Home.
    RECT rcGear_{}, rcTitle_{}, rcSceneCard_{}, rcSceneHead_{}, rcSceneSummary_,
        rcSceneEditBtn_{}, rcHomePreview_{}, rcSource_{}, rcSourceTile_{}, rcDest_, rcDestIcon_{},
        rcAudioLabel_{}, rcMic_{}, rcMicSwitch_, rcAudioRow_{}, rcAudio_[4]{}, rcLive_{},
        rcTimer_{}, rcRecord_{}, rcPause_{}, rcStop_{}, rcHint_{}, rcFooter_{}, rcFooterLink_{};
    RECT rcHomePreviewPlaceholder_{};

    // Source flyout.
    RECT rcMenu_{}, rcMenuHeader_{}, rcMenuList_{}, rcMenuRefresh_{}, rcMenuEdit_{};
    bool sourceMenuOpen_ = false;
    int menuScroll_ = 0;
    int menuFocus_ = -1;
    std::vector<SourceRow> menuRows_;

    // Settings flyout.
    RECT rcSetPanel_{}, rcSetClose_{}, rcSetTheme_{}, rcSetLang_{}, rcSetFps_,
        rcSetQuality_{}, rcSetFolder_{}, rcSetMin_{}, rcSetTray_{}, rcSetScene_{}, rcSetLog_{},
        rcSetVersion_{}, rcSetDiv_[3]{};
    bool settingsOpen_ = false;

    // Live stream settings dialog.
    bool streamDialogOpen_ = false;
    Spring streamAnim_{};
    int streamTargetEdit_ = 0;
    std::wstring streamUrlEdit_;
    std::wstring streamKeyEdit_;
    std::wstring streamError_;
    std::wstring streamUrlDrafts_[3];
    int streamField_ = 1;  // 0 = URL, 1 = stream key
    bool streamSelectAll_ = false;
    bool streamStartOnSave_ = false;
    RECT rcStreamPanel_{}, rcStreamClose_{}, rcStreamTitle_{}, rcStreamTargetLabel_,
        rcStreamTarget_{}, rcStreamUrlLabel_{}, rcStreamUrl_{}, rcStreamKeyLabel_,
        rcStreamKey_{}, rcStreamNote_{}, rcStreamError_{}, rcStreamClear_{}, rcStreamSave_,
        rcStreamCancel_{};

    // Scene editor (member names kept in sync with the scene helpers).
    RECT rcBack_{}, rcSceneTitle_{}, rcSceneBgBtn_{}, rcSceneAdd_{}, rcSceneClear_{},
        rcSceneCanvasCard_{}, rcSceneCanvas_{}, sceneView_{}, rcInspector_{}, rcLayerLabel_{},
        rcLayerList_{}, rcSceneOpacity_{}, rcSceneOpacityLabel_{}, rcSceneKeyLabel_{},
        rcSceneKey_, rcSceneAudio_, rcLayerUp_, rcLayerDown_, rcSceneRemove_, rcSceneHint_{},
        rcSceneEmpty_{}, rcLayerActions_{}, rcLayerUndo_{}, rcLayerRedo_{}, rcLayerCopy_{},
        rcLayerCut_{}, rcLayerPaste_{}, rcLayerDuplicate_{};

    bool screenMode_ = false;
    bool sceneMode_ = false;
    HWND selectedWindow_ = nullptr;
    int selectedMonitor_ = 0;
    int audioMode_ = 1;  // 0 = app, 1 = system, 2 = none, 3 = both
    int fps_ = 60;
    bool highQuality_ = true;
    bool minimizeOnStart_ = true;
    bool closeToTray_ = true;
    bool mic_ = false;
    int streamTarget_ = 0;
    std::wstring streamUrls_[3];
    std::wstring folder_;

    std::vector<AppWindow> windows_;
    std::vector<MonitorEntry> monitors_;

    Recorder recorder_;
    std::thread startThread_;
    std::thread stopThread_;
    bool starting_ = false;
    bool recording_ = false;
    bool stopping_ = false;
    bool liveMode_ = false;
    bool liveEnded_ = false;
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
    // Windows only paints focus rings for keyboard users.
    bool focusVisible_ = false;
    UiId pressed_ = UiId::None;
    bool mouseDown_ = false;
    bool mouseTracked_ = false;
    POINT mousePt_{};

    std::wstring settingsPath_;
    bool settingsLoaded_ = false;
    bool settingsDirty_ = false;
    bool sceneDirty_ = false;
    bool saveTimerRunning_ = false;

    // Window enumeration runs on a worker thread: it opens processes, queries
    // window icons and pokes foreign windows, none of which may block input.
    std::thread scanThread_;
    std::mutex scanMutex_;
    std::vector<AppWindow> scanWindows_;
    std::atomic<bool> scanBusy_{false};
    std::atomic<bool> scanAgain_{false};
    bool scanForce_ = false;
    std::wstring trayTipCache_;

    // Custom scene.
    SceneConfig scene_;
    int selectedLayer_ = -1;
    int layerScroll_ = 0;
    std::vector<SceneLayer> layerClipboard_;
    std::vector<std::vector<SceneLayer>> undoStack_;
    std::vector<std::vector<SceneLayer>> redoStack_;
    bool dragUndoPushed_ = false;
    bool opacityUndoPushed_ = false;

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
    // WGC/pipeline teardown is slow and sometimes waits on the captured app.
    // The UI thread hands the join to this thread so it never freezes on it.
    std::thread previewReaper_;
    std::atomic<bool> previewRunning_{false};
    std::atomic<UINT> previewGeneration_{0};
    std::atomic<UINT64> previewPostMs_{0};
    std::vector<BYTE> previewPixels_;
    std::unique_ptr<Bitmap> previewBitmap_;
    UINT previewWidth_ = 0;
    UINT previewHeight_ = 0;

    // UI animation.
    Theme themeFrom_{}, themeTo_{};
    float themeT_ = 1.0f;
    float pageT_ = 1.0f;
    float animDt_ = 0.016f;
    UINT64 lastAnimMs_ = 0;
    bool animTimerRunning_ = false;
    float segAnim_[SegCount] = {};
    float segVel_[SegCount] = {};
    float segTarget_[SegCount] = {};
    bool segInit_[SegCount] = {};
    std::unordered_map<int, Spring> hoverAnim_;
    Spring settingsAnim_{};
    Spring menuAnim_{};
    Spring layerScrollAnim_{};
    Spring hudPauseAnim_{};
    Spring hudStopAnim_{};
    // Last painted rectangle of each segmented control / switch slot, so an
    // animation only repaints the control that is actually moving.
    RECT segRect_[SegCount]{};
    float pulseT_ = 0.0f;
    float hudAppear_ = 0.0f;
    UINT64 lastHudAnimMs_ = 0;

    // Notification area.
    bool trayAdded_ = false;
    bool trayBalloonShown_ = false;
    bool exitRequested_ = false;
    HICON trayIcon_ = nullptr;
    bool trayIconOwned_ = false;
};

App::~App() {
    if (startThread_.joinable()) startThread_.join();
    if (stopThread_.joinable()) stopThread_.join();
    if (scanThread_.joinable()) scanThread_.join();
    if (previewReaper_.joinable()) previewReaper_.join();
    if (previewThread_.joinable()) previewThread_.join();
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
                                CW_USEDEFAULT, CW_USEDEFAULT, 560, 520, nullptr, nullptr, instance,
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
        RegisterHotKey(hwnd_, kHotkeyLive, MOD_NOREPEAT, VK_F10);
        RegisterHotKey(hwnd_, kHotkeyPause, MOD_NOREPEAT, VK_F8);
        // Summon EasyCapture from anywhere while it sits in the tray, the same
        // way Win+Shift+S brings up Snipping Tool.
        RegisterHotKey(hwnd_, kHotkeyShow, MOD_CONTROL | MOD_ALT | MOD_NOREPEAT, 'E');
        CreateTray();

        UpdateStatusText();
        UpdateTitle();
        return 0;
    }
    case WM_SIZE:
        Layout();
        if (wParam == SIZE_MINIMIZED)
            StopPreview();
        else if (!IsIconic(hwnd_))
            UpdatePreviewVisibility();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_SHOWWINDOW:
        if (wParam) {
            if (!IsIconic(hwnd_)) UpdatePreviewVisibility();
        } else {
            StopPreview();
        }
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_PAINT: {
        PAINTSTRUCT ps{};
        HDC dc = BeginPaint(hwnd_, &ps);
        RECT rc{};
        GetClientRect(hwnd_, &rc);
        RECT update = ps.rcPaint;
        if (update.right <= update.left || update.bottom <= update.top) update = rc;
        if (rc.right > 0 && rc.bottom > 0) {
            EnsureBackbuffer(dc, rc.right, rc.bottom);
            if (memDC_) {
                Graphics g(memDC_);
                // Only re-render what actually changed. Repainting the whole
                // window for every animation tick or preview frame was the
                // single biggest source of stutter.
                g.SetClip(RectF((REAL)update.left, (REAL)update.top,
                                (REAL)(update.right - update.left),
                                (REAL)(update.bottom - update.top)));
                Paint(g);
                g.Flush();
                g.ResetClip();
                BitBlt(dc, update.left, update.top, update.right - update.left,
                       update.bottom - update.top, memDC_, update.left, update.top, SRCCOPY);
            }
        }
        EndPaint(hwnd_, &ps);
        return 0;
    }
    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lParam);
        int minW = view_ == View::Scene ? kSceneMinClientWidth : kMinClientWidth;
        int minH = view_ == View::Scene ? kSceneMinClientHeight : kMinClientHeight;
        RECT rc{0, 0, S(minW), S(minH)};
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
        mousePt_ = pt;
        focusVisible_ = false;
        if (dragMode_ > 0 && dragLayer_ >= 0) {
            ApplyLayerDrag(pt);
            return 0;
        }
        if (draggingOpacity_) {
            if (selectedLayer_ >= 0 && selectedLayer_ < (int)scene_.layers.size()) {
                int width = rcSceneOpacity_.right - rcSceneOpacity_.left;
                if (width > 0) {
                    float value = (float)(pt.x - rcSceneOpacity_.left) / (float)width;
                    scene_.layers[selectedLayer_].opacity = std::clamp(value, 0.05f, 1.0f);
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
        mousePt_ = POINT{-1, -1};
        UpdateHover(Hit{});
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lParam) == HTCLIENT) {
            POINT pt{};
            GetCursorPos(&pt);
            ScreenToClient(hwnd_, &pt);
            Hit hit = HitTest(pt);
            bool clickable = hit.id != UiId::None && hit.id != UiId::SettingsPanel &&
                             hit.id != UiId::SettingsScrim && hit.id != UiId::StreamDialog &&
                             hit.id != UiId::StreamScrim;
            bool drag = hit.id == UiId::SceneCanvas && hit.row >= 0;
            SetCursor(LoadCursorW(nullptr, (clickable || drag) ? IDC_HAND : IDC_ARROW));
            return TRUE;
        }
        break;
    case WM_MOUSEWHEEL: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        ScreenToClient(hwnd_, &pt);
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        if (delta == 0) return 0;
        int steps = delta / WHEEL_DELTA;
        if (steps == 0) steps = delta > 0 ? 1 : -1;

        if (sourceMenuOpen_ && menuRows_.size() > 0) {
            int maxScroll = std::max(0, (int)menuRows_.size() - MenuVisibleRows());
            int next = std::clamp(menuScroll_ - steps * 2, 0, maxScroll);
            if (next != menuScroll_) {
                menuScroll_ = next;
                InvalidateRect(hwnd_, &rcMenu_, FALSE);
            }
        } else if (view_ == View::Scene && PtInRect(&rcLayerList_, pt)) {
            int count = (int)scene_.layers.size();
            int visible = std::max(1, (int)(rcLayerList_.bottom - rcLayerList_.top) / S(44));
            int maxScroll = std::max(0, count - visible);
            int next = std::clamp(layerScroll_ - steps, 0, maxScroll);
            if (next != layerScroll_) {
                layerScroll_ = next;
                layerScrollAnim_.target = (float)layerScroll_;
                StartAnimations();
                InvalidateRect(hwnd_, &rcInspector_, FALSE);
            }
        }
        return 0;
    }
    case WM_LBUTTONDOWN: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        mousePt_ = pt;
        SetFocus(hwnd_);
        mouseDown_ = true;
        Hit hit = HitTest(pt);
        if (hit.id == UiId::StreamScrim) {
            CloseStreamDialog();
            pressed_ = UiId::None;
            return 0;
        }
        if (hit.id != UiId::None && hit.id != UiId::SettingsPanel &&
            hit.id != UiId::SettingsScrim && hit.id != UiId::StreamDialog &&
            hit.id != UiId::StreamScrim)
            focused_ = hit.id;
        pressed_ = hit.id;

        if (hit.id == UiId::StreamUrl) {
            streamField_ = 0;
            streamSelectAll_ = true;
            InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        } else if (hit.id == UiId::StreamKey) {
            streamField_ = 1;
            streamSelectAll_ = true;
            InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        }

        if ((hit.id == UiId::MenuRow || hit.id == UiId::MenuSceneEdit) && hit.row >= 0)
            menuFocus_ = hit.row;
        if (hit.id == UiId::SceneLayer && hit.row >= 0 && hit.row < (int)scene_.layers.size())
            selectedLayer_ = hit.row;

        if (hit.id == UiId::SceneCanvas && !recording_ && !stopping_) {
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
                    PushUndoSnapshot();
                    dragUndoPushed_ = true;
                    SetCapture(hwnd_);
                }
            } else {
                selectedLayer_ = -1;
            }
        } else if (hit.id == UiId::SceneOpacity) {
            if (!recording_ && selectedLayer_ >= 0 &&
                selectedLayer_ < (int)scene_.layers.size()) {
                PushUndoSnapshot();
                opacityUndoPushed_ = true;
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
                int index = SegmentIndex(rcSceneKey_, 4, pt);
                PushUndoSnapshot();
                scene_.layers[selectedLayer_].key = index;
                SaveScene();
                PushSceneToRecorder();
            }
        } else if (hit.id == UiId::SettingsScrim) {
            OpenSettings(false);
            pressed_ = UiId::None;
            return 0;
        } else if (hit.id == UiId::SettingsPanel) {
            pressed_ = UiId::None;
        } else if (hit.id == UiId::StreamDialog) {
            pressed_ = UiId::None;
        }
        StartAnimations();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_LBUTTONUP: {
        POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        mousePt_ = pt;
        mouseDown_ = false;
        UiId pressed = pressed_;
        pressed_ = UiId::None;

        if (dragMode_ > 0 || draggingOpacity_) {
            if (dragMode_ > 0) SaveScene();
            dragMode_ = 0;
            dragLayer_ = -1;
            draggingOpacity_ = false;
            dragUndoPushed_ = false;
            opacityUndoPushed_ = false;
            if (GetCapture() == hwnd_) ReleaseCapture();
            if (view_ == View::Scene) SyncPreviewScene();
            PushSceneToRecorder();
            StartAnimations();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return 0;
        }

        if (pressed != UiId::None) {
            Hit hit = HitTest(pt);
            bool same = hit.id == pressed;
            if (pressed == UiId::MenuRow) same = hit.id == UiId::MenuRow && hit.row == menuFocus_;
            if (same) Activate(pressed);
        }
        StartAnimations();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
    case WM_CAPTURECHANGED:
        dragMode_ = 0;
        dragLayer_ = -1;
        draggingOpacity_ = false;
        dragUndoPushed_ = false;
        opacityUndoPushed_ = false;
        return 0;
    case WM_KEYDOWN: {
        focusVisible_ = true;
        bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;

        if (streamDialogOpen_) {
            if (wParam == VK_ESCAPE) {
                CloseStreamDialog();
            } else if (wParam == VK_RETURN) {
                if (focused_ == UiId::StreamCancel || focused_ == UiId::StreamClose)
                    Activate(focused_);
                else
                    SaveStreamDialog();
            } else if (wParam == VK_TAB) {
                MoveFocus(shift ? -1 : 1);
                if (focused_ == UiId::StreamUrl) streamField_ = 0;
                else if (focused_ == UiId::StreamKey) streamField_ = 1;
                streamSelectAll_ = false;
                InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
            } else if (ctrl && wParam == 'V') {
                PasteIntoTextField();
            } else if (ctrl && wParam == 'A') {
                if (focused_ == UiId::StreamUrl || focused_ == UiId::StreamKey) {
                    streamField_ = focused_ == UiId::StreamUrl ? 0 : 1;
                    streamSelectAll_ = true;
                    InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
                }
            } else if (wParam == VK_BACK || wParam == VK_DELETE) {
                HandleTextChar(L'\b');
            } else if (wParam == VK_LEFT || wParam == VK_RIGHT || wParam == VK_UP ||
                       wParam == VK_DOWN) {
                HandleArrowKey((int)wParam);
            }
            return 0;
        }

        if (wParam == VK_ESCAPE) {
            if (sourceMenuOpen_) {
                OpenSourceMenu(false);
            } else if (settingsOpen_) {
                OpenSettings(false);
            } else if (recording_) {
                TogglePause();
            } else if (view_ == View::Scene && !stopping_) {
                view_ = View::Home;
                OnViewChanged();
            }
            return 0;
        }
        if (sourceMenuOpen_) {
            if (wParam == VK_UP || wParam == VK_DOWN) {
                if (!menuRows_.empty()) {
                    if (menuFocus_ < 0) menuFocus_ = 0;
                    menuFocus_ = std::clamp(menuFocus_ + (wParam == VK_UP ? -1 : 1), 0,
                                            (int)menuRows_.size() - 1);
                    EnsureMenuRowVisible(menuFocus_);
                    InvalidateRect(hwnd_, &rcMenu_, FALSE);
                }
                return 0;
            }
            if (wParam == VK_RETURN || wParam == VK_SPACE) {
                if (menuFocus_ >= 0) ActivateMenuRow(menuFocus_);
                return 0;
            }
            if (wParam == VK_TAB) return 0;
        }
        if (view_ == View::Scene && !recording_ && !starting_ && !stopping_) {
            if (ctrl && !(GetKeyState(VK_MENU) & 0x8000)) {
                switch (wParam) {
                case 'Z':
                    if (shift)
                        RedoLayerEdit();
                    else
                        UndoLayerEdit();
                    return 0;
                case 'Y':
                    RedoLayerEdit();
                    return 0;
                case 'C':
                    CopySelectedLayer();
                    return 0;
                case 'X':
                    CutSelectedLayer();
                    return 0;
                case 'V':
                    PasteLayer();
                    return 0;
                case 'D':
                    DuplicateSelectedLayer();
                    return 0;
                default:
                    break;
                }
            }
            if (wParam == VK_DELETE) {
                RemoveSelectedLayer();
                return 0;
            }
        }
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
    case WM_CHAR:
        if (streamDialogOpen_) {
            HandleTextChar((wchar_t)wParam);
            return 0;
        }
        break;
    case WM_HOTKEY:
        if (wParam == kHotkeyToggle) {
            ToggleRecording();
        } else if (wParam == kHotkeyLive) {
            ToggleLive();
        } else if (wParam == kHotkeyPause) {
            TogglePause();
        } else if (wParam == kHotkeyShow) {
            ShowFromTray();
        }
        return 0;
    case WM_TIMER:
        if (wParam == kTimerRecording && (recording_ || stopping_)) {
            UpdateStatusText();
            UpdateTitle();
            if (recording_) UpdateHud();
            if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_)) {
                RECT footer = rcFooter_;
                InflateRect(&footer, S(2), S(2));
                InvalidateRect(hwnd_, &footer, FALSE);
                if (recording_) InvalidateRect(hwnd_, &rcTimer_, FALSE);
            }
        } else if (wParam == kTimerBlink && recording_) {
            blinkOn_ = !blinkOn_;
            UpdateHud();
            if (IsWindowVisible(hwnd_) && !IsIconic(hwnd_))
                InvalidateRect(hwnd_, &rcTimer_, FALSE);
        } else if (wParam == kTimerRefresh) {
            if (sourceMenuOpen_ ||
                ((view_ == View::Home || view_ == View::Scene) && !recording_ && !starting_ &&
                 !stopping_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_))) {
                RequestSourceScan(false);
            }
            UpdateTrayTip();
        } else if (wParam == kTimerAnim) {
            TickAnimations();
        } else if (wParam == kTimerSave) {
            KillTimer(hwnd_, kTimerSave);
            saveTimerRunning_ = false;
            FlushPendingWrites();
        }
        return 0;
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
        if (themeMode_ == ThemeMode::System) ApplyTheme(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    case WM_DISPLAYCHANGE:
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
            focused_ = liveMode_ ? UiId::Live : UiId::Record;
            if (liveMode_) lastFile_.clear();
            settingsOpen_ = false;
            sourceMenuOpen_ = false;
            if (streamDialogOpen_) {
                streamDialogOpen_ = false;
                streamAnim_.Reset(0.0f);
            }
            SetTimer(hwnd_, kTimerRecording, 200, nullptr);
            SetTimer(hwnd_, kTimerBlink, 500, nullptr);
            hudTarget_ = TargetName();
            CreateHud();
            ShowHud();
            StartAnimations();
            UpdateStatusText();
            UpdateTitle();
            UpdateTrayTip();
            if (minimizeOnStart_) {
                if (IsZoomed(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
                ShowWindow(hwnd_, SW_MINIMIZE);
                minimizedByUs_ = true;
            }
            Layout();
            InvalidateRect(hwnd_, nullptr, FALSE);
        } else {
            liveMode_ = false;
            liveEnded_ = false;
            statusText_ = L().errStart;
            InvalidateRect(hwnd_, nullptr, FALSE);
            UpdatePreviewVisibility();
            std::wstring error = recorder_.LastError();
            if (error.empty())
                error = std::wstring(L().errStart) + L"\n" +
                        HResultToString(FAILED(hr) ? hr : E_FAIL);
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
        bool wasLive = liveMode_;
        stopping_ = false;
        if (wasLive) {
            liveEnded_ = true;
            liveMode_ = false;
        }
        KillTimer(hwnd_, kTimerRecording);

        std::wstring finalizeError = recorder_.LastError();
        if (wasLive) {
            lastFile_.clear();
        } else {
            lastFile_ = recorder_.OutputPath();
            if (lastFile_.empty() || !FileExists(lastFile_)) lastFile_.clear();
        }

        UpdateStatusText();
        UpdateTitle();
        UpdateTrayTip();
        Layout();
        UpdatePreviewVisibility();
        InvalidateRect(hwnd_, nullptr, FALSE);

        if (!pendingMessage_.empty() ||
            (!wasLive && lastFile_.empty() && !finalizeError.empty())) {
            std::wstring text;
            text.swap(pendingMessage_);
            if (!wasLive && lastFile_.empty() && !finalizeError.empty()) {
                if (!text.empty()) text += L"\n\n";
                text += finalizeError;
            }
            MessageBoxW(hwnd_, text.c_str(), kWindowTitle,
                        (wasLive || lastFile_.empty()) ? (MB_OK | MB_ICONERROR)
                                                       : (MB_OK | MB_ICONINFORMATION));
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
            pendingMessage_ = message.empty()
                                  ? std::wstring(liveMode_ ? L().errCapture : L().errClosed)
                                  : message;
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
    case WM_EC_PREVIEW_STATE:
        if (!recording_ && !stopping_) {
            if (view_ == View::Scene)
                InvalidateRect(hwnd_, &sceneView_, FALSE);
            else if (view_ == View::Home && sceneMode_)
                InvalidateRect(hwnd_, &rcHomePreview_, FALSE);
        }
        return 0;
    case WM_EC_ACTIVATE:
        ShowFromTray();
        if (IsIconic(hwnd_)) ShowWindow(hwnd_, SW_RESTORE);
        SetForegroundWindow(hwnd_);
        return 0;
    case WM_EC_SOURCES_READY: {
        std::vector<AppWindow> list;
        {
            std::lock_guard<std::mutex> lock(scanMutex_);
            list = std::move(scanWindows_);
            scanWindows_.clear();
        }
        ApplyWindowList(std::move(list));
        if (sourceMenuOpen_) InvalidateRect(hwnd_, nullptr, FALSE);
        return 0;
    }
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
            int answer = MessageBoxW(hwnd_, liveMode_ ? L().liveStop : L().confirmStop,
                                     kWindowTitle, MB_YESNO | MB_ICONQUESTION);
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
        KillTimer(hwnd_, kTimerSave);
        saveTimerRunning_ = false;
        UnregisterHotKey(hwnd_, kHotkeyToggle);
        UnregisterHotKey(hwnd_, kHotkeyLive);
        UnregisterHotKey(hwnd_, kHotkeyPause);
        UnregisterHotKey(hwnd_, kHotkeyShow);
        FlushPendingWrites();
        StopPreview();
        if (startThread_.joinable()) startThread_.join();
        if (stopThread_.joinable()) stopThread_.join();
        if (scanThread_.joinable()) scanThread_.join();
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
    ResizeForView(view_ == View::Scene);
}

void App::ResizeForView(bool scene) {
    int logicalW = scene ? kSceneLogicalWidth : kLogicalWidth;
    int logicalH = scene ? kSceneLogicalHeight : kLogicalHeight;
    int minW = scene ? kSceneMinClientWidth : kMinClientWidth;
    int minH = scene ? kSceneMinClientHeight : kMinClientHeight;

    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    int workW = MulDiv(work.right - work.left, 96, (int)dpi_);
    int workH = MulDiv(work.bottom - work.top, 96, (int)dpi_);
    logicalW = std::clamp(logicalW, minW, std::max(minW, workW - 32));
    logicalH = std::clamp(logicalH, minH, std::max(minH, workH - 32));

    int clientW = MulDiv(logicalW, dpi_, 96);
    int clientH = MulDiv(logicalH, dpi_, 96);

    DWORD style = (DWORD)GetWindowLongPtrW(hwnd_, GWL_STYLE);
    DWORD exStyle = (DWORD)GetWindowLongPtrW(hwnd_, GWL_EXSTYLE);
    RECT windowRect{0, 0, clientW, clientH};
    AdjustWindowRectExForDpi(&windowRect, style, FALSE, exStyle, dpi_);

    int windowW = windowRect.right - windowRect.left;
    int windowH = windowRect.bottom - windowRect.top;

    RECT current{};
    GetWindowRect(hwnd_, &current);
    int x = (current.left + current.right) / 2 - windowW / 2;
    int y = (current.top + current.bottom) / 2 - windowH / 2;
    x = std::clamp<LONG>(x, work.left, std::max<LONG>(work.left, work.right - (LONG)windowW));
    y = std::clamp<LONG>(y, work.top, std::max<LONG>(work.top, work.bottom - (LONG)windowH));

    SetWindowPos(hwnd_, nullptr, x, y, windowW, windowH, SWP_NOZORDER | SWP_NOACTIVATE);
}

void App::ReleaseFonts() {
    fontBrand_.reset();
    fontTitle_.reset();
    fontBody_.reset();
    fontBodyStrong_.reset();
    fontSmall_.reset();
    fontSmallStrong_.reset();
    fontTiny_.reset();
    fontCaption_.reset();
    fontButton_.reset();
    fontIcon_.reset();
    fontIconSmall_.reset();
    fontIconLarge_.reset();
    fontTimer_.reset();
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

    auto regular = [&](float px) {
        return std::make_unique<Font>(family_, SF(px), FontStyleRegular, UnitPixel);
    };
    auto semi = [&](float px) {
        return semiIsFamily_
                   ? std::make_unique<Font>(familySemi_, SF(px), FontStyleRegular, UnitPixel)
                   : std::make_unique<Font>(family_, SF(px), FontStyleBold, UnitPixel);
    };
    auto icon = [&](float px) {
        return std::make_unique<Font>(familyIcon_, SF(px), FontStyleRegular, UnitPixel);
    };

    fontBrand_ = semi(15.0f);
    fontTitle_ = semi(22.0f);
    fontBody_ = regular(14.0f);
    fontBodyStrong_ = semi(14.0f);
    fontSmall_ = regular(12.0f);
    fontSmallStrong_ = semi(12.0f);
    fontTiny_ = regular(11.0f);
    fontCaption_ = semi(13.0f);
    fontButton_ = semi(14.0f);
    fontIcon_ = icon(16.0f);
    fontIconSmall_ = icon(11.0f);
    fontIconLarge_ = icon(26.0f);
    fontTimer_ = semi(26.0f);
    fontHudTimer_ = semi(15.0f);
    fontHudSmall_ = regular(10.5f);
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

    LayoutHome();
    LayoutScene();
    LayoutSettings();
    if (sourceMenuOpen_) LayoutSourceMenu();
    if (streamDialogOpen_) LayoutStreamDialog();
}

void App::LayoutHome() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int W = rc.right, H = rc.bottom;
    int x0 = S(kMargin);
    int x1 = W - S(kMargin);
    if (x1 - x0 < S(200)) return;

    rcGear_ = {x1 - S(32), S(8), x1, S(40)};
    rcTitle_ = {x0, S(8), rcGear_.left - S(8), S(40)};

    // ---- Custom scene card: the visual centerpiece -----------------------
    int cardTop = S(48);
    int pad = S(12);
    int innerX0 = x0 + pad;
    int innerX1 = x1 - pad;
    int innerW = innerX1 - innerX0;

    rcSceneHead_ = {innerX0, cardTop + pad, innerX1, cardTop + pad + S(28)};
    int editW = S(128);
    rcSceneEditBtn_ = {innerX1 - editW, rcSceneHead_.top + S(2), innerX1,
                       rcSceneHead_.top + S(28)};
    rcSceneSummary_ = {innerX0, rcSceneHead_.bottom + S(2), innerX1,
                       rcSceneHead_.bottom + S(18)};

    int prevTop = rcSceneSummary_.bottom + S(6);
    int prevW = innerW;
    int prevH = (int)std::lround((double)prevW * 9.0 / 16.0);
    // Leave room for the controls and footer when the window is shorter than
    // its default height (e.g. on a 768p laptop display).
    int maxPrevH = H - S(403);
    if (maxPrevH > S(110) && prevH > maxPrevH) {
        prevH = maxPrevH;
        prevW = (int)std::lround((double)prevH * 16.0 / 9.0);
    }
    int prevLeft = innerX0 + (innerW - prevW) / 2;
    rcHomePreview_ = {prevLeft, prevTop, prevLeft + prevW, prevTop + prevH};

    rcSource_ = {innerX0, rcHomePreview_.bottom + S(8), innerX1,
                 rcHomePreview_.bottom + S(8) + S(32)};
    int tile = S(24);
    rcSourceTile_ = {rcSource_.left + S(8), (rcSource_.top + rcSource_.bottom - tile) / 2,
                     rcSource_.left + S(8) + tile, (rcSource_.top + rcSource_.bottom + tile) / 2};

    rcSceneCard_ = {x0, cardTop, x1, rcSource_.bottom + pad};

    // ---- Destination -----------------------------------------------------
    int destTop = rcSceneCard_.bottom + S(8);
    rcDest_ = {x0, destTop, x1, destTop + S(54)};
    int iconSide = S(34);
    rcDestIcon_ = {x0 + S(12), destTop + (S(54) - iconSide) / 2, x0 + S(12) + iconSide,
                   destTop + (S(54) + iconSide) / 2};

    // ---- Audio + microphone ---------------------------------------------
    int audioTop = rcDest_.bottom + S(8);
    rcAudioLabel_ = {x0 + S(2), audioTop, x0 + S(160), audioTop + S(20)};
    rcMic_ = {x1 - S(108), audioTop - S(1), x1, audioTop + S(21)};
    rcMicSwitch_ = {x1 - S(36), audioTop, x1, audioTop + S(20)};

    rcAudioRow_ = {x0, audioTop + S(24), x1, audioTop + S(24) + S(32)};
    int audioCount = AudioOptionCount();
    int audioWidth = rcAudioRow_.right - rcAudioRow_.left;
    for (int i = 0; i < 4; ++i) {
        int left = rcAudioRow_.left + MulDiv(audioWidth, i, std::max(1, audioCount));
        int right = i == audioCount - 1
                        ? rcAudioRow_.right
                        : rcAudioRow_.left + MulDiv(audioWidth, i + 1, std::max(1, audioCount));
        rcAudio_[i] = {left, rcAudioRow_.top, right, rcAudioRow_.bottom};
    }

    // ---- Actions ---------------------------------------------------------
    int areaTop = rcAudioRow_.bottom + S(10);
    bool live = (recording_ || stopping_) && liveMode_;
    if (recording_) {
        rcTimer_ = {x0, areaTop, x1, areaTop + S(24)};
        if (live) {
            rcStop_ = {x0, areaTop + S(32), x1, areaTop + S(32) + S(46)};
            rcPause_ = RECT{};
        } else {
            int gap = S(10);
            int half = (x1 - x0 - gap) / 2;
            rcPause_ = {x0, areaTop + S(32), x0 + half, areaTop + S(32) + S(46)};
            rcStop_ = {x0 + half + gap, rcPause_.top, x1, rcPause_.bottom};
        }
        rcRecord_ = RECT{};
        rcLive_ = RECT{};
    } else {
        int gap = S(10);
        int total = x1 - x0;
        int liveW = (total - gap) * 56 / 100;
        int actionH = S(46);
        rcLive_ = {x0, areaTop, x0 + liveW, areaTop + actionH};
        rcRecord_ = {x0 + liveW + gap, areaTop, x1, areaTop + actionH};
        rcTimer_ = rcPause_ = rcStop_ = RECT{};
    }

    int actionsBottom = recording_ ? (live ? rcStop_.bottom : rcPause_.bottom) : rcLive_.bottom;
    rcHint_ = {x0, actionsBottom + S(6), x1, actionsBottom + S(6) + S(16)};

    rcFooter_ = {x0, H - S(32), x1, H - S(10)};
    rcFooterLink_ = {x1 - S(112), rcFooter_.top, x1, rcFooter_.bottom};
}

void App::LayoutSettings() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int W = rc.right, H = rc.bottom;
    int pw = S(360);
    if (W - S(24) < pw) pw = W - S(24);
    if (pw < S(280)) pw = S(280);
    rcSetPanel_ = {W - S(12) - pw, S(12), W - S(12), H - S(12)};

    int x0 = rcSetPanel_.left + S(16);
    int x1 = rcSetPanel_.right - S(16);
    int top = rcSetPanel_.top;

    rcSetClose_ = {x1 - S(32), top + S(10), x1, top + S(42)};

    int segW = S(168);
    if (segW > x1 - x0 - S(96)) segW = std::max(S(120), x1 - x0 - S(96));

    // Rows are packed from the top and share the leftover height, so the panel
    // works both at the minimum window size and on a tall display.
    const int rowH = S(32);
    const int headerH = S(50);
    int rowsH = rowH * 4 + S(36) * 2 + S(28) * 2 + S(22) + S(18);
    int trade = rcSetPanel_.bottom - top - headerH - rowsH - S(8) * 3 - S(12);
    int gap = std::clamp(trade / 9, 0, S(10));

    int y = top + headerH;

    rcSetTheme_ = {x1 - segW, y, x1, y + rowH};
    y += rowH + gap;

    rcSetLang_ = {x1 - segW, y, x1, y + rowH};
    y += rowH + gap;

    rcSetDiv_[0] = {x0, y, x1, y + 1};
    y += 1 + gap;

    rcSetFps_ = {x1 - segW, y, x1, y + rowH};
    y += rowH + gap;

    rcSetQuality_ = {x1 - segW, y, x1, y + rowH};
    y += rowH + gap;

    rcSetFolder_ = {x0, y, x1, y + S(36)};
    y += S(36) + gap;

    rcSetDiv_[1] = {x0, y, x1, y + 1};
    y += 1 + gap;

    rcSetMin_ = {x1 - S(44), y + S(2), x1, y + S(26)};
    y += S(28) + gap;

    rcSetTray_ = {x1 - S(44), y + S(2), x1, y + S(26)};
    y += S(28) + gap;

    rcSetDiv_[2] = {x0, y, x1, y + 1};
    y += 1 + gap;

    rcSetScene_ = {x0, y, x1, y + S(36)};
    y += S(36) + gap;

    rcSetLog_ = {x0, y, x1, y + S(22)};
    y += S(22) + gap;

    rcSetVersion_ = {x0, y, x1, y + S(18)};
}

void App::LayoutScene() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int W = rc.right, H = rc.bottom;
    if (W <= 0 || H <= 0) return;

    int x0 = S(20), x1 = W - S(20);
    rcBack_ = {x0, S(14), x0 + S(32), S(46)};
    rcSceneTitle_ = {x0 + S(44), S(14), x1 - S(480), S(46)};
    rcSceneClear_ = {x1 - S(32), S(14), x1, S(46)};
    rcSceneAdd_ = {rcSceneClear_.left - S(8) - S(136), S(14), rcSceneClear_.left - S(8), S(46)};
    rcSceneBgBtn_ = {rcSceneAdd_.left - S(8) - S(172), S(14), rcSceneAdd_.left - S(8), S(46)};

    int top = S(60);
    int bottom = H - S(20);
    int inspectorW = S(260);
    rcInspector_ = {x1 - inspectorW, top, x1, bottom};

    RECT area{x0, top, rcInspector_.left - S(16), bottom};
    int pad = S(12);
    int hintH = S(22);
    SIZE aspect = SceneAspectSize();
    float ar = (aspect.cy > 0) ? (float)aspect.cx / (float)aspect.cy : 16.0f / 9.0f;
    int availW = std::max(S(80), (int)(area.right - area.left) - pad * 2);
    int availH = std::max(S(60), (int)(area.bottom - area.top) - pad * 2 - hintH);
    int viewW = availW;
    int viewH = (int)std::lround((float)viewW / std::max(0.1f, ar));
    if (viewH > availH) {
        viewH = availH;
        viewW = (int)std::lround((float)viewH * ar);
    }
    int viewX = area.left + ((area.right - area.left) - viewW) / 2;
    int viewY = area.top + ((area.bottom - area.top) - viewH - hintH) / 2;
    sceneView_ = {viewX, viewY, viewX + viewW, viewY + viewH};
    rcSceneCanvas_ = sceneView_;

    // The player card hugs the stage so the editor does not show a big empty
    // frame around the composition.
    rcSceneCanvasCard_ = {sceneView_.left - pad, sceneView_.top - pad,
                          sceneView_.right + pad, sceneView_.bottom + pad + hintH};
    rcSceneHint_ = {rcSceneCanvasCard_.left + pad, sceneView_.bottom + S(2),
                    rcSceneCanvasCard_.right - pad, rcSceneCanvasCard_.bottom - S(4)};

    int ix0 = rcInspector_.left + S(14);
    int ix1 = rcInspector_.right - S(14);
    int iy = rcInspector_.top + S(12);
    rcLayerLabel_ = {ix0, iy, ix1, iy + S(20)};
    iy += S(26);

    int count = (int)scene_.layers.size();
    int visible = std::clamp(count, 0, 4);
    int listH = visible > 0 ? visible * S(44) + S(4) : S(56);
    int maxListH = (rcInspector_.bottom - iy) - S(292);
    if (maxListH > S(44)) listH = std::min(listH, maxListH);
    rcLayerList_ = {ix0 - S(6), iy, ix1 + S(6), iy + listH};
    iy = rcLayerList_.bottom + S(12);

    int maxScroll = std::max(0, count - std::max(1, listH / S(44)));
    layerScroll_ = std::clamp(layerScroll_, 0, maxScroll);
    layerScrollAnim_.target = (float)layerScroll_;

    if (SelectedLayerIndex() >= 0) {
        rcSceneOpacityLabel_ = {ix0, iy, ix1, iy + S(16)};
        iy += S(20);
        rcSceneOpacity_ = {ix0, iy, ix1, iy + S(22)};
        iy += S(30);

        rcSceneKeyLabel_ = {ix0, iy, ix1, iy + S(16)};
        iy += S(20);
        rcSceneKey_ = {ix0, iy, ix1, iy + S(26)};
        iy += S(36);

        rcSceneAudio_ = {ix1 - S(44), iy, ix1, iy + S(22)};
        iy += S(30);

        rcSceneRemove_ = {ix1 - S(30), iy, ix1, iy + S(30)};
        rcLayerDown_ = {rcSceneRemove_.left - S(6) - S(30), iy, rcSceneRemove_.left - S(6),
                        iy + S(30)};
        rcLayerUp_ = {rcLayerDown_.left - S(6) - S(30), iy, rcLayerDown_.left - S(6), iy + S(30)};
        iy += S(30) + S(8);
    } else {
        rcSceneOpacityLabel_ = rcSceneOpacity_ = rcSceneKeyLabel_ = rcSceneKey_ =
            rcSceneAudio_ = rcSceneRemove_ = rcLayerDown_ = rcLayerUp_ = RECT{};
    }

    // Layer clipboard / history toolbar.
    int btn = std::max(S(24), std::min(S(30), (ix1 - ix0 - S(5) * S(4)) / 6));
    int step = btn + S(4);
    if (step * 6 - S(4) > ix1 - ix0) step = (ix1 - ix0 + S(4)) / 6;
    int bx = ix0;
    auto nextBtn = [&]() {
        RECT r{bx, iy, bx + btn, iy + btn};
        bx += step;
        return r;
    };
    rcLayerUndo_ = nextBtn();
    rcLayerRedo_ = nextBtn();
    rcLayerCopy_ = nextBtn();
    rcLayerCut_ = nextBtn();
    rcLayerPaste_ = nextBtn();
    rcLayerDuplicate_ = nextBtn();
    rcLayerActions_ = {ix0, iy, ix1, iy + btn};
    iy += btn + S(8);

    if (SelectedLayerIndex() >= 0) {
        rcSceneEmpty_ = RECT{};
    } else {
        rcSceneEmpty_ = {ix0, iy, ix1, iy + S(48)};
    }
}

void App::LayoutSourceMenu() {
    int count = (int)menuRows_.size();
    RECT client{};
    GetClientRect(hwnd_, &client);
    int header = S(42);
    int rowH = S(kRowHeight);
    int top = rcSource_.bottom + S(8);
    int maxBottom = client.bottom - S(10);
    int maxH = std::max(S(120), maxBottom - top);
    int maxRows = std::max(2, (maxH - header - S(4)) / rowH);
    int visible = std::min(std::max(count, 1), maxRows);
    int height = header + visible * rowH + S(4);
    rcMenu_ = {rcSource_.left, top, rcSource_.right, top + height};
    rcMenuHeader_ = {rcMenu_.left + S(14), rcMenu_.top + S(6), rcMenu_.right - S(50),
                     rcMenu_.top + S(36)};
    rcMenuRefresh_ = {rcMenu_.right - S(40), rcMenu_.top + S(5), rcMenu_.right - S(8),
                      rcMenu_.top + S(37)};
    rcMenuList_ = {rcMenu_.left + S(6), rcMenu_.top + header, rcMenu_.right - S(6),
                   rcMenu_.top + header + visible * rowH};

    int maxScroll = std::max(0, count - visible);
    menuScroll_ = std::clamp(menuScroll_, 0, maxScroll);
}

void App::LayoutStreamDialog() {
    RECT rc{};
    GetClientRect(hwnd_, &rc);
    int W = rc.right, H = rc.bottom;
    int pw = std::min(W - S(32), S(448));
    if (pw < S(280)) pw = S(280);
    int ph = S(352);
    int left = (W - pw) / 2;
    int top = std::max(S(12), (H - ph) / 2);
    rcStreamPanel_ = {left, top, left + pw, top + ph};

    int x0 = rcStreamPanel_.left + S(20);
    int x1 = rcStreamPanel_.right - S(20);
    int y = rcStreamPanel_.top + S(16);

    rcStreamTitle_ = {x0, y, x1 - S(38), y + S(32)};
    rcStreamClose_ = {x1 - S(32), y, x1, y + S(32)};
    y += S(32) + S(8);

    rcStreamTargetLabel_ = {x0, y, x1, y + S(16)};
    y += S(16) + S(4);
    rcStreamTarget_ = {x0, y, x1, y + S(32)};
    y += S(32) + S(12);

    rcStreamUrlLabel_ = {x0, y, x1, y + S(16)};
    y += S(16) + S(4);
    rcStreamUrl_ = {x0, y, x1, y + S(34)};
    y += S(34) + S(12);

    rcStreamKeyLabel_ = {x0, y, x1 - S(90), y + S(18)};
    rcStreamClear_ = {x1 - S(82), y - S(2), x1, y + S(18)};
    y += S(20) + S(2);
    rcStreamKey_ = {x0, y, x1, y + S(34)};
    y += S(34) + S(6);

    rcStreamNote_ = {x0, y, x1, y + S(16)};
    y += S(18);
    rcStreamError_ = {x0, y, x1, y + S(16)};
    y += S(20);

    rcStreamSave_ = {x1 - S(92), y, x1, y + S(34)};
    rcStreamCancel_ = {rcStreamSave_.left - S(8) - S(86), y, rcStreamSave_.left - S(8),
                       y + S(34)};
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
    // A 32bpp DIB section instead of a device-dependent bitmap: GDI+ knows the
    // exact pixel format, so ClearType and antialiasing render the same way on
    // every GPU/driver combination.
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width;
    info.bmiHeader.biHeight = -height;
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* bits = nullptr;
    memBmp_ = CreateDIBSection(reference, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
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
    if (audioMode_ < 0 || audioMode_ > 3) audioMode_ = 1;
    fps_ = GetPrivateProfileIntW(L"general", L"fps", 60, settingsPath_.c_str());
    if (fps_ != 30 && fps_ != 60) fps_ = 60;
    highQuality_ =
        GetPrivateProfileIntW(L"general", L"highQuality", 1, settingsPath_.c_str()) != 0;
    selectedMonitor_ = GetPrivateProfileIntW(L"general", L"monitor", 0, settingsPath_.c_str());
    minimizeOnStart_ =
        GetPrivateProfileIntW(L"general", L"minimizeOnStart", 1, settingsPath_.c_str()) != 0;
    mic_ = GetPrivateProfileIntW(L"general", L"mic", 0, settingsPath_.c_str()) != 0;
    streamTarget_ = GetPrivateProfileIntW(L"stream", L"target", 0, settingsPath_.c_str());
    streamTarget_ = std::clamp(streamTarget_, 0, 2);
    for (int i = 0; i < 3; ++i) {
        std::wstring key = L"url" + std::to_wstring(i);
        wchar_t url[1024]{};
        GetPrivateProfileStringW(L"stream", key.c_str(), L"", url, (DWORD)_countof(url),
                                 settingsPath_.c_str());
        streamUrls_[i] = url;
        if (i < 2 && streamUrls_[i].empty()) streamUrls_[i] = DefaultStreamUrl(i);
    }
    if (streamUrls_[0].empty()) streamUrls_[0] = DefaultStreamUrl(0);
    if (streamUrls_[1].empty()) streamUrls_[1] = DefaultStreamUrl(1);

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
    // INI writes are file I/O (one open/scan/close per key). Doing them inside a
    // click handler made the click feel heavy, so they are coalesced and written
    // a fraction of a second later, or synchronously when the app exits.
    settingsDirty_ = true;
    if (!saveTimerRunning_) {
        SetTimer(hwnd_, kTimerSave, 350, nullptr);
        saveTimerRunning_ = true;
    }
}

void App::FlushPendingWrites() {
    if (settingsDirty_) {
        settingsDirty_ = false;
        WriteSettings();
    }
    if (sceneDirty_) {
        sceneDirty_ = false;
        WriteScene();
    }
}

void App::WriteSettings() const {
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
    WritePrivateProfileStringW(L"general", L"mic", mic_ ? L"1" : L"0", settingsPath_.c_str());
    WritePrivateProfileStringW(L"stream", L"target", std::to_wstring(streamTarget_).c_str(),
                               settingsPath_.c_str());
    for (int i = 0; i < 3; ++i) {
        std::wstring key = L"url" + std::to_wstring(i);
        WritePrivateProfileStringW(L"stream", key.c_str(), streamUrls_[i].c_str(),
                                   settingsPath_.c_str());
    }

    int themeValue = themeMode_ == ThemeMode::Light ? 1 : (themeMode_ == ThemeMode::Dark ? 2 : 0);
    WritePrivateProfileStringW(L"ui", L"theme", std::to_wstring(themeValue).c_str(),
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"ui", L"language", lang_ == Lang::En ? L"en" : L"vi",
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"ui", L"closeToTray", closeToTray_ ? L"1" : L"0",
                               settingsPath_.c_str());
    WritePrivateProfileStringW(L"general", L"sceneMode", sceneMode_ ? L"1" : L"0",
                               settingsPath_.c_str());
}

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

void App::SaveScene() {
    if (settingsPath_.empty()) return;
    sceneDirty_ = true;
    if (!saveTimerRunning_ && hwnd_) {
        SetTimer(hwnd_, kTimerSave, 350, nullptr);
        saveTimerRunning_ = true;
    }
}

void App::WriteScene() const {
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

// The scene editor builds its background/layer menus from the same list the
// home screen keeps refreshed off the UI thread. Enumerating every window here
// used to stall the menu open (and could wait on a hung app), so prefer the
// cached list and only fall back to a direct scan when it is still empty.
std::vector<AppWindow> App::SceneWindowChoices() {
    std::vector<AppWindow> windows;
    if (windows_.empty()) {
        windows = EnumerateAppWindows(hwnd_);
    } else {
        windows.reserve(windows_.size());
        for (const auto& window : windows_) {
            if (IsWindow(window.hwnd)) windows.push_back(window);
        }
    }
    return windows;
}

void App::ChooseSceneBackground() {
    if (recording_ || stopping_) return;
    auto monitors = EnumerateMonitors();
    auto windows = SceneWindowChoices();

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
    auto windows = SceneWindowChoices();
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

    PushUndoSnapshot();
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
    PushUndoSnapshot();
    scene_.layers.erase(scene_.layers.begin() + index);
    selectedLayer_ = scene_.layers.empty() ? -1 : std::min(index, (int)scene_.layers.size() - 1);
    SaveScene();
    UpdatePreview(true);
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::MoveSelectedLayer(int delta) {
    if (recording_ || stopping_) return;
    int index = SelectedLayerIndex();
    int target = index + delta;
    if (index < 0 || target < 0 || target >= (int)scene_.layers.size()) return;
    PushUndoSnapshot();
    std::swap(scene_.layers[index], scene_.layers[target]);
    selectedLayer_ = target;
    int visible = std::max(1, (int)((rcLayerList_.bottom - rcLayerList_.top - S(4)) / S(44)));
    if (selectedLayer_ < layerScroll_) layerScroll_ = selectedLayer_;
    if (selectedLayer_ >= layerScroll_ + visible) layerScroll_ = selectedLayer_ - visible + 1;
    layerScrollAnim_.target = (float)layerScroll_;
    SaveScene();
    SyncPreviewScene();
    StartAnimations();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::ClearSceneLayers() {
    if (recording_ || stopping_) return;
    if (scene_.layers.empty()) return;
    PushUndoSnapshot();
    scene_.layers.clear();
    selectedLayer_ = -1;
    layerScroll_ = 0;
    SaveScene();
    UpdatePreview(true);
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::PushUndoSnapshot() {
    constexpr size_t kMaxUndo = 60;
    undoStack_.push_back(scene_.layers);
    if (undoStack_.size() > kMaxUndo) undoStack_.erase(undoStack_.begin());
    redoStack_.clear();
}

void App::RestoreLayerSnapshot(const std::vector<SceneLayer>& layers) {
    scene_.layers = layers;
    if (scene_.layers.empty()) {
        selectedLayer_ = -1;
        layerScroll_ = 0;
    } else {
        selectedLayer_ = std::clamp(selectedLayer_ < 0 ? 0 : selectedLayer_, 0,
                                    (int)scene_.layers.size() - 1);
    }
    SaveScene();
    UpdatePreview(true);
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::UndoLayerEdit() {
    if (recording_ || stopping_ || starting_) return;
    if (undoStack_.empty()) return;
    redoStack_.push_back(scene_.layers);
    std::vector<SceneLayer> snapshot = std::move(undoStack_.back());
    undoStack_.pop_back();
    RestoreLayerSnapshot(snapshot);
}

void App::RedoLayerEdit() {
    if (recording_ || stopping_ || starting_) return;
    if (redoStack_.empty()) return;
    undoStack_.push_back(scene_.layers);
    std::vector<SceneLayer> snapshot = std::move(redoStack_.back());
    redoStack_.pop_back();
    RestoreLayerSnapshot(snapshot);
}

void App::CopySelectedLayer() {
    if (recording_ || stopping_) return;
    int index = SelectedLayerIndex();
    if (index < 0) return;
    layerClipboard_.clear();
    layerClipboard_.push_back(scene_.layers[index]);
}

void App::CutSelectedLayer() {
    if (recording_ || stopping_) return;
    int index = SelectedLayerIndex();
    if (index < 0) return;
    CopySelectedLayer();
    RemoveSelectedLayer();
}

void App::PasteLayer() {
    if (recording_ || stopping_ || layerClipboard_.empty()) return;
    PushUndoSnapshot();
    for (const SceneLayer& source : layerClipboard_) {
        SceneLayer layer = source;
        layer.rect.x = std::clamp(layer.rect.x + 0.03f, 0.02f, 0.98f - layer.rect.w);
        layer.rect.y = std::clamp(layer.rect.y + 0.03f, 0.02f, 0.98f - layer.rect.h);
        scene_.layers.push_back(layer);
    }
    selectedLayer_ = (int)scene_.layers.size() - 1;
    SaveScene();
    UpdatePreview(true);
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::DuplicateSelectedLayer() {
    if (recording_ || stopping_) return;
    int index = SelectedLayerIndex();
    if (index < 0) return;
    PushUndoSnapshot();
    SceneLayer layer = scene_.layers[index];
    layer.rect.x = std::clamp(layer.rect.x + 0.03f, 0.02f, 0.98f - layer.rect.w);
    layer.rect.y = std::clamp(layer.rect.y + 0.03f, 0.02f, 0.98f - layer.rect.h);
    scene_.layers.push_back(layer);
    selectedLayer_ = (int)scene_.layers.size() - 1;
    SaveScene();
    UpdatePreview(true);
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::UpdatePreview(bool force) {
    bool visible = IsWindowVisible(hwnd_) && !IsIconic(hwnd_);
    if (recording_ || stopping_ || starting_ || !scene_.HasBackground() || !visible ||
        (view_ == View::Home && !sceneMode_)) {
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

void App::UpdatePreviewVisibility() {
    if (!hwnd_) return;
    bool visible = IsWindowVisible(hwnd_) && !IsIconic(hwnd_);
    bool wanted = visible && !recording_ && !stopping_ && !starting_ && scene_.HasBackground() &&
                  (view_ == View::Scene || (view_ == View::Home && sceneMode_));
    if (wanted)
        UpdatePreview(false);
    else
        StopPreview();
}

void App::SyncPreviewScene() {
    bool visible = IsWindowVisible(hwnd_) && !IsIconic(hwnd_);
    if (recording_ || stopping_ || starting_ || !scene_.HasBackground() || !visible ||
        (view_ == View::Home && !sceneMode_)) {
        StopPreview();
        return;
    }
    SceneConfig copy;
    {
        std::lock_guard<std::mutex> lock(previewSceneMutex_);
        previewScene_ = scene_;
        copy = previewScene_;
    }
    if (previewRunning_) {
        // Layout, opacity and stacking only alter the composition step. Feeding
        // the new config keeps the running capture alive, so dragging a layer
        // or moving it in the list no longer stops and restarts the preview.
        previewPipeline_.UpdateConfig(copy);
    } else {
        StartPreview();
    }
}

void App::StartPreview() {
    if (previewRunning_) return;
    // Only a worker that failed during initialisation can still be joinable
    // here; it has already returned, so the join is immediate.
    if (previewThread_.joinable()) previewThread_.join();
    previewRunning_ = true;
    previewPostMs_ = 0;
    // The previous preview may still be tearing down a capture of a slow app.
    // Hand that join to the new worker instead of freezing the editor while it
    // opens; the worker only touches the shared D3D device once it is free.
    std::thread previous = std::move(previewReaper_);
    previewThread_ = std::thread([this, previous = std::move(previous)]() mutable {
        if (previous.joinable()) previous.join();
        PreviewLoop();
    });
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

    constexpr UINT kPreviewFps = 30;
    constexpr UINT kPreviewMaxWidth = 720;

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
                        if (last && now - last < 30) return;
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
    if (previewThread_.joinable()) {
        // Never join here: stopping a Windows Graphics Capture source can wait
        // on the captured app, and that used to freeze the window (and its
        // close button) for as long as the app took to answer. Chain the
        // teardown onto the existing reaper so no thread is ever abandoned.
        std::thread current = std::move(previewThread_);
        std::thread earlier = std::move(previewReaper_);
        previewReaper_ = std::thread(
            [current = std::move(current), earlier = std::move(earlier)]() mutable {
                if (current.joinable()) current.join();
                if (earlier.joinable()) earlier.join();
            });
    }
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex_);
        previewBitmap_.reset();
        previewPixels_.clear();
        previewWidth_ = previewHeight_ = 0;
    }
    previewPostMs_ = 0;
}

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
    std::wstring tip;
    if (recording_) {
        tip = FormatString(L"EasyCapture — %s %s",
                           liveMode_ ? L().liveBadge : L"REC",
                           FormatDuration(recorder_.ElapsedMs()).c_str());
    } else {
        tip = kWindowTitle;
    }
    // The tip is polled every few seconds; only talk to the shell when it
    // actually changed.
    if (tip == trayTipCache_) return;
    trayTipCache_ = tip;

    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = hwnd_;
    nid.uID = kTrayId;
    nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    wcsncpy_s(nid.szTip, tip.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void App::HideToTray(bool balloon) {
    if (!trayAdded_) CreateTray();
    ShowWindow(hwnd_, SW_HIDE);
    StopPreview();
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
    UpdatePreviewVisibility();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::ShowTrayMenu(POINT pt) {
    HMENU menu = CreatePopupMenu();
    if (!menu) return;
    AppendMenuW(menu, MF_STRING, kTrayShow, L().trayShow);
    if (recording_ && liveMode_) {
        AppendMenuW(menu, MF_STRING | MF_GRAYED, kTrayRecord, L().trayStart);
        AppendMenuW(menu, MF_STRING, kTrayLive, L().trayStopLive);
    } else if (recording_) {
        AppendMenuW(menu, MF_STRING, kTrayRecord, L().trayStop);
        AppendMenuW(menu, MF_STRING | MF_GRAYED, kTrayLive, L().trayLive);
        AppendMenuW(menu, MF_STRING, kTrayPause, paused_ ? L().trayResume : L().trayPause);
    } else {
        AppendMenuW(menu, MF_STRING, kTrayRecord, L().trayStart);
        AppendMenuW(menu, MF_STRING, kTrayLive, L().trayLive);
    }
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
    case kTrayLive:
        ShowFromTray();
        ToggleLive();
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
        OpenSettings(true);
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

void App::RefreshSources(bool force) {
    (void)force;
    RefreshMonitors();
    if (screenMode_) return;
    auto list = EnumerateAppWindows(hwnd_);
    ApplyWindowList(std::move(list));
    EnsureSelection();
    if (sourceMenuOpen_) {
        BuildSourceMenu();
        LayoutSourceMenu();
    }
}

void App::RefreshMonitors() {
    monitors_ = EnumerateMonitors();
    if (selectedMonitor_ >= (int)monitors_.size()) selectedMonitor_ = 0;
    EnsureSelection();
}

// Window enumeration pokes foreign windows (icons, process names) and can take
// hundreds of milliseconds on a busy desktop. It never runs on the UI thread
// after startup; the result is applied when it arrives.
void App::RequestSourceScan(bool force) {
    if (screenMode_ || sceneMode_) return;
    scanForce_ = scanForce_ || force;
    if (scanBusy_.exchange(true)) {
        scanAgain_ = true;
        return;
    }
    if (scanThread_.joinable()) scanThread_.join();
    scanThread_ = std::thread([this] { ScanWindowsAsync(); });
}

void App::ScanWindowsAsync() {
    do {
        scanAgain_ = false;
        auto list = EnumerateAppWindows(hwnd_);
        {
            std::lock_guard<std::mutex> lock(scanMutex_);
            scanWindows_ = std::move(list);
        }
        if (hwnd_) PostMessageW(hwnd_, WM_EC_SOURCES_READY, 0, 0);
    } while (scanAgain_.load());
    scanBusy_ = false;
}

void App::ApplyWindowList(std::vector<AppWindow>&& list) {
    bool changed = list.size() != windows_.size();
    if (!changed) {
        for (size_t i = 0; i < list.size(); ++i) {
            if (list[i].hwnd != windows_[i].hwnd || list[i].title != windows_[i].title) {
                changed = true;
                break;
            }
        }
    }

    HWND previous = selectedWindow_;
    windows_ = std::move(list);
    if (!changed) {
        EnsureSelection();
        return;
    }

    selectedWindow_ = nullptr;
    for (const auto& window : windows_) {
        if (window.hwnd == previous) {
            selectedWindow_ = previous;
            break;
        }
    }
    EnsureSelection();
    if (sourceMenuOpen_) {
        BuildSourceMenu();
        LayoutSourceMenu();
    }
    UpdateStatusText();
    if (view_ == View::Home) InvalidateRect(hwnd_, nullptr, FALSE);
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
    if (demoMode_ && !screenMode_ && !sceneMode_) {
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
        if (liveMode_) {
            statusText_ = L().liveStop;
        } else {
            UINT64 ms = savingStartedMs_ ? GetTickCount64() - savingStartedMs_ : 0;
            statusText_ = FormatString(L"%s  ·  %.1f s", L().saving, (double)ms / 1000.0);
        }
    } else if (recording_) {
        UINT64 elapsed = recorder_.ElapsedMs();
        if (liveMode_) {
            LiveInfo info = recorder_.LiveStatus();
            UINT kbps = info.videoKbps + info.audioKbps;
            if (kbps == 0) kbps = recorder_.Bitrate() / 1000;
            statusText_ = FormatString(L().liveStatusFmt, FormatDuration(elapsed).c_str(), kbps,
                                       (unsigned long long)info.dropped);
            return;
        }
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
    } else if (liveEnded_) {
        statusText_ = L().liveEnded;
    } else if (!lastFile_.empty()) {
        statusText_ = FormatString(L().savedFmt, FileNameOf(lastFile_).c_str());
    } else {
        statusText_ = L().ready;
    }
}

void App::UpdateTitle() {
    std::wstring title = kWindowTitle;
    if (stopping_) {
        title = FormatString(L"%s — EasyCapture", liveMode_ ? L().liveStop : L().saving);
    } else if (recording_) {
        if (liveMode_) {
            title = FormatString(L"● %s %s — EasyCapture", L().liveBadge,
                                 FormatDuration(recorder_.ElapsedMs()).c_str());
        } else if (paused_) {
            title = FormatString(L"❚❚ %s — EasyCapture",
                                 FormatDuration(recorder_.ElapsedMs()).c_str());
        } else {
            title = FormatString(L"● REC %s — EasyCapture",
                                 FormatDuration(recorder_.ElapsedMs()).c_str());
        }
    }
    SetWindowTextW(hwnd_, title.c_str());
}

void App::ToggleRecording() {
    if (stopping_ || starting_ || streamDialogOpen_) return;
    if (recording_) {
        if (liveMode_) return;
        StopRecording();
    } else {
        StartRecording();
    }
}

void App::ToggleLive() {
    if (stopping_ || starting_ || streamDialogOpen_) return;
    if (recording_) {
        if (liveMode_) StopRecording();
        return;
    }
    StartLiveStream();
}

void App::StartRecording() {
    if (starting_ || recording_ || stopping_) return;
    BeginCapture(false);
}

void App::StartLiveStream() {
    if (starting_ || recording_ || stopping_) return;
    int target = std::clamp(streamTarget_, 0, 2);
    std::wstring url = TrimSpaces(CurrentStreamUrl(target));
    if (url.size() <= 7 || _wcsnicmp(url.c_str(), L"rtmp://", 7) != 0) {
        OpenStreamDialog(true);
        streamField_ = 0;
        focused_ = UiId::StreamUrl;
        streamError_ = L().streamErrUrl;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    std::wstring key;
    if (!LoadSecret(StreamSecretTarget(target), &key) || TrimSpaces(key).empty()) {
        OpenStreamDialog(true);
        streamField_ = 1;
        focused_ = UiId::StreamKey;
        streamError_ = L().errNoStreamKey;
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    BeginCapture(true);
}

std::wstring App::CurrentStreamUrl(int target) const {
    int index = std::clamp(target, 0, 2);
    if (!streamUrls_[index].empty()) return streamUrls_[index];
    return DefaultStreamUrl(index);
}

std::wstring App::StreamSecretTarget(int target) const {
    switch (target) {
    case 0:
        return L"EasyCapture/stream/youtube";
    case 1:
        return L"EasyCapture/stream/twitch";
    default:
        return L"EasyCapture/stream/custom";
    }
}

bool App::StreamHasKey(int target) const {
    if (demoMode_) return target == 0 || target == 1;
    return HasSecret(StreamSecretTarget(target));
}

const wchar_t* App::StreamTargetName(int target) const {
    return target == 0 ? L().destYoutube : (target == 1 ? L().destTwitch : L().destCustom);
}

bool App::BeginCapture(bool live) {
    if (starting_ || recording_ || stopping_) return false;

    // The scene editor is also the scene target: pressing Start there always
    // records the custom scene, even if the home screen points elsewhere.
    if (view_ == View::Scene) {
        sceneMode_ = true;
        screenMode_ = false;
    }

    if (sceneMode_) {
        if (!scene_.HasBackground()) {
            MessageBoxW(hwnd_, L().errNoSceneBg, kWindowTitle, MB_OK | MB_ICONWARNING);
            return false;
        }
        if (scene_.monitorBackground) {
            monitors_ = EnumerateMonitors();
            if (scene_.monitorIndex >= (int)monitors_.size()) scene_.monitorIndex = 0;
            if (monitors_.empty()) {
                MessageBoxW(hwnd_, L().errNoScreen, kWindowTitle, MB_OK | MB_ICONWARNING);
                return false;
            }
        }
    } else if (screenMode_) {
        if (monitors_.empty()) {
            RefreshSources(true);
            if (monitors_.empty()) {
                MessageBoxW(hwnd_, L().errNoScreen, kWindowTitle, MB_OK | MB_ICONWARNING);
                return false;
            }
        }
    } else {
        if (!selectedWindow_ || !IsWindow(selectedWindow_)) {
            MessageBoxW(hwnd_, L().errNoWindow, kWindowTitle, MB_OK | MB_ICONWARNING);
            return false;
        }
    }

    if (!live && !IsDirectoryWritable(folder_)) {
        std::wstring message = FormatString(L().errFolderFmt, folder_.c_str());
        MessageBoxW(hwnd_, message.c_str(), kWindowTitle, MB_OK | MB_ICONWARNING);
        return false;
    }

    RecordSettings settings;
    settings.fps = (UINT)fps_;
    settings.quality = highQuality_ ? Quality::High : Quality::Standard;
    settings.audioEnabled = (audioMode_ != 2) || mic_;
    settings.systemAudio = audioMode_ == 1 || audioMode_ == 3;
    settings.mic = mic_;
    settings.live = live;
    if (live) {
        int target = std::clamp(streamTarget_, 0, 2);
        std::wstring url = TrimSpaces(CurrentStreamUrl(target));
        std::wstring key;
        if (url.size() <= 7 || _wcsnicmp(url.c_str(), L"rtmp://", 7) != 0) {
            OpenStreamDialog(true);
            streamField_ = 0;
            focused_ = UiId::StreamUrl;
            streamError_ = L().streamErrUrl;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return false;
        }
        if (!LoadSecret(StreamSecretTarget(target), &key) || TrimSpaces(key).empty()) {
            OpenStreamDialog(true);
            streamField_ = 1;
            focused_ = UiId::StreamKey;
            streamError_ = L().errNoStreamKey;
            InvalidateRect(hwnd_, nullptr, FALSE);
            return false;
        }
        settings.liveReconnect = true;
        settings.liveUrl = url;
        settings.liveKey = TrimSpaces(key);
    } else {
        settings.outputPath = MakeOutputPath();
    }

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
            if (audioMode_ != 2) {
                for (const SceneLayer& layer : scene_.layers) {
                    if (!layer.audio || layer.pid == 0) continue;
                    if (std::find(settings.appAudioPids.begin(), settings.appAudioPids.end(),
                                  layer.pid) == settings.appAudioPids.end())
                        settings.appAudioPids.push_back(layer.pid);
                }
            }
            // "Scene audio" with every layer muted: record without audio instead
            // of failing to start (the microphone alone still needs audio on).
            if (!settings.systemAudio && settings.appAudioPids.empty() && !settings.mic)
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

    // The live preview captures the same windows; let it go first so the real
    // recording/stream owns the WGC sessions.
    StopPreview();

    SetCursor(LoadCursorW(nullptr, IDC_WAIT));
    starting_ = true;
    liveMode_ = live;
    liveEnded_ = false;
    statusText_ = live ? L().liveStarting : L().starting;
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
    return true;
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
    if (!recording_ || stopping_ || liveMode_) return;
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
    ClearWindowCaches();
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

    RECT stop{pill.right - S(10) - S(32), cy - S(16), pill.right - S(10), cy + S(16)};
    RECT pause{stop.left - S(6) - S(32), stop.top, stop.left - S(6), stop.bottom};

    if (!liveMode_ && PtInRect(&pause, pt)) {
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

// ---------------------------------------------------------------------------
// Recording HUD
// ---------------------------------------------------------------------------

void App::PaintHud(Graphics& g, int width, int height) {
    (void)width;
    (void)height;
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.Clear(Color(0, 0, 0, 0));

    float appear = previewMode_ ? 1.0f : std::clamp(hudAppear_, 0.0f, 1.0f);
    if (appear <= 0.01f) return;
    auto fade = [appear](const Color& c) {
        return WithAlpha(c, (BYTE)std::lround((float)c.GetA() * appear));
    };

    int pad = S(kHudShadow);
    RECT pill{pad, pad, pad + S(kHudWidth), pad + S(kHudHeight)};
    int slide = (int)std::lround((1.0f - EaseOutQuint(appear)) * (float)S(10));
    OffsetRect(&pill, 0, slide);

    // The HUD is always dark, like the Windows capture toolbar: it floats over
    // arbitrary content and must never depend on the app theme.
    Color surface = Rgb(32, 32, 32);
    FillRound(g, pill, S(10), fade(surface));
    StrokeRound(g, pill, S(10), fade(Color(46, 255, 255, 255)), S(1));

    int cy = (pill.top + pill.bottom) / 2;
    bool paused = recording_ && paused_;
    bool live = recording_ && liveMode_;

    int dotX = pill.left + S(22);
    Color dotColor = paused ? Rgb(240, 180, 41) : Rgb(232, 60, 70);
    if (!paused) {
        float phase = std::fmod(pulseT_ * 1.15f, 1.0f);
        StrokeCircle(g, dotX, cy, S(5) + (int)std::lround(phase * (float)S(6)),
                     fade(WithAlpha(dotColor, (BYTE)std::lround((1.0f - phase) * 130.0f))), S(1));
    }
    FillCircle(g, dotX, cy, S(4), fade(dotColor));

    // Button geometry is mirrored in HudHitTest().
    RECT stopBtn{pill.right - S(10) - S(32), cy - S(16), pill.right - S(10), cy + S(16)};
    RECT pauseBtn{stopBtn.left - S(6) - S(32), stopBtn.top, stopBtn.left - S(6), stopBtn.bottom};

    float pauseHover = previewMode_ ? 0.0f : hudPauseAnim_.value;
    float stopHover = previewMode_ ? 0.0f : hudStopAnim_.value;

    if (!live) {
        if (pauseHover > 0.01f)
            FillRound(g, pauseBtn, S(6),
                      fade(Color((BYTE)std::lround(34.0f * pauseHover), 255, 255, 255)));

        int pcx = (pauseBtn.left + pauseBtn.right) / 2;
        int pcy = (pauseBtn.top + pauseBtn.bottom) / 2;
        if (paused) {
            GraphicsPath play;
            PointF triangle[3] = {
                PointF((REAL)(pcx - S(4)), (REAL)(pcy - S(6))),
                PointF((REAL)(pcx + S(6)), (REAL)pcy),
                PointF((REAL)(pcx - S(4)), (REAL)(pcy + S(6))),
            };
            play.AddPolygon(triangle, 3);
            SolidBrush brush(fade(Rgb(255, 255, 255)));
            g.FillPath(&brush, &play);
        } else {
            int barW = S(3);
            int barH = S(13);
            RECT leftBar{pcx - S(4) - barW / 2, pcy - barH / 2, pcx - S(4) + barW / 2,
                         pcy + barH / 2};
            RECT rightBar{pcx + S(4) - barW / 2, pcy - barH / 2, pcx + S(4) + barW / 2,
                          pcy + barH / 2};
            FillRound(g, leftBar, barW / 2, fade(Rgb(255, 255, 255)));
            FillRound(g, rightBar, barW / 2, fade(Rgb(255, 255, 255)));
        }
    }

    Color stopFill = Mix(Rgb(196, 43, 52), Rgb(222, 64, 74), stopHover);
    FillRound(g, stopBtn, S(6), fade(stopFill));
    RECT square{stopBtn.left + S(10), stopBtn.top + S(9), stopBtn.right - S(10),
                stopBtn.bottom - S(9)};
    FillRound(g, square, S(2), fade(Rgb(255, 255, 255)));

    int textRight = live ? stopBtn.left - S(8) : pauseBtn.left - S(8);
    RECT timerRc{pill.left + S(40), pill.top + S(8), textRight, pill.top + S(29)};
    std::wstring timer = FormatDuration(previewMode_ ? previewMs_ : recorder_.ElapsedMs());
    DrawLabel(g, timer, fontHudTimer_.get(), fade(Rgb(255, 255, 255)), timerRc);

    std::wstring target = hudTarget_.empty() ? std::wstring(kWindowTitle) : hudTarget_;
    if (live) {
        LiveInfo info = recorder_.LiveStatus();
        UINT kbps = info.videoKbps + info.audioKbps;
        target = FormatString(L"%s · %s", L().liveBadge, target.c_str());
        if (kbps > 0) target += FormatString(L" · %u kbps", kbps);
    } else if (paused) {
        target = FormatString(L"%s · %s", L().pausedShort, target.c_str());
    }
    RECT targetRc{pill.left + S(41), pill.top + S(26), textRight, pill.bottom - S(7)};
    DrawLabel(g, target, fontHudSmall_.get(), fade(Rgb(176, 170, 192)), targetRc);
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
            StartAnimations();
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
            StartAnimations();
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
    case WM_PAINT:
        ValidateRect(hud_, nullptr);
        return 0;
    case WM_ERASEBKGND:
        return 1;
    default:
        break;
    }
    return DefWindowProcW(hud_, message, wParam, lParam);
}

// ---------------------------------------------------------------------------
// Documentation screenshots
// ---------------------------------------------------------------------------

bool App::SavePreview(const std::wstring& path, int forcedTheme, Lang forcedLang, Tab tab,
                      bool demo, bool recording) {
    if (forcedTheme == 1) {
        themeMode_ = ThemeMode::Light;
        theme_ = MakeTheme(false, BrandAccent(false));
    } else if (forcedTheme == 2) {
        themeMode_ = ThemeMode::Dark;
        theme_ = MakeTheme(true, BrandAccent(true));
    }
    lang_ = forcedLang;

    view_ = tab == Tab::Scene ? View::Scene : View::Home;
    if (recording) {
        recording_ = true;
        paused_ = false;
        previewMode_ = true;
        previewMs_ = 2 * 60 * 1000 + 41 * 1000;
        hudTarget_ = lang_ == Lang::En ? L"Display 1" : L"Màn hình 1";
    }
    settingsOpen_ = tab == Tab::Settings;
    sourceMenuOpen_ = tab == Tab::Menu;
    streamDialogOpen_ = tab == Tab::Stream;
    settingsAnim_.Reset(settingsOpen_ ? 1.0f : 0.0f);
    menuAnim_.Reset(sourceMenuOpen_ ? 1.0f : 0.0f);
    streamAnim_.Reset(streamDialogOpen_ ? 1.0f : 0.0f);
    pageT_ = 1.0f;
    themeT_ = 1.0f;

    if (demo) {
        demoMode_ = true;
        SetupDemoData();
        // A made-up scene for screenshots: no real windows are captured.
        scene_ = SceneConfig{};
        scene_.monitorBackground = true;
        scene_.monitorIndex = 0;
        scene_.backgroundName = forcedLang == Lang::En ? L"Display 1" : L"Màn hình 1";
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
        selectedLayer_ = tab == Tab::Scene ? 0 : -1;
    }

    if (streamDialogOpen_) {
        streamTargetEdit_ = std::clamp(streamTarget_, 0, 2);
        for (int i = 0; i < 3; ++i) streamUrlDrafts_[i] = CurrentStreamUrl(i);
        streamUrlEdit_ = streamUrlDrafts_[streamTargetEdit_];
        streamKeyEdit_.clear();
        streamError_.clear();
        streamField_ = 1;
        streamSelectAll_ = false;
        focused_ = UiId::StreamKey;
        LayoutStreamDialog();
    }

    ApplyDwmAttributes();
    if (view_ == View::Scene) ResizeForView(true);
    Layout();
    if (sourceMenuOpen_) {
        BuildSourceMenu();
        LayoutSourceMenu();
        menuScroll_ = 0;
    }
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

void App::Paint(Graphics& g) {
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    // ClearType with grid fitting: grayscale AntiAliasGridFit left every glyph
    // edge soft, which read as "pixelated" text at 125%/150% scaling.
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHalf);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);

    RECT client{};
    GetClientRect(hwnd_, &client);
    RectF clip;
    if (g.GetVisibleClipBounds(&clip) == Ok && clip.Width > 0.0f && clip.Height > 0.0f) {
        paintClip_ = RECT{(LONG)std::floor(clip.X), (LONG)std::floor(clip.Y),
                          (LONG)std::ceil(clip.X + clip.Width),
                          (LONG)std::ceil(clip.Y + clip.Height)};
        RECT bounded{};
        if (IntersectRect(&bounded, &paintClip_, &client)) paintClip_ = bounded;
    } else {
        paintClip_ = client;
    }

    g.Clear(theme_.windowBg);

    if (view_ == View::Scene) {
        PaintScene(g);
    } else {
        PaintHome(g);
    }

    if (settingsOpen_ || settingsAnim_.value > 0.001f) PaintSettings(g);
    if (sourceMenuOpen_ || menuAnim_.value > 0.001f) PaintSourceMenu(g);
    if (streamDialogOpen_ || streamAnim_.value > 0.001f) PaintStreamDialog(g);
}

bool App::ClipHits(const RECT& rc) const {
    if (rc.right <= rc.left || rc.bottom <= rc.top) return true;
    RECT hit{};
    return IntersectRect(&hit, &rc, &paintClip_) != 0;
}

void App::DrawFocusRing(Graphics& g, const RECT& rc, int radius) {
    if (!focusVisible_) return;
    RECT ring = rc;
    InflateRect(&ring, -S(2), -S(2));
    StrokeRound(g, ring, radius + S(2), WithAlpha(theme_.focus, 220), S(2));
}

void App::DrawSegmented(Graphics& g, const RECT& container, const SegItem* items, int count,
                        int selected, bool enabled, int slot) {
    if (count <= 0) return;
    if (slot >= 0 && slot < SegCount) segRect_[slot] = container;
    int radius = S(kRadiusControl);
    FillRound(g, container, radius, theme_.segmentBg);
    StrokeRound(g, container, radius, theme_.controlStroke, S(1));

    int width = container.right - container.left;
    float itemWidth = (float)width / (float)count;

    float pos = SegPos(slot, (float)selected);
    float pillLeft = (float)container.left + itemWidth * pos;
    RECT pill{(LONG)std::lround(pillLeft) + S(2), container.top + S(2),
              (LONG)std::lround(pillLeft + itemWidth) - S(2), container.bottom - S(2)};
    if (pill.right > pill.left) {
        // Windows-style segmented control: a light surface with a hairline
        // border, never a gradient or a shadow.
        Color fill = theme_.segmentSelected;
        Color stroke = theme_.segmentSelectedStroke;
        if (!enabled) {
            fill = WithAlpha(fill, 140);
            stroke = WithAlpha(stroke, 140);
        }
        FillRound(g, pill, radius - S(1), fill);
        StrokeRound(g, pill, radius - S(1), stroke, S(1));
    }

    float widest = 0.0f;
    for (int i = 0; i < count; ++i)
        widest = std::max(widest, TextBounds(g, items[i].text, fontSmall_.get()).Width);
    bool tight = widest > itemWidth - S(10);
    const Font* normalFont = tight ? fontTiny_.get() : fontSmall_.get();
    const Font* selectedFont = tight ? fontTiny_.get() : fontSmallStrong_.get();

    for (int i = 0; i < count; ++i) {
        int left = container.left + MulDiv(width, i, count);
        int right = (i == count - 1) ? container.right : container.left + MulDiv(width, i + 1, count);
        RECT item{left, container.top, right, container.bottom};
        bool isSelected = i == selected;
        bool hovered = enabled && hover_.id == items[i].id;
        if (hovered && !isSelected) {
            RECT fill = item;
            InflateRect(&fill, -S(2), -S(2));
            float ht = HoverT(items[i].id);
            if (ht > 0.01f)
                FillRound(g, fill, radius - S(1),
                          WithAlpha(theme_.pressed, (BYTE)std::lround(200.0f * ht)));
        }
        Color color = !enabled ? theme_.textDisabled
                               : (isSelected ? theme_.textPrimary : theme_.textSecondary);
        DrawLabel(g, items[i].text, isSelected ? selectedFont : normalFont, color, item,
                  StringAlignmentCenter);
    }
}

void App::DrawSwitch(Graphics& g, const RECT& rc, bool on, bool enabled, int slot) {
    if (slot >= 0 && slot < SegCount) segRect_[slot] = rc;
    int h = rc.bottom - rc.top;
    int radius = h / 2;
    Color track = on ? theme_.accent : theme_.segmentBg;
    Color stroke = on ? WithAlpha(theme_.accent, 150) : theme_.controlStroke;
    if (!enabled) {
        track = Mix(track, theme_.windowBg, 0.5f);
        stroke = WithAlpha(stroke, 120);
    }
    FillRound(g, rc, radius, track);
    StrokeRound(g, rc, radius, stroke, S(1));

    int knob = h - S(6);
    int travel = rc.right - rc.left - S(6) - knob;
    float pos = SegPos(slot, on ? 1.0f : 0.0f);
    int cx = rc.left + S(3) + (int)std::lround((float)travel * std::clamp(pos, 0.0f, 1.0f));
    RECT knobRect{cx, rc.top + S(3), cx + knob, rc.bottom - S(3)};
    Color knobColor = enabled ? Rgb(255, 255, 255) : Rgb(235, 235, 235);
    FillRound(g, knobRect, knob / 2, knobColor);
    StrokeRound(g, knobRect, knob / 2, WithAlpha(Rgb(0, 0, 0), 26), S(1));
}

void App::DrawButton(Graphics& g, const RECT& rc, const std::wstring& text, const wchar_t* glyph,
                     const Color& fill, const Color& stroke, const Color& textColor, bool enabled,
                     bool hovered, bool pressed) {
    if (rc.right <= rc.left) return;
    Color f = fill;
    if (!enabled) {
        f = Mix(fill, theme_.windowBg, 0.55f);
    } else if (pressed) {
        f = Mix(fill, Rgb(0, 0, 0), 0.10f);
    } else if (hovered) {
        f = Mix(fill, theme_.dark ? Rgb(255, 255, 255) : Rgb(0, 0, 0), 0.07f);
    }
    int radius = S(kRadiusControl);
    FillRound(g, rc, radius, f);
    if (stroke.GetA() > 0) StrokeRound(g, rc, radius, stroke, S(1));

    int iconW = glyph ? S(16) : 0;
    int gap = glyph ? S(8) : 0;
    float textW = TextBounds(g, text, fontButton_).Width;
    float total = (float)(iconW + gap) + textW;
    int startX = rc.left + (int)std::lround(((rc.right - rc.left) - total) / 2.0f);
    if (startX < rc.left + S(8)) startX = rc.left + S(8);

    if (glyph) {
        RECT icon{startX, rc.top, startX + iconW, rc.bottom};
        DrawGlyph(g, glyph, fontIcon_, textColor, icon);
        startX += iconW + gap;
    }
    RECT labelRc{startX, rc.top, rc.right - S(6), rc.bottom};
    DrawLabel(g, text, fontButton_, textColor, labelRc);
}

void App::DrawIconButton(Graphics& g, const RECT& rc, const wchar_t* glyph, bool enabled,
                         bool hovered, bool active) {
    int radius = S(kRadiusControl);
    if (active) {
        FillRound(g, rc, radius, theme_.accentSubtle);
    } else if (hovered && enabled) {
        FillRound(g, rc, radius, theme_.hover);
    }
    Color color = !enabled ? theme_.textDisabled : (active ? theme_.accent : theme_.textSecondary);
    DrawGlyph(g, glyph, fontIcon_, color, rc);
}

void App::DrawSlider(Graphics& g, const RECT& rc, float value, bool enabled) {
    int cy = (rc.top + rc.bottom) / 2;
    int knob = S(16);
    int left = rc.left + knob / 2;
    int right = rc.right - knob / 2;
    int trackH = S(4);
    Color trackColor = enabled ? theme_.segmentBg : WithAlpha(theme_.segmentBg, 120);
    RECT track{left, cy - trackH / 2, right, cy + trackH / 2};
    FillRound(g, track, trackH / 2, trackColor);

    value = std::clamp(value, 0.0f, 1.0f);
    int fillRight = left + (int)std::lround((float)(right - left) * value);
    RECT fill{left, cy - trackH / 2, std::max(left + 1, fillRight), cy + trackH / 2};
    FillRound(g, fill, trackH / 2, enabled ? theme_.accent : theme_.textDisabled);

    int cx = fillRight;
    Color knobColor = enabled ? theme_.accent : theme_.textDisabled;
    FillCircle(g, cx, cy, knob / 2, knobColor);
    FillCircle(g, cx, cy, S(3), Rgb(255, 255, 255));
}

void App::DrawSectionLabel(Graphics& g, const RECT& rc, const std::wstring& text) {
    DrawLabel(g, text, fontTiny_.get(), theme_.textTertiary, rc);
}

void App::PaintHome(Graphics& g) {
    RECT client{};
    GetClientRect(hwnd_, &client);

    bool busy = starting_ || stopping_;
    bool canEdit = !recording_ && !starting_ && !stopping_;

    if (ClipHits(rcTitle_)) {
        DrawLabel(g, kWindowTitle, fontBrand_, theme_.textPrimary, rcTitle_);
    }
    if (ClipHits(rcGear_)) {
        bool gearHover = hover_.id == UiId::SettingsButton;
        DrawIconButton(g, rcGear_, kGlyphSettings, !stopping_, gearHover, settingsOpen_);
        if (focused_ == UiId::SettingsButton) DrawFocusRing(g, rcGear_, S(kRadiusControl));
    }

    // ---- Custom scene card: the visual centerpiece -----------------------
    int radius = S(kRadiusCard);
    if (ClipHits(rcSceneCard_)) {
        FillRound(g, rcSceneCard_, radius, theme_.cardBg);
        StrokeRound(g, rcSceneCard_, radius, theme_.cardStroke, S(1));

        DrawLabel(g, L().sourceScene, fontCaption_, theme_.textPrimary, rcSceneHead_);

        std::wstring summary;
        if (!scene_.HasBackground()) {
            summary = L().sceneNoBg;
        } else if (scene_.layers.empty()) {
            summary = SceneBackgroundName();
        } else {
            summary = FormatString(L().sceneSummaryFmt, (int)scene_.layers.size(),
                                   SceneBackgroundName().c_str());
        }
        DrawLabel(g, summary, fontSmall_, theme_.textSecondary, rcSceneSummary_,
                  StringAlignmentNear, StringTrimmingEllipsisPath);

        DrawButton(g, rcSceneEditBtn_, L().sceneEdit, kGlyphLayers, theme_.controlBg,
                   theme_.controlStroke, theme_.textPrimary, canEdit,
                   hover_.id == UiId::SceneEdit, pressed_ == UiId::SceneEdit);
        if (focused_ == UiId::SceneEdit)
            DrawFocusRing(g, rcSceneEditBtn_, S(kRadiusControl));

        // Preview image with rounded corners.
        RECT preview = rcHomePreview_;
        if (preview.right > preview.left && preview.bottom > preview.top) {
            GraphicsPath previewPath;
            AddRoundRect(previewPath, ToRectF(preview), (REAL)S(6));
            GraphicsState state = g.Save();
            g.SetClip(&previewPath, CombineModeIntersect);
            SolidBrush dark(Rgb(18, 18, 20));
            g.FillRectangle(&dark, ToRectF(preview));

            bool painted = false;
            if (sceneMode_) {
                std::lock_guard<std::mutex> lock(previewFrameMutex_);
                if (previewBitmap_ && previewBitmap_->GetLastStatus() == Ok &&
                    previewWidth_ > 0 && previewHeight_ > 0) {
                    RECT fit = preview;
                    float srcAr = (float)previewWidth_ / (float)previewHeight_;
                    int fw = fit.right - fit.left;
                    int fh = fit.bottom - fit.top;
                    if ((float)fw / (float)std::max(1, fh) > srcAr)
                        fw = (int)std::lround((float)fh * srcAr);
                    else
                        fh = (int)std::lround((float)fw / std::max(0.1f, srcAr));
                    int fx = preview.left + ((preview.right - preview.left) - fw) / 2;
                    int fy = preview.top + ((preview.bottom - preview.top) - fh) / 2;
                    RECT dst{fx, fy, fx + fw, fy + fh};
                    g.DrawImage(previewBitmap_.get(), ToRectF(dst));
                    painted = true;
                }
            }

            if (!painted && demoMode_ && sceneMode_ && !scene_.layers.empty()) {
                LinearGradientBrush backdrop(Point(preview.left, preview.top),
                                             Point(preview.right, preview.bottom),
                                             Rgb(38, 30, 66), Rgb(16, 18, 30));
                g.FillRectangle(&backdrop, ToRectF(preview));
                Color tints[3] = {Rgb(124, 58, 237), Rgb(43, 124, 211), Rgb(232, 166, 0)};
                int pw = preview.right - preview.left;
                int ph = preview.bottom - preview.top;
                for (int i = 0; i < (int)scene_.layers.size(); ++i) {
                    const NormRect& r = scene_.layers[i].rect;
                    RECT lr{preview.left + (LONG)std::lround((double)r.x * pw),
                            preview.top + (LONG)std::lround((double)r.y * ph),
                            preview.left + (LONG)std::lround((double)(r.x + r.w) * pw),
                            preview.top + (LONG)std::lround((double)(r.y + r.h) * ph)};
                    FillRound(g, lr, S(3), WithAlpha(tints[i % 3], 120));
                    RECT titleRc{lr.left + S(5), lr.top + S(4), lr.right - S(5), lr.top + S(20)};
                    DrawLabel(g, scene_.layers[i].title, fontTiny_, Rgb(255, 255, 255),
                              titleRc, StringAlignmentNear, StringTrimmingEllipsisPath);
                }
                painted = true;
            }

            if (!painted) {
                if (!sceneMode_) {
                    const wchar_t* glyph = screenMode_ ? kGlyphMonitor : kGlyphWindow;
                    int midX = (preview.left + preview.right) / 2;
                    int midY = (preview.top + preview.bottom) / 2;
                    int side = S(44);
                    RECT iconRc{midX - side / 2, midY - S(42), midX + side / 2, midY + S(2)};
                    DrawGlyph(g, glyph, fontIconLarge_, theme_.accent, iconRc);
                    std::wstring name = TargetName();
                    if (name.empty()) name = L().noTarget;
                    RECT nameRc{preview.left + S(16), midY + S(6), preview.right - S(16),
                                midY + S(28)};
                    DrawLabel(g, name, fontBodyStrong_, Rgb(235, 235, 235), nameRc,
                              StringAlignmentCenter, StringTrimmingEllipsisCharacter);
                    SIZE sz = TargetSize();
                    if (sz.cx > 0 && sz.cy > 0) {
                        RECT sizeRc{preview.left + S(16), midY + S(28), preview.right - S(16),
                                    midY + S(46)};
                        DrawLabel(g, FormatString(L"%u × %u", sz.cx, sz.cy), fontSmall_,
                                  Rgb(160, 160, 170), sizeRc, StringAlignmentCenter);
                    }
                } else if (!scene_.HasBackground()) {
                    DrawLabel(g, L().sceneNoBg, fontSmall_, Rgb(150, 150, 150), preview,
                              StringAlignmentCenter);
                } else {
                    DrawLabel(g, L().livePreview, fontSmall_, Rgb(140, 140, 140), preview,
                              StringAlignmentCenter);
                }
            }

            if (recording_ || (stopping_ && liveMode_)) {
                std::wstring badgeText = liveMode_ ? L().liveBadge : L().rec;
                float bw = TextBounds(g, badgeText, fontTiny_).Width + S(14);
                RECT badge{preview.left + S(8), preview.top + S(8),
                           preview.left + S(8) + (LONG)std::lround(bw), preview.top + S(8) + S(20)};
                FillRound(g, badge, S(3), Rgb(210, 40, 52));
                DrawLabel(g, badgeText, fontTiny_, Rgb(255, 255, 255), badge,
                          StringAlignmentCenter);
            }
            g.Restore(state);
            StrokeRound(g, preview, S(6), WithAlpha(Rgb(255, 255, 255), theme_.dark ? 18 : 26),
                        S(1));
        }

        // Source selector row inside the card.
        {
            bool hovered = hover_.id == UiId::SourceCard && canEdit;
            FillRound(g, rcSource_, S(kRadiusControl),
                      hovered ? theme_.controlBgHover : theme_.segmentBg);
            StrokeRound(g, rcSource_, S(kRadiusControl), theme_.controlStroke, S(1));

            FillRound(g, rcSourceTile_, S(5), theme_.accentSubtle);
            StrokeRound(g, rcSourceTile_, S(5), theme_.accentBorder, S(1));
            bool drewIcon = false;
            if (!screenMode_ && !sceneMode_) {
                for (const auto& window : windows_) {
                    if (window.hwnd != selectedWindow_) continue;
                    if (window.icon && window.icon->GetLastStatus() == Ok) {
                        int side = rcSourceTile_.bottom - rcSourceTile_.top - S(4);
                        int cx = (rcSourceTile_.left + rcSourceTile_.right) / 2;
                        int cy = (rcSourceTile_.top + rcSourceTile_.bottom) / 2;
                        g.DrawImage(window.icon.get(), cx - side / 2, cy - side / 2, side, side);
                        drewIcon = true;
                    }
                    break;
                }
            }
            if (!drewIcon) {
                const wchar_t* glyph =
                    sceneMode_ ? kGlyphLayers : (screenMode_ ? kGlyphMonitor : kGlyphWindow);
                DrawGlyph(g, glyph, fontIcon_, theme_.accent, rcSourceTile_);
            }

            int textX = rcSourceTile_.right + S(9);
            int textRight = rcSource_.right - S(32);
            RECT titleRc{textX, rcSource_.top + S(3), textRight, rcSource_.top + S(18)};
            RECT subRc{textX, rcSource_.top + S(16), textRight, rcSource_.bottom - S(2)};
            std::wstring target = sceneMode_ ? std::wstring(L().sourceScene) : TargetName();
            if (target.empty()) target = L().noTarget;
            DrawLabel(g, target, fontSmallStrong_, theme_.textPrimary, titleRc,
                      StringAlignmentNear, StringTrimmingEllipsisPath);
            SIZE size = TargetSize();
            std::wstring subtitle;
            if (screenMode_) {
                if (size.cx > 0) subtitle = FormatString(L"%u × %u", size.cx, size.cy);
            } else if (sceneMode_) {
                if (!scene_.HasBackground())
                    subtitle = L().sceneNoBg;
                else
                    subtitle = SceneBackgroundName();
            } else {
                for (const auto& window : windows_) {
                    if (window.hwnd == selectedWindow_) {
                        subtitle = window.process;
                        break;
                    }
                }
                if (subtitle.empty() && size.cx > 0)
                    subtitle = FormatString(L"%u × %u", size.cx, size.cy);
            }
            if (subtitle.empty()) subtitle = L().noWindowsHint;
            DrawLabel(g, subtitle, fontTiny_, theme_.textSecondary, subRc, StringAlignmentNear,
                      StringTrimmingEllipsisPath);
            RECT chevron{rcSource_.right - S(28), rcSource_.top, rcSource_.right - S(8),
                         rcSource_.bottom};
            DrawGlyph(g, kGlyphChevron, fontIconSmall_,
                      canEdit ? theme_.textTertiary : theme_.textDisabled, chevron);
            if (focused_ == UiId::SourceCard)
                DrawFocusRing(g, rcSource_, S(kRadiusControl));
        }
    }

    // ---- Destination -----------------------------------------------------
    if (ClipHits(rcDest_)) {
        bool hovered = hover_.id == UiId::Destination && canEdit;
        FillRound(g, rcDest_, radius,
                  hovered ? Mix(theme_.cardBg, theme_.dark ? Rgb(255, 255, 255) : Rgb(0, 0, 0),
                                0.05f)
                          : theme_.cardBg);
        StrokeRound(g, rcDest_, radius, hovered ? theme_.controlStrokeHover : theme_.cardStroke,
                    S(1));
        FillRound(g, rcDestIcon_, S(6), theme_.accentSubtle);
        StrokeRound(g, rcDestIcon_, S(6), theme_.accentBorder, S(1));
        DrawGlyph(g, kGlyphGlobe, fontIcon_, theme_.accent, rcDestIcon_);

        int textX = rcDestIcon_.right + S(11);
        int textRight = rcDest_.right - S(34);
        RECT labelRc{textX, rcDest_.top + S(7), textRight, rcDest_.top + S(21)};
        DrawLabel(g, L().destination, fontTiny_, theme_.textTertiary, labelRc);
        std::wstring destText;
        bool ready = StreamHasKey(streamTarget_) &&
                     [&] {
                         std::wstring url = TrimSpaces(CurrentStreamUrl(streamTarget_));
                         return url.size() > 7 &&
                                _wcsnicmp(url.c_str(), L"rtmp://", 7) == 0;
                     }();
        if (ready) {
            destText = FormatString(L().destinationReady, StreamTargetName(streamTarget_));
        } else {
            destText = L().destinationEmpty;
        }
        RECT valueRc{textX, rcDest_.top + S(21), textRight, rcDest_.bottom - S(7)};
        DrawLabel(g, destText, fontSmallStrong_, ready ? theme_.textPrimary : theme_.textSecondary,
                  valueRc, StringAlignmentNear, StringTrimmingEllipsisPath);
        int cy = (rcDest_.top + rcDest_.bottom) / 2;
        RECT chevron{rcDest_.right - S(30), cy - S(11), rcDest_.right - S(8), cy + S(11)};
        DrawGlyph(g, kGlyphChevron, fontIconSmall_,
                  canEdit ? theme_.textTertiary : theme_.textDisabled, chevron);
        if (focused_ == UiId::Destination) DrawFocusRing(g, rcDest_, radius);
    }

    // ---- Audio + microphone ---------------------------------------------
    if (ClipHits(rcAudioLabel_) || ClipHits(rcAudioRow_) || ClipHits(rcMic_)) {
        DrawSectionLabel(g, rcAudioLabel_, L().audio);

        RECT micLabel{rcMic_.left - S(20), rcMic_.top, rcMicSwitch_.left - S(6), rcMic_.bottom};
        DrawLabel(g, L().microphone, fontSmall_, canEdit ? theme_.textSecondary : theme_.textDisabled,
                  micLabel, StringAlignmentFar);
        DrawSwitch(g, rcMicSwitch_, mic_, canEdit, SegSwitchMic);
        if (focused_ == UiId::MicToggle) DrawFocusRing(g, rcMicSwitch_, S(16));

        SegItem items[4];
        int count = AudioOptionCount();
        for (int i = 0; i < count; ++i) items[i] = AudioSegmentItem(i);
        DrawSegmented(g, rcAudioRow_, items, count, AudioSelectedIndex(), canEdit, SegAudio);
        for (int i = 0; i < count; ++i) {
            int mode = AudioOptionMode(i);
            if (focused_ == AudioUiId(mode))
                DrawFocusRing(g, rcAudioRow_, S(kRadiusControl));
        }
    }

    // ---- Actions ---------------------------------------------------------
    if (recording_) {
        bool paused = paused_ && !liveMode_;
        Color dotColor = paused ? theme_.warning : Rgb(228, 60, 70);
        std::wstring timer =
            FormatDuration(previewMode_ ? previewMs_ : recorder_.ElapsedMs());
        float timerW = TextBounds(g, timer, fontTimer_).Width;
        int centerX = (rcTimer_.left + rcTimer_.right) / 2;
        int cx = centerX - (int)std::lround(timerW / 2.0f) - S(16);
        int cyDot = (rcTimer_.top + rcTimer_.bottom) / 2;
        float phase = std::fmod(pulseT_ * 1.15f, 1.0f);
        if (!paused) {
            StrokeCircle(g, cx, cyDot, S(5) + (int)std::lround(phase * (float)S(6)),
                         WithAlpha(dotColor, (BYTE)std::lround((1.0f - phase) * 120.0f)), S(1));
        }
        FillCircle(g, cx, cyDot, S(4), dotColor);
        DrawLabel(g, timer, fontTimer_, theme_.textPrimary, rcTimer_, StringAlignmentCenter);

        if (liveMode_) {
            float bw = TextBounds(g, L().liveBadge, fontTiny_).Width + S(14);
            int bx = centerX + (int)std::lround(timerW / 2.0f) + S(14);
            RECT badge{bx, rcTimer_.top + S(3), bx + (LONG)std::lround(bw), rcTimer_.bottom - S(3)};
            FillRound(g, badge, S(3), Rgb(210, 40, 52));
            DrawLabel(g, L().liveBadge, fontTiny_, Rgb(255, 255, 255), badge,
                      StringAlignmentCenter);
        }

        if (rcPause_.right > rcPause_.left) {
            std::wstring label = paused ? L().trayResume : L().trayPause;
            Color fill = (pressed_ == UiId::Pause || hover_.id == UiId::Pause)
                             ? theme_.controlBgHover
                             : theme_.controlBg;
            FillRound(g, rcPause_, S(kRadiusControl), fill);
            StrokeRound(g, rcPause_, S(kRadiusControl), theme_.controlStroke, S(1));
            float tw = TextBounds(g, label, fontButton_).Width;
            int iconW = S(11);
            int total = iconW + S(9) + (int)std::lround(tw);
            int sx = rcPause_.left + ((rcPause_.right - rcPause_.left) - total) / 2;
            int cyc = (rcPause_.top + rcPause_.bottom) / 2;
            if (paused) {
                GraphicsPath play;
                PointF triangle[3] = {
                    PointF((REAL)sx, (REAL)(cyc - S(7))),
                    PointF((REAL)(sx + S(11)), (REAL)cyc),
                    PointF((REAL)sx, (REAL)(cyc + S(7))),
                };
                play.AddPolygon(triangle, 3);
                SolidBrush brush(theme_.textPrimary);
                g.FillPath(&brush, &play);
            } else {
                int barW = S(3);
                int barH = S(14);
                FillRound(g, RECT{sx, cyc - barH / 2, sx + barW, cyc + barH / 2}, S(1),
                          theme_.textPrimary);
                FillRound(g, RECT{sx + S(8), cyc - barH / 2, sx + S(8) + barW, cyc + barH / 2},
                          S(1), theme_.textPrimary);
            }
            RECT labelRc{sx + iconW + S(9), rcPause_.top, rcPause_.right - S(6),
                         rcPause_.bottom};
            DrawLabel(g, label, fontButton_, theme_.textPrimary, labelRc);
            if (focused_ == UiId::Pause) DrawFocusRing(g, rcPause_, S(kRadiusControl));
        }

        if (rcStop_.right > rcStop_.left) {
            std::wstring stopLabel = liveMode_ ? L().liveStop : L().stop;
            Color fill = theme_.danger;
            if (pressed_ == UiId::Stop)
                fill = Mix(theme_.danger, Rgb(0, 0, 0), 0.12f);
            else if (hover_.id == UiId::Stop)
                fill = theme_.dangerHover;
            FillRound(g, rcStop_, S(kRadiusControl), fill);
            float tw = TextBounds(g, stopLabel, fontButton_).Width;
            int iconW = S(10);
            int total = iconW + S(9) + (int)std::lround(tw);
            int sx = rcStop_.left + ((rcStop_.right - rcStop_.left) - total) / 2;
            int cyc = (rcStop_.top + rcStop_.bottom) / 2;
            FillRound(g, RECT{sx, cyc - S(5), sx + iconW, cyc + S(5)}, S(2), Rgb(255, 255, 255));
            RECT labelRc{sx + iconW + S(9), rcStop_.top, rcStop_.right - S(6), rcStop_.bottom};
            DrawLabel(g, stopLabel, fontButton_, Rgb(255, 255, 255), labelRc);
            if (focused_ == UiId::Stop) DrawFocusRing(g, rcStop_, S(kRadiusControl));
        }
    } else {
        std::wstring liveText = L().liveStart;
        if (starting_ && liveMode_)
            liveText = L().liveStarting;
        else if (stopping_ && liveMode_)
            liveText = L().liveStop;
        std::wstring recordText = starting_ && !liveMode_ ? L().startingButton
                                  : stopping_ && !liveMode_ ? L().savingButton
                                                             : L().recordShort;

        Color liveFill = busy ? Mix(theme_.accent, theme_.windowBg, 0.55f) : theme_.accent;
        DrawButton(g, rcLive_, liveText, kGlyphVideo, liveFill, Color(0, 0, 0, 0),
                   theme_.onAccent, !busy, hover_.id == UiId::Live, pressed_ == UiId::Live);
        if (focused_ == UiId::Live) DrawFocusRing(g, rcLive_, S(kRadiusControl));

        DrawButton(g, rcRecord_, recordText, nullptr,
                   busy ? Mix(theme_.controlBg, theme_.windowBg, 0.35f) : theme_.controlBg,
                   theme_.controlStroke, busy ? theme_.textDisabled : theme_.textPrimary, !busy,
                   hover_.id == UiId::Record, pressed_ == UiId::Record);
        if (rcRecord_.right > rcRecord_.left) {
            float textW = TextBounds(g, recordText, fontButton_).Width;
            int cxDot = (rcRecord_.left + rcRecord_.right) / 2 - (int)std::lround(textW / 2.0f) -
                        S(13);
            int cyDot = (rcRecord_.top + rcRecord_.bottom) / 2;
            Color dot = busy ? theme_.textDisabled : Rgb(210, 40, 52);
            FillCircle(g, cxDot, cyDot, S(4), dot);
        }
        if (focused_ == UiId::Record) DrawFocusRing(g, rcRecord_, S(kRadiusControl));
    }

    if (ClipHits(rcHint_)) {
        DrawLabel(g, L().hotkeyInfo, fontTiny_, theme_.textTertiary, rcHint_,
                  StringAlignmentCenter);
    }

    PaintFooter(g);

    if (focused_ == UiId::LastFile && !lastFile_.empty())
        DrawFocusRing(g, rcFooterLink_, S(kRadiusControl));
}

void App::PaintFooter(Graphics& g) {
    bool showLink = !lastFile_.empty() && !recording_ && !stopping_;
    RECT textRc = rcFooter_;
    if (showLink) textRc.right = rcFooterLink_.left - S(8);
    DrawLabel(g, statusText_, fontSmall_, theme_.textTertiary, textRc, StringAlignmentNear,
              StringTrimmingEllipsisPath);

    if (!showLink) return;
    bool hovered = hover_.id == UiId::LastFile;
    if (hovered) FillRound(g, rcFooterLink_, S(kRadiusControl), theme_.hover);
    int iconW = S(14);
    RECT icon{rcFooterLink_.left + S(4), rcFooterLink_.top, rcFooterLink_.left + S(4) + iconW,
              rcFooterLink_.bottom};
    DrawGlyph(g, kGlyphFolder, fontIconSmall_, theme_.accent, icon);
    RECT label{icon.right + S(5), rcFooterLink_.top, rcFooterLink_.right, rcFooterLink_.bottom};
    DrawLabel(g, L().openFolder, fontSmall_, theme_.accent, label, StringAlignmentNear);
}

void App::PaintSettings(Graphics& g) {
    float t = std::clamp(settingsAnim_.value, 0.0f, 1.0f);
    float eased = EaseOutCubic(t);
    RECT client{};
    GetClientRect(hwnd_, &client);

    SolidBrush scrim(WithAlpha(theme_.scrim, (BYTE)std::lround((float)theme_.scrim.GetA() * eased)));
    g.FillRectangle(&scrim, ToRectF(client));

    int dx = (int)std::lround((1.0f - eased) * (float)S(28));
    GraphicsState state = g.Save();
    g.TranslateTransform((REAL)dx, 0.0f);

    RECT panel = rcSetPanel_;
    RECT shadow = panel;
    OffsetRect(&shadow, 0, S(4));
    FillRound(g, shadow, S(kRadiusCard), WithAlpha(Rgb(0, 0, 0), (BYTE)std::lround(36.0f * eased)));
    FillRound(g, panel, S(kRadiusCard), theme_.cardBg);
    StrokeRound(g, panel, S(kRadiusCard), theme_.cardStroke, S(1));

    int x0 = panel.left + S(16);
    int x1 = panel.right - S(16);

    RECT title{ x0, rcSetClose_.top, rcSetClose_.left - S(8), rcSetClose_.bottom };
    DrawLabel(g, L().tabSettings, fontBrand_, theme_.textPrimary, title);
    bool closeHover = hover_.id == UiId::SettingsClose;
    DrawIconButton(g, rcSetClose_, kGlyphClose, true, closeHover, false);

    auto labelOf = [&](const RECT& control, const wchar_t* text) {
        RECT r{x0, control.top, control.left - S(10), control.bottom};
        DrawLabel(g, text, fontBody_, theme_.textPrimary, r);
    };

    {
        SegItem items[3] = {{L().themeSystem, UiId::ThemeSystem},
                            {L().themeLight, UiId::ThemeLight},
                            {L().themeDark, UiId::ThemeDark}};
        int selected = themeMode_ == ThemeMode::System ? 0 : (themeMode_ == ThemeMode::Light ? 1 : 2);
        labelOf(rcSetTheme_, L().theme);
        DrawSegmented(g, rcSetTheme_, items, 3, selected, true, SegTheme);
    }
    {
        SegItem items[2] = {{L().languageVi, UiId::LangVi}, {L().languageEn, UiId::LangEn}};
        int selected = lang_ == Lang::En ? 1 : 0;
        labelOf(rcSetLang_, L().language);
        DrawSegmented(g, rcSetLang_, items, 2, selected, true, SegLang);
    }

    for (int i = 0; i < 3; ++i) {
        RECT line = rcSetDiv_[i];
        SolidBrush brush(theme_.divider);
        g.FillRectangle(&brush, ToRectF(line));
    }

    {
        SegItem items[2] = {{L"30 FPS", UiId::Fps30}, {L"60 FPS", UiId::Fps60}};
        int selected = fps_ == 30 ? 0 : 1;
        labelOf(rcSetFps_, L().frameRate);
        DrawSegmented(g, rcSetFps_, items, 2, selected, true, SegFps);
    }
    {
        SegItem items[2] = {{L().qualityStandard, UiId::QualityStandard},
                            {L().qualityHigh, UiId::QualityHigh}};
        int selected = highQuality_ ? 1 : 0;
        labelOf(rcSetQuality_, L().quality);
        DrawSegmented(g, rcSetQuality_, items, 2, selected, true, SegQuality);
    }

    // Save folder: a secondary button that shows where the videos go.
    bool folderHover = hover_.id == UiId::Folder;
    FillRound(g, rcSetFolder_, S(kRadiusControl),
              folderHover ? theme_.controlBgHover : theme_.controlBg);
    StrokeRound(g, rcSetFolder_, S(kRadiusControl),
                folderHover ? theme_.controlStrokeHover : theme_.controlStroke, S(1));
    RECT folderIcon{rcSetFolder_.left + S(10), rcSetFolder_.top, rcSetFolder_.left + S(30),
                    rcSetFolder_.bottom};
    DrawGlyph(g, kGlyphFolder, fontIconSmall_, theme_.textSecondary, folderIcon);
    RECT folderText{rcSetFolder_.left + S(34), rcSetFolder_.top, rcSetFolder_.right - S(8),
                    rcSetFolder_.bottom};
    DrawLabel(g, folder_, fontSmall_, theme_.textPrimary, folderText, StringAlignmentNear,
              StringTrimmingEllipsisPath);

    auto switchRow = [&](const RECT& box, const wchar_t* text, bool on, UiId id, int slot,
                         bool enabled) {
        RECT label{x0, box.top - S(4), box.left - S(12), box.bottom + S(4)};
        DrawLabel(g, text, fontBody_, enabled ? theme_.textPrimary : theme_.textDisabled, label);
        DrawSwitch(g, box, on, enabled, slot);
        (void)id;
    };
    bool canEdit = !recording_ && !starting_ && !stopping_;
    switchRow(rcSetMin_, L().minimizeOnStart, minimizeOnStart_, UiId::MinimizeToggle,
              SegSwitchMinimize, canEdit);
    switchRow(rcSetTray_, L().closeToTray, closeToTray_, UiId::TrayToggle, SegSwitchTray, true);

    bool sceneHover = hover_.id == UiId::SceneEdit;
    DrawButton(g, rcSetScene_, L().sceneEdit, kGlyphLayers, theme_.controlBg, theme_.controlStroke,
               theme_.textPrimary, canEdit, sceneHover, pressed_ == UiId::SceneEdit);

    bool logHover = hover_.id == UiId::OpenLog;
    if (logHover) FillRound(g, rcSetLog_, S(kRadiusControl), theme_.hover);
    RECT logIcon{rcSetLog_.left + S(2), rcSetLog_.top, rcSetLog_.left + S(20), rcSetLog_.bottom};
    DrawGlyph(g, kGlyphInfo, fontIconSmall_, theme_.accent, logIcon);
    RECT logText{logIcon.right + S(6), rcSetLog_.top, rcSetLog_.right, rcSetLog_.bottom};
    DrawLabel(g, L().openLog, fontSmall_, theme_.textSecondary, logText, StringAlignmentNear);

    DrawLabel(g, FormatString(L().versionFmt, kVersion), fontTiny_, theme_.textTertiary,
              rcSetVersion_, StringAlignmentFar);

    if (focused_ == UiId::SettingsClose) DrawFocusRing(g, rcSetClose_, S(kRadiusControl));
    if (focused_ == UiId::Folder) DrawFocusRing(g, rcSetFolder_, S(kRadiusControl));
    if (focused_ == UiId::SceneEdit) DrawFocusRing(g, rcSetScene_, S(kRadiusControl));
    if (focused_ == UiId::OpenLog) DrawFocusRing(g, rcSetLog_, S(kRadiusControl));

    g.Restore(state);
}

void App::PaintSourceMenu(Graphics& g) {
    float t = std::clamp(menuAnim_.value, 0.0f, 1.0f);
    float eased = EaseOutCubic(t);
    int dy = (int)std::lround((1.0f - eased) * (float)S(10));

    GraphicsState state = g.Save();
    g.TranslateTransform(0.0f, (REAL)dy);

    RECT menu = rcMenu_;
    RECT shadow = menu;
    OffsetRect(&shadow, 0, S(4));
    FillRound(g, shadow, S(kRadiusCard), WithAlpha(Rgb(0, 0, 0), (BYTE)std::lround(40.0f * eased)));
    FillRound(g, menu, S(kRadiusCard), theme_.cardBg);
    StrokeRound(g, menu, S(kRadiusCard), theme_.cardStroke, S(1));

    DrawSectionLabel(g, rcMenuHeader_, L().sourcesTitle);
    DrawIconButton(g, rcMenuRefresh_, kGlyphRefresh, !recording_, hover_.id == UiId::MenuRefresh,
                   false);

    GraphicsState clipState = g.Save();
    g.SetClip(ToRectF(rcMenuList_));
    int rowH = S(kRowHeight);
    int count = (int)menuRows_.size();
    if (count == 0) {
        RECT empty = rcMenuList_;
        DrawLabel(g, L().noWindows, fontSmall_, theme_.textTertiary, empty, StringAlignmentCenter);
    }
    int visible = MenuVisibleRows();
    for (int i = 0; i < count; ++i) {
        if (i < menuScroll_ || i >= menuScroll_ + visible) continue;
        RECT row{rcMenuList_.left + S(4),
                 rcMenuList_.top + (i - menuScroll_) * rowH + S(2), rcMenuList_.right - S(4),
                 rcMenuList_.top + (i - menuScroll_ + 1) * rowH - S(2)};
        if (i > 0 && menuRows_[i].kind != menuRows_[i - 1].kind) {
            RECT line{row.left + S(8), row.top - S(2), row.right - S(8), row.top - S(1)};
            SolidBrush brush(theme_.divider);
            g.FillRectangle(&brush, ToRectF(line));
        }
        DrawMenuRow(g, i, row);
    }
    g.Restore(clipState);

    // A slim scrollbar appears only when the list does not fit.
    if (count > visible) {
        int trackTop = rcMenuList_.top + S(2);
        int trackBottom = rcMenuList_.bottom - S(2);
        int trackH = std::max(1, trackBottom - trackTop);
        int thumbH = std::max(S(24), trackH * visible / count);
        int maxScroll = count - visible;
        int thumbY = trackTop + (trackH - thumbH) * menuScroll_ / std::max(1, maxScroll);
        RECT track{rcMenu_.right - S(8), trackTop, rcMenu_.right - S(6), trackBottom};
        FillRound(g, track, S(1), WithAlpha(theme_.textTertiary, 40));
        RECT thumb{track.left, thumbY, track.right, thumbY + thumbH};
        FillRound(g, thumb, S(1), WithAlpha(theme_.textTertiary, 150));
    }

    g.Restore(state);
}

void App::PaintStreamDialog(Graphics& g) {
    float t = std::clamp(streamAnim_.value, 0.0f, 1.0f);
    float eased = EaseOutCubic(t);
    RECT client{};
    GetClientRect(hwnd_, &client);

    SolidBrush scrim(WithAlpha(theme_.scrim, (BYTE)std::lround((float)theme_.scrim.GetA() * eased)));
    g.FillRectangle(&scrim, ToRectF(client));

    int dy = (int)std::lround((1.0f - eased) * (float)S(8));
    GraphicsState state = g.Save();
    g.TranslateTransform(0.0f, (REAL)dy);

    RECT panel = rcStreamPanel_;
    RECT shadow = panel;
    OffsetRect(&shadow, 0, S(4));
    FillRound(g, shadow, S(kRadiusCard), WithAlpha(Rgb(0, 0, 0), (BYTE)std::lround(40.0f * eased)));
    FillRound(g, panel, S(kRadiusCard), theme_.cardBg);
    StrokeRound(g, panel, S(kRadiusCard), theme_.cardStroke, S(1));

    DrawLabel(g, L().streamDialogTitle, fontBrand_, theme_.textPrimary, rcStreamTitle_);
    DrawIconButton(g, rcStreamClose_, kGlyphClose, true, hover_.id == UiId::StreamClose, false);
    if (focused_ == UiId::StreamClose) DrawFocusRing(g, rcStreamClose_, S(kRadiusControl));

    DrawLabel(g, L().destination, fontTiny_, theme_.textTertiary, rcStreamTargetLabel_);
    {
        SegItem items[3] = {{L().destYoutube, UiId::StreamTargetYoutube},
                            {L().destTwitch, UiId::StreamTargetTwitch},
                            {L().destCustom, UiId::StreamTargetCustom}};
        DrawSegmented(g, rcStreamTarget_, items, 3, streamTargetEdit_, true, SegStreamTarget);
        if (focused_ == UiId::StreamTargetYoutube || focused_ == UiId::StreamTargetTwitch ||
            focused_ == UiId::StreamTargetCustom)
            DrawFocusRing(g, rcStreamTarget_, S(kRadiusControl));
    }

    auto drawField = [&](const RECT& rc, const std::wstring& text, const wchar_t* placeholder,
                         bool isKey) {
        bool focused = focused_ == (isKey ? UiId::StreamKey : UiId::StreamUrl);
        bool invalid = !streamError_.empty() && streamField_ == (isKey ? 1 : 0);
        FillRound(g, rc, S(kRadiusControl), theme_.segmentBg);
        StrokeRound(g, rc, S(kRadiusControl),
                    invalid ? theme_.danger : (focused ? theme_.accent : theme_.controlStroke),
                    focused || invalid ? S(2) : S(1));

        RECT inner = rc;
        inner.left += S(10);
        inner.right -= S(10);
        bool empty = text.empty();
        const std::wstring shown = empty ? std::wstring(placeholder) : text;
        float avail = (float)(inner.right - inner.left);
        float width = TextBounds(g, shown, fontSmall_).Width;
        bool overflow = width > avail;

        if (!empty && focused && streamSelectAll_) {
            float selW = std::min(width, avail);
            float selX = overflow ? (float)inner.right - selW : (float)inner.left;
            RectF sel(selX, (REAL)inner.top + S(5), selW, (REAL)(inner.bottom - inner.top) - S(10));
            SolidBrush brush(theme_.accentSubtle);
            g.FillRectangle(&brush, sel);
        }

        Color color = empty ? theme_.textTertiary : theme_.textPrimary;
        DrawLabel(g, shown, fontSmall_, color, inner,
                  overflow ? StringAlignmentFar : StringAlignmentNear, StringTrimmingEllipsisPath);

        if (focused && !streamSelectAll_) {
            Color caret = theme_.accent;
            int cx = empty ? inner.left
                           : (overflow ? inner.right - S(1)
                                       : inner.left + (int)std::lround(std::min(width, avail)));
            SolidBrush brush(caret);
            g.FillRectangle(&brush, RectF((REAL)cx, (REAL)inner.top + S(6), 1.0f,
                                          (REAL)(inner.bottom - inner.top) - S(12)));
        }
        if (focused) DrawFocusRing(g, rc, S(kRadiusControl));
    };

    DrawLabel(g, L().streamUrlLabel, fontTiny_, theme_.textTertiary, rcStreamUrlLabel_);
    drawField(rcStreamUrl_, streamUrlEdit_, L().streamUrlPlaceholder, false);

    DrawLabel(g, L().streamKeyLabel, fontTiny_, theme_.textTertiary, rcStreamKeyLabel_);
    {
        bool canClear = StreamHasKey(streamTargetEdit_) || !streamKeyEdit_.empty();
        bool hoverClear = hover_.id == UiId::StreamKeyClear && canClear;
        if (hoverClear) FillRound(g, rcStreamClear_, S(kRadiusControl), theme_.hover);
        DrawLabel(g, L().streamClearKey, fontTiny_, canClear ? theme_.accent : theme_.textDisabled,
                  rcStreamClear_, StringAlignmentFar);
        if (focused_ == UiId::StreamKeyClear)
            DrawFocusRing(g, rcStreamClear_, S(kRadiusControl));
    }
    drawField(rcStreamKey_, streamKeyEdit_, L().streamKeyPlaceholder, true);

    DrawLabel(g, L().streamKeySavedNote, fontTiny_, theme_.textTertiary, rcStreamNote_,
              StringAlignmentNear, StringTrimmingEllipsisPath);
    if (!streamError_.empty()) {
        DrawLabel(g, streamError_, fontSmall_, theme_.danger, rcStreamError_,
                  StringAlignmentNear, StringTrimmingEllipsisPath);
    }

    DrawButton(g, rcStreamCancel_, L().streamCancel, nullptr, theme_.controlBg,
               theme_.controlStroke, theme_.textPrimary, true, hover_.id == UiId::StreamCancel,
               pressed_ == UiId::StreamCancel);
    if (focused_ == UiId::StreamCancel)
        DrawFocusRing(g, rcStreamCancel_, S(kRadiusControl));
    DrawButton(g, rcStreamSave_, L().streamSave, nullptr, theme_.accent, Color(0, 0, 0, 0),
               theme_.onAccent, true, hover_.id == UiId::StreamSave,
               pressed_ == UiId::StreamSave);
    if (focused_ == UiId::StreamSave) DrawFocusRing(g, rcStreamSave_, S(kRadiusControl));

    g.Restore(state);
}

void App::DrawMenuRow(Graphics& g, int row, const RECT& rc) {
    if (row < 0 || row >= (int)menuRows_.size()) return;
    const SourceRow& item = menuRows_[row];
    bool selected = (item.kind == 0 && screenMode_ && item.index == selectedMonitor_) ||
                    (item.kind == 1 && !screenMode_ && !sceneMode_ &&
                     item.index >= 0 && item.index < (int)windows_.size() &&
                     windows_[item.index].hwnd == selectedWindow_) ||
                    (item.kind == 2 && sceneMode_);
    bool hovered = (hover_.id == UiId::MenuRow && hover_.row == row) ||
                   (menuFocus_ == row && GetFocus() == hwnd_);

    if (selected) {
        FillRound(g, rc, S(kRadiusControl), theme_.accentSubtle);
        RECT bar{rc.left + S(1), rc.top + S(8), rc.left + S(4), rc.bottom - S(8)};
        FillRound(g, bar, S(2), theme_.accent);
    } else if (hovered) {
        FillRound(g, rc, S(kRadiusControl), theme_.hover);
    }

    int cy = (rc.top + rc.bottom) / 2;
    int iconSize = S(26);
    RECT icon{rc.left + S(10), cy - iconSize / 2, rc.left + S(10) + iconSize,
              cy + iconSize / 2};
    if (item.kind == 1 && item.index >= 0 && item.index < (int)windows_.size() &&
        windows_[item.index].icon && windows_[item.index].icon->GetLastStatus() == Ok) {
        g.DrawImage(windows_[item.index].icon.get(), icon.left + S(2), icon.top + S(2),
                    iconSize - S(4), iconSize - S(4));
    } else {
        const wchar_t* glyph =
            item.kind == 0 ? kGlyphMonitor : (item.kind == 1 ? kGlyphWindow : kGlyphLayers);
        DrawGlyph(g, glyph, fontIcon_, theme_.textSecondary, icon);
    }

    int right = rc.right - S(10);
    if (item.kind == 2) {
        RECT edit{rc.right - S(34), cy - S(14), rc.right - S(8), cy + S(14)};
        bool editHover = hover_.id == UiId::MenuSceneEdit && hover_.row == row;
        if (editHover) FillRound(g, edit, S(kRadiusControl), theme_.hover);
        DrawGlyph(g, kGlyphSettings, fontIconSmall_, theme_.textSecondary, edit);
        right = edit.left - S(6);
    }

    int titleLeft = icon.right + S(10);
    if (!item.sub.empty()) {
        float metaW = TextBounds(g, item.sub, fontTiny_).Width + S(2);
        RECT meta{right - (int)std::lround(metaW), rc.top, right, rc.bottom};
        DrawLabel(g, item.sub, fontTiny_, theme_.textTertiary, meta, StringAlignmentFar);
        right = meta.left - S(8);
    }

    RECT title{titleLeft, rc.top, right, rc.bottom};
    DrawLabel(g, item.title, fontCaption_, theme_.textPrimary, title);
}

void App::PaintScene(Graphics& g) {
    // Toolbar ------------------------------------------------------------
    RECT toolbar{rcBack_};
    UnionRect(&toolbar, &toolbar, &rcSceneClear_);
    if (ClipHits(toolbar)) {
        DrawIconButton(g, rcBack_, kGlyphBack, true, hover_.id == UiId::Back, false);
        DrawLabel(g, L().sceneEdit, fontBrand_, theme_.textPrimary, rcSceneTitle_);
        DrawButton(g, rcSceneBgBtn_, L().sceneChooseBg, kGlyphMonitor, theme_.controlBg,
                   theme_.controlStroke, theme_.textPrimary, !recording_ && !stopping_,
                   hover_.id == UiId::SceneBg, pressed_ == UiId::SceneBg);
        DrawButton(g, rcSceneAdd_, L().sceneAdd, kGlyphAdd, theme_.controlBg, theme_.controlStroke,
                   theme_.textPrimary, !recording_ && !stopping_, hover_.id == UiId::SceneAdd,
                   pressed_ == UiId::SceneAdd);
        DrawIconButton(g, rcSceneClear_, kGlyphDelete, !recording_ && !scene_.layers.empty(),
                       hover_.id == UiId::SceneClear, false);
        if (focused_ == UiId::Back) DrawFocusRing(g, rcBack_, S(kRadiusControl));
        if (focused_ == UiId::SceneBg) DrawFocusRing(g, rcSceneBgBtn_, S(kRadiusControl));
        if (focused_ == UiId::SceneAdd) DrawFocusRing(g, rcSceneAdd_, S(kRadiusControl));
        if (focused_ == UiId::SceneClear) DrawFocusRing(g, rcSceneClear_, S(kRadiusControl));
    }

    // Canvas -------------------------------------------------------------
    if (!ClipHits(rcSceneCanvasCard_)) {
        PaintSceneInspector(g);
        return;
    }

    FillRound(g, rcSceneCanvasCard_, S(kRadiusCard), Rgb(23, 23, 23));
    StrokeRound(g, rcSceneCanvasCard_, S(kRadiusCard), theme_.cardStroke, S(1));

    GraphicsState clip = g.Save();
    g.SetClip(ToRectF(sceneView_));
    SolidBrush canvasBg(Rgb(12, 12, 12));
    g.FillRectangle(&canvasBg, ToRectF(sceneView_));

    bool painted = false;
    {
        std::lock_guard<std::mutex> lock(previewFrameMutex_);
        if (previewBitmap_ && previewBitmap_->GetLastStatus() == Ok) {
            g.DrawImage(previewBitmap_.get(), ToRectF(sceneView_));
            painted = true;
        }
    }
    if (!painted && demoMode_) {
        // Documentation screenshots never capture a real desktop: paint a calm
        // synthetic backdrop so the scene layout still reads.
        LinearGradientBrush backdrop(Point(sceneView_.left, sceneView_.top),
                                     Point(sceneView_.right, sceneView_.bottom),
                                     Rgb(38, 30, 66), Rgb(16, 18, 30));
        g.FillRectangle(&backdrop, ToRectF(sceneView_));
        Color tints[3] = {Rgb(124, 58, 237), Rgb(43, 124, 211), Rgb(232, 166, 0)};
        for (int i = 0; i < (int)scene_.layers.size(); ++i) {
            RECT lr = LayerRectOnCanvas(scene_.layers[i]);
            FillRound(g, lr, S(4), WithAlpha(tints[i % 3], 120));
            RECT titleRc{lr.left + S(8), lr.top + S(6), lr.right - S(8), lr.top + S(28)};
            DrawLabel(g, scene_.layers[i].title, fontSmallStrong_, Rgb(255, 255, 255), titleRc,
                      StringAlignmentNear, StringTrimmingEllipsisPath);
        }
    }
    if (!painted && !demoMode_) {
        RECT emptyRc = sceneView_;
        if (!scene_.HasBackground()) {
            DrawLabel(g, L().sceneNoBg, fontBody_, Rgb(150, 150, 150), emptyRc,
                      StringAlignmentCenter);
        } else {
            DrawLabel(g, L().livePreview, fontSmall_, Rgb(140, 140, 140), emptyRc,
                      StringAlignmentCenter);
        }
    }

    // Layer outlines and resize handles.
    for (int i = 0; i < (int)scene_.layers.size(); ++i) {
        if (demoMode_) break;
        RECT lr = LayerRectOnCanvas(scene_.layers[i]);
        bool sel = i == SelectedLayerIndex();
        Color stroke = sel ? theme_.accent : Color(110, 255, 255, 255);
        StrokeRound(g, lr, S(2), stroke, sel ? S(2) : S(1));
        if (sel) {
            for (int corner = 0; corner < 4; ++corner) {
                RECT handle = LayerHandle(i, corner);
                FillRound(g, handle, S(1), Rgb(255, 255, 255));
                StrokeRound(g, handle, S(1), theme_.accent, S(1));
            }
            std::wstring title = scene_.layers[i].title;
            if (title.empty()) title = scene_.layers[i].process;
            if (!title.empty()) {
                float tw = TextBounds(g, title, fontSmall_).Width + S(16);
                int w = std::min((int)std::lround(tw), (int)(sceneView_.right - sceneView_.left));
                RECT chip{lr.left, std::max(sceneView_.top + S(4), lr.top - S(26)),
                          lr.left + w, std::max(sceneView_.top + S(4), lr.top - S(26)) + S(22)};
                if (chip.right > sceneView_.right) OffsetRect(&chip, sceneView_.right - chip.right, 0);
                FillRound(g, chip, S(4), theme_.accent);
                RECT label = chip;
                InflateRect(&label, -S(8), 0);
                DrawLabel(g, title, fontSmall_, theme_.onAccent, label, StringAlignmentNear,
                          StringTrimmingEllipsisPath);
            }
        }
    }
    g.Restore(clip);

    if (ClipHits(rcSceneHint_)) {
        if (scene_.layers.empty() && scene_.HasBackground()) {
            RECT hint = rcSceneHint_;
            DrawLabel(g, L().sceneEmpty, fontSmall_, Rgb(150, 150, 150), hint,
                      StringAlignmentCenter);
        } else {
            DrawLabel(g, L().sceneHint, fontTiny_, Rgb(140, 140, 140), rcSceneHint_,
                      StringAlignmentCenter);
        }
    }

    PaintSceneInspector(g);
}

void App::PaintSceneInspector(Graphics& g) {
    if (!ClipHits(rcInspector_)) return;

    // Inspector ----------------------------------------------------------
    FillRound(g, rcInspector_, S(kRadiusCard), theme_.cardBg);
    StrokeRound(g, rcInspector_, S(kRadiusCard), theme_.cardStroke, S(1));

    std::wstring layersLabel = FormatString(L().layersTitle);
    if (!scene_.layers.empty())
        layersLabel = FormatString(L().sceneLayersFmt, (int)scene_.layers.size());
    DrawLabel(g, layersLabel, fontCaption_, theme_.textPrimary, rcLayerLabel_);

    int visible = std::max(1, (int)(rcLayerList_.bottom - rcLayerList_.top) / S(44));
    for (int i = 0; i < (int)scene_.layers.size(); ++i) {
        if (i < layerScroll_ || i >= layerScroll_ + visible) continue;
        RECT row{rcLayerList_.left, rcLayerList_.top + (i - layerScroll_) * S(44),
                 rcLayerList_.right, rcLayerList_.top + (i - layerScroll_ + 1) * S(44) - S(2)};
        bool sel = i == SelectedLayerIndex();
        bool hovered = hover_.id == UiId::SceneLayer && hover_.row == i;
        if (sel) {
            FillRound(g, row, S(kRadiusControl), theme_.accentSubtle);
            RECT bar{row.left + S(1), row.top + S(8), row.left + S(4), row.bottom - S(8)};
            FillRound(g, bar, S(2), theme_.accent);
        } else if (hovered) {
            FillRound(g, row, S(kRadiusControl), theme_.hover);
        }
        const SceneLayer& layer = scene_.layers[i];
        std::wstring title = layer.title.empty() ? layer.process : layer.title;
        if (title.empty()) title = FormatString(L().sceneLayersFmt, i + 1);
        RECT titleRc{row.left + S(12), row.top + S(4), row.right - S(64), row.bottom - S(4)};
        DrawLabel(g, title, fontSmallStrong_,
                  sel ? theme_.textPrimary : theme_.textSecondary, titleRc, StringAlignmentNear,
                  StringTrimmingEllipsisPath);
        RECT pct{row.right - S(56), row.top, row.right - S(24), row.bottom};
        DrawLabel(g, FormatString(L"%d%%", (int)std::lround(layer.opacity * 100.0f)), fontTiny_,
                  theme_.textTertiary, pct, StringAlignmentFar);
        if (!layer.audio) {
            RECT mute{row.right - S(22), row.top, row.right - S(6), row.bottom};
            DrawGlyph(g, kGlyphMute, fontIconSmall_, theme_.textTertiary, mute);
        }
    }

    if (SelectedLayerIndex() >= 0) {
        const SceneLayer& layer = scene_.layers[SelectedLayerIndex()];
        RECT opacityLabel = rcSceneOpacityLabel_;
        DrawLabel(g, L().sceneOpacity, fontSmall_, theme_.textSecondary, opacityLabel);
        RECT pctRc = opacityLabel;
        DrawLabel(g, FormatString(L"%d%%", (int)std::lround(layer.opacity * 100.0f)),
                  fontSmall_, theme_.textTertiary, pctRc, StringAlignmentFar);
        DrawSlider(g, rcSceneOpacity_, layer.opacity, !recording_ && !stopping_);

        DrawLabel(g, L().sceneKey, fontSmall_, theme_.textSecondary, rcSceneKeyLabel_);
        int keyColors[4] = {0, 1, 2, 3};
        Color swatch[4] = {Rgb(128, 128, 128), Rgb(55, 190, 110), Rgb(214, 86, 208),
                           Rgb(64, 132, 240)};
        int gap = S(6);
        int sw = (rcSceneKey_.right - rcSceneKey_.left - gap * 3) / 4;
        for (int i = 0; i < 4; ++i) {
            RECT box{rcSceneKey_.left + i * (sw + gap), rcSceneKey_.top,
                     rcSceneKey_.left + i * (sw + gap) + sw, rcSceneKey_.bottom};
            bool sel = layer.key == keyColors[i];
            FillRound(g, box, S(kRadiusControl), swatch[i]);
            if (sel) StrokeRound(g, box, S(kRadiusControl), theme_.textPrimary, S(2));
            else StrokeRound(g, box, S(kRadiusControl), WithAlpha(Rgb(0, 0, 0), 40), S(1));
        }

        RECT audioLabel{rcInspector_.left + S(14), rcSceneAudio_.top - S(4),
                        rcSceneAudio_.left - S(10), rcSceneAudio_.bottom + S(4)};
        DrawLabel(g, L().sceneAudio, fontSmall_, theme_.textPrimary, audioLabel);
        DrawSwitch(g, rcSceneAudio_, layer.audio, !recording_ && !stopping_, SegSceneKey);

        DrawIconButton(g, rcLayerUp_, kGlyphUp, !recording_ && SelectedLayerIndex() > 0,
                       hover_.id == UiId::SceneUp, false);
        DrawIconButton(g, rcLayerDown_, kGlyphDown,
                       !recording_ && SelectedLayerIndex() + 1 < (int)scene_.layers.size(),
                       hover_.id == UiId::SceneDown, false);
        DrawIconButton(g, rcSceneRemove_, kGlyphDelete, !recording_,
                       hover_.id == UiId::SceneRemove, false);
    } else {
        RECT empty = rcSceneEmpty_;
        if (empty.right <= empty.left || empty.bottom <= empty.top) {
            empty = RECT{rcInspector_.left + S(16), rcLayerList_.bottom + S(16),
                         rcInspector_.right - S(16), rcInspector_.bottom - S(16)};
        }
        DrawLabel(g, L().noLayerSelected, fontSmall_, theme_.textTertiary, empty,
                  StringAlignmentNear, StringTrimmingEllipsisCharacter, true);
    }

    if (ClipHits(rcLayerActions_)) {
        bool canEdit = !recording_ && !starting_ && !stopping_;
        bool hasSelection = SelectedLayerIndex() >= 0;
        struct ActionButton {
            RECT rc;
            const wchar_t* glyph;
            bool enabled;
            UiId id;
        } actions[6] = {
            {rcLayerUndo_, kGlyphUndo, canEdit && !undoStack_.empty(), UiId::SceneUndo},
            {rcLayerRedo_, kGlyphRedo, canEdit && !redoStack_.empty(), UiId::SceneRedo},
            {rcLayerCopy_, kGlyphCopy, canEdit && hasSelection, UiId::SceneCopy},
            {rcLayerCut_, kGlyphCut, canEdit && hasSelection, UiId::SceneCut},
            {rcLayerPaste_, kGlyphPaste, canEdit && !layerClipboard_.empty(), UiId::ScenePaste},
            {rcLayerDuplicate_, kGlyphAdd, canEdit && hasSelection, UiId::SceneDuplicate},
        };
        for (const ActionButton& action : actions) {
            if (action.rc.right <= action.rc.left) continue;
            if (action.enabled) {
                FillRound(g, action.rc, S(kRadiusControl), theme_.controlBg);
                StrokeRound(g, action.rc, S(kRadiusControl), theme_.controlStroke, S(1));
            }
            DrawIconButton(g, action.rc, action.glyph, action.enabled,
                           hover_.id == action.id && action.enabled, false);
            if (focused_ == action.id) DrawFocusRing(g, action.rc, S(kRadiusControl));
        }
    }

    if (focused_ == UiId::SceneLayer && SelectedLayerIndex() >= 0) {
        int i = SelectedLayerIndex();
        if (i >= layerScroll_) {
            RECT row{rcLayerList_.left, rcLayerList_.top + (i - layerScroll_) * S(44),
                     rcLayerList_.right, rcLayerList_.top + (i - layerScroll_ + 1) * S(44) - S(2)};
            DrawFocusRing(g, row, S(kRadiusControl));
        }
    }
    if (focused_ == UiId::SceneOpacity) DrawFocusRing(g, rcSceneOpacity_, S(kRadiusControl));
    if (focused_ == UiId::SceneAudio) DrawFocusRing(g, rcSceneAudio_, S(kRadiusControl));
    if (focused_ == UiId::SceneUp) DrawFocusRing(g, rcLayerUp_, S(kRadiusControl));
    if (focused_ == UiId::SceneDown) DrawFocusRing(g, rcLayerDown_, S(kRadiusControl));
    if (focused_ == UiId::SceneRemove) DrawFocusRing(g, rcSceneRemove_, S(kRadiusControl));
}

void App::UpdateHover(Hit hit) {
    if (hit.id == hover_.id && hit.row == hover_.row) return;
    UiId previous = hover_.id;
    hover_ = hit;
    StartAnimations();
    InvalidateHoverChange(previous, hit.id);
}

void App::InvalidateOf(UiId id) {
    RECT rc = RectOf(id);
    if (rc.right <= rc.left || rc.bottom <= rc.top) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    InflateRect(&rc, S(2), S(2));
    InvalidateRect(hwnd_, &rc, FALSE);
}

void App::InvalidateHoverChange(UiId previous, UiId next) {
    RECT a = previous == UiId::None ? RECT{} : RectOf(previous);
    RECT b = next == UiId::None ? RECT{} : RectOf(next);
    bool hasA = a.right > a.left && a.bottom > a.top;
    bool hasB = b.right > b.left && b.bottom > b.top;
    if (!hasA && !hasB) {
        // Rows and canvases have no fixed rectangle; a full repaint is correct
        // and still cheap because it only happens when the pointer changes cell.
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
    RECT rc = hasA ? a : b;
    if (hasA && hasB) UnionRect(&rc, &a, &b);
    InflateRect(&rc, S(3), S(3));
    InvalidateRect(hwnd_, &rc, FALSE);
}

int App::MenuVisibleRows() const {
    int h = rcMenuList_.bottom - rcMenuList_.top;
    return std::max(1, h / S(kRowHeight));
}

void App::StartAnimations() {
    if (!hwnd_) return;
    if (!lastAnimMs_) lastAnimMs_ = GetTickCount64();
    if (!animTimerRunning_) {
        // 60 Hz is enough for the springs; the default 15.6 ms timer resolution
        // is fine and avoids raising the system-wide timer resolution (which
        // hurts battery life and every other process).
        SetTimer(hwnd_, kTimerAnim, 16, nullptr);
        animTimerRunning_ = true;
    }
}

void App::StopAnimations() {
    if (!animTimerRunning_) return;
    KillTimer(hwnd_, kTimerAnim);
    animTimerRunning_ = false;
    lastAnimMs_ = 0;
}

bool App::AnimationsActive() const {
    if (themeT_ < 1.0f || pageT_ < 1.0f) return true;
    if (recording_ || starting_ || stopping_) return true;
    if (settingsAnim_.Active() || menuAnim_.Active() || streamAnim_.Active() ||
        layerScrollAnim_.Active())
        return true;
    for (int i = 0; i < SegCount; ++i) {
        if (segInit_[i] && (std::fabs(segAnim_[i] - segTarget_[i]) > 0.001f ||
                            std::fabs(segVel_[i]) > 0.01f))
            return true;
    }
    for (const auto& entry : hoverAnim_) {
        if (entry.second.Active()) return true;
    }
    if (hud_ && IsWindowVisible(hud_) &&
        (hudPauseAnim_.Active() || hudStopAnim_.Active() ||
         std::fabs(hudAppear_ - (recording_ ? 1.0f : 0.0f)) > 0.01f))
        return true;
    return false;
}

void App::TickAnimations() {
    UINT64 now = GetTickCount64();
    float dt = lastAnimMs_ ? (float)(now - lastAnimMs_) / 1000.0f : 0.016f;
    lastAnimMs_ = now;
    dt = std::clamp(dt, 0.001f, 0.05f);
    animDt_ = dt;

    if (themeT_ < 1.0f) {
        themeT_ = std::min(1.0f, themeT_ + dt / 0.24f);
        theme_ = LerpTheme(themeFrom_, themeTo_, EaseInOutCubic(themeT_));
        if (themeT_ >= 1.0f) ApplyDwmAttributes();
    }

    if (pageT_ < 1.0f) pageT_ = std::min(1.0f, pageT_ + dt / 0.22f);

    int target = (int)hover_.id;
    if (target != (int)UiId::None && hoverAnim_.find(target) == hoverAnim_.end())
        hoverAnim_[target].Reset(0.0f);
    for (auto& entry : hoverAnim_) {
        entry.second.target = (entry.first == target) ? 1.0f : 0.0f;
        entry.second.Step(dt, 430.0f, 34.0f);
    }
    for (auto it = hoverAnim_.begin(); it != hoverAnim_.end();) {
        if (it->first != target && !it->second.Active() && it->second.value < 0.004f)
            it = hoverAnim_.erase(it);
        else
            ++it;
    }

    for (int i = 0; i < SegCount; ++i) {
        if (!segInit_[i]) continue;
        float force = (segTarget_[i] - segAnim_[i]) * 560.0f - segVel_[i] * 40.0f;
        segVel_[i] += force * dt;
        segAnim_[i] += segVel_[i] * dt;
        if (std::fabs(segTarget_[i] - segAnim_[i]) < 0.0008f &&
            std::fabs(segVel_[i]) < 0.008f) {
            segAnim_[i] = segTarget_[i];
            segVel_[i] = 0.0f;
        }
    }

    settingsAnim_.target = settingsOpen_ ? 1.0f : 0.0f;
    settingsAnim_.Step(dt, 520.0f, 40.0f);
    menuAnim_.target = sourceMenuOpen_ ? 1.0f : 0.0f;
    menuAnim_.Step(dt, 520.0f, 40.0f);
    streamAnim_.target = streamDialogOpen_ ? 1.0f : 0.0f;
    streamAnim_.Step(dt, 520.0f, 40.0f);
    layerScrollAnim_.target = (float)layerScroll_;
    layerScrollAnim_.Step(dt, 360.0f, 34.0f);

    pulseT_ += dt;
    if (pulseT_ > 1000.0f) pulseT_ -= 1000.0f;

    if (hud_ && IsWindowVisible(hud_)) {
        hudPauseAnim_.target = hudHoverPause_ ? 1.0f : 0.0f;
        hudStopAnim_.target = hudHoverStop_ ? 1.0f : 0.0f;
        hudPauseAnim_.Step(dt, 520.0f, 36.0f);
        hudStopAnim_.Step(dt, 520.0f, 36.0f);
        float goal = recording_ ? 1.0f : 0.0f;
        hudAppear_ += (goal - hudAppear_) * std::min(1.0f, dt * 12.0f);
        if (now - lastHudAnimMs_ >= 33) {
            lastHudAnimMs_ = now;
            UpdateHud();
        }
    } else {
        hudAppear_ = 0.0f;
    }

    if (!AnimationsActive()) {
        StopAnimations();
        // The frame on screen was painted while the springs were still a hair
        // away from their targets: the settings panel is drawn a few pixels
        // out and the scrim has already faded, so the window keeps a "stuck"
        // panel (and the click that should close it seems to do nothing).
        // Paint the settled state once before parking the timer.
        if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    TickInvalidateRegion();
}

void App::TickInvalidateRegion() {
    if (!hwnd_ || !IsWindowVisible(hwnd_) || IsIconic(hwnd_)) {
        if (hwnd_ && recording_ && IsWindowVisible(hwnd_) && !IsIconic(hwnd_))
            InvalidateRect(hwnd_, &rcTimer_, FALSE);
        return;
    }

    // Page/theme/overlay transitions touch the whole surface; everything else
    // only repaints the control that is moving.
    if (themeT_ < 1.0f || pageT_ < 1.0f || settingsAnim_.Active() || menuAnim_.Active() ||
        streamAnim_.Active()) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    for (int i = 0; i < SegCount; ++i) {
        if (!segInit_[i]) continue;
        if (std::fabs(segAnim_[i] - segTarget_[i]) > 0.001f || std::fabs(segVel_[i]) > 0.01f) {
            const RECT& rc = segRect_[i];
            if (rc.right > rc.left) InvalidateRect(hwnd_, &rc, FALSE);
        }
    }

    bool full = false;
    for (const auto& entry : hoverAnim_) {
        if (!entry.second.Active() && entry.second.value < 0.004f) continue;
        RECT rc = RectOf((UiId)entry.first);
        if (rc.right <= rc.left) {
            full = true;
            break;
        }
        InflateRect(&rc, S(2), S(2));
        InvalidateRect(hwnd_, &rc, FALSE);
    }
    if (full) {
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }

    if (layerScrollAnim_.Active()) InvalidateRect(hwnd_, &rcLayerList_, FALSE);
    if (recording_) InvalidateRect(hwnd_, &rcTimer_, FALSE);
}

float App::HoverT(UiId id) const {
    auto it = hoverAnim_.find((int)id);
    return it == hoverAnim_.end() ? 0.0f : it->second.value;
}

float App::SegPos(int slot, float target) {
    if (slot < 0 || slot >= SegCount) return target;
    if (!segInit_[slot]) {
        segInit_[slot] = true;
        segAnim_[slot] = target;
        segTarget_[slot] = target;
        segVel_[slot] = 0.0f;
        return target;
    }
    segTarget_[slot] = target;
    return segAnim_[slot];
}

int App::SegmentIndex(const RECT& rc, int count, POINT pt) const {
    if (count <= 0) return 0;
    int width = rc.right - rc.left;
    if (width <= 0) return 0;
    int index = (pt.x - rc.left) * count / width;
    return std::clamp(index, 0, count - 1);
}

Hit App::HitTest(POINT pt) const {
    if (streamDialogOpen_ || streamAnim_.value > 0.001f) {
        if (!streamDialogOpen_) return {UiId::StreamScrim, -1};
        POINT hitPt = pt;
        float eased = EaseOutCubic(std::clamp(streamAnim_.value, 0.0f, 1.0f));
        hitPt.y -= (int)std::lround((1.0f - eased) * (float)S(8));
        if (!PtInRect(&rcStreamPanel_, hitPt)) return {UiId::StreamScrim, -1};
        if (PtInRect(&rcStreamClose_, hitPt)) return {UiId::StreamClose, -1};
        if (PtInRect(&rcStreamTarget_, hitPt)) {
            int i = SegmentIndex(rcStreamTarget_, 3, hitPt);
            return {i == 0   ? UiId::StreamTargetYoutube
                    : i == 1 ? UiId::StreamTargetTwitch
                             : UiId::StreamTargetCustom,
                    -1};
        }
        if (PtInRect(&rcStreamClear_, hitPt)) return {UiId::StreamKeyClear, -1};
        if (PtInRect(&rcStreamUrl_, hitPt)) return {UiId::StreamUrl, -1};
        if (PtInRect(&rcStreamKey_, hitPt)) return {UiId::StreamKey, -1};
        if (PtInRect(&rcStreamSave_, hitPt)) return {UiId::StreamSave, -1};
        if (PtInRect(&rcStreamCancel_, hitPt)) return {UiId::StreamCancel, -1};
        return {UiId::StreamDialog, -1};
    }

    if (settingsOpen_ || settingsAnim_.value > 0.001f) {
        // The panel is painted slid by a few pixels while it animates; hit-test
        // in the same space so the close button responds immediately.
        POINT hitPt = pt;
        float eased = EaseOutCubic(std::clamp(settingsAnim_.value, 0.0f, 1.0f));
        hitPt.x -= (int)std::lround((1.0f - eased) * (float)S(28));
        if (!PtInRect(&rcSetPanel_, hitPt)) return {UiId::SettingsScrim, -1};
        if (PtInRect(&rcSetClose_, hitPt)) return {UiId::SettingsClose, -1};
        if (PtInRect(&rcSetTheme_, hitPt)) {
            int i = SegmentIndex(rcSetTheme_, 3, hitPt);
            return {i == 0 ? UiId::ThemeSystem : (i == 1 ? UiId::ThemeLight : UiId::ThemeDark), -1};
        }
        if (PtInRect(&rcSetLang_, hitPt))
            return {SegmentIndex(rcSetLang_, 2, hitPt) == 0 ? UiId::LangVi : UiId::LangEn, -1};
        if (PtInRect(&rcSetFps_, hitPt))
            return {SegmentIndex(rcSetFps_, 2, hitPt) == 0 ? UiId::Fps30 : UiId::Fps60, -1};
        if (PtInRect(&rcSetQuality_, hitPt))
            return {SegmentIndex(rcSetQuality_, 2, hitPt) == 0 ? UiId::QualityStandard
                                                              : UiId::QualityHigh, -1};
        if (PtInRect(&rcSetFolder_, hitPt)) return {UiId::Folder, -1};
        if (PtInRect(&rcSetMin_, hitPt)) return {UiId::MinimizeToggle, -1};
        if (PtInRect(&rcSetTray_, hitPt)) return {UiId::TrayToggle, -1};
        if (PtInRect(&rcSetScene_, hitPt)) return {UiId::SceneEdit, -1};
        if (PtInRect(&rcSetLog_, hitPt)) return {UiId::OpenLog, -1};
        return {UiId::SettingsPanel, -1};
    }

    if (sourceMenuOpen_ || menuAnim_.value > 0.001f) {
        POINT hitPt = pt;
        float eased = EaseOutCubic(std::clamp(menuAnim_.value, 0.0f, 1.0f));
        hitPt.y -= (int)std::lround((1.0f - eased) * (float)S(10));
        if (PtInRect(&rcMenuRefresh_, hitPt)) return {UiId::MenuRefresh, -1};
        if (PtInRect(&rcMenuList_, hitPt)) {
            int row = menuScroll_ + (hitPt.y - rcMenuList_.top) / S(kRowHeight);
            if (row >= 0 && row < (int)menuRows_.size()) {
                if (menuRows_[row].kind == 2 && hitPt.x >= rcMenu_.right - S(44))
                    return {UiId::MenuSceneEdit, row};
                return {UiId::MenuRow, row};
            }
        }
        if (PtInRect(&rcSource_, hitPt)) return {UiId::SourceCard, -1};
        return {UiId::MenuScrim, -1};
    }

    if (view_ == View::Scene) {
        if (PtInRect(&rcBack_, pt)) return {UiId::Back, -1};
        if (PtInRect(&rcSceneBgBtn_, pt)) return {UiId::SceneBg, -1};
        if (PtInRect(&rcSceneAdd_, pt)) return {UiId::SceneAdd, -1};
        if (PtInRect(&rcSceneClear_, pt)) return {UiId::SceneClear, -1};
        if (PtInRect(&rcLayerList_, pt)) {
            int row = layerScroll_ + (pt.y - rcLayerList_.top) / S(44);
            if (row >= 0 && row < (int)scene_.layers.size()) return {UiId::SceneLayer, row};
        }
        if (PtInRect(&rcLayerUndo_, pt)) return {UiId::SceneUndo, -1};
        if (PtInRect(&rcLayerRedo_, pt)) return {UiId::SceneRedo, -1};
        if (PtInRect(&rcLayerCopy_, pt)) return {UiId::SceneCopy, -1};
        if (PtInRect(&rcLayerCut_, pt)) return {UiId::SceneCut, -1};
        if (PtInRect(&rcLayerPaste_, pt)) return {UiId::ScenePaste, -1};
        if (PtInRect(&rcLayerDuplicate_, pt)) return {UiId::SceneDuplicate, -1};
        if (SelectedLayerIndex() >= 0) {
            if (PtInRect(&rcSceneOpacity_, pt)) return {UiId::SceneOpacity, -1};
            if (PtInRect(&rcSceneKey_, pt)) return {UiId::SceneKey, -1};
            if (PtInRect(&rcSceneAudio_, pt)) return {UiId::SceneAudio, -1};
            if (PtInRect(&rcLayerUp_, pt)) return {UiId::SceneUp, -1};
            if (PtInRect(&rcLayerDown_, pt)) return {UiId::SceneDown, -1};
            if (PtInRect(&rcSceneRemove_, pt)) return {UiId::SceneRemove, -1};
        }
        if (PtInRect(&sceneView_, pt)) {
            for (int i = (int)scene_.layers.size() - 1; i >= 0; --i) {
                RECT layerRect = LayerRectOnCanvas(scene_.layers[i]);
                bool onHandle = false;
                for (int corner = 0; corner < 4; ++corner) {
                    RECT handle = LayerHandle(i, corner);
                    if (PtInRect(&handle, pt)) onHandle = true;
                }
                if (onHandle || PtInRect(&layerRect, pt)) return {UiId::SceneCanvas, i};
            }
            return {UiId::SceneCanvas, -1};
        }
        return {};
    }

    if (PtInRect(&rcGear_, pt)) return {UiId::SettingsButton, -1};
    if (PtInRect(&rcSceneEditBtn_, pt)) return {UiId::SceneEdit, -1};
    if (PtInRect(&rcSource_, pt)) return {UiId::SourceCard, -1};
    if (PtInRect(&rcSceneCard_, pt)) return {UiId::SceneEdit, -1};
    if (PtInRect(&rcDest_, pt)) return {UiId::Destination, -1};
    if (PtInRect(&rcMic_, pt)) return {UiId::MicToggle, -1};
    int audioCount = AudioOptionCount();
    for (int i = 0; i < audioCount; ++i) {
        if (PtInRect(&rcAudio_[i], pt)) return {AudioUiId(AudioOptionMode(i)), -1};
    }
    if (PtInRect(&rcLive_, pt) && !starting_ && !stopping_) return {UiId::Live, -1};
    if (PtInRect(&rcRecord_, pt) && !starting_ && !stopping_) return {UiId::Record, -1};
    if (PtInRect(&rcPause_, pt)) return {UiId::Pause, -1};
    if (PtInRect(&rcStop_, pt)) return {UiId::Stop, -1};
    if (!lastFile_.empty() && PtInRect(&rcFooterLink_, pt)) return {UiId::LastFile, -1};
    return {};
}

RECT App::RectOf(UiId id) const {
    switch (id) {
    case UiId::SettingsButton:
        return rcGear_;
    case UiId::SourceCard:
        return rcSource_;
    case UiId::Destination:
        return rcDest_;
    case UiId::MicToggle:
        return rcMic_;
    case UiId::Live:
        return rcLive_;
    case UiId::SceneUndo:
        return rcLayerUndo_;
    case UiId::SceneRedo:
        return rcLayerRedo_;
    case UiId::SceneCopy:
        return rcLayerCopy_;
    case UiId::SceneCut:
        return rcLayerCut_;
    case UiId::ScenePaste:
        return rcLayerPaste_;
    case UiId::SceneDuplicate:
        return rcLayerDuplicate_;
    case UiId::StreamDialog:
        return rcStreamPanel_;
    case UiId::StreamClose:
        return rcStreamClose_;
    case UiId::StreamTargetYoutube:
    case UiId::StreamTargetTwitch:
    case UiId::StreamTargetCustom:
        return rcStreamTarget_;
    case UiId::StreamUrl:
        return rcStreamUrl_;
    case UiId::StreamKey:
        return rcStreamKey_;
    case UiId::StreamKeyClear:
        return rcStreamClear_;
    case UiId::StreamSave:
        return rcStreamSave_;
    case UiId::StreamCancel:
        return rcStreamCancel_;
    case UiId::AudioApp:
    case UiId::AudioSystem:
    case UiId::AudioBoth:
    case UiId::AudioNone: {
        int count = AudioOptionCount();
        for (int i = 0; i < count; ++i) {
            if (AudioUiId(AudioOptionMode(i)) == id) return rcAudio_[i];
        }
        return rcAudio_[0];
    }
    case UiId::Record:
        return rcRecord_;
    case UiId::Pause:
        return rcPause_;
    case UiId::Stop:
        return rcStop_;
    case UiId::LastFile:
        return rcFooterLink_;
    case UiId::SettingsClose:
        return rcSetClose_;
    case UiId::ThemeSystem:
    case UiId::ThemeLight:
    case UiId::ThemeDark:
        return rcSetTheme_;
    case UiId::LangVi:
    case UiId::LangEn:
        return rcSetLang_;
    case UiId::Fps30:
    case UiId::Fps60:
        return rcSetFps_;
    case UiId::QualityStandard:
    case UiId::QualityHigh:
        return rcSetQuality_;
    case UiId::Folder:
        return rcSetFolder_;
    case UiId::MinimizeToggle:
        return rcSetMin_;
    case UiId::TrayToggle:
        return rcSetTray_;
    case UiId::SceneEdit:
        if (settingsOpen_) return rcSetScene_;
        return view_ == View::Scene ? rcSceneAdd_ : rcSceneEditBtn_;
    case UiId::OpenLog:
        return rcSetLog_;
    case UiId::Back:
        return rcBack_;
    case UiId::SceneBg:
        return rcSceneBgBtn_;
    case UiId::SceneAdd:
        return rcSceneAdd_;
    case UiId::SceneClear:
        return rcSceneClear_;
    case UiId::SceneOpacity:
        return rcSceneOpacity_;
    case UiId::SceneKey:
        return rcSceneKey_;
    case UiId::SceneAudio:
        return rcSceneAudio_;
    case UiId::SceneUp:
        return rcLayerUp_;
    case UiId::SceneDown:
        return rcLayerDown_;
    case UiId::SceneRemove:
        return rcSceneRemove_;
    case UiId::SceneCanvas:
        return rcSceneCanvasCard_;
    case UiId::SceneLayer:
        return rcLayerList_;
    case UiId::MenuRow:
    case UiId::MenuSceneEdit:
    case UiId::MenuRefresh:
        return rcMenu_;
    default:
        return RECT{};
    }
}

std::vector<UiId> App::FocusOrder() const {
    if (streamDialogOpen_) {
        return {UiId::StreamClose,
                UiId::StreamTargetYoutube,
                UiId::StreamTargetTwitch,
                UiId::StreamTargetCustom,
                UiId::StreamUrl,
                UiId::StreamKey,
                UiId::StreamKeyClear,
                UiId::StreamCancel,
                UiId::StreamSave};
    }
    if (settingsOpen_) {
        return {UiId::SettingsClose, UiId::ThemeSystem, UiId::LangVi, UiId::Fps30,
                UiId::QualityStandard, UiId::Folder, UiId::MinimizeToggle, UiId::TrayToggle,
                UiId::SceneEdit, UiId::OpenLog};
    }
    if (view_ == View::Scene) {
        std::vector<UiId> order{UiId::Back, UiId::SceneBg, UiId::SceneAdd, UiId::SceneClear,
                                UiId::SceneUndo, UiId::SceneRedo, UiId::SceneCopy, UiId::SceneCut,
                                UiId::ScenePaste, UiId::SceneDuplicate};
        if (SelectedLayerIndex() >= 0) {
            order.push_back(UiId::SceneLayer);
            order.push_back(UiId::SceneCanvas);
            order.push_back(UiId::SceneOpacity);
            order.push_back(UiId::SceneKey);
            order.push_back(UiId::SceneAudio);
            order.push_back(UiId::SceneUp);
            order.push_back(UiId::SceneDown);
            order.push_back(UiId::SceneRemove);
        }
        return order;
    }
    std::vector<UiId> order{UiId::SettingsButton, UiId::SceneEdit, UiId::SourceCard,
                            UiId::Destination, UiId::MicToggle};
    int count = AudioOptionCount();
    for (int i = 0; i < count; ++i) order.push_back(AudioUiId(AudioOptionMode(i)));
    if (recording_) {
        if (!liveMode_) order.push_back(UiId::Pause);
        order.push_back(UiId::Stop);
    } else {
        order.push_back(UiId::Live);
        order.push_back(UiId::Record);
    }
    if (!lastFile_.empty()) order.push_back(UiId::LastFile);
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

    if (streamDialogOpen_) {
        if (focused_ == UiId::StreamTargetYoutube || focused_ == UiId::StreamTargetTwitch ||
            focused_ == UiId::StreamTargetCustom) {
            if (vk != VK_LEFT && vk != VK_RIGHT) return;
            int next = std::clamp(streamTargetEdit_ + (vk == VK_LEFT ? -1 : 1), 0, 2);
            if (next != streamTargetEdit_) SelectStreamTarget(next);
        } else if (focused_ == UiId::StreamUrl || focused_ == UiId::StreamKey) {
            if (vk != VK_UP && vk != VK_DOWN) return;
            focused_ = focused_ == UiId::StreamUrl ? UiId::StreamKey : UiId::StreamUrl;
            streamField_ = focused_ == UiId::StreamUrl ? 0 : 1;
            streamSelectAll_ = false;
            InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        }
        return;
    }

    if (settingsOpen_) {
        if (focused_ == UiId::ThemeSystem || focused_ == UiId::ThemeLight ||
            focused_ == UiId::ThemeDark) {
            if (vk != VK_LEFT && vk != VK_RIGHT) return;
            int value = themeMode_ == ThemeMode::System ? 0 : (themeMode_ == ThemeMode::Light ? 1 : 2);
            value = std::clamp(value + (vk == VK_LEFT ? -1 : 1), 0, 2);
            themeMode_ = value == 0 ? ThemeMode::System
                                    : (value == 1 ? ThemeMode::Light : ThemeMode::Dark);
            focused_ = value == 0 ? UiId::ThemeSystem
                                  : (value == 1 ? UiId::ThemeLight : UiId::ThemeDark);
            SaveSettings();
            ApplyTheme(true);
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (focused_ == UiId::LangVi || focused_ == UiId::LangEn) {
            if (vk != VK_LEFT && vk != VK_RIGHT) return;
            lang_ = vk == VK_LEFT ? Lang::Vi : Lang::En;
            focused_ = lang_ == Lang::En ? UiId::LangEn : UiId::LangVi;
            SaveSettings();
            UpdateStatusText();
            UpdateHud();
            Layout();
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
        if (focused_ == UiId::MinimizeToggle || focused_ == UiId::TrayToggle) {
            if (vk == VK_LEFT || vk == VK_RIGHT) Activate(focused_);
            return;
        }
        return;
    }

    if (view_ == View::Scene) {
        if (focused_ == UiId::SceneLayer) {
            if (vk != VK_UP && vk != VK_DOWN) return;
            if (scene_.layers.empty()) return;
            int current = std::max(0, SelectedLayerIndex());
            int next = std::clamp(current + (vk == VK_UP ? -1 : 1), 0,
                                  (int)scene_.layers.size() - 1);
            selectedLayer_ = next;
            int visible = std::max(1, (int)(rcLayerList_.bottom - rcLayerList_.top) / S(44));
            if (next < layerScroll_) layerScroll_ = next;
            if (next >= layerScroll_ + visible) layerScroll_ = next - visible + 1;
            layerScrollAnim_.target = (float)layerScroll_;
            StartAnimations();
            InvalidateRect(hwnd_, nullptr, FALSE);
            return;
        }
        if (focused_ == UiId::SceneCanvas) {
            int index = SelectedLayerIndex();
            if (index < 0) return;
            if (vk != VK_LEFT && vk != VK_RIGHT && vk != VK_UP && vk != VK_DOWN) return;
            float step = (GetKeyState(VK_SHIFT) & 0x8000) ? 0.02f : 0.005f;
            PushUndoSnapshot();
            NormRect& rect = scene_.layers[index].rect;
            if (vk == VK_LEFT) rect.x -= step;
            if (vk == VK_RIGHT) rect.x += step;
            if (vk == VK_UP) rect.y -= step;
            if (vk == VK_DOWN) rect.y += step;
            rect.x = std::clamp(rect.x, 0.02f - rect.w, 0.98f);
            rect.y = std::clamp(rect.y, 0.02f - rect.h, 0.98f);
            SaveScene();
            PushSceneToRecorder();
            InvalidateRect(hwnd_, &sceneView_, FALSE);
            return;
        }
        if (focused_ == UiId::SceneOpacity || focused_ == UiId::SceneKey) {
            if (vk != VK_LEFT && vk != VK_RIGHT) return;
            int index = SelectedLayerIndex();
            if (index < 0) return;
            PushUndoSnapshot();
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
            if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN)
                Activate(UiId::SceneAudio);
            return;
        }
        if (focused_ == UiId::SceneUp || focused_ == UiId::SceneDown) {
            if (vk == VK_LEFT || vk == VK_RIGHT) MoveSelectedLayer(focused_ == UiId::SceneUp ? -1 : 1);
            return;
        }
        return;
    }

    if (focused_ == UiId::Destination || focused_ == UiId::MicToggle) {
        if (vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN)
            Activate(focused_);
        return;
    }

    if (focused_ == UiId::AudioApp || focused_ == UiId::AudioSystem ||
        focused_ == UiId::AudioBoth || focused_ == UiId::AudioNone) {
        if (vk != VK_UP && vk != VK_DOWN && vk != VK_LEFT && vk != VK_RIGHT) return;
        int delta = (vk == VK_UP || vk == VK_LEFT) ? -1 : 1;
        int count = AudioOptionCount();
        int next = std::clamp(AudioSelectedIndex() + delta, 0, count - 1);
        audioMode_ = AudioOptionMode(next);
        focused_ = AudioUiId(audioMode_);
        SaveSettings();
        UpdateStatusText();
        InvalidateRect(hwnd_, nullptr, FALSE);
        return;
    }
}

void App::Activate(UiId id) {
    if (stopping_) return;
    bool busy = recording_ || starting_;

    switch (id) {
    case UiId::SettingsButton:
        OpenSettings(!settingsOpen_);
        break;
    case UiId::SettingsClose:
    case UiId::SettingsScrim:
        OpenSettings(false);
        break;
    case UiId::SettingsPanel:
        break;
    case UiId::StreamDialog:
        break;
    case UiId::StreamScrim:
    case UiId::StreamClose:
    case UiId::StreamCancel:
        CloseStreamDialog();
        break;
    case UiId::StreamTargetYoutube:
        SelectStreamTarget(0);
        break;
    case UiId::StreamTargetTwitch:
        SelectStreamTarget(1);
        break;
    case UiId::StreamTargetCustom:
        SelectStreamTarget(2);
        break;
    case UiId::StreamUrl:
        focused_ = UiId::StreamUrl;
        streamField_ = 0;
        streamSelectAll_ = false;
        InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        break;
    case UiId::StreamKey:
        focused_ = UiId::StreamKey;
        streamField_ = 1;
        streamSelectAll_ = false;
        InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        break;
    case UiId::StreamKeyClear:
        ClearStreamKey();
        break;
    case UiId::StreamSave:
        SaveStreamDialog();
        break;
    case UiId::Destination:
        if (!busy) OpenStreamDialog();
        break;
    case UiId::MicToggle:
        if (busy) break;
        mic_ = !mic_;
        SaveSettings();
        UpdateStatusText();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::Live:
        if (!busy) ToggleLive();
        break;
    case UiId::ThemeSystem:
    case UiId::ThemeLight:
    case UiId::ThemeDark:
        themeMode_ = id == UiId::ThemeSystem ? ThemeMode::System
                     : (id == UiId::ThemeLight ? ThemeMode::Light : ThemeMode::Dark);
        SaveSettings();
        ApplyTheme(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::LangVi:
    case UiId::LangEn:
        lang_ = id == UiId::LangEn ? Lang::En : Lang::Vi;
        SaveSettings();
        UpdateStatusText();
        UpdateHud();
        Layout();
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
    case UiId::Folder:
        if (!busy) ChooseFolder();
        break;
    case UiId::MinimizeToggle:
        if (busy) break;
        minimizeOnStart_ = !minimizeOnStart_;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::TrayToggle:
        closeToTray_ = !closeToTray_;
        SaveSettings();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::SceneEdit:
        if (busy) break;
        sceneMode_ = true;
        screenMode_ = false;
        SaveSettings();
        view_ = View::Scene;
        OnViewChanged();
        break;
    case UiId::OpenLog:
        OpenLog();
        break;
    case UiId::SourceCard:
        if (!busy) OpenSourceMenu(!sourceMenuOpen_);
        break;
    case UiId::MenuScrim:
        OpenSourceMenu(false);
        break;
    case UiId::MenuRefresh:
        RequestSourceScan(true);
        break;
    case UiId::MenuRow:
        ActivateMenuRow(menuFocus_);
        break;
    case UiId::MenuSceneEdit:
        if (busy) break;
        if (menuFocus_ >= 0 && menuFocus_ < (int)menuRows_.size() &&
            menuRows_[menuFocus_].kind == 2) {
            selectedWindow_ = nullptr;
            screenMode_ = false;
            sceneMode_ = true;
            SaveSettings();
        }
        OpenSourceMenu(false);
        view_ = View::Scene;
        OnViewChanged();
        break;
    case UiId::AudioApp:
    case UiId::AudioSystem:
    case UiId::AudioBoth:
    case UiId::AudioNone:
        if (busy) break;
        audioMode_ = id == UiId::AudioApp ? 0
                     : (id == UiId::AudioSystem ? 1 : (id == UiId::AudioBoth ? 3 : 2));
        SaveSettings();
        UpdateStatusText();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::Record:
        if (!busy) ToggleRecording();
        break;
    case UiId::Pause:
        TogglePause();
        break;
    case UiId::Stop:
        StopRecording();
        break;
    case UiId::LastFile:
        if (!lastFile_.empty()) OpenOutputFolder(true);
        break;
    case UiId::Back:
        view_ = View::Home;
        OnViewChanged();
        break;
    case UiId::SceneBg:
        if (!busy) ChooseSceneBackground();
        break;
    case UiId::SceneAdd:
        if (!busy) AddSceneLayer();
        break;
    case UiId::SceneClear:
        if (!busy) ClearSceneLayers();
        break;
    case UiId::SceneUndo:
        UndoLayerEdit();
        break;
    case UiId::SceneRedo:
        RedoLayerEdit();
        break;
    case UiId::SceneCopy:
        CopySelectedLayer();
        InvalidateRect(hwnd_, nullptr, FALSE);
        break;
    case UiId::SceneCut:
        CutSelectedLayer();
        break;
    case UiId::ScenePaste:
        PasteLayer();
        break;
    case UiId::SceneDuplicate:
        DuplicateSelectedLayer();
        break;
    case UiId::SceneUp:
        MoveSelectedLayer(-1);
        break;
    case UiId::SceneDown:
        MoveSelectedLayer(1);
        break;
    case UiId::SceneRemove:
        RemoveSelectedLayer();
        break;
    case UiId::SceneAudio:
        if (!busy) {
            int index = SelectedLayerIndex();
            if (index >= 0) {
                // Audio only affects the recorder; the live preview does not
                // need a capture restart for it.
                PushUndoSnapshot();
                scene_.layers[index].audio = !scene_.layers[index].audio;
                SaveScene();
                InvalidateRect(hwnd_, nullptr, FALSE);
            }
        }
        break;
    case UiId::SceneKey: {
        int index = SelectedLayerIndex();
        if (!busy && index >= 0) {
            PushUndoSnapshot();
            scene_.layers[index].key = (scene_.layers[index].key + 1) % 4;
            SaveScene();
            PushSceneToRecorder();
            InvalidateRect(hwnd_, nullptr, FALSE);
        }
        break;
    }
    case UiId::SceneCanvas:
    case UiId::SceneLayer:
    case UiId::SceneOpacity:
        break;
    default:
        break;
    }
}

void App::OpenSettings(bool open) {
    if (open == settingsOpen_) return;
    settingsOpen_ = open;
    if (open) {
        sourceMenuOpen_ = false;
        menuAnim_.target = 0.0f;
        focused_ = UiId::SettingsClose;
        LayoutSettings();
    }
    if (!open) focused_ = UiId::SettingsButton;
    settingsAnim_.target = open ? 1.0f : 0.0f;
    StartAnimations();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::OpenSourceMenu(bool open) {
    if (open == sourceMenuOpen_) return;
    if (open && (recording_ || starting_ || stopping_)) return;
    if (open) {
        settingsOpen_ = false;
        settingsAnim_.target = 0.0f;
        BuildSourceMenu();
        LayoutSourceMenu();
        menuScroll_ = 0;
        menuFocus_ = -1;
        for (int i = 0; i < (int)menuRows_.size(); ++i) {
            const SourceRow& row = menuRows_[i];
            if (row.kind == 0 && screenMode_ && row.index == selectedMonitor_) menuFocus_ = i;
            if (row.kind == 1 && !screenMode_ && !sceneMode_ && row.index >= 0 &&
                row.index < (int)windows_.size() && windows_[row.index].hwnd == selectedWindow_)
                menuFocus_ = i;
            if (row.kind == 2 && sceneMode_) menuFocus_ = i;
        }
        if (menuFocus_ >= 0) EnsureMenuRowVisible(menuFocus_);
        focused_ = UiId::SourceCard;
    }
    if (!open) focused_ = UiId::SourceCard;
    sourceMenuOpen_ = open;
    menuAnim_.target = open ? 1.0f : 0.0f;
    StartAnimations();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::OpenStreamDialog(bool startOnSave) {
    if (recording_ || starting_ || stopping_) return;
    if (settingsOpen_) {
        settingsOpen_ = false;
        settingsAnim_.Reset(0.0f);
    }
    if (sourceMenuOpen_) {
        sourceMenuOpen_ = false;
        menuAnim_.Reset(0.0f);
    }
    streamStartOnSave_ = startOnSave;
    streamDialogOpen_ = true;
    streamTargetEdit_ = std::clamp(streamTarget_, 0, 2);
    for (int i = 0; i < 3; ++i) {
        streamUrlDrafts_[i] = CurrentStreamUrl(i);
    }
    streamUrlEdit_ = streamUrlDrafts_[streamTargetEdit_];
    streamKeyEdit_.clear();
    streamError_.clear();
    streamField_ = 1;
    streamSelectAll_ = false;
    focused_ = UiId::StreamKey;
    LayoutStreamDialog();
    streamAnim_.Reset(0.0f);
    streamAnim_.target = 1.0f;
    StartAnimations();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::CloseStreamDialog() {
    if (!streamDialogOpen_) return;
    streamDialogOpen_ = false;
    streamStartOnSave_ = false;
    streamAnim_.target = 0.0f;
    focused_ = UiId::Destination;
    StartAnimations();
    InvalidateRect(hwnd_, nullptr, FALSE);
}

void App::SelectStreamTarget(int target) {
    if (!streamDialogOpen_) return;
    target = std::clamp(target, 0, 2);
    streamUrlDrafts_[streamTargetEdit_] = streamUrlEdit_;
    streamTargetEdit_ = target;
    if (streamUrlDrafts_[target].empty()) streamUrlDrafts_[target] = DefaultStreamUrl(target);
    streamUrlEdit_ = streamUrlDrafts_[target];
    streamKeyEdit_.clear();
    streamError_.clear();
    streamField_ = 1;
    streamSelectAll_ = false;
    focused_ = target == 0 ? UiId::StreamTargetYoutube
                           : (target == 1 ? UiId::StreamTargetTwitch : UiId::StreamTargetCustom);
    InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
}

void App::SaveStreamDialog() {
    if (!streamDialogOpen_) return;
    std::wstring url = TrimSpaces(streamUrlEdit_);
    std::wstring key = TrimSpaces(streamKeyEdit_);
    if (url.size() <= 7 || _wcsnicmp(url.c_str(), L"rtmp://", 7) != 0) {
        streamField_ = 0;
        streamSelectAll_ = false;
        focused_ = UiId::StreamUrl;
        streamError_ = L().streamErrUrl;
        InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        return;
    }
    int target = std::clamp(streamTargetEdit_, 0, 2);
    if (!key.empty()) {
        if (!SaveSecret(StreamSecretTarget(target), key)) {
            focused_ = UiId::StreamKey;
            streamField_ = 1;
            streamError_ = L().streamErrSave;
            InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
            return;
        }
    } else if (!StreamHasKey(target)) {
        focused_ = UiId::StreamKey;
        streamField_ = 1;
        streamSelectAll_ = false;
        streamError_ = L().streamErrKey;
        InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        return;
    }
    streamUrls_[target] = url;
    streamUrlDrafts_[target] = url;
    streamTarget_ = target;
    SaveSettings();
    bool startNow = streamStartOnSave_;
    CloseStreamDialog();
    UpdateStatusText();
    InvalidateRect(hwnd_, nullptr, FALSE);
    if (startNow) BeginCapture(true);
}

void App::ClearStreamKey() {
    if (!streamDialogOpen_) return;
    int target = std::clamp(streamTargetEdit_, 0, 2);
    if (StreamHasKey(target) && !DeleteSecret(StreamSecretTarget(target))) {
        streamError_ = L().streamErrSave;
        InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
        return;
    }
    streamKeyEdit_.clear();
    streamSelectAll_ = false;
    streamError_.clear();
    InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
}

void App::HandleTextChar(wchar_t ch) {
    if (!streamDialogOpen_) return;
    if (focused_ != UiId::StreamUrl && focused_ != UiId::StreamKey) return;
    int field = focused_ == UiId::StreamUrl ? 0 : 1;
    streamField_ = field;
    std::wstring* text = field == 0 ? &streamUrlEdit_ : &streamKeyEdit_;
    if (ch == L'\b') {
        if (streamSelectAll_) {
            text->clear();
            streamSelectAll_ = false;
        } else if (!text->empty()) {
            text->pop_back();
        }
    } else if (ch >= 32 && ch != 127) {
        if (streamSelectAll_) {
            text->clear();
            streamSelectAll_ = false;
        }
        if (text->size() < 512) text->push_back(ch);
    } else {
        return;
    }
    streamError_.clear();
    InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
}

void App::PasteIntoTextField() {
    if (!streamDialogOpen_) return;
    if (focused_ != UiId::StreamUrl && focused_ != UiId::StreamKey) return;
    if (!OpenClipboard(hwnd_)) return;
    std::wstring text;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const wchar_t* p = static_cast<const wchar_t*>(GlobalLock(data))) {
            text = p;
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    if (text.empty()) return;
    std::wstring cleaned;
    for (wchar_t ch : text) {
        if (ch == L'\r' || ch == L'\n' || ch == L'\t')
            cleaned.push_back(L' ');
        else if (ch >= 32 && ch != 127)
            cleaned.push_back(ch);
    }
    cleaned = TrimSpaces(cleaned);
    if (cleaned.empty()) return;
    std::wstring* target = focused_ == UiId::StreamUrl ? &streamUrlEdit_ : &streamKeyEdit_;
    if (streamSelectAll_) {
        target->clear();
        streamSelectAll_ = false;
    }
    if (target->size() < 512) {
        size_t room = 512 - target->size();
        target->append(cleaned.substr(0, room));
    }
    streamError_.clear();
    InvalidateRect(hwnd_, &rcStreamPanel_, FALSE);
}

void App::BuildSourceMenu() {
    menuRows_.clear();
    for (int i = 0; i < (int)monitors_.size(); ++i) {
        const MonitorEntry& monitor = monitors_[i];
        std::wstring name = monitor.name;
        if (lang_ == Lang::En && name.rfind(L"Màn hình", 0) == 0)
            name = L"Display" + name.substr(8);
        std::wstring sub = FormatString(L"%u × %u", (UINT)(monitor.rect.right - monitor.rect.left),
                                        (UINT)(monitor.rect.bottom - monitor.rect.top));
        menuRows_.push_back({0, i, name, sub});
    }
    for (int i = 0; i < (int)windows_.size(); ++i) {
        std::wstring title = windows_[i].title;
        if (title.empty()) title = windows_[i].process;
        if (title.empty()) continue;
        menuRows_.push_back({1, i, title, windows_[i].process});
    }
    std::wstring sceneSub = scene_.layers.empty()
                                ? FormatString(L"%d", 0)
                                : FormatString(L().sceneLayersFmt, (int)scene_.layers.size());
    if (scene_.layers.empty()) sceneSub = L().sceneNoBg;
    menuRows_.push_back({2, -1, L().sourceScene, sceneSub});

    if (menuFocus_ >= (int)menuRows_.size()) menuFocus_ = (int)menuRows_.size() - 1;
}

void App::EnsureMenuRowVisible(int row) {
    int visible = MenuVisibleRows();
    if (row < menuScroll_) menuScroll_ = row;
    if (row >= menuScroll_ + visible) menuScroll_ = row - visible + 1;
    int maxScroll = std::max(0, (int)menuRows_.size() - visible);
    menuScroll_ = std::clamp(menuScroll_, 0, maxScroll);
}

void App::ActivateMenuRow(int row) {
    if (row < 0 || row >= (int)menuRows_.size() || recording_ || starting_ || stopping_) return;
    SourceRow item = menuRows_[row];
    if (item.kind == 0) {
        if (item.index < 0 || item.index >= (int)monitors_.size()) return;
        screenMode_ = true;
        sceneMode_ = false;
        selectedMonitor_ = item.index;
        if (audioMode_ == 0) audioMode_ = 1;
    } else if (item.kind == 1) {
        if (item.index < 0 || item.index >= (int)windows_.size()) return;
        screenMode_ = false;
        sceneMode_ = false;
        selectedWindow_ = windows_[item.index].hwnd;
    } else {
        screenMode_ = false;
        sceneMode_ = true;
    }
    SaveSettings();
    UpdateStatusText();
    OpenSourceMenu(false);
    if (item.kind == 2) {
        view_ = View::Scene;
        OnViewChanged();
    } else {
        Layout();
        UpdatePreview(true);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void App::OnViewChanged() {
    sourceMenuOpen_ = false;
    settingsOpen_ = false;
    // Snap the flyouts shut instead of letting them slide out over the new
    // view: the closing panel used to stay on top of the scene editor for a
    // couple of frames and kept swallowing clicks meant for the canvas.
    menuAnim_.Reset(0.0f);
    settingsAnim_.Reset(0.0f);
    hover_ = {};
    pressed_ = UiId::None;
    focused_ = view_ == View::Scene ? UiId::Back : UiId::SceneEdit;
    if (view_ == View::Scene) {
        // The editor only needs the monitor list for the background choice; the
        // window lists come from the cached scan. Refresh both off the UI thread
        // so the first menu open never enumerates synchronously.
        RefreshMonitors();
        RequestSourceScan(false);
        UpdatePreview(true);
    } else {
        RequestSourceScan(false);
        UpdatePreview(false);
    }
    pageT_ = 0.0f;
    ResizeForView(view_ == View::Scene);
    Layout();
    InvalidateRect(hwnd_, nullptr, FALSE);
    StartAnimations();
}

int App::AudioOptionCount() const { return screenMode_ ? 3 : 4; }

int App::AudioOptionMode(int index) const {
    if (screenMode_) {
        static const int modes[3] = {1, 3, 2};
        return (index >= 0 && index < 3) ? modes[index] : 2;
    }
    // 0 = app audio, 1 = system, 3 = both, 2 = off.
    static const int modes[4] = {0, 1, 3, 2};
    return (index >= 0 && index < 4) ? modes[index] : 2;
}

SegItem App::AudioSegmentItem(int index) const {
    int mode = AudioOptionMode(index);
    switch (mode) {
    case 0:
        return {L().audioAppShort, UiId::AudioApp};
    case 1:
        return {L().audioSystemShort, UiId::AudioSystem};
    case 3:
        return {L().audioBothShort, UiId::AudioBoth};
    default:
        return {L().audioNoneShort, UiId::AudioNone};
    }
}

int App::AudioSelectedIndex() const {
    for (int i = 0; i < AudioOptionCount(); ++i) {
        if (AudioOptionMode(i) == audioMode_) return i;
    }
    return 0;
}

UiId App::AudioUiId(int mode) const {
    return mode == 0   ? UiId::AudioApp
           : mode == 1 ? UiId::AudioSystem
           : mode == 3 ? UiId::AudioBoth
                       : UiId::AudioNone;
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
    sceneMode_ = true;
    audioMode_ = 0;
    mic_ = true;
    folder_ = L"D:\\Recordings";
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
    bool live = false;
    bool mic = false;
    std::wstring liveUrl;
    std::wstring liveKey;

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
        } else if (arg == L"--stream") {
            live = true;
            liveUrl = next(L"--stream");
            liveKey = next(L"--stream");
        } else if (arg == L"--mic") {
            mic = true;
        }
    }

    if (!live && output.empty()) {
        LogLine(L"Headless: missing --out");
        return 2;
    }
    if (live && (liveUrl.empty() || liveKey.empty())) {
        LogLine(L"Headless: --stream needs <url> <key>");
        return 2;
    }

    if (!output.empty()) {
        wchar_t full[MAX_PATH * 2]{};
        if (GetFullPathNameW(output.c_str(), (DWORD)_countof(full), full, nullptr)) output = full;
    }

    RecordSettings settings;
    settings.captureWindow = captureWindow;
    settings.hwnd = hwnd;
    settings.processId = processId;
    settings.fps = fps;
    settings.quality = high ? Quality::High : Quality::Standard;
    settings.audioEnabled = audioMode != 2;
    settings.systemAudio = audioMode == 1 || audioMode == 3;
    settings.mic = mic;
    settings.live = live;
    settings.liveUrl = liveUrl;
    settings.liveKey = liveKey;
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

    if (live) {
        bool ok = recorder.FramesWritten() > 0 && recorder.LastError().empty();
        LogLine(L"Headless stream finished: %ls (%llu frames, %llu dropped, %llu ms) ok=%d err=%ls",
                liveUrl.c_str(), (unsigned long long)recorder.FramesWritten(),
                (unsigned long long)recorder.FramesDropped(),
                (unsigned long long)recorder.LastDurationMs(), ok ? 1 : 0,
                recorder.LastError().c_str());
        return ok ? 0 : 6;
    }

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
    bool previewRecording = false;
    int previewLang = 0;
    Tab previewTab = Tab::Record;
    for (int i = 1; i < argc; ++i) {
        std::wstring arg = argv[i];
        if (!_wcsicmp(arg.c_str(), L"--record")) {
            headless = true;
        } else if (!_wcsicmp(arg.c_str(), L"--stream")) {
            headless = true;
        } else if (!_wcsicmp(arg.c_str(), L"--preview") && i + 1 < argc) {
            previewPath = argv[++i];
        } else if (!_wcsicmp(arg.c_str(), L"--preview-hud") && i + 1 < argc) {
            previewHudPath = argv[++i];
        } else if (!_wcsicmp(arg.c_str(), L"--preview-hud-paused")) {
            previewHudPaused = true;
        } else if (!_wcsicmp(arg.c_str(), L"--preview-recording")) {
            previewRecording = true;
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
            else if (!_wcsicmp(value.c_str(), L"menu")) previewTab = Tab::Menu;
            else if (!_wcsicmp(value.c_str(), L"stream")) previewTab = Tab::Stream;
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
                  app.SavePreview(previewPath, previewTheme, lang, previewTab, previewDemo,
                                   previewRecording))
                     ? 0
                     : 1;
    } else {
        // One EasyCapture per user session: a second launch wakes the existing
        // window instead of creating another tray icon.
        HANDLE singleMutex = CreateMutexW(nullptr, TRUE, L"Local\\EasyCaptureSingleInstance");
        bool alreadyRunning = singleMutex && GetLastError() == ERROR_ALREADY_EXISTS;
        if (alreadyRunning) {
            HWND existing = nullptr;
            for (int attempt = 0; attempt < 40 && !existing; ++attempt) {
                existing = FindWindowW(kClassName, nullptr);
                if (!existing) Sleep(50);
            }
            if (existing) {
                PostMessageW(existing, WM_EC_ACTIVATE, 0, 0);
                result = 0;
            }
            CloseHandle(singleMutex);
            singleMutex = nullptr;
        } else {
            App app;
            if (SUCCEEDED(app.Create(instance, showCommand))) {
                result = app.RunMessageLoop();
            } else {
                MessageBoxW(nullptr, L"Không tạo được cửa sổ ứng dụng.", L"EasyCapture",
                            MB_OK | MB_ICONERROR);
                result = 1;
            }
            if (singleMutex) {
                ReleaseMutex(singleMutex);
                CloseHandle(singleMutex);
                singleMutex = nullptr;
            }
        }
    }

    if (argv) LocalFree(argv);
    ClearWindowCaches();
    if (SUCCEEDED(mf)) MFShutdown();
    if (gdiToken) GdiplusShutdown(gdiToken);
    winrt::uninit_apartment();
    return result;
}

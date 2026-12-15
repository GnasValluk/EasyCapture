#pragma once

#include "common.h"

#include <gdiplus.h>

namespace ec {

struct AppWindow {
    HWND hwnd = nullptr;
    DWORD pid = 0;
    std::wstring title;
    std::wstring process;
    std::shared_ptr<Gdiplus::Bitmap> icon;
};

struct MonitorEntry {
    HMONITOR monitor = nullptr;
    RECT rect{};
    bool primary = false;
    std::wstring name;
    std::wstring deviceName;
    UINT refreshRate = 0;
};

std::vector<AppWindow> EnumerateAppWindows(HWND exclude);
std::vector<MonitorEntry> EnumerateMonitors();

// The window icon cache holds GDI+ bitmaps, which must be released before
// GdiplusShutdown runs. Call this on shutdown.
void ClearWindowCaches();

} // namespace ec

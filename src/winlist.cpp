#include "winlist.h"

#include <dwmapi.h>

namespace ec {

namespace {

bool IsCloaked(HWND hwnd) {
    int cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
        return cloaked != 0;
    return false;
}

std::wstring ProcessNameForPid(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return L"";
    wchar_t path[MAX_PATH * 2]{};
    DWORD size = (DWORD)_countof(path);
    std::wstring name;
    if (QueryFullProcessImageNameW(process, 0, path, &size)) {
        const wchar_t* fileName = wcsrchr(path, L'\\');
        name = fileName ? fileName + 1 : path;
        size_t dot = name.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > 0) name = name.substr(0, dot);
    }
    CloseHandle(process);
    return name;
}

std::shared_ptr<Gdiplus::Bitmap> IconToBitmap(HICON icon) {
    if (!icon) return nullptr;
    HICON copy = CopyIcon(icon);
    if (!copy) return nullptr;
    auto bitmap = std::make_shared<Gdiplus::Bitmap>(copy);
    DestroyIcon(copy);
    if (bitmap->GetLastStatus() != Gdiplus::Ok) return nullptr;
    return bitmap;
}

struct EnumContext {
    HWND exclude = nullptr;
    std::vector<AppWindow> windows;
};

BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam) {
    auto* ctx = reinterpret_cast<EnumContext*>(lParam);
    if (hwnd == ctx->exclude) return TRUE;
    if (!IsWindowVisible(hwnd)) return TRUE;
    if (IsIconic(hwnd)) return TRUE;
    if (GetWindowTextLengthW(hwnd) == 0) return TRUE;

    LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if (exStyle & WS_EX_TOOLWINDOW) return TRUE;
    if (IsCloaked(hwnd)) return TRUE;

    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) return TRUE;
    if (rc.right - rc.left < 90 || rc.bottom - rc.top < 60) return TRUE;

    wchar_t className[256]{};
    GetClassNameW(hwnd, className, (int)_countof(className));
    if (!_wcsicmp(className, L"Progman") || !_wcsicmp(className, L"WorkerW") ||
        !_wcsicmp(className, L"Shell_TrayWnd") || !_wcsicmp(className, L"Shell_SecondaryTrayWnd")) {
        return TRUE;
    }

    wchar_t title[512]{};
    GetWindowTextW(hwnd, title, (int)_countof(title));
    if (!title[0]) return TRUE;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == 0) return TRUE;

    AppWindow window;
    window.hwnd = hwnd;
    window.pid = pid;
    window.title = title;
    window.process = ProcessNameForPid(pid);

    HICON icon = nullptr;
    LRESULT iconResult = 0;
    if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 60,
                            (PDWORD_PTR)&iconResult) &&
        iconResult) {
        icon = (HICON)iconResult;
    }
    iconResult = 0;
    if (!icon && SendMessageTimeoutW(hwnd, WM_GETICON, ICON_SMALL2, 0, SMTO_ABORTIFHUNG, 60,
                                     (PDWORD_PTR)&iconResult) &&
        iconResult) {
        icon = (HICON)iconResult;
    }
    if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICON);
    if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (!icon && !window.process.empty()) {
        // Fall back to the executable icon.
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process) {
            wchar_t exe[MAX_PATH * 2]{};
            DWORD size = (DWORD)_countof(exe);
            if (QueryFullProcessImageNameW(process, 0, exe, &size)) {
                HICON large = nullptr;
                if (ExtractIconExW(exe, 0, &large, nullptr, 1) > 0 && large) {
                    window.icon = IconToBitmap(large);
                    DestroyIcon(large);
                }
            }
            CloseHandle(process);
        }
    } else {
        window.icon = IconToBitmap(icon);
    }

    ctx->windows.push_back(std::move(window));
    return TRUE;
}

BOOL CALLBACK EnumMonitorsProc(HMONITOR monitor, HDC, LPRECT, LPARAM lParam) {
    auto* list = reinterpret_cast<std::vector<MonitorEntry>*>(lParam);
    MONITORINFOEXW info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) return TRUE;

    MonitorEntry entry;
    entry.monitor = monitor;
    entry.rect = info.rcMonitor;
    entry.primary = (info.dwFlags & MONITORINFOF_PRIMARY) != 0;
    entry.deviceName = info.szDevice;

    std::wstring number;
    for (size_t i = entry.deviceName.size(); i > 0; --i) {
        wchar_t ch = entry.deviceName[i - 1];
        if (ch >= L'0' && ch <= L'9') number.insert(number.begin(), ch);
        else break;
    }
    entry.name = L"Màn hình";
    if (!number.empty()) entry.name += L" " + number;

    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (EnumDisplaySettingsW(entry.deviceName.c_str(), ENUM_CURRENT_SETTINGS, &mode))
        entry.refreshRate = mode.dmDisplayFrequency;

    list->push_back(std::move(entry));
    return TRUE;
}

} // namespace

std::vector<AppWindow> EnumerateAppWindows(HWND exclude) {
    EnumContext ctx;
    ctx.exclude = exclude;
    EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&ctx));
    return std::move(ctx.windows);
}

std::vector<MonitorEntry> EnumerateMonitors() {
    std::vector<MonitorEntry> monitors;
    EnumDisplayMonitors(nullptr, nullptr, EnumMonitorsProc, reinterpret_cast<LPARAM>(&monitors));
    std::sort(monitors.begin(), monitors.end(), [](const MonitorEntry& a, const MonitorEntry& b) {
        if (a.rect.left != b.rect.left) return a.rect.left < b.rect.left;
        return a.rect.top < b.rect.top;
    });
    return monitors;
}

} // namespace ec

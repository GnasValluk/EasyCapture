#include "winlist.h"

#include <dwmapi.h>

#include <mutex>
#include <unordered_map>

namespace ec {

namespace {

bool IsCloaked(HWND hwnd) {
    int cloaked = 0;
    if (SUCCEEDED(DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))))
        return cloaked != 0;
    return false;
}

// Enumerating windows is called every few seconds while the launcher is open,
// so the two genuinely expensive parts - opening the process for its friendly
// name and turning every window icon into a GDI+ bitmap - are cached for the
// lifetime of the process. Without the caches a single refresh allocated dozens
// of bitmaps and hit the disk for every window, which is what made the UI
// hitch every three seconds and lock up when opening the scene editor.
struct WindowCache {
    std::mutex mutex;
    std::unordered_map<DWORD, std::wstring> processNames;
    struct IconEntry {
        DWORD pid = 0;
        std::shared_ptr<Gdiplus::Bitmap> bitmap;
    };
    std::unordered_map<HWND, IconEntry> icons;
};

WindowCache& Cache() {
    static WindowCache cache;
    return cache;
}

std::shared_ptr<Gdiplus::Bitmap> IconToBitmap(HICON icon, bool takeOwnership) {
    if (!icon) return nullptr;
    HICON copy = takeOwnership ? icon : CopyIcon(icon);
    if (!copy) return nullptr;
    std::shared_ptr<Gdiplus::Bitmap> bitmap;
    {
        auto created = std::make_shared<Gdiplus::Bitmap>(copy);
        if (created->GetLastStatus() == Gdiplus::Ok) bitmap = std::move(created);
    }
    DestroyIcon(copy);
    return bitmap;
}

std::wstring QueryProcessName(DWORD pid) {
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

std::wstring ProcessNameForPid(DWORD pid) {
    WindowCache& cache = Cache();
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        auto it = cache.processNames.find(pid);
        if (it != cache.processNames.end()) return it->second;
    }
    std::wstring name = QueryProcessName(pid);
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.processNames.emplace(pid, name);
    return name;
}

// Never send a message to a window that is not responding: SMTO_ABORTIFHUNG
// plus a short timeout keeps a single hung app from stalling the enumeration.
HICON WindowIcon(HWND hwnd) {
    // Most windows publish their icon on the window class, which costs nothing
    // to read. Only ask the window itself when the class has no icon.
    HICON icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICON);
    if (!icon) icon = (HICON)GetClassLongPtrW(hwnd, GCLP_HICONSM);
    if (!icon) {
        LRESULT result = 0;
        if (SendMessageTimeoutW(hwnd, WM_GETICON, ICON_BIG, 0, SMTO_ABORTIFHUNG, 40,
                                (PDWORD_PTR)&result) &&
            result) {
            icon = (HICON)result;
        }
    }
    if (icon) return icon;

    // Last resort: the executable icon, resolved by IconForWindow.
    return nullptr;
}

std::shared_ptr<Gdiplus::Bitmap> IconForWindow(HWND hwnd, DWORD pid) {
    WindowCache& cache = Cache();
    {
        std::lock_guard<std::mutex> lock(cache.mutex);
        auto it = cache.icons.find(hwnd);
        if (it != cache.icons.end() && it->second.pid == pid) return it->second.bitmap;
    }

    std::shared_ptr<Gdiplus::Bitmap> bitmap;
    if (HICON icon = WindowIcon(hwnd)) {
        // Icons owned by a window must not be destroyed, so copy them.
        bitmap = IconToBitmap(icon, /*takeOwnership=*/false);
    }
    if (!bitmap) {
        HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (process) {
            wchar_t exe[MAX_PATH * 2]{};
            DWORD size = (DWORD)_countof(exe);
            if (QueryFullProcessImageNameW(process, 0, exe, &size)) {
                HICON large = nullptr;
                if (ExtractIconExW(exe, 0, &large, nullptr, 1) > 0 && large)
                    bitmap = IconToBitmap(large, /*takeOwnership=*/true);
            }
            CloseHandle(process);
        }
    }

    std::lock_guard<std::mutex> lock(cache.mutex);
    if (cache.icons.size() > 512) cache.icons.clear();
    cache.icons[hwnd] = WindowCache::IconEntry{pid, bitmap};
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
    window.icon = IconForWindow(hwnd, pid);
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

void ClearWindowCaches() {
    WindowCache& cache = Cache();
    std::lock_guard<std::mutex> lock(cache.mutex);
    cache.icons.clear();
}

} // namespace ec

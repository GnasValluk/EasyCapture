#include "common.h"

#include <mfapi.h>
#include <mfidl.h>

namespace ec {

static std::mutex g_logMutex;
static std::wstring g_logPath;

static const std::wstring& LogPath() {
    if (g_logPath.empty()) {
        g_logPath = GetLocalAppDataDir();
        if (!g_logPath.empty()) g_logPath += L"\\EasyCapture.log";
    }
    return g_logPath;
}

std::wstring FormatString(const wchar_t* fmt, ...) {
    wchar_t stackBuf[1024];
    va_list args;
    va_start(args, fmt);
    int n = _vsnwprintf_s(stackBuf, _countof(stackBuf), _TRUNCATE, fmt, args);
    va_end(args);
    if (n >= 0) return std::wstring(stackBuf, (size_t)n);

    std::vector<wchar_t> big(4096);
    va_start(args, fmt);
    _vsnwprintf_s(big.data(), big.size(), _TRUNCATE, fmt, args);
    va_end(args);
    return std::wstring(big.data());
}

std::wstring HResultToString(HRESULT hr) {
    wchar_t* msg = nullptr;
    DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
                  FORMAT_MESSAGE_IGNORE_INSERTS;
    DWORD len = FormatMessageW(flags, nullptr, (DWORD)hr, 0, (LPWSTR)&msg, 0, nullptr);
    std::wstring out = FormatString(L"0x%08X", (unsigned)hr);
    if (len && msg) {
        std::wstring text(msg, len);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' '))
            text.pop_back();
        if (!text.empty()) out += L" — " + text;
    }
    if (msg) LocalFree(msg);
    return out;
}

void LogLine(const wchar_t* fmt, ...) {
    wchar_t buf[2048];
    va_list args;
    va_start(args, fmt);
    _vsnwprintf_s(buf, _countof(buf), _TRUNCATE, fmt, args);
    va_end(args);

    SYSTEMTIME st{};
    GetLocalTime(&st);

    std::lock_guard<std::mutex> lock(g_logMutex);
    FILE* f = nullptr;
    if (_wfopen_s(&f, LogPath().c_str(), L"a, ccs=UTF-8") == 0 && f) {
        fwprintf(f, L"[%04d-%02d-%02d %02d:%02d:%02d.%03d] %ls\n", st.wYear, st.wMonth,
                 st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
        fclose(f);
    }
}

std::wstring GetLocalAppDataDir() {
    PWSTR path = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &path)) && path) {
        dir = path;
        CoTaskMemFree(path);
    }
    if (!dir.empty()) {
        dir += L"\\EasyCapture";
        EnsureDirectory(dir);
    }
    return dir;
}

std::wstring GetVideosDir() {
    PWSTR path = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Videos, 0, nullptr, &path)) && path) {
        dir = path;
        CoTaskMemFree(path);
    }
    if (dir.empty()) {
        wchar_t buf[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH))
            dir = std::wstring(buf) + L"\\Videos";
    }
    dir += L"\\EasyCapture";
    return dir;
}

std::wstring GetProfileDir() {
    PWSTR path = nullptr;
    std::wstring dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &path)) && path) {
        dir = path;
        CoTaskMemFree(path);
    }
    if (dir.empty()) {
        wchar_t buf[MAX_PATH]{};
        if (GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH)) dir = buf;
    }
    return dir;
}

bool DirectoryWritable(const std::wstring& path) {
    if (path.empty() || !EnsureDirectory(path)) return false;
    // A unique probe name avoids collisions with another running instance (or a
    // scanner) that may still hold/delete the previous probe file.
    wchar_t suffix[64]{};
    swprintf_s(suffix, L"\\~ec_%lu_%016llx.tmp", GetCurrentProcessId(),
               (unsigned long long)GetTickCount64());
    std::wstring probe = path + suffix;
    HANDLE file = CreateFileW(probe.c_str(), GENERIC_WRITE,
                              FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE,
                              nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        // Windows Defender "Controlled folder access" or a similar policy may
        // block the probe; the caller falls back to another folder.
        LogLine(L"DirectoryWritable failed: %ls (err=%lu)", path.c_str(), GetLastError());
        return false;
    }
    CloseHandle(file);
    return true;
}

std::wstring GetDefaultRecordDir() {
    // Videos\EasyCapture is the natural place, but Windows Defender "Controlled
    // folder access" (and some policies) can block apps from creating files in
    // Videos. Fall back to the profile folder, then to LocalAppData. Creating the
    // folder is not enough: the policy may allow it and still deny file writes,
    // so every candidate is probed with a real write.
    std::wstring dir = GetVideosDir();
    if (DirectoryWritable(dir)) return dir;

    dir = GetProfileDir();
    if (!dir.empty()) {
        dir += L"\\EasyCapture";
        if (DirectoryWritable(dir)) return dir;
    }

    dir = GetLocalAppDataDir();
    if (!dir.empty()) {
        dir += L"\\Videos";
        if (DirectoryWritable(dir)) return dir;
    }
    return GetVideosDir();
}

bool EnsureDirectory(const std::wstring& path) {
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesW(path.c_str());
    if (attr != INVALID_FILE_ATTRIBUTES) {
        if (attr & FILE_ATTRIBUTE_DIRECTORY) return true;
        LogLine(L"EnsureDirectory: %ls exists but is not a directory", path.c_str());
        return false;
    }
    if (CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS)
        return true;
    DWORD firstError = GetLastError();
    // try to create intermediate directories
    size_t pos = path.find_last_of(L"\\/");
    if (pos != std::wstring::npos && pos > 2) {
        if (EnsureDirectory(path.substr(0, pos))) {
            if (CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS)
                return true;
        }
    }
    LogLine(L"EnsureDirectory failed: %ls (err=%lu, first=%lu)", path.c_str(),
            GetLastError(), firstError);
    return false;
}

std::wstring ExeDirectory() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring p(buf);
    size_t pos = p.find_last_of(L"\\/");
    return pos == std::wstring::npos ? L"." : p.substr(0, pos);
}

bool FileExists(const std::wstring& path) {
    DWORD attr = GetFileAttributesW(path.c_str());
    return attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

UINT64 FileSize(const std::wstring& path) {
    HANDLE h = CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE,
                           nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return 0;
    LARGE_INTEGER size{};
    GetFileSizeEx(h, &size);
    CloseHandle(h);
    return (UINT64)size.QuadPart;
}

} // namespace ec

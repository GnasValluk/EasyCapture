#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <objbase.h>

#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <atomic>
#include <thread>
#include <functional>
#include <cstdio>
#include <cstdarg>
#include <cmath>
#include <algorithm>
#include <chrono>

#include <wrl/client.h>
#include <wrl/implements.h>

#include <winrt/base.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>

using Microsoft::WRL::ComPtr;

#ifndef RETURN_IF_FAILED
#define RETURN_IF_FAILED(expr)        \
    do {                              \
        HRESULT _hr_ = (expr);        \
        if (FAILED(_hr_)) return _hr_; \
    } while (0)
#endif

namespace ec {

constexpr UINT kAudioSampleRate = 48000;
constexpr UINT kAudioChannels = 2;
constexpr UINT kAudioBitsPerSample = 16;

inline LONGLONG QpcTo100ns(LONGLONG qpc) {
    static const LONGLONG freq = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f.QuadPart;
    }();
    if (freq <= 0) return 0;
    return (LONGLONG)llround((double)qpc * 10000000.0 / (double)freq);
}

inline LONGLONG Now100ns() {
    LARGE_INTEGER c{};
    QueryPerformanceCounter(&c);
    return QpcTo100ns(c.QuadPart);
}

std::wstring FormatString(const wchar_t* fmt, ...);
std::wstring HResultToString(HRESULT hr);
void LogLine(const wchar_t* fmt, ...);
std::wstring GetLocalAppDataDir();
std::wstring GetVideosDir();
std::wstring GetProfileDir();
std::wstring GetDefaultRecordDir();
bool EnsureDirectory(const std::wstring& path);
bool DirectoryWritable(const std::wstring& path);
std::wstring ExeDirectory();
bool FileExists(const std::wstring& path);
UINT64 FileSize(const std::wstring& path);

} // namespace ec

#include "Log.h"

#include <Windows.h>
#include <ShlObj.h>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <share.h>
#include <string>

namespace
{
    std::mutex    g_lock;
    std::FILE*    g_file = nullptr;
    LARGE_INTEGER g_start{};
    LARGE_INTEGER g_freq{};
}

double Log::Now()
{
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return g_freq.QuadPart ? (now.QuadPart - g_start.QuadPart) * 1000.0 / g_freq.QuadPart : 0.0;
}

bool Log::Open()
{
    QueryPerformanceFrequency(&g_freq);
    QueryPerformanceCounter(&g_start);

    PWSTR docs = nullptr;
    std::wstring path;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents, 0, nullptr, &docs)))
        path = docs;
    CoTaskMemFree(docs);
    if (path.empty())
        return false;

    path += L"\\My Games\\Fallout4\\F4SE";
    SHCreateDirectoryExW(nullptr, path.c_str(), nullptr);
    // Keep the log of the run before this one: after a crash, people start the game again before they look.
    const std::wstring previous = path + L"\\F4NoLoadingScreens_previous.log";
    path += L"\\F4NoLoadingScreens.log";
    MoveFileExW(path.c_str(), previous.c_str(), MOVEFILE_REPLACE_EXISTING);
    g_file = _wfsopen(path.c_str(), L"w", _SH_DENYWR);
    return g_file != nullptr;
}

void Log::Line(const char* format, ...)
{
    if (!g_file)
        return;
    const double now = Now();
    std::lock_guard guard(g_lock);
    std::fprintf(g_file, "[%11.1f] [%5lu] ", now, GetCurrentThreadId());
    va_list args;
    va_start(args, format);
    std::vfprintf(g_file, format, args);
    va_end(args);
    std::fputc('\n', g_file);
    std::fflush(g_file);
}

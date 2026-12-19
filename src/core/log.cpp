#include "core/log.hpp"

#include <windows.h>

#include <cstdio>
#include <mutex>

namespace kt::log {
namespace {
std::mutex g_mutex;
FILE* g_file = nullptr;
std::wstring g_path;
}  // namespace

void open(const std::wstring& p) {
    std::lock_guard lock(g_mutex);
    if (g_file) std::fclose(g_file);
    g_path = p;
    g_file = _wfopen(p.c_str(), L"w");
}

void write(const char* level, const std::string& text) {
    SYSTEMTIME t;
    GetLocalTime(&t);
    char head[64];
    std::snprintf(head, sizeof(head), "%02u:%02u:%02u.%03u [%s] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
                  level);
    std::lock_guard lock(g_mutex);
    if (!g_file) return;
    std::fputs(head, g_file);
    std::fputs(text.c_str(), g_file);
    std::fputc('\n', g_file);
    std::fflush(g_file);
}

void close() {
    std::lock_guard lock(g_mutex);
    if (g_file) std::fclose(g_file);
    g_file = nullptr;
}

std::wstring path() {
    std::lock_guard lock(g_mutex);
    return g_path;
}

}  // namespace kt::log

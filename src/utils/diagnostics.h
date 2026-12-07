#pragma once

#include "../app_state.h"
#include <windows.h>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>

namespace sc2 {

// Local, bounded diagnostics for the background replay -> UI notification path.
inline void LogDiagnostic(const char* component, const std::string& message) {
    if (!AppState::Instance().enable_logging) return;
    static std::mutex mutex;
    std::lock_guard<std::mutex> lock(mutex);
    std::error_code ec;
    auto size = std::filesystem::file_size("overlay_diagnostics.log", ec);
    std::ofstream log("overlay_diagnostics.log",
        !ec && size > 1024 * 1024 ? std::ios::trunc : std::ios::app);
    SYSTEMTIME local{};
    GetLocalTime(&local);
    char timestamp[32];
    std::snprintf(timestamp, sizeof(timestamp), "%04hu-%02hu-%02hu %02hu:%02hu:%02hu",
                  local.wYear, local.wMonth, local.wDay, local.wHour, local.wMinute, local.wSecond);
    log << timestamp << " [" << component << "] " << message << '\n';
}

} // namespace sc2

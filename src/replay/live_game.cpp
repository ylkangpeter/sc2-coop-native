#include "live_game.h"
#include "replay_discovery.h"
#include "../utils/win32_utils.h"
#include <winhttp.h>
#include <nlohmann/json.hpp>
#include <memory>

namespace sc2 {
namespace {

std::string ReadGame() {
    using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Http session(WinHttpOpen(L"SC2 Coop", WINHTTP_ACCESS_TYPE_NO_PROXY, nullptr, nullptr, 0), WinHttpCloseHandle);
    if (!session || !WinHttpSetTimeouts(session.get(), 500, 500, 500, 500)) return {};
    Http connection(WinHttpConnect(session.get(), L"127.0.0.1", 6119, 0), WinHttpCloseHandle);
    if (!connection) return {};
    Http request(WinHttpOpenRequest(connection.get(), L"GET", L"/game", nullptr, nullptr, nullptr, 0), WinHttpCloseHandle);
    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects)) ||
        !WinHttpSendRequest(request.get(), nullptr, 0, nullptr, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) return {};
    std::string body;
    char buf[4096];
    DWORD size = 0;
    while (body.size() < 65536 && WinHttpReadData(request.get(), buf, sizeof(buf), &size)) {
        if (!size) return body;
        body.append(buf, size);
    }
    return {};
}

int64_t SessionStart(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return 0;
    FILETIME start{}, end{}, kernel{}, user{};
    bool ok = GetProcessTimes(process, &start, &end, &kernel, &user);
    CloseHandle(process);
    return ok ? ReplayEpochSeconds((int64_t(start.dwHighDateTime) << 32) | start.dwLowDateTime) : 0;
}

} // namespace

bool LiveGame::Started(const std::string& response) {
    const auto game = nlohmann::json::parse(response, nullptr, false);
    if (!game.is_object()) return false; // A failed poll must not re-arm the toast.
    if (!game.contains("isReplay") || game["isReplay"] != false ||
        !game.contains("players") || !game["players"].is_array() ||
        !game.contains("displayTime") || !game["displayTime"].is_number()) return false;

    std::array<std::string, 2> current;
    bool computer = false;
    for (const auto& p : game["players"]) {
        if (!p.is_object() || !p.contains("type")) continue;
        if (p["type"] == "computer") computer = true;
        if (p["type"] != "user") continue;
        if (!p.contains("id") || (p["id"] != 1 && p["id"] != 2) ||
            !p.contains("name") || !p["name"].is_string()) return false;
        if (p.contains("result") && p["result"] != "Undecided") {
            last_time = -1;
            return false;
        }
        current[p["id"].get<int>() - 1] = Win32Utils::CleanPlayerName(p["name"].get<std::string>());
    }
    if (!computer || current[0].empty() || current[1].empty()) return false;

    // Menus can retain the last game. Require the opening clock to advance.
    double time = game["displayTime"].get<double>();
    if (last_time < 0 || time < last_time || current != names) {
        names = current;
        announced = false;
        last_time = time;
        return false;
    }
    bool start = !announced && time > last_time && time > 0 && time <= 60;
    last_time = time;
    if (start) announced = true;
    return start;
}

PlayerRecord LiveGame::Poll() {
    HWND window = Win32Utils::FindStarCraftIIWindow();
    if (!window) {
        last_time = -1;
        return {};
    }
    if (!Started(ReadGame())) return {};
    return Database::Instance().LiveAllyHistory(names[0], names[1], SessionStart(window));
}

} // namespace sc2

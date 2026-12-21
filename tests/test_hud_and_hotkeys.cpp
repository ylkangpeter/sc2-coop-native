#include <iostream>
#include <cassert>
#include <ctime>
#include "../src/utils/win32_utils.h"
#include "../src/ui/hud/summary_overlay.h"
#include "../src/ui/hud/ally_toast.h"
#include "../src/utils/hotkey_manager.h"
#include "../src/replay/replay_watcher.h"
#include "../src/db/database.h"
#include "../src/app_state.h"

int main() {
    std::cout << "========================================\n";
    std::cout << "TEST: HUD Overlay, Hotkeys & Watcher\n";
    std::cout << "========================================\n";

    HINSTANCE hInstance = GetModuleHandleW(nullptr);

    // 1. Initialize Database
    std::remove("test_hud.db");
    bool db_ok = sc2::Database::Instance().Open("test_hud.db");
    assert(db_ok);

    // Insert mock matches
    sc2::ReplayRecord r1;
    r1.file_path = "C:\\Replays\\game1.SC2Replay";
    r1.file_mtime = 2;
    r1.map_name = "Dead of Night";
    r1.result = "Victory";
    r1.difficulty = "Brutal+1";
    r1.form_length = "18:49";
    r1.duration_seconds = 1129;
    r1.p1.name = "MyPlayer";
    r1.p1.commander = "Stukov";
    r1.p1.prestige = 0;
    r1.p1.apm = 145;
    r1.p1.kills = 1200;
    r1.p2.name = "AllyPro";
    r1.p2.commander = "Karax";
    r1.p2.prestige = 0;
    r1.p2.apm = 95;
    r1.p2.kills = 650;
    r1.mutators = { "Speed Freaks", "Mag-nificent" };
    sc2::Database::Instance().SaveReplay(r1);

    sc2::ReplayRecord r2 = r1;
    r2.file_path = "C:\\Replays\\game2.SC2Replay";
    r2.file_mtime = 1;
    r2.map_name = "Void Thrashing";
    r2.result = "Defeat";
    r2.form_length = "12:10";
    r2.duration_seconds = 730;
    sc2::Database::Instance().SaveReplay(r2);

    std::cout << "[OK] Saved sample matches to database.\n";

    // 2. Test Summary Overlay
    auto& summary = sc2::SummaryOverlay::Instance();
    summary.Init(hInstance);
    std::cout << "[OK] SummaryOverlay initialized.\n";

    summary.ShowMatch(r1, true, 5.0f);
    assert(summary.IsActive());
    std::cout << "[OK] SummaryOverlay::ShowMatch active.\n";

    // Selecting an older match directly must preserve the newer history entry.
    summary.ShowMatch(r2);
    summary.ShowNext();
    summary.ToggleMatch(r1);
    summary.Update(1.0f);
    assert(!summary.IsActive()); // Toggling the currently shown match dismissed it.

    summary.ShowMatch(r1);
    summary.ShowPrevious();
    summary.ToggleMatch(r2);
    summary.Update(1.0f);
    assert(!summary.IsActive());
    summary.ShowMatch(r1);

    // Test timer update
    for (int i = 0; i < 5; ++i) {
        summary.Update(10.0f);
    }
    assert(!summary.IsActive());
    std::cout << "[OK] SummaryOverlay auto-dismissed on timer expiration.\n";

    summary.Shutdown();
    std::cout << "[OK] SummaryOverlay shutdown successfully.\n";

    // 3. Test Ally Toast Window
    auto& toast = sc2::AllyToastWindow::Instance();
    toast.Init(hInstance);
    std::cout << "[OK] AllyToastWindow initialized.\n";

    auto ally_replay = r1;
    ally_replay.p2.name = "AllyPro";
    ally_replay.p2.handle = "5-S2-1-567890";
    toast.ShowAllyInfo(ally_replay, 5.0f);
    assert(toast.IsActive());
    std::cout << "[OK] AllyToastWindow::ShowAllyInfo active.\n";

    toast.Update(6.0f);
    assert(!toast.IsActive());
    std::cout << "[OK] AllyToastWindow auto-dismissed on timer expiration.\n";

    auto history = sc2::Database::Instance().LiveAllyHistory("MyPlayer", "AllyPro", 0);
    assert(history.total_games == 2 && history.winrate == 50);
    history.last_played_mtime = std::time(nullptr) - 90000;
    history.note = "Test note";
    toast.ShowLiveAlly(history);
    assert(toast.IsActive());
    HWND window = FindWindowExW(nullptr, nullptr, L"SC2AllyToastClass", nullptr);
    while (window && GetWindowThreadProcessId(window, nullptr) != GetCurrentThreadId())
        window = FindWindowExW(nullptr, window, L"SC2AllyToastClass", nullptr);
    RECT toast_rect{};
    assert(window && GetWindowRect(window, &toast_rect));
    HWND game = sc2::Win32Utils::FindStarCraftIIWindow();
    MONITORINFO monitor{sizeof(monitor)};
    assert(GetMonitorInfoW(MonitorFromWindow(game, MONITOR_DEFAULTTOPRIMARY), &monitor));
    RECT area = monitor.rcMonitor;
    if (game && !IsIconic(game)) {
        RECT client{}, visible{};
        GetClientRect(game, &client);
        MapWindowPoints(game, nullptr, reinterpret_cast<POINT*>(&client), 2);
        if (IntersectRect(&visible, &client, &area)) area = visible;
    }
    const int center_x = (toast_rect.left + toast_rect.right) / 2 - area.left;
    const int center_y = (toast_rect.top + toast_rect.bottom) / 2 - area.top;
    assert(std::abs(center_x - (area.right - area.left) / 2) <= 1);
    assert(std::abs(center_y - (area.bottom - area.top) / 3) <= 1);
    std::cout << "[OK] Toast " << toast_rect.right - toast_rect.left << "x" << toast_rect.bottom - toast_rect.top
              << " centered at " << center_x << "," << center_y << " in "
              << area.right - area.left << "x" << area.bottom - area.top << "\n";
    toast.Update(sc2::AppState::Instance().hud_duration_seconds + 1.0f);
    assert(!toast.IsActive());
    toast.Shutdown();
    std::cout << "[OK] AllyToastWindow shutdown successfully.\n";

    // 4. Test Hotkey Manager
    HWND hDummy = CreateWindowExW(0, L"STATIC", L"test", 0, 0, 0, 0, 0, HWND_MESSAGE, nullptr, hInstance, nullptr);
    auto& hk = sc2::HotkeyManager::Instance();
    // Test registration independently of a running production instance.
    auto& app = sc2::AppState::Instance();
    app.hotkey_summary_mod = MOD_CONTROL | MOD_ALT | MOD_SHIFT;
    app.hotkey_summary_vk = VK_F24;
    app.hotkey_ally_enabled = false;
    app.hotkey_nav_enabled = false;
    hk.Init(hDummy);

    bool toggle_called = false;
    hk.SetCallback(sc2::HotkeyAction::ToggleSummary, [&]() {
        toggle_called = true;
    });

    hk.OnHotkey(2001); // HOTKEY_SUMMARY_ID
    assert(toggle_called);
    std::cout << "[OK] Hotkey callback successfully triggered.\n";
    hk.Shutdown();
    DestroyWindow(hDummy);

    // 5. Test Replay Watcher lifecycle
    auto& watcher = sc2::ReplayWatcher::Instance();
    bool watcher_cb_bound = false;
    watcher.SetOnNewMatchCallback([&](const sc2::ReplayRecord&, bool) {
        watcher_cb_bound = true;
    });
    watcher.Start();
    assert(watcher.IsRunning());
    std::cout << "[OK] ReplayWatcher started running.\n";
    watcher.Stop();
    assert(!watcher.IsRunning());
    std::cout << "[OK] ReplayWatcher stopped cleanly.\n";

    sc2::Database::Instance().Close();
    std::remove("test_hud.db");

    std::cout << "\n>>> ALL HUD, OVERLAY & HOTKEY TESTS PASSED 100%! <<<\n";
    return 0;
}

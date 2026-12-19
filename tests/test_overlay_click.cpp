#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>
#include <windows.h>
#include <backends/imgui_impl_win32.h>
#include "../src/ui/hud/summary_overlay.h"
#include "../src/db/database.h"
#include "../src/app_state.h"
#include "../src/utils/win32_utils.h"

static void CheckSlide(sc2::SummaryOverlay& overlay, HMONITOR target, const sc2::ReplayRecord& record) {
    MONITORINFO info{sizeof(info)};
    assert(GetMonitorInfoW(target, &info));
    RECT dock = info.rcMonitor;
    dock.left = std::max(dock.left, dock.right - (dock.bottom - dock.top));
    HWND hwnd = overlay.GetHwnd();
    auto checkFrame = [&]() {
        RECT frame{};
        assert(IsWindowVisible(hwnd) && GetWindowRect(hwnd, &frame));
        assert(frame.top == dock.top && frame.bottom == dock.bottom);
        assert(frame.right == dock.right && frame.left >= dock.left && frame.left < frame.right);
        return frame.left;
    };

    overlay.ShowMatch(record, false, 1.0f);
    LONG left = checkFrame();
    assert(left > dock.left);
    for (int i = 0; i < 22; ++i) {
        overlay.Update(1.0f / 60);
        LONG next = checkFrame();
        assert(next <= left);
        left = next;
    }
    assert(left == dock.left);

    overlay.Toggle(); // Summary hotkey
    overlay.Update(0.1f);
    LONG turningPoint = checkFrame();
    assert(turningPoint > dock.left);
    overlay.Toggle(); // Reverse before the slide finishes
    assert(checkFrame() == turningPoint);
    overlay.Update(0.4f);
    assert(checkFrame() == dock.left);

    for (bool timeout : {false, true}) {
        if (timeout) {
            overlay.ShowMatch(record, false, 1.0f);
            overlay.Update(0.4f);
            overlay.Update(1.1f);
        } else {
            overlay.Toggle();
        }
        left = checkFrame();
        for (int i = 0; i < 17; ++i) {
            overlay.Update(1.0f / 60);
            LONG next = checkFrame();
            assert(next >= left);
            left = next;
        }
        assert(left > dock.left);
        overlay.Update(0.1f);
        assert(!overlay.IsActive() && !IsWindowVisible(hwnd));
    }
    std::cout << "Checked summary slide on monitor [" << info.rcMonitor.left
              << ", " << info.rcMonitor.right << ")\n";
}

static BOOL CALLBACK CollectMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data) {
    reinterpret_cast<std::vector<HMONITOR>*>(data)->push_back(monitor);
    return TRUE;
}

int main() {
    ImGui_ImplWin32_EnableDpiAwareness();
    std::cout << "Testing overlay click...\n";
    HINSTANCE hInstance = GetModuleHandleW(nullptr);

    sc2::Database::Instance().Open("test_click.db");

    sc2::ReplayRecord r;
    r.file_path = "C:\\test.SC2Replay";
    r.map_name = "Dead of Night";
    r.result = "Victory";
    r.p1.name = "P1";
    r.p2.name = "P2";
    sc2::Database::Instance().SaveReplay(r);

    auto& overlay = sc2::SummaryOverlay::Instance();
    overlay.Init(hInstance);
    // Exercise the real game-window lookup without moving a running game.
    if (HWND game = sc2::Win32Utils::FindStarCraftIIWindow()) {
        CheckSlide(overlay, MonitorFromWindow(game, MONITOR_DEFAULTTOPRIMARY), r);
    } else {
        std::vector<HMONITOR> monitors;
        assert(EnumDisplayMonitors(nullptr, nullptr, CollectMonitor, reinterpret_cast<LPARAM>(&monitors)));
        assert(!monitors.empty());
        for (HMONITOR target : monitors) {
            MONITORINFO info{sizeof(info)};
            assert(GetMonitorInfoW(target, &info));
            HWND stub = CreateWindowW(L"STATIC", L"StarCraft II", WS_POPUP,
                info.rcMonitor.left, info.rcMonitor.top, 100, 100, nullptr, nullptr, hInstance, nullptr);
            assert(stub && sc2::Win32Utils::FindStarCraftIIWindow() == stub);
            CheckSlide(overlay, target, r);
            DestroyWindow(stub);
        }
    }
    overlay.ShowLatest();
    overlay.Update(0.5f);

    HWND hwnd = overlay.GetHwnd();
    std::cout << "Found hwnd: " << hwnd << "\n";
    assert(hwnd);
    RECT bounds{};
    assert(GetWindowRect(hwnd, &bounds));
    MONITORINFO monitor{sizeof(monitor)};
    assert(GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor));
    RECT expected = monitor.rcMonitor;
    expected.left = std::max(expected.left, expected.right - (expected.bottom - expected.top));
    assert(EqualRect(&bounds, &expected));

    if (hwnd) {
        // Send click at center of window (300, 100)
        std::cout << "Sending WM_LBUTTONDOWN at (300, 100)...\n";
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(300, 100));
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(300, 100));

        // Send click on Prev button (50, 200)
        std::cout << "Sending WM_LBUTTONDOWN at (50, 200) [Prev button]...\n";
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(50, 200));
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(50, 200));

        // Send click on Pin button (550, 200)
        std::cout << "Sending WM_LBUTTONDOWN at (550, 200) [Pin button]...\n";
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(550, 200));
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(550, 200));

        // Send click on Close button (650, 200)
        std::cout << "Sending WM_LBUTTONDOWN at (650, 200) [Close button]...\n";
        SendMessageW(hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(650, 200));
        SendMessageW(hwnd, WM_LBUTTONUP, 0, MAKELPARAM(650, 200));
    }

    overlay.Shutdown();
    sc2::Database::Instance().Close();
    std::remove("test_click.db");
    std::cout << "Overlay click test finished successfully!\n";
    return 0;
}

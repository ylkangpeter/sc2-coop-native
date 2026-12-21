#include "ally_toast.h"
#include "../../db/database.h"
#include "../../replay/player_identity.h"
#include "../../app_state.h"
#include "../../utils/win32_utils.h"
#include "../../i18n/i18n.h"
#include "../../utils/hotkey_manager.h"
#include <backends/imgui_impl_win32.h>

#include <algorithm>
#include <ctime>

namespace sc2 {

static inline std::wstring ToWide(const std::string& str) {
    return Win32Utils::Utf8ToWide(str);
}

LRESULT CALLBACK AllyToastWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_NCHITTEST:
            return HTTRANSPARENT; // Click through
        case WM_DESTROY:
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

AllyToastWindow& AllyToastWindow::Instance() {
    static AllyToastWindow instance;
    return instance;
}

void AllyToastWindow::Init(HINSTANCE hInstance) {
    m_hInstance = hInstance;

    WNDCLASSEXW wc = {
        sizeof(wc),
        CS_CLASSDC,
        WndProc,
        0L, 0L,
        hInstance,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        L"SC2AllyToastClass",
        nullptr
    };
    RegisterClassExW(&wc);

    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW,
        wc.lpszClassName,
        L"SC2 Ally Info",
        WS_POPUP,
        0, 0, 520, 72,
        nullptr, nullptr, hInstance, nullptr
    );
}

void AllyToastWindow::Shutdown() {
    Hide();
    if (m_hwnd) {
        SetWindowPos(m_hwnd, nullptr, -10000, -10000, 0, 0,
                     SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_hInstance) {
        UnregisterClassW(L"SC2AllyToastClass", m_hInstance);
        m_hInstance = nullptr;
    }
}

std::string AllyToastWindow::FormatLastPlayed(int64_t played, int64_t now) {
    if (played <= 0 || now < played) return {};
    const bool zh = I18n::IsChinese();
    int64_t remaining = now - played;
    if (remaining < 60) return zh ? "上次合作  刚刚" : "Last played together  Just now";

    std::string age;
    auto unit = [&](int seconds, const char* cn, const char* en) {
        const auto count = remaining / seconds;
        remaining %= seconds;
        if (!count) return;
        if (!age.empty()) age += " ";
        age += std::to_string(count);
        age += zh ? cn : en;
    };
    unit(31557600, "年", "y");
    unit(86400, "天", "d");
    unit(3600, "小时", "h");
    unit(60, "分钟", "m");
    return zh ? "上次合作  " + age + "前" : "Last played together  " + age + " ago";
}

void AllyToastWindow::ShowAllyInfo(const ReplayRecord& replay, float duration) {
    const auto& ally = AppState::Instance().ReplayAlly(replay);
    if (ally.name.empty()) return;

    m_scope = replay.region;
    m_last_played = 0;
    m_ally_name = Win32Utils::CleanPlayerName(ally.name);
    const auto player_key = ReplayPlayerKey(replay.region, ally.name, ally.handle);
    auto& db = Database::Instance();
    int count = 0;
    const auto players = db.QueryPlayers("", "total_games", false, 1, 0, count, player_key);
    if (!players.empty()) {
        const auto& player = players.front();
        m_last_played = player.last_played_mtime;
        m_total_games = player.total_games;
        m_winrate = player.winrate;
        m_apm = player.median_apm;
        m_note = player.note;
    } else {
        m_total_games = 0;
        m_winrate = 0.0;
        m_apm = 0;
        m_note = db.GetPlayerNote(ally.name, player_key);
    }

    m_remaining_time = duration > 0.0f ? duration : (float)AppState::Instance().hud_duration_seconds;
    m_active = true;

    Render();
    HotkeyManager::Instance().UpdateContext();
}

void AllyToastWindow::ShowLiveAlly(const PlayerRecord& player) {
    m_last_played = player.last_played_mtime;
    m_ally_name = player.name;
    m_scope = (player.region.empty() ? std::string(TR("All regions")) : player.region) +
              "  /  " + TR("Name match");
    m_note = player.note;
    m_total_games = player.total_games;
    m_winrate = player.winrate;
    m_apm = player.median_apm;
    m_remaining_time = (float)AppState::Instance().hud_duration_seconds;
    m_active = true;
    Render();
    HotkeyManager::Instance().UpdateContext();
}

void AllyToastWindow::ShowTestToast() {
    m_scope = "CN";
    m_last_played = std::time(nullptr) - 183300;
    m_ally_name = "KerriganPro";
    m_note = "Expert with Omega Worms & Mastery 90";
    m_total_games = 18;
    m_winrate = 88.9;
    m_apm = 175;
    m_remaining_time = (float)AppState::Instance().hud_duration_seconds;
    m_active = true;
    Render();
    HotkeyManager::Instance().UpdateContext();
}

void AllyToastWindow::Hide() {
    m_active = false;
    HotkeyManager::Instance().UpdateContext();
    if (m_hwnd) {
        SetWindowPos(m_hwnd, nullptr, -10000, -10000, 0, 0,
                     SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        ShowWindow(m_hwnd, SW_HIDE);
    }
}

void AllyToastWindow::Toggle() {
    if (m_active) {
        Hide();
        return;
    }
    int total = 0;
    const auto replays = Database::Instance().QueryReplays("", 1, 0, total);
    if (!replays.empty() && !AppState::Instance().ReplayAlly(replays.front()).name.empty()) {
        ShowAllyInfo(replays.front());
    } else {
        ShowTestToast();
    }
}

void AllyToastWindow::Refresh() {
    if (m_active) Render();
}

void AllyToastWindow::Update(float delta_time) {
    if (!m_active) return;
    m_remaining_time -= delta_time;
    if (m_remaining_time <= 0.0f) {
        Hide();
    }
}

void AllyToastWindow::Render() {
    if (!m_hwnd) return;

    HWND sc2_hwnd = Win32Utils::FindStarCraftIIWindow();
    HMONITOR hMon = MonitorFromWindow(sc2_hwnd ? sc2_hwnd : GetDesktopWindow(), MONITOR_DEFAULTTONEAREST);
    float dpi_scale = ImGui_ImplWin32_GetDpiScaleForMonitor(hMon);
    if (dpi_scale <= 0.0f) dpi_scale = 1.0f;

    MONITORINFO mi = { sizeof(mi) };
    GetMonitorInfoW(hMon, &mi);
    // Anchor to the playable area, including when SC2 is in a window.
    RECT area = mi.rcMonitor;
    RECT client{};
    POINT origin{};
    if (sc2_hwnd && !IsIconic(sc2_hwnd) && GetClientRect(sc2_hwnd, &client) &&
        client.right > 0 && client.bottom > 0 && ClientToScreen(sc2_hwnd, &origin)) {
        OffsetRect(&client, origin.x, origin.y);
        RECT visible{};
        if (IntersectRect(&visible, &client, &mi.rcMonitor)) area = visible;
    }
    const int area_w = area.right - area.left;
    const int area_h = area.bottom - area.top;
    const auto last = FormatLastPlayed(m_last_played, std::time(nullptr));
    dpi_scale = std::min({dpi_scale, area_w / 980.0f, area_h / 720.0f});
    const int width = int(940 * dpi_scale);
    const int height = int((132 + (last.empty() ? 0 : 48) + (m_note.empty() ? 0 : 42)) * dpi_scale);

    int win_x = area.left + (area_w - width) / 2;
    int win_y = area.top + area_h / 3 - height / 2;

    HDC hdcScreen = GetDC(nullptr);
    if (!hdcScreen) return;

    HDC hdcMem = CreateCompatibleDC(hdcScreen);
    if (!hdcMem) {
        ReleaseDC(nullptr, hdcScreen);
        return;
    }

    BITMAPINFO bmi = {};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = width;
    bmi.bmiHeader.biHeight = -height;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pBits = nullptr;
    HBITMAP hBitmap = CreateDIBSection(hdcMem, &bmi, DIB_RGB_COLORS, &pBits, nullptr, 0);
    if (!hBitmap || !pBits) {
        if (hBitmap) DeleteObject(hBitmap);
        DeleteDC(hdcMem);
        ReleaseDC(nullptr, hdcScreen);
        return;
    }
    HGDIOBJ hOldBmp = SelectObject(hdcMem, hBitmap);

    // 1. Dark Glass Background
    uint32_t* pixels = (uint32_t*)pBits;
    const auto& state = AppState::Instance();
    const int opacity_percent = std::clamp(state.toast_opacity_percent, 0, 100);
    const uint8_t alpha = static_cast<uint8_t>((255 * opacity_percent + 50) / 100);
    uint8_t r_bg = 4, g_bg = 12, b_bg = 26;
    uint32_t premul_bg = (alpha << 24) |
                         ((uint8_t)((r_bg * alpha) / 255) << 16) |
                         ((uint8_t)((g_bg * alpha) / 255) << 8) |
                         ((uint8_t)((b_bg * alpha) / 255));

    const uint8_t border_alpha = state.toast_show_border ? alpha : 0;
    uint8_t br = 45, bg = 245, bb = 202;
    uint32_t premul_border = (border_alpha << 24) |
                             ((uint8_t)((br * border_alpha) / 255) << 16) |
                             ((uint8_t)((bg * border_alpha) / 255) << 8) |
                             ((uint8_t)((bb * border_alpha) / 255));

    const int edge = std::max(2, int(3 * dpi_scale));
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            bool is_border = state.toast_show_border &&
                             (x < edge || x >= width - edge || y < edge || y >= height - edge);
            pixels[y * width + x] = is_border ? premul_border : premul_bg;
        }
    }

    SetBkMode(hdcMem, TRANSPARENT);

    auto font = [&](int size, int weight) {
        return CreateFontW(-int(size * dpi_scale), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           ANTIALIASED_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Microsoft YaHei");
    };
    HFONT hFontBold = font(40, FW_BOLD);
    HFONT hFontSmall = font(26, FW_BOLD);
    HGDIOBJ hOldFont = SelectObject(hdcMem, hFontBold);
    auto line = [&](const std::wstring& text, int top, int bottom, COLORREF color, int right = 22,
                    UINT align = DT_LEFT) {
        RECT area = { LONG(22 * dpi_scale), LONG(top * dpi_scale),
                      width - LONG(right * dpi_scale), LONG(bottom * dpi_scale) };
        SetTextColor(hdcMem, color);
        DrawTextW(hdcMem, text.c_str(), -1, &area,
                  DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS | DT_NOPREFIX | align);
    };
    line(ToWide(TR("ALLY: ")) + ToWide(m_ally_name), 6, 65, RGB(90, 255, 218), 315);
    if (m_total_games > 0) {
        wchar_t stats[160];
        auto fmt = ToWide(TR("Ally_Toast_Stats_Format"));
        swprintf_s(stats, fmt.c_str(), m_total_games, m_winrate, m_apm);
        line(stats, 65, 123, RGB(255, 222, 85));
    } else {
        line(ToWide(TR("New Ally (0 previous matches)")), 65, 123, RGB(255, 222, 85));
    }
    SelectObject(hdcMem, hFontSmall);
    line(ToWide(m_scope), 6, 65, RGB(205, 232, 255), 22, DT_RIGHT);
    int next_y = 123;
    if (!last.empty()) {
        line(ToWide(last), next_y, next_y + 48, RGB(255, 255, 255));
        next_y += 48;
    }
    if (!m_note.empty())
        line(ToWide(TR("Note: ")) + ToWide(m_note), next_y, next_y + 42, RGB(205, 232, 255));

    GdiFlush();
    // Restore alpha on GDI text pixels and apply the user-selected toast opacity.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint32_t val = pixels[y * width + x];
            if ((val & 0xFF000000) == 0 && (val & 0x00FFFFFF) != 0) {
                const uint8_t r = static_cast<uint8_t>((val >> 16) & 0xFF);
                const uint8_t g = static_cast<uint8_t>((val >> 8) & 0xFF);
                const uint8_t b = static_cast<uint8_t>(val & 0xFF);
                pixels[y * width + x] = (static_cast<uint32_t>(alpha) << 24) |
                                         (static_cast<uint32_t>((r * alpha + 127) / 255) << 16) |
                                         (static_cast<uint32_t>((g * alpha + 127) / 255) << 8) |
                                         static_cast<uint32_t>((b * alpha + 127) / 255);
            }
        }
    }

    POINT ptPos = { win_x, win_y };
    SIZE sizeWnd = { width, height };
    POINT ptSrc = { 0, 0 };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };

    SetWindowPos(m_hwnd, HWND_TOPMOST, win_x, win_y, width, height,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);

    UpdateLayeredWindow(m_hwnd, hdcScreen, &ptPos, &sizeWnd, hdcMem, &ptSrc, 0, &blend, ULW_ALPHA);
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);

    if (hOldFont) {
        SelectObject(hdcMem, hOldFont);
    }
    if (hFontBold) DeleteObject(hFontBold);
    if (hFontSmall) DeleteObject(hFontSmall);
    SelectObject(hdcMem, hOldBmp);
    DeleteObject(hBitmap);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
}

} // namespace sc2

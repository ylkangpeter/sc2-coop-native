#include "summary_overlay.h"
#include "summary_overlay_render.h"
#include "../../db/database.h"
#include "../../app_state.h"
#include "../../utils/win32_utils.h"
#include "../../utils/diagnostics.h"
#include "../../replay/replay_summary_cache.h"
#include "../../i18n/i18n.h"
#include "../../utils/hotkey_manager.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cmath>

namespace sc2 {

static constexpr UINT WM_REFRESH_OVERLAY_TOPMOST = WM_APP + 1;

static inline std::wstring ToWide(const std::string& str) {
    return Win32Utils::Utf8ToWide(str);
}

static RECT GetSummaryOverlayRect() {
    const HWND game = Win32Utils::FindStarCraftIIWindow();
    const HMONITOR monitor = MonitorFromWindow(game, MONITOR_DEFAULTTOPRIMARY);
    MONITORINFO info = {sizeof(info)};
    GetMonitorInfoW(monitor, &info);
    RECT bounds = info.rcMonitor;
    // Keep the overlay docked to the right and no wider than it is tall.
    const LONG height = bounds.bottom - bounds.top;
    bounds.left = std::max(bounds.left, bounds.right - height);
    return bounds;
}

LRESULT CALLBACK SummaryOverlay::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_REFRESH_OVERLAY_TOPMOST:
            SummaryOverlay::Instance().m_topmost_message_pending = false;
            SummaryOverlay::Instance().EnsureTopmost(true);
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                SummaryOverlay::Instance().Hide();
                return 0;
            }
            break;
        case WM_DESTROY:
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

SummaryOverlay& SummaryOverlay::Instance() {
    static SummaryOverlay instance;
    return instance;
}

void SummaryOverlay::Init(HINSTANCE hInstance) {
    m_hInstance = hInstance;

    // Load Eurostile font from assets folder relative to executable or current directory
    wchar_t exe_path[MAX_PATH] = { 0 };
    GetModuleFileNameW(nullptr, exe_path, MAX_PATH);
    std::wstring font_path = exe_path;
    auto pos = font_path.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        m_font_path = font_path.substr(0, pos + 1) + L"assets\\Eurostile-Reg.otf";
        AddFontResourceExW(m_font_path.c_str(), FR_PRIVATE, nullptr);
    }
    AddFontResourceExW(L"assets\\Eurostile-Reg.otf", FR_PRIVATE, nullptr);

    WNDCLASSEXW wc = {
        sizeof(wc),
        CS_HREDRAW | CS_VREDRAW,
        WndProc,
        0L, 0L,
        hInstance,
        nullptr,
        LoadCursor(nullptr, IDC_ARROW),
        nullptr,
        nullptr,
        L"SC2SummaryOverlayClass",
        nullptr
    };
    RegisterClassExW(&wc);

    const RECT bounds = GetSummaryOverlayRect();
    m_hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName,
        L"SC2 Match Summary Overlay",
        WS_POPUP,
        bounds.right, bounds.top, bounds.right - bounds.left, bounds.bottom - bounds.top,
        nullptr, nullptr, hInstance, nullptr
    );
    if (!m_hwnd) {
        LogDiagnostic("summary", "CreateWindowEx failed; error=" + std::to_string(GetLastError()));
    }
}

void SummaryOverlay::Shutdown() {
    StopForegroundWatch();
    m_anim_state = OverlayAnimState::Hidden;
    m_anim_t = 0.0f;
    if (!m_font_path.empty()) {
        RemoveFontResourceExW(m_font_path.c_str(), FR_PRIVATE, nullptr);
        m_font_path.clear();
    }
    RemoveFontResourceExW(L"assets\\Eurostile-Reg.otf", FR_PRIVATE, nullptr);
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
    if (m_hInstance) {
        UnregisterClassW(L"SC2SummaryOverlayClass", m_hInstance);
        m_hInstance = nullptr;
    }
    HotkeyManager::Instance().UpdateContext();
}

void SummaryOverlay::ShowMatch(const ReplayRecord& rec, bool is_best_time, float duration, bool live) {
    m_live = live;
    auto& state = AppState::Instance();
    m_show_session = live && state.hud_show_session;
    m_session_wins = state.session_wins;
    m_session_games = state.session_games;
    m_random_commander = live ? state.session_random_commander : "";
    m_random_prestige = live ? state.session_random_prestige : "";
    m_current_record = rec;
    m_is_best_time = is_best_time;
    m_total_duration = duration > 0.0f ? duration : (float)AppState::Instance().hud_duration_seconds;
    m_remaining_time = m_total_duration;

    // Details are intentionally loaded separately from the history list. Prefer the
    // compact database cache, then fall back to parsing the original replay.
    auto& db = Database::Instance();
    if (!m_current_record.file_path.empty()) {
        try {
            LoadSummaryDetails(m_current_record, db);
        } catch (const std::exception& e) {
            std::cerr << "SummaryOverlay fallback parse error: " << e.what() << "\n";
        }
    }

    // Order the HUD by replay owner while keeping tracker and database slots in their original order.
    const std::filesystem::path replay_path(ToWide(m_current_record.file_path));
    auto is_in_path = [&](const PlayerInfo& player) {
        return !player.handle.empty() &&
            std::find(replay_path.begin(), replay_path.end(), ToWide(player.handle)) != replay_path.end();
    };
    const auto& first = m_current_record.p1;
    const auto& second = m_current_record.p2;
    const bool first_in_path = is_in_path(first);
    const bool second_in_path = is_in_path(second);
    if (!first_in_path && (second_in_path ||
            (state.HasUserHandle(second.handle) && !state.HasUserHandle(first.handle)))) {
        std::swap(m_current_record.p1, m_current_record.p2);
        std::swap(m_current_record.p1_series, m_current_record.p2_series);
    }

    auto find_current = [&] {
        return std::find_if(m_cached_recent.begin(), m_cached_recent.end(), [&](const ReplayRecord& entry) {
            return entry.file_path == m_current_record.file_path;
        });
    };
    auto found = find_current();
    if (found == m_cached_recent.end()) {
        int total = 0;
        m_cached_recent = db.QueryReplays("", 30, 0, total);
        found = find_current();
    }
    m_browse_index = found == m_cached_recent.end() ? -1 : static_cast<int>(found - m_cached_recent.begin());

    // Start slide-in animation from right edge
    m_anim_state = OverlayAnimState::SlidingIn;
    // If it was already partially in, keep current m_anim_t
    if (m_anim_t <= 0.0f) m_anim_t = 0.01f;

    Render();
    UpdatePosition(true);
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    m_topmost_check_elapsed = 0.0f;
    StartForegroundWatch();
    HotkeyManager::Instance().UpdateContext();
    LogDiagnostic("summary", "show requested; visible=" + std::to_string(IsWindowVisible(m_hwnd)) +
        "; duration=" + std::to_string(m_total_duration));
}

void SummaryOverlay::ShowLatest() {
    int total = 0;
    auto list = Database::Instance().QueryReplays("", 30, 0, total);
    if (!list.empty()) {
        m_cached_recent = list;
        m_browse_index = 0;
        ShowMatch(m_cached_recent[0], false, (float)AppState::Instance().hud_duration_seconds);
    } else {
        ShowPreview();
    }
}

void SummaryOverlay::ShowPreview() {
        ReplayRecord demo;
        demo.result = "Victory";
        demo.map_name = "Dead of Night";
        demo.form_length = "22:15";
        demo.difficulty = "Hard";
        demo.ally_difficulty = "Brutal";
        demo.is_custom_mutation = true;
        demo.mutators = {"Avenger", "Black Death", "Void Rifts"};
        demo.game_date = "2026-11-23 18:42";
        demo.bonus_earned = 1;
        demo.bonus_total = 1;
        demo.p1.name = "Player 1";
        demo.p1.commander = "Raynor";
        demo.p1.commander_level = 15;
        demo.p1.commander_mastery_level = 523;
        demo.p1.prestige = 1;
        demo.p1.prestige_name = "Backwater Sheriff";
        demo.p1.apm = 165;
        demo.p1.kills = 480;
        demo.p1.masteries = { 30, 0, 0, 30, 30, 0 };
        demo.p1.contributions = {{"MULE", 20}, {"voidrifts", 3}, {"propagators", 2}, {"killbots", 4}};
        demo.p1.units = {
            { "Marine", 85, 20, 260, 0.54f },
            { "Firebat", 24, 4, 140, 0.29f },
            { "Medic", 18, 2, 0, 0.0f }
        };
        demo.p2.name = "Player 2";
        demo.p2.commander = "Tychus";
        demo.p2.commander_level = 12;
        demo.p2.commander_mastery_level = 0;
        demo.p2.prestige = 0;
        demo.p2.prestige_name = "Legendary Outlaw";
        demo.p2.apm = 142;
        demo.p2.kills = 320;
        demo.p2.masteries = { 30, 0, 30, 0, 30, 0 };
        demo.p2.contributions = {{"TychusCoop", 0}, {"TychusReaper", 0}, {"TychusMedic", 0}, {"TychusWarhound", 0}, {"deadofnight", 17}};
        demo.p2.units = {
            { "Tychus", 1, 0, 180, 0.56f },
            { "Sirius", 1, 0, 110, 0.34f },
            { "Nikara", 1, 0, 30, 0.10f }
        };
        demo.enemy_comp = "Swarm Hosts & Mutalisks";
        demo.amon_units = {
            { "Infested Terran", 400, 350, 350, 0.44f },
            { "Aberration", 50, 45, 45, 0.22f },
            { "Choker", 35, 30, 30, 0.15f }
        };
        demo.duration_seconds = 1335;
        for (int t = 0; t <= 1335; t += 30) {
            float frac = (float)t / 1335.0f;
            demo.p1_series.time_stamps.push_back((float)t);
            demo.p1_series.army_value.push_back(frac * 4200.0f);
            demo.p1_series.supply_used.push_back(frac * 160.0f);
            demo.p1_series.kill_count.push_back(frac * 480.0f);
            demo.p1_series.collection_rate.push_back(800.0f + frac * 1200.0f);

            demo.p2_series.time_stamps.push_back((float)t);
            demo.p2_series.army_value.push_back(frac * 3600.0f);
            demo.p2_series.supply_used.push_back(frac * 140.0f);
            demo.p2_series.kill_count.push_back(frac * 320.0f);
            demo.p2_series.collection_rate.push_back(700.0f + frac * 1000.0f);
        }
        ShowMatch(demo, true, (float)AppState::Instance().hud_duration_seconds);
}

void SummaryOverlay::ShowPrevious() {
    if (m_cached_recent.empty()) {
        int total = 0;
        m_cached_recent = Database::Instance().QueryReplays("", 30, 0, total);
    }
    if (m_cached_recent.empty()) return;

    if (m_browse_index >= 0 && m_browse_index + 1 < static_cast<int>(m_cached_recent.size())) {
        m_browse_index++;
        ShowMatch(m_cached_recent[m_browse_index], false, (float)AppState::Instance().hud_duration_seconds);
    }
}

void SummaryOverlay::ShowNext() {
    if (m_cached_recent.empty()) {
        int total = 0;
        m_cached_recent = Database::Instance().QueryReplays("", 30, 0, total);
    }
    if (m_cached_recent.empty()) return;

    if (m_browse_index > 0) {
        m_browse_index--;
        ShowMatch(m_cached_recent[m_browse_index], false, (float)AppState::Instance().hud_duration_seconds);
    }
}

void SummaryOverlay::Toggle() {
    if (m_anim_state == OverlayAnimState::Visible || m_anim_state == OverlayAnimState::SlidingIn) {
        Hide();
    } else if (m_anim_state == OverlayAnimState::SlidingOut) {
        m_anim_state = OverlayAnimState::SlidingIn;
        if (m_hwnd) {
            UpdatePosition(true);
            ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
        }
    } else {
        ShowLatest();
    }
}

void SummaryOverlay::ToggleMatch(const ReplayRecord& rec) {
    if ((m_anim_state == OverlayAnimState::Visible || m_anim_state == OverlayAnimState::SlidingIn) &&
        m_current_record.file_path == rec.file_path) {
        Hide();
    } else {
        ShowMatch(rec);
    }
}

void SummaryOverlay::Hide() {
    if (m_anim_state != OverlayAnimState::Hidden) {
        m_anim_state = OverlayAnimState::SlidingOut;
    }
}

void SummaryOverlay::Update(float delta_time) {
    if (m_anim_state == OverlayAnimState::Hidden) return;

    if (m_anim_state == OverlayAnimState::SlidingIn) {
        m_anim_t += delta_time / 0.35f; // Slide in over 350ms
        if (m_anim_t >= 1.0f) {
            m_anim_t = 1.0f;
            m_anim_state = OverlayAnimState::Visible;
            LogDiagnostic("summary", "slide-in complete");
        }
        UpdatePosition();
    } else if (m_anim_state == OverlayAnimState::Visible) {
        m_remaining_time -= delta_time;
        if (m_remaining_time <= 0.0f) {
            Hide();
        } else {
            // Foreground notifications do immediate recovery. Once a second,
            // check for missed events or another topmost game window overtaking
            // us, and only change Z order if recovery is actually needed.
            m_topmost_check_elapsed += delta_time;
            if (m_topmost_check_elapsed >= 1.0f) {
                m_topmost_check_elapsed = 0.0f;
                EnsureTopmost();
            }
        }
    } else if (m_anim_state == OverlayAnimState::SlidingOut) {
        m_anim_t -= delta_time / 0.30f; // Slide out over 300ms
        if (m_anim_t <= 0.0f) {
            m_anim_t = 0.0f;
            m_anim_state = OverlayAnimState::Hidden;
            StopForegroundWatch();
            HotkeyManager::Instance().UpdateContext();
            if (m_hwnd) {
                SetWindowPos(m_hwnd, nullptr, -10000, -10000, 0, 0,
                             SWP_HIDEWINDOW | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
                ShowWindow(m_hwnd, SW_HIDE);
            }
        } else {
            UpdatePosition();
        }
    }
}

void SummaryOverlay::UpdatePosition(bool force_show) {
    if (!m_hwnd) return;
    const RECT bounds = GetSummaryOverlayRect();
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;

    // Cubic ease-out when sliding in, cubic ease-in when sliding out
    float progress = m_anim_t;
    if (progress < 0.0f) progress = 0.0f;
    if (progress > 1.0f) progress = 1.0f;

    float ease_factor;
    if (m_anim_state == OverlayAnimState::SlidingIn || m_anim_state == OverlayAnimState::Visible) {
        ease_factor = 1.0f - std::pow(1.0f - progress, 3.0f);
    } else {
        ease_factor = std::pow(progress, 2.0f);
    }

    int cur_x = bounds.right - (int)(width * ease_factor);
    int cur_y = bounds.top;
    UINT flags = SWP_NOACTIVATE | SWP_NOZORDER;
    if (force_show) flags = SWP_NOACTIVATE | SWP_SHOWWINDOW;
    SetWindowPos(m_hwnd, HWND_TOPMOST, cur_x, cur_y, width, height, flags);
}

void SummaryOverlay::StartForegroundWatch() {
    if (!m_foreground_hook) {
        m_foreground_hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
            nullptr, ForegroundChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    }
}

void SummaryOverlay::StopForegroundWatch() {
    if (m_foreground_hook) {
        UnhookWinEvent(m_foreground_hook);
        m_foreground_hook = nullptr;
    }
    m_topmost_message_pending = false;
}

void CALLBACK SummaryOverlay::ForegroundChanged(HWINEVENTHOOK, DWORD, HWND hwnd, LONG, LONG, DWORD, DWORD) {
    auto& overlay = Instance();
    // Out-of-context foreground events are asynchronous and do not intercept
    // input. Coalesce them onto our own queue; never do window work in callbacks.
    if (!overlay.IsActive() || !overlay.m_hwnd || hwnd == overlay.m_hwnd ||
        overlay.m_topmost_message_pending) return;
    overlay.m_topmost_message_pending = true;
    if (!PostMessageW(overlay.m_hwnd, WM_REFRESH_OVERLAY_TOPMOST, 0, 0)) {
        overlay.m_topmost_message_pending = false;
    }
}

void SummaryOverlay::EnsureTopmost(bool force) {
    if (!IsActive() || !m_hwnd || !IsWindowVisible(m_hwnd)) return;
    bool needed = force || !(GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST);
    HWND game = Win32Utils::FindStarCraftIIWindow();
    if (!needed && game && game == GetForegroundWindow()) {
        // Being topmost is not sufficient if SC2 is itself above us in the
        // topmost group. Stop as soon as either window is reached.
        HWND current = GetTopWindow(nullptr);
        for (int count = 0; current && count < 512; ++count, current = GetWindow(current, GW_HWNDNEXT)) {
            if (current == m_hwnd) break;
            if (current == game) { needed = true; break; }
        }
    }
    if (needed) {
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
}

void SummaryOverlay::Render() {
    if (!m_hwnd) return;

    const RECT bounds = GetSummaryOverlayRect();
    const int width = bounds.right - bounds.left;
    const int height = bounds.bottom - bounds.top;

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
    bmi.bmiHeader.biHeight = -height; // Top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* pBits = nullptr;
    HBITMAP hBitmap = CreateDIBSection(hdcMem, &bmi, DIB_RGB_COLORS, &pBits, nullptr, 0);
    if (!hBitmap || !pBits) {
        DeleteDC(hdcMem);
        ReleaseDC(nullptr, hdcScreen);
        return;
    }
    HGDIOBJ hOldBmp = SelectObject(hdcMem, hBitmap);
    HGDIOBJ hOldFont = (HGDIOBJ)GetCurrentObject(hdcMem, OBJ_FONT);

    // 1. Premultiplied Background Fill with Horizontal Gradient Mask
    // Matches original CSS: mask-image: linear-gradient(90deg, rgba(0,0,0,0), rgba(0,0,0,0.8)...)
    // Left 22% ramps smoothly from transparent to kTargetAlpha (~59% opacity), giving higher transparency
    uint32_t* pixels = (uint32_t*)pBits;
    float ramp_w = width * 0.22f;
    const uint8_t kTargetAlpha = 150; // Higher transparency as requested (desktop & game visible behind)

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            uint8_t a = 0;
            if (x < ramp_w) {
                float t = (float)x / ramp_w;
                // smoothstep curve
                a = (uint8_t)(kTargetAlpha * (t * t * (3.0f - 2.0f * t)));
            } else {
                a = kTargetAlpha;
            }

            // Pure black translucent background, no borders, no shadows
            // Premultiplied: rgb * a / 255 = 0
            pixels[y * width + x] = ((uint32_t)a << 24);
        }
    }

    SetBkMode(hdcMem, TRANSPARENT);

    const bool show_charts = AppState::Instance().hud_show_charts;
    const bool is_zh = (AppState::Instance().language == 0 || AppState::Instance().language_code == "zh_CN");
    const wchar_t* font_family = is_zh ? L"Microsoft YaHei" : L"Eurostile";
    auto create_font = [&](float fraction, int weight, int angle = 0) {
        return CreateFontW(std::max(1, (int)(height * fraction)), 0, angle, angle, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, font_family);
    };
    SummaryOverlayFonts fonts;
    fonts.hFontTitle = create_font(0.026f, FW_BOLD);
    fonts.hFontPlayerName = create_font(0.025f, FW_BOLD);
    fonts.hFontTimestamp = create_font(0.0145f, FW_NORMAL);
    fonts.hFontMap = create_font(0.017f, FW_SEMIBOLD);

    const auto& r = m_current_record;
    const int margin = std::max(8, std::min(width, height) * 15 / 1000);
    const int content_width = width - 2 * margin;
    const int chart_w = show_charts ? (content_width - margin) * 42 / 100 : 0;
    const int rx = margin + (show_charts ? chart_w + margin : 0);
    const int rw = width - margin - rx;

    // 2. Render Left Column (4 Line Charts)
    if (show_charts) {
        fonts.hFontChartTitle = create_font(0.018f, FW_BOLD);
        fonts.hFontAxis = create_font(0.013f, FW_NORMAL);
        fonts.hFontRotated = create_font(0.013f, FW_NORMAL, 450);
        const auto& s1 = r.p1_series;
        const auto& s2 = r.p2_series;
        const int chart_x = margin;
        const int top_margin = margin;
        const int chart_h = (height - 2 * margin) / 4;

        float dur = (float)r.duration_seconds;
        DrawSummaryChart(hdcMem, fonts, chart_x, top_margin, chart_w, chart_h, ToWide(TR("Army value")),
                         dur, s1.time_stamps, s1.army_value, s2.time_stamps, s2.army_value, RGB(0, 128, 248), RGB(0, 213, 50));
        DrawSummaryChart(hdcMem, fonts, chart_x, top_margin + chart_h, chart_w, chart_h, ToWide(TR("Supply used")),
                         dur, s1.time_stamps, s1.supply_used, s2.time_stamps, s2.supply_used, RGB(0, 128, 248), RGB(0, 213, 50));
        DrawSummaryChart(hdcMem, fonts, chart_x, top_margin + chart_h * 2, chart_w, chart_h, ToWide(TR("Kill count")),
                         dur, s1.time_stamps, s1.kill_count, s2.time_stamps, s2.kill_count, RGB(0, 128, 248), RGB(0, 213, 50));
        DrawSummaryChart(hdcMem, fonts, chart_x, top_margin + chart_h * 3, chart_w, chart_h, ToWide(TR("Resource collection rate")),
                         dur, s1.time_stamps, s1.collection_rate, s2.time_stamps, s2.collection_rate, RGB(0, 128, 248), RGB(0, 213, 50));
    }

    // 3. Render the banner and cards
    DrawSummaryBanner(hdcMem, pixels, width, height, fonts, r, rx, rw, m_is_best_time, m_show_session, m_session_wins, m_session_games, m_random_commander, m_random_prestige);

    const int sub_y = (int)(height * 0.076f) + (int)(height * 0.040f) + (int)(height * 0.008f);
    const int cards_top = sub_y + SummaryHeaderHeight(height, m_is_best_time);
    const int footer_height = m_show_session || !m_random_commander.empty() ? SummaryFooterLineHeight(height) * 2 : 0;
    const int cards_bottom = height - footer_height - margin;
    DrawSummaryCards(hdcMem, r, rx, rw, cards_top, cards_bottom, height, font_family);

    GdiFlush();
    // 4. Alpha Post-Processing Pass
    for (int i = 0; i < width * height; ++i) {
        uint32_t px = pixels[i];
        uint8_t r_c = (px >> 16) & 0xFF;
        uint8_t g_c = (px >> 8) & 0xFF;
        uint8_t b_c = px & 0xFF;
        uint8_t max_c = std::max({ r_c, g_c, b_c });
        if (max_c > 0) {
            uint8_t a = (max_c < 180) ? (uint8_t)std::min(255, (int)max_c + 120) : 255;
            if (a < max_c) a = max_c;
            pixels[i] = ((uint32_t)a << 24) | (r_c << 16) | (g_c << 8) | b_c;
        }
    }

    if (!m_dump_path.empty()) {
        std::ofstream out(m_dump_path, std::ios::binary);
        if (out.is_open()) {
            out.write((const char*)&width, sizeof(width));
            out.write((const char*)&height, sizeof(height));
            out.write((const char*)pixels, width * height * 4);
            out.close();
        }
        m_dump_path.clear();
    }

    // Apply per-pixel alpha blending to layered window with synchronized screen position
    float progress = m_anim_t;
    if (progress < 0.0f) progress = 0.0f;
    if (progress > 1.0f) progress = 1.0f;
    float ease_factor = (m_anim_state == OverlayAnimState::SlidingIn || m_anim_state == OverlayAnimState::Visible)
                            ? (1.0f - std::pow(1.0f - progress, 3.0f))
                            : std::pow(progress, 2.0f);
    int cur_x = bounds.right - (int)(width * ease_factor);
    int cur_y = bounds.top;

    POINT ptZero = { 0, 0 };
    POINT ptDst = { cur_x, cur_y };
    SIZE sz = { width, height };
    BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    if (!UpdateLayeredWindow(m_hwnd, hdcScreen, &ptDst, &sz, hdcMem, &ptZero, RGB(0, 0, 0), &blend, ULW_ALPHA)) {
        LogDiagnostic("summary", "UpdateLayeredWindow failed; error=" + std::to_string(GetLastError()));
    }

    // Cleanup GDI objects
    if (hOldFont) {
        SelectObject(hdcMem, hOldFont);
    }

    DeleteObject(fonts.hFontTitle);
    DeleteObject(fonts.hFontPlayerName);
    DeleteObject(fonts.hFontTimestamp);
    DeleteObject(fonts.hFontMap);
    DeleteObject(fonts.hFontChartTitle);
    DeleteObject(fonts.hFontAxis);
    DeleteObject(fonts.hFontRotated);

    SelectObject(hdcMem, hOldBmp);
    DeleteObject(hBitmap);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);
}

} // namespace sc2

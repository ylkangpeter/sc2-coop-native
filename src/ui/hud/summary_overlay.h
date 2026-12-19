#pragma once

#include <windows.h>
#include <string>
#include <vector>
#include "../../replay/replay_types.h"

namespace sc2 {

enum class OverlayAnimState {
    Hidden,
    SlidingIn,
    Visible,
    SlidingOut
};

class SummaryOverlay {
public:
    static SummaryOverlay& Instance();

    void Init(HINSTANCE hInstance);
    void Shutdown();

    void ShowMatch(const ReplayRecord& rec, bool is_best_time = false, float duration = 15.0f, bool live = false);
    void ShowLatest();
    void ShowPreview();
    void ShowPrevious();
    void ShowNext();
    void Toggle();
    void ToggleMatch(const ReplayRecord& rec);
    void Hide();

    HWND GetHwnd() const { return m_hwnd; }
    bool IsActive() const { return m_anim_state != OverlayAnimState::Hidden; }
    void Update(float delta_time);
    void DumpNextRender(const std::string& path) { m_dump_path = path; }

private:
    SummaryOverlay() = default;
    ~SummaryOverlay() = default;

    HBITMAP Render(const RECT& bounds);
    void ClearBitmap();
    void StartForegroundWatch();
    void StopForegroundWatch();
    void EnsureTopmost(bool force = false);
    static void CALLBACK ForegroundChanged(HWINEVENTHOOK hook, DWORD event, HWND hwnd,
                                          LONG object, LONG child, DWORD thread, DWORD time);
    void UpdatePosition(bool force_show = false);
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE m_hInstance = nullptr;
    HWND m_hwnd = nullptr;
    HBITMAP m_bitmap = nullptr;
    RECT m_bounds{};
    HWINEVENTHOOK m_foreground_hook = nullptr;
    bool m_topmost_message_pending = false;
    float m_topmost_check_elapsed = 0.0f;

    OverlayAnimState m_anim_state = OverlayAnimState::Hidden;
    float m_anim_t = 0.0f;           // 0.0 = completely offscreen right, 1.0 = fully docked to right edge
    float m_remaining_time = 0.0f;
    float m_total_duration = 15.0f;

    ReplayRecord m_current_record;
    bool m_is_best_time = false;
    bool m_live = false;
    bool m_show_session = false;
    int m_session_wins = 0;
    int m_session_games = 0;
    std::string m_random_commander;
    std::string m_random_prestige;
    int m_browse_index = 0;
    std::vector<ReplayRecord> m_cached_recent;

    std::wstring m_font_path;
    std::string m_dump_path;
};

} // namespace sc2

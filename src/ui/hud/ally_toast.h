#pragma once

#include <windows.h>
#include <string>
#include <cstdint>

namespace sc2 {

struct ReplayRecord;
struct PlayerRecord;

class AllyToastWindow {
public:
    static AllyToastWindow& Instance();

    void Init(HINSTANCE hInstance);
    void Shutdown();

    void ShowAllyInfo(const ReplayRecord& replay, float duration = 10.0f);
    void ShowLiveAlly(const PlayerRecord& player);
    void ShowTestToast();
    static std::string FormatLastPlayed(int64_t played, int64_t now);
    void Hide();
    void Toggle();
    void Refresh();
    void Update(float delta_time);

    bool IsActive() const { return m_active; }

private:
    AllyToastWindow() = default;
    ~AllyToastWindow() = default;

    void Render();
    static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HINSTANCE m_hInstance = nullptr;
    HWND m_hwnd = nullptr;

    bool m_active = false;
    float m_remaining_time = 0.0f;

    std::string m_ally_name;
    int m_total_games = 0;
    std::string m_scope;
    int64_t m_last_played = 0;
    double m_winrate = 0.0;
    int m_apm = 0;
    std::string m_note;
};

} // namespace sc2

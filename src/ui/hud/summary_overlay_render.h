#pragma once

#include "summary_overlay_types.h"
#include "../../replay/replay_types.h"

namespace sc2 {

inline int SummaryHeaderLineHeight(int height) {
    const int scaled = static_cast<int>(height * 0.023f);
    return scaled > 20 ? scaled : 20;
}
inline int SummaryHeaderHeight(int height, bool /*best_time*/ = false) {
    return SummaryHeaderLineHeight(height) * 2 + 8;
}

inline int SummaryFooterLineHeight(int height) {
    const int scaled = static_cast<int>(height * 0.018f);
    return scaled > 15 ? scaled : 15;
}

void DrawSummaryCards(HDC hdc, const ReplayRecord& record, int x, int width,
                      int top, int bottom, int height, const wchar_t* font_family);

void BlendCommanderImage(uint32_t* pixels, int width, int height,
                         const std::string& cmdr, const RECT& rc, bool flip_h);

void DrawSummaryBanner(HDC hdc, uint32_t* pixels, int width, int height,
                       const SummaryOverlayFonts& fonts,
                       const ReplayRecord& r, int rx, int rw, bool is_best_time, bool show_session, int session_wins, int session_games,
                       const std::string& random_commander, const std::string& random_prestige);

} // namespace sc2

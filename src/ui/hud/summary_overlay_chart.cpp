#include "summary_overlay_types.h"
#include "../../i18n/i18n.h"
#include "../../utils/win32_utils.h"
#include <cmath>
#include <algorithm>

namespace sc2 {

std::wstring FormatChartSeconds(float sec) {
    int total_s = static_cast<int>(sec + 0.5f);
    int m = total_s / 60;
    int s = total_s % 60;
    wchar_t buf[16];
    wsprintfW(buf, L"%02d:%02d", m, s);
    return buf;
}

std::wstring FormatChartValue(float val) {
    wchar_t buf[32];
    if (val >= 1000.0f) {
        int thousands = (int)(val / 1000.0f);
        int rem = ((int)val) % 1000;
        wsprintfW(buf, L"%d,%03d", thousands, rem);
    } else {
        wsprintfW(buf, L"%d", (int)(val + 0.5f));
    }
    return buf;
}

void DrawSummaryChart(HDC hdc, const SummaryOverlayFonts& fonts,
                      int cx, int cy, int cw, int ch,
                      const std::wstring& title, float duration_seconds,
                      const std::vector<float>& times1, const std::vector<float>& vals1,
                      const std::vector<float>& times2, const std::vector<float>& vals2,
                      COLORREF color1, COLORREF color2) {
    const float max_time = std::max(60.0f, duration_seconds > 0 ? duration_seconds : 900.0f);
    const std::wstring last_label = FormatChartSeconds(max_time);
    SelectObject(hdc, fonts.hFontAxis);
    TEXTMETRICW axis_font{};
    GetTextMetricsW(hdc, &axis_font);
    SIZE label_size{};
    GetTextExtentPoint32W(hdc, last_label.c_str(), static_cast<int>(last_label.size()), &label_size);

    SelectObject(hdc, fonts.hFontChartTitle);
    TEXTMETRICW title_font{};
    GetTextMetricsW(hdc, &title_font);
    const int gap = std::max(4L, axis_font.tmHeight / 4);
    const int half_axis_height = (axis_font.tmHeight + 1) / 2;
    const int angled_width = static_cast<int>(std::ceil(label_size.cx * 0.7071));
    const int angled_height = static_cast<int>(std::ceil(axis_font.tmHeight * 0.7071));
    const int label_width = fonts.hFontRotated ? angled_width + angled_height : label_size.cx;
    const int label_height = fonts.hFontRotated ? angled_width + angled_height : axis_font.tmHeight;

    int px = cx + std::max(55, (label_width + 1) / 2);
    const int right = cx + cw - std::max(15, (label_width + 1) / 2);
    int pw = right - px;
    const int py = cy + title_font.tmHeight + half_axis_height + gap;
    const int ph = cy + ch - py - label_height - 2 * gap;
    if (pw <= 0 || ph <= 0) return;

    auto draw_title = [&] {
        SelectObject(hdc, fonts.hFontChartTitle);
        SetTextColor(hdc, RGB(225, 230, 240));
        RECT title_rect = {px, cy, right, cy + title_font.tmHeight};
        DrawTextW(hdc, title.c_str(), -1, &title_rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    };

    if ((times1.empty() || vals1.empty()) && (times2.empty() || vals2.empty())) {
        draw_title();
        SelectObject(hdc, fonts.hFontAxis);
        SetTextColor(hdc, RGB(170, 170, 170));
        RECT empty = {px, py, right, py + ph};
        const std::wstring message = Win32Utils::Utf8ToWide(TR("No data"));
        DrawTextW(hdc, message.c_str(), -1, &empty, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        return;
    }

    float max_val = 10.0f;
    auto measure = [&](const std::vector<float>& times, const std::vector<float>& values) {
        for (size_t k = 0; k < times.size() && k < values.size(); ++k) {
            if (times[k] <= max_time && values[k] > max_val) max_val = values[k];
        }
    };
    measure(times1, vals1);
    measure(times2, vals2);

    SelectObject(hdc, fonts.hFontAxis);
    const int y_intervals = std::clamp(ph / std::max(1L, axis_font.tmHeight + gap), 2L, 6L);
    const float min_step = std::max(1.0f, max_val / y_intervals);
    const float magnitude = std::pow(10.0f, std::floor(std::log10(min_step)));
    float y_step = 10.0f * magnitude;
    for (float multiple : {1.0f, 2.0f, 5.0f}) {
        if (multiple * magnitude >= min_step) {
            y_step = multiple * magnitude;
            break;
        }
    }
    const int y_ticks = static_cast<int>(std::ceil(max_val / y_step));
    max_val = y_ticks * y_step;

    const std::wstring max_label = FormatChartValue(max_val);
    SIZE max_label_size{};
    GetTextExtentPoint32W(hdc, max_label.c_str(), static_cast<int>(max_label.size()), &max_label_size);
    px = std::max(px, cx + (int)max_label_size.cx + 3 * gap);
    pw = right - px;
    if (pw <= 0) return;
    draw_title();
    SelectObject(hdc, fonts.hFontAxis);

    SetTextColor(hdc, RGB(170, 170, 170));
    HPEN hPenGrid = CreatePen(PS_SOLID, 1, RGB(55, 55, 55));
    HGDIOBJ hOldPen = SelectObject(hdc, hPenGrid);

    for (int i = 0; i <= y_ticks; ++i) {
        float frac = (float)i / y_ticks;
        int ly = py + ph - (int)(frac * ph);
        float cur_val = i * y_step;

        MoveToEx(hdc, px, ly, nullptr);
        LineTo(hdc, px + pw, ly);

        std::wstring lbl = FormatChartValue(cur_val);
        RECT rcLbl = {cx + gap, ly - half_axis_height, px - gap, ly + half_axis_height};
        DrawTextW(hdc, lbl.c_str(), -1, &rcLbl, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);
    }

    const int label_spacing = std::max(24, label_width + gap);
    const int time_intervals = std::max(1, pw / label_spacing);
    const float time_step = std::ceil(max_time / time_intervals / 10.0f) * 10.0f;

    for (float cur_time = 0.0f; cur_time <= max_time + 0.1f; cur_time += time_step) {
        int lx = px + (int)((cur_time / max_time) * pw);
        if (lx > px + pw) break;

        MoveToEx(hdc, lx, py, nullptr);
        LineTo(hdc, lx, py + ph);

        // Angled or centered X timestamp text
        std::wstring t_lbl = FormatChartSeconds(cur_time);
        if (fonts.hFontRotated) {
            SelectObject(hdc, fonts.hFontRotated);
            SetTextColor(hdc, RGB(170, 170, 170));
            TextOutW(hdc, lx - label_width / 2, py + ph + gap + angled_width, t_lbl.c_str(), (int)t_lbl.length());
        } else {
            SelectObject(hdc, fonts.hFontAxis);
            SetTextColor(hdc, RGB(170, 170, 170));
            const int label_top = py + ph + gap;
            RECT rcTLbl = {lx - label_spacing / 2, label_top, lx + label_spacing / 2, label_top + label_height};
            DrawTextW(hdc, t_lbl.c_str(), -1, &rcTLbl, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
        }
    }
    SelectObject(hdc, hOldPen);
    DeleteObject(hPenGrid);

    // Draw Data Polylines
    auto PlotSeries = [&](const std::vector<float>& times, const std::vector<float>& vals, COLORREF col) {
        if (times.empty() || vals.empty()) return;
        std::vector<POINT> pts;
        pts.reserve(times.size());
        for (size_t k = 0; k < times.size() && k < vals.size(); ++k) {
            float t = times[k];
            if (t > max_time) continue;
            float v = vals[k];
            int sx = px + (int)((t / max_time) * pw);
            int sy = py + ph - (int)((v / max_val) * ph);
            if (sx < px) sx = px;
            if (sx > px + pw) sx = px + pw;
            if (sy < py) sy = py;
            if (sy > py + ph) sy = py + ph;
            pts.push_back({ sx, sy });
        }
        if (pts.size() >= 2) {
            HPEN hPen = CreatePen(PS_SOLID, 2, col);
            HGDIOBJ hOldPen2 = SelectObject(hdc, hPen);
            Polyline(hdc, pts.data(), static_cast<int>(pts.size()));
            SelectObject(hdc, hOldPen2);
            DeleteObject(hPen);
        }
    };

    PlotSeries(times1, vals1, color1);
    PlotSeries(times2, vals2, color2);
}

} // namespace sc2

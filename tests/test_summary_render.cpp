#include <windows.h>
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <iostream>
#include <vector>
#include "../src/i18n/i18n.h"
#include "../src/ui/hud/summary_overlay_render.h"

// Render directly into a memory DIB: no window, replay files or user database.
int main() {
    sc2::I18n::Init("zh_CN");
    for (int height : {720, 1080, 2160}) {
        int width = height;
        HDC dc = CreateCompatibleDC(nullptr);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = width;
        bmi.bmiHeader.biHeight = -height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* data = nullptr;
        HBITMAP bitmap = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &data, nullptr, 0);
        assert(dc && bitmap && data);
        HGDIOBJ old = SelectObject(dc, bitmap);
        SetBkMode(dc, TRANSPARENT);
        auto* pixels = static_cast<uint32_t*>(data);
        std::fill(pixels, pixels + width * height, 0);
        HFONT font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, DEFAULT_QUALITY,
            DEFAULT_PITCH, L"Microsoft YaHei");
        sc2::SummaryOverlayFonts fonts;
        fonts.hFontTitle = fonts.hFontPlayerName = fonts.hFontTimestamp = font;
        fonts.hFontPrestige = fonts.hFontMap = fonts.hFontMastery = font;
        fonts.hFontUnit = fonts.hFontUnitBold = fonts.hFontChartTitle = fonts.hFontAxis = font;
        // The MULE image has red pixels in its 15x15 icon; the missing-image
        // fallback draws only blue text on the badge background. This catches a
        // broken asset path or failed image decode, not merely a nonempty DIB.
        auto icon_red_pixels = [&](const std::string& icon) {
            std::fill(pixels, pixels + width * height, 0);
            sc2::ReplayRecord match;
            match.p1.name = "P1";
            match.p1.contributions = {{icon, 1}};
            sc2::DrawSummaryCards(dc, match, 30, 300, 100, height, 1080, L"Microsoft YaHei");
            GdiFlush();
            int count = 0;
            for (int y = 153; y < 168; ++y) for (int x = 32; x < 47; ++x) {
                uint32_t c = pixels[y * width + x];
                int r = (c >> 16) & 255, g = (c >> 8) & 255, b = c & 255;
                if (r > g + 8 && r > b + 8) ++count;
            }
            return count;
        };
        assert(icon_red_pixels("MULE") >= 3);
        assert(icon_red_pixels("missing icon") == 0);
        std::fill(pixels, pixels + width * height, 0);
        sc2::ReplayRecord record;
        record.result = "Victory";
        record.map_name = "The Vermillion Problem";
        record.form_length = "25:34";
        record.bonus_earned = 2;
        record.bonus_total = 2;
        record.difficulty = "Brutal";
        record.is_weekly = true;
        record.mutators = {"Avenger", "Black Death", "Void Rifts"};
        record.p1.name = "Player 1";
        record.p2.name = "Player 2";
        record.p1.commander = "Raynor";
        record.p2.commander = "Tychus";
        record.p1.kills = 100;
        record.p2.kills = 60;
        record.p1.contributions = {{"MULE", 20}, {"voidrifts", 3}, {"killbots", 4}};
        record.p2.contributions = {{"TychusCoop", 0}, {"TychusReaper", 0}, {"TychusMedic", 0}, {"missing icon", 5}};
        record.p1.units = {{"Marine", 30, 10, 100, 1.0f}, {"Medic", 3, 0, 0, 0.0f}};
        int rx = width / 2, rw = width / 2 - 10;
        // Compare the colored glyphs with an unclipped reference at the same
        // font size. A banner can render successfully while dropping a label.
        auto render_banner = [&](int left, int banner_width) {
            std::fill(pixels, pixels + width * height, 0);
            sc2::DrawSummaryBanner(dc, pixels, width, height, fonts, record, left, banner_width,
                                   true, true, 3, 4, "Tychus", "Lone Wolf");
            GdiFlush();
            int top = int(height * 0.076f) + int(height * 0.040f) + int(height * 0.008f);
            int line = sc2::SummaryHeaderLineHeight(height);
            auto gold_pixels = [&](int y, uint32_t color) {
                return std::count_if(pixels + y * width, pixels + (y + line) * width,
                    [color](uint32_t pixel) { return (pixel & 0xffffff) == color; });
            };
            return std::make_pair(gold_pixels(top, 0xffe670), gold_pixels(top + line, 0xffc000));
        };
        auto reference = render_banner(0, width);
        assert(reference.first > 0 && reference.second > 0);
        auto actual = render_banner(rx, rw);
        assert(actual == reference);
        const int icon_size = std::max(16, int(height * 0.030f));
        auto mutator_suffix_x = [&] {
            for (int x = rx; x < rx + rw; ++x) {
                for (int y = 2; y < 2 + icon_size; ++y) {
                    if ((pixels[y * width + x] & 0xffffff) == 0xffd687) return x;
                }
            }
            return rx + rw;
        };
        assert(mutator_suffix_x() == rx + rw);
        record.is_weekly = false;
        for (int tier : {1, 6}) {
            record.brutal_plus = tier;
            record.difficulty = "Brutal+" + std::to_string(tier);
            for (const auto* language : {"zh_CN", "en_US"}) {
                assert(sc2::I18n::SetLanguage(language));
                assert(std::string(sc2::TR("etc.")) == (sc2::I18n::IsChinese() ? "等" : "etc."));
                render_banner(rx, rw);
                SelectObject(dc, font);
                const std::wstring suffix = sc2::I18n::IsChinese() ? L"等" : L"etc.";
                SIZE extent{};
                assert(GetTextExtentPoint32W(dc, suffix.c_str(), static_cast<int>(suffix.size()), &extent));
                const int icons_width = static_cast<int>(record.mutators.size()) * (icon_size + 2) - 2;
                const int icons_right = rx + (rw + icons_width - extent.cx - 8) / 2;
                const int suffix_x = mutator_suffix_x();
                assert(suffix_x >= icons_right + 8 && suffix_x < rx + rw);
                bool last_icon_drawn = false;
                for (int y = 2; y < 2 + icon_size; ++y) {
                    for (int x = icons_right - icon_size; x < icons_right; ++x)
                        last_icon_drawn |= (pixels[y * width + x] & 0xffffff) != 0;
                    for (int x = icons_right; x < icons_right + 8; ++x)
                        assert((pixels[y * width + x] & 0xffffff) == 0);
                }
                assert(last_icon_drawn);
            }
        }
        record.mutators.clear();
        render_banner(rx, rw);
        assert(mutator_suffix_x() == rx + rw);
        sc2::I18n::SetLanguage("zh_CN");
        // The same content must scale in physical pixels at 720p, 1080p, and 2160p.
        // Include wrapped fallback badges, masteries, and five rows in each card.
        record.p1.name = "REGRESSION";
        record.p1.masteries = record.p2.masteries = {30, 0, 30, 0, 30, 0};
        record.p1.units = record.p2.units = record.amon_units = {
            {"Marine", 30, 10, 100, 0.35f}, {"Firebat", 30, 10, 61, 0.25f},
            {"Medic", 30, 10, 35, 0.20f}, {"Marauder", 30, 10, 20, 0.15f},
            {"Viking", 30, 10, 10, 0.05f}
        };
        for (int i = 0; i < 4; ++i) {
            record.p1.contributions.push_back({"Long fallback contribution " + std::to_string(i), 100});
            record.p2.contributions.push_back({"Long fallback contribution " + std::to_string(i), 100});
        }
        const int top = height / 6;
        const int bottom = height - 2 * sc2::SummaryFooterLineHeight(height);
        std::fill(pixels, pixels + width * height, 0);
        sc2::DrawSummaryCards(dc, record, rx, rw, top, bottom, height, L"Microsoft YaHei");
        GdiFlush();
        int name_ink_rows = 0;
        for (int y = top; y < top + height / 32; ++y) {
            auto row = pixels + y * width;
            name_ink_rows += std::any_of(row + rx, row + rx + rw, [](uint32_t pixel) {
                return (pixel & 0xffffff) != 0;
            });
        }
        // Make sure the 4K name grows well beyond the old 1080p cap.
        assert(name_ink_rows >= height / 100);
        bool amon_drawn = false;
        for (int y = height / 2; y < bottom; ++y) {
            auto row = pixels + y * width;
            amon_drawn |= std::any_of(row + rx, row + rx + rw, [](uint32_t pixel) {
                return (pixel & 0xffffff) == 0xff3333;
            });
        }
        assert(amon_drawn);
        assert(std::none_of(pixels + bottom * width, pixels + width * height, [](uint32_t pixel) {
            return (pixel & 0xffffff) != 0;
        }));
        sc2::DrawSummaryChart(dc, fonts, 0, 0, width / 2 - 10, height / 4,
            L"Empty", 0, {}, {}, {}, {}, RGB(0, 128, 248), RGB(0, 213, 50));
        GdiFlush();
        auto changed = std::count_if(pixels, pixels + width * height, [](uint32_t p) { return (p & 0xffffff) != 0; });
        assert(changed > 100);
        // An empty graph must still draw its centered message.
        int center = height / 8;
        bool empty_message = false;
        for (int y = center - 15; y <= center + 15; ++y)
            for (int x = 55; x < width / 2 - 25; ++x)
                empty_message |= (pixels[y * width + x] & 0xffffff) != 0;
        assert(empty_message);
        SelectObject(dc, old);
        DeleteObject(bitmap);
        DeleteDC(dc);
        DeleteObject(font);
        std::cout << "Rendered summary at " << height << "p\n";
    }
}

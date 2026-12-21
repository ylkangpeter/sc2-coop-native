#include "tab_weeklies.h"
#include "mutator_badge.h"
#include "../../app_state.h"
#include "../../db/database.h"
#include "../../data/weekly_mutations.h"
#include "../../data/cached_mutators.h"
#include "../../data/sc2_constants.h"
#include "../../i18n/i18n.h"
#include "../texture_loader.h"

#include <imgui.h>
#include <windows.h>
#include <string>
#include <algorithm>
#include <cstring>

namespace sc2 {

char TabWeeklies::s_search_buf[128] = {0};
uint64_t TabWeeklies::s_last_revision = 0;
int TabWeeklies::s_locate_target_week = -1;
std::unordered_map<int, Database::WeeklyRecord> TabWeeklies::s_cached_records;

static ImVec4 GetTierColor(const char* tier) {
    if (!tier || std::strcmp(tier, "-") == 0) return ImVec4(0.6f, 0.6f, 0.6f, 0.8f);
    if (std::strstr(tier, "Brutal+6")) return ImVec4(0.95f, 0.25f, 1.0f, 1.0f);
    if (std::strstr(tier, "Brutal+5")) return ImVec4(1.0f, 0.35f, 0.35f, 1.0f);
    if (std::strstr(tier, "Brutal+4")) return ImVec4(1.0f, 0.6f, 0.2f, 1.0f);
    if (std::strstr(tier, "Brutal+3")) return ImVec4(1.0f, 0.85f, 0.3f, 1.0f);
    if (std::strstr(tier, "Brutal+2")) return ImVec4(0.3f, 0.8f, 1.0f, 1.0f);
    if (std::strstr(tier, "Brutal+1")) return ImVec4(0.4f, 0.9f, 0.4f, 1.0f);
    return ImVec4(0.8f, 0.8f, 0.8f, 1.0f);
}


void TabWeeklies::Render(AppState& state) {
    uint64_t current_rev = Database::Instance().GetRevision();
    if (s_last_revision != current_rev) {
        s_cached_records = Database::Instance().QueryAllWeeklyRecords();
        s_last_revision = current_rev;
    }

    SYSTEMTIME local_time{};
    GetLocalTime(&local_time);
    const std::chrono::local_days today{std::chrono::year{local_time.wYear} / local_time.wMonth / local_time.wDay};
    const int curr_idx = GetCurrentWeeklyMutationIndex(today);
    const auto& curr_wm = kWeeklyMutations[curr_idx];

    // 1. Top Card: Current Weekly Mutation Banner
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 6.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.12f, 0.15f, 0.20f, 0.95f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.25f, 0.50f, 0.85f, 0.7f));
    if (ImGui::BeginChild("CurrentWeeklyBanner", ImVec2(0, 0),
                          ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY,
                          ImGuiWindowFlags_HorizontalScrollbar)) {
        ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.5f, 1.0f), "%s", TR("Active Weekly Mutation"));
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), I18n::GetFormat("Week_Format", "Week #%d: %s"), curr_wm.week_number, TR(curr_wm.title));
        ImGui::SameLine();
        ImGui::TextDisabled(I18n::GetFormat("Map_Format", "|  Map: %s"), TR(curr_wm.map_name));

        const char* locate_label = TR("Locate Active Week");
        float locate_w = std::max(140.0f, ImGui::CalcTextSize(locate_label).x + ImGui::GetStyle().FramePadding.x * 2.0f + 16.0f);
        float locate_x = ImGui::GetWindowWidth() - locate_w - ImGui::GetStyle().WindowPadding.x - 8.0f;
        if (locate_x > ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX()) {
            ImGui::SameLine(locate_x);
        }
        if (ImGui::Button(locate_label, ImVec2(locate_w, ImGui::GetFrameHeight()))) {
            s_locate_target_week = curr_wm.week_number;
        }

        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("%s", TR("Mutators:"));
        ImGui::SameLine();

        for (size_t m_idx = 0; m_idx < curr_wm.mutators.size(); ++m_idx) {
            RenderMutatorBadge(curr_wm.mutators[m_idx], true);
            if (m_idx + 1 < curr_wm.mutators.size()) {
                ImGui::SameLine();
                ImGui::TextDisabled("|");
                ImGui::SameLine();
            }
        }

        float score_tier_w = 240.0f;
        float st_x = ImGui::GetWindowWidth() - score_tier_w - ImGui::GetStyle().WindowPadding.x - 8.0f;
        if (st_x > ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetScrollX()) {
            ImGui::SameLine(st_x);
        }
        if (curr_wm.score >= 0) {
            ImGui::Text("%s", TR("Score: "));
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "%d", curr_wm.score);
        } else {
            ImGui::TextDisabled("%s", TR("Score: -"));
        }
        ImGui::SameLine();
        ImGui::Text("%s", TR("Tier: "));
        ImGui::SameLine();
        ImGui::TextColored(GetTierColor(curr_wm.tier), "%s", TR(curr_wm.tier));
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);

    ImGui::Spacing();

    // 2. Search & Controls Bar
    ImGui::SetNextItemWidth(350);
    ImGui::InputTextWithHint("##SearchWeeklies", TR("Search_Weeklies_Hint"), s_search_buf, sizeof(s_search_buf));
    ImGui::SameLine();
    if (ImGui::Button(TR("Clear"), ImVec2(0, 0))) {
        s_search_buf[0] = '\0';
    }
    ImGui::SameLine();
    if (ImGui::Button(TR("Refresh Records"), ImVec2(0, 0))) {
        Database::Instance().BumpRevision();
    }
    ImGui::SameLine();
    ImGui::TextDisabled(I18n::GetFormat("Catalog_Count_Format", "(Catalog of %zu Weekly Mutations)"), kWeeklyMutations.size());

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    std::string search_term = s_search_buf;
    for (auto& c : search_term) c = tolower(c);

    const ImGuiTableFlags table_flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                        ImGuiTableFlags_RowBg |
                                        ImGuiTableFlags_BordersOuter |
                                        ImGuiTableFlags_BordersInnerH |
                                        ImGuiTableFlags_Resizable | ImGuiTableFlags_NoSavedSettings;

    const float table_height = std::max(4 * ImGui::GetFrameHeightWithSpacing(), ImGui::GetContentRegionAvail().y);
    const float inner_width = std::max(1150.0f, ImGui::GetContentRegionAvail().x);
    if (ImGui::BeginTable("WeekliesTable", 12, table_flags, ImVec2(0, table_height), inner_width)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(TR("Week"), ImGuiTableColumnFlags_WidthFixed, 45.0f);
        ImGui::TableSetupColumn(TR("Rotation"), ImGuiTableColumnFlags_WidthFixed, 95.0f);
        ImGui::TableSetupColumn(TR("Title"), ImGuiTableColumnFlags_WidthStretch, 1.2f);
        ImGui::TableSetupColumn(TR("Map"), ImGuiTableColumnFlags_WidthStretch, 1.0f);
        ImGui::TableSetupColumn(TR("Mutators"), ImGuiTableColumnFlags_WidthStretch, 2.0f);
        ImGui::TableSetupColumn(TR("Score"), ImGuiTableColumnFlags_WidthFixed, 50.0f);
        ImGui::TableSetupColumn(TR("Tier"), ImGuiTableColumnFlags_WidthFixed, 70.0f);
        ImGui::TableSetupColumn(TR("Personal Record"), ImGuiTableColumnFlags_WidthFixed, 110.0f);
        ImGui::TableSetupColumn(TR("Match Count"), ImGuiTableColumnFlags_WidthFixed, 60.0f);
        ImGui::TableSetupColumn(TR("Win/Loss"), ImGuiTableColumnFlags_WidthFixed, 75.0f);
        ImGui::TableSetupColumn(TR("Winrate"), ImGuiTableColumnFlags_WidthFixed, 70.0f);
        ImGui::TableSetupColumn(TR("Action"), ImGuiTableColumnFlags_WidthFixed, 75.0f);
        ImGui::TableHeadersRow();

        for (size_t i = 0; i < kWeeklyMutations.size(); ++i) {
            const auto& wm = kWeeklyMutations[i];

            // Filter check
            if (!search_term.empty()) {
                std::string title_lower = wm.title;
                std::string map_lower = wm.map_name;
                for (auto& c : title_lower) c = tolower(c);
                for (auto& c : map_lower) c = tolower(c);

                bool match = (title_lower.find(search_term) != std::string::npos ||
                              map_lower.find(search_term) != std::string::npos);

                if (!match) {
                    for (const char* m : wm.mutators) {
                        std::string mut_lower = m;
                        for (auto& c : mut_lower) c = tolower(c);
                        if (mut_lower.find(search_term) != std::string::npos) {
                            match = true;
                            break;
                        }
                    }
                }
                if (!match) continue;
            }

            ImGui::TableNextRow();

            // Scroll to target week if requested
            if (s_locate_target_week == wm.week_number) {
                ImGui::SetScrollHereY(0.25f);
                s_locate_target_week = -1;
            }

            // Col 0: Week #
            ImGui::TableSetColumnIndex(0);
            ImGui::Text("#%d", wm.week_number);

            // Col 1: Rotation / Upcoming Date
            ImGui::TableSetColumnIndex(1);
            if (static_cast<int>(i) == curr_idx) {
                ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.5f, 1.0f), "%s", TR("Active"));
            } else {
                std::string up_date = FormatUpcomingDate(static_cast<int>(i), today);
                ImGui::TextDisabled("%s", up_date.c_str());
            }

            // Col 2: Title
            ImGui::TableSetColumnIndex(2);
            if (static_cast<int>(i) == curr_idx) {
                ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.3f, 1.0f), "%s", TR(wm.title));
            } else {
                ImGui::TextColored(ImVec4(0.85f, 0.65f, 1.0f, 1.0f), "%s", TR(wm.title));
            }

            // Col 3: Map
            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(TR(wm.map_name));

            // Col 4: Mutators with icons, point badges and tooltip descriptions
            ImGui::TableSetColumnIndex(4);
            for (size_t m_idx = 0; m_idx < wm.mutators.size(); ++m_idx) {
                if (m_idx > 0) ImGui::SameLine();
                RenderMutatorBadge(wm.mutators[m_idx], false);
                if (m_idx + 1 < wm.mutators.size()) {
                    ImGui::SameLine();
                    ImGui::TextDisabled("|");
                }
            }

            // Col 5: Score
            ImGui::TableSetColumnIndex(5);
            if (wm.score >= 0) {
                ImGui::Text("%d", wm.score);
            } else {
                ImGui::TextDisabled("-");
            }

            // Col 6: Difficulty Tier (Brutal+X)
            ImGui::TableSetColumnIndex(6);
            if (std::strcmp(wm.tier, "-") != 0) {
                ImGui::TextColored(GetTierColor(wm.tier), "%s", TR(wm.tier));
            } else {
                ImGui::TextDisabled("-");
            }

            // Col 7: Personal Record
            ImGui::TableSetColumnIndex(7);
            auto it = s_cached_records.find(wm.week_number);
            if (it != s_cached_records.end() && (it->second.wins > 0 || it->second.losses > 0)) {
                const auto& rec = it->second;
                if (rec.wins > 0) {
                    ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "%s", TR(rec.highest_diff.c_str()));
                    if (rec.fastest_win_seconds > 0) {
                        ImGui::SameLine();
                        char time_buf[32];
                        std::snprintf(time_buf, sizeof(time_buf), "%02d:%02d", rec.fastest_win_seconds / 60, rec.fastest_win_seconds % 60);
                        ImGui::TextColored(ImVec4(0.9f, 0.9f, 0.9f, 1.0f), "%s", time_buf);
                    }
                    ImGui::SameLine();
                    ImGui::TextDisabled(I18n::GetFormat("Record_WinLoss_Format", "(%dW %dL)"), rec.wins, rec.losses);
                } else {
                    ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), I18n::GetFormat("Defeat_Count_Format", "Defeat (%dL)"), rec.losses);
                }
            } else {
                ImGui::TextDisabled("%s", TR("Unplayed"));
            }

            // Col 8: Games
            ImGui::TableSetColumnIndex(8);
            const int games = it != s_cached_records.end() ? static_cast<int>(it->second.replay_files.size()) : 0;
            const int wins = it != s_cached_records.end() ? it->second.wins : 0;
            const int losses = it != s_cached_records.end() ? it->second.losses : 0;
            ImGui::Text("%d", games);

            // Col 9: Wins and losses
            ImGui::TableSetColumnIndex(9);
            ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "%d", wins);
            ImGui::SameLine(0.0f, 2.0f);
            ImGui::TextDisabled(":");
            ImGui::SameLine(0.0f, 2.0f);
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%d", losses);

            // Col 10: Win rate among decided games
            ImGui::TableSetColumnIndex(10);
            if (wins + losses > 0) {
                const double rate = it->second.winrate;
                const ImVec4 color = rate >= 50.0 ? ImVec4(0.3f, 1.0f, 0.4f, 1.0f) : ImVec4(1.0f, 0.65f, 0.3f, 1.0f);
                ImGui::TextColored(color, "%.1f%%", rate);
            } else {
                ImGui::TextDisabled("-");
            }

            // Col 11: Action
            ImGui::TableSetColumnIndex(11);
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::SmallButton(TR("View Games"))) {
                state.ShowGamesSearch(wm.map_name);
            }
            ImGui::PopID();
        }

        ImGui::EndTable();
    }
}

} // namespace sc2

#include "tab_players.h"
#include "../../app_state.h"
#include "../../db/database.h"
#include "../../replay/player_identity.h"
#include "../../utils/win32_utils.h"
#include "../../i18n/i18n.h"

#include <imgui.h>
#include <vector>

namespace sc2 {

int TabPlayers::s_current_page = 0;
std::string TabPlayers::s_sort_column = "wins";
bool TabPlayers::s_sort_ascending = false;

uint64_t TabPlayers::s_last_revision = 0;
std::string TabPlayers::s_last_search = "";
std::string TabPlayers::s_last_sort_col = "";
bool TabPlayers::s_last_sort_asc = false;
int TabPlayers::s_last_page = -1;
int TabPlayers::s_cached_total_records = 0;
std::vector<PlayerRecord> TabPlayers::s_cached_players;

void TabPlayers::Render(AppState& state) {
    // 1. Search Bar & Controls
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - 420);
    bool search_changed = ImGui::InputTextWithHint("##SearchPlayers",
                             TR("Search_Players_Hint"),
                             state.players_search_buf, sizeof(state.players_search_buf));
    if (search_changed) {
        s_current_page = 0;
    }

    ImGui::SameLine();
    if (ImGui::Button(TR("Clear"), ImVec2(60, 0))) {
        state.players_search_buf[0] = '\0';
        s_current_page = 0;
    }

    ImGui::SameLine();
    ImGui::Text("%s", TR("Sort:"));
    ImGui::SameLine();
    const char* sort_items[] = { TR("Wins"), TR("Losses"), TR("Winrate"), TR("APM"), TR("Name") };
    static int sort_idx = 0;
    ImGui::SetNextItemWidth(100);
    if (ImGui::Combo("##SortCombo", &sort_idx, sort_items, 5)) {
        if (sort_idx == 0) s_sort_column = "wins";
        else if (sort_idx == 1) s_sort_column = "losses";
        else if (sort_idx == 2) s_sort_column = "winrate";
        else if (sort_idx == 3) s_sort_column = "apm";
        else if (sort_idx == 4) s_sort_column = "name";
        s_current_page = 0;
    }

    ImGui::SameLine();
    if (ImGui::Checkbox(s_sort_ascending ? TR("Asc") : TR("Desc"), &s_sort_ascending)) {
        s_current_page = 0;
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // 2. Fetch Players from Database (cached via unified revision)
    uint64_t current_rev = Database::Instance().GetRevision();
    std::string current_search = state.players_search_buf;
    if (s_last_revision != current_rev || current_search != s_last_search ||
        s_sort_column != s_last_sort_col || s_sort_ascending != s_last_sort_asc ||
        s_current_page != s_last_page) {
        int offset = s_current_page * kPageSize;
        s_cached_players = Database::Instance().QueryPlayers(current_search,
                                                             s_sort_column, s_sort_ascending,
                                                             kPageSize, offset, s_cached_total_records);
        s_last_search = current_search;
        s_last_sort_col = s_sort_column;
        s_last_sort_asc = s_sort_ascending;
        s_last_page = s_current_page;
        s_last_revision = current_rev;
    }

    int total_records = s_cached_total_records;
    int total_pages = (total_records > 0) ? ((total_records + kPageSize - 1) / kPageSize) : 1;
    if (s_current_page >= total_pages) {
        s_current_page = total_pages - 1;
        if (s_current_page != s_last_page) {
            int offset = s_current_page * kPageSize;
            s_cached_players = Database::Instance().QueryPlayers(current_search,
                                                                 s_sort_column, s_sort_ascending,
                                                                 kPageSize, offset, s_cached_total_records);
            s_last_page = s_current_page;
        }
    }
    if (s_current_page < 0) s_current_page = 0;

    auto& players = s_cached_players;

    // 3. Render Table
    const ImGuiTableFlags table_flags = ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX |
                                        ImGuiTableFlags_RowBg |
                                        ImGuiTableFlags_BordersOuter |
                                        ImGuiTableFlags_BordersInnerH |
                                        ImGuiTableFlags_Resizable |
                                        ImGuiTableFlags_NoSavedSettings;

    float footer_h = ImGui::GetFrameHeightWithSpacing() + ImGui::GetStyle().ItemSpacing.y + 12.0f;
    float table_height = ImGui::GetContentRegionAvail().y - footer_h;
    const float available_width = ImGui::GetContentRegionAvail().x;
    const float inner_width = available_width > 820.0f ? available_width : 820.0f;
    if (ImGui::BeginTable("PlayersTable", 10, table_flags, ImVec2(0, table_height), inner_width)) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn(TR("Player Name"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(TR("Games"), ImGuiTableColumnFlags_WidthFixed, 60.0f);
        ImGui::TableSetupColumn(TR("Wins"), ImGuiTableColumnFlags_WidthFixed, 55.0f);
        ImGui::TableSetupColumn(TR("Losses"), ImGuiTableColumnFlags_WidthFixed, 55.0f);
        ImGui::TableSetupColumn(TR("Winrate"), ImGuiTableColumnFlags_WidthFixed, 75.0f);
        ImGui::TableSetupColumn(TR("APM"), ImGuiTableColumnFlags_WidthFixed, 55.0f);
        ImGui::TableSetupColumn(TR("Player Note"), ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn(TR("Actions"), ImGuiTableColumnFlags_WidthFixed, 160.0f);
        ImGui::TableSetupColumn(TR("Server"), ImGuiTableColumnFlags_WidthFixed, 65.0f);
        ImGui::TableSetupColumn(TR("Account ID"), ImGuiTableColumnFlags_WidthFixed, 100.0f);
        ImGui::TableHeadersRow();

        for (size_t i = 0; i < players.size(); ++i) {
            auto& p = players[i];
            ImGui::TableNextRow();

            // Col 0: Name
            ImGui::TableSetColumnIndex(0);
            std::string clean_name = Win32Utils::CleanPlayerName(p.name);
            ImGui::Text("%s", clean_name.c_str());

            // Col 1: Games
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%d", p.total_games);

            // Col 2: Wins
            ImGui::TableSetColumnIndex(2);
            ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "%d", p.wins);

            // Col 3: Losses
            ImGui::TableSetColumnIndex(3);
            ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%d", p.losses);

            // Col 4: Winrate
            ImGui::TableSetColumnIndex(4);
            if (p.winrate >= 70.0) {
                ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f), "%.1f%%", p.winrate);
            } else if (p.winrate >= 50.0) {
                ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f), "%.1f%%", p.winrate);
            } else {
                ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "%.1f%%", p.winrate);
            }

            // Col 5: APM
            ImGui::TableSetColumnIndex(5);
            ImGui::Text("%d", p.median_apm);

            // Col 6: Player Note (Inline editable)
            ImGui::TableSetColumnIndex(6);
            ImGui::PushID(static_cast<int>(i * 10 + 1));
            char note_buf[256];
            strncpy_s(note_buf, p.note.c_str(), sizeof(note_buf) - 1);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::InputText("##NoteInput", note_buf, sizeof(note_buf), ImGuiInputTextFlags_EnterReturnsTrue)) {
                p.note = note_buf;
                Database::Instance().SetPlayerNote(p.name, p.note);
            }
            if (ImGui::IsItemDeactivatedAfterEdit()) {
                p.note = note_buf;
                Database::Instance().SetPlayerNote(p.name, p.note);
            }
            ImGui::PopID();

            // Col 7: Actions
            ImGui::TableSetColumnIndex(7);
            ImGui::PushID(static_cast<int>(i * 10 + 2));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4.0f, 0.0f));
            if (ImGui::SmallButton(TR("Notes"))) {
                state.OpenPlayerNoteModal(p.name);
            }
            ImGui::SameLine();
            if (ImGui::SmallButton(TR("Find Games"))) {
                strncpy_s(state.games_search_buf, p.name.c_str(), sizeof(state.games_search_buf) - 1);
                state.request_tab_switch = 1; // switch to Games tab
            }
            ImGui::PopStyleVar();
            ImGui::PopID();

            std::string servers;
            std::string account_ids;
            for (const auto& handle : p.handles) {
                const auto identity = ParseReplayPlayerIdentity(handle);
                if (identity.account_id.empty()) continue;
                if (!account_ids.empty()) {
                    servers += '\n';
                    account_ids += '\n';
                }
                servers += identity.region;
                account_ids += identity.account_id;
            }
            ImGui::TableSetColumnIndex(8);
            if (servers.empty()) ImGui::TextDisabled("-");
            else ImGui::TextUnformatted(servers.c_str());

            ImGui::TableSetColumnIndex(9);
            if (account_ids.empty()) ImGui::TextDisabled("-");
            else ImGui::TextUnformatted(account_ids.c_str());
        }

        ImGui::EndTable();
    }

    // 4. Pagination Footer
    ImGui::Separator();
    ImGui::Text(I18n::GetFormat("page_players_format", "Page %d of %d (Total: %d players)"), s_current_page + 1, total_pages, total_records);

    float btn_bar_w = ImGui::CalcTextSize(TR("<< First")).x + ImGui::CalcTextSize(TR("< Prev")).x +
                      ImGui::CalcTextSize(TR("Next >")).x + ImGui::CalcTextSize(TR("Last >>")).x +
                      (ImGui::GetStyle().FramePadding.x * 2.0f * 4) + (ImGui::GetStyle().ItemSpacing.x * 3) + 20.0f;
    float page_avail = ImGui::GetContentRegionAvail().x;
    if (page_avail > btn_bar_w) {
        ImGui::SameLine(ImGui::GetCursorPosX() + page_avail - btn_bar_w);
    } else {
        ImGui::SameLine();
    }

    if (ImGui::Button(TR("<< First")) && s_current_page > 0) {
        s_current_page = 0;
    }
    ImGui::SameLine();
    if (ImGui::Button(TR("< Prev")) && s_current_page > 0) {
        s_current_page--;
    }
    ImGui::SameLine();
    if (ImGui::Button(TR("Next >")) && s_current_page < total_pages - 1) {
        s_current_page++;
    }
    ImGui::SameLine();
    if (ImGui::Button(TR("Last >>")) && s_current_page < total_pages - 1) {
        s_current_page = total_pages - 1;
    }
}

} // namespace sc2

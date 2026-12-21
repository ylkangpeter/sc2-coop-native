#include "database.h"
#include "../replay/player_identity.h"
#include "../utils/win32_utils.h"
#include <set>
#include <algorithm>
#include "sqlite_raii.h"
#include <sqlite3.h>
#include <iostream>
#include <ctime>

namespace sc2 {

std::vector<PlayerRecord> Database::QueryPlayers(const std::string& search_filter,
                                                  const std::string& sort_column,
                                                  bool sort_ascending,
                                                  int limit, int offset,
                                                  int& out_total_count, const std::string& player_key) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    std::vector<PlayerRecord> players;
    out_total_count = 0;
    if (!m_db) return players;

    const std::string accounts = R"(
        WITH replay_owners AS (
            SELECT file_path, file_mtime, region, result, p1_name, p2_name, p1_handle, p2_handle, p1_apm, p2_apm,
                   replay_owner_is_p2(file_path, p1_handle, p2_handle) AS p2_is_owner
            FROM replays
        ),
        ally_slots AS (
            SELECT CASE WHEN p2_is_owner THEN p1_name ELSE p2_name END AS player_name,
                   CASE WHEN p2_is_owner THEN p1_apm ELSE p2_apm END AS player_apm,
                   CASE WHEN p2_is_owner THEN p1_handle ELSE p2_handle END AS player_handle,
                   region, result, file_mtime, file_path
            FROM replay_owners
        ),
        ally_replays AS MATERIALIZED (
            SELECT *, replay_player_key(COALESCE(region, ''), player_name, player_handle) AS player_key
            FROM ally_slots
            WHERE player_name IS NOT NULL AND player_name != ''
              AND player_name NOT IN ('莫比斯军团', '埃蒙的部队', "Amon's Forces", 'Moebius Forces', '埃蒙')
        ),
        ranked AS (
            SELECT *,
                   ROW_NUMBER() OVER (PARTITION BY player_key ORDER BY file_mtime DESC, file_path) AS position,
                   COUNT(*) OVER account_games AS total_games,
                   SUM(result IS 'Victory') OVER account_games AS wins,
                   SUM(result IS 'Defeat') OVER account_games AS losses,
                   ROUND(AVG(player_apm) OVER account_games) AS median_apm
            FROM ally_replays
            WINDOW account_games AS (PARTITION BY player_key)
        ),
        legacy_notes AS (
            SELECT MIN(a.player_key) AS player_key, n.note, n.updated_at, n.player_name
            FROM player_notes n JOIN ally_replays a ON a.player_name = n.player_name
            GROUP BY n.player_name
            HAVING COUNT(DISTINCT a.player_key) = 1
        ),
        ranked_legacy_notes AS (
            SELECT *, ROW_NUMBER() OVER (PARTITION BY player_key ORDER BY updated_at DESC, player_name) AS position
            FROM legacy_notes
        ),
        account_rows AS (
            SELECT r.player_key, r.player_name, r.player_handle, r.region, r.total_games, r.wins, r.losses,
                   ROUND(100.0 * r.wins / NULLIF(r.wins + r.losses, 0), 1) AS winrate,
                   r.median_apm, r.file_mtime,
                   COALESCE(n.note, l.note, '') AS note
            FROM ranked r
            LEFT JOIN player_account_notes n ON n.player_key = r.player_key
            LEFT JOIN ranked_legacy_notes l ON l.player_key = r.player_key AND l.position = 1
            WHERE r.position = 1
        )
    )";

    std::string where_clause;
    if (!player_key.empty()) {
        where_clause = " WHERE a.player_key = ?";
    } else if (!search_filter.empty()) {
        where_clause = R"( WHERE a.note LIKE ? OR a.player_key LIKE ? OR a.player_key IN (
            SELECT player_key FROM ally_replays WHERE player_name LIKE ?
        ))";
    }
    const auto bind_filter = [&](SqliteStmt& stmt) {
        if (!player_key.empty()) {
            stmt.BindText(1, player_key);
            return 2;
        }
        if (search_filter.empty()) return 1;
        const std::string pattern = "%" + search_filter + "%";
        stmt.BindText(1, pattern);
        stmt.BindText(2, pattern);
        stmt.BindText(3, pattern);
        return 4;
    };

    std::string order_sql = "wins";
    if (sort_column == "losses") order_sql = "losses";
    else if (sort_column == "winrate") order_sql = "winrate";
    else if (sort_column == "apm") order_sql = "median_apm";
    else if (sort_column == "name") order_sql = "player_name";
    else if (sort_column == "total_games") order_sql = "total_games";

    const std::string query_sql = accounts + R"(
        SELECT player_name, total_games, wins, losses, winrate, median_apm, file_mtime, note,
               player_key, player_handle, region, COUNT(*) OVER ()
        FROM account_rows a
    )" + where_clause + " ORDER BY " + order_sql + (sort_ascending ? " ASC" : " DESC") +
        ", player_key LIMIT ? OFFSET ?;";
    SqliteStmt stmt(m_db, query_sql);
    if (!stmt.IsValid()) {
        std::cerr << "[DB ERROR] QueryPlayers prepare failed: " << sqlite3_errmsg(m_db) << "\n";
        return players;
    }

    int param_idx = bind_filter(stmt);
    stmt.BindInt(param_idx++, limit);
    stmt.BindInt(param_idx, offset);

    while (stmt.Step() == SQLITE_ROW) {
        PlayerRecord player;
        player.name = stmt.ColumnText(0);
        player.total_games = stmt.ColumnInt(1);
        player.wins = stmt.ColumnInt(2);
        player.losses = stmt.ColumnInt(3);
        player.winrate = stmt.ColumnDouble(4);
        player.median_apm = stmt.ColumnInt(5);
        player.last_played_mtime = stmt.ColumnInt64(6);
        player.note = stmt.ColumnText(7);
        player.key = stmt.ColumnText(8);
        player.handle = stmt.ColumnText(9);
        player.region = stmt.ColumnText(10);
        out_total_count = stmt.ColumnInt(11);
        players.push_back(std::move(player));
    }

    // An empty page past the end still needs the total so the UI can clamp its page.
    if (players.empty() && (offset > 0 || limit == 0)) {
        SqliteStmt count_stmt(m_db, accounts + "SELECT COUNT(*) FROM account_rows a" + where_clause);
        if (count_stmt.IsValid()) {
            bind_filter(count_stmt);
            if (count_stmt.Step() == SQLITE_ROW) out_total_count = count_stmt.ColumnInt(0);
        }
    }

    return players;
}

// The client reports two names but no account IDs. Use the replay owner to
// identify our slot, and count only matches where the other slot was the ally.
PlayerRecord Database::LiveAllyHistory(const std::string& first, const std::string& second, int64_t session_start) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_db || first.empty() || second.empty()) return {};
    SqliteStmt rows(m_db, R"(
        SELECT replay_owner_is_p2(file_path, p1_handle, p2_handle),
               p1_name, p2_name, p1_apm, p2_apm, p1_handle, p2_handle, region, result, file_mtime
        FROM replays
    )");
    if (!rows.IsValid()) return {};
    struct Match {
        std::string region, key, result;
        int apm;
        int64_t played;
    };
    struct Candidate {
        std::string name;
        int owned = 0;
        std::set<std::string> regions, session_regions;
        std::vector<Match> matches;
    };
    Candidate candidates[] = {{first}, {second}};
    while (rows.Step() == SQLITE_ROW) {
        int owner = rows.ColumnInt(0);
        int ally = 1 - owner;
        auto me = Win32Utils::CleanPlayerName(rows.ColumnText(1 + owner));
        auto other = Win32Utils::CleanPlayerName(rows.ColumnText(1 + ally));
        auto region = rows.ColumnText(7);
        if (region == "Global" || region == "-") region.clear();
        for (auto& c : candidates) {
            if (c.name == me) {
                ++c.owned;
                if (!region.empty()) {
                    c.regions.insert(region);
                    if (session_start > 0 && rows.ColumnInt64(9) >= session_start)
                        c.session_regions.insert(region);
                }
            }
            if (c.name == other) {
                auto key = ReplayPlayerKey(region, rows.ColumnText(1 + ally), rows.ColumnText(5 + ally));
                c.matches.push_back({region, key, rows.ColumnText(8), rows.ColumnInt(3 + ally), rows.ColumnInt64(9)});
            }
        }
    }
    if (first != second && candidates[0].owned == candidates[1].owned) return {};
    int local = candidates[1].owned > candidates[0].owned ? 1 : 0;
    const auto& me = candidates[local];
    const auto& ally = candidates[1 - local];
    const auto& regions = me.session_regions.empty() ? me.regions : me.session_regions;
    PlayerRecord result;
    result.name = ally.name;
    if (regions.size() == 1) result.region = *regions.begin();
    std::set<std::string> keys;
    int64_t apm = 0;
    for (const auto& m : ally.matches) {
        if (!result.region.empty() && result.region != m.region) continue;
        result.last_played_mtime = std::max(result.last_played_mtime, m.played);
        ++result.total_games;
        result.wins += m.result == "Victory";
        result.losses += m.result == "Defeat";
        apm += m.apm;
        keys.insert(m.key);
    }
    int decided = result.wins + result.losses;
    if (decided) result.winrate = 100.0 * result.wins / decided;
    if (result.total_games) result.median_apm = int((apm + result.total_games / 2) / result.total_games);
    if (keys.size() == 1) {
        result.note = GetPlayerNote(result.name, *keys.begin());
        if (result.note.empty() && ally.matches.size() == size_t(result.total_games))
            result.note = GetPlayerNote(result.name);
    }
    return result;
}

bool Database::SetPlayerNote(const std::string& player_name, const std::string& note,
                             const std::string& player_key) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_db) return false;
    const char* sql = player_key.empty()
        ? "INSERT OR REPLACE INTO player_notes (player_name, note, updated_at) VALUES (?, ?, ?);"
        : "INSERT OR REPLACE INTO player_account_notes (player_key, note, updated_at) VALUES (?, ?, ?);";
    SqliteStmt stmt(m_db, sql);
    if (!stmt.IsValid()) return false;

    stmt.BindText(1, player_key.empty() ? player_name : player_key);
    stmt.BindText(2, note);
    stmt.BindInt64(3, time(nullptr));

    bool ok = (stmt.Step() == SQLITE_DONE);
    if (ok) BumpRevision();
    return ok;
}

std::string Database::GetPlayerNote(const std::string& player_name, const std::string& player_key) {
    std::lock_guard<std::recursive_mutex> lock(m_mutex);
    if (!m_db) return "";
    const char* sql = player_key.empty()
        ? "SELECT note FROM player_notes WHERE player_name = ?;"
        : "SELECT note FROM player_account_notes WHERE player_key = ?;";
    SqliteStmt stmt(m_db, sql);
    if (!stmt.IsValid()) return "";
    stmt.BindText(1, player_key.empty() ? player_name : player_key);
    if (stmt.Step() == SQLITE_ROW) return stmt.ColumnText(0);
    return "";
}

} // namespace sc2

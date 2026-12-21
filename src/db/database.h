#pragma once

#include <string>
#include <vector>
#include <unordered_map>
#include <unordered_set>
#include <memory>
#include <optional>
#include <mutex>
#include <atomic>
#include "../replay/replay_types.h"
#include "../replay/replay_file_state.h"

struct sqlite3;

namespace sc2 {

struct PlayerRecord {
    std::string name;
    int total_games = 0;
    int wins = 0;
    int losses = 0;
    double winrate = 0.0;
    int median_apm = 0;
    double median_kill_share = 50.0;
    std::string top_commander = "-";
    double top_commander_freq = 0.0;
    std::string note;
    int64_t last_played_mtime = 0;
    std::string key;
    std::string handle;
    std::string region;
};

struct MapStat {
    std::string map_name;
    int fastest_seconds = 0;
    std::string fastest_str = "-";
    int avg_seconds = 0;
    std::string avg_str = "-";
    int wins = 0;
    int losses = 0;
    double winrate = 0.0;
    double frequency = 0.0;
    double bonus_rate = 100.0;
};

struct CommanderStat {
    std::string commander;
    int total_games = 0;
    int wins = 0;
    int losses = 0;
    double winrate = 0.0;
    double frequency = 0.0;
    int avg_apm = 0;
    double avg_kill_share = 50.0;
    int64_t total_duration_seconds = 0;
    double time_share = 0.0;
};

struct StatsFilter {
    bool casual = true;
    bool normal = true;
    bool hard = true;
    bool brutal = true;
    bool brutal_plus = true;

    bool region_na = true;
    bool region_eu = true;
    bool region_kr = true;
    bool region_cn = true;

    bool normal_games = true;
    bool mutations = true;
    bool wins_only = false;

    std::string date_from;
    std::string date_to;
    int min_length_minutes = 0;
    int max_length_minutes = 1000;
    std::string ally_name_filter;

    bool operator==(const StatsFilter& o) const {
        return casual == o.casual &&
               normal == o.normal &&
               hard == o.hard &&
               brutal == o.brutal &&
               brutal_plus == o.brutal_plus &&
               region_na == o.region_na &&
               region_eu == o.region_eu &&
               region_kr == o.region_kr &&
               region_cn == o.region_cn &&
               normal_games == o.normal_games &&
               mutations == o.mutations &&
               wins_only == o.wins_only &&
               date_from == o.date_from &&
               date_to == o.date_to &&
               min_length_minutes == o.min_length_minutes &&
               max_length_minutes == o.max_length_minutes &&
               ally_name_filter == o.ally_name_filter;
    }
    bool operator!=(const StatsFilter& o) const { return !(*this == o); }
};

struct DifficultyStat {
    std::string difficulty; // "Casual", "Normal", "Hard", "Brutal", "Brutal+1", ..., "Brutal+6"
    int wins = 0;
    int losses = 0;
    int total = 0;
    double winrate = 0.0;
};

struct RegionStat {
    std::string region;     // "NA", "EU", "KR", "CN"
    int wins = 0;
    int losses = 0;
    int total = 0;
    double winrate = 0.0;
};

struct DailyCareerStat {
    int64_t day_epoch_seconds = 0;
    int64_t total_duration_seconds = 0;
    int total_games = 0;
};

struct StatsSummary {
    int total_games = 0;
    int total_wins = 0;
    int total_losses = 0;
    double overall_winrate = 0.0;
    int64_t total_duration_seconds = 0;
    int avg_duration_seconds = 0;
    int longest_duration_seconds = 0;
    int shortest_duration_seconds = 0;
    std::string first_game_date;
    std::string last_game_date;
    int active_days = 0;
    std::vector<DailyCareerStat> daily_activity;
    std::vector<DifficultyStat> difficulties;
    std::vector<RegionStat> regions;
    std::vector<MapStat> maps;
    std::vector<CommanderStat> my_commanders;
    std::vector<CommanderStat> ally_commanders;
};

class Database {
public:
    static Database& Instance();

    bool Open(const std::string& db_path);
    void Close();
    bool IsOpen() const { return m_db != nullptr; }

    // Replay CRUD
    bool SaveReplay(const ReplayRecord& rec);
    // Commit a matching queued version and its fingerprint; full records also retire the work.
    bool SaveScannedReplay(const ReplayRecord& rec, const ReplayFileState& state,
                           const std::string& root);
    bool BatchSaveReplays(const std::vector<ReplayRecord>& recs);
    bool HasReplay(const std::string& file_path);
    bool HasValidReplay(const std::string& file_path);
    int64_t GetReplayMtime(const std::string& file_path);
    std::unordered_set<std::string> GetAllReplayPaths();
    std::unordered_set<std::string> GetValidReplayPaths();
    std::unordered_map<std::string, int64_t> GetValidReplayMtimes();
    std::unordered_map<std::string, int64_t> GetIndexedReplayMtimes();
    std::unordered_map<std::string, ReplayFileState> GetReplayFileStates();
    std::optional<ReplayFileState> GetReplayFileState(const std::string& path);
    int64_t GetReplayScanWatermark(const std::string& root);
    bool QueueReplayChanges(const std::string& root, int64_t through,
                            const std::vector<ReplayScanEntry>& entries, bool force_reparse = false);
    std::vector<ReplayScanEntry> GetPendingReplayChanges(const std::string& root);
    bool CompleteReplayChange(const std::string& root, const ReplayScanEntry& entry);
    bool ResetReplayScan(const std::string& root);
    bool SaveReplayFileState(const std::string& path, const ReplayFileState& state);
    bool HasFailedReplayHash(const std::string& sha256);
    bool ClearReplayFileStates();
    std::vector<std::string> GetCorruptedReplayPaths();
    std::unordered_set<std::string> GetDifficultyRepairPaths();
    void SanitizeInvalidPrestiges();
    void MarkDifficultyFixComplete();
    int GetTotalReplayCount();
    int GetFailedReplayCount();

    // Query games for Games Tab
    std::vector<ReplayRecord> QueryReplays(const std::string& search_query,
                                          int limit, int offset,
                                          int& out_total_count, const std::string& ally_key = {});

    // Loads the optional compressed post-game details for an already queried replay.
    bool LoadReplayDetails(ReplayRecord& replay, int64_t* row_id = nullptr);
    bool UpdateReplayDetails(const ReplayRecord& replay, int64_t row_id);
    std::vector<std::pair<std::string, int64_t>> GetReplaysWithoutBrutalPlusMutators();
    bool UpdateBrutalPlusMutators(const ReplayRecord& replay, int64_t row_id);
    // Removes cached details while retaining the historical summary row.
    bool ClearReplayDetails(const std::string& file_path);

    // Query players for Players Tab
    std::vector<PlayerRecord> QueryPlayers(const std::string& search_filter,
                                          const std::string& sort_column,
                                          bool sort_ascending,
                                          int limit, int offset,
                                          int& out_total_count, const std::string& player_key = {});

    PlayerRecord LiveAllyHistory(const std::string& first, const std::string& second, int64_t session_start);

    // Player Notes
    bool SetPlayerNote(const std::string& player_name, const std::string& note,
                       const std::string& player_key = {});
    std::string GetPlayerNote(const std::string& player_name, const std::string& player_key = {});

    // Chat update
    bool UpdateReplayChat(const std::string& file_path, const std::string& chat_json);

    // Settings storage
    bool SetSetting(const std::string& key, const std::string& value);
    std::string GetSetting(const std::string& key, const std::string& default_val = "");

    // Stats calculations
    StatsSummary CalculateStats(const StatsFilter& filter);
    int GetFastestSecondsForMap(const std::string& map_name);

    // Weekly mutation history matching
    struct WeeklyRecord {
        int wins = 0;
        int losses = 0;
        double winrate = 0.0;
        std::string highest_diff;
        int fastest_win_seconds = 0;
        std::vector<std::string> replay_files;
    };
    WeeklyRecord QueryWeeklyRecord(const std::string& map_name, const std::vector<std::string>& mutators);
    std::unordered_map<int, WeeklyRecord> QueryAllWeeklyRecords();
    void RepairWeeklyMutationsIfNeeded();
    void AlignPlayerSlotsWithUserAccount();

    // Data revision for global UI cache invalidation
    uint64_t GetRevision() const { return m_revision.load(); }
    void BumpRevision() { m_revision.fetch_add(1); }

    // Export
    bool DumpAllToJson(const std::string& output_path);

private:
    bool WriteReplays(const std::vector<ReplayRecord>& recs, const ReplayFileState* state,
                      const std::string& root = {});
    bool MigrateDetailsStorage();
    Database() = default;
    ~Database();

    mutable std::recursive_mutex m_mutex;
    sqlite3* m_db = nullptr;
    std::atomic<uint64_t> m_revision{1};
};

} // namespace sc2

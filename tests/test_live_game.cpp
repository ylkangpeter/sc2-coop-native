#include "../src/replay/live_game.h"
#include "../src/ui/hud/ally_toast.h"
#include "../src/i18n/i18n.h"
#include <cassert>
#include <utility>

int main() {
    sc2::I18n::Init("zh_CN");
    using sc2::AllyToastWindow;
    assert(AllyToastWindow::FormatLastPlayed(0, 500).empty());
    assert(AllyToastWindow::FormatLastPlayed(501, 500).empty());
    assert(AllyToastWindow::FormatLastPlayed(450, 500) == "上次合作  刚刚");
    assert(AllyToastWindow::FormatLastPlayed(100, 100 + 183300) == "上次合作  2天 2小时 55分钟前");
    sc2::I18n::SetLanguage("en_US");
    assert(AllyToastWindow::FormatLastPlayed(100, 3700) == "Last played together  1h ago");
    sc2::LiveGame live;
    auto game = [](int seconds, std::string result = "Undecided") {
        return R"({"isReplay":false,"displayTime":)" + std::to_string(seconds) +
            R"(,"players":[{"id":2,"type":"user","name":"<Tag> Ally","result":")" + result +
            R"("},{"id":1,"type":"user","name":"Me","result":"Undecided"},{"id":3,"type":"computer"}]})";
    };
    assert(!live.Started(game(15, "Victory")));
    assert(!live.Started(game(0)));
    assert(!live.Started(game(0)));
    assert(live.Started(game(1)));
    assert(live.Names()[0] == "Me" && live.Names()[1] == "Ally");
    assert(!live.Started("bad response"));
    assert(!live.Started(game(2)));
    assert(!live.Started(game(100)));
    assert(!live.Started(game(1)));
    assert(live.Started(game(3)));
    assert(!live.Started(game(4, "Defeat")));
    assert(!live.Started(game(100)));
    assert(!live.Started(game(101)));
    assert(!live.Started(game(0)));
    auto replay = game(1);
    replay.replace(replay.find("false"), 5, "true");
    assert(!live.Started(replay));
    auto versus = game(1);
    versus.erase(versus.find(",{\"id\":3"));
    assert(!live.Started(versus + "]}"));

    auto& db = sc2::Database::Instance();
    assert(db.Open(":memory:"));
    sc2::ReplayRecord r;
    r.file_path = "5-S2-1-123/first.SC2Replay";
    r.region = "CN";
    r.file_mtime = 200;
    r.result = "Victory";
    r.p1.name = "Me";
    r.p1.handle = "5-S2-1-123";
    r.p2.name = "&lt;Tag&gt;<sp/>Ally";
    r.p2.handle = "5-S2-1-456";
    r.p2.apm = 120;
    db.SaveReplay(r);
    db.SetPlayerNote("Ally", "CN note", r.p2.handle);
    auto cn = db.LiveAllyHistory("Ally", "Me", 0);
    assert(cn.region == "CN" && cn.total_games == 1 && cn.note == "CN note");
    std::swap(r.p1, r.p2);
    r.p1.name = "Ally";
    r.p1.apm = 180;
    r.p1.handle = "2-S2-1-456";
    r.p2.handle = "2-S2-1-123";
    r.region = "EU";
    r.file_path = "2-S2-1-123/second.SC2Replay";
    r.file_mtime = 100;
    r.result = "Defeat";
    db.SaveReplay(r);
    auto all = db.LiveAllyHistory("Me", "Ally", 0);
    assert(all.region.empty() && all.total_games == 2 && all.winrate == 50);
    assert(all.last_played_mtime == 200);
    assert(all.median_apm == 150 && all.note.empty());
    auto session = db.LiveAllyHistory("Me", "Ally", 150);
    assert(session.region == "CN" && session.total_games == 1 && session.wins == 1);
    assert(db.LiveAllyHistory("Me", "All", 0).total_games == 0);
    assert(db.LiveAllyHistory("Unknown", "Other", 0).name.empty());
    db.Close();
}

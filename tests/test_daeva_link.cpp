#include "test_framework.hpp"
#include "app/app_settings.hpp"
#include "app/daeva_link.hpp"
#include "common/config/json.hpp"
#include "meter/fight_detail.hpp"

#include <chrono>
#include <memory>
#include <string>
#include <vector>

using namespace aion2;
using namespace aion2::app;
using namespace std::chrono_literals;

namespace {

const std::string kCode = "ds_" + std::string(32, 'a');
constexpr Micros kNow = 1'797'000'000'000'000;

pvp::PvpRecord record(Micros ts, pvp::PvpKind kind = pvp::PvpKind::Kill) {
    pvp::PvpRecord r;
    r.ts = ts;
    r.kind = kind;
    r.map_id = 600021;
    r.opponent.name = "Secretname";
    r.opponent.legion = "Secretlegion";
    r.opponent.server = 2012;
    r.opponent.cls = game::AionClass::Cleric;
    r.opponent.level = 45;
    r.opponent.combat_power = 251000;
    r.opponent.abyss_rank = 3;
    return r;
}

/// A site that answers `status` and remembers what it was asked.
struct Site {
    std::optional<int> status{200};
    std::string answer{R"({"personajes":["Daeva"]})"};
    int checks{0};
    std::vector<std::string> posts;
    std::vector<os::HttpRequest> requests;

    std::optional<os::HttpResponse> reply(const os::HttpRequest& r, std::string* error) {
        requests.push_back(r);
        if (!status) {
            *error = "host not found";
            return std::nullopt;
        }
        os::HttpResponse out;
        out.status = *status;
        out.body.assign(answer.begin(), answer.end());
        return out;
    }
    DaevaLink::Get get() {
        return [this](const os::HttpRequest& r, std::string* e) { ++checks; return reply(r, e); };
    }
    DaevaLink::Post post() {
        return [this](const os::HttpRequest& r, std::string_view b, std::string* e) {
            posts.emplace_back(b);
            return reply(r, e);
        };
    }
};

meter::FightSummary boss_fight(Micros start) {
    meter::FightSummary f;
    f.map_id = 600021;
    f.start_ts = start;
    f.duration_s = 120.4;
    f.boss.id = 9;
    f.boss.npc_code = 2'301'234;
    f.boss.label = "Kromede";
    f.boss.is_boss = true;
    f.boss.killed = true;
    f.has_casts = true;
    meter::CombatantTotals me;
    me.id = 1;
    me.name = "Daeva";
    me.is_local = true;
    me.dps = 90000.6;
    me.share = 0.25;
    me.active_s = 60.2;
    me.casts = 100;
    me.hits.hits = 200;
    me.hits.crits = 80;
    me.hits.back = 100;
    me.damage = 1000;
    me.skills.resize(1);
    me.skills[0].code = 11100000;
    me.skills[0].damage = 250;
    me.cast_skills = {{11100000, 8, 0.0, 100.0}, {11390000, 2, 1.0, 60.0}, {99999999, 1, 2.0, 2.0}};
    meter::CombatantTotals other = me;
    other.id = 2;
    other.name = "Secretname";
    other.is_local = false;
    other.dps = 777777;
    f.combatants = {other, me};
    auto detail = std::make_shared<meter::FightDetail>();
    detail->deaths.resize(3);
    detail->deaths[0].player = 1;
    detail->deaths[1].player = 2;
    detail->deaths[1].name = "Secretname";
    detail->deaths[2].player = 2;
    const auto buff = [&](uint32_t key, uint32_t target, const char* caster, double s) {
        meter::EffectUptimeRow e;
        e.key = key;
        e.target = target;
        e.caster = caster;
        e.active_s = s;
        detail->effects.push_back(e);
    };
    buff(11390000, 1, "Daeva", 60.2);      // Rage Burst: theirs, on themselves.
    buff(11800000, 1, "Daeva", 120.0);     // Murderous Burst is a passive.
    buff(22101031, 1, "Daeva", 120.0);     // A scroll.
    buff(11410000, 1, "Secretname", 50.0); // Someone else's.
    buff(11410000, 2, "Daeva", 50.0);      // On someone else.
    f.detail = std::move(detail);
    return f;
}

meter::HistoryEntry saved(Micros start, bool is_boss = true) {
    meter::HistoryEntry e;
    e.file = std::to_string(start) + ".json";
    e.start_ts = start;
    e.is_boss = is_boss;
    return e;
}

const DaevaLink::Clock::time_point kStart{1h};

/// On, with the code checked.
void link_up(DaevaLink& link) {
    link.configure({true, kCode}, kNow);
    TEST_ASSERT_TRUE(link.pump(kStart));
}

} // namespace

TEST_CASE(DaevaLink, AcceptsOnlyWholeCodes) {
    TEST_ASSERT_TRUE(plausible_daeva_code(kCode));
    TEST_ASSERT_FALSE(plausible_daeva_code(""));
    TEST_ASSERT_FALSE(plausible_daeva_code(kCode + "a"));
    TEST_ASSERT_FALSE(plausible_daeva_code("xx_" + std::string(32, 'a')));
    TEST_ASSERT_FALSE(plausible_daeva_code("ds_" + std::string(30, 'a') + "\r\n"));
}

TEST_CASE(DaevaLink, NeverSaysWhoTheOpponentWas) {
    pvp::PvpRecord r = record(kNow);
    r.has_ranking_points = true;
    r.ranking_points = -12;
    r.has_abyss_points = true;
    r.abyss_points = 300;
    r.abyss_points_unknown = true;
    const std::string json = daeva_pvp_json("Daeva", std::vector{r});
    TEST_ASSERT(json.find("Secret") == std::string::npos);
    TEST_ASSERT(json.find("2012") == std::string::npos);
    const auto parsed = config::JsonValue::parse(json);
    TEST_ASSERT_TRUE(parsed.has_value());
    TEST_ASSERT_EQ((*parsed)["personaje"].as_string(), std::string("Daeva"));
    const config::JsonValue& first = (*parsed)["registros"].as_array()[0];
    TEST_ASSERT_EQ(first["tipo"].as_string(), std::string("baja"));
    TEST_ASSERT(json.find("\"cuando\":1797000000000") != std::string::npos);
    TEST_ASSERT_EQ(first["clase"].as_string(), std::string("Cleric"));
    TEST_ASSERT_EQ(first["poder"].as_int(), 251000);
    TEST_ASSERT_EQ(first["puntos_rango"].as_int(), -12);
    TEST_ASSERT_FALSE(first.contains("puntos_abismo"));
}

TEST_CASE(DaevaLink, SendsNothingUntilTurnedOn) {
    Site site;
    DaevaLink link(site.get(), site.post());
    const std::vector feed{record(kNow)};
    link.observe("Daeva", feed, kNow + 10'000'000);
    TEST_ASSERT_FALSE(link.pump(kStart));
    link.configure({false, kCode}, kNow);
    link.observe("Daeva", feed, kNow + 10'000'000);
    TEST_ASSERT_FALSE(link.pump(kStart));
    link.configure({true, ""}, kNow);
    link.observe("Daeva", feed, kNow + 10'000'000);
    TEST_ASSERT_FALSE(link.pump(kStart));
    TEST_ASSERT(link.status().state == DaevaState::NoCode);
    TEST_ASSERT(site.requests.empty());
}

TEST_CASE(DaevaLink, SendsEachRecordOnceWithItsLatePoints) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    TEST_ASSERT_EQ(site.checks, 1);
    TEST_ASSERT_EQ(link.status().characters->size(), size_t{1});

    // Made before it was turned on: not sent.
    std::vector feed{record(kNow + 1'000'000), record(kNow - 1)};
    link.observe("Daeva", feed, kNow + 1'100'000);
    TEST_ASSERT_FALSE(link.pump(kStart));
    feed[0].has_ranking_points = true;
    feed[0].ranking_points = 77;
    link.observe("Daeva", feed, kNow + 1'000'000 + DaevaLink::kSettle);
    TEST_ASSERT_TRUE(link.pump(kStart));
    link.observe("Daeva", feed, kNow + 60'000'000);
    TEST_ASSERT_FALSE(link.pump(kStart + 1min));
    TEST_ASSERT_EQ(site.posts.size(), size_t{1});
    TEST_ASSERT(site.posts[0].find("\"puntos_rango\":77") != std::string::npos);
    TEST_ASSERT_EQ(link.status().sent, size_t{1});
    for (const os::HttpRequest& r : site.requests) TEST_ASSERT_FALSE(r.follow_redirects);
}

TEST_CASE(DaevaLink, WaitsForTheCharacterName) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    const std::vector feed{record(kNow)};
    link.observe("", feed, kNow + 10'000'000);
    TEST_ASSERT_FALSE(link.pump(kStart));
    link.observe("Daeva", feed, kNow + 11'000'000);
    TEST_ASSERT_TRUE(link.pump(kStart));
}

TEST_CASE(DaevaLink, TriesAgainLaterWhenTheSiteIsDown) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    link.observe("Daeva", std::vector{record(kNow)}, kNow + 10'000'000);
    site.status.reset();
    TEST_ASSERT_TRUE(link.pump(kStart));
    TEST_ASSERT(link.status().state == DaevaState::Retrying);
    TEST_ASSERT_FALSE(link.pump(kStart + 1s));
    site.status = 429;
    TEST_ASSERT_TRUE(link.pump(kStart + 16s));
    TEST_ASSERT_FALSE(link.pump(kStart + 40s));
    site.status = 200;
    TEST_ASSERT_TRUE(link.pump(kStart + 2min));
    TEST_ASSERT_EQ(link.status().waiting, size_t{0});
    TEST_ASSERT(link.status().state == DaevaState::Ready);
}

TEST_CASE(DaevaLink, StopsAtACodeTheSiteDoesNotKnow) {
    Site site;
    site.status = 401;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    TEST_ASSERT(link.status().state == DaevaState::BadCode);
    link.observe("Daeva", std::vector{record(kNow)}, kNow + 10'000'000);
    TEST_ASSERT_FALSE(link.pump(kStart + 1h));
    site.status = 200;
    link.check_now();
    TEST_ASSERT_TRUE(link.pump(kStart + 1h));
    TEST_ASSERT_TRUE(link.pump(kStart + 1h));
    TEST_ASSERT_EQ(site.posts.size(), size_t{1});
}

TEST_CASE(DaevaLink, HoldsACharacterNotOnTheAccountAndSendsTheRest) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    const std::vector first{record(kNow)};
    link.observe("Other", first, kNow + 10'000'000);
    site.status = 409;
    TEST_ASSERT_TRUE(link.pump(kStart));
    TEST_ASSERT_EQ(link.status().unlinked, size_t{1});
    site.status = 200;
    link.observe("Daeva", std::vector{record(kNow + 20'000'000), first[0]}, kNow + 30'000'000);
    TEST_ASSERT_TRUE(link.pump(kStart));
    TEST_ASSERT_FALSE(link.pump(kStart));
    TEST_ASSERT(site.posts[1].find("\"Daeva\"") != std::string::npos);
    TEST_ASSERT_TRUE(link.pump(kStart + 11min));
    TEST_ASSERT_EQ(link.status().waiting, size_t{0});
}

TEST_CASE(DaevaLink, SplitsLongQueuesAndDropsWhatIsRefused) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    std::vector<pvp::PvpRecord> feed;
    for (int i = 0; i < 130; ++i) feed.push_back(record(kNow + i * 1000));
    link.observe("Daeva", feed, kNow + 10'000'000);
    TEST_ASSERT_TRUE(link.pump(kStart));
    TEST_ASSERT_EQ(link.status().waiting, size_t{30});
    site.status = 400;
    TEST_ASSERT_TRUE(link.pump(kStart));
    TEST_ASSERT_EQ(link.status().waiting, size_t{0});
    TEST_ASSERT_EQ(link.status().sent, size_t{100});
}

TEST_CASE(DaevaLink, ANewCodeStartsOver) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    link.observe("Daeva", std::vector{record(kNow)}, kNow + 10'000'000);
    link.configure({true, "ds_" + std::string(32, 'b')}, kNow + 11'000'000);
    TEST_ASSERT_EQ(link.status().waiting, size_t{0});
    TEST_ASSERT_TRUE(link.pump(kStart));
    TEST_ASSERT_FALSE(link.pump(kStart));
    TEST_ASSERT(site.posts.empty());
}

TEST_CASE(DaevaLink, TheWorkerSendsWhatIsLeftOnClosing) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link);
    link.start();
    link.observe("Daeva", std::vector{record(kNow)}, kNow + 1000);
    link.stop();
    TEST_ASSERT_EQ(site.posts.size(), size_t{1});
}

TEST_CASE(DaevaLink, SettingsKeepTheCodeAndDropABrokenOne) {
    AppSettings s;
    TEST_ASSERT_FALSE(s.daeva.enabled);
    TEST_ASSERT_FALSE(s.daeva.fights);
    s.daeva = {true, kCode, true};
    TEST_ASSERT(settings_from_json(settings_to_json(s)).daeva == s.daeva);
    s.daeva.code = "ds_short";
    TEST_ASSERT(settings_from_json(settings_to_json(s)).daeva.code.empty());
}

TEST_CASE(DaevaLink, AFightSaysOnlyWhatTheLocalPlayerDid) {
    const auto fight = daeva_fight(boss_fight(kNow));
    TEST_ASSERT_TRUE(fight.has_value());
    const std::string json = daeva_fights_json("Daeva", std::vector{*fight});
    TEST_ASSERT(json.find("Secret") == std::string::npos);
    TEST_ASSERT(json.find("777777") == std::string::npos);
    const auto parsed = config::JsonValue::parse(json);
    TEST_ASSERT_TRUE(parsed.has_value());
    TEST_ASSERT_EQ((*parsed)["personaje"].as_string(), std::string("Daeva"));
    const config::JsonValue& f = (*parsed)["peleas"].as_array()[0];
    TEST_ASSERT(json.find("\"cuando\":1797000000000") != std::string::npos);
    TEST_ASSERT_EQ(f["duracion"].as_int(), 120);
    TEST_ASSERT_EQ(f["jefe_id"].as_int(), 2301234);
    TEST_ASSERT_EQ(f["jefe"].as_string(), std::string("Kromede"));
    TEST_ASSERT_TRUE(f["muerto"].as_bool(false));
    TEST_ASSERT_EQ(f["jugadores"].as_int(), 2);
    TEST_ASSERT_EQ(f["dps"].as_int(), 90001);
    TEST_ASSERT_EQ(f["muertes"].as_int(), 1);
    TEST_ASSERT(json.find("\"activo\":0.5") != std::string::npos);
    TEST_ASSERT(json.find("\"critico\":0.4") != std::string::npos);
    TEST_ASSERT_EQ(fight->skills.size(), size_t{2});
    TEST_ASSERT_EQ(fight->skills[0].casts, uint32_t{8});
    TEST_ASSERT(std::abs(fight->skills[0].share - 0.25) < 1e-9);
    TEST_ASSERT_EQ(fight->buffs.size(), size_t{1});
    TEST_ASSERT_EQ(fight->buffs[0].code, uint32_t{11390000});
    TEST_ASSERT(std::abs(fight->buffs[0].uptime - 0.5) < 1e-9);
    TEST_ASSERT_EQ(f["habilidades"].as_array()[0]["nombre"].as_string(), std::string("Ruinous Blow"));
    TEST_ASSERT_EQ(f["mejoras"].as_array().size(), size_t{1});
}

TEST_CASE(DaevaLink, AFullBatchOfFightsFitsWhatTheSiteReads) {
    auto fight = *daeva_fight(boss_fight(kNow));
    fight.skills.assign(DaevaLink::kMaxSkills, {11410000, 9999, 0.1234567890123456});
    fight.buffs.assign(DaevaLink::kMaxBuffs, {11410000, 0.1234567890123456});
    const std::vector batch(DaevaLink::kMaxFightBatch, fight);
    TEST_ASSERT(daeva_fights_json("Daeva", batch).size() < 60 * 1024);
}

TEST_CASE(DaevaLink, LeavesOutFightsThatWouldNotCompare) {
    const auto refused = [](auto change) {
        meter::FightSummary f = boss_fight(kNow);
        change(f);
        return !daeva_fight(f).has_value();
    };
    TEST_ASSERT_TRUE(refused([](auto& f) { f.boss.is_boss = false; }));
    TEST_ASSERT_TRUE(refused([](auto& f) { f.boss.npc_code = 0; }));
    TEST_ASSERT_TRUE(refused([](auto& f) { f.duration_s = 19.9; }));
    TEST_ASSERT_TRUE(refused([](auto& f) { f.duration_s = 7201.0; }));
    TEST_ASSERT_TRUE(refused([](auto& f) { f.quality.gap_bytes = 1; }));
    TEST_ASSERT_TRUE(refused([](auto& f) { f.combatants.pop_back(); }));
    meter::FightSummary healer = boss_fight(kNow);
    healer.combatants[1].hits = {};
    healer.has_casts = false;
    const auto f = daeva_fight(healer);
    TEST_ASSERT_TRUE(f.has_value());
    TEST_ASSERT_FALSE(f->active.has_value());
    TEST_ASSERT_FALSE(f->casts_per_minute.has_value());
}

TEST_CASE(DaevaLink, FightsHaveASwitchOfTheirOwn) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link_up(link); // The PvP alone.
    const std::vector list{saved(kNow + 1)};
    TEST_ASSERT(link.new_fights(list).empty());
    link.add_fight("Daeva", boss_fight(kNow + 1));
    TEST_ASSERT_FALSE(link.pump(kStart));

    // The fights alone: the PvP stays home, and so do the fights from before.
    link.configure({false, kCode, true}, kNow + 10);
    link.observe("Daeva", std::vector{record(kNow + 20)}, kNow + 10'000'000);
    TEST_ASSERT(link.status().state == DaevaState::Ready);
    TEST_ASSERT(link.new_fights(list).empty());
    link.add_fight("Daeva", boss_fight(kNow + 1));
    TEST_ASSERT_EQ(link.status().waiting, size_t{0});
    const std::vector later{saved(kNow + 1), saved(kNow + 20, false), saved(kNow + 30)};
    const auto files = link.new_fights(later);
    TEST_ASSERT_EQ(files.size(), size_t{1});
    TEST_ASSERT_EQ(files[0], later[2].file);
    TEST_ASSERT(link.new_fights(later).empty());
    link.add_fight("", boss_fight(kNow + 30));
    TEST_ASSERT_TRUE(link.pump(kStart));
    TEST_ASSERT_FALSE(link.pump(kStart));
    TEST_ASSERT_EQ(site.posts.size(), size_t{1});
    TEST_ASSERT_EQ(site.requests.back().url, std::string(DAEVA_FIGHTS_URL));
    TEST_ASSERT_EQ(link.status().sent, size_t{1});

    link.add_fight("Daeva", boss_fight(kNow + 40));
    link.configure({true, kCode, false}, kNow + 50);
    TEST_ASSERT_EQ(link.status().waiting, size_t{0});
}

TEST_CASE(DaevaLink, TheWorkerSendsBothKindsOnClosing) {
    Site site;
    DaevaLink link(site.get(), site.post());
    link.configure({true, kCode, true}, kNow);
    TEST_ASSERT_TRUE(link.pump(kStart));
    link.observe("Daeva", std::vector{record(kNow)}, kNow + 1000);
    link.add_fight("Daeva", boss_fight(kNow + 1));
    link.start();
    link.stop();
    TEST_ASSERT_EQ(site.posts.size(), size_t{2});
}

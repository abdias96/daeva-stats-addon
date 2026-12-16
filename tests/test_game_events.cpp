#include "test_framework.hpp"

#include "app/app_settings.hpp"
#include "app/display_format.hpp"
#include "app/game_events.hpp"
#include "common/time_format.hpp"
#include "meter/fight_detail.hpp"

#include <memory>

using namespace aion2;
using namespace aion2::app;

namespace {

/// A UTC time as Micros.
Micros utc(int64_t year, unsigned month, unsigned day, int hour, int minute = 0) {
    const int64_t s = common::civil_day(year, month, day).serial * 86400 + hour * 3600 + minute * 60;
    return static_cast<Micros>(s * 1'000'000);
}

/// A live boss at `permille_now`, whose seconds so far were `series`.
meter::FightSummary boss_fight(std::vector<uint16_t> series, uint64_t permille_now) {
    meter::FightSummary f;
    f.live = true;
    f.duration_s = static_cast<double>(series.size());
    f.boss.hp_known = true;
    f.boss.max_hp = 1000;
    f.boss.hp = permille_now;
    auto d = std::make_shared<meter::FightDetail>();
    d->timeline.boss_hp.permille = std::move(series);
    f.detail = d;
    return f;
}

/// A boss losing `per_s` permille a second for `seconds`, from full.
meter::FightSummary steady(int seconds, int per_s) {
    std::vector<uint16_t> series;
    for (int s = 1; s <= seconds; ++s) series.push_back(static_cast<uint16_t>(1000 - s * per_s));
    const uint64_t now = series.back();
    return boss_fight(std::move(series), now);
}

} // namespace

TEST_CASE(GameEvents, RegionsFollowTheirOwnDaylightSaving) {
    constexpr int64_t h = 3600;
    TEST_ASSERT_EQ(region_offset_s(Region::NaEast, utc(2026, 12, 16, 12)), -5 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::NaEast, utc(2026, 7, 1, 12)), -4 * h);
    // 2027: the US changes on 14 March and 7 November, Europe on 28 March and 31 October.
    TEST_ASSERT_EQ(region_offset_s(Region::NaEast, utc(2027, 3, 14, 6, 59)), -5 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::NaEast, utc(2027, 3, 14, 7)), -4 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::NaEast, utc(2027, 11, 7, 5, 59)), -4 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::NaEast, utc(2027, 11, 7, 6)), -5 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::NaWest, utc(2027, 3, 14, 9, 59)), -8 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::NaWest, utc(2027, 3, 14, 10)), -7 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::Europe, utc(2027, 3, 28, 0, 59)), h);
    TEST_ASSERT_EQ(region_offset_s(Region::Europe, utc(2027, 3, 28, 1)), 2 * h);
    TEST_ASSERT_EQ(region_offset_s(Region::Europe, utc(2027, 10, 31, 1)), h);
}

TEST_CASE(GameEvents, TheNextStartIsOnTheRegionsClock) {
    // Wednesday 16 December 2026, 14:30 UTC: 9:30 in New York, 15:30 in Paris.
    const Micros now = utc(2026, 12, 16, 14, 30);
    TEST_ASSERT_EQ(next_start(GameEvent::Rift, Region::NaEast, now), utc(2026, 12, 16, 16));
    TEST_ASSERT_EQ(next_start(GameEvent::Rift, Region::Europe, now), utc(2026, 12, 16, 16));
    TEST_ASSERT_EQ(next_start(GameEvent::Argo, Region::NaEast, now), utc(2026, 12, 16, 15, 30));
    TEST_ASSERT_EQ(next_start(GameEvent::Shugo, Region::NaEast, now), utc(2026, 12, 16, 15));
    // Thursday 21:00 and 21:30 in New York are Friday in UTC.
    TEST_ASSERT_EQ(next_start(GameEvent::Siege, Region::NaEast, now), utc(2026, 12, 18, 2));
    TEST_ASSERT_EQ(next_start(GameEvent::Executors, Region::NaEast, now), utc(2026, 12, 18, 2, 30));
    // Past Thursday's, Saturday's; past that one, the next Thursday's.
    TEST_ASSERT_EQ(next_start(GameEvent::Siege, Region::NaEast, utc(2026, 12, 18, 2, 1)), utc(2026, 12, 20, 2));
    TEST_ASSERT_EQ(next_start(GameEvent::Siege, Region::NaEast, utc(2026, 12, 20, 2, 1)), utc(2026, 12, 25, 2));
    // At the start itself it is that one.
    TEST_ASSERT_EQ(next_start(GameEvent::Rift, Region::NaEast, utc(2026, 12, 16, 16)), utc(2026, 12, 16, 16));
    // Across the change to daylight time: 5:00 that Sunday is already EDT.
    TEST_ASSERT_EQ(next_start(GameEvent::Rift, Region::NaEast, utc(2027, 3, 14, 7, 30)), utc(2027, 3, 14, 9));
}

TEST_CASE(GameEvents, EachStartAlertsOnce) {
    EventSettings s;
    EventAlerts alerts;
    const Micros start = utc(2026, 12, 16, 16);
    const Micros minute = 60'000'000;
    TEST_ASSERT(alerts.due(s, start - 5 * minute).empty());  // off until turned on
    s.enabled = true;
    TEST_ASSERT(alerts.due(s, start - 11 * minute).empty());
    const auto due = alerts.due(s, start - 10 * minute);
    TEST_ASSERT_EQ(due.size(), size_t{1});
    TEST_ASSERT(due[0].event == GameEvent::Rift);
    TEST_ASSERT_EQ(due[0].start, start);
    TEST_ASSERT(alerts.due(s, start - 9 * minute).empty());
    TEST_ASSERT_EQ(alerts.due(s, start + 170 * minute).size(), size_t{1});
    s.events = {};
    TEST_ASSERT(upcoming_events(s, start).empty());
}

TEST_CASE(GameEvents, TheOverlayLineShowsOnlyNearTheStart) {
    EventSettings s;
    const Micros start = utc(2026, 12, 16, 16);
    const Micros minute = 60'000'000;
    TEST_ASSERT_EQ(event_line(s, start - minute), std::string());
    s.enabled = true;
    TEST_ASSERT_EQ(event_line(s, start - 11 * minute), std::string());
    TEST_ASSERT_EQ(event_line(s, start - 8 * minute), std::string("Space-time Rift in 8 min"));
    TEST_ASSERT_EQ(event_line(s, start - 1), std::string("Space-time Rift in 1 min"));
    TEST_ASSERT_EQ(event_line(s, start), std::string("Space-time Rift now"));
    s.on_overlay = false;
    TEST_ASSERT_EQ(event_line(s, start - minute), std::string());
}

TEST_CASE(GameEvents, SettingsRoundTripAndSanitize) {
    AppSettings s;
    s.events.enabled = true;
    s.events.region = Region::Europe;
    s.events.lead_min = 25;
    s.events.on_overlay = false;
    s.events.events = {false, true, false, true, true};
    s.overlay.show_time_left = false;
    const AppSettings back = settings_from_json(settings_to_json(s));
    TEST_ASSERT(back.events == s.events);
    TEST_ASSERT_FALSE(back.overlay.show_time_left);
    // A file from before the alerts: their defaults, off.
    TEST_ASSERT(settings_from_json(config::JsonValue{}).events == EventSettings{});
    config::JsonValue bad = settings_to_json(s);
    bad["events"]["region"] = "moon";
    bad["events"]["lead_min"] = 1e12;
    const AppSettings clean = settings_from_json(bad);
    TEST_ASSERT(clean.events.region == Region::NaEast);
    TEST_ASSERT_EQ(clean.events.lead_min, kMaxEventLead);
}

TEST_CASE(BossTimeLeft, FollowsTheRecentRate) {
    // 10 permille a second: 600 left after 40 seconds is a minute.
    const auto left = boss_time_left(steady(40, 10));
    TEST_ASSERT(left.has_value());
    TEST_ASSERT_NEAR(*left, 60.0, 0.01);
    TEST_ASSERT_EQ(time_left_label(*left), std::string("~1:00 left"));
    // Slow for a minute, then 20 a second for the last 30: the old rate is forgotten.
    std::vector<uint16_t> series(60, 1000);
    for (int s = 1; s <= 31; ++s) series.push_back(static_cast<uint16_t>(1000 - s * 20));
    const auto fast = boss_time_left(boss_fight(series, series.back()));
    TEST_ASSERT(fast.has_value());
    TEST_ASSERT_NEAR(*fast, 19.0, 1.0);
}

TEST_CASE(BossTimeLeft, SaysNothingWithoutARate) {
    TEST_ASSERT_FALSE(boss_time_left(steady(8, 10)).has_value());  // too early
    TEST_ASSERT_FALSE(boss_time_left(boss_fight(std::vector<uint16_t>(60, 500), 500)).has_value());
    TEST_ASSERT_FALSE(boss_time_left(boss_fight(std::vector<uint16_t>(60, 500), 800)).has_value());  // healed
    TEST_ASSERT_FALSE(boss_time_left(boss_fight({}, 500)).has_value());
    auto over = steady(40, 10);
    over.live = false;
    TEST_ASSERT_FALSE(boss_time_left(over).has_value());
    auto dead = steady(40, 10);
    dead.boss.killed = true;
    TEST_ASSERT_FALSE(boss_time_left(dead).has_value());
    auto old = steady(40, 10);
    old.detail = nullptr;
    TEST_ASSERT_FALSE(boss_time_left(old).has_value());
}

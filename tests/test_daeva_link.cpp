#include "test_framework.hpp"
#include "app/app_settings.hpp"
#include "app/daeva_link.hpp"
#include "common/config/json.hpp"

#include <chrono>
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
    s.daeva = {true, kCode};
    TEST_ASSERT(settings_from_json(settings_to_json(s)).daeva == s.daeva);
    s.daeva.code = "ds_short";
    TEST_ASSERT(settings_from_json(settings_to_json(s)).daeva.code.empty());
}

#include "app/game_events.hpp"

#include "common/time_format.hpp"

#include <algorithm>
#include <span>

namespace aion2::app {

namespace {

constexpr int64_t kSecond = 1'000'000;
constexpr int64_t kMinute = 60;
constexpr int64_t kHour = 3600;
constexpr int64_t kDay = 86400;

int64_t floor_div(int64_t a, int64_t b) noexcept {
    const int64_t q = a / b;
    return a % b < 0 ? q - 1 : q;
}

/// Micros is unsigned; the calendar arithmetic is not.
int64_t seconds_of(Micros ts) noexcept { return static_cast<int64_t>(ts) / kSecond; }
Micros micros_of(int64_t seconds) noexcept { return static_cast<Micros>(seconds * kSecond); }

int64_t until(const UpcomingEvent& event, Micros now) noexcept {
    return static_cast<int64_t>(event.start) - static_cast<int64_t>(now);
}

struct Schedule {
    const char* name;
    const char* when;
    /// Starts, in minutes after the region's midnight.
    std::span<const int> minutes;
    /// Bit n for weekday n, 0 for Sunday.
    unsigned weekdays;
};

constexpr unsigned kEveryDay = 0x7F;
constexpr unsigned kThuSat = (1u << 4) | (1u << 6);

constexpr std::array<int, 8> kRiftAt{120, 300, 480, 660, 840, 1020, 1200, 1380};
constexpr std::array<int, 2> kArgoAt{630, 1350};
constexpr std::array<int, 1> kSiegeAt{1260};
constexpr std::array<int, 1> kExecutorsAt{1290};
constexpr std::array<int, 24> kShugoAt = [] {
    std::array<int, 24> out{};
    for (size_t h = 0; h < out.size(); ++h) out[h] = static_cast<int>(h) * 60;
    return out;
}();

const Schedule& schedule(GameEvent event) noexcept {
    static const Schedule kRift{"Space-time Rift", "Every 3 hours, from 02:00 server time", kRiftAt, kEveryDay};
    static const Schedule kArgo{"Argo, the Spirit King", "10:30 and 22:30 server time, in the Abyss", kArgoAt,
                                kEveryDay};
    static const Schedule kSiege{"Artifact Siege", "Thursday and Saturday, 21:00 server time, in the Abyss", kSiegeAt,
                                 kThuSat};
    static const Schedule kExecutors{"Argo, Kaira and Tamasa executors",
                                     "Thursday and Saturday, 21:30 server time, in the Abyss", kExecutorsAt, kThuSat};
    static const Schedule kShugo{"Shugo Festival sign-up", "Every hour, on the hour", kShugoAt, kEveryDay};
    switch (event) {
        case GameEvent::Rift: return kRift;
        case GameEvent::Argo: return kArgo;
        case GameEvent::Siege: return kSiege;
        case GameEvent::Executors: return kExecutors;
        case GameEvent::Shugo: return kShugo;
    }
    return kRift;
}

/// The serial of the `nth` Sunday of a month, or of its last one for 0.
int64_t sunday_of(int64_t year, unsigned month, unsigned nth) noexcept {
    if (nth == 0) {
        // Both months asked about (March, October) have 31 days.
        const common::LocalDay last = common::civil_day(year, month, 31);
        return last.serial - static_cast<int64_t>(last.weekday);
    }
    const common::LocalDay first = common::civil_day(year, month, 1);
    return first.serial + static_cast<int64_t>((7 - first.weekday) % 7) + static_cast<int64_t>(nth - 1) * 7;
}

/// The United States' rule: from 2:00 on March's second Sunday to 2:00, daylight time,
/// on November's first.
bool us_daylight(int64_t utc_s, int64_t standard_s) noexcept {
    const int64_t year = common::utc_time(micros_of(utc_s + standard_s)).year;
    const int64_t begin = sunday_of(year, 3, 2) * kDay + 2 * kHour - standard_s;
    const int64_t end = sunday_of(year, 11, 1) * kDay + kHour - standard_s;
    return utc_s >= begin && utc_s < end;
}

/// The European Union's: from 1:00 UTC on March's last Sunday to the same on October's.
bool eu_daylight(int64_t utc_s) noexcept {
    const int64_t year = common::utc_time(micros_of(utc_s)).year;
    return utc_s >= sunday_of(year, 3, 0) * kDay + kHour && utc_s < sunday_of(year, 10, 0) * kDay + kHour;
}

} // namespace

const RegionInfo& region_info(Region region) noexcept {
    for (const RegionInfo& r : kRegions) {
        if (r.region == region) return r;
    }
    return kRegions.front();
}

Region region_from_key(std::string_view key) noexcept {
    for (const RegionInfo& r : kRegions) {
        if (r.key == key) return r.region;
    }
    return Region::NaEast;
}

const char* event_name(GameEvent event) noexcept { return schedule(event).name; }
const char* event_schedule(GameEvent event) noexcept { return schedule(event).when; }

int64_t region_offset_s(Region region, Micros ts) noexcept {
    const int64_t s = seconds_of(ts);
    switch (region) {
        case Region::NaEast: return us_daylight(s, -5 * kHour) ? -4 * kHour : -5 * kHour;
        case Region::NaWest: return us_daylight(s, -8 * kHour) ? -7 * kHour : -8 * kHour;
        case Region::Europe: return eu_daylight(s) ? 2 * kHour : kHour;
        case Region::LatinAmerica: return -3 * kHour;
        case Region::Asia: return 9 * kHour;
    }
    return 0;
}

Micros next_start(GameEvent event, Region region, Micros now) noexcept {
    const Schedule& plan = schedule(event);
    const int64_t today = floor_div(seconds_of(now) + region_offset_s(region, now), kDay);
    // A week covers every weekday; the day before and one more, a clock change.
    for (int64_t day = today - 1; day <= today + 8; ++day) {
        // 1970-01-01 was a Thursday.
        const auto weekday = static_cast<unsigned>(((day + 4) % 7 + 7) % 7);
        if ((plan.weekdays & (1u << weekday)) == 0) continue;
        for (const int minute : plan.minutes) {
            const int64_t wall = day * kDay + minute * kMinute;
            // The offset is the one at the start itself, which the first guess is within
            // an hour of.
            const int64_t guess = wall - region_offset_s(region, micros_of(wall));
            const int64_t start = wall - region_offset_s(region, micros_of(guess));
            if (start >= 0 && micros_of(start) >= now) return micros_of(start);
        }
    }
    return 0;
}

std::vector<UpcomingEvent> upcoming_events(const EventSettings& settings, Micros now) {
    std::vector<UpcomingEvent> out;
    for (const GameEvent event : kGameEvents) {
        if (settings.wants(event)) out.push_back({event, next_start(event, settings.region, now)});
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const UpcomingEvent& a, const UpcomingEvent& b) { return a.start < b.start; });
    return out;
}

std::string event_line(const EventSettings& settings, Micros now) {
    if (!settings.enabled || !settings.on_overlay) return {};
    const std::vector<UpcomingEvent> next = upcoming_events(settings, now);
    if (next.empty()) return {};
    const int64_t left = until(next.front(), now);
    if (left > settings.lead_min * kMinute * kSecond) return {};
    const int64_t minutes = (left + kMinute * kSecond - 1) / (kMinute * kSecond);
    return std::string(event_name(next.front().event)) +
           (minutes == 0 ? " now" : " in " + std::to_string(minutes) + " min");
}

std::vector<UpcomingEvent> EventAlerts::due(const EventSettings& settings, Micros now) {
    std::vector<UpcomingEvent> out;
    if (!settings.enabled) return out;
    for (const UpcomingEvent& next : upcoming_events(settings, now)) {
        Micros& alerted = m_alerted[static_cast<size_t>(next.event)];
        if (until(next, now) > settings.lead_min * kMinute * kSecond || alerted == next.start) continue;
        alerted = next.start;
        out.push_back(next);
    }
    return out;
}

} // namespace aion2::app

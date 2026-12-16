#pragma once

#include "common/micros.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aion2::app {

/// The game's timed events, worked out from the clock alone: nothing is read from the
/// game and nothing is asked of any server. Only schedules checked against NC's patch
/// notes or the game itself are here; the same table feeds daevastats.com.

/// A server region. Events run on its own clock, daylight saving included.
enum class Region : uint8_t { NaEast, NaWest, Europe, LatinAmerica, Asia };

struct RegionInfo {
    Region region;
    /// As config.json keeps it.
    std::string_view key;
    /// `confirmed` is whether NC has stated its time zone.
    const char* name;
    bool confirmed;
};

inline constexpr std::array<RegionInfo, 5> kRegions{{
    {Region::NaEast, "nae", "NA East", true},
    {Region::NaWest, "naw", "NA West", true},
    {Region::Europe, "eu", "Europe", true},
    {Region::LatinAmerica, "la", "Latin America", false},
    {Region::Asia, "as", "Asia", false},
}};

[[nodiscard]] const RegionInfo& region_info(Region region) noexcept;
/// NA East for a key that is none of them.
[[nodiscard]] Region region_from_key(std::string_view key) noexcept;

enum class GameEvent : uint8_t { Rift, Argo, Siege, Executors, Shugo };
inline constexpr size_t kGameEventCount = 5;
inline constexpr std::array<GameEvent, kGameEventCount> kGameEvents{
    GameEvent::Rift, GameEvent::Argo, GameEvent::Siege, GameEvent::Executors, GameEvent::Shugo};

[[nodiscard]] const char* event_name(GameEvent event) noexcept;
/// When it runs, for its setting: "Every 3 hours, from 02:00".
[[nodiscard]] const char* event_schedule(GameEvent event) noexcept;

inline constexpr int kMinEventLead = 1;
inline constexpr int kMaxEventLead = 60;

/// The event alerts. Off until the player turns them on and picks their region.
struct EventSettings {
    bool enabled{false};
    Region region{Region::NaEast};
    /// Minutes before the start.
    int lead_min{10};
    /// The next one on the meter's overlay too, within lead_min.
    bool on_overlay{true};
    /// By GameEvent. The hourly one starts off: an alert an hour is a lot.
    std::array<bool, kGameEventCount> events{true, true, true, true, false};

    [[nodiscard]] bool wants(GameEvent event) const noexcept { return events[static_cast<size_t>(event)]; }
    bool operator==(const EventSettings&) const = default;
};

/// The region's offset from UTC at `ts`, in seconds. By the rules in force, not the
/// machine's zone: the player need not live in the region they play on.
[[nodiscard]] int64_t region_offset_s(Region region, Micros ts) noexcept;

/// The event's first start at or after `now`.
[[nodiscard]] Micros next_start(GameEvent event, Region region, Micros now) noexcept;

struct UpcomingEvent {
    GameEvent event{GameEvent::Rift};
    Micros start{0};
    bool operator==(const UpcomingEvent&) const = default;
};

/// The next start of each event the player wants, soonest first.
[[nodiscard]] std::vector<UpcomingEvent> upcoming_events(const EventSettings& settings, Micros now);

/// The overlay's line, "Space-time Rift in 8 min"; empty with none within lead_min.
[[nodiscard]] std::string event_line(const EventSettings& settings, Micros now);

/// Which alerts are due: each start once.
class EventAlerts {
public:
    [[nodiscard]] std::vector<UpcomingEvent> due(const EventSettings& settings, Micros now);

private:
    std::array<Micros, kGameEventCount> m_alerted{};
};

} // namespace aion2::app

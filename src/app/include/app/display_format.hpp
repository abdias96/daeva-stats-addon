#pragma once

#include "meter/types.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aion2::app {

/// A colour as float channels, without alpha: the overlay applies alpha per use.
struct Rgb {
    float r;
    float g;
    float b;
};

/// The overlay's colours.
namespace colors {
inline constexpr Rgb Background{0.06f, 0.07f, 0.10f};
inline constexpr Rgb Border{0.20f, 0.23f, 0.30f};
inline constexpr Rgb Text{0.92f, 0.93f, 0.95f};
inline constexpr Rgb TextDim{0.55f, 0.60f, 0.70f};
inline constexpr Rgb Accent{0.30f, 0.58f, 1.00f};
inline constexpr Rgb Live{0.95f, 0.30f, 0.35f};
inline constexpr Rgb Dps{0.96f, 0.55f, 0.20f};
inline constexpr Rgb Warn{0.95f, 0.70f, 0.20f};
inline constexpr Rgb Good{0.25f, 0.80f, 0.45f};
inline constexpr Rgb BossHp{0.80f, 0.20f, 0.25f};
inline constexpr Rgb Unknown{0.42f, 0.48f, 0.60f};
inline constexpr Rgb Local{0.30f, 0.58f, 1.00f};
/// A death's skull: the app window's DangerLight.
inline constexpr Rgb Death{0.97f, 0.44f, 0.44f};
/// A transformed player's badge and the warning of one: a violet apart from an
/// enemy's red, a rank's gold and a distance's yellow.
inline constexpr Rgb Transform{0.75f, 0.52f, 1.00f};
} // namespace colors

/// The class's colour for bars and labels.
[[nodiscard]] Rgb class_color(game::AionClass cls) noexcept;
/// A row's bar: the class colour, the accent for the local player whose class is
/// not known, and grey for anyone else's.
[[nodiscard]] Rgb row_color(const meter::CombatantTotals& row) noexcept;

/// "999", "45.6k", "1.23M", "4.56B".
[[nodiscard]] std::string format_amount(uint64_t value);

/// A transformed player's badge: the sparkle and their transformation's tier, "✦II"
/// (game::tier_numeral); the sparkle alone where no effect has named the tier.
[[nodiscard]] std::string transform_badge(uint8_t tier);

/// The combat power overlay's warning while transformed enemies lead its lists:
/// "✦ 1 transformed enemy near", "✦ 2 transformed enemies near".
[[nodiscard]] std::string transform_warning(uint32_t count);
/// The same for a rate, with one decimal below a thousand.
[[nodiscard]] std::string format_rate(double value);
/// "62.3%".
[[nodiscard]] std::string format_percent(double fraction);
/// "3.2 s" under a minute, "1:05" from one: how long something lasted.
[[nodiscard]] std::string format_seconds(double seconds);

/// Seconds a live boss has left at the rate its HP went down over the last half minute;
/// nothing until there are ten seconds of it, while its HP holds or goes up, and past
/// an hour. An estimate: a phase that shields the boss, or a burst, moves it.
[[nodiscard]] std::optional<double> boss_time_left(const meter::FightSummary& fight);
/// "~1:25 left".
[[nodiscard]] std::string time_left_label(double seconds);

/// A row the overlay draws: its place in the fight's combatants, and its rank.
struct ShownRow {
    size_t index{0};
    int rank{0};
};

/// The overlay's rows: the best `max_rows`, ranked among those who dealt damage
/// (or everyone, `with_healers`). The local player always shows, with no damage
/// too (ranked below everyone who dealt some): ranked below the rows shown, in a
/// crowd, they take the last place, with their own rank.
[[nodiscard]] std::vector<ShownRow> shown_rows(const std::vector<meter::CombatantTotals>& rows, int max_rows,
                                               bool with_healers);

/// A row's deaths in a fight, for the skull after its name.
struct RowDeaths {
    int count{0};
    /// Their latest death has no getting up after it: down now, or when the fight ended.
    bool down{false};

    bool operator==(const RowDeaths&) const = default;
};

/// The deaths of the row whose CombatantTotals::id is `row_id`, by DeathRecord::player,
/// which the engine sets to it. A death with no row has none to show on; a fight with
/// no detail (saved before the meter kept it) has no deaths.
[[nodiscard]] RowDeaths row_deaths(const meter::FightSummary& fight, meter::EntityId row_id);

} // namespace aion2::app

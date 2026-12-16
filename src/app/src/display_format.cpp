#include "app/display_format.hpp"

#include "app/ui/icons.hpp"

#include "common/time_format.hpp"
#include "game/skill_names.hpp"
#include "meter/fight_detail.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace aion2::app {

namespace {

constexpr Rgb hex(uint32_t rgb) noexcept {
    return {static_cast<float>((rgb >> 16) & 0xFF) / 255.0f, static_cast<float>((rgb >> 8) & 0xFF) / 255.0f,
            static_cast<float>(rgb & 0xFF) / 255.0f};
}

} // namespace

/// The game's own: each class's party emblem (game_icons), in the bright tone it
/// reads in on a dark background, as tools/gen_icon_sheet.py samples it. The
/// Brawler has no such emblem yet and keeps a red of its own.
Rgb class_color(game::AionClass cls) noexcept {
    switch (cls) {
        case game::AionClass::Gladiator: return hex(0x6EB7C9);
        case game::AionClass::Templar: return hex(0x7EA0F9);
        case game::AionClass::Assassin: return hex(0x7EB775);
        case game::AionClass::Ranger: return hex(0x5CAC8A);
        case game::AionClass::Sorcerer: return hex(0xAE84E8);
        case game::AionClass::Spiritmaster: return hex(0xC060C1);
        case game::AionClass::Cleric: return hex(0xE3CA77);
        case game::AionClass::Chanter: return hex(0xE1A359);
        case game::AionClass::Brawler: return {0.88f, 0.36f, 0.32f};
        case game::AionClass::Unknown: break;
    }
    return colors::Unknown;
}

Rgb row_color(const meter::CombatantTotals& row) noexcept {
    if (row.cls != game::AionClass::Unknown) return class_color(row.cls);
    return row.is_local ? colors::Local : colors::Unknown;
}

namespace {

/// `v` with k, M or B, chosen by how it prints: a unit starts where the one below
/// would round up to 1000 (999,960 reads 1.00M, not 1000.0k).
std::string with_unit(double v, const char* below_k) {
    char buf[32];
    if (v >= 1e9 - 5e3) {
        std::snprintf(buf, sizeof(buf), "%.2fB", v / 1e9);
    } else if (v >= 1e6 - 50.0) {
        std::snprintf(buf, sizeof(buf), "%.2fM", v / 1e6);
    } else if (v >= 1e3 - 0.05) {
        std::snprintf(buf, sizeof(buf), "%.1fk", v / 1e3);
    } else {
        std::snprintf(buf, sizeof(buf), below_k, v);
    }
    return buf;
}

} // namespace

std::string format_amount(uint64_t value) { return with_unit(static_cast<double>(value), "%.0f"); }

std::string transform_badge(uint8_t tier) { return std::string(ICON_SPARKLE) + std::string(game::tier_numeral(tier)); }

std::string transform_warning(uint32_t count) {
    return std::string(ICON_SPARKLE) + " " + std::to_string(count) +
           (count == 1 ? " transformed enemy near" : " transformed enemies near");
}

std::string format_rate(double value) {
    if (!std::isfinite(value) || value < 0.0) value = 0.0;
    return with_unit(value, "%.1f");
}

std::string format_percent(double fraction) {
    if (!std::isfinite(fraction)) fraction = 0.0;
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%.1f%%", 100.0 * fraction);
    return buf;
}

std::string format_seconds(double seconds) {
    if (!(seconds > 0.0)) seconds = 0.0;
    if (seconds >= 60.0) return common::clock_duration(seconds);
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f s", seconds);
    return buf;
}

std::vector<ShownRow> shown_rows(const std::vector<meter::CombatantTotals>& rows, int max_rows,
                                 bool with_healers) {
    std::vector<ShownRow> out;
    if (max_rows <= 0) return out;
    const auto limit = static_cast<size_t>(max_rows);
    int rank = 0;
    for (size_t i = 0; i < rows.size(); ++i) {
        // Players who only healed or were hit rank below everyone who dealt damage,
        // and show only with the healers; the local player always does.
        if (rows[i].damage == 0 && !with_healers && !rows[i].is_local) continue;
        ++rank;
        if (out.size() < limit) {
            out.push_back({i, rank});
        } else if (rows[i].is_local) {
            out.back() = {i, rank};
            break;
        }
    }
    return out;
}

RowDeaths row_deaths(const meter::FightSummary& fight, meter::EntityId row_id) {
    RowDeaths out;
    if (fight.detail == nullptr || row_id == 0) return out;
    // Oldest first, so the last one seen says whether they are down.
    for (const meter::DeathRecord& death : fight.detail->deaths) {
        if (death.player != row_id) continue;
        ++out.count;
        out.down = !death.up();
    }
    return out;
}

std::optional<double> boss_time_left(const meter::FightSummary& fight) {
    constexpr size_t kWindowS = 30;
    constexpr double kMinWindowS = 10.0;
    constexpr double kMaxLeftS = 3600.0;
    if (!fight.live || fight.boss.killed || !fight.boss.hp_known || fight.detail == nullptr) return std::nullopt;
    const meter::BossHpSeries& hp = fight.detail->timeline.boss_hp;
    if (hp.empty() || fight.duration_s <= 0.0) return std::nullopt;
    // Each second holds the HP at its end, so second s is (duration - s - 1) old.
    const auto now_s = static_cast<size_t>(fight.duration_s);
    const size_t from = std::max<size_t>(hp.first_s, now_s > kWindowS ? now_s - kWindowS : 0);
    const int then = hp.at(from);
    const double elapsed = fight.duration_s - static_cast<double>(from) - 1.0;
    if (then < 0 || elapsed < kMinWindowS) return std::nullopt;
    const double now = fight.boss.hp_fraction();
    const double lost = static_cast<double>(then) / 1000.0 - now;
    // Under a permille is the series' own rounding.
    if (now <= 0.0 || lost <= 0.001) return std::nullopt;
    const double left = now * elapsed / lost;
    if (left > kMaxLeftS) return std::nullopt;
    return left;
}

std::string time_left_label(double seconds) { return "~" + common::clock_duration(std::ceil(seconds)) + " left"; }

} // namespace aion2::app

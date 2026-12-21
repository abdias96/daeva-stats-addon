#include "app/overlay_visibility.hpp"

#include <algorithm>

namespace aion2::app {

float idle_fade(const AppSettings& settings, float opacity, bool locked, const OverlayConditions& now) noexcept {
    if (!locked || now.fight_live || now.seconds_since_fight < kIdleAfterSeconds) return opacity;
    return std::max(opacity * settings.window.idle_opacity, std::min(opacity, kMinOverlayOpacity));
}

bool foreground_is_game(std::span<const uint32_t> game_pids, std::optional<uint32_t> foreground_pid,
                        uint32_t own_pid) noexcept {
    if (game_pids.empty()) return false;
    if (!foreground_pid) return true;
    return *foreground_pid == own_pid || std::find(game_pids.begin(), game_pids.end(), *foreground_pid) != game_pids.end();
}

bool overlay_shown(const AppSettings& settings, const OverlayConditions& now) noexcept {
    const OverlaySettings& s = settings.overlay;
    if (!settings.plugins.combat_meter || !s.visible) return false;
    if (!s.locked) return true;
    if (s.show_in_combat_only && !now.fight_live && now.seconds_since_fight >= s.hide_after_combat_s) return false;
    if (s.hide_when_game_unfocused && !now.game_in_front) return false;
    if (s.show_in_dungeons_only && !now.in_dungeon) return false;
    return true;
}

bool auras_shown(const AppSettings& settings, const OverlayConditions& now) noexcept {
    const AuraSettings& a = settings.auras;
    if (!settings.plugins.auras) return false;
    if (!a.locked) return true;
    if (a.hide_when_game_unfocused && !now.game_in_front) return false;
    if (a.show_in_dungeons_only && !now.in_dungeon) return false;
    return true;
}

bool ping_shown(const AppSettings& settings, const OverlayConditions& now) noexcept {
    const PingSettings& p = settings.ping;
    if (!settings.plugins.ping) return false;
    if (!p.locked) return true;
    if (p.hide_when_game_unfocused && !now.game_in_front) return false;
    if (p.show_in_dungeons_only && !now.in_dungeon) return false;
    return true;
}

bool power_shown(const AppSettings& settings, const OverlayConditions& now) noexcept {
    const PowerSettings& p = settings.power;
    if (!settings.plugins.combat_power) return false;
    if (!p.locked) return true;
    if (p.hide_when_game_unfocused && !now.game_in_front) return false;
    if (p.show_in_dungeons_only && !now.in_dungeon) return false;
    if (p.hide_when_empty && now.power_empty) return false;
    return true;
}

bool pvp_shown(const AppSettings& settings, const OverlayConditions& now) noexcept {
    const PvpSettings& p = settings.pvp;
    if (!settings.plugins.pvp) return false;
    if (!p.locked) return true;
    if (p.hide_when_game_unfocused && !now.game_in_front) return false;
    if (p.hide_when_empty && now.pvp_empty) return false;
    if (p.hide_after_map_change && !now.pvp_fought_on_map) return false;
    return true;
}

bool pets_shown(const AppSettings& settings, const OverlayConditions& now) noexcept {
    const PetSettings& p = settings.pets;
    if (!settings.plugins.pets) return false;
    if (!p.locked) return true;
    if (p.hide_when_game_unfocused && !now.game_in_front) return false;
    if (p.hide_when_empty && now.pets_empty) return false;
    return true;
}

bool vitals_shown(const AppSettings& settings, const OverlayConditions& now) noexcept {
    const VitalsSettings& v = settings.vitals;
    if (!settings.plugins.vitals) return false;
    if (!v.locked) return true;
    if (v.hide_when_game_unfocused && !now.game_in_front) return false;
    if (v.show_in_dungeons_only && !now.in_dungeon) return false;
    if (v.hide_when_empty && now.vitals_empty) return false;
    return true;
}

bool shop_read(const AppSettings& settings, const OverlayConditions& now) noexcept {
    return settings.plugins.pets && settings.pets.shop_counts && !now.boss_fight_live;
}

} // namespace aion2::app

#pragma once

#include "app/app_settings.hpp"

#include <cstdint>
#include <optional>
#include <span>

namespace aion2::app {

/// What the overlay's hide conditions look at, as the UI thread sees it.
struct OverlayConditions {
    /// The live fight is on.
    bool fight_live{false};
    /// The live fight is against a boss (its npc table's mark, or its HP).
    bool boss_fight_live{false};
    /// Since the last fight was last seen live, on the UI's own clock; a fight never
    /// seen counts as long ago.
    double seconds_since_fight{1e9};
    /// The game is running and the foreground window is its, or one of the meter's
    /// (foreground_is_game).
    bool game_in_front{true};
    /// The map is a dungeon (game::is_dungeon: by its id, named or not, or the map
    /// table's mark, as an arena's). False before any map load.
    bool in_dungeon{false};
    /// The combat power overlay has no one to draw (PowerLayout::empty), for its
    /// hide_when_empty.
    bool power_empty{false};
    /// The PvP session has nothing yet (PvpLayout::empty), for its hide_when_empty.
    bool pvp_empty{false};
    /// The local player fought another player since the map last changed
    /// (PvpSnapshot::fought_on_map), for the PvP overlay's hide_after_map_change.
    bool pvp_fought_on_map{false};
    /// The pets overlay has no row to draw (PetLayout::rows), for its hide_when_empty.
    bool pets_empty{false};
    /// The vitals overlay has no figure to draw (vitals_empty), for its hide_when_empty.
    bool vitals_empty{false};
};

/// How long after a fight the overlays stay at their full opacity.
inline constexpr double kIdleAfterSeconds = 5.0;

/// The opacity an overlay is drawn at: its own, times the window settings'
/// idle_opacity out of combat, never under kMinOverlayOpacity. An unlocked overlay is
/// being placed, so it keeps its own.
[[nodiscard]] float idle_fade(const AppSettings& settings, float opacity, bool locked,
                              const OverlayConditions& now) noexcept;

/// Whether the game counts as in front, for hide_when_game_unfocused, from process
/// ids alone (no handle is opened to find them).
/// - `game_pids`: the running processes named as the game; empty when it is not
///   running, and then the game is not in front, whatever is: the meter's own window
///   included, since an overlay over no game shows nothing worth seeing.
/// - `foreground_pid`: the foreground window's process; none while focus is passing
///   between windows, which counts as in front so the overlay does not flicker.
/// - `own_pid`: the meter's own process, whose windows count as the game's while it
///   runs, so opening the app window does not hide the overlays it configures.
[[nodiscard]] bool foreground_is_game(std::span<const uint32_t> game_pids, std::optional<uint32_t> foreground_pid,
                                      uint32_t own_pid) noexcept;

/// Whether the meter overlay shows now. The Combat Meter plugin switched off hides
/// it; then `visible` (Ctrl+Alt+H) rules. The other conditions apply only while the
/// overlay is locked: an unlocked overlay can always be found and dragged back.
[[nodiscard]] bool overlay_shown(const AppSettings& settings, const OverlayConditions& now) noexcept;

/// Whether the aura overlay shows now: the Auras plugin's master switch first, then,
/// while it is locked, its own hide_when_game_unfocused and show_in_dungeons_only.
/// Its effects matter out of combat too, so it has no show_in_combat_only.
[[nodiscard]] bool auras_shown(const AppSettings& settings, const OverlayConditions& now) noexcept;

/// Whether the ping overlay shows now: the Ping plugin's master switch first, then,
/// while it is locked, its own hide_when_game_unfocused and show_in_dungeons_only.
/// Lag matters out of combat too, so it has no show_in_combat_only either.
[[nodiscard]] bool ping_shown(const AppSettings& settings, const OverlayConditions& now) noexcept;

/// Whether the combat power overlay shows now: the Combat Power plugin's master
/// switch first, then, while it is locked, its own hide_when_game_unfocused,
/// show_in_dungeons_only and hide_when_empty. Chaotic Reshanta, where the other
/// faction is met, is no dungeon, so the second is off by default.
[[nodiscard]] bool power_shown(const AppSettings& settings, const OverlayConditions& now) noexcept;

/// Whether the PvP overlay shows now: the PvP plugin's master switch first, then,
/// while it is locked, its own hide_when_game_unfocused, hide_when_empty and
/// hide_after_map_change. Players are fought outside dungeons above all (the Abyss),
/// so it has no show_in_dungeons_only.
[[nodiscard]] bool pvp_shown(const AppSettings& settings, const OverlayConditions& now) noexcept;

/// Whether the pets overlay shows now: the Pets plugin's master switch first, then,
/// while it is locked, its own hide_when_game_unfocused and hide_when_empty.
[[nodiscard]] bool pets_shown(const AppSettings& settings, const OverlayConditions& now) noexcept;

/// Whether the vitals overlay shows now: the Vitals plugin's master switch first, then,
/// while locked, its own three conditions.
[[nodiscard]] bool vitals_shown(const AppSettings& settings, const OverlayConditions& now) noexcept;

/// Whether the screen is read for the soul shop now: the Pets plugin and its
/// shop_counts, and no boss fight, which the reading would only slow down. Any other
/// fight does not stop it: the shop is opened while the character hunts on its own,
/// when one fight runs into the next for hours.
[[nodiscard]] bool shop_read(const AppSettings& settings, const OverlayConditions& now) noexcept;

} // namespace aion2::app

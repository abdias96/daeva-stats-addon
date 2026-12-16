#pragma once

#include "app/game_events.hpp"
#include "aion2/plugin_registry.hpp"
#include "common/config/json.hpp"
#include "common/config/key_table.hpp"
#include "game/classes.hpp"
#include "meter/meter_settings.hpp"

#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace aion2::app {

/// Every key below is documented once: the app's in README.md ("Configuration"), a
/// plugin's in its own README (plugins/<name>/README.md).
struct CaptureSettings {
    int server_port{13328};
    /// Not in the key table: a string. Read and written by hand in app_settings.cpp.
    std::string game_process{"Aion2.exe"};
    /// Watch other TCP flows for the game's heartbeat (ping reducers, VPNs).
    bool detect_relays{true};
    /// Keep the game's traffic on this PC from the first packet, without Record: a
    /// file per session (capture::SessionRecorder). Never uploaded.
    bool keep_sessions{true};
    /// Disk those files may take together, in GB; the oldest go first.
    int keep_sessions_gb{2};
};

inline constexpr int kMinSessionsGb = 1;
inline constexpr int kMaxSessionsGb = 200;

/// The least a whole overlay's opacity goes to: under it, an unlocked overlay is too
/// faint to be found and dragged back.
inline constexpr float kMinOverlayOpacity = 0.2f;

struct OverlaySettings {
    bool visible{true};
    /// Locked: click-through, and cannot be moved or resized.
    bool locked{false};
    /// The panel behind the text and bars.
    float background_opacity{0.80f};
    /// The whole overlay, its text, bars and icons too: kMinOverlayOpacity to 1.
    float opacity{1.0f};
    float scale{1.0f};
    /// Screen position and size; x and y of -1 place it near the top-left.
    int x{-1};
    int y{-1};
    int width{430};
    int height{250};
    bool show_share{true};
    bool show_crit{true};
    bool show_back{true};
    bool show_max_hit{false};
    bool show_hits{false};
    bool show_perfect{false};
    bool show_double{false};
    bool show_front{false};
    bool show_multi{false};
    bool show_block{false};
    bool show_heal{false};
    /// A skull after the name of each player who died in the fight.
    bool show_deaths{true};
    /// How long the boss has left at the rate its HP is going down (boss_time_left).
    bool show_time_left{true};
    /// Bars in each player's class colour; off, all in one colour.
    bool class_bars{true};
    /// Rows drawn, best first.
    int max_rows{8};
    /// Shown only during a fight and for hide_after_combat_s after it. Like the
    /// next one, it applies only while the overlay is locked, so an unlocked one
    /// can always be found and dragged back.
    bool show_in_combat_only{false};
    /// Only in a dungeon (game::is_dungeon), while locked.
    bool show_in_dungeons_only{false};
    float hide_after_combat_s{5.0f};
    /// Hidden while neither the game nor one of the meter's windows is in front.
    bool hide_when_game_unfocused{false};
};

/// The Auras plugin's overlay: the effects on the local player, and theirs on the
/// enemy they fight, in a window of its own (aura_view.hpp). The plugin's master
/// switch (AppSettings::plugins) shows and hides it.
struct AuraSettings {
    /// Locked: click-through, and cannot be moved or resized.
    bool locked{false};
    /// The panel behind the text and bars.
    float background_opacity{0.55f};
    /// The whole overlay, its bars, icons and text too: kMinOverlayOpacity to 1.
    float opacity{1.0f};
    float scale{1.0f};
    /// Screen position and size; x and y of -1 place it under the meter's default spot.
    int x{-1};
    int y{-1};
    int width{280};
    int height{300};
    /// Enemies' effects on the local player.
    bool show_debuffs{true};
    /// The local player's effects on the enemy they fight (auras::Entities::target).
    bool show_target{true};
    /// Effects with no end: passive skills' and the ones a login puts on.
    bool show_permanent{false};
    /// Effects shorter than this are left out: a dodge's mark, a cast's state.
    float min_duration_s{1.0f};
    /// The local player's cooldowns, estimated (auras::CooldownTracker).
    bool show_cooldowns{true};
    /// Cooldowns shorter than this are left out: Dodge's, a combo's.
    float min_cooldown_s{3.0f};
    /// Icons in a grid instead of bars, as the game draws its own effects.
    bool icons{false};
    /// An icon's side in icons mode, in pixels before the scale: 20 to 64.
    int icon_size{36};
    /// Light up the local player's chain skills while the server offers them (18 38).
    bool show_chains{true};
    /// Show a cooldown coming back: a "Ready" bar for a moment, or a lit icon.
    bool show_ready{true};
    /// Flag the local player's HP below low_hp_percent of their max.
    bool low_hp_alert{true};
    int low_hp_percent{30};
    /// Effects (game::effect_key) to flag while they are not on the local player.
    /// Not in the key table: a list. Read and written by hand in app_settings.cpp.
    std::vector<uint32_t> watch;
    /// Effects (game::effect_key) the overlay leaves out, on the local player and on
    /// their target: a proc that comes and goes all fight. A list, as watch is.
    std::vector<uint32_t> hidden;
    /// Effects (game::effect_key) pinned, per class, in the order pinned: each has a
    /// slot of its own on the overlay (pinned_slots), and once the class being played
    /// has any, the other effects on the local player leave it, all but enemies'.
    /// Lists, as watch is, keyed by class; none under Unknown.
    std::map<game::AionClass, std::vector<uint32_t>> pinned;
    /// As the meter overlay's: while locked, only in a dungeon, and hidden while
    /// neither the game nor one of the meter's windows is in front.
    bool show_in_dungeons_only{false};
    bool hide_when_game_unfocused{false};
};

/// The Ping plugin's overlay: the latency to the game server, its jitter and a graph
/// of both, in a window of its own (ping_view.hpp). The plugin's master switch
/// (AppSettings::plugins) shows and hides it.
struct PingSettings {
    /// Locked: click-through, and cannot be moved or resized.
    bool locked{false};
    /// The panel behind the figures and the graph.
    float background_opacity{0.55f};
    /// The whole overlay, its figures and graph too: kMinOverlayOpacity to 1.
    float opacity{1.0f};
    float scale{1.0f};
    /// Screen position and size; x and y of -1 place it right of the meter's default spot.
    int x{-1};
    int y{-1};
    int width{210};
    /// The header's strip, shown while unlocked, is part of it: locked, the panel is
    /// that much shorter.
    int height{156};
    /// The heartbeats' jitter, beside the ping.
    bool show_jitter{true};
    /// The last two minutes, with the least, average and most under them.
    bool show_graph{true};
    /// The ping from which the figure turns amber, and from which red.
    int warn_ms{120};
    int bad_ms{200};
    /// As the meter overlay's: while locked, only in a dungeon, and hidden while
    /// neither the game nor one of the meter's windows is in front.
    bool show_in_dungeons_only{false};
    bool hide_when_game_unfocused{false};
};

/// The Combat Power plugin's overlay: the combat power of the player the local
/// player is fighting, and of the map's players while they are few, in a window of
/// its own (power_view.hpp). The plugin's master switch (AppSettings::plugins) shows
/// and hides it.
struct PowerSettings {
    /// Locked: click-through, and cannot be moved or resized.
    bool locked{false};
    /// The panel behind the names and figures.
    float background_opacity{0.55f};
    /// The whole overlay, its names and figures too: kMinOverlayOpacity to 1.
    float opacity{1.0f};
    float scale{1.0f};
    /// Screen position and size; x and y of -1 place it right of the ping's default spot.
    int x{-1};
    int y{-1};
    int width{260};
    int height{190};
    /// The map's players, strongest first, list_max_players of them at most: an
    /// arena's opponents, a dungeon's party, a town's strongest.
    bool show_list{true};
    int list_max_players{8};
    /// The list nearest first, each with its distance, instead of strongest first.
    /// Distances are from where the local player last acted
    /// (combat_power::PowerTracker, Distance).
    bool sort_by_distance{false};
    /// Enemies (combat_power::PowerTracker, An enemy: the other faction, the other
    /// Abyss side, whoever fought) lead the list, whatever its order. Their names
    /// are red either way.
    bool enemies_first{true};
    /// The list holds enemies alone, near or far, alive or dead, in the list's own
    /// order. The target still shows, whoever they are: a party member aimed at is
    /// no enemy.
    bool only_enemies{false};
    /// Each row's Abyss rank after the name and gear score before the combat power,
    /// where it has room (RowExtras, power_view.hpp): the rank first.
    bool show_rank_and_gear_score{true};
    /// As the meter overlay's: while locked, only in a dungeon, and hidden while
    /// neither the game nor one of the meter's windows is in front.
    bool show_in_dungeons_only{false};
    bool hide_when_game_unfocused{false};
    /// While locked, hidden while it has no one to show: no target and an empty list.
    bool hide_when_empty{false};
};

/// The list's range: one other player (a duel) to the most a snapshot lists
/// (combat_power::PowerTracker::kMaxListed).
inline constexpr int kMinPowerList = 1;
inline constexpr int kMaxPowerList = 12;

/// The PvP plugin's overlay: the session's kills, deaths and assists against other
/// players, the points they earned or cost, the damage exchanged, and the latest of
/// them, in a window of its own (pvp_view.hpp). The plugin's master switch
/// (AppSettings::plugins) shows and hides it.
struct PvpSettings {
    /// Locked: click-through, and cannot be moved or resized.
    bool locked{false};
    /// The panel behind the figures and the feed.
    float background_opacity{0.55f};
    /// The whole overlay, its figures and feed too: kMinOverlayOpacity to 1.
    float opacity{1.0f};
    float scale{1.0f};
    /// Screen position and size; x and y of -1 place it under the ping's default spot.
    int x{-1};
    int y{-1};
    int width{360};
    int height{260};
    /// The ranking points and Abyss Points the session's records earned and cost: in
    /// the header, and on each record.
    bool show_points{true};
    /// The damage dealt to and taken from other players this session, with a bar
    /// that splits the two.
    bool show_damage{true};
    /// The latest kills, deaths and assists, newest first: feed_rows of them at most.
    bool show_feed{true};
    int feed_rows{4};
    /// As the meter overlay's: while locked, hidden while neither the game nor one of
    /// the meter's windows is in front.
    bool hide_when_game_unfocused{false};
    /// While locked, hidden until the session has something to show: a kill, a
    /// death, an assist or damage exchanged with another player.
    bool hide_when_empty{false};
    /// While locked, hidden from each change of map, and from the start, until the
    /// local player next fights another player there (PvpSnapshot::fought_on_map).
    bool hide_after_map_change{false};
};

/// The feed's range on the overlay: the latest record alone to what the window's
/// height can hold.
inline constexpr int kMinPvpFeed = 1;
inline constexpr int kMaxPvpFeed = 10;

/// The Pets plugin's overlay: the pets whose souls came in last, each with its level
/// and what it still needs (pets_view.hpp), and the counts drawn over the soul shop
/// (shop_reader.hpp). The plugin's master switch (AppSettings::plugins) shows and
/// hides both.
struct PetSettings {
    /// Locked: click-through, and cannot be moved or resized.
    bool locked{false};
    float background_opacity{0.55f};
    /// The whole overlay: kMinOverlayOpacity to 1.
    float opacity{1.0f};
    float scale{1.0f};
    /// Screen position and size; x and y of -1 place it under the PvP's default spot.
    int x{-1};
    int y{-1};
    int width{360};
    int height{200};
    /// The pets listed: the last `rows` that got souls.
    int rows{4};
    /// Pets at the last level are left out of the overlay: their souls add nothing.
    bool hide_maxed{true};
    /// The Spanish client's names instead of the English one's.
    bool spanish_names{false};
    /// Each pet's level and souls beside its row in the soul shop, read off the
    /// game's window.
    bool shop_counts{true};
    /// As the meter overlay's: while locked, hidden while neither the game nor one of
    /// the meter's windows is in front.
    bool hide_when_game_unfocused{false};
    /// While locked, hidden until souls come in.
    bool hide_when_empty{true};
};

/// The Vitals plugin's overlay.
struct VitalsSettings {
    /// Locked: click-through, and cannot be moved or resized.
    bool locked{false};
    float background_opacity{0.55f};
    /// The whole overlay: kMinOverlayOpacity to 1.
    float opacity{1.0f};
    float scale{1.0f};
    /// Screen position and size; x and y of -1 place it right of the PvP's default spot.
    int x{-1};
    int y{-1};
    int width{280};
    int height{290};
    bool show_own{true};
    bool show_target{true};
    bool show_party{true};
    /// As the meter overlay's, all three only while locked.
    bool hide_when_game_unfocused{false};
    bool show_in_dungeons_only{false};
    bool hide_when_empty{false};
};

inline constexpr int kMinPetRows = 1;
inline constexpr int kMaxPetRows = 10;

struct HistorySettings {
    /// Saved fights kept on disk; the oldest go first.
    int max_fights{500};
};

/// The desktop window, and how the app behaves around it. Start with Windows is
/// not here: the registry's Run key is its only record (os/auto_start.hpp).
struct WindowSettings {
    /// Open the window when the meter starts; else it starts in the tray.
    bool open_at_start{true};
    /// Closing the window hides it to the tray; the tray's Exit quits.
    bool close_to_tray{true};
    /// Tray notifications: a capture that failed to start, a recording started, a
    /// new version.
    bool notifications{true};
    /// Ask GitHub for a newer release once, soon after the meter starts (Updater).
    bool check_for_updates{true};
    /// Screen position and size; x and y of -1 centre it on the main monitor.
    int x{-1};
    int y{-1};
    int width{1280};
    int height{760};
    /// The saved-fights list's width on the Combat Meter page, as its edge was last
    /// dragged, in pixels at 100% scaling; 0 fits it to the window.
    int fight_list_width{0};
    /// An overlay being dragged sticks to the screen's edges and to the other overlays.
    bool snap_overlays{true};
    /// What every overlay's opacity is multiplied by out of combat (idle_fade):
    /// kMinOverlayOpacity to 1, and 1 changes nothing.
    float idle_opacity{1.0f};
};

/// The link to the player's Daeva Stats account (app::DaevaLink). Written by hand in
/// app_settings.cpp, as `code` is a string.
struct DaevaSettings {
    /// Upload the local player's PvP records. Off until the player turns it on.
    bool enabled{false};
    /// The code their account page gives out, "ds_..."; empty for none.
    std::string code;
    /// Upload a summary of the local player's boss fights. A switch of its own, off
    /// until the player turns it on: whoever turned on the PvP did not agree to this.
    bool fights{false};

    bool operator==(const DaevaSettings&) const = default;
};

struct AppSettings {
    /// Each plugin's master switch, `plugin_enabled` in its section (the descriptor's
    /// config_section). Not in the key tables: written by hand in app_settings.cpp,
    /// which also reads the Auras plugin's older `auras.visible`. Spelled from aion2::
    /// for the same reason as `meter` below.
    aion2::plugins::PluginSwitches plugins;
    WindowSettings window;
    CaptureSettings capture;
    OverlaySettings overlay;
    AuraSettings auras;
    PingSettings ping;
    PowerSettings power;
    PvpSettings pvp;
    PetSettings pets;
    VitalsSettings vitals;
    /// Spelled from aion2:: because GCC rejects a member named `meter` after an
    /// unqualified `meter::` in the same class ("changes meaning").
    aion2::meter::MeterSettings meter;
    HistorySettings history;
    DaevaSettings daeva;
    EventSettings events;
};

inline constexpr std::array<config::ConfigKey<CaptureSettings>, 4> kCaptureKeys{{
    config::field<CaptureSettings, &CaptureSettings::server_port>("server_port"),
    config::field<CaptureSettings, &CaptureSettings::detect_relays>("detect_relays"),
    config::field<CaptureSettings, &CaptureSettings::keep_sessions>("keep_sessions"),
    config::field<CaptureSettings, &CaptureSettings::keep_sessions_gb>("keep_sessions_gb"),
}};

inline constexpr std::array<config::ConfigKey<OverlaySettings>, 28> kOverlayKeys{{
    config::field<OverlaySettings, &OverlaySettings::visible>("visible"),
    config::field<OverlaySettings, &OverlaySettings::locked>("locked"),
    config::field<OverlaySettings, &OverlaySettings::background_opacity>("background_opacity"),
    config::field<OverlaySettings, &OverlaySettings::opacity>("opacity"),
    config::field<OverlaySettings, &OverlaySettings::scale>("scale"),
    config::field<OverlaySettings, &OverlaySettings::x>("x"),
    config::field<OverlaySettings, &OverlaySettings::y>("y"),
    config::field<OverlaySettings, &OverlaySettings::width>("width"),
    config::field<OverlaySettings, &OverlaySettings::height>("height"),
    config::field<OverlaySettings, &OverlaySettings::show_share>("show_share"),
    config::field<OverlaySettings, &OverlaySettings::show_crit>("show_crit"),
    config::field<OverlaySettings, &OverlaySettings::show_back>("show_back"),
    config::field<OverlaySettings, &OverlaySettings::show_max_hit>("show_max_hit"),
    config::field<OverlaySettings, &OverlaySettings::show_hits>("show_hits"),
    config::field<OverlaySettings, &OverlaySettings::show_perfect>("show_perfect"),
    config::field<OverlaySettings, &OverlaySettings::show_double>("show_double"),
    config::field<OverlaySettings, &OverlaySettings::show_front>("show_front"),
    config::field<OverlaySettings, &OverlaySettings::show_multi>("show_multi"),
    config::field<OverlaySettings, &OverlaySettings::show_block>("show_block"),
    config::field<OverlaySettings, &OverlaySettings::show_heal>("show_heal"),
    config::field<OverlaySettings, &OverlaySettings::show_deaths>("show_deaths"),
    config::field<OverlaySettings, &OverlaySettings::show_time_left>("show_time_left"),
    config::field<OverlaySettings, &OverlaySettings::class_bars>("class_bars"),
    config::field<OverlaySettings, &OverlaySettings::max_rows>("max_rows"),
    config::field<OverlaySettings, &OverlaySettings::show_in_combat_only>("show_in_combat_only"),
    config::field<OverlaySettings, &OverlaySettings::hide_after_combat_s>("hide_after_combat_s"),
    config::field<OverlaySettings, &OverlaySettings::hide_when_game_unfocused>("hide_when_game_unfocused"),
    config::field<OverlaySettings, &OverlaySettings::show_in_dungeons_only>("show_in_dungeons_only"),
}};

inline constexpr std::array<config::ConfigKey<AuraSettings>, 22> kAuraKeys{{
    config::field<AuraSettings, &AuraSettings::locked>("locked"),
    config::field<AuraSettings, &AuraSettings::background_opacity>("background_opacity"),
    config::field<AuraSettings, &AuraSettings::opacity>("opacity"),
    config::field<AuraSettings, &AuraSettings::scale>("scale"),
    config::field<AuraSettings, &AuraSettings::x>("x"),
    config::field<AuraSettings, &AuraSettings::y>("y"),
    config::field<AuraSettings, &AuraSettings::width>("width"),
    config::field<AuraSettings, &AuraSettings::height>("height"),
    config::field<AuraSettings, &AuraSettings::show_debuffs>("show_debuffs"),
    config::field<AuraSettings, &AuraSettings::show_target>("show_target"),
    config::field<AuraSettings, &AuraSettings::show_permanent>("show_permanent"),
    config::field<AuraSettings, &AuraSettings::min_duration_s>("min_duration_s"),
    config::field<AuraSettings, &AuraSettings::show_cooldowns>("show_cooldowns"),
    config::field<AuraSettings, &AuraSettings::min_cooldown_s>("min_cooldown_s"),
    config::field<AuraSettings, &AuraSettings::icons>("icons"),
    config::field<AuraSettings, &AuraSettings::icon_size>("icon_size"),
    config::field<AuraSettings, &AuraSettings::show_chains>("show_chains"),
    config::field<AuraSettings, &AuraSettings::show_ready>("show_ready"),
    config::field<AuraSettings, &AuraSettings::low_hp_alert>("low_hp_alert"),
    config::field<AuraSettings, &AuraSettings::low_hp_percent>("low_hp_percent"),
    config::field<AuraSettings, &AuraSettings::show_in_dungeons_only>("show_in_dungeons_only"),
    config::field<AuraSettings, &AuraSettings::hide_when_game_unfocused>("hide_when_game_unfocused"),
}};

inline constexpr std::array<config::ConfigKey<PingSettings>, 14> kPingKeys{{
    config::field<PingSettings, &PingSettings::locked>("locked"),
    config::field<PingSettings, &PingSettings::background_opacity>("background_opacity"),
    config::field<PingSettings, &PingSettings::opacity>("opacity"),
    config::field<PingSettings, &PingSettings::scale>("scale"),
    config::field<PingSettings, &PingSettings::x>("x"),
    config::field<PingSettings, &PingSettings::y>("y"),
    config::field<PingSettings, &PingSettings::width>("width"),
    config::field<PingSettings, &PingSettings::height>("height"),
    config::field<PingSettings, &PingSettings::show_jitter>("show_jitter"),
    config::field<PingSettings, &PingSettings::show_graph>("show_graph"),
    config::field<PingSettings, &PingSettings::warn_ms>("warn_ms"),
    config::field<PingSettings, &PingSettings::bad_ms>("bad_ms"),
    config::field<PingSettings, &PingSettings::show_in_dungeons_only>("show_in_dungeons_only"),
    config::field<PingSettings, &PingSettings::hide_when_game_unfocused>("hide_when_game_unfocused"),
}};

inline constexpr std::array<config::ConfigKey<PowerSettings>, 17> kPowerKeys{{
    config::field<PowerSettings, &PowerSettings::locked>("locked"),
    config::field<PowerSettings, &PowerSettings::background_opacity>("background_opacity"),
    config::field<PowerSettings, &PowerSettings::opacity>("opacity"),
    config::field<PowerSettings, &PowerSettings::scale>("scale"),
    config::field<PowerSettings, &PowerSettings::x>("x"),
    config::field<PowerSettings, &PowerSettings::y>("y"),
    config::field<PowerSettings, &PowerSettings::width>("width"),
    config::field<PowerSettings, &PowerSettings::height>("height"),
    config::field<PowerSettings, &PowerSettings::show_list>("show_list"),
    config::field<PowerSettings, &PowerSettings::list_max_players>("list_max_players"),
    config::field<PowerSettings, &PowerSettings::sort_by_distance>("sort_by_distance"),
    config::field<PowerSettings, &PowerSettings::enemies_first>("enemies_first"),
    config::field<PowerSettings, &PowerSettings::only_enemies>("only_enemies"),
    config::field<PowerSettings, &PowerSettings::show_rank_and_gear_score>("show_rank_and_gear_score"),
    config::field<PowerSettings, &PowerSettings::show_in_dungeons_only>("show_in_dungeons_only"),
    config::field<PowerSettings, &PowerSettings::hide_when_game_unfocused>("hide_when_game_unfocused"),
    config::field<PowerSettings, &PowerSettings::hide_when_empty>("hide_when_empty"),
}};

inline constexpr std::array<config::ConfigKey<PvpSettings>, 15> kPvpKeys{{
    config::field<PvpSettings, &PvpSettings::locked>("locked"),
    config::field<PvpSettings, &PvpSettings::background_opacity>("background_opacity"),
    config::field<PvpSettings, &PvpSettings::opacity>("opacity"),
    config::field<PvpSettings, &PvpSettings::scale>("scale"),
    config::field<PvpSettings, &PvpSettings::x>("x"),
    config::field<PvpSettings, &PvpSettings::y>("y"),
    config::field<PvpSettings, &PvpSettings::width>("width"),
    config::field<PvpSettings, &PvpSettings::height>("height"),
    config::field<PvpSettings, &PvpSettings::show_points>("show_points"),
    config::field<PvpSettings, &PvpSettings::show_damage>("show_damage"),
    config::field<PvpSettings, &PvpSettings::show_feed>("show_feed"),
    config::field<PvpSettings, &PvpSettings::feed_rows>("feed_rows"),
    config::field<PvpSettings, &PvpSettings::hide_when_game_unfocused>("hide_when_game_unfocused"),
    config::field<PvpSettings, &PvpSettings::hide_when_empty>("hide_when_empty"),
    config::field<PvpSettings, &PvpSettings::hide_after_map_change>("hide_after_map_change"),
}};

inline constexpr std::array<config::ConfigKey<PetSettings>, 14> kPetKeys{{
    config::field<PetSettings, &PetSettings::locked>("locked"),
    config::field<PetSettings, &PetSettings::background_opacity>("background_opacity"),
    config::field<PetSettings, &PetSettings::opacity>("opacity"),
    config::field<PetSettings, &PetSettings::scale>("scale"),
    config::field<PetSettings, &PetSettings::x>("x"),
    config::field<PetSettings, &PetSettings::y>("y"),
    config::field<PetSettings, &PetSettings::width>("width"),
    config::field<PetSettings, &PetSettings::height>("height"),
    config::field<PetSettings, &PetSettings::rows>("rows"),
    config::field<PetSettings, &PetSettings::hide_maxed>("hide_maxed"),
    config::field<PetSettings, &PetSettings::spanish_names>("spanish_names"),
    config::field<PetSettings, &PetSettings::shop_counts>("shop_counts"),
    config::field<PetSettings, &PetSettings::hide_when_game_unfocused>("hide_when_game_unfocused"),
    config::field<PetSettings, &PetSettings::hide_when_empty>("hide_when_empty"),
}};

inline constexpr std::array<config::ConfigKey<VitalsSettings>, 14> kVitalsKeys{{
    config::field<VitalsSettings, &VitalsSettings::locked>("locked"),
    config::field<VitalsSettings, &VitalsSettings::background_opacity>("background_opacity"),
    config::field<VitalsSettings, &VitalsSettings::opacity>("opacity"),
    config::field<VitalsSettings, &VitalsSettings::scale>("scale"),
    config::field<VitalsSettings, &VitalsSettings::x>("x"),
    config::field<VitalsSettings, &VitalsSettings::y>("y"),
    config::field<VitalsSettings, &VitalsSettings::width>("width"),
    config::field<VitalsSettings, &VitalsSettings::height>("height"),
    config::field<VitalsSettings, &VitalsSettings::show_own>("show_own"),
    config::field<VitalsSettings, &VitalsSettings::show_target>("show_target"),
    config::field<VitalsSettings, &VitalsSettings::show_party>("show_party"),
    config::field<VitalsSettings, &VitalsSettings::hide_when_game_unfocused>("hide_when_game_unfocused"),
    config::field<VitalsSettings, &VitalsSettings::show_in_dungeons_only>("show_in_dungeons_only"),
    config::field<VitalsSettings, &VitalsSettings::hide_when_empty>("hide_when_empty"),
}};

/// The ping thresholds' range, in ms. The red one is never under the amber one.
inline constexpr int kMinPingThreshold = 10;
inline constexpr int kMaxPingThreshold = 1000;

/// Most effects a watch list holds, and a hide list, and one class's pins.
inline constexpr size_t kMaxWatchedEffects = 64;

/// The effects pinned for `cls`: none for Unknown, or for a class with none.
[[nodiscard]] const std::vector<uint32_t>& pins_for(const AuraSettings& settings, game::AionClass cls);
/// An aura icon's side, in pixels before the scale. The sheet's icons are 40 px, so
/// a larger one is drawn stretched.
inline constexpr int kMinAuraIcon = 20;
inline constexpr int kMaxAuraIcon = 64;

inline constexpr std::array<config::ConfigKey<HistorySettings>, 1> kHistoryKeys{{
    config::field<HistorySettings, &HistorySettings::max_fights>("max_fights"),
}};

inline constexpr std::array<config::ConfigKey<WindowSettings>, 11> kWindowKeys{{
    config::field<WindowSettings, &WindowSettings::open_at_start>("open_window_at_start"),
    config::field<WindowSettings, &WindowSettings::close_to_tray>("close_to_tray"),
    config::field<WindowSettings, &WindowSettings::notifications>("notifications"),
    config::field<WindowSettings, &WindowSettings::check_for_updates>("check_for_updates"),
    config::field<WindowSettings, &WindowSettings::x>("window_x"),
    config::field<WindowSettings, &WindowSettings::y>("window_y"),
    config::field<WindowSettings, &WindowSettings::width>("window_width"),
    config::field<WindowSettings, &WindowSettings::height>("window_height"),
    config::field<WindowSettings, &WindowSettings::fight_list_width>("fight_list_width"),
    config::field<WindowSettings, &WindowSettings::snap_overlays>("snap_overlays"),
    config::field<WindowSettings, &WindowSettings::idle_opacity>("idle_opacity"),
}};

/// Clamps every value a hand-edited file could put out of range.
void sanitize(AppSettings& settings);

[[nodiscard]] config::JsonValue settings_to_json(const AppSettings& settings);
/// Keys absent from `json` keep their defaults; a value of the wrong type is ignored.
[[nodiscard]] AppSettings settings_from_json(const config::JsonValue& json);

/// The settings in `file` (config.json), or the defaults when it is missing or unreadable.
[[nodiscard]] AppSettings load_settings(const std::filesystem::path& file);
/// Empty on success, else what failed.
[[nodiscard]] std::string save_settings(const std::filesystem::path& file, const AppSettings& settings);

} // namespace aion2::app

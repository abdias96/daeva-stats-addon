#pragma once

// The desktop window's contents: a sidebar and its pages (the Dashboard, a page per
// plugin, the app's Settings), drawn with ImGui into a frame the caller has begun. Like
// the overlay it reads its inputs, edits only the settings it is handed, and
// reports everything else as actions, so the Win32 window that hosts it stays
// small and the screenshot tool can draw it on the Mac.

#include "app/app_settings.hpp"
#include "app/history_list.hpp"
#include "app/timeline_chart.hpp"
#include "app/daeva_link.hpp"
#include "app/updater.hpp"
#include "common/micros.hpp"
#include "meter/fight_detail.hpp"
#include "meter/history_store.hpp"
#include "meter/types.hpp"
#include "pipeline/pipeline.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace aion2::app {

/// The pets the Pets page lists.
enum class PetFilter : uint8_t { All, InProgress, Maxed, NotStarted };

enum class AppPage : uint8_t { Dashboard, Meter, Auras, Ping, Power, Pvp, Pets, Vitals, Settings };

/// The Combat Meter page's tabs, in their order.
enum class MeterTab : int { Damage, Healing, Taken, Buffs, Casts, Timeline, Deaths, Settings };

/// The Buffs & Debuffs tab's views: the three sides of meter::EffectSide, in its
/// order, then each player's consumables.
enum class EffectView : uint8_t { PartyBuff, PartyDebuff, OnEnemy, Consumables };

/// What the window remembers between frames.
struct AppViewState {
    AppPage page{AppPage::Meter};
    /// The saved fight on view; empty for the live one.
    std::string selected_file;
    std::optional<meter::FightSummary> selected_fight;
    /// The saved fights picked with Ctrl or Shift, for Keep or Delete.
    HistorySelection picks;
    /// A delete waiting on its confirmation. A menu or the top bar asks for it, and
    /// the list opens the dialog on its next pass (open_delete_prompt), where the
    /// dialog's id lives.
    std::optional<DeletePrompt> pending_delete;
    bool open_delete_prompt{false};
    /// The player whose breakdown is open on each tab; 0 for none.
    meter::EntityId damage_player{0};
    meter::EntityId heal_player{0};
    meter::EntityId taken_player{0};
    meter::EntityId casts_player{0};
    /// A Combat Meter tab to open on the next frame.
    std::optional<MeterTab> open_meter_tab;
    /// The Buffs & Debuffs tab's view.
    EffectView effect_view{EffectView::PartyBuff};
    /// The Timeline tab's controls, and its chart, rebuilt only when they change.
    TimelineView timeline;
    TimelineChart timeline_chart;
    /// The death whose recap is open on the Deaths tab: its player and its time;
    /// a negative time for none.
    meter::EntityId death_player{0};
    double death_time_s{-1.0};
    /// Draw the Timeline tab as if the mouse were this far across its plot, 0..1;
    /// below 0 for the real mouse. The screenshots show the hover readout with it.
    float timeline_hover_at{-1.0f};
    /// The Auras page's search over the effects seen on the local player: part of a
    /// name, or of a number.
    std::string aura_search;
    /// The Pets page's search, part of a name, and which pets it lists.
    std::string pet_search;
    PetFilter pet_filter{PetFilter::All};
};

/// One frame's inputs. Pointers may be null before the first snapshot.
struct AppFrameInput {
    const pipeline::LiveSnapshot* snapshot{nullptr};
    /// Saved fights, oldest first.
    const std::vector<meter::HistoryEntry>* history{nullptr};
    /// The wall clock, for the saved fights' "Today" and "Yesterday"; 0 names every
    /// day by its date.
    Micros now{0};
    std::string source_status;
    bool recording{false};
    std::string recording_path;
    /// The game's traffic is going to a session file (CaptureSettings::keep_sessions).
    bool keeping_session{false};
    /// Edited in place by the settings pages; AppActions says what changed.
    AppSettings* settings{nullptr};
    bool start_with_windows{false};
    /// Shown on the dashboard, in UTF-8.
    std::string data_dir;
    std::string log_path;
    /// The updater's state; unset where there is none (the screenshots).
    std::optional<UpdateStatus> update;
    /// The Daeva Stats link's state; unset where there is none (a replay, the screenshots).
    std::optional<DaevaStatus> daeva;
};

/// Files and folders the window asks to open.
enum class OpenTarget : uint8_t { None, DataFolder, History, Recordings, Config, Log };

/// What the user did this frame, for the caller to carry out.
struct AppActions {
    /// The settings were edited: save them soon.
    bool settings_changed{false};
    /// Save them now: a toggle flipped, or a slider let go of.
    bool save_settings{false};
    /// Apply the overlay settings to the overlay window now (a preview while dragging).
    bool overlay_changed{false};
    /// Hand the meter and history settings and the plugin switches to the engine.
    bool engine_changed{false};
    std::optional<bool> start_with_windows;
    bool end_fight{false};
    bool toggle_recording{false};
    /// Delete every saved fight but the kept ones.
    bool clear_history{false};
    /// Saved fights to delete, by file, kept or not.
    std::vector<std::string> delete_files;
    /// Saved fights to keep, and to stop keeping, by file.
    std::vector<std::string> keep_files;
    std::vector<std::string> unkeep_files;
    bool reset_overlay_position{false};
    bool reset_aura_position{false};
    bool reset_ping_position{false};
    bool reset_power_position{false};
    bool reset_pvp_position{false};
    bool reset_pets_position{false};
    bool reset_vitals_position{false};
    /// Start the PvP session over: its tally and its feed (AppRuntime::request_pvp_reset).
    bool reset_pvp{false};
    OpenTarget open{OpenTarget::None};
    /// A saved fight to load into AppViewState::selected_fight.
    std::string load_file;
    /// Updates: check now, download and install the release found, open its page.
    bool check_updates{false};
    bool install_update{false};
    bool open_release_notes{false};
    /// Daeva Stats: check the code now, open the account page that gives it out.
    bool check_daeva{false};
    bool open_daeva_account{false};
};

/// Draws the window's contents filling the display. A no-op where ImGui is not
/// built (HAVE_IMGUI unset).
AppActions draw_app(const AppFrameInput& input, AppViewState& state);

} // namespace aion2::app

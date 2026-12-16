#pragma once

#include "aion2/plugin_registry.hpp"
#include "auras/aura_plugin.hpp"
#include "combat_power/power_plugin.hpp"
#include "common/micros.hpp"
#include "meter/encounter_engine.hpp"
#include "meter/meter_settings.hpp"
#include "meter/types.hpp"
#include "pets/pet_plugin.hpp"
#include "ping/ping_plugin.hpp"
#include "pipeline/stream_demux.hpp"
#include "pvp/pvp_plugin.hpp"
#include "protocol/frame_decoder.hpp"
#include "protocol/packet_parser.hpp"
#include "vitals/vitals_plugin.hpp"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace aion2::pipeline {

/// What the parser made of a frame, for the replay tool's --unknown.
enum class FrameOutcome : uint8_t {
    Decoded,
    /// An opcode the parser reads, whose body did not parse.
    Failed,
    /// An opcode the parser does not read.
    Unknown,
    /// An opcode the parser knows and skips. None is, since the pong is read.
    Ignored,
};

struct PipelineOptions {
    DemuxOptions demux;
    /// Spelled from aion2:: because GCC rejects a member named `meter` after an
    /// unqualified `meter::` in the same class ("changes meaning").
    aion2::meter::MeterSettings meter;
    /// The plugins fed; all of them unless the app's settings say otherwise.
    aion2::plugins::PluginSwitches plugins{aion2::plugins::ALL_ON};
};

/// Where the capture stands, for the overlay's status line.
enum class CaptureState : uint8_t {
    /// No game traffic seen yet: the game is not running, or capture is not working.
    Waiting,
    Live,
    /// Game traffic stopped kQuietAfter ago.
    Quiet,
};

/// Everything the overlay draws, built whole by the engine thread and read by the
/// UI thread through a SnapshotSlot.
struct LiveSnapshot {
    meter::FightSummary fight;
    /// Finished fights in memory, oldest first.
    std::vector<meter::FightSummary> recent;
    uint64_t recent_revision{0};
    CaptureState capture{CaptureState::Waiting};
    std::string local_name;
    uint32_t map_id{0};
    Micros now{0};
    proto::ParseStats parse;
    meter::CaptureQuality capture_totals;
    /// The Auras plugin's: effects on the local player, and theirs on the enemy they
    /// fight. Empty while the plugin is off.
    aion2::auras::AuraSnapshot auras;
    /// The Ping plugin's: the latency, its jitter and the graph's seconds. Empty
    /// while the plugin is off.
    aion2::ping::PingSnapshot ping;
    /// The Combat Power plugin's: the target's combat power and the map's players'.
    /// Empty while the plugin is off.
    aion2::combat_power::PowerSnapshot power;
    /// The PvP plugin's: the session's kills, deaths and assists, their points and
    /// its feed. Empty while the plugin is off.
    aion2::pvp::PvpSnapshot pvp;
    /// The Pets plugin's: each pet's level and souls. Empty while the plugin is off.
    aion2::pets::PetSnapshot pets;
    /// The Vitals plugin's: the local player's bars, their target and their party.
    /// Empty while the plugin is off.
    aion2::vitals::VitalsSnapshot vitals;
};

/**
 * @brief Captured packets to the plugins: demux, frame decoder, parser, then each
 * plugin switched on (the combat meter's engine, the auras, the ping, the combat power,
 * the PvP).
 *
 * One instance runs on one thread: the live engine thread, or the replay tool.
 * Both drive it the same way, on the capture clock, so a replay of a recording
 * reproduces the live meter's fights exactly. A plugin switched off gets no events
 * and no ticks, the Pets and Vitals plugins apart (m_pets, m_vitals).
 */
class Pipeline final : private proto::FrameSink {
public:
    static constexpr Micros kQuietAfter = 5 * kMicrosPerSecond;
    /// How often, in capture time, holes are expired and fight ends checked when
    /// packets keep coming.
    static constexpr Micros kTickEvery = 100 * kMicrosPerMilli;

    explicit Pipeline(PipelineOptions options = {});

    void on_packet(uint32_t link, std::span<const uint8_t> data, Micros ts);
    /// Capture time has reached `now` with no packet: expire holes, end fights.
    void tick(Micros now);
    void end_fight(meter::EndReason reason, Micros now);
    /// Packets the capture threads dropped, cumulative.
    void set_dropped_packets(uint64_t dropped) noexcept { m_dropped = dropped; }
    void set_meter_settings(const meter::MeterSettings& settings) { m_engine.set_settings(settings); }
    /// How far the capture's clock sits from the machine's performance counter
    /// (capture::PacketSource::counter_offset), for the Ping plugin. It is data from
    /// the source, like the dropped count: the pipeline still reads no clock.
    void set_counter_offset(std::optional<Micros> offset) noexcept { m_ping.set_counter_offset(offset); }
    /// Switches plugins on and off at capture time `now`. The meter switched off ends
    /// its live fight first; the auras, the ping, the combat power and the PvP switched
    /// off forget what they knew, since they will miss what happens meanwhile. The
    /// meter switched back on is handed where it is (keep_for_meter), and the PvP
    /// where it is and the local player's totals (keep_for_pvp).
    void set_plugins(const aion2::plugins::PluginSwitches& on, Micros now);
    [[nodiscard]] const aion2::plugins::PluginSwitches& plugin_switches() const noexcept { return m_plugins; }

    /// Fights finished since the last call, oldest first.
    [[nodiscard]] std::vector<meter::FightSummary> take_finished() { return m_engine.take_finished(); }
    [[nodiscard]] LiveSnapshot snapshot(Micros now) const;

    /// Taps for aion2meter-replay: every game frame once parsed, every parsed event.
    void set_frame_observer(std::function<void(const proto::Frame&, FrameOutcome)> fn) {
        m_frame_observer = std::move(fn);
    }
    void set_event_observer(std::function<void(const proto::ParsedEvent&)> fn) { m_event_observer = std::move(fn); }

    /// Starts the PvP plugin's session over at `now`: its tally and its feed.
    void reset_pvp(Micros now) { m_pvp.reset(now); }

    /// Every character's pets saved in earlier sessions, before the first packet.
    void load_pets(aion2::pets::PetLibrary library, std::string last) { m_pets.load(std::move(library), std::move(last)); }
    [[nodiscard]] const aion2::pets::PetPlugin& pet_plugin() const noexcept { return m_pets; }

    [[nodiscard]] const StreamDemux& demux() const noexcept { return m_demux; }
    [[nodiscard]] const proto::PacketParser& parser() const noexcept { return m_parser; }
    [[nodiscard]] const meter::EncounterEngine& engine() const noexcept { return m_engine; }
    [[nodiscard]] const aion2::auras::AuraPlugin& aura_plugin() const noexcept { return m_auras; }
    [[nodiscard]] const aion2::ping::PingPlugin& ping_plugin() const noexcept { return m_ping; }
    [[nodiscard]] const aion2::combat_power::PowerPlugin& power_plugin() const noexcept { return m_power; }
    [[nodiscard]] const aion2::pvp::PvpPlugin& pvp_plugin() const noexcept { return m_pvp; }

private:
    void on_frame(const proto::Frame& frame) override;
    /// A game connection closed: the Ping plugin's heartbeats on it have stopped.
    void on_connection_closed(uint32_t connection, Micros ts) override;
    /// Keeps the map and the local player's name whatever plugins are on: the
    /// overlays' "only in dungeons" and the dashboard read them, and no plugin may
    /// depend on another being switched on.
    void note_where(const proto::ParsedEvent& e);
    /// While the meter is off: keeps `e` if it says where the meter is, for when
    /// it comes back on.
    void keep_for_meter(const proto::ParsedEvent& e);
    /// While the PvP plugin is off: keeps `e` if it says where the local player is,
    /// or their ranking points or Abyss Points, for when it is switched on.
    void keep_for_pvp(const proto::ParsedEvent& e);
    [[nodiscard]] meter::CaptureQuality capture_totals() const;

    StreamDemux m_demux;
    proto::PacketParser m_parser;
    meter::EncounterEngine m_engine;
    aion2::auras::AuraPlugin m_auras;
    aion2::ping::PingPlugin m_ping;
    aion2::combat_power::PowerPlugin m_power;
    aion2::pvp::PvpPlugin m_pvp;
    /// Fed whether its switch is on or not: the game sends the list once, as a
    /// character enters the world, and souls missed meanwhile would be gone for good.
    aion2::pets::PetPlugin m_pets;
    /// Fed while it is off too: what an NPC is comes once, as it comes into view, so
    /// one switched on mid-map would name none of those already there.
    aion2::vitals::VitalsPlugin m_vitals;
    aion2::plugins::PluginSwitches m_plugins;
    std::vector<proto::ParsedEvent> m_events;
    uint64_t m_dropped{0};
    Micros m_last_tick{0};
    /// The last 21 36's map, and the last 33 36's name.
    uint32_t m_map_id{0};
    std::string m_local_name;
    /// What the meter missed while off that says where it is: the last map load,
    /// the last 33 36 and the last party roster, in the order they came. Switched
    /// back on, it gets them, so it does not take the open world for the dungeon
    /// it was switched off in, or count strangers there as its party.
    std::vector<proto::ParsedEvent> m_kept_for_meter;
    /// The same for the PvP plugin, and the last 73 e2 and ab ff: switched on, it
    /// knows the local player's totals, and prices the first change it sees. The
    /// game sends them only as the local player enters a map and after a change.
    std::vector<proto::ParsedEvent> m_kept_for_pvp;
    std::function<void(const proto::Frame&, FrameOutcome)> m_frame_observer;
    std::function<void(const proto::ParsedEvent&)> m_event_observer;
};

} // namespace aion2::pipeline

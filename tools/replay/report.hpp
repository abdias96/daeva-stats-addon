#pragma once

#include "combat_power/power_plugin.hpp"
#include "common/micros.hpp"
#include "meter/combatant_registry.hpp"
#include "meter/types.hpp"
#include "ping/ping_tracker.hpp"
#include "pipeline/pipeline.hpp"
#include "pipeline/stream_demux.hpp"
#include "pvp/pvp_plugin.hpp"
#include "vitals/vitals_plugin.hpp"
#include "protocol/events.hpp"
#include "protocol/frame_decoder.hpp"
#include "protocol/packet_parser.hpp"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace aion2::replay {

struct ReportOptions {
    bool opcodes{false};
    bool events{false};
    /// Effects, the local player's skill uses and cooldown changes: --events leaves
    /// them out, at some 16,000 a dungeon run.
    bool auras{false};
    bool fights{false};
    /// Each player's skills, healing and damage taken under their fight's table.
    bool skills{false};
    /// Each fight's deaths with their recaps, under its table.
    bool deaths{false};
    /// Each player's active time, under their fight's table.
    bool active{false};
    /// Each fight's effect uptime: party buffs, debuffs on the party, and the
    /// party's effects on enemies.
    bool effects{false};
    /// Each player's casts per skill, under their fight's table.
    bool casts{false};
    /// Each pong, and per connection how its echo and the heartbeats spread.
    bool ping{false};
    /// Each player the Combat Power plugin takes for an enemy, as they become one and
    /// stop being one, and why: their side, a fight, their faction.
    bool enemies{false};
    /// The Vitals plugin's target and own figures, once a second with a target.
    bool vitals{false};
    /// The PvP plugin's kills, deaths and assists, with their points, and its totals.
    bool pvp{false};
    /// The effects and skills no table names, counted.
    bool unnamed{false};
    bool unknown{false};
    bool anonymize{false};
    bool dump_all{false};
    std::set<uint16_t> dump;
    size_t dump_limit{20};
};

/// Prints what aion2meter-replay asked for as the pipeline runs, and the summaries
/// at the end. Times are seconds from the capture's first game frame, so the output
/// of a capture is the same on every run and machine: `make fixtures` diffs it.
class Report {
public:
    explicit Report(const ReportOptions& options) : m_opt(options) {}

    void on_frame(const proto::Frame& frame, pipeline::FrameOutcome outcome);
    void on_event(const proto::ParsedEvent& event, const meter::CombatantRegistry& registry);
    void on_fight(const meter::FightSummary& fight);
    /// One player's skills, healing and damage taken (--skills).
    void print_breakdown(const meter::CombatantTotals& c) const;
    /// The fight's deaths (--deaths), active times (--active) and effects (--effects).
    void print_detail(const meter::FightSummary& f) const;
    /// Each player's casts per skill (--casts).
    void print_casts(const meter::FightSummary& f) const;

    void print_flows(const pipeline::StreamDemux& demux) const;
    void print_parse(const proto::ParseStats& stats) const;
    void print_opcodes() const;
    /// Per connection: the pongs' spread and the heartbeats' jitter (--ping).
    void print_ping() const;
    /// The effects and skills no table names, the most seen first (--unnamed).
    void print_unnamed() const;
    /// The PvP plugin's records, oldest first, and the session's tally (--pvp).
    void print_pvp(const pvp::PvpPlugin& plugin) const;

    [[nodiscard]] uint64_t frames() const;
    [[nodiscard]] size_t distinct_opcodes() const { return m_stats.size(); }
    [[nodiscard]] Micros span() const { return m_last_ts > m_first_ts ? m_last_ts - m_first_ts : 0; }
    [[nodiscard]] size_t fights() const noexcept { return m_fights; }

private:
    struct OpcodeStats {
        uint64_t count{0};
        size_t min{0};
        size_t max{0};
        uint64_t total{0};
        uint64_t in_bundle{0};
        uint64_t flagged{0};
        uint64_t failed{0};
    };

    /// What --ping gathers of one connection.
    struct PingFlow {
        /// Each pong's arrival less the clock it echoes, in ms. A capture has no
        /// counter to make a ping of it, but its spread above its least is the
        /// ping's own.
        std::vector<double> echo_ms;
        /// The client's clock at the first pong, as seconds of uptime.
        double uptime_s{0.0};
        uint64_t heartbeats{0};
        double jitter_sum{0.0};
        double jitter_max{0.0};
    };

    /// What --unnamed gathers of one effect no table names.
    struct UnnamedEffect {
        uint64_t count{0};
        uint64_t min_ms{0};
        uint64_t max_ms{0};
        bool permanent{false};
        uint32_t source_skill{0};
        /// Who put it on whom, as the last record said: "self", "player", an npc's name.
        std::string from;
    };

    void note_ping(const proto::ParsedEvent& event);
    /// Feeds the Combat Power plugin and prints who became or stopped being an
    /// enemy (--enemies).
    void note_enemies(const proto::ParsedEvent& event);
    /// Feeds the Vitals plugin and prints what it holds (--vitals).
    void note_vitals(const proto::ParsedEvent& event);
    void note_unnamed(const proto::ParsedEvent& event, const meter::CombatantRegistry& registry);
    [[nodiscard]] double rel(Micros ts) const;
    [[nodiscard]] std::string who(uint32_t id, const meter::CombatantRegistry& registry) const;
    [[nodiscard]] std::string name(const std::string& real, uint32_t id) const;
    void dump_frame(const proto::Frame& frame, const char* why);

    const ReportOptions& m_opt;
    /// The server's clock less the capture's, in ms, from the last heartbeat: where an
    /// effect's stated end falls.
    int64_t m_server_ahead_ms{0};
    bool m_have_server_clock{false};
    std::map<uint16_t, OpcodeStats> m_stats;
    std::map<uint16_t, size_t> m_dumped;
    Micros m_first_ts{0};
    Micros m_last_ts{0};
    size_t m_fights{0};
    /// The plugin's own sums, for the jitter. It follows the newest connection.
    ping::PingTracker m_ping;
    std::map<uint32_t, PingFlow> m_ping_flows;
    std::map<uint32_t, UnnamedEffect> m_unnamed_effects;
    /// --enemies: the plugin as the app runs it, who it took for an enemy after the
    /// last event, and each player's side and faction as their last record said.
    combat_power::PowerPlugin m_power;
    vitals::VitalsPlugin m_vitals;
    Micros m_vitals_printed{0};
    std::map<uint32_t, combat_power::PowerRow> m_enemies;
    std::map<uint32_t, std::pair<uint8_t, uint8_t>> m_side_faction;
    /// Skill codes with no name, and how often they were used, hit or cast.
    std::map<uint32_t, uint64_t> m_unnamed_skills;
};

} // namespace aion2::replay

#include "pipeline/pipeline.hpp"

#include <utility>
#include <variant>

namespace aion2::pipeline {

Pipeline::Pipeline(PipelineOptions options)
    : m_demux(options.demux), m_engine(options.meter), m_plugins(options.plugins) {}

void Pipeline::on_packet(uint32_t link, std::span<const uint8_t> data, Micros ts) {
    m_demux.on_packet(link, data, ts, *this);
    if (ts >= m_last_tick + kTickEvery) tick(ts);
}

void Pipeline::on_frame(const proto::Frame& frame) {
    const proto::ParseStats& stats = m_parser.stats();
    const uint64_t decoded = stats.decoded;
    const uint64_t failed = stats.failed;
    const uint64_t unknown = stats.unknown;
    // Before the parse: a frame the parser cannot read still says a connection is
    // there (the first of a zone's new one is such a frame).
    if (m_plugins.ping) m_ping.on_connection_seen(frame.connection);
    m_events.clear();
    m_parser.parse(frame, m_events);
    if (m_frame_observer) {
        FrameOutcome outcome = FrameOutcome::Ignored;
        if (stats.decoded > decoded) outcome = FrameOutcome::Decoded;
        else if (stats.failed > failed) outcome = FrameOutcome::Failed;
        else if (stats.unknown > unknown) outcome = FrameOutcome::Unknown;
        m_frame_observer(frame, outcome);
    }
    if (m_events.empty()) return;
    if (m_plugins.combat_meter) m_engine.set_capture_counters(capture_totals());
    for (const auto& e : m_events) {
        if (m_event_observer) m_event_observer(e);
        note_where(e);
        if (m_plugins.combat_meter) {
            m_engine.on_event(e);
        } else {
            keep_for_meter(e);
        }
        m_pets.on_event(e);
        m_vitals.on_event(e);
        if (m_plugins.auras) m_auras.on_event(e);
        if (m_plugins.ping) m_ping.on_event(e);
        if (m_plugins.combat_power) m_power.on_event(e);
        if (m_plugins.pvp) {
            m_pvp.on_event(e);
        } else {
            keep_for_pvp(e);
        }
    }
}

void Pipeline::on_connection_closed(uint32_t connection, Micros ts) {
    if (m_plugins.ping) m_ping.on_connection_closed(connection, ts);
}

void Pipeline::note_where(const proto::ParsedEvent& e) {
    if (const auto* m = std::get_if<proto::MapLoad>(&e.event)) {
        m_map_id = m->map_id;
    } else if (const auto* id = std::get_if<proto::Identity>(&e.event)) {
        if (id->own && !id->scanned && !id->name.empty()) m_local_name = id->name;
    }
}

namespace {

/// Whether `e` says where the local player is: a map load, the party's roster, or
/// their own record.
[[nodiscard]] bool says_where(const proto::ParsedEvent& e) {
    const auto* id = std::get_if<proto::Identity>(&e.event);
    return std::holds_alternative<proto::MapLoad>(e.event) || std::holds_alternative<proto::PartyRoster>(e.event) ||
           (id != nullptr && id->own && !id->scanned);
}

/// Keeps `e` in `kept`, the last of each kind only: one says all an earlier one did.
void keep_last(std::vector<proto::ParsedEvent>& kept, const proto::ParsedEvent& e) {
    std::erase_if(kept, [&](const proto::ParsedEvent& k) { return k.event.index() == e.event.index(); });
    kept.push_back(e);
}

} // namespace

void Pipeline::keep_for_meter(const proto::ParsedEvent& e) {
    if (says_where(e)) keep_last(m_kept_for_meter, e);
}

void Pipeline::keep_for_pvp(const proto::ParsedEvent& e) {
    // The totals come only as the local player enters a map (their own record) and
    // after each change: without the last of them, the first change it saw would
    // have nothing to go from.
    if (says_where(e) || std::holds_alternative<proto::RankingPoints>(e.event) ||
        std::holds_alternative<proto::AbyssPoints>(e.event)) {
        keep_last(m_kept_for_pvp, e);
    }
}

void Pipeline::tick(Micros now) {
    m_last_tick = now;
    m_demux.tick(now, *this);
    if (m_plugins.combat_meter) {
        m_engine.set_capture_counters(capture_totals());
        m_engine.tick(now);
    }
    if (m_plugins.auras) m_auras.tick(now);
    if (m_plugins.ping) m_ping.tick(now);
    if (m_plugins.combat_power) m_power.tick(now);
    if (m_plugins.pvp) m_pvp.tick(now);
    m_pets.tick(now);
    m_vitals.tick(now);
}

void Pipeline::end_fight(meter::EndReason reason, Micros now) {
    m_engine.set_capture_counters(capture_totals());
    m_engine.end_fight(reason, now);
}

void Pipeline::set_plugins(const aion2::plugins::PluginSwitches& on, Micros now) {
    if (m_plugins.combat_meter && !on.combat_meter) {
        end_fight(meter::EndReason::Manual, now);
        // It will miss what is put on and taken off meanwhile.
        m_engine.forget_effects();
        m_kept_for_meter.clear();
    } else if (!m_plugins.combat_meter && on.combat_meter) {
        // Back on: a map loaded meanwhile is a map change to it, as it would have
        // been; the rest it learns as a meter started mid-visit does.
        for (const proto::ParsedEvent& e : std::exchange(m_kept_for_meter, {})) m_engine.on_event(e);
    }
    if (m_plugins.auras && !on.auras) m_auras.clear();
    if (m_plugins.ping && !on.ping) m_ping.clear();
    if (m_plugins.combat_power && !on.combat_power) m_power.clear();
    if (m_plugins.pvp && !on.pvp) {
        m_pvp.clear();
    } else if (!m_plugins.pvp && on.pvp) {
        // On mid-map: where it is, who the local player is, and their totals, as they
        // last came. Its session starts now, not with the oldest of them.
        const std::vector<proto::ParsedEvent> kept = std::exchange(m_kept_for_pvp, {});
        for (const proto::ParsedEvent& e : kept) m_pvp.on_event(e);
        if (!kept.empty()) m_pvp.reset(now);
    }
    m_plugins = on;
}

meter::CaptureQuality Pipeline::capture_totals() const {
    meter::CaptureQuality q;
    q.gap_bytes = m_demux.game_gap_bytes();
    q.resyncs = m_demux.game_resyncs();
    q.bundle_errors = m_demux.game_bundle_errors();
    q.dropped_packets = m_dropped;
    return q;
}

LiveSnapshot Pipeline::snapshot(Micros now) const {
    LiveSnapshot s;
    s.fight = m_engine.current();
    s.recent.assign(m_engine.recent().begin(), m_engine.recent().end());
    s.recent_revision = m_engine.recent_revision();
    const Micros last = m_demux.last_game_ts();
    if (last == 0) {
        s.capture = CaptureState::Waiting;
    } else if (now > last && now - last >= kQuietAfter) {
        s.capture = CaptureState::Quiet;
    } else {
        s.capture = CaptureState::Live;
    }
    // The meter's registry knows the local player best (it names them from 00 8D
    // when 33 36 was missed), but only while it is fed. The map and the name are
    // every overlay's and the dashboard's, so they never hang on the meter's switch.
    if (m_plugins.combat_meter) {
        const auto& reg = m_engine.registry();
        if (reg.local_player() != 0) s.local_name = reg.display_name(reg.local_player());
    }
    if (s.local_name.empty()) s.local_name = m_local_name;
    s.map_id = m_map_id;
    s.now = now;
    s.parse = m_parser.stats();
    s.capture_totals = capture_totals();
    if (m_plugins.auras) s.auras = m_auras.snapshot(now);
    if (m_plugins.ping) s.ping = m_ping.snapshot(now);
    if (m_plugins.combat_power) s.power = m_power.snapshot(now);
    if (m_plugins.pvp) s.pvp = m_pvp.snapshot();
    if (m_plugins.pets) s.pets = m_pets.snapshot();
    if (m_plugins.vitals) s.vitals = m_vitals.snapshot(now);
    return s;
}

} // namespace aion2::pipeline

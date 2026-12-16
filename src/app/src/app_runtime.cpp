#include "app/app_runtime.hpp"

#include "common/config/json_file.hpp"
#include "common/os/logger.hpp"
#include "common/time_format.hpp"
#include "pets/pet_store.hpp"

#include <algorithm>
#include <chrono>

namespace aion2::app {

namespace {

constexpr auto kPopTimeout = std::chrono::milliseconds(20);
constexpr auto kPetsSaveEvery = std::chrono::seconds(5);

pipeline::PipelineOptions pipeline_options(const AppSettings& s) {
    pipeline::PipelineOptions o;
    o.demux.server_port = static_cast<uint16_t>(s.capture.server_port);
    o.demux.any_port = s.capture.detect_relays;
    o.meter = s.meter;
    o.plugins = s.plugins;
    return o;
}

} // namespace

AppRuntime::AppRuntime(AppSettings settings, std::filesystem::path data_dir)
    : m_settings(std::move(settings)),
      m_data_dir(std::move(data_dir)),
      m_pipeline(pipeline_options(m_settings)),
      m_sessions(m_data_dir / "captures", {}),
      m_store(m_data_dir / "history") {
    m_history = m_store.load_index();
    m_history_revision = 1;
    if (const auto pets = config::read_json_file(m_data_dir / "pets.json")) {
        m_pipeline.load_pets(aion2::pets::library_from(*pets), aion2::pets::last_character_from(*pets));
        m_pets_saved_revision = m_pipeline.pet_plugin().library_revision();
    }
}

AppRuntime::~AppRuntime() { stop(); }

bool AppRuntime::start(std::unique_ptr<capture::PacketSource> source, std::string& error) {
    m_source = std::move(source);
    const bool started = m_source->start(
        [this](capture::OwnedPacket&& pkt) { (void)m_queue.try_push(std::move(pkt)); }, error);
    if (!started) {
        set_status(error);
        os::Logger::error("capture failed to start: " + error);
        return false;
    }
    m_stop = false;
    m_thread = std::thread([this] { run(); });
    return true;
}

void AppRuntime::stop() {
    // The engine thread first: it reads the source (dropped(), now()), and stopping
    // the source frees what those read. Pushes into the closed queue just fail.
    m_stop = true;
    m_queue.close();
    if (m_thread.joinable()) m_thread.join();
    if (m_source) m_source->stop();
}

void AppRuntime::run() {
    Micros last_tick = 0;
    Micros last_publish = 0;
    // Capture time from the first packet on; it never goes back.
    Micros last_now = 0;
    // The latest packet's capture time, and the source's clock as the engine took it
    // off the queue: what quiet time runs on from.
    Micros last_packet = 0;
    Micros source_at_packet = 0;
    while (!m_stop.load()) {
        auto pkt = m_queue.pop_for(kPopTimeout);
        const Micros source_now = m_source->now();
        Micros now = source_now;
        if (pkt) {
            // While packets are queued, time is the packet's: the source's clock runs
            // ahead of a backlog, and ticking on it would end fights whose hits are
            // still waiting in the queue.
            now = std::max(last_now, pkt->ts);
            if (pkt->ts >= last_packet) {
                last_packet = pkt->ts;
                source_at_packet = source_now;
            }
        } else if (last_packet != 0) {
            // Only an empty queue lets time move on: from the latest packet, by as
            // much as the source's clock has run since the engine took it. Never to
            // the source's clock itself: live it is the wall clock, while Npcap stamps
            // packets on the performance counter, and the gap between the two would
            // read as quiet time (a stall, to the Ping plugin). Taken at dequeue, a
            // backlog makes it trail, never lead; a step back of the source's clock
            // holds it still.
            const Micros elapsed = source_now > source_at_packet ? source_now - source_at_packet : 0;
            now = std::max(last_now, last_packet + elapsed);
        }
        // Before the first packet there is no capture time: the source's clock only
        // names a recording and dates the empty snapshots.
        const bool captured = last_packet != 0;
        if (captured) last_now = now;

        // Before the packet, so a recording started now includes it.
        handle_recording(now);
        record(pkt ? &*pkt : nullptr, now);
        if (pkt) {
            // The counter offset before the packet, not only at the tick: a pong in
            // the first packets would otherwise read as a replay's, with no counter.
            m_pipeline.set_counter_offset(m_source->counter_offset());
            m_pipeline.on_packet(pkt->link_type, pkt->data, pkt->ts);
        }

        apply_requests(now);
        const bool ended = m_end_fight_requested.exchange(false);
        if (ended) m_pipeline.end_fight(meter::EndReason::Manual, now);
        const bool reset = m_pvp_reset_requested.exchange(false);
        if (reset) m_pipeline.reset_pvp(now);

        // Nothing to tick before a packet; ticked on the source's clock, the
        // pipeline would wait for capture time to catch up with it.
        if (captured && now >= last_tick + pipeline::Pipeline::kTickEvery) {
            m_pipeline.set_dropped_packets(m_queue.dropped() + m_source->dropped());
            m_pipeline.set_counter_offset(m_source->counter_offset());
            m_pipeline.tick(now);
            last_tick = now;
        }
        save_finished();
        save_pets(false);

        // Published on capture time, once more whenever the queue runs dry so a
        // replay at full speed still ends on its final state, and after a manual end
        // or a PvP reset even when the clock stands still (a finished replay).
        if (ended || reset || now >= last_publish + kPublishEvery || (!pkt && last_publish != now)) {
            publish(now);
            last_publish = now;
        }
    }
    // Quitting, or restarting into an update, ends the fight under way as switching
    // the meter off does, and saves it: a boss fight is still live for kill_grace_s
    // after the kill, and any fight for its idle wait. What is still queued goes in
    // first; the queue is closed, so that is all there is.
    while (auto pkt = m_queue.pop_for(std::chrono::milliseconds(0))) {
        record(&*pkt, pkt->ts);
        m_pipeline.on_packet(pkt->link_type, pkt->data, pkt->ts);
        last_packet = std::max(last_packet, pkt->ts);
    }
    m_pipeline.end_fight(meter::EndReason::Manual, last_packet);
    save_finished();
    save_pets(true);
    if (m_recorder.is_open()) m_recorder.close();
    m_sessions.close();
    m_keeping_session = false;
}

void AppRuntime::publish(Micros now) {
    m_snapshot.publish(m_pipeline.snapshot(now));
    const std::string status = m_source->status();
    std::lock_guard<std::mutex> lock(m_mutex);
    m_status = status;
}

void AppRuntime::record(const capture::OwnedPacket* pkt, Micros now) {
    if (pkt != nullptr && m_recorder.is_open()) m_recorder.write(pkt->link_type, pkt->ts, pkt->data);
    const int max_gb = m_keep_sessions_gb.load();
    if (max_gb <= 0) {
        m_sessions.close();
    } else if (pkt != nullptr) {
        m_sessions.set_max_total(static_cast<uint64_t>(max_gb) << 30);
        m_sessions.write(pkt->link_type, pkt->ts, pkt->data);
    } else {
        m_sessions.tick(now);
    }
    m_keeping_session = m_sessions.is_open();
}

void AppRuntime::handle_recording(Micros now) {
    const int request = m_recording_request.exchange(-1);
    if (request == 1 && !m_recorder.is_open()) {
        const std::filesystem::path path = captures_dir() / ("aion2-" + common::utc_file_stamp(now) + ".pcapng");
        std::string error;
        if (m_recorder.open(path, error)) {
            m_recording = true;
            std::lock_guard<std::mutex> lock(m_mutex);
            m_recording_path = path.string();
            os::Logger::info("recording started");
        } else {
            os::Logger::error("cannot start recording: " + error);
        }
    } else if (request == 0 && m_recorder.is_open()) {
        m_recorder.close();
        m_recording = false;
        os::Logger::info("recording stopped");
    }
}

void AppRuntime::update_settings(const meter::MeterSettings& meter, const HistorySettings& history,
                                 const aion2::plugins::PluginSwitches& plugins) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_pending_settings = PendingSettings{meter, history, plugins};
}

void AppRuntime::request_delete_fights(std::vector<std::string> files) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_history_requests.push_back(HistoryRequest{HistoryRequest::Kind::Delete, std::move(files)});
}

void AppRuntime::request_keep_fights(std::vector<std::string> files, bool kept) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_history_requests.push_back(
        HistoryRequest{kept ? HistoryRequest::Kind::Keep : HistoryRequest::Kind::Unkeep, std::move(files)});
}

void AppRuntime::apply_requests(Micros now) {
    std::optional<PendingSettings> pending;
    std::vector<HistoryRequest> requests;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        pending.swap(m_pending_settings);
        requests.swap(m_history_requests);
    }
    if (pending) {
        m_settings.meter = pending->meter;
        m_settings.history = pending->history;
        m_settings.plugins = pending->plugins;
        m_pipeline.set_meter_settings(m_settings.meter);
        m_pipeline.set_plugins(m_settings.plugins, now);
    }
    bool history_changed = false;
    if (m_clear_history_requested.exchange(false)) {
        const size_t removed = m_store.clear();
        os::Logger::info("history cleared: " + std::to_string(removed) + " fights deleted");
        history_changed = true;
    }
    // Counts only: file names carry no character's name, but the log never needs them.
    for (const auto& r : requests) {
        const std::string asked = std::to_string(r.files.size());
        if (r.kind == HistoryRequest::Kind::Delete) {
            const size_t removed = m_store.remove(r.files);
            os::Logger::info("history: " + std::to_string(removed) + " of " + asked + " fights deleted");
        } else {
            const bool keep = r.kind == HistoryRequest::Kind::Keep;
            const size_t changed = m_store.set_kept(r.files, keep);
            os::Logger::info("history: " + std::to_string(changed) + " of " + asked + " fights " +
                             (keep ? "kept" : "no longer kept"));
        }
        history_changed = true;
    }
    if (history_changed) reload_history();
}

void AppRuntime::reload_history() {
    auto index = m_store.load_index();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_history = std::move(index);
    }
    ++m_history_revision;
}

void AppRuntime::save_finished() {
    bool saved_any = false;
    for (const auto& fight : m_pipeline.take_finished()) {
        if (!meter::worth_saving(fight, m_settings.meter)) continue;
        const std::string error = m_store.save(fight);
        if (!error.empty()) {
            os::Logger::error("cannot save fight " + std::to_string(fight.id) + ": " + error);
            continue;
        }
        saved_any = true;
    }
    if (!saved_any) return;

    // Kept fights neither go nor count.
    const auto keep = static_cast<size_t>(m_settings.history.max_fights);
    const auto index = m_store.load_index();
    const auto unkept = static_cast<size_t>(
        std::count_if(index.begin(), index.end(), [](const meter::HistoryEntry& e) { return !e.kept; }));
    if (unkept > keep + static_cast<size_t>(kPruneSlack)) m_store.prune(keep);
    reload_history();
}

void AppRuntime::save_pets(bool at_once) {
    const aion2::pets::PetPlugin& pets = m_pipeline.pet_plugin();
    if (pets.library_revision() == m_pets_saved_revision) return;
    // Souls come with nearly every kill: not a write for each.
    const auto now = std::chrono::steady_clock::now();
    if (!at_once && now < m_pets_saved_at + kPetsSaveEvery) return;
    m_pets_saved_at = now;
    m_pets_saved_revision = pets.library_revision();
    const std::string error =
        config::write_json_atomic(m_data_dir / "pets.json", aion2::pets::to_json(pets.library(), pets.last_character()));
    if (!error.empty()) os::Logger::error("cannot save the pets: " + error);
}

std::vector<meter::HistoryEntry> AppRuntime::history() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_history;
}

std::optional<meter::FightSummary> AppRuntime::load_fight(const std::string& file) const {
    // Read-only, and HistoryStore keeps no state between calls: safe off the engine thread.
    return meter::HistoryStore(history_dir()).load(file);
}

std::string AppRuntime::source_status() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_status;
}

void AppRuntime::set_status(std::string status) {
    std::lock_guard<std::mutex> lock(m_mutex);
    m_status = std::move(status);
}

bool AppRuntime::source_finished() const { return m_source && m_source->finished(); }

std::string AppRuntime::recording_path() const {
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_recording_path;
}

} // namespace aion2::app

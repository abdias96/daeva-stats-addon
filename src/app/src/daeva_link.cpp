#include "app/daeva_link.hpp"

#include "common/config/json.hpp"
#include "common/os/logger.hpp"
#include "game/map_names.hpp"

#include <algorithm>

namespace aion2::app {

namespace {

using config::JsonValue;

/// Where the site's answers are read; they are a few hundred bytes.
constexpr size_t kMaxAnswer = 64 * 1024;

std::string_view kind_name(pvp::PvpKind kind) noexcept {
    switch (kind) {
        case pvp::PvpKind::Kill:   return "baja";
        case pvp::PvpKind::Death:  return "muerte";
        case pvp::PvpKind::Assist: return "asistencia";
    }
    return "baja";
}

JsonValue record_json(const pvp::PvpRecord& r) {
    JsonValue out;
    out["tipo"] = std::string(kind_name(r.kind));
    out["cuando"] = static_cast<int64_t>(r.ts / 1000);
    if (r.map_id != 0) {
        out["mapa_id"] = r.map_id;
        if (const std::string_view map = game::map_name(r.map_id); !map.empty()) out["mapa"] = std::string(map);
    }
    const pvp::Opponent& o = r.opponent;
    if (o.cls != game::AionClass::Unknown) out["clase"] = std::string(game::class_name(o.cls));
    if (o.level != 0) out["nivel"] = static_cast<uint32_t>(o.level);
    if (o.combat_power != 0) out["poder"] = o.combat_power;
    if (o.abyss_rank != 0) out["rango"] = static_cast<uint32_t>(o.abyss_rank);
    if (r.has_ranking_points && !r.ranking_points_unknown) out["puntos_rango"] = r.ranking_points;
    if (r.has_abyss_points && !r.abyss_points_unknown) out["puntos_abismo"] = r.abyss_points;
    return out;
}

std::optional<JsonValue> body_json(const os::HttpResponse& response) {
    return JsonValue::parse(std::string_view(reinterpret_cast<const char*>(response.body.data()), response.body.size()));
}

} // namespace

bool plausible_daeva_code(std::string_view code) noexcept {
    if (code.size() != 35 || !code.starts_with("ds_")) return false;
    return std::all_of(code.begin() + 3, code.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

std::string daeva_pvp_json(std::string_view character, std::span<const pvp::PvpRecord> records) {
    JsonValue::ArrayType list;
    list.reserve(records.size());
    for (const pvp::PvpRecord& r : records) list.push_back(record_json(r));
    JsonValue root;
    root["personaje"] = std::string(character);
    root["registros"] = JsonValue(std::move(list));
    return root.stringify_compact();
}

DaevaLink::DaevaLink(Get get, Post post) : m_get(std::move(get)), m_post(std::move(post)) {}

DaevaLink::~DaevaLink() {
    stop();
}

void DaevaLink::start() {
    if (!m_worker.joinable()) m_worker = std::thread([this] { run(); });
}

void DaevaLink::stop() {
    {
        const std::lock_guard lock(m_mutex);
        if (m_stopping) return;
        m_stopping = true;
        m_check = false;
        // The app is closing: what is still settling goes as it is.
        for (auto& [key, entry] : m_settling) {
            if (!entry.character.empty()) m_queue.push_back(std::move(entry));
        }
        m_settling.clear();
    }
    m_wake.notify_all();
    if (m_worker.joinable()) m_worker.join();
}

void DaevaLink::configure(const DaevaSettings& settings, Micros now) {
    {
        const std::lock_guard lock(m_mutex);
        if (settings == m_settings) return;
        const bool was_active = active();
        const bool new_code = settings.code != m_settings.code;
        m_settings = settings;
        ++m_generation;
        if (new_code) {
            // Another code may be another account: nothing taken for one goes to the other.
            m_queue.clear();
            m_settling.clear();
            m_unlinked.clear();
            m_status = {};
            m_bad_code = false;
        }
        if (!active()) {
            m_queue.clear();
            m_settling.clear();
            m_unlinked.clear();
            m_check = false;
            m_status.checking = false;
        } else if (!was_active || new_code) {
            m_since = now;
            m_check = true;
        }
        m_status.error.clear();
        m_not_before = {};
        m_backoff = {};
    }
    m_wake.notify_all();
}

void DaevaLink::observe(std::string_view character, std::span<const pvp::PvpRecord> feed, Micros now) {
    bool queued = false;
    {
        const std::lock_guard lock(m_mutex);
        if (!active()) return;
        std::set<Key> in_feed;
        for (const pvp::PvpRecord& r : feed) {
            const Key key{r.ts, r.kind};
            in_feed.insert(key);
            if (r.ts < m_since) continue;
            if (const auto it = m_settling.find(key); it != m_settling.end()) {
                it->second.record = r;
            } else if (!m_seen.contains(key)) {
                m_settling.emplace(key, Entry{std::string(character), r});
            }
        }
        m_seen = std::move(in_feed);
        for (auto it = m_settling.begin(); it != m_settling.end();) {
            Entry& entry = it->second;
            if (entry.character.empty()) entry.character = character;
            if (entry.character.empty() || now - entry.record.ts < kSettle) {
                ++it;
                continue;
            }
            m_queue.push_back(std::move(entry));
            it = m_settling.erase(it);
            queued = true;
        }
        while (m_queue.size() > kMaxWaiting) m_queue.pop_front();
        while (m_settling.size() > kMaxWaiting) m_settling.erase(m_settling.begin());
    }
    if (queued) m_wake.notify_all();
}

void DaevaLink::check_now() {
    {
        const std::lock_guard lock(m_mutex);
        if (m_settings.code.empty()) return;
        m_check = true;
        m_not_before = {};
    }
    m_wake.notify_all();
}

DaevaStatus DaevaLink::status() const {
    const std::lock_guard lock(m_mutex);
    DaevaStatus s = m_status;
    s.checking = s.checking || (m_check && s.error.empty());
    s.waiting = m_queue.size() + m_settling.size();
    s.unlinked = static_cast<size_t>(std::count_if(m_queue.begin(), m_queue.end(), [this](const Entry& e) {
        return m_unlinked.contains(e.character);
    }));
    if (!m_settings.enabled) s.state = DaevaState::Off;
    else if (m_settings.code.empty()) s.state = DaevaState::NoCode;
    else if (m_bad_code) s.state = DaevaState::BadCode;
    else if (!m_status.error.empty()) s.state = DaevaState::Retrying;
    else s.state = DaevaState::Ready;
    return s;
}

os::HttpRequest DaevaLink::request(std::string_view url, const std::string& code) const {
    os::HttpRequest r;
    r.url = std::string(url);
    r.headers = {{"Authorization", "Bearer " + code}, {"Accept", "application/json"}};
    r.max_bytes = kMaxAnswer;
    r.follow_redirects = false;
    return r;
}

void DaevaLink::failed(Clock::time_point now, std::string error) {
    m_backoff = m_backoff.count() == 0 ? kFirstRetry : std::min(m_backoff * 2, kLastRetry);
    m_not_before = now + m_backoff;
    m_status.error = std::move(error);
}

void DaevaLink::check(const std::string& code, uint64_t generation, Clock::time_point now) {
    std::string error;
    const auto response = m_get(request(DAEVA_STATUS_URL, code), &error);
    const std::lock_guard lock(m_mutex);
    m_status.checking = false;
    if (generation != m_generation) return;
    if (!response) {
        m_check = active();
        return failed(now, std::move(error));
    }
    if (response->status == 401) {
        m_bad_code = true;
        m_status.characters.reset();
        m_status.error.clear();
        return;
    }
    const auto json = response->status == 200 ? body_json(*response) : std::nullopt;
    if (!json || !(*json)["personajes"].is_array()) {
        m_check = active();
        return failed(now, "the site answered " + std::to_string(response->status));
    }
    std::vector<std::string> names;
    for (const JsonValue& name : (*json)["personajes"].as_array()) names.push_back(name.as_string());
    m_status.characters = std::move(names);
    m_status.error.clear();
    m_bad_code = false;
    m_unlinked.clear();
    m_backoff = {};
}

bool DaevaLink::pump(Clock::time_point now) {
    std::string code;
    uint64_t generation = 0;
    std::string character;
    std::vector<pvp::PvpRecord> batch;
    bool checking = false;
    {
        const std::lock_guard lock(m_mutex);
        if (m_settings.code.empty() || now < m_not_before) return false;
        code = m_settings.code;
        generation = m_generation;
        if (m_check) {
            m_check = false;
            m_status.checking = true;
            checking = true;
        } else {
            if (!active() || m_bad_code) return false;
            // One character a request, and those not on the account left out for now.
            for (const Entry& e : m_queue) {
                if (batch.size() == kMaxBatch) break;
                if (const auto it = m_unlinked.find(e.character); it != m_unlinked.end() && now < it->second) continue;
                if (character.empty()) character = e.character;
                if (e.character == character) batch.push_back(e.record);
            }
            if (batch.empty()) return false;
        }
    }
    if (checking) {
        check(code, generation, now);
        return true;
    }

    os::HttpRequest post = request(DAEVA_PVP_URL, code);
    post.headers.emplace_back("Content-Type", "application/json");
    std::string error;
    const auto response = m_post(post, daeva_pvp_json(character, batch), &error);

    const std::lock_guard lock(m_mutex);
    if (generation != m_generation) return true;
    if (!response) {
        failed(now, std::move(error));
        return true;
    }
    const auto drop_batch = [&] {
        std::erase_if(m_queue, [&](const Entry& e) {
            return e.character == character && std::find(batch.begin(), batch.end(), e.record) != batch.end();
        });
    };
    switch (response->status) {
        case 200:
            drop_batch();
            m_unlinked.erase(character);
            m_status.sent += batch.size();
            m_status.error.clear();
            m_backoff = {};
            os::Logger::info("daeva stats: " + std::to_string(batch.size()) + " PvP records uploaded");
            break;
        case 401:
            m_bad_code = true;
            m_status.characters.reset();
            m_status.error.clear();
            break;
        case 409:
            m_unlinked[character] = now + kLastRetry;
            break;
        case 400:
        case 413:
            // The site will never take these; trying again would hold up the rest.
            drop_batch();
            os::Logger::warn("daeva stats: the site refused " + std::to_string(batch.size()) + " PvP records (" +
                             std::to_string(response->status) + ")");
            break;
        default:
            failed(now, "the site answered " + std::to_string(response->status));
            break;
    }
    return true;
}

void DaevaLink::run() {
    for (;;) {
        // Taken before the last round, so what stop() queued is still sent.
        const bool last = m_stopping;
        while (pump(Clock::now())) {
            if (m_stopping) break;
        }
        if (last) return;
        std::unique_lock lock(m_mutex);
        if (!m_stopping) m_wake.wait_for(lock, std::chrono::seconds(1));
    }
}

} // namespace aion2::app

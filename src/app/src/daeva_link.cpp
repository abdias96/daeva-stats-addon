#include "app/daeva_link.hpp"

#include "common/config/json.hpp"
#include "common/os/logger.hpp"
#include "game/map_names.hpp"
#include "game/skill_names.hpp"
#include "meter/fight_detail.hpp"

#include <algorithm>
#include <cmath>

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

JsonValue fight_json(const DaevaFight& f) {
    JsonValue out;
    out["cuando"] = static_cast<int64_t>(f.start_ts / 1000);
    out["duracion"] = f.duration_s;
    if (f.map_id != 0) {
        out["mapa_id"] = f.map_id;
        if (const std::string_view map = game::map_name(f.map_id); !map.empty()) out["mapa"] = std::string(map);
    }
    out["jefe_id"] = f.boss_code;
    if (!f.boss.empty()) out["jefe"] = f.boss;
    out["muerto"] = f.killed;
    out["jugadores"] = f.players;
    out["dps"] = static_cast<int64_t>(f.dps);
    out["hps"] = static_cast<int64_t>(f.hps);
    out["cuota"] = f.share;
    out["muertes"] = f.deaths;
    if (f.active) out["activo"] = *f.active;
    if (f.crit) out["critico"] = *f.crit;
    if (f.back) out["espalda"] = *f.back;
    if (f.casts_per_minute) out["usos_min"] = *f.casts_per_minute;
    if (!f.skills.empty()) {
        JsonValue::ArrayType list;
        for (const DaevaSkill& k : f.skills) {
            JsonValue row;
            row["id"] = k.code;
            row["nombre"] = std::string(game::skill_name(k.code));
            row["usos"] = k.casts;
            row["parte"] = k.share;
            list.push_back(std::move(row));
        }
        out["habilidades"] = JsonValue(std::move(list));
    }
    if (!f.buffs.empty()) {
        JsonValue::ArrayType list;
        for (const DaevaBuff& b : f.buffs) {
            JsonValue row;
            row["id"] = b.code;
            row["nombre"] = std::string(game::skill_name(b.code));
            row["activo"] = b.uptime;
            list.push_back(std::move(row));
        }
        out["mejoras"] = JsonValue(std::move(list));
    }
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

std::optional<DaevaFight> daeva_fight(const meter::FightSummary& fight) {
    if (fight.live || !fight.boss.is_boss || fight.boss.npc_code == 0 || !fight.quality.clean()) return std::nullopt;
    if (!(fight.duration_s >= DaevaLink::kMinFight && fight.duration_s <= DaevaLink::kMaxFight)) return std::nullopt;
    const auto me = std::find_if(fight.combatants.begin(), fight.combatants.end(),
                                 [](const meter::CombatantTotals& c) { return c.is_local; });
    if (me == fight.combatants.end()) return std::nullopt;

    const auto whole = [](double v) { return v > 0.0 ? static_cast<uint64_t>(std::llround(v)) : uint64_t{0}; };
    DaevaFight out;
    out.start_ts = fight.start_ts;
    out.duration_s = static_cast<uint32_t>(whole(fight.duration_s));
    out.map_id = fight.map_id;
    out.boss_code = fight.boss.npc_code;
    out.boss = fight.boss.label;
    out.killed = fight.boss.killed;
    out.players = static_cast<uint32_t>(std::min<size_t>(fight.combatants.size(), 200));
    out.dps = whole(me->dps);
    out.hps = whole(me->hps);
    out.share = std::clamp(me->share, 0.0, 1.0);
    if (me->hits.hits > 0) {
        out.active = me->active_share(fight.duration_s);
        out.crit = me->crit_rate();
        out.back = me->back_rate();
    }
    if (fight.has_casts) out.casts_per_minute = std::min(me->casts_per_minute(fight.duration_s), 1000.0);
    if (fight.detail) {
        const auto& deaths = fight.detail->deaths;
        out.deaths = static_cast<uint32_t>(std::min<std::ptrdiff_t>(
            std::count_if(deaths.begin(), deaths.end(),
                          [&](const meter::DeathRecord& d) { return d.player == me->id; }), 99));
        for (const meter::EffectUptimeRow& e : fight.detail->effects) {
            if (out.buffs.size() == DaevaLink::kMaxBuffs) break;
            // Their own, on themselves, from a skill: no food, no passive that comes by itself.
            if (e.side != meter::EffectSide::PartyBuff || e.target != me->id || e.caster != me->name) continue;
            if (!game::is_skill_key(e.key) || game::skill_name(e.key).empty()) continue;
            // A class skill is CCNNxxxx, and its passives are the NN from 71 up.
            if (e.key / 10000 % 100 > 70) continue;
            out.buffs.push_back({e.key, std::clamp(e.uptime(fight.duration_s), 0.0, 1.0)});
        }
    }
    if (fight.has_casts) {
        for (const meter::SkillCasts& c : me->cast_skills) {
            if (out.skills.size() == DaevaLink::kMaxSkills) break;
            if (game::skill_name(c.code).empty()) continue;
            const auto done = std::find_if(me->skills.begin(), me->skills.end(),
                                           [&](const meter::SkillTotals& k) { return k.code == c.code; });
            const double share = done == me->skills.end() || me->damage == 0
                ? 0.0 : static_cast<double>(done->damage) / static_cast<double>(me->damage);
            out.skills.push_back({c.code, static_cast<uint32_t>(std::min<uint64_t>(c.casts, 9999)), std::clamp(share, 0.0, 1.0)});
        }
    }
    return out;
}

std::string daeva_fights_json(std::string_view character, std::span<const DaevaFight> fights) {
    JsonValue::ArrayType list;
    list.reserve(fights.size());
    for (const DaevaFight& f : fights) list.push_back(fight_json(f));
    JsonValue root;
    root["personaje"] = std::string(character);
    root["peleas"] = JsonValue(std::move(list));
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
        const bool had_pvp = pvp_on();
        const bool had_fights = fights_on();
        const bool new_code = settings.code != m_settings.code;
        m_settings = settings;
        ++m_generation;
        if (new_code) {
            // Another code may be another account: nothing taken for one goes to the other.
            m_queue.clear();
            m_settling.clear();
            m_fights.clear();
            m_unlinked.clear();
            m_status = {};
            m_bad_code = false;
        }
        if (!pvp_on()) {
            m_queue.clear();
            m_settling.clear();
        } else if (!had_pvp || new_code) {
            m_since = now;
        }
        if (!fights_on()) {
            m_fights.clear();
        } else if (!had_fights || new_code) {
            m_fights_since = now;
        }
        if (!active()) {
            m_unlinked.clear();
            m_check = false;
            m_status.checking = false;
        } else if (!was_active || new_code) {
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
        if (!pvp_on()) return;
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

std::vector<std::string> DaevaLink::new_fights(std::span<const meter::HistoryEntry> history) {
    std::vector<std::string> files;
    const std::lock_guard lock(m_mutex);
    if (!fights_on()) return files;
    std::set<Micros> listed;
    for (const meter::HistoryEntry& e : history) {
        listed.insert(e.start_ts);
        if (e.is_boss && e.start_ts >= m_fights_since && !m_seen_fights.contains(e.start_ts)) files.push_back(e.file);
    }
    m_seen_fights = std::move(listed);
    return files;
}

void DaevaLink::add_fight(std::string_view character, const meter::FightSummary& fight) {
    auto summary = daeva_fight(fight);
    if (!summary) return;
    for (const meter::CombatantTotals& c : fight.combatants) {
        if (c.is_local && !c.name.empty()) character = c.name;
    }
    if (character.empty()) return;
    {
        const std::lock_guard lock(m_mutex);
        if (!fights_on() || fight.start_ts < m_fights_since) return;
        m_fights.push_back(FightEntry{std::string(character), std::move(*summary)});
        while (m_fights.size() > kMaxWaiting) m_fights.pop_front();
    }
    m_wake.notify_all();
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
    s.waiting = m_queue.size() + m_settling.size() + m_fights.size();
    const auto held = [this](const auto& e) { return m_unlinked.contains(e.character); };
    s.unlinked = static_cast<size_t>(std::count_if(m_queue.begin(), m_queue.end(), held) +
                                     std::count_if(m_fights.begin(), m_fights.end(), held));
    if (!m_settings.enabled && !m_settings.fights) s.state = DaevaState::Off;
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
    std::vector<DaevaFight> fights;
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
            const auto take = [&](const auto& queue, auto member, auto& into, size_t most) {
                for (const auto& e : queue) {
                    if (into.size() == most) break;
                    if (const auto it = m_unlinked.find(e.character); it != m_unlinked.end() && now < it->second) continue;
                    if (character.empty()) character = e.character;
                    if (e.character == character) into.push_back(e.*member);
                }
            };
            take(m_queue, &Entry::record, batch, kMaxBatch);
            if (batch.empty()) take(m_fights, &FightEntry::fight, fights, kMaxFightBatch);
            if (batch.empty() && fights.empty()) return false;
        }
    }
    if (checking) {
        check(code, generation, now);
        return true;
    }

    const bool pvp = !batch.empty();
    const size_t count = pvp ? batch.size() : fights.size();
    const std::string what = std::to_string(count) + (pvp ? " PvP records" : " boss fights");
    os::HttpRequest post = request(pvp ? DAEVA_PVP_URL : DAEVA_FIGHTS_URL, code);
    post.headers.emplace_back("Content-Type", "application/json");
    std::string error;
    const auto response = m_post(post, pvp ? daeva_pvp_json(character, batch) : daeva_fights_json(character, fights), &error);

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
        std::erase_if(m_fights, [&](const FightEntry& e) {
            return e.character == character && std::find(fights.begin(), fights.end(), e.fight) != fights.end();
        });
    };
    switch (response->status) {
        case 200:
            drop_batch();
            m_unlinked.erase(character);
            m_status.sent += count;
            m_status.error.clear();
            m_backoff = {};
            os::Logger::info("daeva stats: " + what + " uploaded");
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
            os::Logger::warn("daeva stats: the site refused " + what + " (" + std::to_string(response->status) + ")");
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
        // On closing, a request for the PvP and one for the fights, no more.
        int left = 2;
        while (pump(Clock::now())) {
            if (m_stopping && --left <= 0) break;
        }
        if (last) return;
        std::unique_lock lock(m_mutex);
        if (!m_stopping) m_wake.wait_for(lock, std::chrono::seconds(1));
    }
}

} // namespace aion2::app

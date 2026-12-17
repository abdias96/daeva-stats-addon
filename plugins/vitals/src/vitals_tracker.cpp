#include "vitals/vitals_tracker.hpp"

#include <algorithm>
#include <cmath>
#include <type_traits>
#include <variant>

namespace aion2::vitals {

namespace {

constexpr float kUnitsPerMetre = 100.0f;

[[nodiscard]] float metres_between(const proto::Point& a, const proto::Point& b) noexcept {
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz) / kUnitsPerMetre;
}

[[nodiscard]] Micros since(Micros then, Micros now) noexcept { return now > then ? now - then : 0; }

template <typename T>
void take(std::optional<uint64_t>& to, const std::optional<T>& from) {
    if (from) to = *from;
}

} // namespace

std::optional<float> Gauge::fraction() const noexcept {
    if (!current || !max || *max == 0) return std::nullopt;
    return std::min(1.0f, static_cast<float>(static_cast<double>(*current) / static_cast<double>(*max)));
}

VitalsTracker::Npc* VitalsTracker::npc(EntityId id, Micros ts) {
    const auto it = m_npcs.find(id);
    if (it != m_npcs.end()) {
        it->second.seen = ts;
        return &it->second;
    }
    if (m_npcs.size() >= kMaxNpcs) return nullptr;
    Npc& made = m_npcs[id];
    made.seen = ts;
    return &made;
}

void VitalsTracker::drop_target() {
    m_target = 0;
    m_has_press = false;
    m_target_died.reset();
    m_samples.clear();
}

void VitalsTracker::follow(const game::BookChange& change, EntityId named, Micros ts) {
    if (change.ignored) return;
    if (change.forgot_all) {
        // Another server's ids.
        m_npcs.clear();
        m_player_hp.clear();
        m_party.clear();
        m_local_at.reset();
        drop_target();
    }
    if (change.local_changed) m_local_at.reset();
    if (change.removed != 0) {
        m_player_hp.erase(change.removed);
        if (change.removed == m_target) drop_target();
    }
    if (change.replaced) {
        m_player_hp.erase(named);
        if (named == m_target) drop_target();
    }
    if (change.new_map) {
        // A map's own can come just ahead of its load.
        std::erase_if(m_npcs, [ts](const auto& entry) {
            return entry.second.seen + game::PlayerBook::kEarlyArrival < ts;
        });
        m_party.clear();
        if (m_local_at_ts + game::PlayerBook::kEarlyArrival < ts) m_local_at.reset();
        if (!m_npcs.contains(m_target) && !m_book.contains(m_target)) drop_target();
    }
}

void VitalsTracker::name_member(EntityId id, Member& member) const {
    const game::MapPlayer* player = m_book.find(id);
    if (player == nullptr || player->name.empty()) return;
    member.name = player->name;
    if (player->cls != game::AionClass::Unknown) member.cls = player->cls;
}

void VitalsTracker::check_party() {
    std::erase_if(m_party, [this](auto& entry) {
        name_member(entry.first, entry.second);
        return !entry.second.name.empty() && !m_book.in_party(entry.second.name);
    });
}

void VitalsTracker::place_local(const proto::Point& at, Micros ts) {
    m_local_at = at;
    m_local_at_ts = ts;
}

void VitalsTracker::aim(EntityId id, Micros ts, bool pressed) {
    if (id == 0 || id == m_book.local() || m_book.ours(id)) return;
    if (m_book.contains(id)) {
        if (!m_book.hostile(id)) return;
    } else {
        const auto it = m_npcs.find(id);
        if (it != m_npcs.end() && it->second.dead) return;
    }
    if (id != m_target) {
        const bool held = m_target != 0 && !m_target_died && m_has_press && since(m_pressed_ts, ts) < kPressHolds;
        if (!pressed && held) return;
        drop_target();
        m_target = id;
        const auto it = m_npcs.find(id);
        if (it != m_npcs.end() && it->second.hp.current) m_samples.push_back({ts, *it->second.hp.current});
    }
    m_target_ts = ts;
    if (pressed) {
        m_has_press = true;
        m_pressed_ts = ts;
    }
}

void VitalsTracker::still_on(EntityId id, EntityId target, Micros ts) {
    if (const auto it = m_npcs.find(id); it != m_npcs.end() && it->second.on == target) it->second.on_ts = ts;
}

void VitalsTracker::note_hp(EntityId id, uint64_t hp, Micros ts) {
    if (id != m_target) return;
    // Healed, or its fight began again: what it fell by before says nothing now.
    if (!m_samples.empty() && hp > m_samples.back().hp) m_samples.clear();
    m_samples.push_back({ts, hp});
    while (m_samples.size() > 2 && since(m_samples[1].ts, ts) >= kRateWindow) m_samples.pop_front();
}

void VitalsTracker::note_dead(EntityId id, Micros ts) {
    const auto it = m_npcs.find(id);
    if (it != m_npcs.end()) {
        it->second.dead = true;
        it->second.on = 0;
    }
    if (id == m_target && !m_target_died) m_target_died = ts;
}

void VitalsTracker::on_values(const proto::RemainingHp& v, uint32_t connection, Micros ts) {
    follow(m_book.on_values(v, connection), v.id, ts);
    if (!m_book.current(connection)) return;
    if (v.self) {
        take(m_hp.current, v.own_hp);
        take(m_hp.max, v.own_max_hp);
        take(m_mp.current, v.mp);
        take(m_mp.max, v.max_mp);
        take(m_stamina.current, v.stamina);
        take(m_stamina.max, v.max_stamina);
        take(m_flight.current, v.flight);
        take(m_flight.max, v.max_flight);
        if (v.has_hp) m_hp.current = v.hp;
        if (v.has_max_hp) m_hp.max = v.max_hp;
        return;
    }
    if (v.id != 0 && v.id == m_book.local()) {
        if (v.has_hp) m_hp.current = v.hp;
        if (v.has_max_hp) m_hp.max = v.max_hp;
        return;
    }
    Gauge* gauge = nullptr;
    if (m_book.contains(v.id)) {
        gauge = &m_player_hp[v.id];
        const auto member = m_party.find(v.id);
        if (member != m_party.end()) {
            if (v.has_hp) member->second.hp.current = v.hp;
            if (v.has_max_hp) member->second.hp.max = v.max_hp;
        }
    } else if (Npc* n = npc(v.id, ts)) {
        gauge = &n->hp;
        if (v.has_hp && v.hp > 0) n->dead = false;
    }
    if (gauge == nullptr) return;
    if (v.has_hp) gauge->current = v.hp;
    if (v.has_max_hp) gauge->max = v.max_hp;
    if (!v.has_hp) return;
    note_hp(v.id, v.hp, ts);
    if (v.hp == 0) {
        note_dead(v.id, ts);
    } else if (v.id == m_target) {
        m_target_died.reset();
    }
}

void VitalsTracker::on_event(const proto::ParsedEvent& event) {
    const uint32_t connection = event.connection;
    const Micros ts = event.ts;
    std::visit(
        [&](const auto& e) {
            using T = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<T, proto::Identity>) {
                const game::BookChange change = m_book.on_identity(e, connection, ts);
                follow(change, e.id, ts);
                if (const auto it = m_party.find(e.id); it != m_party.end()) name_member(it->first, it->second);
                if (change.ignored || !e.own) return;
                if (!e.name.empty() && e.name != m_local_name) {
                    // Another character's figures. The first named keeps what came
                    // ahead of the name.
                    if (!m_local_name.empty()) m_hp = m_mp = m_stamina = m_flight = Gauge{};
                    m_local_name = e.name;
                }
                if (e.has_position) place_local(e.position, ts);
            } else if constexpr (std::is_same_v<T, proto::RemainingHp>) {
                on_values(e, connection, ts);
            } else if constexpr (std::is_same_v<T, proto::MapLoad>) {
                follow(m_book.on_map_load(e, connection, ts), 0, ts);
            } else if constexpr (std::is_same_v<T, proto::PartyRoster>) {
                m_book.on_party(e);
                check_party();
                if (e.members.empty()) m_party.clear();
            } else if constexpr (std::is_same_v<T, proto::LeftView>) {
                const bool current = m_book.current(connection);
                follow(m_book.on_left_view(e, connection), e.id, ts);
                if (!current) return;
                m_npcs.erase(e.id);
                // One that died is still shown for a moment.
                if (e.id == m_target && !m_target_died) drop_target();
            } else if constexpr (std::is_same_v<T, proto::SkillCast>) {
                m_book.on_cast(e, connection);
                if (m_book.current(connection)) still_on(e.caster, e.target, ts);
                if (!m_book.current(connection) || !e.pressed || e.caster == 0 || e.caster != m_book.local()) return;
                aim(e.target, ts, true);
            } else if constexpr (std::is_same_v<T, proto::Damage>) {
                m_book.on_damage(e, connection);
                if (m_book.current(connection)) still_on(e.actor, e.target, ts);
                if (!m_book.current(connection) || e.actor == 0 || e.actor != m_book.local()) return;
                aim(e.target, ts, false);
            } else if constexpr (std::is_same_v<T, proto::Position>) {
                m_book.on_position(e, connection);
                if (!m_book.current(connection) || e.id == 0) return;
                if (e.id == m_book.local()) {
                    place_local(e.at, ts);
                } else if (const auto it = m_npcs.find(e.id); it != m_npcs.end()) {
                    it->second.at = e.at;
                }
            } else if constexpr (std::is_same_v<T, proto::BuffApplied>) {
                m_book.on_effect(e, connection, ts);
                if (e.listed || !m_book.current(connection)) return;
                if (e.caster != 0 && e.caster == m_book.local()) place_local(e.caster_position, ts);
            } else if constexpr (std::is_same_v<T, proto::BuffRemoved>) {
                m_book.on_effect_removed(e, connection);
            } else if constexpr (std::is_same_v<T, proto::WarMode>) {
                m_book.on_war_mode(e, connection);
            } else if constexpr (std::is_same_v<T, proto::Heartbeat>) {
                m_book.on_heartbeat(e.server_ms, ts);
            } else {
                if (!m_book.current(connection)) return;
                if constexpr (std::is_same_v<T, proto::Spawn>) {
                    Npc* n = npc(e.id, ts);
                    if (n == nullptr) return;
                    // Whom it is on can have come just ahead of it.
                    n->code = e.npc_code;
                    n->at = proto::Point{e.x, e.y, e.z};
                    n->dead = false;
                    if (e.has_hp) {
                        n->hp.current = e.cur_hp;
                        n->hp.max = e.max_hp;
                    }
                } else if constexpr (std::is_same_v<T, proto::Death>) {
                    note_dead(e.id, ts);
                } else if constexpr (std::is_same_v<T, proto::TargetSet>) {
                    if (Npc* n = npc(e.npc, ts)) {
                        n->on = e.target;
                        n->on_ts = ts;
                    }
                } else if constexpr (std::is_same_v<T, proto::TargetCleared>) {
                    if (const auto it = m_npcs.find(e.npc); it != m_npcs.end()) it->second.on = 0;
                } else if constexpr (std::is_same_v<T, proto::PartyVitals>) {
                    if (e.id == m_book.local()) return;
                    if (!m_party.contains(e.id) && m_party.size() >= kMaxParty) return;
                    Member& member = m_party[e.id];
                    name_member(e.id, member);
                    member.hp = {e.hp, e.max_hp};
                    member.mp = {e.mp, e.max_mp};
                }
            }
        },
        event.event);
}

void VitalsTracker::tick(Micros now) {
    if (m_target == 0) return;
    if ((m_target_died && since(*m_target_died, now) >= kDeadShown) || since(m_target_ts, now) >= kTargetMemory) {
        drop_target();
    }
}

std::optional<Micros> VitalsTracker::time_left(Micros now) const {
    if (m_samples.size() < 2) return std::nullopt;
    const Sample& first = m_samples.front();
    const Sample& last = m_samples.back();
    // Up to now, not to the last hit: one no longer being hit takes longer and longer.
    const Micros span = since(first.ts, now);
    if (span < kRateAfter || last.hp == 0 || first.hp <= last.hp) return std::nullopt;
    const double left = static_cast<double>(last.hp) * static_cast<double>(span) / static_cast<double>(first.hp - last.hp);
    if (left > static_cast<double>(kMaxTimeLeft)) return std::nullopt;
    return static_cast<Micros>(left);
}

VitalsSnapshot VitalsTracker::snapshot(Micros now) const {
    VitalsSnapshot s;
    s.hp = m_hp;
    s.mp = m_mp;
    s.stamina = m_stamina;
    s.flight = m_flight;

    const EntityId local = m_book.local();
    std::unordered_map<EntityId, size_t> on;
    for (const auto& [id, n] : m_npcs) {
        if (n.on != 0 && !n.dead && since(n.on_ts, now) < kOnHolds) ++on[n.on];
    }
    const auto count_on = [&on](EntityId id) {
        const auto it = on.find(id);
        return it == on.end() ? size_t{0} : it->second;
    };
    if (local != 0) s.targeted_by = count_on(local);

    for (const auto& [id, member] : m_party) {
        PartyRow row;
        row.id = id;
        Member named = member;
        name_member(id, named);
        row.name = std::move(named.name);
        row.cls = named.cls;
        row.hp = member.hp;
        row.mp = member.mp;
        row.targeted_by = count_on(id);
        s.party.push_back(std::move(row));
    }
    std::sort(s.party.begin(), s.party.end(), [](const PartyRow& a, const PartyRow& b) {
        if (a.name.empty() != b.name.empty()) return b.name.empty();
        return a.name != b.name ? a.name < b.name : a.id < b.id;
    });

    if (m_target == 0) return s;
    TargetRow t;
    t.id = m_target;
    t.dead = m_target_died.has_value();
    std::optional<proto::Point> at;
    if (const game::MapPlayer* player = m_book.find(m_target)) {
        t.name = player->name;
        if (player->has_position) at = player->at;
        if (const auto it = m_player_hp.find(m_target); it != m_player_hp.end()) t.hp = it->second;
    } else if (const auto it = m_npcs.find(m_target); it != m_npcs.end()) {
        t.npc_code = it->second.code;
        t.hp = it->second.hp;
        at = it->second.at;
        t.on = it->second.on;
        t.on_you = t.on != 0 && t.on == local;
        if (const game::MapPlayer* whom = m_book.find(t.on)) t.on_name = whom->name;
    }
    if (t.dead) t.hp.current = 0;
    if (at && m_local_at && since(m_local_at_ts, now) <= kPositionStaleAfter) t.distance_m = metres_between(*at, *m_local_at);
    if (!t.dead) t.time_left = time_left(now);
    s.target = std::move(t);
    return s;
}

} // namespace aion2::vitals

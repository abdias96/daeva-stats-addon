#include "pvp/pvp_tracker.hpp"

#include <type_traits>
#include <utility>
#include <variant>

namespace aion2::pvp {

namespace {

/// Whether `now` is no more than `window` after `then`. A `now` before `then` (an
/// event a connection sent a moment earlier) is within.
[[nodiscard]] bool within(Micros then, Micros now, Micros window) noexcept { return now <= then + window; }

} // namespace

void PvpTracker::on_event(const proto::ParsedEvent& event) {
    const Micros ts = event.ts;
    const uint32_t connection = event.connection;
    if (m_session_start == 0) m_session_start = ts;
    std::visit(
        [&](const auto& e) {
            using T = std::decay_t<decltype(e)>;
            if constexpr (std::is_same_v<T, proto::Identity>) {
                const game::BookChange change = m_book.on_identity(e, connection, ts);
                follow_book(change);
                // The total as they enter a map: no change of its own. Found by a tag,
                // not read whole as 73 e2 is: where it says other than the total held,
                // a misread and a change the game sent no 73 e2 for look the same, and
                // the next change is priced from neither.
                if (!change.ignored && e.own && e.ranking_points != 0) {
                    if (m_has_rp && e.ranking_points != m_rp) m_rp_doubted = true;
                    m_rp = e.ranking_points;
                    m_has_rp = true;
                }
            } else if constexpr (std::is_same_v<T, proto::RemainingHp>) {
                follow_book(m_book.on_values(e, connection));
            } else if constexpr (std::is_same_v<T, proto::SkillCast>) {
                m_book.on_cast(e, connection);
            } else if constexpr (std::is_same_v<T, proto::Damage>) {
                m_book.on_damage(e, connection);
                on_hit(e.actor, e.target, e.skill, e.amount, connection, ts);
            } else if constexpr (std::is_same_v<T, proto::Tick>) {
                // A heal tick can name an enemy as its actor (a Templar's passive).
                if (!e.heal) on_hit(e.actor, e.target, e.skill, e.amount, connection, ts);
            } else if constexpr (std::is_same_v<T, proto::Spawn>) {
                on_spawn(e, connection);
            } else if constexpr (std::is_same_v<T, proto::MapLoad>) {
                follow_book(m_book.on_map_load(e, connection, ts));
            } else if constexpr (std::is_same_v<T, proto::LeftView>) {
                follow_book(m_book.on_left_view(e, connection));
            } else if constexpr (std::is_same_v<T, proto::PartyRoster>) {
                m_book.on_party(e);
            } else if constexpr (std::is_same_v<T, proto::BuffApplied>) {
                // Whether the other player is transformed as a record is made.
                m_book.on_effect(e, connection, ts);
            } else if constexpr (std::is_same_v<T, proto::BuffRemoved>) {
                m_book.on_effect_removed(e, connection);
            } else if constexpr (std::is_same_v<T, proto::WarMode>) {
                // Whether the other faction is an enemy on an open map.
                m_book.on_war_mode(e, connection);
            } else if constexpr (std::is_same_v<T, proto::Heartbeat>) {
                m_book.on_heartbeat(e.server_ms, ts);
            } else if constexpr (std::is_same_v<T, proto::KillNotice>) {
                on_kill(e, connection, ts);
            } else if constexpr (std::is_same_v<T, proto::RankingPoints>) {
                on_ranking_points(e.total, ts);
            } else if constexpr (std::is_same_v<T, proto::AbyssPoints>) {
                on_abyss_points(e.total, e.cap, ts);
            }
        },
        event.event);
}

void PvpTracker::follow_book(const game::BookChange& change) {
    // Ids are the map's, and so is an exchange: on the next map, the two start over,
    // and the map has seen no fight yet.
    if (change.forgot_all || change.new_map) {
        m_owner.clear();
        m_exchanges.clear();
        m_fought_on_map = false;
    }
}

void PvpTracker::on_spawn(const proto::Spawn& spawn, uint32_t connection) {
    if (spawn.id == 0 || !m_book.current(connection)) return;
    // Whatever held the id before, this is what holds it now.
    if (spawn.owner == 0) {
        m_owner.erase(spawn.id);
    } else if (m_owner.size() < kMaxKept || m_owner.contains(spawn.id)) {
        m_owner[spawn.id] = spawn.owner;
    }
}

EntityId PvpTracker::owner_of(EntityId id) const {
    const auto found = m_owner.find(id);
    return found != m_owner.end() ? found->second : id;
}

Opponent PvpTracker::opponent_of(const game::MapPlayer& player, Micros now) {
    Opponent o;
    o.id = player.id;
    o.name = player.name;
    o.server = player.server;
    o.cls = player.cls;
    o.combat_power = player.combat_power;
    o.abyss_rank = player.abyss_rank;
    o.level = player.level;
    o.item_level = player.item_level;
    o.transformed = player.transformed_at(now);
    if (o.transformed) o.transform_tier = player.transform_tier;
    return o;
}

PvpTracker::Exchange* PvpTracker::exchange_with(EntityId id) {
    const game::MapPlayer* player = m_book.find(id);
    if (player == nullptr) return nullptr;
    std::string key = game::PlayerBook::character_key(player->name, player->server);
    const auto found = m_exchanges.find(key);
    if (found != m_exchanges.end()) return &found->second;
    if (m_exchanges.size() >= kMaxKept) return nullptr;
    return &m_exchanges[std::move(key)];
}

void PvpTracker::on_hit(EntityId actor, EntityId target, uint32_t skill, uint64_t amount, uint32_t connection,
                        Micros ts) {
    // A record to itself is a heal or a spawn's, never a hit.
    if (actor == 0 || target == 0 || actor == target || !m_book.current(connection)) return;
    const EntityId local = m_book.local();
    if (local == 0) return;
    const EntityId by = owner_of(actor);
    if (by == local && target != local) {
        // On an enemy alone: 04 38 carries heals on allies too.
        if (!m_book.hostile(target)) return;
        Exchange* x = exchange_with(target);
        if (x == nullptr) return;
        x->dealt += amount;
        x->hit_them = true;
        x->hit_them_at = ts;
        x->hit_them_skill = skill;
        m_dealt += amount;
        m_fought_on_map = true;
    } else if (target == local && by != local) {
        if (!m_book.hostile(by)) return;
        Exchange* x = exchange_with(by);
        if (x == nullptr) return;
        x->taken += amount;
        x->hit_us = true;
        x->hit_us_at = ts;
        x->hit_us_skill = skill;
        if (x->id != by) {
            x->id = by;
            x->who = opponent_of(*m_book.find(by), ts);
        }
        m_taken += amount;
        m_fought_on_map = true;
    }
}

void PvpTracker::on_kill(const proto::KillNotice& notice, uint32_t connection, Micros ts) {
    if (!m_book.current(connection)) return;
    const EntityId local = m_book.local();
    if (local == 0 || notice.victim == 0) return;
    // A summon's kill is its owner's.
    const EntityId killer = notice.killer != 0 ? owner_of(notice.killer) : 0;

    if (notice.victim == local) {
        PvpRecord death;
        death.kind = PvpKind::Death;
        death.ts = ts;
        death.map_id = m_book.map_id();
        death.skill = notice.skill;
        bool known = false;
        const Exchange* with = nullptr;
        if (killer != 0) {
            if (const game::MapPlayer* player = m_book.find(killer)) {
                death.opponent = opponent_of(*player, ts);
                known = true;
                const auto found =
                    m_exchanges.find(game::PlayerBook::character_key(player->name, player->server));
                if (found != m_exchanges.end()) with = &found->second;
            } else if (!notice.killer_name.empty()) {
                // A player out of view: their name is all the notice gives.
                death.opponent.name = notice.killer_name;
                known = true;
            }
        } else {
            // Inside an instance no killer is named: the hostile player whose last
            // hit carried the notice's skill, else the last of them to hit.
            bool matches = false;
            for (const auto& entry : m_exchanges) {
                const Exchange& x = entry.second;
                if (!x.hit_us || !within(x.hit_us_at, ts, kKillWindow)) continue;
                const bool same_skill = x.hit_us_skill == notice.skill;
                if (with == nullptr || (same_skill && !matches) ||
                    (same_skill == matches && x.hit_us_at > with->hit_us_at)) {
                    with = &x;
                    matches = same_skill;
                }
            }
            if (with != nullptr) {
                death.opponent = with->who;
                // As they were at their first hit: whether they are transformed now
                // is the book's.
                const game::MapPlayer* now = m_book.find(with->who.id);
                const bool same = now != nullptr && now->name == with->who.name && now->server == with->who.server;
                death.opponent.transformed = same && now->transformed_at(ts);
                death.opponent.transform_tier = death.opponent.transformed ? now->transform_tier : 0;
                known = true;
            }
        }
        if (known) {
            death.opponent.legion = notice.killer_legion;
            if (with != nullptr) death.damage = with->taken;
            add(std::move(death));
        }
        // Whoever killed them, what they took starts over.
        for (auto& entry : m_exchanges) {
            entry.second.taken = 0;
            entry.second.hit_us = false;
        }
        return;
    }

    // Anyone else's death counts only for a player.
    const game::MapPlayer* victim = m_book.find(notice.victim);
    if (victim == nullptr) return;
    const auto found = m_exchanges.find(game::PlayerBook::character_key(victim->name, victim->server));
    const Exchange* x = found != m_exchanges.end() ? &found->second : nullptr;
    PvpRecord record;
    record.ts = ts;
    record.map_id = m_book.map_id();
    record.opponent = opponent_of(*victim, ts);
    record.skill = notice.skill;
    bool made = true;
    if (killer == local) {
        record.kind = PvpKind::Kill;
    } else if (notice.killer == 0 && x != nullptr && x->hit_them && within(x->hit_them_at, ts, kKillWindow) &&
               x->hit_them_skill == notice.skill) {
        // An instance's: the local player's last hit carried the killing skill.
        record.kind = PvpKind::Kill;
    } else if (x != nullptr && x->hit_them && within(x->hit_them_at, ts, kAssistWindow)) {
        record.kind = PvpKind::Assist;
    } else {
        made = false;
    }
    if (made) {
        if (x != nullptr) record.damage = x->dealt;
        add(std::move(record));
    }
    // They start over.
    if (found != m_exchanges.end()) m_exchanges.erase(found);
}

void PvpTracker::add(PvpRecord record) {
    switch (record.kind) {
        case PvpKind::Kill: ++m_kills; break;
        case PvpKind::Death: ++m_deaths; break;
        case PvpKind::Assist: ++m_assists; break;
    }
    ++m_records_made;
    m_fought_on_map = true;
    m_feed.push_front(std::move(record));
    if (m_feed.size() > kMaxRecords) m_feed.pop_back();
}

namespace {

/// The oldest record of the kPointsWindow before `ts` that no change of the kind
/// `has` and `unknown` say came with yet; nullptr for none. `feed` is newest first.
template <typename Flag>
PvpRecord* unpaired(std::deque<PvpRecord>& feed, Micros ts, Flag has, Flag unknown) {
    PvpRecord* oldest = nullptr;
    for (PvpRecord& r : feed) {
        if (!within(r.ts, ts, PvpTracker::kPointsWindow)) break;
        if (!(r.*has) && !(r.*unknown)) oldest = &r;
    }
    return oldest;
}

/// Gives the record `r` (none: nullptr) the change from `held` to `total`, or marks
/// it changed by as much as is not known: where `held` is no total to go from
/// (`known` false), or past PvpTracker::kMaxPointsChange. Returns what it adds to the
/// session's points.
int64_t pay(PvpRecord* r, bool known, uint64_t held, uint64_t total, bool PvpRecord::*has, int64_t PvpRecord::*points,
            bool PvpRecord::*unknown) {
    if (r == nullptr || (known && total == held)) return 0;
    const int64_t change = static_cast<int64_t>(total) - static_cast<int64_t>(held);
    if (!known || change > PvpTracker::kMaxPointsChange || change < -PvpTracker::kMaxPointsChange) {
        r->*unknown = true;
        return 0;
    }
    r->*has = true;
    r->*points = change;
    return change;
}

} // namespace

void PvpTracker::on_ranking_points(uint64_t total, Micros ts) {
    PvpRecord* r = unpaired(m_feed, ts, &PvpRecord::has_ranking_points, &PvpRecord::ranking_points_unknown);
    // Started mid-map, the record changed a total never seen; after the own record
    // said another, one in doubt. By as much as is not known, either way.
    m_rp_gained += pay(r, m_has_rp && !m_rp_doubted, m_rp, total, &PvpRecord::has_ranking_points,
                       &PvpRecord::ranking_points, &PvpRecord::ranking_points_unknown);
    m_rp = total;
    m_has_rp = true;
    m_rp_doubted = false;
}

void PvpTracker::on_abyss_points(uint64_t total, uint64_t cap, Micros ts) {
    PvpRecord* r = unpaired(m_feed, ts, &PvpRecord::has_abyss_points, &PvpRecord::abyss_points_unknown);
    m_ap_gained += pay(r, m_has_ap, m_ap, total, &PvpRecord::has_abyss_points, &PvpRecord::abyss_points,
                       &PvpRecord::abyss_points_unknown);
    m_ap = total;
    m_ap_cap = cap;
    m_has_ap = true;
}

void PvpTracker::reset(Micros now) {
    m_feed.clear();
    m_kills = 0;
    m_deaths = 0;
    m_assists = 0;
    m_dealt = 0;
    m_taken = 0;
    m_rp_gained = 0;
    m_ap_gained = 0;
    m_session_start = now;
}

void PvpTracker::clear() { *this = PvpTracker{}; }

PvpSnapshot PvpTracker::snapshot() const {
    PvpSnapshot s;
    s.kills = m_kills;
    s.deaths = m_deaths;
    s.assists = m_assists;
    s.damage_dealt = m_dealt;
    s.damage_taken = m_taken;
    s.ranking_points_gained = m_rp_gained;
    s.abyss_points_gained = m_ap_gained;
    s.has_ranking_points = m_has_rp;
    s.ranking_points = m_rp;
    s.has_abyss_points = m_has_ap;
    s.abyss_points = m_ap;
    s.abyss_points_cap = m_ap_cap;
    s.feed.assign(m_feed.begin(), m_feed.end());
    s.session_start = m_session_start;
    s.map_id = m_book.map_id();
    s.fought_on_map = m_fought_on_map;
    return s;
}

} // namespace aion2::pvp

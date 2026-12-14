#pragma once

#include "common/micros.hpp"
#include "game/classes.hpp"
#include "game/player_book.hpp"
#include "protocol/events.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

namespace aion2::pvp {

using EntityId = proto::EntityId;

/// What a record of the feed is: the local player's kill, their death, or their
/// part in a kill someone else made.
enum class PvpKind : uint8_t {
    Kill,
    Death,
    Assist,
};

/// The other player of a record: whom the local player killed or helped kill, or
/// who killed them. What their record said when it was made.
struct Opponent {
    /// Their id on the map it happened on; 0 when the kill notice alone named them.
    EntityId id{0};
    std::string name;
    /// 0 when they were known by the kill notice alone (not in view).
    uint16_t server{0};
    game::AionClass cls{game::AionClass::Unknown};
    /// 0 for none known.
    uint32_t combat_power{0};
    uint8_t abyss_rank{0};
    uint8_t level{0};
    uint32_t item_level{0};
    /// A killer's legion, as their kill notice named it: empty for a kill or an
    /// assist, which name none, and for a killer in no legion.
    std::string legion;
    /// Transformed as it happened (game::MapPlayer::transformed_at): a "Transform:
    /// Guardian Lord" on them, which high Abyss ranks put on. Its tier
    /// (game::transform_tier), 0 where no effect has named it. Never for one known
    /// by the kill notice alone.
    bool transformed{false};
    uint8_t transform_tier{0};

    bool operator==(const Opponent&) const = default;
};

/// One kill, death or assist.
struct PvpRecord {
    PvpKind kind{PvpKind::Kill};
    /// Capture time of the kill notice.
    Micros ts{0};
    uint32_t map_id{0};
    Opponent opponent;
    /// The killing blow's skill, as cast: the local player's on a kill, the
    /// opponent's on a death, whoever's on an assist.
    uint32_t skill{0};
    /// The damage the local player and their summons dealt the opponent (a kill, an
    /// assist), or took from them and theirs (a death), since either last died on
    /// this map.
    uint64_t damage{0};
    /// What it earned or cost, as the change to the local player's totals that came
    /// with it (73 e2, ab ff): none until one does, and none when the game paid
    /// nothing (the arena, in the captures).
    bool has_ranking_points{false};
    int64_t ranking_points{0};
    bool has_abyss_points{false};
    int64_t abyss_points{0};
    /// A change came with it, by how much is not known: it came before any total (the
    /// plugin started mid-map: the game sends the totals only as the local player
    /// enters a map and after a change), after the local player's own record said
    /// other ranking points than those held, or past PvpTracker::kMaxPointsChange.
    bool ranking_points_unknown{false};
    bool abyss_points_unknown{false};

    bool operator==(const PvpRecord&) const = default;
};

/// What the PvP overlay and page draw: the session's tally and its feed.
struct PvpSnapshot {
    uint32_t kills{0};
    uint32_t deaths{0};
    uint32_t assists{0};
    /// The damage dealt to and taken from hostile players this session, the local
    /// player's summons' included.
    uint64_t damage_dealt{0};
    uint64_t damage_taken{0};
    /// What the session's records earned and cost, the sum of their points: the
    /// feed's own, so the header and the rows agree.
    int64_t ranking_points_gained{0};
    int64_t abyss_points_gained{0};
    /// The local player's totals now, and the season's cap on Abyss Points.
    bool has_ranking_points{false};
    uint64_t ranking_points{0};
    bool has_abyss_points{false};
    uint64_t abyss_points{0};
    uint64_t abyss_points_cap{0};
    /// The records, newest first: at most PvpTracker::kMaxRecords.
    std::vector<PvpRecord> feed;
    /// When the session began: the first event, or the last reset. 0 before either.
    Micros session_start{0};
    uint32_t map_id{0};
    /// Whether the local player fought another player since the map last changed: a
    /// hit either way that an exchange counted, or a record. Another map, or a newer
    /// connection, starts it over, and so does the start; a reload of the same map
    /// and a reset do not.
    bool fought_on_map{false};

    [[nodiscard]] bool empty() const noexcept { return kills == 0 && deaths == 0 && assists == 0; }

    bool operator==(const PvpSnapshot&) const = default;
};

/**
 * @brief The local player's kills, deaths and assists against other players, and
 * what each earned or cost.
 *
 * Who is a player, who is the local player, who of them is an enemy and who is
 * transformed are a game::PlayerBook's, which the plugin keeps its own of. What it
 * adds:
 *
 * - **The exchange** with each hostile character (name and server): the damage the
 *   local player and their summons dealt them, and took from them and theirs, from
 *   04 38 and damage ticks (05 38), never heal ticks. Summons are their owners'
 *   (41 36). Only while the book holds the other for an enemy: a hit on an ally is
 *   no exchange, and 04 38 carries heals too. It starts over as either dies, and
 *   with another map.
 * - **Each kill notice (04 8d) is read so:**
 *   - **a death:** the victim is the local player, and the killer a player (or a
 *     player's summon): the notice's, or, where it names none (inside an
 *     instance), the hostile player whose last hit on them in the kKillWindow
 *     before carried the notice's skill, else the last of them to hit them then.
 *     A monster's kill is no PvP death;
 *   - **a kill:** the killer is the local player or their summon, and the victim
 *     a player in the book. Where the notice names no killer, the local player's
 *     last hit on the victim in the kKillWindow before carried its skill;
 *   - **an assist:** a hostile player died to anyone else, and the local player
 *     or their summon hit them in the kAssistWindow before;
 *   - anything else (a monster, a bystander) is none.
 * - **Points:** 73 e2 and ab ff say the local player's ranking points and Abyss
 *   Points after each change, their own record (33 36) the ranking points as they
 *   enter a map. A change goes to the oldest record of the kPointsWindow before it
 *   that has none of that kind yet: the notice comes first, the points in the same
 *   instant in every capture. A change with no record (a monster, points spent)
 *   only moves the total. A first total, with no total before it, marks the record
 *   it came with as changed by as much as is not known, and so do a total the own
 *   record said otherwise of (it is found by a tag, not read whole as 73 e2 is: a
 *   misread and a change never sent would look the same) and a change past
 *   kMaxPointsChange.
 * - **The session** is since the plugin started or was last reset: reset() zeroes
 *   the tally and the feed, and keeps the book, the exchanges and the totals.
 *   Nothing is saved: switched off, the plugin forgets everything.
 * - **A fight on the map** (PvpSnapshot::fought_on_map): a counted hit either way,
 *   or a record, since the book last moved to another map or connection.
 */
class PvpTracker {
public:
    /// How long before a kill notice the hit it is matched to may land, where the
    /// notice names no killer.
    static constexpr Micros kKillWindow = 5 * kMicrosPerSecond;
    /// How long after the local player's last hit on a player their death is an
    /// assist: the pvp-map20 capture's paid one 7.2 s after it.
    static constexpr Micros kAssistWindow = 30 * kMicrosPerSecond;
    /// How long after a record a change of points may come and be its: in the same
    /// instant in every capture.
    static constexpr Micros kPointsWindow = 1 * kMicrosPerSecond;
    /// The most one record is believed to change a total by, either way. The
    /// captures' largest was 5,289 (an assist); a kill pays more for a higher-ranked
    /// victim, by how much is not known, but nowhere near this. Past it, the two
    /// totals compared are taken not to have both been the local player's live
    /// one, and the record shows its change as not known: a first kill after a map
    /// change showed more than +10,000,000 ranking points (2026-12-13).
    static constexpr int64_t kMaxPointsChange = 1'000'000;
    /// Most records the feed keeps.
    static constexpr size_t kMaxRecords = 100;
    /// Most exchanges and summons kept; a misread flood stops here.
    static constexpr size_t kMaxKept = 2048;

    void on_event(const proto::ParsedEvent& event);
    /// Starts the session over at `now`: the tally and the feed.
    void reset(Micros now);
    /// Forgets everything: the plugin was switched off.
    void clear();

    [[nodiscard]] PvpSnapshot snapshot() const;
    [[nodiscard]] const game::PlayerBook& book() const noexcept { return m_book; }
    /// How many records were ever made, reset or not: what aion2meter-replay --pvp
    /// tells a new one by.
    [[nodiscard]] uint64_t records_made() const noexcept { return m_records_made; }
    [[nodiscard]] const std::deque<PvpRecord>& feed() const noexcept { return m_feed; }

private:
    /// The local player's exchange with one character.
    struct Exchange {
        uint64_t dealt{0};
        uint64_t taken{0};
        /// When the local player or their summon last hit them, and with what.
        Micros hit_them_at{0};
        uint32_t hit_them_skill{0};
        bool hit_them{false};
        /// When they or their summon last hit the local player, and with what.
        Micros hit_us_at{0};
        uint32_t hit_us_skill{0};
        bool hit_us{false};
        /// The player's id when they last hit the local player, and who they were
        /// then: whom a death names where its notice names no one.
        EntityId id{0};
        Opponent who;
    };

    void follow_book(const game::BookChange& change);
    void on_spawn(const proto::Spawn& spawn, uint32_t connection);
    void on_hit(EntityId actor, EntityId target, uint32_t skill, uint64_t amount, uint32_t connection, Micros ts);
    void on_kill(const proto::KillNotice& notice, uint32_t connection, Micros ts);
    void on_ranking_points(uint64_t total, Micros ts);
    void on_abyss_points(uint64_t total, uint64_t cap, Micros ts);
    /// Whose `id` is: a summon's owner, else itself.
    [[nodiscard]] EntityId owner_of(EntityId id) const;
    /// The exchange with the player `id`; nullptr for no player in the book.
    [[nodiscard]] Exchange* exchange_with(EntityId id);
    [[nodiscard]] static Opponent opponent_of(const game::MapPlayer& player, Micros now);
    void add(PvpRecord record);

    game::PlayerBook m_book;
    /// Summons' owners, by the summon's id (41 36): the map's, like every id.
    std::unordered_map<EntityId, EntityId> m_owner;
    /// By character (game::PlayerBook::character_key).
    std::unordered_map<std::string, Exchange> m_exchanges;
    std::deque<PvpRecord> m_feed;
    uint64_t m_records_made{0};
    uint32_t m_kills{0};
    uint32_t m_deaths{0};
    uint32_t m_assists{0};
    uint64_t m_dealt{0};
    uint64_t m_taken{0};
    int64_t m_rp_gained{0};
    int64_t m_ap_gained{0};
    bool m_has_rp{false};
    uint64_t m_rp{0};
    /// The local player's own record said other ranking points than those held, and
    /// m_rp is its figure: the next change is priced from neither, until a 73 e2
    /// gives the total again.
    bool m_rp_doubted{false};
    bool m_has_ap{false};
    uint64_t m_ap{0};
    uint64_t m_ap_cap{0};
    Micros m_session_start{0};
    /// PvpSnapshot::fought_on_map.
    bool m_fought_on_map{false};
};

} // namespace aion2::pvp

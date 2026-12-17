#pragma once

#include "common/micros.hpp"
#include "game/player_book.hpp"
#include "protocol/events.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace aion2::vitals {

using EntityId = proto::EntityId;

/// A current figure and its maximum, each known or not: the game sends either only
/// as it changes.
struct Gauge {
    std::optional<uint64_t> current;
    std::optional<uint64_t> max;

    [[nodiscard]] bool known() const noexcept { return current.has_value(); }
    /// How full it is, 0 to 1; nothing without a maximum.
    [[nodiscard]] std::optional<float> fraction() const noexcept;
};

struct PartyRow {
    EntityId id{0};
    /// Empty when their record has not been read.
    std::string name;
    game::AionClass cls{game::AionClass::Unknown};
    Gauge hp;
    Gauge mp;
    /// How many NPCs are on them.
    size_t targeted_by{0};
};

struct TargetRow {
    EntityId id{0};
    /// An NPC's id in the game's data; 0 for a player.
    uint32_t npc_code{0};
    /// A player's name; an NPC's is game::npc_label's to give.
    std::string name;
    Gauge hp;
    bool dead{false};
    /// Negative when either position is not known or is out of date.
    float distance_m{-1.0f};
    /// Whom it is on: 0 for no one, or not known.
    EntityId on{0};
    bool on_you{false};
    /// Their name, when it is a player whose record was read.
    std::string on_name;
    /// Until its HP is gone at the rate it has been falling. Nothing until it has
    /// fallen for kRateAfter.
    std::optional<Micros> time_left;
};

struct VitalsSnapshot {
    Gauge hp;
    Gauge mp;
    Gauge stamina;
    Gauge flight;
    std::optional<TargetRow> target;
    /// By name, those whose HP the server has sent. Never the local player.
    std::vector<PartyRow> party;
    /// How many NPCs are on the local player.
    size_t targeted_by{0};

    [[nodiscard]] bool empty() const noexcept {
        return !hp.known() && !mp.known() && !stamina.known() && !flight.known() && !target && party.empty();
    }
};

/**
 * @brief The local player's own figures, their target's and their party's.
 *
 * - **Own figures** are 00 8D's, kinds 1 and 3, and kind 2 for the HP each hit and
 *   heal leaves. A map load sends the maximums, and
 *   not every time, so each is kept until the next or until another character.
 * - **The target** is not sent: it is the last enemy the local player pressed a skill
 *   on (02 38, mode 2), or hit while they had pressed on none for kPressHolds. So a
 *   hit on many at once does not move it, and one selected but not attacked is not
 *   seen. It goes with its death, with its leaving view, or kTargetMemory after the
 *   last press or hit.
 * - **Whom an NPC is on** is 38 36 and 3b 36.
 * - **The party's HP** is 1b 92, and 00 8D for a member in view.
 */
class VitalsTracker {
public:
    static constexpr Micros kPressHolds = 6 * kMicrosPerSecond;
    /// An NPC left behind gives up without the server saying so: one that has not
    /// pressed on whom it is on for this long is no longer counted on them.
    static constexpr Micros kOnHolds = 10 * kMicrosPerSecond;
    static constexpr Micros kTargetMemory = 30 * kMicrosPerSecond;
    /// How long a dead target stays, so its end is seen.
    static constexpr Micros kDeadShown = 3 * kMicrosPerSecond;
    static constexpr Micros kPositionStaleAfter = 5 * kMicrosPerSecond;
    /// The stretch of falling HP time_left is worked out over.
    static constexpr Micros kRateWindow = 15 * kMicrosPerSecond;
    static constexpr Micros kRateAfter = 3 * kMicrosPerSecond;
    /// A longer time left says nothing: no figure.
    static constexpr Micros kMaxTimeLeft = 3600 * kMicrosPerSecond;
    static constexpr size_t kMaxNpcs = 4096;
    static constexpr size_t kMaxParty = 24;

    void on_event(const proto::ParsedEvent& event);
    void tick(Micros now);
    void clear() { *this = VitalsTracker{}; }

    [[nodiscard]] VitalsSnapshot snapshot(Micros now) const;

private:
    struct Npc {
        uint32_t code{0};
        Gauge hp;
        bool dead{false};
        std::optional<proto::Point> at;
        EntityId on{0};
        /// When it last took or pressed on whom it is on.
        Micros on_ts{0};
        Micros seen{0};
    };
    struct Sample {
        Micros ts{0};
        uint64_t hp{0};
    };
    struct Member {
        Gauge hp;
        Gauge mp;
        /// Kept once known: one out of view is no longer in the book.
        std::string name;
        game::AionClass cls{game::AionClass::Unknown};
    };

    /// Takes the names the book has, then drops those the roster no longer lists.
    void check_party();
    void name_member(EntityId id, Member& member) const;
    void on_values(const proto::RemainingHp& values, uint32_t connection, Micros ts);
    void follow(const game::BookChange& change, EntityId named, Micros ts);
    void aim(EntityId id, Micros ts, bool pressed);
    void drop_target();
    void still_on(EntityId id, EntityId target, Micros ts);
    void note_hp(EntityId id, uint64_t hp, Micros ts);
    void note_dead(EntityId id, Micros ts);
    void place_local(const proto::Point& at, Micros ts);
    /// The NPC `id`, made when not known; nullptr when there is no room.
    [[nodiscard]] Npc* npc(EntityId id, Micros ts);
    [[nodiscard]] std::optional<Micros> time_left(Micros now) const;

    game::PlayerBook m_book;
    std::unordered_map<EntityId, Npc> m_npcs;
    std::unordered_map<EntityId, Gauge> m_player_hp;
    std::unordered_map<EntityId, Member> m_party;
    std::string m_local_name;
    Gauge m_hp;
    Gauge m_mp;
    Gauge m_stamina;
    Gauge m_flight;
    std::optional<proto::Point> m_local_at;
    Micros m_local_at_ts{0};

    EntityId m_target{0};
    Micros m_target_ts{0};
    Micros m_pressed_ts{0};
    bool m_has_press{false};
    std::optional<Micros> m_target_died;
    std::deque<Sample> m_samples;
};

} // namespace aion2::vitals

#pragma once

#include "common/micros.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace aion2::proto {

/// An entity in combat: a player, an NPC, a summon. Always normalized
/// (normalize_entity_id) before it leaves the parser.
using EntityId = uint32_t;

/// The server clock, about twenty times a second.
struct Heartbeat {
    uint64_t server_ms{0};
};

/// 03 36: the server's answer to the client's ping, every 10 s on each connection.
struct Pong {
    /// The client's own clock as it sent the ping, echoed back: milliseconds of
    /// Unreal's FPlatformTime::Seconds(), the performance counter since boot plus
    /// 16,777,216 s (AGENTS.md, Protocol). It steps by exactly 10,000 a pong.
    uint64_t client_ms{0};
    /// The server's Unix milliseconds as it answered, as the heartbeat's.
    uint64_t server_ms{0};
};

/// A point in a map's own space, in the game's units: Unreal's centimetres, so two
/// points 100 apart are a metre apart.
struct Point {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};

    bool operator==(const Point&) const = default;
};

/// Where someone is: a movement packet (1a 37, 1b 37, 1c 37, 1e 37, 28 37, 29 37, 2e 37, 2f 37) or
/// a skill that moved them (3c 37). Players', NPCs' and summons' alike. The local
/// player's own steps are never sent back to them: only 3c 37 names them here.
struct Position {
    EntityId id{0};
    Point at;
};

/// A player's name and class: the local character (`own`), another player, or one
/// found inside some other packet by scan_identities.
struct Identity {
    EntityId id{0};
    std::string name;
    uint16_t server{0};
    /// The wire's class code; game::class_from_code names it.
    uint32_t class_code{0};
    /// Which of the game's two factions they are: 1 or 2, the third byte of that
    /// code, in the local player's own record too. 0 where it reads as neither, and
    /// for a scanned record. Every fight between players in the fourth capture was
    /// between a 1 and a 2 (AGENTS.md, Identity).
    uint8_t faction{0};
    /// The side they fight on in the Abyss: 1 or 2, 0 where the record carries none
    /// (every map but the Abyss's in the captures) and for a scanned record.
    /// Another player's is the byte after the class, there when `flags` has 0x10;
    /// the local player's own sits 133 bytes after it, as `05 <side> 03 01 7f`,
    /// when theirs has 0x08. It is the faction where the two factions meet, and
    /// not where the Abyss pairs a faction against itself: there it is all that
    /// tells the two sides apart (AGENTS.md, Identity).
    uint8_t side{0};
    /// The u32 after the id, as sent (read little-endian: byte 0 is its low byte).
    /// One bit is known, War Mode (kWarModeBit, war_mode()); what the rest say is not
    /// (AGENTS.md, Identity).
    uint32_t mask{0};
    /// Bit 0x02 of the mask's byte 3: War Mode on, the game's switch for fighting the
    /// other faction outside the Abyss. In every town record of four captures (177
    /// other players') it was set exactly where the player's record listed "Spacetime
    /// Guardian Level 1" or "Level 2" (game::is_war_mode_effect), and the local
    /// player's own (byte 3 0x2b with it on, 0x28 with it off) followed their switch.
    static constexpr uint32_t kWarModeBit = 0x0200'0000;
    /// War Mode on, as the record says (kWarModeBit). In the Abyss and the instances
    /// the bit stays as switched, but counts for nothing there: everyone can fight.
    [[nodiscard]] bool war_mode() const noexcept { return (mask & kWarModeBit) != 0; }
    /// The u8 after the mask, as sent: bit 0 says a name follows; 0x10 in another
    /// player's record and 0x08 in the local player's own that a side does.
    uint8_t flags{0};
    bool own{false};
    /// Found by scanning an unknown packet rather than read from 33 36 / 45 36. The
    /// meter does not name anyone by it: in the second capture none of 38 had the
    /// right id.
    bool scanned{false};
    /// The player's combat power, the figure the game and its character pages show,
    /// from the end of another player's record (read_combat_power); 0 for none. The
    /// local player's own record does not end with it.
    uint32_t combat_power{0};
    /// Their Abyss rank, from 1 (Supreme Commander) to 19 (Trainee): the u32 after
    /// the title at the end of another player's record (read_record_tail), which
    /// game::abyss_rank_name names. 0 for none: the local player's own record, a
    /// record whose end has no title, and one outside 1 to kMaxAbyssRank.
    uint8_t abyss_rank{0};
    /// A transformed player's transformation: the instance of its effect ("Transform:
    /// Guardian Lord", listed among their effects after the record), from the end of
    /// another player's record (read_record_tail). 0 for none, for a record whose end
    /// did not read (combat_power 0), and for the local player's own.
    uint32_t transform_instance{0};
    /// Their level and item level (the gear score their character page shows), from
    /// another player's record (read_levels); 0 for none, the local player's own
    /// record among them.
    uint8_t level{0};
    uint32_t item_level{0};
    /// The local player's ranking points, the Abyss's ranked figure, from their own
    /// record (read_ranking_points); 0 for none, and in another player's record. The
    /// 73 e2 after each change says the same (RankingPoints).
    uint64_t ranking_points{0};
    /// Where they stood as the record was sent: coming into view, or, for the local
    /// player, entering the map. False for a record too short to hold it, and for a
    /// scanned one.
    bool has_position{false};
    Point position;
};

/// Something appeared: an NPC, a summon, a skill effect.
struct Spawn {
    EntityId id{0};
    /// The mask's first byte: what kind of thing it is (spawn_kind).
    uint8_t kind{0};
    /// The three bytes after the id.
    uint32_t mask{0};
    /// What it is: a monster's or NPC's id, as src/game/data/npcs.tsv lists them
    /// (seven digits). A summon's code is not listed.
    uint32_t npc_code{0};
    /// The player a boss mechanic is aimed at, by name, when the mask's third byte
    /// has bit 0 set (spawn_mask::AimedAtPlayer): a trap around them that the party
    /// breaks, 1 damage a hit. Empty for anything else.
    std::string aimed_at;
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
    bool has_hp{false};
    uint64_t cur_hp{0};
    uint64_t max_hp{0};
    /// The player that summoned it, for the kinds that carry one; 0 otherwise.
    EntityId owner{0};
};

namespace spawn_mask {
/// In the mask's third byte: a name (u8 length, UTF-8) comes before the npc code.
inline constexpr uint32_t AimedAtPlayer = 0x010000;
} // namespace spawn_mask

namespace spawn_kind {
inline constexpr uint8_t Summon = 0x1F;
inline constexpr uint8_t SummonAlt = 0x5F;
inline constexpr uint8_t Spirit = 0x1D;
inline constexpr uint8_t Effect = 0x5D;
/// Boss mechanics. Some are aimed at a player, and name them (Spawn::aimed_at).
inline constexpr uint8_t Mechanic = 0x1C;

/// Summons, spirits, pets and skill effects: things a player's damage comes from.
[[nodiscard]] constexpr bool is_player_object(uint8_t kind) noexcept {
    return kind == Summon || kind == SummonAlt || kind == Spirit || kind == Effect;
}
[[nodiscard]] constexpr bool carries_owner(uint8_t kind) noexcept { return kind == Summon || kind == SummonAlt; }
} // namespace spawn_kind

/// 42 36. For a mob it comes about 4 s after its HP (00 8D) reaches 0: the corpse
/// going, rather than the moment it died.
struct Death {
    EntityId id{0};
};

/// 47 36: an entity left the local player's view. A player gets one as they walk
/// out of range, and a second or two after their HP reaches 0. Whoever comes back
/// into view is sent again (45 36, 41 36).
struct LeftView {
    EntityId id{0};
    /// The byte after the id: 1 in most, 2, 4 and 10 in a few. What it says is not
    /// known; every one of them means gone.
    uint8_t reason{0};
};

struct MapLoad {
    uint32_t load_count{0};
    /// Whether it is a dungeon is game::is_dungeon's to say.
    uint32_t map_id{0};
};

/// Where a long-layout hit (5..7) landed relative to its target.
namespace hit_direction {
inline constexpr uint8_t None = 0;
inline constexpr uint8_t Back = 1;
inline constexpr uint8_t Front = 2;
} // namespace hit_direction

namespace hit_modifier {
/// The target blocked it. Read as a parry from the community's notes until the
/// second capture: its count matched the game's BLOC (11 of 862 hits).
inline constexpr uint8_t Block = 0x02;
inline constexpr uint8_t Perfect = 0x04;
inline constexpr uint8_t Double = 0x08;
inline constexpr uint8_t Heavy = 0x20;
} // namespace hit_modifier

/// One damage record. A 04 38 packet may hold several.
struct Damage {
    EntityId target{0};
    EntityId actor{0};
    uint32_t skill{0};
    /// The switch's low three bits: 4..7.
    uint8_t layout{0};
    bool crit{false};
    /// hit_modifier bits. Only the long layouts (5..7) carry them.
    uint8_t modifiers{0};
    /// hit_direction, as the wire has it. Layout 4 carries none.
    uint8_t direction{hit_direction::None};
    /// The hit: all of it. A real capture's HP updates (00 8D) fall by this alone.
    uint64_t amount{0};
    /// The values behind switch bit 0x20: a multi-hit's further strikes. A record
    /// with them is one the game's MULT counts (228 of 862 in the second capture,
    /// matching per skill); neither the game's damage nor the target's HP adds them.
    std::vector<uint64_t> extra_hits;

    [[nodiscard]] bool multi_hit() const noexcept { return !extra_hits.empty(); }

    [[nodiscard]] bool back() const noexcept { return direction == hit_direction::Back; }
    [[nodiscard]] bool front() const noexcept { return direction == hit_direction::Front; }
};

/// A damage-over-time or heal-over-time tick.
struct Tick {
    EntityId target{0};
    EntityId actor{0};
    uint32_t skill{0};
    uint8_t effect{0};
    bool heal{false};
    uint64_t amount{0};
    /// Effect 0x30's: the skill of the hit that set it off, an enemy's on the player.
    uint32_t cause_skill{0};
};

struct PartyMember {
    std::string name;
};

/// The party list. Members carry no entity id, so they are matched to players by name.
struct PartyRoster {
    std::vector<PartyMember> members;
};

/// 00 8D: an entity's current values, sent when they change.
struct RemainingHp {
    EntityId id{0};
    /// The local player's own values (resources, by stat codes not yet known). No
    /// one else is sent these, so they name the local player when 33 36 was missed.
    bool self{false};
    /// Current HP, exact: an NPC's falls with each hit and reaches 0 when it dies.
    /// Anyone else's, and the local player's own in a kind 3 record.
    bool has_hp{false};
    uint64_t hp{0};
    /// Max HP (stat 7), sent at login and on each map as the gear's figures add up,
    /// and when an effect changes it. Seen for the local player; for others, rarely.
    bool has_max_hp{false};
    uint64_t max_hp{0};
    /// The local player's other figures, each sent only when it changes. Maximums
    /// come with a map load, and not with every one.
    std::optional<uint32_t> mp{};
    std::optional<uint32_t> max_mp{};
    std::optional<uint32_t> stamina{};
    std::optional<uint32_t> max_stamina{};
    std::optional<uint32_t> flight{};
    std::optional<uint32_t> max_flight{};
    /// Their HP as kind 1 and the first list of kind 3 carry it.
    std::optional<uint32_t> own_hp{};
    std::optional<uint32_t> own_max_hp{};
};

/// 38 36: an NPC turned to `target`.
struct TargetSet {
    EntityId npc{0};
    EntityId target{0};
};

/// 3b 36: an NPC let go of its target.
struct TargetCleared {
    EntityId npc{0};
};

/// 1b 92: a party member's HP and MP.
struct PartyVitals {
    EntityId id{0};
    uint64_t hp{0};
    uint64_t max_hp{0};
    uint32_t mp{0};
    uint32_t max_mp{0};
};

/// 2a 38 (a new instance) or 2b 38 (one renewed): an effect on an entity. A buff
/// applied again while it runs is a second instance, so instances are stacks.
struct BuffApplied {
    EntityId target{0};
    /// Who put it there: a Chanter's mantra names the Chanter on every member it reaches.
    EntityId caster{0};
    /// One per application, counting up per target.
    uint32_t instance{0};
    /// The effect. Mostly its skill's code times ten plus a digit: Undefeated
    /// Mantra 18190041 gives 181900411. Monster and item effects follow no pattern.
    uint32_t buff_id{0};
    /// The skill that applied it, when the record names one; 0 otherwise.
    uint32_t source_skill{0};
    /// That skill's level, as it reads; 1 for the records that name no skill.
    uint8_t level{0};
    /// No end: the wire's duration is all ones. Login buffs on the local player.
    bool permanent{false};
    /// The whole duration as the server states it, from when it was applied or
    /// renewed. 0 for a few markers that end as they start (one of Judgment's).
    uint64_t duration_ms{0};
    /// When it runs out, in the server's Unix milliseconds (Heartbeat::server_ms).
    /// The duration measured from the packet's arrival is up to 1.4 s off for some
    /// renewals; this is not.
    uint64_t expires_server_ms{0};
    /// 2b 38: an instance already running was renewed.
    bool renewed{false};
    /// Read from the list of effects running on a player that their record carries
    /// (33 36, 45 36; read_listed_effects), not put on now. The server sends no 2a 38
    /// for what runs on a player as they come into view or onto a new map: the
    /// record is the only word of it. `expires_server_ms` is then the truth (a
    /// loading screen pushed it back 2.9 s), `duration_ms` the whole duration, and
    /// `caster_position` is not read: where the caster stood, if anywhere, when it
    /// was put on. `caster` is 0 for the entries that name none.
    bool listed{false};
    /// Where the caster stood: the record's last three floats. In the arena capture
    /// the opponent's effects sat on the opponent's own last position (0 units off),
    /// the local player's a melee's reach from it. It is the one steady source of
    /// the local player's own position.
    Point caster_position;
};

/// 1a 92: one instance of an effect left its target, as it ran out or was removed.
/// It names the effect, not the instance: a stack of three takes three.
struct BuffRemoved {
    EntityId target{0};
    uint32_t buff_id{0};
};

/// 01 38: the local player started a skill (their own hit with it follows 0.1 to
/// 0.5 s later). It names no one: no one else's skills are sent this way.
struct SkillUsed {
    uint32_t skill{0};
};

/// 02 38: a skill going off, anyone's: players', summons', NPCs'. The local player's
/// press (01 38) comes back as one about 10 ms later, with the same skill.
struct SkillCast {
    EntityId caster{0};
    /// The code as cast, specialties in its variant digits; 7 digits for an NPC's.
    uint32_t skill{0};
    /// Whom it was aimed at; the caster for a self-cast.
    EntityId target{0};
    /// A press (mode 2, with a position). Otherwise (mode 0) something the player
    /// did not press: a passive going off, a chain's follow-up, a mantra's pulse
    /// every second.
    bool pressed{false};
};

/// 47 38: what is left of one of the local player's cooldowns, sent when something
/// cut it (Warding Strike, 2 s a time) or reset it (0). Not sent as a cooldown starts.
struct CooldownSet {
    uint32_t skill{0};
    uint32_t remaining_ms{0};
};

/// 18 38: a chain skill on offer to the local player, after the skill that sets it
/// off (Vicious Strike offers Decisive Strike). It names no one: only the local
/// player's are sent. A 19 38 withdraws it.
struct ChainOffered {
    /// The skill that set it off, as cast.
    uint32_t trigger{0};
    /// The skill on offer, as it would be cast.
    uint32_t skill{0};
};

/// 19 38: a chain skill no longer on offer: used, or let run out (3.0 to 3.1 s after
/// the offer, in the second capture).
struct ChainWithdrawn {
    uint32_t skill{0};
};

/// 54 36: a player's War Mode, the game's switch for fighting the other faction
/// outside the Abyss, turned on or off. Seen once, for the local player as they
/// switched it on: their id, then 01. A 53 36 came with it, to them alone, and
/// 0.9 s later a 2a 38 of "Spacetime Guardian Level 1" on them (AGENTS.md, War
/// Mode). Whether the game tells others when someone switches is not known; a
/// player's record says it as they come into view (Identity::war_mode).
struct WarMode {
    EntityId id{0};
    bool on{false};
};

/// 04 8d: someone died, and who dealt the killing blow. Sent for players and
/// monsters alike, whoever in view died (AGENTS.md, Kill notice). For the local
/// player in the Abyss it is the only word of their death: their HP 0 never came
/// there.
struct KillNotice {
    EntityId victim{0};
    /// The killing blow's skill, as cast (specialties in its variant digits).
    uint32_t skill{0};
    /// Who dealt it: a player, named below; an NPC, with no name (its code is in the
    /// tail, not read); or 0 inside an instance, where the arena and the dungeons
    /// named no one.
    EntityId killer{0};
    /// The killer's name and legion, when the killer is a player; the legion empty
    /// for one in none.
    std::string killer_name;
    std::string killer_legion;
    /// A u16 between the killer and the name, of unknown meaning: 1406 or 1401 for
    /// every killer of faction 1 in the captures, 2402 for faction 2's, 0 with no
    /// player killer. The local player's own record has such a u16 after their name.
    uint16_t killer_group{0};
};

/// 73 e2: the local player's ranking points, the Abyss's ranked figure that a death
/// costs and a kill earns, sent as they change: a 00, then the new total. Their own
/// record (33 36) carries the same figure (Identity::ranking_points).
struct RankingPoints {
    uint64_t total{0};
};

/// ab ff: the local player's Abyss Points and the season's cap on them, sent on
/// each map and as they change. A death costs none.
struct AbyssPoints {
    uint64_t total{0};
    uint64_t cap{0};
};

/// 00 90: the local player's pets, whole, sent as they enter the world. A pet not
/// listed has no level and no souls.
struct PetList {
    struct Pet {
        uint32_t id{0};
        /// 0 to 3.
        uint32_t level{0};
        /// Souls towards the next level, not in all. 0 at the last level.
        uint32_t points{0};
        bool operator==(const Pet&) const = default;
    };
    std::vector<Pet> pets;
};

/// 0d 90: souls the local player just got for one pet. How many, not the total.
struct PetSouls {
    uint32_t pet_id{0};
    uint32_t amount{0};
};

using Event = std::variant<Heartbeat, Identity, Position, Spawn, Death, LeftView, MapLoad, Damage, Tick, PartyRoster, RemainingHp,
                           BuffApplied, BuffRemoved, SkillUsed, CooldownSet, SkillCast, ChainOffered, ChainWithdrawn,
                           Pong, WarMode, KillNotice, RankingPoints, AbyssPoints, PetList, PetSouls,
                           TargetSet, TargetCleared, PartyVitals>;

struct ParsedEvent {
    Micros ts{0};
    uint16_t opcode{0};
    Event event;
    /// Frame::connection of the frame it came from.
    uint32_t connection{0};
};

} // namespace aion2::proto

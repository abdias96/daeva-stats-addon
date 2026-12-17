#include "test_framework.hpp"
#include "wire_builder.hpp"

#include "protocol/entity_id.hpp"
#include "protocol/identity.hpp"
#include "protocol/opcodes.hpp"
#include "protocol/packet_parser.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <vector>

using namespace aion2;
using namespace aion2::proto;
using namespace aion2::test::wire;

namespace {

constexpr uint16_t kServer = 0x0123;

/// Parses one frame of `opcode` with `body`.
std::vector<ParsedEvent> parse_one(PacketParser& parser, uint16_t op, const Bytes& body) {
    Bytes payload;
    put_be16(payload, op);
    put_bytes(payload, body);
    Frame f;
    f.opcode = op;
    f.body = std::span<const uint8_t>(payload).subspan(2);
    f.raw = payload;
    f.ts = 1000;
    std::vector<ParsedEvent> out;
    parser.parse(f, out);
    return out;
}

/// The one event in `events`, copied: callers pass the temporary parse_one returns.
template <typename T>
T only(const std::vector<ParsedEvent>& events) {
    if (events.size() != 1) throw std::runtime_error("expected one event, got " + std::to_string(events.size()));
    const T* e = std::get_if<T>(&events[0].event);
    if (e == nullptr) throw std::runtime_error("event of another type");
    return *e;
}

} // namespace

TEST_CASE(EntityId, FoldsLargeIds) {
    TEST_ASSERT_EQ(normalize_entity_id(4242), EntityId{4242});
    TEST_ASSERT_EQ(normalize_entity_id(1'000'000), EntityId{1'000'000});
    TEST_ASSERT_EQ(normalize_entity_id(2'000'123), EntityId{(2'000'123 & 0x3FFF) | 0x4000});
    set_entity_id_folding(false);
    TEST_ASSERT_EQ(normalize_entity_id(2'000'123), EntityId{2'000'123});
    set_entity_id_folding(true);
}

TEST_CASE(Names, CharacterNameRules) {
    TEST_ASSERT(is_character_name("Daeva"));
    TEST_ASSERT(is_character_name("Kaisinel77"));
    TEST_ASSERT(is_character_name("Zoë"));
    TEST_ASSERT(is_character_name("천족"));
    TEST_ASSERT_FALSE(is_character_name(""));
    TEST_ASSERT_FALSE(is_character_name("12345"));
    TEST_ASSERT_FALSE(is_character_name("$tutorial"));
    TEST_ASSERT_FALSE(is_character_name("has space"));
    TEST_ASSERT_FALSE(is_character_name("ThisNameIsWayTooLong"));
    TEST_ASSERT_FALSE(is_character_name(std::string("bad\xFF", 4)));
    // What a UTF-8 decoder refuses: a C1 control, an overlong form, a surrogate,
    // past U+10FFFF.
    TEST_ASSERT_FALSE(is_character_name("a\xC2\x85"));
    TEST_ASSERT_FALSE(is_character_name("a\xE0\x80\xAF"));
    TEST_ASSERT_FALSE(is_character_name("a\xED\xA0\x80"));
    TEST_ASSERT_FALSE(is_character_name("a\xF4\x90\x80\x80"));
    TEST_ASSERT_EQ(character_name_chars("Zoë"), size_t{3});
}

TEST_CASE(Parser, OwnAndOtherIdentity) {
    PacketParser p;
    const auto own = parse_one(p, opcode::OwnCharacter, own_identity_body(501, "Ariel", kServer, 7));
    const auto& me = only<Identity>(own);
    TEST_ASSERT_EQ(me.id, EntityId{501});
    TEST_ASSERT_EQ(me.name, std::string("Ariel"));
    TEST_ASSERT_EQ(me.server, kServer);
    TEST_ASSERT_EQ(me.class_code, 7u);
    TEST_ASSERT(me.own);
    TEST_ASSERT_EQ(p.known_servers().size(), size_t{1});

    const auto other = parse_one(p, opcode::OtherPlayer, identity_body(502, "Israphel", kServer, 3));
    TEST_ASSERT_FALSE(only<Identity>(other).own);
    TEST_ASSERT_EQ(p.stats().decoded, uint64_t{2});
}

TEST_CASE(Parser, AnotherPlayersRecordEndsWithTheirCombatPower) {
    PacketParser p;
    const auto power = [&](uint32_t figure, PlayerTrailer trailer) {
        return only<Identity>(parse_one(p, opcode::OtherPlayer, player_body(227, "Nezekan", kServer, figure, trailer)))
            .combat_power;
    };
    // The arena capture's opponent, whose character page gave the same figure.
    TEST_ASSERT_EQ(power(134'667, PlayerTrailer::Plain), 134'667u);
    // One byte more after the zeros: a 01, as the second page that matched.
    TEST_ASSERT_EQ(power(188'962, PlayerTrailer::ExtraOne), 188'962u);
    // A 00 there: from the end this one would read 292.
    TEST_ASSERT_EQ(power(74'992, PlayerTrailer::ExtraZero), 74'992u);
    // A byte between the rank and the figure.
    TEST_ASSERT_EQ(power(187'649, PlayerTrailer::Inserted), 187'649u);
    // Before a figure under 39,063, read from that byte as the ExtraZero shape is, a
    // figure 256 times as large reads too: 4,756 read 1,217,537.
    TEST_ASSERT_EQ(power(4'756, PlayerTrailer::Inserted), 4'756u);
    TEST_ASSERT_EQ(power(39'062, PlayerTrailer::Inserted), 39'062u);
    Bytes three = player_body(227, "Nezekan", kServer, 4'756, PlayerTrailer::Inserted);
    three[three.size() - 10] = 0x03;  // the byte: 03 in two of the captures' six
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OtherPlayer, three)).combat_power, 4'756u);
    // A figure whose low byte is no such byte is the figure.
    TEST_ASSERT_EQ(power(70'404, PlayerTrailer::ExtraZero), 70'404u);  // 0x011304
    // A character with no title yet: the figure follows the tag.
    TEST_ASSERT_EQ(power(4'756, PlayerTrailer::Untitled), 4'756u);
    // A small figure's own high bytes are zeros too.
    TEST_ASSERT_EQ(power(753, PlayerTrailer::Plain), 753u);
    TEST_ASSERT_EQ(power(753, PlayerTrailer::ExtraZero), 753u);
    // Without the tag, from the end.
    TEST_ASSERT_EQ(power(134'667, PlayerTrailer::NoTag), 134'667u);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, MovementPacketsSayWhereSomeoneIs) {
    PacketParser p;
    const auto at = [&](uint16_t op, const Bytes& header, uint64_t id = 227, size_t tail = 4) {
        return only<Position>(parse_one(p, op, position_body(id, header, 230.5f, -2111.25f, 2413.75f, tail)));
    };
    // Each opcode's own run of bytes between the id and the position.
    for (const Position& pos : {
             at(opcode::MoveStop, {0x00, 0x00}, 227, 2),
             at(opcode::MoveStart, {0x05, 0x03}),
             at(opcode::MoveStep, {0x05, 0x03}),
             // A monster's: no second byte, and an id of three bytes.
             at(opcode::MoveStep, {0x04}, 16'430, 5),
             at(opcode::MovePath, {0x03, 0x03}, 227, 14),
             at(opcode::MovePath, {0x02}, 16'430, 15),
             at(opcode::MoveJump, {0x73, 0x25, 0xD9, 0xA7, 0x00, 0x01}, 227, 33),
             at(opcode::MoveAir, {0x02}, 227, 17),
             at(opcode::MoveFlight, {0x07, 0x03}, 227, 14),
             at(opcode::MoveFlight, {0x04}, 16'430, 15),
             at(opcode::MoveOther, {0x11, 0x03}),
             at(opcode::MoveOther, {0x14}, 227, 15),
             at(opcode::MoveBySkill, {0x03}, 227, 16),
         }) {
        TEST_ASSERT(pos.id == EntityId{227} || pos.id == EntityId{16'430});
        TEST_ASSERT_NEAR(pos.at.x, 230.5f, 1e-3f);
        TEST_ASSERT_NEAR(pos.at.y, -2111.25f, 1e-3f);
        TEST_ASSERT_NEAR(pos.at.z, 2413.75f, 1e-3f);
    }
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});

    // No point at all, or cut short: a failure of its opcode, and no event.
    Bytes wild = position_body(227, {0x05, 0x03}, 1.0f, 2.0f, 3.0f);
    wild[4] = wild[5] = wild[6] = wild[7] = 0xFF;  // x: not a number
    TEST_ASSERT(parse_one(p, opcode::MoveStep, wild).empty());
    Bytes cut = position_body(227, {0x00, 0x00}, 1.0f, 2.0f, 3.0f, 0);
    cut.resize(cut.size() - 2);
    TEST_ASSERT(parse_one(p, opcode::MoveStop, cut).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{2});
}

TEST_CASE(Parser, APlayersRecordAndAnEffectCarryAPosition) {
    PacketParser p;
    // Another player's record: where they stood coming into view.
    const Identity other = only<Identity>(parse_one(
        p, opcode::OtherPlayer, player_body(227, "Nezekan", kServer, 134'667, PlayerTrailer::Plain, 194.0f, -6586.0f, 2442.0f)));
    TEST_ASSERT(other.has_position);
    TEST_ASSERT_NEAR(other.position.x, 194.0f, 1e-3f);
    TEST_ASSERT_NEAR(other.position.y, -6586.0f, 1e-3f);
    TEST_ASSERT_EQ(other.combat_power, 134'667u);
    // The local player's own: deeper in the record.
    const Identity own =
        only<Identity>(parse_one(p, opcode::OwnCharacter, own_player_body(501, "Ariel", kServer, -364.0f, 6863.0f, 2443.0f)));
    TEST_ASSERT(own.own && own.has_position);
    TEST_ASSERT_NEAR(own.position.y, 6863.0f, 1e-3f);
    // A record too short to hold one still names its player.
    const Identity brief = only<Identity>(parse_one(p, opcode::OwnCharacter, own_identity_body(501, "Ariel", kServer, 7)));
    TEST_ASSERT_FALSE(brief.has_position);
    TEST_ASSERT_EQ(brief.name, std::string("Ariel"));
    TEST_ASSERT_FALSE(only<Identity>(parse_one(p, opcode::OtherPlayer, identity_body(502, "Israphel", kServer, 3)))
                          .has_position);

    // The Abyss: one byte more before the flags, the side, in both records.
    const Identity zoned = only<Identity>(parse_one(
        p, opcode::OtherPlayer,
        player_body(228, "Zikel", kServer, 204'221, PlayerTrailer::Plain, 58'224.0f, 18'775.0f, 36'512.0f, 2, true)));
    TEST_ASSERT(zoned.has_position);
    TEST_ASSERT_NEAR(zoned.position.x, 58'224.0f, 1e-2f);
    TEST_ASSERT_EQ(zoned.combat_power, 204'221u);
    for (const uint8_t faction : {uint8_t{1}, uint8_t{2}}) {
        const Identity own_zoned = only<Identity>(parse_one(
            p, opcode::OwnCharacter, own_player_body(501, "Ariel", kServer, -47'736.0f, 49'824.0f, 20'335.0f, faction, true)));
        TEST_ASSERT(own_zoned.has_position);
        TEST_ASSERT_NEAR(own_zoned.position.x, -47'736.0f, 1e-2f);
        TEST_ASSERT_NEAR(own_zoned.position.y, 49'824.0f, 1e-2f);
    }
    // Zeros where a position should be are no one's position.
    TEST_ASSERT_FALSE(only<Identity>(parse_one(p, opcode::OtherPlayer,
                                               player_body(229, "Vaizel", kServer, 90'000, PlayerTrailer::Plain,
                                                           0.0f, 0.0f, 0.0f)))
                          .has_position);

    // An effect: its last three floats are its caster's position.
    BuffSpec spec;
    spec.target = 227;
    spec.caster = 501;
    spec.buff_id = 120'900'001;
    spec.duration_ms = 20'000;
    spec.x = 232.25f;
    spec.y = -1825.5f;
    spec.z = 2426.0f;
    const BuffApplied effect = only<BuffApplied>(parse_one(p, opcode::BuffAdd, buff_body(spec)));
    TEST_ASSERT_EQ(effect.caster, EntityId{501});
    TEST_ASSERT_NEAR(effect.caster_position.x, 232.25f, 1e-3f);
    TEST_ASSERT_NEAR(effect.caster_position.z, 2426.0f, 1e-3f);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, AFlagsLookAlikeBeforeTheFlagsDoesNotMoveThePoint) {
    PacketParser p;
    // Map 20's own record, the byte before the flags made 02: a faction-2 byte where
    // the tests once put it. Read from there, x came out 0.0009 and y 80.
    const size_t own_class_end = own_identity_body(501, "Ariel", kServer, 0).size() - 4;
    Bytes own = own_player_body(501, "Ariel", kServer, -47'736.0f, 49'824.0f, 20'335.0f, 2, true);
    TEST_ASSERT_EQ(own[own_class_end + 156], uint8_t{0xD2});
    own[own_class_end + 155] = 0x02;
    const Identity me = only<Identity>(parse_one(p, opcode::OwnCharacter, own));
    TEST_ASSERT(me.has_position);
    TEST_ASSERT_NEAR(me.position.x, -47'736.0f, 1e-2f);
    TEST_ASSERT_NEAR(me.position.y, 49'824.0f, 1e-2f);
    TEST_ASSERT_NEAR(me.position.z, 20'335.0f, 1e-2f);

    // Another player's, the byte after their faction one that passes as the flags.
    const size_t class_end = identity_body(228, "Zikel", kServer, 0).size() - 4;
    Bytes other = player_body(228, "Zikel", kServer, 204'221, PlayerTrailer::Plain, 58'224.0f, 18'775.0f, 36'512.0f, 2,
                              true);
    TEST_ASSERT_EQ(other[class_end + 2], uint8_t{0xD2});
    other[class_end + 1] = 0x86;
    const Identity them = only<Identity>(parse_one(p, opcode::OtherPlayer, other));
    TEST_ASSERT(them.has_position);
    TEST_ASSERT_NEAR(them.position.x, 58'224.0f, 1e-2f);
    TEST_ASSERT_NEAR(them.position.y, 18'775.0f, 1e-2f);

    // The flags byte where it belongs, a look-alike after it: the first stands.
    Bytes plain = player_body(228, "Zikel", kServer, 90'000, PlayerTrailer::Plain, 1'234.5f, -6'586.0f, 2'442.0f);
    TEST_ASSERT_EQ(plain[class_end + 1], uint8_t{0xD2});
    plain[class_end + 2] = 0x52;  // x's low byte
    const Identity third = only<Identity>(parse_one(p, opcode::OtherPlayer, plain));
    TEST_ASSERT(third.has_position);
    TEST_ASSERT_NEAR(third.position.y, -6'586.0f, 1e-2f);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, APlayersRecordSaysTheirFaction) {
    PacketParser p;
    const auto faction_of = [&](uint16_t op, const Bytes& body) { return only<Identity>(parse_one(p, op, body)).faction; };
    const auto other = [&](uint8_t faction, bool abyss) {
        return player_body(227, "Nezekan", kServer, 134'667, PlayerTrailer::Plain, kTownX, kTownY, kTownZ, faction,
                           abyss);
    };
    TEST_ASSERT_EQ(faction_of(opcode::OtherPlayer, other(1, false)), uint8_t{1});
    TEST_ASSERT_EQ(faction_of(opcode::OtherPlayer, other(2, false)), uint8_t{2});
    TEST_ASSERT_EQ(faction_of(opcode::OtherPlayer, other(2, true)), uint8_t{2});
    // The local player's own record says theirs in the same byte.
    TEST_ASSERT_EQ(faction_of(opcode::OwnCharacter, own_player_body(501, "Ariel", kServer)), uint8_t{1});
    TEST_ASSERT_EQ(faction_of(opcode::OwnCharacter,
                              own_player_body(501, "Ariel", kServer, kTownX, kTownY, kTownZ, 2, true)),
                   uint8_t{2});
    // Neither of the two: not known, rather than a third side.
    TEST_ASSERT_EQ(faction_of(opcode::OtherPlayer, other(7, false)), uint8_t{0});
    TEST_ASSERT_EQ(faction_of(opcode::OtherPlayer, identity_body(502, "Israphel", kServer, 3)), uint8_t{0});
}

TEST_CASE(Parser, APlayersRecordSaysTheirWarMode) {
    PacketParser p;
    const auto read = [&](uint16_t op, const Bytes& body) { return only<Identity>(parse_one(p, op, body)); };
    // Bit 0x02 of the mask's byte 3: 03 20 a0 03 in the town records that listed
    // Spacetime Guardian, 03 20 a0 01 in the rest.
    const auto with_mask = [](Bytes body, uint64_t id, std::array<uint8_t, 4> mask) {
        std::copy(mask.begin(), mask.end(), body.begin() + static_cast<std::ptrdiff_t>(varint_size(id)));
        return body;
    };
    const Bytes plain = player_body(227, "Nezekan", kServer, 134'667);
    const Identity on = read(opcode::OtherPlayer, with_mask(plain, 227, {0x03, 0x20, 0xa0, 0x03}));
    TEST_ASSERT(on.war_mode());
    TEST_ASSERT_EQ(on.mask, 0x03a02003u);
    TEST_ASSERT_EQ(on.combat_power, 134'667u);
    TEST_ASSERT_FALSE(read(opcode::OtherPlayer, with_mask(plain, 227, {0x03, 0x20, 0xa0, 0x01})).war_mode());
    // The local player's own: 0x2b with it on, 0x28 with it off.
    const Bytes mine = own_player_body(501, "Ariel", kServer);
    TEST_ASSERT(read(opcode::OwnCharacter, with_mask(mine, 501, {0x5e, 0x91, 0xc3, 0x2b})).war_mode());
    TEST_ASSERT_FALSE(read(opcode::OwnCharacter, with_mask(mine, 501, {0xde, 0x81, 0xc3, 0x28})).war_mode());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, APlayersRecordSaysTheirAbyssSide) {
    PacketParser p;
    const auto read = [&](uint16_t op, const Bytes& body) { return only<Identity>(parse_one(p, op, body)); };

    // The same-faction Abyss capture: everyone of faction 1, the enemy on side 1.
    const Identity foe = read(opcode::OtherPlayer, player_body(228, "Zikel", kServer, 215'000, PlayerTrailer::Plain,
                                                                58'224.0f, 18'775.0f, 36'512.0f, 1, true, {}, 1));
    TEST_ASSERT_EQ(foe.faction, uint8_t{1});
    TEST_ASSERT_EQ(foe.side, uint8_t{1});
    TEST_ASSERT_EQ(foe.flags, uint8_t{0x17});
    TEST_ASSERT(foe.has_position);
    TEST_ASSERT_NEAR(foe.position.x, 58'224.0f, 1e-2f);
    TEST_ASSERT_EQ(foe.combat_power, 215'000u);
    // Where the two factions meet, the side is the faction.
    TEST_ASSERT_EQ(read(opcode::OtherPlayer, player_body(229, "Vaizel", kServer, 90'000, PlayerTrailer::Plain, kTownX,
                                                         kTownY, kTownZ, 2, true))
                       .side,
                   uint8_t{2});
    // Off the Abyss, none: the flags (07) say no side follows.
    const Identity town = read(opcode::OtherPlayer, player_body(227, "Nezekan", kServer, 134'667));
    TEST_ASSERT_EQ(town.side, uint8_t{0});
    TEST_ASSERT_EQ(town.flags, uint8_t{0x07});
    // The mask as sent: what its bits say is not known.
    TEST_ASSERT_EQ(town.mask, 0x00000101u);

    // The local player's own, in the list 133 bytes after the class, when their
    // flags (3f) say so.
    const Identity me = read(opcode::OwnCharacter, own_player_body(501, "Ariel", kServer, -47'736.0f, 49'824.0f,
                                                                    20'335.0f, 1, true, {}, 2));
    TEST_ASSERT_EQ(me.faction, uint8_t{1});
    TEST_ASSERT_EQ(me.side, uint8_t{2});
    TEST_ASSERT_EQ(me.flags, uint8_t{0x3F});
    TEST_ASSERT(me.has_position);
    TEST_ASSERT_NEAR(me.position.y, 49'824.0f, 1e-2f);
    TEST_ASSERT_EQ(read(opcode::OwnCharacter, own_player_body(501, "Ariel", kServer)).side, uint8_t{0});
    // The list not where every real one had it: no side, rather than a guess.
    const size_t own_class_end = own_identity_body(501, "Ariel", kServer, 0).size() - 4;
    Bytes moved = own_player_body(501, "Ariel", kServer, kTownX, kTownY, kTownZ, 1, true, {}, 2);
    TEST_ASSERT_EQ(moved[own_class_end + 133], uint8_t{0x05});
    moved[own_class_end + 133] = 0x64;
    TEST_ASSERT_EQ(read(opcode::OwnCharacter, moved).side, uint8_t{0});
    // Nor a byte that is no side.
    Bytes odd = player_body(230, "Triniel", kServer, 90'000, PlayerTrailer::Plain, kTownX, kTownY, kTownZ, 1, true,
                            {}, 7);
    TEST_ASSERT_EQ(read(opcode::OtherPlayer, odd).side, uint8_t{0});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, WarModeSaysWhoseAndWhichWay) {
    PacketParser p;
    const auto body = [](uint64_t id, uint8_t state) {
        Bytes b;
        put_varint(b, id);
        b.push_back(state);
        return b;
    };
    // The pvp-mode-switch capture: the local player's id, then 01.
    const WarMode on = only<WarMode>(parse_one(p, opcode::WarMode, body(2604, 0x01)));
    TEST_ASSERT_EQ(on.id, EntityId{2604});
    TEST_ASSERT(on.on);
    TEST_ASSERT_FALSE(only<WarMode>(parse_one(p, opcode::WarMode, body(2604, 0x00))).on);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
    // Any other shape is a failure to look at, not a guess.
    TEST_ASSERT(parse_one(p, opcode::WarMode, body(2604, 0x02)).empty());
    Bytes longer = body(2604, 0x01);
    longer.push_back(0x00);
    TEST_ASSERT(parse_one(p, opcode::WarMode, longer).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{2});
}

TEST_CASE(Parser, AKillNoticeNamesTheVictimTheSkillAndTheKiller) {
    PacketParser p;
    // The pvp-map20 capture's own death: an Elementalist's Combustion, the killer
    // named, with their legion.
    const KillNotice pvp =
        only<KillNotice>(parse_one(p, opcode::KillNotice, kill_notice_body(11191, 16042450, 14352, "Zikel", "Wardens")));
    TEST_ASSERT_EQ(pvp.victim, EntityId{11191});
    TEST_ASSERT_EQ(pvp.skill, 16042450u);
    TEST_ASSERT_EQ(pvp.killer, EntityId{14352});
    TEST_ASSERT_EQ(pvp.killer_name, std::string("Zikel"));
    TEST_ASSERT_EQ(pvp.killer_legion, std::string("Wardens"));
    TEST_ASSERT_EQ(pvp.killer_group, uint16_t{1406});
    // A killer in no legion.
    TEST_ASSERT(only<KillNotice>(parse_one(p, opcode::KillNotice, kill_notice_body(227, 13720008, 228, "Zikel")))
                    .killer_legion.empty());
    // A monster's kill in the Ludra capture: no name, its code in the tail.
    const KillNotice npc =
        only<KillNotice>(parse_one(p, opcode::KillNotice, kill_notice_body(227, 1801010, 3001, {}, {}, 2'301'007)));
    TEST_ASSERT_EQ(npc.killer, EntityId{3001});
    TEST_ASSERT(npc.killer_name.empty());
    TEST_ASSERT_EQ(npc.killer_group, uint16_t{0});
    // Inside an instance the arena named no one: killer 0.
    const KillNotice arena = only<KillNotice>(parse_one(p, opcode::KillNotice, kill_notice_body(227, 12440250, 0)));
    TEST_ASSERT_EQ(arena.victim, EntityId{227});
    TEST_ASSERT_EQ(arena.killer, EntityId{0});
    // Ids are folded as everywhere else.
    TEST_ASSERT_EQ(only<KillNotice>(parse_one(p, opcode::KillNotice, kill_notice_body(2'000'123, 1801010, 0))).victim,
                   normalize_entity_id(2'000'123));
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, AKillNoticeOfAnotherShapeFails) {
    PacketParser p;
    // A name that is no character's.
    TEST_ASSERT(parse_one(p, opcode::KillNotice, kill_notice_body(227, 1, 228, "two words")).empty());
    // A legion with no name to go with it.
    TEST_ASSERT(parse_one(p, opcode::KillNotice, kill_notice_body(227, 1, 228, {}, "Wardens")).empty());
    // A legion that is no name.
    TEST_ASSERT(parse_one(p, opcode::KillNotice, kill_notice_body(227, 1, 228, "Zikel", std::string("a\x01b"))).empty());
    // Cut off in the name, and no victim.
    Bytes cut = kill_notice_body(227, 1, 228, "Zikel");
    cut.resize(12);
    TEST_ASSERT(parse_one(p, opcode::KillNotice, cut).empty());
    TEST_ASSERT(parse_one(p, opcode::KillNotice, kill_notice_body(0, 1, 228, "Zikel")).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{5});
    // A legion's name may hold more than a character's.
    TEST_ASSERT(is_legion_name("Wardens of Ariel"));
    TEST_ASSERT(is_legion_name("Légion77"));
    TEST_ASSERT_FALSE(is_legion_name(""));
    TEST_ASSERT_FALSE(is_legion_name(std::string(kMaxLegionChars + 1, 'a')));
    TEST_ASSERT_FALSE(is_legion_name(std::string("bad\xFF", 4)));
}

TEST_CASE(Parser, PetsComeWithTheirLevelsAndSouls) {
    PacketParser p;
    const PetList list =
        only<PetList>(parse_one(p, opcode::PetList, pet_list_body({{1167, 2}, {1128, 3}, {1011, 0}}, {{1167, 67}})));
    TEST_ASSERT_EQ(list.pets.size(), size_t{3});
    for (const auto& pet : list.pets) {
        if (pet.id == 1167) {
            TEST_ASSERT_EQ(pet.level, 2u);
            TEST_ASSERT_EQ(pet.points, 67u);
        } else {
            TEST_ASSERT_EQ(pet.points, 0u);
        }
    }
    const PetSouls souls = only<PetSouls>(parse_one(p, opcode::PetSouls, pet_souls_body(1167, 4)));
    TEST_ASSERT_EQ(souls.pet_id, 1167u);
    TEST_ASSERT_EQ(souls.amount, 4u);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
    // Cut short, it is a failure to look at, not a shorter list.
    Bytes cut = pet_list_body({{1167, 2}, {1128, 3}}, {{1167, 67}});
    cut.resize(20);
    TEST_ASSERT(parse_one(p, opcode::PetList, cut).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{1});
}

TEST_CASE(Parser, RankingAndAbyssPointsAreTheLocalPlayersTotals) {
    PacketParser p;
    // The pvp-map20 capture's death: 1,298,963 less 1,000.
    TEST_ASSERT_EQ(only<RankingPoints>(parse_one(p, opcode::RankingPoints, ranking_points_body(1'297'963))).total,
                   uint64_t{1'297'963});
    const AbyssPoints ap = only<AbyssPoints>(parse_one(p, opcode::AbyssPoints, abyss_points_body(412'158, 3'500'000)));
    TEST_ASSERT_EQ(ap.total, uint64_t{412'158});
    TEST_ASSERT_EQ(ap.cap, uint64_t{3'500'000});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
    // Any other shape is a failure to look at.
    Bytes lead = ranking_points_body(5);
    lead[0] = 0x01;
    TEST_ASSERT(parse_one(p, opcode::RankingPoints, lead).empty());
    Bytes longer = ranking_points_body(5);
    longer.push_back(0x00);
    TEST_ASSERT(parse_one(p, opcode::RankingPoints, longer).empty());
    TEST_ASSERT(parse_one(p, opcode::RankingPoints, ranking_points_body(kMaxRankingPoints + 1)).empty());
    Bytes short_ap = abyss_points_body(1, 2);
    short_ap.pop_back();
    TEST_ASSERT(parse_one(p, opcode::AbyssPoints, short_ap).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{4});
}

TEST_CASE(Parser, AnotherPlayersRecordCarriesTheirRankLevelAndItemLevel) {
    PacketParser p;
    const auto read = [&](PlayerTrailer trailer, const PlayerSheet& sheet) {
        return only<Identity>(parse_one(p, opcode::OtherPlayer,
                                        player_body(227, "Nezekan", kServer, 134'667, trailer, kTownX, kTownY, kTownZ, 1,
                                                    false, {}, 0, sheet)));
    };
    // The arena capture's opponent: item level 2,700, their character page's.
    const Identity opponent = read(PlayerTrailer::Plain, {.rank = 6, .level = 45, .item_level = 2'700});
    TEST_ASSERT_EQ(opponent.abyss_rank, uint8_t{6});
    TEST_ASSERT_EQ(opponent.level, uint8_t{45});
    TEST_ASSERT_EQ(opponent.item_level, 2'700u);
    TEST_ASSERT_EQ(opponent.combat_power, 134'667u);
    // The rank reads in every shape of the end that has a title.
    for (const PlayerTrailer t : {PlayerTrailer::ExtraOne, PlayerTrailer::ExtraZero, PlayerTrailer::Inserted}) {
        TEST_ASSERT_EQ(read(t, {.rank = 19}).abyss_rank, uint8_t{19});
    }
    TEST_ASSERT_EQ(read(PlayerTrailer::Plain, {.rank = 1}).abyss_rank, uint8_t{1});
    // None with no title, from the end, or out of the season's 19.
    TEST_ASSERT_EQ(read(PlayerTrailer::Untitled, {}).abyss_rank, uint8_t{0});
    TEST_ASSERT_EQ(read(PlayerTrailer::NoTag, {}).abyss_rank, uint8_t{0});
    TEST_ASSERT_EQ(read(PlayerTrailer::Plain, {.rank = 0}).abyss_rank, uint8_t{0});
    TEST_ASSERT_EQ(read(PlayerTrailer::Plain, {.rank = kMaxAbyssRank + 1}).abyss_rank, uint8_t{0});
    // A level-10 character's, in the October capture.
    const Identity novice = read(PlayerTrailer::Untitled, {.level = 10, .item_level = 12});
    TEST_ASSERT_EQ(novice.level, uint8_t{10});
    TEST_ASSERT_EQ(novice.item_level, 12u);
    // No list, a level out of bounds, or the list twice: none.
    const Identity bare = read(PlayerTrailer::Plain, {.level = 0});
    TEST_ASSERT_EQ(bare.level, uint8_t{0});
    TEST_ASSERT_EQ(bare.item_level, 0u);
    TEST_ASSERT_EQ(read(PlayerTrailer::Plain, {.level = kMaxLevel + 1}).level, uint8_t{0});
    TEST_ASSERT_EQ(read(PlayerTrailer::Plain, {.item_level = kMaxItemLevel + 1}).item_level, 0u);
    TEST_ASSERT_EQ(read(PlayerTrailer::Plain, {.stats_twice = true}).item_level, 0u);
    // The local player's own record carries neither, and the tests' short bodies none.
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OtherPlayer, identity_body(502, "Israphel", kServer, 3))).level,
                   uint8_t{0});
    TEST_ASSERT_EQ(read_levels({}).level, uint8_t{0});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, ATransformedPlayersRecordCarriesTheirTransformation) {
    PacketParser p;
    const auto read = [&](uint32_t figure, PlayerTrailer trailer, const PlayerSheet& sheet) {
        return only<Identity>(parse_one(p, opcode::OtherPlayer,
                                        player_body(227, "Nezekan", kServer, figure, trailer, kTownX, kTownY, kTownZ, 1,
                                                    false, {}, 0, sheet)));
    };
    // The Nov 13 Abyss capture's two: a General transformed (instance 79) and a
    // Marshal (231). Read as no other shape, their figure and rank showed "-".
    const Identity general = read(203'643, PlayerTrailer::Plain, {.rank = 4, .transform_instance = 79});
    TEST_ASSERT_EQ(general.combat_power, 203'643u);
    TEST_ASSERT_EQ(general.abyss_rank, uint8_t{4});
    TEST_ASSERT_EQ(general.transform_instance, 79u);
    const Identity marshal = read(217'168, PlayerTrailer::Plain, {.rank = 3, .transform_instance = 231});
    TEST_ASSERT_EQ(marshal.combat_power, 217'168u);
    TEST_ASSERT_EQ(marshal.abyss_rank, uint8_t{3});
    TEST_ASSERT_EQ(marshal.transform_instance, 231u);
    // A byte more after the zeros, as other records have.
    TEST_ASSERT_EQ(read(217'168, PlayerTrailer::ExtraOne, {.rank = 3, .transform_instance = 231}).transform_instance,
                   231u);
    // A small figure, whose own high bytes are zeros.
    const Identity small = read(753, PlayerTrailer::Plain, {.rank = 3, .transform_instance = 231});
    TEST_ASSERT_EQ(small.combat_power, 753u);
    TEST_ASSERT_EQ(small.transform_instance, 231u);
    // No other shape reads as one.
    for (const PlayerTrailer t : {PlayerTrailer::Plain, PlayerTrailer::ExtraOne, PlayerTrailer::ExtraZero,
                                  PlayerTrailer::Inserted, PlayerTrailer::Untitled, PlayerTrailer::NoTag}) {
        for (const uint32_t figure : {753u, 4'756u, 134'667u}) {
            TEST_ASSERT_EQ(read(figure, t, {.rank = 4}).transform_instance, 0u);
            TEST_ASSERT_EQ(read(figure, t, {.rank = 4}).combat_power, figure);
        }
    }
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, TheLocalPlayersOwnRecordCarriesTheirRankingPoints) {
    PacketParser p;
    const auto own = [&](uint64_t points) {
        return only<Identity>(parse_one(p, opcode::OwnCharacter,
                                        own_player_body(501, "Ariel", kServer, kTownX, kTownY, kTownZ, 1, false, {}, 0,
                                                        points)));
    };
    // The pvp-map20 capture's, at login, and October's, the figure the Abyss starts at.
    TEST_ASSERT_EQ(own(1'298'955).ranking_points, uint64_t{1'298'955});
    TEST_ASSERT_EQ(own(1'500).ranking_points, uint64_t{1'500});
    TEST_ASSERT_EQ(own(0).ranking_points, uint64_t{0});
    TEST_ASSERT_EQ(own(kMaxRankingPoints + 1).ranking_points, uint64_t{0});
    // Two tags: not the layout seen.
    Bytes twice = own_player_body(501, "Ariel", kServer, kTownX, kTownY, kTownZ, 1, false, {}, 0, 1'500);
    put_le32(twice, 0x1FCBF421);
    put_le64(twice, 1'500);
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OwnCharacter, twice)).ranking_points, uint64_t{0});
    // Another player's record has none: its tag ends it with their combat power.
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OtherPlayer, player_body(227, "Nezekan", kServer, 134'667)))
                       .ranking_points,
                   uint64_t{0});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, ARecordThatDoesNotEndThatWayCarriesNoCombatPower) {
    PacketParser p;
    // Too short to be the whole record: the tests' older identity bodies.
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OtherPlayer, identity_body(502, "Israphel", kServer, 3)))
                       .combat_power,
                   0u);
    // No run of zeros after the figure.
    Bytes noisy = player_body(503, "Lumiel", kServer, 90'000);
    noisy[noisy.size() - 3] = 0x7F;
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OtherPlayer, noisy)).combat_power, 0u);
    // A figure no player has.
    const Bytes huge = player_body(504, "Triniel", kServer, kMaxCombatPower + 1);
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OtherPlayer, huge)).combat_power, 0u);
    // The local player's own record has another layout: its end is not read.
    Bytes own = own_identity_body(501, "Ariel", kServer, 7);
    own.resize(own.size() + 1200, 0x64);
    put_le32(own, 150'000);
    own.resize(own.size() + 5, 0x00);
    TEST_ASSERT_EQ(only<Identity>(parse_one(p, opcode::OwnCharacter, own)).combat_power, 0u);
    // The name still reads in every case: nothing failed.
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
    TEST_ASSERT_EQ(read_combat_power({}), 0u);
}

TEST_CASE(Parser, ScansUnknownPacketsOnlyForKnownServers) {
    PacketParser p;
    Bytes blob = {0x10, 0x20, 0x30};
    put_bytes(blob, identity_body(777, "Lumiel", kServer, 2));
    put_bytes(blob, {0xAA, 0xBB});
    // No server known yet: a look-alike could be anything.
    TEST_ASSERT(parse_one(p, 0x7777, blob).empty());

    (void)parse_one(p, opcode::OwnCharacter, own_identity_body(501, "Ariel", kServer, 7));
    const auto found = parse_one(p, 0x7777, blob);
    const auto& id = only<Identity>(found);
    TEST_ASSERT_EQ(id.id, EntityId{777});
    TEST_ASSERT_EQ(id.name, std::string("Lumiel"));
    TEST_ASSERT(id.scanned);
    TEST_ASSERT_EQ(p.stats().scanned_identities, uint64_t{1});
}

TEST_CASE(Parser, TutorialNameIsRejected) {
    PacketParser p;
    (void)parse_one(p, opcode::OtherPlayer, identity_body(9, "$Guide", kServer, 1));
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{1});
}

TEST_CASE(Parser, SpawnWithHpAndOwner) {
    PacketParser p;
    SpawnSpec boss;
    boss.raw_id = 2'000'123;
    boss.cur_hp = 4'500'000;
    boss.max_hp = 5'000'000;
    const auto& s = only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(boss)));
    TEST_ASSERT_EQ(s.id, normalize_entity_id(2'000'123));
    TEST_ASSERT_EQ(s.npc_code, 2'345'678u);
    TEST_ASSERT(s.has_hp);
    TEST_ASSERT_EQ(s.cur_hp, uint64_t{4'500'000});
    TEST_ASSERT_EQ(s.max_hp, uint64_t{5'000'000});
    TEST_ASSERT_NEAR(s.x, 1024.5f, 1e-3f);
    TEST_ASSERT_EQ(s.owner, EntityId{0});

    SpawnSpec pet;
    pet.raw_id = 3'000'001;
    pet.kind = spawn_kind::Summon;
    pet.owner = 501;
    pet.max_hp = 9000;
    pet.cur_hp = 9000;
    const auto& summon = only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(pet)));
    TEST_ASSERT_EQ(summon.kind, spawn_kind::Summon);
    TEST_ASSERT_EQ(summon.owner, EntityId{501});
    TEST_ASSERT(summon.has_hp);
}

TEST_CASE(Parser, SpawnCarriesItsNpcCodeAfterTheMask) {
    // As the first capture's open-world mobs: the mask's three bytes, then the code as
    // a u32. Read a byte late, every 2,100,7xx code there came out 8206.
    PacketParser p;
    SpawnSpec mob;
    mob.kind = 0x05;
    mob.npc_code = 2'100'795;
    mob.cur_hp = 99'393;
    mob.max_hp = 119'700;
    const auto& s = only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(mob)));
    TEST_ASSERT_EQ(s.kind, uint8_t{0x05});
    TEST_ASSERT_EQ(s.npc_code, 2'100'795u);
    TEST_ASSERT(s.has_hp);
    TEST_ASSERT_EQ(s.cur_hp, uint64_t{99'393});
    TEST_ASSERT_EQ(s.max_hp, uint64_t{119'700});
}

TEST_CASE(Parser, SpawnReadsTheCodeSeason2MovedTwoBytesOn) {
    // Read where it was, the first fight of Season 2 was against "NPC #947257344".
    PacketParser p;
    SpawnSpec mob;
    mob.kind = 0x05;
    mob.npc_code = 2'701'430;
    mob.season2_gap = true;
    mob.cur_hp = 337'500;
    mob.max_hp = 337'500;
    const auto& s = only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(mob)));
    TEST_ASSERT_EQ(s.npc_code, 2'701'430u);
    TEST_ASSERT(s.has_hp);
    TEST_ASSERT_EQ(s.max_hp, uint64_t{337'500});
    TEST_ASSERT_NEAR(s.x, 1024.5f, 1e-3f);
}

TEST_CASE(Parser, SpawnAimedAtAPlayerNamesThemBeforeItsCode) {
    // The second capture's traps: kind 1C, a mask of 1C 00 01, the trapped player's
    // name, then the code. Read as the code, the name's first bytes made
    // "NPC #1818840325".
    PacketParser p;
    SpawnSpec trap;
    trap.kind = spawn_kind::Mechanic;
    trap.aimed_at = "Lumiel";
    trap.npc_code = 2'920'360;
    trap.cur_hp = 10;
    trap.max_hp = 10;
    const auto& s = only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(trap)));
    TEST_ASSERT_EQ(s.aimed_at, std::string("Lumiel"));
    TEST_ASSERT_EQ(s.npc_code, 2'920'360u);
    TEST_ASSERT(s.has_hp);
    TEST_ASSERT_EQ(s.max_hp, uint64_t{10});

    // Without the flag there is no name to read.
    SpawnSpec mob;
    mob.kind = 0x0C;
    TEST_ASSERT(only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(mob))).aimed_at.empty());

    // A flagged spawn whose name is not one does not parse.
    trap.aimed_at = "$Guide";
    TEST_ASSERT(parse_one(p, opcode::Spawn, spawn_body(trap)).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{1});
}

TEST_CASE(Parser, SpawnFindsItsPositionAfterOtherFields) {
    PacketParser p;
    SpawnSpec mob;
    mob.before_marker = {0x11, 0x22, 0x33, 0x44, 0x55};
    const auto& s = only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(mob)));
    TEST_ASSERT_EQ(s.npc_code, 2'345'678u);
    TEST_ASSERT(s.has_hp);
    TEST_ASSERT_NEAR(s.x, 1024.5f, 1e-3f);
    TEST_ASSERT_EQ(s.max_hp, uint64_t{1'000'000});
}

TEST_CASE(Parser, SpawnOfACorpse) {
    PacketParser p;
    SpawnSpec corpse;
    corpse.alive = 0x00;
    corpse.cur_hp = 0;
    corpse.max_hp = 119'700;
    const auto& s = only<Spawn>(parse_one(p, opcode::Spawn, spawn_body(corpse)));
    TEST_ASSERT(s.has_hp);
    TEST_ASSERT_EQ(s.cur_hp, uint64_t{0});
    TEST_ASSERT_EQ(s.max_hp, uint64_t{119'700});
}

TEST_CASE(Parser, ShortDamageRecord) {
    PacketParser p;
    DamageSpec d;
    d.target = 16500;
    d.actor = 501;
    d.amount = 12345;
    // The short block's first bytes are a hit id, not modifiers and a direction.
    d.modifiers = 0x2E;
    d.direction = 1;
    const auto& dmg = only<Damage>(parse_one(p, opcode::Damage, damage_body({d})));
    TEST_ASSERT_EQ(dmg.target, EntityId{16500});
    TEST_ASSERT_EQ(dmg.actor, EntityId{501});
    TEST_ASSERT_EQ(dmg.skill, 11000u);
    TEST_ASSERT_EQ(dmg.layout, uint8_t{4});
    TEST_ASSERT_EQ(dmg.amount, uint64_t{12345});
    TEST_ASSERT_FALSE(dmg.crit);
    TEST_ASSERT_EQ(dmg.direction, uint8_t{hit_direction::None});
    TEST_ASSERT_EQ(dmg.modifiers, uint8_t{0});
}

TEST_CASE(Parser, SwitchBit08IsAFlagOverLayout4) {
    PacketParser p;
    DamageSpec d;
    d.target = 16500;
    d.actor = 501;
    d.amount = 1058;
    d.trailer = true;
    const auto& dmg = only<Damage>(parse_one(p, opcode::Damage, damage_body({d})));
    TEST_ASSERT_EQ(dmg.layout, uint8_t{4});
    TEST_ASSERT_EQ(dmg.amount, uint64_t{1058});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, LongCritBackAttackWithPad) {
    PacketParser p;
    DamageSpec d;
    d.target = 16500;
    d.actor = 502;
    d.layout = 6;
    d.crit = true;
    d.direction = 1;
    d.modifiers = hit_modifier::Perfect | hit_modifier::Heavy;
    d.amount = 99999;
    d.pad = true;
    const auto& dmg = only<Damage>(parse_one(p, opcode::Damage, damage_body({d})));
    TEST_ASSERT(dmg.crit);
    TEST_ASSERT(dmg.back());
    TEST_ASSERT_EQ(dmg.modifiers, uint8_t{hit_modifier::Perfect | hit_modifier::Heavy});
    TEST_ASSERT_EQ(dmg.amount, uint64_t{99999});
}

TEST_CASE(Parser, FrontHitKeepsItsDirection) {
    PacketParser p;
    DamageSpec d;
    d.target = 16500;
    d.actor = 502;
    d.layout = 6;
    d.direction = 2;
    d.amount = 1200;
    const auto& dmg = only<Damage>(parse_one(p, opcode::Damage, damage_body({d})));
    TEST_ASSERT(dmg.front());
    TEST_ASSERT_FALSE(dmg.back());
}

TEST_CASE(Parser, EachLayoutHasItsBlockSize) {
    for (const uint8_t layout : {uint8_t{4}, uint8_t{5}, uint8_t{6}, uint8_t{7}}) {
        for (const bool pad : {false, true}) {
            PacketParser p;
            DamageSpec d;
            d.target = 16500;
            d.actor = 502;
            d.layout = layout;
            d.direction = 1;
            d.amount = 3646;
            d.pad = pad;
            const auto& dmg = only<Damage>(parse_one(p, opcode::Damage, damage_body({d})));
            TEST_ASSERT_EQ(dmg.layout, layout);
            TEST_ASSERT_EQ(dmg.amount, uint64_t{3646});
            TEST_ASSERT_EQ(dmg.back(), layout != 4);
        }
    }
}

TEST_CASE(Parser, MultiRecordAndExtraHits) {
    PacketParser p;
    DamageSpec a;
    a.target = 16500;
    a.actor = 501;
    a.amount = 100;
    DamageSpec b;
    b.target = 16501;
    b.actor = 501;
    b.layout = 5;
    b.amount = 200;
    b.extra_hits = {30, 40};
    const auto events = parse_one(p, opcode::Damage, damage_body({a, b}));
    TEST_ASSERT_EQ(events.size(), size_t{2});
    const auto& second = std::get<Damage>(events[1].event);
    TEST_ASSERT_EQ(second.target, EntityId{16501});
    TEST_ASSERT_EQ(second.extra_hits.size(), size_t{2});
    // The extra values are not damage: a real target's HP falls by the amount alone.
    TEST_ASSERT_EQ(second.amount, uint64_t{200});
}

TEST_CASE(Parser, BlockedAndMultiHits) {
    // Checked against the game's Combat Analysis: modifier 0x02 counted its BLOC,
    // and a record with extra values its MULT.
    PacketParser p;
    DamageSpec blocked;
    blocked.target = 16500;
    blocked.actor = 501;
    blocked.layout = 6;
    blocked.modifiers = hit_modifier::Block;
    blocked.amount = 4000;
    blocked.pad = true;
    const auto& b = only<Damage>(parse_one(p, opcode::Damage, damage_body({blocked})));
    TEST_ASSERT((b.modifiers & hit_modifier::Block) != 0);
    TEST_ASSERT_FALSE(b.multi_hit());

    DamageSpec multi = blocked;
    multi.modifiers = 0;
    multi.extra_hits = {1};
    const auto& m = only<Damage>(parse_one(p, opcode::Damage, damage_body({multi})));
    TEST_ASSERT(m.multi_hit());
    TEST_ASSERT_EQ(m.amount, uint64_t{4000});
}

TEST_CASE(Parser, CastMarkerIsNotDamage) {
    PacketParser p;
    Bytes body;
    put_varint(body, 16500);
    put_varint(body, 0);  // layout 0
    put_bytes(body, {0x05, 0x06});
    TEST_ASSERT(parse_one(p, opcode::Damage, body).empty());
    TEST_ASSERT_EQ(p.stats().decoded, uint64_t{1});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, GarbageDamageFails) {
    PacketParser p;
    const Bytes body = {0x80, 0x80};
    TEST_ASSERT(parse_one(p, opcode::Damage, body).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{1});
    TEST_ASSERT_EQ(p.stats().failures_by_opcode.at(opcode::Damage), uint64_t{1});
    TEST_ASSERT_NEAR(p.stats().coverage_percent(), 0.0, 1e-9);
}

TEST_CASE(Parser, DotAndHotTicks) {
    PacketParser p;
    const auto& dot = only<Tick>(parse_one(p, opcode::Tick, tick_body(16500, 0x02, 501, 1234, 777)));
    TEST_ASSERT_FALSE(dot.heal);
    TEST_ASSERT_EQ(dot.skill, 1234u);
    TEST_ASSERT_EQ(dot.amount, uint64_t{777});
    const auto& hot = only<Tick>(parse_one(p, opcode::Tick, tick_body(501, 0x09, 503, 55, 300)));
    TEST_ASSERT(hot.heal);
    (void)parse_one(p, opcode::Tick, tick_body(501, 0x42, 503, 55, 300));
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{1});
}

TEST_CASE(Parser, HealOnHitAndTicksWithoutAnAmount) {
    PacketParser p;
    // Effect 0x30: the skill is not scaled, and the enemy skill that set it off
    // follows the amount.
    const auto& heal = only<Tick>(parse_one(p, opcode::Tick, heal_on_hit_body(501, 67'613, 1'604'531)));
    TEST_ASSERT(heal.heal);
    TEST_ASSERT_EQ(heal.target, EntityId{501});
    TEST_ASSERT_EQ(heal.actor, EntityId{501});
    TEST_ASSERT_EQ(heal.skill, 2001u);
    TEST_ASSERT_EQ(heal.amount, uint64_t{67'613});
    TEST_ASSERT_EQ(heal.cause_skill, 1'604'531u);

    // Effect 0x00 carries no amount: decoded, and nothing to count.
    TEST_ASSERT(parse_one(p, opcode::Tick, no_amount_tick_body(16500)).empty());
    TEST_ASSERT_EQ(p.stats().decoded, uint64_t{2});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, DeathAndMap) {
    PacketParser p;
    TEST_ASSERT_EQ(only<Death>(parse_one(p, opcode::Death, death_body(16500))).id, EntityId{16500});
    const auto& map = only<MapLoad>(parse_one(p, opcode::MapLoad, map_load_body(3, 610010)));
    TEST_ASSERT_EQ(map.map_id, 610010u);
    TEST_ASSERT_EQ(map.load_count, 3u);
}

TEST_CASE(Parser, LeftView) {
    PacketParser p;
    const auto& left = only<LeftView>(parse_one(p, opcode::LeftView, left_view_body(7632)));
    TEST_ASSERT_EQ(left.id, EntityId{7632});
    TEST_ASSERT_EQ(left.reason, uint8_t{1});
    TEST_ASSERT_EQ(only<LeftView>(parse_one(p, opcode::LeftView, left_view_body(14254, 10))).reason, uint8_t{10});
    // A large id folds as everywhere else.
    TEST_ASSERT_EQ(only<LeftView>(parse_one(p, opcode::LeftView, left_view_body(1'000'123))).id,
                   normalize_entity_id(1'000'123));
    // No id, or no reason after it, reads as nothing.
    TEST_ASSERT(parse_one(p, opcode::LeftView, Bytes{}).empty());
    TEST_ASSERT(parse_one(p, opcode::LeftView, Bytes{0x90, 0x4a}).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{2});
}

TEST_CASE(Parser, EntityValuesHpAndSelf) {
    PacketParser p;
    const auto& mob = only<RemainingHp>(parse_one(p, opcode::RemainingHp, hp_body(18024, 98'578)));
    TEST_ASSERT_EQ(mob.id, EntityId{18024});
    TEST_ASSERT_FALSE(mob.self);
    TEST_ASSERT(mob.has_hp);
    TEST_ASSERT_EQ(mob.hp, uint64_t{98'578});
    const auto& big = only<RemainingHp>(parse_one(p, opcode::RemainingHp, hp_body(18024, 6'000'000'000ULL)));
    TEST_ASSERT_EQ(big.hp, uint64_t{6'000'000'000ULL});

    const auto& me = only<RemainingHp>(parse_one(p, opcode::RemainingHp, self_values_body(6745)));
    TEST_ASSERT_EQ(me.id, EntityId{6745});
    TEST_ASSERT(me.self);
    TEST_ASSERT_FALSE(me.has_hp);

    // Kind 3, the local player's both lists, carries their own HP.
    const auto& both = only<RemainingHp>(parse_one(p, opcode::RemainingHp, both_values_body(6745, 23'754)));
    TEST_ASSERT(both.self);
    TEST_ASSERT(both.has_hp);
    TEST_ASSERT_EQ(both.hp, uint64_t{23'754});
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});

    Bytes odd_kind = hp_body(100, 5);  // a one-byte id: the kind is byte 1
    odd_kind[1] = 0x04;
    (void)parse_one(p, opcode::RemainingHp, odd_kind);
    Bytes trailing = hp_body(100, 5);
    trailing.push_back(0x00);
    (void)parse_one(p, opcode::RemainingHp, trailing);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{2});
}

TEST_CASE(Parser, EntityValuesMaxHp) {
    // The capture's login: the local player's kind 3, one u32 value (stat 8) and one
    // u64 value, stat 7, their max HP once their gear's figures had added up.
    PacketParser p;
    const Bytes login = {0xc3, 0x12, 0x03, 0x01, 0x08, 0x85, 0x0a, 0x00, 0x00, 0x01,
                         0x07, 0x1d, 0x63, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    const auto& max = only<RemainingHp>(parse_one(p, opcode::RemainingHp, login));
    TEST_ASSERT_EQ(max.id, EntityId{2371});
    TEST_ASSERT(max.self);
    TEST_ASSERT_FALSE(max.has_hp);
    TEST_ASSERT(max.has_max_hp);
    TEST_ASSERT_EQ(max.max_hp, uint64_t{25'373});

    // Both in one record, as kind 2 and kind 3 may carry them.
    const auto& other = only<RemainingHp>(parse_one(p, opcode::RemainingHp, hp_body(2371, 21'729, 25'373)));
    TEST_ASSERT(other.has_hp && other.has_max_hp);
    TEST_ASSERT_EQ(other.hp, uint64_t{21'729});
    TEST_ASSERT_EQ(other.max_hp, uint64_t{25'373});
    const auto& both = only<RemainingHp>(parse_one(p, opcode::RemainingHp, both_values_body(2371, 6'000, 25'373)));
    TEST_ASSERT(both.self && both.has_hp && both.has_max_hp);
    TEST_ASSERT_EQ(both.max_hp, uint64_t{25'373});
    TEST_ASSERT_FALSE(only<RemainingHp>(parse_one(p, opcode::RemainingHp, hp_body(2371, 5))).has_max_hp);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

TEST_CASE(Parser, PartyRosterNames) {
    PacketParser p;
    const auto& roster = only<PartyRoster>(parse_one(p, opcode::PartyRoster, party_body({"Ariel", "Lumiel", "Zikel"})));
    TEST_ASSERT_EQ(roster.members.size(), size_t{3});
    TEST_ASSERT_EQ(roster.members[0].name, std::string("Ariel"));
    TEST_ASSERT_EQ(roster.members[2].name, std::string("Zikel"));
}

TEST_CASE(Parser, PartyScanSkipsOneLetterLookAlikes) {
    PacketParser p;
    Bytes body = party_body({"Ariel", "Lumiel"});
    // In Ariel's tail, where the scan for the next member starts, 01 'A' reads as
    // a one-letter name.
    const Bytes ariel = bytes_of("Ariel");
    const auto at = std::search(body.begin(), body.end(), ariel.begin(), ariel.end()) - body.begin();
    const auto tail = static_cast<size_t>(at) + ariel.size();
    body[tail + 15] = 0x01;
    body[tail + 16] = 'A';
    const auto& roster = only<PartyRoster>(parse_one(p, opcode::PartyRoster, body));
    TEST_ASSERT_EQ(roster.members.size(), size_t{2});
    TEST_ASSERT_EQ(roster.members[1].name, std::string("Lumiel"));
}

// One who left a group keeps an empty slot, counted as the others are.
TEST_CASE(Parser, PartySlotsLeftEmpty) {
    PacketParser p;
    Bytes body = party_body({"Ariel", "Lumiel"});
    const size_t count_at = 4 + 1 + 4 + 1 + 4 + 2 + 8 + 3;
    body[count_at] = 5;
    const auto vacant = [](uint8_t slot) {
        Bytes b(37, 0x00);
        b[1] = slot;
        b[23] = 0x04;
        return b;
    };
    const auto put = [&body](size_t at, const Bytes& b) {
        body.insert(body.begin() + static_cast<std::ptrdiff_t>(at), b.begin(), b.end());
    };
    put(body.size(), vacant(5));
    const Bytes lumiel = bytes_of("Lumiel");
    const auto at = std::search(body.begin(), body.end(), lumiel.begin(), lumiel.end()) - body.begin();
    const size_t second = static_cast<size_t>(at) - 11;
    put(second, vacant(3));
    put(second, vacant(2));
    const auto& roster = only<PartyRoster>(parse_one(p, opcode::PartyRoster, body));
    TEST_ASSERT_EQ(roster.members.size(), size_t{2});
    TEST_ASSERT_EQ(roster.members[0].name, std::string("Ariel"));
    TEST_ASSERT_EQ(roster.members[1].name, std::string("Lumiel"));
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
}

// --- Heartbeat (00 36) ---

// The parser's heartbeat is the decoder's: no flag, an 8-byte body, a time near the
// capture's. Any other 00 36 fails, and the plugins hear nothing of it.
TEST_CASE(Parser, AHeartbeatIsWhatTheDecoderCountsAsOne) {
    constexpr uint64_t kMs = 1'792'152'000'000ULL;
    const Micros ts = (kMs + 200) * kMicrosPerMilli;
    PacketParser parser;
    const auto parse = [&](uint8_t flag, const Bytes& body, Micros at) {
        Frame f;
        f.opcode = opcode::Heartbeat;
        f.flag = flag;
        f.body = body;
        f.ts = at;
        std::vector<ParsedEvent> out;
        parser.parse(f, out);
        return out;
    };
    Bytes body;
    put_le64(body, kMs);
    TEST_ASSERT_EQ(only<Heartbeat>(parse(0, body, ts)).server_ms, kMs);
    TEST_ASSERT_EQ(parser.stats().failed, uint64_t{0});

    // Flagged, longer, or a day and more from the capture's clock: not one.
    TEST_ASSERT(parse(0xF3, body, ts).empty());
    Bytes longer = body;
    put_le32(longer, 0xDEADBEEF);
    TEST_ASSERT(parse(0, longer, ts).empty());
    TEST_ASSERT(parse(0, body, ts + 2 * 86'400 * kMicrosPerSecond).empty());
    TEST_ASSERT_EQ(parser.stats().failed, uint64_t{3});
    TEST_ASSERT_EQ(parser.stats().failures_by_opcode.at(opcode::Heartbeat), uint64_t{3});
}

// --- Pong (03 36) ---

TEST_CASE(Parser, PongAsTheCaptureHasIt) {
    PacketParser p;
    const Bytes body = {0x00, 0x00, 0x6c, 0xbe, 0x6b, 0xe8, 0x03, 0x00, 0x00, 0x00,
                        0x22, 0xb3, 0x45, 0x4a, 0xa1, 0x01, 0x00, 0x00};
    const auto& pong = only<Pong>(parse_one(p, opcode::Pong, body));
    TEST_ASSERT_EQ(pong.client_ms, uint64_t{16'784'277'100});
    TEST_ASSERT_EQ(pong.server_ms, uint64_t{1'792'247'444'258});
    TEST_ASSERT_EQ(p.stats().decoded, uint64_t{1});
}

TEST_CASE(Parser, PongOfAnotherLengthFails) {
    PacketParser p;
    TEST_ASSERT(parse_one(p, opcode::Pong, Bytes{1, 2, 3, 4}).empty());
    Bytes longer = pong_body(16'784'277'100, 1'792'247'444'258);
    longer.push_back(0x00);
    TEST_ASSERT(parse_one(p, opcode::Pong, longer).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{2});
    TEST_ASSERT_EQ(p.stats().unknown, uint64_t{0});
}

// --- Casts (02 38) ---

TEST_CASE(Parser, PressedCastAsTheCaptureHasIt) {
    // The local player's Dodge, at themself: mode 02 and a position.
    PacketParser p;
    const Bytes body = {0xa0, 0x50, 0x00, 0x65, 0x1b, 0xb7, 0x00, 0x0a, 0x02, 0xa0, 0x50, 0xb4, 0x0c, 0xa6, 0xc2, 0xa2,
                        0x4d, 0x42, 0x41, 0x0f, 0x85, 0xc6, 0xc2, 0x00, 0x00, 0x00, 0x00, 0x90, 0x4e, 0x01, 0xf4, 0x03};
    const auto c = only<SkillCast>(parse_one(p, opcode::Cast, body));
    TEST_ASSERT_EQ(c.caster, EntityId{10'272});
    TEST_ASSERT_EQ(c.skill, uint32_t{12'000'101});
    TEST_ASSERT_EQ(c.target, EntityId{10'272});
    TEST_ASSERT(c.pressed);
}

TEST_CASE(Parser, MantraPulseIsNotAPress) {
    // A Chanter's Undefeated Mantra pulsing, once a second: mode 00, no position.
    PacketParser p;
    const Bytes body = {0xd9, 0x3c, 0x00, 0xd9, 0x8e, 0x15, 0x01, 0x7e, 0x00, 0xd9,
                        0x3c, 0xb1, 0x65, 0x3c, 0x43, 0x9e, 0x55, 0x01, 0x00};
    const auto c = only<SkillCast>(parse_one(p, opcode::Cast, body));
    TEST_ASSERT_EQ(c.caster, EntityId{7769});
    TEST_ASSERT_EQ(c.skill, uint32_t{18'190'041});
    TEST_ASSERT(!c.pressed);
}

TEST_CASE(Parser, CastBuilderRoundTripsAndFoldsLargeIds) {
    PacketParser p;
    const auto c = only<SkillCast>(parse_one(p, opcode::Cast, cast_body(1'234'567, 12'240'340, 2'000'001, true)));
    TEST_ASSERT_EQ(c.caster, normalize_entity_id(1'234'567));
    TEST_ASSERT_EQ(c.target, normalize_entity_id(2'000'001));
    TEST_ASSERT_EQ(c.skill, uint32_t{12'240'340});
    TEST_ASSERT(c.pressed);
    TEST_ASSERT(!only<SkillCast>(parse_one(p, opcode::Cast, cast_body(70, 12'730'001, 70, false))).pressed);
}

// --- Chain skills (18 38, 19 38) ---

TEST_CASE(Parser, ChainOfferAndItsEndAsTheCaptureHasThem) {
    // Vicious Strike offers Decisive Strike; the offer is withdrawn as it is used.
    PacketParser p;
    const Bytes offer = {0x64, 0x43, 0xb7, 0x00, 0x01, 0x74, 0x6a, 0xb7, 0x00};
    const auto o = only<ChainOffered>(parse_one(p, opcode::ChainOffered, offer));
    TEST_ASSERT_EQ(o.trigger, uint32_t{12'010'340});
    TEST_ASSERT_EQ(o.skill, uint32_t{12'020'340});
    const Bytes end = {0x01, 0x74, 0x6a, 0xb7, 0x00};
    TEST_ASSERT_EQ(only<ChainWithdrawn>(parse_one(p, opcode::ChainWithdrawn, end)).skill, uint32_t{12'020'340});
    // The builders make the same shapes.
    TEST_ASSERT(chain_offer_body(12'010'340, 12'020'340) == offer);
    TEST_ASSERT(chain_end_body(12'020'340) == end);
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{0});
    TEST_ASSERT_EQ(p.stats().unknown, uint64_t{0});
}

TEST_CASE(Parser, ChainWithNoSkillOrBytesLeftFails) {
    PacketParser p;
    TEST_ASSERT(parse_one(p, opcode::ChainWithdrawn, Bytes{0x00}).empty());  // a count of 0
    Bytes many = chain_end_body(12'020'340);
    many[0] = 5;  // more than kMaxChainSkills
    TEST_ASSERT(parse_one(p, opcode::ChainWithdrawn, many).empty());
    Bytes trailing = chain_offer_body(12'010'340, 12'020'340);
    trailing.push_back(0x00);
    TEST_ASSERT(parse_one(p, opcode::ChainOffered, trailing).empty());
    TEST_ASSERT(parse_one(p, opcode::ChainOffered, chain_offer_body(0, 12'020'340)).empty());
    TEST_ASSERT(parse_one(p, opcode::ChainOffered, chain_offer_body(12'010'340, 0)).empty());
    TEST_ASSERT(parse_one(p, opcode::ChainWithdrawn, Bytes{0x01, 0x74, 0x6a}).empty());  // cut short
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{6});
}

TEST_CASE(Parser, CastOfAnUnseenModeOrCutShortFails) {
    PacketParser p;
    Bytes odd_mode = cast_body(70, 12'240'340, 9000, true);
    odd_mode[7] = 0x01;  // caster (1 byte), the byte, skill (4), sequence: the mode
    TEST_ASSERT(parse_one(p, opcode::Cast, odd_mode).empty());
    const Bytes cut = {0xa0, 0x50, 0x00, 0x65, 0x1b, 0xb7};
    TEST_ASSERT(parse_one(p, opcode::Cast, cut).empty());
    TEST_ASSERT(parse_one(p, opcode::Cast, cast_body(70, 0, 9000, true)).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{3});
    TEST_ASSERT_EQ(p.stats().failures_by_opcode.at(opcode::Cast), uint64_t{3});
}

// --- Effects, skill uses and cooldowns (2a 38, 2b 38, 1a 92, 01 38, 47 38) ---

TEST_CASE(Parser, BuffRenewAsTheCaptureHasIt) {
    // A Chanter's Undefeated Mantra renewed on a party member: kind 0x13, so the
    // applying skill (18190041) follows the level (20).
    PacketParser p;
    const Bytes body = {0xd9, 0x3c, 0x13, 0x33, 0x7b, 0x94, 0xd7, 0x0a, 0x60, 0x09, 0x00, 0x00, 0x00,
                        0x00, 0x00, 0x00, 0xb9, 0xd1, 0x45, 0x4a, 0xa1, 0x01, 0x00, 0x00, 0xd9, 0x3c,
                        0x14, 0xd9, 0x8e, 0x15, 0x01, 0x02, 0x4b, 0x2c, 0xd5, 0xc7, 0x37, 0x4f, 0xca,
                        0xc7, 0x00, 0x90, 0xab, 0x46};
    const auto b = only<BuffApplied>(parse_one(p, opcode::BuffRenew, body));
    TEST_ASSERT_EQ(b.target, EntityId{7769});
    TEST_ASSERT_EQ(b.caster, EntityId{7769});
    TEST_ASSERT_EQ(b.instance, uint32_t{0x33});
    TEST_ASSERT_EQ(b.buff_id, uint32_t{181'900'411});
    TEST_ASSERT_EQ(b.source_skill, uint32_t{18'190'041});
    TEST_ASSERT_EQ(unsigned{b.level}, 20u);
    TEST_ASSERT_EQ(b.duration_ms, uint64_t{2400});
    TEST_ASSERT_EQ(b.expires_server_ms, uint64_t{0x01A14A45D1B9});
    TEST_ASSERT(b.renewed);
    TEST_ASSERT(!b.permanent);
    TEST_ASSERT_EQ(p.stats().decoded, uint64_t{1});
}

TEST_CASE(Parser, PermanentBuffAsTheCaptureHasIt) {
    // A login effect on the local player: 2a 38's extra 01, kind 0x11 (no skill),
    // and a duration of all ones.
    PacketParser p;
    const Bytes body = {0xc3, 0x12, 0x01, 0x11, 0x01, 0xeb, 0x2e, 0x00, 0x00, 0xff, 0xff, 0xff, 0xff,
                        0xff, 0xff, 0xff, 0xff, 0x80, 0x75, 0xd5, 0x2a, 0xbb, 0x03, 0x00, 0x00, 0xc3,
                        0x12, 0x01, 0x00, 0x30, 0x99, 0xd7, 0xc7, 0xa9, 0x64, 0xca, 0xc7, 0x00, 0x30,
                        0xab, 0x46};
    const auto b = only<BuffApplied>(parse_one(p, opcode::BuffAdd, body));
    TEST_ASSERT_EQ(b.target, EntityId{2371});
    TEST_ASSERT_EQ(b.buff_id, uint32_t{12011});
    TEST_ASSERT_EQ(b.source_skill, uint32_t{0});
    TEST_ASSERT(b.permanent);
    TEST_ASSERT_EQ(b.duration_ms, uint64_t{0});
    TEST_ASSERT_EQ(b.expires_server_ms, uint64_t{0});
    TEST_ASSERT(!b.renewed);
}

TEST_CASE(Parser, BuffBuilderRoundTrips) {
    PacketParser p;
    BuffSpec s;
    s.target = 300;
    s.caster = 70'000;  // a three-byte varint
    s.instance = 190;
    s.buff_id = 127'300'021;
    s.skill = 12'730'002;
    s.level = 9;
    s.duration_ms = 10'000;
    s.expires_server_ms = 1'792'000'010'000;
    const auto b = only<BuffApplied>(parse_one(p, opcode::BuffAdd, buff_body(s)));
    TEST_ASSERT_EQ(b.caster, EntityId{70'000});
    TEST_ASSERT_EQ(b.instance, uint32_t{190});
    TEST_ASSERT_EQ(b.source_skill, uint32_t{12'730'002});
    TEST_ASSERT_EQ(b.expires_server_ms, uint64_t{1'792'000'010'000});

    s.skill = 0;  // kind 0x11
    const auto plain = only<BuffApplied>(parse_one(p, opcode::BuffRenew, buff_body(s, true)));
    TEST_ASSERT_EQ(plain.source_skill, uint32_t{0});
    TEST_ASSERT_EQ(plain.duration_ms, uint64_t{10'000});
    TEST_ASSERT(plain.renewed);
}

TEST_CASE(Parser, BuffOfAnUnseenShapeFails) {
    PacketParser p;
    BuffSpec s;
    s.target = 300;
    s.caster = 300;
    s.buff_id = 200;
    s.duration_ms = 300;
    Bytes longer = buff_body(s);
    longer.push_back(0x00);  // a field not seen yet
    TEST_ASSERT(parse_one(p, opcode::BuffAdd, longer).empty());
    Bytes kind = buff_body(s);
    kind[3] = 0x15;  // after target (2 bytes) and the 01: a kind not seen
    TEST_ASSERT(parse_one(p, opcode::BuffAdd, kind).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{2});
    TEST_ASSERT_EQ(p.stats().failures_by_opcode.at(opcode::BuffAdd), uint64_t{2});
}

TEST_CASE(Parser, BuffRemoveSkillUseAndCooldown) {
    PacketParser p;
    const Bytes removed = {0xa3, 0x41, 0xb3, 0x93, 0xd7, 0x0a};  // as the capture has it
    const auto r = only<BuffRemoved>(parse_one(p, opcode::BuffRemove, removed));
    TEST_ASSERT_EQ(r.target, EntityId{8355});
    TEST_ASSERT_EQ(r.buff_id, uint32_t{181'900'211});

    const Bytes use = {0x00, 0x00, 0x00, 0x64, 0x1b, 0xb7, 0x00};
    TEST_ASSERT_EQ(only<SkillUsed>(parse_one(p, opcode::SkillUse, use)).skill, uint32_t{12'000'100});

    const Bytes cd = {0x01, 0x30, 0x72, 0xbc, 0x00, 0xb0, 0x9f, 0x01};
    const auto c = only<CooldownSet>(parse_one(p, opcode::CooldownSet, cd));
    TEST_ASSERT_EQ(c.skill, uint32_t{12'350'000});
    TEST_ASSERT_EQ(c.remaining_ms, uint32_t{20'400});

    Bytes two = {0x02};
    for (const auto& [skill, ms] : {std::pair{12'350'000u, 450u}, std::pair{12'300'000u, 0u}}) {
        put_le32(two, skill);
        put_varint(two, ms);
    }
    const auto both = parse_one(p, opcode::CooldownSet, two);
    TEST_ASSERT_EQ(both.size(), size_t{2});
    TEST_ASSERT_EQ(std::get<CooldownSet>(both[1].event).skill, uint32_t{12'300'000});
    TEST_ASSERT_EQ(only<CooldownSet>(parse_one(p, opcode::CooldownSet, cooldown_body(12'240'000, 1500))).remaining_ms,
                   uint32_t{1500});
    TEST_ASSERT_EQ(only<SkillUsed>(parse_one(p, opcode::SkillUse, skill_use_body(12'240'340))).skill,
                   uint32_t{12'240'340});
    TEST_ASSERT_EQ(only<BuffRemoved>(parse_one(p, opcode::BuffRemove, buff_remove_body(70'000, 3015))).target,
                   EntityId{70'000});

    const Bytes truncated = {0x01, 0x30, 0x72, 0xbc};
    TEST_ASSERT(parse_one(p, opcode::CooldownSet, truncated).empty());
    TEST_ASSERT_EQ(p.stats().failed, uint64_t{1});
}

TEST_CASE(Parser, APlayersRecordListsTheEffectsOnThem) {
    // As the captures' records list them: scrolls with no caster (kind 0x10), one
    // with the byte some entries carry before the position, a permanent mark naming
    // its caster (0x11), and a mantra naming its skill (0x13).
    constexpr uint64_t kNowMs = 1'792'152'000'000ULL;
    const Bytes list = effect_list({
        {21, 22'101'031, 600'000, kNowMs + 348'000},
        {22, 22'101'051, 600'000, kNowMs + 379'000, 0, 1, 0, true},
        {23, 20'100, 2'970'232'209, kNowMs + 2'000'000'000, 502, 10},
        {24, 181'900'311, 2'400, kNowMs + 1'800, 777, 15, 18'190'031, true},
        {25, 127'100'001, -1, 0, 502},
    });
    PacketParser p;
    const auto events =
        parse_one(p, opcode::OtherPlayer, player_body(502, "Israphel", kServer, 150'000, PlayerTrailer::Plain, kTownX,
                                                      kTownY, kTownZ, 1, false, list));
    TEST_ASSERT_EQ(events.size(), size_t{6});
    // The player first, so whoever reads the effects knows them.
    TEST_ASSERT_EQ(std::get<Identity>(events[0].event).combat_power, 150'000u);
    std::vector<BuffApplied> listed;
    for (size_t i = 1; i < events.size(); ++i) listed.push_back(std::get<BuffApplied>(events[i].event));
    for (const BuffApplied& b : listed) {
        TEST_ASSERT(b.listed);
        TEST_ASSERT_FALSE(b.renewed);
        TEST_ASSERT_EQ(b.target, EntityId{502});
    }
    TEST_ASSERT_EQ(listed[0].buff_id, 22'101'031u);
    TEST_ASSERT_EQ(listed[0].instance, 21u);
    TEST_ASSERT_EQ(listed[0].caster, EntityId{0});
    TEST_ASSERT_EQ(listed[0].duration_ms, uint64_t{600'000});
    TEST_ASSERT_EQ(listed[0].expires_server_ms, kNowMs + 348'000);
    TEST_ASSERT_EQ(listed[1].buff_id, 22'101'051u);
    TEST_ASSERT_EQ(listed[2].caster, EntityId{502});
    TEST_ASSERT_EQ(listed[2].level, uint8_t{10});
    TEST_ASSERT_EQ(listed[3].caster, EntityId{777});
    TEST_ASSERT_EQ(listed[3].source_skill, 18'190'031u);
    TEST_ASSERT_EQ(listed[3].level, uint8_t{15});
    TEST_ASSERT(listed[4].permanent);
    TEST_ASSERT_EQ(listed[4].expires_server_ms, uint64_t{0});

    // The local player's own record, entering a map, lists theirs the same way.
    const auto own = parse_one(p, opcode::OwnCharacter,
                               own_player_body(501, "Ariel", kServer, kTownX, kTownY, kTownZ, 1, false,
                                               effect_list({{20, 22'104'021, 600'000, kNowMs + 195'000}})));
    TEST_ASSERT_EQ(own.size(), size_t{2});
    TEST_ASSERT_EQ(std::get<BuffApplied>(own[1].event).target, EntityId{501});
    TEST_ASSERT_EQ(std::get<BuffApplied>(own[1].event).buff_id, 22'104'021u);
}

TEST_CASE(Parser, AListThatDoesNotHoldItsCountIsNotRead) {
    constexpr uint64_t kNowMs = 1'792'152'000'000ULL;
    Bytes list = effect_list({{21, 22'101'031, 600'000, kNowMs + 348'000}, {22, 22'101'051, 600'000, kNowMs}});
    list[0] = 3;  // a third entry that is not there
    PacketParser p;
    const auto events = parse_one(
        p, opcode::OtherPlayer,
        player_body(502, "Israphel", kServer, 150'000, PlayerTrailer::Plain, kTownX, kTownY, kTownZ, 1, false, list));
    TEST_ASSERT_EQ(events.size(), size_t{1});
    TEST_ASSERT(std::holds_alternative<Identity>(events[0].event));
}

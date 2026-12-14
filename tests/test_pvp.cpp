#include "test_framework.hpp"

#include "app/pvp_view.hpp"
#include "pipeline/pipeline.hpp"
#include "pvp/pvp_plugin.hpp"
#include "pvp/pvp_tracker.hpp"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>

using namespace aion2;
using namespace aion2::pvp;

namespace {

constexpr Micros kStart = 1'792'152'000'000'000ULL;
/// The pvp-map20 capture's cast, ids and figures, the names invented.
constexpr EntityId kMe = 11191;
constexpr EntityId kFoe = 14352;
constexpr EntityId kAlly = 7571;
constexpr EntityId kOtherFoe = 9056;
/// The Elementalist's Combustion, the local player's Templar skill, the ally's Ranger skill.
constexpr uint32_t kCombustion = 16042450;
constexpr uint32_t kTemplarSkill = 12440250;
constexpr uint32_t kOtherTemplarSkill = 12040250;
constexpr uint32_t kDrillDart = 14050450;
/// Chaotic Lower Reshanta, both factions in view.
constexpr uint32_t kMap = 20;

[[nodiscard]] Micros at(double seconds) { return kStart + from_seconds(seconds); }

/// A player of `faction`, as their record says them on map 20 or 21: the Abyss side
/// with it, which where both factions meet is the faction (the Nov 13 capture's 67
/// records).
proto::Identity player(EntityId id, const char* name, uint8_t faction) {
    proto::Identity i;
    i.id = id;
    i.name = name;
    i.server = 9;
    i.faction = faction;
    i.side = faction;
    return i;
}

/// The same record off the Abyss (an arena's): no side.
proto::Identity unsided(proto::Identity i) {
    i.side = 0;
    return i;
}

proto::Identity own(uint64_t ranking_points = 0) {
    proto::Identity i = player(kMe, "Ariel", 1);
    i.own = true;
    i.ranking_points = ranking_points;
    return i;
}

proto::Damage hit(EntityId actor, EntityId target, uint32_t skill, uint64_t amount) {
    proto::Damage d;
    d.actor = actor;
    d.target = target;
    d.skill = skill;
    d.amount = amount;
    return d;
}

proto::KillNotice notice(EntityId victim, EntityId killer, uint32_t skill, std::string name = {}) {
    proto::KillNotice k;
    k.victim = victim;
    k.killer = killer;
    k.skill = skill;
    k.killer_name = std::move(name);
    return k;
}

/// The Nov 13 Abyss capture's transformations: Guardian Lord I and II.
constexpr uint32_t kLordOne = 45003501;
constexpr uint32_t kLordTwo = 45001001;

/// A transformation on `target` put on at `seconds`, 1,200 s of it, or listed in
/// their record with `left_s` to run. The heartbeats' server clock is the capture's.
proto::BuffApplied transformation(EntityId target, uint32_t buff_id, uint32_t instance, double seconds,
                                  bool listed = false, double left_s = 1'200.0) {
    proto::BuffApplied b;
    b.target = target;
    b.caster = listed ? 0 : target;
    b.instance = instance;
    b.buff_id = buff_id;
    b.duration_ms = 1'200'000;
    b.expires_server_ms = (at(seconds) + from_seconds(left_s)) / kMicrosPerMilli;
    b.listed = listed;
    return b;
}

/// A tracker fed on one connection, the capture clock in seconds.
struct Session {
    PvpTracker t;
    uint32_t connection{2};

    void feed(proto::Event e, double seconds) {
        proto::ParsedEvent pe;
        pe.ts = at(seconds);
        pe.connection = connection;
        pe.event = std::move(e);
        t.on_event(pe);
    }
};

/// Map 20: the local player with 1,298,955 ranking points and 409,152 Abyss Points,
/// an enemy of the other faction and an ally in view.
Session open_world() {
    Session s;
    s.feed(proto::MapLoad{1, kMap}, 0);
    s.feed(own(1'298'955), 0.1);
    s.feed(proto::AbyssPoints{409'152, 3'500'000}, 0.2);
    proto::Identity foe = player(kFoe, "Zikel", 2);
    foe.combat_power = 204'221;
    foe.abyss_rank = 9;
    foe.level = 45;
    foe.item_level = 2'991;
    s.feed(foe, 1);
    s.feed(player(kAlly, "Lumiel", 1), 1);
    return s;
}

} // namespace

TEST_CASE(Pvp, ADeathNamesTheKillerAndWhatItCost) {
    Session s = open_world();
    s.feed(hit(kFoe, kMe, kCombustion, 2'294), 10);
    s.feed(hit(kFoe, kMe, kCombustion, 3'000), 11);
    proto::KillNotice k = notice(kMe, kFoe, kCombustion, "Zikel");
    k.killer_legion = "Wardens";
    s.feed(k, 12);
    s.feed(proto::RankingPoints{1'297'955}, 12);
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.deaths, 1u);
    TEST_ASSERT_EQ(snap.kills, 0u);
    TEST_ASSERT_EQ(snap.feed.size(), size_t{1});
    const PvpRecord& r = snap.feed[0];
    TEST_ASSERT(r.kind == PvpKind::Death);
    TEST_ASSERT_EQ(r.opponent.name, std::string("Zikel"));
    TEST_ASSERT_EQ(r.opponent.combat_power, 204'221u);
    TEST_ASSERT_EQ(r.opponent.abyss_rank, uint8_t{9});
    TEST_ASSERT_EQ(r.opponent.item_level, 2'991u);
    TEST_ASSERT_EQ(r.opponent.legion, std::string("Wardens"));
    TEST_ASSERT(r.opponent.cls == game::AionClass::Spiritmaster);
    TEST_ASSERT_EQ(r.skill, kCombustion);
    TEST_ASSERT_EQ(r.damage, uint64_t{5'294});
    TEST_ASSERT_EQ(r.map_id, kMap);
    // The capture's death cost 1,000; a death costs no Abyss Points.
    TEST_ASSERT(r.has_ranking_points);
    TEST_ASSERT_EQ(r.ranking_points, int64_t{-1'000});
    TEST_ASSERT_FALSE(r.has_abyss_points);
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{-1'000});
    TEST_ASSERT_EQ(snap.ranking_points, uint64_t{1'297'955});
    TEST_ASSERT_EQ(snap.damage_taken, uint64_t{5'294});
}

TEST_CASE(Pvp, AnEnemyWeHitDyingToAnAllyIsAnAssist) {
    Session s = open_world();
    s.feed(proto::SkillCast{kMe, kTemplarSkill, kFoe, true}, 300);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 4'000), 300);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 2'500), 316.5);
    // 7.2 s after the local player's last hit, an ally finishes them: the capture's.
    s.feed(notice(kFoe, kAlly, kDrillDart, "Lumiel"), 323.7);
    s.feed(proto::RankingPoints{1'304'244}, 323.7);
    s.feed(proto::AbyssPoints{412'150, 3'500'000}, 323.7);
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.assists, 1u);
    const PvpRecord& r = snap.feed.at(0);
    TEST_ASSERT(r.kind == PvpKind::Assist);
    TEST_ASSERT_EQ(r.opponent.name, std::string("Zikel"));
    TEST_ASSERT_EQ(r.damage, uint64_t{6'500});
    TEST_ASSERT_EQ(r.ranking_points, int64_t{5'289});
    TEST_ASSERT_EQ(r.abyss_points, int64_t{2'998});
    TEST_ASSERT_EQ(snap.abyss_points_gained, int64_t{2'998});
    TEST_ASSERT_EQ(snap.abyss_points, uint64_t{412'150});
    TEST_ASSERT_EQ(snap.abyss_points_cap, uint64_t{3'500'000});
    TEST_ASSERT_EQ(snap.damage_dealt, uint64_t{6'500});
}

TEST_CASE(Pvp, AnAssistNeedsAHitInItsWindow) {
    Session s = open_world();
    s.feed(hit(kMe, kFoe, kTemplarSkill, 4'000), 10);
    s.feed(notice(kFoe, kAlly, kDrillDart, "Lumiel"), 10 + to_seconds(PvpTracker::kAssistWindow) + 1);
    TEST_ASSERT(s.t.snapshot().empty());
    // An enemy no one of ours hit, killed by an ally: nothing.
    s.feed(player(kOtherFoe, "Triniel", 2), 50);
    s.feed(notice(kOtherFoe, kAlly, kDrillDart, "Lumiel"), 51);
    TEST_ASSERT(s.t.snapshot().empty());
}

TEST_CASE(Pvp, OurKillIsAKill) {
    Session s = open_world();
    s.feed(proto::SkillCast{kMe, kTemplarSkill, kFoe, true}, 10);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 9'000), 10);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 11);
    s.feed(proto::RankingPoints{1'300'000}, 11);
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.kills, 1u);
    TEST_ASSERT(snap.feed[0].kind == PvpKind::Kill);
    TEST_ASSERT_EQ(snap.feed[0].damage, uint64_t{9'000});
    TEST_ASSERT_EQ(snap.feed[0].ranking_points, int64_t{1'045});
    // They start over: their next death owes nothing to this exchange.
    s.feed(proto::Identity(player(kFoe, "Zikel", 2)), 20);
    s.feed(notice(kFoe, kAlly, kDrillDart, "Lumiel"), 21);
    TEST_ASSERT_EQ(s.t.snapshot().assists, 0u);
}

TEST_CASE(Pvp, InsideAnInstanceTheLastHitSaysWhoKilled) {
    // The arena: no killer named; the local player's last hit carried the notice's
    // skill each time. The opponent is of the same faction: an enemy by the fight.
    Session s;
    s.feed(proto::MapLoad{1, 61}, 0);
    s.feed(unsided(own()), 0.1);
    s.feed(unsided(player(227, "Nezekan", 1)), 1);
    s.feed(proto::SkillCast{kMe, kTemplarSkill, 227, true}, 5);
    s.feed(hit(kMe, 227, kTemplarSkill, 5'000), 5);
    s.feed(notice(227, 0, kTemplarSkill), 6);
    TEST_ASSERT_EQ(s.t.snapshot().kills, 1u);
    // Another skill's last hit: someone else's kill, ours an assist.
    s.feed(hit(kMe, 227, kTemplarSkill, 5'000), 30);
    s.feed(notice(227, 0, kOtherTemplarSkill), 31);
    TEST_ASSERT_EQ(s.t.snapshot().assists, 1u);
    // The opponent kills the local player: the last hit with the notice's skill.
    s.feed(proto::SkillCast{227, kOtherTemplarSkill, kMe, true}, 40);
    s.feed(hit(227, kMe, kOtherTemplarSkill, 7'000), 40);
    s.feed(notice(kMe, 0, kOtherTemplarSkill), 41);
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.deaths, 1u);
    TEST_ASSERT_EQ(snap.feed[0].opponent.name, std::string("Nezekan"));
    TEST_ASSERT_EQ(snap.feed[0].damage, uint64_t{7'000});
    // No points in the arena: nothing paired.
    TEST_ASSERT_FALSE(snap.feed[0].has_ranking_points);
    // A death long after the last hit, to no one named: none.
    s.feed(notice(kMe, 0, kOtherTemplarSkill), 60);
    TEST_ASSERT_EQ(s.t.snapshot().deaths, 1u);
}

TEST_CASE(Pvp, ARecordSaysWhetherTheOtherPlayerWasTransformed) {
    Session s = open_world();
    s.feed(proto::Heartbeat{at(1) / kMicrosPerMilli}, 1);
    // The enemy transforms in view, and kills the local player.
    s.feed(transformation(kFoe, kLordTwo, 231, 5), 5);
    s.feed(hit(kFoe, kMe, kCombustion, 3'000), 10);
    s.feed(notice(kMe, kFoe, kCombustion, "Zikel"), 11);
    PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT(snap.feed[0].kind == PvpKind::Death);
    TEST_ASSERT(snap.feed[0].opponent.transformed);
    TEST_ASSERT_EQ(snap.feed[0].opponent.transform_tier, uint8_t{2});

    // A transformed enemy killed: their HP 0 comes before the notice, and they were
    // still transformed as they fell.
    proto::Identity other = player(kOtherFoe, "Triniel", 2);
    other.combat_power = 203'643;
    other.transform_instance = 79;
    s.feed(other, 20);
    s.feed(transformation(kOtherFoe, kLordOne, 79, 20, true, 857.4), 20);
    s.feed(proto::SkillCast{kMe, kTemplarSkill, kOtherFoe, true}, 25);
    s.feed(hit(kMe, kOtherFoe, kTemplarSkill, 9'000), 25);
    proto::RemainingHp hp;
    hp.id = kOtherFoe;
    hp.has_hp = true;
    s.feed(hp, 26);
    s.feed(notice(kOtherFoe, kMe, kTemplarSkill, "Ariel"), 26.05);
    snap = s.t.snapshot();
    TEST_ASSERT(snap.feed[0].kind == PvpKind::Kill);
    TEST_ASSERT(snap.feed[0].opponent.transformed);
    TEST_ASSERT_EQ(snap.feed[0].opponent.transform_tier, uint8_t{1});
    // The record keeps it as it was: the transformation's end changes nothing.
    s.feed(proto::BuffRemoved{kFoe, kLordTwo}, 30);
    TEST_ASSERT(s.t.snapshot().feed[1].opponent.transformed);

    // Its 1a 92 ended the first enemy's: their next kill of the local player says so.
    s.feed(hit(kFoe, kMe, kCombustion, 3'000), 40);
    s.feed(notice(kMe, kFoe, kCombustion, "Zikel"), 41);
    TEST_ASSERT_FALSE(s.t.snapshot().feed[0].opponent.transformed);
    // A killer out of view, named by the notice alone: not known to be.
    s.feed(notice(kMe, 31'337, kCombustion, "Hadis"), 50);
    TEST_ASSERT_FALSE(s.t.snapshot().feed[0].opponent.transformed);
}

TEST_CASE(Pvp, InsideAnInstanceTheKillersTransformationIsTheBooksAtTheNotice) {
    Session s;
    s.feed(proto::MapLoad{1, 61}, 0);
    s.feed(unsided(own()), 0.1);
    s.feed(proto::Heartbeat{at(0.1) / kMicrosPerMilli}, 0.1);
    s.feed(unsided(player(227, "Nezekan", 1)), 1);
    // Their first hit before they transformed; the killing blow after.
    s.feed(proto::SkillCast{227, kOtherTemplarSkill, kMe, true}, 5);
    s.feed(hit(227, kMe, kOtherTemplarSkill, 7'000), 5);
    s.feed(transformation(227, kLordTwo, 14, 6), 6);
    s.feed(hit(227, kMe, kOtherTemplarSkill, 7'000), 8);
    s.feed(notice(kMe, 0, kOtherTemplarSkill), 9);
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.deaths, 1u);
    TEST_ASSERT(snap.feed[0].opponent.transformed);
    TEST_ASSERT_EQ(snap.feed[0].opponent.transform_tier, uint8_t{2});
}

TEST_CASE(Pvp, AHealOnAnAllyIsNoAssist) {
    Session s = open_world();
    // A heal is a 04 38 too; on an ally it counts for nothing.
    s.feed(hit(kMe, kAlly, kTemplarSkill, 3'000), 10);
    s.feed(notice(kAlly, kFoe, kCombustion, "Zikel"), 11);
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT(snap.empty());
    TEST_ASSERT_EQ(snap.damage_dealt, uint64_t{0});
}

TEST_CASE(Pvp, APartyMembersKillOfOneWeHitIsOurAssist) {
    Session s = open_world();
    proto::PartyRoster party;
    party.members.push_back(proto::PartyMember{"Ariel"});
    party.members.push_back(proto::PartyMember{"Lumiel"});
    s.feed(party, 2);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 10);
    s.feed(notice(kFoe, kAlly, kDrillDart, "Lumiel"), 12);
    TEST_ASSERT_EQ(s.t.snapshot().assists, 1u);
}

TEST_CASE(Pvp, ASummonsHitsAndKillsAreItsOwners) {
    Session s = open_world();
    proto::Spawn spirit;
    spirit.id = 20'001;
    spirit.kind = proto::spawn_kind::Summon;
    spirit.owner = kMe;
    s.feed(spirit, 5);
    s.feed(hit(20'001, kFoe, 16990010, 1'200), 10);
    s.feed(notice(kFoe, 20'001, 16990010), 11);
    PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.kills, 1u);
    TEST_ASSERT_EQ(snap.feed[0].damage, uint64_t{1'200});
    // The enemy's summon hitting the local player is the enemy's damage.
    s.feed(proto::Identity(player(kFoe, "Zikel", 2)), 20);
    proto::Spawn theirs = spirit;
    theirs.id = 20'002;
    theirs.owner = kFoe;
    s.feed(theirs, 21);
    s.feed(hit(20'002, kMe, 16990010, 800), 22);
    s.feed(notice(kMe, 20'002, 16990010), 23);
    snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.deaths, 1u);
    TEST_ASSERT_EQ(snap.feed[0].opponent.name, std::string("Zikel"));
    TEST_ASSERT_EQ(snap.feed[0].damage, uint64_t{800});
    TEST_ASSERT_EQ(snap.damage_taken, uint64_t{800});
}

TEST_CASE(Pvp, MonstersAndHealTicksCountForNothing) {
    Session s = open_world();
    // A monster's kill of the local player, and a monster's death.
    s.feed(notice(kMe, 30'000, 1801010), 10);
    s.feed(notice(30'001, kMe, kTemplarSkill), 11);
    // A heal tick naming the enemy as its actor (a Templar's passive).
    proto::Tick heal;
    heal.actor = kFoe;
    heal.target = kMe;
    heal.heal = true;
    heal.amount = 5'000;
    s.feed(heal, 12);
    // A damage tick from them is theirs.
    proto::Tick dot = heal;
    dot.heal = false;
    dot.amount = 300;
    s.feed(dot, 13);
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT(snap.empty());
    TEST_ASSERT_EQ(snap.damage_taken, uint64_t{300});
}

TEST_CASE(Pvp, PointsGoToTheOldestRecordWithoutThem) {
    Session s = open_world();
    // A monster's: no record, so it only moves the total.
    s.feed(proto::RankingPoints{1'298'957}, 5);
    TEST_ASSERT_EQ(s.t.snapshot().ranking_points_gained, int64_t{0});
    TEST_ASSERT_EQ(s.t.snapshot().ranking_points, uint64_t{1'298'957});
    // Two kills in one instant, their points after both.
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 10);
    s.feed(player(kOtherFoe, "Triniel", 2), 10);
    s.feed(hit(kMe, kOtherFoe, kTemplarSkill, 1'000), 10);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 11);
    s.feed(notice(kOtherFoe, kMe, kTemplarSkill, "Ariel"), 11);
    s.feed(proto::RankingPoints{1'299'057}, 11);
    s.feed(proto::RankingPoints{1'299'257}, 11.1);
    PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.feed[1].opponent.name, std::string("Zikel"));
    TEST_ASSERT_EQ(snap.feed[1].ranking_points, int64_t{100});
    TEST_ASSERT_EQ(snap.feed[0].ranking_points, int64_t{200});
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{300});
    // A change more than kPointsWindow after the last record is no record's.
    s.feed(proto::RankingPoints{1'299'300}, 13);
    TEST_ASSERT_EQ(s.t.snapshot().ranking_points_gained, int64_t{300});
}

TEST_CASE(Pvp, AChangeBeforeAnyTotalIsOfASizeNotKnown) {
    // Started mid-map: no own record has given the totals.
    Session s;
    s.feed(proto::MapLoad{1, kMap}, 0);
    s.feed(own(), 0.1);
    s.feed(player(kFoe, "Zikel", 2), 1);
    // A monster's change, with no record: the first Abyss Points, and nothing more.
    s.feed(proto::AbyssPoints{409'150, 3'500'000}, 5);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 10);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 11);
    // The kill's: the first ranking points, a second Abyss Points.
    s.feed(proto::RankingPoints{1'300'000}, 11);
    s.feed(proto::AbyssPoints{409'152, 3'500'000}, 11);
    PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_FALSE(snap.feed[0].has_ranking_points);
    TEST_ASSERT(snap.feed[0].ranking_points_unknown);
    TEST_ASSERT(snap.feed[0].has_abyss_points);
    TEST_ASSERT_EQ(snap.feed[0].abyss_points, int64_t{2});
    TEST_ASSERT_FALSE(snap.feed[0].abyss_points_unknown);
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{0});
    TEST_ASSERT(snap.has_ranking_points);
    TEST_ASSERT_EQ(snap.ranking_points, uint64_t{1'300'000});
    // A second change in the same instant is not that record's.
    s.feed(proto::RankingPoints{1'300'050}, 11.2);
    TEST_ASSERT_FALSE(s.t.snapshot().feed[0].has_ranking_points);
    // From then on, each change has a total to go from.
    s.feed(player(kOtherFoe, "Triniel", 2), 20);
    s.feed(hit(kMe, kOtherFoe, kTemplarSkill, 1'000), 30);
    s.feed(notice(kOtherFoe, kMe, kTemplarSkill, "Ariel"), 31);
    s.feed(proto::RankingPoints{1'305'339}, 31);
    snap = s.t.snapshot();
    TEST_ASSERT(snap.feed[0].has_ranking_points);
    TEST_ASSERT_EQ(snap.feed[0].ranking_points, int64_t{5'289});
    TEST_ASSERT_FALSE(snap.feed[0].ranking_points_unknown);
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{5'289});
}

TEST_CASE(Pvp, AnOwnRecordSayingOtherPointsLeavesTheNextChangeUnknown) {
    Session s = open_world();
    // A monster's: the total held is a 73 e2's.
    s.feed(proto::RankingPoints{1'298'957}, 5);
    // Another map, whose own record says the same: the next change is priced.
    s.feed(proto::MapLoad{2, 21}, 10);
    s.feed(own(1'298'957), 10.1);
    s.feed(player(kFoe, "Zikel", 2), 11);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 12);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 13);
    s.feed(proto::RankingPoints{1'300'002}, 13);
    TEST_ASSERT_EQ(s.t.snapshot().feed[0].ranking_points, int64_t{1'045});
    // Another server, whose own record says other than the total held: a figure
    // misread there and a change the game sent no 73 e2 for would look the same.
    s.connection = 3;
    s.feed(proto::MapLoad{1, kMap}, 20);
    s.feed(own(1'250'000), 20.1);
    // The total shown is the record's until a 73 e2 gives it again.
    TEST_ASSERT_EQ(s.t.snapshot().ranking_points, uint64_t{1'250'000});
    s.feed(player(kFoe, "Zikel", 2), 21);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 22);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 23);
    s.feed(proto::RankingPoints{1'301'047}, 23);
    PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.kills, 2u);
    TEST_ASSERT_FALSE(snap.feed[0].has_ranking_points);
    TEST_ASSERT(snap.feed[0].ranking_points_unknown);
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{1'045});
    TEST_ASSERT_EQ(snap.ranking_points, uint64_t{1'301'047});
    // The 73 e2 gave the total again: the next change is priced from it.
    s.feed(player(kOtherFoe, "Triniel", 2), 30);
    s.feed(hit(kMe, kOtherFoe, kTemplarSkill, 1'000), 31);
    s.feed(notice(kOtherFoe, kMe, kTemplarSkill, "Ariel"), 32);
    s.feed(proto::RankingPoints{1'302'092}, 32);
    snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.feed[0].ranking_points, int64_t{1'045});
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{2'090});
}

TEST_CASE(Pvp, AChangeNoRecordCouldMakeIsOfASizeNotKnown) {
    // A first kill after a map change showed more than +10,000,000 ranking points
    // (2026-12-13).
    Session s = open_world();
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 10);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 11);
    s.feed(proto::RankingPoints{1'298'955 + 10'500'000}, 11);
    s.feed(proto::AbyssPoints{409'152 + 1'500'000, 3'500'000}, 11);
    PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_FALSE(snap.feed[0].has_ranking_points);
    TEST_ASSERT(snap.feed[0].ranking_points_unknown);
    TEST_ASSERT_FALSE(snap.feed[0].has_abyss_points);
    TEST_ASSERT(snap.feed[0].abyss_points_unknown);
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{0});
    TEST_ASSERT_EQ(snap.abyss_points_gained, int64_t{0});
    // The total still moves: a second change in the same instant is no record's, and
    // a later one is priced from it.
    s.feed(proto::RankingPoints{1'300'000}, 11.1);
    snap = s.t.snapshot();
    TEST_ASSERT(snap.feed[0].ranking_points_unknown);
    TEST_ASSERT_EQ(snap.ranking_points, uint64_t{1'300'000});
    s.feed(player(kOtherFoe, "Triniel", 2), 20);
    s.feed(hit(kMe, kOtherFoe, kTemplarSkill, 1'000), 21);
    s.feed(notice(kOtherFoe, kMe, kTemplarSkill, "Ariel"), 22);
    s.feed(proto::RankingPoints{1'300'000 + PvpTracker::kMaxPointsChange}, 22);
    snap = s.t.snapshot();
    // Up to the bound, a change is believed.
    TEST_ASSERT_EQ(snap.feed[0].ranking_points, PvpTracker::kMaxPointsChange);
    TEST_ASSERT_EQ(snap.ranking_points_gained, PvpTracker::kMaxPointsChange);
}

TEST_CASE(Pvp, AnExchangeIsTheMapsAndTheConnections) {
    Session s = open_world();
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 10);
    // Another map: the exchange goes, and the enemy with it unless just named.
    s.feed(proto::MapLoad{2, 21}, 12);
    s.feed(player(kFoe, "Zikel", 2), 12.5);
    s.feed(notice(kFoe, kAlly, kDrillDart, "Lumiel"), 13);
    TEST_ASSERT_EQ(s.t.snapshot().assists, 0u);
    // A newer connection forgets everyone: a notice there names ids not yet seen.
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 14);
    s.connection = 3;
    s.feed(proto::MapLoad{1, kMap}, 15);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 16);
    TEST_ASSERT_EQ(s.t.snapshot().kills, 0u);
    // An older connection's notice is another map's.
    s.connection = 2;
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 17);
    TEST_ASSERT(s.t.snapshot().empty());
}

TEST_CASE(Pvp, AFightOnTheMapStartsOverWithTheNextMap) {
    Session s = open_world();
    // None yet at the start.
    TEST_ASSERT_FALSE(s.t.snapshot().fought_on_map);
    // A heal on an ally is no fight.
    s.feed(hit(kMe, kAlly, kTemplarSkill, 1'000), 5);
    TEST_ASSERT_FALSE(s.t.snapshot().fought_on_map);
    // A hit an enemy lands is.
    s.feed(hit(kFoe, kMe, kCombustion, 2'000), 10);
    TEST_ASSERT(s.t.snapshot().fought_on_map);
    // The same map again (a return to life, in the captures) is no change, nor is a
    // reset.
    s.feed(proto::MapLoad{2, kMap}, 12);
    s.t.reset(at(12.5));
    TEST_ASSERT(s.t.snapshot().fought_on_map);
    // Another map over the same connection starts it over, and a hit dealt there
    // counts.
    s.feed(proto::MapLoad{3, 21}, 20);
    TEST_ASSERT_FALSE(s.t.snapshot().fought_on_map);
    s.feed(player(kFoe, "Zikel", 2), 20.5);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 25);
    TEST_ASSERT(s.t.snapshot().fought_on_map);
    // So does a newer connection, and a record alone counts: a death to a killer
    // out of view.
    s.connection = 3;
    s.feed(proto::MapLoad{1, kMap}, 30);
    TEST_ASSERT_FALSE(s.t.snapshot().fought_on_map);
    s.feed(own(), 30.1);
    s.feed(notice(kMe, kOtherFoe, kCombustion, "Triniel"), 35);
    TEST_ASSERT_EQ(s.t.snapshot().deaths, 1u);
    TEST_ASSERT(s.t.snapshot().fought_on_map);
    // Switched off, the plugin forgets it.
    s.t.clear();
    TEST_ASSERT_FALSE(s.t.snapshot().fought_on_map);
}

TEST_CASE(Pvp, ResetStartsTheSessionOverAndKeepsTheTotals) {
    Session s = open_world();
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 10);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 11);
    s.feed(proto::RankingPoints{1'299'000}, 11);
    TEST_ASSERT_EQ(s.t.snapshot().kills, 1u);
    TEST_ASSERT_EQ(s.t.snapshot().session_start, at(0));
    s.t.reset(at(20));
    PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT(snap.empty());
    TEST_ASSERT(snap.feed.empty());
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{0});
    TEST_ASSERT_EQ(snap.damage_dealt, uint64_t{0});
    TEST_ASSERT_EQ(snap.session_start, at(20));
    // The totals and the book stay: the next change pairs, the next notice reads.
    TEST_ASSERT_EQ(snap.ranking_points, uint64_t{1'299'000});
    s.feed(proto::Identity(player(kFoe, "Zikel", 2)), 21);
    s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000), 22);
    s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), 23);
    s.feed(proto::RankingPoints{1'299'100}, 23);
    snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.kills, 1u);
    TEST_ASSERT_EQ(snap.ranking_points_gained, int64_t{100});
    TEST_ASSERT_EQ(s.t.records_made(), uint64_t{2});
}

TEST_CASE(Pvp, TheFeedKeepsTheNewest) {
    Session s = open_world();
    for (size_t i = 0; i < PvpTracker::kMaxRecords + 5; ++i) {
        const double t = 10.0 + static_cast<double>(i);
        s.feed(proto::Identity(player(kFoe, "Zikel", 2)), t);
        s.feed(hit(kMe, kFoe, kTemplarSkill, 1'000 + i), t);
        s.feed(notice(kFoe, kMe, kTemplarSkill, "Ariel"), t + 0.5);
    }
    const PvpSnapshot snap = s.t.snapshot();
    TEST_ASSERT_EQ(snap.feed.size(), PvpTracker::kMaxRecords);
    TEST_ASSERT_EQ(snap.kills, uint32_t{PvpTracker::kMaxRecords + 5});
    TEST_ASSERT_EQ(snap.feed[0].damage, uint64_t{1'000 + PvpTracker::kMaxRecords + 4});
}

TEST_CASE(Pvp, ThePipelineFeedsItOnlyWhileSwitchedOn) {
    PvpPlugin plugin;
    proto::ParsedEvent e;
    e.connection = 1;
    e.ts = at(0);
    e.event = own();
    plugin.on_event(e);
    e.event = player(kFoe, "Zikel", 2);
    plugin.on_event(e);
    e.event = hit(kMe, kFoe, kTemplarSkill, 1'000);
    plugin.on_event(e);
    e.event = notice(kFoe, kMe, kTemplarSkill, "Ariel");
    plugin.on_event(e);
    TEST_ASSERT_EQ(plugin.snapshot().kills, 1u);
    plugin.reset(at(1));
    TEST_ASSERT_EQ(plugin.snapshot().kills, 0u);
    plugin.clear();
    TEST_ASSERT_EQ(plugin.tracker().book().size(), size_t{0});

    // Off by default in the app; the pipeline's own default feeds every plugin.
    TEST_ASSERT_FALSE(aion2::plugins::PVP.enabled_by_default);
    pipeline::Pipeline live;
    TEST_ASSERT(live.plugin_switches().pvp);
    live.reset_pvp(at(2));
    TEST_ASSERT_EQ(live.snapshot(at(2)).pvp.session_start, at(2));
    aion2::plugins::PluginSwitches off = aion2::plugins::ALL_ON;
    off.pvp = false;
    live.set_plugins(off, at(3));
    TEST_ASSERT_EQ(live.snapshot(at(3)).pvp.session_start, Micros{0});
}

TEST_CASE(PvpView, FiguresReadAsTheyShould) {
    TEST_ASSERT_EQ(app::format_grouped(0), std::string("0"));
    TEST_ASSERT_EQ(app::format_grouped(999), std::string("999"));
    TEST_ASSERT_EQ(app::format_grouped(1'303'252), std::string("1,303,252"));
    TEST_ASSERT_EQ(app::format_points(5'289), std::string("+5,289"));
    TEST_ASSERT_EQ(app::format_points(-1'000), std::string("-1,000"));
    TEST_ASSERT_EQ(app::format_points(0), std::string("0"));
    TEST_ASSERT_EQ(app::format_points(std::numeric_limits<int64_t>::min()), std::string("-9,223,372,036,854,775,808"));
    TEST_ASSERT_EQ(app::format_kd(3, 1), std::string("3.00"));
    TEST_ASSERT_EQ(app::format_kd(3, 0), std::string("3.00"));  // none taken counts as one
    TEST_ASSERT_EQ(app::format_kd(1, 3), std::string("0.33"));
    TEST_ASSERT_EQ(std::string(app::pvp_kind_label(PvpKind::Assist)), std::string("ASSIST"));

    Opponent o;
    TEST_ASSERT(app::opponent_stats(o).empty());  // a killer the notice alone named
    o.item_level = 3'169;
    TEST_ASSERT_EQ(app::opponent_stats(o), std::string("3,169 GS"));
    o.combat_power = 204'221;
    TEST_ASSERT_EQ(app::opponent_stats(o), std::string("3,169 GS \xC2\xB7 204k CP"));
    o.item_level = 0;
    TEST_ASSERT_EQ(app::opponent_stats(o), std::string("204k CP"));
}

TEST_CASE(PvpView, TheLayoutCutsTheFeedAndSplitsTheDamage) {
    app::PvpSettings settings;
    PvpSnapshot s;
    app::PvpLayout layout = app::pvp_layout(s, settings);
    TEST_ASSERT(layout.empty);
    TEST_ASSERT(layout.rows.empty());
    TEST_ASSERT_NEAR(layout.dealt_share, 0.5f, 1e-6f);  // none either way: an even bar
    TEST_ASSERT(layout.points);
    TEST_ASSERT_FALSE(layout.points_column);

    // Damage alone is something: a fight under way.
    s.damage_dealt = 3'000;
    s.damage_taken = 1'000;
    layout = app::pvp_layout(s, settings);
    TEST_ASSERT_FALSE(layout.empty);
    TEST_ASSERT_NEAR(layout.dealt_share, 0.75f, 1e-6f);

    for (int i = 0; i < 6; ++i) {
        PvpRecord r;
        r.kind = PvpKind::Kill;
        r.ts = at(10.0 - i);
        r.opponent.name = "Zikel";
        s.feed.push_back(r);
    }
    s.kills = 6;
    layout = app::pvp_layout(s, settings);
    TEST_ASSERT_EQ(layout.rows.size(), static_cast<size_t>(settings.feed_rows));
    TEST_ASSERT_EQ(layout.rows.front().ts, at(10.0));  // newest first, as the feed is
    // No row drawn carries points (the arena's): no column for them.
    TEST_ASSERT_FALSE(layout.points_column);
    s.feed[1].has_abyss_points = true;
    TEST_ASSERT(app::pvp_layout(s, settings).points_column);
    // One past the rows drawn does not make one.
    s.feed[1].has_abyss_points = false;
    s.feed[5].has_ranking_points = true;
    TEST_ASSERT_FALSE(app::pvp_layout(s, settings).points_column);
    // A change of a size not known (the meter started mid-map) shows there, as "?".
    s.feed[2].ranking_points_unknown = true;
    TEST_ASSERT(app::pvp_layout(s, settings).points_column);
    s.feed[2].ranking_points_unknown = false;

    settings.show_points = false;
    s.feed[0].has_ranking_points = true;
    layout = app::pvp_layout(s, settings);
    TEST_ASSERT_FALSE(layout.points);
    TEST_ASSERT_FALSE(layout.points_column);
    settings.show_feed = false;
    settings.show_damage = false;
    layout = app::pvp_layout(s, settings);
    TEST_ASSERT(layout.rows.empty());
    TEST_ASSERT_FALSE(layout.damage);
    TEST_ASSERT_FALSE(layout.empty);
}

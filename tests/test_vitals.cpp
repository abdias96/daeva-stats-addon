#include "test_framework.hpp"
#include "wire_builder.hpp"

#include "app/vitals_view.hpp"
#include "protocol/opcodes.hpp"
#include "protocol/packet_parser.hpp"
#include "vitals/vitals_tracker.hpp"

#include <string>
#include <utility>

using namespace aion2;
using namespace aion2::vitals;
namespace wire = aion2::test::wire;

namespace {

constexpr Micros kS = kMicrosPerSecond;
constexpr Micros kStart = 1'792'152'000 * kS;
constexpr EntityId kMe = 6745;
constexpr EntityId kMob = 18024;
constexpr EntityId kOther = 18025;

/// The tracker with the local player known.
struct Fixture {
    VitalsTracker t;

    Fixture() {
        proto::Identity me;
        me.id = kMe;
        me.name = "Ariel";
        me.own = true;
        send(std::move(me), kStart);
    }
    void send(proto::Event event, Micros ts) {
        proto::ParsedEvent e;
        e.ts = ts;
        e.event = std::move(event);
        e.connection = 1;
        t.on_event(e);
    }
    void spawn(EntityId id, uint64_t hp, Micros ts) {
        proto::Spawn s;
        s.id = id;
        s.npc_code = 2'980'159;
        s.x = 300.0f;
        s.y = 400.0f;
        s.has_hp = true;
        s.cur_hp = hp;
        s.max_hp = hp;
        send(s, ts);
    }
    void hp(EntityId id, uint64_t value, Micros ts) {
        proto::RemainingHp v;
        v.id = id;
        v.has_hp = true;
        v.hp = value;
        send(v, ts);
    }
    void cast(EntityId caster, EntityId target, Micros ts) {
        proto::SkillCast c;
        c.caster = caster;
        c.target = target;
        c.skill = 11'000'000;
        c.pressed = true;
        send(c, ts);
    }
    void hit(EntityId actor, EntityId target, Micros ts) {
        proto::Damage d;
        d.actor = actor;
        d.target = target;
        d.amount = 100;
        send(d, ts);
    }
};

} // namespace

TEST_CASE(Vitals, OwnFiguresKeepWhatEachRecordSays) {
    Fixture f;
    TEST_ASSERT(f.t.snapshot(kStart).empty());
    proto::RemainingHp v;
    v.id = kMe;
    v.self = true;
    v.own_hp = 8'000;
    v.flight = 500;
    f.send(v, kStart + kS);
    VitalsSnapshot s = f.t.snapshot(kStart + kS);
    TEST_ASSERT(s.hp.known());
    // No maximum yet: no fraction, never a guess.
    TEST_ASSERT_FALSE(s.hp.fraction().has_value());
    TEST_ASSERT_FALSE(s.mp.known());

    proto::RemainingHp max;
    max.id = kMe;
    max.self = true;
    max.own_max_hp = 10'000;
    max.max_flight = 1'000;
    f.send(max, kStart + 2 * kS);
    s = f.t.snapshot(kStart + 2 * kS);
    TEST_ASSERT_NEAR(s.hp.fraction().value_or(-1.0f), 0.8f, 1e-4f);
    TEST_ASSERT_NEAR(s.flight.fraction().value_or(-1.0f), 0.5f, 1e-4f);
}

TEST_CASE(Vitals, TheTargetIsTheOneAttacked) {
    Fixture f;
    f.spawn(kMob, 1'000, kStart + kS);
    f.spawn(kOther, 2'000, kStart + kS);
    TEST_ASSERT_FALSE(f.t.snapshot(kStart + kS).target.has_value());
    f.cast(kMe, kMob, kStart + 2 * kS);
    VitalsSnapshot s = f.t.snapshot(kStart + 2 * kS);
    TEST_ASSERT(s.target.has_value());
    TEST_ASSERT_EQ(s.target->id, kMob);
    TEST_ASSERT_EQ(s.target->npc_code, uint32_t{2'980'159});
    // An area skill reaching another does not take the target over.
    f.hit(kMe, kOther, kStart + 3 * kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + 3 * kS).target->id, kMob);
    // A skill on oneself neither.
    f.cast(kMe, kMe, kStart + 4 * kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + 4 * kS).target->id, kMob);
    // Someone else's fight is not this one's.
    f.cast(777, kOther, kStart + 4 * kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + 4 * kS).target->id, kMob);
    f.cast(kMe, kOther, kStart + 5 * kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + 5 * kS).target->id, kOther);
}

TEST_CASE(Vitals, ADeadTargetStaysAMoment) {
    Fixture f;
    f.spawn(kMob, 1'000, kStart + kS);
    f.cast(kMe, kMob, kStart + kS);
    f.hp(kMob, 0, kStart + 2 * kS);
    f.t.tick(kStart + 3 * kS);
    const VitalsSnapshot s = f.t.snapshot(kStart + 3 * kS);
    TEST_ASSERT(s.target.has_value());
    TEST_ASSERT(s.target->dead);
    TEST_ASSERT_FALSE(s.target->time_left.has_value());
    f.t.tick(kStart + 2 * kS + VitalsTracker::kDeadShown);
    TEST_ASSERT_FALSE(f.t.snapshot(kStart + 6 * kS).target.has_value());
}

TEST_CASE(Vitals, TimeLeftIsTheRateItsHpFallsAt) {
    Fixture f;
    f.spawn(kMob, 100'000, kStart);
    f.cast(kMe, kMob, kStart);
    // 1,000 a second.
    for (Micros i = 1; i <= 10; ++i) {
        f.hp(kMob, 100'000 - i * 1'000, kStart + i * kS);
        if (i == 2) TEST_ASSERT_FALSE(f.t.snapshot(kStart + i * kS).target->time_left.has_value());
    }
    const auto left = f.t.snapshot(kStart + 10 * kS).target->time_left;
    TEST_ASSERT(left.has_value());
    TEST_ASSERT_NEAR(static_cast<double>(*left) / static_cast<double>(kS), 90.0, 0.5);
    // Healed: what it fell by before says nothing.
    f.hp(kMob, 100'000, kStart + 11 * kS);
    TEST_ASSERT_FALSE(f.t.snapshot(kStart + 15 * kS).target->time_left.has_value());
}

TEST_CASE(Vitals, EnemiesOnYouAreTheOnesStillFighting) {
    Fixture f;
    f.spawn(kMob, 1'000, kStart);
    f.spawn(kOther, 1'000, kStart);
    f.send(proto::TargetSet{kMob, kMe}, kStart + kS);
    f.send(proto::TargetSet{kOther, kMe}, kStart + kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + 2 * kS).targeted_by, size_t{2});
    // One keeps hitting; the other was left behind, which the server does not say.
    f.hit(kMob, kMe, kStart + 8 * kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + kS + VitalsTracker::kOnHolds).targeted_by, size_t{1});
    f.send(proto::TargetCleared{kMob}, kStart + 12 * kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + 12 * kS).targeted_by, size_t{0});
}

TEST_CASE(Vitals, WhomTheTargetIsOn) {
    Fixture f;
    f.spawn(kMob, 1'000, kStart);
    f.cast(kMe, kMob, kStart + kS);
    TEST_ASSERT_EQ(f.t.snapshot(kStart + kS).target->on, EntityId{0});
    f.send(proto::TargetSet{kMob, 777}, kStart + kS);
    TEST_ASSERT_FALSE(f.t.snapshot(kStart + kS).target->on_you);
    f.send(proto::TargetSet{kMob, kMe}, kStart + 2 * kS);
    TEST_ASSERT(f.t.snapshot(kStart + 2 * kS).target->on_you);
}

TEST_CASE(Vitals, AnotherConnectionsIdsAreForgotten) {
    Fixture f;
    f.spawn(kMob, 1'000, kStart);
    f.cast(kMe, kMob, kStart + kS);
    proto::LeftView left;
    left.id = kMob;
    f.send(left, kStart + 2 * kS);
    TEST_ASSERT_FALSE(f.t.snapshot(kStart + 2 * kS).target.has_value());
}

TEST_CASE(Vitals, ThePartysRecords) {
    Fixture f;
    f.send(proto::PartyVitals{501, 4'000, 8'000, 100, 200}, kStart + kS);
    f.send(proto::PartyVitals{kMe, 1, 2, 1, 2}, kStart + kS);
    const VitalsSnapshot s = f.t.snapshot(kStart + kS);
    TEST_ASSERT_EQ(s.party.size(), size_t{1});
    TEST_ASSERT_NEAR(s.party[0].hp.fraction().value_or(-1.0f), 0.5f, 1e-4f);
}

// A hit on the local player comes as anyone's does, without their own list.
TEST_CASE(Vitals, OwnHpFollowsHitsAndDeath) {
    Fixture f;
    proto::RemainingHp v;
    v.id = kMe;
    v.self = true;
    v.own_hp = 8'000;
    v.own_max_hp = 10'000;
    f.send(v, kStart + kS);
    f.hp(kMe, 2'500, kStart + 2 * kS);
    TEST_ASSERT_NEAR(f.t.snapshot(kStart + 2 * kS).hp.fraction().value_or(-1.0f), 0.25f, 1e-4f);
    f.hp(kMe, 0, kStart + 3 * kS);
    TEST_ASSERT_NEAR(f.t.snapshot(kStart + 3 * kS).hp.fraction().value_or(-1.0f), 0.0f, 1e-4f);
}

TEST_CASE(Vitals, OneWhoLeftThePartyOutOfViewGoes) {
    Fixture f;
    proto::Identity lumiel;
    lumiel.id = 501;
    lumiel.name = "Lumiel";
    f.send(lumiel, kStart);
    f.send(proto::PartyVitals{501, 4'000, 8'000, 100, 200}, kStart + kS);
    f.send(proto::LeftView{501}, kStart + 2 * kS);
    proto::PartyRoster roster;
    roster.members = {{"Ariel"}, {"Lumiel"}};
    f.send(roster, kStart + 3 * kS);
    VitalsSnapshot s = f.t.snapshot(kStart + 3 * kS);
    TEST_ASSERT_EQ(s.party.size(), size_t{1});
    TEST_ASSERT_EQ(s.party[0].name, std::string("Lumiel"));

    roster.members = {{"Ariel"}, {"Zikel"}};
    f.send(roster, kStart + 4 * kS);
    TEST_ASSERT(f.t.snapshot(kStart + 4 * kS).party.empty());
}

// --- The wire ---

namespace {

std::vector<proto::ParsedEvent> read(proto::PacketParser& p, uint16_t opcode, const wire::Bytes& body) {
    std::vector<proto::ParsedEvent> out;
    proto::Frame frame;
    frame.opcode = opcode;
    frame.body = body;
    frame.raw = body;
    frame.ts = kStart;
    p.parse(frame, out);
    return out;
}

} // namespace

TEST_CASE(Vitals, TheParsersRecords) {
    proto::PacketParser p;
    wire::Bytes set;
    wire::put_varint(set, kMob);
    wire::put_varint(set, kMe);
    set.push_back(0x01);
    auto events = read(p, proto::opcode::TargetSet, set);
    TEST_ASSERT_EQ(events.size(), size_t{1});
    TEST_ASSERT_EQ(std::get<proto::TargetSet>(events[0].event).npc, kMob);
    TEST_ASSERT_EQ(std::get<proto::TargetSet>(events[0].event).target, kMe);
    set.push_back(0x00);
    TEST_ASSERT(read(p, proto::opcode::TargetSet, set).empty());

    wire::Bytes cleared;
    wire::put_varint(cleared, kMob);
    events = read(p, proto::opcode::TargetCleared, cleared);
    TEST_ASSERT_EQ(std::get<proto::TargetCleared>(events[0].event).npc, kMob);

    const auto party = [](uint64_t hp, uint64_t max_hp) {
        wire::Bytes b;
        wire::put_varint(b, 501);
        wire::put_varint(b, hp);
        wire::put_varint(b, max_hp);
        wire::put_le32(b, 100);
        wire::put_le32(b, 200);
        return b;
    };
    events = read(p, proto::opcode::PartyVitals, party(4'000, 8'000));
    TEST_ASSERT_EQ(std::get<proto::PartyVitals>(events[0].event).max_hp, uint64_t{8'000});
    // More than its maximum: not what it was taken for.
    TEST_ASSERT(read(p, proto::opcode::PartyVitals, party(9'000, 8'000)).empty());
}

// --- What the overlay writes ---

TEST_CASE(Vitals, TheOverlaysFigures) {
    TEST_ASSERT_EQ(app::gauge_percent(Gauge{}), std::string("-"));
    TEST_ASSERT_EQ(app::gauge_percent(Gauge{1, 100'000}), std::string("1%"));
    TEST_ASSERT_EQ(app::gauge_percent(Gauge{99'999, 100'000}), std::string("99%"));
    TEST_ASSERT_EQ(app::gauge_percent(Gauge{0, 100}), std::string("0%"));
    TEST_ASSERT_EQ(app::gauge_percent(Gauge{100, 100}), std::string("100%"));
    TEST_ASSERT_EQ(app::distance_text(-1.0f), std::string{});
    TEST_ASSERT_EQ(app::distance_text(2.66f), std::string("2.7 m"));
    TEST_ASSERT_EQ(app::distance_text(27.4f), std::string("27 m"));

    // Empty goes by what the settings leave on.
    VitalsSnapshot v;
    app::VitalsSettings s;
    TEST_ASSERT(app::vitals_empty(v, s));
    v.hp.current = 5;
    TEST_ASSERT_FALSE(app::vitals_empty(v, s));
    s.show_own = false;
    TEST_ASSERT(app::vitals_empty(v, s));
}

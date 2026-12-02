// Hollowkeep's event rules (castle-siege.md "The event"): the hall claim, its contest and tie-break, the muster, the
// defenders' points lost and regained, the respawn defaults and the tickets. Pure rules on a plan of boxes.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <vector>

import vortex.sim;

using namespace vortex;

namespace {
    /// The dome at the origin; the curtain 40 m square round it; the hall at (10, 0, 10); 2 defenders' points, 3 attackers'.
    sim::CastleEventPlan Plan() {
        sim::CastleEventPlan p;
        p.domeCentre = {0.0f, 0.0f};
        p.domeRadius = 96.0f;
        p.curtain = {{-20.0f, -2.0f, -20.0f}, {20.0f, 20.0f, 20.0f}};
        p.hall = {{8.0f, -1.0f, 8.0f}, {12.0f, 3.0f, 12.0f}};
        p.defenders = {{{10.0f, 0.0f, 10.0f}, p.hall}, {{-10.0f, 0.0f, -10.0f}, {{-12.0f, -1.0f, -12.0f}, {-8.0f, 3.0f, -8.0f}}}};
        p.attackers = {{60.0f, 0.0f, 0.0f}, {-60.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 60.0f}};
        return p;
    }
    const glm::vec3 kHall{10.0f, 0.0f, 10.0f}, kInside{0.0f, 0.0f, 0.0f}, kOutside{50.0f, 0.0f, 0.0f};
}

TEST(CastleEvent, ASideAloneInTheHallClaimsAfterFiveSeconds) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    std::vector<sim::CastlePlayer> ps = {{1, 7, true, kHall}, {2, 9, true, kOutside}};
    uint32_t tick = 1;
    for (; tick < 300; ++tick) EXPECT_FALSE(sim::StepCastleEvent(s, plan, ps, tick).claimed);
    EXPECT_TRUE(sim::StepCastleEvent(s, plan, ps, tick).claimed);
    EXPECT_EQ(s.phase, sim::CastlePhase::Muster);
    EXPECT_EQ(s.defenders, 7u);
}

TEST(CastleEvent, AnotherSideInsideTheCurtainPausesTheClaimAndTheFirstComerWinsTheTieBreak) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    // Side 9 crossed the dome first (tick 1), side 7 later (tick 10); both stand in the hall.
    std::vector<sim::CastlePlayer> ps = {{2, 9, true, kHall}};
    sim::StepCastleEvent(s, plan, ps, 1);
    ps.push_back({1, 7, true, kHall});
    ps.push_back({3, 5, true, kInside});   // a third side inside the curtain, not in the hall
    sim::CastleStep last;
    uint32_t tick = 10;
    for (; tick < 10 + 1199; ++tick) {
        last = sim::StepCastleEvent(s, plan, ps, tick);
        ASSERT_FALSE(last.claimed) << "contested: no claim before the tie-break, tick " << tick;
    }
    last = sim::StepCastleEvent(s, plan, ps, tick);
    EXPECT_TRUE(last.claimed);
    EXPECT_TRUE(last.tieBreak);
    EXPECT_EQ(s.defenders, 9u) << "the side that came first";
    std::sort(last.moveOut.begin(), last.moveOut.end());
    EXPECT_EQ(last.moveOut, (std::vector<uint8_t>{1, 3})) << "only the others inside the curtain move out";
}

TEST(CastleEvent, TheMusterWaitsForAttackersAndGivesUpAfterTenMinutes) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    std::vector<sim::CastlePlayer> ps = {{1, 7, true, kHall}};
    uint32_t tick = 1;
    while (!sim::StepCastleEvent(s, plan, ps, tick++).claimed) {}
    for (uint32_t k = 0; k < 3000; ++k) EXPECT_FALSE(sim::StepCastleEvent(s, plan, ps, tick++).live) << "no attacker in the dome";
    ps.push_back({2, 9, true, kOutside});
    const sim::CastleStep live = sim::StepCastleEvent(s, plan, ps, tick++);
    EXPECT_TRUE(live.live) << "45 s are over and an attacker is in the dome";
    EXPECT_EQ(s.phase, sim::CastlePhase::Live);
    sim::CastleEventState idle;
    std::vector<sim::CastlePlayer> alone = {{1, 7, true, kHall}};
    tick = 1;
    while (!sim::StepCastleEvent(idle, plan, alone, tick++).claimed) {}
    bool reopened = false;
    for (uint32_t k = 0; k < 36001 && !reopened; ++k) reopened = sim::StepCastleEvent(idle, plan, alone, tick++).reopened;
    EXPECT_TRUE(reopened);
    EXPECT_EQ(idle.phase, sim::CastlePhase::Open);
    EXPECT_EQ(idle.defenders, 0u);
}

TEST(CastleEvent, ADefendersPointIsLostToAnAttackerAndRegained) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    std::vector<sim::CastlePlayer> ps = {{1, 7, true, kHall}};
    uint32_t tick = 1;
    while (!sim::StepCastleEvent(s, plan, ps, tick++).claimed) {}
    ps[0].feet = kInside;                                 // the defender leaves the hall
    ps.push_back({2, 9, true, kHall});                    // an attacker stands in it
    uint32_t lostAt = 0;
    for (uint32_t k = 0; k < 700 && lostAt == 0; ++k, ++tick)
        if (!sim::StepCastleEvent(s, plan, ps, tick).pointsChanged.empty()) lostAt = k + 1;
    EXPECT_EQ(lostAt, 600u);
    ASSERT_TRUE(s.pointLost[0]);
    EXPECT_EQ(sim::DefaultDefenderPoint(s, plan, ps, kHall), 1) << "the lost hall is no respawn";
    ps[1].feet = kOutside;
    ps[0].feet = kHall;
    for (uint32_t k = 0; k < 600; ++k) sim::StepCastleEvent(s, plan, ps, tick++);
    EXPECT_FALSE(s.pointLost[0]) << "regained after 10 s the other way";
}

TEST(CastleEvent, AttackerDefaultsSpreadASideRoundTheCastle) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    s.defenders = 7;
    // 2 living members of side 9 near A1, none near A2 and A3; a defender near A3.
    const std::vector<sim::CastlePlayer> ps = {{2, 9, true, {58.0f, 0.0f, 2.0f}}, {3, 9, true, {62.0f, 0.0f, -2.0f}}, {1, 7, true, {5.0f, 0.0f, 50.0f}}};
    EXPECT_EQ(sim::DefaultAttackerPoint(s, plan, ps, 9), 1) << "A2: none of its own near, and farther from the defender than A3";
    // Another side's player beside A2 takes it out of the defaults, and the defender beside A3 takes A3: A1 is left, crowded
    // with its own side.
    std::vector<sim::CastlePlayer> crowded = ps;
    crowded.push_back({4, 11, true, {-58.0f, 0.0f, 0.0f}});
    EXPECT_EQ(sim::DefaultAttackerPoint(s, plan, crowded, 9), 0);
    EXPECT_EQ(sim::CastleTickets(1, 2), 8);
    EXPECT_EQ(sim::CastleTickets(2, 1), 10);
}

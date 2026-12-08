// design/cleanup.md R8: the parts of the session server's state, each made and tested alone (no server, no transport).

#include <gtest/gtest.h>

#include <cstdint>

import vortex.sim;
import vortex.net;

using namespace vortex;

namespace {
    /// Every field of a run, and of its event state, away from its default.
    void Dirty(net::parts::CastleEventRun& run) {
        run.state.phase = sim::CastlePhase::Live;
        run.state.phaseTick = 900;
        run.state.defenders = 2003;
        run.state.claimSide = 2004;
        run.state.claimTicks = 40;
        run.state.contestTicks = 3;
        run.state.entryTick[2004] = 700;
        run.state.slotSide[3] = 2003;
        run.state.pointLost = {true, false};
        run.state.pointTurning = {5, 0};
        run.state.lastAttackerTick = 880;
        run.state.contest = 2;
        run.state.waiting = true;
        run.state.emptyTicks = 60;
        run.state.abandoned = true;
        run.state.inDome[3] = true;
        run.state.sideTag[2003] = 1;
        run.tickets[2004] = 12;
        run.wasDead[5] = true;
        run.spawnChoice[5] = 2;
        run.view.flags = sim::CastleEventView::kEvent;
        run.view.resetTick = 1234;
        run.view.tickets.push_back({1, 12});
        run.viewSent.defenders = 1;
        run.holdSide = 2004;
        run.escaped = 1;
        run.winnerSide = 2;
        run.sidesKept = 3;
        run.members[2004] = 2;
        run.markTo[0][5] = true;
    }
}

TEST(ServerParts, TheCastleResetLeavesEveryFieldOfTheRunAtItsDefault) {
    net::parts::CastleEvent event;
    Dirty(event.run);
    ASSERT_FALSE(event.run == net::parts::CastleEventRun{});
    // What outlives a run: the plan, the slots' joins (side ids), the compass's plan, the world server's part, the timings.
    event.plan.emplace();
    event.plan->domeRadius = 90.0f;
    event.joins[5] = 2;
    sim::SiegeCompassPlan plan;
    plan.gates.resize(4);
    event.compass.emplace(plan);
    event.compassSteps = 7;
    event.world.emplace();
    event.world->zoneId = 9;
    event.world->stats.resets = 1;

    event.ResetRun();

    EXPECT_TRUE(event.run == net::parts::CastleEventRun{});
    ASSERT_TRUE(event.plan.has_value());
    EXPECT_EQ(event.plan->domeRadius, 90.0f);
    EXPECT_EQ(event.joins[5], 2u);
    ASSERT_TRUE(event.compass.has_value());
    EXPECT_EQ(event.compass->Plan().gates.size(), 4u);
    EXPECT_EQ(event.compassSteps, 7u);
    ASSERT_TRUE(event.world.has_value());
    EXPECT_EQ(event.world->zoneId, 9u);
    EXPECT_EQ(event.world->stats.resets, 1u);
}

TEST(ServerParts, ADefaultFightStateIsAWarmupWithNoFighterSpawned) {
    const net::parts::FightState fight;
    EXPECT_EQ(fight.round.phase, sim::RoundPhase::Warmup);
    EXPECT_EQ(fight.loggedPhase, sim::RoundPhase::Warmup);
    for (const sim::FighterState& f : fight.fighters) EXPECT_FALSE(f.spawned);
    EXPECT_FALSE(fight.sessionOver);
    EXPECT_FALSE(fight.endNow);
    EXPECT_TRUE(fight.towerOps.empty());
}

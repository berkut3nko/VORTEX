// Hollowkeep's event rules (castle-siege.md "The event"): the hall claim, its contest and tie-break, the muster, the
// defenders' points lost and regained, the respawn defaults and the tickets. Pure rules on a plan of boxes.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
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

// [castle-6] The held castle box (castle-siege.md "Phases"): in Open no cast inside the curtain runs; in Muster the
// defenders build inside it and the attackers' casts there are refused; Live holds nothing; outside it nothing is held.
TEST(CastleEvent, TheHeldBoxRefusesCastsInOpenAndTheAttackersInMuster) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    EXPECT_TRUE(sim::CastleCastHeld(s, plan, 7, kInside)) << "Open: everyone";
    EXPECT_FALSE(sim::CastleCastHeld(s, plan, 7, kOutside)) << "outside the curtain";
    std::vector<sim::CastlePlayer> ps = {{1, 7, true, kHall}};
    uint32_t tick = 1;
    while (!sim::StepCastleEvent(s, plan, ps, tick++).claimed) {}
    EXPECT_FALSE(sim::CastleCastHeld(s, plan, 7, kInside)) << "Muster: the defenders build";
    EXPECT_TRUE(sim::CastleCastHeld(s, plan, 9, kInside)) << "Muster: an attacker's cast inside";
    EXPECT_FALSE(sim::CastleCastHeld(s, plan, 9, kOutside));
    s.phase = sim::CastlePhase::Live;
    EXPECT_FALSE(sim::CastleCastHeld(s, plan, 9, kInside)) << "Live: every route is open";
}

// [castle-6] The claim on the wire and on the HUD: the claimant's tag, the progress, the count of others inside.
TEST(CastleEvent, TheClaimsProgressAndContestReachTheViewAndTheHud) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    std::vector<sim::CastlePlayer> ps = {{1, 7, true, kHall}, {2, 9, true, kOutside}};
    for (uint32_t tick = 1; tick <= 120; ++tick) sim::StepCastleEvent(s, plan, ps, tick);
    sim::CastleEventView v = sim::MakeCastleEventView(s, plan, {});
    EXPECT_TRUE(v.Active());
    EXPECT_EQ(v.claimSide, sim::CastleSideTag(s, 7));
    EXPECT_EQ(v.claimTicks, 120u);
    EXPECT_EQ(v.claimNeed, 300u);
    EXPECT_EQ(v.contest, 0u);
    EXPECT_EQ(v.domeRadius, 96u);
    sim::CastleHudInput in{v};
    in.ownSide = sim::CastleSideTag(s, 9);
    sim::CastleHudText t = sim::MakeCastleHudText(in);
    EXPECT_EQ(t.banner, "CLAIMING HOLLOWKEEP 3 S");
    EXPECT_EQ(t.role, "OPEN - THE FIRST GROUP IN THE HALL DEFENDS");
    EXPECT_EQ(t.crossing, "HOLLOWKEEP - OPEN   OPEN - THE FIRST GROUP IN THE HALL DEFENDS");
    // Two players of side 9 walk inside the curtain: the claim pauses, the HUD counts them.
    ps[1].feet = kInside;
    ps.push_back({3, 9, true, kInside});
    sim::StepCastleEvent(s, plan, ps, 121);
    v = sim::MakeCastleEventView(s, plan, {});
    EXPECT_EQ(v.contest, 2u);
    EXPECT_EQ(v.claimTicks, 120u) << "a contest pauses the claim, it does not reset it";
    EXPECT_EQ(sim::MakeCastleHudText(sim::CastleHudInput{v}).banner, "CLAIM CONTESTED - 2 OTHERS INSIDE");
}

// [castle-6] The HUD's lines in Muster, Live and Ended (castle-siege.md "Entry", "Time limits and the reset").
TEST(CastleEvent, TheHudNamesThePhaseTheRoleTheTicketsAndTheResult) {
    sim::CastleEventView v;
    v.flags = sim::CastleEventView::kEvent | sim::CastleEventView::kWaiting;
    v.defenders = 1;
    sim::CastleHudInput in{v};
    in.phase = sim::RoundPhase::Muster;
    in.ownSide = 1;
    EXPECT_EQ(sim::MakeCastleHudText(in).banner, "MUSTER - WAITING FOR ATTACKERS");
    EXPECT_EQ(sim::MakeCastleHudText(in).role, "YOU DEFEND");
    v.flags = sim::CastleEventView::kEvent;
    in.phaseEndTick = 1000 + 45 * 60;
    in.serverTick = 1000;
    EXPECT_EQ(sim::MakeCastleHudText(in).banner, "MUSTER 0:45");
    in.ownSide = 2;
    EXPECT_EQ(sim::MakeCastleHudText(in).crossing, "HOLLOWKEEP - MUSTER   YOU ATTACK");
    in.phase = sim::RoundPhase::Live;
    in.phaseEndTick = 1000 + 600 * 60;
    v.tickets = {{2, 8}, {3, 6}};
    v.flags = sim::CastleEventView::kEvent | sim::CastleEventView::kAbandoned;
    const sim::CastleHudText live = sim::MakeCastleHudText(in);
    EXPECT_EQ(live.banner, "LIVE 10:00   TICKETS  YOU 8  S3 6");
    EXPECT_EQ(live.notice, "HOLLOWKEEP ABANDONED - THE HOLD NEEDS 10 S");
    in.phase = sim::RoundPhase::Ended;
    in.end = sim::RoundEnd::Held;
    in.winner = sim::kSiegeAttackers;
    v.winnerSide = 2;
    v.escaped = 1;
    v.resetTick = 1000 + 60 * 60;
    const sim::CastleHudText ended = sim::MakeCastleHudText(in);
    EXPECT_EQ(ended.result, "VICTORY - SIDE 2 HELD THE SANCTUM   1 DEFENDER ESCAPED");
    EXPECT_EQ(ended.notice, "HOLLOWKEEP RESETS IN 60 S - LEAVE THE WALLS");
    in.ownSide = 3;
    EXPECT_EQ(sim::MakeCastleHudText(in).result.rfind("DEFEAT - ", 0), 0u) << "another attacker side held it";
}

// [castle-6] The leave rule's crossing, the Abandoned rule and the hold of more than one attacker side.
TEST(CastleEvent, LeavingTheDomeAndAnAbandonedCastleAreReported) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    std::vector<sim::CastlePlayer> ps = {{1, 7, true, kHall}, {2, 9, true, kOutside}};
    uint32_t tick = 1;
    while (!sim::StepCastleEvent(s, plan, ps, tick++).claimed) {}
    while (!sim::StepCastleEvent(s, plan, ps, tick++).live) {}
    ps[1].feet = {200.0f, 0.0f, 0.0f};
    EXPECT_EQ(sim::StepCastleEvent(s, plan, ps, tick++).left, (std::vector<uint8_t>{2}));
    EXPECT_TRUE(sim::StepCastleEvent(s, plan, ps, tick++).left.empty()) << "once per crossing";
    EXPECT_EQ(sim::CastleSideOf(s, 2, 999), 9u) << "the side stays for the event";
    // The defender walks out of the curtain: 20 s later the castle is abandoned, and the hold needs 10 s.
    ps[0].feet = {30.0f, 0.0f, 0.0f};
    uint32_t changedAt = 0;
    for (uint32_t k = 1; k <= 1300 && changedAt == 0; ++k)
        if (sim::StepCastleEvent(s, plan, ps, tick++).abandonedChanged) changedAt = k;
    EXPECT_EQ(changedAt, 1200u);
    EXPECT_EQ(sim::CastleHoldTicks(s, 1800), 600u);
    ps[0].feet = kInside;
    EXPECT_TRUE(sim::StepCastleEvent(s, plan, ps, tick++).abandonedChanged) << "a defender back inside ends it";
    EXPECT_EQ(sim::CastleHoldTicks(s, 1800), 1800u);
    // Two attacker sides in the sanctum contest it; one alone holds it; a defender does not count as a side.
    const std::vector<sim::CastlePlayer> in = {{2, 9, true, kInside}, {3, 11, true, kInside}, {1, 7, true, kInside}, {4, 13, false, kInside}};
    const std::vector<bool> all = {true, true, true, true};
    EXPECT_EQ(sim::CastleSidesIn(s, in, all), (std::vector<uint32_t>{9, 11})) << "the dead player of side 13 holds nothing";
    const std::vector<bool> one = {true, false, true, false};
    EXPECT_EQ(sim::CastleSidesIn(s, in, one), (std::vector<uint32_t>{9}));
}

// [castle-6] Respawn delays (castle-siege.md "Uneven fights"), and attacker sides that hurt each other.
TEST(CastleEvent, RespawnDelaysFollowTheSidesAndAttackerSidesHurtEachOther) {
    EXPECT_EQ(sim::CastleRespawnTicks(1, 2), 120u) << "1 defender against a side of 2: 2 s";
    EXPECT_EQ(sim::CastleRespawnTicks(2, 1), 360u) << "a side of 2 against 1: 6 s";
    EXPECT_EQ(sim::CastleRespawnTicks(1, 1), 180u) << "1 v 1 v 1: 3 s";
    EXPECT_EQ(sim::CastleRespawnTicks(8, 1), 600u);
    sim::FightRules rules;
    rules.mode = sim::GameMode::Siege;
    sim::FighterState a, b, c;
    for (sim::FighterState* f : {&a, &b, &c}) {
        sim::StartLife(*f, rules, 0);
        f->team = sim::kSiegeAttackers;
    }
    a.side = 9;
    b.side = 11;
    c.side = 9;
    sim::DamageEvent hit;
    hit.target = 2;
    hit.source = 1;
    hit.amount = 10;
    hit.cause = static_cast<uint8_t>(sim::DamageCause::Blast);
    EXPECT_EQ(sim::ApplyDamage(b, 2, &a, hit, rules, 1000).dealt, 10) << "another attacker side: one team, an enemy";
    hit.target = 3;
    EXPECT_EQ(sim::ApplyDamage(c, 3, &a, hit, rules, 1000).dealt, 2) << "the own side: friendly fire's quarter, rounded down";
}

// [castle-6] Forfeit (castle-siege.md "Win conditions" 5): no defender, alive or dead, in the dome for 30 s; the attacker
// side with the most credited kills wins, then the first in the dome; with no attacker side nobody wins.
TEST(CastleEvent, NoDefenderInTheDomeForThirtySecondsIsAForfeitToTheSideWithTheMostKills) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventState s;
    std::vector<sim::CastlePlayer> ps = {{1, 7, true, kHall}, {2, 9, true, kOutside}};
    uint32_t tick = 1;
    while (!sim::StepCastleEvent(s, plan, ps, tick++).claimed) {}
    ps.push_back({3, 11, true, kOutside});   // a second attacker side, in the dome later than side 9
    while (!sim::StepCastleEvent(s, plan, ps, tick++).live) {}
    // A dead defender in the dome still counts: no forfeit.
    ps[0].alive = false;
    for (uint32_t k = 0; k < 2000; ++k) ASSERT_FALSE(sim::StepCastleEvent(s, plan, ps, tick++).forfeit);
    // The defender leaves the dome: the forfeit falls on the 1800th tick, and one coming back first resets it.
    ps[0] = {1, 7, true, {200.0f, 0.0f, 0.0f}};
    for (uint32_t k = 1; k < 1000; ++k) ASSERT_FALSE(sim::StepCastleEvent(s, plan, ps, tick++).forfeit);
    ps[0].feet = kInside;
    EXPECT_FALSE(sim::StepCastleEvent(s, plan, ps, tick++).forfeit);
    ps[0].feet = {200.0f, 0.0f, 0.0f};
    uint32_t at = 0;
    for (uint32_t k = 1; k <= 1900 && at == 0; ++k)
        if (sim::StepCastleEvent(s, plan, ps, tick++).forfeit) at = k;
    EXPECT_EQ(at, 1800u);
    // The winner: the most kills, then the first in the dome; no attacker side left: nobody.
    EXPECT_EQ(sim::CastleForfeitWinner(s, ps, {}), 9u) << "no kills: side 9 entered first";
    EXPECT_EQ(sim::CastleForfeitWinner(s, ps, {{9, 1}, {11, 2}}), 11u);
    EXPECT_EQ(sim::CastleForfeitWinner(s, ps, {{9, 2}, {11, 2}}), 9u);
    const std::vector<sim::CastlePlayer> defendersOnly = {ps[0]};
    EXPECT_EQ(sim::CastleForfeitWinner(s, defendersOnly, {}), 0u);
    // The HUD: the winner side's line, and the line with no winner.
    sim::CastleEventView v;
    v.flags = sim::CastleEventView::kEvent;
    v.defenders = 1;
    v.winnerSide = 2;
    sim::CastleHudInput in{v};
    in.phase = sim::RoundPhase::Ended;
    in.end = sim::RoundEnd::Forfeit;
    in.winner = sim::kSiegeAttackers;
    in.ownSide = 2;
    EXPECT_EQ(sim::MakeCastleHudText(in).result, "VICTORY - SIDE 2 WINS - THE DEFENDERS LEFT");
    v.winnerSide = 0;
    in.winner = sim::kDraw;
    EXPECT_EQ(sim::MakeCastleHudText(in).result, "NO WINNER - THE DEFENDERS LEFT");
}

// castle-siege.md "The guide": near an open castle the player sees where the event starts (a marker at the hall), how
// (stand in the hall), and why magic is off and when it comes back; in the hall the claim's prompt.
TEST(CastleGuide, AnOpenCastlePinsTheHallAndSaysHowToStartAndWhyMagicIsOff) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventView view;
    view.flags = sim::CastleEventView::kEvent;
    view.domeRadius = 96;
    view.claimNeed = 300;
    sim::CastleGuideInput in{view};
    in.hall = plan.hall;
    in.curtain = plan.curtain;
    in.feet = kOutside;

    const sim::CastleGuide near = sim::MakeCastleGuide(in);
    ASSERT_TRUE(near.pin);
    EXPECT_FLOAT_EQ(near.pinAt.x, 10.0f);
    EXPECT_FLOAT_EQ(near.pinAt.z, 10.0f);
    EXPECT_NE(near.pinText.find("START THE EVENT"), std::string::npos);
    ASSERT_EQ(near.hints.size(), 3u) << "in the dome: what, how, the magic";
    EXPECT_NE(near.hints[1].find("STAND IN IT FOR 5 S"), std::string::npos) << near.hints[1];
    EXPECT_NE(near.hints[2].find("NO MAGIC"), std::string::npos);
    EXPECT_TRUE(near.prompt.empty());
    EXPECT_EQ(sim::CastleHeldReason(in), "NO MAGIC INSIDE THE WALLS UNTIL A GROUP CLAIMS THE HALL");

    in.feet = {200.0f, 0.0f, 0.0f};
    const sim::CastleGuide far = sim::MakeCastleGuide(in);
    EXPECT_TRUE(far.pin) << "the marker shows from anywhere";
    EXPECT_TRUE(far.hints.empty()) << "the lines only in the dome";

    in.feet = kHall;
    const sim::CastleGuide hall = sim::MakeCastleGuide(in);
    EXPECT_FALSE(hall.pin);
    EXPECT_EQ(hall.prompt, "STAND IN THE HALL 5 S TO CLAIM HOLLOWKEEP AND DEFEND IT");
    view.claimSide = 2;
    view.claimTicks = 120;
    in.ownSide = 2;
    EXPECT_EQ(sim::MakeCastleGuide(in).prompt, "CLAIMING HOLLOWKEEP - STAY IN THE HALL 3 S");
    view.contest = 1;
    EXPECT_NE(sim::MakeCastleGuide(in).prompt.find("CLAIM CONTESTED - 1 OTHER"), std::string::npos);

    sim::CastleEventView none;
    sim::CastleGuideInput off{none};
    off.feet = kHall;
    const sim::CastleGuide nothing = sim::MakeCastleGuide(off);
    EXPECT_FALSE(nothing.pin);
    EXPECT_TRUE(nothing.hints.empty() && nothing.prompt.empty()) << "no event, no guide";
}

TEST(CastleGuide, InTheMusterAnAttackerLearnsWhenItsMagicComesBack) {
    const sim::CastleEventPlan plan = Plan();
    sim::CastleEventView view;
    view.flags = sim::CastleEventView::kEvent;
    view.domeRadius = 96;
    view.defenders = 1;
    sim::CastleGuideInput in{view};
    in.phase = sim::RoundPhase::Muster;
    in.hall = plan.hall;
    in.curtain = plan.curtain;
    in.feet = kOutside;
    in.serverTick = 1000;
    in.phaseEndTick = 1000 + 45 * 60;
    in.ownSide = 2;
    const sim::CastleGuide attacker = sim::MakeCastleGuide(in);
    EXPECT_FALSE(attacker.pin) << "the hall is claimed";
    ASSERT_GE(attacker.hints.size(), 2u);
    EXPECT_EQ(attacker.hints[1], "YOUR MAGIC INSIDE THE WALLS COMES BACK IN 45 S");
    EXPECT_EQ(sim::CastleHeldReason(in), "NO MAGIC INSIDE THE WALLS FOR 45 S - THE ATTACK STARTS THEN");
    in.ownSide = 1;
    const sim::CastleGuide defender = sim::MakeCastleGuide(in);
    ASSERT_EQ(defender.hints.size(), 2u);
    EXPECT_EQ(defender.hints[1], "THE ATTACK STARTS IN 45 S");
    in.phase = sim::RoundPhase::Live;
    EXPECT_TRUE(sim::MakeCastleGuide(in).hints.empty()) << "Live: the banner says the rest";
}

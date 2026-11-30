// [world-4] docs/design/open-world.md "Parties": the server's party rules (sim::Parties), without a server.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

import vortex.sim;

using namespace vortex;

namespace {
    const glm::dvec3 kHere(0.0, 10.0, 0.0);
    const glm::dvec3 kNear(5.0, 10.0, 0.0);
    const glm::dvec3 kFar(40.0, 10.0, 0.0);

    /// `from` invites `to` and `to` accepts at tick 10; the answer's result.
    sim::PartyResult Join(sim::Parties& p, uint8_t from, uint8_t to) {
        EXPECT_EQ(p.Invite(from, to, kHere, kNear, 10), sim::PartyResult::Ok);
        std::vector<uint8_t> changed;
        return p.Answer(to, from, true, 10, changed);
    }
}

TEST(Party, AnAcceptedInviteMakesAPartyLedByTheInviter) {
    sim::Parties p;
    EXPECT_EQ(p.Invite(1, 2, kHere, kNear, 10), sim::PartyResult::Ok);
    EXPECT_EQ(p.InviteTo(2, 10), 1);
    EXPECT_EQ(p.PartyOf(1), nullptr);   // no party until the answer
    std::vector<uint8_t> changed;
    EXPECT_EQ(p.Answer(2, 1, true, 20, changed), sim::PartyResult::Ok);
    ASSERT_NE(p.PartyOf(2), nullptr);
    EXPECT_EQ(p.PartyOf(2)->Leader(), 1);
    EXPECT_TRUE(p.SameParty(1, 2));
    EXPECT_EQ(changed, (std::vector<uint8_t>{1, 2}));
    EXPECT_EQ(p.InviteTo(2, 20), sim::kNoSlot);   // used up
}

TEST(Party, InvitesAreRefusedOutOfRangeToSelfAndWhenFull) {
    sim::Parties p;
    EXPECT_EQ(p.Invite(1, 1, kHere, kHere, 0), sim::PartyResult::Self);
    EXPECT_EQ(p.Invite(1, 2, kHere, kFar, 0), sim::PartyResult::TooFar);
    for (uint8_t s = 2; s <= 4; ++s) EXPECT_EQ(Join(p, 1, s), sim::PartyResult::Ok);
    EXPECT_EQ(p.PartyOf(1)->members.size(), sim::kMaxPartySize);
    EXPECT_EQ(p.Invite(1, 5, kHere, kNear, 10), sim::PartyResult::Full);
    EXPECT_EQ(p.Invite(1, 3, kHere, kNear, 10), sim::PartyResult::SameParty);
}

TEST(Party, AnInviteExpiresAndADeclineChangesNothing) {
    sim::Parties p;
    std::vector<uint8_t> changed;
    ASSERT_EQ(p.Invite(1, 2, kHere, kNear, 10), sim::PartyResult::Ok);
    EXPECT_EQ(p.Answer(2, 1, true, 10 + sim::kPartyInviteTicks, changed), sim::PartyResult::NoInvite);
    ASSERT_EQ(p.Invite(1, 2, kHere, kNear, 10), sim::PartyResult::Ok);
    EXPECT_EQ(p.Answer(2, 1, false, 11, changed), sim::PartyResult::Declined);
    EXPECT_EQ(p.Answer(2, 3, true, 11, changed), sim::PartyResult::NoInvite);
    EXPECT_TRUE(changed.empty());
    EXPECT_EQ(p.Count(), 0u);
}

TEST(Party, AcceptingLeavesTheOldPartyAndALeaderPassesTheLead) {
    sim::Parties p;
    ASSERT_EQ(Join(p, 1, 2), sim::PartyResult::Ok);
    ASSERT_EQ(Join(p, 1, 3), sim::PartyResult::Ok);
    ASSERT_EQ(Join(p, 5, 6), sim::PartyResult::Ok);
    // 3 moves to 5's party: 1's party keeps 1 and 2.
    ASSERT_EQ(Join(p, 5, 3), sim::PartyResult::Ok);
    EXPECT_TRUE(p.SameParty(3, 5));
    EXPECT_FALSE(p.SameParty(3, 1));
    EXPECT_EQ(p.PartyOf(1)->members, (std::vector<uint8_t>{1, 2}));
    // The leader 5 leaves: 6 joined first and leads.
    std::vector<uint8_t> changed;
    p.Leave(5, changed);
    EXPECT_EQ(p.PartyOf(3)->Leader(), 6);
    EXPECT_EQ(changed, (std::vector<uint8_t>{3, 5, 6}));
    // 2 leaves: a party of one is no party.
    changed.clear();
    p.Leave(2, changed);
    EXPECT_EQ(p.PartyOf(1), nullptr);
    EXPECT_EQ(p.Count(), 1u);
}

TEST(Party, ALeaversInvitesGo) {
    sim::Parties p;
    ASSERT_EQ(p.Invite(1, 2, kHere, kNear, 0), sim::PartyResult::Ok);
    std::vector<uint8_t> changed;
    p.Leave(1, changed);
    EXPECT_EQ(p.InviteTo(2, 1), sim::kNoSlot);
}

TEST(Party, MembersRespawnTwoMetresBesideTheLeader) {
    const glm::dvec3 leader(10.0, 5.0, -3.0);
    for (uint8_t i = 1; i < sim::kMaxPartySize; ++i)
        EXPECT_NEAR(glm::length(sim::BesideLeader(leader, i) - leader), 2.0, 1e-9);
    EXPECT_NE(sim::BesideLeader(leader, 1), sim::BesideLeader(leader, 2));
}

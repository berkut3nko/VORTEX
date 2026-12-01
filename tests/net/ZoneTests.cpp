// [world-2b] The grouping of a session server's sim zones (docs/design/open-world.md "Zones"): net::PlanZones.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

import vortex.net;

using namespace vortex;

namespace {
    net::ZoneRules Rules() { return net::ZoneRules{}; }   // lone 64, wide 96, inset 29: a wide window holds feet 38 apart

    const net::ZoneGroup* GroupOf(const std::vector<net::ZoneGroup>& plan, int32_t key) {
        for (const net::ZoneGroup& g : plan)
            for (const int32_t k : g.keys)
                if (k == key) return &g;
        return nullptr;
    }
}

// Players at the spawn share the spawn's wide zone; one that walks past the split distance gets a new lone zone, and the
// zone stays with the spawn and the player who stayed.
TEST(ZonePlan, APlayerWhoWalksAwaySplitsIntoALoneZone) {
    const std::vector<net::ZoneInfo> zones = {{1, 96}};
    std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {2, 0}, 1}, {1, {-3, 1}, 1}};
    std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 1u);
    EXPECT_EQ(plan[0].zone, 1u);
    EXPECT_EQ(plan[0].keys, (std::vector<int32_t>{net::kSpawnMember, 0, 1}));

    members[1].chunk = {21, 0};                      // within the split distance of every member: still one zone
    EXPECT_EQ(net::PlanZones(members, zones, Rules()).size(), 1u);
    members[1].chunk = {28, 0};                      // past it
    plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    const net::ZoneGroup* home = GroupOf(plan, 1);
    const net::ZoneGroup* walker = GroupOf(plan, 0);
    ASSERT_NE(home, nullptr);
    ASSERT_NE(walker, nullptr);
    EXPECT_EQ(home->zone, 1u);
    EXPECT_EQ(home->keys, (std::vector<int32_t>{net::kSpawnMember, 1}));
    EXPECT_EQ(walker->zone, 0u);                     // a new zone
    EXPECT_EQ(walker->size, 64);
    EXPECT_EQ(walker->middle, glm::ivec2(28, 0));
}

// The spawn keeps its zone even when more players leave it together (a join always lands in a loaded window): the
// leavers get a new zone, lone while one lone window holds them all, else wide. A member counted in the zone it moves to
// (its target) keeps the plan stable while that zone loads.
TEST(ZonePlan, TheSpawnKeepsItsZoneAndTheLeaversGetANewOne) {
    const std::vector<net::ZoneInfo> zones = {{1, 96}};
    std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {40, 0}, 1}, {1, {41, 2}, 1}};
    std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, net::kSpawnMember)->zone, 1u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 0u);
    EXPECT_EQ(GroupOf(plan, 0), GroupOf(plan, 1));
    EXPECT_EQ(GroupOf(plan, 0)->size, 64);           // 2 chunks apart: one lone window holds both
    members[2].chunk = {48, 2};                      // 8 chunks apart: a lone window does not
    plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, 0)->size, 96);
    // The pair moves to its new zone 2: the next plan names it.
    const std::vector<net::ZoneInfo> after = {{1, 96}, {2, 96}};
    members[1].zone = 2;
    members[2].zone = 2;
    plan = net::PlanZones(members, after, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 2u);
    EXPECT_EQ(GroupOf(plan, net::kSpawnMember)->zone, 1u);
}

// Two lone zones whose players come within the merge distance become one group: a lone zone is too small, so the group
// takes a new wide zone; with a wide zone among them, that zone takes the other's player. Hysteresis: the pair stays apart
// between the merge and the split distance.
TEST(ZonePlan, ZonesMergeWithinTheMergeDistanceOnly) {
    std::vector<net::ZoneInfo> zones = {{1, 96}, {2, 64}, {3, 64}};
    std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {300, 0}, 2}, {1, {322, 0}, 3}};
    EXPECT_EQ(net::PlanZones(members, zones, Rules()).size(), 3u);   // 22 apart: not merged yet
    members[2].chunk = {320, 0};                                     // 20 apart: merged
    std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    const net::ZoneGroup* pair = GroupOf(plan, 0);
    EXPECT_EQ(pair, GroupOf(plan, 1));
    EXPECT_EQ(pair->zone, 0u);
    EXPECT_EQ(pair->size, 96);
    EXPECT_EQ(pair->middle, glm::ivec2(310, 0));
    // Back at the spawn: the spawn's wide zone takes both.
    members[1].chunk = {15, 0};
    members[2].chunk = {-5, 3};
    plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 1u);
    EXPECT_EQ(plan[0].zone, 1u);
    EXPECT_EQ(plan[0].keys.size(), 3u);
}

// Complete linkage: a member joins a group only within reach of all of it, so a chain is never one group and no group is
// wider than the split distance (the leash never holds anyone inside a group).
TEST(ZonePlan, AChainIsNotOneGroup) {
    const std::vector<net::ZoneInfo> zones = {{1, 96}, {2, 64}};
    const std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {20, 0}, 1}, {1, {40, 0}, 2}};
    const std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 1u);
    EXPECT_EQ(GroupOf(plan, net::kSpawnMember)->zone, 1u);
    EXPECT_EQ(GroupOf(plan, 1)->zone, 2u);
}

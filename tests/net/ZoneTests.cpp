// [world-2b] The grouping of a session server's sim zones (docs/design/open-world.md "Zones"): net::PlanZones.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <vector>

import vortex.sim;
import vortex.net;

using namespace vortex;

namespace {
    net::ZoneRules Rules() { return net::ZoneRules{}; }   // lone 72, wide 96, inset 29: windows hold feet 14 and 38 apart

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
    EXPECT_EQ(walker->size, 72);
    EXPECT_EQ(walker->middle, glm::ivec2(28, 0));
}

// The owner's playtest of 2026-12-05: a member the leash would hold (ZoneMember::held) leaves its group whatever the
// distance and gets a new zone; the others keep theirs.
TEST(ZonePlan, AMemberTheLeashHoldsGetsANewZoneOfItsOwn) {
    const std::vector<net::ZoneInfo> zones = {{1, 96}, {2, 72}};
    std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {200, 0}, 2}, {1, {209, 0}, 2}};
    std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, 0), GroupOf(plan, 1));   // 9 chunks apart: one lone zone
    EXPECT_EQ(GroupOf(plan, 0)->zone, 2u);
    members[2].held = true;
    plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 3u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 2u);           // the member who stays keeps the zone
    EXPECT_EQ(GroupOf(plan, 1)->zone, 0u);           // the held one gets a new zone, centred on its feet
    EXPECT_EQ(GroupOf(plan, 1)->middle, glm::ivec2(209, 0));
    EXPECT_EQ(GroupOf(plan, 1)->size, 72);
    members[1].held = true;                          // the other way round: slot 0 held, slot 1 keeps the zone
    members[2].held = false;
    plan = net::PlanZones(members, zones, Rules());
    EXPECT_EQ(GroupOf(plan, 1)->zone, 2u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 0u);
}

// The spawn keeps its zone even when more players leave it together (a join always lands in a loaded window): the
// leavers get a new lone zone. A member counted in the zone it moves to (its target) keeps the plan stable while that
// zone loads. Away from the spawn the lone distances hold: two players who drift apart get a lone zone each.
TEST(ZonePlan, TheSpawnKeepsItsZoneAndTheLeaversGetANewOne) {
    const std::vector<net::ZoneInfo> zones = {{1, 96}};
    std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {40, 0}, 1}, {1, {41, 2}, 1}};
    std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, net::kSpawnMember)->zone, 1u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 0u);
    EXPECT_EQ(GroupOf(plan, 0), GroupOf(plan, 1));
    EXPECT_EQ(GroupOf(plan, 0)->size, 72);
    // The pair moves to its new zone 2: the next plan names it.
    const std::vector<net::ZoneInfo> after = {{1, 96}, {2, 72}};
    members[1].zone = 2;
    members[2].zone = 2;
    plan = net::PlanZones(members, after, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 2u);
    EXPECT_EQ(GroupOf(plan, net::kSpawnMember)->zone, 1u);
    // 12 chunks apart they stay together (the lone split distance); 13 apart the one with the higher slot leaves.
    members[2].chunk = {52, 2};
    EXPECT_EQ(net::PlanZones(members, after, Rules()).size(), 2u);
    members[2].chunk = {53, 2};
    plan = net::PlanZones(members, after, Rules());
    ASSERT_EQ(plan.size(), 3u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 2u);
    EXPECT_EQ(GroupOf(plan, 1)->zone, 0u);
    EXPECT_EQ(GroupOf(plan, 1)->size, 72);
}

// Two lone zones whose players come within the lone merge distance become one group in the zone that holds most of
// them (then the lower id). Hysteresis: the pair stays apart between the merge and the split distance.
TEST(ZonePlan, ZonesMergeWithinTheMergeDistanceOnly) {
    std::vector<net::ZoneInfo> zones = {{1, 96}, {2, 72}, {3, 72}};
    std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {300, 0}, 2}, {1, {310, 0}, 3}};
    EXPECT_EQ(net::PlanZones(members, zones, Rules()).size(), 3u);   // 10 apart: not merged yet
    members[2].chunk = {308, 0};                                     // 8 apart: merged
    std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    const net::ZoneGroup* pair = GroupOf(plan, 0);
    EXPECT_EQ(pair, GroupOf(plan, 1));
    EXPECT_EQ(pair->zone, 2u);
    EXPECT_EQ(pair->size, 72);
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
    const std::vector<net::ZoneInfo> zones = {{1, 96}, {2, 72}};
    const std::vector<net::ZoneMember> members = {{net::kSpawnMember, {0, 0}, 1}, {0, {20, 0}, 1}, {1, {40, 0}, 2}};
    const std::vector<net::ZoneGroup> plan = net::PlanZones(members, zones, Rules());
    ASSERT_EQ(plan.size(), 2u);
    EXPECT_EQ(GroupOf(plan, 0)->zone, 1u);
    EXPECT_EQ(GroupOf(plan, net::kSpawnMember)->zone, 1u);
    EXPECT_EQ(GroupOf(plan, 1)->zone, 2u);
}

// The view distance online: a client window wider than the zones hold takes room from every lone zone (its leash inset is
// half the widest window), so the server names the widest that keeps the world session's 12 chunks of room.
TEST(ZonePlan, TheClientWindowCapKeepsALoneZonesRoom) {
    EXPECT_EQ(net::MaxClientWindowChunks(96, 72), 48);   // the world session
    EXPECT_EQ(net::MaxClientWindowChunks(96, 80), 56);
    EXPECT_EQ(net::MaxClientWindowChunks(96, 88), 64);
    EXPECT_EQ(net::MaxClientWindowChunks(64, 56), 32);
    EXPECT_EQ(net::MaxClientWindowChunks(48, 40), 16);   // the party test's 16-chunk clients
    EXPECT_EQ(net::MaxClientWindowChunks(96, 0), 72);    // a moving server window without zones
    EXPECT_EQ(net::MaxClientWindowChunks(64, 0), 48);    // ... holds the 48-chunk clients it always held
    EXPECT_EQ(net::MaxClientWindowChunks(0, 0), 0);      // a fixed server window: no limit
    EXPECT_EQ(net::MaxClientWindowChunks(97, 73), 48);   // even
    EXPECT_EQ(net::MaxClientWindowChunks(30, 20), 2);
    EXPECT_EQ(net::MaxClientWindowChunks(512, 512), 128);
    for (const uint32_t zone : {56u, 72u, 80u, 88u, 96u}) {
        const int32_t cap = net::MaxClientWindowChunks(256, zone);
        net::ZoneRules rules;
        rules.inset = cap / 2 + 1 + sim::kServerWindowMarginChunks + 1;
        EXPECT_EQ(rules.Capacity(static_cast<int32_t>(zone)) - 2 * rules.followSlack, net::kLoneZoneRoomChunks) << "zone " << zone;
    }
}

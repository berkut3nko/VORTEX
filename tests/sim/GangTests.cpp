// engine/docs/design/enemies.md "[foe-2]: the foe framework and party scaling" and "[foe-3] and [foe-4]: the roving gang of smugglers": the foe kinds, party scaling, and the smugglers' gang
// on flat ground: each role's telegraph, its areas, the gang's cap, the flight when the leader falls, and the re-forming.
// GPU-free and network-free: what the session server and the offline game step.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <span>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;   // flat ground: top at y = 12 m
    constexpr float kGround = kGroundVoxels * kVoxel;
    constexpr float kDt = 1.0f / 60.0f;

    sim::SimulationConfig YardConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {12, 6, 12};
        config.physics.maxBodies = 256;
        config.physics.maxBodyPairs = 512;
        config.physics.maxContactConstraints = 512;
        config.physics.threads = 1;
        return config;
    }

    struct Yard {
        Yard() : simulation(YardConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone));
            if (initialized) simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        }
        sim::Simulation simulation;
        bool initialized = false;
    };

    /// Every hit, throw and zone of a run, with the tick each wind-up started per foe.
    struct GangRun {
        std::vector<std::pair<uint32_t, sim::GoblinHit>> hits;
        std::vector<sim::FoeThrow> throws;
        std::vector<sim::Zone> zones;
        std::map<uint16_t, std::vector<uint32_t>> windups;   // foe -> ticks a wind-up began
        uint32_t maxLive = 0;
    };

    void Step(sim::GoblinSet& gang, sim::GangState& state, const voxel::World& world, std::span<const sim::GoblinTarget> players, uint32_t from,
              uint32_t to, GangRun& run) {
        for (uint32_t tick = from; tick < to; ++tick) {
            std::vector<sim::GoblinAction> before;
            for (const sim::Goblin& g : gang.goblins) before.push_back(g.action);
            std::vector<sim::GoblinHit> hits;
            sim::GangEvents events;
            sim::StepGang(gang, state, world, players, tick, kDt, hits, events);
            for (const sim::GoblinHit& h : hits) run.hits.push_back({tick, h});
            run.throws.insert(run.throws.end(), events.throws.begin(), events.throws.end());
            run.zones.insert(run.zones.end(), events.zones.begin(), events.zones.end());
            for (size_t i = 0; i < gang.goblins.size(); ++i) {
                const sim::GoblinAction a = gang.goblins[i].action;
                const bool windup = a == sim::GoblinAction::ThrowWindup || a == sim::GoblinAction::NetWindup || a == sim::GoblinAction::CleaveWindup ||
                                    a == sim::GoblinAction::HornWindup;
                if (windup && before[i] != a) run.windups[gang.goblins[i].id].push_back(tick);
            }
            run.maxLive = std::max(run.maxLive, sim::LiveGangAreas(state, tick));
        }
    }

    const sim::Goblin& OfKind(const sim::GoblinSet& gang, sim::FoeKind kind) {
        return *std::find_if(gang.goblins.begin(), gang.goblins.end(), [&](const sim::Goblin& g) { return g.kind == kind; });
    }
}

TEST(Foes, KindsAndIdsFollowTheSet) {
    sim::GangState state;
    const sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 40, state);
    ASSERT_EQ(gang.goblins.size(), 6u);
    EXPECT_EQ(gang.firstId, 40);
    std::multiset<sim::FoeKind> kinds;
    for (size_t i = 0; i < gang.goblins.size(); ++i) {
        const sim::Goblin& g = gang.goblins[i];
        EXPECT_EQ(g.id, 40 + i);
        EXPECT_TRUE(sim::IsGangKind(g.kind));
        EXPECT_EQ(g.health, sim::GangDef(g.kind).health);
        EXPECT_EQ(sim::FindFoe(gang, g.id), &g);
        kinds.insert(g.kind);
    }
    EXPECT_EQ(kinds.count(sim::FoeKind::Potter), 2u);
    EXPECT_EQ(kinds.count(sim::FoeKind::Leader), 1u);
    EXPECT_EQ(sim::FindFoe(gang, 39), nullptr);
    EXPECT_EQ(sim::FindFoe(gang, 46), nullptr);
    // People, not goblins: the gang's capsule is a player's, the leader a little larger.
    EXPECT_FLOAT_EQ(sim::GoblinSize({}, OfKind(gang, sim::FoeKind::Potter)).height, sim::kGangBody.height);
    EXPECT_FLOAT_EQ(sim::GoblinSize({}, OfKind(gang, sim::FoeKind::Leader)).height, sim::kLeaderBody.height);
    // The dungeon's goblins keep their kinds.
    const voxel::GoblinHome homes[2] = {{{0.0f, kGround, 0.0f}, false}, {{2.0f, kGround, 0.0f}, true}};
    const sim::GoblinSet goblins = sim::MakeGoblins(homes, {0.0f, kGround, 0.0f});
    EXPECT_EQ(goblins.goblins[0].kind, sim::FoeKind::Goblin);
    EXPECT_EQ(goblins.goblins[1].kind, sim::FoeKind::Chief);
}

TEST(Foes, PartyScalingGrowsTheChiefOnceAtFirstSight) {
    EXPECT_EQ(sim::PartyScaledHealth(360, 1), 360);
    EXPECT_EQ(sim::PartyScaledHealth(360, 2), 630);
    EXPECT_EQ(sim::PartyScaledHealth(360, 4), 1170);
    EXPECT_EQ(sim::PartyScaledHealth(360, 9), 1170);   // x 3.25 at most
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    const voxel::GoblinHome home{{0.0f, kGround, 0.0f}, true};
    sim::GoblinSet set = sim::MakeGoblins(std::span(&home, 1), home.feet);
    const sim::GoblinTarget party[3] = {{1, {6.0f, kGround, 0.0f}, true}, {2, {6.0f, kGround, 2.0f}, true}, {3, {6.0f, kGround, -2.0f}, true}};
    std::vector<sim::GoblinHit> hits;
    for (uint32_t tick = 1; tick < 30; ++tick) sim::StepGoblins(set, yard.simulation.World(), party, tick, kDt, hits);
    EXPECT_EQ(set.goblins[0].maxHealth, sim::PartyScaledHealth(sim::GoblinRules{}.chiefHealth, 3));
    EXPECT_EQ(set.goblins[0].health, set.goblins[0].maxHealth);
    // Once per life: a fourth player later does not grow it again.
    const sim::GoblinTarget four[4] = {party[0], party[1], party[2], {4, {5.0f, kGround, 1.0f}, true}};
    for (uint32_t tick = 30; tick < 60; ++tick) sim::StepGoblins(set, yard.simulation.World(), four, tick, kDt, hits);
    EXPECT_EQ(set.goblins[0].maxHealth, sim::PartyScaledHealth(sim::GoblinRules{}.chiefHealth, 3));
    // A party that opens from beyond its sight (26 m) wakes it with a hit: it grows once it fights, as at first sight.
    const sim::GoblinTarget far[3] = {{1, {26.0f, kGround, 0.0f}, true}, {2, {26.0f, kGround, 2.0f}, true}, {3, {26.0f, kGround, -2.0f}, true}};
    sim::GoblinSet woken = sim::MakeGoblins(std::span(&home, 1), home.feet);
    sim::DamageGoblin(woken, woken.goblins[0].id, 30, 1, 1);
    for (uint32_t tick = 2; tick < 4; ++tick) sim::StepGoblins(woken, yard.simulation.World(), far, tick, kDt, hits);
    EXPECT_EQ(woken.goblins[0].maxHealth, sim::PartyScaledHealth(sim::GoblinRules{}.chiefHealth, 3));
    EXPECT_GT(woken.goblins[0].health, sim::GoblinRules{}.chiefHealth);   // the lost 30 scale with it
    // A lone player meets the chief as [foe-1] set it.
    sim::GoblinSet alone = sim::MakeGoblins(std::span(&home, 1), home.feet);
    for (uint32_t tick = 1; tick < 30; ++tick) sim::StepGoblins(alone, yard.simulation.World(), std::span(party, 1), tick, kDt, hits);
    EXPECT_EQ(alone.goblins[0].maxHealth, sim::GoblinRules{}.chiefHealth);
}

TEST(Gang, EveryAttackIsTelegraphedAndNoneHitsOver45) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    // A player 10 m off who stands: every role reaches it.
    const sim::GoblinTarget player{1, {10.0f, kGround, 0.0f}, true};
    GangRun run;
    Step(gang, state, yard.simulation.World(), std::span(&player, 1), 1, 1500, run);
    ASSERT_FALSE(run.hits.empty());
    std::set<sim::GangItem> items;
    for (const auto& [tick, h] : run.hits) {
        EXPECT_LE(h.amount, 45) << sim::ToString(h.item);   // readability rule 6: no one-shot
        EXPECT_NE(h.item, sim::GangItem::None);
        items.insert(h.item);
        // At least 0.4 s (24 ticks) between the wind-up's start and any damage of it: the cleave's own wind-up, and a
        // thrown item's wind-up and flight (checked for every throw below; a hit comes only after a landing).
        if (h.item == sim::GangItem::Cleave) {
            const std::vector<uint32_t>& starts = run.windups[h.goblin];
            auto it = std::upper_bound(starts.begin(), starts.end(), tick);
            ASSERT_NE(it, starts.begin()) << "a cleave with no wind-up before it";
            EXPECT_GE(tick - *std::prev(it), 24u);
        } else {
            EXPECT_TRUE(std::any_of(run.throws.begin(), run.throws.end(), [&](const sim::FoeThrow& t) {
                return t.foe == h.goblin && t.item == h.item && t.landTick <= tick;
            })) << sim::ToString(h.item) << " hurt before it landed";
        }
    }
    for (const sim::FoeThrow& t : run.throws) {
        const std::vector<uint32_t>& starts = run.windups[t.foe];
        auto it = std::upper_bound(starts.begin(), starts.end(), t.launchTick);
        ASSERT_NE(it, starts.begin()) << "a throw with no wind-up before it";
        EXPECT_GE(t.landTick - *std::prev(it), 24u);
    }
    // The ranged roles' areas reached the player: fire, caltrops and the keg; the leader came and cleaved.
    EXPECT_TRUE(items.contains(sim::GangItem::FirePot));
    EXPECT_TRUE(items.contains(sim::GangItem::Cleave));
    EXPECT_TRUE(items.contains(sim::GangItem::Keg));
    // Every throw flies 0.6-1.2 s and lands within the row's reach.
    std::set<sim::GangItem> thrown;
    for (const sim::FoeThrow& t : run.throws) {
        EXPECT_GE(t.landTick - t.launchTick, 36u);
        EXPECT_LE(t.landTick - t.launchTick, 72u);
        thrown.insert(t.item);
    }
    EXPECT_TRUE(thrown.contains(sim::GangItem::Smoke));
    EXPECT_TRUE(thrown.contains(sim::GangItem::Net));
    // At most three areas at once, the cap held some back.
    EXPECT_LE(run.maxLive, 3u);
    EXPECT_GT(state.capped, 0u);
    // Root, Chill and Shove reach the player as zones issued at least the zone lead (24 ticks) before they act.
    std::set<sim::ZoneKind> kinds;
    for (const sim::Zone& z : run.zones) kinds.insert(z.kind);
    EXPECT_TRUE(kinds.contains(sim::ZoneKind::Root));
    EXPECT_TRUE(kinds.contains(sim::ZoneKind::Chill));
    EXPECT_TRUE(kinds.contains(sim::ZoneKind::Shove));
    EXPECT_GE(state.horns, 1u);
}

TEST(Gang, ZonesStartAtLeastTheLeadAfterTheyAreIssued) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    const sim::GoblinTarget player{1, {9.0f, kGround, 3.0f}, true};
    for (uint32_t tick = 1; tick < 1200; ++tick) {
        std::vector<sim::GoblinHit> hits;
        sim::GangEvents events;
        sim::StepGang(gang, state, yard.simulation.World(), std::span(&player, 1), tick, kDt, hits, events);
        for (const sim::Zone& z : events.zones) EXPECT_GE(z.startTick, tick + 24u) << static_cast<int>(z.kind);
        for (const sim::FoeThrow& t : events.throws) EXPECT_EQ(t.launchTick, tick);
    }
}

TEST(Gang, AThrowerKilledInItsWindupNeverThrows) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    const sim::GoblinTarget player{1, {11.0f, kGround, 0.0f}, true};
    const uint16_t potter = OfKind(gang, sim::FoeKind::Potter).id;
    GangRun run;
    uint32_t tick = 1;
    for (; tick < 900 && sim::FindFoe(gang, potter)->action != sim::GoblinAction::ThrowWindup; ++tick)
        Step(gang, state, yard.simulation.World(), std::span(&player, 1), tick, tick + 1, run);
    ASSERT_EQ(sim::FindFoe(gang, potter)->action, sim::GoblinAction::ThrowWindup);
    const size_t thrownBefore = std::count_if(run.throws.begin(), run.throws.end(), [&](const sim::FoeThrow& t) { return t.foe == potter; });
    EXPECT_TRUE(sim::DamageGoblin(gang, potter, 999, 1, tick));
    Step(gang, state, yard.simulation.World(), std::span(&player, 1), tick, tick + 120, run);
    EXPECT_EQ(std::count_if(run.throws.begin(), run.throws.end(), [&](const sim::FoeThrow& t) { return t.foe == potter; }), thrownBefore);
}

TEST(Gang, TheLeaderFallsAndTheOthersFleeThenReformAtCamp) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    const sim::GoblinTarget player{1, {8.0f, kGround, 0.0f}, true};
    GangRun run;
    Step(gang, state, yard.simulation.World(), std::span(&player, 1), 1, 120, run);
    const uint16_t leader = OfKind(gang, sim::FoeKind::Leader).id;
    EXPECT_TRUE(sim::DamageGoblin(gang, leader, 9999, 1, 120));
    Step(gang, state, yard.simulation.World(), std::span(&player, 1), 120, 122, run);
    EXPECT_TRUE(state.leaderDown);
    EXPECT_EQ(state.fled, 5u);
    std::vector<float> before;
    for (const sim::Goblin& g : gang.goblins)
        if (g.kind != sim::FoeKind::Leader) {
            EXPECT_EQ(g.state, sim::GoblinState::Flee);
            EXPECT_EQ(g.action, sim::GoblinAction::None);
            before.push_back(glm::length(g.feet - player.feet));
        }
    Step(gang, state, yard.simulation.World(), std::span(&player, 1), 122, 200, run);
    size_t i = 0;
    for (const sim::Goblin& g : gang.goblins)
        if (g.kind != sim::FoeKind::Leader) EXPECT_GT(glm::length(g.feet - player.feet), before[i++]) << "it runs away";
    // Nobody near for 600 s: the gang re-forms at camp, every member whole.
    const sim::GoblinTarget far{1, {400.0f, kGround, 0.0f}, true};
    const sim::GangRules rules;
    Step(gang, state, yard.simulation.World(), std::span(&far, 1), 200, 200 + rules.respawnTicks + 2, run);
    EXPECT_EQ(state.respawns, 1u);
    EXPECT_FALSE(state.leaderDown);
    for (const sim::Goblin& g : gang.goblins) {
        EXPECT_EQ(g.state, sim::GoblinState::Idle);
        EXPECT_EQ(g.health, sim::GangDef(g.kind).health);
        EXPECT_EQ(g.feet, g.home);
    }
}

TEST(Gang, AreasHurtOnlyWhoStandsInThemAndTheKegWaitsForItsFuse) {
    sim::FoeThrow pot;
    pot.item = sim::GangItem::FirePot;
    pot.to = {0.0f, kGround, 0.0f};
    EXPECT_EQ(sim::GangLandingDamage(pot, pot.to), 25);
    EXPECT_EQ(sim::GangLandingDamage(pot, pot.to + glm::vec3(2.6f, 0.0f, 0.0f)), 0);
    EXPECT_GT(sim::GangLandingDamage(pot, pot.to + glm::vec3(2.4f, 0.0f, 0.0f)), 7);
    EXPECT_EQ(sim::GangLandingDamage(pot, pot.to + glm::vec3(0.0f, 3.0f, 0.0f)), 0);
    sim::FoeThrow smoke = pot;
    smoke.item = sim::GangItem::Smoke;
    EXPECT_EQ(sim::GangLandingDamage(smoke, smoke.to), 0);   // the smoke blinds, it does not hurt
    EXPECT_TRUE(sim::InsideGangArea(smoke, smoke.to + glm::vec3(3.5f, 0.0f, 0.0f)));
    // A keg on its own: it lands, burns its fuse, then blows 45 at the centre.
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    for (sim::Goblin& g : gang.goblins) g.state = sim::GoblinState::Dead;   // no member acts; the keg is already thrown
    sim::FoeThrow keg;
    keg.foe = 6;
    keg.item = sim::GangItem::Keg;
    keg.to = {20.0f, kGround, 0.0f};
    keg.launchTick = 10;
    keg.landTick = 50;
    keg.lifeTicks = 180;
    state.areas.push_back({keg, false, false});
    const sim::GoblinTarget players[2] = {{1, keg.to, true}, {2, keg.to + glm::vec3(5.0f, 0.0f, 0.0f), true}};
    GangRun run;
    Step(gang, state, yard.simulation.World(), players, 11, 229, run);
    EXPECT_TRUE(run.hits.empty());
    Step(gang, state, yard.simulation.World(), players, 229, 240, run);
    ASSERT_EQ(run.hits.size(), 1u);
    EXPECT_EQ(run.hits[0].first, 230u);
    EXPECT_EQ(run.hits[0].second.player, 1);
    EXPECT_EQ(run.hits[0].second.amount, 45);
    EXPECT_EQ(state.kegs, 1u);
    EXPECT_TRUE(state.areas.empty());
}

TEST(Gang, TheSameRunTwiceIsTheSame) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    const sim::GoblinTarget players[2] = {{1, {9.0f, kGround, 2.0f}, true}, {2, {-7.0f, kGround, 6.0f}, true}};
    GangRun a, b;
    for (GangRun* run : {&a, &b}) {
        sim::GangState state;
        sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
        Step(gang, state, yard.simulation.World(), players, 1, 900, *run);
    }
    ASSERT_EQ(a.throws.size(), b.throws.size());
    EXPECT_EQ(a.throws, b.throws);
    ASSERT_EQ(a.hits.size(), b.hits.size());
    for (size_t i = 0; i < a.hits.size(); ++i) EXPECT_EQ(a.hits[i].second.amount, b.hits[i].second.amount);
}

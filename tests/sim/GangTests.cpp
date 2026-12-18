// engine/docs/design/enemies.md "[foe-2]: the foe framework and party scaling" and "[foe-3] and [foe-4]: the roving gang of smugglers": the foe kinds, party scaling, and the smugglers' gang
// on flat ground: each role's telegraph, its areas, the gang's cap, the flight when the leader falls, and the re-forming.
// GPU-free and network-free: what the session server and the offline game step.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <utility>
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
    keg.from = keg.to + glm::vec3(0.0f, 1.5f, 0.0f);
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

// --- [foe-7] the counters (enemies.md "[foe-7]: the counters"): real casts at real items ------------------------------

namespace {
    /// One player with every spell against a gang that stands still far away (only the item under test acts), wired as the
    /// server and the offline game wire it.
    struct Duel {
        Yard yard;
        sim::GangState state;
        sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, -30.0f}, 1001, state);
        sim::SpellTable table = sim::BuildSpellTable(kVoxel);
        sim::CastContext ctx;
        glm::vec3 feet{0.0f, kGround, 8.0f};
        GangRun run;
        std::vector<sim::GangHurt> hurt;
        std::vector<std::pair<uint16_t, uint32_t>> cancels;

        Duel() {
            for (sim::Goblin& g : gang.goblins) g.state = sim::GoblinState::Dead;
            state.leaderDown = true;   // a member a test wakes does not flee
            ctx.walls = sim::WindowWalls(yard.simulation.World());
        }
        uint32_t Tick() const { return yard.simulation.Tick(); }

        uint16_t Put(sim::GangItem item, const glm::vec3& from, const glm::vec3& to, uint32_t flight, uint16_t life) {
            sim::FoeThrow t;
            t.foe = 1006;
            t.item = item;
            t.from = from;
            t.to = to;
            t.launchTick = Tick();
            t.landTick = Tick() + flight;
            t.lifeTicks = life;
            t.id = static_cast<uint16_t>(sim::kGangItemFirstId + state.nextItem++);
            state.areas.push_back({t, false, false});
            return t.id;
        }
        sim::CastSpellResult Cast(sim::SpellId spell, const glm::vec3& at) {
            sim::SpellCast cast;
            cast.player = 1;
            cast.team = 1;
            cast.spell = spell;
            cast.inputTick = Tick();
            cast.eye = glm::dvec3(feet) + glm::dvec3(0.0, ctx.tuning.eyeHeight, 0.0);
            cast.dir = glm::normalize(at - glm::vec3(cast.eye));
            const std::vector<sim::SpellStopper> stoppers = sim::GangItemStoppers(state, table, cast, Tick());
            cast.stoppers = stoppers;
            const std::vector<sim::SpellTarget> targets = {sim::SpellTarget{1, 1, feet}};
            const sim::CastSpellResult r = sim::CastSpell(yard.simulation, table, cast, ctx, targets);
            EXPECT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
            sim::NoteGangStop(state, r, spell, 1);
            for (const sim::SpellDamage& d : r.damage) sim::NoteGangDamage(state, d, Tick());
            return r;
        }
        void Run(uint32_t ticks) {
            const std::vector<sim::SpellTarget> targets = {sim::SpellTarget{1, 1, feet}};
            const sim::GoblinTarget player{1, feet, true};
            for (uint32_t i = 0; i < ticks; ++i) {
                yard.simulation.StepPhysics();
                const uint32_t tick = Tick();
                const sim::ScheduledResult s = sim::RunScheduled(yard.simulation, table, ctx, tick, targets, sim::GangKegTargets(state, tick));
                for (const sim::SpellDamage& d : s.damage) sim::NoteGangDamage(state, d, tick);
                sim::NoteGangZones(state, ctx, yard.simulation.Zones(), kVoxel, tick);
                std::vector<sim::GoblinHit> hits;
                sim::GangEvents events;
                sim::StepGang(gang, state, yard.simulation.World(), std::span(&player, 1), tick, kDt, hits, events);
                for (const sim::GoblinHit& h : hits) run.hits.push_back({tick, h});
                run.throws.insert(run.throws.end(), events.throws.begin(), events.throws.end());
                run.zones.insert(run.zones.end(), events.zones.begin(), events.zones.end());
                hurt.insert(hurt.end(), events.hurt.begin(), events.hurt.end());
                cancels.insert(cancels.end(), events.cancels.begin(), events.cancels.end());
            }
        }
        uint32_t Fate(sim::ThrowFate f) const { return state.fates[static_cast<size_t>(f)]; }
    };
}

TEST(GangCounters, FrostDousesTheKegAndItNeverBlows) {
    for (const sim::SpellId spell : {sim::kFlashFreeze, sim::kShatterSpike}) {
        Duel d;
        ASSERT_TRUE(d.yard.initialized);
        const glm::vec3 keg(0.0f, kGround, 5.5f);   // 2.5 m from the player: inside the blast
        const uint16_t id = d.Put(sim::GangItem::Keg, keg, keg, 1, 180);
        d.Run(2);
        d.Cast(spell, keg + glm::vec3(0.0f, 0.4f, 0.0f));
        d.Run(260);
        EXPECT_EQ(d.Fate(sim::ThrowFate::Doused), 1u) << static_cast<int>(spell);
        EXPECT_EQ(d.state.kegs, 0u);
        EXPECT_TRUE(d.run.hits.empty());
        ASSERT_EQ(d.run.throws.size(), 1u);   // the change goes to the clients once, as the same item
        EXPECT_EQ(d.run.throws[0].id, id);
        EXPECT_TRUE(d.state.areas.empty());
    }
}

TEST(GangCounters, AFireballSetsTheKegOffWhereItIsAndItHurtsTheGang) {
    Duel d;
    ASSERT_TRUE(d.yard.initialized);
    const glm::vec3 keg(0.0f, kGround, -6.0f);
    d.Put(sim::GangItem::Keg, keg, keg, 1, 180);
    sim::Goblin& potter = d.gang.goblins[1];
    potter.state = sim::GoblinState::Idle;
    potter.feet = potter.home = keg + glm::vec3(1.0f, 0.0f, 0.0f);
    potter.nextUse = {1u << 30, 1u << 30};   // it throws nothing of its own
    d.Run(2);
    const uint32_t cast = d.Tick();
    const sim::CastSpellResult r = d.Cast(sim::kFireball, keg + glm::vec3(0.0f, 0.5f, 0.0f));
    EXPECT_TRUE(sim::IsGangItemId(r.stats.stoppedGoblin));
    d.Run(60);
    EXPECT_EQ(d.Fate(sim::ThrowFate::SetOff), 1u);
    EXPECT_EQ(d.state.kegs, 1u);
    ASSERT_EQ(d.hurt.size(), 1u);
    EXPECT_EQ(d.hurt[0].foe, potter.id);
    EXPECT_EQ(d.hurt[0].by, 1);
    EXPECT_GE(d.hurt[0].amount, 30);
    EXPECT_LE(d.hurt[0].amount, 45);
    EXPECT_TRUE(d.run.hits.empty()) << "the player stands 14 m away";
    ASSERT_EQ(d.run.throws.size(), 1u);
    EXPECT_LT(d.run.throws[0].EndTick(), cast + 60u);   // long before its fuse
}

TEST(GangCounters, APunchShovesTheKegAwayWithItsFuseAndItHurtsTheGangThere) {
    Duel d;
    ASSERT_TRUE(d.yard.initialized);
    const glm::vec3 keg(0.0f, kGround, 6.0f);
    d.Put(sim::GangItem::Keg, keg, keg, 1, 90);
    const uint32_t fuse = d.state.areas[0].thrown.EndTick();
    sim::Goblin& potter = d.gang.goblins[1];
    potter.state = sim::GoblinState::Idle;
    potter.feet = potter.home = glm::vec3(0.0f, kGround, -3.0f);
    potter.nextUse = {1u << 30, 1u << 30};
    d.Run(2);
    d.Cast(sim::kPunch, keg + glm::vec3(0.0f, 0.6f, 0.0f));
    d.Run(40);
    EXPECT_EQ(d.Fate(sim::ThrowFate::Shoved), 1u);
    ASSERT_EQ(d.state.areas.size(), 1u);
    const sim::FoeThrow& t = d.state.areas[0].thrown;
    EXPECT_NEAR(t.to.z, keg.z - 8.0f, 0.6f);
    EXPECT_NEAR(t.to.y, kGround, 0.05f);
    EXPECT_EQ(t.EndTick(), fuse);   // the shove gives no time
    d.Run(200);
    EXPECT_EQ(d.state.kegs, 1u);
    EXPECT_TRUE(d.run.hits.empty());
    ASSERT_EQ(d.hurt.size(), 1u);
    EXPECT_EQ(d.hurt[0].by, 1);
}

TEST(GangCounters, AShotThatArrivesAfterTheLandingPassesTheItem) {
    Duel d;
    ASSERT_TRUE(d.yard.initialized);
    // A net at a team mate 20 m away lands in 6 ticks, the Fireball needs more than 20.
    sim::SpellCast cast;
    cast.player = 1;
    cast.spell = sim::kFireball;
    cast.eye = glm::dvec3(d.feet) + glm::dvec3(0.0, 1.6, 0.0);
    const auto stoppersFor = [&](uint32_t flight) {
        d.state.areas.clear();
        d.Put(sim::GangItem::Net, {0.0f, kGround + 1.5f, -16.0f}, {0.0f, kGround, -12.0f}, flight, 1);
        cast.dir = glm::normalize(sim::GangThrowAt(d.state.areas[0].thrown, static_cast<float>(d.Tick() + 2u)) - glm::vec3(cast.eye));
        return sim::GangItemStoppers(d.state, d.table, cast, d.Tick()).size();
    };
    EXPECT_EQ(stoppersFor(6), 0u);
    EXPECT_EQ(stoppersFor(90), 1u) << "a slow net is still there";
}

TEST(GangCounters, AFireballBurnsANetInFlightAndNobodyIsRooted) {
    Duel d;
    ASSERT_TRUE(d.yard.initialized);
    const uint16_t id = d.Put(sim::GangItem::Net, {0.0f, kGround + 1.5f, -2.0f}, d.feet, 60, 1);
    sim::SetGangAreaZone(d.state, id, 77);
    d.Run(10);
    // The aim is at the net the player sees now, with no lead.
    const sim::CastSpellResult r = d.Cast(sim::kFireball, sim::GangThrowAt(d.state.areas[0].thrown, static_cast<float>(d.Tick())));
    EXPECT_EQ(r.stats.stoppedGoblin, id);
    d.Run(60);
    EXPECT_EQ(d.Fate(sim::ThrowFate::Burnt), 1u);
    ASSERT_EQ(d.cancels.size(), 1u);
    EXPECT_EQ(d.cancels[0].first, 77);
    EXPECT_TRUE(d.run.hits.empty());
    EXPECT_TRUE(d.state.areas.empty());
    // A shot 3 m wide of it stops nowhere near it.
    d.Put(sim::GangItem::Net, {0.0f, kGround + 1.5f, -2.0f}, d.feet, 60, 1);
    sim::SpellCast wide;
    wide.player = 1;
    wide.spell = sim::kFireball;
    wide.eye = glm::dvec3(d.feet) + glm::dvec3(0.0, 1.6, 0.0);
    wide.dir = glm::normalize(glm::vec3(0.6f, 0.2f, -1.0f));
    EXPECT_TRUE(sim::GangItemStoppers(d.state, d.table, wide, d.Tick()).empty());
    wide.dir = glm::vec3(0.0f, 0.2f, -1.0f);
    EXPECT_EQ(sim::GangItemStoppers(d.state, d.table, wide, d.Tick()).size(), 1u);
    wide.spell = sim::kMoltenPour;   // iron does not burn it
    EXPECT_TRUE(sim::GangItemStoppers(d.state, d.table, wide, d.Tick()).empty());
}

TEST(GangCounters, ABarricadeWaveStopsALobAtItsFoot) {
    Duel d;
    ASSERT_TRUE(d.yard.initialized);
    // A wall of 1.5 m rises close before the player while a pot is in the air: the arc comes down through it.
    const uint16_t id = d.Put(sim::GangItem::FirePot, {0.0f, kGround + 1.5f, -4.0f}, d.feet, 72, 180);
    d.Cast(sim::kBarricadeWave, d.feet + glm::vec3(0.0f, 0.0f, -1.1f));
    d.Run(300);
    EXPECT_EQ(d.Fate(sim::ThrowFate::Blocked), 1u);
    EXPECT_TRUE(d.run.hits.empty()) << "the wall is cover from the pot's fire";
    ASSERT_EQ(d.run.throws.size(), 1u);
    EXPECT_EQ(d.run.throws[0].id, id);
    EXPECT_LT(d.run.throws[0].to.z, d.feet.z - 0.9f);
    EXPECT_NEAR(d.run.throws[0].to.y, kGround, 0.2f);
}

TEST(GangCounters, WindClearsTheSmokeAndFrostQuenchesTheFire) {
    for (const sim::SpellId spell : {sim::kUpdraft, sim::kPunch}) {
        Duel d;
        ASSERT_TRUE(d.yard.initialized);
        d.Put(sim::GangItem::Smoke, d.feet, d.feet, 1, 240);
        d.Run(2);
        d.Cast(spell, d.feet + glm::vec3(0.0f, 0.5f, -2.0f));
        d.Run(60);
        EXPECT_EQ(d.Fate(sim::ThrowFate::Cleared), 1u) << static_cast<int>(spell);
        EXPECT_TRUE(d.state.areas.empty());
    }
    Duel d;
    ASSERT_TRUE(d.yard.initialized);
    const glm::vec3 fire = d.feet + glm::vec3(0.0f, 0.0f, -2.0f);
    d.Put(sim::GangItem::FirePot, fire, fire, 1, 180);
    d.Run(2);
    const size_t before = d.run.hits.size();
    d.Cast(sim::kFlashFreeze, fire);
    d.Run(60);
    EXPECT_EQ(d.Fate(sim::ThrowFate::Doused), 1u);
    EXPECT_LE(d.run.hits.size(), before + 1u);   // at most one period until the cold arrives
    // Caltrops: only an Updraft lifts them; their Chill ends a lead later, so a client's step predicts it.
    Duel c;
    ASSERT_TRUE(c.yard.initialized);
    const glm::vec3 spikes = c.feet + glm::vec3(0.0f, 0.0f, -4.0f);
    const uint16_t id = c.Put(sim::GangItem::Caltrops, spikes, spikes, 1, 360);
    sim::SetGangAreaZone(c.state, id, 78);
    c.Run(2);
    c.Cast(sim::kUpdraft, spikes);
    c.Run(60);
    EXPECT_EQ(c.Fate(sim::ThrowFate::Cleared), 1u);
    ASSERT_EQ(c.cancels.size(), 1u);
    EXPECT_EQ(c.cancels[0], (std::pair<uint16_t, uint32_t>{78, c.run.throws[0].EndTick() + 24u}));
}

TEST(GangCounters, AWallBetweenIsCoverAndHoldsTheThrowers) {
    Duel d;
    ASSERT_TRUE(d.yard.initialized);
    // A stone wall 4 m high between the player and the keg: its blast does not reach through.
    const auto edit = sim::WorldOp::Box({-40, kGroundVoxels, 48}, {40, kGroundVoxels + 32, 52}, d.yard.simulation.World().GetVoxel({0, kGroundVoxels - 8, 0}));
    ASSERT_GT(sim::ApplyOp(d.yard.simulation.World(), edit).changed, 0u);
    const glm::vec3 keg(0.0f, kGround, 5.0f);
    d.Put(sim::GangItem::Keg, keg, keg, 1, 30);
    d.Run(40);
    EXPECT_EQ(d.state.kegs, 1u);
    EXPECT_TRUE(d.run.hits.empty());
    // The living gang behind the wall, which stands at two thirds of the arc: the potters hold their pots.
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, -3.0f}, 1001, state);
    state.alertTarget = 1;
    state.alertTick = 1;
    const sim::GoblinTarget player{1, {0.0f, kGround, 11.0f}, true};
    GangRun run;
    Step(gang, state, d.yard.simulation.World(), std::span(&player, 1), 1, 200, run);
    EXPECT_GT(state.held, 0u);
    for (const auto& [tick, h] : run.hits) EXPECT_NE(h.item, sim::GangItem::FirePot) << tick;
}

// --- [foe-7] the lookout ------------------------------------------------------------------------------------------------

TEST(Gang, TheLookoutRunsToAFlankBehindItsSmoke) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    for (sim::Goblin& g : gang.goblins)
        if (g.kind != sim::FoeKind::Lookout) g.state = sim::GoblinState::Dead;
    state.leaderDown = true;   // the fallen leader's alarm is over
    const sim::GoblinTarget player{1, {0.0f, kGround, 7.0f}, true};
    GangRun run;
    uint32_t tick = 1;
    while (state.flanks == 0 && tick < 600) {
        Step(gang, state, yard.simulation.World(), std::span(&player, 1), tick, tick + 1, run);
        ++tick;
    }
    ASSERT_EQ(state.flanks, 1u);
    const auto bearing = [&] {
        const glm::vec3 d = OfKind(gang, sim::FoeKind::Lookout).feet - player.feet;
        return std::atan2(d.x, d.z);
    };
    const float before = bearing();
    Step(gang, state, yard.simulation.World(), std::span(&player, 1), tick, tick + 170, run);
    const float turned = std::remainder(bearing() - before, 6.2831853f);
    EXPECT_GT(std::abs(turned), 1.0f) << "a flank: about a quarter round the player";
    EXPECT_TRUE(run.hits.empty());
}

TEST(Gang, TheLookoutSmokesThePlayerWhoHitTheLeader) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    const sim::GoblinTarget players[2] = {{1, {0.0f, kGround, 7.0f}, true}, {2, {-9.0f, kGround, -9.0f}, true}};
    GangRun run;
    Step(gang, state, yard.simulation.World(), players, 1, 60, run);
    ASSERT_EQ(OfKind(gang, sim::FoeKind::Lookout).target, 1);
    ASSERT_FALSE(sim::DamageGoblin(gang, OfKind(gang, sim::FoeKind::Leader).id, 10, 2, 60));
    const size_t thrown = run.throws.size();
    Step(gang, state, yard.simulation.World(), players, 61, 900, run);
    EXPECT_GE(state.guards, 1u);
    const uint16_t lookout = OfKind(gang, sim::FoeKind::Lookout).id;
    bool near = false;
    for (size_t i = thrown; i < run.throws.size(); ++i)
        if (run.throws[i].foe == lookout) near = near || glm::length(run.throws[i].to - players[1].feet) < 1.0f;
    EXPECT_TRUE(near) << "a smoke lands on player 2";
}

TEST(Gang, ThePottersLeaveRoomForTheKegAndTheSmoke) {
    Yard yard;
    ASSERT_TRUE(yard.initialized);
    sim::GangState state;
    sim::GoblinSet gang = sim::MakeGang({0.0f, kGround, 0.0f}, 1, state);
    const sim::GoblinTarget player{1, {0.0f, kGround, 9.0f}, true};
    GangRun run;
    Step(gang, state, yard.simulation.World(), std::span(&player, 1), 1, 3600, run);
    std::map<sim::GangItem, int> thrown;
    for (const sim::FoeThrow& t : run.throws) ++thrown[t.item];
    EXPECT_GE(thrown[sim::GangItem::Keg], 3) << "a minute's fight";
    EXPECT_GE(thrown[sim::GangItem::Smoke], 3);
    EXPECT_GE(thrown[sim::GangItem::FirePot], 5);
    EXPECT_LE(run.maxLive, 3u);
}

TEST(Gang, ASmokeBlindsInsideItAndFadesAfterIt) {
    sim::FoeThrow smoke;
    smoke.item = sim::GangItem::Smoke;
    smoke.landTick = 100;
    smoke.lifeTicks = 240;
    EXPECT_EQ(sim::SmokeBlind(smoke, smoke.to, 99), 0.0f);
    EXPECT_EQ(sim::SmokeBlind(smoke, smoke.to, 100), 1.0f);
    EXPECT_EQ(sim::SmokeBlind(smoke, smoke.to + glm::vec3(5.0f, 0.0f, 0.0f), 200), 0.0f);
    const float fading = sim::SmokeBlind(smoke, smoke.to, 350);
    EXPECT_GT(fading, 0.0f);
    EXPECT_LT(fading, 1.0f);
    EXPECT_EQ(sim::SmokeBlind(smoke, smoke.to, 340 + sim::kBlindFadeTicks), 0.0f);
    smoke.fate = sim::ThrowFate::Burnt;
    EXPECT_EQ(sim::SmokeBlind(smoke, smoke.to, 200), 0.0f);
}

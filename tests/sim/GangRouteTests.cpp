// [foe-4] The gang's way round its trail (engine/docs/design/enemies.md "[foe-4] as built"): the clock, parking and
// materialising, a fight that holds the clock, and the re-forming after a defeat. On flat ground, with a small ring as
// the trail; GPU-free and network-free.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <span>
#include <string>
#include <vector>

import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;
    constexpr float kGround = kGroundVoxels * kVoxel;
    constexpr float kDt = 1.0f / 60.0f;

    struct Field {
        Field() : simulation(Config()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone));
            if (initialized) simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        }
        static sim::SimulationConfig Config() {
            sim::SimulationConfig config;
            config.chunkCapacity = 2048;
            config.maxParticles = 0;
            config.jobThreads = 2;
            config.world.voxelSize = kVoxel;
            config.world.windowSize = {20, 6, 20};
            config.physics.maxBodies = 64;
            config.physics.maxBodyPairs = 64;
            config.physics.maxContactConstraints = 64;
            config.physics.threads = 1;
            return config;
        }
        sim::Simulation simulation;
        bool initialized = false;
    };

    /// A ring of 20 m round the middle: camps in the east and the west, a lookout in the north.
    voxel::SmugglerRoute Ring() {
        voxel::SmugglerRoute route;
        constexpr int n = 126;
        constexpr float radius = 20.0f;
        route.min = glm::vec2(-30.0f);
        route.max = glm::vec2(30.0f);
        route.step = 2.0f * radius * 3.1415927f / float(n);
        // The map's ground lies 0.4 m under the voxels': the rover asks the voxels for the floor.
        for (int k = 0; k < n; ++k) {
            const float a = float(k) / float(n) * 6.2831853f;
            route.points.emplace_back(radius * std::cos(a), kGround - 0.4f, radius * std::sin(a));
        }
        const auto stop = [&](uint32_t point, bool camp) {
            voxel::SmugglerStop s;
            s.camp = camp;
            s.point = point;
            s.at = s.middle = route.points[point];
            const glm::vec2 out = glm::normalize(glm::vec2(s.at.x, s.at.z));
            s.facing = out;
            if (camp) s.middle += glm::vec3(out.x, 0.0f, out.y) * 7.0f;
            route.stops.push_back(s);
        };
        stop(0, true);
        stop(32, false);
        stop(63, true);
        return route;
    }

    sim::GangRouteRules ShortRules() {
        sim::GangRouteRules r;
        r.campTicks = 900;
        r.lookoutTicks = 300;
        return r;
    }

    struct Roving {
        explicit Roving(const voxel::SmugglerRoute& r) : route(r), gang(sim::MakeGang(r.stops.front().at, 1001, state)) {}
        sim::GangRoverEvent Tick(const voxel::World* world, std::span<const sim::GoblinTarget> players, uint32_t tick) {
            const sim::GangRoverEvent e = sim::StepGangRover(rover, gang, state, route, world, players, tick, rules);
            std::vector<sim::GoblinHit> hits;
            sim::GangEvents events;
            if (rover.present) sim::StepGang(gang, state, *world, players, tick, kDt, hits, events, brain);
            return e;
        }
        sim::GangPlace Place(uint32_t tick) const { return sim::GangPlaceAt(route, rover.Clock(tick, sim::GangRoundTicks(route, rules)), rules); }
        const sim::Goblin& Leader() const { return gang.goblins.front(); }

        voxel::SmugglerRoute route;
        sim::GangRouteRules rules = ShortRules();
        sim::GangRules brain = sim::RovingGangRules();
        sim::GangState state;
        sim::GoblinSet gang;
        sim::GangRover rover;
    };

    float Flat(const glm::vec3& a, const glm::vec3& b) { return glm::length(glm::vec2(a.x - b.x, a.z - b.z)); }

    /// Near enough for the gang to be there (under 96 m), too far for it to see (over 24 m) from anywhere on the ring.
    const sim::GoblinTarget kNear{1, {70.0f, kGround, 0.0f}, true};
    const sim::GoblinTarget kFar{1, {400.0f, kGround, 0.0f}, true};
}

TEST(RouteClock, ThePlaceIsAClosedFunctionOfTheTick) {
    const voxel::SmugglerRoute route = Ring();
    const sim::GangRouteRules rules = ShortRules();
    const uint32_t round = sim::GangRoundTicks(route, rules);
    EXPECT_EQ(round, 126u * 43u + 900u + 300u + 900u);
    uint32_t resting = 0;
    for (uint32_t t = 0; t < round; ++t) {
        const sim::GangPlace a = sim::GangPlaceAt(route, t, rules), b = sim::GangPlaceAt(route, t + 1, rules);
        ASSERT_LT(Flat(a.at, b.at), 0.03f) << "a jump at " << t;
        resting += a.resting ? 1u : 0u;
        if (a.resting) EXPECT_LT(Flat(a.at, route.stops[a.stop].at), 1.0e-3f);
    }
    EXPECT_EQ(resting, 2100u);
    EXPECT_EQ(sim::GangPlaceAt(route, 5000u, rules), sim::GangPlaceAt(route, 5000u + round, rules));
    for (uint32_t k = 0; k < route.stops.size(); ++k) {
        const sim::GangPlace at = sim::GangPlaceAt(route, sim::GangStopClock(route, k, rules), rules);
        EXPECT_TRUE(at.resting);
        EXPECT_EQ(at.stop, k);
    }
    sim::GangRover rover;
    sim::SetGangClock(rover, route, 1234u, 99999u, rules);
    EXPECT_EQ(rover.Clock(99999u, round), 1234u);
    EXPECT_EQ(rover.Clock(99999u + 10u, round), 1244u);
    EXPECT_EQ(sim::GangRoundTicks(voxel::SmugglerRoute{}, rules), 0u);
}

// A gang watched all the way and one parked in between are at the same place, in the same order, in two worlds.
TEST(RouteClock, ParkAndMaterialiseAgree) {
    Field one, two;
    ASSERT_TRUE(one.initialized && two.initialized);
    Roving watched(Ring()), parked(Ring());
    const uint32_t round = sim::GangRoundTicks(watched.route, watched.rules);
    float worst = 0.0f;
    for (uint32_t tick = 1; tick <= round; ++tick) {
        const bool away = tick > 700 && tick < 4000;
        watched.Tick(&one.simulation.World(), std::span(&kNear, 1), tick);
        parked.Tick(away ? nullptr : &two.simulation.World(), std::span(away ? &kFar : &kNear, 1), tick);
        ASSERT_TRUE(watched.rover.present);
        worst = std::max(worst, Flat(watched.Leader().feet, watched.Leader().home));
        if (tick % 500 == 0) {
            EXPECT_EQ(watched.Place(tick), parked.Place(tick)) << tick;
        }
    }
    EXPECT_EQ(watched.rover.held, 0u) << "walking round alone never holds the clock";
    EXPECT_LT(worst, 7.0f);
    EXPECT_EQ(parked.rover.materialised, 2u);
    EXPECT_EQ(parked.rover.parked, 1u);
    ASSERT_TRUE(parked.rover.present);
    for (size_t i = 0; i < 6; ++i) {
        EXPECT_LT(Flat(watched.gang.goblins[i].feet, parked.gang.goblins[i].feet), 1.0f) << i;
        EXPECT_NEAR(parked.gang.goblins[i].feet.y, kGround, 0.01f) << "on the voxels, not on the map's ground";
    }
}

TEST(RouteClock, NoOneNearOrNoWorldLeavesItParked) {
    Field field;
    ASSERT_TRUE(field.initialized);
    Roving g(Ring());
    for (uint32_t tick = 1; tick < 100; ++tick) {
        g.Tick(&field.simulation.World(), std::span(&kFar, 1), tick);
        g.Tick(nullptr, std::span(&kNear, 1), tick);
        g.Tick(&field.simulation.World(), {}, tick);
    }
    EXPECT_EQ(g.rover.materialised, 0u);
    EXPECT_FALSE(g.rover.present);
}

TEST(RouteClock, AFightHoldsTheClockAndThePlaceGoesOnFromThere) {
    Field field;
    ASSERT_TRUE(field.initialized);
    Roving g(Ring());
    uint32_t tick = 1;
    for (; tick <= 1500; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);   // out of the first camp
    ASSERT_FALSE(g.Place(tick).resting);
    const glm::vec3 before = g.Place(tick).at;
    const sim::GoblinTarget foe{1, before + glm::vec3(-8.0f, 0.4f, 0.0f), true};
    for (const uint32_t end = tick + 900; tick < end; ++tick) g.Tick(&field.simulation.World(), std::span(&foe, 1), tick);
    EXPECT_GT(g.state.throws, 0u);
    EXPECT_GT(g.rover.held, 800u);
    EXPECT_LT(Flat(g.Place(tick).at, before), 2.5f);
    // The player goes: the gang parks where it fought, and walks on from there by the clock.
    const glm::vec3 fought = g.Place(tick).at;
    g.Tick(nullptr, std::span(&kFar, 1), tick);
    EXPECT_FALSE(g.rover.present);
    EXPECT_TRUE(g.state.areas.empty());
    EXPECT_LT(Flat(g.Place(tick + 1).at, fought), 0.1f);
    EXPECT_NEAR(Flat(g.Place(tick + 430).at, fought), 10.0f, 0.6f);
}

TEST(RouteClock, ADefeatedGangReformsAtTheCampFarthestFromEveryPlayer) {
    Field field;
    ASSERT_TRUE(field.initialized);
    Roving g(Ring());
    g.rules.reformTicks = 600;
    g.rules.reformClear = 30.0f;
    uint32_t tick = 1;
    for (; tick <= 60; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
    ASSERT_TRUE(g.rover.present);
    sim::DamageGoblin(g.gang, g.Leader().id, 1000, 1, tick);
    EXPECT_EQ(g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick++), sim::GangRoverEvent::Defeated);
    const glm::vec3 fell = g.Place(tick).at;
    for (const uint32_t end = tick + 300; tick < end; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
    EXPECT_LT(Flat(g.Place(tick).at, fell), 0.01f) << "a defeated gang goes nowhere";
    g.Tick(nullptr, std::span(&kFar, 1), tick++);
    for (; g.rover.reformed == 0 && tick < 5000; ++tick) {
        g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
        if (g.rover.reformed == 0) EXPECT_FALSE(g.rover.present) << "a defeated gang never comes back before it re-forms";
    }
    ASSERT_EQ(g.rover.reformed, 1u);
    EXPECT_EQ(g.Place(tick).stop, 2u) << "the western camp: the player stands in the east";
    EXPECT_TRUE(g.Place(tick).resting);
    for (const uint32_t end = tick + 30; tick < end; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
    EXPECT_TRUE(g.rover.present);
    EXPECT_EQ(sim::LivingGoblins(g.gang), 6u);
    for (const sim::Goblin& m : g.gang.goblins) EXPECT_EQ(m.health, sim::GangDef(m.kind).health);
}

TEST(RouteClock, AHurtGangIsWholeAgainAfterALongParking) {
    Field field;
    ASSERT_TRUE(field.initialized);
    Roving g(Ring());
    g.rules.healTicks = 500;
    uint32_t tick = 1;
    for (; tick <= 60; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
    sim::DamageGoblin(g.gang, g.gang.goblins[1].id, 1000, 1, tick);
    g.Tick(nullptr, std::span(&kFar, 1), tick++);
    for (const uint32_t end = tick + 100; tick < end; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
    EXPECT_TRUE(g.rover.present);
    EXPECT_EQ(sim::LivingGoblins(g.gang), 5u) << "a short absence brings nobody back";
    for (const uint32_t end = tick + 600; tick < end; ++tick) g.Tick(nullptr, std::span(&kFar, 1), tick);
    EXPECT_EQ(sim::LivingGoblins(g.gang), 6u);
    EXPECT_EQ(g.rover.healed, 1u);
}

// Over the round's end and through a fight: two runs are the same to the bit.
TEST(RouteClock, TwoRunsAreTheSame) {
    Field one, two;
    ASSERT_TRUE(one.initialized && two.initialized);
    Roving a(Ring()), b(Ring());
    const uint32_t round = sim::GangRoundTicks(a.route, a.rules);
    for (Roving* g : {&a, &b}) sim::SetGangClock(g->rover, g->route, round - 600u, 1u, g->rules);
    const sim::GoblinTarget visitor{1, {4.0f, kGround, 2.0f}, true};
    for (uint32_t tick = 1; tick <= 3000; ++tick) {
        const std::span<const sim::GoblinTarget> who(tick > 1000 && tick < 2000 ? &visitor : &kNear, 1);
        a.Tick(&one.simulation.World(), who, tick);
        b.Tick(&two.simulation.World(), who, tick);
    }
    EXPECT_EQ(a.rover.delay, b.rover.delay);
    EXPECT_GT(a.rover.held, 0u);
    EXPECT_LT(a.rover.Clock(3000u, round), 3000u) << "over the round's end";
    for (size_t i = 0; i < 6; ++i) EXPECT_EQ(a.gang.goblins[i].feet, b.gang.goblins[i].feet);
}

// Seen by a party and left without a hit, the leader goes back to its own health.
TEST(RouteClock, APartysLeaderIsItselfAgainAfterALongParking) {
    Field field;
    ASSERT_TRUE(field.initialized);
    Roving g(Ring());
    g.rules.healTicks = 500;
    uint32_t tick = 1;
    for (; tick <= 60; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
    sim::Goblin& leader = g.gang.goblins.front();
    leader.scaled = true;
    leader.health = leader.maxHealth = 585;
    for (const uint32_t end = tick + 600; tick < end; ++tick) g.Tick(nullptr, std::span(&kFar, 1), tick);
    EXPECT_EQ(g.Leader().maxHealth, sim::GangDef(sim::FoeKind::Leader).health);
    EXPECT_EQ(g.Leader().health, g.Leader().maxHealth);
    EXPECT_FALSE(g.Leader().scaled);
}

// A member that cannot come back from a fight holds the clock for stuckTicks, then stands at its place.
TEST(RouteClock, AMemberThatCannotComeBackIsPutAtItsPlace) {
    Field field;
    ASSERT_TRUE(field.initialized);
    Roving g(Ring());
    g.rules.stuckTicks = 120;
    uint32_t tick = 1;
    for (; tick <= 60; ++tick) g.Tick(&field.simulation.World(), std::span(&kNear, 1), tick);
    ASSERT_TRUE(g.rover.present);
    const glm::vec3 pit = g.Leader().home + glm::vec3(12.0f, 0.0f, 0.0f);
    uint32_t waited = 0;
    for (; waited < 400; ++waited, ++tick) {
        sim::Goblin& leader = g.gang.goblins.front();
        if (leader.state == sim::GoblinState::Idle && waited > 0) break;
        leader.state = sim::GoblinState::Return;   // it walks and gets nowhere
        leader.feet = pit;
        sim::StepGangRover(g.rover, g.gang, g.state, g.route, &field.simulation.World(), std::span(&kNear, 1), tick, g.rules);
    }
    EXPECT_GE(waited, 120u);
    EXPECT_LT(waited, 130u);
    EXPECT_LT(Flat(g.Leader().feet, g.Leader().home), 0.1f);
    EXPECT_NEAR(g.Leader().feet.y, kGround, 0.01f);
}

// [foe-5] The crates the fallen leader drops.
TEST(RouteClock, TheGoodsLieOnFreeGroundAndNeverInAWall) {
    Field f;
    ASSERT_TRUE(f.initialized);
    voxel::World& world = f.simulation.World();
    const glm::vec3 at(4.0f, kGround, 4.0f);
    const glm::ivec3 size(6);
    const auto free = [&](const glm::dvec3& corner) {
        const glm::ivec3 lo = glm::ivec3(glm::round(corner / static_cast<double>(kVoxel)));
        bool ground = false;
        for (int z = 0; z < size.z; ++z)
            for (int x = 0; x < size.x; ++x) {
                ground = ground || world.IsSolid(lo + glm::ivec3(x, -1, z));
                for (int y = 0; y < size.y; ++y)
                    if (world.IsSolid(lo + glm::ivec3(x, y, z))) return false;
            }
        return ground;
    };
    std::vector<glm::dvec3> spots = sim::GoodsSpots(world, at, size);
    ASSERT_EQ(spots.size(), sim::kGoodsCrates);
    for (const glm::dvec3& s : spots) EXPECT_TRUE(free(s));
    // A wall through the first ring on one side: the crates lie elsewhere, still three and still free.
    world.FillBox({36, kGroundVoxels, 0}, {60, kGroundVoxels + 40, 64}, 1);
    spots = sim::GoodsSpots(world, at, size);
    ASSERT_EQ(spots.size(), sim::kGoodsCrates);
    for (const glm::dvec3& s : spots) EXPECT_TRUE(free(s));
    for (size_t i = 0; i < spots.size(); ++i)
        for (size_t k = i + 1; k < spots.size(); ++k) {
            const glm::dvec3 d = glm::abs(spots[i] - spots[k]);
            EXPECT_GE(std::max(d.x, d.z), 6.0 * 0.125 - 1.0e-6) << "two crates in one another";
        }
}

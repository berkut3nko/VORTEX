// The dragon of the summit tower (engine/docs/design/summit-tower.md "The fight"): its timetable, where it is at each
// tick, its attacks and how each is avoided, and the rules of the party. GPU-free and network-free: what the session
// server and the offline game step.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <set>
#include <string>
#include <vector>

import vortex.core;
import vortex.fx;
import vortex.voxel;
import vortex.sim;

using namespace vortex;
using sim::BossAttackKind;
using sim::BossState;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;
    constexpr float kGround = kGroundVoxels * kVoxel;

    sim::SimulationConfig SkyConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 2048;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {16, 20, 16};
        config.physics.maxBodies = 64;
        config.physics.maxBodyPairs = 64;
        config.physics.maxContactConstraints = 64;
        config.physics.threads = 1;
        return config;
    }

    /// The arena of a tower on flat ground, its air without the stone: a player here stands where the test says.
    struct Sky {
        Sky() : simulation(SkyConfig()) {
            voxel::MaterialLibrary scratch;
            ids = voxel::RegisterDefaultWorldMaterials(scratch);
            arena = sim::BossArenaOf(voxel::SummitTowerCourseOf(voxel::PlanSummitTower(ids, kVoxel, {0.0f, 0.0f}, 0, kGround, kGround - 1.5f)));
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone));
            if (initialized) simulation.World().LoadBlocking(glm::dvec3(0.0, arena.centre.y, 0.0));
        }

        glm::vec3 At(float x, float z, float up = 0.0f) const { return arena.centre + glm::vec3(x, up, z); }

        /// Steps to `to`; `where` gives the players of a tick, `each` sees the boss after it.
        void Run(uint32_t to, const std::function<std::vector<sim::GoblinTarget>(uint32_t)>& where,
                 const std::function<void(uint32_t, const sim::BossEvents&)>& each = {}) {
            for (; tick < to; ++tick) {
                sim::BossEvents events;
                sim::StepBoss(boss, arena, simulation.World(), where(tick), tick, events);
                if (each) each(tick, events);
            }
        }
        /// Steps until the boss is in `state`; false past `most` ticks.
        bool Until(BossState state, const std::vector<sim::GoblinTarget>& players, uint32_t most = 6000) {
            for (const uint32_t end = tick + most; tick < end && boss.view.state != state;) Run(tick + 1, [&](uint32_t) { return players; });
            return boss.view.state == state;
        }

        sim::Simulation simulation;
        voxel::WorldMaterials ids;
        sim::BossArena arena;
        sim::Boss boss;
        uint32_t tick = 100;
        bool initialized = false;
    };

    sim::GoblinTarget Player(uint8_t player, const glm::vec3& feet, bool alive = true) {
        sim::GoblinTarget t;
        t.player = player;
        t.feet = feet;
        t.alive = alive;
        return t;
    }

    int Total(const sim::BossEvents& e, BossAttackKind kind, uint8_t player = 1) {
        int n = 0;
        for (const sim::BossHit& h : e.hits)
            if (h.kind == kind && h.player == player) n += h.amount;
        return n;
    }
}

// A player in the gallery calls it, one on the arena wakes it; then laps, clings and the fire follow each other.
TEST(Boss, TheFightFollowsItsTimetable) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    sky.Run(sky.tick + 300, [](uint32_t) { return std::vector<sim::GoblinTarget>{}; });
    EXPECT_EQ(sky.boss.view.state, BossState::Away);
    ASSERT_TRUE(sky.Until(BossState::Perch, {Player(1, sky.arena.gather)}, 1000));
    sky.Run(sky.tick + 600, [&](uint32_t) { return std::vector<sim::GoblinTarget>{Player(1, sky.arena.gather)}; });
    EXPECT_EQ(sky.boss.view.state, BossState::Perch) << "nobody is on the arena";
    ASSERT_TRUE(sky.Until(BossState::Wake, {Player(1, sky.At(8, 0))}, 10));
    EXPECT_EQ(sky.boss.members, 1u);
    EXPECT_EQ(sky.boss.view.maxHealth, sim::BossRules{}.health);
    std::vector<BossState> seen;
    sky.Run(sky.tick + 90 * 60, [&](uint32_t) { return std::vector<sim::GoblinTarget>{Player(1, sky.At(8, 0))}; },
            [&](uint32_t, const sim::BossEvents&) {
                if (seen.empty() || seen.back() != sky.boss.view.state) seen.push_back(sky.boss.view.state);
            });
    const std::vector<BossState> want = {BossState::Wake,   BossState::Launch, BossState::Lap,    BossState::Approach, BossState::Cling,
                                         BossState::Launch, BossState::Lap,    BossState::Approach, BossState::Cling,  BossState::Launch,
                                         BossState::Lap,    BossState::Land,   BossState::Charge, BossState::Fire,     BossState::Launch};
    ASSERT_GE(seen.size(), want.size());
    for (size_t i = 0; i < want.size(); ++i) EXPECT_EQ(sim::ToString(seen[i]), std::string(sim::ToString(want[i]))) << i;
}

// The same view gives the same place, and from tick to tick the dragon never jumps: its body moves at most 60 m/s and
// its head at most 90, through every state, a defeat and a win.
TEST(Boss, ItMovesWithoutAJump) {
    for (const bool win : {false, true}) {
        Sky sky;
        ASSERT_TRUE(sky.initialized);
        std::set<BossState> seen;
        glm::vec3 body(0.0f), mouth(0.0f);
        bool first = true;
        float worst = 0.0f, worstMouth = 0.0f;
        BossState at = BossState::Away, atMouth = BossState::Away;
        const uint32_t empty = sky.tick + 70 * 60;
        sky.Run(sky.tick + 110 * 60,
                [&](uint32_t t) {
                    return std::vector<sim::GoblinTarget>{Player(1, t < empty ? sky.At(7, 5) : sky.At(0, 0, -200.0f))};
                },
                [&](uint32_t t, const sim::BossEvents&) {
                    if (win && sky.boss.fights > 0 && t == empty - 200) {
                        bool killed = false;
                        while (!killed && sim::DamageBoss(sky.boss, sky.arena, 500, 1, t, killed) > 0) {}
                        EXPECT_TRUE(killed) << sim::ToString(sky.boss.view.state);
                    }
                    const fx::DragonStance s = sim::BossStanceAt(sky.boss.view, sky.arena, t);
                    const glm::vec3 m = fx::DragonMouth(fx::DragonFramesAt(s.pose, s.rig));
                    if (!first && sim::BossShown(sky.boss.view.state) && seen.contains(sky.boss.view.state)) {
                        const float d = glm::length(s.pose.position - body), dm = glm::length(m - mouth);
                        if (d > worst) worst = d, at = sky.boss.view.state;
                        if (dm > worstMouth) worstMouth = dm, atMouth = sky.boss.view.state;
                    }
                    first = false;
                    body = s.pose.position;
                    mouth = m;
                    seen.insert(sky.boss.view.state);
                });
        EXPECT_LT(worst, 1.0f) << sim::ToString(at);
        EXPECT_LT(worstMouth, 1.5f) << sim::ToString(atMouth);
        EXPECT_TRUE(seen.contains(win ? BossState::Dead : BossState::Return));
    }
}

// Every attack hurts a player who stands still and spares the one who does what it asks for.
TEST(Boss, AStillPlayerIsHurtByEveryAttack) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    int strafe = 0, bite = 0, breath = 0, stomp = 0, floor = 0;
    uint32_t leadLeast = 1000;
    std::vector<sim::GoblinTarget> players = {Player(1, sky.At(4, 2))};
    ASSERT_TRUE(sky.Until(BossState::Wake, players));
    sky.Run(sky.tick + 80 * 60,
            [&](uint32_t) {
                // In the cling it stands under the head; else near the middle.
                if (sky.boss.view.state == BossState::Cling) {
                    const glm::vec3 root = sim::BossNeckRoot(sky.boss.view, sky.arena);
                    const glm::vec3 in = glm::normalize(glm::vec3(sky.arena.centre.x - root.x, 0.0f, sky.arena.centre.z - root.z));
                    // Under the head it bites, and the breath goes over the player; 14 m out the breath comes down.
                    players[0].feet = glm::vec3(root.x, sky.arena.centre.y, root.z) + in * (sky.boss.attacks % 4 < 2 ? 6.0f : 14.0f);
                } else players[0].feet = sky.At(4, 2);
                return players;
            },
            [&](uint32_t t, const sim::BossEvents& e) {
                strafe += Total(e, BossAttackKind::Strafe);
                bite += Total(e, BossAttackKind::Bite);
                breath += Total(e, BossAttackKind::Breath);
                stomp += Total(e, BossAttackKind::Stomp);
                floor += Total(e, BossAttackKind::Floor);
                for (const sim::Zone& z : e.zones) leadLeast = std::min(leadLeast, z.startTick - t);
            });
    EXPECT_GE(strafe, 14);
    EXPECT_GE(bite, 28);
    EXPECT_GE(breath, 12);
    EXPECT_EQ(stomp % 18, 0);
    EXPECT_GE(stomp, 18);
    EXPECT_GE(floor, 100) << "to stand through the fire is death";
    EXPECT_GE(leadLeast, 30u) << "a client predicts the landing's push";
}

// The strip and the bite show at least 0.7 s ahead; 4 m aside is enough.
TEST(Boss, AStepAsideAvoidsTheStripAndTheBite) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    std::vector<sim::GoblinTarget> players = {Player(1, sky.At(4, 2))};
    ASSERT_TRUE(sky.Until(BossState::Wake, players));
    int hits = 0, attacks = 0;
    uint32_t last = 0;
    sky.Run(sky.tick + 70 * 60,
            [&](uint32_t t) {
                const sim::BossView& v = sky.boss.view;
                glm::vec3 feet = sky.At(4, 2);
                if (v.state == BossState::Cling) {
                    const glm::vec3 root = sim::BossNeckRoot(v, sky.arena);
                    const glm::vec3 in = glm::normalize(glm::vec3(sky.arena.centre.x - root.x, 0.0f, sky.arena.centre.z - root.z));
                    feet = glm::vec3(root.x, sky.arena.centre.y, root.z) + in * 6.0f;
                }
                if ((v.attack.kind == BossAttackKind::Strafe || v.attack.kind == BossAttackKind::Bite) && t >= v.attack.start + 40) {
                    const glm::vec3 along = v.attack.kind == BossAttackKind::Strafe ? glm::normalize(v.attack.to - v.attack.from) : glm::vec3(1.0f, 0.0f, 0.0f);
                    const glm::vec3 point = v.attack.kind == BossAttackKind::Strafe ? 0.5f * (v.attack.from + v.attack.to) : v.attack.from;
                    feet = point + 4.0f * glm::vec3(-along.z, 0.0f, along.x);
                }
                players[0].feet = feet;
                return players;
            },
            [&](uint32_t, const sim::BossEvents& e) {
                hits += Total(e, BossAttackKind::Strafe) + Total(e, BossAttackKind::Bite);
                const sim::BossAttack& a = sky.boss.view.attack;
                if (a.kind != BossAttackKind::None && a.kind != BossAttackKind::Breath && a.start != last) {
                    last = a.start;
                    ++attacks;
                    EXPECT_GE(a.hit - a.start, 42u);
                }
            });
    EXPECT_EQ(hits, 0);
    EXPECT_GE(attacks, 5);
}

// Stone between the mouth and a player stops the breath.
TEST(Boss, AWallIsCoverFromTheBreath) {
    for (const bool wall : {false, true}) {
        Sky sky;
        ASSERT_TRUE(sky.initialized);
        std::vector<sim::GoblinTarget> players = {Player(1, sky.At(0, 0))};
        ASSERT_TRUE(sky.Until(BossState::Cling, players));
        if (wall) {
            // Walls of stone 10 m high round the player, 2 m off.
            const glm::vec3 c = sky.At(0, 0);
            voxel::World& world = sky.simulation.World();
            const glm::ivec3 at = world.WorldToVoxel(glm::dvec3(c));
            world.FillBox(at + glm::ivec3(-20, 0, -20), at + glm::ivec3(20, 80, 20), sky.ids.stone);
            world.FillBox(at + glm::ivec3(-16, 0, -16), at + glm::ivec3(16, 80, 16), 0);
            ASSERT_EQ(world.GetVoxel(at + glm::ivec3(-18, 10, 0)), sky.ids.stone);
        }
        int breath = 0;
        while (sky.boss.view.state == BossState::Cling)
            sky.Run(sky.tick + 1, [&](uint32_t) { return players; }, [&](uint32_t, const sim::BossEvents& e) { breath += Total(e, BossAttackKind::Breath); });
        if (wall) EXPECT_EQ(breath, 0);
        else EXPECT_GE(breath, 12);
    }
}

// The fire takes the floor and spares an island until its time is over; to change the island in time is safety, to stay
// is not, and a leap over 2 m is free of it.
TEST(Boss, TheFireAsksForTwoIslands) {
    const auto play = [](int moves) {
        Sky sky;
        EXPECT_TRUE(sky.initialized);
        std::vector<sim::GoblinTarget> players = {Player(1, sky.At(16, 0))};
        EXPECT_TRUE(sky.Until(BossState::Charge, players));
        const auto top = [&](size_t i) {
            const voxel::TowerBox& b = sky.arena.islands[i];
            return glm::vec3(0.5f * (b.min.x + b.max.x), b.max.y, 0.5f * (b.min.z + b.max.z));
        };
        int burnt = 0;
        while (sky.boss.view.state == BossState::Charge || sky.boss.view.state == BossState::Fire)
            sky.Run(sky.tick + 1,
                    [&](uint32_t t) {
                        const bool late = sky.boss.view.state == BossState::Fire && t > sky.boss.view.start + 120;
                        players[0].feet = moves == 0 ? sky.At(16, 0) : moves == 3 ? sky.At(16, 0, 2.5f) : top(late && moves == 2 ? 1 : 0);
                        return players;
                    },
                    [&](uint32_t, const sim::BossEvents& e) { burnt += Total(e, BossAttackKind::Floor); });
        return burnt;
    };
    const int stand = play(0), one = play(1), two = play(2), high = play(3);
    EXPECT_GE(stand, 90);
    EXPECT_GT(one, 0);
    EXPECT_LT(one, stand);
    EXPECT_EQ(two, 0);
    EXPECT_EQ(high, 0);
}

// Only who stood on the arena hurts it, only in the fight; each third of its health is a phase; a late player makes it
// stronger by a part and gives no phase back.
TEST(Boss, HealthPhasesAndMembers) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    std::vector<sim::GoblinTarget> players = {Player(1, sky.At(6, 0))};
    bool killed = false;
    ASSERT_TRUE(sky.Until(BossState::Wake, players));
    EXPECT_EQ(sim::DamageBoss(sky.boss, sky.arena, 100, 1, sky.tick, killed), 0) << "it wakes";
    ASSERT_TRUE(sky.Until(BossState::Lap, players));
    EXPECT_EQ(sim::DamageBoss(sky.boss, sky.arena, 100, 2, sky.tick, killed), 0) << "no member";
    const int16_t full = sky.boss.view.maxHealth;
    EXPECT_EQ(sim::DamageBoss(sky.boss, sky.arena, 800, 1, sky.tick, killed), 800);
    EXPECT_EQ(sky.boss.view.phase, 2);
    players.push_back(Player(2, sky.At(-6, 0)));
    sky.Run(sky.tick + 1, [&](uint32_t) { return players; });
    EXPECT_EQ(sky.boss.view.maxHealth, sim::PartyScaledHealth(full, 2));
    EXPECT_EQ(sky.boss.view.health, sky.boss.view.maxHealth - 800);
    EXPECT_EQ(sky.boss.view.phase, 2);
    EXPECT_FALSE(killed);
    while (!killed) ASSERT_GT(sim::DamageBoss(sky.boss, sky.arena, 900, 2, sky.tick, killed), 0);
    EXPECT_EQ(sky.boss.view.state, BossState::Fall);
    EXPECT_EQ(sky.boss.wins, 1u);
    EXPECT_FALSE(sky.boss.view.sealed);
    EXPECT_TRUE(sim::BossStoppers(sky.boss.view, sky.arena, sky.tick).empty());
    // The arena is made new once the party is down; the dragon is gone for 10 minutes.
    bool reset = false;
    sky.Run(sky.tick + 600, [&](uint32_t) { return players; }, [&](uint32_t, const sim::BossEvents& e) { reset = reset || e.reset; });
    EXPECT_FALSE(reset);
    for (sim::GoblinTarget& p : players) p.feet = sky.arena.gather;
    sky.Run(sky.tick + 2, [&](uint32_t) { return players; }, [&](uint32_t, const sim::BossEvents& e) { reset = reset || e.reset; });
    EXPECT_TRUE(reset);
    ASSERT_TRUE(sky.Until(BossState::Gone, players));
    EXPECT_EQ(sky.boss.view.end - sky.boss.view.start, sim::BossRules{}.goneTicks);
}

// Nobody alive on the arena for 3 s: lost. It flies home, whole again, and the arena is made new.
TEST(Boss, AnEmptyArenaLosesTheFight) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    std::vector<sim::GoblinTarget> players = {Player(1, sky.At(6, 0)), Player(2, sky.At(-6, 0))};
    ASSERT_TRUE(sky.Until(BossState::Lap, players));
    bool killed = false;
    sim::DamageBoss(sky.boss, sky.arena, 900, 1, sky.tick, killed);
    players[0].alive = false;
    uint32_t lost = 0;
    const auto watch = [&](uint32_t t, const sim::BossEvents& e) {
        if (e.lost) lost = t;
        EXPECT_EQ(e.lost, e.reset);
    };
    sky.Run(sky.tick + 300, [&](uint32_t) { return players; }, watch);
    EXPECT_EQ(lost, 0u) << "one still stands";
    players[1].feet = sky.arena.gather;
    const uint32_t from = sky.tick;
    sky.Run(sky.tick + 200, [&](uint32_t) { return players; }, watch);
    EXPECT_EQ(lost, from + sim::BossRules{}.lostTicks);
    EXPECT_EQ(sky.boss.members, 0u);
    ASSERT_TRUE(sky.Until(BossState::Perch, players, 400));
    EXPECT_EQ(sky.boss.view.health, sim::BossRules{}.health);
    EXPECT_EQ(sky.boss.view.phase, 1);
}

// A player who stays on the arena after the win holds the reset back, but no second fight starts on the broken floor.
TEST(Boss, TheArenaIsMadeNewBeforeTheDragonComesBack) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    const std::vector<sim::GoblinTarget> players = {Player(1, sky.At(6, 0))};
    ASSERT_TRUE(sky.Until(BossState::Lap, players));
    bool killed = false;
    sim::DamageBoss(sky.boss, sky.arena, 2000, 1, sky.tick, killed);
    ASSERT_TRUE(killed);
    uint32_t resets = 0;
    const sim::BossRules rules;
    const auto watch = [&](uint32_t, const sim::BossEvents& e) { resets += e.reset ? 1u : 0u; };
    sky.Run(sky.tick + rules.fallTicks + rules.deadTicks + rules.goneTicks - 10, [&](uint32_t) { return players; }, watch);
    EXPECT_EQ(resets, 0u) << "a player stands on it";
    EXPECT_EQ(sky.boss.view.state, BossState::Gone);
    sky.Run(sky.tick + 30, [&](uint32_t) { return players; }, watch);
    EXPECT_EQ(resets, 1u);
    EXPECT_EQ(sky.boss.fights, 1u);
}

// The way in: open for 10 s, then shut; who waits at it gets 5 s, at most once in 15. A member who falls past the
// gallery comes back to it.
TEST(Boss, TheSealAndTheFall) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    const sim::BossRules rules;
    std::vector<sim::GoblinTarget> players = {Player(1, sky.At(6, 0))};
    ASSERT_TRUE(sky.Until(BossState::Wake, players));
    const uint32_t start = sky.boss.fightStart;
    sky.Run(start + rules.sealAfter - 1, [&](uint32_t) { return players; });
    EXPECT_FALSE(sky.boss.view.sealed);
    sky.Run(start + rules.sealAfter + 2, [&](uint32_t) { return players; });
    EXPECT_TRUE(sky.boss.view.sealed);
    players.push_back(Player(2, 0.5f * (sky.arena.portal.min + sky.arena.portal.max)));
    const glm::vec3 way = sky.arena.gather - players[1].feet;
    players[1].feet = sky.arena.gather - 0.5f * glm::vec3(way.x, 0.0f, way.z);
    ASSERT_TRUE(sky.arena.AtPortal(players[1].feet)) << "on the way from the gathering place to the seal";
    uint32_t open = 0, opened = 0;
    bool before = true;
    sky.Run(sky.tick + 1800, [&](uint32_t) { return players; }, [&](uint32_t, const sim::BossEvents&) {
        open += sky.boss.view.sealed ? 0u : 1u;
        opened += before && !sky.boss.view.sealed ? 1u : 0u;
        before = sky.boss.view.sealed;
    });
    EXPECT_EQ(opened, 2u);
    EXPECT_EQ(open, 2u * rules.sealOpenTicks);
    std::vector<uint8_t> rescued;
    players[1].feet.y = sky.arena.galleryFloor - 5.0f;   // no member: the shaft is its own way
    players.push_back(Player(3, sky.At(5, 5)));
    sky.Run(sky.tick + 1, [&](uint32_t) { return players; });
    players[2].feet = sky.At(25, 0, -20.0f);
    sky.Run(sky.tick + 1, [&](uint32_t) { return players; }, [&](uint32_t, const sim::BossEvents& e) { rescued = e.rescues; });
    EXPECT_EQ(rescued, std::vector<uint8_t>{3});
}

// A volume's way names where the dragon is when a shot arrives: in the flight a ball of fire that is led meets it, and one
// aimed at the place it leaves does not.
TEST(Boss, AVolumesWayLeadsTheShot) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    const std::vector<sim::GoblinTarget> players = {Player(1, sky.At(6, 0))};
    ASSERT_TRUE(sky.Until(BossState::Lap, players));
    float worst = 0.0f, least = 1.0e9f;
    sky.Run(sky.tick + 400, [&](uint32_t) { return players; }, [&](uint32_t t, const sim::BossEvents&) {
        if (sky.boss.view.attack.kind != sim::BossAttackKind::None || sky.boss.view.state != BossState::Lap) return;   // its head turns for a strip
        const std::vector<sim::SpellStopper> now = sim::BossStoppers(sky.boss.view, sky.arena, t), then = sim::BossStoppers(sky.boss.view, sky.arena, t + 45);
        const sim::SpellStopper& chest = now[4];
        worst = std::max(worst, glm::length(chest.feet + 45.0f * (chest.velocity + 45.0f * chest.turn) - then[4].feet));
        least = std::min(least, glm::length(chest.feet - then[4].feet));
    });
    EXPECT_LT(worst, 1.5f) << "inside the chest's 2.4 m";
    EXPECT_GT(least, 10.0f);
}

// The way holds over the end of the launch: a shot led in its last ticks meets the dragon where its lap has taken it.
TEST(Boss, AVolumesWayHoldsFromTheLaunchIntoTheLap) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    const std::vector<sim::GoblinTarget> players = {Player(1, sky.At(6, 0))};
    ASSERT_TRUE(sky.Until(BossState::Launch, players));
    constexpr uint32_t kAhead = 40;
    std::vector<sim::SpellStopper> led;   // tick by tick from the launch's last kAhead ticks
    std::vector<glm::vec3> real;
    uint32_t from = 0;
    sky.Run(sky.tick + 400, [&](uint32_t) { return players; }, [&](uint32_t t, const sim::BossEvents&) {
        const sim::BossView& v = sky.boss.view;
        if (v.state == BossState::Launch && t + kAhead >= v.end && led.empty()) from = t;
        if (from == 0 || t < from) return;
        const std::vector<sim::SpellStopper> volumes = sim::BossStoppers(v, sky.arena, t);
        if (volumes.empty()) return;
        if (v.state == BossState::Launch) led.push_back(volumes[4]);
        real.push_back(volumes[4].feet);
    });
    ASSERT_FALSE(led.empty());
    ASSERT_GT(real.size(), led.size() + kAhead);
    float worst = 0.0f;
    for (size_t i = 0; i < led.size(); ++i) {
        const float d = static_cast<float>(kAhead);
        worst = std::max(worst, glm::length(led[i].feet + d * (led[i].velocity + d * led[i].turn) - real[i + kAhead]));
    }
    EXPECT_LT(worst, 1.5f) << "inside the chest's 2.4 m";
}

// The hit volumes lie on the dragon in every state of the fight, and a blast counts its best volume only.
TEST(Boss, TheVolumesFollowTheDragon) {
    Sky sky;
    ASSERT_TRUE(sky.initialized);
    const std::vector<sim::GoblinTarget> players = {Player(1, sky.At(6, 0))};
    EXPECT_TRUE(sim::BossStoppers(sky.boss.view, sky.arena, sky.tick).empty()) << "the ambient dragon stops nothing";
    ASSERT_TRUE(sky.Until(BossState::Wake, players));
    sky.Run(sky.tick + 70 * 60, [&](uint32_t) { return players; }, [&](uint32_t t, const sim::BossEvents&) {
        const std::vector<sim::SpellStopper> balls = sim::BossStoppers(sky.boss.view, sky.arena, t);
        ASSERT_EQ(balls.size(), 6u);
        const glm::vec3 body = sim::BossStanceAt(sky.boss.view, sky.arena, t).pose.position;
        for (const sim::SpellStopper& s : balls) {
            EXPECT_EQ(s.goblin, sim::kBossId);
            EXPECT_LT(glm::length(s.feet - body), 17.0f);
        }
        double far = 0.0;
        const glm::dvec3 eye = glm::dvec3(sky.At(6, 0, 1.6f));
        const glm::vec3 to = glm::normalize(glm::vec3(glm::dvec3(balls[4].feet + glm::vec3(0.0f, balls[4].radius, 0.0f)) - eye));
        EXPECT_TRUE(sim::RayBoss(balls, eye, to, 200.0, far));
    });
}

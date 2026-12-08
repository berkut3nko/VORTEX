// fx:wildlife (ambient.md "Wildlife", [amb-4]): the brain of rabbits and deer, the spawner and the butterflies.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <vector>

import vortex.fx;

using namespace vortex;

namespace {
    /// Flat forest ground at y = 2, with a lake (not walkable) for x > 40.
    fx::GroundSample FlatForest(float x, float /*z*/) { return {x <= 40.0f, 2.0f, true}; }

    fx::Animal MakeAnimal(fx::AnimalKind kind, glm::vec3 at, uint32_t id = 1) {
        fx::Animal a;
        a.id = id;
        a.kind = kind;
        a.position = at;
        return a;
    }

    void RunFor(fx::Animal& a, const fx::WildlifeSenses& senses, float seconds, const fx::GroundQuery& ground) {
        for (float t = 0.0f; t < seconds; t += 1.0f / 60.0f) fx::StepAnimal(a, 1.0f / 60.0f, senses, ground);
    }
}

TEST(Wildlife, AnimalFleesFromAPlayerItNoticesAndCalmsDownFarAway) {
    for (const fx::AnimalKind kind : {fx::AnimalKind::Rabbit, fx::AnimalKind::Deer}) {
        fx::Animal a = MakeAnimal(kind, {0.0f, 2.0f, 0.0f});
        const fx::AnimalSpec spec = fx::SpecOf(kind);
        fx::WildlifeSenses senses;
        senses.hasPlayer = true;
        senses.player = glm::vec3(0.0f, 2.0f, spec.notice - 1.0f);   // south of it
        const fx::StepEvents ev = fx::StepAnimal(a, 1.0f / 60.0f, senses, FlatForest);
        EXPECT_TRUE(ev.fled);
        EXPECT_EQ(a.state, fx::AnimalState::Flee);
        RunFor(a, senses, 1.5f, FlatForest);
        EXPECT_LT(a.position.z, -2.0f) << "it runs north, away from the player";
        EXPECT_GT(a.speed, 0.6f * spec.fleeSpeed);
        RunFor(a, senses, 10.0f, FlatForest);
        EXPECT_NE(a.state, fx::AnimalState::Flee) << "the flight ends";
        EXPECT_FLOAT_EQ(a.position.y, 2.0f);
    }
}

TEST(Wildlife, ABlastKillsInsideItsRadiusAndScaresFurtherOut) {
    fx::Animal near = MakeAnimal(fx::AnimalKind::Rabbit, {0.0f, 2.0f, 0.0f}, 1);
    fx::Animal far = MakeAnimal(fx::AnimalKind::Deer, {20.0f, 2.0f, 0.0f}, 2);
    fx::Animal outOfReach = MakeAnimal(fx::AnimalKind::Deer, {-35.0f, 2.0f, 0.0f}, 3);
    const fx::WildBlast blasts[] = {{{1.5f, 2.5f, 0.0f}, 1.2f}};
    fx::WildlifeSenses senses;
    senses.blasts = blasts;
    EXPECT_TRUE(fx::StepAnimal(near, 1.0f / 60.0f, senses, FlatForest).killed);
    EXPECT_EQ(near.state, fx::AnimalState::Dead);
    const fx::StepEvents ev = fx::StepAnimal(far, 1.0f / 60.0f, senses, FlatForest);
    EXPECT_FALSE(ev.killed);
    EXPECT_TRUE(ev.fled);
    EXPECT_FALSE(fx::StepAnimal(outOfReach, 1.0f / 60.0f, senses, FlatForest).fled);
    // A dead animal stays dead and still.
    senses.blasts = {};
    const glm::vec3 at = near.position;
    RunFor(near, senses, 1.0f, FlatForest);
    EXPECT_EQ(near.state, fx::AnimalState::Dead);
    EXPECT_EQ(near.position, at);
}

TEST(Wildlife, NeverWalksIntoWaterOrUpACliff) {
    // Ground: walkable for x <= 40 (a lake beyond); a cliff 3 m high for z < -10.
    const fx::GroundQuery ground = [](float x, float z) { return fx::GroundSample{x <= 40.0f, z < -10.0f ? 5.0f : 2.0f, true}; };
    fx::Animal a = MakeAnimal(fx::AnimalKind::Deer, {36.0f, 2.0f, 0.0f});
    fx::WildlifeSenses senses;
    senses.hasPlayer = true;
    senses.player = glm::vec3(30.0f, 2.0f, 0.0f);   // west of it: it runs east, into the lake
    RunFor(a, senses, 6.0f, ground);
    EXPECT_LE(a.position.x, 40.0f);
    EXPECT_FLOAT_EQ(a.position.y, 2.0f);
    fx::Animal b = MakeAnimal(fx::AnimalKind::Rabbit, {0.0f, 2.0f, -8.0f}, 9);
    senses.player = glm::vec3(0.0f, 2.0f, -2.0f);    // south of it: it runs north, up the cliff
    RunFor(b, senses, 5.0f, ground);
    EXPECT_GE(b.position.z, -10.0f);
    EXPECT_FLOAT_EQ(b.position.y, 2.0f);
}

TEST(Wildlife, WandersAndGrazesWithoutAThreatTheSameInEveryRun) {
    const auto walk = [] {
        fx::Animal a = MakeAnimal(fx::AnimalKind::Rabbit, {0.0f, 2.0f, 0.0f}, 77);
        RunFor(a, fx::WildlifeSenses{}, 60.0f, FlatForest);
        return a;
    };
    const fx::Animal a = walk();
    const fx::Animal b = walk();
    EXPECT_EQ(a.position, b.position);
    EXPECT_EQ(a.step, b.step);
    EXPECT_GT(glm::length(glm::vec2(a.position.x, a.position.z)), 0.5f) << "it moved";
    EXPECT_LT(glm::length(glm::vec2(a.position.x, a.position.z)), 60.0f) << "at walking pace";
}

TEST(Wildlife, SpawnerKeepsItsCapsOnForestGroundAndRemovesTheFarAndTheDead) {
    fx::WildlifeConfig config;
    config.seed = 5;
    fx::WildlifeSpawner spawner(config);
    const fx::GroundQuery forest = [](float x, float z) { return fx::GroundSample{true, 0.0f, x > 0.0f && std::abs(z) < 200.0f}; };
    fx::WildlifeSenses senses;
    senses.hasPlayer = true;
    std::vector<uint32_t> alive;
    for (int i = 0; i < 60 * 60; ++i) {
        spawner.Update(1.0f / 60.0f, senses, forest);
        for (const fx::WildlifeEvent& e : spawner.Events()) {
            if (e.kind == fx::WildlifeEvent::Kind::Spawned) {
                EXPECT_GT(e.position.x, 0.0f) << "only on forest ground";
                const float r = glm::length(glm::vec2(e.position.x, e.position.z));
                EXPECT_GT(r, config.ringMin - 5.0f);
                EXPECT_LT(r, config.ringMax + 5.0f);
            }
        }
        EXPECT_LE(spawner.Count(fx::AnimalKind::Rabbit), config.maxRabbits);
        EXPECT_LE(spawner.Count(fx::AnimalKind::Deer), config.maxDeer);
    }
    // Full, or one group short (an animal that wandered past the despawn distance is replaced on a later try).
    EXPECT_GE(spawner.Count(fx::AnimalKind::Rabbit), config.maxRabbits - 2);
    EXPECT_GE(spawner.Count(fx::AnimalKind::Deer), config.maxDeer - 2);
    ASSERT_FALSE(spawner.Animals().empty());

    // A blast on an animal kills it; it is removed in the same update, after its Killed event.
    const fx::Animal target = spawner.Animals()[0];
    const fx::WildBlast blasts[] = {{target.position, 2.0f}};
    senses.blasts = blasts;
    spawner.Update(1.0f / 60.0f, senses, forest, false);
    bool killed = false, removed = false;
    for (const fx::WildlifeEvent& e : spawner.Events()) {
        killed |= e.kind == fx::WildlifeEvent::Kind::Killed && e.id == target.id;
        removed |= e.kind == fx::WildlifeEvent::Kind::Removed && e.id == target.id && killed;
    }
    EXPECT_TRUE(killed);
    EXPECT_TRUE(removed);
    EXPECT_EQ(spawner.Find(target.id), nullptr);
    EXPECT_GE(spawner.Killed(), 1u);

    // The player walks away: everything past the despawn distance goes.
    senses.blasts = {};
    senses.player = glm::vec3(-500.0f, 0.0f, 0.0f);
    spawner.Update(1.0f / 60.0f, senses, forest, false);
    EXPECT_TRUE(spawner.Animals().empty());
}

TEST(Wildlife, ButterfliesStayNearTheirAnchor) {
    for (uint32_t id = 1; id < 20; ++id) {
        for (double t = 0.0; t < 120.0; t += 0.05) {
            const fx::ButterflyPose p = fx::ButterflyAt(id, t);
            EXPECT_LE(std::sqrt(p.offset.x * p.offset.x + p.offset.z * p.offset.z), 1.6f + 1.0e-4f);
            EXPECT_GE(p.offset.y, 0.2f - 1.0e-4f);
            EXPECT_LE(p.offset.y, 1.3f + 1.0e-4f);
            EXPECT_GE(p.flap, -1.0f);
            EXPECT_LE(p.flap, 1.0f);
        }
    }
    EXPECT_NE(fx::ButterflyAt(1, 3.0).offset, fx::ButterflyAt(2, 3.0).offset);
}

TEST(Wildlife, AnAnimalWithNoWalkableGroundAroundStaysPutAndStaysFinite) {
    // Unloaded ground: every query is not walkable. A player in reach makes it want to flee, but it has nowhere to go.
    const auto nowhere = [](float, float) { return fx::GroundSample{false, 0.0f, false}; };
    for (const fx::AnimalKind kind : {fx::AnimalKind::Rabbit, fx::AnimalKind::Deer}) {
        fx::Animal a = MakeAnimal(kind, {5.0f, 2.0f, 5.0f});
        fx::WildlifeSenses senses;
        senses.hasPlayer = true;
        senses.player = glm::vec3(5.0f, 2.0f, 7.0f);
        RunFor(a, senses, 5.0f, nowhere);
        EXPECT_NEAR(a.position.x, 5.0f, 1.0e-4f);
        EXPECT_NEAR(a.position.z, 5.0f, 1.0e-4f);
        EXPECT_FLOAT_EQ(a.position.y, 2.0f);
        EXPECT_TRUE(std::isfinite(a.yaw));
        EXPECT_TRUE(std::isfinite(a.speed));
        EXPECT_NE(a.state, fx::AnimalState::Dead);
    }
}

TEST(Wildlife, AStillAnimalFollowsTheGroundWhenItChangesUnderIt) {
    float level = 2.0f;
    const fx::GroundQuery ground = [&](float, float) { return fx::GroundSample{true, level, true}; };
    fx::Animal a = MakeAnimal(fx::AnimalKind::Deer, {0.0f, 2.0f, 0.0f});
    a.timer = 100.0f;   // grazes, does not walk
    const fx::WildlifeSenses calm;
    RunFor(a, calm, 0.2f, ground);
    level = 0.5f;       // a spell lowers the ground under it
    RunFor(a, calm, fx::kGroundRecheck + 0.05f, ground);
    EXPECT_FLOAT_EQ(a.position.y, 0.5f);
    EXPECT_NEAR(a.position.x, 0.0f, 1.0e-4f);
    // A blast within the scare distance makes it sample at once.
    level = 1.25f;
    const fx::WildBlast blasts[] = {{{20.0f, 1.0f, 0.0f}, 1.0f}};
    fx::WildlifeSenses loud;
    loud.blasts = blasts;
    fx::StepAnimal(a, 1.0f / 60.0f, loud, ground);
    EXPECT_FLOAT_EQ(a.position.y, 1.25f);
}

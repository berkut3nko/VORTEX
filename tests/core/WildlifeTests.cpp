// fx:wildlife (ambient.md "Wildlife", [amb-4], [amb-5]): the brain of rabbits and deer, the herds and the butterflies.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <span>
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

namespace {
    /// Forest everywhere west of x = 300, open land east of it, a lake for z > 400.
    fx::GroundSample Woods(float x, float z) { return {z <= 400.0f, 1.0f, x < 300.0f}; }

    /// One client's wildlife: its viewer's feet, the other players' feet, from `start` s of session time to `end`.
    struct WildClient {
        fx::WildlifeSpawner spawner;
        glm::vec3 viewer{0.0f};
        std::vector<glm::vec3> others;
        explicit WildClient(uint32_t seed, glm::vec3 at) : spawner(Config(seed)), viewer(at) {}
        static fx::WildlifeConfig Config(uint32_t seed) {
            fx::WildlifeConfig c;
            c.seed = seed;
            return c;
        }
        void Run(double from, double to) {
            fx::WildlifeSenses senses;
            senses.hasPlayer = true;
            senses.player = viewer;
            senses.others = others;
            for (double t = from; t < to; t += 1.0 / 60.0) spawner.Update(t, 1.0f / 60.0f, senses, Woods, Woods);
        }
    };
}

// [amb-5] The owner's playtest of 2026-12-08: players saw different animals. Two clients of one session, standing 50 m
// apart and joined 40 s apart, show the same animals: the same ids, kinds and places at the same session time.
TEST(Wildlife, TwoClientsShowTheSameAnimalsWhereverTheyStandAndWheneverTheyJoined) {
    int common = 0, compared = 0;
    for (const uint32_t seed : {1337u, 2u, 3u}) {
        WildClient a(seed, {0.0f, 1.0f, 0.0f});
        WildClient b(seed, {50.0f, 1.0f, 10.0f});
        a.others = {b.viewer};
        b.others = {a.viewer};
        a.Run(1000.0, 1100.0);
        b.Run(1040.0, 1100.0);
        for (const fx::Animal& x : a.spawner.Animals()) {
            const fx::Animal* y = b.spawner.Find(x.id);
            if (y == nullptr) continue;
            ++common;
            EXPECT_EQ(x.kind, y->kind);
            EXPECT_TRUE(x.herd && y->herd);
            // A flight is each client's own; an animal on its plan on both is in one place.
            if (x.offPlan || y->offPlan || x.state == fx::AnimalState::Flee || y->state == fx::AnimalState::Flee) continue;
            ++compared;
            EXPECT_LT(glm::length(x.position - y->position), 0.01f) << "animal " << x.id << " of seed " << seed;
        }
    }
    EXPECT_GE(common, 4) << "the clients' herd cells overlap";
    EXPECT_GE(compared, 3);
    WildClient a(1337, {0.0f, 1.0f, 0.0f});
    a.Run(1000.0, 1000.5);
    // Another session's seed brings other herds.
    WildClient c(7, {0.0f, 1.0f, 0.0f});
    c.Run(1000.0, 1000.5);
    for (const fx::Animal& x : c.spawner.Animals()) EXPECT_EQ(a.spawner.Find(x.id), nullptr);
}

TEST(Wildlife, AHerdComesFromTheSeedAndTheCellOnForestGroundOnly) {
    fx::WildlifeConfig config;
    config.seed = 99;
    std::vector<fx::HerdAnimal> first, again;
    int groups = 0, deer = 0, rabbits = 0;
    for (int cz = -6; cz < 6; ++cz)
        for (int cx = -6; cx < 6; ++cx) {
            fx::HerdOfCell(config, {cx, cz}, Woods, first);
            fx::HerdOfCell(config, {cx, cz}, Woods, again);
            ASSERT_EQ(first.size(), again.size());
            for (size_t i = 0; i < first.size(); ++i) {
                EXPECT_EQ(first[i].id, again[i].id);
                EXPECT_EQ(first[i].home, again[i].home);
                EXPECT_NE(first[i].id & 0x80000000u, 0u);
                EXPECT_GE(first[i].home.x, static_cast<float>(cx) * config.cell);
                EXPECT_LT(first[i].home.x, static_cast<float>(cx + 1) * config.cell);
            }
            if (first.empty()) continue;
            ++groups;
            const bool isDeer = first[0].kind == fx::AnimalKind::Deer;
            (isDeer ? deer : rabbits) += 1;
            EXPECT_LE(first.size(), isDeer ? 3u : 2u);
        }
    EXPECT_GT(groups, 30);
    EXPECT_GT(deer, 5);
    EXPECT_GT(rabbits, 10);
    // No group on open land (x >= 300 m: cells 7 and on).
    for (int cx = 7; cx < 12; ++cx) {
        fx::HerdOfCell(config, {cx, 0}, Woods, first);
        EXPECT_TRUE(first.empty());
    }
}

TEST(Wildlife, AHerdAnimalsPlanStaysNearItsHomeAtItsWalkingPace) {
    fx::WildlifeConfig config;
    config.seed = 4;
    std::vector<fx::HerdAnimal> herd;
    int animals = 0;
    for (int cx = 0; cx < 6; ++cx) {
        fx::HerdOfCell(config, {cx, 1}, Woods, herd);
        for (const fx::HerdAnimal& h : herd) {
            ++animals;
            const fx::AnimalSpec spec = fx::SpecOf(h.kind);
            const float reach = h.kind == fx::AnimalKind::Deer ? 9.0f : 5.0f;
            fx::HerdPose last = fx::HerdPoseAt(h, 5000.0, Woods);
            float walked = 0.0f;
            for (double t = 5000.05; t < 5300.0; t += 0.05) {
                const fx::HerdPose p = fx::HerdPoseAt(h, t, Woods);
                EXPECT_LE(glm::length(p.at - h.home), reach + 1.0e-3f);
                const float step = glm::length(p.at - last.at);
                EXPECT_LE(step, spec.walkSpeed * 0.05f + 1.0e-3f) << "no jump at " << t;
                walked += step;
                EXPECT_TRUE(p.speed == 0.0f || p.speed == spec.walkSpeed);
                last = p;
            }
            EXPECT_GT(walked, 10.0f) << "it wanders";
        }
    }
    EXPECT_GE(animals, 3);
}

TEST(Wildlife, AFrightenedHerdAnimalFleesAndComesBackToItsPlan) {
    fx::WildlifeConfig config;
    config.seed = 4;
    std::vector<fx::HerdAnimal> herd;
    for (int cx = 0; cx < 8 && herd.empty(); ++cx) fx::HerdOfCell(config, {cx, 2}, Woods, herd);
    ASSERT_FALSE(herd.empty());
    fx::Animal a;
    a.id = herd[0].id;
    a.kind = herd[0].kind;
    a.herd = true;
    a.plan = herd[0];
    double t = 200.0;
    const fx::HerdPose start = fx::HerdPoseAt(a.plan, t, Woods);
    a.position = glm::vec3(start.at.x, 1.0f, start.at.y);
    fx::WildlifeSenses calm, scared;
    const glm::vec3 other(start.at.x + 3.0f, 1.0f, start.at.y);   // another player beside it
    scared.others = std::span(&other, 1);
    const fx::StepEvents ev = fx::StepHerdAnimal(a, start, 1.0f / 60.0f, scared, Woods);
    EXPECT_TRUE(ev.fled);
    EXPECT_EQ(a.state, fx::AnimalState::Flee);
    for (int i = 0; i < 60; ++i) fx::StepHerdAnimal(a, fx::HerdPoseAt(a.plan, t += 1.0 / 60.0, Woods), 1.0f / 60.0f, scared, Woods);
    EXPECT_GT(glm::length(glm::vec2(a.position.x, a.position.z) - fx::HerdPoseAt(a.plan, t, Woods).at), 3.0f) << "it ran off its plan";
    EXPECT_TRUE(a.offPlan);
    // The player goes: within 40 s the animal is back where its plan has it.
    for (int i = 0; i < 40 * 60; ++i) fx::StepHerdAnimal(a, fx::HerdPoseAt(a.plan, t += 1.0 / 60.0, Woods), 1.0f / 60.0f, calm, Woods);
    EXPECT_FALSE(a.offPlan);
    const fx::HerdPose now = fx::HerdPoseAt(a.plan, t, Woods);
    EXPECT_LT(glm::length(glm::vec2(a.position.x, a.position.z) - now.at), 1.0e-4f);
}

TEST(Wildlife, AKilledHerdAnimalStaysGoneAndTheFarGo) {
    WildClient a(21, {0.0f, 1.0f, 0.0f});
    fx::WildlifeConfig config = WildClient::Config(21);
    a.Run(0.0, 1.0);
    ASSERT_FALSE(a.spawner.Animals().empty());
    const fx::Animal target = a.spawner.Animals()[0];
    const fx::WildBlast blasts[] = {{target.position, 2.0f}};
    fx::WildlifeSenses senses;
    senses.hasPlayer = true;
    senses.player = a.viewer;
    senses.blasts = blasts;
    a.spawner.Update(1.0, 1.0f / 60.0f, senses, Woods, Woods);
    bool killed = false, removed = false;
    for (const fx::WildlifeEvent& e : a.spawner.Events()) {
        killed |= e.kind == fx::WildlifeEvent::Kind::Killed && e.id == target.id;
        removed |= e.kind == fx::WildlifeEvent::Kind::Removed && e.id == target.id && killed;
    }
    EXPECT_TRUE(killed);
    EXPECT_TRUE(removed);
    a.Run(1.1, 60.0);
    EXPECT_EQ(a.spawner.Find(target.id), nullptr) << "it stays gone";
    a.Run(60.0, 1.2 + static_cast<double>(config.gone) + 1.0);
    EXPECT_NE(a.spawner.Find(target.id), nullptr) << "and comes back";
    // The viewer walks away: every animal goes with its cell.
    a.viewer = glm::vec3(-2000.0f, 1.0f, 0.0f);
    a.Run(400.0, 400.1);
    for (const fx::Animal& x : a.spawner.Animals()) EXPECT_LT(glm::length(glm::vec2(x.position.x, x.position.z) - glm::vec2(-2000.0f, 0.0f)), 200.0f);
}

TEST(Wildlife, ButterfliesComeFromTheSeedTheCellAndTheMinute) {
    std::vector<fx::ButterflySpot> x, y;
    int seen = 0;
    for (int c = -10; c < 10; ++c) {
        fx::ButterfliesOfCell(5, {c, 3}, 700.0, x);
        fx::ButterfliesOfCell(5, {c, 3}, 700.0, y);
        ASSERT_EQ(x.size(), y.size());
        for (size_t i = 0; i < x.size(); ++i) {
            EXPECT_EQ(x[i].id, y[i].id);
            EXPECT_EQ(x[i].at, y[i].at);
            EXPECT_GE(x[i].at.x, static_cast<float>(c) * fx::kButterflyCell);
            EXPECT_LT(x[i].at.x, static_cast<float>(c + 1) * fx::kButterflyCell);
        }
        seen += static_cast<int>(x.size());
    }
    EXPECT_GT(seen, 5);
    // Ten minutes on, other butterflies.
    int same = 0;
    for (int c = -10; c < 10; ++c) {
        fx::ButterfliesOfCell(5, {c, 3}, 700.0, x);
        fx::ButterfliesOfCell(5, {c, 3}, 1300.0, y);
        for (const fx::ButterflySpot& s : x)
            for (const fx::ButterflySpot& t : y) same += s.id == t.id ? 1 : 0;
    }
    EXPECT_EQ(same, 0);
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

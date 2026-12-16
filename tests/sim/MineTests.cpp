// The goblin mine (goblin-mines.md) in a simulation. "The kit: timber and gear": the Great Dig's scaffold under the load
// check (shred.md Part 4b) carries itself as it is generated, and a cut post takes at most the bays it stands between.
// "The goblins": every goblin stands on a floor at its home, and a player in any hall keeps the set awake.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

import vortex.voxel;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVs = voxel::kDefaultVoxelSize;

    /// The mine under flat ground at turn 0 (u is x, v is z), the window loaded round the Great Dig's scaffold.
    struct MineYard {
        explicit MineYard(glm::vec3 focus = {21.0f, -10.0f, 5.0f}) : simulation(Config()) {
            voxel::BenchStructure s;
            s.kind = voxel::LandStructureKind::GoblinDungeon;
            voxel::BenchOptions options;
            options.threads = 2;
            options.checks = false;
            bench = std::make_shared<const voxel::BenchResult>(voxel::RunStructureBench(s, voxel::BenchTerrain{}, options));
            for (const voxel::FortRoom& r : bench->plan.rooms)
                if (std::string_view(r.name) == "dig") floor = r.floor;
            initialized = bench->error.empty() && simulation.Initialize(voxel::CreateBenchGenerator(bench));
            if (initialized) simulation.World().LoadBlocking(glm::dvec3(At(focus.x, focus.y, focus.z)));
        }
        static sim::SimulationConfig Config() {
            sim::SimulationConfig config;
            config.chunkCapacity = 2048;
            config.maxParticles = 0;
            config.jobThreads = 3;
            config.world.voxelSize = kVs;
            config.world.windowSize = {10, 10, 10};
            config.physics.maxBodies = 2048;
            config.physics.maxBodyPairs = 4096;
            config.physics.maxContactConstraints = 4096;
            config.physics.threads = 1;
            return config;
        }
        /// World metres of a place `h` over the Great Dig's floor.
        glm::vec3 At(float u, float v, float h) const { return {bench->middle.x + u, floor + h, bench->middle.y + v}; }
        glm::ivec3 Voxel(float u, float v, float h) const { return glm::ivec3(glm::floor(At(u, v, h) / kVs)); }
        uint8_t Get(float u, float v, float h) { return simulation.World().GetVoxel(Voxel(u, v, h)); }
        sim::BlastResult Shoot(glm::vec3 at, float radius) {
            const voxel::SphereQ sphere{glm::ivec3(glm::floor(at / kVs * 16.0f)), uint16_t(std::lround(radius / kVs * 16.0f))};
            return sim::Blast(simulation, sphere, voxel::QuantizePower(6.0f));
        }
        /// The deck's plank voxels over a bay (2.5 m from u = 15 on) at `h` over the floor.
        int DeckVoxels(int bay, float h) {
            int n = 0;
            for (float u = 15.0625f + 2.5f * float(bay); u < 17.5f + 2.5f * float(bay); u += kVs)
                for (float v = -11.9375f; v < -10.0f; v += kVs) n += Get(u, v, h) != 0 ? 1 : 0;
            return n;
        }

        std::shared_ptr<const voxel::BenchResult> bench;
        float floor = 0.0f;
        bool initialized = false;
        sim::Simulation simulation;
    };

    constexpr float kDecks[] = {2.75f, 5.375f, 8.0f, 10.625f};
}

TEST(Structure, AFreshScaffoldCarriesItself) {
    MineYard mine;
    ASSERT_TRUE(mine.initialized) << mine.bench->error;
    for (const float deck : kDecks) EXPECT_EQ(mine.DeckVoxels(4, deck - 0.0625f), 20 * 16) << "the deck at " << deck << " m";
    // A small blast in a plank beside the far posts makes the load check look at the whole scaffold.
    const sim::BlastResult blast = mine.Shoot(mine.At(26.25f, -11.0f, 5.3125f), 0.3f);
    ASSERT_FALSE(blast.ops.empty());
    EXPECT_TRUE(blast.islandsSearched);
    EXPECT_EQ(blast.search.neckSkipped, 0u);
    EXPECT_EQ(blast.search.neckFlowBudget, 0u);
    EXPECT_EQ(mine.simulation.IslandSearchCheck().neckReleases, 0u) << "the load check releases nothing of a fresh scaffold";
    for (const float deck : kDecks)
        for (int bay = 0; bay < 4; ++bay) EXPECT_EQ(mine.DeckVoxels(bay, deck - 0.0625f), 20 * 16) << "bay " << bay << " at " << deck << " m";
}

// The load check counts weight and shear, so the planks carry a bay whose posts are cut; a bay cut off at its decks falls
// and takes no other bay with it.
TEST(Structure, ACutBayFallsAloneAndItsDecksCarryCutPosts) {
    MineYard mine;
    ASSERT_TRUE(mine.initialized) << mine.bench->error;
    const auto last = [&] {
        int left = 0;
        for (const float deck : kDecks) left += mine.DeckVoxels(4, deck - 0.0625f);
        return left;
    };
    const int whole = last();
    ASSERT_EQ(whole, 4 * 20 * 16);
    // The 4 posts of the last bay and the brace between them, cut under the first deck.
    for (const float u : {27.375f, 26.25f, 25.125f})
        for (const float v : {-11.875f, -10.125f}) EXPECT_FALSE(mine.Shoot(mine.At(u, v, 1.25f), 0.8f).search.neckDeferred);
    for (const float u : {27.375f, 25.125f})
        for (const float v : {-11.875f, -10.125f}) EXPECT_EQ(mine.Get(u, v, 1.25f), 0) << "the post is cut";
    EXPECT_GE(last(), whole * 9 / 10) << "the decks carry the bay";
    // The frame between it and the next bay, cut at every deck.
    for (const float deck : kDecks) EXPECT_FALSE(mine.Shoot(mine.At(25.125f, -11.0f, deck), 1.5f).search.neckDeferred);
    const int left = last();
    std::printf("Scaffold: %d of %d plank voxels of the cut bay left, %u released by load\n", left, whole,
                mine.simulation.IslandSearchCheck().neckReleases);
    EXPECT_EQ(left, 0) << "the bay falls";
    for (const float deck : kDecks)
        for (int bay = 0; bay < 3; ++bay)
            EXPECT_GE(mine.DeckVoxels(bay, deck - 0.0625f), 20 * 16 * 9 / 10) << "bay " << bay << " at " << deck << " m stands";
}

// The Great Dig's gear hangs: the bell on its beam from wall to wall, the bucket on the crane's rope. A small blast in the
// timber makes the load check look at all of it, and it releases nothing.
TEST(Structure, TheFreshBellAndCraneCarryThemselves) {
    struct Case { glm::vec3 focus, shot, lo, hi; };
    const Case cases[] = {{{33.0f, 0.0f, 9.0f}, {33.0f, 6.0f, 11.75f}, {32.25f, -3.75f, 9.4f}, {33.75f, -2.25f, 11.8f}},     // the bell
                          {{22.0f, 4.0f, 4.0f}, {22.0f, 5.0f, 4.0f}, {21.5f, 1.5f, 2.25f}, {22.5f, 2.5f, 6.5f}}};            // the bucket and its rope
    for (const Case& c : cases) {
        MineYard mine(c.focus);
        ASSERT_TRUE(mine.initialized) << mine.bench->error;
        const auto count = [&] {
            int n = 0;
            for (float u = c.lo.x + 0.0625f; u < c.hi.x; u += kVs)
                for (float v = c.lo.y + 0.0625f; v < c.hi.y; v += kVs)
                    for (float h = c.lo.z + 0.0625f; h < c.hi.z; h += kVs) n += mine.Get(u, v, h) != 0 ? 1 : 0;
            return n;
        };
        const int whole = count();
        ASSERT_GT(whole, 60);
        const sim::BlastResult blast = mine.Shoot(mine.At(c.shot.x, c.shot.y, c.shot.z), 0.15f);
        ASSERT_FALSE(blast.ops.empty());
        EXPECT_TRUE(blast.islandsSearched);
        EXPECT_EQ(mine.simulation.IslandSearchCheck().neckReleases, 0u);
        EXPECT_EQ(count(), whole);
    }
}

namespace {
    /// The mine's site as the bench planned it (its homes are no part of a BenchResult).
    voxel::LandStructures MineSite(const voxel::BenchResult& bench) {
        voxel::LandStructures out;
        out.sites.push_back(voxel::PlanLandStructureAt(*bench.map, bench.land, voxel::LandStructureKind::GoblinDungeon, bench.middle, 0, 1u));
        return out;
    }
}

TEST(GoblinBrain, TheMinesGoblinsStandOnTheirFloorsAndAPlayerInAnyHallKeepsThemAwake) {
    glm::vec3 middle(0.0f);
    int stood = 0;
    for (const glm::vec3 focus : {glm::vec3(8.0f, 4.0f, 8.0f), glm::vec3(32.0f, 10.0f, 2.0f), glm::vec3(34.0f, -18.0f, 2.0f), glm::vec3(66.0f, 0.0f, -2.0f)}) {
        MineYard mine(focus);
        ASSERT_TRUE(mine.initialized) << mine.bench->error;
        const voxel::LandStructures site = MineSite(*mine.bench);
        const std::vector<voxel::GoblinHome> homes = voxel::PlanGoblins(site, &middle);
        ASSERT_EQ(homes.size(), voxel::kMaxGoblins);
        EXPECT_TRUE(homes.back().chief);
        const sim::FoeGround ground(mine.simulation.World());
        for (const voxel::GoblinHome& h : homes) {
            const glm::vec3 d = h.feet - mine.At(focus.x, focus.y, focus.z);
            if (std::max(std::abs(d.x), std::abs(d.z)) > 14.0f) continue;
            ++stood;
            float floor = 0.0f;
            ASSERT_TRUE(ground.Floor({h.feet.x, h.feet.z}, h.feet.y + 1.0f, h.feet.y - 1.0f, floor));
            EXPECT_NEAR(floor, h.feet.y, 0.01f) << "home (" << h.feet.x - mine.bench->middle.x << ", " << h.feet.z - mine.bench->middle.y << ")";
            const float tall = h.chief ? 1.65f : 1.2f;
            for (float y = 0.0625f; y < tall; y += kVs)
                EXPECT_EQ(mine.simulation.World().GetVoxel(glm::ivec3(glm::floor((h.feet + glm::vec3(0.0f, y, 0.0f)) / kVs))), 0);
        }
        // The dead do not come back round a player who stands in any hall, or on the way in.
        const sim::GoblinRules rules;
        std::vector<glm::vec3> places = site.sites[0].plan.walkTargets;
        places.push_back(site.sites[0].plan.walkFrom);
        for (const glm::vec3& p : places) EXPECT_LT(glm::length(p - middle), rules.emptyRadius - 3.0f);
    }
    EXPECT_GE(stood, 12);
}

// The fight in the far hall: a player at the mouth of the Mother Lode is seen, and the chief comes for it.
TEST(GoblinBrain, TheChiefFightsInTheMotherLode) {
    MineYard mine({66.0f, 0.0f, -2.0f});
    ASSERT_TRUE(mine.initialized) << mine.bench->error;
    glm::vec3 middle(0.0f);
    const std::vector<voxel::GoblinHome> homes = voxel::PlanGoblins(MineSite(*mine.bench), &middle);
    sim::GoblinSet set = sim::MakeGoblins(homes, middle);
    const sim::GoblinTarget player{1, mine.At(57.0f, 0.0f, -4.0f), true};
    std::vector<sim::GoblinHit> hits;
    for (uint32_t tick = 1; tick < 900; ++tick) sim::StepGoblins(set, mine.simulation.World(), std::span(&player, 1), tick, 1.0f / 60.0f, hits);
    EXPECT_LT(glm::length(set.goblins.back().feet - player.feet), 6.0f) << "the chief reached the player";
    EXPECT_FALSE(hits.empty());
}

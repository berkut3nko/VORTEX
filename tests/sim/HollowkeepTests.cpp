// Hollowkeep's template on the baked map (docs/design/castle-siege.md, fortress.md): the land generator stamps the
// castle's voxels, so the template carries only the mechanisms, the lights, the props and the spawn at the road's end.

#include <gtest/gtest.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <map>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>
#include <string>

import vortex.voxel;
import vortex.sim;
import vortex.scene;

using namespace vortex;

namespace {
    /// A plain (the starter region) with a mountain knoll on it, a ridge to the west, the sea to the south.
    voxel::LandSource KnollOnAPlain() {
        voxel::LandSource s;
        s.width = 200;
        s.height = 160;
        s.metresPerPixel = 5.0f;
        s.heights.resize(size_t(200) * 160);
        s.biomes.resize(s.heights.size());
        s.regions.resize(s.heights.size());
        for (int z = 0; z < 160; ++z)
            for (int x = 0; x < 200; ++x) {
                const size_t i = size_t(z) * 200 + size_t(x);
                if (z >= 140) {
                    s.heights[i] = -6.0f;
                    s.biomes[i] = uint8_t(voxel::LandBiome::Sea);
                    continue;
                }
                if (x < 70) {
                    s.heights[i] = 20.0f + float(std::min(70 - x, 30)) * 3.0f;
                    s.biomes[i] = uint8_t(voxel::LandBiome::Mountain);
                    s.regions[i] = 6;
                    continue;
                }
                s.heights[i] = 3.0f + float(x - 70) * 0.02f + float(140 - z) * 0.03f;
                s.biomes[i] = uint8_t(voxel::LandBiome::Grassland);
                s.regions[i] = 2;
                const float dx = float(x - 110), dz = float(z - 60);
                const float d = std::sqrt(dx * dx + dz * dz);
                if (d < 18.0f) {
                    s.heights[i] += 32.0f * (1.0f - d / 18.0f) - (dz > 0.0f ? dz * 0.2f : 0.0f);
                    s.biomes[i] = uint8_t(voxel::LandBiome::Mountain);
                    s.regions[i] = 6;
                }
            }
        s.starterRegion = 2;
        return s;
    }

    struct Baked {
        voxel::LandMap map;
        voxel::LandGeneratorSettings land;
        sim::RegionTemplate castle;
    };

    const Baked& Castle() {
        static const Baked b = [] {
            Baked out;
            out.map = voxel::BakeLand(KnollOnAPlain());
            voxel::MaterialLibrary library;
            out.land.materials = voxel::RegisterDefaultWorldMaterials(library);
            out.land.origin = voxel::LandWorldOrigin(out.map);
            out.castle = sim::HollowkeepTemplate(out.map, out.land);
            return out;
        }();
        return b;
    }
}

TEST(Hollowkeep, TheTemplateAddsOnlyWhatIsNotVoxels) {
    const Baked& b = Castle();
    ASSERT_TRUE(b.map.site.placed);
    ASSERT_TRUE(b.castle.sited);
    EXPECT_TRUE(b.castle.ops.empty()) << "the land generator stamps the castle";
    // The player arrives at the end of the land's road, on the bed of its last bend up to the outer gate.
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const glm::vec2 spawn(float(b.castle.spawn.x), float(b.castle.spawn.z));
    EXPECT_NEAR(float(b.castle.spawn.y), voxel::FortGroundAt(plan, spawn.x, spawn.y, voxel::LandHeight(b.map, b.land, spawn.x, spawn.y)) + 0.1f, 1.0e-3f);
    EXPECT_NEAR(float(b.castle.spawn.y), plan.arrive.y + 0.1f, 1.0e-3f);
}

TEST(Hollowkeep, ThePortcullisesAndTheirLeversPassTheAuthoringRule) {
    // G2's outer and inner portcullis and G3's, each with its own lever 3 m and more from it (castle-siege.md "Gates and doors").
    const Baked& b = Castle();
    ASSERT_EQ(b.castle.mechanisms.size(), 25u);
    for (size_t i = 0; i < 6; i += 2) {
        EXPECT_EQ(b.castle.mechanisms[i].desc.kind, sim::MechanismKind::Portcullis);
        EXPECT_EQ(b.castle.mechanisms[i + 1].desc.kind, sim::MechanismKind::Lever);
        EXPECT_EQ(b.castle.mechanisms[i + 1].link, int32_t(i));
    }
    std::string why;
    EXPECT_TRUE(sim::CheckMechanismAuthoring(b.castle, b.land.voxelSize, &why)) << why;
}

TEST(Hollowkeep, TheBasicBlastBreachesTheCastleWithoutReleasingIt) {
    // Tier 2 ashlar breaks under the basic blast (power 6.0), and the load check releases nothing from a 1.2 m hole in a
    // curtain face, a tower's shell, the keep's upper shell or a tower's roof (fortress.md "Material and structural integrity matrix").
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const float vs = b.land.voxelSize;
    std::vector<glm::vec3> shots;
    for (const voxel::FortRecord& r : plan.records) {
        if (r.shape == voxel::FortShape::Wall && r.half > 1.2f && r.gapHi < r.gapLo && shots.empty()) {
            const glm::vec2 d = glm::normalize(r.b - r.a);
            glm::vec2 n(d.y, -d.x);
            if (glm::dot(n, r.out) < 0.0f) n = -n;
            const glm::vec2 p = (r.a + r.b) * 0.5f + d * 1.5f + n * (r.half - 0.2f);
            shots.push_back(glm::vec3(p.x, voxel::FortWalk(r, glm::length(r.b - r.a) * 0.5f + 1.5f) - 3.0f, p.y));
        }
    }
    for (const voxel::FortRecord& r : plan.records) {
        if (r.shape != voxel::FortShape::Block) continue;
        if (r.block == voxel::FortBlock::Tower && shots.size() == 1) {
            const glm::vec2 p = r.a + r.b * (r.half - 0.3f);
            shots.push_back(glm::vec3(p.x, r.lo + 6.0f, p.y));
        }
        if (r.block == voxel::FortBlock::Keep) {
            const glm::vec2 p = r.a + glm::vec2(-r.b.y, r.b.x) * (r.half - 0.4f);
            shots.push_back(glm::vec3(p.x, r.lo + 15.0f, p.y));
        }
    }
    // And a tower's slate roof, half way up its slope.
    for (const voxel::FortRecord& r : plan.records)
        if (r.shape == voxel::FortShape::Roof && shots.size() == 3) {
            const glm::vec2 p = r.a + glm::vec2(-r.b.y, r.b.x) * (r.half * 0.5f);
            shots.push_back(glm::vec3(p.x, r.lo + r.height * r.half * 0.5f - 0.2f, p.y));
        }
    ASSERT_EQ(shots.size(), 4u);
    for (size_t i = 0; i < shots.size(); ++i) {
        const glm::vec3 shot = shots[i];
        sim::SimulationConfig config;
        config.chunkCapacity = 1536;
        config.maxParticles = 4096;
        config.jobThreads = 3;
        config.world.voxelSize = vs;
        config.world.windowSize = glm::ivec3(8, 8, 8);
        config.physics.maxBodies = 2048;
        config.physics.maxBodyPairs = 4096;
        config.physics.maxContactConstraints = 4096;
        config.physics.threads = 1;
        sim::Simulation simulation(config);
        ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
        simulation.World().LoadBlocking(glm::dvec3(shot));
        const voxel::SphereQ sphere{glm::ivec3(glm::floor(shot / vs * 16.0f)), uint16_t(std::lround(1.2f / vs * 16.0f))};
        const sim::BlastResult blast = sim::Blast(simulation, sphere, voxel::QuantizePower(6.0f));
        ASSERT_FALSE(blast.ops.empty());
        EXPECT_TRUE(blast.islandsSearched) << "at (" << shot.x << ", " << shot.y << ", " << shot.z << ")";
        // Masonry is solid; a roof is a shell 3 voxels thick, so the same blast meets fewer voxels there.
        EXPECT_GT(blast.ops[0].edits.size(), i == 3 ? 100u : 500u) << "the blast breaks through at (" << shot.x << ", " << shot.y << ", " << shot.z << ")";
        EXPECT_EQ(simulation.IslandSearchCheck().neckReleases, 0u) << "at (" << shot.x << ", " << shot.y << ", " << shot.z << ")";
        // The load check judged the network: nothing skipped or cut short by a budget (the ring of walls running out of
        // the window is support, as in the game's window).
        EXPECT_EQ(blast.search.neckSkipped, 0u);
        EXPECT_EQ(blast.search.neckFlowBudget, 0u);
        EXPECT_EQ(blast.search.neckExteriorBudget, 0u);
        EXPECT_FALSE(blast.search.neckDeferred);
    }
}

TEST(Hollowkeep, TheGuardroomsLeverLightsAndPropsStayUnderTheCaps) {
    // castle-siege.md "Crates, barrels and movable objects": at most 48 props, the plan's lights, the lever on the floor
    // of the chamber over G2's passage.
    const Baked& b = Castle();
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const float vs = b.land.voxelSize;
    EXPECT_GE(b.castle.objects.size(), 20u) << "most spots take their prop (a spot too steep or inside a wall stays empty)";
    EXPECT_LE(b.castle.objects.size(), plan.props.size());
    EXPECT_LE(plan.props.size(), 48u) << "the props' cap (castle-siege.md 'Interactions')";
    EXPECT_GE(b.castle.lights.size(), 7u);
    EXPECT_LE(b.castle.lights.size(), 28u) << "a light budget for the UHD 620 (castle-interiors.md \"Lights\")";
    ASSERT_EQ(b.castle.mechanisms.size(), 25u) << "3 portcullises and levers, 9 door leaves, 6 bars, 3 cauldrons, the bell's rope";
    size_t doors = 0, bars = 0, cauldrons = 0;
    for (const sim::TemplateMechanism& tm : b.castle.mechanisms) {
        doors += tm.desc.kind == sim::MechanismKind::Door ? 1u : 0u;
        bars += tm.barFor >= 0 ? 1u : 0u;
        cauldrons += tm.cauldron ? 1u : 0u;
        if (tm.cauldron) EXPECT_TRUE(tm.link < 0 && tm.barFor < 0 && tm.desc.kind == sim::MechanismKind::Lever);
        if (tm.barFor >= 0) EXPECT_EQ(b.castle.mechanisms[size_t(tm.barFor)].desc.kind, sim::MechanismKind::Door);
    }
    EXPECT_EQ(doors, 9u);
    EXPECT_EQ(bars, 6u);
    EXPECT_EQ(cauldrons, 3u);
    EXPECT_EQ(std::count_if(b.castle.mechanisms.begin(), b.castle.mechanisms.end(), [](const sim::TemplateMechanism& tm) { return tm.bell; }), 1);
    EXPECT_EQ(b.castle.mechanisms[1].spawnVoxel.y, int(std::floor(plan.guardLever.y / vs))) << "the lever stands on the chamber's floor";
}

TEST(Hollowkeep, ThePropsOfTheGateYardRestWhereTheyAreDropped) {
    // A prop dropped onto the generated voxels neither sinks into them nor is thrown out: after 2 s each one of the gate
    // yard's supply stacks is within 0.3 m of where it was made.
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    sim::SimulationConfig config;
    config.chunkCapacity = 1536;
    config.maxParticles = 4096;
    config.jobThreads = 3;
    config.world.voxelSize = b.land.voxelSize;
    config.world.windowSize = glm::ivec3(8, 8, 8);
    config.physics.maxBodies = 2048;
    config.physics.maxBodyPairs = 4096;
    config.physics.maxContactConstraints = 4096;
    config.physics.threads = 1;
    sim::Simulation simulation(config);
    ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
    const glm::vec3 yard3 = voxel::FortPlanPoint(plan, glm::vec3(37.5f, 2.0f, 1.25f));
    const glm::vec2 yard(yard3.x, yard3.z);
    const glm::dvec3 focus(yard3);
    simulation.World().LoadBlocking(focus);
    sim::RegionTemplate near;
    for (const sim::TemplateObject& o : b.castle.objects)
        if (glm::length(glm::vec2(float(o.position.x), float(o.position.z)) - yard) < 4.0f)
            // A model of its own: the static template's models outlive this simulation.
            near.objects.push_back({std::make_shared<voxel::VoxelModel>(o.model->Volume(), voxel::kWorldPalette, "prop"), o.position});
    ASSERT_GE(near.objects.size(), 6u) << "the timber and the cart of the supply stacks";
    const std::vector<scene::Entity> props = sim::CreateTemplateObjects(simulation, near);
    ASSERT_EQ(props.size(), near.objects.size());
    std::vector<glm::vec3> start;
    std::vector<glm::quat> turn;
    for (const scene::Entity e : props) {
        start.push_back(simulation.Scene().TryGet<scene::Transform>(e)->current.position);
        turn.push_back(simulation.Scene().TryGet<scene::Transform>(e)->current.rotation);
    }
    const std::array<glm::dvec3, 1> focusPoints = {focus};
    for (int i = 0; i < 120; ++i) simulation.Step(focusPoints);
    for (size_t i = 0; i < props.size(); ++i) {
        const glm::vec3 now = simulation.Scene().TryGet<scene::Transform>(props[i])->current.position;
        EXPECT_LT(glm::length(now - start[i]), 0.3f) << "prop " << i << " moved from " << start[i].x << " " << start[i].y << " " << start[i].z << " to " << now.x << " " << now.y << " " << now.z;
        EXPECT_GT(std::abs(glm::dot(simulation.Scene().TryGet<scene::Transform>(props[i])->current.rotation, turn[i])), 0.996f) << "prop " << i << " tipped (over 10 degrees)";
    }
}

TEST(Hollowkeep, CuttingTheWalkwaysStrutsDropsItsDeck) {
    // The timber walkway (castle-siege.md "Weak spots on walls"): the deck touches nothing but its 2 struts, so a blast that
    // cuts both under the deck frees it as one piece, within the designed-neck limit.
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    ASSERT_TRUE(plan.walkway);
    const float vs = b.land.voxelSize;
    sim::SimulationConfig config;
    config.chunkCapacity = 1536;
    config.maxParticles = 4096;
    config.jobThreads = 3;
    config.world.voxelSize = vs;
    config.world.windowSize = glm::ivec3(8, 8, 8);
    config.physics.maxBodies = 2048;
    config.physics.maxBodyPairs = 4096;
    config.physics.maxContactConstraints = 4096;
    config.physics.threads = 1;
    sim::Simulation simulation(config);
    ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
    const glm::vec3 shot(plan.walkwayStrut.x, plan.walkwayDeck - 1.5f, plan.walkwayStrut.y);
    simulation.World().LoadBlocking(glm::dvec3(shot));
    const voxel::SphereQ sphere{glm::ivec3(glm::floor(shot / vs * 16.0f)), uint16_t(std::lround(1.2f / vs * 16.0f))};
    const sim::BlastResult blast = sim::Blast(simulation, sphere, voxel::QuantizePower(6.0f));
    ASSERT_TRUE(blast.islandsSearched);
    size_t largest = 0;
    for (size_t i = 1; i < blast.ops.size(); ++i)
        if (blast.ops[i].op.kind == sim::WorldOpKind::Detach) largest = std::max(largest, blast.ops[i].edits.size());
    EXPECT_GT(largest, 1000u) << "the deck falls free as one piece";
    EXPECT_LT(largest, 45000u) << "within the designed-neck limit (worldgen.md)";
}

namespace {
    sim::SimulationConfig CastleConfig(float vs) {
        sim::SimulationConfig config;
        config.chunkCapacity = 1536;
        config.maxParticles = 4096;
        config.jobThreads = 3;
        config.world.voxelSize = vs;
        config.world.windowSize = glm::ivec3(8, 8, 8);
        config.physics.maxBodies = 2048;
        config.physics.maxBodyPairs = 4096;
        config.physics.maxContactConstraints = 4096;
        config.physics.threads = 1;
        return config;
    }
}

TEST(Hollowkeep, ASiegeShotOpensTheDrainGrate) {
    // The drain (castle-siege.md "Weak spots on walls" g): the basic blast (power 6.0) leaves the iron grate and its
    // granite frame; a siege-strength shot (power 9.0, over iron's 8.0) opens the crawl behind it.
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    ASSERT_TRUE(plan.culvert);
    const float vs = b.land.voxelSize;
    const voxel::FortRecord* crawl = nullptr;
    for (const voxel::FortRecord& r : plan.records)
        if (r.shape == voxel::FortShape::Tunnel && crawl == nullptr) crawl = &r;
    ASSERT_NE(crawl, nullptr);
    const glm::vec2 d = glm::normalize(crawl->b - crawl->a), n(-d.y, d.x);
    const glm::vec2 barXZ = crawl->a + d * 0.1f + n * 0.0625f;
    const glm::ivec3 bar(int(std::floor(barXZ.x / vs)), int(std::floor((crawl->lo + 0.5f) / vs)), int(std::floor(barXZ.y / vs)));
    for (const float power : {6.0f, 9.0f}) {
        sim::Simulation simulation(CastleConfig(vs));
        ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
        simulation.World().LoadBlocking(glm::dvec3(crawl->a.x, crawl->lo, crawl->a.y));
        ASSERT_EQ(simulation.World().GetVoxel(bar), b.land.materials.iron);
        const glm::vec2 at = crawl->a - d * 0.3f;
        const glm::vec3 shot(at.x, crawl->lo + 0.5f, at.y);
        const voxel::SphereQ sphere{glm::ivec3(glm::floor(shot / vs * 16.0f)), uint16_t(std::lround(1.2f / vs * 16.0f))};
        sim::Blast(simulation, sphere, voxel::QuantizePower(power));
        if (power < 7.0f)
            EXPECT_EQ(simulation.World().GetVoxel(bar), b.land.materials.iron) << "the basic blast leaves the grate";
        else
            EXPECT_EQ(simulation.World().GetVoxel(bar), 0) << "a siege shot opens it";
    }
}

TEST(Hollowkeep, CuttingTheShoredBaysPropsDropsTheBay) {
    // The mine (castle-siege.md R4): the bay stands on 2 wood props over its cellar in the tuff band, cut from its
    // neighbours by straight joints; a blast that cuts both props frees it as one piece within the designed-neck limit.
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const float vs = b.land.voxelSize;
    sim::Simulation simulation(CastleConfig(vs));
    ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
    const glm::vec3 shot = plan.shoredBay;
    simulation.World().LoadBlocking(glm::dvec3(shot));
    EXPECT_EQ(simulation.World().GetVoxel(glm::ivec3(glm::floor((shot - glm::vec3(0.0f, 3.5f, 0.0f)) / vs))), b.land.materials.tuff)
        << "the cellar's floor is tuff";
    const voxel::SphereQ sphere{glm::ivec3(glm::floor(shot / vs * 16.0f)), uint16_t(std::lround(1.2f / vs * 16.0f))};
    const sim::BlastResult blast = sim::Blast(simulation, sphere, voxel::QuantizePower(6.0f));
    ASSERT_TRUE(blast.islandsSearched);
    size_t largest = 0;
    for (size_t i = 1; i < blast.ops.size(); ++i)
        if (blast.ops[i].op.kind == sim::WorldOpKind::Detach) largest = std::max(largest, blast.ops[i].edits.size());
    EXPECT_GT(largest, 10000u) << "the bay falls as one piece";
    EXPECT_LT(largest, 45000u) << "within the designed-neck limit (worldgen.md)";
}

TEST(Hollowkeep, TheSlopDrainIsAWeakSpot) {
    // castle-interiors.md "The kitchen" (R6b): a blast in the duct carves less rock than the same blast in the solid
    // rock beside it, so an attacker in the chute pays less along it; nothing the load check releases there is larger
    // than the designed-neck limit, and the hall's floor over the kitchen does not fall.
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const float vs = b.land.voxelSize;
    size_t carved[2] = {0, 0};
    for (int k = 0; k < 2; ++k) {
        sim::Simulation simulation(CastleConfig(vs));
        ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
        // The duct's middle on its west leg, and the same height 1 m north of it in the rock.
        const glm::vec3 shot = voxel::FortFramePoint(plan, glm::vec3(62.0f, 0.625f, k == 0 ? 47.375f : 46.125f));
        simulation.World().LoadBlocking(glm::dvec3(shot));
        if (k == 0) EXPECT_EQ(simulation.World().GetVoxel(glm::ivec3(glm::floor(shot / vs))), 0) << "the duct is open";
        const voxel::SphereQ sphere{glm::ivec3(glm::floor(shot / vs * 16.0f)), uint16_t(std::lround(0.75f / vs * 16.0f))};
        const sim::BlastResult blast = sim::Blast(simulation, sphere, voxel::QuantizePower(6.0f));
        ASSERT_FALSE(blast.ops.empty());
        carved[k] = blast.ops[0].edits.size();
        size_t largest = 0;
        for (size_t i = 1; i < blast.ops.size(); ++i)
            if (blast.ops[i].op.kind == sim::WorldOpKind::Detach) largest = std::max(largest, blast.ops[i].edits.size());
        EXPECT_LT(largest, 45000u) << "within the designed-neck limit (worldgen.md)";
        EXPECT_EQ(simulation.IslandSearchCheck().neckReleases, 0u);
        const glm::vec3 floor = voxel::FortFramePoint(plan, glm::vec3(64.0f, 3.875f, 41.0f));
        EXPECT_NE(simulation.World().GetVoxel(glm::ivec3(glm::floor(floor / vs))), 0) << "the hall's floor stands";
    }
    EXPECT_LT(carved[0], carved[1]) << "the duct is cheaper to carve along than the rock";
}

TEST(Hollowkeep, TheSanctumFloorStaysClear) {
    // castle-interiors.md "Rules every room keeps" 3: the hold reads the feet's voxel, so inside the sanctum's box nothing
    // stands over its floor but the strip z 35-36.25 along the north wall (the strongboxes and the brazier), the keep's
    // stair and the undercroft's spiral; the rest is air up to 2 m.
    const Baked& b = Castle();
    ASSERT_TRUE(b.castle.hasSanctum);
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const float vs = b.land.voxelSize;
    sim::Simulation simulation(CastleConfig(vs));
    ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
    simulation.World().LoadBlocking(glm::dvec3(voxel::FortFramePoint(plan, glm::vec3(102.0f, 12.0f, 40.0f))));
    const auto near = [](float x, float z, float cx, float cz, float r) { return (x - cx) * (x - cx) + (z - cz) * (z - cz) < r * r; };
    size_t clear = 0, boxes = 0;
    for (float z = 35.0f + 0.5f * vs; z < 45.0f; z += vs)
        for (float x = 97.0f + 0.5f * vs; x < 107.0f; x += vs) {
            if (near(x, z, 105.5f, 43.5f, 1.5f + vs) || near(x, z, 98.5f, 43.5f, 1.25f + vs)) continue;   // the 2 stairs
            for (float y = 12.0f + 0.5f * vs; y < 14.0f; y += vs) {
                const glm::ivec3 v(glm::floor(voxel::FortFramePoint(plan, glm::vec3(x, y, z)) / vs));
                if (!sim::InSanctum(b.castle, v)) continue;
                const uint8_t id = simulation.World().GetVoxel(v);
                if (z < 36.25f) {
                    boxes += id == b.land.materials.oakIron ? 1u : 0u;
                    continue;
                }
                ++clear;
                ASSERT_EQ(id, 0) << "the sanctum's floor at " << x << " " << y << " " << z;
            }
        }
    EXPECT_GT(clear, 50000u);
    EXPECT_GT(boxes, 200u) << "the 3 strongboxes";
}

TEST(CastleFolk, HiddenOutsideTheOpenPhase) {
    // castle-interiors.md "Castle people": offline always drawn; in a session only in the event's Open phase (Warmup).
    for (uint8_t p = 0; p <= sim::kMaxRoundPhase; ++p) EXPECT_TRUE(sim::CastleFolkShown(false, sim::RoundPhase(p))) << int(p);
    EXPECT_TRUE(sim::CastleFolkShown(true, sim::RoundPhase::Warmup));
    for (const sim::RoundPhase p : {sim::RoundPhase::Countdown, sim::RoundPhase::Live, sim::RoundPhase::Ended, sim::RoundPhase::Muster})
        EXPECT_FALSE(sim::CastleFolkShown(true, p)) << sim::ToString(p);
}

TEST(Fort, ReadablesKeep2mFromEveryMechanism) {
    // castle-interiors.md "Rules every room keeps" 9: E never picks a mechanism when it means a note. Each mechanism's box is
    // its model's extent from its spawn voxel, either way round (a quarter turn swaps x and z).
    const Baked& b = Castle();
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const float vs = b.land.voxelSize;
    ASSERT_FALSE(plan.readables.empty());
    ASSERT_FALSE(b.castle.mechanisms.empty());
    for (const voxel::FortReadable& r : plan.readables)
        for (const sim::TemplateMechanism& tm : b.castle.mechanisms) {
            const glm::ivec3 size = tm.model ? tm.model->Size() : glm::ivec3(1);
            const int reach = std::max(size.x, size.z);
            const glm::vec3 lo = glm::vec3(tm.spawnVoxel - glm::ivec3(reach, 0, reach)) * vs;
            const glm::vec3 hi = glm::vec3(tm.spawnVoxel + glm::ivec3(reach, size.y, reach)) * vs;
            const glm::vec3 nearest = glm::clamp(r.at, lo, hi);
            EXPECT_GE(glm::length(r.at - nearest), 2.0f) << r.id;
        }
}

// [castle-7] The compass cuts Hollowkeep's wall runs into bays of about 4 m and leaves out the gate gaps, the doors
// and the weak spots (each has its own test).
TEST(Fort, TheCompassCutsTheWallsIntoBays) {
    const Baked& b = Castle();
    ASSERT_TRUE(b.map.site.placed);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const sim::SiegeCompassPlan compass = sim::MakeSiegeCompassPlan(plan);
    EXPECT_GE(compass.bays.size(), 40u);
    EXPECT_LE(compass.bays.size() + compass.breaches.size(), 256u) << "a mark's place is one byte";
    for (const sim::WallBay& bay : compass.bays) {
        EXPECT_GE(bay.length, 2.0f);
        EXPECT_LE(bay.length, 6.0f);
        EXPECT_NEAR(glm::length(bay.along), 1.0f, 1e-4f);
        EXPECT_NEAR(glm::dot(bay.along, bay.out), 0.0f, 1e-4f);
        for (const sim::CastleRoom& gate : compass.gates) {
            const glm::vec3 mid(bay.a.x + bay.along.x * 0.5f * bay.length, bay.top, bay.a.y + bay.along.y * 0.5f * bay.length);
            const bool inGate = mid.x > gate.min.x && mid.x < gate.max.x && mid.z > gate.min.z && mid.z < gate.max.z;
            EXPECT_FALSE(inGate) << "a bay in a gate gap";
        }
        for (const sim::CastleRoom& spot : compass.breaches) {
            const bool meets = spot.min.x < bay.box.max.x && spot.max.x > bay.box.min.x && spot.min.z < bay.box.max.z && spot.max.z > bay.box.min.z;
            EXPECT_FALSE(meets) << "a bay over a weak spot";
        }
    }
    std::printf("Fort: %zu wall bays\n", compass.bays.size());
}

// [castle-5] A cauldron's pour (castle-siege.md "Other interactions"): sim::CauldronCast, a Pitchfall of no player tapped
// straight down through its murder hole, lands pitch on the passage's floor under the hole and costs no mana; the
// fragile lights are the tunnel's 2 torches and the cistern's torch.
TEST(Hollowkeep, ACauldronPoursPitchThroughItsMurderHole) {
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    ASSERT_EQ(plan.cauldrons.size(), 3u);
    ASSERT_EQ(plan.fragileLights.size(), 3u);
    for (const uint32_t k : plan.fragileLights) EXPECT_LT(k, plan.lights.size());
    const float vs = b.land.voxelSize;
    const sim::TemplateMechanism* first = nullptr;
    for (const sim::TemplateMechanism& tm : b.castle.mechanisms)
        if (tm.cauldron && first == nullptr) first = &tm;
    ASSERT_NE(first, nullptr);
    sim::Simulation simulation(CastleConfig(vs));
    ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
    simulation.World().LoadBlocking(glm::dvec3(first->pourTo));
    const sim::SpellTable table = sim::BuildSpellTable(vs);
    sim::CastContext ctx;
    ctx.walls = sim::WindowWalls(simulation.World());
    const uint8_t pitch = simulation.WorldMaterialIds().pitch;
    const glm::ivec3 floor = simulation.World().WorldToVoxel(glm::dvec3(first->pourTo));
    const auto count = [&] {
        uint32_t n = 0;
        for (int z = floor.z - 16; z <= floor.z + 16; ++z)
            for (int y = floor.y - 2; y <= floor.y + 4; ++y)
                for (int x = floor.x - 16; x <= floor.x + 16; ++x) n += simulation.World().GetVoxel({x, y, z}) == pitch ? 1u : 0u;
        return n;
    };
    ASSERT_EQ(count(), 0u);
    const sim::SpellCast cast = sim::CauldronCast(first->pourFrom, sim::kSiegeDefenders, simulation.Tick());
    EXPECT_EQ(cast.player, 0);
    EXPECT_EQ(cast.spell, sim::kPitchfall);
    const sim::CastSpellResult r = sim::CastSpell(simulation, table, cast, ctx, {});
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
    const uint32_t landed = simulation.Tick() + r.flightTicks + 2;
    while (simulation.Tick() <= landed) {
        sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
        simulation.StepPhysics();
    }
    EXPECT_GT(count(), 20u) << "pitch on the passage's floor under the hole";
    const glm::vec3 hit = glm::vec3(r.hitQ) * (vs / 16.0f);
    EXPECT_LT(glm::length(glm::vec2(hit.x - first->pourTo.x, hit.z - first->pourTo.z)), 1.0f) << "it falls straight through the hole";
    EXPECT_LT(std::abs(hit.y - first->pourTo.y), 0.5f) << "onto the passage's floor";
}

TEST(Hollowkeep, BasicBlastsOpenTheOldGate) {
    // [castle-4] (castle-siege.md R2 "about 14 blasts on the brick"): basic blasts (1.0 m, power 6.0) from one stand
    // outside the filled-in old gate at the nearest brick of a walk slot through it (1.5 m wide, 2 m high) open it
    // within 16 (14 measured; a player who steps in after each blast needs fewer).
    const Baked& b = Castle();
    const auto map = std::make_shared<const voxel::LandMap>(b.map);
    const voxel::FortPlan plan = voxel::PlanFort(b.map, b.land);
    const float vs = b.land.voxelSize;
    ASSERT_GE(plan.routes.size(), 2u);
    const voxel::FortBox gate = plan.routes[1].open.at(0);
    sim::SimulationConfig config;
    config.chunkCapacity = 1536;
    config.maxParticles = 4096;
    config.jobThreads = 3;
    config.world.voxelSize = vs;
    config.world.windowSize = glm::ivec3(8, 8, 8);
    config.physics.maxBodies = 2048;
    config.physics.maxBodyPairs = 4096;
    config.physics.maxContactConstraints = 4096;
    config.physics.threads = 1;
    sim::Simulation simulation(config);
    ASSERT_TRUE(simulation.Initialize(voxel::CreateLandGenerator(map, b.land)));
    const glm::vec3 mid = (gate.min + gate.max) * 0.5f;
    simulation.World().LoadBlocking(glm::dvec3(mid));
    voxel::World& w = simulation.World();
    const voxel::MaterialLibrary& m = *w.Materials();
    // The slot: the box's middle 1.5 m across the way, its lowest 2 m, its whole depth.
    // The way runs through the box from the route's `from`: across x when `from` lies off its middle more on z.
    const bool alongX = std::abs(plan.routes[1].from.z - mid.z) >= std::abs(plan.routes[1].from.x - mid.x);
    voxel::FortBox slot = gate;
    if (alongX) { slot.min.x = mid.x - 0.75f; slot.max.x = mid.x + 0.75f; } else { slot.min.z = mid.z - 0.75f; slot.max.z = mid.z + 0.75f; }
    slot.max.y = slot.min.y + 2.0f;
    const auto solids = [&](const voxel::FortBox& box, glm::vec3* nearestTo, glm::vec3 from) {
        const glm::ivec3 a = w.WorldToVoxel(glm::dvec3(box.min)), c = w.WorldToVoxel(glm::dvec3(box.max) - glm::dvec3(0.01));
        uint32_t n = 0;
        float best = 1.0e9f;
        std::map<int, int> ids;
        for (int y = a.y; y <= c.y; ++y)
            for (int z = a.z; z <= c.z; ++z)
                for (int x = a.x; x <= c.x; ++x) {
                    const uint8_t id = w.GetVoxel({x, y, z});
                    if (!sim::WalkSolid(m, id)) continue;
                    ++n;
                    ++ids[id];
                    const glm::vec3 p(w.VoxelToWorld({x, y, z}) + glm::dvec3(0.5 * vs));
                    if (nearestTo && glm::length(p - from) < best) { best = glm::length(p - from); *nearestTo = p; }
                }
        return std::make_pair(n, ids);
    };
    // The outside: the box's side away from the ward (the route's `from`).
    // The eye 0.75 m out from the box's face on the route's side (its `from`), at a standing eye's height.
    const glm::vec3 from = plan.routes[1].from;
    const glm::vec3 eye = alongX ? glm::vec3(mid.x, slot.min.y + 1.6f, from.z < mid.z ? gate.min.z - 0.75f : gate.max.z + 0.75f)
                                 : glm::vec3(from.x < mid.x ? gate.min.x - 0.75f : gate.max.x + 0.75f, slot.min.y + 1.6f, mid.z);
    auto [start, ids] = solids(slot, nullptr, eye);
    std::string text;
    for (const auto& [id, n] : ids) text += " " + std::to_string(id) + "x" + std::to_string(n) + "(h" + std::to_string(m.Get(voxel::kWorldPalette, uint8_t(id)).hardness) + ")";
    std::printf("old gate box (%.2f %.2f %.2f)..(%.2f %.2f %.2f), slot solids %u:%s, eye (%.2f %.2f %.2f)\n", gate.min.x, gate.min.y, gate.min.z, gate.max.x,
                gate.max.y, gate.max.z, start, text.c_str(), eye.x, eye.y, eye.z);
    ASSERT_GT(start, 1000u) << "the old gate is filled in";
    int opened = 0;
    for (int k = 1; k <= 40; ++k) {
        glm::vec3 target(0.0f);
        const auto [left, _] = solids(slot, &target, eye);
        if (left * 20 <= start) {
            std::printf("slot open after %d blasts (%u of %u left)\n", k - 1, left, start);
            opened = k - 1;
            break;
        }
        const voxel::WorldRayHit hit = w.Raycast(glm::dvec3(eye), glm::normalize(target - eye), 12.0f);
        const glm::vec3 at = hit.hit ? glm::vec3(hit.position) : target;
        const voxel::SphereQ sphere{glm::ivec3(glm::floor(at / vs * 16.0f)), uint16_t(std::lround(1.0f / vs * 16.0f))};
        const sim::BlastResult blast = sim::Blast(simulation, sphere, voxel::QuantizePower(6.0f));
        size_t edits = 0;
        for (const auto& op : blast.ops) edits += op.edits.size();
        std::printf("blast %d at (%.2f %.2f %.2f) hit id %d: %zu ops, %zu edits, slot left %u\n", k, at.x, at.y, at.z, hit.hit ? int(w.GetVoxel(hit.voxel)) : -1,
                    blast.ops.size(), edits, left);
    }
    EXPECT_GT(opened, 0) << "the slot opened";
    EXPECT_LE(opened, 16) << "blasts to open the old gate";
}

// Building doors (mechanisms.md "Building doors") on a baked map: the land structures' doorways give doors, and two
// plans of the same map give the same doors (what a server and every client build without a message).
TEST(BuildingDoors, TheLandPlanGivesTheSameDoorsEveryTime) {
    const Baked& b = Castle();
    const voxel::LandStructures s1 = voxel::PlanLandStructures(b.map, b.land);
    const voxel::LandStructures s2 = voxel::PlanLandStructures(b.map, b.land);
    const std::vector<sim::BuildingDoor> d1 = sim::PlanBuildingDoors(s1, b.land.voxelSize, b.land.materials);
    const std::vector<sim::BuildingDoor> d2 = sim::PlanBuildingDoors(s2, b.land.voxelSize, b.land.materials);
    size_t doorways = 0, slabs = 0, traps = 0;
    for (const voxel::LandStructureSite& site : s1.sites) {
        if (site.group != voxel::LandStructureGroup::Dungeon && site.kind != voxel::LandStructureKind::VillageWall) doorways += site.plan.openings.size();
        if (site.kind == voxel::LandStructureKind::SummitTower) slabs += voxel::SummitTowerCourseOf(site).slabs.size();   // [tower-2d]
        const voxel::LandTraps t = voxel::LandTrapsOf(site);   // [trap-1]
        traps += t.blades.size() + t.crumbles.size();
    }
    ASSERT_GT(doorways, 0u) << "the map's structures cut doorways";
    size_t doors = 0, sliding = 0, trapDevices = 0, seals = 0;
    for (const sim::BuildingDoor& d : d1)
        (d.trap == sim::TrapKind::Seal ? seals : d.trap == sim::TrapKind::Slab ? sliding : d.trap == sim::TrapKind::None ? doors : trapDevices) += 1;
    EXPECT_EQ(sliding, slabs) << "the summit tower's sliding slabs";
    EXPECT_EQ(seals, 1u) << "the summit tower's roof seal";
    EXPECT_EQ(trapDevices, traps) << "the blades and crumbling blocks";
    EXPECT_GT(traps, 0u) << "the map's tower and dungeons hang traps";
    EXPECT_GT(doors, doorways / 2);
    EXPECT_LE(doors, doorways);
    ASSERT_EQ(d1.size(), d2.size());
    for (size_t i = 0; i < d1.size(); ++i) {
        EXPECT_EQ(d1[i].key, d2[i].key);
        EXPECT_EQ(d1[i].leaf.spawnVoxel, d2[i].leaf.spawnVoxel);
        EXPECT_EQ(d1[i].leaf.model->Size(), d2[i].leaf.model->Size());
        EXPECT_EQ(d1[i].leaf.desc.pivotQ, d2[i].leaf.desc.pivotQ);
        if (d1[i].trap != sim::TrapKind::None) continue;   // a slab or a trap: its middle is no doorway's
        // Every door stands where its doorway is: within a metre of its middle, on its sill.
        const glm::dvec3 spawn = glm::dvec3(d1[i].leaf.spawnVoxel) * static_cast<double>(b.land.voxelSize);
        EXPECT_LT(std::abs(spawn.y - d1[i].middle.y), static_cast<double>(b.land.voxelSize)) << i;
        EXPECT_LT(std::abs(spawn.x - d1[i].middle.x) + std::abs(spawn.z - d1[i].middle.z), 1.5) << i;
    }
}

namespace {
    std::string AccessText(const sim::AccessReport& r) {
        std::string text;
        for (const std::string& line : sim::AccessLines("knoll", r)) text += line + "\n";
        return text;
    }
    bool HasFault(const sim::AccessReport& r, sim::AccessFaultKind kind, const std::string& device) {
        return std::any_of(r.faults.begin(), r.faults.end(), [&](const sim::AccessFault& f) { return f.kind == kind && f.device == device; });
    }
}

namespace {
    /// The castle on the knoll with its 3 gate levers alone. The knoll is no place of the game: its terraces are too steep for
    /// the keep's stair. vortex_server --access-check walks the whole castle where the world has it.
    std::optional<sim::AccessReport> CheckGateLevers(const std::function<void(sim::Simulation&)>& edit = {}) {
        const Baked& b = Castle();
        return sim::CheckCastleAccess(std::make_shared<const voxel::LandMap>(b.map), b.land, false, [&](sim::Simulation& s, sim::AccessSetup& setup) {
            std::erase_if(setup.devices, [](const sim::AccessDevice& d) { return !d.name.starts_with("lever of the "); });
            setup.rooms.clear();
            setup.exceptions.clear();
            if (edit) edit(s);
        });
    }
}

TEST(Access, APlayerReachesEveryGateLeverAndItsGateOpensAWay) {
    const std::optional<sim::AccessReport> r = CheckGateLevers();
    ASSERT_TRUE(r.has_value());
    EXPECT_EQ(r->devices, 3u);
    EXPECT_TRUE(r->Proven()) << AccessText(*r);
}

TEST(Access, APlantedWallAroundALeverIsFound) {
    // The lever of G2's outer portcullis goes into a block of stone: no look ray picks it.
    const std::optional<sim::AccessReport> r = CheckGateLevers([](sim::Simulation& s) {
        const Baked& b = Castle();
        const glm::ivec3 v = b.castle.mechanisms[1].spawnVoxel;
        s.World().FillBox(v - glm::ivec3(6, 0, 6), v + glm::ivec3(10, 16, 10), b.land.materials.stone);
    });
    ASSERT_TRUE(r.has_value());
    EXPECT_TRUE(HasFault(*r, sim::AccessFaultKind::NotPicked, "lever of the outer portcullis") || HasFault(*r, sim::AccessFaultKind::NoWay, "lever of the outer portcullis"))
        << AccessText(*r);
}

namespace {
    /// The castle's mechanisms alone, without its walls.
    struct CastleBodies {
        std::unique_ptr<sim::Simulation> simulation;
        std::vector<scene::Entity> made;
        CastleBodies() {
            const Baked& b = Castle();
            sim::SimulationConfig config;
            config.chunkCapacity = 512;
            config.maxParticles = 0;
            config.world.voxelSize = b.land.voxelSize;
            config.world.windowSize = glm::ivec3(4, 4, 4);
            config.physics.threads = 1;
            simulation = std::make_unique<sim::Simulation>(config);
            EXPECT_TRUE(simulation->Initialize(voxel::CreateFlatGenerator(-64, b.land.materials.grass, b.land.materials.stone)));
            made = sim::CreateTemplateMechanisms(*simulation, b.castle);
        }
        int16_t Target(size_t i, uint32_t tick) const { return sim::TargetAt(*simulation->Scene().TryGet<scene::Mechanism>(made[i]), tick); }
        std::string Prompt(size_t i, uint32_t tick, const glm::dvec3* eye = nullptr) const {
            const sim::MechanismLabels labels(Castle().castle.mechanisms);
            bool greyed = false;
            return sim::UsePrompt(*simulation, {made[i], false, 1.0f}, tick, greyed, &labels, eye);
        }
        void Use(size_t i, uint32_t tick) const {
            std::vector<sim::MechanismChange> changes;
            const glm::dvec3 at(simulation->Scene().TryGet<scene::Transform>(made[i])->current.position);
            EXPECT_EQ(sim::ApplyUse(*simulation, {made[i], false, 1.0f}, at, tick, 6, changes), sim::UseResult::None) << i;
        }
        size_t Index(const std::string& name, bool bar = false) const {
            const auto& ms = Castle().castle.mechanisms;
            for (size_t i = 0; i < ms.size(); ++i)
                if (ms[i].name == name && (ms[i].barFor >= 0) == bar) return i;
            return ms.size();
        }
    };
}

TEST(OpenCastle, AGateAndItsLeverNameEachOther) {
    const CastleBodies c;
    EXPECT_EQ(c.Prompt(0, 10), "Outer portcullis - lever in the room above");
    EXPECT_EQ(c.Prompt(1, 10), "[E] Raise the outer portcullis");
    EXPECT_EQ(c.Prompt(3, 10), "[E] Raise the inner portcullis");
    EXPECT_EQ(c.Prompt(5, 10), "[E] Raise the upper ward's portcullis");
    const auto& ms = Castle().castle.mechanisms;
    for (size_t i = 0; i < ms.size(); ++i) {
        if (ms[i].cauldron) EXPECT_EQ(c.Prompt(i, 10), "[E] Tip the cauldron");
        if (ms[i].bell) EXPECT_EQ(c.Prompt(i, 10), "[E] Ring the bell");
        if (ms[i].barFor >= 0) EXPECT_EQ(c.Prompt(i, 10), "[E] Bar the door");
        if (ms[i].link >= 0 || ms[i].desc.kind == sim::MechanismKind::Portcullis) EXPECT_FALSE(ms[i].name.empty()) << i;
        if (ms[i].desc.kind == sim::MechanismKind::Portcullis) EXPECT_FALSE(ms[i].where.empty()) << i;
    }
}

TEST(OpenCastle, ADoorSaysThatItIsBarredFromTheOtherSideOnly) {
    const CastleBodies c;
    const size_t door = c.Index("postern"), bar = c.Index("postern", true);
    ASSERT_LT(door, c.made.size());
    ASSERT_LT(bar, c.made.size());
    const scene::Mechanism& m = *c.simulation->Scene().TryGet<scene::Mechanism>(c.made[door]);
    const glm::dvec3 barAt(c.simulation->Scene().TryGet<scene::Transform>(c.made[bar])->current.position);
    const glm::dvec3 hinge = glm::dvec3(m.spawnVoxel) * 0.125;
    const glm::dvec3 inside = barAt, outside = hinge + (hinge - barAt) * 3.0;
    c.Use(bar, 100);
    EXPECT_EQ(c.Prompt(door, 400, &outside), "Barred from the other side");
    EXPECT_NE(c.Prompt(door, 400, &inside), "Barred from the other side");
}

TEST(OpenCastle, TheKeeperRaisesALoweredGateAndDrawsAThrownBar) {
    const CastleBodies c;
    const auto& ms = Castle().castle.mechanisms;
    std::vector<sim::MechanismChange> changes;
    sim::OpenCastle(*c.simulation, c.made, 0, 6, changes);
    EXPECT_EQ(changes.size(), 6u) << "3 gates and their levers; no bar is thrown";
    for (size_t i = 0; i < 6; ++i) EXPECT_EQ(c.Target(i, 900), ms[i].desc.maxPos) << i;
    // A player lowers the outer portcullis and bars the postern. The keeper waits, then opens both, once.
    const size_t bar = c.Index("postern", true);
    c.Use(1, 1000);
    c.Use(bar, 1000);
    EXPECT_EQ(c.Target(0, 1200), ms[0].desc.minPos);
    changes.clear();
    for (uint32_t tick = 1001; tick < 1000 + sim::kCastleKeeperTicks; ++tick) sim::StepCastleKeeper(*c.simulation, c.made, tick, 6, changes);
    EXPECT_TRUE(changes.empty()) << "a gate stays down for a while";
    for (uint32_t tick = 1000 + sim::kCastleKeeperTicks; tick < 2000 + sim::kCastleKeeperTicks; ++tick) sim::StepCastleKeeper(*c.simulation, c.made, tick, 6, changes);
    EXPECT_EQ(changes.size(), 3u) << "the gate, its lever and the bar";
    const uint32_t late = 3000 + sim::kCastleKeeperTicks;
    EXPECT_EQ(c.Target(0, late), ms[0].desc.maxPos);
    EXPECT_EQ(c.Target(1, late), ms[1].desc.maxPos);
    EXPECT_EQ(c.Target(bar, late), ms[bar].desc.minPos);
    EXPECT_EQ(c.Prompt(1, late), "[E] Lower the outer portcullis") << "the lever's next use does what it says";
}

TEST(OpenCastle, TheClaimShutsAGateThatIsDownAndOneOnItsWayUp) {
    const CastleBodies c;
    const auto& ms = Castle().castle.mechanisms;
    std::vector<sim::MechanismChange> changes;
    sim::OpenCastle(*c.simulation, c.made, 0, 6, changes);
    const std::array levers = {c.made[1], c.made[3]};
    // A player lowered the outer gate; the inner one starts to rise a few ticks before the claim.
    c.Use(1, 1000);
    c.Use(3, 1000);
    c.Use(3, 1996);
    changes.clear();
    sim::ShutCastleGates(*c.simulation, levers, 2000, 6, changes);
    EXPECT_EQ(changes.size(), 2u) << "the inner gate and its lever";
    for (const size_t i : {size_t{0}, size_t{1}, size_t{2}, size_t{3}}) EXPECT_EQ(c.Target(i, 3000), ms[i].desc.minPos) << i;
}

TEST(OpenCastle, TheKeeperRaisesAGateWhoseLeverIsGone) {
    const CastleBodies c;
    std::vector<sim::MechanismChange> changes;
    sim::OpenCastle(*c.simulation, c.made, 0, 6, changes);
    c.Use(1, 1000);
    c.simulation->Scene().Destroy(c.made[1]);
    for (uint32_t tick = 1001; tick < 2000 + sim::kCastleKeeperTicks; ++tick) sim::StepCastleKeeper(*c.simulation, c.made, tick, 6, changes);
    EXPECT_EQ(c.Target(0, 3000 + sim::kCastleKeeperTicks), Castle().castle.mechanisms[0].desc.maxPos);
}

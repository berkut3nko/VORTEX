// Ropes in the simulation ([mech-2] offline part, docs/design/mechanisms.md "Ropes with physics", "Rope actions"):
// a load rope holds a body on one distance constraint, casts cut ropes by ray and sphere, a lost anchor or load cuts
// them, E on a cleat releases one, a cut chain jams its portcullis. GPU-free.

#include <gtest/gtest.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <glm/gtc/type_precision.hpp>

#include <array>
#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;
using scene::Entity;
using scene::kNoEntity;

namespace {
    constexpr float kRopeVoxel = 0.1f;

    sim::SimulationConfig RopeYardConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kRopeVoxel;
        config.world.windowSize = {8, 6, 8};
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    /// Flat stone ground (top at y = 10 m) and a stone beam at y 14.0 .. 14.2 m over x -2 .. 2 m, z -0.2 .. 0.2 m.
    struct RopeYard {
        RopeYard() : simulation(RopeYardConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(100, ids.stone, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, 10.0, 0.0));
            EXPECT_TRUE(sim::ApplyOp(simulation.World(), sim::WorldOp::Box({-20, 140, -2}, {20, 142, 2}, simulation.WorldMaterialIds().stone)).Complete());
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(0.0, 10.0, 0.0)};
            simulation.UpdateStreaming(focus);
            simulation.Terrain().Flush();
        }
        RopeYard(const RopeYard&) = delete;
        RopeYard& operator=(const RopeYard&) = delete;

        scene::Scene& Scene() { return simulation.Scene(); }
        /// A crate (8^3 voxels) hung 2 m below the anchor voxel (x, 140, 0) by its top centre.
        Entity HangCrate(int anchorX, uint8_t flags, Entity* load = nullptr) {
            const auto model = sim::CrateModel(simulation.WorldMaterialIds(), sim::PlaygroundScale(kRopeVoxel));
            const glm::dvec3 anchor = sim::RopeAnchorPoint(simulation.World(), {anchorX, 140, 0});
            const Entity crate = Scene().CreateVoxelObject({.model = model, .position = glm::vec3(anchor) - glm::vec3(0.4f, 2.8f, 0.4f)});
            if (load) *load = crate;
            return sim::CreateLoadRope(simulation, {anchorX, 140, 0}, crate, glm::vec3(4.0f, 8.0f, 4.0f), flags);
        }
        void Step(int ticks) {
            const std::array<glm::dvec3, 1> focus = {glm::dvec3(0.0, 10.0, 0.0)};
            for (int i = 0; i < ticks; ++i) {
                sim::StepRopes(simulation, simulation.Tick(), &cuts);
                simulation.Step(focus);
            }
        }
        glm::dvec3 Position(Entity e) { return glm::dvec3(Scene().TryGet<scene::Transform>(e)->current.position); }
        const scene::Rope& RopeOf(Entity rope) { return Scene().Registry().get<scene::Rope>(rope); }

        sim::Simulation simulation;
        bool initialized = false;
        std::vector<sim::RopeCutEvent> cuts;
    };
}

TEST(Rope, LoadHangsAtItsLength) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    Entity crate = kNoEntity;
    const Entity rope = y.HangCrate(0, 0, &crate);
    ASSERT_NE(rope, kNoEntity);
    EXPECT_NEAR(y.RopeOf(rope).length, 2.0f, 1.0e-3f);
    const glm::dvec3 start = y.Position(crate);
    y.Step(120);
    EXPECT_NEAR(y.Position(crate).y, start.y, 0.02) << "the rope holds it up";
    // Pushed sideways, it swings and stays within the rope's length of the anchor.
    y.simulation.Physics().AddImpulse(y.Scene().TryGet<scene::RigidBody>(crate)->body, glm::vec3(200.0f, 0.0f, 0.0f));
    for (int i = 0; i < 60; ++i) {
        y.Step(1);
        glm::dvec3 a, b;
        ASSERT_TRUE(sim::RopeEnds(y.simulation, rope, a, b));
        EXPECT_LE(glm::length(b - a), 2.0 + 0.02) << i;
    }
    EXPECT_TRUE(y.cuts.empty());
}

TEST(Rope, DirectShotCutsAHangingRope) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    Entity crate = kNoEntity;
    const Entity rope = y.HangCrate(0, 0, &crate);
    ASSERT_NE(rope, kNoEntity);
    y.Step(5);
    // A shot across the rope's middle (y 13.0), from 4 m south, aimed 5 cm beside it.
    std::vector<sim::RopeCutEvent> cuts;
    EXPECT_EQ(sim::CutRopesAlongRay(y.simulation, glm::dvec3(0.1, 13.0, 4.0), glm::vec3(0.0f, 0.0f, -1.0f), 20.0f, 10, &cuts), 1u);
    ASSERT_EQ(cuts.size(), 1u);
    EXPECT_EQ(cuts[0].cause, sim::RopeCutCause::Ray);
    EXPECT_NEAR(cuts[0].fraction, 0.5f, 0.05f);
    EXPECT_TRUE(y.RopeOf(rope).cut);
    EXPECT_FALSE(y.simulation.Physics().IsValid(y.RopeOf(rope).constraint));
    const double before = y.Position(crate).y;
    y.Step(40);
    EXPECT_LT(y.Position(crate).y, before - 0.5) << "the crate falls";
}

TEST(Rope, SkyBehindStillCutsAndMissesStayUncut) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity rope = y.HangCrate(0, 0);
    ASSERT_NE(rope, kNoEntity);
    EXPECT_EQ(sim::CutRopesAlongRay(y.simulation, glm::dvec3(0.4, 13.0, 4.0), glm::vec3(0.0f, 0.0f, -1.0f), 60.0f, 10), 0u)
        << "0.35 m beside it: a miss";
    EXPECT_FALSE(y.RopeOf(rope).cut);
    EXPECT_EQ(sim::CutRopesAlongRay(y.simulation, glm::dvec3(0.05, 13.0, 4.0), glm::vec3(0.0f, 0.0f, -1.0f), 60.0f, 10), 1u)
        << "a ray into the sky behind the rope cuts it";
}

TEST(Rope, RopeDoesNotStopTheCast) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity rope = y.HangCrate(0, 0);
    ASSERT_NE(rope, kNoEntity);
    // A stone wall 1.5 m behind the rope; the cast's ray passes the rope and hits the wall.
    ASSERT_TRUE(sim::ApplyOp(y.simulation.World(), sim::WorldOp::Box({-20, 100, -20}, {20, 140, -15}, y.simulation.WorldMaterialIds().stone))
                    .Complete());
    sim::ActionRequest request;
    request.eye = glm::dvec3(0.05, 13.0, 4.0);
    request.dir = glm::vec3(0.0f, 0.0f, -1.0f);
    sim::ActionAim aim;
    ASSERT_EQ(sim::AimAction(y.simulation, request, sim::OfflineAimRules(), aim), sim::ActionRefusal::None);
    EXPECT_NEAR(aim.point.z, -1.5, 0.01) << "the wall takes the cast";
    const sim::ActionOutcome outcome = sim::ResolveAction(y.simulation, sim::RulesContext{sim::PlayerTuning{}, {}, 10}, request, aim);
    ASSERT_EQ(outcome.blasts.size(), 1u);
    ASSERT_EQ(outcome.ropeCuts.size(), 1u);
    EXPECT_EQ(outcome.ropeCuts[0].rope, rope);
    EXPECT_TRUE(y.RopeOf(rope).cut);
}

TEST(Rope, SphereCutsARope) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity rope = y.HangCrate(0, 0);
    ASSERT_NE(rope, kNoEntity);
    const auto sphere = [](const glm::dvec3& c, double r) { return voxel::QuantizeSphere(c / static_cast<double>(kRopeVoxel), r / kRopeVoxel); };
    EXPECT_EQ(sim::CutRopesBySphere(y.simulation, sphere({1.5, 13.0, 0.0}, 1.2), 10), 0u) << "1.45 m away";
    EXPECT_FALSE(y.RopeOf(rope).cut);
    std::vector<sim::RopeCutEvent> cuts;
    EXPECT_EQ(sim::CutRopesBySphere(y.simulation, sphere({1.0, 13.5, 0.0}, 1.2), 10, &cuts), 1u);
    ASSERT_EQ(cuts.size(), 1u);
    EXPECT_EQ(cuts[0].cause, sim::RopeCutCause::Sphere);
    EXPECT_NEAR(cuts[0].fraction, 0.25f, 0.05f) << "the nearest point of the rope";
}

TEST(Rope, AnchorAirOrLoadGoneCutsTheRope) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity first = y.HangCrate(0, 0);
    Entity crate = kNoEntity;
    const Entity second = y.HangCrate(10, 0, &crate);
    ASSERT_NE(first, kNoEntity);
    ASSERT_NE(second, kNoEntity);
    ASSERT_TRUE(sim::ApplyOp(y.simulation.World(), sim::WorldOp::Box({-1, 140, -2}, {2, 142, 2}, 0)).Complete());
    y.Scene().Destroy(crate);
    y.Step(1);
    ASSERT_EQ(y.cuts.size(), 2u);
    EXPECT_EQ(y.cuts[0].rope, first);
    EXPECT_EQ(y.cuts[0].cause, sim::RopeCutCause::Anchor);
    EXPECT_FLOAT_EQ(y.cuts[0].fraction, 0.0f);
    EXPECT_EQ(y.cuts[1].rope, second);
    EXPECT_EQ(y.cuts[1].cause, sim::RopeCutCause::LoadGone);
    EXPECT_FLOAT_EQ(y.cuts[1].fraction, 1.0f);
}

TEST(Rope, CutStubGoesWithItsAnchor) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity rope = y.HangCrate(0, 0);
    ASSERT_NE(rope, kNoEntity);
    EXPECT_FLOAT_EQ(sim::RopeStubLength(y.simulation, y.RopeOf(rope)), 0.0f) << "uncut: no stub";
    sim::CutRope(y.simulation, rope, 0.6f, sim::RopeCutCause::Sphere, 10);
    EXPECT_NEAR(sim::RopeStubLength(y.simulation, y.RopeOf(rope)), 1.2f, 1.0e-3f) << "0.6 of 2 m hangs from the anchor";
    // The beam that held it is carved away: the stub goes with it (no rope hanging in the air).
    ASSERT_TRUE(sim::ApplyOp(y.simulation.World(), sim::WorldOp::Box({-1, 140, -2}, {2, 142, 2}, 0)).Complete());
    EXPECT_FLOAT_EQ(sim::RopeStubLength(y.simulation, y.RopeOf(rope)), 0.0f);
}

TEST(Rope, CleatReleasesWithE) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    Entity crate = kNoEntity;
    const Entity rope = y.HangCrate(0, scene::RopeFlag_Cleat, &crate);
    const Entity plain = y.HangCrate(10, 0);
    ASSERT_NE(rope, kNoEntity);
    ASSERT_NE(plain, kNoEntity);
    EXPECT_FALSE(sim::IsHoldable(y.simulation, crate, false)) << "a body on a rope is not a pick-up";

    // The eye 1.5 m south of the anchor, looking at it.
    const glm::dvec3 anchor = sim::RopeAnchorPoint(y.simulation.World(), {0, 140, 0});
    const glm::dvec3 eye = anchor + glm::dvec3(0.0, -0.8, 1.5);
    const glm::vec3 dir = glm::normalize(glm::vec3(anchor - eye));
    sim::UseTarget t;
    ASSERT_TRUE(sim::FindUseTarget(y.simulation, eye, dir, 10, t));
    EXPECT_EQ(t.kind, sim::UseTargetKind::Rope);
    EXPECT_EQ(t.entity, rope);
    bool greyed = true;
    EXPECT_EQ(sim::UsePrompt(y.simulation, t, 10, greyed), "[E] Release rope");
    EXPECT_FALSE(greyed);

    std::vector<sim::RopeCutEvent> cuts;
    EXPECT_EQ(sim::ReleaseRope(y.simulation, rope, 10, &cuts), sim::UseResult::None);
    ASSERT_EQ(cuts.size(), 1u);
    EXPECT_EQ(cuts[0].cause, sim::RopeCutCause::Released);
    EXPECT_FLOAT_EQ(cuts[0].fraction, 0.0f);
    EXPECT_EQ(sim::ReleaseRope(y.simulation, rope, 30, &cuts), sim::UseResult::NoTarget) << "a cut rope is no target";
    EXPECT_EQ(sim::ReleaseRope(y.simulation, plain, 30, &cuts), sim::UseResult::NoTarget) << "no cleat";
    sim::UseTarget after;
    EXPECT_FALSE(sim::FindUseTarget(y.simulation, eye, dir, 11, after) && after.kind == sim::UseTargetKind::Rope);
    EXPECT_TRUE(sim::IsHoldable(y.simulation, crate, false)) << "released, it can be picked up";
}

TEST(Rope, CutChainJamsTheGate) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    // A portcullis (16 x 24 x 1 voxels) raised 2 m, its chain from the beam to its top.
    scene::MechanismDesc d;
    d.kind = scene::MechanismKind::Portcullis;
    d.axis = 2;
    d.minPos = 0;
    d.maxPos = 320;
    d.openTicks = 180;
    d.closeTicks = 45;
    d.useBox = d.blockBox = {glm::ivec3(0), glm::ivec3(16, 24, 1)};
    d.hingeBox = {glm::ivec3(0, 23, 0), glm::ivec3(16, 24, 1)};
    d.pushAxis = 4;
    voxel::VoxelVolume volume(glm::ivec3(16, 24, 1));
    volume.FillBox(glm::ivec3(0), glm::ivec3(16, 24, 1), y.simulation.WorldMaterialIds().wood);
    const auto model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "gate");
    const Entity gate = y.Scene().CreateVoxelObject({.model = model, .position = {-0.8f, 10.0f, 1.0f}, .motion = physics::MotionType::Kinematic});
    ASSERT_TRUE(sim::MakeMechanism(y.simulation, gate, d, {-8, 100, 10}, 0, 320, 0));
    const Entity chain = sim::CreateChainRope(y.simulation, {0, 140, 0}, gate, glm::vec3(8.0f, 24.0f, 0.5f));
    ASSERT_NE(chain, kNoEntity);
    EXPECT_GT(y.RopeOf(chain).length, 0.5f);

    std::vector<sim::RopeCutEvent> cuts;
    sim::CutRope(y.simulation, chain, 0.5f, sim::RopeCutCause::Ray, 100, &cuts);
    const scene::Mechanism& m = *y.Scene().TryGet<scene::Mechanism>(gate);
    EXPECT_EQ(m.track.Newest().targetPos, 0) << "the gate drops";
    EXPECT_EQ(m.track.Newest().startTick, 101u);
    EXPECT_NE(m.track.Newest().flags & scene::MechanismFlag_Jammed, 0) << "and jams";
    EXPECT_EQ(sim::PositionAt(m, 101 + 45), 0);
    // [mech-2] session part: a server passes its mechanism lead, so the jam starts where every client sees it coming.
    const scene::MechanismSegment jam = m.track.Newest();
    sim::CutRope(y.simulation, chain, 0.5f, sim::RopeCutCause::Ray, 200, &cuts, 9);
    EXPECT_EQ(m.track.Newest(), jam) << "a cut rope is not cut twice";
}

TEST(Rope, DamagedLoadKeepsItsRope) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    Entity crate = kNoEntity;
    const Entity rope = y.HangCrate(0, 0, &crate);
    ASSERT_NE(rope, kNoEntity);
    y.Step(2);
    // A dent at the crate's bottom corner: the body is re-made, the attach point (top centre) stays.
    const glm::dvec3 corner = y.Position(crate) + glm::dvec3(0.05, 0.05, 0.05);
    ASSERT_GT(y.Scene().Damage(crate, corner, 0.25f).removed, 0u);
    y.Step(30);
    EXPECT_FALSE(y.RopeOf(rope).cut);
    EXPECT_TRUE(y.simulation.Physics().IsValid(y.RopeOf(rope).constraint));
    // A hit at the attach point: the rope loses its hold.
    glm::dvec3 a, b;
    ASSERT_TRUE(sim::RopeEnds(y.simulation, rope, a, b));
    y.Scene().Damage(crate, b - glm::dvec3(0.0, 0.05, 0.0), 0.3f);
    y.Step(1);
    EXPECT_TRUE(y.RopeOf(rope).cut);
}

// [mech-2] session part: the cut tests are integer (1/16 voxel, int128 products), so a server's replay decides the same.
TEST(Rope, CutTestIsIntegerExact) {
    using V = glm::i64vec3;
    // A point near a segment: the side, both ends and just outside, at the radius exactly.
    EXPECT_TRUE(sim::RopeSegmentMeetsSphere(V(0, 0, 0), V(100, 0, 0), V(50, 10, 0), 10));
    EXPECT_FALSE(sim::RopeSegmentMeetsSphere(V(0, 0, 0), V(100, 0, 0), V(50, 10, 0), 9));
    EXPECT_TRUE(sim::RopeSegmentMeetsSphere(V(0, 0, 0), V(100, 0, 0), V(110, 0, 0), 10));
    EXPECT_FALSE(sim::RopeSegmentMeetsSphere(V(0, 0, 0), V(100, 0, 0), V(110, 0, 1), 10));
    EXPECT_TRUE(sim::RopeSegmentMeetsSphere(V(0, 0, 0), V(100, 0, 0), V(-6, 8, 0), 10)) << "3-4-5 at the start cap";
    float fraction = -1.0f;
    EXPECT_TRUE(sim::RopeSegmentMeetsSphere(V(0, 0, 0), V(100, 0, 0), V(25, 3, 0), 10, &fraction));
    EXPECT_FLOAT_EQ(fraction, 0.25f);
    // Two segments: crossing at 10 apart (the interior test), touching at an end, parallel and apart.
    EXPECT_TRUE(sim::RopeSegmentsWithin(V(0, 0, 0), V(100, 0, 0), V(50, -50, 10), V(50, 50, 10), 10));
    EXPECT_FALSE(sim::RopeSegmentsWithin(V(0, 0, 0), V(100, 0, 0), V(50, -50, 10), V(50, 50, 10), 9));
    EXPECT_TRUE(sim::RopeSegmentsWithin(V(0, 0, 0), V(100, 0, 0), V(100, 0, 10), V(100, 50, 10), 10));
    EXPECT_FALSE(sim::RopeSegmentsWithin(V(0, 0, 0), V(100, 0, 0), V(0, 11, 0), V(100, 11, 0), 10));
    EXPECT_TRUE(sim::RopeSegmentsWithin(V(0, 0, 0), V(100, 0, 0), V(-50, 10, 0), V(300, 10, 0), 10)) << "parallel, overlapping";
    // The same far from the origin and with a 60 m ray at 0.125 m (7680 q) against a 16 m chain: translation keeps every answer.
    const V far(1'000'000, -20'000, 3'000'000);
    EXPECT_TRUE(sim::RopeSegmentsWithin(far, far + V(2048, 0, 0), far + V(1024, -3840, 15), far + V(1024, 3840, 15), 15));
    EXPECT_FALSE(sim::RopeSegmentsWithin(far, far + V(2048, 0, 0), far + V(1024, -3840, 16), far + V(1024, 3840, 16), 15));
    EXPECT_TRUE(sim::RopeSegmentMeetsSphere(far, far + V(0, -2048, 0), far + V(3, -1000, 4), 5));
    EXPECT_FALSE(sim::RopeSegmentMeetsSphere(far, far + V(0, -2048, 0), far + V(3, -1000, 5), 5));
    // RopeQ rounds metres to 1/16 voxel.
    EXPECT_EQ(sim::RopeQ(glm::dvec3(1.0, -0.5, 0.0625), 0.125), V(128, -64, 8));
}

TEST(Rope, TemplateRopesHangTheirLoadsAndChains) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    sim::RegionTemplate t;
    const uint8_t wood = y.simulation.WorldMaterialIds().wood;
    voxel::VoxelVolume box(glm::ivec3(4, 4, 4));
    box.FillBox(glm::ivec3(0), glm::ivec3(4), wood);
    sim::TemplateRope load;
    load.anchorVoxel = {0, 140, 0};
    load.load = std::make_shared<voxel::VoxelModel>(std::move(box), voxel::kWorldPalette, "box");
    load.drop = 1.0;
    load.flags = scene::RopeFlag_Cleat;
    t.ropes.push_back(load);
    sim::TemplateRope chain;
    chain.anchorVoxel = {5, 140, 0};
    chain.chain = 0;   // no mechanism given: not made
    t.ropes.push_back(chain);
    std::vector<Entity> loads;
    const std::vector<Entity> made = sim::CreateTemplateRopes(y.simulation, t, {}, &loads);
    ASSERT_EQ(made.size(), 2u);
    ASSERT_EQ(loads.size(), 2u);
    EXPECT_EQ(made[1], kNoEntity);
    EXPECT_EQ(loads[1], kNoEntity);
    ASSERT_NE(made[0], kNoEntity);
    ASSERT_NE(loads[0], kNoEntity);
    const scene::Rope& r = y.Scene().Registry().get<scene::Rope>(made[0]);
    EXPECT_EQ(r.load, loads[0]);
    EXPECT_EQ(r.flags, scene::RopeFlag_Cleat);
    EXPECT_NEAR(r.length, 1.0f, 1e-4f) << "the load hangs `drop` under the anchor point";
    glm::dvec3 a, b;
    ASSERT_TRUE(sim::RopeEnds(y.simulation, made[0], a, b));
    EXPECT_NEAR(b.y, a.y - 1.0, 1e-4);
    EXPECT_NEAR(b.x, a.x, 1e-4);
}

TEST(Rope, BothDrawbridgeChainsCutDropIt) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    // [mech-3] A drawbridge (16 x 2 x 16 voxels) standing up (p = 1024) on two chains from the beam to its far corners.
    scene::MechanismDesc d;
    d.kind = scene::MechanismKind::Drawbridge;
    d.pivotQ = {0, 0, 16 * 16};
    d.axis = 0;
    d.minPos = 0;
    d.maxPos = 1024;
    d.openTicks = 360;
    d.closeTicks = 240;
    d.useBox = d.blockBox = {glm::ivec3(0), glm::ivec3(16, 2, 16)};
    d.hingeBox = {glm::ivec3(0, 0, 15), glm::ivec3(16, 2, 16)};
    d.pushAxis = 2;
    voxel::VoxelVolume volume(glm::ivec3(16, 2, 16));
    volume.FillBox(glm::ivec3(0), glm::ivec3(16, 2, 16), y.simulation.WorldMaterialIds().planks);
    const auto model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "deck");
    const Entity deck = y.Scene().CreateVoxelObject({.model = model, .position = {-0.8f, 10.0f, -1.8f}, .motion = physics::MotionType::Kinematic});
    ASSERT_TRUE(sim::MakeMechanism(y.simulation, deck, d, {-8, 100, -18}, 0, 1024, 0));
    const Entity left = sim::CreateChainRope(y.simulation, {-8, 140, 0}, deck, glm::vec3(0.5f, 2.0f, 0.5f));
    const Entity right = sim::CreateChainRope(y.simulation, {7, 140, 0}, deck, glm::vec3(15.5f, 2.0f, 0.5f));
    ASSERT_NE(left, kNoEntity);
    ASSERT_NE(right, kNoEntity);
    const scene::Mechanism& m = *y.Scene().TryGet<scene::Mechanism>(deck);
    const scene::MechanismSegment standing = m.track.Newest();

    std::vector<sim::RopeCutEvent> cuts;
    sim::CutRope(y.simulation, left, 0.5f, sim::RopeCutCause::Ray, 100, &cuts, 6);
    EXPECT_EQ(m.track.Newest(), standing) << "one chain of two holds the bridge";
    sim::CutRope(y.simulation, right, 0.5f, sim::RopeCutCause::Sphere, 130, &cuts, 6);
    EXPECT_EQ(cuts.size(), 2u);
    EXPECT_EQ(m.track.Newest().startTick, 136u) << "the fall starts after the lead";
    EXPECT_EQ(m.track.Newest().targetPos, 0) << "down";
    EXPECT_EQ(m.track.Newest().durationTicks, sim::kChainDropTicks) << "in 1 s";
    EXPECT_NE(m.track.Newest().flags & scene::MechanismFlag_Jammed, 0) << "and jammed";
    EXPECT_EQ(sim::PositionAt(m, 136 + sim::kChainDropTicks), 0);
    EXPECT_EQ(sim::MechanismLayer(m, 150), physics::Layer::Rubble) << "a falling bridge is a ghost";
}

// ---------------------------------------------------------------------------------------------------------------------
//  [mech-5] Climbing ropes and the rope tool (mechanisms.md "Climbing: [mech-5] as built", "The rope tool: [mech-5] as
//  built").
// ---------------------------------------------------------------------------------------------------------------------

TEST(Rope, AFixedRopeGivesAClimbVolumeThatItsCutEnds) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity rope = sim::CreateFixedRope(y.simulation, {0, 140, 0}, 3.0f);
    ASSERT_NE(rope, kNoEntity);
    EXPECT_EQ(sim::CreateFixedRope(y.simulation, {0, 140, 0}, 0.0f), kNoEntity) << "no length: no rope";
    EXPECT_TRUE(y.RopeOf(rope).flags & scene::RopeFlag_Climb);
    ASSERT_EQ(y.simulation.Climbs().size(), 1u);
    const sim::ClimbVolume v = y.simulation.Climbs()[0];
    // q is 1/16 voxel (160 a metre here); the anchor point is the anchor voxel's bottom face centre, y = 14.0 m.
    EXPECT_EQ(v.minQ, glm::ivec3(8 - 72, 2240 - 480 - 288, 8 - 72));
    EXPECT_EQ(v.maxQ, glm::ivec3(8 + 72, 2240 - 280, 8 + 72));
    EXPECT_EQ(v.endTick, 0xFFFFFFFFu);
    glm::dvec3 a, b;
    ASSERT_TRUE(sim::RopeEnds(y.simulation, rope, a, b));
    EXPECT_NEAR(a.y - b.y, 3.0, 1e-6) << "it hangs straight down";
    y.Step(30);
    EXPECT_FALSE(y.RopeOf(rope).cut) << "a fixed rope has no load to lose";
    sim::CutRope(y.simulation, rope, 0.5f, sim::RopeCutCause::Ray, y.simulation.Tick(), &y.cuts);
    ASSERT_EQ(y.simulation.Climbs().size(), 1u);
    EXPECT_EQ(y.simulation.Climbs()[0].endTick, y.RopeOf(rope).cutTick + 1) << "a cut rope's volume ends after its cut tick";
    // A template's climbing rope.
    sim::RegionTemplate t;
    sim::TemplateRope climb;
    climb.anchorVoxel = {10, 140, 0};
    climb.flags = scene::RopeFlag_Climb;
    climb.length = 2.5f;
    t.ropes.push_back(climb);
    const std::vector<Entity> made = sim::CreateTemplateRopes(y.simulation, t, {});
    ASSERT_EQ(made.size(), 1u);
    ASSERT_NE(made[0], kNoEntity);
    EXPECT_EQ(y.simulation.Climbs().size(), 2u);
}

namespace {
    /// A crate standing on the ground with its centre at (x, 10.4, 0).
    Entity GroundCrate(RopeYard& y, float x) {
        const auto model = sim::CrateModel(y.simulation.WorldMaterialIds(), sim::PlaygroundScale(kRopeVoxel));
        return y.Scene().CreateVoxelObject({.model = model, .position = glm::vec3(x - 0.4f, 10.0f, -0.4f)});
    }
    glm::dvec3 CrateCentre(RopeYard& y, Entity crate) { return y.Position(crate) + glm::dvec3(0.4); }
    glm::vec3 Toward(const glm::dvec3& from, const glm::dvec3& to) { return glm::vec3(glm::normalize(to - from)); }
}

TEST(Rope, TheRopeToolTethersReelsInAndTiesABody) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity crate = GroundCrate(y, 4.0f);
    ASSERT_NE(crate, kNoEntity);
    y.Step(30);
    const glm::dvec3 eye(0.0, 11.6, 0.0), hand(0.0, 11.25, 0.0);
    sim::RopeToolChange change;
    ASSERT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, Toward(eye, CrateCentre(y, crate)), change), sim::RopeToolResult::Attached);
    ASSERT_NE(change.made, kNoEntity);
    EXPECT_EQ(change.ended, kNoEntity);
    EXPECT_EQ(sim::TetherOf(y.simulation, 1), change.made);
    EXPECT_EQ(sim::TetherOf(y.simulation, 2), kNoEntity);
    {
        const scene::Rope& tether = y.RopeOf(change.made);
        EXPECT_EQ(tether.flags, scene::RopeFlag_Tether);
        EXPECT_EQ(tether.holder, 1);
        EXPECT_EQ(tether.load, crate);
    }
    EXPECT_TRUE(y.simulation.Climbs().empty()) << "a tether is no climbing rope";
    const double before = glm::length(CrateCentre(y, crate) - hand);
    // Held with the button down: it reels in and the taut rope drags the crate toward the hand.
    std::vector<Entity> gone;
    const auto held = [&hand](uint8_t holder, glm::dvec3& h, bool& reeling) {
        h = hand;
        reeling = true;
        return holder == 1;
    };
    for (int i = 0; i < 90; ++i) {
        sim::StepTethers(y.simulation, y.simulation.FixedTimeStep(), held, &gone);
        y.Step(1);
    }
    EXPECT_TRUE(gone.empty());
    EXPECT_FLOAT_EQ(y.RopeOf(change.made).length, sim::kTetherMinLength) << "reeling stops at the shortest tether";
    EXPECT_LT(glm::length(CrateCentre(y, crate) - hand), before - 1.0) << "the crate was dragged in";
    glm::dvec3 a, b;
    ASSERT_TRUE(sim::RopeEnds(y.simulation, change.made, a, b));
    EXPECT_EQ(a, hand) << "a tether is drawn from the hand";
    // A second edge, aimed at the ground under the eye: tied there, a load rope from that voxel.
    const Entity tetherRope = change.made;
    ASSERT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, glm::vec3(0.0f, -1.0f, 0.0f), change), sim::RopeToolResult::Tied);
    EXPECT_EQ(change.ended, tetherRope);
    EXPECT_FALSE(y.Scene().IsValid(tetherRope));
    ASSERT_NE(change.made, kNoEntity);
    const scene::Rope& tied = y.RopeOf(change.made);
    EXPECT_EQ(tied.load, crate);
    EXPECT_EQ(tied.holder, 0);
    EXPECT_EQ(tied.flags & scene::RopeFlag_Tether, 0);
    EXPECT_EQ(sim::TetherOf(y.simulation, 1), kNoEntity);
    // One rope a body: the tied crate takes no tether.
    EXPECT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, Toward(eye, CrateCentre(y, crate)), change), sim::RopeToolResult::NoTarget);
    EXPECT_EQ(change.made, kNoEntity);
}

TEST(Rope, ATetherLetsGoIntoTheSkyAndBreaksWhenTooFarOrItsHolderIsGone) {
    RopeYard y;
    ASSERT_TRUE(y.initialized);
    const Entity crate = GroundCrate(y, 4.0f);
    y.Step(30);
    const glm::dvec3 eye(0.0, 11.6, 0.0), hand(0.0, 11.25, 0.0);
    const glm::vec3 toCrate = Toward(eye, CrateCentre(y, crate));
    sim::RopeToolChange change;
    // Nothing in the look: no target, nothing made.
    EXPECT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, glm::vec3(-1.0f, 0.0f, 0.0f), change), sim::RopeToolResult::NoTarget);
    EXPECT_EQ(sim::UseRopeTool(y.simulation, 0, hand, eye, toCrate, change), sim::RopeToolResult::NoTarget) << "holder 0 is nobody";
    // Attached, then an edge aimed at the sky (away from the beam overhead) lets go.
    ASSERT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, toCrate, change), sim::RopeToolResult::Attached);
    const Entity first = change.made;
    EXPECT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, glm::normalize(glm::vec3(-1.0f, 0.5f, 0.0f)), change), sim::RopeToolResult::LetGo);
    EXPECT_EQ(change.ended, first);
    EXPECT_EQ(change.made, kNoEntity);
    EXPECT_FALSE(y.Scene().IsValid(first));
    // Over kTetherBreakLength apart: it lets go by itself.
    ASSERT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, toCrate, change), sim::RopeToolResult::Attached);
    std::vector<Entity> gone;
    sim::StepTethers(
        y.simulation, y.simulation.FixedTimeStep(),
        [](uint8_t, glm::dvec3& h, bool& reeling) {
            h = glm::dvec3(-30.0, 11.25, 0.0);
            reeling = false;
            return true;
        },
        &gone);
    ASSERT_EQ(gone.size(), 1u);
    EXPECT_EQ(gone[0], change.made);
    // The holder gone: it lets go too.
    ASSERT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, toCrate, change), sim::RopeToolResult::Attached);
    gone.clear();
    sim::StepTethers(y.simulation, y.simulation.FixedTimeStep(), [](uint8_t, glm::dvec3&, bool&) { return false; }, &gone);
    ASSERT_EQ(gone.size(), 1u);
    EXPECT_EQ(sim::TetherOf(y.simulation, 1), kNoEntity);
}

TEST(Rope, ATautTetherPullsTheSameTwice) {
    std::vector<glm::dvec3> runs[2];
    for (auto& run : runs) {
        RopeYard y;
        ASSERT_TRUE(y.initialized);
        const Entity crate = GroundCrate(y, 5.0f);
        y.Step(30);
        const glm::dvec3 eye(0.0, 11.6, 0.0), hand(0.0, 11.25, 0.0);
        sim::RopeToolChange change;
        ASSERT_EQ(sim::UseRopeTool(y.simulation, 1, hand, eye, Toward(eye, CrateCentre(y, crate)), change), sim::RopeToolResult::Attached);
        for (int i = 0; i < 60; ++i) {
            sim::StepTethers(y.simulation, y.simulation.FixedTimeStep(), [&hand, i](uint8_t, glm::dvec3& h, bool& reeling) {
                h = hand;
                reeling = i < 40;
                return true;
            });
            y.Step(1);
            run.push_back(y.Position(crate));
        }
    }
    ASSERT_EQ(runs[0].size(), runs[1].size());
    for (size_t i = 0; i < runs[0].size(); ++i) EXPECT_EQ(runs[0][i], runs[1][i]) << i;
}

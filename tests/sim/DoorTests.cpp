// The open world's building doors (docs/design/mechanisms.md "Building doors"): the plan's doors fill the doorways the
// land structures cut and are the same every time; two simulations build the same doors near the same players; E opens
// one; the door set keeps its budget, builds the nearest doors first, takes the far ones away and never builds a door
// that damage destroyed again.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <memory>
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
    constexpr float kDoorVoxel = 0.125f;
    constexpr int kDoorGroundVoxels = 96;              // flat ground: top at y = 12 m
    constexpr float kDoorGround = kDoorGroundVoxels * kDoorVoxel;

    sim::SimulationConfig DoorFieldConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kDoorVoxel;
        config.world.windowSize = {8, 6, 8};           // x and z from -16 to +16 m
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    voxel::WorldMaterials DoorIds() {
        voxel::MaterialLibrary scratch;
        return voxel::RegisterDefaultWorldMaterials(scratch);
    }

    struct DoorField {
        DoorField() : simulation(DoorFieldConfig()) {
            const voxel::WorldMaterials ids = DoorIds();
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kDoorGroundVoxels, ids.grass, ids.stone));
            if (initialized) simulation.World().LoadBlocking(glm::dvec3(0.0, kDoorGround, 0.0));
        }
        sim::Simulation simulation;
        bool initialized = false;
    };

    /// One site of `kind` whose doorways are `openings` (world metres, sill on the flat ground, head 2.25 m over it).
    voxel::LandStructureSite Site(voxel::LandStructureKind kind, std::vector<std::pair<glm::vec2, glm::vec2>> openings) {
        voxel::LandStructureSite s;
        s.kind = kind;
        s.group = voxel::LandStructureGroupOf(kind);
        for (const auto& [at, across] : openings) {
            voxel::FortOpening o;
            o.at = at;
            o.across = across;
            o.half = 0.625f;
            o.depth = 0.25f;
            o.sill = kDoorGround;
            o.head = kDoorGround + 2.25f;
            s.plan.openings.push_back(o);
        }
        return s;
    }

    /// A house with a door in a wall along z (x = 3) and one in a wall along x (z = -4), a ring arc with a gate gap (no
    /// building door) and a ruined hall with 8 doorways.
    voxel::LandStructures Plan() {
        voxel::LandStructures p;
        p.sites.push_back(Site(voxel::LandStructureKind::House, {{{3.0f, 0.0f}, {0.0f, 1.0f}}, {{-2.0f, -4.0f}, {-1.0f, 0.0f}}}));
        p.sites.push_back(Site(voxel::LandStructureKind::VillageWall, {{{0.0f, 8.0f}, {1.0f, 0.0f}}}));
        std::vector<std::pair<glm::vec2, glm::vec2>> hall;
        for (int i = 0; i < 8; ++i) hall.push_back({{-12.0f + 3.0f * float(i), 10.0f}, {1.0f, 0.0f}});
        p.sites.push_back(Site(voxel::LandStructureKind::RuinedHall, hall));
        return p;
    }

    bool SameVolume(const voxel::VoxelVolume& a, const voxel::VoxelVolume& b) {
        if (a.Size() != b.Size()) return false;
        for (int z = 0; z < a.Size().z; ++z)
            for (int y = 0; y < a.Size().y; ++y)
                for (int x = 0; x < a.Size().x; ++x)
                    if (a.Get(x, y, z) != b.Get(x, y, z)) return false;
        return true;
    }

    /// Steps the set every kDoorStepTicks for `steps` steps with the players at `feet`; the results, in order.
    std::vector<sim::DoorStepResult> StepDoorsFor(DoorField& f, sim::DoorSet& set, std::span<const glm::dvec3> feet, int steps) {
        std::vector<sim::DoorStepResult> out;
        for (int i = 0; i < steps; ++i) {
            out.push_back(set.Step(f.simulation, feet));
            for (uint32_t t = 0; t < sim::kDoorStepTicks; ++t) f.simulation.StepPhysics();
        }
        return out;
    }
}

TEST(BuildingDoors, ThePlanFillsEachDoorwayAndIsTheSameEveryTime) {
    const voxel::WorldMaterials ids = DoorIds();
    const std::vector<sim::BuildingDoor> a = sim::PlanBuildingDoors(Plan(), kDoorVoxel, ids);
    const std::vector<sim::BuildingDoor> b = sim::PlanBuildingDoors(Plan(), kDoorVoxel, ids);
    ASSERT_EQ(a.size(), b.size());
    for (size_t i = 0; i < a.size(); ++i) {
        EXPECT_EQ(a[i].key, b[i].key);
        EXPECT_EQ(a[i].leaf.spawnVoxel, b[i].leaf.spawnVoxel);
        EXPECT_EQ(a[i].leaf.desc.pivotQ, b[i].leaf.desc.pivotQ);
        EXPECT_TRUE(SameVolume(a[i].leaf.model->Volume(), b[i].leaf.model->Volume())) << i;
    }
    // The house's 2 doors, no door in the ring's gate gap, and 3 of 4 of the ruined hall's (by the hash: 4 to 8 of 8).
    ASSERT_GE(a.size(), 6u);
    EXPECT_EQ(a[0].key, 0u);
    EXPECT_EQ(a[1].key, 1u);
    size_t hall = 0;
    for (const sim::BuildingDoor& d : a) {
        EXPECT_NE(d.key / 8, 1u) << "the ring arc's gate gap has the village gate's doors";
        if (d.key / 8 == 2) ++hall;
    }
    EXPECT_GE(hall, 4u);
    EXPECT_LE(hall, 8u);
    // The door in the wall along z: 1.25 m (10 voxels) along z from z = -0.625, 2.25 m (18 voxels) high from the sill,
    // one voxel thick in the wall's middle (x = 3 m), hinged on one jamb about +y, usable, both ways.
    const sim::TemplateMechanism& leaf = a[0].leaf;
    EXPECT_EQ(leaf.model->Size(), glm::ivec3(1, 18, 10));
    EXPECT_EQ(leaf.spawnVoxel, glm::ivec3(24, kDoorGroundVoxels, -5));
    EXPECT_EQ(leaf.desc.kind, sim::MechanismKind::Door);
    EXPECT_NE(leaf.desc.flags & scene::MechanismDesc_Usable, 0);
    EXPECT_EQ(leaf.desc.axis, 2);
    EXPECT_EQ(leaf.desc.minPos, -1024);
    EXPECT_EQ(leaf.desc.maxPos, 1024);
    EXPECT_EQ(leaf.desc.pushAxis, 0);
    EXPECT_TRUE(leaf.desc.pivotQ.z == 8 || leaf.desc.pivotQ.z == 9 * 16 + 8);
    EXPECT_EQ(leaf.model->SolidCount(), 180u);
    // The one in the wall along x runs along x.
    EXPECT_EQ(a[1].leaf.model->Size(), glm::ivec3(10, 18, 1));
    EXPECT_EQ(a[1].leaf.desc.pushAxis, 4);
    // Both hinge sides occur over the plan.
    std::set<bool> high;
    for (const sim::BuildingDoor& d : a) high.insert(d.leaf.desc.pivotQ.x + d.leaf.desc.pivotQ.z > 16);
    EXPECT_EQ(high.size(), 2u);
}

TEST(BuildingDoors, TwoSimulationsBuildTheSameDoorsAndEOpensOne) {
    const auto plan = std::make_shared<const std::vector<sim::BuildingDoor>>(sim::PlanBuildingDoors(Plan(), kDoorVoxel, DoorIds()));
    DoorField f1, f2;
    ASSERT_TRUE(f1.initialized && f2.initialized);
    sim::DoorSet s1(plan), s2(plan);
    const glm::dvec3 feet[] = {{5.0, kDoorGround, 0.5}};
    const auto r1 = StepDoorsFor(f1, s1, feet, 3);
    const auto r2 = StepDoorsFor(f2, s2, feet, 3);
    ASSERT_EQ(s1.Live(), s2.Live());
    ASSERT_GE(s1.Live(), 6u);   // every door of the plan lies within 48 m and in the loaded window
    for (const auto& [key, e1] : s1.Doors()) {
        const scene::Entity e2 = s2.Doors().at(key);
        const scene::Mechanism* m1 = f1.simulation.Scene().TryGet<scene::Mechanism>(e1);
        const scene::Mechanism* m2 = f2.simulation.Scene().TryGet<scene::Mechanism>(e2);
        ASSERT_TRUE(m1 && m2);
        EXPECT_EQ(m1->spawnVoxel, m2->spawnVoxel);
        EXPECT_EQ(m1->desc.pivotQ, m2->desc.pivotQ);
    }
    // E from 1.5 m in front of the house door (x = 4.5 m, looking along -x at its middle): the door opens, away from the user.
    const scene::Entity door = s1.Doors().at(0);
    const glm::dvec3 eye(4.5, kDoorGround + 1.5, 0.0);
    sim::UseTarget target;
    const uint32_t tick = f1.simulation.Tick();
    ASSERT_TRUE(sim::FindUseTarget(f1.simulation, eye, glm::vec3(-1.0f, 0.0f, 0.0f), tick, target));
    EXPECT_EQ(target.entity, door);
    std::vector<sim::MechanismChange> changes;
    EXPECT_EQ(sim::ApplyUse(f1.simulation, target, eye, tick, sim::kOfflineMechanismLead, changes), sim::UseResult::None);
    const scene::Mechanism& m = *f1.simulation.Scene().TryGet<scene::Mechanism>(door);
    EXPECT_EQ(std::abs(sim::PositionAt(m, tick + sim::kOfflineMechanismLead + 40)), 1024);
}

TEST(BuildingDoors, TheBudgetBuildsTheNearestFirstAndTakesTheFarAway) {
    // 13 houses in a row along x (x = -12 to +12 m every 2 m), one door each; one more outside the window (x = 30 m).
    voxel::LandStructures row;
    for (int i = 0; i <= 12; ++i) row.sites.push_back(Site(voxel::LandStructureKind::House, {{{-12.0f + 2.0f * float(i), 0.0f}, {0.0f, 1.0f}}}));
    row.sites.push_back(Site(voxel::LandStructureKind::House, {{{30.0f, 0.0f}, {0.0f, 1.0f}}}));
    const auto plan = std::make_shared<const std::vector<sim::BuildingDoor>>(sim::PlanBuildingDoors(row, kDoorVoxel, DoorIds()));
    ASSERT_EQ(plan->size(), 14u);
    DoorField f;
    ASSERT_TRUE(f.initialized);
    sim::DoorBudget budget;
    budget.buildMetres = 7.0;
    budget.dropMetres = 9.0;
    budget.maxLive = 4;
    budget.buildsPerStep = 2;
    sim::DoorSet set(plan, budget);
    const auto keys = [&set] {
        std::vector<uint32_t> k;
        for (const auto& [key, e] : set.Doors()) k.push_back(key / 8);
        return k;
    };

    // At the west end: 2 doors a step, the nearest first, 4 at most.
    const glm::dvec3 west[] = {{-12.5, kDoorGround, 2.0}};
    std::vector<sim::DoorStepResult> r = StepDoorsFor(f, set, west, 3);
    EXPECT_EQ(r[0].built.size(), 2u);
    EXPECT_EQ(r[1].built.size(), 2u);
    EXPECT_EQ(r[2].built.size(), 0u);
    EXPECT_EQ(keys(), (std::vector<uint32_t>{0, 1, 2, 3}));

    // Near the east end: the west doors go (more than 9 m away), the 4 nearest east ones come, 2 a step.
    const glm::dvec3 east[] = {{11.0, kDoorGround, 2.0}};
    r = StepDoorsFor(f, set, east, 4);
    EXPECT_EQ(r[0].dropped, 4u);
    EXPECT_EQ(r[0].built.size(), 2u);
    EXPECT_LE(set.Live(), 4u);
    EXPECT_EQ(keys(), (std::vector<uint32_t>{9, 10, 11, 12}));

    // A door damage destroyed is lost and never built again (offline the set keeps the record).
    sim::Despawn(f.simulation, set.Doors().at(12 * 8), scene::DespawnReason::Broken);
    r = StepDoorsFor(f, set, east, 2);
    EXPECT_EQ(r[0].lost, (std::vector<uint32_t>{12 * 8}));
    EXPECT_EQ(set.Broken(), 1u);
    EXPECT_EQ(keys(), (std::vector<uint32_t>{9, 10, 11}));

    // With nobody near every door goes.
    r = StepDoorsFor(f, set, std::span<const glm::dvec3>{}, 1);
    EXPECT_EQ(r[0].dropped, 3u);
    EXPECT_EQ(set.Live(), 0u);

    // A wide budget: every door in the loaded window within 25 m, never the one outside the window (x = 30 m, 19 m away).
    budget.buildMetres = 25.0;
    budget.dropMetres = 30.0;
    budget.maxLive = 32;
    budget.buildsPerStep = 32;
    sim::DoorSet wide(plan, budget);
    const sim::DoorStepResult w = wide.Step(f.simulation, east);
    EXPECT_EQ(w.built.size(), 13u);
    EXPECT_FALSE(wide.Doors().contains(13 * 8));

    // With the caller's broken record (the server's): a door lost in a step is not built again in the same step, and
    // stays away once the caller records it.
    std::set<uint32_t> brokenRecord;
    sim::Despawn(f.simulation, wide.Doors().at(5 * 8), scene::DespawnReason::Broken);
    const sim::DoorStepResult lost = wide.Step(f.simulation, east, &brokenRecord);
    EXPECT_EQ(lost.lost, (std::vector<uint32_t>{5 * 8}));
    EXPECT_TRUE(lost.built.empty());
    EXPECT_FALSE(wide.Doors().contains(5 * 8));
    EXPECT_EQ(wide.Broken(), 0u);
    for (const uint32_t key : lost.lost) brokenRecord.insert(key);
    EXPECT_TRUE(wide.Step(f.simulation, east, &brokenRecord).built.empty());
    EXPECT_FALSE(wide.Doors().contains(5 * 8));
}

TEST(BuildingDoors, AWideDoorWaitsWhileAPlayerStandsInItsDoorway) {
    // A 2.5 m village doorway (half 1.25 m) in a wall along z at x = 3 m, and a 1.25 m house doorway at x = -3 m.
    voxel::LandStructures p;
    voxel::LandStructureSite wide = Site(voxel::LandStructureKind::Longhouse, {{{3.0f, 0.0f}, {0.0f, 1.0f}}});
    wide.plan.openings[0].half = 1.25f;
    p.sites.push_back(wide);
    p.sites.push_back(Site(voxel::LandStructureKind::House, {{{-3.0f, 0.0f}, {0.0f, 1.0f}}}));
    const auto plan = std::make_shared<const std::vector<sim::BuildingDoor>>(sim::PlanBuildingDoors(p, kDoorVoxel, DoorIds()));
    ASSERT_EQ(plan->size(), 2u);
    EXPECT_NEAR((*plan)[0].keepClear, 1.25 + sim::kDoorKeepClearMargin, 1e-9);
    EXPECT_EQ((*plan)[1].keepClear, sim::kDoorKeepClearMin);
    DoorField f;
    ASSERT_TRUE(f.initialized);
    sim::DoorSet set(plan);

    // At the wide doorway's jamb (1.7 m along the wall from its middle, past the old flat 1.5 m): no wide door yet.
    const glm::dvec3 jamb[] = {{3.0, kDoorGround, 1.7}};
    StepDoorsFor(f, set, jamb, 2);
    EXPECT_FALSE(set.Doors().contains(0));
    EXPECT_TRUE(set.Doors().contains(8));
    // Out of the doorway: it is built.
    const glm::dvec3 out[] = {{3.0, kDoorGround, 2.5}};
    StepDoorsFor(f, set, out, 1);
    EXPECT_TRUE(set.Doors().contains(0));
}

// [spread-S2] A door hinged in a plank jamb rests in it (two anchors); when the jamb burns away (burnt planks leave air)
// the door is freed and the set forgets it as lost: no door is left hanging in the air. A doorway with no solid jamb
// builds its door without anchors (else it would be freed at once).
TEST(BuildingDoors, ADoorWhoseJambBurnsAwayIsFreedAndLost) {
    const auto plan = std::make_shared<const std::vector<sim::BuildingDoor>>(sim::PlanBuildingDoors(Plan(), kDoorVoxel, DoorIds()));
    const auto it = std::ranges::find_if(*plan, [](const sim::BuildingDoor& d) { return d.key == 0; });
    ASSERT_NE(it, plan->end());
    const scene::MechanismDesc& planned = it->leaf.desc;
    ASSERT_EQ(planned.anchorCount, 2);
    DoorField f;
    ASSERT_TRUE(f.initialized);
    const voxel::WorldMaterials ids = DoorIds();
    // The hinge jamb as a planks column from the sill to the head.
    const glm::ivec3 jamb0 = planned.anchors[0] - glm::ivec3(0, 1, 0);
    const glm::ivec3 jamb1 = planned.anchors[1] + glm::ivec3(1, 2, 1);   // [min, max)
    ASSERT_GT(f.simulation.World().FillBox(jamb0, jamb1, ids.planks), 0u);
    sim::DoorSet set(plan);
    const glm::dvec3 feet[] = {{5.0, kDoorGround, 0.5}};
    StepDoorsFor(f, set, feet, 2);
    ASSERT_TRUE(set.Doors().contains(0));
    const scene::Entity door = set.Doors().at(0);
    EXPECT_EQ(f.simulation.Scene().TryGet<scene::Mechanism>(door)->desc.anchorCount, 2) << "the jamb holds the hinge";
    for (const auto& [key, e] : set.Doors())
        if (key != 0) EXPECT_EQ(f.simulation.Scene().TryGet<scene::Mechanism>(e)->desc.anchorCount, 0) << "no jamb, no anchors: key " << key;
    // The jamb burns to air: the door is freed, and the next step loses it.
    f.simulation.World().FillBox(jamb0, jamb1, 0);
    const sim::MechanismStepResult freed = sim::StepMechanisms(f.simulation, f.simulation.Tick(), true);
    ASSERT_EQ(freed.changes.size(), 1u);
    EXPECT_EQ(freed.changes.front().entity, door);
    EXPECT_NE(freed.changes.front().segment.flags & scene::MechanismFlag_Freed, 0) << "freed, not left hanging";
    EXPECT_EQ(f.simulation.Scene().TryGet<scene::Mechanism>(door), nullptr) << "an ordinary body from here (it falls)";
    const auto r = StepDoorsFor(f, set, feet, 1);
    EXPECT_NE(std::ranges::find(r.front().lost, 0u), r.front().lost.end());
    EXPECT_FALSE(set.Doors().contains(0));
    StepDoorsFor(f, set, feet, 2);
    EXPECT_FALSE(set.Doors().contains(0)) << "a lost door is not built again";
}

// structures.md "The types": a puzzle site's doorways stay open (the tally shrine's front shows the puzzle, its vault door is
// the Seal's place); a house beside it keeps its leaf.
TEST(BuildingDoors, APuzzleSiteGetsNoLeaf) {
    voxel::LandStructures p;
    p.sites.push_back(Site(voxel::LandStructureKind::TallyShrine, {{{3.0f, 0.0f}, {0.0f, 1.0f}}, {{-3.0f, 0.0f}, {0.0f, 1.0f}}}));
    p.sites.push_back(Site(voxel::LandStructureKind::House, {{{0.0f, -4.0f}, {1.0f, 0.0f}}}));
    ASSERT_EQ(p.sites[0].group, voxel::LandStructureGroup::Puzzle);
    EXPECT_EQ(sim::PlanBuildingDoors(p, kDoorVoxel, DoorIds()).size(), 1u);
}

// [phys-6] A lift of the plan (voxel::LandLift): a rideable pad that goes up, waits, comes down and waits; its segments come
// kSlabLeadTicks ahead.
TEST(BuildingDoors, ALiftGoesUpAndDownOnItsCycle) {
    voxel::LandStructures p;
    p.sites.push_back(Site(voxel::LandStructureKind::HillTower, {}));
    voxel::LandLift lift;
    lift.min = {2.0f, kDoorGround, -0.75f};
    lift.max = {3.75f, kDoorGround + 0.25f, 0.75f};
    lift.travel = 3.0f;
    lift.out = {0, -1};
    p.sites.back().lifts.push_back(lift);
    const auto plan = std::make_shared<const std::vector<sim::BuildingDoor>>(sim::PlanBuildingDoors(p, kDoorVoxel, DoorIds()));
    ASSERT_EQ(plan->size(), 1u);
    const sim::BuildingDoor& d = plan->front();
    EXPECT_EQ(d.trap, sim::TrapKind::Lift);
    EXPECT_EQ(d.key, sim::kLiftKeyBase);
    EXPECT_TRUE(sim::ValidateMechanismDesc(d.leaf.desc, d.leaf.model->Size()));
    EXPECT_EQ(d.leaf.desc.maxPos, 24 * 16);
    EXPECT_EQ(d.leaf.desc.pushAxis, 5);
    EXPECT_EQ(d.periodTicks, 2 * (d.leaf.desc.openTicks + sim::kLiftWaitTicks));

    DoorField f;
    ASSERT_TRUE(f.initialized);
    sim::DoorSet set(plan);
    const glm::dvec3 feet[] = {{-3.0, kDoorGround, 0.0}};
    int16_t lowest = 1000, highest = 0;
    uint32_t atTop = 0, atBottom = 0;
    for (const sim::DoorStepResult& r : StepDoorsFor(f, set, feet, 2 * d.periodTicks / static_cast<int>(sim::kDoorStepTicks)))
        for (const sim::MechanismChange& c : r.moves) EXPECT_GE(c.segment.durationTicks, d.leaf.desc.openTicks);
    const uint32_t from = f.simulation.Tick();
    for (uint32_t i = 0; i < d.periodTicks; ++i) {
        if (i % sim::kDoorStepTicks == 0) {
            const sim::DoorStepResult r = set.Step(f.simulation, feet);
            for (const sim::MechanismChange& c : r.moves) EXPECT_GE(c.segment.startTick, from + i + sim::kSlabLeadTicks - sim::kDoorStepTicks);
        }
        const scene::Mechanism* m = f.simulation.Scene().TryGet<scene::Mechanism>(set.Doors().at(sim::kLiftKeyBase));
        ASSERT_NE(m, nullptr);
        const int16_t at = sim::PositionAt(*m, f.simulation.Tick());
        lowest = std::min(lowest, at);
        highest = std::max(highest, at);
        atTop += at == d.leaf.desc.maxPos ? 1u : 0u;
        atBottom += at == 0 ? 1u : 0u;
        f.simulation.StepPhysics();
    }
    EXPECT_EQ(lowest, 0);
    EXPECT_EQ(highest, d.leaf.desc.maxPos);
    EXPECT_GE(atTop, uint32_t{sim::kLiftWaitTicks});
    EXPECT_GE(atBottom, uint32_t{sim::kLiftWaitTicks});
}

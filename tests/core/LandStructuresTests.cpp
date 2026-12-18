// The wayside structures (docs/design/land.md "Wayside structures"): the plan and its stamped voxels are pinned by a
// golden hash; a chunk's voxels do not depend on the order or the threads that make the chunks; no structure meets
// Hollowkeep, its approach, its siege spawn or the village; each stands on a foundation in dry ground; and the column
// classes still bound what they stamp.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

import vortex.voxel;

using namespace vortex::voxel;

namespace {
    /// The fort tests' map: a plain (the starter region) with a mountain knoll, a ridge to the west, the sea to the south,
    /// and a rough patch in the plain's north-east (hills for the slope types).
    LandSource Knoll() {
        LandSource s;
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
                    s.biomes[i] = uint8_t(LandBiome::Sea);
                    continue;
                }
                if (x < 70) {
                    s.heights[i] = 20.0f + float(std::min(70 - x, 30)) * 3.0f;
                    s.biomes[i] = uint8_t(LandBiome::Mountain);
                    s.regions[i] = 6;
                    continue;
                }
                s.heights[i] = 3.0f + float(x - 70) * 0.02f + float(140 - z) * 0.03f;
                s.biomes[i] = uint8_t(LandBiome::Grassland);
                s.regions[i] = 2;
                const float dx = float(x - 110), dz = float(z - 60);
                const float d = std::sqrt(dx * dx + dz * dz);
                if (d < 18.0f) {
                    s.heights[i] += 32.0f * (1.0f - d / 18.0f) - (dz > 0.0f ? dz * 0.2f : 0.0f);
                    s.biomes[i] = uint8_t(LandBiome::Mountain);
                    s.regions[i] = 6;
                }
                const float hx = float(x - 150), hz = float(z - 40);
                const float hd = std::sqrt(hx * hx + hz * hz);
                if (hd < 14.0f) s.heights[i] += 12.0f * (1.0f - hd / 14.0f);
            }
        s.starterRegion = 2;
        return s;
    }

    struct StructureWorld {
        std::shared_ptr<const LandMap> map;
        LandGeneratorSettings land;
        LandStructures plan;
        FortPlan fort;
        std::shared_ptr<IWorldGenerator> generator;
    };

    /// The quarter turn PlanLandStructures gives the mine in a cave: its front from the mouth into the hill.
    int CaveTurn(const LandCave& cave) {
        const glm::vec2 d(cave.x[1] - cave.x[0], cave.z[1] - cave.z[0]);
        return std::abs(d.x) >= std::abs(d.y) ? (d.x >= 0.0f ? 0 : 2) : (d.y >= 0.0f ? 1 : 3);
    }

    const StructureWorld& StructureSetup() {
        static const StructureWorld w = [] {
            StructureWorld out;
            out.map = std::make_shared<const LandMap>(BakeLand(Knoll()));
            MaterialLibrary library;
            out.land.materials = RegisterDefaultWorldMaterials(library);
            out.land.origin = LandWorldOrigin(*out.map);
            out.plan = PlanLandStructures(*out.map, out.land);
            out.fort = PlanFort(*out.map, out.land);
            out.generator = CreateLandGenerator(out.map, out.land);
            return out;
        }();
        return w;
    }

    /// Every chunk a site's records reach.
    std::vector<glm::ivec3> ChunksOf(const LandStructureSite& site) {
        std::vector<glm::ivec3> out;
        const auto chunk = [](int v) { return v >> 5; };
        for (int z = chunk(site.min.z); z <= chunk(site.max.z - 1); ++z)
            for (int y = chunk(site.min.y); y <= chunk(site.max.y - 1); ++y)
                for (int x = chunk(site.min.x); x <= chunk(site.max.x - 1); ++x) out.emplace_back(x, y, z);
        return out;
    }

    uint64_t HashOf(const IWorldGenerator& generator, const glm::ivec3& c) {
        auto chunk = std::make_unique<Chunk>();
        const ChunkContent content = generator.Generate(c, *chunk);
        if (content.kind != ChunkKind::Dense) return 0x100ull | content.uniformId;
        return ChunkHash(*chunk);
    }
}

namespace {
    /// A hollow's plan (the mine's, the flooded cave's) and the voxels of every 23rd chunk that it reaches: the plan's hash sees the records, not the rule that
    /// steps a Cavern's walls.
    uint64_t HollowHash(LandStructureKind kind, glm::vec2 at) {
        const StructureWorld& w = StructureSetup();
        const LandStructureSite mine = PlanLandStructureAt(*w.map, w.land, kind, at, 0, 1u);
        uint64_t hash = FortPlanHash(mine.plan);
        const std::vector<glm::ivec3> chunks = ChunksOf(mine);
        const float vs = w.land.voxelSize;
        auto chunk = std::make_unique<Chunk>();
        std::vector<float> ground(size_t(kChunkSize) * size_t(kChunkSize));
        for (size_t i = 0; i < chunks.size(); i += 23) {
            const glm::ivec3 c0 = chunks[i] * kChunkSize;
            for (int z = 0; z < kChunkSize; ++z)
                for (int x = 0; x < kChunkSize; ++x)
                    ground[size_t(x + z * kChunkSize)] = LandHeight(*w.map, w.land, (float(c0.x + x) + 0.5f) * vs, (float(c0.z + z) + 0.5f) * vs) / vs;
            std::memset(chunk->ids, w.land.materials.stone, sizeof(chunk->ids));
            StampFort(mine.plan, w.land.materials, vs, chunks[i], ground.data(), *chunk);
            chunk->RebuildOccupancy();
            hash = hash * 0x100000001b3ull ^ ChunkHash(*chunk);
        }
        return hash;
    }
}

TEST(LandStructures, GoldenHash) {
    const StructureWorld& w = StructureSetup();
    ASSERT_GE(w.plan.sites.size(), 4u);
    EXPECT_EQ(LandStructuresHash(w.plan), LandStructuresHash(PlanLandStructures(*w.map, w.land)));
    // The plan and the stamped voxels in the middle of the first 4 sites: a change to either changes it.
    uint64_t hash = LandStructuresHash(w.plan);
    const float vs = w.land.voxelSize;
    for (size_t n = 0; n < 4; ++n) {
        const LandStructureSite& s = w.plan.sites[n];
        const glm::ivec3 v(int(std::floor(s.at.x / vs)), int(std::floor((s.ground + 1.0f) / vs)), int(std::floor(s.at.y / vs)));
        hash = hash * 0x100000001b3ull ^ HashOf(*w.generator, glm::ivec3(v.x >> 5, v.y >> 5, v.z >> 5));
    }
    // The goblin dungeon's plan in the test map's cave (the planner leaves it out there: the cave lies beside the castle).
    const LandCave& cave = w.map->cave;
    if (cave.placed) {
        const glm::vec2 chamber = w.land.origin + glm::vec2(cave.x[1], cave.z[1]);
        hash = hash * 0x100000001b3ull ^ HollowHash(LandStructureKind::GoblinDungeon, chamber);
    }
    // The tally shrine ([site-1]) and a footpath piece on the plain, so the pin moves with them on any map.
    const glm::vec2 plain = w.land.origin + glm::vec2(600.0f, 400.0f);
    for (uint32_t h = 1; h <= 3; ++h)
        hash = hash * 0x100000001b3ull ^ FortPlanHash(PlanLandStructureAt(*w.map, w.land, LandStructureKind::TallyShrine, plain, 0, h).plan);
    hash = hash * 0x100000001b3ull ^ FortPlanHash(PlanLandStructureAt(*w.map, w.land, LandStructureKind::Footpath, plain, 0, 1u).plan);
    hash = hash * 0x100000001b3ull ^ HollowHash(LandStructureKind::FloodedCave, plain);
    std::printf("LandStructures golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, kLandStructuresGoldenHash);
}

TEST(LandStructures, ChunksAreTheSameInAnyOrderAndOnAnyThread) {
    const StructureWorld& w = StructureSetup();
    std::vector<glm::ivec3> chunks;
    for (size_t n = 0; n < std::min<size_t>(3, w.plan.sites.size()); ++n)
        for (const glm::ivec3& c : ChunksOf(w.plan.sites[n])) chunks.push_back(c);
    ASSERT_FALSE(chunks.empty());
    std::vector<uint64_t> forward(chunks.size()), backward(chunks.size()), threaded(chunks.size());
    {
        const auto generator = CreateLandGenerator(w.map, w.land);
        for (size_t k = 0; k < chunks.size(); ++k) forward[k] = HashOf(*generator, chunks[k]);
    }
    {
        const auto generator = CreateLandGenerator(w.map, w.land);
        for (size_t k = chunks.size(); k-- > 0;) backward[k] = HashOf(*generator, chunks[k]);
    }
    {
        // Four threads share one generator (its tile cache), each taking every fourth chunk.
        const auto generator = CreateLandGenerator(w.map, w.land);
        std::vector<std::thread> threads;
        for (size_t t = 0; t < 4; ++t)
            threads.emplace_back([&, t] {
                for (size_t k = t; k < chunks.size(); k += 4) threaded[k] = HashOf(*generator, chunks[k]);
            });
        for (std::thread& t : threads) t.join();
    }
    EXPECT_EQ(forward, backward);
    EXPECT_EQ(forward, threaded);
}

TEST(LandStructures, NoneMeetsHollowkeepItsApproachItsSiegeSpawnOrTheVillage) {
    const StructureWorld& w = StructureSetup();
    ASSERT_TRUE(w.fort.placed);
    // Every record's bounds keep 6 m clear (the plan's ring road, camp and ditch reach past the 30 m circle).
    const int margin = int(std::ceil(6.0f / w.land.voxelSize));
    // The siege's attacking spawn is the template's arrival on the castle road past the bridge (sim::HollowkeepTemplate),
    // with its 6 m spawn area; the defenders spawn in the sanctum, inside the keep's records.
    const glm::vec2 arrive = w.fort.gatePoint + w.fort.axis * (w.fort.bridgeSpan + 2.0f);
    glm::vec2 village(0.0f);
    for (const LandPoint& p : w.map->points)
        if (p.kind == LandPointKind::Village) village = w.land.origin + glm::vec2(p.x, p.z);
    for (const LandStructureSite& s : w.plan.sites) {
        for (const FortRecord& r : w.fort.records) {
            const bool apart = s.max.x + margin <= r.min.x || s.min.x - margin >= r.max.x || s.max.z + margin <= r.min.z ||
                               s.min.z - margin >= r.max.z;
            ASSERT_TRUE(apart) << LandStructureName(s.kind) << " at " << s.at.x << ", " << s.at.y;
        }
        EXPECT_GT(glm::length(s.at - arrive), s.radius + 6.0f) << LandStructureName(s.kind);
        // The plan's approach: 100 m out from its outer gate and 50 m either side.
        const glm::vec2 q = s.at - w.fort.gatePoint;
        const float along = glm::dot(q, w.fort.axis), across = q.x * -w.fort.axis.y + q.y * w.fort.axis.x;
        EXPECT_FALSE(along > -20.0f && along < 100.0f && std::abs(across) < 50.0f) << LandStructureName(s.kind) << " on the approach";
        EXPECT_GT(glm::length(s.at - glm::vec2(w.fort.keep)), s.radius + 30.0f) << LandStructureName(s.kind);
        if (s.group == LandStructureGroup::Wayside) EXPECT_GT(glm::length(s.at - village), 50.0f) << LandStructureName(s.kind);
    }
}

TEST(LandStructures, EachStandsOnAFoundationInDryGroundApartFromTheOthers) {
    const StructureWorld& w = StructureSetup();
    const float vs = w.land.voxelSize;
    std::set<LandStructureKind> kinds;
    for (size_t n = 0; n < w.plan.sites.size(); ++n) {
        const LandStructureSite& s = w.plan.sites[n];
        kinds.insert(s.kind);
        EXPECT_LE(s.min.y, int(std::floor((s.ground - 1.0f) / vs))) << LandStructureName(s.kind) << ": the foundation reaches under the ground";
        EXPECT_EQ(LandWaterLevel(*w.map, w.land, s.at.x, s.at.y), kNoLandWater) << LandStructureName(s.kind);
        // The maze lies in the rock under the mine: no shore and no lot over it counts.
        if (s.kind == LandStructureKind::MineMaze) continue;
        EXPECT_GT(s.ground, 1.5f) << LandStructureName(s.kind) << ": above the shore";
        EXPECT_FALSE(s.plan.records.empty());
        // A footpath piece keeps 1.5 m from every lot instead (structures.md "Placement").
        for (size_t m = n + 1; m < w.plan.sites.size(); ++m)
            if (w.plan.sites[m].cluster != s.cluster && w.plan.sites[m].kind != LandStructureKind::MineMaze && s.kind != LandStructureKind::Footpath && w.plan.sites[m].kind != LandStructureKind::Footpath)
                EXPECT_GE(glm::length(s.at - w.plan.sites[m].at), 38.0f);
    }
    EXPECT_GE(kinds.size(), 4u) << "the types vary";
}

TEST(LandStructures, ColumnClassesBoundWhatTheyStamp) {
    const StructureWorld& w = StructureSetup();
    LandGeneratorSettings s = w.land;
    s.skipClassifiedRows = false;
    const auto full = CreateLandGenerator(w.map, s);
    auto a = std::make_unique<Chunk>(), b = std::make_unique<Chunk>();
    int checked = 0;
    for (size_t n = 0; n < std::min<size_t>(4, w.plan.sites.size()); ++n) {
        std::set<std::pair<int, int>> columns;
        for (const glm::ivec3& c : ChunksOf(w.plan.sites[n])) columns.emplace(c.x, c.z);
        for (const auto& [cx, cz] : columns) {
            const ColumnClass c = w.generator->ClassifyColumn(cx, cz);
            for (int row = c.solidBelow - 1; row <= c.emptyFrom; ++row) {
                *a = Chunk{};
                *b = Chunk{};
                const ChunkContent ca = w.generator->Generate(glm::ivec3(cx, row, cz), *a);
                full->Generate(glm::ivec3(cx, row, cz), *b);
                if (row < c.solidBelow || row >= c.emptyFrom) {
                    EXPECT_EQ(ca.kind, row < c.solidBelow ? ChunkKind::Uniform : ChunkKind::Empty);
                    const uint8_t expected = row < c.solidBelow ? c.solidId : 0;
                    for (uint8_t id : b->ids) ASSERT_EQ(id, expected) << cx << " " << row << " " << cz;
                } else {
                    ASSERT_EQ(ChunkHash(*a), ChunkHash(*b)) << cx << " " << row << " " << cz;
                }
                ++checked;
            }
        }
    }
    EXPECT_GT(checked, 20);
}

namespace {
    /// The plans of `kinds` at one spot of the test map's plain, at every turn, hashed together.
    uint64_t PlansHash(std::initializer_list<LandStructureKind> kinds) {
        const StructureWorld& w = StructureSetup();
        const glm::vec2 spot = w.land.origin + glm::vec2(600.0f, 400.0f);
        uint64_t hash = 0xcbf29ce484222325ull;
        for (const LandStructureKind kind : kinds)
            for (int turn = 0; turn < 4; ++turn) {
                const LandStructureSite s = PlanLandStructureAt(*w.map, w.land, kind, spot, turn, 12345u);
                EXPECT_FALSE(s.plan.records.empty()) << LandStructureName(kind);
                hash = (hash ^ FortPlanHash(s.plan)) * 0x100000001b3ull;
            }
        return hash;
    }
}

// The ruined hall, the woodcutter camp, the shepherd hut and the stone ring: their plans are pinned.
TEST(LandStructures, WaysideFillGoldenHash) {
    const uint64_t hash =
        PlansHash({LandStructureKind::RuinedHall, LandStructureKind::WoodcutterCamp, LandStructureKind::ShepherdHut, LandStructureKind::StoneRing});
    std::printf("Wayside fill golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, 0xea2aac5eae1a065eull);
}

// The lived-in kinds (settlements.md "New kinds"): their plans are pinned.
TEST(LandStructures, LivedInKindsGoldenHash) {
    const uint64_t hash = PlansHash({LandStructureKind::House, LandStructureKind::Garden, LandStructureKind::Field, LandStructureKind::Pen});
    std::printf("Lived-in kinds golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, 0xe0c8ca043b9333d2ull);
}

// settlements.md "Rules for every site" 3: outside its cluster a landmark kind keeps 300 m from itself, and clusters of
// one role keep 300 m apart; the sites of a cluster stand together.
TEST(LandStructures, KindsAndRolesKeep300mOutsideTheirCluster) {
    const StructureWorld& w = StructureSetup();
    const auto lived = [](LandStructureKind k) {
        return k == LandStructureKind::House || k == LandStructureKind::Garden || k == LandStructureKind::Field || k == LandStructureKind::Pen ||
               k == LandStructureKind::Well;
    };
    ASSERT_FALSE(w.plan.sites.empty());
    for (size_t n = 0; n < w.plan.sites.size(); ++n) {
        const LandStructureSite& a = w.plan.sites[n];
        EXPECT_GE(a.cluster, 0);
        for (size_t m = n + 1; m < w.plan.sites.size(); ++m) {
            const LandStructureSite& b = w.plan.sites[m];
            const float d = glm::length(a.at - b.at);
            if (a.cluster == b.cluster) {
                EXPECT_EQ(a.role, b.role);
                // The village ring's arcs stand round the whole village: 2 of them may lie across it from each other.
                const bool ring = a.kind == LandStructureKind::VillageWall || b.kind == LandStructureKind::VillageWall;
                // A shrine's footpath runs to a road up to 150 m away.
                EXPECT_LT(d, a.role == LandRole::Village ? (ring ? 400.0f : 240.0f) : (a.role == LandRole::Shrine ? 160.0f : 80.0f))
                    << LandStructureName(a.kind) << " and " << LandStructureName(b.kind) << " of one cluster";
                continue;
            }
            // Tally shrines stand closer together; their footpaths keep no distance (structures.md "Placement").
            if (a.role == LandRole::Shrine && b.role == LandRole::Shrine) {
                if (a.kind == LandStructureKind::TallyShrine && b.kind == a.kind) EXPECT_GE(d, 150.0f) << LandStructureName(a.kind);
                continue;
            }
            if (a.kind == b.kind && !lived(a.kind)) EXPECT_GE(d, 300.0f) << LandStructureName(a.kind);
            if (a.role == b.role) EXPECT_GE(d, 300.0f) << LandRoleName(a.role);
        }
    }
}

// Each role's reason holds where it placed its cluster (settlements.md "Roles"): a waypost's waystone stands beside a
// route, a farm's house near one, a shepherd's hut and an old site far from every route.
TEST(LandStructures, EachRoleStandsWhereItsReasonHolds) {
    const StructureWorld& w = StructureSetup();
    std::vector<glm::vec2> route;
    for (const LandRoad& r : w.map->roads)
        for (size_t k = 0; k < r.x.size(); ++k) route.push_back(w.land.origin + glm::vec2(r.x[k], r.z[k]));
    ASSERT_FALSE(route.empty());
    const auto routeDistance = [&](glm::vec2 c) {
        float best = 1.0e30f;
        for (const glm::vec2& p : route) best = std::min(best, glm::length(p - c));
        return best;
    };
    std::set<LandRole> roles;
    for (const LandStructureSite& s : w.plan.sites) {
        roles.insert(s.role);
        const float d = routeDistance(s.at);
        switch (s.role) {
        case LandRole::Waypost:
            if (s.kind == LandStructureKind::Waystone) EXPECT_LT(d, 10.0f);
            break;
        case LandRole::Farm:
            if (s.kind == LandStructureKind::House) EXPECT_LT(d, 75.0f);
            break;
        case LandRole::Shepherd: EXPECT_GT(d, 25.0f); break;
        case LandRole::OldSite: EXPECT_GT(d, 60.0f); break;
        default: break;
        }
    }
    EXPECT_GE(roles.size(), 3u) << "the roles vary";
}

// The village's kinds (settlements.md "The town planner"): their plans are pinned.
TEST(LandStructures, VillageKindsGoldenHash) {
    const uint64_t hash =
        PlansHash({LandStructureKind::Longhouse, LandStructureKind::Smithy, LandStructureKind::Market, LandStructureKind::VillageGate,
                   LandStructureKind::Barn, LandStructureKind::Chapel});
    std::printf("Village kinds golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, 0xe7b071f59d0bdf78ull);
}

// settlements.md "The town planner": the plaza stands on the spawn with nothing within 4 m of it over its paving; the village
// has its inn, smithy and shrine and enough houses, each lived-in building with a door and a walk to its back room.
TEST(LandStructures, TheVillageStandsOnTheSpawnWithAClearPlaza) {
    const StructureWorld& w = StructureSetup();
    const glm::vec2 spawn = LandSpawn(*w.map, w.land);
    const LandStructureSite* plaza = nullptr;
    std::set<LandStructureKind> kinds;
    int buildings = 0;
    for (const LandStructureSite& s : w.plan.sites) {
        if (s.group != LandStructureGroup::Village) continue;
        EXPECT_EQ(s.role, LandRole::Village);
        kinds.insert(s.kind);
        if (s.kind == LandStructureKind::Market) plaza = &s;
        if (s.kind == LandStructureKind::House || s.kind == LandStructureKind::Longhouse || s.kind == LandStructureKind::Smithy ||
            s.kind == LandStructureKind::ChimeTower || s.kind == LandStructureKind::Chapel || s.kind == LandStructureKind::Barn)
            ++buildings;
        if (s.kind == LandStructureKind::House || s.kind == LandStructureKind::Longhouse) {
            EXPECT_FALSE(s.plan.openings.empty()) << LandStructureName(s.kind) << ": a door";
            EXPECT_FALSE(s.plan.walkTargets.empty()) << LandStructureName(s.kind) << ": a walk inside";
        }
    }
    ASSERT_NE(plaza, nullptr);
    EXPECT_LT(glm::length(plaza->at - spawn), 0.1f);
    for (const LandStructureKind k : {LandStructureKind::Longhouse, LandStructureKind::Smithy, LandStructureKind::Chapel, LandStructureKind::House})
        EXPECT_TRUE(kinds.count(k)) << LandStructureName(k);
    EXPECT_GE(buildings, 6);
    EXPECT_LE(buildings, 16);
    const float vs = w.land.voxelSize;
    const glm::vec2 lo = spawn - 4.0f, hi = spawn + 4.0f;
    for (const LandStructureSite& s : w.plan.sites)
        for (const FortRecord& r : s.plan.records) {
            // A pad (land.md "Foundations") is the ground itself: nothing stands on the plaza over it.
            if (r.id == 0 || r.shape == FortShape::Crag || float(r.max.y) * vs <= plaza->ground + 0.1f) continue;
            const bool apart = float(r.max.x) * vs <= lo.x || float(r.min.x) * vs >= hi.x || float(r.max.z) * vs <= lo.y || float(r.min.z) * vs >= hi.y;
            EXPECT_TRUE(apart) << LandStructureName(s.kind) << " stands in the spawn area";
        }
}

// settlements.md "Furniture" and "Light inside": a lived-in room has glowing embers, coals or a lantern and a light for
// each hearth, forge and lantern, inside its own bounds and over its floor.
TEST(LandStructures, EveryLivedInRoomIsFurnishedAndLit) {
    const StructureWorld& w = StructureSetup();
    const float vs = w.land.voxelSize;
    for (const LandStructureKind kind : {LandStructureKind::House, LandStructureKind::Longhouse, LandStructureKind::Smithy})
        for (int turn = 0; turn < 4; ++turn) {
            const LandStructureSite s =
                PlanLandStructureAt(*w.map, w.land, kind, w.land.origin + glm::vec2(600.0f, 400.0f), turn, 77u + uint32_t(turn));
            EXPECT_GE(s.plan.lights.size(), kind == LandStructureKind::Smithy ? 1u : 2u) << LandStructureName(kind);
            int glowing = 0;
            for (const FortRecord& r : s.plan.records) glowing += r.id != 0 && r.id == w.land.materials.torch ? 1 : 0;
            EXPECT_GE(glowing, 1) << LandStructureName(kind) << ": embers, coals or a lantern";
            for (const FortLight& l : s.plan.lights) {
                EXPECT_GE(l.at.x, float(s.min.x) * vs);
                EXPECT_LE(l.at.x, float(s.max.x) * vs);
                EXPECT_GE(l.at.z, float(s.min.z) * vs);
                EXPECT_LE(l.at.z, float(s.max.z) * vs);
                EXPECT_GT(l.at.y, s.ground);
            }
        }
}

// land.md "The goblin dungeon ([land-7c])": its plan is pinned.
TEST(LandStructures, GoblinDungeonGoldenHash) {
    const uint64_t hash = PlansHash({LandStructureKind::GoblinDungeon});
    std::printf("Goblin dungeon golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, 0xfa9a8ea9d8f3a875ull);
}

// In a cave the goblin mine stands in the chamber, its shift hall's floor on the tunnel's floor, and names the floors the
// reach check walks to, its goblins' homes (the chief's last, in the Mother Lode) and its places; its lamps light it. The
// planner puts it there unless its halls would reach Hollowkeep's 30 m (the test map's cave lies beside the castle).
TEST(LandStructures, TheGoblinDungeonStandsInTheCave) {
    const StructureWorld& w = StructureSetup();
    const LandCave& cave = w.map->cave;
    ASSERT_TRUE(cave.placed);
    const glm::vec2 chamber = w.land.origin + glm::vec2(cave.x[1], cave.z[1]);
    for (int turn = 0; turn < 4; ++turn) {
        const LandStructureSite s = PlanLandStructureAt(*w.map, w.land, LandStructureKind::GoblinDungeon, chamber, turn, 9u);
        EXPECT_NEAR(s.ground, cave.y[1] - 0.55f * cave.radius, w.land.voxelSize);
        EXPECT_EQ(s.plan.walkTargets.size(), 21u);
        EXPECT_LT(s.plan.records.size(), 1300u);
        ASSERT_EQ(s.homes.size(), kMaxGoblins);
        EXPECT_FLOAT_EQ(s.homes.back().y, s.ground - 12.0f) << "the chief on the Mother Lode's floor";
        for (const char* name : {"yard", "adit", "shift", "bunks", "store", "dig", "scaffold", "gallery", "smelter", "drift", "lode", "gallery-walk"})
            EXPECT_TRUE(std::any_of(s.plan.rooms.begin(), s.plan.rooms.end(), [&](const FortRoom& r) { return std::string_view(r.name) == name; })) << name;
    }
    int dungeons = 0;
    for (const LandStructureSite& s : w.plan.sites) {
        if (s.kind != LandStructureKind::GoblinDungeon) continue;
        ++dungeons;
        EXPECT_EQ(s.group, LandStructureGroup::Dungeon);
        EXPECT_EQ(s.role, LandRole::Dungeon);
        EXPECT_LT(glm::length(s.at - chamber), 0.1f);
    }
    EXPECT_LE(dungeons, 1);
}

// goblin-mines.md "What stands today, and the space there is": the rock over each hall, from its roof with the rough
// steps of 1 m to the ground. `vortex_land --bench` holds the mine on the world map to kMineRockCover; here each hall of a
// mine planned in the test map's cave is measured against the ground column by column.
TEST(LandStructures, TheMineKeepsItsRockCover) {
    const StructureWorld& w = StructureSetup();
    const LandCave& cave = w.map->cave;
    ASSERT_TRUE(cave.placed);
    const LandStructureSite s =
        PlanLandStructureAt(*w.map, w.land, LandStructureKind::GoblinDungeon, w.land.origin + glm::vec2(cave.x[1], cave.z[1]), CaveTurn(cave), 9u);
    const std::vector<MineCover> covers = MineRockCoverOf(*w.map, w.land, s);
    EXPECT_EQ(covers.size(), 10u) << "every place but the yard, the adit and the scaffold";
    for (const MineCover& c : covers) {
        const auto room = std::find_if(s.plan.rooms.begin(), s.plan.rooms.end(), [&](const FortRoom& r) { return std::string_view(r.name) == c.hall; });
        ASSERT_NE(room, s.plan.rooms.end());
        EXPECT_NEAR(LandHeight(*w.map, w.land, c.at.x, c.at.y), room->box.max.y + 1.0f + c.cover, 1.0e-3f) << c.hall;
        const glm::vec3 middle = 0.5f * (room->box.min + room->box.max);
        EXPECT_LE(c.cover, LandHeight(*w.map, w.land, middle.x, middle.z) - room->box.max.y - 1.0f + 0.5f) << c.hall;
    }
    EXPECT_TRUE(MineRockCoverOf(*w.map, w.land, w.plan.sites[0]).empty());
}

// goblin-mines.md "The visual style": the plan has at most 30 lights, and from every walk target at most 12 of those the game draws
// there (voxel::kMineLightReach) can meet a view of 90 x 60 degrees, in any of 16 directions.
TEST(LandStructures, TheMineKeepsItsLightBudget) {
    const StructureWorld& w = StructureSetup();
    const LandCave& cave = w.map->cave;
    ASSERT_TRUE(cave.placed);
    const LandStructureSite s =
        PlanLandStructureAt(*w.map, w.land, LandStructureKind::GoblinDungeon, w.land.origin + glm::vec2(cave.x[1], cave.z[1]), CaveTurn(cave), 9u);
    EXPECT_LE(s.plan.lights.size(), 30u);
    const LandStructureSite* maze = FindLandStructure(w.plan, LandStructureKind::MineMaze);
    ASSERT_NE(maze, nullptr);
    EXPECT_LE(maze->plan.lights.size(), 13u);
    std::vector<FortLight> lights = s.plan.lights;
    lights.insert(lights.end(), maze->plan.lights.begin(), maze->plan.lights.end());
    std::vector<glm::vec3> targets = s.plan.walkTargets;
    targets.insert(targets.end(), maze->plan.walkTargets.begin(), maze->plan.walkTargets.end());
    int worst = 0;
    for (const glm::vec3& t : targets) {
        const glm::vec3 eye = t + glm::vec3(0.0f, 1.6f, 0.0f);
        for (int k = 0; k < 16; ++k) {
            const float a = float(k) * 0.39269908f;
            const glm::vec3 f(std::cos(a), 0.0f, std::sin(a)), r(-f.z, 0.0f, f.x);
            int lit = 0;
            for (size_t n = 0; n < lights.size(); ++n) {
                const FortLight& l = lights[n];
                const glm::vec3 d = l.at - eye;
                if (glm::length(d) > (n < s.plan.lights.size() ? kMineLightReach : kMazeLightReach)) continue;
                // The side planes at 45 degrees and the top and bottom ones at 30.
                const float along = glm::dot(d, f), side = std::abs(glm::dot(d, r)), up = std::abs(d.y);
                if ((side - along) * 0.70710678f > l.radius || up * 0.8660254f - along * 0.5f > l.radius || along < -l.radius) continue;
                ++lit;
            }
            worst = std::max(worst, lit);
            EXPECT_LE(lit, 12) << "from (" << t.x - s.at.x << ", " << t.y - s.ground << ", " << t.z - s.at.y << "), direction " << k;
        }
    }
    std::printf("The mine: %zu records, %zu lights, at most %d of them in one view\n", s.plan.records.size(), s.plan.lights.size(), worst);
}

// goblin-mines.md "How the place tells it": the 6 notes lie where the story puts them, from the yard down to the low drift,
// each at a height that the prompt reaches from the floor; the name board's text is cut twice as large as a note's.
TEST(LandStructures, TheMineTellsItsStory) {
    const StructureWorld& w = StructureSetup();
    const LandCave& cave = w.map->cave;
    ASSERT_TRUE(cave.placed);
    const glm::vec2 chamber = w.land.origin + glm::vec2(cave.x[1], cave.z[1]);
    for (int turn = 0; turn < 4; ++turn) {
        const LandStructureSite s = PlanLandStructureAt(*w.map, w.land, LandStructureKind::GoblinDungeon, chamber, turn, 9u);
        const std::pair<const char*, const char*> places[] = {{"mine_board", "yard"},   {"mine_shifts", "shift"},    {"mine_ledger", "shift"},
                                                              {"mine_letter", "bunks"}, {"mine_furnace", "smelter"}, {"mine_seal", "dig"}};
        ASSERT_EQ(s.plan.readables.size(), std::size(places));
        for (size_t n = 0; n < std::size(places); ++n) {
            const FortReadable& note = s.plan.readables[n];
            EXPECT_STREQ(note.id, places[n].first);
            const FortRoom* room = FindFortRoom(s.plan, places[n].second);
            ASSERT_NE(room, nullptr) << places[n].second;
            if (n == 0) continue;   // the yard's ground is the hill's
            EXPECT_TRUE(note.at.x > room->box.min.x && note.at.x < room->box.max.x && note.at.z > room->box.min.z && note.at.z < room->box.max.z) << note.id;
            EXPECT_GE(note.at.y, room->floor + 1.0f) << note.id;
            EXPECT_LE(note.at.y, room->floor + 1.75f) << note.id;
        }
        int large = 0;
        for (const FortRecord& r : s.plan.records)
            if (r.shape == FortShape::Carve && r.half > 0.0f) large += s.plan.texts[r.text] == "LOWBELL" || s.plan.texts[r.text] == "MINE" ? 1 : 0;
        EXPECT_EQ(large, 2);
    }
}

namespace {
    /// The flooded cave on the test map's plain, cut into solid stone; `without` leaves the cavern of that name out.
    SwimWay SwimTheCave(std::string_view without = "") {
        const StructureWorld& w = StructureSetup();
        LandStructureSite cave = PlanLandStructureAt(*w.map, w.land, LandStructureKind::FloodedCave, w.land.origin + glm::vec2(600.0f, 400.0f), 0, 1u);
        for (const FortRoom& r : cave.plan.rooms)
            if (without == r.name)
                std::erase_if(cave.plan.records, [&](const FortRecord& c) { return c.shape == FortShape::Cavern && c.a == glm::vec2(r.box.min.x, r.box.min.z); });
        const float vs = w.land.voxelSize;
        const glm::ivec3 c0 = (cave.min >> 5) - 1, size = (cave.max >> 5) + 2 - c0;
        std::vector<std::unique_ptr<Chunk>> chunks;
        const std::vector<float> ground(size_t(kChunkSize) * size_t(kChunkSize), float(cave.max.y + 200));
        for (int z = 0; z < size.z; ++z)
            for (int y = 0; y < size.y; ++y)
                for (int x = 0; x < size.x; ++x) {
                    chunks.push_back(std::make_unique<Chunk>());
                    std::memset(chunks.back()->ids, w.land.materials.stone, sizeof(chunks.back()->ids));
                    StampFort(cave.plan, w.land.materials, vs, c0 + glm::ivec3(x, y, z), ground.data(), *chunks.back());
                }
        const auto voxel = [&](const glm::ivec3& v) {
            const glm::ivec3 c = (v >> 5) - c0;
            return chunks[(size_t(c.z) * size_t(size.y) + size_t(c.y)) * size_t(size.x) + size_t(c.x)]->ids[Chunk::VoxelIndex(v.x & 31, v.y & 31, v.z & 31)];
        };
        const glm::vec3 from = glm::vec3(cave.at.x, cave.ground - 0.5f, cave.at.y + 4.0f);
        return FindSwimWay(voxel, w.land.materials.water, vs, glm::vec3(cave.min) * vs, glm::vec3(cave.max) * vs, from, cave.way.back());
    }
}

// castle-siege.md "The flooded cave way": a body swims the cave from the cistern's broken wall to the mine's mouth. Its breath is the
// only difficulty: the longest way without air is over 20 m and at most kCaveLongestDive. A way with one passage shut is none.
TEST(LandStructures, TheFloodedCaveIsSwumFromEndToEnd) {
    const SwimWay way = SwimTheCave();
    std::printf("The flooded cave: %d dives, the longest %.2f m\n", way.dives, double(way.longestDive));
    EXPECT_TRUE(way.reached);
    EXPECT_GE(way.dives, 5);
    EXPECT_GT(way.longestDive, 20.0f);
    EXPECT_LE(way.longestDive, kCaveLongestDive);
    EXPECT_FALSE(SwimTheCave("long-dive").reached);
}

// No enemy, trap or tree rule knows the cave, and its lights keep the mine's budget: at most 12 in reach of any place in it.
TEST(LandStructures, TheFloodedCaveHasNoEnemyAndFewLights) {
    const StructureWorld& w = StructureSetup();
    const LandStructureSite cave =
        PlanLandStructureAt(*w.map, w.land, LandStructureKind::FloodedCave, w.land.origin + glm::vec2(600.0f, 400.0f), 0, 1u);
    EXPECT_TRUE(cave.homes.empty());
    const LandTraps traps = LandTrapsOf(cave);
    EXPECT_TRUE(traps.blades.empty() && traps.crumbles.empty());
    for (const FortRoom& r : cave.plan.rooms) {
        int lit = 0;
        for (const FortLight& l : cave.plan.lights) lit += glm::length(l.at - r.eye) <= kMineLightReach ? 1 : 0;
        EXPECT_LE(lit, 12) << r.name;
        EXPECT_GE(lit, 1) << r.name;
    }
    LandStructures alone;
    alone.sites.push_back(cave);
    IndexLandStructures(alone, w.land.voxelSize);
    EXPECT_FALSE(NearLandStructure(alone, w.land.voxelSize, cave.at.x, cave.at.y, 1.0f));
}

// [trap-1] traps.md "Trap rooms and placement": the mine's log hangs where the low drift starts at every
// turn (44 m along the frame's u, 2.375 m over the Great Dig's floor, 8 m under F, its axis across the passage); the summit tower has 3
// blades and 8 crumbling blocks; no other kind has traps.
TEST(LandStructures, TheTrapsHangWhereTheirPlansSay) {
    const StructureWorld& w = StructureSetup();
    const LandCave& cave = w.map->cave;
    ASSERT_TRUE(cave.placed);
    const glm::vec2 chamber = w.land.origin + glm::vec2(cave.x[1], cave.z[1]);
    for (int turn = 0; turn < 4; ++turn) {
        const LandStructureSite s = PlanLandStructureAt(*w.map, w.land, LandStructureKind::GoblinDungeon, chamber, turn, 9u);
        const LandTraps traps = LandTrapsOf(s);
        ASSERT_EQ(traps.blades.size(), 1u) << "turn " << turn;
        EXPECT_TRUE(traps.crumbles.empty());
        const LandTrapBlade& log = traps.blades[0];
        EXPECT_TRUE(log.log);
        const glm::vec2 d = glm::vec2(log.pivot.x, log.pivot.z) - s.at;
        EXPECT_NEAR(glm::length(d), 44.0f, 0.01f) << "turn " << turn;
        EXPECT_NEAR(log.pivot.y, s.ground - 8.0f + 2.375f, 0.01f);
        EXPECT_NEAR(log.floor, s.ground - 8.0f, 0.01f);
        EXPECT_NEAR(d.x * float(log.axis.x) + d.y * float(log.axis.z), 0.0f, 0.01f) << "the axis runs across the tunnel";
        EXPECT_EQ(log.periodTicks % 4, 0);
    }
    const LandStructureSite* tower = FindLandStructure(w.plan, LandStructureKind::SummitTower);
    ASSERT_NE(tower, nullptr);
    const LandTraps traps = LandTrapsOf(*tower);
    EXPECT_EQ(traps.blades.size(), 3u);
    EXPECT_EQ(traps.crumbles.size(), 8u);
    for (const LandStructureSite& site : w.plan.sites) {
        if (site.kind == LandStructureKind::SummitTower || site.kind == LandStructureKind::GoblinDungeon || site.kind == LandStructureKind::MineMaze) continue;
        const LandTraps none = LandTrapsOf(site);
        EXPECT_TRUE(none.blades.empty() && none.crumbles.empty()) << LandStructureName(site.kind);
    }
}

// summit-tower.md "Tests": the tower planned on two bakes of the map is the same; its plan at every turn and on flat
// ground is pinned.
TEST(LandStructures, SummitTowerIsTheSameOnTwoBakes) {
    const StructureWorld& w = StructureSetup();
    const LandMap again = BakeLand(Knoll());
    const LandStructures plan = PlanLandStructures(again, w.land);
    const LandStructureSite* a = FindLandStructure(w.plan, LandStructureKind::SummitTower);
    const LandStructureSite* b = FindLandStructure(plan, LandStructureKind::SummitTower);
    ASSERT_NE(a, nullptr);
    ASSERT_NE(b, nullptr);
    EXPECT_EQ(FortPlanHash(a->plan), FortPlanHash(b->plan));
    EXPECT_EQ(a->at, b->at);
    EXPECT_EQ(a->turn, b->turn);
    const uint64_t hash = PlansHash({LandStructureKind::SummitTower});
    MaterialLibrary library;
    const WorldMaterials m = RegisterDefaultWorldMaterials(library);
    const uint64_t flat = FortPlanHash(PlanSummitTower(m, 0.125f, {10.0f, -4.0f}, 1, 12.0f, 10.5f).plan);
    EXPECT_EQ(flat, FortPlanHash(PlanSummitTower(m, 0.125f, {10.0f, -4.0f}, 1, 12.0f, 10.5f).plan));
    const uint64_t pinned = hash * 0x100000001b3ull ^ flat;
    std::printf("Summit tower golden hash: 0x%016llxull\n", static_cast<unsigned long long>(pinned));
    EXPECT_EQ(pinned, 0x60c465da999456c0ull);
}

// summit-tower.md "The site": one tower on the map's landmark, a Landmark of the summit's role, no other site within the
// landmark's keep-out; its course has 8 stages, each start in its own zone, and the top over every stage.
TEST(LandStructures, TheSummitTowerStandsOnTheLandmark) {
    const StructureWorld& w = StructureSetup();
    const LandPoint* landmark = nullptr;
    for (const LandPoint& p : w.map->points)
        if (p.kind == LandPointKind::Landmark) landmark = &p;
    const LandStructureSite* tower = FindLandStructure(w.plan, LandStructureKind::SummitTower);
    ASSERT_NE(landmark, nullptr) << "the test map has a landmark";
    ASSERT_NE(tower, nullptr);
    int towers = 0;
    for (const LandStructureSite& s : w.plan.sites) towers += s.kind == LandStructureKind::SummitTower ? 1 : 0;
    EXPECT_EQ(towers, 1);
    EXPECT_LT(glm::length(tower->at - (w.land.origin + glm::vec2(landmark->x, landmark->z))), w.land.voxelSize);
    EXPECT_EQ(tower->group, LandStructureGroup::Landmark);
    EXPECT_EQ(tower->role, LandRole::Summit);
    for (const LandStructureSite& s : w.plan.sites)
        if (&s != tower) EXPECT_GE(glm::length(s.at - tower->at), 36.0f) << LandStructureName(s.kind);
    const SummitTowerCourse course = SummitTowerCourseOf(*tower);
    ASSERT_TRUE(course.placed);
    ASSERT_EQ(course.stages.size(), 9u);
    EXPECT_EQ(course.slabs.size(), 6u);
    for (size_t k = 0; k < course.stages.size(); ++k) {
        ASSERT_FALSE(course.stages[k].steps.empty());
        EXPECT_EQ(course.StageAt(course.stages[k].steps.front().from), static_cast<int>(k));
        EXPECT_GT(course.topFloor, course.stages[k].goalFloor - 0.01f);
    }
    EXPECT_EQ(course.StageAt(glm::vec3(tower->at.x, course.topFloor + 0.05f, tower->at.y)), SummitTowerCourse::kTop);
}

// settlements.md "The village ring": its arcs' plans are pinned.
TEST(LandStructures, VillageRingGoldenHash) {
    const uint64_t hash = PlansHash({LandStructureKind::VillageWall});
    std::printf("Village ring golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, 0x8c431fe539397326ull);
}

// The ring closes the village: 8 arcs or fewer of it 70 m out or more, at least one gate or breach named for the reach
// check, the ditch carved (air records under the ground) and no record of it within 3.5 m of a route.
TEST(LandStructures, TheVillageRingClosesTheVillage) {
    const StructureWorld& w = StructureSetup();
    glm::vec2 village(0.0f);
    for (const LandPoint& p : w.map->points)
        if (p.kind == LandPointKind::Village) village = w.land.origin + glm::vec2(p.x, p.z);
    int arcs = 0;
    size_t targets = 0, carved = 0;
    for (const LandStructureSite& s : w.plan.sites) {
        if (s.kind != LandStructureKind::VillageWall) continue;
        ++arcs;
        EXPECT_EQ(s.group, LandStructureGroup::Village);
        EXPECT_GE(glm::length(s.at - village), 69.0f);
        targets += s.plan.walkTargets.size();
        for (const FortRecord& r : s.plan.records) carved += r.id == 0 ? 1u : 0u;
    }
    EXPECT_GE(arcs, 1);
    EXPECT_LE(arcs, 8);
    EXPECT_GE(targets, 2u);
    EXPECT_GT(carved, 0u) << "the ditch";
}

// The bench's arc of the ring names 3 walk targets: its gate, the ground outside it, and its breach.
TEST(LandStructures, TheRingsArcNamesItsGateAndItsBreach) {
    const StructureWorld& w = StructureSetup();
    for (int turn = 0; turn < 4; ++turn) {
        const LandStructureSite s =
            PlanLandStructureAt(*w.map, w.land, LandStructureKind::VillageWall, w.land.origin + glm::vec2(600.0f, 400.0f), turn, 5u);
        EXPECT_EQ(s.plan.walkTargets.size(), 3u) << "turn " << turn;
    }
}

// settlements.md "Relief": every house carries frames round its door and windows (oak), and over a dozen plans some have
// quoins and some ivy, so no 2 houses read the same.
TEST(LandStructures, EveryHouseCarriesRelief) {
    const StructureWorld& w = StructureSetup();
    const WorldMaterials& m = w.land.materials;
    int quoins = 0, ivy = 0;
    for (uint32_t seed = 0; seed < 12; ++seed) {
        const LandStructureSite s = PlanLandStructureAt(*w.map, w.land, LandStructureKind::House, w.land.origin + glm::vec2(600.0f, 400.0f), 0, seed * 7919u);
        int wood = 0;
        bool q = false, leaf = false;
        for (const FortRecord& r : s.plan.records) {
            wood += r.id == m.wood ? 1 : 0;
            q = q || r.id == m.graniteQuoin;
            leaf = leaf || r.id == m.leaves;
        }
        EXPECT_GE(wood, 9) << "seed " << seed << ": the door's and the windows' frames";
        quoins += q ? 1 : 0;
        ivy += leaf ? 1 : 0;
    }
    EXPECT_GT(quoins, 0);
    EXPECT_LT(quoins, 12);
    EXPECT_GT(ivy, 0);
    EXPECT_LT(ivy, 12);
}

// The foundation rule on the planned sites (land.md "Foundations"): every floor the map plans stands on its pad (no air
// under it, not dug in past the cut), every door of its building opens at the floor onto the ground, and two plans give
// the same footings.
TEST(LandStructures, EveryFloorStandsOnItsPadAndEveryDoorOpensOnTheGround) {
    const StructureWorld& w = StructureSetup();
    const LandStructures again = PlanLandStructures(*w.map, w.land);
    ASSERT_EQ(again.sites.size(), w.plan.sites.size());
    BenchOptions options;
    options.threads = 2;
    options.world = w.map;
    BenchTerrain site;
    std::string error;
    ASSERT_TRUE(ParseBenchTerrain("site", site, error)) << error;
    int floors = 0;
    for (size_t n = 0; n < w.plan.sites.size(); ++n) {
        const FortPlan& plan = w.plan.sites[n].plan;
        const FortPlan& twin = again.sites[n].plan;
        ASSERT_EQ(plan.footings.size(), twin.footings.size());
        for (size_t k = 0; k < plan.footings.size(); ++k) {
            EXPECT_EQ(plan.footings[k].floor, twin.footings[k].floor);
            EXPECT_EQ(plan.footings[k].min, twin.footings[k].min);
        }
        if (plan.footings.empty()) continue;
        ++floors;
        // Each door's sill is its building's floor.
        for (const FortOpening& o : plan.openings) EXPECT_FLOAT_EQ(o.sill, plan.footings[0].floor) << LandStructureName(w.plan.sites[n].kind);
        BenchStructure s;
        s.site = int(n);
        const BenchResult r = RunStructureBench(s, site, options);
        ASSERT_EQ(r.error, "") << r.name;
        for (const BenchCheck c : {BenchCheck::Footing, BenchCheck::Buried, BenchCheck::Step, BenchCheck::Floating})
            EXPECT_EQ(r.counts[size_t(c)], 0u) << BenchSummary(r);
    }
    EXPECT_GE(floors, 4);
}

namespace {
    /// The first 3 hashes whose tally shrines have the 3 layouts, at the plain's spot of PlansHash.
    std::vector<LandStructureSite> ShrineLayouts(int turn) {
        const StructureWorld& w = StructureSetup();
        const glm::vec2 spot = w.land.origin + glm::vec2(600.0f, 400.0f);
        std::vector<LandStructureSite> out(kShrineLayouts);
        std::vector<bool> have(kShrineLayouts, false);
        for (uint32_t hash = 1; hash < 64; ++hash) {
            LandStructureSite s = PlanLandStructureAt(*w.map, w.land, LandStructureKind::TallyShrine, spot, turn, hash);
            const size_t layout = size_t(TallyShrineOf(s).layout);
            if (have[layout]) continue;
            have[layout] = true;
            out[layout] = std::move(s);
        }
        EXPECT_TRUE(have[0] && have[1] && have[2]);
        return out;
    }
}

// structures.md "Tests": the tally shrine's 3 layouts at every turn and a footpath piece are pinned; the shrines the test
// map plans are the same on two bakes.
TEST(LandStructures, TallyShrineIsTheSameOnTwoBakes) {
    const StructureWorld& w = StructureSetup();
    uint64_t hash = 0xcbf29ce484222325ull;
    for (int turn = 0; turn < 4; ++turn)
        for (const LandStructureSite& s : ShrineLayouts(turn)) hash = (hash ^ FortPlanHash(s.plan)) * 0x100000001b3ull;
    hash = (hash ^ PlansHash({LandStructureKind::Footpath})) * 0x100000001b3ull;
    const LandMap again = BakeLand(Knoll());
    const LandStructures plan = PlanLandStructures(again, w.land);
    ASSERT_EQ(plan.sites.size(), w.plan.sites.size());
    for (size_t n = 0; n < plan.sites.size(); ++n) {
        if (plan.sites[n].group != LandStructureGroup::Puzzle) continue;
        EXPECT_EQ(FortPlanHash(plan.sites[n].plan), FortPlanHash(w.plan.sites[n].plan)) << n;
        EXPECT_EQ(plan.sites[n].at, w.plan.sites[n].at) << n;
    }
    std::printf("Tally shrine golden hash: 0x%016llxull\n", static_cast<unsigned long long>(hash));
    EXPECT_EQ(hash, 0x3db301e1c45f1aedull);
}

// structures.md "The tally shrine": each layout leaves its device places (2, 4 or 3 niches of the element pair in turn,
// the vault door between the hall and the vault behind it), names a walk, a sight line and a core for each, and has 3
// lights; the door and the niches face into the hall.
TEST(LandStructures, EachShrineLayoutLeavesItsDevicePlaces) {
    const size_t niches[kShrineLayouts] = {2, 4, 3};
    for (int turn = 0; turn < 4; ++turn) {
        const std::vector<LandStructureSite> sites = ShrineLayouts(turn);
        for (int layout = 0; layout < kShrineLayouts; ++layout) {
            const LandStructureSite& site = sites[size_t(layout)];
            const TallyShrine t = TallyShrineOf(site);
            ASSERT_TRUE(t.placed);
            EXPECT_EQ(t.layout, ShrineLayout(layout));
            EXPECT_NE(t.elements[0], t.elements[1]);
            ASSERT_EQ(t.niches.size(), niches[layout]) << ShrineLayoutName(t.layout);
            EXPECT_EQ(site.plan.sights.size(), t.niches.size() + 1);
            EXPECT_EQ(site.plan.cores.size(), t.niches.size() + 2);
            EXPECT_EQ(site.plan.walkTargets.size(), t.niches.size() + 2);
            EXPECT_EQ(site.plan.lights.size(), 3u);
            EXPECT_FLOAT_EQ(t.floor, site.ground);
            const glm::vec2 front = glm::vec2(t.eye.x, t.eye.z) - site.at;
            const auto along = [&](glm::vec3 p) { return glm::dot(glm::vec2(p.x, p.z) - site.at, front) / glm::dot(front, front); };
            EXPECT_GT(along(t.door), 1.0f);
            EXPECT_LT(along((t.vaultDoor.min + t.vaultDoor.max) * 0.5f), -0.9f);
            EXPECT_LT(along((t.vault.min + t.vault.max) * 0.5f), along((t.vaultDoor.min + t.vaultDoor.max) * 0.5f));
            EXPECT_LT(along(t.tally), along((t.vault.min + t.vault.max) * 0.5f));
            EXPECT_EQ(t.screen.max.y > t.screen.min.y, t.layout == ShrineLayout::Screen);
            for (size_t k = 0; k < t.niches.size(); ++k) {
                const ShrineNiche& n = t.niches[k];
                EXPECT_EQ(n.element, t.elements[k % 2]);
                EXPECT_TRUE(t.hall.Contains(n.stand + glm::vec3(0.0f, 0.1f, 0.0f))) << k;
                EXPECT_FALSE(t.hall.Contains(n.glyph)) << k;
                // The core lies behind the glyph, farther from the hall's middle.
                const glm::vec3 c = (n.core.min + n.core.max) * 0.5f;
                EXPECT_GT(glm::length(glm::vec2(c.x, c.z) - site.at), glm::length(glm::vec2(n.glyph.x, n.glyph.z) - site.at)) << k;
            }
        }
    }
}

// structures.md "Placement": on the test map every tally shrine is a puzzle site of the shrine role, 150 m from another,
// 48 m from the village and the landing (the spawns) and 36 m from the landmark; its footpath runs from its steps to a
// route in pieces of its cluster, over dry ground.
TEST(LandStructures, PuzzleSitesKeepTheirSpacing) {
    const StructureWorld& w = StructureSetup();
    std::vector<glm::vec2> route;
    for (const LandRoad& r : w.map->roads)
        for (size_t k = 0; k < r.x.size(); ++k) route.push_back(w.land.origin + glm::vec2(r.x[k], r.z[k]));
    const auto nearestRoute = [&](glm::vec2 p) {
        float best = 1.0e30f;
        for (const glm::vec2& q : route) best = std::min(best, glm::length(q - p));
        return best;
    };
    int shrines = 0;
    for (size_t n = 0; n < w.plan.sites.size(); ++n) {
        const LandStructureSite& s = w.plan.sites[n];
        if (s.kind != LandStructureKind::TallyShrine) {
            if (s.kind == LandStructureKind::Footpath) EXPECT_EQ(s.group, LandStructureGroup::Puzzle);
            continue;
        }
        ++shrines;
        EXPECT_EQ(s.group, LandStructureGroup::Puzzle);
        EXPECT_EQ(s.role, LandRole::Shrine);
        for (const LandPoint& p : w.map->points) {
            const float d = glm::length(s.at - (w.land.origin + glm::vec2(p.x, p.z)));
            if (p.kind == LandPointKind::Village || p.kind == LandPointKind::Landing) EXPECT_GE(d, 48.0f) << n;
            if (p.kind == LandPointKind::Landmark) EXPECT_GE(d, 36.0f) << n;
        }
        for (const LandStructureSite& o : w.plan.sites)
            if (&o != &s && o.kind == LandStructureKind::TallyShrine) EXPECT_GE(glm::length(o.at - s.at), 150.0f) << n;
        // Its footpath: the pieces after it, of its cluster, end to end from the steps to a route.
        std::vector<glm::vec3> line;
        for (size_t m = n + 1; m < w.plan.sites.size() && w.plan.sites[m].kind == LandStructureKind::Footpath; ++m) {
            EXPECT_EQ(w.plan.sites[m].cluster, s.cluster);
            ASSERT_EQ(w.plan.sites[m].plan.records.size(), 1u);
            const FortRecord& r = w.plan.sites[m].plan.records[0];
            EXPECT_EQ(r.shape, FortShape::Road);
            if (!line.empty()) EXPECT_EQ(line.back(), r.points.front());
            line.insert(line.end(), r.points.begin(), r.points.end());
        }
        ASSERT_GE(line.size(), 2u) << n;
        EXPECT_LT(glm::length(glm::vec2(line.front().x, line.front().y) - glm::vec2(s.plan.walkFrom.x, s.plan.walkFrom.z)), 1.5f);
        EXPECT_LT(nearestRoute(glm::vec2(line.back().x, line.back().y)), 2.5f);
        for (const glm::vec3& p : line) EXPECT_LE(LandWaterLevel(*w.map, w.land, p.x, p.y), kNoLandWater);
    }
    std::printf("Tally shrines on the test map: %d\n", shrines);
    EXPECT_GE(shrines, 1);
}

// The ground colour map (docs/design/land-detail.md) leaves built stone alone: a texel where a box of Hollowkeep
// or of a wayside structure meets the ground carries the mark, and open land carries the ground's height.
TEST(LandTint, TexelsWhereStructuresMeetTheGroundCarryTheMark) {
    const StructureWorld& w = StructureSetup();
    MaterialLibrary materials;
    RegisterDefaultWorldMaterials(materials);
    const LandTint tint = BakeLandTint(*w.map, w.land, materials);
    ASSERT_FALSE(tint.Empty());
    EXPECT_EQ(tint.texels, BakeLandTint(*w.map, w.land, materials, &w.plan).texels);   // the caller's plan is the same plan
    const float texel = w.map->cellSize;
    const auto at = [&](float x, float z) {
        return LandTintTexel(tint, std::clamp(int(std::floor((x - tint.corner.x) / texel)), 0, tint.width - 1),
                             std::clamp(int(std::floor((z - tint.corner.y) / texel)), 0, tint.height - 1));
    };
    int records = 0;
    const auto check = [&](const std::vector<FortRecord>& list) {
        for (const FortRecord& r : list) {
            const glm::vec3 lo = glm::vec3(r.min) * w.land.voxelSize, hi = glm::vec3(r.max) * w.land.voxelSize, mid = (lo + hi) * 0.5f;
            const float ground = LandHeight(*w.map, w.land, mid.x, mid.z);
            if (r.shape != FortShape::Box || r.id == 0 || lo.y > ground || hi.y < ground) continue;
            EXPECT_FLOAT_EQ(at(mid.x, mid.z).a, kLandTintBuilt)
                << "shape " << int(r.shape) << ", " << r.min.x << ".." << r.max.x << ", " << r.min.z << ".." << r.max.z;
            ++records;
        }
    };
    check(w.fort.records);
    for (const LandStructureSite& site : w.plan.sites) check(site.plan.records);
    EXPECT_GT(records, 100);
    // Beside a mark the height is kLandTintFade lower: open ground never meets the mark without that step.
    for (int z = 1; z + 1 < tint.height; ++z)
        for (int x = 1; x + 1 < tint.width; ++x) {
            if (LandTintTexel(tint, x, z).a != kLandTintBuilt) continue;
            for (int k = -1; k <= 1; k += 2) {
                const float beside = LandTintTexel(tint, x + k, z).a;
                if (beside == kLandTintBuilt) continue;
                // The texel's height is the mean of its ground: at the foot of a bank its middle lies metres off it.
                const glm::vec2 lo = tint.corner + glm::vec2(float(x + k), float(z)) * texel;
                float ground = 0.0f;
                for (int n = 0; n < 16; ++n)
                    ground += LandHeight(*w.map, w.land, lo.x + (float(n % 4) + 0.5f) * texel / 4.0f, lo.y + (float(n / 4) + 0.5f) * texel / 4.0f) / 16.0f;
                EXPECT_NEAR(beside, ground + kLandTintFade, 1.5f) << "at " << lo.x << ", " << lo.y;
            }
        }
    int open = 0;
    for (int z = 0; z < tint.height; ++z)
        for (int x = 0; x < tint.width; ++x) open += LandTintTexel(tint, x, z).a > kLandTintBuilt;
    EXPECT_GT(open, tint.width * tint.height * 8 / 10);
}

TEST(LandRelief, WhatIsPlannedStandsOnThePlansGround) {
    const StructureWorld& w = StructureSetup();
    const LandRelief relief = PlanLandRelief(*w.map, w.land, w.fort, w.plan);
    const auto off = [&](float x, float z) { return std::abs(LandReliefHeight(*w.map, w.land, relief, x, z) - LandHeight(*w.map, w.land, x, z)); };
    const auto boxOff = [&](const glm::ivec3& lo, const glm::ivec3& hi) {
        float most = 0.0f;
        for (int z = lo.z; z <= hi.z; z += 4)
            for (int x = lo.x; x <= hi.x; x += 4) most = std::max(most, off(float(x) * w.land.voxelSize, float(z) * w.land.voxelSize));
        return most;
    };
    ASSERT_FALSE(w.plan.sites.empty());
    for (const LandStructureSite& site : w.plan.sites) EXPECT_EQ(boxOff(site.min, site.max), 0.0f) << LandStructureName(site.kind);
    // A mine's yard and its way in lie in the open, its halls under the ground.
    for (const LandStructureSite& site : w.plan.sites)
        for (const std::vector<glm::vec3>* places : {&site.way, &site.homes})
            for (const glm::vec3& p : *places) EXPECT_EQ(off(p.x, p.z), 0.0f) << LandStructureName(site.kind) << " " << p.x << ", " << p.z;
    for (const FortRecord& r : w.fort.records) EXPECT_EQ(boxOff(r.min, r.max), 0.0f);
    ASSERT_FALSE(w.map->roads.empty());
    for (const LandRoad& road : w.map->roads)
        for (size_t k = 0; k < road.x.size(); k += 3) {
            const float x = road.x[k] + w.land.origin.x, z = road.z[k] + w.land.origin.y;
            EXPECT_EQ(off(x, z), 0.0f);
            // Beside it the relief grows slowly: no wall and no drop at the road's edge.
            for (const auto& [dx, dz] : {std::pair{4.0f, 0.0f}, std::pair{-4.0f, 0.0f}, std::pair{0.0f, 4.0f}, std::pair{0.0f, -4.0f}}) EXPECT_LT(off(x + dx, z + dz), 1.0f);
        }
    float most = 0.0f;
    for (float z = -300.0f; z < 300.0f; z += 5.0f)
        for (float x = -300.0f; x < 300.0f; x += 5.0f) most = std::max(most, off(x, z));
    EXPECT_GT(most, 1.0f);   // and somewhere there is relief
}

// structures.md "The ruin's cellar": 1 ruin in 3 has one, in the ruin's own cluster beside it, its stair towards the ruin, clear of
// the castle event's dome and of the village's border; its room lies wholly in the ground.
TEST(LandStructures, OneRuinInThreeHasACellar) {
    const StructureWorld& w = StructureSetup();
    glm::vec2 village(0.0f);
    for (const LandPoint& p : w.map->points)
        if (p.kind == LandPointKind::Village) village = w.land.origin + glm::vec2(p.x, p.z);
    const auto isRuin = [](LandStructureKind k) {
        return k == LandStructureKind::RuinedHall || k == LandStructureKind::BurnedRow || k == LandStructureKind::TowerStump || k == LandStructureKind::Farmstead ||
               k == LandStructureKind::HillTower;
    };
    size_t ruins = 0, cellars = 0;
    for (const LandStructureSite& s : w.plan.sites) {
        ruins += isRuin(s.kind) ? 1u : 0u;
        const RuinCellar c = RuinCellarOf(s);
        if (!c.placed) continue;
        ++cellars;
        EXPECT_EQ(s.group, LandStructureGroup::Puzzle);
        EXPECT_GE(glm::length(s.at - village), 136.0f);
        if (w.map->site.placed) EXPECT_GE(glm::length(s.at - (w.land.origin + glm::vec2(w.map->site.x, w.map->site.z))), 132.0f);
        const auto ruin = std::find_if(w.plan.sites.begin(), w.plan.sites.end(), [&](const LandStructureSite& o) {
            return o.cluster == s.cluster && isRuin(o.kind) && glm::length(o.at - s.at) < 45.0f;
        });
        ASSERT_NE(ruin, w.plan.sites.end());
        const glm::vec2 out = glm::vec2(c.door.x, c.door.z) - s.at;
        EXPECT_GT(glm::dot(out, ruin->at - s.at), 0.0f) << "the stair comes up towards the ruin";
        for (const float x : {c.room.min.x, c.room.max.x})
            for (const float z : {c.room.min.z, c.room.max.z}) EXPECT_GT(LandHeight(*w.map, w.land, x, z), c.room.max.y);
        EXPECT_FLOAT_EQ(c.middle.y, s.ground);
        EXPECT_FLOAT_EQ(c.vault.min.y, c.room.min.y);
    }
    ASSERT_GE(cellars, 1u) << ruins << " ruins";
    EXPECT_LE(cellars, (ruins + 1) / 3);
    EXPECT_GE(cellars + 1, (ruins + 1) / 3) << ruins << " ruins: at most one finds no ground for its cellar";
}

// goblin-mines.md "The maze": on the map it lies under the mine's rock, and both of its ends open into the mine: its shaft
// into the smelter, its way out into the Mother Lode.
TEST(LandStructures, TheMazeOpensIntoTheMine) {
    const StructureWorld& w = StructureSetup();
    const float vs = w.land.voxelSize;
    const LandStructureSite* mine = FindLandStructure(w.plan, LandStructureKind::GoblinDungeon);
    const LandStructureSite* site = FindLandStructure(w.plan, LandStructureKind::MineMaze);
    ASSERT_NE(mine, nullptr);
    ASSERT_NE(site, nullptr);
    EXPECT_EQ(site->cluster, mine->cluster);
    EXPECT_EQ(site->turn, mine->turn);
    const MineMaze maze = MineMazeOf(*site);
    const FortRoom* smelter = FindFortRoom(mine->plan, "smelter");
    const FortRoom* lode = FindFortRoom(mine->plan, "lode");
    ASSERT_NE(smelter, nullptr);
    ASSERT_NE(lode, nullptr);
    EXPECT_NEAR(maze.entrance.y, smelter->floor, 0.01f);
    EXPECT_NEAR(maze.exit.y, lode->floor, 0.01f);
    std::map<std::tuple<int, int, int>, std::unique_ptr<Chunk>> chunks;
    const auto solid = [&](const glm::ivec3& v) {
        const glm::ivec3 c(v.x >> 5, v.y >> 5, v.z >> 5);
        std::unique_ptr<Chunk>& chunk = chunks[{c.x, c.y, c.z}];
        if (!chunk) {
            chunk = std::make_unique<Chunk>();
            w.generator->Generate(c, *chunk);
        }
        return chunk->Get(v.x & 31, v.y & 31, v.z & 31) != 0;
    };
    // From `from`, the floor places inside `room` grown by `by`: a column of 1.75 m of air over a solid voxel.
    const auto reaches = [&](const glm::vec3& from, const FortRoom& room) {
        const auto stand = [&](const glm::ivec3& v) {
            if (!solid(v - glm::ivec3(0, 1, 0))) return false;
            for (int y = 0; y < 14; ++y)
                for (const glm::ivec2 o : {glm::ivec2(0), glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                    if (solid(v + glm::ivec3(o.x, y + (o.x != 0 || o.y != 0 ? 2 : 0), o.y))) return false;
            return true;
        };
        const glm::vec3 middle = 0.5f * (room.box.min + room.box.max);
        std::vector<glm::ivec3> queue = {glm::ivec3(glm::floor((from + glm::vec3(0.0f, 0.5f * vs, 0.0f)) / vs))};
        if (!stand(queue[0])) return false;
        std::set<std::tuple<int, int, int>> seen = {{queue[0].x, queue[0].y, queue[0].z}};
        for (size_t n = 0; n < queue.size() && n < 60000; ++n) {
            const glm::vec3 p = (glm::vec3(queue[n]) + 0.5f) * vs;
            if (std::abs(p.y - room.floor) < 0.5f && std::abs(p.x - middle.x) < 0.3f * (room.box.max.x - room.box.min.x) &&
                std::abs(p.z - middle.z) < 0.3f * (room.box.max.z - room.box.min.z))
                return true;
            for (const glm::ivec2 side : {glm::ivec2(1, 0), glm::ivec2(-1, 0), glm::ivec2(0, 1), glm::ivec2(0, -1)})
                for (int up = 2; up >= -2; --up) {
                    const glm::ivec3 v = queue[n] + glm::ivec3(side.x, up, side.y);
                    if (!stand(v)) continue;
                    if (seen.insert({v.x, v.y, v.z}).second) queue.push_back(v);
                    break;
                }
        }
        return false;
    };
    EXPECT_TRUE(reaches(maze.entrance, *smelter));
    EXPECT_TRUE(reaches(maze.exit, *lode));
}

TEST(LandStructures, TheHillTowersLiftReachesItsFloor) {
    const StructureWorld& w = StructureSetup();
    const float vs = w.land.voxelSize;
    // The knoll's and the rough patch's slopes, in each quarter turn.
    for (const glm::vec2 cell : {glm::vec2(152.0f, 46.0f), glm::vec2(143.0f, 40.0f), glm::vec2(150.0f, 33.0f)}) {
        for (int turn = 0; turn < 4; ++turn) {
            const glm::vec2 at = w.land.origin + cell * 5.0f;
            const LandStructureSite site = PlanLandStructureAt(*w.map, w.land, LandStructureKind::HillTower, at, turn, 7u + uint32_t(turn));
            SCOPED_TRACE(testing::Message() << "tower at " << at.x << ", " << at.y << ", turn " << turn);
            ASSERT_EQ(site.lifts.size(), 1u);
            const LandLift& lift = site.lifts.front();
            EXPECT_GE(lift.travel, 1.9f);
            EXPECT_EQ(std::abs(lift.out.x) + std::abs(lift.out.y), 1);
            EXPECT_EQ(std::abs(lift.off.x) + std::abs(lift.off.y), 1);

            const auto solid = [&](const glm::vec3& p) {
                const glm::ivec3 v = glm::ivec3(glm::floor(p / vs)), c(v.x >> 5, v.y >> 5, v.z >> 5), c0 = c * kChunkSize, l = v - c0;
                auto chunk = std::make_unique<Chunk>();
                std::vector<float> ground(size_t(kChunkSize) * size_t(kChunkSize));
                std::memset(chunk->ids, 0, sizeof(chunk->ids));
                for (int z = 0; z < kChunkSize; ++z)
                    for (int x = 0; x < kChunkSize; ++x) {
                        const float h = LandHeight(*w.map, w.land, (float(c0.x + x) + 0.5f) * vs, (float(c0.z + z) + 0.5f) * vs) / vs;
                        ground[size_t(x + z * kChunkSize)] = h;
                        for (int y = 0; y < kChunkSize && float(c0.y + y) < h; ++y) chunk->ids[Chunk::VoxelIndex(x, y, z)] = w.land.materials.stone;
                    }
                StampFort(site.plan, w.land.materials, vs, c, ground.data(), *chunk);
                return chunk->Get(l.x, l.y, l.z) != 0;
            };
            const glm::vec3 middle = 0.5f * (lift.min + lift.max);
            const glm::vec3 half = 0.5f * (lift.max - lift.min);
            const glm::vec3 out(float(lift.out.x), 0.0f, float(lift.out.y)), off(float(lift.off.x), 0.0f, float(lift.off.y));
            const float edgeOut = std::abs(glm::dot(half, out)), edgeOff = std::abs(glm::dot(half, off));
            // The pad's way with a rider on it is free, from the bottom of the pad to a head over the floor.
            for (float y = lift.min.y + 0.5f * vs; y < lift.max.y + lift.travel + 1.9f; y += 0.25f)
                for (const glm::vec2 k : {glm::vec2(0.0f), glm::vec2(-0.9f, -0.9f), glm::vec2(0.9f, -0.9f), glm::vec2(-0.9f, 0.9f), glm::vec2(0.9f)})
                    EXPECT_FALSE(solid({middle.x + k.x * half.x, y, middle.z + k.y * half.z})) << "y " << y << " at " << k.x << ", " << k.y;
            // The landing at the bottom and the floor at the top end level with the pad, within a step from it.
            const glm::vec3 landing = middle + out * (edgeOut + 0.3f), floor = middle + off * (edgeOff + 0.4f);
            EXPECT_TRUE(solid({landing.x, lift.max.y - 0.5f * vs, landing.z}));
            for (float out1 = 0.3f; out1 < 1.5f; out1 += 0.125f)   // the way in, under the joist
                for (float y = lift.max.y + 0.5f * vs; y < lift.max.y + 1.9f; y += vs) {
                    const glm::vec3 p = middle + out * (edgeOut + out1);
                    EXPECT_FALSE(solid({p.x, y, p.z})) << out1 << " m before the pad, y " << y - lift.max.y;
                }
            EXPECT_FALSE(solid({landing.x, lift.max.y + 0.5f * vs, landing.z}));
            EXPECT_TRUE(solid({floor.x, lift.max.y + lift.travel - 0.5f * vs, floor.z}));
            EXPECT_FALSE(solid({floor.x, lift.max.y + lift.travel + 0.5f * vs, floor.z}));
        }
    }
}

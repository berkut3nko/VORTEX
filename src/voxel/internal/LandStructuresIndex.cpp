module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The wayside structures' names and colours, their hash, the index of their rows and the stamp (LandStructures.cpp
// plans them).

namespace vortex::voxel {

    using namespace landbuild;

    const char* LandStructureName(LandStructureKind kind) {
        switch (kind) {
        case LandStructureKind::Farmstead: return "farmstead";
        case LandStructureKind::BurnedRow: return "burned row";
        case LandStructureKind::TowerStump: return "tower stump";
        case LandStructureKind::ChimeTower: return "chime tower";
        case LandStructureKind::Waystone: return "waystone";
        case LandStructureKind::HillTower: return "hill tower";
        case LandStructureKind::WallRun: return "wall run";
        case LandStructureKind::Well: return "well";
        case LandStructureKind::RuinedHall: return "ruined hall";
        case LandStructureKind::WoodcutterCamp: return "woodcutter camp";
        case LandStructureKind::ShepherdHut: return "shepherd hut";
        case LandStructureKind::StoneRing: return "stone ring";
        case LandStructureKind::House: return "house";
        case LandStructureKind::Garden: return "garden";
        case LandStructureKind::Field: return "field";
        case LandStructureKind::Pen: return "pen";
        case LandStructureKind::Longhouse: return "longhouse";
        case LandStructureKind::Smithy: return "smithy";
        case LandStructureKind::Market: return "market";
        case LandStructureKind::VillageGate: return "village gate";
        case LandStructureKind::Barn: return "barn";
        case LandStructureKind::Chapel: return "chapel";
        case LandStructureKind::GoblinDungeon: return "goblin dungeon";
        case LandStructureKind::VillageWall: return "village wall";
        case LandStructureKind::SummitTower: return "summit tower";
        case LandStructureKind::TallyShrine: return "tally shrine";
        case LandStructureKind::Footpath: return "footpath";
        case LandStructureKind::SmugglersCamp: return "smugglers' camp";
        case LandStructureKind::FloodedCave: return "flooded cave";
        case LandStructureKind::RuinCellar: return "ruin cellar";
        case LandStructureKind::MineMaze: return "mine maze";
        }
        return "?";
    }

    const char* LandRoleName(LandRole role) {
        switch (role) {
        case LandRole::Waypost: return "waypost";
        case LandRole::Lookout: return "lookout";
        case LandRole::Farm: return "farm";
        case LandRole::Hamlet: return "hamlet";
        case LandRole::BurnedFarm: return "burned farm";
        case LandRole::Woodcutter: return "woodcutter";
        case LandRole::Shepherd: return "shepherd";
        case LandRole::OldSite: return "old site";
        case LandRole::Border: return "border";
        case LandRole::Village: return "village";
        case LandRole::Dungeon: return "dungeon";
        case LandRole::Summit: return "summit";
        case LandRole::Shrine: return "shrine";
        case LandRole::Smuggler: return "smuggler";
        }
        return "?";
    }

    std::array<uint8_t, 3> LandStructureColour(LandStructureKind kind) {
        switch (kind) {
        case LandStructureKind::Farmstead: return {200, 60, 40};
        case LandStructureKind::BurnedRow: return {240, 120, 40};
        case LandStructureKind::TowerStump: return {130, 130, 140};
        case LandStructureKind::ChimeTower: return {250, 250, 110};
        case LandStructureKind::Waystone: return {255, 255, 255};
        case LandStructureKind::HillTower: return {70, 70, 80};
        case LandStructureKind::WallRun: return {20, 20, 20};
        case LandStructureKind::Well: return {40, 120, 255};
        case LandStructureKind::RuinedHall: return {140, 30, 30};
        case LandStructureKind::WoodcutterCamp: return {20, 100, 20};
        case LandStructureKind::ShepherdHut: return {240, 200, 160};
        case LandStructureKind::StoneRing: return {170, 60, 220};
        case LandStructureKind::House: return {255, 150, 0};
        case LandStructureKind::Garden: return {120, 220, 60};
        case LandStructureKind::Field: return {230, 210, 90};
        case LandStructureKind::Pen: return {150, 100, 50};
        case LandStructureKind::Longhouse: return {255, 60, 160};
        case LandStructureKind::Smithy: return {60, 60, 200};
        case LandStructureKind::Market: return {255, 230, 0};
        case LandStructureKind::VillageGate: return {100, 60, 20};
        case LandStructureKind::Barn: return {170, 120, 60};
        case LandStructureKind::Chapel: return {220, 220, 255};
        case LandStructureKind::GoblinDungeon: return {60, 170, 40};
        case LandStructureKind::VillageWall: return {120, 110, 100};
        case LandStructureKind::SummitTower: return {255, 40, 255};
        case LandStructureKind::TallyShrine: return {0, 230, 230};
        case LandStructureKind::Footpath: return {200, 180, 150};
        case LandStructureKind::SmugglersCamp: return {190, 20, 60};
        case LandStructureKind::FloodedCave: return {30, 110, 190};
        case LandStructureKind::RuinCellar: return {0, 140, 160};
        case LandStructureKind::MineMaze: return {110, 90, 200};
        }
        return {255, 0, 255};
    }

    LandStructureGroup LandStructureGroupOf(LandStructureKind kind) {
        if (kind == LandStructureKind::GoblinDungeon || kind == LandStructureKind::FloodedCave ||
            kind == LandStructureKind::MineMaze) return LandStructureGroup::Dungeon;
        if (kind == LandStructureKind::SummitTower) return LandStructureGroup::Landmark;
        if (kind == LandStructureKind::TallyShrine || kind == LandStructureKind::Footpath || kind == LandStructureKind::RuinCellar) return LandStructureGroup::Puzzle;
        if (kind == LandStructureKind::VillageWall) return LandStructureGroup::Village;
        return kind >= LandStructureKind::Longhouse && kind <= LandStructureKind::VillageGate ? LandStructureGroup::Village : LandStructureGroup::Wayside;
    }

    uint64_t LandStructuresHash(const LandStructures& structures) {
        HashStream hs(0x77617973ull ^ structures.sites.size());
        for (const LandStructureSite& s : structures.sites) {
            hs.Put(uint64_t(s.kind) | uint64_t(uint32_t(s.turn)) << 8);
            for (const float f : {s.at.x, s.at.y, s.ground, s.radius}) hs.PutFloat(f);
            hs.Put(FortPlanHash(s.plan));
        }
        if (!structures.smugglers.Empty()) hs.Put(SmugglerRouteHash(structures.smugglers));
        return hs.Value();
    }

    void LandStructuresIn(const LandStructures& structures, int x0, int z0, int x1, int z1, std::vector<uint32_t>& out) {
        out.clear();
        if (structures.index.empty()) return;
        const int b = structures.bucket;
        const auto cellOf = [b](int v) { return math::FloorDiv(v, b); };
        const int cx0 = std::max(cellOf(x0) - structures.cellMin.x, 0), cx1 = std::min(cellOf(x1 - 1) - structures.cellMin.x, structures.cells.x - 1);
        const int cz0 = std::max(cellOf(z0) - structures.cellMin.y, 0), cz1 = std::min(cellOf(z1 - 1) - structures.cellMin.y, structures.cells.y - 1);
        for (int cz = cz0; cz <= cz1; ++cz)
            for (int cx = cx0; cx <= cx1; ++cx)
                for (const uint32_t n : structures.index[size_t(cx) + size_t(cz) * size_t(structures.cells.x)]) {
                    const LandStructureSite& s = structures.sites[n];
                    if (s.max.x <= x0 || s.min.x >= x1 || s.max.z <= z0 || s.min.z >= z1) continue;
                    out.push_back(n);
                }
        std::sort(out.begin(), out.end());
        out.erase(std::unique(out.begin(), out.end()), out.end());
    }

    bool LandStructureRows(const LandStructures& structures, int x0, int z0, int x1, int z1, int& lo, int& hi) {
        std::vector<uint32_t> near;
        LandStructuresIn(structures, x0, z0, x1, z1, near);
        bool any = false;
        for (const uint32_t n : near) {
            int a = 0, b = 0;
            if (!FortRows(structures.sites[n].plan, x0, z0, x1, z1, a, b)) continue;
            lo = any ? std::min(lo, a) : a;
            hi = any ? std::max(hi, b) : b;
            any = true;
        }
        return any;
    }

    bool NearLandStructure(const LandStructures& structures, float voxelSize, float x, float z, float margin) {
        if (structures.index.empty()) return false;
        const int vx0 = int(std::floor((x - margin) / voxelSize)), vx1 = int(std::floor((x + margin) / voxelSize)) + 1;
        const int vz0 = int(std::floor((z - margin) / voxelSize)), vz1 = int(std::floor((z + margin) / voxelSize)) + 1;
        std::vector<uint32_t> near;
        LandStructuresIn(structures, vx0, vz0, vx1, vz1, near);
        return std::any_of(near.begin(), near.end(), [&](uint32_t n) { return structures.sites[n].kind != LandStructureKind::FloodedCave; });
    }

    void IndexLandStructures(LandStructures& out, float vs) {
        out.bucket = std::max(1, int(std::floor(32.0f / vs)));
        out.cellMin = glm::ivec2(0);
        out.cells = glm::ivec2(0);
        out.index.clear();
        if (out.sites.empty()) return;
        glm::ivec2 lo(INT32_MAX), hi(INT32_MIN);
        const auto cellOf = [&](int v) { return math::FloorDiv(v, out.bucket); };
        for (const LandStructureSite& s : out.sites) {
            lo = glm::min(lo, glm::ivec2(cellOf(s.min.x), cellOf(s.min.z)));
            hi = glm::max(hi, glm::ivec2(cellOf(s.max.x - 1), cellOf(s.max.z - 1)));
        }
        out.cellMin = lo;
        out.cells = hi - lo + 1;
        out.index.resize(size_t(out.cells.x) * size_t(out.cells.y));
        for (uint32_t n = 0; n < out.sites.size(); ++n) {
            const LandStructureSite& s = out.sites[n];
            for (int cz = cellOf(s.min.z); cz <= cellOf(s.max.z - 1); ++cz)
                for (int cx = cellOf(s.min.x); cx <= cellOf(s.max.x - 1); ++cx)
                    out.index[size_t(cx - lo.x) + size_t(cz - lo.y) * size_t(out.cells.x)].push_back(n);
        }
    }

    const LandStructureSite* FindLandStructure(const LandStructures& structures, LandStructureKind kind) {
        for (const LandStructureSite& s : structures.sites)
            if (s.kind == kind) return &s;
        return nullptr;
    }

    void StampLandStructures(const LandStructures& structures, const WorldMaterials& materials, float voxelSize, const glm::ivec3& coord,
                             const float* ground, Chunk& chunk) {
        std::vector<uint32_t> near;
        const glm::ivec3 c0 = coord * kChunkSize;
        LandStructuresIn(structures, c0.x, c0.z, c0.x + kChunkSize, c0.z + kChunkSize, near);
        for (const uint32_t n : near) {
            const LandStructureSite& s = structures.sites[n];
            if (s.max.y <= c0.y || s.min.y >= c0.y + kChunkSize) continue;
            StampFort(s.plan, materials, voxelSize, coord, ground, chunk);
        }
    }
}

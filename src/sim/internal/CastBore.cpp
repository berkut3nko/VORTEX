module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <set>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.math;
import vortex.voxel;
import :cellset;
import :castplan;

// The Pierce family (magic.md "Pierce (Solid): a bore that pays for every voxel it adds"): Rebar Lance, Shatter Spike, Meltdown Beam (the Fireball under a full charge: a Pierce that acts at a point) and the Dash (cleanup.md R5).

namespace vortex::sim::castplan {

    SpellRefusal CastPlanner::PlanRebarLance() {
        // Two level bores 1 m apart up the face; knit fills both sockets and two pegs that stand out of it.
        const glm::dvec3 d = glm::normalize(glm::dvec3(cast.dir));
        glm::dvec3 level(d.x, 0.0, d.z);
        if (glm::length(level) < 1.0e-3) return SpellRefusal::Missed;
        level = glm::normalize(level);
        voxel::WorldRayHit terrain;
        if (const SpellRefusal refusal = PierceAt(d, terrain); refusal != SpellRefusal::None) return refusal;
        if (terrain.hit) {
            out.face = FaceOf(AxisNormal(terrain.normal));
            PierceParams pp = BoreParams(out.hitQ, AimOf(glm::vec3(level)));
            const std::array<bool, 256> carvable = voxel::CarvableIdsFor(&materials, def.piercePower);
            // The upper socket only where the voxel a spacing above the hit is solid and within the power.
            std::vector<glm::ivec3> sockets = {out.hitQ};
            if (const uint8_t above = world.GetVoxel(terrain.voxel + glm::ivec3(0, def.socketSpacing, 0)); carvable[above] && IsCollider(materials, above))
                sockets.push_back(out.hitQ + glm::ivec3(0, 16 * def.socketSpacing, 0));
            std::vector<glm::ivec3> pegs;
            std::set<std::tuple<int32_t, int32_t, int32_t>> taken;
            double lanceReach = 0.0;
            for (const glm::ivec3& at : sockets) {
                pp.hitQ = at;
                const PierceResult bored = Pierce(world, ctx.walls, pp);
                out.stats.visits += bored.visits;
                out.stats.chunksRead += bored.chunksRead;
                out.stats.path += bored.paidVoxels;
                out.stats.front += bored.frontVoxels;
                out.stats.boreSlices += bored.slices;
                boreSliceWork += uint64_t{bored.scanned} * kPierceSliceWork;
                if (!bored.bored) continue;
                lanceReach = std::max(lanceReach, BoreReach(bored.capsule, at));
                bores.push_back(CapsuleSite(world, bored.capsule, def.piercePower, at));
                ++out.stats.sockets;
                // The peg: the socket's capsule drawn out of the face to pegLengthQ; it takes the air and what the bore
                // carves.
                voxel::ShapeQ peg = bored.capsule;
                const glm::i64vec3 stepQ(bored.step);
                const int64_t stepLen = std::max<int64_t>(Length(stepQ), 1);
                peg.a = glm::ivec3(glm::i64vec3(at) - stepQ * int64_t{def.pegLengthQ} / stepLen);
                glm::ivec3 lo, hi;
                voxel::ShapeVoxelBounds(peg, lo, hi);
                for (int z = lo.z; z < hi.z; ++z)
                    for (int y = lo.y; y < hi.y; ++y)
                        for (int x = lo.x; x < hi.x; ++x) {
                            const glm::ivec3 v(x, y, z);
                            if (!voxel::InShapeQ(peg, v)) continue;
                            const uint8_t id = world.GetVoxel(v);
                            const bool socket = voxel::InShapeQ(bored.capsule, v) && carvable[id];
                            if ((id == 0 || socket) && taken.emplace(x, y, z).second) pegs.push_back(v);
                        }
            }
            PierceThrough(d, static_cast<double>(terrain.distance) + lanceReach);
            if (bores.empty()) return SpellRefusal::Missed;
            std::vector<glm::ivec3> kept;
            if (!GuardCells(pegs, kept)) return SpellRefusal::NearSpawn;
            if (!kept.empty()) {
                out.stats.planned += static_cast<uint32_t>(kept.size());
                // A band on the arrival: after the bores (scheduled first, so they run first on that tick).
                bands.push_back({MapCellsOp(def.fillMap, kept), 0, 0, 0, NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr)});
            }
        }
        const voxel::ShapeQ shape = CylinderShape(out.hitQ, def.zone.radiusQ, def.zone.halfHeightQ);
        zones.push_back({ZoneFrom(def.zone, shape), false, 0});
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanShatterSpike() {
        const glm::dvec3 d = glm::normalize(glm::dvec3(cast.dir));
        voxel::WorldRayHit terrain;
        if (const SpellRefusal refusal = PierceAt(d, terrain); refusal != SpellRefusal::None) return refusal;
        if (terrain.hit) {
            out.face = FaceOf(AxisNormal(terrain.normal));
            PierceParams pp = BoreParams(out.hitQ, AimOf(cast.dir));
            const PierceResult bored = Pierce(world, ctx.walls, pp);
            out.stats.visits += bored.visits;
            out.stats.chunksRead += bored.chunksRead;
            out.stats.path = bored.paidVoxels;
            out.stats.front = bored.frontVoxels;
            out.stats.boreSlices = bored.slices;
            boreSliceWork = uint64_t{bored.scanned} * kPierceSliceWork;
            PierceThrough(d, static_cast<double>(terrain.distance) + (bored.bored ? BoreReach(bored.capsule, out.hitQ) : 0.0));
            if (bored.bored) {
                bores.push_back(CapsuleSite(world, bored.capsule, def.piercePower, out.hitQ));
                // The Rime capsule from the hit to the bore's end: the bore's rim and the matter past its end.
                voxel::ShapeQ rime = bored.capsule;
                rime.a = out.hitQ;
                rime.radiusQ = def.rimeRadiusQ;
                nowOps.push_back({WorldOp::Map(voxel::Map_Rime, rime), NewOwner(1, voxel::Map_Thaw, def.rimeLifetimeTicks, &rime)});
                turns = true;
            }
        }
        const voxel::ShapeQ shape = CylinderShape(out.hitQ, def.zone.radiusQ, def.zone.halfHeightQ);
        zones.push_back({ZoneFrom(def.zone, shape), DispelKinds(def.zone.kind) != 0, 0});
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanMeltdownBeam() {
        const glm::dvec3 d = glm::normalize(glm::dvec3(cast.dir));
        voxel::WorldRayHit terrain;
        if (const SpellRefusal refusal = PierceAt(d, terrain); refusal != SpellRefusal::None) return refusal;
        if (terrain.hit) {
            out.face = FaceOf(AxisNormal(terrain.normal));
            // The bore reads metal through Heat: its own Heat capsule lands first and softens it.
            static const voxel::TurningMap metalHeat = [] {
                voxel::MaterialLibrary scratch;
                voxel::RegisterDefaultWorldMaterials(scratch);
                const voxel::TurningMap& heat = voxel::WorldTurningTable().maps[voxel::Map_Heat];
                voxel::TurningMap m{};
                for (uint32_t id = 0; id < 256; ++id) {
                    const uint8_t to = heat[id];
                    const bool hot = to != id && (scratch.Get(voxel::kWorldPalette, to).flags & voxel::MaterialFlag_Hot) != 0;
                    m[id] = hot ? to : static_cast<uint8_t>(id);
                }
                return m;
            }();
            PierceParams pp = BoreParams(out.hitQ, AimOf(cast.dir));
            pp.preMap = &metalHeat;
            const PierceResult bored = Pierce(world, ctx.walls, pp);
            out.stats.visits += bored.visits;
            out.stats.chunksRead += bored.chunksRead;
            out.stats.path = bored.paidVoxels;
            out.stats.front = bored.frontVoxels;
            out.stats.boreSlices = bored.slices;
            boreSliceWork = uint64_t{bored.scanned} * kPierceSliceWork;
            PierceThrough(d, static_cast<double>(terrain.distance) + (bored.bored ? BoreReach(bored.capsule, out.hitQ) : 0.0));
            if (bored.bored) {
                bores.push_back(CapsuleSite(world, bored.capsule, def.piercePower, out.hitQ));
                voxel::ShapeQ heat = bored.capsule;
                heat.radiusQ = def.heatRadiusQ;
                glm::ivec3 lo, hi;
                voxel::ShapeVoxelBounds(heat, lo, hi);
                VoxelCache cache(world, ctx.walls);
                for (int z = lo.z; z < hi.z; ++z)
                    for (int y = lo.y; y < hi.y; ++y)
                        for (int x = lo.x; x < hi.x; ++x) {
                            const glm::ivec3 v(x, y, z);
                            const uint8_t id = cache.Get(v);
                            if (id != VoxelCache::kWallId && heatMap[id] != id && voxel::InShapeQ(heat, v)) ++out.stats.heated;
                        }
                out.stats.chunksRead += cache.ChunksRead();
                preOps.push_back({WorldOp::Map(voxel::Map_Heat, heat), NewOwner(1, voxel::Map_Cool, def.heatLifetimeTicks, &heat)});
                hotFor = std::max<uint32_t>(hotFor, def.heatLifetimeTicks);
                turns = true;
            }
        }
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanFireball() {
        // The basic spell (magic.md "The Fireball"; spell 9 under a full charge): a ball of fire to the first face, body or enemy on the aim. On arrival
        // its Heat sphere lands first (hot metal softens, timber catches where the fire rule runs), then a small blast at
        // the point that carves what the Heat softened, then the splash: damage and Burning to the enemies round it.
        FaceHit hit;
        if (const SpellRefusal refusal = AimFace(hit, false); refusal != SpellRefusal::None) return refusal;
        const voxel::ShapeQ heat = CapsuleShape(out.hitQ, out.hitQ, def.heatRadiusQ);
        glm::ivec3 lo, hi;
        voxel::ShapeVoxelBounds(heat, lo, hi);
        VoxelCache cache(world, ctx.walls);
        for (int z = lo.z; z < hi.z; ++z)
            for (int y = lo.y; y < hi.y; ++y)
                for (int x = lo.x; x < hi.x; ++x) {
                    const glm::ivec3 v(x, y, z);
                    const uint8_t id = cache.Get(v);
                    if (id != VoxelCache::kWallId && heatMap[id] != id && voxel::InShapeQ(heat, v)) ++out.stats.heated;
                }
        out.stats.chunksRead += cache.ChunksRead();
        if (out.stats.heated > 0) {
            preOps.push_back({WorldOp::Map(voxel::Map_Heat, heat), NewOwner(1, voxel::Map_Cool, def.heatLifetimeTicks, &heat)});
            hotFor = std::max<uint32_t>(hotFor, def.heatLifetimeTicks);
            turns = true;
        }
        const glm::ivec3 struck = hit.seed - hit.normal;
        blowHasVoxel = world.GetVoxel(struck) != 0;
        blowVoxel = struck;
        blow = true;
        blowOnArrival = true;
        blowOp = WorldOp::Carve(voxel::SphereQ{out.hitQ, def.blowRadiusQ}, def.blowPower);
        // Goblins round the point take every spell's goblin damage from the caller (GoblinSpell / OfflineSpell).
        splash = def.splashDamage > 0;
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanDash() {
        PlayerState probe;
        if (!StartDash(probe, cast.dir)) return SpellRefusal::Missed;
        if (cast.casterState != nullptr && IsHeld(*cast.casterState)) return SpellRefusal::Rooted;
        dashDir = glm::normalize(glm::dvec2(probe.dashDir[0], probe.dashDir[1]));
        const glm::dvec3 feet = cast.eye - eyeToFeet;
        if (!InsideWalls(ctx.walls, ToQ(feet, q) >> 4)) return SpellRefusal::Outside;
        const double stepM = def.dashStepQ / 16.0 * vs;
        const uint32_t maxSteps = def.dashStepQ > 0 ? def.dashRangeQ / def.dashStepQ : 0u;
        uint32_t chunksRead = 0;
        const uint32_t kept = TraceDash(world, ctx.walls, materials, ctx.tuning, feet, dashDir, stepM, maxSteps, out.stats.visits, chunksRead);
        out.stats.chunksRead += chunksRead;
        out.stats.dashSteps = kept;
        out.stats.path = kept;
        const glm::dvec3 end = feet + glm::dvec3(dashDir.x, 0.0, dashDir.y) * (stepM * kept);
        out.hitQ = ToQ(end, q);
        const voxel::ShapeQ shape = CapsuleShape(ToQ(feet, q), out.hitQ, def.zone.radiusQ);
        zones.push_back({ZoneOf(ZoneKind::Impulse, shape), false});
        return SpellRefusal::None;
    }
}

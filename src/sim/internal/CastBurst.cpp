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

// The Burst family (magic.md "Burst (Torrent): a sweep in the hit face's plane"): Barricade Wave's strip, Punch, Flash Freeze and Firestorm Sweep (cleanup.md R5).

namespace vortex::sim::castplan {

    SpellRefusal CastPlanner::PlanBarricadeWave() {
        FaceHit hit;
        if (const SpellRefusal r = AimFace(hit, false); r != SpellRefusal::None) return r;
        BurstParams p;
        p.seed = hit.seed;
        p.axes = FaceAxesOf(hit.normal);
        p.aim = AimOf(cast.dir);
        p.halfWidth = def.burstHalfWidth;
        p.halfThickness = def.burstHalfThickness;
        p.stepMax = def.stepMax;
        p.pops = def.burstPops;
        p.visitCap = def.burstVisitCap;
        p.plane = def.burstPlane;
        p.normalMin = def.burstNormalMin;
        p.normalMax = def.burstNormalMax;
        const BurstResult strip = BurstStrip(world, ctx.walls, p);
        out.stats.visits += strip.visits;
        out.stats.chunksRead += strip.chunksRead;
        out.stats.front = static_cast<uint32_t>(strip.cells.size());
        const FillBands fill = BarricadeFill(world, ctx.walls, strip, p.axes, def.rimHeight, def.bandCount, def.burstHalfWidth);
        if (fill.cells == 0) return SpellRefusal::None;
        glm::ivec3 lo(std::numeric_limits<int32_t>::max()), hi(std::numeric_limits<int32_t>::min());
        for (const auto& band : fill.bands)
            for (const glm::ivec3& c : band) {
                lo = glm::min(lo, c);
                hi = glm::max(hi, c);
            }
        const FillGuard guard(simulation, ctx.tuning, targets, lo, hi);
        int bandOwner = -1;
        for (size_t b = 0; b < fill.bands.size(); ++b) {
            std::vector<glm::ivec3> kept;
            for (const glm::ivec3& c : fill.bands[b]) {
                // A fill cell in an enemy spawn refuses the cast; one in the own spawn is left out.
                const SpawnCell spawn = SpawnCellOf(ctx.spawns, cast.team, c);
                if (spawn == SpawnCell::Enemy) return SpellRefusal::NearSpawn;
                if (spawn == SpawnCell::Free && !guard.Takes(c)) kept.push_back(c);
            }
            if (kept.empty()) continue;
            out.stats.planned += static_cast<uint32_t>(kept.size());
            if (bandOwner < 0) bandOwner = NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr);
            bands.push_back({MapCellsOp(def.fillMap, kept), 0, def.bandFirstTick, static_cast<uint32_t>(b) * def.bandSpacingTicks, bandOwner});
        }
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanPunch() {
        const glm::dvec3 d = glm::normalize(glm::dvec3(cast.dir));
        const double reach = def.fistRangeQ / 16.0 * vs;
        const voxel::WorldRayHit terrain = SpellRaycast(world, materials, cast.eye, cast.dir, static_cast<float>(reach));
        double nearest = terrain.hit ? static_cast<double>(terrain.distance) : reach;
        bool atPlayer = false;
        for (const SpellTarget& t : targets) {
            if (!Hostile(cast, t)) continue;   // a friend never stops the fist (fight.md "Open-world PvP")
            const double hitT = RayCapsule(cast.eye, d, glm::dvec3(t.feet), ctx.tuning.radius, ctx.tuning.height, nearest);
            if (hitT >= 0.0 && hitT < nearest) {
                nearest = hitT;
                atPlayer = true;
            }
        }
        // A fist in the air lands at most dispelRadius out (2.5 m), so the dispel still reaches the zones at the caster's
        // feet; a wall or an enemy is met up to the full reach (4 m).
        if (!terrain.hit && !atPlayer) nearest = std::min(nearest, def.dispelRadiusQ / 16.0 * vs);
        const glm::dvec3 fist = terrain.hit && !atPlayer ? terrain.position : cast.eye + d * nearest;
        if (terrain.hit && !atPlayer) {
            blowHasVoxel = true;
            blowVoxel = terrain.voxel;
            out.face = FaceOf(AxisNormal(terrain.normal));
        }
        out.hitQ = ToQ(fist, q);
        if (!InsideWalls(ctx.walls, out.hitQ >> 4)) return SpellRefusal::Outside;
        blow = true;
        blowOp = WorldOp::Carve(voxel::SphereQ{out.hitQ, def.blowRadiusQ}, def.blowPower);
        voxel::ShapeQ shape;
        shape.kind = voxel::kShapeCapsule;
        // A Line points the shove along its last segment.
        glm::dvec3 shove = d;
        if (line) {
            const glm::dvec3 last = glm::dvec3(glm::ivec3(gesture.pointsQ.back()) - gesture.pointsQ[gesture.pointsQ.size() - 2]);
            if (glm::length(last) > 0.0) shove = glm::normalize(last);
        }
        shape.a = ToQ(cast.eye + shove * (def.zone.nearQ / 16.0 * vs) - eyeToFeet, q);
        shape.b = ToQ(cast.eye + shove * (def.zone.farQ / 16.0 * vs) - eyeToFeet, q);
        shape.radiusQ = def.zone.radiusQ;
        zones.push_back({ZoneOf(ZoneKind::Shove, shape), false, def.zoneDamage});
        if (def.release.kind == ZoneKind::Release) zones.push_back({ZoneFrom(def.release, shape), false, 0});
        if (def.shatterRadiusQ > 0) {
            shatter = true;
            shatterSphere = voxel::SphereQ{out.hitQ, def.shatterRadiusQ};
        }
        // The dispel: enemy zones that last, live at T_z, centred near the fist.
        const int64_t reachQ = def.dispelRadiusQ;
        for (const Zone& z : simulation.Zones().All()) {
            const auto owner = ctx.zoneOwners.find(z.zoneId);
            if (owner == ctx.zoneOwners.end() || !owner->second.dispellable) continue;
            // A friend's zone stays: its team's, or under open-world PvP (both of no team) only the caster's own.
            const bool open = cast.pvp && cast.team == kNoTeam && owner->second.casterTeam == kNoTeam;
            if (open ? owner->second.caster == cast.player : owner->second.casterTeam == cast.team) continue;
            if (z.startTick > tZ || z.EndTick() <= tZ) continue;
            if (ZoneCentreDistanceSq(z, glm::i64vec3(out.hitQ)) > reachQ * reachQ) continue;
            cancels.emplace_back(z.zoneId, tZ);
        }
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanFlashFreeze() {
        FaceHit hit;
        if (const SpellRefusal r = AimFace(hit, false); r != SpellRefusal::None) return r;
        const uint8_t water = simulation.WorldMaterialIds().water;
        const glm::ivec3 hitVoxel = hit.seed - hit.normal;
        if (world.GetVoxel(hitVoxel) == water) {
            // The floe slab: the surface's water voxel and the one under it, over the cylinder.
            const voxel::ShapeQ slab = CylinderShape(glm::ivec3(16 * hitVoxel.x + 8, 16 * hitVoxel.y, 16 * hitVoxel.z + 8), def.floeRadiusQ, 8);
            nowOps.push_back({WorldOp::Map(voxel::Map_FreezeWater, slab), NewOwner(0, voxel::Map_Unknit, def.floeLifetimeTicks, &slab)});
        }
        BurstParams p;
        p.seed = hit.seed;
        p.axes = FaceAxesOf(hit.normal);
        p.aim = AimOf(cast.dir);
        p.stepMax = def.stepMax;
        p.pops = def.burstPops;
        p.visitCap = def.burstVisitCap;
        p.plane = def.burstPlane;
        p.normalMin = def.burstNormalMin;
        p.normalMax = def.burstNormalMax;
        p.discRadius = def.burstDiscRadius;
        const BurstResult disc = BurstStrip(world, ctx.walls, p);
        out.stats.visits += disc.visits;
        out.stats.chunksRead += disc.chunksRead;
        std::vector<glm::ivec3> film;
        for (size_t i = 0; i < disc.cells.size(); ++i) {
            if (disc.front[i] != 0) {
                ++out.stats.front;
                continue;
            }
            ++out.stats.path;
            // Over water the floe is the bridge: the film covers dry ground only.
            if (world.GetVoxel(disc.cells[i] - p.axes.n) != water) film.push_back(disc.cells[i]);
        }
        std::vector<glm::ivec3> kept;
        if (!GuardCells(film, kept)) return SpellRefusal::NearSpawn;
        if (!kept.empty()) {
            out.stats.planned += static_cast<uint32_t>(kept.size());
            nowOps.push_back({MapCellsOp(def.fillMap, kept), NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr)});
        }
        const voxel::ShapeQ shape = CylinderShape(16 * hit.seed + glm::ivec3(8), def.zone.radiusQ, def.zone.halfHeightQ);
        zones.push_back({ZoneFrom(def.zone, shape), DispelKinds(def.zone.kind) != 0, def.zoneDamage});
        if (def.zone2.kind != ZoneKind::None) zones.push_back({ZoneFrom(def.zone2, shape), DispelKinds(def.zone2.kind) != 0, 0});
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanFirestormSweep() {
        // The front's path (magic.md spell 8): sweepStartQ in front of the feet along the aim's horizontal direction for
        // drawMaxQ, or a Line's polyline cut to [drawMinQ, drawMaxQ]. No projectile: the front is what flies.
        std::vector<glm::ivec3> path;
        uint32_t lengthQ = 0;
        if (sweepLine) {
            path = ClampPolyline(gesture.pointsQ, def.drawMinQ, def.drawMaxQ, lengthQ);
        } else {
            const glm::ivec3 aim = AimOf(cast.dir);
            const glm::i64vec3 h(aim.x, 0, aim.z);
            const int64_t hl = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(h.x * h.x + h.z * h.z)));
            // An aim within about 4 degrees of the vertical has no direction to sweep in.
            if (hl < 1024) return SpellRefusal::Missed;
            const glm::ivec3 start = ToQ(cast.eye - eyeToFeet, q) + glm::ivec3(h * int64_t{def.sweepStartQ} / hl);
            path = {start, start + glm::ivec3(h * int64_t{def.drawMaxQ} / hl)};
            lengthQ = static_cast<uint32_t>(SegmentQ(path[0], path[1]));
        }
        if (path.size() < 2 || lengthQ == 0) return SpellRefusal::Missed;
        if (!InsideWalls(ctx.walls, path.front() >> 4)) return SpellRefusal::Outside;
        out.hitQ = path.front();
        out.face = 2;
        out.drawnPointsQ = path;
        out.stats.drawnLengthQ = lengthQ;
        std::vector<int64_t> cum(1, 0);
        for (size_t i = 0; i + 1 < path.size(); ++i) cum.push_back(cum.back() + SegmentQ(path[i], path[i + 1]));
        const int64_t length = cum.back();
        const int64_t step = std::max<int64_t>(def.sweepStepQ, 1);
        const int64_t steps = (length + step - 1) / step;   // the front stands at positions 0 .. steps
        const int64_t hw = def.drawHalfWidthQ;
        const int32_t metreVoxels = std::max<int32_t>(1, table.metreQ / 16);
        const auto stepTick = [&](int64_t distQ) {
            return tRun + table.zoneLeadTicks + TravelTicks(table, static_cast<uint64_t>(distQ), def.sweepSpeedMs);
        };
        const int64_t radiusQ = std::llround(static_cast<double>(ctx.tuning.radius) * q);
        VoxelCache cache(world, ctx.walls);
        CellSet taken = ColumnSet(path, static_cast<int32_t>(hw / 16) + 2);
        std::vector<int32_t> groundRow;   // by step: the first open row over the centre column's ground
        int32_t row = (path.front() >> 4).y;
        for (int64_t s = 0; s <= steps; ++s) {
            const int64_t d = std::min(s * step, length);
            size_t segment = 0;
            const glm::ivec3 centre = PathPoint(path, cum, d, segment);
            glm::ivec3 g;
            if (GroundUnder(cache, glm::ivec3(centre.x >> 4, row, centre.z >> 4), metreVoxels, 2 * metreVoxels, g)) row = g.y + 1;
            groundRow.push_back(row);
            const uint32_t tick = stepTick(d);
            // The band the front crossed since the last step: the open cell over the ground of each column, once.
            if (s > 0) {
                std::vector<glm::ivec3> cells;
                const int64_t from = std::min((s - 1) * step, length);
                for (int64_t along = from; along < d || (along == d && s == steps); along += 8) {
                    size_t seg = 0;
                    const glm::ivec3 p = PathPoint(path, cum, along, seg);
                    const glm::i64vec3 perp(-(int64_t{path[seg + 1].z} - path[seg].z), 0, int64_t{path[seg + 1].x} - path[seg].x);
                    const int64_t perpLen = std::max<int64_t>(cum[seg + 1] - cum[seg], 1);
                    for (int64_t o = -hw + 8; o <= hw - 8; o += 16) {
                        const glm::ivec3 v = (p + glm::ivec3(perp * o / perpLen)) >> 4;
                        if (!taken.Insert(glm::ivec3(v.x, 0, v.z))) continue;
                        ++out.stats.visits;
                        glm::ivec3 ground;
                        if (!GroundUnder(cache, glm::ivec3(v.x, row, v.z), metreVoxels, 2 * metreVoxels, ground)) continue;
                        const glm::ivec3 cell = ground + glm::ivec3(0, 1, 0);
                        if (IsOpenId(cache.Get(cell))) cells.push_back(cell);
                    }
                }
                std::vector<glm::ivec3> kept;
                // Guarded again on its tick only: who stands in the way now may have left by then.
                if (!GuardCells(cells, kept, false)) return SpellRefusal::NearSpawn;
                if (!kept.empty()) {
                    out.stats.planned += static_cast<uint32_t>(kept.size());
                    const int owner = NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr, tick - tRun);
                    bands.push_back({MapCellsOp(def.fillMap, kept), tick - tRun, 0, 0, owner});
                    hotFor = std::max<uint32_t>(hotFor, tick - tRun + pitchLife);
                }
                const std::vector<glm::ivec3> contact = ContactChangedBy(cache, cells, heatMap);
                if (!contact.empty()) {
                    const int owner = NewOwner(1, voxel::Map_Cool, def.heatLifetimeTicks, nullptr, tick - tRun);
                    timedOps.push_back({PlannedOp{MapCellsOp(voxel::Map_Heat, contact), owner}, tick});
                    out.stats.heated += static_cast<uint32_t>(contact.size());
                    hotFor = std::max<uint32_t>(hotFor, tick - tRun + def.heatLifetimeTicks);
                    turns = true;
                }
            }
            // The hit test: half a step each side of the front, grown by the capsule's radius along and across.
            size_t sa = 0, sb = 0;
            glm::ivec3 a = PathPoint(path, cum, std::max<int64_t>(d - step / 2, 0), sa);
            glm::ivec3 b = PathPoint(path, cum, std::min<int64_t>(d + step / 2, length), sb);
            const glm::i64vec3 u(int64_t{b.x} - a.x, 0, int64_t{b.z} - a.z);
            const int64_t ul = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(u.x * u.x + u.z * u.z)));
            if (ul > 0) {
                a -= glm::ivec3(u * radiusQ / ul);
                b += glm::ivec3(u * radiusQ / ul);
            }
            a.y = b.y = row * 16;
            voxel::ShapeQ slab;
            slab.kind = voxel::kShapeCapsule;
            slab.a = a;
            slab.b = b;
            slab.radiusQ = static_cast<uint16_t>(hw + radiusQ);
            slab.halfHeightQ = static_cast<uint16_t>(16 * def.drawHeight);
            sweepSteps.push_back({slab, tick});
        }
        out.stats.front = static_cast<uint32_t>(sweepSteps.size());
        out.stats.path = out.stats.planned;
        out.stats.chunksRead += cache.ChunksRead();
        // The shove: one capsule per half of the path, as the front reaches the half's middle (never before the lead).
        for (int64_t k = 0; k < 2; ++k) {
            const int64_t from = length * k / 2, to = length * (k + 1) / 2;
            size_t seg = 0;
            voxel::ShapeQ shape;
            shape.kind = voxel::kShapeCapsule;
            shape.a = PathPoint(path, cum, from, seg);
            shape.b = PathPoint(path, cum, to, seg);
            shape.a.y = 16 * groundRow[static_cast<size_t>(std::min<int64_t>((from + step / 2) / step, steps))];
            shape.b.y = 16 * groundRow[static_cast<size_t>(std::min<int64_t>((to + step / 2) / step, steps))];
            shape.radiusQ = def.zone.radiusQ;
            zones.push_back({ZoneOf(ZoneKind::Shove, shape), false, 0});
            zoneExtras.resize(zones.size());
            zoneExtras.back().minStart = stepTick((from + to) / 2) - tRun;
        }
        return SpellRefusal::None;
    }
}

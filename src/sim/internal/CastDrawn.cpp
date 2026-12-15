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

// The drawn shapes (magic.md "Casting: mana, gestures and projectiles"): a Line's shape along its polyline (Barricade Wave, Flash Freeze) and Rising Spire's stairs or bridge from a Rise (cleanup.md R5).

namespace vortex::sim::castplan {

    SpellRefusal CastPlanner::PlanDrawn() {
        // A shape drawn along the polyline, on the ground under it; segment s lands segmentDelay[s] after the flight.
        out.hitQ = drawnLine.front();
        out.face = 2;
        VoxelCache cache(world, ctx.walls);
        const int32_t metreVoxels = std::max<int32_t>(1, table.metreQ / 16);
        const std::vector<DrawnColumn> columns = DrawnColumns(cache, drawnLine, def.drawHalfWidthQ, metreVoxels, 2 * metreVoxels, out.stats.visits);
        out.stats.front = static_cast<uint32_t>(columns.size());
        const size_t segments = drawnLine.size() - 1;
        std::vector<std::vector<glm::ivec3>> fill(segments), floe(segments);
        const uint8_t water = simulation.WorldMaterialIds().water;
        // A cell once: hung columns at nearby heights overlap. A ground column's cells never repeat, so a stroke with no
        // hung column keeps no set; one with them keeps an ordered set (no bit box for every cast).
        const bool anyHung = std::any_of(columns.begin(), columns.end(), [](const DrawnColumn& c) { return c.hung; });
        CellSet once(glm::ivec3(0), glm::ivec3(0));
        const auto add = [&once, anyHung](std::vector<glm::ivec3>& cells, const glm::ivec3& cell) {
            if (!anyHung || once.Insert(cell)) cells.push_back(cell);
        };
        for (const DrawnColumn& c : columns) {
            if (cast.spell == kBarricadeWave && c.hung) {
                // No ground under the line: the wall hangs from it, its top on the line's voxel.
                for (int32_t j = 0; j < def.drawHeight; ++j) {
                    const glm::ivec3 cell = c.ground - glm::ivec3(0, j, 0);
                    if (!IsOpenId(cache.Get(cell))) break;
                    add(fill[c.segment], cell);
                }
            } else if (cast.spell == kBarricadeWave) {
                for (int32_t j = 1; j <= def.drawHeight; ++j) {
                    const glm::ivec3 cell = c.ground + glm::ivec3(0, j, 0);
                    if (!IsOpenId(cache.Get(cell))) break;
                    add(fill[c.segment], cell);
                }
            } else if (c.hung) {
                // An ice strip with no ground under it lies on the line's voxel.
                if (IsOpenId(cache.Get(c.ground))) add(fill[c.segment], c.ground);
            } else if (cache.Get(c.ground) == water) {
                // Over water the floe is the bridge: the surface voxel and the one under it.
                floe[c.segment].push_back(c.ground);
                if (cache.Get(c.ground - glm::ivec3(0, 1, 0)) == water) floe[c.segment].push_back(c.ground - glm::ivec3(0, 1, 0));
            } else if (IsOpenId(cache.Get(c.ground + glm::ivec3(0, 1, 0)))) {
                add(fill[c.segment], c.ground + glm::ivec3(0, 1, 0));
            }
        }
        out.stats.chunksRead += cache.ChunksRead();
        int fillOwner = -1, floeOwner = -1;
        // A rising wall keeps its ghost's lead; ice lands where the line reaches.
        const uint32_t minTicks = cast.spell == kBarricadeWave ? def.bandFirstTick : 0u;
        for (size_t s = 0; s < segments; ++s) {
            std::vector<glm::ivec3> kept, keptFloe;
            if (!GuardCells(fill[s], kept) || !GuardCells(floe[s], keptFloe)) return SpellRefusal::NearSpawn;
            if (!kept.empty()) {
                if (fillOwner < 0) fillOwner = NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr);
                out.stats.planned += static_cast<uint32_t>(kept.size());
                if (def.fillMap == voxel::Map_Pitch) hotFor = std::max<uint32_t>(hotFor, pitchLife + segmentDelay[s]);
                bands.push_back({MapCellsOp(def.fillMap, kept), segmentDelay[s], minTicks, 0, fillOwner});
            }
            if (!keptFloe.empty()) {
                if (floeOwner < 0) floeOwner = NewOwner(0, voxel::Map_Unknit, def.floeLifetimeTicks, nullptr);
                out.stats.planned += static_cast<uint32_t>(keptFloe.size());
                bands.push_back({MapCellsOp(voxel::Map_FreezeWater, keptFloe), segmentDelay[s], 0, 0, floeOwner});
            }
        }
        out.stats.path = out.stats.planned;
        if (def.zone.kind != ZoneKind::None && def.drawZoneRadiusQ > 0) {
            const voxel::ShapeQ shape = CapsuleShape(drawnLine.front(), drawnLine.back(), def.drawZoneRadiusQ);
            zones.push_back({ZoneFrom(def.zone, shape), DispelKinds(def.zone.kind) != 0, def.zoneDamage});
            if (def.zone2.kind != ZoneKind::None) zones.push_back({ZoneFrom(def.zone2, shape), DispelKinds(def.zone2.kind) != 0, 0});
        }
        if (def.scorchDamage > 0 && def.drawZoneRadiusQ > 0) {
            hasScorch = scorchAtZone = true;
            scorchShape = CapsuleShape(drawnLine.front(), drawnLine.back(), def.drawZoneRadiusQ);
        }
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanRiseDrawn() {
        // Rising Spire's stairs or bridge from S toward E, on the ground under S (magic.md "Casting: mana, gestures and
        // projectiles"); the projectile flies to S, and the shape grows along its line from there.
        const glm::ivec3 S = riseGesture->pointsQ.front(), E = riseGesture->pointsQ.back();
        out.hitQ = S;
        out.face = 2;
        out.drawnPointsQ = {S, E};
        VoxelCache cache(world, ctx.walls);
        const int32_t metreVoxels = std::max<int32_t>(1, table.metreQ / 16);
        glm::ivec3 groundS;
        // No ground under S (a Rise drawn in the air): the shape starts at S's own height.
        if (!GroundUnder(cache, S >> 4, metreVoxels, 2 * metreVoxels, groundS)) groundS = (S >> 4) - glm::ivec3(0, 1, 0);
        int32_t floorY = groundS.y + 1;   // the air row over S's ground
        glm::i64vec3 dir(int64_t{E.x} - S.x, 0, int64_t{E.z} - S.z);
        if (dir.x == 0 && dir.z == 0) dir = glm::i64vec3(int64_t{S.x} - eyeQ.x, 0, int64_t{S.z} - eyeQ.z);
        const int64_t dirLen = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(dir.x * dir.x + dir.z * dir.z)));
        if (dirLen == 0) return SpellRefusal::Missed;
        const glm::i64vec3 perp(-dir.z, 0, dir.x);
        const bool stairs = riseShape.kind == RiseKind::Stairs;
        const int64_t rise = int64_t{def.stepRise}, runQ = int64_t{def.stepRun} * 16;
        int64_t lengthQ = 0;
        int32_t width = 0;
        // A bridge's deck lies flush with S's ground (its top on the air row over it) up to S's edge, flush with E's
        // ground from E's edge, and ramps between the edges: deckTop(along). An edge is where the ground under the
        // centre line, walked from its end, first stops at the end's height. A ramp steeper than the stairs
        // (stepRise / stepRun) starts earlier over the lower end's ground. Its tops step a voxel or two (under the
        // player's step height); a sloped deck is a voxel thicker so its columns overlap.
        int64_t deckRise = 0, rampFrom = 0, rampTo = dirLen;
        const auto centre = [&](int64_t at) {
            const glm::i64vec3 p = glm::i64vec3(S) + dir * at / dirLen;
            return glm::ivec3(static_cast<int32_t>(p.x >> 4), 0, static_cast<int32_t>(p.z >> 4));
        };
        if (stairs) {
            lengthQ = int64_t{riseShape.steps} * runQ;
            width = def.stepWidth;
            out.stats.steps = riseShape.steps;
        } else {
            glm::ivec3 groundE;
            if (GroundUnder(cache, E >> 4, metreVoxels, 2 * metreVoxels, groundE)) deckRise = int64_t{groundE.y} + 1 - floorY;
            else if (int64_t{E.y} - S.y >= int64_t{def.bridgeLevelQ} || int64_t{S.y} - E.y >= int64_t{def.bridgeLevelQ})
                deckRise = int64_t{E.y >> 4} - floorY;   // a sloped bridge's E on a face: the deck ends at E's height
            lengthQ = riseShape.horizontalQ;
            width = def.deckWidth;
            if (deckRise != 0) {
                const int32_t floorE = floorY + static_cast<int32_t>(deckRise);
                const auto solidAt = [&](int64_t at, int32_t floor) {
                    ++out.stats.visits;
                    const glm::ivec3 c = centre(at);
                    return IsSupportId(cache.Get(glm::ivec3(c.x, floor - 1, c.z)));
                };
                while (rampFrom + 8 <= dirLen && solidAt(rampFrom + 8, floorY)) rampFrom += 8;
                while (rampTo - 8 > rampFrom && solidAt(rampTo - 8, floorE)) rampTo -= 8;
                const int64_t need = (deckRise < 0 ? -deckRise : deckRise) * 16 * def.stepRun / std::max<int64_t>(def.stepRise, 1);
                if (rampTo - rampFrom < need) {
                    if (deckRise > 0) rampFrom = std::max<int64_t>(0, rampTo - need);
                    else rampTo = std::min<int64_t>(dirLen, rampFrom + need);
                    if (rampTo - rampFrom < need) {
                        if (deckRise > 0) rampTo = std::min<int64_t>(dirLen, rampFrom + need);
                        else rampFrom = std::max<int64_t>(0, rampTo - need);
                    }
                }
            }
        }
        const int32_t deckThick = static_cast<int32_t>(def.deckThick) + (deckRise != 0 ? 1 : 0);
        const auto floorDiv = [](int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); };
        const auto deckTop = [&](int64_t at) {
            if (deckRise == 0 || at <= rampFrom) return floorY;
            if (at >= rampTo) return floorY + static_cast<int32_t>(deckRise);
            return floorY + static_cast<int32_t>(floorDiv(deckRise * (at - rampFrom), std::max<int64_t>(rampTo - rampFrom, 1)));
        };
        shapeLengthQ = riseShape.lengthQ;
        out.stats.drawnLengthQ = riseShape.lengthQ;
        const uint32_t bandCount = std::max<uint32_t>(1, std::min<uint32_t>(def.bandCount, stairs ? riseShape.steps : 6u));
        std::vector<std::vector<glm::ivec3>> fill(bandCount);
        std::vector<int64_t> bandAlong(bandCount, -1);
        const glm::ivec3 ends[] = {S, E};
        CellSet taken = ColumnSet(ends, width + 2);
        const int64_t halfQ = int64_t{width} * 8;
        for (int64_t along = 0; along <= lengthQ; along += 8) {
            const int64_t at = std::min(along, std::max<int64_t>(lengthQ - 1, 0));
            const uint32_t band = static_cast<uint32_t>(std::min<int64_t>(at * bandCount / std::max<int64_t>(lengthQ, 1), bandCount - 1));
            for (int64_t o = -halfQ + 8; o <= halfQ - 8; o += 16) {
                const glm::i64vec3 p = glm::i64vec3(S) + dir * at / dirLen + perp * o / dirLen;
                const glm::ivec3 v(static_cast<int32_t>(p.x >> 4), 0, static_cast<int32_t>(p.z >> 4));
                if (!taken.Insert(glm::ivec3(v.x, 0, v.z))) continue;
                ++out.stats.visits;
                int32_t hi = deckTop(at), lo = hi - deckThick;
                if (stairs) {
                    const int64_t step = std::min<int64_t>(at / std::max<int64_t>(runQ, 1), int64_t{riseShape.steps} - 1);
                    hi = floorY + static_cast<int32_t>((step + 1) * rise);
                    lo = hi - static_cast<int32_t>(2 * rise);
                }
                for (int32_t y = lo; y < hi; ++y) {
                    const glm::ivec3 cell(v.x, y, v.z);
                    if (IsOpenId(cache.Get(cell))) fill[band].push_back(cell);
                }
                if (bandAlong[band] < 0) bandAlong[band] = at;
            }
        }
        out.stats.chunksRead += cache.ChunksRead();
        int owner = -1;
        for (uint32_t b = 0; b < bandCount; ++b) {
            std::vector<glm::ivec3> kept;
            if (!GuardCells(fill[b], kept)) return SpellRefusal::NearSpawn;
            if (kept.empty()) continue;
            if (owner < 0) owner = NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr);
            out.stats.planned += static_cast<uint32_t>(kept.size());
            const uint32_t delay = TravelTicks(table, static_cast<uint64_t>(std::max<int64_t>(bandAlong[b], 0)), table.lineSpeedMs);
            bands.push_back({MapCellsOp(def.fillMap, kept), delay, def.bandFirstTick, 0, owner});
        }
        if (out.stats.planned == 0) return SpellRefusal::Missed;
        out.stats.path = out.stats.planned;
        out.stats.front = static_cast<uint32_t>(taken.Size());
        return SpellRefusal::None;
    }
}

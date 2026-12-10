module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdlib>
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

// The Plume family (magic.md "Plume (Flame): up, then highest-first under ceilings"): Rising Spire, Updraft, Wildfire and Permafrost Climb (cleanup.md R5).

namespace vortex::sim::castplan {

    SpellRefusal CastPlanner::PlanRisingSpire() {
        // The pillar: the Plume filled with knit, in bands timed against the Lift that carries a rider up.
        FaceHit hit;
        if (const SpellRefusal r = AimFace(hit, true); r != SpellRefusal::None) return r;
        const glm::ivec3 s0 = hit.seed;
        PlumeResult plume;
        if (const SpellRefusal r = RunPlume(s0, hit.normal, def.riseMax, plume); r != SpellRefusal::None) return r;
        CellSet taken = PlumeCellSet(plume, 16);   // the post and the ledges stand next to the plume
        std::vector<glm::ivec3> cells;
        const auto take = [&](const glm::ivec3& c) {
            if (taken.Insert(c)) cells.push_back(c);
        };
        for (const glm::ivec3& c : plume.rise) take(c);
        for (const glm::ivec3& c : plume.front) take(c);
        int32_t topY = s0.y;
        for (const glm::ivec3& c : cells) topY = std::max(topY, c.y);
        // The firing post (a floor hit only): a platform round the top and a low parapet on its rim, open over a
        // quarter toward the caster, where a player steps off.
        if (hit.normal.y > 0 && def.postRadius > 0) {
            const int64_t r = def.postRadius;
            const glm::dvec3 toCaster = -glm::dvec3(cast.dir);
            const int64_t cx = static_cast<int64_t>(std::llround(toCaster.x * 1024.0)), cz = static_cast<int64_t>(std::llround(toCaster.z * 1024.0));
            const int64_t cLen = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(cx * cx + cz * cz)));
            VoxelCache cache(world, ctx.walls);
            for (int32_t b = -static_cast<int32_t>(r) - 1; b <= static_cast<int32_t>(r) + 1; ++b)
                for (int32_t a = -static_cast<int32_t>(r) - 1; a <= static_cast<int32_t>(r) + 1; ++a) {
                    const int64_t d2 = int64_t{a} * a + int64_t{b} * b;
                    if (d2 <= r * r) {
                        const glm::ivec3 c(s0.x + a, topY, s0.z + b);
                        if (IsOpenId(cache.Get(c))) take(c);
                    } else if (d2 <= (r + 1) * (r + 1)) {
                        // The gap: within 45 degrees of the way to the caster (integer: the dot over the length).
                        const int64_t dot = a * cx + b * cz, len = static_cast<int64_t>(math::ISqrt64(static_cast<uint64_t>(d2)));
                        if (cLen > 0 && dot * 1000 >= len * cLen * 707) continue;
                        for (int32_t y = topY + 1; y <= topY + def.postWall; ++y) {
                            const glm::ivec3 c(s0.x + a, y, s0.z + b);
                            if (IsOpenId(cache.Get(c))) take(c);
                        }
                    }
                }
            out.stats.chunksRead += cache.ChunksRead();
        }
        // Ledges every ledgeSpacing of height on the side facing the caster (a floor hit only).
        if (hit.normal.y > 0 && def.ledgeSpacing > 0) {
            const glm::dvec3 toCaster = -glm::dvec3(cast.dir);
            const bool alongX = std::abs(toCaster.x) >= std::abs(toCaster.z);
            const int32_t sign = (alongX ? toCaster.x : toCaster.z) >= 0.0 ? 1 : -1;
            const glm::ivec3 out3 = alongX ? glm::ivec3(sign, 0, 0) : glm::ivec3(0, 0, sign);
            const glm::ivec3 across = alongX ? glm::ivec3(0, 0, 1) : glm::ivec3(1, 0, 0);
            VoxelCache cache(world, ctx.walls);
            for (int32_t m = 1; s0.y + m * def.ledgeSpacing <= topY; ++m) {
                const int32_t ledgeTop = s0.y + m * def.ledgeSpacing;
                for (int32_t y = ledgeTop - def.ledgeThick; y < ledgeTop; ++y)
                    for (int32_t a = -def.ledgeWidth / 2; a < def.ledgeWidth - def.ledgeWidth / 2; ++a)
                        for (int32_t o = def.plumeSeedRadius + 1; o <= def.plumeSeedRadius + def.ledgeOut; ++o) {
                            const glm::ivec3 c = glm::ivec3(s0.x, y, s0.z) + out3 * o + across * a;
                            if (IsOpenId(cache.Get(c))) take(c);
                        }
            }
            out.stats.chunksRead += cache.ChunksRead();
        }
        // The Lift: from the floor under the seed to hoverQ over the spire's top, until the last band plus the lead.
        const uint32_t flight = FlightTicks(table, eyeQ, out.hitQ, table.forms[static_cast<size_t>(Form::Plume)].speedMs);
        const uint32_t zoneLead = std::max(flight, table.zoneLeadTicks);
        const int64_t baseQ = int64_t{s0.y} * 16, topQ = (int64_t{topY} + 1) * 16;
        const int64_t liftTop = topQ + def.zone.hoverQ;
        const uint32_t bandCount = std::max<uint32_t>(1, def.bandCount);
        const int32_t bandVoxels = std::max<int32_t>(1, def.bandVoxels);
        std::vector<int64_t> levels;
        for (uint32_t k = 0; k < bandCount; ++k) levels.push_back(std::min<int64_t>(baseQ + (int64_t{k} + 1) * bandVoxels * 16, topQ) + 32);
        const std::vector<uint32_t> reach = LiftReachTicks(q, baseQ, liftTop, def.zone.strength[0], def.zone.hoverQ, levels, 240);
        std::vector<std::vector<glm::ivec3>> fill(bandCount);
        for (const glm::ivec3& c : cells) fill[static_cast<size_t>(std::clamp<int32_t>((c.y - s0.y) / bandVoxels, 0, static_cast<int32_t>(bandCount) - 1))].push_back(c);
        int owner = -1;
        uint32_t lastBand = 0;
        for (uint32_t k = 0; k < bandCount; ++k) {
            std::vector<glm::ivec3> kept;
            if (!GuardCells(fill[k], kept, false)) return SpellRefusal::NearSpawn;
            if (kept.empty()) continue;
            if (owner < 0) owner = NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr);
            out.stats.planned += static_cast<uint32_t>(kept.size());
            lastBand = std::max(lastBand, reach[k]);
            bands.push_back({MapCellsOp(def.fillMap, kept), 0, zoneLead + reach[k], 0, owner});
        }
        if (out.stats.planned == 0) return SpellRefusal::Missed;
        const int64_t bottom = baseQ - 16;
        const voxel::ShapeQ shape = CylinderShape({16 * s0.x + 8, static_cast<int32_t>((bottom + liftTop) / 2), 16 * s0.z + 8}, def.zone.radiusQ,
                                                  static_cast<uint16_t>((liftTop - bottom) / 2));
        Zone lift = ZoneFrom(def.zone, shape);
        lift.duration = static_cast<uint16_t>(std::min<uint32_t>(lastBand + table.zoneLeadTicks, 0xFFFFu));
        zones.push_back({lift, false, 0});
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanUpdraft() {
        FaceHit hit;
        if (const SpellRefusal r = AimFace(hit, true); r != SpellRefusal::None) return r;
        const PlumeColumn column = PlumeSingleColumn(world, ctx.walls, hit.seed, def.riseMax);
        out.stats.visits += column.visits;
        out.stats.chunksRead += column.chunksRead;
        out.stats.path = static_cast<uint32_t>(column.top.y - column.bottom.y);
        out.stats.front = 1;
        // One voxel under the seed cell: feet standing on the hit face rest about 2 cm in it
        // (the character's padding), and the Lift tests the quantised feet.
        const int32_t bottom = 16 * (column.bottom.y - 1), top = 16 * (column.top.y + 1);
        const voxel::ShapeQ shape = CylinderShape({16 * hit.seed.x + 8, (bottom + top) / 2, 16 * hit.seed.z + 8}, def.zone.radiusQ,
                                                  static_cast<uint16_t>((top - bottom) / 2));
        zones.push_back({ZoneOf(ZoneKind::Lift, shape), true});
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanWildfire() {
        FaceHit hit;
        if (const SpellRefusal r = AimFace(hit, true); r != SpellRefusal::None) return r;
        uint16_t riseMax = def.riseMax;
        // A Rise climbs from S up to E's height.
        if (gesture.kind == GestureKind::Rise && gesture.pointsQ.size() >= 2) {
            const int32_t up = (gesture.pointsQ.back().y - gesture.pointsQ.front().y) / 16 + 2;
            riseMax = static_cast<uint16_t>(std::clamp<int32_t>(up, std::max(1, table.metreQ / 16), def.riseMax));
        }
        PlumeResult plume;
        if (const SpellRefusal r = RunPlume(hit.seed, hit.normal, riseMax, plume); r != SpellRefusal::None) return r;
        // Pitch: the Rise and Run cells that are skin (a burning strip up the face, flames under a ceiling), then the
        // Front cells that are skin or join it, in order.
        VoxelCache cache(world, ctx.walls);
        CellSet taken = PlumeCellSet(plume, 1);
        std::vector<glm::ivec3> cells;
        const auto take = [&](const glm::ivec3& c) {
            if (taken.Insert(c)) cells.push_back(c);
        };
        for (const glm::ivec3& c : plume.rise)
            if (IsSkin(cache, c)) take(c);
        for (const glm::ivec3& c : plume.run)
            if (IsSkin(cache, c)) take(c);
        for (const glm::ivec3& c : plume.front) {
            bool joins = IsSkin(cache, c);
            for (const glm::ivec3& f : kFaceSteps) joins = joins || taken.Contains(c + f);
            if (joins) take(c);
        }
        std::vector<glm::ivec3> kept;
        if (!GuardCells(cells, kept)) return SpellRefusal::NearSpawn;
        if (kept.empty()) return SpellRefusal::Missed;
        PitchFill(kept);
        HeatContact(cache, cells);
        out.stats.chunksRead += cache.ChunksRead();
        // The scorch: the plume's box grown sideways and down to the feet of those near it, on the arrival.
        std::vector<glm::ivec3> all(plume.rise.begin(), plume.rise.end());
        all.insert(all.end(), plume.run.begin(), plume.run.end());
        all.insert(all.end(), plume.front.begin(), plume.front.end());
        glm::ivec3 lo, hi;
        CellBox(all, lo, hi);
        hasScorch = true;
        scorchShape.kind = voxel::kShapeBox;
        scorchShape.a = lo - glm::ivec3(def.zone.radiusQ, def.zone.halfHeightQ, def.zone.radiusQ);
        scorchShape.b = hi + glm::ivec3(def.zone.radiusQ, 0, def.zone.radiusQ);
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanPermafrostClimb() {
        // A climb of ice ledges up the faced wall (the owner's rework of 2026-12-08: the sheet of ice gave nothing to stand
        // on). A tap: from the floor at the wall's foot under the aim up to riseMax (the charge scales it). A Rise stroke
        // up the face (the precise form): from its start to its end's height, the ledges following it sideways. The
        // ledges are ledgeWidth wide, stand ledgeOut out from the face, ledgeThick thick, one every ledgeSpacing of height,
        // and alternate left and right of the line so the one above never hangs over the head. A floor hit at a wall's foot
        // climbs that wall; any other floor or ceiling hit keeps the sheet of ice.
        FaceHit hit;
        if (const SpellRefusal r = AimFace(hit, true); r != SpellRefusal::None) return r;
        if (def.ledgeSpacing == 0) return PlanPermafrostSheet(hit);
        VoxelCache cache(world, ctx.walls);
        const bool stroke = gesture.kind == GestureKind::Rise && gesture.pointsQ.size() >= 2;
        glm::ivec3 n = hit.normal;
        glm::ivec3 seed = hit.seed;                     // the air cell in front of the face
        // A floor hit at a wall's foot (the playtest of 2026-12-09: players aim at the ground in front of the wall, or draw
        // up from the floor): walk the floor's air row along the main horizontal axis of the stroke (S to E) or of the aim
        // (the eye to the hit, in q) for at most wallProbe voxels, then along the other axis when it is not zero (an
        // oblique aim at a wall); a wall two voxels high there is the face to climb. The operator's walls are no wall
        // here: a probe that meets the edge of the play area stops.
        if (n.y > 0 && def.wallProbe > 0) {
            const glm::ivec3 way = stroke ? gesture.pointsQ.back() - gesture.pointsQ.front() : out.hitQ - eyeQ;
            const bool xFirst = std::abs(way.x) >= std::abs(way.z);
            const std::array<glm::ivec3, 2> axes = {xFirst ? glm::ivec3(way.x > 0 ? 1 : way.x < 0 ? -1 : 0, 0, 0) : glm::ivec3(0, 0, way.z > 0 ? 1 : -1),
                                                    xFirst ? glm::ivec3(0, 0, way.z > 0 ? 1 : way.z < 0 ? -1 : 0) : glm::ivec3(way.x > 0 ? 1 : way.x < 0 ? -1 : 0, 0, 0)};
            for (const glm::ivec3& step : axes) {
                if (step == glm::ivec3(0) || n.y == 0) continue;
                for (int32_t k = 1; k <= def.wallProbe; ++k) {
                    const glm::ivec3 c = hit.seed + step * k;
                    if (cache.IsWall(c)) break;         // the edge of the play area
                    if (!IsSupportId(cache.Get(c))) {
                        if (cache.Get(c) != 0) break;   // a film or water in the way: no wall reached
                        continue;
                    }
                    if (IsSupportId(cache.Get(c + glm::ivec3(0, 1, 0))) && !cache.IsWall(c + glm::ivec3(0, 1, 0))) {
                        n = -step;
                        seed = c - step;
                    }
                    break;                              // a step one voxel high is a kerb, not a wall
                }
            }
        }
        if (n.y != 0) return PlanPermafrostSheet(hit);
        const int along = n.x != 0 ? 2 : 0;             // the face's horizontal axis
        glm::ivec3 base = seed;
        int32_t height = def.riseMax;
        int32_t endAlong = base[along];
        bool fromStroke = false;
        if (stroke) {
            const glm::ivec3 sq = gesture.pointsQ.front(), eq = gesture.pointsQ.back();
            const glm::ivec3 s(sq.x >> 4, sq.y >> 4, sq.z >> 4), e(eq.x >> 4, eq.y >> 4, eq.z >> 4);
            if (e.y - s.y >= def.ledgeSpacing) {
                base.y = s.y;
                base[along] = s[along];
                height = std::min<int32_t>(e.y - s.y, def.riseMax);
                endAlong = e[along];
                fromStroke = true;
            }
        }
        if (!fromStroke)   // down to the floor at the wall's foot (at most riseMax)
            for (int32_t drop = 0; drop < def.riseMax && !IsSupportId(cache.Get(base - glm::ivec3(0, 1, 0))); ++drop) --base.y;
        const int32_t width = std::max<int32_t>(def.ledgeWidth, 1);
        const int32_t shift = width / 2 + 1;           // each ledge's middle this far left or right of the line
        std::vector<glm::ivec3> ice;
        uint32_t ledges = 0;
        for (int32_t m = 1; m * def.ledgeSpacing <= height; ++m) {
            const int32_t top = base.y + m * def.ledgeSpacing;
            const int32_t side = (m % 2 == 1) ? -1 : 1;
            const int32_t line = base[along] + (endAlong - base[along]) * m * def.ledgeSpacing / std::max<int32_t>(height, 1);
            const int32_t lo = line + side * shift - width / 2;
            bool any = false;
            for (int32_t a = lo; a < lo + width; ++a) {
                // A column of the ledge stands only where the wall is behind it.
                bool backed = false;
                for (int32_t y = top - def.ledgeThick; y < top && !backed; ++y) {
                    glm::ivec3 c = base;
                    c.y = y;
                    c[along] = a;
                    backed = IsSupportId(cache.Get(c - n));
                }
                if (!backed) continue;
                for (int32_t y = top - def.ledgeThick; y < top; ++y)
                    for (int32_t o = 0; o < def.ledgeOut; ++o) {
                        glm::ivec3 c = base + n * o;
                        c.y = y;
                        c[along] = a;
                        if (cache.Get(c) != 0) break;   // the ledge stops at the first solid cell: no ice past a bump
                        ice.push_back(c);
                        any = true;
                    }
            }
            ledges += any ? 1u : 0u;
        }
        out.stats.chunksRead += cache.ChunksRead();
        out.stats.steps = ledges;
        if (ice.empty()) return PlanPermafrostSheet(hit);    // no wall behind the column: the sheet
        std::vector<glm::ivec3> kept;
        if (!GuardCells(ice, kept)) return SpellRefusal::NearSpawn;
        if (kept.empty()) return SpellRefusal::Missed;       // bodies stand in every ledge cell
        out.stats.planned += static_cast<uint32_t>(kept.size());
        glm::ivec3 lo, hi;
        CellBox(kept, lo, hi);
        nowOps.push_back({MapCellsOp(def.fillMap, kept), NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr)});
        // The Rime box behind the ledges, into the face by rimeDepth; Root and Chill over the box as the sheet's.
        voxel::ShapeQ rime;
        rime.kind = voxel::kShapeBox;
        rime.a = lo;
        rime.b = hi;
        for (int a = 0; a < 3; ++a) {
            if (n[a] > 0) rime.a[a] -= def.rimeDepth;
            if (n[a] < 0) rime.b[a] += def.rimeDepth;
        }
        nowOps.push_back({WorldOp::Map(voxel::Map_Rime, rime), NewOwner(1, voxel::Map_Thaw, def.rimeLifetimeTicks, &rime)});
        turns = true;
        voxel::ShapeQ box;
        box.kind = voxel::kShapeBox;
        box.a = lo - glm::ivec3(def.zone.radiusQ, def.zone.halfHeightQ, def.zone.radiusQ);
        box.b = hi + glm::ivec3(def.zone.radiusQ, 0, def.zone.radiusQ);
        zones.push_back({ZoneFrom(def.zone, box), DispelKinds(def.zone.kind) != 0, def.zoneDamage});
        if (def.zone2.kind != ZoneKind::None) zones.push_back({ZoneFrom(def.zone2, box), DispelKinds(def.zone2.kind) != 0, 0});
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanPermafrostSheet(const FaceHit& hit) {
        // A sheet of ice up a face from a floor or ceiling hit (Permafrost Climb before 2026-12-08).
        PlumeResult plume;
        if (const SpellRefusal r = RunPlume(hit.seed, hit.normal, def.riseMax, plume); r != SpellRefusal::None) return r;
        // The ice: Rise cells near support, then Front cells that are skin or join the ice, in order.
        static constexpr std::array<glm::ivec3, 6> kFaces = {glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0), glm::ivec3(0, 1, 0),
                                                             glm::ivec3(0, -1, 0), glm::ivec3(0, 0, 1), glm::ivec3(0, 0, -1)};
        VoxelCache cache(world, ctx.walls);
        CellSet taken = PlumeCellSet(plume, 1);
        std::vector<glm::ivec3> ice;
        const auto take = [&](const glm::ivec3& c) {
            if (taken.Insert(c)) ice.push_back(c);
        };
        for (const glm::ivec3& c : plume.rise) {
            bool near = false;
            for (const glm::ivec3& f : kFaces)
                for (int k = 1; k <= def.supportReach && !near; ++k) near = IsSupportId(cache.Get(c + f * k));
            if (near) take(c);
        }
        for (const glm::ivec3& c : plume.front) {
            bool joins = false;
            for (const glm::ivec3& f : kFaces) {
                const glm::ivec3 n = c + f;
                joins = joins || IsSupportId(cache.Get(n)) || taken.Contains(n);
            }
            if (joins) take(c);
        }
        out.stats.chunksRead += cache.ChunksRead();
        std::vector<glm::ivec3> kept;
        if (!GuardCells(ice, kept)) return SpellRefusal::NearSpawn;
        if (!kept.empty()) {
            out.stats.planned += static_cast<uint32_t>(kept.size());
            nowOps.push_back({MapCellsOp(def.fillMap, kept), NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr)});
        }
        // The Rime box over the face: the plume's cells' box, grown into the face by rimeDepth.
        std::vector<glm::ivec3> all(plume.rise.begin(), plume.rise.end());
        all.insert(all.end(), plume.run.begin(), plume.run.end());
        all.insert(all.end(), plume.front.begin(), plume.front.end());
        glm::ivec3 lo, hi;
        CellBox(all, lo, hi);
        voxel::ShapeQ rime;
        rime.kind = voxel::kShapeBox;
        rime.a = lo;
        rime.b = hi;
        for (int a = 0; a < 3; ++a) {
            if (hit.normal[a] > 0) rime.a[a] -= def.rimeDepth;
            if (hit.normal[a] < 0) rime.b[a] += def.rimeDepth;
        }
        nowOps.push_back({WorldOp::Map(voxel::Map_Rime, rime), NewOwner(1, voxel::Map_Thaw, def.rimeLifetimeTicks, &rime)});
        turns = true;
        // Root, then Chill, over the plume's box grown sideways and down to the feet of those near it.
        voxel::ShapeQ box;
        box.kind = voxel::kShapeBox;
        box.a = lo - glm::ivec3(def.zone.radiusQ, def.zone.halfHeightQ, def.zone.radiusQ);
        box.b = hi + glm::ivec3(def.zone.radiusQ, 0, def.zone.radiusQ);
        zones.push_back({ZoneFrom(def.zone, box), DispelKinds(def.zone.kind) != 0, def.zoneDamage});
        if (def.zone2.kind != ZoneKind::None) zones.push_back({ZoneFrom(def.zone2, box), DispelKinds(def.zone2.kind) != 0, 0});
        return SpellRefusal::None;
    }
}

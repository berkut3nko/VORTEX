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

// The Plume family (magic.md "Plume (Flame): up, then highest-first under ceilings"): Rising Spire, Updraft, Wildfire and Ice Peaks (cleanup.md R5).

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

    SpellRefusal CastPlanner::PlanIcePeaks() {
        // Ice Peaks (magic.md spell 14): spikes of frost ice round the aim's floor, in a row across the aim (3 on a tap), the
        // charge adding two more staggered behind it. A spike stands on the floor nearest its column (2 voxels up to 3 down
        // from the aim's floor; with none, where the aim's floor is: it hangs, as any gesture is taken). A third of its height
        // is 3 x 3 voxels, a third a plus, the top one voxel; only air cells take it. No collider: the zone over the cluster
        // slows enemies, the server frosts them (CastContext::frost) while the zone lasts, and the zone ends when every
        // spike's middle column is gone (melted, broken, unknit).
        FaceHit hit;
        if (const SpellRefusal r = AimFace(hit, true); r != SpellRefusal::None) return r;
        VoxelCache cache(world, ctx.walls);
        glm::ivec3 base = hit.seed;
        for (int32_t drop = 0; drop < def.riseMax && IsOpenId(cache.Get(base - glm::ivec3(0, 1, 0))); ++drop) --base.y;
        const glm::ivec3 way = out.hitQ - eyeQ;
        const bool xFirst = std::abs(way.x) >= std::abs(way.z);
        const glm::ivec3 along = xFirst ? glm::ivec3(way.x >= 0 ? 1 : -1, 0, 0) : glm::ivec3(0, 0, way.z >= 0 ? 1 : -1);
        const glm::ivec3 across(along.z, 0, along.x);
        const int32_t sp = std::max<int32_t>(def.peakSpread, 2);
        const uint16_t charge = std::clamp<uint16_t>(cast.chargePermille, 1000, table.chargeMaxPermille);
        const int32_t extra = table.chargeMaxPermille > 1000 ? 2 * (charge - 1000) / (table.chargeMaxPermille - 1000) : 0;
        const int32_t count = std::min<int32_t>(def.peakCount + extra, 5);
        // (across, along) in halves of the spread: the row, then the two behind it.
        static constexpr std::array<glm::ivec2, 5> kAt = {glm::ivec2(0, 0), glm::ivec2(2, 0), glm::ivec2(-2, 0), glm::ivec2(1, 2), glm::ivec2(-1, 2)};
        const int32_t h = std::max<int32_t>(def.riseMax, 3);
        std::vector<glm::ivec3> spikes, middles;
        CellSet taken(glm::ivec3(0), glm::ivec3(0));
        for (int32_t i = 0; i < count; ++i) {
            glm::ivec3 foot = base + across * (kAt[size_t(i)].x * sp / 2) + along * (kAt[size_t(i)].y * sp / 2);
            for (const int32_t dy : {0, 1, -1, 2, -2, -3}) {
                const glm::ivec3 c = foot + glm::ivec3(0, dy, 0);
                if (IsOpenId(cache.Get(c)) && !IsOpenId(cache.Get(c - glm::ivec3(0, 1, 0)))) {
                    foot = c;
                    break;
                }
            }
            for (int32_t y = 0; y < h; ++y) {
                const int32_t r = y < h / 3 ? 2 : y < 2 * h / 3 ? 1 : 0;   // 2: the square, 1: the plus, 0: the tip
                for (int32_t dz = -1; dz <= 1; ++dz)
                    for (int32_t dx = -1; dx <= 1; ++dx) {
                        if ((r == 1 && std::abs(dx) + std::abs(dz) > 1) || (r == 0 && (dx != 0 || dz != 0))) continue;
                        const glm::ivec3 c = foot + glm::ivec3(dx, y, dz);
                        if (cache.Get(c) != 0 || !taken.Insert(c)) continue;
                        spikes.push_back(c);
                        if (dx == 0 && dz == 0) middles.push_back(c);
                    }
            }
        }
        out.stats.chunksRead += cache.ChunksRead();
        out.stats.steps = static_cast<uint32_t>(count);
        if (spikes.size() > def.fillCap) spikes.resize(def.fillCap);
        std::vector<glm::ivec3> kept;
        if (!GuardCells(spikes, kept)) return SpellRefusal::NearSpawn;
        if (kept.empty()) return SpellRefusal::Missed;   // bodies stand in every cell
        out.stats.planned += static_cast<uint32_t>(kept.size());
        nowOps.push_back({MapCellsOp(def.fillMap, kept), NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr)});
        // The zone: a y-cylinder over the cluster's middle, out to the far spikes and zone.radiusQ past them.
        voxel::ShapeQ cyl;
        cyl.kind = voxel::kShapeCylinder;
        const glm::ivec3 mid = base + along * (count > 3 ? sp / 2 : 0);
        cyl.a = mid * 16 + glm::ivec3(8, 0, 8);
        cyl.radiusQ = static_cast<uint16_t>(std::min<int32_t>(sp * 16 * 5 / 4 + def.zone.radiusQ, 0xFFFF));
        cyl.halfHeightQ = def.zone.halfHeightQ;
        zones.push_back({ZoneFrom(def.zone, cyl), DispelKinds(def.zone.kind) != 0, def.zoneDamage});
        zoneExtras.resize(zones.size());
        zoneExtras.back().peaks = std::move(middles);
        return SpellRefusal::None;
    }
}

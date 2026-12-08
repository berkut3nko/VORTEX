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

// The Flow family (magic.md "Flow (Liquid): down, then lowest-first"): Molten Pour, Pitchfall and Rune Trap on the integer arc, and Meteor Leap's own arc (cleanup.md R5).

namespace vortex::sim::castplan {

    SpellRefusal CastPlanner::PlanMeteorLeap() {
        // The caster's own arc (magic.md spell 9): the launch of LeapPushOf along the look, traced in Flow's fine fixed
        // point from the feet. The move itself started at the Spell edge inside StepPlayer (the eye is then the state
        // after that step), or starts here in `cast.casterState`.
        int16_t push[3];
        if (!LeapPushOf(cast.dir, push)) return SpellRefusal::Missed;
        if (cast.casterState != nullptr && IsHeld(*cast.casterState)) return SpellRefusal::Rooted;
        const glm::dvec3 feet = cast.eye - eyeToFeet;
        if (!InsideWalls(ctx.walls, ToQ(feet, q) >> 4)) return SpellRefusal::Outside;
        const bool startsNow = cast.casterState != nullptr;
        // cm/s -> 1/4096 voxel per tick. The step that launches takes the whole launch speed upward and later steps
        // lose gravity's dt each: the trace's half step of gravity is corrected so the arcs agree tick for tick.
        const double fine = static_cast<double>(1 << kArcFineShift) * 16.0 / 100.0 / vs / 60.0;
        const int64_t half = static_cast<int64_t>(table.arcGravity) / 2;
        ArcParams ap;
        // Half a voxel up: feet at rest sink about 2 cm into the floor (the character's padding).
        ap.startQ = ToQ(feet, q) + glm::ivec3(0, 8, 0);
        ap.gravity = table.arcGravity;
        ap.maxTicks = def.leapMaxTicks;
        ap.velocity = {std::llround(push[0] * fine), std::llround(push[1] * fine) + (startsNow ? half : -half), std::llround(push[2] * fine)};
        const ArcHit arc = TraceArc(world, ctx.walls, ap);
        out.stats.visits += arc.visits;
        out.stats.chunksRead += arc.chunksRead;
        if (!arc.hit) return SpellRefusal::Missed;
        if (arc.wall) return SpellRefusal::Outside;
        // The landing: the floor under the cell in front of the face the arc met (a wall's face: the caster slides down it).
        VoxelCache cache(world, ctx.walls);
        glm::ivec3 landing = arc.voxel + arc.normal;
        uint32_t fell = 0;
        if (!IsOpenId(cache.Get(landing))) return SpellRefusal::Missed;
        while (IsOpenId(cache.Get(landing - glm::ivec3(0, 1, 0)))) {
            if (++fell > def.fallMax) return SpellRefusal::Missed;
            landing.y -= 1;
        }
        if (cache.Get(landing - glm::ivec3(0, 1, 0)) == VoxelCache::kWallId) return SpellRefusal::Outside;
        out.stats.chunksRead += cache.ChunksRead();
        out.stats.visits += fell;
        out.stats.arcTicks = arc.ticks;
        out.stats.path = arc.ticks;
        out.stats.front = 1;
        // The landing tick: the trace's first segment is the next step (startsNow), else the step after the Spell edge's.
        const uint32_t firstStep = startsNow ? tRun : (cast.inputTick != 0 ? cast.inputTick : tRun) + 1u;
        const uint32_t landTick = firstStep + arc.ticks - 1u;
        const bool overFloor = arc.normal.y > 0 && fell == 0;
        const glm::ivec3 centre(overFloor ? arc.hitQ.x : 16 * landing.x + 8, 16 * landing.y, overFloor ? arc.hitQ.z : 16 * landing.z + 8);
        out.hitQ = centre;
        out.face = 2;
        const voxel::ShapeQ shape = CylinderShape({centre.x, centre.y - 8 + def.zone.halfHeightQ, centre.z}, def.zone.radiusQ, def.zone.halfHeightQ);
        const uint32_t after = landTick > tRun ? landTick - tRun : 0u;
        // The knockback first (zone order), then the Pin; the damage with the Pin.
        zones.push_back({ZoneFrom(def.zone2, shape), DispelKinds(def.zone2.kind) != 0, 0});
        zones.push_back({ZoneFrom(def.zone, shape), DispelKinds(def.zone.kind) != 0, def.zoneDamage});
        zoneExtras.resize(zones.size());
        zoneExtras[zones.size() - 2].minStart = after;
        zoneExtras[zones.size() - 1].minStart = after;
        shatter = def.shatterRadiusQ > 0;
        shatterSphere = voxel::SphereQ{centre, def.shatterRadiusQ};
        shatterAfter = after;
        leap = true;
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanFlow() {
        // The arc: a lob to the gesture's release point, or a tap launched along the aim (magic.md "Inputs every operator shares").
        ArcParams arcParams;
        arcParams.startQ = eyeQ;
        arcParams.gravity = table.arcGravity;
        arcParams.maxTicks = table.arcMaxTicks;
        if (lob) {
            uint32_t ticks = 0;
            const int64_t horizontal = (int64_t{table.forms[static_cast<size_t>(Form::Flow)].speedMs} * table.metreQ << kArcFineShift) / 60;
            arcParams.velocity = LobLaunch(eyeQ, gesture.pointsQ.back(), horizontal, arcParams.gravity, table.lobMinTicks, table.maxFlightTicks, ticks);
        } else if (cast.stream) {
            // A stream's pulse leaves the hands (under the eye, out along the aim) at the stream's speed.
            const glm::ivec3 aim = AimOf(cast.dir);
            const int64_t out = def.pour.streamOutQ;
            arcParams.startQ = eyeQ + glm::ivec3(static_cast<int32_t>(int64_t{aim.x} * out / 16384), static_cast<int32_t>(int64_t{aim.y} * out / 16384) - int32_t{def.pour.streamDropQ},
                                                 static_cast<int32_t>(int64_t{aim.z} * out / 16384));
            arcParams.velocity = ArcLaunch(aim, def.pour.streamSpeedFine);
        } else {
            arcParams.velocity = ArcLaunch(AimOf(cast.dir), table.arcSpeedFine);
        }
        ArcHit arc = TraceArc(world, ctx.walls, arcParams);
        out.stats.visits += arc.visits;
        out.stats.chunksRead += arc.chunksRead;
        if (stopsAtEnemies) {
            glm::dvec3 point(0.0);
            uint32_t tick = 0;
            const EnemyHit e = ArcEnemy(arcParams, arc.hit ? arc.ticks : arcParams.maxTicks, arc.hit, arc.hitQ, q, cast, targets, ctx.tuning, point, tick);
            if (e.t >= 0.0) {
                const FaceHit stop = StopFace(world, ctx.walls, point);
                arc.hit = true;
                arc.wall = false;
                arc.normal = stop.normal;
                arc.voxel = stop.seed - stop.normal;
                arc.hitQ = ToQ(point, q);
                arc.ticks = tick;
                out.stats.stoppedPlayer = e.player;
                out.stats.stoppedGoblin = e.goblin;
            }
        }
        if (!arc.hit) return SpellRefusal::Missed;
        if (arc.wall) return SpellRefusal::Outside;
        out.hitQ = arc.hitQ;
        out.face = FaceOf(arc.normal);
        out.stats.arcTicks = arc.ticks;
        arcFlight = static_cast<int32_t>(std::min<uint32_t>(arc.ticks, table.maxFlightTicks));
        const glm::ivec3 s0 = arc.voxel + arc.normal;
        if (!InsideWalls(ctx.walls, s0)) return SpellRefusal::Outside;
        if (!IsOpenId(world.GetVoxel(s0))) return SpellRefusal::Missed;
        VoxelCache cache(world, ctx.walls);
        if (cast.spell == kMoltenPour) return PlanMoltenPour(s0, arc.normal, cache);
        if (cast.spell == kPitchfall) return PlanPitchfall(s0, arc.normal, cache);
        return PlanRuneTrap(s0, cache);
    }

    SpellRefusal CastPlanner::PlanMoltenPour(const glm::ivec3& s0, const glm::ivec3& normal, VoxelCache& cache) {
        // magic.md "Molten Pour's pour (decided 2026-12-08)". A hollow fills level with the ground round it ("Metal
        // builds": the level is the median surface of a ring of columns flowLateral out from the seed), from the
        // bottom up; open ground and slopes run the pour grid. The cells go out as slag bands by arrival and set by heat.
        const PourDef& pd = def.pour;
        int32_t rim = std::numeric_limits<int32_t>::min();
        if (def.levelFill) {
            const int32_t r = def.flowLateral, step = std::max<int32_t>(1, r / 6);
            const int32_t metreVoxels = std::max<int32_t>(1, table.metreQ / 16);
            std::vector<int32_t> tops;
            for (int32_t a = -r; a < r; a += step)
                for (const glm::ivec2 c : {glm::ivec2(a, -r), glm::ivec2(r, a), glm::ivec2(-a, r), glm::ivec2(-r, -a)}) {
                    glm::ivec3 g;
                    ++out.stats.visits;
                    if (GroundUnder(cache, glm::ivec3(s0.x + c.x, s0.y, s0.z + c.y), 2 * metreVoxels, def.fallMax, g)) tops.push_back(g.y + 1);
                }
            std::sort(tops.begin(), tops.end());
            if (tops.size() >= 4) rim = tops[tops.size() / 2];
        }
        // A seed under the level rises to the level's last open row first (Flow never rises: from there it spreads
        // over the hole and falls into all of it).
        const bool hasRim = rim != std::numeric_limits<int32_t>::min();
        glm::ivec3 seed = s0;
        if (hasRim)
            while (seed.y + 1 < rim && IsOpenId(cache.Get(seed + glm::ivec3(0, 1, 0)))) ++seed.y;
        const FlowResult flow = RunFlow(seed, normal);

        // Every cell with its arrival and its set, in ticks after the landing.
        struct Planned {
            glm::ivec3 cell{0};
            uint32_t arrive = 0, set = 0;
        };
        std::vector<Planned> plan;
        const auto zyx = [](const glm::ivec3& a, const glm::ivec3& b) { return std::tie(a.z, a.y, a.x) < std::tie(b.z, b.y, b.x); };
        std::vector<glm::ivec3> cells, kept;
        // The level fill's cells: every open cell under the level joined (faces only, inside the Flow's box) to the raised
        // seed or to a Flow cell under it, found in a fixed order. It is a hollow when it is hollowRows deep or more and
        // stays off the box's sides along one axis at least (a crater, a trench); a slope's air under the level runs out
        // of the box on both axes.
        std::vector<glm::ivec3> found;
        bool hollow = false;
        if (hasRim) {
            const int32_t lat = def.flowLateral, yLo = rim - 1 - static_cast<int32_t>(def.fallMax);
            const glm::ivec3 lo(s0.x - lat, yLo, s0.z - lat), size(2 * lat + 1, rim - yLo, 2 * lat + 1);
            std::vector<uint8_t> seen(static_cast<size_t>(size.x) * size.y * size.z, 0);
            const auto index = [&](const glm::ivec3& c) -> int64_t {
                const glm::ivec3 l = c - lo;
                if (l.x < 0 || l.y < 0 || l.z < 0 || l.x >= size.x || l.y >= size.y || l.z >= size.z) return -1;
                return (int64_t{l.z} * size.y + l.y) * size.x + l.x;
            };
            static constexpr std::array<glm::ivec3, 6> kOrder = {glm::ivec3(0, -1, 0), glm::ivec3(1, 0, 0), glm::ivec3(-1, 0, 0),
                                                                 glm::ivec3(0, 0, 1), glm::ivec3(0, 0, -1), glm::ivec3(0, 1, 0)};
            const auto start = [&](const glm::ivec3& c) {
                const int64_t i = index(c);
                if (i < 0 || seen[static_cast<size_t>(i)] != 0 || !IsOpenId(cache.Get(c))) return;
                seen[static_cast<size_t>(i)] = 1;
                found.push_back(c);
            };
            start(seed);
            for (const std::vector<glm::ivec3>* part : {&flow.fall, &flow.front, &flow.run})
                for (const glm::ivec3& c : *part) start(c);
            for (size_t head = 0; head < found.size() && out.stats.visits < def.flowVisitCap; ++head)
                for (const glm::ivec3& d : kOrder) {
                    const glm::ivec3 n = found[head] + d;
                    const int64_t i = index(n);
                    if (i < 0 || seen[static_cast<size_t>(i)] != 0) continue;
                    seen[static_cast<size_t>(i)] = 1;
                    ++out.stats.visits;
                    if (IsOpenId(cache.Get(n))) found.push_back(n);
                }
            int32_t lowest = rim;
            bool sideX = false, sideZ = false;
            for (const glm::ivec3& c : found) {
                lowest = std::min(lowest, c.y);
                sideX = sideX || c.x == lo.x || c.x == lo.x + size.x - 1;
                sideZ = sideZ || c.z == lo.z || c.z == lo.z + size.z - 1;
            }
            hollow = !found.empty() && rim - lowest >= int32_t{pd.hollowRows} && !(sideX && sideZ);
        }
        if (hollow) {
            // Lowest Flow key first, at most fillCap: cell k arrives k / hollowRate steps after the landing.
            std::vector<std::pair<FlowKey, glm::ivec3>> candidates;
            for (const glm::ivec3& c : found) candidates.emplace_back(FlowKeyOf(c, s0), c);
            if (const SpellRefusal refusal = GuardPool(candidates, cells, kept); refusal != SpellRefusal::None) return refusal;
            const uint32_t rate = std::max<uint32_t>(1, pd.hollowRate);
            for (size_t k = 0; k < cells.size(); ++k) {
                const uint32_t arrive = static_cast<uint32_t>(k) / rate * pd.stepTicks;
                plan.push_back({cells[k], arrive, arrive + def.setDelayTicks});
            }
        } else {
            // The shell down a face: the Fall cells that are skin, with the landing, set setDelayTicks after it.
            for (const glm::ivec3& c : flow.fall)
                if (IsSkin(cache, c)) plan.push_back({c, 0, def.setDelayTicks});
            // The pour grid from the Flow's landings, centred on the column under the seed.
            PourParams pp;
            pp.centre = glm::ivec3(s0.x, s0.y, s0.z);
            pp.sources = flow.landings;
            if (pp.sources.empty()) pp.sources.push_back(pp.centre);
            pp.reach = pd.reach;
            pp.climb = pd.climb;
            pp.fallMax = def.fallMax;
            pp.volume = pd.volume;
            pp.steps = pd.steps;
            pp.emitSteps = pd.emitSteps;
            pp.substeps = pd.substeps;
            pp.film = pd.film;
            pp.yieldHot = pd.yieldHot;
            pp.yieldSpan = pd.yieldSpan;
            pp.viscosity = pd.viscosity;
            pp.cool = pd.cool;
            pp.heatPour = pd.heatPour;
            pp.heatCrust = pd.heatCrust;
            const PourResult grid = RunPourGrid(cache, pp);
            out.stats.visits += grid.visits;
            const uint32_t runEnd = uint32_t{pd.steps} * pd.stepTicks;
            // A grid cell wins over a shell cell at the same place.
            std::sort(plan.begin(), plan.end(), [&](const Planned& a, const Planned& b) { return zyx(a.cell, b.cell); });
            plan.erase(std::unique(plan.begin(), plan.end(), [](const Planned& a, const Planned& b) { return a.cell == b.cell; }), plan.end());
            const size_t shell = plan.size();   // the sorted shell: the grid cells pushed after it are not searched
            for (const PourCell& g : grid.cells) {
                const uint32_t arrive = g.arriveStep * pd.stepTicks;
                const uint32_t set = g.core ? runEnd + pd.coreSetTicks : std::max(g.frozenStep * pd.stepTicks, arrive + pd.crustTicks);
                const auto end = plan.begin() + static_cast<std::ptrdiff_t>(shell);
                const auto at = std::lower_bound(plan.begin(), end, g.cell, [&](const Planned& a, const glm::ivec3& c) { return zyx(a.cell, c); });
                if (at != end && at->cell == g.cell) {
                    *at = Planned{g.cell, arrive, set};
                    continue;
                }
                plan.push_back({g.cell, arrive, set});
            }
            // At most fillCap, the earliest first.
            std::sort(plan.begin(), plan.end(), [&](const Planned& a, const Planned& b) {
                return a.arrive != b.arrive ? a.arrive < b.arrive : zyx(a.cell, b.cell);
            });
            if (plan.size() > def.fillCap) plan.resize(def.fillCap);
            for (const Planned& p : plan) cells.push_back(p.cell);
            if (!GuardCells(cells, kept)) return SpellRefusal::NearSpawn;
            if (kept.empty()) return SpellRefusal::Missed;
        }
        // Keep the planned cells the guard kept (both lists are in the same order).
        {
            std::vector<Planned> keptPlan;
            size_t k = 0;
            for (const Planned& p : plan)
                if (k < kept.size() && p.cell == kept[k]) {
                    keptPlan.push_back(p);
                    ++k;
                }
            plan = std::move(keptPlan);
        }
        out.stats.planned += static_cast<uint32_t>(plan.size());

        // The slag bands by arrival (one owner), each wave's Heat on what it touches.
        uint32_t lastArrive = 0, firstSet = std::numeric_limits<uint32_t>::max(), lastSet = 0;
        for (const Planned& p : plan) {
            lastArrive = std::max(lastArrive, p.arrive);
            firstSet = std::min(firstSet, p.set);
            lastSet = std::max(lastSet, p.set);
        }
        const int owner = NewOwner(0, def.expiryMap, def.lifetimeTicks, nullptr);
        const uint32_t waves = std::max<uint32_t>(1, pd.waves), waveWidth = lastArrive / waves + 1;
        const uint32_t flight = static_cast<uint32_t>(std::max(arcFlight, 0));
        for (uint32_t w = 0; w < waves; ++w) {
            std::vector<glm::ivec3> wave;
            uint32_t along = std::numeric_limits<uint32_t>::max();
            for (const Planned& p : plan)
                if (p.arrive / waveWidth == w) {
                    wave.push_back(p.cell);
                    along = std::min(along, p.arrive);
                }
            if (wave.empty()) continue;
            bands.push_back({MapCellsOp(def.fillMap, wave), along, 0, 0, owner});
            const std::vector<glm::ivec3> contact = ContactChangedBy(cache, wave, heatMap);
            if (contact.empty() || def.heatLifetimeTicks == 0) continue;
            const int heatOwner = NewOwner(1, voxel::Map_Cool, def.heatLifetimeTicks, nullptr, flight + along);
            timedOps.push_back({PlannedOp{MapCellsOp(voxel::Map_Heat, contact), heatOwner}, tRun + flight + along});
            out.stats.heated += static_cast<uint32_t>(contact.size());
            hotFor = std::max<uint32_t>(hotFor, along + def.heatLifetimeTicks);
            turns = true;
        }
        // The Set in groups by set tick, each at its latest cell's tick: a voxel carved meanwhile is air and stays air.
        const uint32_t groups = std::max<uint32_t>(1, pd.setGroups), groupWidth = (lastSet - firstSet) / groups + 1;
        for (uint32_t g = 0; g < groups; ++g) {
            std::vector<glm::ivec3> group;
            uint32_t tick = 0;
            for (const Planned& p : plan)
                if ((p.set - firstSet) / groupWidth == g) {
                    group.push_back(p.cell);
                    tick = std::max(tick, p.set);
                }
            if (!group.empty()) laterOps.emplace_back(MapCellsOp(voxel::Map_Set, group), tick);
        }
        splash = def.splashDamage > 0;
        slag = true;
        slagFor = lastSet;
        out.stats.chunksRead += cache.ChunksRead();
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanPitchfall(const glm::ivec3& s0, const glm::ivec3& normal, VoxelCache& cache) {
        const FlowResult flow = RunFlow(s0, normal);
        // Pitch: the Fall and Run cells that are skin (a carpet down the face and along the floor) and the pool,
        // lowest key first.
        std::vector<std::pair<FlowKey, glm::ivec3>> candidates;
        for (const glm::ivec3& c : flow.fall)
            if (IsSkin(cache, c)) candidates.emplace_back(FlowKeyOf(c, s0), c);
        for (const glm::ivec3& c : flow.run)
            if (IsSkin(cache, c)) candidates.emplace_back(FlowKeyOf(c, s0), c);
        for (const glm::ivec3& c : flow.front) candidates.emplace_back(FlowKeyOf(c, s0), c);
        std::vector<glm::ivec3> cells, kept;
        if (const SpellRefusal refusal = GuardPool(candidates, cells, kept); refusal != SpellRefusal::None) return refusal;
        PitchFill(kept);
        HeatContact(cache, cells);
        splash = def.splashDamage > 0;
        out.stats.chunksRead += cache.ChunksRead();
        return SpellRefusal::None;
    }

    SpellRefusal CastPlanner::PlanRuneTrap(const glm::ivec3& s0, VoxelCache& cache) {
        // Rune Trap: the fall phase from the hit's single seed gives the landing; the rune lies on its floor.
        glm::ivec3 landing = s0;
        uint32_t fell = 0;
        while (IsOpenId(cache.Get(landing - glm::ivec3(0, 1, 0)))) {
            if (++fell > def.fallMax) return SpellRefusal::Missed;
            landing.y -= 1;
        }
        out.stats.visits += fell + 1;
        out.stats.path = fell;
        out.stats.front = 1;
        const glm::ivec3 floor = landing - glm::ivec3(0, 1, 0);
        if (cache.Get(floor) == VoxelCache::kWallId) return SpellRefusal::Outside;
        out.stats.chunksRead += cache.ChunksRead();
        const voxel::ShapeQ shape = CylinderShape({16 * landing.x + 8, 16 * landing.y - 8 + def.zone.halfHeightQ, 16 * landing.z + 8}, def.zone.radiusQ, def.zone.halfHeightQ);
        zones.push_back({ZoneFrom(def.zone, shape), true, 0});
        zoneExtras.resize(zones.size());
        zoneExtras.back() = ZoneExtra{def.armTicks, true, floor};
        // One rune per caster: the old one ends now (a pending one before it starts).
        for (const Zone& z : simulation.Zones().All()) {
            const auto owner = ctx.zoneOwners.find(z.zoneId);
            if (owner == ctx.zoneOwners.end() || !owner->second.rune || owner->second.caster != cast.player || z.EndTick() <= tRun) continue;
            cancels.emplace_back(z.zoneId, std::max(tRun, z.startTick));
        }
        return SpellRefusal::None;
    }
}

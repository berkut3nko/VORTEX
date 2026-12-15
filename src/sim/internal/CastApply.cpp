module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.voxel;
import :cellset;
import :castplan;

// CastSpell's step 6 (magic.md "The cast pipeline"): what lands now is applied, the rest is scheduled, in the order
// the plan's lists were filled (cleanup.md R5: out of Cast.cpp).

namespace vortex::sim::castplan {

    void CastPlanner::Apply() {
        uint64_t opWork = 0;
        uint32_t bytes = kCastFxBytes + 2u + 12u * static_cast<uint32_t>(out.drawnPointsQ.size());
        // [spread-S2] An owner expires a lifetime after its last landing when that landing is at or after its due tick (a
        // Pitchfall lobbed far landed its pitch after its owner had expired, and nothing removed it), or always for a
        // pitch fill (spread.md "[spread-S2]: fire in a session", item 4).
        {
            std::vector<uint32_t> lastLand(owners.size(), 0);
            std::vector<bool> lands(owners.size(), false);
            const auto land = [&](int owner, uint32_t tick) {
                if (owner < 0 || static_cast<size_t>(owner) >= owners.size()) return;
                const size_t i = static_cast<size_t>(owner);
                lastLand[i] = lands[i] ? std::max(lastLand[i], tick) : tick;
                lands[i] = true;
            };
            for (const PlannedOp& planned : preOps) land(planned.owner, arrival);
            for (const PlannedOp& planned : nowOps) land(planned.owner, arrival);
            for (const auto& [planned, tick] : timedOps) land(planned.owner, tick);
            for (const PlannedBand& band : bands) land(band.owner, tRun + std::max(out.flightTicks + band.along, band.minTicks) + band.extra);
            for (size_t i = 0; i < owners.size(); ++i) {
                if (!lands[i] || i >= ownerLife.size()) continue;
                if (ownerFromLanding[i] || lastLand[i] >= owners[i].dueTick) owners[i].dueTick = std::max(owners[i].dueTick, lastLand[i] + ownerLife[i]);
            }
        }
        std::vector<uint32_t> ownerIds(owners.size(), 0);
        std::vector<bool> ownerMade(owners.size(), false);
        const auto ownerId = [&](int index) {
            const size_t i = static_cast<size_t>(index);
            if (!ownerMade[i]) {
                ownerIds[i] = ctx.registry.NewOwner(owners[i]);
                ownerMade[i] = true;
            }
            return ownerIds[i];
        };
        const auto scheduled = [&](ScheduledKind kind, uint32_t tick) {
            ScheduledAction a;
            a.tick = tick;
            a.kind = kind;
            a.spell = cast.spell;
            a.casterTeam = cast.team;
            a.caster = cast.player;
            return a;
        };
        if (cast.spell == kDash && cast.casterState != nullptr) out.dashStarted = StartDash(*cast.casterState, cast.dir);
        if (leap && cast.casterState != nullptr) out.dashStarted = StartLeap(*cast.casterState, cast.dir);
        // The per-player cap: a script (player 0) is no player.
        if (out.stats.planned > 0 && cast.player != 0) {
            for (AppliedOp& applied : ctx.registry.MakeRoom(simulation, cast.player, out.stats.planned)) {
                ctx.structure.QueueFromEdits(applied.edits, materials);
                opWork += OpWork(applied.op);
                bytes += static_cast<uint32_t>(OpWireBytes(applied.op));
                out.groups.push_back(GroupOf(std::move(applied)));
            }
        }
        const auto landOp = [&](PlannedOp& planned) {
            opWork += OpWork(planned.op);
            bytes += static_cast<uint32_t>(OpWireBytes(planned.op));
            if (arrival == tRun) {
                AppliedOp applied;
                applied.op = std::move(planned.op);
                applied.result = ApplyOp(world, applied.op, &applied.edits);
                if (planned.owner >= 0) ctx.registry.Record(ownerId(planned.owner), applied.edits, materials);
                ctx.structure.QueueFromEdits(applied.edits, materials);
                out.groups.push_back(GroupOf(std::move(applied)));
            } else {
                // A fill (a mask of conjured cells) is guarded again on its tick, as a band: never entomb who walked in.
                const bool fill = planned.op.kind == WorldOpKind::MapMask && planned.owner >= 0 && owners[static_cast<size_t>(planned.owner)].layer == 0;
                ScheduledAction a = scheduled(fill ? ScheduledKind::Band : ScheduledKind::Op, arrival);
                a.hasOwner = planned.owner >= 0;
                if (a.hasOwner) a.owner = ownerId(planned.owner);
                a.op = std::move(planned.op);
                Schedule(ctx, std::move(a));
            }
        };
        for (PlannedOp& planned : preOps) landOp(planned);
        for (const BlastSite& site : bores) {
            if (arrival == tRun) {
                // The bore's island search and load check run now, as a blast's, on the cast's work.
                BlastResult carved = Blast(simulation, site);
                const CastWork w = CastWorkOf(carved);
                out.work.search += w.search;
                out.work.neck += w.neck;
                opWork += w.ops;
                for (const AppliedOp& applied : carved.ops) bytes += static_cast<uint32_t>(OpWireBytes(applied.op));
                out.stats.released += static_cast<uint32_t>(
                    std::count_if(carved.ops.begin(), carved.ops.end(), [](const AppliedOp& a) { return a.op.kind == WorldOpKind::Detach; }));
                out.groups.push_back(std::move(carved));
            } else {
                // On arrival: its search is not known now and is paid from the structure credit then, as a blow's.
                ScheduledAction a = scheduled(ScheduledKind::Bore, arrival);
                a.site = site;
                opWork += OpWork(site.carve);
                bytes += static_cast<uint32_t>(OpWireBytes(site.carve));
                Schedule(ctx, std::move(a));
            }
        }
        for (PlannedOp& planned : nowOps) landOp(planned);
        for (auto& [op, delay] : laterOps) {
            ScheduledAction a = scheduled(ScheduledKind::Op, arrival + delay);
            a.hasOwner = false;
            opWork += OpWork(op);
            bytes += static_cast<uint32_t>(OpWireBytes(op));
            a.op = std::move(op);
            Schedule(ctx, std::move(a));
        }
        for (auto& [planned, tick] : timedOps) {
            ScheduledAction a = scheduled(ScheduledKind::Op, tick);
            a.hasOwner = planned.owner >= 0;
            if (a.hasOwner) a.owner = ownerId(planned.owner);
            opWork += OpWork(planned.op);
            bytes += static_cast<uint32_t>(OpWireBytes(planned.op));
            a.op = std::move(planned.op);
            Schedule(ctx, std::move(a));
        }
        if (!sweepSteps.empty()) {
            const uint32_t sweepId = ctx.nextSweepId == 0 ? 1u : ctx.nextSweepId;
            ctx.nextSweepId = sweepId + 1;
            for (size_t i = 0; i < sweepSteps.size(); ++i) {
                ScheduledAction a = scheduled(ScheduledKind::Sweep, sweepSteps[i].tick);
                a.op.shape = sweepSteps[i].slab;
                a.damage = def.scorchDamage;
                a.sweep = sweepId;
                a.belowQ = table.metreQ;
                a.lastStep = i + 1 == sweepSteps.size();
                Schedule(ctx, std::move(a));
            }
        }
        if (slag) ctx.hotUntil = std::max(ctx.hotUntil, arrival + std::max<uint32_t>(slagFor, def.setDelayTicks) + 1u);
        if (splash) {
            ScheduledAction a = scheduled(ScheduledKind::Splash, arrival);
            a.op.sphere = voxel::SphereQ{out.hitQ, def.splashRadiusQ};
            a.damage = def.splashDamage;
            a.burnTicks = def.burnTicks;   // the Fireball's; Molten Pour and Pitchfall have none
            Schedule(ctx, std::move(a));
        }
        for (PlannedBand& band : bands) {
            ScheduledAction a = scheduled(ScheduledKind::Band, tRun + std::max(out.flightTicks + band.along, band.minTicks) + band.extra);
            a.owner = ownerId(band.owner);
            a.op = std::move(band.op);
            opWork += OpWork(a.op);
            bytes += static_cast<uint32_t>(OpWireBytes(a.op));
            Schedule(ctx, std::move(a));
        }
        if (blow) {
            ScheduledAction a = scheduled(ScheduledKind::Blow, blowOnArrival ? arrival : tZ);
            a.op = blowOp;
            a.hasHitVoxel = blowHasVoxel;
            a.hitVoxel = blowVoxel;
            opWork += OpWork(a.op);
            bytes += static_cast<uint32_t>(OpWireBytes(a.op));
            Schedule(ctx, std::move(a));
        }
        uint64_t shatterWork = 0;
        if (shatter) {
            // Charged at its cap now: the flood itself runs at T_z on the voxels of that tick.
            ScheduledAction a = scheduled(ScheduledKind::Shatter, std::max(tZ, tRun + shatterAfter));
            a.op.sphere = shatterSphere;
            glm::ivec3 lo, hi;
            voxel::SphereVoxelBounds(shatterSphere, lo, hi);
            const glm::ivec3 chunks = glm::max(voxel::VoxelToChunk(hi - glm::ivec3(1)) - voxel::VoxelToChunk(lo) + glm::ivec3(1), glm::ivec3(0));
            shatterWork = uint64_t{def.shatterVisitCap} * kPropagateVisitWork +
                          static_cast<uint64_t>(chunks.x) * static_cast<uint64_t>(chunks.y) * static_cast<uint64_t>(chunks.z) * kColdChunkGraphWork;
            opWork += kOpWork;
            Schedule(ctx, std::move(a));
        }
        for (const auto& [id, endTick] : cancels) {
            simulation.Zones().Cancel(id, endTick);
            out.zonesCancelled.emplace_back(id, endTick);
            bytes += kZoneCancelBytes;
        }
        for (size_t i = 0; i < zones.size(); ++i) {
            PlannedZone& pz = zones[i];
            pz.zone.zoneId = TakeZoneId(ctx, simulation.Zones());
            if (pz.zone.zoneId == 0 || !simulation.Zones().Insert(pz.zone)) continue;
            ctx.zoneOwners[pz.zone.zoneId] =
                ZoneOwner{cast.team, cast.player, pz.dispellable, zoneExtras[i].rune, zoneExtras[i].runeFloor, cast.chargePermille, zoneExtras[i].peaks};
            out.zonesStarted.push_back(pz.zone);
            bytes += ZoneStartBytes(pz.zone);
            ScheduledAction a = scheduled(ScheduledKind::ZoneTick, pz.zone.startTick);
            a.zoneId = pz.zone.zoneId;
            a.damage = pz.damage;
            Schedule(ctx, std::move(a));
        }
        if (hasScorch) {
            ScheduledAction a = scheduled(ScheduledKind::Scorch, scorchAtZone ? tZ : arrival);
            a.op.shape = scorchShape;
            a.damage = def.scorchDamage;
            Schedule(ctx, std::move(a));
        }
        out.damage.insert(out.damage.end(), goblinDirect.begin(), goblinDirect.end());
        if (def.burnTicks > 0)   // [foe-1] a bore's goblins burn as its players do
            for (const SpellDamage& d : goblinDirect) ctx.goblinBurning[d.goblin] = Burning{arrival + def.burnTicks, cast.player, cast.team, cast.spell};
        if (arrival == tRun) {
            out.damage.insert(out.damage.end(), direct.begin(), direct.end());
            if (def.burnTicks > 0)
                for (const SpellDamage& d : direct) ctx.burning[d.player] = Burning{tRun + def.burnTicks, cast.player, cast.team, cast.spell};
        } else {
            for (const SpellDamage& d : direct) {
                ScheduledAction a = scheduled(ScheduledKind::Hit, arrival);
                a.target = d.player;
                a.damage = d.amount;
                Schedule(ctx, std::move(a));
            }
        }

        const size_t later = (arrival != tRun ? bores.size() + nowOps.size() + preOps.size() : 0u) + laterOps.size();
        out.stats.ops = static_cast<uint32_t>(out.groups.size() + later + bands.size() + timedOps.size() + (blow ? 1u : 0u) + (shatter ? 1u : 0u));
        out.stats.bytes = bytes;
        out.work.search += uint64_t{out.stats.visits} * kPropagateVisitWork + uint64_t{out.stats.chunksRead} * kColdChunkGraphWork +
                           boreSliceWork + shatterWork;
        out.work.ops = opWork;
    }
}

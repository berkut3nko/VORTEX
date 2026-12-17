module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import :server_impl;

// Server::Impl: the cast queue, aimed and resolved through vortex.sim:rules (docs/design/rules.md "File map"). [wp-6]
namespace vortex::net {
    using namespace detail;

    void Server::Impl::CaptureCast(Peer& p, const sim::PlayerInput& input, const sim::PlayerState& at, bool late) {
        const sim::PlayerTuning& t = settings.player;
        // [wp-7] fight.md "Rules": dead -> Dead; no charge -> NoCharge (Countdown, Live and Ended; the warmup's
        // casts are free). A charge is spent at capture and never refunded.
        if (RefuseDeadCast(p, input.tick)) return;
        if (Fighting() && fight.round.phase != sim::RoundPhase::Warmup && !sim::SpendCharge(fight.fighters[p.slot], Rules(), Tick())) {
            ++stats.castsRefusedNoCharge;
            p.player->lastCastTick = input.tick;
            p.player->castRejected = CastRejection::NoCharge;
            return;
        }
        if (!Fighting() && Rules().pvp) fight.fighters[p.slot].protectedUntil = 0;   // as a charge would (fight.md "Open-world PvP")
        QueuedCast q;
        q.ray = true;
        q.request.player = static_cast<uint8_t>(p.slot + 1);
        q.request.slot = sim::ActionSlot::Blast;
        q.request.inputTick = input.tick;
        q.request.eye = glm::dvec3(at.position) + glm::dvec3(0.0, static_cast<double>(t.eyeHeight), 0.0);
        q.request.dir = sim::LookDirection(input.yaw, input.pitch);
        q.power = voxel::QuantizePower(t.castPower);
        q.queuedTick = Tick();
        q.player = static_cast<uint8_t>(p.slot + 1);
        ++stats.castsFromInputs;
        stats.castsFromLateInputs += late ? 1u : 0u;
        ++stats.castsQueued;
        p.player->lastCastTick = input.tick;
        p.player->castRejected = CastRejection::None;
        zone->queue.push_back(q);
    }

    void Server::Impl::RejectCast(Peer& p, uint32_t inputTick) {
        ++stats.castsOnCooldown;
        p.player->lastCastTick = inputTick;
        p.player->castRejected = CastRejection::Cooldown;
    }

    bool Server::Impl::Queue(const voxel::SphereQ& sphere, uint16_t power, uint8_t player, bool foe) {
        ++stats.castsQueued;
        if (!sim::CastFitsRegion(region, zone->simulation->World(), sphere, MovingWindow())) {
            ++stats.castsRejected;
            return false;
        }
        QueuedCast q;
        q.sphere = sphere;
        q.power = power;
        q.queuedTick = Tick();
        q.player = player;
        q.foe = foe;
        zone->queue.push_back(q);
        return true;
    }

    bool Server::Impl::ResolveRay(QueuedCast& q) {
        if (zoneSet.editStoreFull) {
            // [world-2b2] The edit store is over its cap: no new edits (open-world.md "The edit store").
            ++stats.castsRejected;
            MarkRejected(q, CastRejection::Outside);
            return false;
        }
        std::optional<CastleScope> castle;   // [castle-8] as in RunCast
        if (CastleCaster(q.player)) castle.emplace(*this);
        sim::ActionAim aim;
        // The living enemies' capsules take a cast in a fight (review of [wp-7]) and under `pvp`; a sandbox's rays pass players.
        const std::vector<sim::PlayerView> views = (Fighting() || Rules().pvp) && q.request.player != 0 ? PlayerViews() : std::vector<sim::PlayerView>{};
        const sim::ActionRefusal why = sim::AimAction(*zone->simulation, q.request, aimRules, aim, views);
        if (aim.atBody) ++stats.castsAtBodies;        // as before: counted when a body took it, even if then Outside
        if (why == sim::ActionRefusal::Missed) {
            ++stats.castsMissed;
            CutRopesOnMissedRay(q.request);   // [mech-2] a cast into the sky still cuts the ropes on its ray
        }
        if (why == sim::ActionRefusal::Outside) ++stats.castsRejected;
        // [castle-8] The dome guard: nobody shapes the castle from outside the dome (castle-siege.md "Entry").
        if (why == sim::ActionRefusal::None && castleEvent.world) {
            const double vs = static_cast<double>(zone->simulation->World().VoxelSize());
            const glm::dvec3 centre = glm::dvec3(aim.sphere.center) * (vs / 16.0);
            if (DomeGuardRefuses(q.player, centre, static_cast<double>(aim.sphere.radius) * (vs / 16.0))) {
                ++stats.castsRejected;
                MarkRejected(q, CastRejection::Outside);
                return false;
            }
        }
        // [castle-6] The held castle box (castle-siege.md "Phases"): a blast whose point is inside it is refused Held.
        if (why == sim::ActionRefusal::None && q.player != 0 && CastleHeld(static_cast<uint8_t>(q.player - 1), glm::vec3(aim.point))) {
            ++stats.castsRejected;
            MarkRejected(q, CastRejection::Held);
            return false;
        }
        if (why == sim::ActionRefusal::None) {
            q.sphere = aim.sphere;
            q.body = aim.atBody ? aim.body : scene::kNoEntity;
            return true;
        }
        MarkRejected(q, RejectionOf(why));
        return false;
    }

    void Server::Impl::LateCast(Peer& p, const sim::PlayerInput& in, uint32_t now) {
        if (!LateTake(p, in, now)) return;
        const sim::PlayerState* at = p.player->StateAt(in.tick);
        CaptureCast(p, in, at != nullptr ? *at : p.player->state, true);
    }

    bool Server::Impl::LateTake(Peer& p, const sim::PlayerInput& in, uint32_t now) {
        Player& pl = *p.player;
        const sim::PlayerState* at = pl.StateAt(in.tick);
        const uint8_t cooldownThen = at != nullptr ? at->cooldownTicks : pl.state.cooldownTicks;
        if (cooldownThen > 0 || pl.state.cooldownTicks > 0) {
            RejectCast(p, in.tick);
            return false;
        }
        const uint32_t elapsed = now - 1 - in.tick;   // ticks simulated after the input's tick
        const uint32_t full = settings.player.castCooldownTicks;
        pl.state.cooldownTicks = static_cast<uint8_t>(full > elapsed ? full - elapsed : 0u);
        // The kept states of the ticks since then get the cooldown they would have had, so that a
        // later late edge in the same stream is judged as its client predicted it (review of
        // stage 5: they still said 0, and a second edge a few ticks later was taken).
        // (StepPlayer counts down before it takes a cast: after tick in.tick + j the cooldown is full - j.)
        for (uint32_t k = std::max(in.tick, now > kStateHistory ? now - kStateHistory : 0u); k < now; ++k)
            if (sim::PlayerState* kept = pl.StateAt(k))
                kept->cooldownTicks = static_cast<uint8_t>(full > k - in.tick ? full - (k - in.tick) : 0u);
        return true;
    }

    void Server::Impl::RunCast(const QueuedCast& q, bool overdue) {
        // [castle-8] A member in the dome casts under the event's rules (its damage, its views).
        std::optional<CastleScope> castle;
        if (CastleCaster(q.player)) castle.emplace(*this);
        const uint32_t tick = Tick();
        const uint32_t firstOpSeq = LastOpSeq() + 1;
        // Wall time is logged only (shred.md R5): nothing below reads it to schedule.
        const auto start = std::chrono::steady_clock::now();
        sim::ActionAim aim;
        aim.hit = true;
        aim.sphere = q.sphere;
        aim.power = q.power;
        if (q.body != scene::kNoEntity && zone->simulation->Scene().IsValid(q.body)) {
            aim.atBody = true;
            aim.body = q.body;
        }
        // [wp-7] Blast damage while a fight's round is Live (fight.md "Damage"); the views are taken now.
        // Under `pvp` in the open world (fight.md "Open-world PvP") a player's blast hurts with the fight modes' rule.
        const bool open = !Fighting() && Rules().pvp;
        const bool hurts = (open || (Fighting() && fight.round.phase == sim::RoundPhase::Live)) && q.request.player != 0;
        const std::vector<sim::PlayerView> views = hurts ? PlayerViews() : std::vector<sim::PlayerView>{};
        const sim::BlastDamageRule rule = !hurts ? sim::BlastDamageRule{} : open ? sim::FightRules{}.blast : Rules().blast;
        const sim::RulesContext context{settings.player, views, tick, rule, RopeLead()};
        sim::ActionOutcome outcome = sim::ResolveAction(*zone->simulation, context, q.request, aim);
        const sim::BlastResult& r = outcome.blasts.front();
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        CastRecord rec;
        rec.player = q.player;
        rec.queuedTick = q.queuedTick;
        rec.tick = tick;
        rec.sphere = q.sphere;
        rec.power = q.power;
        rec.firstOpSeq = firstOpSeq;
        rec.overdue = overdue;
        rec.seconds = seconds;
        rec.searchErrors = r.search.islandBoxUnloaded + r.search.attachedByUnloaded + r.search.neckUnloaded;
        // A fixed window holds every flood box (sim::CastFitsRegion); a moving sim zone's loading strip may not, and the search
        // then freed nothing there (EmitGroup).
        if (rec.searchErrors > 0) {
            if (Zoned()) ++stats.searchesNotLoaded;
            else Fail("an island search met a chunk that is not loaded (the window must hold every flood box)");
        }
        const int64_t creditBefore = eventCredit;
        // An op refused whole (a chunk not loaded) is not sent; any other the server could not run in full ends the session.
        for (const sim::AppliedOp& applied : r.ops) {
            if (failed) break;
            if (!CheckOp(applied.result, &applied.op)) {
                if (failed) break;
                continue;
            }
            EmitOp(applied.op, applied.result);
            ++rec.opCount;
        }
        // [mech-1] The releases it made come before its object events (a client never re-makes a held copy).
        if (!failed) EmitHoldChanges(r.holdChanges);
        // The objects it changed or made, and every despawn it caused (stage 6).
        EmitObjectEvents(r);
        // [mech-1] Then its mechanism changes (a Freed move after its model).
        if (!failed) EmitMechanismChanges(r.mechanismChanges);
        // [mech-2] Then the ropes its ray passed or its sphere reached (a cut chain's jam after its cut).
        if (!failed) EmitRopeCuts(outcome.ropeCuts);
        // Then its damage, in the outcome's order (fight.md "Damage": the one entry, DealDamage).
        if (!failed)
            for (const sim::DamageEvent& d : outcome.damage) DealDamage(d);
        // [chr-3] Then the goblins it hurt (characters.md "Goblins"), through DealDamage too.
        if (!failed && !q.foe) GoblinBlast(q.request, q.sphere);
        CompassMechanismHits(r);   // [castle-7] a hit on a gate's mechanism marks the gate
        rec.eventBytes = static_cast<uint32_t>(creditBefore - eventCredit);
        rec.work = sim::CastWorkOf(r);
        rec.islands = r.IslandCount();
        rec.crumbs = r.crumbs;
        rec.facePieces = r.search.facePieces;
        rec.neckPieces = r.search.neckPieces;
        rec.neckCrumbs = r.search.neckCrumbs;
        rec.inBoxIslands = rec.islands - std::min(rec.islands, rec.facePieces + rec.neckPieces);
        const uint64_t work = rec.work.Total();
        castCredit -= static_cast<int64_t>(work);
        ++stats.castsRun;
        stats.castsOverdue += overdue ? 1u : 0u;
        stats.castWork += work;
        stats.maxCastWork = std::max(stats.maxCastWork, work);
        stats.searchErrors += rec.searchErrors;
        stats.castSeconds += seconds;
        stats.maxCastSeconds = std::max(stats.maxCastSeconds, seconds);
        if (work >= 1000) {
            const double per10k = seconds * 1000.0 * 10000.0 / static_cast<double>(work);
            stats.maxCastMsPer10k = std::max(stats.maxCastMsPer10k, per10k);
            ++stats.castCostHistogram[std::min<size_t>(static_cast<size_t>(per10k * 10.0), stats.castCostHistogram.size() - 1)];
        }
        stats.islands += rec.islands;
        stats.crumbs += rec.crumbs;
        stats.inBoxIslands += rec.inBoxIslands;
        stats.facePieces += rec.facePieces;
        stats.neckPieces += rec.neckPieces;
        const uint32_t delay = tick - q.queuedTick;
        ++stats.castDelay[std::min<uint32_t>(delay, 7)];
        stats.maxCastDelay = std::max(stats.maxCastDelay, delay);
        if (overdue)
            Log::Warn("Server: a cast waited {} ticks and ran past the budgets (work credit {}, event credit {} bytes)", delay,
                      castCredit + static_cast<int64_t>(work), creditBefore);
        casts.push_back(std::move(rec));
        while (casts.size() > settings.castRecordLimit) casts.pop_front();
    }

    void Server::Impl::RefillCredits() {
        const int64_t perTick = static_cast<int64_t>(settings.castWorkPerTick);
        const int64_t maxWait = static_cast<int64_t>(settings.maxCastWaitTicks);
        // Credit is never banked beyond one tick; debt (a cast larger than a tick) carries over,
        // bounded so that a long overload cannot stall the queue for longer than the wait limit.
        castCredit = std::clamp(castCredit + perTick, -perTick * maxWait, perTick);
        eventCredit = std::clamp(eventCredit + static_cast<int64_t>(settings.eventBytesPerTick),
                                 -static_cast<int64_t>(settings.eventBurstBytes), static_cast<int64_t>(settings.eventBurstBytes));
        // The entity budget: debt (an event larger than the credit) carries over, bounded.
        const int64_t entityBurst = static_cast<int64_t>(settings.entityEventBurstBytes);
        entityCredit = std::clamp(entityCredit + static_cast<int64_t>(settings.entityEventBytesPerTick), -8 * entityBurst, entityBurst);
    }

    void Server::Impl::RunCasts() {
        // [world-2b] Every sim zone's queue draws on the one budget, refilled once per tick (RefillCredits).
        const int64_t maxWait = static_cast<int64_t>(settings.maxCastWaitTicks);
        const int64_t entityBurst = static_cast<int64_t>(settings.entityEventBurstBytes);
        bool waitedForWork = false, waitedForBytes = false;
        while (!zone->queue.empty() && !failed) {
            QueuedCast q = zone->queue.front();
            const bool overdue = static_cast<int64_t>(Tick() - q.queuedTick) >= maxWait;
            if (!overdue && castCredit <= 0) {
                waitedForWork = true;
                break;
            }
            if (!overdue && eventCredit <= 0) {
                waitedForBytes = true;
                break;
            }
            zone->queue.pop_front();
            castleEvent.opCaster = q.player;   // [castle-7] the compass's breach goes to its opener's side too
            if (q.spell) {
                // [mag-2] A spell: sim::CastSpell plans and applies it on the world as the casts before it left it.
                zone->simulation->Replication().refuseNewPieces = entityCredit <= 0;
                RunSpell(q, overdue && (castCredit <= 0 || eventCredit <= 0));
                zone->simulation->Replication().refuseNewPieces = false;
                continue;
            }
            // A player's ray is cast now, when the cast runs, on the world as the casts before it
            // left it; one that casts nothing costs nothing and the next cast is looked at.
            if (q.ray && !ResolveRay(q)) continue;
            // [mech-1] At the entity budget's floor a cast at a mechanism is dropped (its model would have to go).
            if (q.body != scene::kNoEntity && zone->simulation->Scene().TryGet<scene::Mechanism>(q.body) && entityCredit <= -8 * entityBurst) {
                ++stats.mechanismHitsSkipped;
                continue;
            }
            // No new server body while the entity budget is spent: its pieces are client rubble.
            zone->simulation->Replication().refuseNewPieces = entityCredit <= 0;
            RunCast(q, overdue && (castCredit <= 0 || eventCredit <= 0));
            zone->simulation->Replication().refuseNewPieces = false;
        }
        castleEvent.opCaster = 0;
        stats.ticksWaitedForWork += waitedForWork ? 1u : 0u;
        stats.ticksWaitedForBytes += waitedForBytes ? 1u : 0u;
    }
}

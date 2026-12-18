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
#include <format>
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

// Server::Impl: spells - capture, the run in the cast queue, the follow-ups, zones with the lead, and the owner block's
// magic state (docs/design/magic.md "The cast pipeline", "Where every effect lives"). Every damage goes through
// DealDamage; every terrain operation through EmitOp.
namespace vortex::net {
    using namespace detail;

    namespace {
        glm::ivec3 ToQ(const glm::dvec3& metres, double voxelSize) {
            const glm::dvec3 q = metres * (16.0 / voxelSize);
            return {static_cast<int32_t>(std::llround(q.x)), static_cast<int32_t>(std::llround(q.y)), static_cast<int32_t>(std::llround(q.z))};
        }
    }

    void Server::Impl::StartMagic() {
        spellTable = sim::BuildSpellTable(zone->simulation->World().VoxelSize());
        InitCastContext();
    }

    void Server::Impl::InitCastContext() {
        const voxel::World& w = zone->simulation->World();
        zone->castContext = sim::CastContext{};
        zone->castContext.tuning = settings.player;
        zone->castContext.maxZones = std::min<uint32_t>(settings.maxZones, kMaxBaselineZones);
        zone->castContext.maxZonesPerPlayer = settings.maxZonesPerPlayer;
        // The operators stop at the play bounds (whole chunks) over the window's rows: every flood box stays inside the
        // server's window (play bounds + kServerWindowMarginChunks).
        const int32_t rowMin = w.WindowMinChunk().y * voxel::kChunkSize;
        const int32_t rowMax = (w.WindowMinChunk().y + w.WindowSize().y) * voxel::kChunkSize;
        zone->castContext.walls.min = {region.playMinChunk.x * voxel::kChunkSize, rowMin, region.playMinChunk.y * voxel::kChunkSize};
        zone->castContext.walls.max = {region.playMaxChunk.x * voxel::kChunkSize, rowMax, region.playMaxChunk.y * voxel::kChunkSize};
        if (Fighting()) {
            std::vector<std::pair<sim::TeamId, glm::dvec3>> spawns;
            for (sim::TeamId t = 1; t <= sim::kTeamCount; ++t) {
                const glm::vec2 at = Rules().teamSpawns[t - 1];
                spawns.emplace_back(t, glm::dvec3(at.x, 0.0, at.y));
            }
            zone->castContext.spawns = sim::SpawnAreasOf(spawns, w);
        }
        // No fire lights in any team's spawn area (fire is nobody's: every spawn is an enemy one to it).
        zone->spread.noFire.clear();
        for (const sim::SpawnArea& a : zone->castContext.spawns) zone->spread.noFire.emplace_back(a.min, a.max);
    }

    bool Server::Impl::SpellAllowed(const Peer& p, const sim::PlayerInput& input, uint32_t tick) const {
        if (NotAliveAt(p.slot, tick)) return false;
        sim::SpellCast cast;
        cast.player = static_cast<uint8_t>(p.slot + 1);
        cast.spell = input.spell;
        if (sim::CheckCapture(zone->castContext, spellTable, cast, tick, Tick()) != sim::SpellRefusal::None) return false;
        // The mana for the tap's cost (a Dash is a tap): the run charges it, and a moved caster must be able to pay.
        sim::CasterState c;
        if (const auto it = zone->castContext.casters.find(cast.player); it != zone->castContext.casters.end()) c = it->second;
        return sim::ManaAt(spellTable, c, tick) >= sim::SpellManaCost(spellTable, input.spell, sim::SpellGesture{});
    }

    void Server::Impl::CaptureSpell(Peer& p, const sim::PlayerInput& input, const sim::PlayerState& at, uint8_t chargeTicks, bool moveStarted) {
        Player& pl = *p.player;
        if (input.spell < 16) pl.spellElement = static_cast<uint8_t>(sim::ElementOf(input.spell));
        const auto reject = [&](CastRejection why) {
            ++stats.spellsRefused;
            pl.lastCastTick = input.tick;
            pl.castRejected = why;
        };
        // Dead, then the capture checks (the gap); spells cost no charge, their mana is charged when they run.
        if (RefuseDeadCast(p, input.tick)) {
            ++stats.spellsRefused;
            return;
        }
        sim::SpellCast cast;
        cast.player = static_cast<uint8_t>(p.slot + 1);
        cast.team = fight.fighters[p.slot].team;
        cast.spell = input.spell;
        cast.inputTick = input.tick;
        // [foe-1] The gap at the input's tick, the cast rate at the server's (a burst of late inputs is captured at that rate).
        if (const sim::SpellRefusal why = sim::CheckCapture(zone->castContext, spellTable, cast, input.tick, Tick()); why != sim::SpellRefusal::None)
            return reject(RejectionOf(why));
        sim::TakeCapture(zone->castContext, spellTable, cast, input.tick, Tick());
        // A spell ends the spawn protection where a charge would have (sim::SpendCharge).
        if (CastEndsProtection()) fight.fighters[p.slot].protectedUntil = 0;
        QueuedCast q;
        if (const auto g = pl.gestures.find(input.tick); g != pl.gestures.end()) {
            q.hasGesture = true;
            q.gesture = std::move(g->second);
            pl.gestures.erase(g);
        }
        q.spell = true;
        q.chargeTicks = chargeTicks;
        q.moveStarted = moveStarted;
        q.team = cast.team;
        q.request.player = cast.player;
        q.request.inputTick = input.tick;
        q.request.eye = glm::dvec3(at.position) + glm::dvec3(0.0, static_cast<double>(settings.player.eyeHeight), 0.0);
        q.request.dir = sim::LookDirection(input.yaw, input.pitch);
        q.request.spell = input.spell;
        q.queuedTick = Tick();
        q.player = cast.player;
        pl.lastCastTick = input.tick;
        pl.castRejected = CastRejection::None;
        zone->queue.push_back(q);
    }

    void Server::Impl::CaptureStream(Peer& p, const sim::PlayerInput& input, const sim::PlayerState& at) {
        Player& pl = *p.player;
        if (CastEndsProtection()) fight.fighters[p.slot].protectedUntil = 0;
        QueuedCast q;
        q.spell = true;
        q.stream = true;
        q.team = fight.fighters[p.slot].team;
        q.request.player = static_cast<uint8_t>(p.slot + 1);
        q.request.inputTick = input.tick;
        q.request.eye = glm::dvec3(at.position) + glm::dvec3(0.0, static_cast<double>(settings.player.eyeHeight), 0.0);
        q.request.dir = sim::LookDirection(input.yaw, input.pitch);
        q.request.spell = input.spell;
        q.queuedTick = Tick();
        q.player = q.request.player;
        pl.lastCastTick = input.tick;
        zone->queue.push_back(q);
    }

    void Server::Impl::LateSpell(Peer& p, const sim::PlayerInput& in, uint32_t now) {
        Player& pl = *p.player;
        // A spell takes no cast cooldown: the capture judges the gap at the input's tick.
        const bool allowed = SpellAllowed(p, in, in.tick);
        const sim::PlayerState* at = pl.StateAt(in.tick);
        // The charge: the Charge ticks counted up to the tick before the Spell edge's (the repeats of its held input).
        const sim::PlayerState* before = in.tick > 0 ? pl.StateAt(in.tick - 1) : nullptr;
        // Its client moved from the input's tick on: the move starts now, less the ticks it has run there (after the capture,
        // which reads the state at the input's tick; a probe tells the capture whether it starts).
        sim::PlayerState probe = pl.state;
        const bool moves = allowed && sim::StartSpellMove(probe, in.spell, sim::LookDirection(in.yaw, in.pitch));
        CaptureSpell(p, in, at != nullptr ? *at : pl.state, before != nullptr ? before->spellCharge : pl.state.spellCharge, moves);
        if (moves && sim::StartSpellMove(pl.state, in.spell, sim::LookDirection(in.yaw, in.pitch))) {
            const uint32_t ran = now - in.tick;
            pl.state.dashLeft = static_cast<uint8_t>(pl.state.dashLeft > ran ? pl.state.dashLeft - ran : 0u);
        }
    }

    std::vector<sim::SpellTarget> Server::Impl::SpellTargets() {
        std::vector<sim::SpellTarget> targets;
        ForEachPlayerBySlot([&](const Peer& p) {
            const sim::FighterState& f = fight.fighters[p.slot];
            if (f.spawned && !f.dead) targets.push_back({static_cast<uint8_t>(p.slot + 1), f.team, p.player->state.position, SpellParty(p.slot)});
        });
        return targets;
    }

    uint8_t Server::Impl::SpellParty(uint8_t slot) const {
        if (BossAllies(slot, slot)) return 0xFF;   // the players of the dragon's fight are one party to the spells
        const sim::Party* party = parties.PartyOf(slot);
        return party != nullptr && party->Leader() != sim::kNoSlot ? static_cast<uint8_t>(party->Leader() + 1) : uint8_t{0};
    }

    std::vector<sim::SpellStopper> Server::Impl::SpellStoppers() const {
        std::vector<sim::SpellStopper> out;
        if (goblinsOn) out = sim::GoblinStoppers(goblins, goblinRules);   // [foe-1] the chief's larger capsule
        if (gangOn && gangGrounded) {   // [foe-3] the gang stops spells as the goblins do
            const std::vector<sim::SpellStopper> more = sim::GoblinStoppers(gang, goblinRules);
            out.insert(out.end(), more.begin(), more.end());
        }
        const std::vector<sim::SpellStopper> dragon = BossVolumes();
        out.insert(out.end(), dragon.begin(), dragon.end());
        return out;
    }

    uint8_t Server::Impl::RemoteChargeOf(const Player& pl) {
        if ((pl.state.status & sim::PlayerStatus_Charging) == 0) return 0;
        return std::max<uint8_t>(pl.state.spellCharge, 1);
    }

    uint32_t Server::Impl::EmitGroup(const sim::BlastResult& r, bool unloadedSearchOk) {
        // A search that met a chunk not loaded in this sim zone (its loading strip) freed nothing there: the server's own
        // world decided it, and the clients apply only what is sent (the sim logs it). A landing at the window's edge
        // (unloadedSearchOk) is the same. A fixed window holds every flood box (sim::CastFitsRegion): there it is a
        // broken session.
        if (r.search.islandBoxUnloaded + r.search.attachedByUnloaded + r.search.neckUnloaded > 0) {
            if (Zoned() || unloadedSearchOk) ++stats.searchesNotLoaded;
            else Fail("an island search met a chunk that is not loaded (the window must hold every flood box)");
        }
        uint32_t emitted = 0;
        for (const sim::AppliedOp& applied : r.ops) {
            if (failed) break;
            if (!CheckOp(applied.result, &applied.op)) {
                if (failed) break;
                continue;   // refused whole: nothing changed, nothing is sent
            }
            EmitOp(applied.op, applied.result);
            ++emitted;
        }
        if (!failed) EmitHoldChanges(r.holdChanges);
        EmitObjectEvents(r);
        if (!failed) EmitMechanismChanges(r.mechanismChanges);
        return emitted;
    }

    void Server::Impl::RunSpell(const QueuedCast& q, bool overdue) {
        // [castle-8] A member in the dome casts under the event's rules (the held box, its damage), as in RunCast.
        std::optional<CastleScope> castle;
        if (CastleCaster(q.player)) castle.emplace(*this);
        sim::SpellCast cast;
        cast.player = q.request.player;
        cast.team = q.team;
        cast.spell = q.request.spell;
        cast.inputTick = q.request.inputTick;
        cast.eye = q.request.eye;
        cast.dir = q.request.dir;
        // The caster's own move (a Dash) started at its Spell edge inside StepPlayer: never a second time here.
        cast.casterState = nullptr;
        if (q.hasGesture) {
            cast.gesture = q.gesture;
        } else if (Peer* p = PeerOfSlot(q.player); p != nullptr) {
            // A gesture that arrived after its Spell edge was captured.
            if (const auto g = p->player->gestures.find(q.request.inputTick); g != p->player->gestures.end()) {
                cast.gesture = std::move(g->second);
                p->player->gestures.erase(g);
            }
        }
        // A Dash or a Meteor Leap moved its caster at its Spell edge (StepPlayer or LateSpell, after SpellAllowed found the
        // mana): a run refused later (Outside at the map's or the zone's edge, the dome guard, a full edit store, an arc with
        // no ground) still costs that mana, or such a move is free there. A move that never started costs nothing.
        const auto chargeRefusedMove = [&] {
            if (!q.moveStarted || q.player == 0) return;
            const auto it = zone->castContext.casters.find(q.player);
            if (it == zone->castContext.casters.end()) return;
            sim::CasterState& c = it->second;
            const uint32_t cost = sim::SpellManaCost(spellTable, cast.spell, sim::SpellGesture{});
            const uint16_t have = sim::ManaAt(spellTable, c, Tick());
            c.mana = static_cast<uint16_t>(have > cost ? have - cost : 0u);
            c.manaTick = Tick();
            ++stats.refusedMovesCharged;
        };
        if (zoneSet.editStoreFull) {
            // [world-2b2] The edit store is over its cap: no new edits (open-world.md "The edit store").
            chargeRefusedMove();
            ++stats.spellsRefused;
            MarkRejected(q, CastRejection::Outside);
            return;
        }
        if (castleEvent.world && DomeGuardRefuses(q.player, SpellAimPoint(q.request), kSpellGuardMetres)) {
            // [castle-8] The dome guard: a spell from outside the dome that may reach it (castle-siege.md "Entry").
            chargeRefusedMove();
            ++stats.spellsRefused;
            MarkRejected(q, CastRejection::Outside);
            return;
        }
        // [castle-6] The held castle box (castle-siege.md "Phases"): for a caster the event holds, no op box and no zone box
        // of the spell may meet it, wherever the caster looks (an arc or a shot over the wall is judged where it lands);
        // sim::CastSpell refuses it Held before any op.
        zone->castContext.held.clear();
        if (q.player != 0 && Rules().castleEvent && castleEvent.plan) {
            const sim::CastleRoom& box = castleEvent.plan->curtain;
            if (CastleHeld(static_cast<uint8_t>(q.player - 1), 0.5f * (box.min + box.max))) {
                const voxel::World& w = zone->simulation->World();
                zone->castContext.held.push_back({w.WorldToVoxel(glm::dvec3(box.min)), w.WorldToVoxel(glm::dvec3(box.max)) + glm::ivec3(1)});
            }
        }
        if (Zoned()) {
            // [world-2b2] The operators stop at this sim zone's window less the flood margin (and at the play bounds), as a
            // fixed window's do: no op changes a chunk outside the zone, so a client of another zone, which applies the
            // whole op, and that zone's copies agree.
            const voxel::World& w = zone->simulation->World();
            const glm::ivec3 lo = (w.WindowMinChunk() + glm::ivec3(sim::kServerWindowMarginChunks)) * voxel::kChunkSize;
            const glm::ivec3 hi = (w.WindowMinChunk() + w.WindowSize() - glm::ivec3(sim::kServerWindowMarginChunks)) * voxel::kChunkSize;
            sim::CastContext& cc = zone->castContext;
            cc.walls.min.x = std::max(region.playMinChunk.x * voxel::kChunkSize, lo.x);
            cc.walls.min.z = std::max(region.playMinChunk.y * voxel::kChunkSize, lo.z);
            cc.walls.max.x = std::min(region.playMaxChunk.x * voxel::kChunkSize, hi.x);
            cc.walls.max.z = std::min(region.playMaxChunk.y * voxel::kChunkSize, hi.z);
        }
        const std::vector<sim::SpellTarget> targets = SpellTargets();
        // The charge (the overcharge at 2 s for a spell that overcharges), the caster's party (a friend never stops a spell) and the goblins (they stop one as an enemy does).
        cast.chargePermille = sim::CastPermille(spellTable, cast.spell, q.chargeTicks);
        cast.stream = q.stream;
        if (q.player != 0) cast.party = SpellParty(static_cast<uint8_t>(q.player - 1));
        cast.pvp = !Fighting() && Rules().pvp;   // fight.md "Open-world PvP" (the castle event's members fight by team)
        std::vector<sim::SpellStopper> stoppers = SpellStoppers();
        if (gangOn && gangGrounded) {   // [foe-7] the gang's kegs and what it has in the air
            const std::vector<sim::SpellStopper> items = sim::GangItemStoppers(gangState, spellTable, cast, Tick());
            stoppers.insert(stoppers.end(), items.begin(), items.end());
        }
        cast.stoppers = stoppers;
        const sim::CastSpellResult r = sim::CastSpell(*zone->simulation, spellTable, cast, zone->castContext, targets);
        zone->castContext.held.clear();
        const uint64_t work = sim::CastWorkOf(r).Total();
        castCredit -= static_cast<int64_t>(work);
        stats.castWork += work;
        stats.maxCastWork = std::max(stats.maxCastWork, work);
        stats.castsOverdue += overdue ? 1u : 0u;
        if (r.refusal != sim::SpellRefusal::None) {
            // Rooted: no move started. NoMana at run time (an earlier spell spent it): the move still went, the pool empties.
            if (r.refusal != sim::SpellRefusal::Rooted) chargeRefusedMove();
            ++stats.spellsRefused;
            MarkRejected(q, RejectionOf(r.refusal));
            return;
        }
        ++stats.spellCasts;
        sim::NoteGangStop(gangState, r, cast.spell, q.player);
        const uint64_t bytesBefore = stats.eventBytes;
        const double vs = static_cast<double>(zone->simulation->World().VoxelSize());
        // Decision 7: CastFx, the operations applied now, the zone starts, the cancels, then the damage.
        Emit(CastFx{q.player, cast.spell, ToQ(cast.eye, vs), r.hitQ, r.face, r.runTick, r.flightTicks, q.chargeTicks, r.drawnPointsQ});
        for (const sim::BlastResult& group : r.groups) {
            stats.spellOps += EmitGroup(group);
            CompassMechanismHits(group);   // [castle-7]
        }
        for (const sim::Zone& zone : r.zonesStarted) {
            if (failed) break;
            Emit(ZoneStartEvent{zone});
            ++stats.zonesEmitted;
        }
        for (const auto& [zoneId, endTick] : r.zonesCancelled) {
            if (failed) break;
            Emit(ZoneCancelEvent{zoneId, endTick});
            ++stats.zonesCancelled;
        }
        DealSpellDamage(r.damage);
        stats.spellBytes += stats.eventBytes - bytesBefore;
        const uint32_t delay = Tick() - q.queuedTick;
        ++stats.castDelay[std::min<uint32_t>(delay, 7)];
        stats.maxCastDelay = std::max(stats.maxCastDelay, delay);
    }

    void Server::Impl::RunScheduledSpells() {
        if (failed) return;
        const uint64_t bytesBefore = stats.eventBytes;
        zone->simulation->Replication().refuseNewPieces = entityCredit <= 0;
        std::vector<sim::SpellStopper> foes = SpellStoppers();
        if (gangOn && gangGrounded) {
            const std::vector<sim::SpellStopper> kegs = sim::GangKegTargets(gangState, Tick());
            foes.insert(foes.end(), kegs.begin(), kegs.end());
        }
        const sim::ScheduledResult r = sim::RunScheduled(*zone->simulation, spellTable, zone->castContext, Tick(), SpellTargets(), foes);
        zone->simulation->Replication().refuseNewPieces = false;
        for (const sim::BlastResult& group : r.groups) {
            stats.spellOps += EmitGroup(group);
            ++scheduledGroups;
        }
        sitesRun += r.sitesRun;
        // A rune that burst or broke ends now; its burst's Root and Chill start a lead later.
        for (const auto& [zoneId, endTick] : r.zonesCancelled) {
            if (failed) break;
            Emit(ZoneCancelEvent{zoneId, endTick});
            ++stats.zonesCancelled;
        }
        for (const sim::Zone& zone : r.zonesStarted) {
            if (failed) break;
            Emit(ZoneStartEvent{zone});
            ++stats.zonesEmitted;
        }
        stats.runeBursts += static_cast<uint32_t>(r.runeBursts.size());
        for (const auto& [zoneId, player] : r.runeBursts) Log::Info("Rune: burst under bot {} (zone {})", static_cast<int>(player) - 1, zoneId);
        DealSpellDamage(r.damage);
        stats.spellBytes += stats.eventBytes - bytesBefore;
    }

    void Server::Impl::DealSpellDamage(std::span<const sim::SpellDamage> damage) {
        for (const sim::SpellDamage& d : damage) {
            if (failed) return;
            if (sim::NoteGangDamage(gangState, d, Tick())) continue;
            DealDamage({d.player, d.source, static_cast<int16_t>(d.amount), d.cause, d.goblin});   // [foe-1] a goblin's carry `goblin`
        }
    }

    bool Server::Impl::OnSpellGesture(Peer& p, std::span<const uint8_t> bytes) {
        SpellGesture m;
        if (!Decode(bytes, m)) return false;
        if (!p.player) return true;
        Player& pl = *p.player;
        // Only recent ticks and a few at a time: a gesture waits for its Spell edge at most the input queue's length.
        const uint32_t now = Tick();
        const uint32_t oldest = now > kGestureKeepTicks ? now - kGestureKeepTicks : 0u;
        std::erase_if(pl.gestures, [oldest](const auto& entry) { return entry.first < oldest; });
        if (m.inputTick < oldest || m.inputTick > now + settings.inputQueueTicks || pl.gestures.size() >= kMaxKeptGestures) {
            ++stats.gesturesDropped;
            return true;
        }
        pl.gestures[m.inputTick] = std::move(m.gesture);
        ++stats.gestures;
        return true;
    }


    void Server::Impl::MagicJoin(uint8_t slot) { zone->castContext.casters[static_cast<uint8_t>(slot + 1)] = sim::CasterState{}; }

    void Server::Impl::MagicLeave(uint8_t slot) { zone->castContext.casters.erase(static_cast<uint8_t>(slot + 1)); }

    void Server::Impl::FillMagicOwner(Snapshot& snap, uint8_t slot) const {
        sim::CasterState c;
        if (const auto it = zone->castContext.casters.find(static_cast<uint8_t>(slot + 1)); it != zone->castContext.casters.end()) c = it->second;
        snap.mana = sim::ManaAt(spellTable, c, snap.tick);
        snap.spellGap = static_cast<uint8_t>(std::min<uint32_t>(c.spellReadyTick > snap.tick ? c.spellReadyTick - snap.tick : 0u, 255));
        snap.burnTicks = 0;
        if (const auto burn = zone->castContext.burning.find(static_cast<uint8_t>(slot + 1)); burn != zone->castContext.burning.end())
            snap.burnTicks = static_cast<uint8_t>(std::min<uint32_t>(burn->second.untilTick > snap.tick ? burn->second.untilTick - snap.tick : 0u, 255));
    }

    uint8_t Server::Impl::RemoteStatusOf(uint8_t slot, const Player& pl) const {
        uint8_t bits = static_cast<uint8_t>((pl.state.status & RemotePlayer::kStatusMask) | ((pl.spellElement & 3) << RemotePlayer::kElementShift));
        if ((pl.state.status & sim::PlayerStatus_Leaping) != 0) bits = static_cast<uint8_t>(bits | RemotePlayer::kLeapingBit);
        if (const auto burn = zone->castContext.burning.find(static_cast<uint8_t>(slot + 1)); burn != zone->castContext.burning.end() && burn->second.untilTick > Tick())
            bits = static_cast<uint8_t>(bits | RemotePlayer::kBurningBit);
        return bits;
    }

    std::vector<sim::Zone> Server::Impl::BaselineZones() const {
        std::vector<sim::Zone> zones;
        const uint32_t tick = Tick();
        for (const sim::Zone& z : zone->simulation->Zones().All())
            if (z.duration > 0 && z.EndTick() > tick && zones.size() < kMaxBaselineZones) zones.push_back(z);   // 0: cancelled before its start
        return zones;
    }

    void Server::Impl::RunSpread() {
        if (failed || !zone->simulation->Config().spread) return;
        sim::SpreadDriver& driver = zone->spread;
        if (Zoned() && !driver.mayIndex) {
            // A chunk is stepped by one zone only: never one another zone's fire holds awake. One it holds dormant (it left
            // that zone's window) moves here.
            const Zone* self = zone;
            driver.mayIndex = [this, self](const glm::ivec3& c) {
                for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
                    if (z.get() == self || !z->simulation || !z->spread.Indexes(c)) continue;
                    if (!z->spread.IsDormant(c)) return false;
                    z->spread.Forget(c);
                }
                return true;
            };
        }
        if (Zoned() && Tick() % sim::kSpreadSlotTicks == 0) {
            // Dormant chunks another zone holds loaded, and orphans this zone has loaded now, are taken over.
            const std::vector<glm::ivec3> dormant = driver.DormantChunks();
            if (!dormant.empty()) HandOverFire(*zone, dormant);
            const voxel::World& world = zone->simulation->World();
            std::erase_if(orphanFire, [&](const glm::ivec3& c) {
                if (!world.IsChunkLoaded(c)) return false;
                for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
                    if (!z->simulation || !z->spread.Indexes(c)) continue;
                    if (!z->spread.IsDormant(c)) return true;   // another zone steps it
                    z->spread.Forget(c);
                }
                driver.Adopt(world, c);   // no fire left in it: nothing indexed, and it leaves the list
                return true;
            });
        }
        std::vector<sim::AppliedOp> ops;
        zone->simulation->Replication().refuseNewPieces = entityCredit <= 0;
        const std::vector<sim::BlastResult> sites = driver.Tick(*zone->simulation, nullptr, &ops);
        zone->simulation->Replication().refuseNewPieces = false;
        spreadEmitting = true;
        for (const sim::AppliedOp& applied : ops) {
            if (failed || !CheckOp(applied.result)) break;
            EmitOp(applied.op, applied.result);
            ++stats.spreadOps;
        }
        spreadEmitting = false;
        // A site at the window's edge may meet a chunk that is not loaded: its search waits, the session goes on.
        for (const sim::BlastResult& group : sites) {
            if (failed) break;
            stats.spreadOps += EmitGroup(group, true);
        }
        const std::vector<glm::ivec3> dropped = driver.TakeDropped();
        if (Zoned() && !dropped.empty()) HandOverFire(*zone, dropped);
    }

    std::vector<glm::ivec3> Server::Impl::HandOverFire(Zone& from, std::span<const glm::ivec3> chunks) {
        std::vector<glm::ivec3> left;
        for (const glm::ivec3& c : chunks) {
            bool taken = false;
            for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
                if (z.get() == &from || !z->simulation || !z->simulation->World().IsChunkLoaded(c)) continue;
                if (z->spread.Indexes(c) && !z->spread.IsDormant(c)) {
                    taken = true;   // that zone steps it already
                    break;
                }
                z->spread.Adopt(z->simulation->World(), c);
                taken = true;   // indexed there now, or no fire left in its copy
                break;
            }
            if (taken) from.spread.Forget(c);
            else left.push_back(c);
        }
        return left;
    }

    std::string Server::SpreadLine() const {
        std::string out;
        for (const auto& z : m_Impl->zoneSet.zones) {
            if (!z->simulation) continue;
            std::string line = sim::FormatSpreadLine(z->spread.Stats(), z->spread.StepIndex());
            if (m_Impl->zoneSet.zones.size() > 1) line.insert(8, std::format("zone {}: ", z->id));
            out += line + "\n";
        }
        out += std::format("Spread: server: ops {}, bytes {}", m_Impl->stats.spreadOps, m_Impl->stats.spreadBytes);
        return out;
    }

    std::string Server::MagicLine() const {
        const ServerStats& st = m_Impl->stats;
        return std::format("Magic: server: casts {}, refused {}, ops {}, bytes {}, scheduled {}, sites {}", st.spellCasts, st.spellsRefused,
                           st.spellOps, st.spellBytes, m_Impl->scheduledGroups, m_Impl->sitesRun);
    }

    std::string Server::ZonesLine() const {
        const ServerStats& st = m_Impl->stats;
        return std::format("Zones: emitted {}, late 0, cancelled {}", st.zonesEmitted, st.zonesCancelled);
    }

    sim::CasterState Server::Caster(uint8_t slot) const {
        const auto it = m_Impl->zone->castContext.casters.find(static_cast<uint8_t>(slot + 1));
        return it != m_Impl->zone->castContext.casters.end() ? it->second : sim::CasterState{};
    }
}

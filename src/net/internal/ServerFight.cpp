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

// Server::Impl: the fight - teams, damage, death, respawn, charges and the round (docs/design/fight.md). Every
// damage goes through DealDamage (fight.md "Damage", decision 16). A sandbox session runs none of it. [wp-7]
namespace vortex::net {
    using namespace detail;

    std::optional<glm::dvec3> Server::Impl::SlotSpawn(uint8_t slot) {
        // [castle-6] A test's slot spawn holds only before the claim: after it every respawn is the event's (the points).
        if (Rules().castleEvent && (slot >= settings.slotSpawns.size() || castleEvent.run.state.defenders != 0)) return CastleSpawn(slot);
        if (slot >= settings.slotSpawns.size()) return std::nullopt;
        const glm::vec2 at = settings.slotSpawns[slot];
        if (std::isnan(at.x)) return std::nullopt;
        return GroundFeet(zone->simulation->World(), at.x, at.y);
    }

    sim::TeamId Server::Impl::JoinTeam(uint8_t slot) {
        if (!Fighting()) return sim::kNoTeam;
        if (slot < settings.slotTeams.size() && settings.slotTeams[slot] != sim::kNoTeam) return settings.slotTeams[slot];
        if (Rules().castleEvent) return sim::kSiegeAttackers;   // the hall claim makes the defenders
        std::array<bool, 256> occupied{};
        for (const uint8_t s : peerTable.joinedSlots)
            if (peerTable.slotPeer[s]->player) occupied[s] = true;
        occupied[slot] = false;
        return sim::PickTeam(fight.fighters, occupied);
    }

    void Server::Impl::FightJoin(Peer& p) {
        sim::FighterState& f = fight.fighters[p.slot];
        if (!Fighting()) {
            f = sim::FighterState{};
            f.spawned = true;
            f.charges = 0;
            if (Zoned()) SendRoster();   // the shared areas (open-world.md "Shared areas")
            return;
        }
        // The team was picked in OnHello (its spawn is the Welcome's); a spectator until its first spawn.
        f.spawned = false;
        f.dead = false;
        f.kills = f.deaths = 0;
        Log::Info("Fight: slot {} joins team {}", p.slot, f.team);
        Send(p.id, Channel::Events, Encode(MakeRoundUpdate()));
        SendRoster();
        // [castle-6] The event has no round start that spawns everyone: a joiner stands up at once (castle-siege.md
        // "Spawn points": an attacker point on the fixed session).
        if (fight.round.phase == sim::RoundPhase::Live || fight.round.phase == sim::RoundPhase::Countdown || Rules().castleEvent) Respawn(p.slot);
    }

    void Server::Impl::FightLeave(uint8_t slot) {
        fight.fighters[slot] = sim::FighterState{};
        BossLeave(slot);
        // [castle-6] The slot's event state goes with the player; the next joiner of the slot is a new side.
        castleEvent.run.state.slotSide.erase(slot);
        castleEvent.run.state.inDome.erase(slot);
        castleEvent.run.spawnChoice[slot] = 0;
        castleEvent.run.wasDead[slot] = false;
        ++castleEvent.joins[slot];
        for (auto& to : castleEvent.run.markTo) to[slot] = false;
        // Review of [wp-7]: the slot goes to the next joiner, so nobody keeps it as its last attacker (a later fall
        // or lava death would credit the joiner, maybe of the victim's own team).
        const uint8_t player = static_cast<uint8_t>(slot + 1);
        for (sim::FighterState& f : fight.fighters)
            if (f.lastAttacker == player) {
                f.lastAttacker = 0;
                f.lastAttackTick = 0;
            }
        if ((Fighting() || Zoned()) && !failed) SendRoster();
    }

    std::vector<sim::PlayerView> Server::Impl::PlayerViews() {
        std::vector<sim::PlayerView> views;
        ForEachPlayerBySlot([&](const Peer& p) {
            const sim::FighterState& f = fight.fighters[p.slot];
            views.push_back({static_cast<uint8_t>(p.slot + 1), f.team, p.player->state.position, f.spawned && !f.dead});
        });
        return views;
    }

    std::array<uint32_t, 2> Server::Impl::TeamPlayers() {
        std::array<uint32_t, 2> n{};
        ForEachPlayerBySlot([&](const Peer& p) {
            const sim::TeamId t = fight.fighters[p.slot].team;
            if (t >= 1 && t <= sim::kTeamCount) ++n[t - 1];
        });
        return n;
    }

    std::array<uint32_t, 2> Server::Impl::TeamsInSanctum() {
        std::array<uint32_t, 2> n{};
        const voxel::World& w = zone->simulation->World();
        ForEachPlayerBySlot([&](const Peer& p) {
            const sim::FighterState& f = fight.fighters[p.slot];
            if (!f.spawned || f.dead || f.team < 1 || f.team > sim::kTeamCount) return;
            if (sim::InSanctum(tmpl, w.WorldToVoxel(glm::dvec3(p.player->state.position)))) ++n[f.team - 1];
        });
        return n;
    }

    void Server::Impl::LogHold(uint32_t holdBefore) {
        const uint32_t tick = Tick();
        if (fight.round.holdSince != 0)
            Log::Info("Siege: the attackers hold the sanctum from tick {}", fight.round.holdSince);
        else
            Log::Info("Siege: the hold broke at tick {} after {:.1f} s", tick,
                      static_cast<double>(tick - holdBefore) * static_cast<double>(zone->simulation->FixedTimeStep()));
    }

    void Server::Impl::SendToJoined(const std::vector<uint8_t>& bytes) {
        for (const auto& [id, p] : peerTable.peers)
            if (p.joined && p.player && !p.closing && (!castleEvent.scope || InEventZone(p))) Send(id, Channel::Events, bytes);   // [castle-8]
    }

    Roster Server::Impl::MakeRoster() {
        Roster r;
        // The shared area tags (open-world.md "Shared areas"): the sim zones the players stand in, numbered 1, 2, ... in slot order.
        std::map<uint32_t, uint8_t> areas;
        ForEachPlayerBySlot([&](const Peer& p) {
            const sim::FighterState& f = fight.fighters[p.slot];
            // [castle-6] The castle event's side tag of a slot in the event (0 outside it).
            const auto kept = castleEvent.run.state.slotSide.find(p.slot);
            const uint8_t side = Rules().castleEvent && kept != castleEvent.run.state.slotSide.end() ? sim::CastleSideTag(castleEvent.run.state, kept->second) : 0;
            uint8_t area = 0;
            if (Zoned()) area = areas.try_emplace(p.zoneId, static_cast<uint8_t>(std::min<size_t>(areas.size() + 1, 255))).first->second;
            if (r.players.size() < kMaxRosterPlayers) r.players.push_back({p.slot, f.team, f.kills, f.deaths, side, area, sim::LookOf(p.player->quests.States())});
        });
        return r;
    }

    RoundUpdate Server::Impl::MakeRoundUpdate() const {
        RoundUpdate u;
        u.mode = Rules().mode;
        u.phase = fight.round.phase;
        u.phaseEndTick = fight.round.phaseEndTick;
        u.score = fight.round.score;
        u.scoreLimit = Rules().scoreLimit;
        u.winner = fight.round.winner;
        u.end = fight.round.end;
        u.overtime = fight.round.overtime;
        u.holdSince = fight.round.holdSince;
        u.holdTicks = static_cast<uint16_t>(std::min<uint32_t>(Rules().castleEvent ? sim::CastleHoldTicks(castleEvent.run.state, Rules().holdTicks)
                                                                                    : Rules().holdTicks,
                                                                0xFFFF));
        if (Rules().castleEvent) u.castle = castleEvent.run.view;
        return u;
    }

    void Server::Impl::SendRoster() {
        fight.rosterChanged = true;
        fight.areasChanged = true;
    }

    void Server::Impl::FlushRoster() {
        // Review of [wp-7]: one Roster per tick however many kills, joins and leaves changed it (a blast with k kills
        // sent k whole rosters to every peer, outside the event budgets).
        if (!fight.rosterChanged) return;
        fight.rosterChanged = false;
        if (failed) return;
        ++stats.rostersSent;
        SendToJoined(Encode(MakeRoster()));
    }

    void Server::Impl::FlushAreas() {
        // Outside any CastleScope: the whole roster, to every joined player outside the event zone (its members got the
        // event's scoped Roster in StepCastleWorldFight; they see no shared area notice for the players outside).
        if (!fight.areasChanged) return;
        fight.areasChanged = false;
        fight.rosterChanged = false;
        if (failed) return;
        ++stats.rostersSent;
        const std::vector<uint8_t> bytes = Encode(MakeRoster());
        for (const auto& [id, p] : peerTable.peers)
            if (p.joined && p.player && !p.closing && !InEventZone(p)) Send(id, Channel::Events, bytes);
    }

    void Server::Impl::SendRound() {
        LogRound();
        SendToJoined(Encode(MakeRoundUpdate()));
    }

    void Server::Impl::SendKill(const KillNotice& kill) { SendToJoined(Encode(kill)); }

    void Server::Impl::LogRound() {
        if (fight.round.phase == fight.loggedPhase) return;
        fight.loggedPhase = fight.round.phase;
        const uint32_t tick = Tick();
        const std::array<uint32_t, 2> n = TeamPlayers();
        Log::Info("Round: phase {} at tick {} (players {} + {})", sim::ToString(fight.round.phase), tick, n[0], n[1]);
        if (fight.round.phase != sim::RoundPhase::Ended) return;
        if (fight.round.winner == sim::kDraw)
            Log::Info("Round: draw {}-{} at tick {} ({})", fight.round.score[0], fight.round.score[1], tick, sim::ToString(Rules().mode));
        else
            Log::Info("Round: team {} wins {}-{} by {} at tick {} ({})", fight.round.winner, fight.round.score[fight.round.winner == 2 ? 1 : 0],
                      fight.round.score[fight.round.winner == 2 ? 0 : 1], sim::ToString(fight.round.end), tick, sim::ToString(Rules().mode));
    }

    bool Server::Impl::NotAliveAt(uint8_t slot, uint32_t inputTick) const {
        if (!Lives()) return false;
        const sim::FighterState& f = fight.fighters[slot];
        // Dead now, or an input from before the current life (the dead time, or before a round start's teleport) that
        // arrives late (review of [wp-7]: it cast from the corpse with a charge of the new life).
        return f.dead || (f.spawned && inputTick <= f.lifeStartTick);
    }

    bool Server::Impl::RefuseDeadCast(Peer& p, uint32_t inputTick) {
        if (!NotAliveAt(p.slot, inputTick)) return false;
        ++stats.castsRefusedDead;
        p.player->lastCastTick = inputTick;
        p.player->castRejected = CastRejection::Dead;
        return true;
    }

    void Server::Impl::DealDamage(const sim::DamageEvent& event) {
        // [chr-3] Damage to a goblin: any session, any phase (characters.md "Goblins").
        if (event.goblin != 0) return DealGoblinDamage(event);
        // [castle-8] On a world server with the event: the event zone's members fight under its rules, in the dome only.
        if (castleEvent.world && !castleEvent.scope) {
            const int castle = CastleDamageOf(event);
            if (castle == 2) return;
            if (castle == 1) {
                CastleScope scope(*this);
                return DealDamage(event);
            }
        }
        // [chr-3] A sandbox with `pve` takes the goblins' damage; with `pvp` a player's damage to another player too
        // (fight.md "Open-world PvP"). Falls, lava and the void stay harmless there. Drowning hurts wherever players have
        // lives, in every phase (swimming.md "Breath").
        const bool goblinCause = sim::IsFoeCause(event.cause);   // [foe-2] a goblin's or the gang's; [trap-1] a trap's
        const bool drown = event.cause == static_cast<uint8_t>(sim::DamageCause::Drown);
        const bool open = !Fighting() && ((Rules().pve && goblinCause) || (drown && Lives()) ||
                                          (Rules().pvp && !goblinCause && event.source != 0 && event.source != event.target));
        if ((!open && (!Fighting() || (fight.round.phase != sim::RoundPhase::Live && !drown))) || event.target == 0) return;
        const uint32_t tick = Tick();
        const uint8_t slot = static_cast<uint8_t>(event.target - 1);
        Peer* victim = PeerOfSlot(event.target);
        if (victim == nullptr) return;
        sim::FighterState& target = fight.fighters[slot];
        sim::FighterState* source = event.source != 0 && PeerOfSlot(event.source) != nullptr ? &fight.fighters[event.source - 1] : nullptr;
        // [world-4] A member of one party hurts another only by friendly fire (fight.md "Friendly fire"): a quarter by default.
        const bool sameParty = event.source != 0 && event.source != event.target &&
                               (parties.SameParty(static_cast<uint8_t>(event.source - 1), slot) || BossAllies(static_cast<uint8_t>(event.source - 1), slot));
        if (!CastleDamageCounts(event)) return;   // [castle-6] players in the approach band take no part
        if (drown && Fighting() && fight.round.phase != sim::RoundPhase::Live) target.lastAttacker = 0;   // no kill counts now
        const sim::DamageResult r = sim::ApplyDamage(target, event.target, source, event, Rules(), tick, sameParty);
        if (r.dealt <= 0) {
            if (sameParty) ++stats.partyDamageBlocked;
            return;
        }
        if (r.friendly) ++stats.friendlyHits;
        if (open) pveHurtTick[event.target - 1] = tick;   // the slow regeneration waits 5 s after any hit
        ++stats.damageEvents;
        stats.damageTotal += static_cast<uint32_t>(r.dealt);
        if (event.cause == static_cast<uint8_t>(sim::DamageCause::Goblin)) {
            ++stats.goblinHits;
            stats.goblinDamage += static_cast<uint32_t>(r.dealt);
        }
        if (event.cause == static_cast<uint8_t>(sim::DamageCause::Trap)) {
            ++stats.trapHits;
            stats.trapDamage += static_cast<uint32_t>(r.dealt);
        }
        if (event.cause == static_cast<uint8_t>(sim::DamageCause::Gang)) {   // [foe-3]
            ++stats.gangHits;
            stats.gangDamage += static_cast<uint32_t>(r.dealt);
        }
        if (event.cause == static_cast<uint8_t>(sim::DamageCause::Boss)) bossStats.damage += static_cast<uint32_t>(r.dealt);
        if (!r.killed) return;
        BossDeath(slot);
        ++stats.deaths;
        Player& pl = *victim->player;
        {   // [world-2b2] In the victim's own sim zone: a goblin stepped in another zone may kill it (characters.md
            // "Goblins in sim zones"), and its character and held body are its zone's.
            ZoneScope scope(*this, ZoneOf(*victim));
            // [mech-1] What it held falls before the death's effects (HolderDead).
            if (pl.held != scene::kNoEntity) ReleaseHeld(*victim, sim::HoldEnd::HolderDead, pl.last.yaw, pl.last.pitch);
            // The dead stand still where they died (not stepped until the respawn: fight.md "Rules").
            pl.state.velocity = glm::vec3(0.0f);
            sim::RestorePlayer(zone->simulation->Physics(), pl.character, pl.state);
        }
        pl.Store(tick);
        KillNotice kill;
        kill.tick = tick;
        kill.victim = slot;
        kill.cause = static_cast<sim::DamageCause>(std::clamp<uint8_t>(event.cause, 1, sim::kMaxDamageCause));
        const auto score = fight.round.score;
        // A credit goes only to a living slot of the other team (review of [wp-7]: a backstop to FightLeave's reset).
        // [castle-6] Attacker sides are enemies of each other (one team): the sides decide when both have one.
        const sim::FighterState* creditor = r.credit != 0 ? &fight.fighters[r.credit - 1] : nullptr;
        const bool enemy = creditor != nullptr && !parties.SameParty(static_cast<uint8_t>(r.credit - 1), slot) &&
                           (creditor->side != 0 && target.side != 0 ? creditor->side != target.side
                                                                    : creditor->team != target.team || target.team == sim::kNoTeam);
        if (r.credit != 0 && PeerOfSlot(r.credit) != nullptr && enemy) {
            sim::FighterState& killer = fight.fighters[r.credit - 1];
            killer.kills = static_cast<uint16_t>(killer.kills + 1);
            killer.killSeq = static_cast<uint8_t>(killer.killSeq + 1);   // the kill marker
            ++stats.kills;
            kill.killer = r.credit;
            kill.flags = KillNotice::kCredited;
            sim::ScoreKill(fight.round, Rules(), killer.team, tick);
        }
        Log::Info("Kill: tick {} slot {} (team {}) by {}, credit {}", tick, slot, target.team, sim::ToString(kill.cause),
                  kill.killer != 0 ? std::format("slot {}", kill.killer - 1) : std::string("none"));
        SendKill(kill);
        CastleAfterDeath(slot);
        if (!Fighting()) return;   // [chr-3] a PvE death: no roster, no round
        SendRoster();
        if (fight.round.score != score || fight.round.phase != fight.loggedPhase) SendRound();
    }

    void Server::Impl::EnvironmentDamage(uint8_t slot, const sim::PlayerState& before, const sim::PlayerState& after) {
        if (castleEvent.world && !castleEvent.scope && CastleEnvironment(slot)) {   // [castle-8] a member in the dome in Live
            CastleScope scope(*this);
            return EnvironmentDamage(slot, before, after);
        }
        if (!Fighting() || fight.round.phase != sim::RoundPhase::Live) return;
        sim::FighterState& f = fight.fighters[slot];
        if (!f.spawned || f.dead) return;
        const uint8_t target = static_cast<uint8_t>(slot + 1);
        const uint32_t tick = Tick();
        // Void: below the region's floor.
        if (static_cast<double>(after.position.y) < static_cast<double>(region.heightRange.x) + 2.0) {
            DealDamage({target, 0, 999, static_cast<uint8_t>(sim::DamageCause::Void)});
            return;
        }
        // A landing after a step that began in the air; a lifted or leaping player takes none (magic.md "Damage and hazards").
        if (!before.OnGround() && after.OnGround() && (before.status & sim::PlayerStatus_Lifted) == 0) {
            const int16_t fall = sim::FallDamage(Rules(), before.velocity.y);
            if (fall > 0) DealDamage({target, 0, fall, static_cast<uint8_t>(sim::DamageCause::Fall)});
            if (f.dead) return;
        }
        // Lava under the feet or at the shins.
        if (tick >= f.nextLavaTick) {
            const voxel::World& w = zone->simulation->World();
            const uint8_t lava = zone->simulation->WorldMaterialIds().lava;
            const glm::dvec3 feet(after.position);
            const bool inLava = w.GetVoxel(w.WorldToVoxel(feet - glm::dvec3(0.0, 0.05, 0.0))) == lava ||
                                w.GetVoxel(w.WorldToVoxel(feet + glm::dvec3(0.0, 0.2, 0.0))) == lava;
            if (inLava) {
                f.nextLavaTick = tick + Rules().lavaEveryTicks;
                DealDamage({target, 0, Rules().lavaDamage, static_cast<uint8_t>(sim::DamageCause::Lava)});
            }
        }
    }

    void Server::Impl::StepPlayerBreath(uint8_t slot, const sim::PlayerState& after) {
        if (!Lives()) return;   // nobody is hurt here: the breath stays full
        sim::FighterState& f = fight.fighters[slot];
        if (!f.spawned || f.dead) return;
        const bool under = sim::HeadUnderWater(zone->simulation->World(), after.position, settings.player.eyeHeight);
        const int16_t damage = sim::StepBreath(f.breath, under);
        if (damage > 0) DealDamage({static_cast<uint8_t>(slot + 1), 0, damage, static_cast<uint8_t>(sim::DamageCause::Drown)});
    }

    void Server::Impl::Respawn(uint8_t slot) {
        Peer* p = PeerOfSlot(static_cast<uint8_t>(slot + 1));
        if (p == nullptr || !Fighting()) return;
        sim::FighterState& f = fight.fighters[slot];
        if (f.team < 1 || f.team > sim::kTeamCount) return;
        const uint32_t tick = Tick();
        const uint32_t k = fight.teamSpawnCount[f.team - 1]++;
        glm::dvec3 feet = sim::TeamSpawnFeet(*zone->simulation, Rules(), region, f.team, k, glm::dvec3(tmpl.spawn));
        if (const std::optional<glm::dvec3> beside = PartySpawn(slot)) feet = *beside;   // [world-4] beside the leader
        if (const std::optional<glm::dvec3> own = SlotSpawn(slot)) feet = *own;
        sim::StartLife(f, Rules(), tick);

        sim::RefillMana(spellTable, zone->castContext.casters[static_cast<uint8_t>(slot + 1)], tick);   // [mag-8] a full pool each life
        // Decision 7: a teleport by the server, standing still, every button held (no edge until released).
        StartNewLife(*p->player, feet, tick);
        ++stats.respawns;
        Log::Info("Fight: slot {} spawns at ({:.1f}, {:.1f}, {:.1f}) life {}", slot, feet.x, feet.y, feet.z, f.lifeSeq);
    }

    void Server::Impl::StepFight() {
        if (!Fighting()) {
            StepPveLives();
            StepCastleWorldFight();   // [castle-8] the event on a world server
            FlushAreas();
            return;
        }
        if (!fight.sessionOver) StepRoundAndLives();
        FlushRoster();
    }

    // --- [castle-6] Hollowkeep's event (castle-siege.md "The event") -------------------------------------------------------
    // The rules are sim::StepCastleEvent's; this is what the server does with them: teams and sides, the claim's levers,
    // tickets, the leave rule, the Abandoned hold, the spawn points and the RoundUpdate's castle tail. Nothing here reads
    // the session file: [castle-8] runs the same code for the world server's event zone.

    uint32_t Server::Impl::CastleSide(uint8_t slot) const {
        // A party is one side (the leader's kept side, so a defender's invite makes a defender); a player alone is a side.
        uint32_t raw = CastleAloneSide(slot);
        if (const sim::Party* party = parties.PartyOf(slot); party && !party->members.empty())
            raw = sim::CastleSideOf(castleEvent.run.state, party->Leader(), CastlePartySide(party->Leader()));
        return sim::CastleSideOf(castleEvent.run.state, slot, raw);
    }

    std::vector<sim::CastlePlayer> Server::Impl::CastlePlayers() {
        std::vector<sim::CastlePlayer> out;
        ForEachPlayerBySlot([&](const Peer& p) {
            const sim::FighterState& f = fight.fighters[p.slot];
            uint32_t side = CastleAloneSide(p.slot);
            if (const sim::Party* party = parties.PartyOf(p.slot); party && !party->members.empty())
                side = sim::CastleSideOf(castleEvent.run.state, party->Leader(), CastlePartySide(party->Leader()));
            out.push_back({p.slot, side, f.spawned && !f.dead, p.player->state.position});
        });
        return out;
    }

    bool Server::Impl::CastleHeld(uint8_t slot, const glm::vec3& at) const {
        if (!Rules().castleEvent || !castleEvent.plan) return false;
        return sim::CastleCastHeld(castleEvent.run.state, *castleEvent.plan, CastleSide(slot), at);
    }

    bool Server::Impl::CastleDamageCounts(const sim::DamageEvent& event) {
        // A player in the approach band takes no part: player damage counts only between members in the dome. A Leave
        // death is dealt to a player who has just left it.
        if (!Rules().castleEvent || !castleEvent.plan || event.source == 0 || event.cause == static_cast<uint8_t>(sim::DamageCause::Leave)) return true;
        const Peer* source = PeerOfSlot(event.source);
        const Peer* target = PeerOfSlot(event.target);
        if (source == nullptr || target == nullptr) return true;
        return sim::InDome(*castleEvent.plan, source->player->state.position) && sim::InDome(*castleEvent.plan, target->player->state.position);
    }

    void Server::Impl::CastleAfterDeath(uint8_t slot) {
        // The respawn delay of castle-siege.md "Uneven fights": the own side's count against the largest enemy side.
        if (!Rules().castleEvent || !castleEvent.plan) return;
        const std::vector<sim::CastlePlayer> ps = CastlePlayers();
        std::map<uint32_t, uint32_t> sizes;
        for (const sim::CastlePlayer& p : ps)
            if (sim::InDome(*castleEvent.plan, p.feet)) ++sizes[sim::CastleSideOf(castleEvent.run.state, p.slot, p.side)];
        const uint32_t own = CastleSide(slot);
        uint32_t largest = 0;
        for (const auto& [side, n] : sizes)
            if (side != own) largest = std::max(largest, n);
        sim::FighterState& f = fight.fighters[slot];
        if (f.dead) f.respawnTick = Tick() + sim::CastleRespawnTicks(sizes[own], largest);
    }

    bool Server::Impl::OnSpawnChoice(Peer& p, std::span<const uint8_t> bytes) {
        SpawnChoice m;
        if (!Decode(bytes, m)) return false;
        castleEvent.run.spawnChoice[p.slot] = m.point;
        return true;
    }

    void Server::Impl::CastleLever(size_t index) {
        if (index >= zone->mechanisms.size() || zone->mechanisms[index] == scene::kNoEntity) return;
        const scene::Entity e = zone->mechanisms[index];
        const scene::Transform* t = zone->simulation->Scene().TryGet<scene::Transform>(e);
        if (!t) return;
        std::vector<sim::MechanismChange> changes;
        sim::ApplyUse(*zone->simulation, {e, false, 1.0f}, glm::dvec3(t->current.position), Tick(), UseLead(), changes);
        EmitMechanismChanges(changes);
    }

    void Server::Impl::CastleGatesUp() {
        // The template's order: per portcullis its gate, then its lever (G2 outer, G2 inner, G3). A lever toggles, so a
        // gate a defender lowered in the muster is raised and one already up stays up.
        for (size_t lever = 1; lever < zone->mechanisms.size() && lever <= 5; lever += 2) {
            const scene::Entity gate = zone->mechanisms[lever - 1];
            if (gate == scene::kNoEntity) continue;
            const scene::Mechanism* m = zone->simulation->Scene().TryGet<scene::Mechanism>(gate);
            if (!m || m->desc.kind != scene::MechanismKind::Portcullis) continue;
            if (m->track.count > 0 && m->track.Newest().targetPos == m->desc.maxPos) continue;
            CastleLever(lever);
        }
    }

    std::optional<glm::dvec3> Server::Impl::CastleSpawn(uint8_t slot) {
        if (!castleEvent.plan) return std::nullopt;
        const std::vector<sim::CastlePlayer> ps = CastlePlayers();
        glm::vec3 feet(0.0f);
        for (const sim::CastlePlayer& p : ps)
            if (p.slot == slot) feet = p.feet;
        uint32_t side = CastleSide(slot);
        // A member who left the defenders' party stands up as a side alone (castle-siege.md "Roles").
        if (castleEvent.run.state.defenders != 0 && side == castleEvent.run.state.defenders) {
            uint32_t raw = CastleAloneSide(slot);
            if (const sim::Party* party = parties.PartyOf(slot); party && !party->members.empty())
                raw = party->Leader() == slot ? castleEvent.run.state.defenders : sim::CastleSideOf(castleEvent.run.state, party->Leader(), CastlePartySide(party->Leader()));
            else if (castleEvent.run.state.defenders == CastlePartySide(slot))
                raw = castleEvent.run.state.defenders;   // the defenders' leader whose party ended with nobody else
            if (raw != castleEvent.run.state.defenders) {
                castleEvent.run.state.slotSide[slot] = side = raw;
                fight.fighters[slot].team = sim::kSiegeAttackers;
                fight.fighters[slot].side = raw;
                Log::Info("Castle: slot {} left the defenders' party; side {} alone", slot, raw);
                SendRoster();
            }
        }
        const uint8_t choice = std::exchange(castleEvent.run.spawnChoice[slot], 0);
        if (castleEvent.run.state.defenders != 0 && side == castleEvent.run.state.defenders) {
            int32_t k = -1;
            if (choice != 0 && size_t(choice - 1) < castleEvent.plan->defenders.size() &&
                !(size_t(choice - 1) < castleEvent.run.state.pointLost.size() && castleEvent.run.state.pointLost[size_t(choice - 1)]))
                k = int32_t(choice - 1);
            if (k < 0) k = sim::DefaultDefenderPoint(castleEvent.run.state, *castleEvent.plan, ps, feet);
            if (k < 0)
                for (size_t i = 0; i < castleEvent.plan->defenders.size() && k < 0; ++i)
                    if (!(i < castleEvent.run.state.pointLost.size() && castleEvent.run.state.pointLost[i])) k = int32_t(i);
            if (k < 0) return std::nullopt;
            return glm::dvec3(castleEvent.plan->defenders[size_t(k)].at) + glm::dvec3(0.0, 0.05, 0.0);
        }
        int32_t k = choice != 0 && size_t(choice - 1) < castleEvent.plan->attackers.size() ? int32_t(choice - 1) : -1;
        // The server checks the choice: a point with a living enemy within enemyNearPoint gives the default.
        if (k >= 0)
            for (const sim::CastlePlayer& p : ps) {
                if (!p.alive || p.slot == slot || CastleSide(p.slot) == side) continue;
                const glm::vec3 at = castleEvent.plan->attackers[size_t(k)];
                if (glm::length(glm::vec2(p.feet.x - at.x, p.feet.z - at.z)) < sim::CastleEventRules{}.enemyNearPoint) k = -1;
                if (k < 0) break;
            }
        if (k < 0) k = sim::DefaultAttackerPoint(castleEvent.run.state, *castleEvent.plan, ps, side);
        if (k < 0) return std::nullopt;
        const glm::vec3 at = castleEvent.plan->attackers[size_t(k)];
        if (castleEvent.compass && castleEvent.run.state.defenders != 0) castleEvent.compass->OnAttackerSpawn(uint32_t(k), at, Tick());
        return GroundFeet(zone->simulation->World(), at.x, at.z);
    }

    void Server::Impl::CompassMechanismHits(const sim::BlastResult& r) {
        if (!castleEvent.compass || castleEvent.run.state.defenders == 0) return;
        for (const glm::vec3& at : r.mechanismHits) castleEvent.compass->OnGateTouch(at, Tick());
    }

    void Server::Impl::CompassUse(uint8_t slot, scene::Entity target, std::span<const sim::MechanismChange> changes) {
        if (!castleEvent.compass || castleEvent.run.state.defenders == 0 || CastleSide(slot) == castleEvent.run.state.defenders) return;
        if (target == zone->bell || zone->cauldrons.contains(target)) return;   // [castle-5] no gate's part, even beside one
        if (const scene::Transform* t = zone->simulation->Scene().TryGet<scene::Transform>(target)) castleEvent.compass->OnGateTouch(t->current.position, Tick());
        for (const sim::MechanismChange& c : changes)
            if (const scene::Transform* t = zone->simulation->Scene().TryGet<scene::Transform>(c.entity))
                castleEvent.compass->OnGateTouch(t->current.position, Tick());
    }

    void Server::Impl::StepCompass(const std::vector<sim::CastlePlayer>& players) {
        // The compass runs in Muster and Live; its changed marks go to the defenders (castle-siege.md "Siege compass"),
        // a breach also to the side whose operation opened it.
        if (!castleEvent.compass || castleEvent.run.state.defenders == 0) return;
        std::vector<glm::vec3> attackers;
        for (const sim::CastlePlayer& p : players)
            if (p.alive && sim::CastleSideOf(castleEvent.run.state, p.slot, p.side) != castleEvent.run.state.defenders) attackers.push_back(p.feet);
        const uint64_t testsBefore = castleEvent.compass->BayTests();
        const auto t0 = std::chrono::steady_clock::now();
        const std::vector<uint32_t> changed = castleEvent.compass->Step(zone->simulation->World(), zone->simulation->Materials(), attackers, Tick());
        for (size_t k = 0; k < stats.siegeMarks.size() && k < castleEvent.compass->Made().size(); ++k) stats.siegeMarks[k] = castleEvent.compass->Made()[k];
        if (castleEvent.compass->BayTests() != testsBefore) {
            // The through-line test's cost (castle-siege.md "Siege compass": under 0.1 ms per operation), logged every
            // 600 ticks with tests.
            const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
            castleEvent.compassMs += ms;
            castleEvent.compassMaxMs = std::max(castleEvent.compassMaxMs, ms);
            ++castleEvent.compassSteps;
        }
        if (castleEvent.compassSteps > 0 && Tick() % 600 == 0) {
            Log::Info("Compass: bay tests {}, voxels {}, {:.3f} ms a step with tests (at most {:.3f} ms, {} steps)", castleEvent.compass->BayTests(),
                      castleEvent.compass->BayVoxels(), castleEvent.compassMs / double(castleEvent.compassSteps), castleEvent.compassMaxMs, castleEvent.compassSteps);
            castleEvent.compassMs = castleEvent.compassMaxMs = 0.0;
            castleEvent.compassSteps = 0;
        }
        for (const uint32_t k : changed) {
            const sim::SiegeMarkView& v = castleEvent.compass->Marks()[k];
            SiegeMark m;
            m.mark = uint8_t(k);
            m.kind = v.kind;
            m.place = v.place;
            m.count = v.count;
            m.x = int16_t(std::clamp(std::lround(v.at.x * 4.0f), -32768l, 32767l));
            m.z = int16_t(std::clamp(std::lround(v.at.y * 4.0f), -32768l, 32767l));
            m.flags = uint8_t((v.fresh ? SiegeMark::kFresh : 0) | (v.sticky ? SiegeMark::kSticky : 0));
            if (v.kind != sim::SiegeMarkKind::Clear)
                Log::Info("Compass: mark {} {} place {} count {} at ({:.0f}, {:.0f})", k, sim::ToString(v.kind), v.place, v.count, v.at.x, v.at.y);
            const std::vector<uint8_t> bytes = Encode(m);
            // The breach's opener: the side of the slot whose operation opened it (castle-siege.md "Siege compass (defenders)").
            const uint32_t opener = v.kind == sim::SiegeMarkKind::Breach && v.opener != 0 ? CastleSide(uint8_t(v.opener - 1)) : 0;
            SiegeMark clear;
            clear.mark = uint8_t(k);
            const std::vector<uint8_t> clearBytes = Encode(clear);
            for (const auto& [id, p] : peerTable.peers) {
                if (!p.joined || !p.player) continue;
                const bool defender = fight.fighters[p.slot].team == sim::kSiegeDefenders;
                // An attacker sees its own side's breach while it is fresh (10 s), then a Clear.
                const bool own = !defender && opener != 0 && CastleSide(p.slot) == opener && v.fresh;
                if (defender || own) Send(id, Channel::Events, bytes);
                else if (castleEvent.run.markTo[k][p.slot]) Send(id, Channel::Events, clearBytes);
                castleEvent.run.markTo[k][p.slot] = own;
            }
        }
    }

    void Server::Impl::StepCastle() {
        const uint32_t tick = Tick();
        if (!castleEvent.plan) {
            voxel::MaterialLibrary scratch;
            const voxel::FortPlan plan =
                voxel::PlanFort(*region.land, sim::RegionLandSettings(region, *region.land, voxel::RegisterDefaultWorldMaterials(scratch)));
            castleEvent.plan = sim::MakeCastleEventPlan(plan);
            castleEvent.compass.emplace(sim::MakeSiegeCompassPlan(plan));
            // The castle stands open (castle-siege.md "Phases": every gate up): G2's portcullises and G3's. With G3 down the
            // way to the hall was shut while no cast inside the walls runs (the owner's playtest of 2026-12-09).
            CastleGatesUp();
            Log::Info("Castle: the event at ({:.1f}, {:.1f}), dome {:.0f} m; open", castleEvent.plan->domeCentre.x, castleEvent.plan->domeCentre.y,
                      castleEvent.plan->domeRadius);
        }
        const sim::CastleEventRules rules{.musterTicks = Rules().musterTicks};
        for (const auto& [id, p] : PlayersBySlot()) {
            sim::FighterState& f = fight.fighters[p->slot];
            if (!f.spawned) continue;
            if (!f.dead) sim::TickCharges(f, Rules(), tick);
            else if (tick >= f.respawnTick) {
                // No free point: a dead defender waits until one is regained (castle-siege.md "Spawn points").
                const bool defender = castleEvent.run.state.defenders != 0 && CastleSide(p->slot) == castleEvent.run.state.defenders;
                const bool noPoint = defender && !castleEvent.run.state.pointLost.empty() &&
                                     std::all_of(castleEvent.run.state.pointLost.begin(), castleEvent.run.state.pointLost.end(), [](bool lost) { return lost; });
                if (!noPoint) Respawn(p->slot);
            }
        }
        std::vector<sim::CastlePlayer> ps = CastlePlayers();
        const auto sideOf = [&](uint8_t slot, uint32_t fallback) { return sim::CastleSideOf(castleEvent.run.state, slot, fallback); };
        // Each attacker side's members in the event (its slots with a kept side): a new one in Live adds 2 tickets.
        const auto membersBySide = [&] {
            std::map<uint32_t, uint32_t> n;
            for (const sim::CastlePlayer& p : ps)
                if (castleEvent.run.state.slotSide.count(p.slot) != 0 && sideOf(p.slot, p.side) != castleEvent.run.state.defenders) ++n[sideOf(p.slot, p.side)];
            return n;
        };
        // An attacker's death in Live costs its side a ticket.
        if (fight.round.phase == sim::RoundPhase::Live)
            for (const sim::CastlePlayer& p : ps) {
                const sim::FighterState& f = fight.fighters[p.slot];
                const uint32_t side = sideOf(p.slot, p.side);
                if (!f.dead || castleEvent.run.wasDead[p.slot] || side == castleEvent.run.state.defenders || castleEvent.run.state.slotSide.count(p.slot) == 0) continue;
                if (const auto it = castleEvent.run.tickets.find(side); it != castleEvent.run.tickets.end()) --it->second;
            }
        for (const sim::CastlePlayer& p : ps) castleEvent.run.wasDead[p.slot] = fight.fighters[p.slot].dead;
        // A defender's party invite makes a defender (castle-siege.md "Roles: the claim at the hall").
        if (castleEvent.run.state.defenders != 0)
            for (const sim::CastlePlayer& p : ps)
                if (p.side == castleEvent.run.state.defenders && castleEvent.run.state.slotSide.count(p.slot) != 0 && castleEvent.run.state.slotSide[p.slot] != castleEvent.run.state.defenders) {
                    castleEvent.run.state.slotSide[p.slot] = castleEvent.run.state.defenders;
                    fight.fighters[p.slot].team = sim::kSiegeDefenders;
                    Log::Info("Castle: slot {} joins the defenders' party", p.slot);
                    SendRoster();
                }

        const sim::CastleStep step = sim::StepCastleEvent(castleEvent.run.state, *castleEvent.plan, ps, tick, rules);
        // Sides: the fight's friendly-fire rule reads them (attacker sides hurt each other); a new member is in the roster.
        for (const sim::CastlePlayer& p : ps) {
            const auto it = castleEvent.run.state.slotSide.find(p.slot);
            fight.fighters[p.slot].side = it != castleEvent.run.state.slotSide.end() ? it->second : 0;
        }
        if (castleEvent.run.state.slotSide.size() != castleEvent.run.sidesKept) {
            castleEvent.run.sidesKept = castleEvent.run.state.slotSide.size();
            SendRoster();
        }
        if (step.claimed) {
            for (const sim::CastlePlayer& p : ps) fight.fighters[p.slot].team = sideOf(p.slot, p.side) == castleEvent.run.state.defenders ? sim::kSiegeDefenders : sim::kSiegeAttackers;
            CastleLever(1);   // the Great Winch: G2's 2 portcullises drop
            CastleLever(3);
            for (const uint8_t slot : step.moveOut) Respawn(slot);
            fight.round.phase = sim::RoundPhase::Muster;
            fight.round.phaseEndTick = tick + rules.musterTicks;
            Log::Info("Castle: side {} claims the castle at tick {}{}; {} moved out", castleEvent.run.state.defenders, tick, step.tieBreak ? " (the tie-break)" : "",
                      step.moveOut.size());
            SendRound();
            SendRoster();
        }
        if (step.live) {
            fight.round.phase = sim::RoundPhase::Live;
            fight.round.phaseEndTick = tick + Rules().roundTicks;
            fight.round.holdSince = 0;
            uint32_t defenders = 0;
            std::map<uint32_t, uint32_t> sizes;
            for (const sim::CastlePlayer& p : ps) {
                const uint32_t side = sideOf(p.slot, p.side);
                if (side == castleEvent.run.state.defenders) ++defenders;
                else if (sim::InDome(*castleEvent.plan, p.feet)) ++sizes[side];
            }
            castleEvent.run.tickets.clear();
            for (const auto& [side, n] : sizes) castleEvent.run.tickets[side] = sim::CastleTickets(defenders, n);
            castleEvent.run.members = membersBySide();
            Log::Info("Castle: live at tick {}: {} defender(s), {} attacker side(s)", tick, defenders, sizes.size());
            SendRound();
        }
        if (fight.round.phase == sim::RoundPhase::Live && !step.live) {
            // A side that enters the dome in Live gets its tickets; a new member of a side adds 2.
            uint32_t defenders = 0;
            for (const sim::CastlePlayer& p : ps) defenders += sideOf(p.slot, p.side) == castleEvent.run.state.defenders ? 1u : 0u;
            for (const auto& [side, n] : membersBySide()) {
                auto& seen = castleEvent.run.members[side];
                if (castleEvent.run.tickets.count(side) == 0) castleEvent.run.tickets[side] = sim::CastleTickets(defenders, n);
                else if (n > seen) castleEvent.run.tickets[side] += int32_t(2 * (n - seen));
                seen = std::max(seen, n);
            }
        }
        if (step.reopened) {
            fight.round = sim::Round{};
            for (const sim::CastlePlayer& p : ps) fight.fighters[p.slot].team = sim::kSiegeAttackers;
            castleEvent.run.tickets.clear();
            castleEvent.run.members.clear();
            CastleGatesUp();
            Log::Info("Castle: no attacker came; open again at tick {}", tick);
            SendRound();
        }
        for (const uint32_t k : step.pointsChanged) {
            Log::Info("Castle: the defenders' point {} {} at tick {}", k + 1, castleEvent.run.state.pointLost[k] ? "lost" : "regained", tick);
            if (castleEvent.compass) castleEvent.compass->OnPoint(k, castleEvent.plan->defenders[k].at, castleEvent.run.state.pointLost[k], tick);
        }
        // The leave rule: a member who crosses the dome outward within 5 s of damage from another side dies, credited to
        // that side (castle-siege.md "Entry: walk in from the open world").
        for (const uint8_t slot : step.left) {
            const sim::FighterState& f = fight.fighters[slot];
            if (fight.round.phase != sim::RoundPhase::Live || f.dead || !f.spawned || f.lastAttacker == 0 || tick - f.lastAttackTick > rules.leaveTicks) continue;
            if (CastleSide(uint8_t(f.lastAttacker - 1)) == CastleSide(slot)) continue;
            Log::Info("Castle: slot {} left the dome under fire at tick {}", slot, tick);
            DealDamage({static_cast<uint8_t>(slot + 1), f.lastAttacker, 999, static_cast<uint8_t>(sim::DamageCause::Leave)});
        }
        if (step.abandonedChanged) {
            Log::Info("Castle: {} at tick {}", castleEvent.run.state.abandoned ? "abandoned: the hold needs 10 s" : "a defender is back inside", tick);
            SendRound();
        }
        StepCompass(ps);
        if (step.forfeit && fight.round.phase == sim::RoundPhase::Live) {
            // Forfeit (castle-siege.md "Win conditions" 5): the attacker side with the most credited kills wins; no attacker
            // side left: nobody does.
            std::map<uint32_t, uint32_t> kills;
            for (const sim::CastlePlayer& p : ps) kills[CastleSide(p.slot)] += fight.fighters[p.slot].kills;
            const uint32_t side = sim::CastleForfeitWinner(castleEvent.run.state, ps, kills);
            fight.round.phase = sim::RoundPhase::Ended;
            fight.round.end = sim::RoundEnd::Forfeit;
            fight.round.winner = side != 0 ? sim::kSiegeAttackers : sim::kDraw;
            fight.round.phaseEndTick = tick + Rules().endTicks;
            castleEvent.run.state.phase = sim::CastlePhase::Ended;
            castleEvent.run.winnerSide = sim::CastleSideTag(castleEvent.run.state, side);
            Log::Info("Castle: no defender in the dome for {} s; side {} wins by forfeit at tick {}", rules.forfeitTicks / 60, side, tick);
            if (side != 0) Log::Info("Round: team 2 wins by forfeit at tick {} (siege)", tick);
            else Log::Info("Round: nobody wins by forfeit at tick {} (siege)", tick);
            SendRound();
        }
        if (fight.round.phase == sim::RoundPhase::Live || fight.round.phase == sim::RoundPhase::Ended) {
            ps = CastlePlayers();
            // Broken: every attacker side out of tickets and nobody of it alive.
            if (fight.round.phase == sim::RoundPhase::Live && !castleEvent.run.tickets.empty()) {
                bool broken = true;
                for (const auto& [side, left] : castleEvent.run.tickets) broken = broken && left <= 0;
                for (const sim::CastlePlayer& p : ps)
                    broken = broken && !(p.alive && castleEvent.run.state.slotSide.count(p.slot) != 0 && sideOf(p.slot, p.side) != castleEvent.run.state.defenders);
                if (broken) {
                    fight.round.phase = sim::RoundPhase::Ended;
                    fight.round.end = sim::RoundEnd::Broken;
                    fight.round.winner = sim::kSiegeDefenders;
                    castleEvent.run.state.phase = sim::CastlePhase::Ended;
                    fight.round.phaseEndTick = tick + Rules().endTicks;
                    Log::Info("Round: team 1 wins by broken at tick {} (siege)", tick);
                    SendRound();
                    return;
                }
            }
            // Held: exactly one attacker side in the sanctum and no defender; two sides contest it (the hold breaks).
            std::vector<bool> inSanctum;
            const voxel::World& w = zone->simulation->World();
            for (const sim::CastlePlayer& p : ps) inSanctum.push_back(sim::InSanctum(tmpl, w.WorldToVoxel(glm::dvec3(p.feet))));
            const std::vector<uint32_t> holders = sim::CastleSidesIn(castleEvent.run.state, ps, inSanctum);
            std::array<uint32_t, 2> teams = TeamsInSanctum();
            if (holders.size() > 1) teams[sim::kSiegeDefenders - 1] = std::max(teams[sim::kSiegeDefenders - 1], 1u);
            // A hold is one side's: another side that takes over the sanctum on the same tick starts its own.
            const uint32_t holder = holders.size() == 1 ? holders.front() : 0;
            if (holder != 0 && castleEvent.run.holdSide != 0 && holder != castleEvent.run.holdSide) fight.round.holdSince = 0;
            castleEvent.run.holdSide = holder;
            sim::FightRules held = Rules();
            held.holdTicks = sim::CastleHoldTicks(castleEvent.run.state, Rules().holdTicks, rules);
            held.forfeitTicks = std::numeric_limits<uint32_t>::max();   // the event's own Forfeit (above) replaces the team rule
            const uint32_t holdBefore = fight.round.holdSince;
            const sim::RoundPhase before = fight.round.phase;
            const sim::RoundStep rs = sim::StepRound(fight.round, held, tick, TeamPlayers(), fight.felled, teams);
            if (fight.round.holdSince != holdBefore) LogHold(holdBefore);
            if (before == sim::RoundPhase::Live && fight.round.phase == sim::RoundPhase::Ended && fight.round.end == sim::RoundEnd::Held) {
                // The winner and the escaped defenders (alive outside the curtain) for the result.
                castleEvent.run.winnerSide = sim::CastleSideTag(castleEvent.run.state, castleEvent.run.holdSide);
                castleEvent.run.escaped = 0;
                for (const sim::CastlePlayer& p : ps)
                    if (p.alive && sideOf(p.slot, p.side) == castleEvent.run.state.defenders && !castleEvent.plan->curtain.Holds(p.feet)) ++castleEvent.run.escaped;
                Log::Info("Castle: side {} held the sanctum at tick {}; {} defender(s) escaped", castleEvent.run.holdSide, tick, castleEvent.run.escaped);
            }
            // The event ends with the round: no Abandoned rule, no point changes and no leave deaths after it ([castle-8]
            // resets castleEvent.run.state for the next event).
            if (before != sim::RoundPhase::Ended && fight.round.phase == sim::RoundPhase::Ended) castleEvent.run.state.phase = sim::CastlePhase::Ended;
            if (rs.changed) SendRound();
            if (rs.sessionOver) {
                fight.sessionOver = true;
                Log::Info("Round: session over at tick {}", tick);
                Log::Info("{}", FightLineOf(stats));
                if (Rules().endSession) fight.endNow = true;
            }
        }
        // The castle tail of the RoundUpdate: sent when it changes (the claim's progress in 30-tick steps).
        castleEvent.run.view = sim::MakeCastleEventView(castleEvent.run.state, *castleEvent.plan, castleEvent.run.tickets, rules);
        castleEvent.run.view.escaped = castleEvent.run.escaped;
        castleEvent.run.view.winnerSide = castleEvent.run.winnerSide;
        sim::CastleEventView coarse = castleEvent.run.view;
        coarse.claimTicks = uint16_t(coarse.claimTicks / 30 * 30);
        if (!(coarse == castleEvent.run.viewSent)) {
            castleEvent.run.viewSent = coarse;
            SendRound();
        }
    }

    void Server::Impl::StepRoundAndLives() {
        if (Rules().castleEvent) return StepCastle();
        const uint32_t tick = Tick();
        for (const auto& [id, p] : PlayersBySlot()) {
            sim::FighterState& f = fight.fighters[p->slot];
            if (!f.spawned) continue;
            if (!f.dead) sim::TickCharges(f, Rules(), tick);
            else if (tick >= f.respawnTick) Respawn(p->slot);
        }
        if (Rules().mode == sim::GameMode::Felling && fight.round.phase == sim::RoundPhase::Live && tick % 30 == 0) CheckCrowns();
        const sim::RoundPhase phaseBefore = fight.round.phase;
        const uint32_t holdBefore = fight.round.holdSince;
        const std::array<uint32_t, 2> inSanctum = Rules().mode == sim::GameMode::Siege ? TeamsInSanctum() : std::array<uint32_t, 2>{};
        const sim::RoundStep step = sim::StepRound(fight.round, Rules(), tick, TeamPlayers(), fight.felled, inSanctum);
        if (fight.round.holdSince != holdBefore) LogHold(holdBefore);
        if (step.startLives) {
            // The round begins: every player at its team's spawn, health and charges full, scores 0.
            for (const auto& [id, p] : PlayersBySlot()) {
                sim::FighterState& f = fight.fighters[p->slot];
                f.kills = f.deaths = 0;
                Respawn(p->slot);
            }
            fight.felled = {false, false};
            SendRoster();
        }
        // Review of [wp-7]: the towers stand whole when the round goes Live (the warmup's free casts and the
        // countdown's could cut a crown before it, and the first crown check ended the round).
        if (phaseBefore != sim::RoundPhase::Live && fight.round.phase == sim::RoundPhase::Live) {
            BuildFellingTowers();
            fight.felled = {false, false};
        }
        if (step.changed) SendRound();
        if (step.sessionOver) {
            fight.sessionOver = true;
            Log::Info("Round: session over at tick {}", tick);
            Log::Info("{}", FightLineOf(stats));
            if (Rules().endSession) fight.endNow = true;
        }
    }

    Snapshot::Fight Server::Impl::OwnerFightOf(uint8_t slot) const {
        Snapshot::Fight o;
        // The leash held this player at its zone's edge within the last second (protocol 30; with or without a fight).
        const Peer* peer = PeerOfSlot(static_cast<uint8_t>(slot + 1));
        const uint8_t leashed = peer != nullptr && peer->leashWallTick != 0 && Tick() - peer->leashWallTick < 60 ? Snapshot::Fight::kLeashed : 0;
        o.flags = leashed;
        if (!Lives()) return o;                             // health 100, charges 0, flags: the leash only
        const sim::FighterState& f = fight.fighters[slot];
        const uint32_t tick = Tick();
        o.health = static_cast<uint8_t>(std::clamp<int>(f.health, 0, 255));
        o.charges = f.charges;
        o.chargeTicks = f.nextChargeTick > tick ? static_cast<uint8_t>(std::min<uint32_t>(f.nextChargeTick - tick, 255)) : 0;
        o.flags = static_cast<uint8_t>((f.dead ? Snapshot::Fight::kDead : 0) | (f.spawned && tick < f.protectedUntil ? Snapshot::Fight::kProtected : 0) |
                                       (!f.spawned ? Snapshot::Fight::kSpectator : 0) | leashed);
        o.respawnTicks = f.dead && f.respawnTick > tick ? static_cast<uint8_t>(std::min<uint32_t>(f.respawnTick - tick, 255)) : 0;
        o.lifeSeq = f.lifeSeq;
        o.hits = f.hits;
        o.killSeq = f.killSeq;
        o.breath = f.breath.Share();
        return o;
    }

    uint8_t Server::Impl::RemoteFightOf(uint8_t slot) const {
        if (!Lives()) return 100;
        const sim::FighterState& f = fight.fighters[slot];
        return static_cast<uint8_t>(std::clamp<int>(f.health, 0, 127) | (f.dead ? RemotePlayer::kDeadBit : 0));
    }

    void Server::Impl::BuildFellingTowers() {
        if (Rules().mode != sim::GameMode::Felling) return;
        const voxel::World& w = zone->simulation->World();
        const float vs = w.VoxelSize();
        const bool first = fight.towerOps.empty();
        if (first) {
            // The towers' boxes are found once, on the generated ground (a later raycast would meet the tower).
            for (int t = 0; t < 2; ++t) {
                const glm::vec2 at = Rules().towers[t];
                const voxel::WorldRayHit hit = w.Raycast(glm::dvec3(at.x, static_cast<double>(region.heightRange.y) - 0.5, at.y),
                                                         glm::vec3(0.0f, -1.0f, 0.0f), 256.0f);
                const int32_t ground = hit.hit ? hit.voxel.y + 1 : w.WorldToVoxel(glm::dvec3(at.x, 0.0, at.y)).y;
                const sim::FellingTower tower = sim::BuildFellingTower(w, zone->simulation->WorldMaterialIds(), at, vs, ground);
                fight.towerOps.insert(fight.towerOps.end(), tower.ops.begin(), tower.ops.end());
                fight.crowns[t] = {tower.crownMin, tower.crownMax, 0};
            }
        }
        // Built again when the round goes Live: the same boxes, applied and sent as any stream operation.
        for (const sim::WorldOp& op : fight.towerOps) {
            const sim::OpResult r = sim::ApplyOp(zone->simulation->World(), op);
            if (!CheckOp(r)) {
                if (failed) return;
                continue;   // refused whole in a sim zone (CheckOp): nothing changed, nothing sent
            }
            EmitOp(op, r);
        }
        for (int t = 0; t < 2; ++t) {
            fight.crowns[t].voxels = sim::CountSolid(w, fight.crowns[t].min, fight.crowns[t].max);
            if (first)
                Log::Info("Felling: tower {} at ({:.1f}, {:.1f}), crown {} voxels", t + 1, Rules().towers[t].x, Rules().towers[t].y, fight.crowns[t].voxels);
        }
        if (!first) Log::Info("Felling: both towers built again at tick {}", Tick());
    }

    void Server::Impl::CheckCrowns() {
        const voxel::World& w = zone->simulation->World();
        for (int t = 0; t < 2; ++t) {
            if (fight.felled[t] || fight.crowns[t].voxels == 0) continue;
            const uint32_t count = sim::CountSolid(w, fight.crowns[t].min, fight.crowns[t].max);
            if (static_cast<uint64_t>(count) * 5 < fight.crowns[t].voxels) {
                fight.felled[t] = true;
                Log::Info("Felling: team {}'s crown fell at tick {} ({} of {} voxels left)", t + 1, Tick(), count, fight.crowns[t].voxels);
            }
        }
    }

    std::string FightLineOf(const ServerStats& st) {
        return std::format("Fight: kills {}, deaths {}, damage events {}, damage {} hp, refused dead {}, no charge {}, respawns {}", st.kills,
                           st.deaths, st.damageEvents, st.damageTotal, st.castsRefusedDead, st.castsRefusedNoCharge, st.respawns);
    }

    const sim::Round& Server::RoundState() const { return m_Impl->fight.round; }
    const sim::FighterState& Server::Fighter(uint8_t slot) const { return m_Impl->fight.fighters[slot]; }
    bool Server::SessionOver() const { return m_Impl->fight.sessionOver; }
    std::string Server::FightLine() const { return FightLineOf(m_Impl->stats); }
}

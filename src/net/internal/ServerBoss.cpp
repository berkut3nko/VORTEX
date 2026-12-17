module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.fx;
import vortex.voxel;
import vortex.scene;
import vortex.sim;
import :server_impl;

// Server::Impl: the dragon's fight on the summit tower (engine/docs/design/summit-tower.md "The fight"). The server's, as
// the goblins and the gang: it steps the boss in the sim zone that holds the arena, every damage goes through DealDamage
// (DamageCause::Boss), the landing's push is a zone sent ahead, and the clients get a BossStatus when the view changes.
namespace vortex::net {
    using namespace detail;

    namespace {
        constexpr uint32_t kBossHealthTicks = 6;       // a view that differs in its health only goes out 10 times a second
        constexpr float kBossHealthRadius = 150.0f;    // and to the players this near
        constexpr uint32_t kBossResetChunksPerTick = 4;
        constexpr uint32_t kBossRescans = 2, kBossRescanTicks = 300;   // a spell's matter that expires and a fall of stone come late

        bool InBox(const voxel::TowerBox& b, const glm::dvec3& p) {
            return glm::all(glm::greaterThanEqual(p, glm::dvec3(b.min))) && glm::all(glm::lessThan(p, glm::dvec3(b.max)));
        }
    }

    void Server::Impl::StartBoss() {
        if (!settings.session.boss || !region.land) return;
        const voxel::LandGeneratorSettings land = sim::RegionLandSettings(region, *region.land, zone->simulation->WorldMaterialIds());
        const voxel::LandStructures structures = voxel::PlanLandStructures(*region.land, land);
        const auto site = std::find_if(structures.sites.begin(), structures.sites.end(),
                                       [](const voxel::LandStructureSite& s) { return s.kind == voxel::LandStructureKind::SummitTower; });
        if (site == structures.sites.end()) {
            Log::Warn("Boss: the land map has no summit tower: no dragon");
            return;
        }
        PlaceBoss(sim::BossArenaOf(voxel::SummitTowerCourseOf(*site)));
        bossRoute = sim::MakeDragonRoute(*region.land, land, static_cast<uint32_t>(region.seed));
        Log::Info("Boss: the dragon of the summit tower: arena at ({:.1f}, {:.1f}, {:.1f}) m, {} health for one player; PvE {}", bossArena.centre.x,
                  bossArena.centre.y, bossArena.centre.z, bossRules.health, Rules().pve ? "on" : "off");
    }

    void Server::Impl::PlaceBoss(const sim::BossArena& arena) {
        boss = sim::Boss{};
        bossSent = boss.view;
        bossArena = arena;
        bossOn = true;
        bossDead = 0;
        bossReset.clear();
        bossRescans = 0;
        bossStompZone = 0;
    }

    void Server::Impl::StepBoss() {
        if (!bossOn) return;
        const auto start = std::chrono::steady_clock::now();
        const uint32_t tick = Tick();
        if (!bossReset.empty()) StepBossReset();
        Zone* holder = FoeZone(bossArena.centre);
        {
            ZoneScope scope(*this, holder != nullptr ? *holder : SpawnZone());
            const std::vector<sim::GoblinTarget> targets = holder != nullptr ? FoeTargets(*holder) : std::vector<sim::GoblinTarget>{};
            // A rescan waits while somebody stands there: it would take the stone under the feet of the party.
            if (bossReset.empty() && bossRescans > 0 && tick >= bossRescanTick && !sim::BossFighting(boss.view.state) &&
                std::none_of(targets.begin(), targets.end(), [&](const sim::GoblinTarget& t) { return t.alive && bossArena.OnArena(t.feet); })) {
                --bossRescans;
                bossRescanTick = tick + kBossRescanTicks;
                bossReset = BossEditedChunks();
                bossStats.resetChunks += static_cast<uint32_t>(bossReset.size());
            }
            const sim::BossView before = boss.view;
            sim::BossEvents events;
            sim::StepBoss(boss, bossArena, zone->simulation->World(), targets, tick, events, bossRoute.Valid() ? &bossRoute : nullptr, bossRules);
            if (events.started) {
                bossRescans = 0;   // this fight ends with a reset of its own
                Log::Info("Boss: the dragon wakes at tick {}", tick);
            }
            if (events.lost)
                Log::Info("Boss: the party lost at tick {}: the dragon kept {} of {} health in phase {}", tick, before.health, before.maxHealth, before.phase);
            for (const sim::Zone& z0 : events.zones) {
                if (!Lives() || failed) break;
                sim::Zone z = z0;
                z.zoneId = sim::TakeFreeZoneId(zone->castContext, zone->simulation->Zones());
                if (z.zoneId == 0 || !zone->simulation->Zones().Insert(z)) continue;
                Emit(ZoneStartEvent{z});
                ++stats.zonesEmitted;
                bossStompZone = z.zoneId;
            }
            if (bossStompZone != 0 && boss.view.state != sim::BossState::Land) {
                if (boss.view.state != sim::BossState::Charge) EndZoneEarly(bossStompZone, tick);   // it broke off in the air: nothing lands
                bossStompZone = 0;
            }
            for (const sim::BossHit& h : events.hits) DealDamage({h.player, 0, h.amount, static_cast<uint8_t>(sim::DamageCause::Boss)});
            for (const uint8_t player : events.rescues) BossRescue(player);
            if (events.reset) BeginBossReset();
        }
        DriveBossSeal();
        SendBoss();
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        bossStats.stepSeconds += seconds;
        bossStats.stepMax = std::max(bossStats.stepMax, seconds);
        ++bossStats.steps;
    }

    void Server::Impl::BossRescue(uint8_t player) {
        Peer* p = PeerOfSlot(player);
        if (p == nullptr || !p->player) return;
        BossMove(*p, glm::dvec3(bossArena.gather));
        ++bossStats.rescues;
        Log::Info("Boss: slot {} fell past the gallery: back to it with {} health", p->slot, fight.fighters[p->slot].health);
    }

    void Server::Impl::BossMove(Peer& p, const glm::dvec3& feet) {
        sim::FighterState& f = fight.fighters[p.slot];
        const int16_t health = f.health;
        const uint32_t protectedUntil = f.protectedUntil;
        ZoneScope scope(*this, ZoneOf(p));
        ResetNewLife(p, feet);   // the client takes the place as a new life's, not as a correction
        f.health = health;
        f.protectedUntil = protectedUntil;
    }

    void Server::Impl::BossLeave(uint8_t slot) {
        bossDead &= ~(1u << slot);
        boss.members &= ~(1u << slot);
    }

    bool Server::Impl::BossAllies(uint8_t a, uint8_t b) const {
        return bossOn && sim::BossFighting(boss.view.state) && boss.Member(static_cast<uint8_t>(a + 1)) && boss.Member(static_cast<uint8_t>(b + 1));
    }

    void Server::Impl::BossDeath(uint8_t slot) {
        if (!bossOn || !sim::BossFighting(boss.view.state) || !boss.Member(static_cast<uint8_t>(slot + 1))) return;
        fight.fighters[slot].respawnTick = Tick() + bossRules.respawnTicks;
        bossDead |= 1u << slot;
        ++bossStats.deaths;
        Log::Info("Boss: slot {} falls in the fight at tick {}", slot, Tick());
    }

    std::optional<glm::dvec3> Server::Impl::BossSpawn(uint8_t slot) {
        if ((bossDead >> slot & 1u) == 0) return std::nullopt;
        bossDead &= ~(1u << slot);
        return glm::dvec3(bossArena.gather) + glm::dvec3(0.0, 0.05, 0.0);
    }

    std::vector<sim::SpellStopper> Server::Impl::BossVolumes() const {
        if (!bossOn) return {};
        return sim::BossStoppers(boss.view, bossArena, Tick(), bossRoute.Valid() ? &bossRoute : nullptr, bossRules);
    }

    void Server::Impl::DealBossDamage(const sim::DamageEvent& event) {
        if (!bossOn) return;
        const uint8_t phase = boss.view.phase;
        bool killed = false;
        const int16_t taken = sim::DamageBoss(boss, bossArena, event.amount, event.source, Tick(), killed, bossRules);
        if (taken == 0) return;
        if (event.source != 0 && PeerOfSlot(event.source) != nullptr) {
            sim::FighterState& f = fight.fighters[event.source - 1];
            f.hits = static_cast<uint8_t>(f.hits + 1);
            if (killed) f.killSeq = static_cast<uint8_t>(f.killSeq + 1);
        }
        if (killed)
            Log::Info("Boss: the dragon is slain at tick {} by slot {} after {:.1f} s", Tick(), event.source - 1, static_cast<double>(boss.lastWinTicks) / 60.0);
        else if (boss.view.phase != phase)
            Log::Info("Boss: phase {} at tick {}: {} of {} health", boss.view.phase, Tick(), boss.view.health, boss.view.maxHealth);
    }

    void Server::Impl::DriveBossSeal() {
        if (!buildingDoors || Tick() % sim::kDoorStepTicks != 7) return;   // in the tick of the step that builds it
        for (const sim::BuildingDoor& d : *buildingDoors) {
            if (d.trap != sim::TrapKind::Seal) continue;
            for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
                if (!z->doors.Doors().contains(d.key)) continue;
                ZoneScope scope(*this, *z);
                if (const std::optional<sim::MechanismChange> c = z->doors.DriveSeal(*zone->simulation, d.key, boss.view.sealed, Tick() + sim::kSlabLeadTicks)) {
                    EmitMechanismChanges({&*c, 1});
                    ++bossStats.sealMoves;
                }
            }
        }
    }

    void Server::Impl::BeginBossReset() {
        const voxel::TowerBox box = bossArena.FightBox();
        uint32_t bodies = 0, ropes = 0;
        for (const std::unique_ptr<Zone>& z : zoneSet.zones) {
            ZoneScope scope(*this, *z);
            const auto [b, r] = ClearBodies([&](const glm::dvec3& at) { return InBox(box, at); }, false);
            bodies += b;
            ropes += r;
        }
        bossReset = BossEditedChunks();
        bossRescans = kBossRescans;
        bossRescanTick = Tick() + kBossRescanTicks;
        ++bossStats.resets;
        bossStats.resetChunks += static_cast<uint32_t>(bossReset.size());
        Log::Info("Boss: the arena is made new from tick {}: {} edited chunks, {} bodies, {} ropes", Tick(), bossReset.size(), bodies, ropes);
    }

    std::vector<glm::ivec3> Server::Impl::BossEditedChunks() const {
        const voxel::TowerBox box = bossArena.FightBox();
        const double chunk = static_cast<double>(voxel::kChunkSize) * static_cast<double>(SpawnZone().simulation->World().VoxelSize());
        std::vector<glm::ivec3> chunks;
        for (const auto& [c, seq] : eventLog.modified)
            if (InBox(box, (glm::dvec3(c) + 0.5) * chunk)) chunks.push_back(c);
        // Taken from the back: the lowest first.
        std::sort(chunks.begin(), chunks.end(), [](const glm::ivec3& a, const glm::ivec3& b) { return std::tie(b.y, b.z, b.x) < std::tie(a.y, a.z, a.x); });
        return chunks;
    }

    void Server::Impl::StepBossReset() {
        std::vector<glm::ivec3> batch;
        while (!bossReset.empty() && batch.size() < kBossResetChunksPerTick) {
            const glm::ivec3 c = bossReset.back();
            const bool install = AnyZoneHolds(c);
            if (install && !ZonesCanTake(c)) break;   // a full store: at a later tick
            bossReset.pop_back();
            if (!eventLog.modified.contains(c)) continue;
            MakeChunkPristine(c, install);
            batch.push_back(c);
            for (auto& [id, p] : peerTable.peers) {
                if (!p.joined || !p.hasWindow || !p.window.Contains(c)) continue;
                QueueChunk(p, c);
                p.resetHold.insert(c);
            }
        }
        if (batch.empty()) return;
        for (const uint8_t slot : peerTable.joinedSlots) {
            Peer& p = *peerTable.slotPeer[slot];
            const sim::FighterState& f = fight.fighters[slot];
            if (!p.player || (Lives() && (f.dead || !f.spawned))) continue;   // the dead wait for their respawn
            ZoneScope scope(*this, ZoneOf(p));
            if (const std::optional<glm::vec3> feet = sim::LiftedOut(zone->simulation->World(), p.player->state.position, batch))
                BossMove(p, glm::dvec3(*feet) + glm::dvec3(0.0, 0.05, 0.0));
        }
    }

    void Server::Impl::SendBoss() {
        sim::BossView seen = boss.view;
        const bool health = seen.health != bossSent.health || seen.maxHealth != bossSent.maxHealth;
        seen.health = bossSent.health;
        seen.maxHealth = bossSent.maxHealth;
        const bool changed = seen != bossSent;
        const bool healthDue = health && Tick() % kBossHealthTicks == 0;
        std::vector<uint8_t> bytes;
        for (auto& [id, p] : peerTable.peers) {
            if (!p.joined || !p.player || p.closing) continue;
            const bool near = glm::length(p.player->state.position - bossArena.centre) < kBossHealthRadius;
            if (healthDue && !changed && !near) {
                p.bossSent = false;   // it hears the health when it comes near, or with the next change
                continue;
            }
            const bool first = !p.bossSent && (near || !p.bossHeard);
            if (!first && !changed && !healthDue) continue;
            p.bossHeard = true;
            p.bossSent = true;
            if (bytes.empty()) bytes = Encode(BossStatus{boss.view});
            ++bossStats.messages;
            bossStats.bytes += bytes.size();
            Send(id, Channel::Events, bytes);
        }
        if (changed || healthDue) bossSent = boss.view;
    }

    bool Server::WakesInTheGallery(uint8_t slot) const { return (m_Impl->bossDead >> slot & 1u) != 0; }

    std::string Server::BossLine() const {
        const Impl& s = *m_Impl;
        if (!s.bossOn) return {};
        const sim::Boss& b = s.boss;
        const auto by = [&](sim::BossAttackKind k) { return b.hitsBy[static_cast<size_t>(k)]; };
        return std::format("Boss: {} in phase {}, {} of {} health; fights {}, won {} (the last in {:.1f} s), lost {}; attacks {}, fires {}; hits on players {} "
                           "(strafe {}, bite {}, breath {}, stomp {}, floor {}), {} hp dealt, {} hp taken, deaths {}, rescues {}; seal moves {}; resets {} ({} chunks); "
                           "step {:.4f} ms mean, {:.3f} ms max, {} messages ({} B)",
                           sim::ToString(b.view.state), b.view.phase, b.view.health, b.view.maxHealth, b.fights, b.wins, static_cast<double>(b.lastWinTicks) / 60.0,
                           b.losses, b.attacks, b.fires, b.hits, by(sim::BossAttackKind::Strafe), by(sim::BossAttackKind::Bite), by(sim::BossAttackKind::Breath),
                           by(sim::BossAttackKind::Stomp), by(sim::BossAttackKind::Floor), s.bossStats.damage, b.damageTaken, s.bossStats.deaths, s.bossStats.rescues,
                           s.bossStats.sealMoves, s.bossStats.resets, s.bossStats.resetChunks,
                           s.bossStats.steps > 0 ? s.bossStats.stepSeconds * 1000.0 / static_cast<double>(s.bossStats.steps) : 0.0, s.bossStats.stepMax * 1000.0,
                           s.bossStats.messages, s.bossStats.bytes);
    }

    const sim::Boss& Server::Dragon() const { return m_Impl->boss; }
    const sim::BossArena& Server::DragonArena() const { return m_Impl->bossArena; }
    void Server::PlaceDragon(const sim::BossArena& arena, const sim::BossRules& rules) {
        m_Impl->bossRules = rules;
        m_Impl->PlaceBoss(arena);
    }
}

module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import :cellset;
import :castplan;

// The cast pipeline's follow-ups (magic.md "The cast pipeline"): RunScheduled runs what CastSpell scheduled, the runes,
// the hazard scan, the expiries and the site checks; SpawnAreasOf (cleanup.md R5: out of Cast.cpp).

namespace vortex::sim {

    using namespace castplan;

    namespace {
        constexpr uint8_t kLavaCause = 3;   // sim::DamageCause::Lava
        constexpr uint8_t kFrostCause = 10;  // sim::DamageCause::Frost
        constexpr uint8_t kBlastCause = 1;  // sim::DamageCause::Blast
        SpellDamage GoblinSpellHit(uint16_t goblin, uint16_t amount, uint8_t caster, SpellId spell, uint8_t cause = kBlastCause) {
            return SpellDamage{0, amount, caster, spell, cause, goblin};
        }
        void RunRunes(Simulation& simulation, const SpellTable& table, CastContext& ctx, uint32_t tick, std::span<const SpellTarget> targets,
                      ScheduledResult& out);
        void RunFrost(Simulation& simulation, const SpellTable& table, CastContext& ctx, uint32_t tick, std::span<const SpellTarget> targets,
                      std::span<const SpellStopper> goblins, const std::map<uint8_t, uint16_t>& hazards, ScheduledResult& out);
    }

    ScheduledResult RunScheduled(Simulation& simulation, const SpellTable& table, CastContext& ctx, uint32_t tick,
                                 std::span<const SpellTarget> targets, std::span<const SpellStopper> goblins) {
        ScheduledResult out;
        voxel::World& world = simulation.World();
        const voxel::MaterialLibrary& materials = simulation.Materials();
        const double q = QPerMetre(world);

        // 1. Due follow-ups, in (tick, seq) order.
        size_t due = 0;
        while (due < ctx.schedule.size() && ctx.schedule[due].tick <= tick) ++due;
        std::vector<ScheduledAction> actions(std::make_move_iterator(ctx.schedule.begin()),
                                             std::make_move_iterator(ctx.schedule.begin() + static_cast<std::ptrdiff_t>(due)));
        ctx.schedule.erase(ctx.schedule.begin(), ctx.schedule.begin() + static_cast<std::ptrdiff_t>(due));
        const size_t firstGroup = out.groups.size();
        for (ScheduledAction& action : actions) {
            const SpellDef& def = table.spells[action.spell < kSpellCount ? action.spell : 0];
            switch (action.kind) {
            case ScheduledKind::Band: {
                glm::ivec3 lo, hi;
                action.op.Bounds(lo, hi);
                if (!glm::all(glm::lessThan(lo, hi))) break;
                // Players and bodies of this tick keep their cells: a band never entombs.
                const FillGuard guard(simulation, ctx.tuning, targets, lo, hi - glm::ivec3(1));
                voxel::VoxelMask mask = action.op.mask;
                const glm::ivec3 size = mask.Size();
                for (int z = 0; z < size.z; ++z)
                    for (int y = 0; y < size.y; ++y)
                        for (int x = 0; x < size.x; ++x)
                            if (mask.Get({x, y, z}) && guard.Takes(action.op.min + glm::ivec3(x, y, z))) mask.Set({x, y, z}, false);
                if (mask.Count() == 0) break;
                AppliedOp applied;
                applied.op = WorldOp::MapMasked(action.op.map, action.op.min, std::move(mask));
                applied.result = ApplyOp(world, applied.op, &applied.edits);
                ctx.registry.Record(action.owner, applied.edits, materials);
                out.groups.push_back(GroupOf(std::move(applied)));
                break;
            }
            case ScheduledKind::Blow: {
                const uint8_t hitMaterial = action.hasHitVoxel ? world.GetVoxel(action.hitVoxel) : uint8_t{0};
                BlastResult blast = BlastAt(simulation, action.op.sphere, action.op.power, hitMaterial);
                // The blow's search could not be known at T_run: it is paid from the structure credit.
                const CastWork work = CastWorkOf(blast);
                ctx.structure.credit -= static_cast<int64_t>(work.search + work.neck);
                out.groups.push_back(std::move(blast));
                break;
            }
            case ScheduledKind::Op: {
                AppliedOp applied;
                applied.op = std::move(action.op);
                applied.result = ApplyOp(world, applied.op, &applied.edits);
                if (action.hasOwner) ctx.registry.Record(action.owner, applied.edits, materials);
                out.groups.push_back(GroupOf(std::move(applied)));
                break;
            }
            case ScheduledKind::Bore: {
                BlastResult carved = Blast(simulation, action.site);
                const CastWork work = CastWorkOf(carved);
                ctx.structure.credit -= static_cast<int64_t>(work.search + work.neck);
                out.groups.push_back(std::move(carved));
                break;
            }
            case ScheduledKind::Hit:
                out.damage.push_back(SpellDamage{action.target, action.damage, action.caster, action.spell});
                if (def.burnTicks > 0) ctx.burning[action.target] = Burning{tick + def.burnTicks, action.caster, action.casterTeam, action.spell};
                break;
            case ScheduledKind::Scorch: {
                Zone region;
                region.shape = action.op.shape;
                for (const SpellTarget& t : targets) {
                    if (t.player == action.caster) continue;   // a team mate takes friendly fire's share (DealDamage)
                    if (!ZoneShapeHolds(region, ToQ(glm::dvec3(t.feet), q))) continue;
                    out.damage.push_back(SpellDamage{t.player, action.damage, action.caster, action.spell});
                    if (def.burnTicks > 0) ctx.burning[t.player] = Burning{tick + def.burnTicks, action.caster, action.casterTeam, action.spell};
                }
                uint16_t struck = 0;   // a foe of several volumes is hit once
                for (const SpellStopper& g : goblins) {   // [foe-1] goblins take the scorch as players do
                    if (g.goblin == struck || !ZoneShapeHolds(region, ToQ(glm::dvec3(g.feet), q))) continue;
                    struck = g.goblin;
                    out.damage.push_back(GoblinSpellHit(g.goblin, action.damage, action.caster, action.spell));
                    if (def.burnTicks > 0) ctx.goblinBurning[g.goblin] = Burning{tick + def.burnTicks, action.caster, action.casterTeam, action.spell};
                }
                break;
            }
            case ScheduledKind::Sweep: {
                std::vector<uint8_t>& hit = ctx.sweepHits[action.sweep];
                for (const SpellTarget& t : targets) {
                    if (t.player == action.caster) continue;   // a team mate takes friendly fire's share (DealDamage)
                    if (std::find(hit.begin(), hit.end(), t.player) != hit.end()) continue;
                    if (!SweepHolds(action.op.shape, ToQ(glm::dvec3(t.feet), q), action.belowQ)) continue;
                    hit.push_back(t.player);
                    out.damage.push_back(SpellDamage{t.player, action.damage, action.caster, action.spell});
                    if (def.burnTicks > 0) ctx.burning[t.player] = Burning{tick + def.burnTicks, action.caster, action.casterTeam, action.spell};
                }
                std::vector<uint16_t>& goblinsHit = ctx.sweepGoblinHits[action.sweep];
                for (const SpellStopper& g : goblins) {   // [foe-1]
                    if (std::find(goblinsHit.begin(), goblinsHit.end(), g.goblin) != goblinsHit.end()) continue;
                    if (!SweepHolds(action.op.shape, ToQ(glm::dvec3(g.feet), q), action.belowQ)) continue;
                    goblinsHit.push_back(g.goblin);
                    out.damage.push_back(GoblinSpellHit(g.goblin, action.damage, action.caster, action.spell));
                    if (def.burnTicks > 0) ctx.goblinBurning[g.goblin] = Burning{tick + def.burnTicks, action.caster, action.casterTeam, action.spell};
                }
                if (action.lastStep) {
                    ctx.sweepHits.erase(action.sweep);
                    ctx.sweepGoblinHits.erase(action.sweep);
                }
                break;
            }
            case ScheduledKind::Splash: {
                const double vs = static_cast<double>(world.VoxelSize());
                const glm::dvec3 centre = glm::dvec3(action.op.sphere.center) / q;
                const double radius = action.op.sphere.radius / 16.0 * vs;
                for (const SpellTarget& t : targets) {
                    if (t.player == action.caster) continue;   // a team mate takes friendly fire's share (DealDamage)
                    if (CapsuleDistance(centre, glm::dvec3(t.feet), ctx.tuning.radius, ctx.tuning.height) > radius) continue;
                    out.damage.push_back(SpellDamage{t.player, action.damage, action.caster, action.spell});
                    // The Fireball's splash sets Burning (Molten Pour's and Pitchfall's have no burnTicks).
                    if (action.burnTicks > 0) ctx.burning[t.player] = Burning{tick + action.burnTicks, action.caster, action.casterTeam, action.spell};
                }
                uint16_t struck = 0;
                for (const SpellStopper& g : goblins) {   // [foe-1] each goblin by its own capsule
                    if (g.goblin == struck || CapsuleDistance(centre, glm::dvec3(g.feet), g.radius, g.height) > radius) continue;
                    struck = g.goblin;
                    out.damage.push_back(GoblinSpellHit(g.goblin, action.damage, action.caster, action.spell));
                    if (action.burnTicks > 0) ctx.goblinBurning[g.goblin] = Burning{tick + action.burnTicks, action.caster, action.casterTeam, action.spell};
                }
                break;
            }
            case ScheduledKind::Shatter: {
                const ShatterResult flood = ShatterFlood(world, ctx.walls, action.op.sphere, def.shatterDepth, def.shatterVisitCap);
                if (flood.cells.empty()) break;
                AppliedOp applied;
                applied.op = MapCellsOp(voxel::Map_Shatter, flood.cells);
                applied.result = ApplyOp(world, applied.op, &applied.edits);
                out.groups.push_back(GroupOf(std::move(applied)));
                break;
            }
            case ScheduledKind::ZoneTick: {
                const Zone* found = simulation.Zones().Find(action.zoneId);
                if (found == nullptr || found->startTick > tick || tick >= found->EndTick()) break;
                const Zone zone = *found;
                if (action.damage > 0) {
                    for (const SpellTarget& t : targets) {
                        if ((zone.teamMask & TeamBit(t.team)) == 0 || ZoneSpares(zone, t.player)) continue;
                        if (!ZoneHoldsFeet(zone, ToQ(glm::dvec3(t.feet), q))) continue;
                        out.damage.push_back(SpellDamage{t.player, action.damage, action.caster, action.spell});
                    }
                    // [foe-1] A zone that deals damage acts on enemies (every damaging zone of the table): goblins are
                    // every caster's enemies.
                    uint16_t struck = 0;
                    for (const SpellStopper& g : goblins) {
                        if (g.goblin == struck || !ZoneHoldsFeet(zone, ToQ(glm::dvec3(g.feet), q))) continue;
                        struck = g.goblin;
                        out.damage.push_back(GoblinSpellHit(g.goblin, action.damage, action.caster, action.spell));
                    }
                }
                if (def.maxBodies == 0) break;
                physics::PhysicsWorld& physics = simulation.Physics();
                scene::Scene& scene = simulation.Scene();
                struct Candidate {
                    int64_t len;
                    uint32_t id;
                    physics::BodyId body;
                    glm::i64vec3 kick;
                };
                std::vector<Candidate> bodies;
                glm::ivec3 boxMin, boxMax;
                ZoneBoundsQ(zone, boxMin, boxMax);
                for (const auto [entity, rigid] : scene.Registry().view<const scene::RigidBody>().each()) {
                    if (rigid.motion != physics::MotionType::Dynamic || !physics.IsValid(rigid.body)) continue;
                    if (scene.Registry().any_of<scene::Held, scene::Mechanism>(entity)) continue;
                    const glm::ivec3 p = ToQ(glm::dvec3(physics.GetState(rigid.body).position), q);
                    if (glm::any(glm::lessThan(p, boxMin)) || glm::any(glm::greaterThan(p, boxMax))) continue;
                    glm::i64vec3 kick;
                    int64_t len = 0;
                    if (!ZoneKick(zone, glm::i64vec3(p), def.zone.rampQ, kick, len)) continue;
                    bodies.push_back({len, static_cast<uint32_t>(entity), rigid.body, kick});
                }
                std::sort(bodies.begin(), bodies.end(), [](const Candidate& a, const Candidate& b) { return std::tie(a.len, a.id) < std::tie(b.len, b.id); });
                if (bodies.size() > def.maxBodies) bodies.resize(def.maxBodies);
                const float cap = static_cast<float>(def.maxBodyKickCmS) / 100.0f;
                for (const Candidate& c : bodies) {
                    glm::vec3 kick = glm::vec3(c.kick) / 100.0f;
                    const float len = glm::length(kick);
                    if (len > cap && len > 0.0f) kick *= cap / len;
                    physics.AddImpulse(c.body, kick * physics.GetMass(c.body));
                    physics.Activate(c.body);
                    ++out.bodiesPushed;
                }
                break;
            }
            }
        }
        // Every op of step 1 that turned a collider into a non-collider gets a site check.
        for (size_t i = firstGroup; i < out.groups.size(); ++i)
            for (const AppliedOp& applied : out.groups[i].ops) ctx.structure.QueueFromEdits(applied.edits, materials);

        // Runes (magic.md spell 13): a rune whose floor turned to air breaks; the first enemy whose feet lie in a live
        // rune bursts it now, its Root, Chill, damage and ice from this tick plus the lead.
        RunRunes(simulation, table, ctx, tick, targets, out);

        // The hazard scan (magic.md "Damage and hazards"): every hazardTicks while slag, pitch or hot metal may lie, the
        // strongest hazard within two voxels of a player's capsule box burns it (pitch over a Hot id), credited to the
        // caster whose matter it is; then Burning; at most hazardCapHpPerSecond in all. Two voxels, not one: a fill leaves
        // the box grown by one voxel free, so matter poured round a player lies one voxel further out.
        std::map<uint8_t, uint16_t> hazards;   // what this scan took from a player: Frost shares its cap
        if (table.hazardTicks > 0 && tick % table.hazardTicks == 0 && (tick <= ctx.hotUntil || !ctx.burning.empty() || !ctx.goblinBurning.empty())) {
            const double vs = static_cast<double>(world.VoxelSize());
            const uint64_t scan = tick / table.hazardTicks;
            // hp/s spread over the scans in integers: the scans of one second add up to it exactly.
            const auto perScan = [&](uint32_t hpPerSecond) {
                const uint64_t a = uint64_t{hpPerSecond} * (scan + 1) * table.hazardTicks / 60, b = uint64_t{hpPerSecond} * scan * table.hazardTicks / 60;
                return static_cast<uint16_t>(a - b);
            };
            std::erase_if(ctx.burning, [&](const auto& entry) {
                return tick >= entry.second.untilTick ||
                       std::none_of(targets.begin(), targets.end(), [&](const SpellTarget& t) {
                           return t.player == entry.first && PlayerWaterAt(&world, t.feet).Depth() < kDouseDepth;
                       });
            });
            for (const SpellTarget& t : targets) {
                uint16_t hazard = 0;
                uint8_t hazardCaster = 0;
                SpellId hazardSpell = kMoltenPour;
                if (tick <= ctx.hotUntil) {
                    const math::AABB bounds = PlayerBounds(t.feet, ctx.tuning);
                    const glm::ivec3 lo = glm::ivec3(glm::floor(glm::dvec3(bounds.min) / vs)) - glm::ivec3(2);
                    const glm::ivec3 hi = glm::ivec3(glm::floor(glm::dvec3(bounds.max) / vs)) + glm::ivec3(2);
                    bool pitch = false, hot = false;
                    for (int z = lo.z; z <= hi.z && !pitch; ++z)
                        for (int y = lo.y; y <= hi.y && !pitch; ++y)
                            for (int x = lo.x; x <= hi.x && !pitch; ++x) {
                                const glm::ivec3 v(x, y, z);
                                const uint8_t id = world.GetVoxel(v);
                                if (id == 0) continue;
                                const uint32_t flags = materials.Get(voxel::kWorldPalette, id).flags;
                                const bool film = (flags & voxel::MaterialFlag_Film) != 0;
                                if (!film && ((flags & voxel::MaterialFlag_Hot) == 0 || hot)) continue;
                                if (!VoxelInBox(v, vs, bounds, 2.0 * vs)) continue;
                                // The caster is not burnt by its own matter; its team takes friendly fire's share (fight.md
                                // "Friendly fire"). Heat's owner (the turn layer) made hot metal; the conjure layer owns slag and pitch.
                                const KnitOwnerInfo* owner = film ? nullptr : ctx.registry.OwnerAt(v, 1);
                                if (owner == nullptr) owner = ctx.registry.OwnerAt(v, 0);
                                const uint8_t caster = owner != nullptr ? owner->caster : uint8_t{0};
                                if (owner != nullptr && t.player == caster) continue;
                                if (film && owner != nullptr && owner->spell >= kSpellCount) continue;   // [foe-7] a fire pot's pitch
                                if (film) pitch = true;
                                else hot = true;
                                hazardCaster = caster;
                                hazardSpell = owner != nullptr && owner->spell < kSpellCount ? owner->spell : (film ? kPitchfall : kMoltenPour);
                            }
                    hazard = pitch ? perScan(table.pitchHpPerSecond) : hot ? uint16_t{table.hazardDamage} : uint16_t{0};
                }
                const uint16_t cap = perScan(table.hazardCapHpPerSecond);
                hazard = std::min(hazard, cap);
                if (hazard > 0) {
                    hazards[t.player] = hazard;
                    out.damage.push_back(SpellDamage{t.player, hazard, hazardCaster, hazardSpell, kLavaCause});
                    ++out.hazardHits;
                }
                if (const auto burn = ctx.burning.find(t.player); burn != ctx.burning.end()) {
                    const uint16_t amount = std::min<uint16_t>(perScan(table.burnHpPerSecond), static_cast<uint16_t>(cap - hazard));
                    if (amount > 0) {
                        out.damage.push_back(SpellDamage{t.player, amount, burn->second.source, burn->second.spell, kLavaCause});
                        ++out.hazardHits;
                    }
                }
            }
            // [foe-1] Burning goblins (no pitch or hot-metal hazard: only the burn of a spell reaches them).
            std::erase_if(ctx.goblinBurning, [&](const auto& entry) {
                return tick >= entry.second.untilTick ||
                       std::none_of(goblins.begin(), goblins.end(), [&](const SpellStopper& g) {
                           return g.goblin == entry.first && PlayerWaterAt(&world, g.feet).Depth() < kDouseDepth;
                       });
            });
            const uint16_t burnNow = std::min(perScan(table.burnHpPerSecond), perScan(table.hazardCapHpPerSecond));
            for (const auto& [goblin, burn] : ctx.goblinBurning)
                if (burnNow > 0) {
                    out.damage.push_back(GoblinSpellHit(goblin, burnNow, burn.source, burn.spell, kLavaCause));
                    ++out.hazardHits;
                }
        }

        // Frost (magic.md "Frost"): every hazardTicks, an Ice Peaks zone whose spikes are all gone ends; a player or goblin in a
        // live one is frosted until frostLingerTicks later; Burning thaws it; from frostDelayTicks after it was first frosted it
        // takes frostHpPerSecond, credited to the caster (the server's damage path applies party and friendly fire).
        if (table.hazardTicks > 0 && tick % table.hazardTicks == 0) {
            const bool anyPeaks = std::any_of(ctx.zoneOwners.begin(), ctx.zoneOwners.end(), [](const auto& e) { return !e.second.peaks.empty(); });
            if (anyPeaks || !ctx.frost.empty() || !ctx.goblinFrost.empty()) RunFrost(simulation, table, ctx, tick, targets, goblins, hazards, out);
        }

        // 2. Expiries of conjured matter.
        for (AppliedOp& applied : ctx.registry.RunExpiries(simulation, tick)) {
            ctx.structure.QueueFromEdits(applied.edits, materials);
            out.groups.push_back(GroupOf(std::move(applied)));
        }

        // 3. Site checks on the structure credit.
        out.sitesRun = ctx.structure.Run(simulation, out.groups);

        // 4. Ended zones go; so do their owners.
        simulation.Zones().PruneEndedBefore(tick);
        std::erase_if(ctx.zoneOwners, [&simulation](const auto& entry) { return simulation.Zones().Find(entry.first) == nullptr; });
        return out;
    }

    CastWork CastWorkOf(const CastSpellResult& spell) { return spell.work; }

    namespace {
    void RunFrost(Simulation& simulation, const SpellTable& table, CastContext& ctx, uint32_t tick, std::span<const SpellTarget> targets,
                  std::span<const SpellStopper> goblins, const std::map<uint8_t, uint16_t>& hazards, ScheduledResult& out) {
        const voxel::World& world = simulation.World();
        const double q = QPerMetre(world);
        const uint8_t spike = simulation.WorldMaterialIds().frostSpike;
        const auto refresh = [&](Frost& f, const ZoneOwner& owner) {
            if (f.untilTick <= tick) f.firstTick = tick;   // new, or thawed since
            f.untilTick = tick + table.frostLingerTicks;
            f.source = owner.caster;
            f.sourceTeam = owner.casterTeam;
            f.spell = kIcePeaks;
        };
        for (auto& [zoneId, owner] : ctx.zoneOwners) {
            if (owner.peaks.empty()) continue;
            const Zone* zone = simulation.Zones().Find(zoneId);
            if (zone == nullptr || zone->startTick > tick || tick >= zone->EndTick()) continue;
            if (std::none_of(owner.peaks.begin(), owner.peaks.end(), [&](const glm::ivec3& c) { return world.GetVoxel(c) == spike; })) {
                // The lead ahead, as every cancel of a zone the movement rule reads: a client has predicted past this tick.
                if (const uint32_t end = tick + table.zoneLeadTicks; end < zone->EndTick()) {
                    simulation.Zones().Cancel(zoneId, end);
                    out.zonesCancelled.emplace_back(zoneId, end);
                }
                owner.peaks.clear();
                continue;
            }
            for (const SpellTarget& t : targets)
                if ((zone->teamMask & TeamBit(t.team)) != 0 && !ZoneSpares(*zone, t.player) && ZoneShapeHolds(*zone, ToQ(glm::dvec3(t.feet), q)))
                    refresh(ctx.frost[t.player], owner);
            for (const SpellStopper& g : goblins)
                if (ZoneShapeHolds(*zone, ToQ(glm::dvec3(g.feet), q))) refresh(ctx.goblinFrost[g.goblin], owner);
        }
        std::erase_if(ctx.frost, [&](const auto& e) {
            return tick >= e.second.untilTick || ctx.burning.contains(e.first) ||
                   std::none_of(targets.begin(), targets.end(), [&](const SpellTarget& t) { return t.player == e.first; });
        });
        std::erase_if(ctx.goblinFrost, [&](const auto& e) {
            return tick >= e.second.untilTick || ctx.goblinBurning.contains(e.first) ||
                   std::none_of(goblins.begin(), goblins.end(), [&](const SpellStopper& g) { return g.goblin == e.first; });
        });
        const uint64_t scan = tick / table.hazardTicks;
        const auto perScan = [&](uint32_t hpPerSecond) {
            const uint64_t a = uint64_t{hpPerSecond} * (scan + 1) * table.hazardTicks / 60, b = uint64_t{hpPerSecond} * scan * table.hazardTicks / 60;
            return static_cast<uint16_t>(a - b);
        };
        const uint16_t cap = perScan(table.hazardCapHpPerSecond);
        const uint16_t amount = std::min(perScan(table.frostHpPerSecond), cap);
        if (amount == 0) return;
        for (const auto& [player, f] : ctx.frost) {
            const auto taken = hazards.find(player);
            const uint16_t hurt = std::min<uint16_t>(amount, static_cast<uint16_t>(cap - (taken == hazards.end() ? 0 : taken->second)));
            if (hurt > 0 && tick >= f.firstTick + table.frostDelayTicks) {
                out.damage.push_back(SpellDamage{player, hurt, f.source, f.spell, kFrostCause});
                ++out.hazardHits;
            }
        }
        for (const auto& [goblin, f] : ctx.goblinFrost)
            if (tick >= f.firstTick + table.frostDelayTicks) {
                out.damage.push_back(GoblinSpellHit(goblin, amount, f.source, f.spell, kFrostCause));
                ++out.hazardHits;
            }
    }

    void RunRunes(Simulation& simulation, const SpellTable& table, CastContext& ctx, uint32_t tick, std::span<const SpellTarget> targets,
                  ScheduledResult& out) {
        const voxel::World& world = simulation.World();
        const double q = QPerMetre(world);
        const SpellDef& base = table.spells[kRuneTrap];
        std::vector<Zone> live;
        for (const Zone& z : simulation.Zones().All())
            if (z.kind == ZoneKind::Rune && z.startTick <= tick && tick < z.EndTick()) live.push_back(z);
        for (const Zone& rune : live) {
            const auto found = ctx.zoneOwners.find(rune.zoneId);
            if (found == ctx.zoneOwners.end() || !found->second.rune) continue;
            const ZoneOwner owner = found->second;
            // The burst keeps the cast's charge.
            const SpellDef def = ChargedSpell(base, owner.chargePermille);
            // A carve under its middle breaks it, and so does Heat (ice under it melts) or pitch over it.
            const uint8_t above = world.GetVoxel(owner.runeFloor + glm::ivec3(0, 1, 0));
            if (world.GetVoxel(owner.runeFloor) == 0 || IsFilm(simulation.Materials(), above)) {
                simulation.Zones().Cancel(rune.zoneId, tick);
                out.zonesCancelled.emplace_back(rune.zoneId, tick);
                ++out.runesBroken;
                continue;
            }
            const SpellTarget* victim = nullptr;
            for (const SpellTarget& t : targets) {
                if ((rune.teamMask & TeamBit(t.team)) == 0 || ZoneSpares(rune, t.player)) continue;
                if (ZoneShapeHolds(rune, ToQ(glm::dvec3(t.feet), q))) {
                    victim = &t;
                    break;
                }
            }
            if (victim == nullptr) continue;
            simulation.Zones().Cancel(rune.zoneId, tick);
            out.zonesCancelled.emplace_back(rune.zoneId, tick);
            out.runeBursts.emplace_back(rune.zoneId, victim->player);
            const uint32_t at = tick + table.zoneLeadTicks;
            // Root and Chill round the rune from the lead on (its fuse), the damage with the Root.
            voxel::ShapeQ shape = rune.shape;
            shape.radiusQ = def.burstRadiusQ;
            for (const ZoneDef* zd : {&def.zone2, &def.zone3}) {
                if (zd->kind == ZoneKind::None) continue;
                Zone z;
                z.kind = zd->kind;
                z.teamMask = rune.teamMask;
                z.spared = rune.spared;
                z.shape = shape;
                z.startTick = at;
                z.duration = zd->durationTicks;
                z.strength[0] = zd->strength[0];
                z.strength[1] = zd->strength[1];
                z.zoneId = TakeZoneId(ctx, simulation.Zones());
                if (z.zoneId == 0 || !simulation.Zones().Insert(z)) continue;
                ctx.zoneOwners[z.zoneId] = ZoneOwner{owner.casterTeam, owner.caster, DispelKinds(z.kind) != 0};
                out.zonesStarted.push_back(z);
                ScheduledAction a;
                a.tick = at;
                a.kind = ScheduledKind::ZoneTick;
                a.spell = kRuneTrap;
                a.casterTeam = owner.casterTeam;
                a.caster = owner.caster;
                a.zoneId = z.zoneId;
                a.damage = zd == &def.zone2 ? def.zoneDamage : uint16_t{0};
                Schedule(ctx, std::move(a));
            }
            // The ice: the floor's skin within the burst's radius (air over it to ice, water to floe), nearest the rune
            // first, at most fillCap; none in a spawn area. A band: the players of its tick keep their cells.
            VoxelCache cache(world, ctx.walls);
            const glm::ivec3 centre((rune.shape.a.x - 8) >> 4, owner.runeFloor.y + 1, (rune.shape.a.z - 8) >> 4);
            const int32_t reach = (def.burstRadiusQ + 15) / 16;
            const int64_t r2 = int64_t{def.burstRadiusQ} * def.burstRadiusQ;
            const uint8_t water = simulation.WorldMaterialIds().water;
            std::vector<std::tuple<int64_t, int32_t, int32_t, glm::ivec3>> cells;
            for (int32_t dz = -reach; dz <= reach; ++dz)
                for (int32_t dx = -reach; dx <= reach; ++dx) {
                    const int64_t d2 = int64_t{dx} * dx * 256 + int64_t{dz} * dz * 256;
                    if (d2 > r2) continue;
                    // The skin nearest the rune's row: an open cell with support under it, within two voxels up or down.
                    for (const int32_t dy : {0, 1, -1, 2, -2}) {
                        const glm::ivec3 c = centre + glm::ivec3(dx, dy, dz);
                        if (!IsOpenId(cache.Get(c))) continue;
                        const uint8_t below = cache.Get(c - glm::ivec3(0, 1, 0));
                        if (!IsSupportId(below) || below == VoxelCache::kWallId) continue;
                        const glm::ivec3 cell = below == water ? c - glm::ivec3(0, 1, 0) : c;
                        if (SpawnCellOf(ctx.spawns, owner.casterTeam, cell) == SpawnCell::Free) cells.emplace_back(d2, cell.z, cell.x, cell);
                        break;
                    }
                }
            std::sort(cells.begin(), cells.end(), [](const auto& a, const auto& b) {
                return std::tie(std::get<0>(a), std::get<1>(a), std::get<2>(a)) < std::tie(std::get<0>(b), std::get<1>(b), std::get<2>(b));
            });
            if (cells.size() > def.fillCap) cells.resize(def.fillCap);
            std::vector<glm::ivec3> ice;
            for (const auto& c : cells) ice.push_back(std::get<3>(c));
            if (ice.empty()) continue;
            KnitOwnerInfo info;
            info.layer = 0;
            info.expiryMap = def.expiryMap;
            info.caster = owner.caster;
            info.casterTeam = owner.casterTeam;
            info.dueTick = at + def.lifetimeTicks;
            ScheduledAction band;
            band.tick = at;
            band.kind = ScheduledKind::Band;
            band.spell = kRuneTrap;
            band.casterTeam = owner.casterTeam;
            band.caster = owner.caster;
            band.owner = ctx.registry.NewOwner(info);
            band.op = MapCellsOp(def.fillMap, ice);
            Schedule(ctx, std::move(band));
        }
    }
    }

    std::vector<SpawnArea> SpawnAreasOf(std::span<const std::pair<TeamId, glm::dvec3>> spawns, const voxel::World& world) {
        std::vector<SpawnArea> out;
        const double vs = static_cast<double>(world.VoxelSize());
        const int32_t half = static_cast<int32_t>(std::lround(6.0 / vs));
        const int32_t rowMin = world.WindowMinChunk().y * voxel::kChunkSize;
        const int32_t rowMax = (world.WindowMinChunk().y + world.WindowSize().y) * voxel::kChunkSize;
        for (const auto& [team, feet] : spawns) {
            const int32_t x = static_cast<int32_t>(std::floor(feet.x / vs)), z = static_cast<int32_t>(std::floor(feet.z / vs));
            SpawnArea area;
            area.team = team;
            area.min = {x - half, rowMin, z - half};
            area.max = {x + half + 1, rowMax, z + half + 1};
            out.push_back(area);
        }
        return out;
    }
}

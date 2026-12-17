module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.voxel;

// [foe-3] The gang's brain (engine/docs/design/enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"). Each member keeps its role's range from
// its target, winds up one attack at a time (the telegraph: at least 0.4 s before any damage), and throws: the area lands
// after a flight known at the launch. The gang shares what one member sees, caps its areas at three, and flees when its
// leader falls. No randomness.

namespace vortex::sim {

    namespace {
        constexpr std::array<FoeKind, 6> kGangOrder = {FoeKind::Leader, FoeKind::Potter, FoeKind::Potter,
                                                       FoeKind::Lookout, FoeKind::Trapper, FoeKind::Powderman};
        constexpr float kHalfHeight = 2.0f;   // metres up or down an area reaches

        float YawToward(glm::vec2 d) { return std::atan2(-d.x, -d.y); }

        void SetState(Goblin& g, GoblinState s, uint32_t tick) {
            if (g.state == s) return;
            g.state = s;
            g.stateTick = tick;
        }

        const GoblinTarget* Find(std::span<const GoblinTarget> players, uint8_t player) {
            for (const GoblinTarget& p : players)
                if (p.player == player && p.alive) return &p;
            return nullptr;
        }

        GoblinAction WindupOf(GangItem item) {
            switch (item) {
            case GangItem::Net: return GoblinAction::NetWindup;
            case GangItem::Cleave: return GoblinAction::CleaveWindup;
            case GangItem::Horn: return GoblinAction::HornWindup;
            default: return GoblinAction::ThrowWindup;
            }
        }

        bool IsWindup(GoblinAction a) {
            return a == GoblinAction::ThrowWindup || a == GoblinAction::NetWindup || a == GoblinAction::CleaveWindup || a == GoblinAction::HornWindup;
        }

        FoeAttack HornRow(const GangRules& r) {
            FoeAttack a;
            a.item = GangItem::Horn;
            a.windupTicks = r.hornWindupTicks;
            a.recoverTicks = r.hornRecoverTicks;
            a.area = false;
            return a;
        }

        /// The row of `g` it winds up now (the horn is the leader's third, not in its def).
        FoeAttack RowOf(const Goblin& g, const GangRules& r) {
            if (g.attackRow == 2) return HornRow(r);
            return GangDef(g.kind).attacks[std::min<uint8_t>(g.attackRow, 1)];
        }

        Zone ZoneAround(ZoneKind kind, const glm::vec3& centre, float radius, uint32_t start, uint16_t duration, float voxelSize) {
            const double q = 16.0 / static_cast<double>(voxelSize);
            Zone z;
            z.kind = kind;
            z.teamMask = 0xFF;
            z.shape.kind = voxel::kShapeCylinder;
            z.shape.a = voxel::MetresToQ(glm::dvec3(centre), voxelSize);
            z.shape.b = z.shape.a;
            z.shape.radiusQ = static_cast<uint16_t>(std::lround(static_cast<double>(radius) * q));
            z.shape.halfHeightQ = static_cast<uint16_t>(std::lround(static_cast<double>(kHalfHeight) * q));
            z.startTick = start;
            z.duration = duration;
            return z;
        }

        /// The middle of the densest circle of 4 m of living players within `reach` of `from` (the keg's aim), else
        /// `fallback`.
        glm::vec3 Cluster(std::span<const GoblinTarget> players, const glm::vec3& from, float reach, const glm::vec3& fallback) {
            int best = 0;
            glm::vec3 middle = fallback;
            for (const GoblinTarget& p : players) {
                if (!p.alive || glm::length(p.feet - from) > reach) continue;
                int n = 0;
                glm::vec3 sum(0.0f);
                for (const GoblinTarget& o : players) {
                    if (!o.alive || glm::length(glm::vec2(o.feet.x - p.feet.x, o.feet.z - p.feet.z)) > 4.0f) continue;
                    ++n;
                    sum += o.feet;
                }
                if (n > best) {
                    best = n;
                    middle = sum / static_cast<float>(n);
                }
            }
            return middle;
        }

        void Hit(GangState& state, std::vector<GoblinHit>& hits, uint16_t foe, uint8_t player, int16_t amount, GangItem item, uint8_t by = 0) {
            if (amount <= 0) return;
            hits.push_back({foe, player, amount, GoblinAction::None, item, by});
            ++state.hits;
            state.damage += static_cast<uint32_t>(amount);
        }

        constexpr float kLobRise = 1.5f, kLobRisePerMetre = 0.15f;   // the arc's top over the straight line
        constexpr float kAimSlack = 0.9f;         // metres the aim may pass an item in the air by
        constexpr float kKegRadius = 0.45f, kKegHeight = 0.9f;
        constexpr float kShoveMetres = 8.0f;
        constexpr uint16_t kShoveFlight = 30, kShovedFuse = 24, kDropFlight = 18;
        constexpr uint32_t kZoneLead = 24;        // SpellTable::zoneLeadTicks: a zone's start, and the early end of a live one
        constexpr uint32_t kHoldTicks = 20;       // a thrower with a wall in its arc looks again after this

        bool IsFlying(const GangArea& a, uint32_t tick) { return !a.landed && tick < a.thrown.landTick; }

        /// The first share of the arc in (first, last] at which a solid voxel stands in it; over 1: none. The last metre
        /// before the landing is not tested: the ground is there.
        float ArcBlockedAt(const FoeGround& ground, const FoeThrow& t, float first, float last) {
            const float launch = static_cast<float>(t.launchTick), flight = static_cast<float>(t.landTick - t.launchTick);
            const int steps = std::max(1, static_cast<int>(std::ceil((last - first) * 16.0f)));
            glm::vec3 a = GangThrowAt(t, launch + first * flight);
            for (int k = 1; k <= steps; ++k) {
                const float f = first + (last - first) * static_cast<float>(k) / static_cast<float>(steps);
                const glm::vec3 b = GangThrowAt(t, launch + f * flight);
                if (glm::length(b - t.to) < 1.0f) break;
                if (!ground.Clear(a, b)) return f;
                a = b;
            }
            return 2.0f;
        }

        /// The floor under `at`, or `at` itself where no floor lies within 12 m.
        glm::vec3 FootOf(const FoeGround& ground, const glm::vec3& at) {
            float floor = at.y;
            return ground.Floor({at.x, at.z}, at.y + 0.2f, at.y - 12.0f, floor) ? glm::vec3(at.x, floor, at.z) : at;
        }

        /// A wall between an area and a body is cover: no line from 1 m over the area's middle to 1 m over the feet.
        bool Reaches(const FoeGround& ground, const FoeThrow& t, const glm::vec3& feet) {
            return ground.Clear(t.to + glm::vec3(0.0f, 1.0f, 0.0f), feet + glm::vec3(0.0f, 1.0f, 0.0f));
        }

        void CancelZone(GangArea& a, uint32_t endTick, GangEvents& events) {
            if (a.zoneId != 0) events.cancels.emplace_back(a.zoneId, endTick);
            a.zoneId = 0;
        }

        /// Ends the item now, where it is.
        void EndNow(GangArea& a, uint32_t tick) {
            FoeThrow& t = a.thrown;
            if (IsFlying(a, tick)) {
                t.to = GangThrowAt(t, static_cast<float>(tick));
                t.landTick = std::max(tick, t.launchTick + 1u);
                t.lifeTicks = 0;
            } else {
                t.lifeTicks = static_cast<uint16_t>(tick - t.landTick);
            }
        }

        void Changed(GangState& state, GangArea& a, ThrowFate fate, GangEvents& events) {
            a.thrown.fate = fate;
            ++state.fates[static_cast<size_t>(fate)];
            events.throws.push_back(a.thrown);
        }

        void BlowKeg(GangArea& a, GangState& state, const GoblinSet& gang, const FoeGround& ground, std::span<const GoblinTarget> players,
                     std::vector<GoblinHit>& hits, GangEvents& events) {
            const FoeThrow& t = a.thrown;
            a.blown = true;
            ++state.kegs;
            events.blasts.push_back(t.to);
            for (const GoblinTarget& p : players)
                if (const int16_t amount = GangLandingDamage(t, p.feet); p.alive && amount > 0 && Reaches(ground, t, p.feet))
                    Hit(state, hits, t.foe, p.player, amount, t.item, a.by);
            if (a.by == 0) return;   // the gang's own keg spares the gang
            for (const Goblin& g : gang.goblins) {
                const int16_t amount = GangLandingDamage(t, g.feet);
                if (g.state != GoblinState::Dead && amount > 0 && Reaches(ground, t, g.feet)) events.hurt.push_back({g.id, amount, a.by});
            }
        }

        /// The place a keg shoved from `from` along `d` reaches: up to kShoveMetres over the floor, short of a wall or a drop.
        glm::vec3 ShovedTo(const FoeGround& ground, const glm::vec3& from, glm::vec2 d) {
            const glm::vec3 over(0.0f, 0.7f, 0.0f);
            glm::vec3 at = from;
            for (float s = 0.5f; s <= kShoveMetres; s += 0.5f) {
                const glm::vec2 xz = glm::vec2(from.x, from.z) + d * s;
                float floor = 0.0f;
                if (!ground.Floor(xz, at.y + 0.6f, at.y - 3.0f, floor)) break;
                const glm::vec3 next(xz.x, floor, xz.y);
                if (!ground.Clear(at + over, next + over)) break;
                at = next;
            }
            return at;
        }

        void CounterKeg(const GangCounter& c, GangArea& a, GangState& state, const GoblinSet& gang, const FoeGround& ground,
                        std::span<const GoblinTarget> players, uint32_t tick, std::vector<GoblinHit>& hits, GangEvents& events) {
            FoeThrow& t = a.thrown;
            switch (c.kind) {
            case CounterKind::Cold:
                EndNow(a, tick);
                a.blown = true;
                Changed(state, a, ThrowFate::Doused, events);
                return;
            case CounterKind::Heat:
                a.by = c.by;
                EndNow(a, tick);
                Changed(state, a, ThrowFate::SetOff, events);
                BlowKeg(a, state, gang, ground, players, hits, events);
                return;
            case CounterKind::Force: {
                const GoblinTarget* from = Find(players, c.by);
                if (from == nullptr) return;
                const glm::vec3 at = GangThrowAt(t, static_cast<float>(tick));
                const glm::vec2 d(at.x - from->feet.x, at.z - from->feet.z);
                if (glm::length(d) < 0.05f) return;
                const uint32_t end = t.EndTick();
                a.by = c.by;
                a.landed = false;
                t.from = at;
                t.to = ShovedTo(ground, FootOf(ground, at), glm::normalize(d));
                t.launchTick = tick;
                t.landTick = tick + kShoveFlight;
                t.lifeTicks = static_cast<uint16_t>(std::max(end, t.landTick + kShovedFuse) - t.landTick);
                Changed(state, a, ThrowFate::Shoved, events);
                return;
            }
            case CounterKind::Lift:
            case CounterKind::Gust: return;
            }
        }

        /// One noted counter on its item (enemies.md "[foe-7]: the counters", the table).
        void Counter(const GangCounter& c, GangState& state, const GoblinSet& gang, const FoeGround& ground, std::span<const GoblinTarget> players,
                     uint32_t tick, std::vector<GoblinHit>& hits, GangEvents& events) {
            const auto found = std::find_if(state.areas.begin(), state.areas.end(), [&](const GangArea& a) { return a.thrown.id == c.item; });
            if (found == state.areas.end() || found->blown || tick >= found->thrown.EndTick()) return;
            GangArea& a = *found;
            const GangItem item = a.thrown.item;
            if (item == GangItem::Keg) return CounterKeg(c, a, state, gang, ground, players, tick, hits, events);
            if (IsFlying(a, tick)) {
                if (c.kind != CounterKind::Heat) return;
                CancelZone(a, tick, events);
                EndNow(a, tick);
                Changed(state, a, ThrowFate::Burnt, events);
                return;
            }
            const bool wind = c.kind == CounterKind::Lift || c.kind == CounterKind::Gust;
            if (item == GangItem::FirePot && c.kind == CounterKind::Cold) {
                EndNow(a, tick);
                events.quenched.push_back(a.thrown.to);
                Changed(state, a, ThrowFate::Doused, events);
            } else if (item == GangItem::Smoke && wind) {
                EndNow(a, tick);
                Changed(state, a, ThrowFate::Cleared, events);
            } else if (item == GangItem::Caltrops && c.kind == CounterKind::Lift) {
                CancelZone(a, tick + kZoneLead, events);   // a lead ahead: the clients' own step predicts the Chill's end
                EndNow(a, tick);
                Changed(state, a, ThrowFate::Cleared, events);
            }
        }

        Zone CaltropsZone(const FoeThrow& t, uint32_t start, const GangRules& r, float voxelSize) {
            const uint32_t ticks = t.EndTick() > start ? t.EndTick() - start : 1u;
            Zone z = ZoneAround(ZoneKind::Chill, t.to, GangItemRadius(t.item), start, static_cast<uint16_t>(ticks), voxelSize);
            z.strength[0] = r.chillSlowQ;
            z.strength[1] = static_cast<int16_t>(r.chillTailTicks);
            return z;
        }

        /// A wall that rose in the arc of an item in the air (Barricade Wave): the item falls at the wall's foot, on the
        /// thrower's side. A net hangs on the wall and holds nobody.
        void BlockInFlight(GangArea& a, GangState& state, const FoeGround& ground, uint32_t tick, GangEvents& events, const GangRules& r, float voxelSize) {
            FoeThrow& t = a.thrown;
            if (tick <= t.launchTick) return;
            const float flight = static_cast<float>(t.landTick - t.launchTick);
            const uint32_t flown = tick - t.launchTick;
            if (ArcBlockedAt(ground, t, static_cast<float>(flown - 1) / flight, static_cast<float>(flown) / flight) > 1.0f) return;
            const glm::vec3 at = GangThrowAt(t, static_cast<float>(tick - 1));
            CancelZone(a, tick, events);
            if (t.item == GangItem::Net) {
                EndNow(a, tick);
                Changed(state, a, ThrowFate::Blocked, events);
                return;
            }
            const uint32_t end = t.EndTick();
            t.from = at;
            t.to = FootOf(ground, at);
            t.launchTick = tick;
            t.landTick = tick + kDropFlight;
            t.lifeTicks = static_cast<uint16_t>(std::max(end, t.landTick + 1u) - t.landTick);
            if (t.item == GangItem::Caltrops) events.zones.push_back({CaltropsZone(t, tick + kZoneLead, r, voxelSize), t.id});
            Changed(state, a, ThrowFate::Blocked, events);
        }

        void StepAreas(GangState& state, const GoblinSet& gang, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick,
                       std::vector<GoblinHit>& hits, GangEvents& events, const GangRules& r) {
            if (state.areas.empty()) {
                state.counters.clear();
                return;
            }
            const FoeGround ground(world);
            for (const GangCounter& c : state.counters)
                if (tick >= c.tick) Counter(c, state, gang, ground, players, tick, hits, events);
            std::erase_if(state.counters, [&](const GangCounter& c) { return tick >= c.tick; });
            for (GangArea& a : state.areas) {
                // A shoved or fallen item rolls: only its first flight meets walls.
                if (IsFlying(a, tick) && a.thrown.fate == ThrowFate::None) BlockInFlight(a, state, ground, tick, events, r, world.VoxelSize());
                const FoeThrow& t = a.thrown;
                if (t.fate == ThrowFate::Burnt || (t.item == GangItem::Net && t.fate == ThrowFate::Blocked)) continue;   // it never lands
                if (!a.landed && tick >= t.landTick) {
                    a.landed = true;
                    if (t.item == GangItem::FirePot) events.fires.push_back(t.to);
                    if (t.item != GangItem::Keg)
                        for (const GoblinTarget& p : players)
                            if (const int16_t amount = GangLandingDamage(t, p.feet); p.alive && amount > 0 && Reaches(ground, t, p.feet))
                                Hit(state, hits, t.foe, p.player, amount, t.item);
                }
                if (!a.landed) continue;
                if (t.item == GangItem::Keg) {
                    if (!a.blown && tick >= t.EndTick()) BlowKeg(a, state, gang, ground, players, hits, events);
                    continue;
                }
                const FoeAttack row = GangAttackOf(t.item);
                if (row.everyTicks == 0 || tick <= t.landTick || tick >= t.EndTick() || (tick - t.landTick) % row.everyTicks != 0) continue;
                for (const GoblinTarget& p : players)
                    if (p.alive && InsideGangArea(t, p.feet) && Reaches(ground, t, p.feet)) Hit(state, hits, t.foe, p.player, row.lingerDamage, t.item);
            }
            std::erase_if(state.areas, [&](const GangArea& a) { return tick >= a.thrown.EndTick() && (a.thrown.item != GangItem::Keg || a.blown); });
        }

        /// The throw of `row` by `g` at `to`, at most a little past the row's reach; its id is not given yet.
        FoeThrow ThrowAt(const Goblin& g, const FoeAttack& row, glm::vec3 to, uint32_t tick, const GangRules& r) {
            glm::vec2 flat(to.x - g.feet.x, to.z - g.feet.z);
            const float length = glm::length(flat);
            if (length > row.maxRange + 2.0f) {
                flat *= (row.maxRange + 2.0f) / length;
                to = glm::vec3(g.feet.x + flat.x, to.y, g.feet.z + flat.y);
            }
            FoeThrow t;
            t.foe = g.id;
            t.item = row.item;
            t.from = g.feet + glm::vec3(0.0f, 1.5f, 0.0f);
            t.to = to;
            t.launchTick = tick;
            t.landTick = tick + GangFlightTicks(glm::length(flat), r);
            t.lifeTicks = row.lifeTicks;
            return t;
        }

        /// The wind-up ended: the item leaves the hand (a FoeThrow), the cleave lands, the horn sounds.
        void Launch(Goblin& g, const FoeGround& ground, GangState& state, std::span<const GoblinTarget> players, uint32_t tick,
                    std::vector<GoblinHit>& hits, GangEvents& events, const GangRules& r, float voxelSize) {
            const FoeAttack row = RowOf(g, r);
            ++g.attackSeq;
            if (row.item == GangItem::Horn) {
                state.rallyUntil = tick + r.rallyTicks;
                ++state.horns;
                return;
            }
            if (row.item == GangItem::Cleave) {
                ++state.cleaves;
                const float cosHalf = 0.5f;   // a cone of 120 degrees
                for (const GoblinTarget& p : players) {
                    if (!p.alive || std::abs(p.feet.y - g.feet.y) > 1.5f) continue;
                    const glm::vec2 d(p.feet.x - g.feet.x, p.feet.z - g.feet.z);
                    const float l = glm::length(d);
                    if (l > row.radius || (l > 0.3f && glm::dot(d / l, g.chargeDir) < cosHalf)) continue;
                    Hit(state, hits, g.id, p.player, row.centre, row.item);
                }
                return;
            }
            // A throw: at the target as it stands now (the keg: the densest group), at most a little past the row's reach.
            FoeThrow t = ThrowAt(g, row, row.item == GangItem::Keg ? Cluster(players, g.feet, row.maxRange + 2.0f, g.aim) : g.aim, tick, r);
            // A wall in the arc at the launch: the ring lies where the item falls, at the wall's foot.
            if (const float f = ArcBlockedAt(ground, t, 0.0f, 1.0f); f <= 1.0f) {
                const float before = std::max(0.0f, f - 0.0625f) * static_cast<float>(t.landTick - t.launchTick);
                t = ThrowAt(g, row, FootOf(ground, GangThrowAt(t, static_cast<float>(tick) + before)), tick, r);
            }
            t.id = static_cast<uint16_t>(kGangItemFirstId + state.nextItem++ % kGangItemIds);
            state.areas.push_back({t, false, false});
            events.throws.push_back(t);
            ++state.throws;
            if (row.item == GangItem::Caltrops) events.zones.push_back({CaltropsZone(t, t.landTick, r, voxelSize), t.id});
            else if (row.item == GangItem::Net) events.zones.push_back({ZoneAround(ZoneKind::Root, t.to, row.radius, t.landTick, r.netRootTicks, voxelSize), t.id});
        }

        /// Starts row `rowIndex` of `g` (its telegraph) at `target`.
        void StartRow(Goblin& g, uint8_t rowIndex, const FoeAttack& row, const GoblinTarget& target, uint32_t tick, const GangState& state,
                      GangEvents& events, const GangRules& r, float voxelSize) {
            g.attackRow = rowIndex;
            g.action = WindupOf(row.item);
            g.actionEnd = tick + row.windupTicks;
            g.aim = target.feet;
            const uint32_t cooldown = tick < state.rallyUntil ? row.cooldownTicks * 2u / 3u : row.cooldownTicks;
            if (rowIndex < 2) g.nextUse[rowIndex] = tick + cooldown;
            SetState(g, GoblinState::Attack, tick);
            if (row.item == GangItem::Cleave) {
                // The direction locks now: the Shove zone goes out with the wind-up, so the clients predict it.
                glm::vec2 d(target.feet.x - g.feet.x, target.feet.z - g.feet.z);
                const float l = glm::length(d);
                g.chargeDir = l > 1.0e-3f ? d / l : glm::vec2(-std::sin(g.yaw), -std::cos(g.yaw));
                g.yaw = YawToward(g.chargeDir);
                const glm::vec3 tip = g.feet + glm::vec3(g.chargeDir.x, 0.0f, g.chargeDir.y) * row.radius;
                Zone z;
                z.kind = ZoneKind::Shove;
                z.teamMask = 0xFF;
                z.shape.kind = voxel::kShapeCapsule;
                z.shape.a = voxel::MetresToQ(glm::dvec3(g.feet), voxelSize);
                z.shape.b = voxel::MetresToQ(glm::dvec3(tip), voxelSize);
                z.shape.radiusQ = static_cast<uint16_t>(std::lround(1.5 * 16.0 / static_cast<double>(voxelSize)));
                z.startTick = g.actionEnd;
                z.duration = 1;
                z.strength[0] = r.shovePush;
                z.strength[1] = r.shoveLift;
                events.zones.push_back({z, 0});
            }
        }

        /// Areas in flight, on the ground, or held in a member's wind-up (the cap reserves them).
        uint32_t ReservedAreas(const GoblinSet& gang, const GangState& state, uint32_t tick, const GangRules& r) {
            uint32_t n = LiveGangAreas(state, tick);
            for (const Goblin& g : gang.goblins)
                if (g.state != GoblinState::Dead && IsWindup(g.action) && RowOf(g, r).area) ++n;
            return n;
        }

        /// An area of `item` is wound up, in the air or on the ground.
        bool ItemIsOut(const GoblinSet& gang, const GangState& state, GangItem item, uint32_t tick, const GangRules& r) {
            return std::any_of(state.areas.begin(), state.areas.end(), [&](const GangArea& a) { return a.thrown.item == item && tick < a.thrown.EndTick(); }) ||
                   std::any_of(gang.goblins.begin(), gang.goblins.end(), [&](const Goblin& g) {
                       return g.state != GoblinState::Dead && IsWindup(g.action) && RowOf(g, r).item == item;
                   });
        }
    }

    FoeDef GangDef(FoeKind kind) {
        FoeDef d;
        d.kind = kind;
        FoeAttack& a = d.attacks[0];
        switch (kind) {
        case FoeKind::Potter:
            d.health = 60;
            d.speed = 3.4f;
            d.keepMin = 8.0f;
            d.keepMax = 14.0f;
            a = {GangItem::FirePot, 4.0f, 16.0f, 30, 18, 210, 2.5f, 25, 8, 180, 30, 4, true};
            break;
        case FoeKind::Lookout:
            d.health = 50;
            d.speed = 4.0f;
            d.keepMin = 4.0f;
            d.keepMax = 7.0f;
            a = {GangItem::Smoke, 2.0f, 8.0f, 30, 12, 420, 4.0f, 0, 0, 240, 0, 0, true};
            break;
        case FoeKind::Trapper:
            d.health = 60;
            d.speed = 3.4f;
            d.keepMin = 5.0f;
            d.keepMax = 9.0f;
            a = {GangItem::Net, 2.0f, 10.0f, 36, 18, 360, 1.5f, 0, 0, 1, 0, 0, false};
            d.attacks[1] = {GangItem::Caltrops, 3.0f, 12.0f, 30, 18, 480, 3.0f, 0, 0, 360, 30, 5, true};
            d.attackCount = 2;
            break;
        case FoeKind::Powderman:
            d.health = 70;
            d.speed = 3.2f;
            d.keepMin = 9.0f;
            d.keepMax = 15.0f;
            a = {GangItem::Keg, 3.0f, 16.0f, 36, 24, 600, 4.0f, 45, 10, 180, 0, 0, true};
            break;
        case FoeKind::Leader:
            d.health = 180;
            d.speed = 3.8f;
            d.keepMin = 0.0f;
            d.keepMax = 1.8f;
            a = {GangItem::Cleave, 0.0f, 3.0f, 36, 24, 120, 3.0f, 20, 20, 0, 0, 0, false};
            break;
        case FoeKind::Goblin:
        case FoeKind::Chief: d.attackCount = 0; break;
        }
        return d;
    }

    FoeAttack GangAttackOf(GangItem item) {
        for (const FoeKind k : {FoeKind::Potter, FoeKind::Lookout, FoeKind::Trapper, FoeKind::Powderman, FoeKind::Leader}) {
            const FoeDef d = GangDef(k);
            for (uint8_t i = 0; i < d.attackCount; ++i)
                if (d.attacks[i].item == item) return d.attacks[i];
        }
        return item == GangItem::Horn ? HornRow(GangRules{}) : FoeAttack{};
    }

    float GangItemRadius(GangItem item) { return GangAttackOf(item).radius; }

    uint16_t GangFlightTicks(float metres, const GangRules& r) {
        const long t = static_cast<long>(r.flightMinTicks) + std::lround(std::max(0.0f, metres) * r.flightTicksPerMetre);
        return static_cast<uint16_t>(std::clamp<long>(t, r.flightMinTicks, r.flightMaxTicks));
    }

    bool InsideGangArea(const FoeThrow& t, const glm::vec3& feet) {
        if (std::abs(feet.y - t.to.y) > kHalfHeight) return false;
        return glm::length(glm::vec2(feet.x - t.to.x, feet.z - t.to.z)) < GangItemRadius(t.item);
    }

    int16_t GangLandingDamage(const FoeThrow& t, const glm::vec3& feet) {
        const FoeAttack row = GangAttackOf(t.item);
        if (row.centre <= 0 || row.radius <= 0.0f || std::abs(feet.y - t.to.y) > kHalfHeight) return 0;
        const float d = glm::length(glm::vec2(feet.x - t.to.x, feet.z - t.to.z));
        if (d >= row.radius) return 0;
        const float f = d / row.radius;
        return static_cast<int16_t>(std::lround(static_cast<float>(row.centre) + static_cast<float>(row.rim - row.centre) * f));
    }

    uint32_t LiveGangAreas(const GangState& state, uint32_t tick) {
        uint32_t n = 0;
        for (const GangArea& a : state.areas) {
            if (a.thrown.item == GangItem::Net) continue;   // a 1-tick Root, outside the cap
            n += tick < a.thrown.EndTick() || (a.thrown.item == GangItem::Keg && !a.blown) ? 1u : 0u;
        }
        return n;
    }

    const char* ToString(ThrowFate fate) {
        switch (fate) {
        case ThrowFate::None: return "thrown";
        case ThrowFate::Doused: return "doused";
        case ThrowFate::SetOff: return "set off";
        case ThrowFate::Shoved: return "shoved";
        case ThrowFate::Burnt: return "burnt";
        case ThrowFate::Blocked: return "blocked";
        case ThrowFate::Cleared: return "cleared";
        }
        return "?";
    }

    glm::vec3 GangThrowAt(const FoeThrow& t, float tick) {
        const float flight = static_cast<float>(std::max(1u, t.landTick - t.launchTick));
        const float f = std::clamp((tick - static_cast<float>(t.launchTick)) / flight, 0.0f, 1.0f);
        const float rise = kLobRise + kLobRisePerMetre * glm::length(t.to - t.from);
        return glm::mix(t.from, t.to, f) + glm::vec3(0.0f, 4.0f * rise * f * (1.0f - f), 0.0f);
    }

    std::vector<SpellStopper> GangKegTargets(const GangState& state, uint32_t tick) {
        std::vector<SpellStopper> out;
        for (const GangArea& a : state.areas)
            if (a.thrown.item == GangItem::Keg && !a.blown && a.thrown.id != 0)
                out.push_back({a.thrown.id, GangThrowAt(a.thrown, static_cast<float>(tick)), kKegRadius, kKegHeight});
        return out;
    }

    std::vector<SpellStopper> GangItemStoppers(const GangState& state, const SpellTable& table, const SpellCast& cast, uint32_t tick) {
        const Element element = ElementOf(cast.spell);
        if (cast.player == 0 || (element != Element::Thermal && element != Element::Frost)) return {};
        std::vector<SpellStopper> out;
        const glm::vec3 eye(cast.eye), d = glm::normalize(cast.dir);
        const uint8_t own = table.spells[cast.spell].speedMs;
        const float metresPerTick = std::max(1.0f, static_cast<float>(own != 0 ? own : table.forms[static_cast<size_t>(FormOf(cast.spell))].speedMs)) / 60.0f;
        for (const GangArea& a : state.areas) {
            const FoeThrow& t = a.thrown;
            if (a.blown || t.id == 0 || tick >= t.EndTick()) continue;
            if (!IsFlying(a, tick)) {
                if (t.item == GangItem::Keg) out.push_back({t.id, t.to, kKegRadius, kKegHeight});
                continue;
            }
            if (element != Element::Thermal && t.item != GangItem::Keg) continue;
            // From where it is now to where it is when the projectile gets there: the nearest pass of the aim.
            float best = kAimSlack, along = -1.0f;
            const uint32_t last = std::min(t.landTick - 1u, tick + table.maxFlightTicks);
            for (uint32_t k = tick; k <= last; ++k) {
                const glm::vec3 p = GangThrowAt(t, static_cast<float>(k)) - eye;
                const float s = glm::dot(p, d);
                if (s < 0.0f || static_cast<float>(k - tick) > s / metresPerTick + 1.0f) continue;
                // Only a keg takes a counter on the ground: what lands before the projectile arrives does not stop it.
                if (t.item != GangItem::Keg && static_cast<float>(tick) + s / metresPerTick >= static_cast<float>(t.landTick)) continue;
                if (const float off = glm::length(p - d * s); off < best) {
                    best = off;
                    along = s;
                }
            }
            if (along >= 0.0f) out.push_back({t.id, eye + d * along - glm::vec3(0.0f, 0.5f, 0.0f), 0.5f, 1.0f});
        }
        return out;
    }

    namespace {
        void NoteCounter(GangState& state, uint16_t item, SpellId spell, uint8_t by, uint32_t tick) {
            CounterKind kind = CounterKind::Heat;
            switch (ElementOf(spell)) {
            case Element::Thermal: break;
            case Element::Frost: kind = CounterKind::Cold; break;
            case Element::Pressure: kind = CounterKind::Force; break;
            case Element::Metal: return;   // iron does nothing to them
            }
            state.counters.push_back({item, kind, by, tick});
        }
    }

    bool NoteGangDamage(GangState& state, const SpellDamage& damage, uint32_t tick) {
        if (!IsGangItemId(damage.goblin)) return false;
        NoteCounter(state, damage.goblin, damage.spell, damage.source, tick);
        return true;
    }

    void NoteGangStop(GangState& state, const CastSpellResult& result, SpellId spell, uint8_t player) {
        if (result.refusal == SpellRefusal::None && IsGangItemId(result.stats.stoppedGoblin))
            NoteCounter(state, result.stats.stoppedGoblin, spell, player, result.runTick + result.flightTicks);
    }

    void NoteGangZones(GangState& state, const CastContext& ctx, const ZoneSet& zones, float voxelSize, uint32_t tick) {
        if (state.areas.empty()) return;
        for (const Zone& z : zones.All()) {
            if (z.startTick > tick || tick >= z.EndTick()) continue;
            CounterKind kind = CounterKind::Cold;
            if (z.kind == ZoneKind::Lift) kind = CounterKind::Lift;
            else if (z.kind == ZoneKind::Shove || z.kind == ZoneKind::Impulse) kind = CounterKind::Gust;
            else if (z.kind != ZoneKind::Chill) continue;
            const auto owner = ctx.zoneOwners.find(z.zoneId);
            if (owner == ctx.zoneOwners.end() || owner->second.caster == 0) continue;
            glm::ivec3 lo, hi;
            ZoneBoundsQ(z, lo, hi);
            const glm::vec3 middle = glm::vec3(lo + hi) * 0.5f * (voxelSize / 16.0f);
            for (const GangArea& a : state.areas) {
                const FoeThrow& t = a.thrown;
                if (!a.landed || t.id == 0 || tick >= t.EndTick()) continue;
                // The area's point nearest to the zone's middle (of a keg: the keg), at the zone's height where the area has it.
                const glm::vec2 d(middle.x - t.to.x, middle.z - t.to.z);
                const float l = glm::length(d), reach = t.item == GangItem::Keg ? kKegRadius : GangItemRadius(t.item);
                const glm::vec2 near = l > reach ? d * (reach / l) : d;
                const glm::vec3 at(t.to.x + near.x, std::clamp(middle.y, t.to.y, t.to.y + kHalfHeight), t.to.z + near.y);
                if (ZoneShapeHolds(z, voxel::MetresToQ(glm::dvec3(at), voxelSize))) state.counters.push_back({t.id, kind, owner->second.caster, tick});
            }
        }
    }

    float SmokeBlind(const FoeThrow& thrown, const glm::vec3& feet, uint32_t tick) {
        if (thrown.item != GangItem::Smoke || thrown.fate == ThrowFate::Burnt || tick < thrown.landTick || !InsideGangArea(thrown, feet)) return 0.0f;
        if (tick < thrown.EndTick()) return 1.0f;
        const uint32_t after = tick - thrown.EndTick();
        return after >= kBlindFadeTicks ? 0.0f : 1.0f - static_cast<float>(after) / static_cast<float>(kBlindFadeTicks);
    }

    void SetGangAreaZone(GangState& state, uint16_t item, uint16_t zoneId) {
        if (item == 0) return;
        for (GangArea& a : state.areas)
            if (a.thrown.id == item) a.zoneId = zoneId;
    }

    GoblinSet MakeGang(const glm::vec3& camp, uint16_t firstId, GangState& state) {
        GoblinSet set;
        set.firstId = firstId;
        set.middle = camp;
        state = GangState{};
        state.camp = camp;
        for (size_t i = 0; i < kGangOrder.size(); ++i) {
            Goblin g;
            g.id = static_cast<uint16_t>(firstId + i);
            g.kind = kGangOrder[i];
            const float a = static_cast<float>(i) * 1.0471976f;
            g.home = g.feet = i == 0 ? camp : camp + glm::vec3(std::cos(a), 0.0f, std::sin(a)) * 2.5f;
            g.maxHealth = g.health = GangDef(g.kind).health;
            g.yaw = static_cast<float>(i) * 1.7f;
            set.goblins.push_back(g);
        }
        return set;
    }

    bool GroundGang(GoblinSet& gang, GangState& state, const voxel::World& world, float top, float bottom) {
        const FoeGround ground(world);
        float camp = 1.0e9f;
        for (int i = -2; i <= 2; ++i)
            for (int k = -2; k <= 2; ++k) {
                const glm::vec2 xz(state.camp.x + 2.0f * static_cast<float>(i), state.camp.z + 2.0f * static_cast<float>(k));
                float floor = 0.0f;
                if (!ground.Floor(xz, top, bottom, floor) || !ground.Loaded({xz.x, floor, xz.y})) return false;
                camp = std::min(camp, floor);
            }
        std::vector<float> floors;
        for (const Goblin& g : gang.goblins) {
            float floor = 0.0f;
            // From the region's top: a member's column may rise over the camp's lowest floor (a slope), never bury it.
            if (!ground.Floor({g.home.x, g.home.z}, top, bottom, floor) || !ground.Loaded({g.home.x, floor, g.home.z})) return false;
            floors.push_back(floor);
        }
        state.camp.y = camp;
        gang.middle = state.camp;
        for (size_t i = 0; i < gang.goblins.size(); ++i) {
            Goblin& g = gang.goblins[i];
            g.home.y = floors[i];
            g.feet = g.home;
        }
        return true;
    }

    void StepGang(GoblinSet& gang, GangState& state, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick, float dt,
                  std::vector<GoblinHit>& hits, GangEvents& events, const GangRules& r) {
        if (gang.goblins.empty()) return;
        const float voxelSize = world.VoxelSize();
        // The areas act whatever the members do (a keg's fuse burns on when its powderman dies).
        StepAreas(state, gang, world, players, tick, hits, events, r);

        // Re-forming: someone dead and no player near the camp for respawnTicks.
        bool someoneNear = state.roving;   // [foe-4] on a trail the rover decides: it parks the gang nobody is near
        for (const GoblinTarget& p : players)
            if (p.alive && glm::length(p.feet - state.camp) < r.emptyRadius) someoneNear = true;
        if (someoneNear) {
            state.emptySince = 0;
        } else if (state.emptySince == 0) {
            state.emptySince = tick;
        } else if (tick - state.emptySince >= r.respawnTicks) {
            const bool hurt = std::any_of(gang.goblins.begin(), gang.goblins.end(), [](const Goblin& g) {
                return g.state == GoblinState::Dead || g.health < g.maxHealth || g.state == GoblinState::Flee;
            });
            if (hurt) {
                for (Goblin& g : gang.goblins) {
                    const uint8_t attacks = g.attackSeq, taken = g.hitSeq;
                    const uint16_t id = g.id;
                    const FoeKind kind = g.kind;
                    const glm::vec3 home = g.home;
                    g = Goblin{};
                    g.id = id;
                    g.kind = kind;
                    g.home = g.feet = home;
                    g.maxHealth = g.health = GangDef(kind).health;
                    g.attackSeq = attacks;
                    g.hitSeq = taken;
                    g.stateTick = tick;
                }
                state.leaderDown = false;
                state.alertTarget = 0;
                state.nextHorn = 0;
                ++state.respawns;
            }
            state.emptySince = tick;
        }

        // The leader fell: every other member breaks off and runs (enemies.md: "kill the leader first").
        for (const Goblin& g : gang.goblins) {
            if (g.kind != FoeKind::Leader || g.state != GoblinState::Dead || state.leaderDown) continue;
            state.leaderDown = true;
            for (Goblin& o : gang.goblins) {
                if (o.state == GoblinState::Dead) continue;
                o.action = GoblinAction::None;
                SetState(o, GoblinState::Flee, tick);
                ++state.fled;
            }
        }

        if (!someoneNear) {
            for (Goblin& g : gang.goblins) {
                g.moving = false;
                if (g.state == GoblinState::Dead && !g.gone && tick - g.stateTick >= r.corpseTicks) g.gone = true;
            }
            return;
        }

        const FoeGround ground(world);
        for (size_t index = 0; index < gang.goblins.size(); ++index) {
            Goblin& g = gang.goblins[index];
            g.moving = false;
            if (g.state == GoblinState::Dead) {
                if (!g.gone && tick - g.stateTick >= r.corpseTicks) g.gone = true;
                continue;
            }
            if (!ground.Loaded(g.feet)) continue;
            ground.Settle(g);
            const GoblinBody body = GoblinSize(GoblinRules{}, g);
            const FoeDef def = GangDef(g.kind);
            const glm::vec3 eye = g.feet + glm::vec3(0.0f, body.height * 0.9f, 0.0f);

            // Sight, staggered by id; what one member sees, the gang knows.
            if ((tick + g.id) % r.sightEveryTicks == 0 && g.state != GoblinState::Flee) {
                const GoblinTarget* best = nullptr;
                float bestDistance = r.sight;
                for (const GoblinTarget& p : players) {
                    if (!p.alive) continue;
                    const float d = glm::length(p.feet - g.feet);
                    if (d >= bestDistance && !(p.player == g.target && d < r.lose)) continue;
                    ++gang.sightChecks;
                    if (!ground.Sight(eye, p.feet + glm::vec3(0.0f, 1.5f, 0.0f))) continue;
                    if (p.player == g.target) g.seenTick = tick;
                    if (d < bestDistance) {
                        best = &p;
                        bestDistance = d;
                    }
                }
                if (best != nullptr) {
                    state.alertTarget = best->player;
                    state.alertTick = tick;
                    if (g.state == GoblinState::Idle || g.state == GoblinState::Return) {
                        g.target = best->player;
                        g.seenTick = tick;
                        SetState(g, GoblinState::Chase, tick);
                    }
                }
            }
            // Join the gang's fight: an idle member takes the target another saw lately.
            if ((g.state == GoblinState::Idle || g.state == GoblinState::Return) && state.alertTarget != 0 && tick - state.alertTick <= r.lostTicks &&
                Find(players, state.alertTarget) != nullptr) {
                g.target = state.alertTarget;
                g.seenTick = state.alertTick;
                for (uint32_t& next : g.nextUse) next = std::max(next, tick + 20u * static_cast<uint32_t>(index));   // they do not all throw at once
                SetState(g, GoblinState::Chase, tick);
            }
            // [foe-7] The lookout covers the leader: it turns to the player who hit it.
            if (g.kind == FoeKind::Lookout && g.action == GoblinAction::None && (g.state == GoblinState::Chase || g.state == GoblinState::Attack)) {
                const auto leader = std::find_if(gang.goblins.begin(), gang.goblins.end(), [](const Goblin& o) { return o.kind == FoeKind::Leader; });
                if (leader != gang.goblins.end() && leader->state != GoblinState::Dead && leader->hurtTick != 0 && tick - leader->hurtTick <= r.guardTicks &&
                    leader->target != 0 && leader->target != g.target && Find(players, leader->target) != nullptr) {
                    g.target = leader->target;
                    g.seenTick = leader->hurtTick;
                    ++state.guards;
                }
            }
            if (g.target != 0 && g.target == state.alertTarget) g.seenTick = std::max(g.seenTick, state.alertTick);
            const GoblinTarget* target = g.target != 0 ? Find(players, g.target) : nullptr;
            if (target != nullptr) ScaleForParty(g, players, r.partyRadius);   // [foe-2] the leader grows with the party it fights

            // An action runs to its end whatever the target does (only death breaks it).
            if (g.action != GoblinAction::None) {
                if (IsWindup(g.action)) {
                    if (target != nullptr && g.action != GoblinAction::CleaveWindup) {
                        const glm::vec2 d(target->feet.x - g.feet.x, target->feet.z - g.feet.z);
                        if (glm::length(d) > 1.0e-3f) g.yaw = YawToward(d);
                        g.aim = target->feet;   // the throw locks at the launch, where the ring is drawn
                    }
                    if (tick < g.actionEnd) continue;
                    const FoeAttack row = RowOf(g, r);
                    Launch(g, ground, state, players, tick, hits, events, r, voxelSize);
                    g.action = row.item == GangItem::Cleave ? GoblinAction::Cleave : row.item == GangItem::Horn ? GoblinAction::Horn : GoblinAction::Throw;
                    g.actionEnd = tick + row.recoverTicks;
                    if (row.item == GangItem::Smoke) {   // [foe-7] behind its smoke it runs to a flank
                        state.flankUntil = g.actionEnd + r.flankTicks;
                        state.flankSide = static_cast<int8_t>(-state.flankSide);
                        ++state.flanks;
                    }
                    continue;
                }
                if (tick < g.actionEnd) continue;
                g.action = GoblinAction::None;
            }

            const float fromCamp = glm::length(glm::vec2(g.feet.x - state.camp.x, g.feet.z - state.camp.z));
            if ((g.state == GoblinState::Chase || g.state == GoblinState::Attack) &&
                (target == nullptr || fromCamp > r.leash || glm::length(target->feet - g.feet) > r.lose || tick - g.seenTick > r.lostTicks)) {
                g.target = 0;
                target = nullptr;
                SetState(g, GoblinState::Return, tick);
            }
            switch (g.state) {
            case GoblinState::Idle: {
                if (state.roving) {
                    const glm::vec2 d(g.home.x - g.feet.x, g.home.z - g.feet.z);
                    const float distance = glm::length(d);
                    if (distance > (state.resting ? 0.4f : 0.2f)) {
                        g.yaw = YawToward(d);
                        g.moving = ground.Move(g, d / distance * std::min((distance > 1.5f ? r.catchUpSpeed : r.walkSpeed) * dt, distance), body);
                    } else if (state.resting && index < state.look.size()) {
                        const float turn = state.look[index] - g.yaw;
                        g.yaw += std::clamp(std::atan2(std::sin(turn), std::cos(turn)), -0.05f, 0.05f);
                    }
                    break;
                }
                if ((tick + g.id * 37u) % 240u < 30u) g.yaw += 0.02f;
                break;
            }
            case GoblinState::Chase:
            case GoblinState::Attack: {
                const glm::vec2 d(target->feet.x - g.feet.x, target->feet.z - g.feet.z);
                const float distance = glm::length(d);
                if (distance > 1.0e-3f) g.yaw = YawToward(d);
                const bool level = std::abs(target->feet.y - g.feet.y) < 3.0f;
                // The leader's rally horn, in a fight, every hornEveryTicks (the first 5 s in).
                if (g.kind == FoeKind::Leader) {
                    if (state.nextHorn == 0) state.nextHorn = tick + 300u;
                    if (tick >= state.nextHorn) {
                        state.nextHorn = tick + r.hornEveryTicks;
                        StartRow(g, 2, HornRow(r), *target, tick, state, events, r, voxelSize);
                        break;
                    }
                }
                // One attack at a time: the first ready row whose range holds the target (areas under the gang's cap).
                bool started = false;
                for (uint8_t k = 0; k < def.attackCount && !started; ++k) {
                    const FoeAttack& row = def.attacks[k];
                    if (tick < g.nextUse[k] || distance < row.minRange || distance > row.maxRange || !level) continue;
                    // [foe-7] The last free area goes to an item that is not out yet: two potters never keep the keg and the smoke away.
                    const uint32_t reserved = row.area ? ReservedAreas(gang, state, tick, r) : 0u;
                    if (row.area && (reserved >= r.areaCap || (reserved + 1 == r.areaCap && ItemIsOut(gang, state, row.item, tick, r)))) {
                        ++state.capped;
                        continue;
                    }
                    // [foe-7] A wall early in the arc: it waits for a clear throw.
                    if (row.item != GangItem::Cleave && ArcBlockedAt(ground, ThrowAt(g, row, target->feet, tick, r), 0.0f, 1.0f) <= 0.8f) {
                        g.nextUse[k] = tick + kHoldTicks;
                        ++state.held;
                        continue;
                    }
                    StartRow(g, k, row, *target, tick, state, events, r, voxelSize);
                    started = true;
                }
                if (started) break;
                // Keep the role's range: close in, back off, or step sideways while in it.
                glm::vec2 move(0.0f);
                float speed = def.speed;
                const bool flank = g.kind == FoeKind::Lookout && tick < state.flankUntil && distance > 1.0e-3f;
                if (flank) {
                    move = glm::vec2(-d.y, d.x) / distance * static_cast<float>(state.flankSide) * r.flankSpeed * dt;
                } else if (distance > def.keepMax) {
                    move = d / distance * std::min(speed * dt, distance - def.keepMax + 0.2f);
                    SetState(g, GoblinState::Chase, tick);
                } else if (distance < def.keepMin && distance > 1.0e-3f) {
                    move = -d / distance * std::min(speed * 0.8f * dt, def.keepMin - distance);
                } else if (g.kind != FoeKind::Leader && distance > 1.0e-3f) {
                    const float side = ((tick / 180u + g.id) & 1u) != 0 ? 1.0f : -1.0f;
                    move = glm::vec2(-d.y, d.x) / distance * side * r.walkSpeed * dt;
                }
                if (glm::length(move) > 1.0e-5f) {
                    const glm::vec2 next = glm::vec2(g.feet.x, g.feet.z) + move;
                    if (glm::length(next - glm::vec2(state.camp.x, state.camp.z)) <= r.leash) g.moving = ground.Move(g, move, body);
                    if (flank && !g.moving) state.flankSide = static_cast<int8_t>(-state.flankSide);
                    if (flank && g.moving) g.yaw = YawToward(move);
                }
                break;
            }
            case GoblinState::Flee: {
                // Away from the nearest player, inside the leash; then back to camp.
                const GoblinTarget* nearest = nullptr;
                float best = 1.0e9f;
                for (const GoblinTarget& p : players) {
                    if (!p.alive) continue;
                    const float l = glm::length(p.feet - g.feet);
                    if (l < best) {
                        best = l;
                        nearest = &p;
                    }
                }
                if (nearest != nullptr) {
                    glm::vec2 away(g.feet.x - nearest->feet.x, g.feet.z - nearest->feet.z);
                    if (glm::length(away) < 1.0e-3f) away = glm::vec2(std::sin(g.yaw), std::cos(g.yaw));
                    away = glm::normalize(away);
                    const glm::vec2 step = away * r.fleeSpeed * dt;
                    const glm::vec2 next = glm::vec2(g.feet.x, g.feet.z) + step;
                    if (glm::length(next - glm::vec2(state.camp.x, state.camp.z)) <= r.leash) {
                        g.yaw = YawToward(away);
                        g.moving = ground.Move(g, step, body);
                    }
                }
                if (tick - g.stateTick >= r.fleeTicks) {
                    g.target = 0;
                    SetState(g, GoblinState::Return, tick);
                }
                break;
            }
            case GoblinState::Return: {
                const glm::vec2 d(g.home.x - g.feet.x, g.home.z - g.feet.z);
                const float distance = glm::length(d);
                if (distance < 0.3f) {
                    SetState(g, GoblinState::Idle, tick);
                    break;
                }
                g.yaw = YawToward(d);
                g.moving = ground.Move(g, d / distance * std::min(r.walkSpeed * dt, distance), body);
                if (!g.moving && tick - g.stateTick > 600u) {
                    // A trail's homes are on the map's ground: the voxels' floor may lie over or under it.
                    float floor = g.home.y;
                    if (!state.roving || ground.Floor({g.home.x, g.home.z}, g.home.y + 3.0f, g.home.y - 6.0f, floor)) g.feet = {g.home.x, floor, g.home.z};
                }
                break;
            }
            case GoblinState::Dead: break;
            }
        }
    }
}

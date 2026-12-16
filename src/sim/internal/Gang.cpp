module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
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

        void Hit(GangState& state, std::vector<GoblinHit>& hits, uint16_t foe, uint8_t player, int16_t amount, GangItem item) {
            if (amount <= 0) return;
            hits.push_back({foe, player, amount, GoblinAction::None, item});
            ++state.hits;
            state.damage += static_cast<uint32_t>(amount);
        }

        void StepAreas(GangState& state, std::span<const GoblinTarget> players, uint32_t tick, std::vector<GoblinHit>& hits, GangEvents& events) {
            for (GangArea& a : state.areas) {
                const FoeThrow& t = a.thrown;
                if (!a.landed && tick >= t.landTick) {
                    a.landed = true;
                    if (t.item != GangItem::Keg)
                        for (const GoblinTarget& p : players)
                            if (p.alive) Hit(state, hits, t.foe, p.player, GangLandingDamage(t, p.feet), t.item);
                }
                if (!a.landed) continue;
                if (t.item == GangItem::Keg) {
                    if (!a.blown && tick >= t.EndTick()) {
                        a.blown = true;
                        ++state.kegs;
                        events.blasts.push_back(t.to);
                        for (const GoblinTarget& p : players)
                            if (p.alive) Hit(state, hits, t.foe, p.player, GangLandingDamage(t, p.feet), t.item);
                    }
                    continue;
                }
                const FoeAttack row = GangAttackOf(t.item);
                if (row.everyTicks == 0 || tick <= t.landTick || tick >= t.EndTick() || (tick - t.landTick) % row.everyTicks != 0) continue;
                for (const GoblinTarget& p : players)
                    if (p.alive && InsideGangArea(t, p.feet)) Hit(state, hits, t.foe, p.player, row.lingerDamage, t.item);
            }
            std::erase_if(state.areas, [&](const GangArea& a) { return tick >= a.thrown.EndTick() && (a.thrown.item != GangItem::Keg || a.blown); });
        }

        /// The wind-up ended: the item leaves the hand (a FoeThrow), the cleave lands, the horn sounds.
        void Launch(Goblin& g, GoblinSet& gang, GangState& state, std::span<const GoblinTarget> players, uint32_t tick,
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
            glm::vec3 to = row.item == GangItem::Keg ? Cluster(players, g.feet, row.maxRange + 2.0f, g.aim) : g.aim;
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
            state.areas.push_back({t, false, false});
            events.throws.push_back(t);
            ++state.throws;
            if (row.item == GangItem::Caltrops) {
                Zone z = ZoneAround(ZoneKind::Chill, to, row.radius, t.landTick, row.lifeTicks, voxelSize);
                z.strength[0] = r.chillSlowQ;
                z.strength[1] = static_cast<int16_t>(r.chillTailTicks);
                events.zones.push_back(z);
            } else if (row.item == GangItem::Net) {
                events.zones.push_back(ZoneAround(ZoneKind::Root, to, row.radius, t.landTick, r.netRootTicks, voxelSize));
            }
            (void)gang;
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
                events.zones.push_back(z);
            }
        }

        /// Areas in flight, on the ground, or held in a member's wind-up (the cap reserves them).
        uint32_t ReservedAreas(const GoblinSet& gang, const GangState& state, uint32_t tick, const GangRules& r) {
            uint32_t n = LiveGangAreas(state, tick);
            for (const Goblin& g : gang.goblins)
                if (g.state != GoblinState::Dead && IsWindup(g.action) && RowOf(g, r).area) ++n;
            return n;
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
        StepAreas(state, players, tick, hits, events);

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
                    Launch(g, gang, state, players, tick, hits, events, r, voxelSize);
                    g.action = row.item == GangItem::Cleave ? GoblinAction::Cleave : row.item == GangItem::Horn ? GoblinAction::Horn : GoblinAction::Throw;
                    g.actionEnd = tick + row.recoverTicks;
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
                    if (row.area && ReservedAreas(gang, state, tick, r) >= r.areaCap) {
                        ++state.capped;
                        continue;
                    }
                    StartRow(g, k, row, *target, tick, state, events, r, voxelSize);
                    started = true;
                }
                if (started) break;
                // Keep the role's range: close in, back off, or step sideways while in it.
                glm::vec2 move(0.0f);
                float speed = def.speed;
                if (distance > def.keepMax) {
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

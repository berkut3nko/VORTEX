module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

module vortex.sim;

import vortex.fx;
import vortex.voxel;

// The dragon's fight on the summit tower (engine/docs/design/summit-tower.md "The fight"): the timetable, the attacks and
// the party's rules. Where the dragon is comes from BossPose.cpp.

namespace vortex::sim {

    namespace {
        constexpr float kTicksPerSecond = 60.0f;

        float Wrap(float a) { return std::remainder(a, 6.2831853f); }
        glm::vec2 Flat(const glm::vec3& v) { return {v.x, v.z}; }
        float FlatDistance(const glm::vec3& a, const glm::vec3& b) { return glm::length(Flat(a) - Flat(b)); }
        float AngleOf(const BossArena& arena, const glm::vec3& at) { return std::atan2(at.z - arena.centre.z, at.x - arena.centre.x); }
        size_t PhaseRow(const BossView& v) { return static_cast<size_t>(std::clamp<int>(v.phase, 1, 3) - 1); }

        bool ClearLine(const voxel::World& world, const glm::vec3& from, const glm::vec3& to) {
            const glm::vec3 d = to - from;
            const float length = glm::length(d);
            if (length < 0.5f) return true;
            const voxel::WorldRayHit hit = world.Raycast(glm::dvec3(from), d / length, length);
            return !hit.hit || hit.distance >= length - 0.4f;
        }

        /// Fire from `mouth` reaches a player: the chest or the head is in the open.
        bool Exposed(const voxel::World& world, const glm::vec3& mouth, const glm::vec3& feet) {
            return ClearLine(world, mouth, feet + glm::vec3(0.0f, 1.0f, 0.0f)) || ClearLine(world, mouth, feet + glm::vec3(0.0f, 1.65f, 0.0f));
        }

        void Enter(Boss& b, BossState state, uint32_t tick, uint32_t length) {
            b.view.state = state;
            b.view.start = tick;
            b.view.end = length > 0 ? tick + length : 0;
            b.view.attack = {};
            b.view.islandBurn = {};
            b.view.at = glm::vec3(0.0f);
        }

        void UpdatePhase(BossView& v) {
            const int h = static_cast<int>(v.health) * 3, m = v.maxHealth;
            v.phase = std::max<uint8_t>(v.phase, h <= m ? 3 : h <= 2 * m ? 2 : 1);   // a late player's health gives no phase back
        }

        glm::vec3 MouthAt(const BossView& v, const BossArena& arena, uint32_t tick, const fx::DragonRoute* ambient, const BossRules& r) {
            const fx::DragonStance s = BossStanceAt(v, arena, tick, ambient, r);
            return fx::DragonMouth(fx::DragonFramesAt(s.pose, s.rig));
        }

        /// The flight between the route and the perch: at about 45 m/s, 4 to 15 s.
        uint32_t RouteTicks(const BossArena& arena, uint32_t tick, const fx::DragonRoute* ambient) {
            BossView away;
            const float far = glm::length(BossStanceAt(away, arena, tick, ambient).pose.position - arena.perch);
            return static_cast<uint32_t>(std::clamp(far / 45.0f, 4.0f, 15.0f) * kTicksPerSecond);
        }

        /// Ends the fight: from where it is now, down or home.
        void BreakOff(Boss& b, const BossArena& arena, BossState next, uint32_t tick, uint32_t length, const fx::DragonRoute* ambient, const BossRules& r) {
            BossView& v = b.view;
            const glm::vec3 at = BossStanceAt(v, arena, tick, ambient, r).pose.position;
            uint8_t from = kBossPerch;   // out of the air
            if (v.state == BossState::Cling) from = v.place;
            else if (v.state == BossState::Charge || v.state == BossState::Fire) from = kBossCentre;
            if (v.state == BossState::Lap)
                v.angle = Wrap(v.angle + static_cast<float>(v.direction) * r.lapSpeed / r.lapRadius * static_cast<float>(tick - v.start) / kTicksPerSecond);
            Enter(b, next, tick, length);
            v.place = from;
            v.at = at;
            v.sealed = false;
        }
    }

    const char* ToString(BossState state) {
        switch (state) {
        case BossState::Away: return "away";
        case BossState::Arrive: return "arrive";
        case BossState::Perch: return "perch";
        case BossState::Wake: return "wake";
        case BossState::Launch: return "launch";
        case BossState::Lap: return "lap";
        case BossState::Approach: return "approach";
        case BossState::Cling: return "cling";
        case BossState::Land: return "land";
        case BossState::Charge: return "charge";
        case BossState::Fire: return "fire";
        case BossState::Fall: return "fall";
        case BossState::Dead: return "dead";
        case BossState::Return: return "return";
        case BossState::Leave: return "leave";
        case BossState::Gone: return "gone";
        }
        return "?";
    }

    const char* ToString(BossAttackKind kind) {
        switch (kind) {
        case BossAttackKind::None: return "none";
        case BossAttackKind::Strafe: return "strafe";
        case BossAttackKind::Bite: return "bite";
        case BossAttackKind::Breath: return "breath";
        case BossAttackKind::Stomp: return "stomp";
        case BossAttackKind::Floor: return "floor fire";
        }
        return "?";
    }

    BossArena BossArenaOf(const voxel::SummitTowerCourse& course) {
        const voxel::TowerArena& a = course.arena;
        BossArena out;
        out.centre = a.centre;
        out.radius = a.radius;
        out.clear = a.clear;
        out.ledgeFloor = a.ledgeFloor;
        out.galleryFloor = course.topFloor;
        out.perch = a.perch;
        for (size_t i = 0; i < out.clings.size() && i < a.clings.size(); ++i) out.clings[i] = a.clings[i];
        for (size_t i = 0; i + 1 < out.islands.size() && i < a.islands.size(); ++i) out.islands[i] = a.islands[i];
        // The perch's top is 9 m along the front and 8 m across it.
        const glm::vec3 front = glm::abs(a.perch - a.centre);
        const glm::vec3 half = front.x > front.z ? glm::vec3(4.5f, 0.0f, 4.0f) : glm::vec3(4.0f, 0.0f, 4.5f);
        out.islands.back() = {glm::vec3(a.perch.x - half.x, a.floor, a.perch.z - half.z), a.perch + half};
        out.gallery = course.top;
        out.portal = a.portal;
        out.pocket = a.pocket;
        out.gather = a.gather;
        out.stair.min = glm::min(a.portal.min, a.entrance);
        out.stair.max = glm::max(a.portal.max, a.entrance);
        return out;
    }

    bool BossArena::OnArena(const glm::vec3& feet) const {
        const float far = FlatDistance(feet, centre);
        if (far > 31.0f) return false;
        return feet.y >= centre.y - 0.5f || (far >= 17.0f && feet.y >= ledgeFloor - 0.5f);
    }

    bool BossArena::InGallery(const glm::vec3& feet) const { return gallery.Contains(feet) && feet.y >= galleryFloor - 0.3f; }

    bool BossArena::AtPortal(const glm::vec3& feet) const {
        return InGallery(feet) && FlatDistance(feet, 0.5f * (portal.min + portal.max)) < 6.0f;
    }

    voxel::TowerBox BossArena::FightBox() const {
        return {glm::vec3(centre.x - 32.0f, galleryFloor, centre.z - 32.0f), glm::vec3(centre.x + 32.0f, centre.y + 64.0f, centre.z + 32.0f)};
    }

    float BossFireFront(const BossView& v, double tick, const BossRules& r) {
        if (v.state != BossState::Fire) return 0.0f;
        return 31.0f * std::clamp(static_cast<float>(tick - static_cast<double>(v.start)) / static_cast<float>(std::max<uint16_t>(r.fireSpread, 1)), 0.0f, 1.0f);
    }

    int BossIslandAt(const BossArena& arena, const glm::vec3& feet, float over) {
        constexpr float kEdge = 0.3f;   // a player stands on an edge with half of the capsule past it
        for (size_t i = 0; i < arena.islands.size(); ++i) {
            const voxel::TowerBox& b = arena.islands[i];
            if (feet.x < b.min.x - kEdge || feet.x > b.max.x + kEdge || feet.z < b.min.z - kEdge || feet.z > b.max.z + kEdge) continue;
            if (feet.y >= b.max.y - 0.3f && feet.y <= b.max.y + over) return static_cast<int>(i);
        }
        return -1;
    }

    bool BossFireHolds(const BossView& v, const BossArena& arena, const glm::vec3& feet, uint32_t tick, const BossRules& r) {
        const float front = BossFireFront(v, tick, r);
        if (front <= 0.0f) return false;
        const int island = BossIslandAt(arena, feet, r.fireHeight);
        if (island >= 0) {
            const uint32_t burn = v.islandBurn[static_cast<size_t>(island)];
            return burn != 0 && tick >= burn;
        }
        if (feet.y >= arena.centre.y + r.fireHeight || FlatDistance(feet, arena.centre) > front) return false;
        const voxel::TowerBox& w = arena.stair;
        const bool stair = feet.x >= w.min.x - 0.5f && feet.x <= w.max.x + 0.5f && feet.z >= w.min.z - 0.5f && feet.z <= w.max.z + 0.5f &&
                           feet.y >= arena.galleryFloor + 0.2f;
        return stair || arena.OnArena(feet);
    }

    int16_t BossBlastDamage(std::span<const SpellStopper> volumes, const BlastDamageRule& rule, const glm::ivec3& centreQ, float voxelSize) {
        int16_t most = 0;
        for (const SpellStopper& s : volumes) {
            PlayerTuning size;
            size.height = s.height;
            size.radius = s.radius;
            most = std::max(most, BlastDamageAt(rule, centreQ, voxelSize, s.feet, size));
        }
        return most;
    }

    bool RayBoss(std::span<const SpellStopper> volumes, const glm::dvec3& eye, const glm::vec3& dir, double maxDistance, double& distance) {
        distance = maxDistance;
        bool met = false;
        const glm::dvec3 d = glm::normalize(glm::dvec3(dir));
        for (const SpellStopper& s : volumes) {
            const double radius = static_cast<double>(s.radius);
            const glm::dvec3 c = glm::dvec3(s.feet) + glm::dvec3(0.0, radius, 0.0) - eye;
            const double along = glm::dot(c, d), off2 = glm::dot(c, c) - along * along;
            if (along <= 0.0 || off2 > radius * radius) continue;
            const double t = std::max(0.0, along - std::sqrt(radius * radius - off2));
            if (t >= distance) continue;
            distance = t;
            met = true;
        }
        return met;
    }

    void StepBoss(Boss& b, const BossArena& arena, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick,
                  BossEvents& events, const fx::DragonRoute* ambient, const BossRules& r) {
        BossView& v = b.view;
        std::vector<const GoblinTarget*> standing;   // alive on the arena
        bool near = false, waits = false;
        for (const GoblinTarget& p : players) {
            if (p.player == 0 || p.player > 32 || !p.alive) continue;
            const bool on = arena.OnArena(p.feet);
            if (on) standing.push_back(&p);
            near = near || on || arena.InGallery(p.feet);
            waits = waits || arena.AtPortal(p.feet);
        }
        const auto join = [&] {
            const uint32_t before = b.members;
            for (const GoblinTarget* p : standing) b.members |= 1u << (p->player - 1);
            if (b.members == before) return;
            const int16_t most = PartyScaledHealth(r.health, static_cast<uint32_t>(std::popcount(b.members)));
            if (most <= v.maxHealth) return;   // grows only: a player who leaves makes it no weaker
            v.health = static_cast<int16_t>(v.health + (most - v.maxHealth));
            v.maxHealth = most;
        };
        const bool fighting = BossFighting(v.state);
        if (fighting) {
            join();
            for (const GoblinTarget& p : players) {
                if (!p.alive || !b.Member(p.player)) continue;
                // A fall past the gallery ends in the gallery; one who is far off is free.
                if (glm::length(p.feet - arena.centre) > r.leash) b.members &= ~(1u << (p.player - 1));
                else if (p.feet.y < arena.galleryFloor - 1.0f) events.rescues.push_back(p.player);
            }
            // The seal is open at first, then shut, but for a late player now and then.
            const bool early = tick < b.fightStart + r.sealAfter;
            if (!early && tick >= b.sealOpenUntil && b.sealShutSince == 0) b.sealShutSince = tick;
            if (b.sealShutSince != 0 && waits && (b.sealOpenUntil == 0 || tick >= b.sealShutSince + r.sealShutTicks)) {
                b.sealOpenUntil = tick + r.sealOpenTicks;
                b.sealShutSince = 0;
            }
            v.sealed = !early && tick >= b.sealOpenUntil;
            if (!standing.empty()) b.emptySince = 0;
            else if (b.emptySince == 0) b.emptySince = tick;
            else if (tick - b.emptySince >= r.lostTicks) {
                events.lost = events.reset = true;
                ++b.losses;
                BreakOff(b, arena, BossState::Return, tick, r.returnTicks, ambient, r);
                b.members = 0;
                b.emptySince = 0;
                b.dirty = false;
                return;
            }
        }

        const auto hurt = [&](uint8_t player, int16_t amount, BossAttackKind kind) {
            events.hits.push_back({player, amount, kind});
            ++b.hits;
            ++b.hitsBy[static_cast<size_t>(kind)];
        };
        const auto lapAngle = [&](uint32_t at) {
            return Wrap(v.angle + static_cast<float>(v.direction) * r.lapSpeed / r.lapRadius * static_cast<float>(at - v.start) / kTicksPerSecond);
        };
        const auto pick = [&]() -> const GoblinTarget* {
            if (standing.empty()) return nullptr;
            return standing[b.aim++ % standing.size()];
        };
        const size_t row = PhaseRow(v);
        const bool over = v.end != 0 && tick >= v.end;
        // Up to the lap, the other way round each time; from the middle by the side it came from.
        const auto launch = [&](uint8_t from) {
            const float at = from == kBossPerch ? AngleOf(arena, arena.perch) : from < 4 ? AngleOf(arena, arena.clings[from]) : v.angle;
            Enter(b, BossState::Launch, tick, r.launchTicks);
            v.place = from;
            v.direction = static_cast<int8_t>(-v.direction);
            v.angle = Wrap(at + kBossLaunchAhead * static_cast<float>(v.direction));
        };
        const auto settle = [&] {   // on the perch, whole again
            Enter(b, BossState::Perch, tick, 0);
            v.place = kBossPerch;
            v.phase = 1;
            v.health = v.maxHealth = r.health;
            b.emptySince = 0;
        };
        switch (v.state) {
        case BossState::Away:
            if (near) {
                Enter(b, BossState::Arrive, tick, RouteTicks(arena, tick, ambient));
                v.place = kBossPerch;
            }
            break;
        case BossState::Arrive:
        case BossState::Return:
            if (over) settle();
            break;
        case BossState::Perch:
            if (!standing.empty() && tick >= v.start + r.minPerchTicks) {
                Enter(b, BossState::Wake, tick, r.wakeTicks);
                events.started = true;
                ++b.fights;
                b.members = 0;
                b.cycle = 0;
                b.emptySince = 0;
                b.fightStart = tick;
                b.sealOpenUntil = b.sealShutSince = 0;
                b.dirty = true;
                join();
            } else if (near) {
                b.emptySince = 0;
            } else if (b.emptySince == 0) {
                b.emptySince = tick;
            } else if (tick - b.emptySince >= r.leaveTicks) {
                Enter(b, BossState::Leave, tick, RouteTicks(arena, tick, ambient));
            }
            break;
        case BossState::Leave:
        case BossState::Gone:
            if (over) Enter(b, BossState::Away, tick, 0);
            break;
        case BossState::Wake:
            if (over) launch(kBossPerch);
            break;
        case BossState::Launch:
            if (over) {
                Enter(b, BossState::Lap, tick, r.lapTicks[row]);
                b.nextAttack = tick + 60;
            }
            break;
        case BossState::Lap: {
            BossAttack& a = v.attack;
            if (a.kind == BossAttackKind::None && tick >= b.nextAttack && tick + r.strafeWindup + r.strafeBurn < v.end) {
                if (const GoblinTarget* t = pick()) {
                    a.kind = BossAttackKind::Strafe;
                    a.start = tick;
                    a.hit = tick + r.strafeWindup;
                    a.end = a.hit + r.strafeBurn;
                    // Along its flight at the moment of the fire, through the player's place now.
                    const float at = lapAngle(a.hit);
                    const glm::vec3 along = static_cast<float>(v.direction) * glm::vec3(-std::sin(at), 0.0f, std::cos(at));
                    a.from = t->feet - along * r.strafeHalfLength;
                    a.to = t->feet + along * r.strafeHalfLength;
                    b.nextAttack = tick + r.strafeEvery[row];
                    ++b.attacks;
                }
            }
            if (a.kind == BossAttackKind::Strafe) {
                if (tick == a.hit) b.strafeMouth = MouthAt(v, arena, tick, ambient, r);
                if (tick >= a.hit && tick < a.end && (tick - a.hit) % r.strafePulse == 0) {
                    const glm::vec2 line = Flat(a.to - a.from);
                    const float length = std::max(glm::length(line), 0.1f);
                    for (const GoblinTarget* p : standing) {
                        const glm::vec2 d = Flat(p->feet - a.from);
                        const float along = glm::dot(d, line) / length, across = std::abs(d.x * line.y - d.y * line.x) / length;
                        if (along < -0.5f || along > length + 0.5f || across > r.strafeHalfWidth || std::abs(p->feet.y - a.from.y) > r.fireHeight) continue;
                        if (!Exposed(world, b.strafeMouth, p->feet)) continue;
                        hurt(p->player, tick == a.hit ? r.strafeHit : r.strafeLinger, BossAttackKind::Strafe);
                    }
                }
                if (tick >= a.end) a = {};
            }
            if (!over) break;
            const float at = lapAngle(tick);
            // What it comes down for, by phase: true is the fire over the floor.
            static constexpr std::array<std::array<bool, 3>, 3> kFire{{{false, false, true}, {false, true, false}, {true, false, true}}};
            static constexpr std::array<uint8_t, 3> kLength{3, 2, 2};
            const bool fire = kFire[row][b.cycle % kLength[row]];
            b.cycle = static_cast<uint8_t>((b.cycle + 1) % kLength[row]);
            if (fire) {
                Enter(b, BossState::Land, tick, r.landTicks);
                v.place = kBossCentre;
                b.stompSent = false;
            } else {
                // The cling place nearest to 70 degrees on along the lap.
                uint8_t best = 0;
                float least = 1.0e9f;
                for (uint8_t k = 0; k < 4; ++k) {
                    const float off = std::abs(Wrap(static_cast<float>(v.direction) * (AngleOf(arena, arena.clings[k]) - at) - 1.22f));
                    if (off < least) {
                        least = off;
                        best = k;
                    }
                }
                Enter(b, BossState::Approach, tick, r.approachTicks);
                v.place = best;
            }
            v.angle = at;
            break;
        }
        case BossState::Approach:
            if (over) {
                Enter(b, BossState::Cling, tick, r.clingTicks[row]);
                b.nextAttack = tick + 75;
            }
            break;
        case BossState::Cling: {
            BossAttack& a = v.attack;
            if (a.kind == BossAttackKind::None && tick >= b.nextAttack && tick + r.breathWindup + r.breathTicks + r.biteRecover < v.end) {
                if (const GoblinTarget* t = pick()) {
                    // A bite when somebody stands under its head, every other time; else the breath.
                    const glm::vec3 base = BossNeckRoot(v, arena);
                    const GoblinTarget* under = nullptr;
                    for (const GoblinTarget* p : standing)
                        if (FlatDistance(p->feet, base) < r.biteReach && std::abs(p->feet.y - arena.centre.y) < 2.5f &&
                            (under == nullptr || FlatDistance(p->feet, base) < FlatDistance(under->feet, base)))
                            under = p;
                    const bool bite = under != nullptr && (b.attacks & 1u) == 0;
                    a.kind = bite ? BossAttackKind::Bite : BossAttackKind::Breath;
                    a.start = tick;
                    a.hit = tick + (bite ? r.biteWindup : r.breathWindup);
                    a.end = a.hit + (bite ? 1u : r.breathTicks);
                    a.from = bite ? under->feet : t->feet;
                    b.nextAttack = tick + std::max<uint32_t>(r.clingAttackEvery[row], a.end + r.biteRecover - tick);
                    ++b.attacks;
                }
            }
            if (a.kind == BossAttackKind::Bite && tick == a.hit)
                for (const GoblinTarget* p : standing)
                    if (glm::length(p->feet - a.from) < r.biteRadius) hurt(p->player, r.biteDamage, BossAttackKind::Bite);
            if (a.kind == BossAttackKind::Breath && tick >= a.hit && tick < a.end && (tick - a.hit) % r.breathPulse == 0) {
                const glm::vec3 mouth = MouthAt(v, arena, tick, ambient, r);
                const glm::vec2 dir = BossBreathDirection(v, arena, tick, r);
                for (const GoblinTarget* p : standing) {
                    const glm::vec2 d = Flat(p->feet - mouth);
                    const float far = glm::length(d);
                    if (far > r.breathRange || p->feet.y > mouth.y + 2.0f) continue;
                    if (far > 1.5f && glm::dot(d / far, dir) < std::cos(r.breathHalfAngle)) continue;
                    if (Exposed(world, mouth, p->feet)) hurt(p->player, r.breathDamage, BossAttackKind::Breath);
                }
            }
            if (a.kind != BossAttackKind::None && tick >= a.end + r.biteRecover) a = {};
            if (over) launch(v.place);
            break;
        }
        case BossState::Land:
            if (!b.stompSent && tick + r.stompLead >= v.end) {
                b.stompSent = true;
                const double q = 16.0 / static_cast<double>(world.VoxelSize());
                Zone z;
                z.kind = ZoneKind::Impulse;
                z.teamMask = 0xFF;
                z.shape.kind = voxel::kShapeCylinder;
                z.shape.a = voxel::MetresToQ(glm::dvec3(arena.centre), world.VoxelSize());
                z.shape.b = z.shape.a;
                z.shape.radiusQ = static_cast<uint16_t>(std::lround(static_cast<double>(r.stompPushRadius) * q));
                z.shape.halfHeightQ = static_cast<uint16_t>(std::lround(1.5 * q));
                z.startTick = v.end;
                z.duration = 1;
                z.strength[0] = r.stompPush;
                z.strength[1] = r.stompLift;
                events.zones.push_back(z);
            }
            if (over) {
                for (const GoblinTarget* p : standing)
                    if (FlatDistance(p->feet, arena.centre) < r.stompRadius && std::abs(p->feet.y - arena.centre.y) < 1.5f)
                        hurt(p->player, r.stompDamage, BossAttackKind::Stomp);
                Enter(b, BossState::Charge, tick, r.chargeTicks);
            }
            break;
        case BossState::Charge:
            if (over) {
                Enter(b, BossState::Fire, tick, r.fireTicks);
                ++b.fires;
            }
            break;
        case BossState::Fire: {
            for (const GoblinTarget* p : standing) {
                const int island = BossIslandAt(arena, p->feet, 0.6f);
                if (island >= 0 && v.islandBurn[static_cast<size_t>(island)] == 0) v.islandBurn[static_cast<size_t>(island)] = tick + r.islandTicks[row];
            }
            if (tick > v.start && (tick - v.start) % r.firePulse == 0)
                for (const GoblinTarget& p : players)   // who climbs the stair is not on the arena yet
                    if (p.alive && p.player != 0 && BossFireHolds(v, arena, p.feet, tick, r)) hurt(p.player, r.fireDamage, BossAttackKind::Floor);
            if (over) launch(kBossCentre);
            break;
        }
        case BossState::Fall:
            if (over) {
                Enter(b, BossState::Dead, tick, r.deadTicks);
                v.place = kBossCentre;
            }
            break;
        case BossState::Dead:
            if (over) Enter(b, BossState::Gone, tick, r.goneTicks);
            break;
        }
        // After a win the arena is made new once nobody stands on it, and at the latest before the dragon comes back.
        if (b.dirty && (v.state == BossState::Away || ((v.state == BossState::Dead || v.state == BossState::Gone) && standing.empty()))) {
            b.dirty = false;
            events.reset = true;
        }
    }

    int16_t DamageBoss(Boss& b, const BossArena& arena, int16_t amount, uint8_t source, uint32_t tick, bool& killed, const BossRules& r) {
        killed = false;
        BossView& v = b.view;
        if (amount <= 0 || !BossVulnerable(v.state) || !b.Member(source)) return 0;
        const int16_t taken = std::min(amount, v.health);
        v.health = static_cast<int16_t>(v.health - taken);
        b.damageTaken += static_cast<uint32_t>(taken);
        UpdatePhase(v);
        if (v.health > 0) return taken;
        killed = true;
        ++b.wins;
        b.lastWinTicks = tick - b.fightStart;
        BreakOff(b, arena, BossState::Fall, tick, r.fallTicks, nullptr, r);   // it flies no route in a fight
        b.emptySince = 0;
        return taken;
    }
}

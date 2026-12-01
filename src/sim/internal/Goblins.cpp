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

// The goblins' brain and movement (engine/docs/design/characters.md "Goblins"). Movement is kinematic on the voxels: a
// goblin stands on the highest walkable voxel under its feet within a step up and a drop, and a solid voxel at its knee or
// head blocks a move.

namespace vortex::sim {

    namespace {
        using Walkable = std::array<bool, 256>;

        Walkable WalkableIds(const voxel::World& world) {
            Walkable w{};
            const voxel::MaterialLibrary* materials = world.Materials();
            for (int id = 1; id < 256; ++id) {
                if (materials == nullptr) {
                    w[id] = true;
                    continue;
                }
                const uint32_t flags = materials->Get(voxel::kWorldPalette, static_cast<uint8_t>(id)).flags;
                w[id] = (flags & (voxel::MaterialFlag_Liquid | voxel::MaterialFlag_Foliage | voxel::MaterialFlag_Film)) == 0;
            }
            return w;
        }

        bool Solid(const voxel::World& world, const Walkable& walkable, const glm::ivec3& v) { return walkable[world.GetVoxel(v)]; }

        /// The chunk that holds voxel `v` is loaded (an unloaded chunk reads as air: a goblin over it neither falls nor moves).
        bool Loaded(const voxel::World& world, const glm::ivec3& v) {
            constexpr int s = static_cast<int>(voxel::kChunkSize);
            auto div = [](int a) { return a >= 0 ? a / s : -((-a + s - 1) / s); };
            return world.IsChunkLoaded({div(v.x), div(v.y), div(v.z)});
        }

        /// The floor (the top of the highest solid voxel) in the column at `xz` from `top` down to `bottom` metres; false if
        /// the column holds none.
        bool FloorAt(const voxel::World& world, const Walkable& walkable, glm::vec2 xz, float top, float bottom, float& floor) {
            const float vs = world.VoxelSize();
            const glm::ivec3 hi = world.WorldToVoxel(glm::dvec3(xz.x, top, xz.y));
            const glm::ivec3 lo = world.WorldToVoxel(glm::dvec3(xz.x, bottom, xz.y));
            for (int y = hi.y; y >= lo.y; --y)
                if (Solid(world, walkable, {hi.x, y, hi.z})) {
                    floor = static_cast<float>(y + 1) * vs;
                    return true;
                }
            return false;
        }

        /// The body from 0.45 m over `floor` to its height is free of solid voxels at `xz` (and at its radius along
        /// the move's direction).
        bool Clear(const voxel::World& world, const Walkable& walkable, glm::vec2 xz, float floor, const GoblinRules& r) {
            const float vs = world.VoxelSize();
            for (float h = 0.45f; h <= r.height; h += vs) {
                if (Solid(world, walkable, world.WorldToVoxel(glm::dvec3(xz.x, floor + h, xz.y)))) return false;
            }
            return true;
        }

        /// Moves `g` by `delta` (metres along x and z) on the floor: the whole move, else along x or z alone. True if it
        /// moved.
        bool Move(Goblin& g, const voxel::World& world, const Walkable& walkable, glm::vec2 delta, const GoblinRules& r) {
            const glm::vec2 from(g.feet.x, g.feet.z);
            const glm::vec2 tries[3] = {delta, {delta.x, 0.0f}, {0.0f, delta.y}};
            for (const glm::vec2& d : tries) {
                if (glm::length(d) < 1.0e-5f) continue;
                const glm::vec2 to = from + d;
                const glm::vec2 probe = from + d + glm::normalize(d) * r.radius;
                float floor = 0.0f;
                if (!FloorAt(world, walkable, to, g.feet.y + r.stepUp, g.feet.y - r.dropMax, floor)) continue;
                float probeFloor = 0.0f;
                if (!FloorAt(world, walkable, probe, g.feet.y + r.stepUp, g.feet.y - r.dropMax, probeFloor)) continue;   // no ledge walks
                if (!Clear(world, walkable, to, floor, r) || !Clear(world, walkable, probe, std::max(floor, probeFloor), r)) continue;
                g.feet = glm::vec3(to.x, floor, to.y);
                return true;
            }
            return false;
        }

        float YawToward(glm::vec2 d) { return std::atan2(-d.x, -d.y); }

        void SetState(Goblin& g, GoblinState s, uint32_t tick) {
            if (g.state == s) return;
            g.state = s;
            g.stateTick = tick;
        }

        bool LineOfSight(const voxel::World& world, const glm::vec3& a, const glm::vec3& b) {
            const glm::vec3 d = b - a;
            const float length = glm::length(d);
            if (length < 0.3f) return true;
            const voxel::WorldRayHit hit = world.Raycast(glm::dvec3(a), d / length, length);
            return !hit.hit || hit.distance >= length - 0.3f;
        }

        const GoblinTarget* Find(std::span<const GoblinTarget> players, uint8_t player) {
            for (const GoblinTarget& p : players)
                if (p.player == player && p.alive) return &p;
            return nullptr;
        }
    }

    const char* ToString(GoblinState state) {
        switch (state) {
        case GoblinState::Idle: return "idle";
        case GoblinState::Chase: return "chase";
        case GoblinState::Attack: return "attack";
        case GoblinState::Flee: return "flee";
        case GoblinState::Return: return "return";
        case GoblinState::Dead: return "dead";
        }
        return "?";
    }

    GoblinSet MakeGoblins(std::span<const voxel::GoblinHome> homes, const glm::vec3& middle, const GoblinRules& rules) {
        GoblinSet set;
        set.middle = middle;
        for (size_t i = 0; i < homes.size(); ++i) {
            Goblin g;
            g.id = static_cast<uint16_t>(i + 1);
            g.home = g.feet = homes[i].feet;
            g.chief = homes[i].chief;
            g.maxHealth = g.health = g.chief ? rules.chiefHealth : rules.health;
            g.yaw = static_cast<float>(i) * 1.7f;
            set.goblins.push_back(g);
        }
        return set;
    }

    void StepGoblins(GoblinSet& set, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick, float dt,
                     std::vector<GoblinHit>& hits, const GoblinRules& r) {
        if (set.goblins.empty()) return;
        // The respawn: nobody near the dungeon for respawnTicks brings the dead back home.
        bool someoneNear = false;
        for (const GoblinTarget& p : players)
            if (p.alive && glm::length(p.feet - set.middle) < r.emptyRadius) someoneNear = true;
        if (someoneNear) {
            set.emptySince = 0;
        } else if (set.emptySince == 0) {
            set.emptySince = tick;
        } else if (tick - set.emptySince >= r.respawnTicks) {
            bool any = false;
            for (Goblin& g : set.goblins) {
                if (g.state != GoblinState::Dead && g.health == g.maxHealth) continue;
                any = true;
                const uint8_t attacks = g.attackSeq, taken = g.hitSeq;
                const uint16_t id = g.id;
                const glm::vec3 home = g.home;
                const bool chief = g.chief;
                g = Goblin{};
                g.id = id;
                g.home = g.feet = home;
                g.chief = chief;
                g.maxHealth = g.health = chief ? r.chiefHealth : r.health;
                g.attackSeq = attacks;
                g.hitSeq = taken;
                g.stateTick = tick;
            }
            if (any) ++set.respawns;
            set.emptySince = tick;
        }

        // Nothing to do while no player is near: the goblins stand (the cost of an empty dungeon is one distance per player).
        if (!someoneNear) {
            for (Goblin& g : set.goblins) {
                g.moving = false;
                if (g.state == GoblinState::Dead && !g.gone && tick - g.stateTick >= r.corpseTicks) g.gone = true;
            }
            return;
        }

        const Walkable walkable = WalkableIds(world);
        for (Goblin& g : set.goblins) {
            g.moving = false;
            if (g.state == GoblinState::Dead) {
                if (!g.gone && tick - g.stateTick >= r.corpseTicks) g.gone = true;
                continue;
            }
            // Nothing happens over a chunk that is not loaded yet (it reads as air).
            const glm::ivec3 under = world.WorldToVoxel(glm::dvec3(g.feet) - glm::dvec3(0.0, 0.1, 0.0));
            if (!Loaded(world, under) || !Loaded(world, under - glm::ivec3(0, 16, 0))) continue;
            // Fall when the floor went (a blast under it).
            {
                float floor = 0.0f;
                if (!FloorAt(world, walkable, {g.feet.x, g.feet.z}, g.feet.y + 0.05f, g.feet.y - 0.2f, floor)) {
                    if (FloorAt(world, walkable, {g.feet.x, g.feet.z}, g.feet.y, g.feet.y - 12.0f, floor)) g.feet.y = std::max(floor, g.feet.y - 0.5f);
                    else g.feet.y -= 0.5f;
                }
            }
            const glm::vec3 eye = g.feet + glm::vec3(0.0f, r.height * 0.85f, 0.0f);
            // Sight, every sightEveryTicks, staggered by id: the nearest living player in sight.
            if ((tick + g.id) % r.sightEveryTicks == 0 && g.state != GoblinState::Flee) {
                const GoblinTarget* best = nullptr;
                float bestDistance = r.sight;
                for (const GoblinTarget& p : players) {
                    if (!p.alive) continue;
                    const float d = glm::length(p.feet - g.feet);
                    if (d >= bestDistance && !(p.player == g.target && d < r.lose)) continue;
                    ++set.sightChecks;
                    if (!LineOfSight(world, eye, p.feet + glm::vec3(0.0f, 1.5f, 0.0f))) continue;
                    if (p.player == g.target) g.seenTick = tick;
                    if (d < bestDistance) {
                        best = &p;
                        bestDistance = d;
                    }
                }
                if (best != nullptr && (g.state == GoblinState::Idle || g.state == GoblinState::Return)) {
                    g.target = best->player;
                    g.seenTick = tick;
                    SetState(g, GoblinState::Chase, tick);
                }
            }
            const GoblinTarget* target = g.target != 0 ? Find(players, g.target) : nullptr;
            const float fromHome = glm::length(glm::vec2(g.feet.x - g.home.x, g.feet.z - g.home.z));
            if ((g.state == GoblinState::Chase || g.state == GoblinState::Attack) &&
                (target == nullptr || fromHome > r.leash || glm::length(target->feet - g.feet) > r.lose || tick - g.seenTick > r.lostTicks)) {
                g.target = 0;
                target = nullptr;
                SetState(g, GoblinState::Return, tick);
            }
            switch (g.state) {
            case GoblinState::Idle: {
                // A slow look around now and then.
                if ((tick + g.id * 37u) % 240u < 30u) g.yaw += 0.02f;
                break;
            }
            case GoblinState::Chase:
            case GoblinState::Attack: {
                const glm::vec2 d(target->feet.x - g.feet.x, target->feet.z - g.feet.z);
                const float distance = glm::length(d);
                if (distance > 1.0e-3f) g.yaw = YawToward(d);
                if (distance > r.reach * 0.8f) {
                    SetState(g, GoblinState::Chase, tick);
                    const float step = std::min(r.chaseSpeed * dt, distance - r.reach * 0.7f);
                    if (step > 0.0f) g.moving = Move(g, world, walkable, d / distance * step, r);
                }
                if (distance <= r.reach && std::abs(target->feet.y - g.feet.y) < 1.2f) {
                    SetState(g, GoblinState::Attack, tick);
                    if (tick >= g.nextAttack) {
                        g.nextAttack = tick + r.attackTicks;
                        ++g.attackSeq;
                        hits.push_back({g.id, target->player, g.chief ? r.chiefHit : r.hit});
                    }
                }
                break;
            }
            case GoblinState::Flee: {
                glm::vec2 away = target != nullptr ? glm::vec2(g.feet.x - target->feet.x, g.feet.z - target->feet.z) : glm::vec2(g.home.x - g.feet.x, g.home.z - g.feet.z);
                if (fromHome > r.leash * 0.8f) away = glm::vec2(g.home.x - g.feet.x, g.home.z - g.feet.z);
                const float l = glm::length(away);
                if (l > 1.0e-3f) {
                    g.yaw = YawToward(away);
                    g.moving = Move(g, world, walkable, away / l * (r.fleeSpeed * dt), r);
                }
                if (tick - g.stateTick >= r.fleeTicks) SetState(g, GoblinState::Return, tick);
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
                g.moving = Move(g, world, walkable, d / distance * std::min(r.walkSpeed * dt, distance), r);
                // Stuck on the way home for 10 s: put back home (out of the players' sight in the dungeon).
                if (!g.moving && tick - g.stateTick > 600u) g.feet = g.home;
                break;
            }
            case GoblinState::Dead: break;
            }
        }
    }

    bool DamageGoblin(GoblinSet& set, uint16_t id, int16_t amount, uint8_t source, uint32_t tick, const GoblinRules& r) {
        if (id == 0 || id > set.goblins.size() || amount <= 0) return false;
        Goblin& g = set.goblins[id - 1];
        if (g.state == GoblinState::Dead) return false;
        g.health = static_cast<int16_t>(std::max(0, g.health - amount));
        ++g.hitSeq;
        if (g.health == 0) {
            SetState(g, GoblinState::Dead, tick);
            g.target = 0;
            ++set.kills;
            return true;
        }
        if (source != 0) {
            g.target = source;
            g.seenTick = tick;
        }
        if (g.health * 4 <= g.maxHealth && g.state != GoblinState::Flee) SetState(g, GoblinState::Flee, tick);
        else if (g.state == GoblinState::Idle || g.state == GoblinState::Return) SetState(g, GoblinState::Chase, tick);
        (void)r;
        return false;
    }

    uint16_t RayGoblin(const GoblinSet& set, const glm::dvec3& eye, const glm::vec3& dir, double maxDistance, double& distance,
                       const GoblinRules& r) {
        uint16_t best = 0;
        distance = maxDistance;
        const glm::dvec3 d = glm::normalize(glm::dvec3(dir));
        for (const Goblin& g : set.goblins) {
            if (g.state == GoblinState::Dead) continue;
            // The goblin as a vertical capsule: the ray's closest approach to its axis, tested at a few heights.
            for (double h = r.radius; h <= r.height - r.radius + 1.0e-6; h += 0.2) {
                const glm::dvec3 c = glm::dvec3(g.feet) + glm::dvec3(0.0, h, 0.0);
                const double t = glm::dot(c - eye, d);
                if (t <= 0.0 || t >= distance) continue;
                if (glm::length(eye + d * t - c) <= static_cast<double>(r.radius) + 0.05) {
                    distance = t;
                    best = g.id;
                }
            }
        }
        return best;
    }

    void GoblinsInBlast(const GoblinSet& set, const BlastDamageRule& rule, const glm::ivec3& centreQ, float voxelSize, std::vector<GoblinDamage>& out,
                        const GoblinRules& r) {
        PlayerTuning size;
        size.height = r.height;
        size.radius = r.radius;
        for (const Goblin& g : set.goblins) {
            if (g.state == GoblinState::Dead) continue;
            const int16_t amount = BlastDamageAt(rule, centreQ, voxelSize, g.feet, size);
            if (amount > 0) out.push_back({g.id, amount});
        }
    }

    void GoblinsNear(const GoblinSet& set, const glm::vec3& point, float radius, int16_t centre, std::vector<GoblinDamage>& out) {
        for (const Goblin& g : set.goblins) {
            if (g.state == GoblinState::Dead) continue;
            const float d = glm::length(g.feet + glm::vec3(0.0f, 0.55f, 0.0f) - point);
            if (d >= radius) continue;
            const int16_t amount = static_cast<int16_t>(std::lround(static_cast<float>(centre) * (1.0f - d / radius)));
            if (amount > 0) out.push_back({g.id, amount});
        }
    }

    uint32_t LivingGoblins(const GoblinSet& set) {
        uint32_t n = 0;
        for (const Goblin& g : set.goblins) n += g.state != GoblinState::Dead ? 1u : 0u;
        return n;
    }
}

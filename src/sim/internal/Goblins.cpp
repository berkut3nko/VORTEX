module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.voxel;

// The goblins' brain and movement (engine/docs/design/characters.md "Goblins"). Movement is kinematic on the voxels: a
// goblin stands on the highest walkable voxel under its feet within a step up and a drop, and a solid voxel at its knee or
// head blocks a move. No randomness: every choice follows from the states, the ids and the voxels.

namespace vortex::sim {

    namespace {
        using Walkable = std::array<bool, 256>;
        constexpr float kTwoPi = 6.2831853f;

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

        /// Water stands more than `depth` metres over `floor` at `xz`.
        bool DeepWater(const voxel::World& world, glm::vec2 xz, float floor, float depth) {
            return IsWater(world, world.GetVoxel(world.WorldToVoxel(glm::dvec3(xz.x, floor + depth, xz.y))));
        }

        /// The body from 0.45 m over `floor` to its height is free of solid voxels at `xz`.
        bool Clear(const voxel::World& world, const Walkable& walkable, glm::vec2 xz, float floor, const GoblinRules& r) {
            const float vs = world.VoxelSize();
            for (float h = 0.45f; h <= r.height; h += vs) {
                if (Solid(world, walkable, world.WorldToVoxel(glm::dvec3(xz.x, floor + h, xz.y)))) return false;
            }
            return true;
        }

        bool TryStep(Goblin& g, const voxel::World& world, const Walkable& walkable, glm::vec2 d, const GoblinRules& r) {
            if (glm::length(d) < 1.0e-5f) return false;
            const glm::vec2 from(g.feet.x, g.feet.z);
            const glm::vec2 to = from + d;
            const glm::vec2 probe = from + d + glm::normalize(d) * r.radius;
            float floor = 0.0f;
            if (!FloorAt(world, walkable, to, g.feet.y + r.stepUp, g.feet.y - r.dropMax, floor)) return false;
            float probeFloor = 0.0f;
            if (!FloorAt(world, walkable, probe, g.feet.y + r.stepUp, g.feet.y - r.dropMax, probeFloor)) return false;   // no ledge walks
            if (!Clear(world, walkable, to, floor, r) || !Clear(world, walkable, probe, std::max(floor, probeFloor), r)) return false;
            // Foes do not swim: none walks into deep water. One that stands in it (a shove) may walk out.
            if (DeepWater(world, probe, probeFloor, r.wadeDepth) && !DeepWater(world, from, g.feet.y, r.wadeDepth)) return false;
            g.feet = glm::vec3(to.x, floor, to.y);
            return true;
        }

        /// Moves `g` by `delta` (metres along x and z) on the floor: the whole move, else (with `slide`) along x or z
        /// alone. When those are blocked or make less than a third of the step (the goal is straight through a wall),
        /// it follows the wall sideways and keeps that side until the whole move is open again. True if it moved.
        bool Move(Goblin& g, const voxel::World& world, const Walkable& walkable, glm::vec2 delta, const GoblinRules& r, bool slide = true) {
            if (g.slowQ > 0) delta *= static_cast<float>(16 - std::min<int>(g.slowQ, 16)) / 16.0f;
            if (TryStep(g, world, walkable, delta, r)) {
                g.detour = 0;
                return true;
            }
            if (!slide) return false;
            const float length = glm::length(delta);
            if (g.detour == 0) {
                const glm::vec2 axes[2] = {{delta.x, 0.0f}, {0.0f, delta.y}};
                for (const glm::vec2& d : axes)
                    if (glm::length(d) >= length * 0.34f && TryStep(g, world, walkable, d, r)) return true;
                g.detour = (g.id & 1u) != 0 ? 1 : -1;
            }
            for (int k = 0; k < 2; ++k) {
                const glm::vec2 side = static_cast<float>(g.detour) * glm::vec2(-delta.y, delta.x);
                if (TryStep(g, world, walkable, side, r)) return true;
                g.detour = static_cast<int8_t>(-g.detour);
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

        bool Chasing(const Goblin& g) { return g.state == GoblinState::Chase || g.state == GoblinState::Attack; }

        float Bearing(const glm::vec3& from, const glm::vec3& to) { return std::atan2(to.z - from.z, to.x - from.x); }

        float Wrap(float a) {
            a = std::fmod(a, kTwoPi);
            return a < 0.0f ? a + kTwoPi : a;
        }

        /// The flank angles (around each target, from the target to the goblin): the chasers of one target keep their
        /// order round it and spread evenly from the bearing of the one with the lowest id. NaN for a goblin that chases
        /// alone or not at all (it goes straight).
        void FlankAngles(const GoblinSet& set, std::span<const GoblinTarget> players, std::vector<float>& out) {
            const size_t n = set.goblins.size();
            out.assign(n, std::numeric_limits<float>::quiet_NaN());
            std::vector<uint16_t> group;
            for (size_t i = 0; i < n; ++i) {
                const Goblin& first = set.goblins[i];
                if (!Chasing(first) || first.target == 0 || !std::isnan(out[i])) continue;
                const GoblinTarget* t = Find(players, first.target);
                if (t == nullptr) continue;
                // `first` has the lowest index (and id) of its group: it is the anchor.
                group.clear();
                for (size_t j = i; j < n; ++j) {
                    const Goblin& g = set.goblins[j];
                    if (Chasing(g) && g.target == first.target) group.push_back(static_cast<uint16_t>(j));
                }
                if (group.size() < 2) continue;
                const float anchor = Bearing(t->feet, first.feet);
                std::vector<std::pair<float, uint16_t>> order;
                for (const uint16_t j : group) order.push_back({j == i ? 0.0f : Wrap(Bearing(t->feet, set.goblins[j].feet) - anchor), j});
                std::sort(order.begin(), order.end());
                const float step = kTwoPi / static_cast<float>(order.size());
                for (size_t k = 0; k < order.size(); ++k) out[order[k].second] = anchor + step * static_cast<float>(k);
            }
        }

        /// A retreat's goal: the first of 7 points `coverDistance` away (straight away from the target first, then 45, 90
        /// and 135 degrees either side) with a floor near the goblin's and no line from the target's eye; else the first
        /// with a floor. One ray per tested point.
        glm::vec3 FindCover(const Goblin& g, const voxel::World& world, const Walkable& walkable, const GoblinTarget* target,
                            const GoblinRules& r, uint32_t& rays) {
            glm::vec2 away = target != nullptr ? glm::vec2(g.feet.x - target->feet.x, g.feet.z - target->feet.z)
                                               : glm::vec2(g.home.x - g.feet.x, g.home.z - g.feet.z);
            if (glm::length(away) < 1.0e-3f) away = glm::vec2(std::sin(g.yaw), std::cos(g.yaw));   // behind it
            away = glm::normalize(away);
            static constexpr float kTurns[7] = {0.0f, 0.785398f, -0.785398f, 1.570796f, -1.570796f, 2.356194f, -2.356194f};
            bool haveFallback = false;
            glm::vec3 fallback = g.home;
            for (const float turn : kTurns) {
                const float c = std::cos(turn), s = std::sin(turn);
                const glm::vec2 dir(away.x * c - away.y * s, away.x * s + away.y * c);
                const glm::vec2 at = glm::vec2(g.feet.x, g.feet.z) + dir * r.coverDistance;
                float floor = 0.0f;
                if (!FloorAt(world, walkable, at, g.feet.y + 1.5f, g.feet.y - 2.0f, floor)) continue;
                const glm::vec3 point(at.x, floor, at.y);
                if (!Clear(world, walkable, at, floor, r)) continue;
                if (!haveFallback) {
                    haveFallback = true;
                    fallback = point;
                }
                if (target == nullptr) return point;
                ++rays;
                if (!LineOfSight(world, target->feet + glm::vec3(0.0f, 1.5f, 0.0f), point + glm::vec3(0.0f, 0.8f, 0.0f))) return point;
            }
            return fallback;
        }

        /// The chief's action phases. True while the action holds the goblin (no other move or swing this tick).
        bool StepAction(Goblin& g, GoblinSet& set, const voxel::World& world, const Walkable& walkable, std::span<const GoblinTarget> players,
                        const GoblinTarget* target, uint32_t tick, float dt, std::vector<GoblinHit>& hits, const GoblinRules& r) {
            switch (g.action) {
            case GoblinAction::None: return false;
            case GoblinAction::SlamWindup: {
                if (target != nullptr) {
                    const glm::vec2 d(target->feet.x - g.feet.x, target->feet.z - g.feet.z);
                    if (glm::length(d) > 1.0e-3f) g.yaw = YawToward(d);
                }
                if (tick < g.actionEnd) return true;
                ++g.attackSeq;
                for (const GoblinTarget& p : players) {
                    if (!p.alive) continue;
                    const int16_t amount = GoblinSlamDamageAt(g.feet, p.feet, r);
                    if (amount > 0) hits.push_back({g.id, p.player, amount, GoblinAction::Slam});
                }
                g.action = GoblinAction::Slam;
                g.actionEnd = tick + r.slamRecoverTicks;
                return true;
            }
            case GoblinAction::Slam: {
                if (tick < g.actionEnd) return true;
                g.action = GoblinAction::None;
                g.nextAttack = std::max(g.nextAttack, tick + 10u);
                return false;
            }
            case GoblinAction::ChargeWindup: {
                // It turns to its target until the lock, then holds the direction it will run.
                if (target != nullptr && tick + r.chargeLockTicks < g.actionEnd) {
                    const glm::vec2 d(target->feet.x - g.feet.x, target->feet.z - g.feet.z);
                    const float l = glm::length(d);
                    if (l > 1.0e-3f) {
                        g.yaw = YawToward(d);
                        g.chargeDir = d / l;
                        g.chargeLeft = std::min(l + r.chargeOvershoot, r.chargeSpeed * dt * static_cast<float>(r.chargeMaxTicks));
                    }
                }
                if (tick < g.actionEnd) return true;
                g.action = GoblinAction::Charge;
                g.actionEnd = tick + r.chargeMaxTicks;
                ++g.attackSeq;
                ++set.charges;
                return true;
            }
            case GoblinAction::Charge: {
                const float step = std::min(r.chargeSpeed * dt, g.chargeLeft);
                const bool moved = step > 1.0e-4f && Move(g, world, walkable, g.chargeDir * step, r, false);
                g.moving = moved;
                g.chargeLeft -= step;
                bool struck = false;
                for (const GoblinTarget& p : players) {
                    if (!p.alive || std::abs(p.feet.y - g.feet.y) >= 1.2f) continue;
                    if (glm::length(glm::vec2(p.feet.x - g.feet.x, p.feet.z - g.feet.z)) >= r.chargeHitRadius) continue;
                    hits.push_back({g.id, p.player, r.chargeDamage, GoblinAction::Charge});
                    struck = true;
                    break;   // the first player met stops it
                }
                if (!struck && moved && g.chargeLeft > 1.0e-3f && tick < g.actionEnd) return true;
                g.action = GoblinAction::None;
                g.nextCharge = tick + r.chargeCooldownTicks;
                g.nextAttack = std::max(g.nextAttack, tick + 20u);
                return true;
            }
            case GoblinAction::ThrowWindup:
            case GoblinAction::Throw:
            case GoblinAction::NetWindup:
            case GoblinAction::CleaveWindup:
            case GoblinAction::Cleave:
            case GoblinAction::HornWindup:
            case GoblinAction::Horn:
                return false;   // the gang's actions; sim::StepGang steps them
            }
            return false;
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

    const char* ToString(GoblinAction action) {
        switch (action) {
        case GoblinAction::None: return "none";
        case GoblinAction::SlamWindup: return "slam wind-up";
        case GoblinAction::Slam: return "slam";
        case GoblinAction::ChargeWindup: return "charge wind-up";
        case GoblinAction::Charge: return "charge";
        case GoblinAction::ThrowWindup: return "throw wind-up";
        case GoblinAction::Throw: return "throw";
        case GoblinAction::NetWindup: return "net wind-up";
        case GoblinAction::CleaveWindup: return "cleave wind-up";
        case GoblinAction::Cleave: return "cleave";
        case GoblinAction::HornWindup: return "horn wind-up";
        case GoblinAction::Horn: return "horn";
        }
        return "?";
    }

    const char* ToString(FoeKind kind) {
        switch (kind) {
        case FoeKind::Goblin: return "goblin";
        case FoeKind::Chief: return "chief";
        case FoeKind::Potter: return "potter";
        case FoeKind::Lookout: return "lookout";
        case FoeKind::Trapper: return "trapper";
        case FoeKind::Powderman: return "powderman";
        case FoeKind::Leader: return "leader";
        }
        return "?";
    }

    const char* ToString(GangItem item) {
        switch (item) {
        case GangItem::None: return "none";
        case GangItem::FirePot: return "fire pot";
        case GangItem::Smoke: return "smoke bomb";
        case GangItem::Caltrops: return "caltrops";
        case GangItem::Net: return "net";
        case GangItem::Keg: return "powder keg";
        case GangItem::Cleave: return "cleave";
        case GangItem::Horn: return "rally horn";
        }
        return "?";
    }

    Goblin* FindFoe(GoblinSet& set, uint16_t id) {
        if (id < set.firstId || static_cast<size_t>(id - set.firstId) >= set.goblins.size()) return nullptr;
        return &set.goblins[id - set.firstId];
    }

    const Goblin* FindFoe(const GoblinSet& set, uint16_t id) {
        if (id < set.firstId || static_cast<size_t>(id - set.firstId) >= set.goblins.size()) return nullptr;
        return &set.goblins[id - set.firstId];
    }

    int16_t PartyScaledHealth(int16_t base, uint32_t players) {
        const int n = static_cast<int>(std::clamp<uint32_t>(players, 1u, 4u));
        return static_cast<int16_t>(static_cast<int>(base) * (4 + 3 * (n - 1)) / 4);
    }

    bool ScaleForParty(Goblin& g, std::span<const GoblinTarget> players, float radius) {
        if (g.scaled || (g.kind != FoeKind::Chief && g.kind != FoeKind::Leader)) return false;
        g.scaled = true;
        uint32_t near = 0;
        for (const GoblinTarget& p : players) near += p.alive && glm::length(p.feet - g.feet) < radius ? 1u : 0u;
        const int16_t to = PartyScaledHealth(g.maxHealth, near);
        if (to == g.maxHealth) return false;
        g.health = static_cast<int16_t>(static_cast<int>(g.health) * to / std::max<int>(1, g.maxHealth));
        g.maxHealth = to;
        return true;
    }

    FoeGround::FoeGround(const voxel::World& world) : m_World(world), m_Walkable(WalkableIds(world)) {}

    bool FoeGround::Loaded(const glm::vec3& feet) const {
        const glm::ivec3 under = m_World.WorldToVoxel(glm::dvec3(feet) - glm::dvec3(0.0, 0.1, 0.0));
        return sim::Loaded(m_World, under) && sim::Loaded(m_World, under - glm::ivec3(0, 16, 0));
    }

    void FoeGround::Settle(Goblin& g) const {
        float floor = 0.0f;
        if (FloorAt(m_World, m_Walkable, {g.feet.x, g.feet.z}, g.feet.y + 0.05f, g.feet.y - 0.2f, floor)) return;
        if (FloorAt(m_World, m_Walkable, {g.feet.x, g.feet.z}, g.feet.y, g.feet.y - 12.0f, floor)) g.feet.y = std::max(floor, g.feet.y - 0.5f);
        else g.feet.y -= 0.5f;
    }

    bool FoeGround::Move(Goblin& g, glm::vec2 delta, const GoblinBody& body, bool slide) const {
        GoblinRules r = m_Rules;
        r.height = body.height;
        r.radius = body.radius;
        return sim::Move(g, m_World, m_Walkable, delta, r, slide);
    }

    void SlowFrostedFoes(GoblinSet& set, const CastContext& ctx, const SpellTable& table) {
        for (size_t i = 0; i < set.goblins.size(); ++i) {
            Goblin& g = set.goblins[i];
            g.slowQ = ctx.goblinFrost.contains(g.id) ? table.frostSlowQ : uint8_t{0};
        }
    }

    bool FoeGround::Sight(const glm::vec3& a, const glm::vec3& b) const { return LineOfSight(m_World, a, b); }

    bool FoeGround::Clear(const glm::vec3& a, const glm::vec3& b) const {
        const int steps = std::max(1, static_cast<int>(std::ceil(glm::length(b - a) / (0.5f * m_World.VoxelSize()))));
        for (int k = 0; k <= steps; ++k)
            if (Solid(m_World, m_Walkable, m_World.WorldToVoxel(glm::dvec3(glm::mix(a, b, static_cast<float>(k) / static_cast<float>(steps)))))) return false;
        return true;
    }

    bool FoeGround::Floor(glm::vec2 xz, float top, float bottom, float& floor) const { return FloorAt(m_World, m_Walkable, xz, top, bottom, floor); }

    GoblinSet MakeGoblins(std::span<const voxel::GoblinHome> homes, const glm::vec3& middle, const GoblinRules& rules) {
        GoblinSet set;
        set.middle = middle;
        for (size_t i = 0; i < homes.size(); ++i) {
            Goblin g;
            g.id = static_cast<uint16_t>(i + 1);
            g.home = g.feet = homes[i].feet;
            g.chief = homes[i].chief;
            g.kind = g.chief ? FoeKind::Chief : FoeKind::Goblin;
            g.maxHealth = g.health = g.chief ? rules.chiefHealth : rules.health;
            g.yaw = static_cast<float>(i) * 1.7f;
            set.goblins.push_back(g);
        }
        return set;
    }

    void StepGoblins(GoblinSet& set, const voxel::World& world, std::span<const GoblinTarget> players, uint32_t tick, float dt,
                     std::vector<GoblinHit>& hits, const GoblinRules& r, std::vector<GoblinSlam>* slams) {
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
                g.kind = chief ? FoeKind::Chief : FoeKind::Goblin;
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
        std::vector<float> flank;
        FlankAngles(set, players, flank);
        // [foe-1] The chief's step reads its larger capsule (GoblinSize): head room, walls and cover.
        GoblinRules chiefRules = r;
        chiefRules.height = r.chiefHeight;
        chiefRules.radius = r.chiefRadius;
        for (size_t index = 0; index < set.goblins.size(); ++index) {
            Goblin& g = set.goblins[index];
            g.moving = false;
            if (g.state == GoblinState::Dead) {
                if (!g.gone && tick - g.stateTick >= r.corpseTicks) g.gone = true;
                continue;
            }
            const GoblinRules& body = g.chief ? chiefRules : r;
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
            const glm::vec3 eye = g.feet + glm::vec3(0.0f, body.height * 0.85f, 0.0f);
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
                    ScaleForParty(g, players);   // [foe-2] the chief grows with the party it first sees
                    SetState(g, GoblinState::Chase, tick);
                }
            }
            // [foe-2] A chief that a hit (not its sight) woke grows with the party once it fights.
            if (g.state == GoblinState::Chase || g.state == GoblinState::Attack) ScaleForParty(g, players);
            const GoblinTarget* target = g.target != 0 ? Find(players, g.target) : nullptr;
            // An action runs to its end whatever the target does.
            if (StepAction(g, set, world, walkable, players, target, tick, dt, hits, body)) continue;
            const float fromHome = glm::length(glm::vec2(g.feet.x - g.home.x, g.feet.z - g.home.z));
            if (Chasing(g) && (target == nullptr || fromHome > r.leash || glm::length(target->feet - g.feet) > r.lose || tick - g.seenTick > r.lostTicks)) {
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
                const bool level = std::abs(target->feet.y - g.feet.y) < 1.2f;
                if (distance > 1.0e-3f) g.yaw = YawToward(d);
                // The chief's specials: a slam close by, a charge from afar along a clear line.
                if (g.chief && level) {
                    if (distance <= r.slamTrigger && tick >= g.nextSlam) {
                        g.action = GoblinAction::SlamWindup;
                        g.actionEnd = tick + r.slamWindupTicks;
                        g.nextSlam = g.actionEnd + r.slamCooldownTicks;
                        ++set.slams;
                        if (slams != nullptr) slams->push_back({g.id, g.actionEnd, g.feet});
                        SetState(g, GoblinState::Attack, tick);
                        break;
                    }
                    if (distance >= r.chargeMin && distance <= r.chargeMax && tick >= g.nextCharge && tick - g.seenTick <= r.sightEveryTicks) {
                        g.action = GoblinAction::ChargeWindup;
                        g.actionEnd = tick + r.chargeWindupTicks;
                        g.nextCharge = g.actionEnd + r.chargeCooldownTicks;
                        g.chargeDir = d / distance;
                        g.chargeLeft = std::min(distance + r.chargeOvershoot, r.chargeSpeed * dt * static_cast<float>(r.chargeMaxTicks));
                        SetState(g, GoblinState::Chase, tick);
                        break;
                    }
                }
                // The goal: straight at the target alone; with others, its own side of the target (a ring of
                // flankRing while far, inside the reach when near).
                glm::vec2 goal(target->feet.x, target->feet.z);
                float stopAt = r.reach * 0.7f;
                if (!std::isnan(flank[index])) {
                    const float ring = distance > r.flankNear ? r.flankRing : r.reach * 0.75f;
                    goal += glm::vec2(std::cos(flank[index]), std::sin(flank[index])) * ring;
                    stopAt = 0.1f;
                }
                const glm::vec2 toGoal = goal - glm::vec2(g.feet.x, g.feet.z);
                const float goalDistance = glm::length(toGoal);
                if (distance > r.reach * 0.8f || goalDistance > 0.3f) {
                    if (distance > r.reach) SetState(g, GoblinState::Chase, tick);
                    const float step = std::min(r.chaseSpeed * dt, goalDistance - stopAt);
                    if (step > 0.0f && goalDistance > 1.0e-3f) g.moving = Move(g, world, walkable, toGoal / goalDistance * step, body);
                    // A blocked flank goes straight at the target.
                    if (!g.moving && distance > r.reach * 0.8f && !std::isnan(flank[index]))
                        g.moving = Move(g, world, walkable, d / distance * std::min(r.chaseSpeed * dt, distance - r.reach * 0.7f), body);
                }
                const glm::vec2 now(target->feet.x - g.feet.x, target->feet.z - g.feet.z);
                if (glm::length(now) <= r.reach && level) {
                    SetState(g, GoblinState::Attack, tick);
                    if (tick >= g.nextAttack) {
                        g.nextAttack = tick + r.attackTicks;
                        ++g.attackSeq;
                        hits.push_back({g.id, target->player, g.chief ? r.chiefHit : r.hit, GoblinAction::None});
                    }
                }
                break;
            }
            case GoblinState::Flee: {
                // A retreat to cover (found once), then back to the fight with health it got back on the way.
                if (!g.coverFound) {
                    g.cover = FindCover(g, world, walkable, target, body, set.sightChecks);
                    g.coverFound = true;
                }
                glm::vec2 to(g.cover.x - g.feet.x, g.cover.z - g.feet.z);
                if (fromHome > r.leash * 0.8f) to = glm::vec2(g.home.x - g.feet.x, g.home.z - g.feet.z);
                const float l = glm::length(to);
                if (l > 0.2f) {
                    g.yaw = YawToward(to);
                    g.moving = Move(g, world, walkable, to / l * std::min(r.fleeSpeed * dt, l), body);
                } else if (target != nullptr) {
                    g.yaw = YawToward(glm::vec2(target->feet.x - g.feet.x, target->feet.z - g.feet.z));   // it watches from cover
                }
                if (r.retreatHealTicks > 0 && (tick - g.stateTick) % r.retreatHealTicks == r.retreatHealTicks - 1)
                    g.health = static_cast<int16_t>(std::min<int>(g.maxHealth, g.health + 1));
                if (tick - g.stateTick >= r.fleeTicks) {
                    if (target != nullptr) {
                        g.seenTick = tick;
                        SetState(g, GoblinState::Chase, tick);
                    } else {
                        SetState(g, GoblinState::Return, tick);
                    }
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
                g.moving = Move(g, world, walkable, d / distance * std::min(r.walkSpeed * dt, distance), body);
                // Stuck on the way home for 10 s: put back home (out of the players' sight in the dungeon).
                if (!g.moving && tick - g.stateTick > 600u) g.feet = g.home;
                break;
            }
            case GoblinState::Dead: break;
            }
        }
    }

    bool DamageGoblin(GoblinSet& set, uint16_t id, int16_t amount, uint8_t source, uint32_t tick, const GoblinRules& r) {
        Goblin* found = FindFoe(set, id);
        if (found == nullptr || amount <= 0) return false;
        Goblin& g = *found;
        if (g.state == GoblinState::Dead) return false;
        g.health = static_cast<int16_t>(std::max(0, g.health - amount));
        ++g.hitSeq;
        g.hurtTick = tick;
        if (g.health == 0) {
            SetState(g, GoblinState::Dead, tick);
            g.target = 0;
            g.action = GoblinAction::None;
            ++set.kills;
            return true;
        }
        if (source != 0) {
            g.target = source;
            g.seenTick = tick;
        }
        // A goblin (never the chief, never a gang member: the gang flees when its leader falls) retreats once per life when
        // its health is low; an action is never broken off.
        if (g.kind == FoeKind::Goblin && !g.retreated && g.action == GoblinAction::None && g.health * 100 <= g.maxHealth * r.retreatPercent) {
            g.retreated = true;
            g.coverFound = false;
            ++set.retreats;
            SetState(g, GoblinState::Flee, tick);
        } else if (g.state == GoblinState::Idle || g.state == GoblinState::Return) {
            SetState(g, GoblinState::Chase, tick);
        }
        return false;
    }

    uint32_t ActionTicksLeft(const Goblin& g, uint32_t tick) {
        if (g.action == GoblinAction::None || g.actionEnd <= tick) return 0;
        return g.actionEnd - tick;
    }

    int16_t GoblinSlamDamageAt(const glm::vec3& centre, const glm::vec3& feet, const GoblinRules& r) {
        if (std::abs(feet.y - centre.y) > r.slamHalfHeight) return 0;
        const float d = glm::length(glm::vec2(feet.x - centre.x, feet.z - centre.z));
        if (d >= r.slamRadius) return 0;
        const float f = d / r.slamRadius;
        return static_cast<int16_t>(std::lround(static_cast<float>(r.slamDamage) + (static_cast<float>(r.slamRimDamage) - static_cast<float>(r.slamDamage)) * f));
    }

    Zone GoblinSlamZone(const GoblinSlam& slam, float voxelSize, const GoblinRules& r) {
        const double q = 16.0 / static_cast<double>(voxelSize);
        Zone z;
        z.kind = ZoneKind::Impulse;
        z.teamMask = 0xFF;
        z.shape.kind = voxel::kShapeCylinder;
        z.shape.a = voxel::MetresToQ(glm::dvec3(slam.centre), voxelSize);
        z.shape.b = z.shape.a;
        z.shape.radiusQ = static_cast<uint16_t>(std::lround(static_cast<double>(r.slamRadius) * q));
        z.shape.halfHeightQ = static_cast<uint16_t>(std::lround(static_cast<double>(r.slamHalfHeight) * q));
        z.startTick = slam.landTick;
        z.duration = 1;
        z.strength[0] = r.slamPush;
        z.strength[1] = r.slamLift;
        return z;
    }

    uint16_t RayGoblin(const GoblinSet& set, const glm::dvec3& eye, const glm::vec3& dir, double maxDistance, double& distance,
                       const GoblinRules& r) {
        uint16_t best = 0;
        distance = maxDistance;
        const glm::dvec3 d = glm::normalize(glm::dvec3(dir));
        for (const Goblin& g : set.goblins) {
            if (g.state == GoblinState::Dead) continue;
            // The goblin as a vertical capsule (GoblinSize): the ray's closest approach to its axis, tested at a few heights.
            const GoblinBody body = GoblinSize(r, g);
            for (double h = body.radius; h <= body.height - body.radius + 1.0e-6; h += 0.2) {
                const glm::dvec3 c = glm::dvec3(g.feet) + glm::dvec3(0.0, h, 0.0);
                const double t = glm::dot(c - eye, d);
                if (t <= 0.0 || t >= distance) continue;
                if (glm::length(eye + d * t - c) <= static_cast<double>(body.radius) + 0.05) {
                    distance = t;
                    best = g.id;
                }
            }
        }
        return best;
    }

    void GoblinsInBlast(const GoblinSet& set, const BlastDamageRule& rule, const glm::ivec3& centreQ, float voxelSize, std::vector<GoblinDamage>& out,
                        const GoblinRules& r) {
        for (const Goblin& g : set.goblins) {
            if (g.state == GoblinState::Dead) continue;
            const GoblinBody body = GoblinSize(r, g);
            PlayerTuning size;
            size.height = body.height;
            size.radius = body.radius;
            const int16_t amount = BlastDamageAt(rule, centreQ, voxelSize, g.feet, size);
            if (amount > 0) out.push_back({g.id, amount});
        }
    }

    void GoblinsNear(const GoblinSet& set, const glm::vec3& point, float radius, int16_t centre, std::vector<GoblinDamage>& out,
                     const GoblinRules& r) {
        for (const Goblin& g : set.goblins) {
            if (g.state == GoblinState::Dead) continue;
            const float d = glm::length(g.feet + glm::vec3(0.0f, GoblinSize(r, g).height * 0.5f, 0.0f) - point);   // its middle
            if (d >= radius) continue;
            const int16_t amount = static_cast<int16_t>(std::lround(static_cast<float>(centre) * (1.0f - d / radius)));
            if (amount > 0) out.push_back({g.id, amount});
        }
    }

    GoblinBody GoblinSize(const GoblinRules& r, const Goblin& g) {
        if (g.kind == FoeKind::Leader) return kLeaderBody;
        if (IsGangKind(g.kind)) return kGangBody;
        return g.chief ? GoblinBody{r.chiefHeight, r.chiefRadius} : GoblinBody{r.height, r.radius};
    }

    std::vector<SpellStopper> GoblinStoppers(const GoblinSet& set, const GoblinRules& r) {
        std::vector<SpellStopper> out;
        for (const Goblin& g : set.goblins) {
            if (g.state == GoblinState::Dead) continue;
            const GoblinBody body = GoblinSize(r, g);
            out.push_back({g.id, g.feet, body.radius, body.height});
        }
        return out;
    }

    uint32_t LivingGoblins(const GoblinSet& set) {
        uint32_t n = 0;
        for (const Goblin& g : set.goblins) n += g.state != GoblinState::Dead ? 1u : 0u;
        return n;
    }

    uint8_t GoblinBloodStage(int health, int maxHealth) {
        if (maxHealth <= 0) return 0;
        if (health * 4 > maxHealth * 3) return 0;
        if (health * 2 > maxHealth) return 1;
        if (health * 4 > maxHealth) return 2;
        return 3;
    }
}

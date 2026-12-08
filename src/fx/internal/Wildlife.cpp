module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr float kPi = 3.14159265f;
        constexpr float kProbe = 0.5f;   // m ahead where the ground is tested

        uint32_t Hash2(uint32_t a, uint32_t b) {
            uint32_t h = a * 0x9e3779b1u ^ (b + 0x7f4a7c15u) * 0x85ebca77u;
            h ^= h >> 15;
            h *= 0x2c1b3c6du;
            h ^= h >> 12;
            h *= 0x297a2d39u;
            h ^= h >> 15;
            return h;
        }

        float WrapAngle(float a) {
            while (a > kPi) a -= 2.0f * kPi;
            while (a < -kPi) a += 2.0f * kPi;
            return a;
        }

        /// The yaw (sim::YawRadians: 0 faces -z) of a horizontal direction.
        float YawOf(glm::vec2 dir) { return std::atan2(-dir.x, -dir.y); }
        glm::vec2 Facing(float yaw) { return {-std::sin(yaw), -std::cos(yaw)}; }

        /// Whether a step of kProbe from `at` along `dir` lands on walkable ground the animal can climb.
        bool CanStep(const Animal& a, glm::vec2 dir, const AnimalSpec& spec, const GroundQuery& ground) {
            const glm::vec2 to = glm::vec2(a.position.x, a.position.z) + dir * kProbe;
            const GroundSample g = ground(to.x, to.y);
            return g.walkable && std::abs(g.y - a.position.y) <= spec.maxStep;
        }

        /// The direction nearest to `want` (turned by 0, +-45, +-90, +-135 degrees) the animal can step along; `want`
        /// itself when none can.
        glm::vec2 Steer(const Animal& a, glm::vec2 want, const AnimalSpec& spec, const GroundQuery& ground) {
            static constexpr float kTurns[] = {0.0f, 0.785f, -0.785f, 1.571f, -1.571f, 2.356f, -2.356f};
            for (const float t : kTurns) {
                const float c = std::cos(t), s = std::sin(t);
                const glm::vec2 d(want.x * c - want.y * s, want.x * s + want.y * c);
                if (CanStep(a, d, spec, ground)) return d;
            }
            return want;
        }
    }

    AnimalSpec SpecOf(AnimalKind kind) {
        AnimalSpec s;
        if (kind == AnimalKind::Deer) {
            s.walkSpeed = 1.2f;
            s.fleeSpeed = 9.0f;
            s.notice = 18.0f;
            s.safe = 35.0f;
            s.turnRate = 4.0f;
            s.maxFlee = 6.0f;
            s.maxStep = 0.7f;
        } else {
            s.walkSpeed = 1.0f;
            s.fleeSpeed = 6.0f;
            s.notice = 9.0f;
            s.safe = 25.0f;
            s.turnRate = 8.0f;
            s.maxFlee = 5.0f;
            s.maxStep = 0.5f;
        }
        return s;
    }

    float AnimalRandom(Animal& animal) {
        const uint32_t h = Hash2(animal.id, animal.step++);
        return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
    }

    StepEvents StepAnimal(Animal& a, float dt, const WildlifeSenses& senses, const GroundQuery& ground) {
        StepEvents ev;
        dt = std::clamp(dt, 0.0f, 0.25f);
        if (a.state == AnimalState::Dead) {
            a.deadAge += dt;
            return ev;
        }
        const AnimalSpec spec = SpecOf(a.kind);
        const glm::vec2 here(a.position.x, a.position.z);

        // Blasts: inside the radius (and a margin) it dies, within the scare distance it runs from the nearest.
        float nearestBlast = 1.0e30f;
        glm::vec2 blastAt(0.0f);
        for (const WildBlast& b : senses.blasts) {
            if (!(b.radius >= 0.0f) || !std::isfinite(b.center.x) || !std::isfinite(b.center.y) || !std::isfinite(b.center.z)) continue;
            const float d = glm::length(b.center - (a.position + glm::vec3(0.0f, 0.3f, 0.0f)));
            if (d < b.radius + kBlastKillMargin) {
                a.state = AnimalState::Dead;
                a.speed = 0.0f;
                a.deadAge = 0.0f;
                ev.killed = true;
                return ev;
            }
            if (d < nearestBlast) {
                nearestBlast = d;
                blastAt = glm::vec2(b.center.x, b.center.z);
            }
        }
        const auto flee = [&](glm::vec2 from) {
            if (a.state != AnimalState::Flee) ev.fled = true;
            a.state = AnimalState::Flee;
            a.threat = from;
            a.timer = spec.maxFlee;
        };
        if (nearestBlast < kBlastScareDistance) flee(blastAt);
        if (senses.hasPlayer && a.state != AnimalState::Flee) {
            const glm::vec2 p(senses.player.x, senses.player.z);
            if (glm::length(p - here) < spec.notice && std::abs(senses.player.y - a.position.y) < 12.0f) flee(p);
        }

        float wantSpeed = 0.0f;
        glm::vec2 want = Facing(a.yaw);
        a.timer -= dt;
        switch (a.state) {
            case AnimalState::Graze:
                if (a.timer <= 0.0f) {
                    // A new spot 3-10 m away, preferably forest ground; four tries, else graze on.
                    for (int i = 0; i < 4; ++i) {
                        const float angle = AnimalRandom(a) * 2.0f * kPi;
                        const float dist = 3.0f + 7.0f * AnimalRandom(a);
                        const glm::vec2 t = here + glm::vec2(std::cos(angle), std::sin(angle)) * dist;
                        const GroundSample g = ground(t.x, t.y);
                        if (g.walkable && (g.forest || i == 3)) {
                            a.state = AnimalState::Walk;
                            a.target = t;
                            a.timer = 12.0f;
                            break;
                        }
                    }
                    if (a.state == AnimalState::Graze) a.timer = 1.0f + 2.0f * AnimalRandom(a);
                }
                break;
            case AnimalState::Walk: {
                const glm::vec2 to = a.target - here;
                const float d = glm::length(to);
                if (d < 0.5f || a.timer <= 0.0f) {
                    a.state = AnimalState::Graze;
                    a.timer = 2.0f + 4.0f * AnimalRandom(a);
                } else {
                    want = to / d;
                    wantSpeed = spec.walkSpeed;
                }
                break;
            }
            case AnimalState::Flee: {
                const glm::vec2 away = here - a.threat;
                const float d = glm::length(away);
                if (d > spec.safe || a.timer <= 0.0f) {
                    a.state = AnimalState::Graze;
                    a.timer = 1.0f + 3.0f * AnimalRandom(a);
                } else {
                    want = d > 1.0e-3f ? away / d : Facing(a.yaw);
                    wantSpeed = spec.fleeSpeed;
                }
                break;
            }
            case AnimalState::Dead: break;
        }

        if (wantSpeed > 0.0f) {
            want = Steer(a, want, spec, ground);
            const float turn = WrapAngle(YawOf(want) - a.yaw);
            const float maxTurn = spec.turnRate * dt;
            a.yaw = WrapAngle(a.yaw + std::clamp(turn, -maxTurn, maxTurn));
        }
        a.speed += (wantSpeed - a.speed) * std::min(1.0f, dt * 5.0f);
        if (a.speed > 0.01f) {
            const glm::vec2 dir = Facing(a.yaw);
            // Never onto ground it cannot take: it stops (and turns on the next steps) instead.
            if (CanStep(a, dir, spec, ground)) {
                const glm::vec2 next = here + dir * (a.speed * dt);
                const GroundSample g = ground(next.x, next.y);
                if (g.walkable) {
                    a.position = glm::vec3(next.x, g.y, next.y);
                    a.groundAge = 0.0f;
                }
            } else {
                a.speed = 0.0f;
            }
        }
        // The ground under a still animal can change (a blast, a spell, a Rise): it samples it twice a second, and at
        // once after a blast within the scare distance, and stands on what it finds.
        a.groundAge += dt;
        if (a.groundAge >= kGroundRecheck || nearestBlast < kBlastScareDistance) {
            a.groundAge = 0.0f;
            const GroundSample g = ground(a.position.x, a.position.z);
            if (g.walkable) a.position.y = g.y;
        }
        return ev;
    }

    WildlifeSpawner::WildlifeSpawner(const WildlifeConfig& config) : m_Config(config) {}

    uint32_t WildlifeSpawner::Spawn(AnimalKind kind, float x, float z, const GroundQuery& ground) {
        const GroundSample g = ground(x, z);
        if (!g.walkable) return 0;
        Animal a;
        a.id = m_NextId++;
        a.kind = kind;
        a.position = glm::vec3(x, g.y, z);
        a.step = m_Config.seed * 7919u;
        a.yaw = (AnimalRandom(a) * 2.0f - 1.0f) * kPi;
        a.timer = 1.0f + 3.0f * AnimalRandom(a);
        m_Animals.push_back(a);
        m_Pending.push_back({WildlifeEvent::Kind::Spawned, a.id, kind, a.position});
        ++m_Spawned;
        m_MaxAlive = std::max(m_MaxAlive, static_cast<uint32_t>(m_Animals.size()));
        return a.id;
    }

    void WildlifeSpawner::Scare(glm::vec2 from) {
        for (Animal& a : m_Animals) {
            if (a.state == AnimalState::Dead) continue;
            if (a.state != AnimalState::Flee) {
                ++m_Fled;
                m_Pending.push_back({WildlifeEvent::Kind::Fled, a.id, a.kind, a.position});
            }
            a.state = AnimalState::Flee;
            a.threat = from;
            a.timer = SpecOf(a.kind).maxFlee;
        }
    }

    const Animal* WildlifeSpawner::Find(uint32_t id) const {
        for (const Animal& a : m_Animals)
            if (a.id == id) return &a;
        return nullptr;
    }

    int WildlifeSpawner::Count(AnimalKind kind) const {
        int n = 0;
        for (const Animal& a : m_Animals) n += a.kind == kind && a.state != AnimalState::Dead ? 1 : 0;
        return n;
    }

    void WildlifeSpawner::Update(float dt, const WildlifeSenses& senses, const GroundQuery& ground, bool spawn) {
        m_Events.swap(m_Pending);
        m_Pending.clear();

        // Spawn: one try every interval, a group on forest ground in the ring around the player.
        m_SpawnTimer -= dt;
        if (spawn && senses.hasPlayer && m_SpawnTimer <= 0.0f) {
            m_SpawnTimer = m_Config.spawnInterval;
            const int rabbits = Count(AnimalKind::Rabbit), deer = Count(AnimalKind::Deer);
            Animal roll;
            roll.id = 0x5eed0000u ^ m_Config.seed;
            roll.step = (m_Tries++) * 64u;
            const bool wantDeer = deer < m_Config.maxDeer && (rabbits >= m_Config.maxRabbits || AnimalRandom(roll) < 0.35f);
            const bool wantRabbit = !wantDeer && rabbits < m_Config.maxRabbits;
            if (wantDeer || wantRabbit) {
                const float angle = AnimalRandom(roll) * 2.0f * kPi;
                const float r = m_Config.ringMin + (m_Config.ringMax - m_Config.ringMin) * AnimalRandom(roll);
                const glm::vec2 at = glm::vec2(senses.player.x, senses.player.z) + glm::vec2(std::cos(angle), std::sin(angle)) * r;
                const GroundSample g = ground(at.x, at.y);
                if (g.walkable && g.forest) {
                    const AnimalKind kind = wantDeer ? AnimalKind::Deer : AnimalKind::Rabbit;
                    const int room = wantDeer ? m_Config.maxDeer - deer : m_Config.maxRabbits - rabbits;
                    const int group = std::min(room, 1 + static_cast<int>(AnimalRandom(roll) * (wantDeer ? 3.0f : 2.0f)));
                    const float spread = wantDeer ? 4.0f : 3.0f;
                    for (int i = 0; i < group; ++i) {
                        const glm::vec2 p = at + glm::vec2(AnimalRandom(roll) - 0.5f, AnimalRandom(roll) - 0.5f) * (2.0f * spread);
                        Spawn(kind, p.x, p.y, ground);
                    }
                    for (WildlifeEvent& e : m_Pending) m_Events.push_back(e);
                    m_Pending.clear();
                }
            }
        }

        for (Animal& a : m_Animals) {
            const StepEvents ev = StepAnimal(a, dt, senses, ground);
            if (ev.fled) {
                ++m_Fled;
                m_Events.push_back({WildlifeEvent::Kind::Fled, a.id, a.kind, a.position});
            }
            if (ev.killed) {
                ++m_Killed;
                m_Events.push_back({WildlifeEvent::Kind::Killed, a.id, a.kind, a.position});
            }
        }

        // Remove the dead and the far.
        const glm::vec2 player(senses.player.x, senses.player.z);
        for (size_t i = 0; i < m_Animals.size();) {
            const Animal& a = m_Animals[i];
            const bool far = senses.hasPlayer && glm::length(glm::vec2(a.position.x, a.position.z) - player) > m_Config.despawn;
            if (a.state == AnimalState::Dead || far) {
                m_Events.push_back({WildlifeEvent::Kind::Removed, a.id, a.kind, a.position});
                m_Animals[i] = m_Animals.back();
                m_Animals.pop_back();
            } else {
                ++i;
            }
        }
    }

    ButterflyPose ButterflyAt(uint32_t id, double time) {
        const uint32_t h = Hash2(id, 0xb077e7f1u);
        const float p1 = static_cast<float>(h & 1023u) * (2.0f * kPi / 1024.0f);
        const float p2 = static_cast<float>((h >> 10) & 1023u) * (2.0f * kPi / 1024.0f);
        const float p3 = static_cast<float>((h >> 20) & 1023u) * (2.0f * kPi / 1024.0f);
        const float rate = 0.8f + 0.4f * static_cast<float>(h >> 30) / 3.0f;
        // Wrap the time per butterfly so float stays precise in a long session (the periods are not shared: a seam once
        // an hour at most, and the flutter is irregular anyway).
        const float t = static_cast<float>(std::fmod(time, 3600.0)) * rate;
        ButterflyPose pose;
        // Two incommensurate loops sideways, a bob in height: within 1.6 m and 0.2..1.3 m.
        pose.offset.x = 1.0f * std::sin(0.7f * t + p1) + 0.6f * std::sin(1.9f * t + p2);
        pose.offset.z = 1.0f * std::cos(0.9f * t + p3) + 0.6f * std::sin(1.3f * t + p1);
        pose.offset.y = 0.75f + 0.35f * std::sin(1.7f * t + p2) + 0.2f * std::sin(4.3f * t + p3);
        const float len = std::sqrt(pose.offset.x * pose.offset.x + pose.offset.z * pose.offset.z);
        if (len > 1.6f) {
            pose.offset.x *= 1.6f / len;
            pose.offset.z *= 1.6f / len;
        }
        // The direction of travel: the time derivative of the sideways loops.
        const float vx = 0.7f * std::cos(0.7f * t + p1) + 1.14f * std::cos(1.9f * t + p2);
        const float vz = -0.9f * std::sin(0.9f * t + p3) + 0.78f * std::cos(1.3f * t + p1);
        pose.heading = std::atan2(-vx, -vz);
        pose.flap = std::sin(t * 17.0f + p3);
        return pose;
    }
}

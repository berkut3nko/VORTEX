module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <utility>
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

        uint32_t Hash3(uint32_t a, uint32_t b, uint32_t c) { return Hash2(Hash2(a, b), c); }

        /// A uniform number in [0, 1) from a hash.
        float Unit(uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

        constexpr uint32_t kHerdBit = 0x80000000u;   // a herd animal's id has it, a free animal's not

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

    namespace {
        /// Blasts and players: a blast inside its radius (and a margin) kills (false), within the scare distance the
        /// animal runs from the nearest; the viewer or another player within its notice distance starts a flight.
        bool Sense(Animal& a, const WildlifeSenses& senses, const AnimalSpec& spec, StepEvents& ev, float& nearestBlast) {
            const glm::vec2 here(a.position.x, a.position.z);
            nearestBlast = 1.0e30f;
            glm::vec2 blastAt(0.0f);
            for (const WildBlast& b : senses.blasts) {
                if (!(b.radius >= 0.0f) || !std::isfinite(b.center.x) || !std::isfinite(b.center.y) || !std::isfinite(b.center.z)) continue;
                const float d = glm::length(b.center - (a.position + glm::vec3(0.0f, 0.3f, 0.0f)));
                if (d < b.radius + kBlastKillMargin) {
                    a.state = AnimalState::Dead;
                    a.speed = 0.0f;
                    a.deadAge = 0.0f;
                    ev.killed = true;
                    return false;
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
            const auto notice = [&](const glm::vec3& feet) {
                const glm::vec2 p(feet.x, feet.z);
                if (a.state != AnimalState::Flee && glm::length(p - here) < spec.notice && std::abs(feet.y - a.position.y) < 12.0f) flee(p);
            };
            if (senses.hasPlayer) notice(senses.player);
            for (const glm::vec3& other : senses.others) notice(other);
            return true;
        }

        /// Turns toward `want` and moves at the smoothed `wantSpeed`, never onto ground it cannot take.
        void Move(Animal& a, glm::vec2 want, float wantSpeed, const AnimalSpec& spec, float dt, const GroundQuery& ground) {
            const glm::vec2 here(a.position.x, a.position.z);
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
        }

        /// The ground under a still animal can change (a blast, a spell, a Rise): it samples it twice a second, and at
        /// once after a blast within the scare distance, and stands on what it finds.
        void Settle(Animal& a, float dt, float nearestBlast, const GroundQuery& ground) {
            a.groundAge += dt;
            if (a.groundAge >= kGroundRecheck || nearestBlast < kBlastScareDistance) {
                a.groundAge = 0.0f;
                const GroundSample g = ground(a.position.x, a.position.z);
                if (g.walkable) a.position.y = g.y;
            }
        }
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
        float nearestBlast = 1.0e30f;
        if (!Sense(a, senses, spec, ev, nearestBlast)) return ev;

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

        Move(a, want, wantSpeed, spec, dt, ground);
        Settle(a, dt, nearestBlast, ground);
        return ev;
    }

    StepEvents StepHerdAnimal(Animal& a, const HerdPose& plan, float dt, const WildlifeSenses& senses, const GroundQuery& ground) {
        if (a.state == AnimalState::Dead) return StepAnimal(a, dt, senses, ground);
        if (a.state != AnimalState::Flee) {
            StepEvents ev;
            dt = std::clamp(dt, 0.0f, 0.25f);
            const AnimalSpec spec = SpecOf(a.kind);
            float nearestBlast = 1.0e30f;
            if (!Sense(a, senses, spec, ev, nearestBlast)) return ev;
            if (a.state != AnimalState::Flee) {
                const glm::vec2 here(a.position.x, a.position.z);
                if (a.offPlan) {
                    // Back to where its plan is now, at a trot; within 0.5 m it is on it again (or after 20 s stuck).
                    const glm::vec2 to = plan.at - here;
                    const float d = glm::length(to);
                    a.timer -= dt;
                    if (d >= 0.5f && a.timer > -20.0f) {
                        a.state = AnimalState::Walk;
                        a.target = plan.at;
                        Move(a, to / d, 2.0f * spec.walkSpeed, spec, dt, ground);
                        Settle(a, dt, nearestBlast, ground);
                        return ev;
                    }
                    a.offPlan = false;
                }
                // On its plan: where the plan says, on the ground there, turning and pacing as a living one does.
                a.state = plan.speed > 0.0f ? AnimalState::Walk : AnimalState::Graze;
                a.target = plan.at;
                a.speed += (plan.speed - a.speed) * std::min(1.0f, dt * 5.0f);
                const float turn = WrapAngle(plan.yaw - a.yaw);
                const float maxTurn = spec.turnRate * dt;
                a.yaw = WrapAngle(a.yaw + std::clamp(turn, -maxTurn, maxTurn));
                const GroundSample g = ground(plan.at.x, plan.at.y);
                a.position.x = plan.at.x;
                a.position.z = plan.at.y;
                if (g.walkable) a.position.y = g.y;
                a.groundAge = 0.0f;
                return ev;
            }
            // A flight starts in this step: it runs as a free animal does, and comes back to its plan afterwards.
            a.offPlan = true;
            const StepEvents more = StepAnimal(a, dt, senses, ground);
            ev.killed = ev.killed || more.killed;
            return ev;
        }
        const StepEvents ev = StepAnimal(a, dt, senses, ground);
        a.offPlan = true;
        return ev;
    }

    void HerdOfCell(const WildlifeConfig& config, glm::ivec2 cell, const GroundQuery& site, std::vector<HerdAnimal>& out) {
        out.clear();
        const uint32_t h = Hash3(config.seed ^ 0x4e7d0b1fu, static_cast<uint32_t>(cell.x), static_cast<uint32_t>(cell.y));
        if (Unit(h) >= config.groupChance) return;
        const glm::vec2 home = (glm::vec2(cell) + glm::vec2(0.15f + 0.7f * Unit(Hash2(h, 1u)), 0.15f + 0.7f * Unit(Hash2(h, 2u)))) * config.cell;
        const GroundSample g = site(home.x, home.y);
        if (!g.walkable || !g.forest) return;
        const bool deer = Unit(Hash2(h, 3u)) < config.deerChance;
        const int count = deer ? 1 + std::min(2, static_cast<int>(Unit(Hash2(h, 4u)) * 3.0f)) : 1 + std::min(1, static_cast<int>(Unit(Hash2(h, 4u)) * 2.0f));
        for (int i = 0; i < count; ++i)
            out.push_back({Hash2(h, 16u + static_cast<uint32_t>(i)) | kHerdBit, deer ? AnimalKind::Deer : AnimalKind::Rabbit, home});
    }

    HerdPose HerdPoseAt(const HerdAnimal& animal, double time, const GroundQuery& site) {
        const bool deer = animal.kind == AnimalKind::Deer;
        const AnimalSpec spec = SpecOf(animal.kind);
        const float reach = deer ? 9.0f : 5.0f;
        const double period = deer ? 24.0 : 20.0;
        // Spots within `reach` of the home: at most 2 x reach apart, walked in 15 s at most (a period's last 12 s).
        const auto spot = [&](int64_t k) {
            for (uint32_t t = 0; t < 3; ++t) {
                const uint32_t h = Hash3(animal.id, static_cast<uint32_t>(static_cast<uint64_t>(k)), t);
                const float angle = Unit(h) * 2.0f * kPi;
                const float dist = reach * std::sqrt(Unit(Hash2(h, 1u)));
                const glm::vec2 p = animal.home + glm::vec2(std::cos(angle), std::sin(angle)) * dist;
                if (site(p.x, p.y).walkable) return p;
            }
            return animal.home;
        };
        const double shifted = time + static_cast<double>(Unit(Hash2(animal.id, 0x9a5eu))) * period;
        const auto k = static_cast<int64_t>(std::floor(shifted / period));
        const float into = static_cast<float>(shifted - static_cast<double>(k) * period);
        const float graze = 3.0f + 5.0f * Unit(Hash3(animal.id, static_cast<uint32_t>(static_cast<uint64_t>(k)), 7u));
        const glm::vec2 from = spot(k), to = spot(k + 1);
        const glm::vec2 way = to - from;
        const float length = glm::length(way);
        HerdPose pose;
        if (length < 0.05f) {
            // No walk this period: it faces the way it came.
            const glm::vec2 came = from - spot(k - 1);
            pose.at = from;
            pose.yaw = glm::length(came) > 1.0e-3f ? YawOf(came) : (Unit(Hash2(animal.id, 0x7a3u)) * 2.0f - 1.0f) * kPi;
            return pose;
        }
        const float walk = length / spec.walkSpeed;
        if (into < graze) {
            const glm::vec2 came = from - spot(k - 1);
            pose.at = from;
            pose.yaw = glm::length(came) > 1.0e-3f ? YawOf(came) : YawOf(way);
        } else if (into < graze + walk) {
            pose.at = from + way * ((into - graze) / walk);
            pose.yaw = YawOf(way);
            pose.speed = spec.walkSpeed;
        } else {
            pose.at = to;
            pose.yaw = YawOf(way);
        }
        return pose;
    }

    WildlifeSpawner::WildlifeSpawner(const WildlifeConfig& config) : m_Config(config) {}

    uint32_t WildlifeSpawner::Spawn(AnimalKind kind, float x, float z, const GroundQuery& ground) {
        const GroundSample g = ground(x, z);
        if (!g.walkable) return 0;
        Animal a;
        a.id = m_NextId++ & ~kHerdBit;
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

    void WildlifeSpawner::Update(double time, float dt, const WildlifeSenses& senses, const GroundQuery& ground, const GroundQuery& site,
                                 bool herds) {
        m_Events.swap(m_Pending);
        m_Pending.clear();
        std::erase_if(m_Gone, [time](const std::pair<uint32_t, double>& g) { return g.second <= time; });
        const glm::vec2 viewer(senses.player.x, senses.player.z);
        const auto cellMiddle = [&](glm::vec2 home) { return (glm::floor(home / m_Config.cell) + 0.5f) * m_Config.cell; };

        // [amb-5] The herds of the cells round the viewer, four times a second: each animal not out yet comes out where
        // its plan has it now (an animal over ground this client has not loaded waits for it).
        if (time + 1.0 < m_NextScan) m_NextScan = time;   // the client clock stepped back
        if (herds && senses.hasPlayer && time >= m_NextScan) {
            m_NextScan = time + 0.25;
            const glm::ivec2 lo(glm::floor((viewer - m_Config.active) / m_Config.cell));
            const glm::ivec2 hi(glm::floor((viewer + m_Config.active) / m_Config.cell));
            for (int cz = lo.y; cz <= hi.y; ++cz)
                for (int cx = lo.x; cx <= hi.x; ++cx) {
                    const glm::vec2 middle = (glm::vec2(static_cast<float>(cx), static_cast<float>(cz)) + 0.5f) * m_Config.cell;
                    if (glm::length(middle - viewer) > m_Config.active) continue;
                    HerdOfCell(m_Config, glm::ivec2(cx, cz), site, m_Cell);
                    for (const HerdAnimal& h : m_Cell) {
                        if (Find(h.id) != nullptr) continue;
                        if (std::any_of(m_Gone.begin(), m_Gone.end(), [&](const std::pair<uint32_t, double>& g) { return g.first == h.id; })) continue;
                        const HerdPose pose = HerdPoseAt(h, time, site);
                        const GroundSample g = ground(pose.at.x, pose.at.y);
                        if (!g.walkable) continue;
                        Animal a;
                        a.id = h.id;
                        a.kind = h.kind;
                        a.herd = true;
                        a.plan = h;
                        a.position = glm::vec3(pose.at.x, g.y, pose.at.y);
                        a.yaw = pose.yaw;
                        a.speed = pose.speed;
                        a.state = pose.speed > 0.0f ? AnimalState::Walk : AnimalState::Graze;
                        a.step = h.id;
                        m_Animals.push_back(a);
                        m_Events.push_back({WildlifeEvent::Kind::Spawned, a.id, a.kind, a.position});
                        ++m_Spawned;
                    }
                }
            m_MaxAlive = std::max(m_MaxAlive, static_cast<uint32_t>(m_Animals.size()));
        }

        for (Animal& a : m_Animals) {
            const StepEvents ev = a.herd ? StepHerdAnimal(a, HerdPoseAt(a.plan, time, site), dt, senses, ground) : StepAnimal(a, dt, senses, ground);
            if (ev.fled) {
                ++m_Fled;
                m_Events.push_back({WildlifeEvent::Kind::Fled, a.id, a.kind, a.position});
            }
            if (ev.killed) {
                ++m_Killed;
                m_Events.push_back({WildlifeEvent::Kind::Killed, a.id, a.kind, a.position});
                if (a.herd) m_Gone.emplace_back(a.id, time + static_cast<double>(m_Config.gone));
            }
        }

        // Remove the dead and the far: a herd animal with its cell, a free one by its own distance.
        for (size_t i = 0; i < m_Animals.size();) {
            const Animal& a = m_Animals[i];
            const bool far = senses.hasPlayer && (a.herd ? glm::length(cellMiddle(a.plan.home) - viewer) > m_Config.leave
                                                         : glm::length(glm::vec2(a.position.x, a.position.z) - viewer) > m_Config.despawn);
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

    void ButterfliesOfCell(uint32_t seed, glm::ivec2 cell, double time, std::vector<ButterflySpot>& out) {
        out.clear();
        const uint32_t c = Hash3(seed ^ 0xb077e7f1u, static_cast<uint32_t>(cell.x), static_cast<uint32_t>(cell.y));
        const double shifted = time + static_cast<double>(Unit(Hash2(c, 1u))) * 60.0;
        const auto minute = static_cast<int64_t>(std::floor(shifted / 60.0));
        const uint32_t h = Hash2(c, static_cast<uint32_t>(static_cast<uint64_t>(minute)));
        const float roll = Unit(h);
        const int count = roll < 0.35f ? 0 : roll < 0.8f ? 1 : 2;
        for (int i = 0; i < count; ++i) {
            const uint32_t id = Hash2(h, 100u + static_cast<uint32_t>(i)) | 1u;
            const glm::vec2 at = (glm::vec2(cell) + glm::vec2(0.1f + 0.8f * Unit(Hash2(id, 1u)), 0.1f + 0.8f * Unit(Hash2(id, 2u)))) * kButterflyCell;
            out.push_back({id, at});
        }
    }
}

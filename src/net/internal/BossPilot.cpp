module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

module vortex.net;

import vortex.core;
import vortex.voxel;
import vortex.sim;
import :client;
import :boss_pilot;

namespace vortex::net {

    namespace {
        constexpr float kPilotEye = 1.62f;
        constexpr uint32_t kManaMargin = 5 * 60;      // the mana a client sees is some ticks old
        constexpr uint32_t kManaReserve = 45 * 60;    // an Updraft and a Dash stay in the pool while the dragon flies or clings
        constexpr uint32_t kPressWait = 20;

        glm::vec2 Flat(const glm::vec3& v) { return {v.x, v.z}; }

        void Aim(sim::PlayerInput& in, const glm::vec3& feet, const glm::vec3& at) {
            const glm::vec3 d = at - (feet + glm::vec3(0.0f, kPilotEye, 0.0f));
            if (glm::length(d) > 0.01f) sim::AimAngles(glm::normalize(d), in.yaw, in.pitch);
        }

        /// Moves toward `to` on the floor, whatever the look: forward and strafe from the yaw.
        void Walk(sim::PlayerInput& in, const glm::vec3& feet, const glm::vec3& to, bool run) {
            const glm::vec2 d = Flat(to) - Flat(feet);
            const float left = glm::length(d);
            if (left < 0.15f) return;
            const float yaw = static_cast<float>(in.yaw) * 6.2831853f / 65536.0f;
            const glm::vec2 forward(-std::sin(yaw), -std::cos(yaw)), right(std::cos(yaw), -std::sin(yaw));
            const float scale = std::min(1.0f, left / 0.6f) * 127.0f / left;
            in.moveZ = static_cast<int8_t>(std::lround(glm::dot(d, forward) * scale));
            in.moveX = static_cast<int8_t>(std::lround(glm::dot(d, right) * scale));
            if (run && left > 1.0f) in.buttons |= sim::PlayerButton_Run;
        }
    }

    BossPilot::BossPilot(uint32_t id, const sim::BossArena& arena)
        : m_Id(id), m_Arena(arena), m_Table(sim::BuildSpellTable(voxel::kDefaultVoxelSize)), m_Along((id & 1u) != 0 ? -1.0f : 1.0f),
          m_Across((id & 2u) != 0 ? -1.0f : 1.0f) {
        m_Front = glm::normalize(Flat(arena.perch) - Flat(arena.centre));
    }

    glm::vec3 BossPilot::At(float front, float side, float up) const {
        const glm::vec2 across(-m_Front.y, m_Front.x);
        const glm::vec2 p = front * m_Front + side * across;
        return m_Arena.centre + glm::vec3(p.x, up, p.y);
    }

    bool BossPilot::Press(const Client& client, const sim::Simulation& simulation, sim::SpellId spell, uint32_t tick, sim::PlayerInput& in) {
        const voxel::World& w = simulation.World();
        const uint32_t cost = sim::SpellManaCostOn(w, sim::WindowWalls(w), m_Table, spell, {});
        if ((m_LastButtons & sim::PlayerButton_Spell) != 0 || client.Magic().spellGap != 0 || tick < m_PressTick + kPressWait ||
            client.Magic().mana < cost + std::min(kManaMargin, cost))
            return false;
        in.buttons = static_cast<uint8_t>((in.buttons & ~sim::PlayerButton_Charge) | sim::PlayerButton_Spell);
        in.spell = spell;
        m_PressTick = tick;
        return true;
    }

    sim::PlayerInput BossPilot::Climb(const glm::vec3& feet) const {
        // The gallery's walkway, the landing, the portal, the last stair, out of the gatehouse and round its fire bowl.
        sim::PlayerInput in;
        const float front = glm::dot(Flat(feet - m_Arena.centre), m_Front);
        const float side = glm::dot(Flat(feet - m_Arena.centre), glm::vec2(-m_Front.y, m_Front.x));
        const glm::vec3 portal = 0.5f * (m_Arena.portal.min + m_Arena.portal.max);
        const float portalFront = glm::dot(Flat(portal - m_Arena.centre), m_Front), portalSide = glm::dot(Flat(portal - m_Arena.centre), glm::vec2(-m_Front.y, m_Front.x));
        const bool inStair = front < portalFront + 1.3f && std::abs(side - portalSide) < 1.1f && feet.y < m_Arena.centre.y - 0.1f;
        glm::vec3 to;
        if (inStair) to = At(-20.0f, portalSide);
        else if (front < -7.3f && side < -3.6f) to = At(-8.5f, -3.2f);
        else if (front < -6.6f) to = At(-5.75f, -2.6f);
        else to = At(portalFront + 0.9f, portalSide);
        if (!inStair && glm::length(Flat(feet) - Flat(At(portalFront + 0.9f, portalSide))) < 0.35f) to = At(-20.0f, portalSide);
        Aim(in, feet, to + glm::vec3(0.0f, feet.y + kPilotEye - to.y, 0.0f));
        Walk(in, feet, to, false);
        return in;
    }

    sim::PlayerInput BossPilot::Fire(const Client& client, const sim::Simulation& simulation, const glm::vec3& feet, uint32_t tick) {
        const sim::BossView& v = client.Boss();
        sim::PlayerInput in;
        const glm::vec3 foot = At(8.75f * m_Along, 10.5f * m_Across), corner = At(11.0f * m_Along, 10.75f * m_Across, 3.5f);
        const glm::vec3 side = At(2.0f * m_Along, 14.25f * m_Across, 3.5f);
        const bool ground = client.Player().OnGround(), up = feet.y > m_Arena.centre.y + 3.2f;
        const uint32_t fireAt = v.state == sim::BossState::Fire ? v.start : v.state == sim::BossState::Charge ? v.end : v.end + sim::BossRules{}.chargeTicks;
        if (m_FireStart != fireAt) {
            m_FireStart = fireAt;
            m_Dashed = false;
        }
        const bool lifted = tick < m_LiftTick + 190;
        if (!up && !lifted) {   // on the floor: to the island's foot, and up in time (the lift takes 0.6 s over the fire)
            Aim(in, feet, m_Arena.centre + glm::vec3(0.0f, 3.0f, 0.0f));
            Walk(in, feet, foot, true);
            const bool close = glm::length(Flat(feet) - Flat(foot)) < 0.6f;
            if (ground && (close || tick + 60 >= fireAt) && tick + 90 >= fireAt) {
                Aim(in, feet, feet - glm::vec3(0.0f, 1.0f, 0.0f));
                in.moveX = in.moveZ = 0;
                if (Press(client, simulation, sim::kUpdraft, tick, in)) {
                    m_LiftTick = tick;
                    ++m_Moves;
                }
            }
            return close && tick + 100 < fireAt ? Shoot(client, simulation, feet, tick, in) : in;
        }
        // In the lift it waits over the island's edge, then steps on.
        const int island = ground ? sim::BossIslandAt(m_Arena, feet, 0.6f) : -1;
        const uint32_t burn = island >= 0 && v.state == sim::BossState::Fire ? v.islandBurn[static_cast<size_t>(island)] : 0;
        Aim(in, feet, m_Arena.centre + glm::vec3(0.0f, 4.0f, 0.0f));
        if (burn != 0 && tick + 50 >= burn && tick < v.end) {
            const glm::vec3 from = At(10.4f * m_Along, 12.0f * m_Across, 3.5f);
            if (!m_Dashed && (m_Id & 1u) == 0) {
                if (glm::length(Flat(feet) - Flat(from)) > 0.5f && tick + 15 < burn) {
                    Walk(in, feet, from, false);
                } else {
                    Aim(in, feet, side + glm::vec3(0.0f, 3.5f, 0.0f));
                    if (Press(client, simulation, sim::kDash, tick, in)) {
                        m_Dashed = true;
                        ++m_Moves;
                    }
                }
            } else {
                Aim(in, feet, feet - glm::vec3(0.0f, 1.0f, 0.0f));
                if (Press(client, simulation, sim::kUpdraft, tick, in)) {
                    m_LiftTick = tick;
                    ++m_Moves;
                }
            }
            return in;
        }
        if (!ground) {
            // Out of the column only over the island, and back over it at the end of a second lift.
            if (feet.y > m_Arena.centre.y + 3.8f && (!m_Dashed || client.Player().dashLeft == 0)) Walk(in, feet, m_Dashed ? side : corner, false);
            return in;
        }
        Walk(in, feet, m_Dashed ? side : corner, false);
        return Shoot(client, simulation, feet, tick, in);
    }

    sim::PlayerInput BossPilot::Shoot(const Client& client, const sim::Simulation& simulation, const glm::vec3& feet, uint32_t tick, sim::PlayerInput walk) {
        const sim::BossView& v = client.Boss();
        if (!sim::BossVulnerable(v.state)) return walk;
        // At its chest where the ball meets it: 2 steps are enough for a flight of under 1 s.
        const glm::vec3 eye = feet + glm::vec3(0.0f, kPilotEye, 0.0f);
        const float perTick = static_cast<float>(m_Table.spells[sim::kFireball].speedMs) / 60.0f;
        glm::vec3 at(0.0f);
        float flight = 12.0f;
        for (int i = 0; i < 3; ++i) {
            const std::vector<sim::SpellStopper> dragon = sim::BossStoppers(v, m_Arena, tick + static_cast<uint32_t>(flight));
            if (dragon.empty()) return walk;
            const sim::SpellStopper& chest = dragon[4];
            at = chest.feet + glm::vec3(0.0f, chest.radius, 0.0f);
            flight = std::max(1.0f, (glm::length(at - eye) - chest.radius) / perTick);
        }
        const bool near = flight < static_cast<float>(m_Table.maxFlightTicks) - 4.0f;
        const glm::vec2 move(static_cast<float>(walk.moveX), static_cast<float>(walk.moveZ));
        const float yaw = static_cast<float>(walk.yaw) * 6.2831853f / 65536.0f;
        const glm::vec2 world = move.x * glm::vec2(std::cos(yaw), -std::sin(yaw)) + move.y * glm::vec2(-std::sin(yaw), -std::cos(yaw));
        const uint8_t buttons = walk.buttons;
        sim::PlayerInput in;
        Aim(in, feet, at);
        // The same way over the floor with the look on the dragon.
        const float turned = static_cast<float>(in.yaw) * 6.2831853f / 65536.0f;
        in.moveX = static_cast<int8_t>(std::clamp(glm::dot(world, glm::vec2(std::cos(turned), -std::sin(turned))), -127.0f, 127.0f));
        in.moveZ = static_cast<int8_t>(std::clamp(glm::dot(world, glm::vec2(-std::sin(turned), -std::cos(turned))), -127.0f, 127.0f));
        in.buttons = buttons;
        in.spell = sim::kFireball;
        if (client.Magic().mana < kManaReserve + 12 * 60) return in;
        if (client.Player().spellCharge < m_Table.chargeFullTicks) {
            in.buttons = static_cast<uint8_t>((in.buttons | sim::PlayerButton_Charge) & ~sim::PlayerButton_Run);
        } else if (near && Press(client, simulation, sim::kFireball, tick, in)) {
            ++m_Shots;
        } else {
            in.buttons |= sim::PlayerButton_Charge;
        }
        return in;
    }

    sim::PlayerInput BossPilot::Next(const Client& client, const sim::Simulation& simulation) {
        const glm::vec3 feet = client.Player().position;
        const uint32_t tick = client.PredictTick();
        const sim::BossView& v = client.Boss();
        sim::PlayerInput in;
        const glm::vec3 local = feet - m_Arena.centre;
        const float front = glm::dot(Flat(local), m_Front), side = glm::dot(Flat(local), glm::vec2(-m_Front.y, m_Front.x));
        const float far = glm::length(Flat(local));
        // It goes up once the dragon lies on the perch, and back in while a fight runs.
        const bool call = v.state == sim::BossState::Perch || sim::BossFighting(v.state);
        if (local.y < -0.3f && far < 20.5f && feet.y > m_Arena.galleryFloor - 0.5f && std::abs(side) < 12.0f) {
            if (call) in = Climb(feet);
        } else if (local.y < -0.3f && far > 18.0f && feet.y > m_Arena.ledgeFloor - 0.5f) {   // a catch ledge: up its stair
            const float s = side > 0.0f ? 1.0f : -1.0f;
            const glm::vec3 to = std::abs(std::abs(side) - 22.5f) > 0.6f || s * front > 5.5f ? At(s * 5.25f, s * 22.5f) : At(s * -6.0f, s * 22.5f);
            Aim(in, feet, to + glm::vec3(0.0f, feet.y + kPilotEye - to.y, 0.0f));
            Walk(in, feet, to, false);
        } else if (local.y >= -0.3f && local.y < 1.0f && std::abs(side) < 3.5f && front < -13.0f) {   // out of the gatehouse, round the bowl
            const glm::vec3 to = front > -19.4f ? At(-20.5f, side) : side < 3.0f ? At(-20.0f, 4.5f) : At(-19.5f, 6.5f);
            Aim(in, feet, to + glm::vec3(0.0f, feet.y + kPilotEye - to.y, 0.0f));
            Walk(in, feet, to, false);
        } else if (local.y >= -0.3f && front < -12.5f && side > 3.4f && side < 7.5f && local.y < 1.0f) {
            const glm::vec3 to = side < 6.2f && front < -17.0f ? At(-19.5f, 6.5f) : At(-11.5f, 6.5f);
            Aim(in, feet, to + glm::vec3(0.0f, feet.y + kPilotEye - to.y, 0.0f));
            Walk(in, feet, to, true);
        } else if (v.state == sim::BossState::Land || v.state == sim::BossState::Charge || (v.state == sim::BossState::Fire && tick < v.end)) {
            in = Fire(client, simulation, feet, tick);
        } else {
            // Off an island by its inner side; on the floor its post, a step aside from each tell.
            glm::vec3 to = At(7.0f * m_Along, 6.5f * m_Across);
            if ((v.state == sim::BossState::Cling || v.state == sim::BossState::Approach) && v.place < 4) {
                // The lane in front of its head, past the reach of its bite: no island stands between.
                const glm::vec2 mouth = Flat(m_Arena.clings[v.place] - m_Arena.centre);
                const float lane = glm::dot(mouth, m_Front), back = glm::dot(mouth, glm::vec2(-m_Front.y, m_Front.x)) > 0.0f ? 1.0f : -1.0f;
                to = At(lane + 1.5f * m_Along, back * (m_Across > 0.0f ? 5.0f : 2.0f));
            }
            bool run = false;
            const sim::BossAttack& a = v.attack;
            if (a.kind == sim::BossAttackKind::Strafe && tick < a.end) {
                const glm::vec2 line = glm::normalize(Flat(a.to - a.from)), off = Flat(feet - a.from);
                const float across = off.x * line.y - off.y * line.x;
                if (std::abs(across) < 3.5f) {
                    to = feet + glm::vec3(line.y, 0.0f, -line.x) * (across >= 0.0f ? 4.0f : -4.0f);
                    run = true;
                } else {
                    to = feet;
                }
            } else if (a.kind == sim::BossAttackKind::Bite && tick <= a.end) {
                const glm::vec2 off = Flat(feet - a.from);
                const float d = glm::length(off);
                if (d < 4.5f) {
                    const glm::vec2 out = d > 0.1f ? off / d : glm::vec2(m_Front);
                    to = feet + glm::vec3(out.x, 0.0f, out.y) * 4.0f;
                    run = true;
                }
            } else if (a.kind == sim::BossAttackKind::Breath && tick < a.end) {
                // Round the sweep: to the side it has left, against its turn.
                const glm::vec3 root = sim::BossNeckRoot(v, m_Arena);
                const glm::vec2 off = Flat(feet - root), dir = sim::BossBreathDirection(v, m_Arena, tick), next = sim::BossBreathDirection(v, m_Arena, tick + 2);
                const float angle = std::atan2(dir.x * off.y - dir.y * off.x, glm::dot(dir, off));
                const float turn = dir.x * next.y - dir.y * next.x;
                const bool passed = tick > a.hit && angle * turn < 0.0f && std::abs(angle) > 0.35f;
                if (!passed && std::abs(angle) < 1.5f) {
                    const float s = turn > 0.0f ? -1.0f : 1.0f;   // it crosses the first edge before the fire comes
                    const glm::vec2 out = glm::normalize(glm::vec2(-off.y, off.x)) * s;
                    to = feet + glm::vec3(out.x, 0.0f, out.y) * 4.0f;
                    run = true;
                }
            }
            if (glm::length(Flat(to - m_Arena.centre)) > 18.0f) to = m_Arena.centre + (to - m_Arena.centre) * (18.0f / glm::length(Flat(to - m_Arena.centre)));
            Walk(in, feet, to, run || glm::length(Flat(to) - Flat(feet)) > 4.0f);
            if (!run) in = Shoot(client, simulation, feet, tick, in);
        }
        m_LastButtons = in.buttons;
        return in;
    }
}

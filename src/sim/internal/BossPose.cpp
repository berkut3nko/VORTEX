module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

module vortex.sim;

import vortex.fx;
import vortex.voxel;

// Where the dragon of the summit tower is at a tick, and how it holds itself: pure functions of BossView. The server takes
// the hit volumes and the mouth from here, a client the picture.

namespace vortex::sim {

    namespace {
        constexpr float kTicksPerSecond = 60.0f;
        constexpr glm::vec3 kUp{0.0f, 1.0f, 0.0f};

        float Wrap(float a) { return std::remainder(a, 6.2831853f); }
        float Smooth(float a, float b, float x) {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }
        float YawOf(const glm::vec3& d) { return std::atan2(-d.x, -d.z); }
        glm::vec3 Forward(float yaw) { return {-std::sin(yaw), 0.0f, -std::cos(yaw)}; }
        /// A slow sine of the tick, exact at any tick.
        float Slow(double tick, double rate) { return static_cast<float>(std::sin(std::fmod(tick / 60.0 * rate, 6.283185307179586))); }

        /// A point of the flight: where, how fast (m/s).
        struct Knot {
            glm::vec3 at{0.0f}, velocity{0.0f};
        };

        float LapTurn(const BossView& v, const BossRules& r) { return static_cast<float>(v.direction) * r.lapSpeed / r.lapRadius; }   // rad/s

        /// The lap `ticks` after it passed `v.angle`. The swell hangs on the angle: a lap is joined and left at one height
        /// wherever the state began.
        Knot LapKnot(const BossView& v, const BossArena& arena, float ticks, const BossRules& r) {
            const float omega = LapTurn(v, r);
            const float a = v.angle + omega * ticks / kTicksPerSecond;
            const glm::vec3 out(std::cos(a), 0.0f, std::sin(a)), along(-std::sin(a), 0.0f, std::cos(a));
            return {arena.centre + out * r.lapRadius + (r.lapHeight + r.lapSwell * std::sin(3.0f * a)) * kUp,
                    static_cast<float>(v.direction) * r.lapSpeed * along + 3.0f * omega * r.lapSwell * std::cos(3.0f * a) * kUp};
        }

        /// It flies along `k.velocity`, banked for a turn of `turn` rad/s (positive left), and beats its wings.
        fx::DragonStance Flying(const Knot& k, float turn, double tick) {
            fx::DragonStance s;
            fx::DragonPose& p = s.pose;
            p.position = k.at;
            p.speed = glm::length(k.velocity);
            const float flat = glm::length(glm::vec2(k.velocity.x, k.velocity.z));
            p.yaw = flat > 0.5f ? YawOf(k.velocity) : 0.0f;
            p.pitch = std::clamp(std::atan2(k.velocity.y, std::max(flat, 4.0f)), -0.6f, 0.6f);
            p.bank = std::clamp(std::atan(p.speed * turn / 9.81f), -0.65f, 0.65f);
            p.turnAhead = p.turnBehind = turn;
            p.stroke = static_cast<float>(std::fmod(tick / (60.0 * static_cast<double>(fx::kDragonBeatSeconds)), 1.0));
            p.wing = fx::DragonStrokeHeight(p.stroke);
            s.rig = fx::DragonRigAt(p, tick / 60.0);
            return s;
        }

        /// A lap turns left when its angle falls: x to z is a turn to the right from above.
        fx::DragonStance LapStance(const BossView& v, const BossArena& arena, float ticks, double tick, const BossRules& r) {
            return Flying(LapKnot(v, arena, ticks, r), -LapTurn(v, r), tick);
        }

        /// The flight from `a` to `b` in `ticks`, `s` of the way (0..1): a cubic with both velocities.
        fx::DragonStance Between(const Knot& a, const Knot& b, float ticks, float s, double tick) {
            const float span = ticks / kTicksPerSecond, s2 = s * s, s3 = s2 * s;
            Knot k;
            k.at = (2.0f * s3 - 3.0f * s2 + 1.0f) * a.at + (s3 - 2.0f * s2 + s) * span * a.velocity + (-2.0f * s3 + 3.0f * s2) * b.at + (s3 - s2) * span * b.velocity;
            k.velocity = (6.0f * s2 - 6.0f * s) / span * (a.at - b.at) + (3.0f * s2 - 4.0f * s + 1.0f) * a.velocity + (3.0f * s2 - 2.0f * s) * b.velocity;
            return Flying(k, 0.0f, tick);
        }

        /// In the middle its tail lies in a gap between the islands, the gap nearest to the side `arrival` it came from; it
        /// looks away from its tail.
        float StandingYaw(const BossArena& arena, float arrival) {
            const float front = std::atan2(arena.perch.z - arena.centre.z, arena.perch.x - arena.centre.x);
            float best = front, least = 1.0e9f;
            for (const float gap : {0.436f, -0.436f, 2.76f, -2.76f}) {
                const float off = std::abs(Wrap(front + gap - arrival));
                if (off >= least) continue;
                least = off;
                best = front + gap;
            }
            return YawOf(-glm::vec3(std::cos(best), 0.0f, std::sin(best)));
        }

        fx::DragonStance Anchor(const BossView& v, const BossArena& arena, uint8_t place) {
            if (place < 4) {
                const glm::vec3 rim = arena.clings[place];
                return fx::DragonClinging(rim - 0.25f * kUp, YawOf(arena.clings[place ^ 1u] - rim));
            }
            if (place == kBossPerch) return fx::DragonResting(arena.perch, YawOf(arena.centre - arena.perch), true);
            const float arrival = v.state == BossState::Launch ? v.angle - kBossLaunchAhead * static_cast<float>(v.direction) : v.angle;
            fx::DragonStance s = fx::DragonResting(arena.centre, StandingYaw(arena, arrival), false);
            s.rig.tailYaw[0] = 0.04f;
            s.rig.tailYaw[1] = 0.1f;
            return s;
        }

        /// The neck and the head turn toward `at`, half each.
        void LookAt(fx::DragonStance& s, const glm::vec3& at, float weight) {
            const glm::vec3 d = at - (s.pose.position + Forward(s.pose.yaw) * 4.0f);
            if (glm::length(glm::vec2(d.x, d.z)) < 0.5f) return;
            const float turn = std::clamp(Wrap(YawOf(d) - s.pose.yaw), -1.3f, 1.3f) * weight;
            s.rig.neckYaw += 0.5f * turn;
            s.rig.headYaw += 0.5f * turn;
        }

        /// The route's place and speed at `tick`; `stance` is the ambient dragon there.
        Knot RouteKnot(const BossArena& arena, double tick, const fx::DragonRoute* ambient, fx::DragonStance& stance) {
            if (ambient == nullptr || !ambient->Valid()) {
                const Knot k{arena.centre + glm::vec3(150.0f, 60.0f, 0.0f), glm::vec3(0.0f, 0.0f, 20.0f)};
                stance = Flying(k, 0.0f, tick);
                return k;
            }
            stance.pose = ambient->At(tick / 60.0);
            stance.rig = fx::DragonRigAt(stance.pose, tick / 60.0);
            return {stance.pose.position, stance.pose.speed * (std::cos(stance.pose.pitch) * Forward(stance.pose.yaw) + std::sin(stance.pose.pitch) * kUp)};
        }

        /// An attack's times in ticks from its start: a float holds no absolute tick of a server that runs for days.
        struct AttackTime {
            float t, hit, end;
            AttackTime(const BossAttack& a, double tick)
                : t(static_cast<float>(tick - static_cast<double>(a.start))), hit(static_cast<float>(a.hit - a.start)), end(static_cast<float>(a.end - a.start)) {}
        };

        void PoseBite(fx::DragonStance& s, const BossAttack& a, double tick, const BossRules& r) {
            const auto [t, hit, end] = AttackTime(a, tick);
            const float recover = static_cast<float>(r.biteRecover);
            const float strike = Smooth(hit - 8.0f, hit, t);
            const float back = Smooth(0.0f, 18.0f, t) * (1.0f - strike), out = strike * (1.0f - Smooth(end, end + recover, t));
            LookAt(s, a.from, std::max(back, out));
            s.rig.neckPitch += 0.35f * back - 0.4f * out;
            s.rig.headPitch += 0.15f * out - 0.1f * back;
            s.rig.jaw = std::max(s.rig.jaw * (1.0f - out), back);
        }

        void PoseBreath(fx::DragonStance& s, const BossView& v, const BossArena& arena, double tick, const BossRules& r) {
            const BossAttack& a = v.attack;
            const auto [t, hit, end] = AttackTime(a, tick);
            const float on = Smooth(0.0f, 25.0f, t) * (1.0f - Smooth(end, end + 20.0f, t));
            const glm::vec2 d = BossBreathDirection(v, arena, tick, r);
            LookAt(s, BossNeckRoot(v, arena) + 30.0f * glm::vec3(d.x, 0.0f, d.y), on);
            const float gather = on * (1.0f - Smooth(hit - 10.0f, hit, t));
            s.rig.neckPitch += 0.25f * gather;
            s.rig.headPitch += 0.12f * on + 0.08f * gather;
            const float open = Smooth(hit - 8.0f, hit, t) * (1.0f - Smooth(end, end + 8.0f, t));
            s.rig.jaw = glm::mix(s.rig.jaw * (1.0f - 0.8f * on), 1.0f, open);
        }

        /// The wings half open over the islands.
        void RaiseWings(fx::DragonRig& r, float k) {
            r.armFlap += 0.25f * k;
            r.handFlap += 0.5f * k;
            r.handSweep -= 1.0f * k;
        }
    }

    fx::DragonRoute MakeDragonRoute(const voxel::LandMap& land, const voxel::LandGeneratorSettings& settings, uint32_t seed, fx::DragonRouteDesc* used) {
        fx::DragonRoute route;
        fx::DragonRouteDesc desc;
        desc.seed = seed;
        bool keep = false, summit = false;
        // Hollowkeep's keep: the fort plan's site, else the map's castle point. The summit: its landmark.
        if (land.site.placed) {
            desc.keep = settings.origin + glm::vec2(land.site.x, land.site.z);
            keep = true;
        }
        for (const voxel::LandPoint& p : land.points) {
            if (p.kind == voxel::LandPointKind::Castle && !keep) {
                desc.keep = settings.origin + glm::vec2(p.x, p.z);
                keep = true;
            }
            if (p.kind == voxel::LandPointKind::Landmark && !summit) {
                desc.summit = settings.origin + glm::vec2(p.x, p.z);
                summit = true;
            }
        }
        if (!keep) return route;
        if (!summit) desc.summit = desc.keep;
        if (used != nullptr) *used = desc;
        route.Build(desc, [&land, &settings](float x, float z) { return voxel::LandHeight(land, settings, x, z); });
        return route;
    }

    glm::vec3 BossNeckRoot(const BossView& v, const BossArena& arena) {
        const fx::DragonStance s = Anchor(v, arena, v.place);
        return s.pose.position + Forward(s.pose.yaw) * 4.0f;
    }

    glm::vec2 BossBreathDirection(const BossView& v, const BossArena& arena, double tick, const BossRules& r) {
        const BossAttack& a = v.attack;
        const float facing = Anchor(v, arena, v.place).pose.yaw;
        // Never back over its own shoulder.
        const float middle = facing + std::clamp(Wrap(YawOf(a.from - BossNeckRoot(v, arena)) - facing), -0.9f, 0.9f);
        const float t = a.end > a.hit ? std::clamp(static_cast<float>(tick - static_cast<double>(a.hit)) / static_cast<float>(a.end - a.hit), 0.0f, 1.0f) : 0.0f;
        const float side = (a.start & 1u) != 0 ? 1.0f : -1.0f;
        const glm::vec3 d = Forward(middle + side * r.breathSweep * (1.0f - 2.0f * t));
        return {d.x, d.z};
    }

    fx::DragonStance BossStanceAt(const BossView& v, const BossArena& arena, double tick, const fx::DragonRoute* ambient, const BossRules& r) {
        const float since = static_cast<float>(tick - static_cast<double>(v.start));
        const float length = v.end > v.start ? static_cast<float>(v.end - v.start) : 1.0f;
        const float s = std::clamp(since / length, 0.0f, 1.0f);
        const glm::vec3 toFloor = glm::normalize(glm::vec3(arena.centre.x - arena.perch.x, 0.0f, arena.centre.z - arena.perch.z));
        switch (v.state) {
        case BossState::Away:
        case BossState::Gone: break;
        case BossState::Arrive: {
            fx::DragonStance route;
            const Knot from = RouteKnot(arena, v.start, ambient, route);
            const fx::DragonStance rest = Anchor(v, arena, kBossPerch);
            const fx::DragonStance fly = Between(from, {rest.pose.position, 8.0f * toFloor - 4.0f * kUp}, length, s, tick);
            return fx::MixStance(fx::MixStance(route, fly, Smooth(0.0f, 0.1f, s)), rest, Smooth(0.88f, 1.0f, s));
        }
        case BossState::Leave: {
            fx::DragonStance route;
            const Knot to = RouteKnot(arena, v.end, ambient, route);
            const fx::DragonStance rest = Anchor(v, arena, kBossPerch);
            const fx::DragonStance fly = Between({rest.pose.position, 9.0f * kUp}, to, length, s, tick);
            return fx::MixStance(fx::MixStance(rest, fly, Smooth(0.0f, 0.1f, s)), route, Smooth(0.92f, 1.0f, s));
        }
        case BossState::Perch: {
            fx::DragonStance rest = Anchor(v, arena, kBossPerch);
            const float breath = Slow(tick, 1.1);
            rest.rig.neckPitch += 0.03f * breath;
            rest.rig.jaw = 0.2f + 0.08f * breath;
            return rest;
        }
        case BossState::Wake: {
            // It lifts its head and its wings, then roars to the end.
            fx::DragonStance rest = Anchor(v, arena, kBossPerch);
            const float rise = Smooth(0.0f, 0.35f, s), roar = Smooth(0.35f, 0.5f, s);
            rest.rig.neckPitch += 0.35f * rise;
            rest.rig.headPitch += 0.55f * rise;
            rest.rig.headYaw += 0.12f * roar * std::sin(since * 0.12f);
            rest.rig.jaw = glm::mix(0.35f, 1.0f, roar);
            RaiseWings(rest.rig, 1.2f * rise);
            return rest;
        }
        case BossState::Launch: {
            // It flies on into its lap with the same angle (StepBoss): past its end the pose goes on along the lap, so a shot led
            // over the end meets it.
            if (since > length) return LapStance(v, arena, since - length, tick, r);
            const fx::DragonStance rest = Anchor(v, arena, v.place);
            // Off the rim it drops back and away from the tower first; from the stone it beats straight up.
            glm::vec3 first = 14.0f * kUp;
            if (v.place < 4) first = 10.0f * glm::normalize(arena.clings[v.place] - arena.clings[v.place ^ 1u]) + 5.0f * kUp;
            const fx::DragonStance fly = Between({rest.pose.position, first}, LapKnot(v, arena, 0.0f, r), length, s, tick);
            const fx::DragonStance lap = LapStance(v, arena, 0.0f, tick, r);
            // It leaves the rim backward, so it turns from its stand to the lap through the whole flight, not along its way.
            fx::DragonStance out = fx::MixStance(rest, fly, Smooth(0.0f, 0.35f, s));
            out.pose.yaw = rest.pose.yaw + Wrap(lap.pose.yaw - rest.pose.yaw) * Smooth(0.05f, 0.9f, s);
            return fx::MixStance(out, lap, Smooth(0.85f, 1.0f, s));
        }
        case BossState::Lap: {
            fx::DragonStance fly = LapStance(v, arena, since, tick, r);
            const BossAttack& a = v.attack;
            if (a.kind == BossAttackKind::Strafe) {   // the head turns in to the strip, the throat opens
                const auto [t, hit, end] = AttackTime(a, tick);
                const float on = Smooth(0.0f, 25.0f, t) * (1.0f - Smooth(hit + 25.0f, hit + 45.0f, t));
                LookAt(fly, 0.5f * (a.from + a.to), on);
                fly.rig.headPitch -= 0.25f * on;
                fly.rig.jaw = std::max(fly.rig.jaw, on * (0.2f + 0.8f * Smooth(hit - 25.0f, hit - 10.0f, t)));
            }
            return fly;
        }
        case BossState::Approach:
        case BossState::Land: {
            const bool middle = v.state == BossState::Land;
            const fx::DragonStance rest = Anchor(v, arena, middle ? kBossCentre : v.place);
            glm::vec3 last = -9.0f * kUp;
            if (!middle) last = 9.0f * glm::normalize(arena.clings[v.place ^ 1u] - arena.clings[v.place]) - 2.0f * kUp;
            fx::DragonStance fly = Between(LapKnot(v, arena, 0.0f, r), {rest.pose.position, last}, length, s, tick);
            if (!middle) {   // it turns to the floor through the whole flight: its way alone would turn it at once, where it is slow
                const float from = YawOf(LapKnot(v, arena, 0.0f, r).velocity);
                fly.pose.yaw = from + Wrap(rest.pose.yaw - from) * Smooth(0.1f, 0.9f, s);
                fly.pose.pitch = glm::mix(fly.pose.pitch, rest.pose.pitch, Smooth(0.4f, 0.95f, s));
            }
            if (middle) {   // it comes down upright on raised wings
                const float flare = Smooth(0.5f, 0.8f, s);
                fly.pose.yaw += Wrap(rest.pose.yaw - fly.pose.yaw) * flare;
                fly.pose.pitch = glm::mix(fly.pose.pitch, 0.35f, flare);
            }
            return fx::MixStance(fx::MixStance(LapStance(v, arena, 0.0f, tick, r), fly, Smooth(0.0f, 0.15f, s)), rest, Smooth(0.82f, 1.0f, s));
        }
        case BossState::Cling: {
            fx::DragonStance rest = Anchor(v, arena, v.place);
            rest.rig.headYaw += 0.12f * Slow(tick, 0.9);
            if (v.attack.kind == BossAttackKind::Bite) PoseBite(rest, v.attack, tick, r);
            else if (v.attack.kind == BossAttackKind::Breath) PoseBreath(rest, v, arena, tick, r);
            return rest;
        }
        case BossState::Charge: {
            // The neck draws up and back, the wings open, the jaw shuts on the fire.
            fx::DragonStance rest = Anchor(v, arena, kBossCentre);
            const float rise = Smooth(0.0f, 0.5f, s);
            rest.rig.neckPitch += 0.3f * rise;
            rest.rig.headPitch += 0.45f * rise + 0.04f * rise * std::sin(since * 0.6f);
            rest.rig.jaw = glm::mix(0.35f, 0.05f, rise);
            RaiseWings(rest.rig, rise);
            return rest;
        }
        case BossState::Fire: {
            fx::DragonStance rest = Anchor(v, arena, kBossCentre);
            const float down = Smooth(0.0f, 0.06f, s), still = 1.0f - Smooth(0.92f, 1.0f, s);
            rest.rig.neckPitch += glm::mix(0.3f, -0.45f, down) * still;
            rest.rig.headPitch += glm::mix(0.45f, -0.1f, down) * still;
            rest.rig.headYaw += 0.5f * down * still * std::sin(since * 0.07f);
            rest.rig.jaw = glm::mix(0.35f, glm::mix(0.05f, 1.0f, down), still);
            RaiseWings(rest.rig, still);
            return rest;
        }
        case BossState::Fall:
        case BossState::Dead: {
            fx::DragonStance lie = Anchor(v, arena, kBossCentre);
            lie.pose.position.y -= 0.7f;
            lie.pose.bank = 0.22f;
            lie.rig = {};
            lie.rig.armFlap = 0.1f;
            lie.rig.armSweep = 0.5f;
            lie.rig.handFlap = -0.15f;
            lie.rig.handSweep = 0.8f;
            lie.rig.neckPitch = -0.22f;
            lie.rig.headYaw = 0.35f;
            lie.rig.jaw = 0.7f;
            if (v.state == BossState::Dead) return lie;
            const bool flew = v.place == kBossPerch;
            const fx::DragonStance from = flew ? LapStance(v, arena, 0.0f, tick, r) : Anchor(v, arena, v.place);
            fx::DragonStance out = fx::MixStance(from, lie, Smooth(0.1f, 1.0f, s));
            const glm::vec3 first = v.place < 4 ? 8.0f * kUp : glm::vec3(0.0f);
            out.pose.position = Between({v.at, first}, {lie.pose.position, v.place == kBossCentre ? glm::vec3(0.0f) : -12.0f * kUp}, length, s, tick).pose.position;
            return out;
        }
        case BossState::Return: {
            const fx::DragonStance rest = Anchor(v, arena, kBossPerch);
            const bool flew = v.place == kBossPerch;
            const Knot from{v.at, flew ? LapKnot(v, arena, 0.0f, r).velocity : 12.0f * kUp};
            fx::DragonStance begin = flew ? Flying(from, 0.0f, tick) : Anchor(v, arena, v.place);
            begin.pose.position = v.at;
            const fx::DragonStance fly = Between(from, {rest.pose.position, 7.0f * toFloor - 5.0f * kUp}, length, s, tick);
            return fx::MixStance(fx::MixStance(begin, fly, Smooth(0.0f, 0.2f, s)), rest, Smooth(0.8f, 1.0f, s));
        }
        }
        fx::DragonStance route;
        RouteKnot(arena, tick, ambient, route);
        return route;
    }

    std::vector<SpellStopper> BossStoppers(const BossView& v, const BossArena& arena, uint32_t tick, const fx::DragonRoute* ambient, const BossRules& r) {
        std::vector<SpellStopper> out;
        if (!BossShown(v.state) || v.state == BossState::Dead || v.state == BossState::Fall) return out;
        // Its way from 3 places: a lap or a landing bends too much for a straight line over a shot's flight.
        constexpr uint32_t kAhead = 20;
        std::array<fx::DragonFrames, 3> frames;
        for (uint32_t i = 0; i < 3; ++i) {
            const fx::DragonStance stance = BossStanceAt(v, arena, tick + i * kAhead, ambient, r);
            frames[i] = fx::DragonFramesAt(stance.pose, stance.rig);
        }
        const bool flies = v.state == BossState::Launch || v.state == BossState::Lap || v.state == BossState::Approach || v.state == BossState::Land;
        const auto add = [&](fx::DragonPart part, const glm::vec3& local, float radius) {
            const auto at = [&](size_t i) { return frames[i][static_cast<size_t>(part)].At(local); };
            SpellStopper s{kBossId, at(0) - radius * kUp, radius, 2.0f * radius};
            if (flies) {
                constexpr float kStep = static_cast<float>(kAhead);
                s.turn = (at(2) - 2.0f * at(1) + at(0)) / (2.0f * kStep * kStep);
                s.velocity = (at(1) - at(0)) / kStep - s.turn * kStep;
            }
            out.push_back(s);
        };
        add(fx::DragonPart::Head, {0.0f, 0.3f, -2.4f}, 1.4f);
        add(fx::DragonPart::Head, {0.0f, -0.1f, -4.9f}, 0.9f);
        add(fx::DragonPart::Neck, {0.0f, 1.5f, -4.2f}, 1.1f);
        add(fx::DragonPart::Neck, {0.0f, 0.5f, -1.8f}, 1.3f);
        add(fx::DragonPart::Body, {0.0f, 0.0f, -2.6f}, 2.4f);
        add(fx::DragonPart::Body, {0.0f, 0.2f, 2.0f}, 2.0f);
        return out;
    }
}

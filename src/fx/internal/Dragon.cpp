module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr float kPi = 3.14159265f;
        constexpr int kDense = 4096;   // the curve's samples before it is spaced evenly

        uint32_t Mix(uint32_t h) {
            h ^= h >> 16;
            h *= 0x7feb352du;
            h ^= h >> 15;
            h *= 0x846ca68bu;
            h ^= h >> 16;
            return h;
        }

        float Unit(uint32_t h) { return static_cast<float>(h >> 8) * (1.0f / 16777216.0f); }

        float WrapAngle(float a) {
            while (a > kPi) a -= 2.0f * kPi;
            while (a < -kPi) a += 2.0f * kPi;
            return a;
        }

        float YawOf(glm::vec2 dir) { return std::atan2(-dir.x, -dir.y); }

        float Smooth(float a, float b, float x) {
            const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
            return t * t * (3.0f - 2.0f * t);
        }

        constexpr float kStraightTurn = 0.06f;    // rad/s: straight enough to glide ...
        constexpr float kCurvedTurn = 0.12f;      // ... and no glide from this turn rate up
        constexpr float kGlideMargin = 2.0f;      // s: a glide needs this much straight flight before and after it
        constexpr float kGlideRamp = 0.3f;        // s: each of the two box filters that ease a glide in and out

        /// A closed list blurred by a box of 2 r + 1 samples.
        std::vector<float> BoxBlur(const std::vector<float>& in, int r) {
            const int n = static_cast<int>(in.size());
            std::vector<float> out(in.size(), 0.0f);
            for (int i = 0; i < n; ++i) {
                float sum = 0.0f;
                for (int d = -r; d <= r; ++d) sum += in[static_cast<size_t>(((i + d) % n + n) % n)];
                out[static_cast<size_t>(i)] = sum / static_cast<float>(2 * r + 1);
            }
            return out;
        }

        /// The sway of a part: a sine of the session's time in double (the same at any time), then float.
        float Sway(double time, double rate, double shift) { return static_cast<float>(std::sin(time * rate + shift)); }

        /// The fraction of the way through the up stroke (0 at the bottom, 1 at the top), or -1 in the down stroke.
        float UpStroke(float s) { return s < kDragonDownstroke ? -1.0f : (s - kDragonDownstroke) / (1.0f - kDragonDownstroke); }

        float Wrap01(float s) { return s - std::floor(s); }
    }

    float DragonStrokeHeight(float stroke) {
        const float s = Wrap01(stroke);
        if (s < kDragonDownstroke) return std::cos(kPi * s / kDragonDownstroke);
        return -std::cos(kPi * (s - kDragonDownstroke) / (1.0f - kDragonDownstroke));
    }

    DragonRig DragonRigAt(const DragonPose& pose, double time) {
        DragonRig r;
        const float k = 1.0f - std::clamp(pose.glide, 0.0f, 1.0f);   // how much of the stroke there is
        const float g = 1.0f - k;
        const float s = Wrap01(pose.stroke);
        const float e = DragonStrokeHeight(s);
        // The down stroke's push (0 at its turns, 1 in its middle) and the fold of the up stroke (the same shape).
        const float push = s < kDragonDownstroke ? std::sin(kPi * s / kDragonDownstroke) : 0.0f;
        const float u = UpStroke(s);
        const float rise = u >= 0.0f ? std::sin(kPi * u) : 0.0f;
        const float fold = rise * rise;
        r.fold = k * fold;

        // The arm: about 40 degrees up and 30 down about a little dihedral, reaching forward as it pushes and sweeping
        // back as it rises; the leading edge down in the push, up as it rises.
        r.armFlap = 0.10f * g + k * (0.12f + 0.62f * e);
        r.armSweep = 0.04f * g + k * (0.32f * fold - 0.06f * push);
        r.armTwist = k * (-0.10f * push + 0.14f * rise);
        // The hand follows the arm a little late (the whip to the fingers), folds down and back at the wrist on the up
        // stroke (the finger bones and the membrane between them swept along the arm) and spreads again at the top.
        const float eHand = DragonStrokeHeight(s - 0.07f);
        r.handFlap = 0.03f * g + k * (0.40f * eHand - 0.50f * fold);
        r.handSweep = 0.06f * g + k * (0.95f * fold - 0.04f * push);
        r.handTwist = k * (-0.16f * push + 0.22f * rise);

        // The body rises through the push and sinks as the wings come up (the height peaks just after the bottom), the
        // chest lifting with the push; it holds its height over a beat.
        r.lift = -0.45f * k * DragonStrokeHeight(s - 0.12f);
        r.bodyPitch = -0.035f * k * DragonStrokeHeight(s + 0.29f);   // highest in the middle of the push

        // The roar: the jaw opens wide once every kDragonRoarSeconds for about a second, the head lifting with it.
        const float phase = static_cast<float>(std::fmod(std::max(time, 0.0), static_cast<double>(kDragonRoarSeconds)));
        const float roar = Smooth(0.0f, 0.6f, phase) * (1.0f - Smooth(1.7f, kDragonRoarOpen, phase));
        r.jaw = roar;

        // The neck and the head turn into the turn ahead (the head further) and sway slowly; the neck dips as the body
        // lifts, so the head holds steady.
        const float ahead = std::clamp(pose.turnAhead, -0.5f, 0.5f);
        const float calmFront = 1.0f - 0.7f * Smooth(0.05f, 0.2f, std::abs(ahead));   // less sway in a turn
        r.neckYaw = std::clamp(0.7f * ahead, -0.3f, 0.3f) + 0.06f * calmFront * Sway(time, 0.7, 0.0);
        r.neckPitch = -0.1f - 0.4f * pose.pitch - 0.05f * r.lift;
        r.headYaw = std::clamp(0.6f * ahead, -0.25f, 0.25f) + calmFront * (0.10f * Sway(time, 0.31, 1.0) - 0.04f * Sway(time, 0.7, 0.0));
        r.headPitch = -0.7f * r.neckPitch + 0.06f * Sway(time, 0.45, 0.0) + 0.24f * roar;

        // The tail bends to the inside of the turn it flew (its end further) and swings slowly, its end later and wider:
        // a wave down it; it rises and falls a little after each beat.
        const float behind = std::clamp(pose.turnBehind, -0.5f, 0.5f);
        const float calmTail = 1.0f - 0.7f * Smooth(0.05f, 0.2f, std::abs(behind));
        r.tailYaw[0] = -std::clamp(0.7f * behind, -0.3f, 0.3f) + 0.10f * calmTail * Sway(time, 0.9, 0.0);
        r.tailYaw[1] = -std::clamp(0.9f * behind, -0.35f, 0.35f) + 0.22f * calmTail * Sway(time, 0.9, -1.1);
        r.tailPitch[0] = -0.4f * pose.pitch + 0.04f + 0.05f * k * DragonStrokeHeight(s - 0.2f);
        r.tailPitch[1] = -0.25f * pose.pitch + 0.08f * k * DragonStrokeHeight(s - 0.35f);
        return r;
    }

    namespace {
        /// A child's frame: its hinge `mount` (m from the parent's hinge, in the parent's axes), turned by `local`.
        DragonFrame Child(const DragonFrame& parent, const glm::vec3& mount, const glm::quat& local) {
            return {parent.At(mount), parent.rotation * local};
        }
        float MixAngle(float a, float b, float t) { return a + WrapAngle(b - a) * t; }
    }

    DragonStance MixStance(const DragonStance& a, const DragonStance& b, float t) {
        const float k = std::clamp(t, 0.0f, 1.0f);
        DragonStance out;
        const auto mix = [k](float x, float y) { return x + (y - x) * k; };
        out.pose.position = glm::mix(a.pose.position, b.pose.position, k);
        out.pose.yaw = MixAngle(a.pose.yaw, b.pose.yaw, k);
        out.pose.pitch = mix(a.pose.pitch, b.pose.pitch);
        out.pose.bank = mix(a.pose.bank, b.pose.bank);
        out.pose.wing = mix(a.pose.wing, b.pose.wing);
        out.pose.stroke = k < 0.5f ? a.pose.stroke : b.pose.stroke;
        out.pose.glide = mix(a.pose.glide, b.pose.glide);
        out.pose.turnAhead = mix(a.pose.turnAhead, b.pose.turnAhead);
        out.pose.turnBehind = mix(a.pose.turnBehind, b.pose.turnBehind);
        out.pose.speed = mix(a.pose.speed, b.pose.speed);
        const DragonRig &p = a.rig, &q = b.rig;
        DragonRig& r = out.rig;
        r.lift = mix(p.lift, q.lift);
        r.bodyPitch = mix(p.bodyPitch, q.bodyPitch);
        r.armFlap = mix(p.armFlap, q.armFlap);
        r.armSweep = mix(p.armSweep, q.armSweep);
        r.armTwist = mix(p.armTwist, q.armTwist);
        r.handFlap = mix(p.handFlap, q.handFlap);
        r.handSweep = mix(p.handSweep, q.handSweep);
        r.handTwist = mix(p.handTwist, q.handTwist);
        r.fold = mix(p.fold, q.fold);
        r.neckYaw = mix(p.neckYaw, q.neckYaw);
        r.neckPitch = mix(p.neckPitch, q.neckPitch);
        r.headYaw = mix(p.headYaw, q.headYaw);
        r.headPitch = mix(p.headPitch, q.headPitch);
        r.jaw = mix(p.jaw, q.jaw);
        for (int i = 0; i < 2; ++i) {
            r.tailYaw[i] = mix(p.tailYaw[i], q.tailYaw[i]);
            r.tailPitch[i] = mix(p.tailPitch[i], q.tailPitch[i]);
        }
        return out;
    }

    DragonFrames DragonFramesAt(const DragonPose& pose, const DragonRig& r) {
        const glm::vec3 X(1.0f, 0.0f, 0.0f), Y(0.0f, 1.0f, 0.0f), Z(0.0f, 0.0f, 1.0f);
        const auto axis = [](float angle, const glm::vec3& about) { return glm::angleAxis(angle, about); };
        // The body: yaw, then pitch, then bank; it rises through each down stroke and sinks between.
        DragonFrame body;
        body.position = pose.position + glm::vec3(0.0f, r.lift, 0.0f);
        body.rotation = axis(pose.yaw, Y) * axis(pose.pitch + r.bodyPitch, X) * axis(pose.bank, Z);
        // The neck and the head turn into the turn ahead; the tail bends after the turn it flew, its end later and wider.
        const DragonFrame neck = Child(body, {0.0f, 0.5f, -4.25f}, axis(r.neckYaw, Y) * axis(r.neckPitch, X));
        const DragonFrame head = Child(neck, {0.0f, 2.125f, -5.75f}, axis(r.headYaw, Y) * axis(r.headPitch, X));
        const DragonFrame jaw = Child(head, {0.0f, -0.1875f, -0.75f}, axis(-0.06f - 0.5f * r.jaw, X));
        const DragonFrame tailBase = Child(body, {0.0f, 0.375f, 4.5f}, axis(r.tailYaw[0], Y) * axis(r.tailPitch[0], X));
        const DragonFrame tailTip = Child(tailBase, {0.0f, 0.0f, 5.5f}, axis(r.tailYaw[1], Y) * axis(r.tailPitch[1], X));
        // The wings: the arm turns at the shoulder (sweep back about the body's up axis, then flap about the forward axis,
        // then twist about the span), the hand the same at the wrist. The left wing mirrors the right: flap and sweep turn
        // the other way, the twist about the span (the x axis) is the same.
        const DragonFrame inR = Child(body, {1.875f, 1.25f, -3.0f}, axis(-r.armSweep, Y) * axis(r.armFlap, Z) * axis(r.armTwist, X));
        const DragonFrame outR = Child(inR, {6.0f, 0.0f, -0.25f}, axis(-r.handSweep, Y) * axis(r.handFlap, Z) * axis(r.handTwist, X));
        const DragonFrame inL = Child(body, {-1.875f, 1.25f, -3.0f}, axis(r.armSweep, Y) * axis(-r.armFlap, Z) * axis(r.armTwist, X));
        const DragonFrame outL = Child(inL, {-6.0f, 0.0f, -0.25f}, axis(r.handSweep, Y) * axis(-r.handFlap, Z) * axis(r.handTwist, X));
        return {body, neck, head, jaw, tailBase, tailTip, inR, outR, inL, outL};
    }

    glm::vec3 DragonMouth(const DragonFrames& frames) {
        return frames[static_cast<size_t>(DragonPart::Head)].At({0.0f, -0.6f, -5.8f});
    }

    DragonStance DragonResting(const glm::vec3& at, float yaw, bool hanging) {
        DragonStance s;
        s.pose.position = at + glm::vec3(0.0f, kDragonRestHeight, 0.0f);
        s.pose.yaw = yaw;
        DragonRig& r = s.rig;
        r.bodyPitch = 0.05f;
        r.armFlap = 0.75f;
        r.armSweep = 0.75f;
        r.handFlap = -0.55f;
        r.handSweep = 1.75f;
        r.neckPitch = 0.45f;
        r.headPitch = -0.75f;
        r.headYaw = 0.15f;
        r.jaw = 0.35f;
        r.tailPitch[0] = hanging ? 0.35f : 0.12f;
        r.tailPitch[1] = hanging ? 0.55f : 0.02f;
        r.tailYaw[0] = hanging ? 0.1f : 0.5f;
        r.tailYaw[1] = hanging ? 0.15f : 0.6f;
        return s;
    }

    DragonStance DragonClinging(const glm::vec3& rim, float yaw) {
        const glm::vec3 forward(-std::sin(yaw), 0.0f, -std::cos(yaw));
        DragonStance s;
        s.pose.position = rim - forward * 3.75f + glm::vec3(0.0f, -0.75f, 0.0f);
        s.pose.yaw = yaw;
        s.pose.pitch = 0.87f;
        DragonRig& r = s.rig;
        r.armFlap = 0.55f;
        r.armSweep = 0.35f;
        r.handFlap = -0.5f;
        r.handSweep = 1.2f;
        r.neckPitch = -0.35f;
        r.headPitch = -0.75f;
        r.headYaw = 0.1f;
        r.jaw = 0.6f;
        r.tailPitch[0] = -0.2f;
        r.tailPitch[1] = 0.3f;
        r.tailYaw[0] = 0.15f;
        r.tailYaw[1] = 0.25f;
        return s;
    }

    void DragonRoute::BuildGlide(float ds) {
        // The turn rate at each point from the headings 4 points (about 10 m) behind and ahead.
        m_Turn.assign(kDragonSamples, 0.0f);
        auto flat = [this](int i) {
            const glm::vec3& p = m_Points[static_cast<size_t>((i % kDragonSamples + kDragonSamples) % kDragonSamples)];
            return glm::vec2(p.x, p.z);
        };
        for (int i = 0; i < kDragonSamples; ++i) {
            const glm::vec2 a = flat(i - 4), b = flat(i), c = flat(i + 4);
            m_Turn[static_cast<size_t>(i)] = WrapAngle(YawOf(c - b) - YawOf(b - a)) / (4.0f * ds);
        }
        // Straight and not climbing hard; then only where that holds kGlideMargin of flight each way; eased in and out.
        std::vector<float> straight(kDragonSamples);
        for (int i = 0; i < kDragonSamples; ++i) {
            const float rate = std::abs(m_Turn[static_cast<size_t>(i)]) * m_Desc.speed;
            const float rise = m_Points[static_cast<size_t>((i + 1) % kDragonSamples)].y -
                               m_Points[static_cast<size_t>((i + kDragonSamples - 1) % kDragonSamples)].y;
            const float climb = (m_Reverse ? -rise : rise) / (2.0f * ds) * m_Desc.speed;   // m/s in the direction of flight
            straight[static_cast<size_t>(i)] = (1.0f - Smooth(kStraightTurn, kCurvedTurn, rate)) * (1.0f - Smooth(2.5f, 4.0f, climb));
        }
        const int margin = static_cast<int>(std::ceil(kGlideMargin * m_Desc.speed / ds));
        std::vector<float> held(kDragonSamples);
        for (int i = 0; i < kDragonSamples; ++i) {
            float least = 1.0f;
            for (int d = -margin; d <= margin; ++d) least = std::min(least, straight[static_cast<size_t>(((i + d) % kDragonSamples + kDragonSamples) % kDragonSamples)]);
            held[static_cast<size_t>(i)] = least;
        }
        const int ramp = std::max(1, static_cast<int>(std::lround(kGlideRamp * m_Desc.speed / ds)));
        m_Glide = BoxBlur(BoxBlur(held, ramp), ramp);
    }

    bool DragonRoute::Build(const DragonRouteDesc& desc, const DragonGround& ground) {
        *this = DragonRoute{};
        if (desc.ring < 10.0f || desc.speed < 1.0f || !ground) return false;
        m_Desc = desc;
        m_Desc.bob = std::clamp(desc.bob, 0.0f, std::max(desc.clearance, 0.0f) * 0.5f);
        m_Desc.climb = std::max(desc.climb, 0.02f);
        m_Desc.look = std::max(desc.look, 0.0f);

        // The curve in x, z. Two points farther apart than a ring: a figure eight (the lemniscate of Gerono) along the
        // line between them, each loop passing `ring` m beyond its point and `ring` m to each side of it. Else one circle.
        const glm::vec2 k = desc.keep, s = desc.summit;
        const float half = 0.5f * glm::length(s - k);
        const glm::vec2 c = 0.5f * (k + s);
        std::vector<glm::vec2> dense(kDense);
        if (half < desc.ring) {
            const float r = half + desc.ring;
            for (int i = 0; i < kDense; ++i) {
                const float t = 2.0f * kPi * static_cast<float>(i) / kDense;
                dense[i] = c + r * glm::vec2(std::cos(t), std::sin(t));
            }
        } else {
            const glm::vec2 u = (s - k) / (2.0f * half), v(-u.y, u.x);
            const float a = half + desc.ring;
            const float q = half / a;
            const float b = desc.ring / (q * std::sqrt(1.0f - q * q));
            for (int i = 0; i < kDense; ++i) {
                const float t = 2.0f * kPi * static_cast<float>(i) / kDense;
                dense[i] = c + u * (a * std::sin(t)) + v * (b * std::sin(t) * std::cos(t));
            }
        }
        // Spaced evenly along its length.
        std::vector<float> run(kDense + 1, 0.0f);
        for (int i = 0; i < kDense; ++i) run[i + 1] = run[i] + glm::length(dense[(i + 1) % kDense] - dense[i]);
        m_Length = run[kDense];
        const float ds = m_Length / kDragonSamples;
        std::vector<glm::vec2> flat(kDragonSamples);
        int j = 0;
        for (int i = 0; i < kDragonSamples; ++i) {
            const float want = ds * static_cast<float>(i);
            while (j < kDense - 1 && run[j + 1] < want) ++j;
            const float span = std::max(run[j + 1] - run[j], 1.0e-6f);
            flat[i] = glm::mix(dense[j], dense[(j + 1) % kDense], std::clamp((want - run[j]) / span, 0.0f, 1.0f));
        }

        // The ground the route keeps clear of: the highest of 17 samples within `look` m of each point.
        std::vector<float> under(kDragonSamples);
        for (int i = 0; i < kDragonSamples; ++i) {
            float high = ground(flat[i].x, flat[i].y);
            for (int d = 0; d < 8; ++d) {
                const float t = 2.0f * kPi * static_cast<float>(d) / 8.0f;
                const glm::vec2 dir(std::cos(t), std::sin(t));
                for (const float r : {0.5f * m_Desc.look, m_Desc.look}) {
                    if (r <= 0.0f) continue;
                    const glm::vec2 p = flat[i] + dir * r;
                    high = std::max(high, ground(p.x, p.y));
                }
            }
            under[i] = high;
        }
        // The lowest height that is over that ground everywhere and climbs or descends at most `climb`: the upper
        // envelope of cones round the floor, by two sweeps of two laps each way (the route is closed).
        std::vector<float> lift = under;
        const float drop = m_Desc.climb * ds;
        for (int n = 1; n < 2 * kDragonSamples; ++n) {
            const int i = n % kDragonSamples, p = (n - 1) % kDragonSamples;
            lift[i] = std::max(lift[i], lift[p] - drop);
        }
        for (int n = 2 * kDragonSamples - 2; n >= 0; --n) {
            const int i = n % kDragonSamples, p = (n + 1) % kDragonSamples;
            lift[i] = std::max(lift[i], lift[p] - drop);
        }

        m_Points.resize(kDragonSamples);
        m_MinY = 1.0e30f;
        m_MaxY = -1.0e30f;
        m_MinClearance = 1.0e30f;
        m_BoundsMin = glm::vec2(1.0e30f);
        m_BoundsMax = glm::vec2(-1.0e30f);
        for (int i = 0; i < kDragonSamples; ++i) {
            const float wave = std::sin(2.0f * kPi * 3.0f * static_cast<float>(i) / kDragonSamples);   // three swells a lap
            const float y = lift[i] + m_Desc.clearance + m_Desc.bob * wave;
            m_Points[i] = glm::vec3(flat[i].x, y, flat[i].y);
            m_MinY = std::min(m_MinY, y);
            m_MaxY = std::max(m_MaxY, y);
            m_MinClearance = std::min(m_MinClearance, y - under[i]);
            m_BoundsMin = glm::min(m_BoundsMin, flat[i]);
            m_BoundsMax = glm::max(m_BoundsMax, flat[i]);
        }
        const uint32_t h = Mix(desc.seed ^ 0xd7a90e11u);
        m_Phase = Unit(h);
        m_Reverse = (Mix(h) & 1u) != 0;
        BuildGlide(ds);
        return true;
    }

    glm::vec3 DragonRoute::PointAt(double metres) const {
        const double lap = static_cast<double>(m_Length);
        double m = std::fmod(metres, lap);
        if (m < 0.0) m += lap;
        const double at = m / lap * kDragonSamples;
        const int i = std::min(static_cast<int>(at), kDragonSamples - 1);
        const float f = static_cast<float>(at - i);
        return glm::mix(m_Points[i], m_Points[(i + 1) % kDragonSamples], f);
    }

    float DragonRoute::GlideFraction() const {
        if (m_Glide.empty()) return 0.0f;
        const auto n = std::count_if(m_Glide.begin(), m_Glide.end(), [](float g) { return g > 0.5f; });
        return static_cast<float>(n) / static_cast<float>(m_Glide.size());
    }

    float DragonRoute::SampleAt(const std::vector<float>& values, double metres) const {
        const double lap = static_cast<double>(m_Length);
        double m = std::fmod(metres, lap);
        if (m < 0.0) m += lap;
        const double at = m / lap * kDragonSamples;
        const int i = std::min(static_cast<int>(at), kDragonSamples - 1);
        const float f = static_cast<float>(at - i);
        return glm::mix(values[static_cast<size_t>(i)], values[static_cast<size_t>((i + 1) % kDragonSamples)], f);
    }

    DragonPose DragonRoute::At(double time) const {
        DragonPose pose;
        if (!Valid()) return pose;
        const double lap = static_cast<double>(LapSeconds());
        double lapTime = std::fmod(time / lap + static_cast<double>(m_Phase), 1.0);
        if (lapTime < 0.0) lapTime += 1.0;
        const double sign = m_Reverse ? -1.0 : 1.0;
        const double here = (m_Reverse ? 1.0 - lapTime : lapTime) * static_cast<double>(m_Length);
        // Directions over 0.75 s of flight each way: a smooth heading on the evenly spaced points.
        const double h = static_cast<double>(m_Desc.speed) * 0.75;
        const glm::vec3 at = PointAt(here);
        const glm::vec3 ahead = PointAt(here + sign * h), behind = PointAt(here - sign * h);
        const glm::vec3 far = PointAt(here + sign * 2.0 * h), back = PointAt(here - sign * 2.0 * h);
        const glm::vec3 vel = (ahead - behind) * (m_Desc.speed / static_cast<float>(2.0 * h));
        const float flat = std::max(glm::length(glm::vec2(vel.x, vel.z)), 1.0e-3f);
        pose.position = at;
        pose.speed = m_Desc.speed;
        pose.yaw = YawOf(glm::vec2(vel.x, vel.z));
        pose.pitch = std::atan2(vel.y, flat);
        // The bank of a coordinated turn: tan(bank) = v * turn rate / g, at most 40 degrees.
        const float turn = WrapAngle(YawOf(glm::vec2(far.x - at.x, far.z - at.z)) - YawOf(glm::vec2(at.x - back.x, at.z - back.z)));
        const float rate = turn / (2.0f * static_cast<float>(h) / m_Desc.speed);
        pose.bank = std::clamp(std::atan(m_Desc.speed * rate / 9.81f), -0.7f, 0.7f);
        // The turns ahead (the neck leads into them) and behind (the tail follows them); flown the other way, a left
        // turn of the points' order is a right turn.
        const double v = static_cast<double>(m_Desc.speed);
        pose.turnAhead = static_cast<float>(sign) * m_Desc.speed * SampleAt(m_Turn, here + sign * v * kDragonLeadSeconds);
        pose.turnBehind = static_cast<float>(sign) * m_Desc.speed * SampleAt(m_Turn, here - sign * v * kDragonTrailSeconds);
        // It glides on the long straight parts that do not climb, and beats everywhere else.
        const float glide = std::clamp(SampleAt(m_Glide, here), 0.0f, 1.0f);
        pose.glide = glide;
        const double beat = std::fmod(time / static_cast<double>(kDragonBeatSeconds), 1.0);
        pose.stroke = static_cast<float>(beat < 0.0 ? beat + 1.0 : beat);
        if (pose.stroke >= 1.0f) pose.stroke = 0.0f;
        pose.wing = DragonStrokeHeight(pose.stroke) * (1.0f - glide);
        return pose;
    }
}

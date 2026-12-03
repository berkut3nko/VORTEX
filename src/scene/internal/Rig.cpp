module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

module vortex.scene;

import vortex.math;

namespace vortex::scene {

    namespace {
        constexpr int P = static_cast<int>(Bone::Pelvis), T = static_cast<int>(Bone::Torso), H = static_cast<int>(Bone::Head),
                      AL = static_cast<int>(Bone::ArmL), AR = static_cast<int>(Bone::ArmR), LL = static_cast<int>(Bone::LegL),
                      LR = static_cast<int>(Bone::LegR);

        /// One key: Euler angles in degrees (x swings a hanging limb forward, leans the torso back; z rolls) per bone, and
        /// the pelvis lift in a person's figure voxels.
        struct Key {
            float t;
            std::array<glm::vec3, kBoneCount> euler;
            float lift;
        };
        struct ClipTable {
            float length;
            bool loops;
            std::span<const Key> keys;
        };

        using E = std::array<glm::vec3, kBoneCount>;
        constexpr glm::vec3 Z{0.0f};

        // Order: pelvis, torso, head, arm L, arm R, leg L, leg R.
        constexpr Key kIdle[] = {
            {0.0f, E{Z, Z, glm::vec3(0, 0, 0), glm::vec3(0, 0, -3), glm::vec3(0, 0, 3), Z, Z}, 0.0f},
            {1.5f, E{Z, glm::vec3(-2, 0, 0), glm::vec3(2, 8, 0), glm::vec3(3, 0, -5), glm::vec3(-3, 0, 5), Z, Z}, -0.3f},
            {3.0f, E{Z, Z, glm::vec3(0, 0, 0), glm::vec3(0, 0, -3), glm::vec3(0, 0, 3), Z, Z}, 0.0f},
        };
        constexpr Key kWalk[] = {
            {0.0f, E{glm::vec3(0, 4, 0), glm::vec3(0, -6, 0), Z, glm::vec3(-25, 0, -4), glm::vec3(25, 0, 4), glm::vec3(30, 0, 0), glm::vec3(-30, 0, 0)}, 0.0f},
            {0.25f, E{Z, Z, Z, glm::vec3(0, 0, -4), glm::vec3(0, 0, 4), glm::vec3(0, 0, 0), glm::vec3(0, 0, 0)}, 0.5f},
            {0.5f, E{glm::vec3(0, -4, 0), glm::vec3(0, 6, 0), Z, glm::vec3(25, 0, -4), glm::vec3(-25, 0, 4), glm::vec3(-30, 0, 0), glm::vec3(30, 0, 0)}, 0.0f},
            {0.75f, E{Z, Z, Z, glm::vec3(0, 0, -4), glm::vec3(0, 0, 4), glm::vec3(0, 0, 0), glm::vec3(0, 0, 0)}, 0.5f},
            {1.0f, E{glm::vec3(0, 4, 0), glm::vec3(0, -6, 0), Z, glm::vec3(-25, 0, -4), glm::vec3(25, 0, 4), glm::vec3(30, 0, 0), glm::vec3(-30, 0, 0)}, 0.0f},
        };
        constexpr Key kRun[] = {
            {0.0f, E{glm::vec3(0, 8, 0), glm::vec3(-12, -10, 0), glm::vec3(8, 0, 0), glm::vec3(-50, 0, -8), glm::vec3(50, 0, 8), glm::vec3(55, 0, 0), glm::vec3(-45, 0, 0)}, -0.5f},
            {0.25f, E{Z, glm::vec3(-12, 0, 0), glm::vec3(8, 0, 0), glm::vec3(0, 0, -8), glm::vec3(0, 0, 8), glm::vec3(0, 0, 0), glm::vec3(10, 0, 0)}, 1.0f},
            {0.5f, E{glm::vec3(0, -8, 0), glm::vec3(-12, 10, 0), glm::vec3(8, 0, 0), glm::vec3(50, 0, -8), glm::vec3(-50, 0, 8), glm::vec3(-45, 0, 0), glm::vec3(55, 0, 0)}, -0.5f},
            {0.75f, E{Z, glm::vec3(-12, 0, 0), glm::vec3(8, 0, 0), glm::vec3(0, 0, -8), glm::vec3(0, 0, 8), glm::vec3(10, 0, 0), glm::vec3(0, 0, 0)}, 1.0f},
            {1.0f, E{glm::vec3(0, 8, 0), glm::vec3(-12, -10, 0), glm::vec3(8, 0, 0), glm::vec3(-50, 0, -8), glm::vec3(50, 0, 8), glm::vec3(55, 0, 0), glm::vec3(-45, 0, 0)}, -0.5f},
        };
        constexpr Key kFall[] = {
            {0.0f, E{Z, Z, Z, glm::vec3(0, 0, -3), glm::vec3(0, 0, 3), Z, Z}, 0.0f},
            {0.3f, E{Z, glm::vec3(4, 0, 0), glm::vec3(-6, 0, 0), glm::vec3(20, 0, -70), glm::vec3(20, 0, 70), glm::vec3(25, 0, 0), glm::vec3(-10, 0, 0)}, 0.0f},
        };
        constexpr Key kCast[] = {
            {0.0f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
            {0.1f, E{Z, glm::vec3(-6, -10, 0), glm::vec3(-4, 0, 0), glm::vec3(50, 0, -10), glm::vec3(100, 0, 0), Z, Z}, 0.0f},
            {0.3f, E{Z, glm::vec3(-4, -6, 0), glm::vec3(-4, 0, 0), glm::vec3(40, 0, -10), glm::vec3(88, 0, 0), Z, Z}, 0.0f},
            {0.45f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
        };
        constexpr Key kHit[] = {
            {0.0f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
            {0.08f, E{Z, glm::vec3(16, 0, 0), glm::vec3(12, 0, 6), glm::vec3(-10, 0, -25), glm::vec3(-10, 0, 25), Z, Z}, -0.5f},
            {0.3f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
        };
        constexpr Key kDie[] = {
            {0.0f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
            {0.25f, E{glm::vec3(-10, 0, 0), glm::vec3(-20, 0, 0), glm::vec3(-10, 0, 0), glm::vec3(30, 0, -20), glm::vec3(30, 0, 20), glm::vec3(20, 0, 0), Z}, -1.0f},
            {0.7f, E{glm::vec3(88, 0, 0), glm::vec3(4, 0, 0), glm::vec3(10, 20, 0), glm::vec3(0, 0, -80), glm::vec3(0, 0, 80), glm::vec3(-8, 0, 0), glm::vec3(8, 0, 0)}, -10.0f},
            {1.0f, E{glm::vec3(90, 0, 0), glm::vec3(0, 0, 0), glm::vec3(6, 25, 0), glm::vec3(0, 0, -85), glm::vec3(0, 0, 85), glm::vec3(-6, 0, 0), glm::vec3(6, 0, 0)}, -10.0f},
        };
        constexpr Key kAttack[] = {
            {0.0f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
            {0.15f, E{Z, glm::vec3(6, -15, 0), glm::vec3(4, 0, 0), glm::vec3(20, 0, -15), glm::vec3(160, 0, 10), Z, Z}, 0.0f},
            {0.3f, E{Z, glm::vec3(-18, 15, 0), glm::vec3(-6, 0, 0), glm::vec3(-10, 0, -10), glm::vec3(30, 0, -5), Z, Z}, -0.5f},
            {0.5f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
        };

        constexpr Key kFlinch[] = {
            {0.0f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
            {0.07f, E{glm::vec3(8, 0, 0), glm::vec3(28, 0, 8), glm::vec3(22, 12, 10), glm::vec3(-30, 0, -45), glm::vec3(-30, 0, 45), glm::vec3(18, 0, 0), glm::vec3(-6, 0, 0)}, -1.0f},
            {0.18f, E{glm::vec3(4, 0, 0), glm::vec3(14, 0, -4), glm::vec3(10, -6, -4), glm::vec3(-10, 0, -20), glm::vec3(-10, 0, 20), glm::vec3(8, 0, 0), Z}, -0.5f},
            {0.35f, E{Z, Z, Z, Z, Z, Z, Z}, 0.0f},
        };
        constexpr Key kSlamRaise[] = {
            {0.0f, E{Z, glm::vec3(14, 0, 0), glm::vec3(-8, 0, 0), glm::vec3(168, 0, 12), glm::vec3(168, 0, -12), glm::vec3(-8, 0, 0), glm::vec3(8, 0, 0)}, 0.6f},
            {0.4f, E{Z, glm::vec3(18, 0, 0), glm::vec3(-12, 0, 0), glm::vec3(175, 0, 8), glm::vec3(175, 0, -8), glm::vec3(-8, 0, 0), glm::vec3(8, 0, 0)}, 0.9f},
        };
        constexpr Key kSlamStrike[] = {
            {0.0f, E{glm::vec3(-10, 0, 0), glm::vec3(-30, 0, 0), glm::vec3(20, 0, 0), glm::vec3(30, 0, -10), glm::vec3(30, 0, 10), glm::vec3(35, 0, -8), glm::vec3(35, 0, 8)}, -2.0f},
            {0.4f, E{glm::vec3(-8, 0, 0), glm::vec3(-24, 0, 0), glm::vec3(16, 0, 0), glm::vec3(24, 0, -10), glm::vec3(24, 0, 10), glm::vec3(28, 0, -8), glm::vec3(28, 0, 8)}, -1.6f},
        };
        constexpr Key kChargeCrouch[] = {
            {0.0f, E{glm::vec3(-6, 0, 0), glm::vec3(-32, 0, 0), glm::vec3(26, 0, 0), glm::vec3(-45, 0, -12), glm::vec3(-45, 0, 12), glm::vec3(32, 0, 0), glm::vec3(-12, 0, 0)}, -2.2f},
            {0.25f, E{glm::vec3(-6, 0, 0), glm::vec3(-36, 0, 0), glm::vec3(30, 0, 0), glm::vec3(-55, 0, -14), glm::vec3(-55, 0, 14), glm::vec3(34, 0, 0), glm::vec3(-14, 0, 0)}, -2.5f},
        };
        constexpr Key kChargeRun[] = {
            {0.0f, E{glm::vec3(-10, 0, 0), glm::vec3(-38, 0, 0), glm::vec3(32, 0, 0), glm::vec3(-60, 0, -18), glm::vec3(-60, 0, 18), Z, Z}, -0.5f},
            {0.3f, E{glm::vec3(-10, 0, 0), glm::vec3(-38, 0, 0), glm::vec3(32, 0, 0), glm::vec3(-60, 0, -18), glm::vec3(-60, 0, 18), Z, Z}, -0.5f},
        };

        constexpr std::array<ClipTable, kClipCount> kClips = {{
            {3.0f, true, kIdle},
            {1.0f, true, kWalk},
            {1.0f, true, kRun},
            {0.3f, false, kFall},
            {0.45f, false, kCast},
            {0.3f, false, kHit},
            {1.0f, false, kDie},
            {0.5f, false, kAttack},
            {0.35f, false, kFlinch},
            {0.4f, false, kSlamRaise},
            {0.4f, false, kSlamStrike},
            {0.25f, false, kChargeCrouch},
            {0.3f, false, kChargeRun},
        }};

        Clip ClipOf(Special s) {
            switch (s) {
            case Special::SlamRaise: return Clip::SlamRaise;
            case Special::SlamStrike: return Clip::SlamStrike;
            case Special::ChargeCrouch: return Clip::ChargeCrouch;
            case Special::ChargeRun: return Clip::ChargeRun;
            case Special::None: break;
            }
            return Clip::Idle;
        }

        glm::quat FromEuler(const glm::vec3& degrees) { return glm::quat(glm::radians(degrees)); }

        /// The weight of a single clip's layer at `age`: in over 0.06 s, out over the last 0.1 s.
        float LayerWeight(float age, float length) {
            if (!(age >= 0.0f) || age >= length) return 0.0f;
            const float in = std::min(1.0f, age / 0.06f);
            const float out = std::min(1.0f, (length - age) / 0.1f);
            return std::min(in, out);
        }

        void Overlay(Pose& pose, const Pose& layer, float w, std::span<const int> bones) {
            if (w <= 0.0f) return;
            for (const int b : bones) pose.local[b] = glm::slerp(pose.local[b], layer.local[b], w);
            pose.lift += (layer.lift - pose.lift) * w;
        }

        BoneDesc B(int8_t parent, glm::vec3 pivot, glm::ivec3 lo, glm::ivec3 hi) { return BoneDesc{parent, pivot, lo, hi}; }
    }

    RigDesc HumanRig() {
        RigDesc r;
        r.bones[P] = B(-1, {0, 12, 0}, {-4, 0, -2}, {4, 3, 2});
        r.bones[T] = B(P, {0, 3, 0}, {-4, 0, -2}, {4, 8, 2});
        r.bones[H] = B(T, {0, 8, 0}, {-3, 0, -3}, {3, 6, 3});
        r.bones[AL] = B(T, {-5, 8, 0}, {-1, -10, -1}, {1, 0, 1});
        r.bones[AR] = B(T, {5, 8, 0}, {-1, -10, -1}, {1, 0, 1});
        r.bones[LL] = B(P, {-2, 0, 0}, {-2, -12, -2}, {2, 0, 2});
        r.bones[LR] = B(P, {2, 0, 0}, {-2, -12, -2}, {2, 0, 2});
        r.height = 29.0f;
        r.stride = 1.4f;
        return r;
    }

    RigDesc GoblinRig() {
        RigDesc r;
        r.bones[P] = B(-1, {0, 5, 0}, {-3, 0, -2}, {3, 2, 2});
        r.bones[T] = B(P, {0, 2, 0}, {-3, 0, -2}, {3, 5, 2});
        r.bones[H] = B(T, {0, 5, 0}, {-5, 0, -4}, {5, 6, 3});
        r.bones[AL] = B(T, {-4, 5, 0}, {-1, -7, -1}, {1, 0, 1});
        r.bones[AR] = B(T, {4, 5, 0}, {-1, -7, -1}, {1, 0, 1});
        r.bones[LL] = B(P, {-2, 0, 0}, {-1, -5, -1}, {2, 0, 2});
        r.bones[LR] = B(P, {1, 0, 0}, {-1, -5, -1}, {2, 0, 2});
        r.height = 18.0f;
        r.stride = 0.9f;
        return r;
    }

    float ClipLength(Clip clip) { return kClips[static_cast<int>(clip)].length; }
    bool ClipLoops(Clip clip) { return kClips[static_cast<int>(clip)].loops; }

    Pose EvaluateClip(Clip clip, float t) {
        const ClipTable& c = kClips[static_cast<int>(clip)];
        if (c.loops) {
            t = std::fmod(t, c.length);
            if (t < 0.0f) t += c.length;
        } else {
            t = std::clamp(t, 0.0f, c.length);
        }
        size_t i = 0;
        while (i + 2 < c.keys.size() && c.keys[i + 1].t <= t) ++i;
        const Key& a = c.keys[i];
        const Key& b = c.keys[std::min(i + 1, c.keys.size() - 1)];
        const float span = b.t - a.t;
        float w = span > 0.0f ? std::clamp((t - a.t) / span, 0.0f, 1.0f) : 0.0f;
        w = w * w * (3.0f - 2.0f * w);   // ease in and out between keys
        Pose p;
        for (int k = 0; k < kBoneCount; ++k) p.local[k] = FromEuler(glm::mix(a.euler[k], b.euler[k], w));
        p.lift = a.lift + (b.lift - a.lift) * w;
        return p;
    }

    Pose Blend(const Pose& a, const Pose& b, float w) {
        if (w <= 0.0f) return a;
        if (w >= 1.0f) return b;
        Pose p;
        for (int k = 0; k < kBoneCount; ++k) p.local[k] = glm::slerp(a.local[k], b.local[k], w);
        p.lift = a.lift + (b.lift - a.lift) * w;
        return p;
    }

    Pose Animate(Animator& a, const AnimInput& in, float dt, const RigDesc& rig) {
        dt = std::clamp(dt, 0.0f, 0.25f);
        if (!a.seen) {
            a.seen = true;
            a.castSeq = in.castSeq;
            a.hitSeq = in.hitSeq;
            a.attackSeq = in.attackSeq;
            a.dead = in.dead;
            a.deadAge = in.dead ? ClipLength(Clip::Die) : 0.0f;   // a figure first seen dead lies down at once
        }
        if (in.castSeq != a.castSeq) a.castAge = 0.0f;
        if (in.hitSeq != a.hitSeq) a.hitAge = 0.0f;
        if (in.attackSeq != a.attackSeq) a.attackAge = 0.0f;
        a.castSeq = in.castSeq;
        a.hitSeq = in.hitSeq;
        a.attackSeq = in.attackSeq;
        if (in.dead && !a.dead) a.deadAge = 0.0f;
        a.dead = in.dead;
        a.castAge += dt;
        a.hitAge += dt;
        a.attackAge += dt;
        a.time += dt;
        if (a.dead) {
            a.deadAge += dt;
            return EvaluateClip(Clip::Die, a.deadAge);
        }

        a.speed += (std::max(0.0f, in.speed) - a.speed) * std::min(1.0f, dt * 10.0f);
        const float stride = std::max(0.1f, rig.stride);
        a.walkPhase = std::fmod(a.walkPhase + a.speed * dt / stride, 1.0f);
        const float airTarget = in.onGround ? 0.0f : 1.0f;
        const float step = dt / 0.15f;
        a.air = a.air < airTarget ? std::min(airTarget, a.air + step) : std::max(airTarget, a.air - step);

        const float wWalk = std::clamp((a.speed - 0.2f) / 1.8f, 0.0f, 1.0f);
        const float wRun = std::clamp((a.speed - 3.5f) / 2.5f, 0.0f, 1.0f);
        Pose pose = EvaluateClip(Clip::Idle, a.time);
        if (wWalk > 0.0f) pose = Blend(pose, EvaluateClip(Clip::Walk, a.walkPhase), wWalk);
        if (wRun > 0.0f) pose = Blend(pose, EvaluateClip(Clip::Run, a.walkPhase), wRun);
        if (a.air > 0.0f) pose = Blend(pose, EvaluateClip(Clip::Fall, ClipLength(Clip::Fall)), a.air);

        static constexpr int kUpper[] = {T, H, AL, AR};
        static constexpr int kAbove[] = {P, T, H, AL, AR};
        Overlay(pose, EvaluateClip(Clip::Cast, a.castAge), LayerWeight(a.castAge, ClipLength(Clip::Cast)), kUpper);
        Overlay(pose, EvaluateClip(Clip::Attack, a.attackAge), LayerWeight(a.attackAge, ClipLength(Clip::Attack)), kUpper);
        // A held action pose: blended in over 0.12 s; the pose it replaced blends out over the same time.
        static constexpr int kAll[] = {P, T, H, AL, AR, LL, LR};
        if (in.special != a.special) {
            a.lastSpecial = a.special;
            a.special = in.special;
            a.specialAge = 0.0f;
        }
        a.specialAge += dt;
        const float blend = std::min(1.0f, a.specialAge / 0.12f);
        const auto bonesOf = [](Special s) { return s == Special::ChargeRun ? std::span<const int>(kAbove) : std::span<const int>(kAll); };
        if (a.lastSpecial != Special::None && blend < 1.0f)
            Overlay(pose, EvaluateClip(ClipOf(a.lastSpecial), a.time), 1.0f - blend, bonesOf(a.lastSpecial));
        if (a.special != Special::None) Overlay(pose, EvaluateClip(ClipOf(a.special), a.specialAge), blend, bonesOf(a.special));
        const Clip hit = in.flinch ? Clip::Flinch : Clip::Hit;
        Overlay(pose, EvaluateClip(hit, a.hitAge), LayerWeight(a.hitAge, ClipLength(hit)), kAbove);
        return pose;
    }

    std::array<math::Transform, kBoneCount> BoneTransforms(const RigDesc& rig, const Pose& pose, const glm::vec3& feet, float yaw,
                                                           float voxelSize) {
        std::array<glm::quat, kBoneCount> rotation{};
        std::array<glm::vec3, kBoneCount> origin{};
        const glm::quat root = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
        // The clips' lift is in a person's voxels: scaled to this rig's hip height.
        const float liftScale = rig.bones[P].pivot.y / 12.0f;
        std::array<math::Transform, kBoneCount> out{};
        for (int b = 0; b < kBoneCount; ++b) {   // parents come before their children
            const BoneDesc& d = rig.bones[b];
            if (d.parent < 0) {
                origin[b] = feet + root * ((d.pivot + glm::vec3(0.0f, pose.lift * liftScale, 0.0f)) * voxelSize);
                rotation[b] = root * pose.local[b];
            } else {
                origin[b] = origin[d.parent] + rotation[d.parent] * (d.pivot * voxelSize);
                rotation[b] = rotation[d.parent] * pose.local[b];
            }
            out[b].position = origin[b] + rotation[b] * (glm::vec3(d.boxMin) * voxelSize);
            out[b].rotation = rotation[b];
            out[b].scale = voxelSize;
        }
        return out;
    }
}

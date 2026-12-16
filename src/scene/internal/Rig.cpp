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
import vortex.voxel;

namespace vortex::scene {

    namespace {
        constexpr int P = static_cast<int>(Bone::Pelvis), T = static_cast<int>(Bone::Torso), H = static_cast<int>(Bone::Head),
                      AL = static_cast<int>(Bone::ArmL), AR = static_cast<int>(Bone::ArmR), LL = static_cast<int>(Bone::LegL),
                      LR = static_cast<int>(Bone::LegR), FL = static_cast<int>(Bone::ForearmL), FR = static_cast<int>(Bone::ForearmR),
                      SL = static_cast<int>(Bone::ShinL), SR = static_cast<int>(Bone::ShinR), C = static_cast<int>(Bone::Cape);

        using V = glm::vec3;

        /// The Euler angles of one key in degrees, by bone. x swings a hanging limb forward and leans the torso back; a
        /// negative x on a shin bends the knee, a positive x on a forearm bends the elbow; z rolls (an upper arm: negative
        /// takes the left arm out, positive the right arm). Unnamed bones stay at rest.
        struct Angles {
            V p{}, t{}, h{}, al{}, ar{}, ll{}, lr{}, fl{}, fr{}, sl{}, sr{}, c{};
            constexpr V operator[](int b) const {
                switch (b) {
                case P: return p; case T: return t; case H: return h; case AL: return al; case AR: return ar;
                case LL: return ll; case LR: return lr; case FL: return fl; case FR: return fr; case SL: return sl;
                case SR: return sr; default: return c;
                }
            }
        };
        /// One key: the angles and the pelvis lift in a person's figure voxels.
        struct Key {
            float t;
            Angles a;
            float lift;
        };
        struct ClipTable {
            float length;
            bool loops;
            std::span<const Key> keys;
        };

        // The idle: a breath every 3 s (the chest rises, the shoulders open) and a slow look to one side.
        constexpr Key kIdle[] = {
            {0.0f, {.al = V(0, 0, -3), .ar = V(0, 0, 3), .fl = V(4, 0, 0), .fr = V(4, 0, 0)}, 0.0f},
            {1.5f, {.t = V(2, 0, 0), .h = V(-1, 9, 0), .al = V(2, 0, -6), .ar = V(-2, 0, 6), .fl = V(9, 0, 0), .fr = V(7, 0, 0)}, 0.25f},
            {3.0f, {.al = V(0, 0, -3), .ar = V(0, 0, 3), .fl = V(4, 0, 0), .fr = V(4, 0, 0)}, 0.0f},
        };
        // The walk: contact (the body low), passing (the swinging knee bent, the body high), the other contact, passing.
        constexpr Key kWalkContactL = {0.0f,
                                       {.p = V(0, 5, 0), .t = V(-2, -8, 0), .h = V(0, 3, 0), .al = V(-24, 0, -4), .ar = V(24, 0, 4),
                                        .ll = V(28, 0, 0), .lr = V(-22, 0, 0), .fl = V(10, 0, 0), .fr = V(28, 0, 0), .sl = V(-4, 0, 0),
                                        .sr = V(-18, 0, 0)},
                                       -0.4f};
        constexpr Key kWalk[] = {
            kWalkContactL,
            {0.25f, {.t = V(-2, 0, 0), .al = V(0, 0, -4), .ar = V(0, 0, 4), .ll = V(-6, 0, 0), .lr = V(10, 0, 0), .fl = V(14, 0, 0),
                     .fr = V(14, 0, 0), .sl = V(-6, 0, 0), .sr = V(-48, 0, 0)}, 0.5f},
            {0.5f, {.p = V(0, -5, 0), .t = V(-2, 8, 0), .h = V(0, -3, 0), .al = V(24, 0, -4), .ar = V(-24, 0, 4), .ll = V(-22, 0, 0),
                    .lr = V(28, 0, 0), .fl = V(28, 0, 0), .fr = V(10, 0, 0), .sl = V(-18, 0, 0), .sr = V(-4, 0, 0)}, -0.4f},
            {0.75f, {.t = V(-2, 0, 0), .al = V(0, 0, -4), .ar = V(0, 0, 4), .ll = V(10, 0, 0), .lr = V(-6, 0, 0), .fl = V(14, 0, 0),
                     .fr = V(14, 0, 0), .sl = V(-48, 0, 0), .sr = V(-6, 0, 0)}, 0.5f},
            {1.0f, kWalkContactL.a, -0.4f},
        };
        // The run: leant forward, elbows at a right angle, a high heel on the back swing, a flight phase.
        constexpr Key kRunContactL = {0.0f,
                                      {.p = V(0, 9, 0), .t = V(-14, -11, 0), .h = V(10, 4, 0), .al = V(-48, 0, -8), .ar = V(52, 0, 8),
                                       .ll = V(55, 0, 0), .lr = V(-35, 0, 0), .fl = V(80, 0, 0), .fr = V(85, 0, 0), .sl = V(-18, 0, 0),
                                       .sr = V(-45, 0, 0)},
                                      -0.6f};
        constexpr Key kRun[] = {
            kRunContactL,
            {0.25f, {.t = V(-14, 0, 0), .h = V(10, 0, 0), .al = V(0, 0, -8), .ar = V(0, 0, 8), .ll = V(8, 0, 0), .lr = V(28, 0, 0),
                     .fl = V(80, 0, 0), .fr = V(80, 0, 0), .sl = V(-22, 0, 0), .sr = V(-105, 0, 0)}, 1.2f},
            {0.5f, {.p = V(0, -9, 0), .t = V(-14, 11, 0), .h = V(10, -4, 0), .al = V(52, 0, -8), .ar = V(-48, 0, 8), .ll = V(-35, 0, 0),
                    .lr = V(55, 0, 0), .fl = V(85, 0, 0), .fr = V(80, 0, 0), .sl = V(-45, 0, 0), .sr = V(-18, 0, 0)}, -0.6f},
            {0.75f, {.t = V(-14, 0, 0), .h = V(10, 0, 0), .al = V(0, 0, -8), .ar = V(0, 0, 8), .ll = V(28, 0, 0), .lr = V(8, 0, 0),
                     .fl = V(80, 0, 0), .fr = V(80, 0, 0), .sl = V(-105, 0, 0), .sr = V(-22, 0, 0)}, 1.2f},
            {1.0f, kRunContactL.a, -0.6f},
        };
        constexpr Key kFall[] = {
            {0.0f, {.al = V(0, 0, -3), .ar = V(0, 0, 3)}, 0.0f},
            {0.3f, {.t = V(4, 0, 0), .h = V(-6, 0, 0), .al = V(20, 0, -70), .ar = V(20, 0, 70), .ll = V(35, 0, 0), .lr = V(-8, 0, 0),
                    .fl = V(25, 0, 0), .fr = V(25, 0, 0), .sl = V(-50, 0, 0), .sr = V(-25, 0, 0)}, 0.0f},
        };
        // The cast: the right hand drawn back, then thrust at the target with the arm straight; the left hand to the chest.
        constexpr Key kCast[] = {
            {0.0f, {}, 0.0f},
            {0.06f, {.t = V(2, 14, 0), .h = V(0, -8, 0), .al = V(20, 0, -10), .ar = V(-25, 0, 12), .fl = V(40, 0, 0), .fr = V(70, 0, 0)}, 0.2f},
            {0.15f, {.t = V(-7, -16, 0), .h = V(-4, 10, 0), .al = V(-20, 0, -14), .ar = V(92, 0, 0), .ll = V(12, 0, 0), .fl = V(45, 0, 0),
                     .fr = V(2, 0, 0), .sl = V(-12, 0, 0)}, -0.4f},
            {0.32f, {.t = V(-4, -9, 0), .h = V(-4, 6, 0), .al = V(-10, 0, -12), .ar = V(84, 0, 0), .ll = V(6, 0, 0), .fl = V(40, 0, 0),
                     .fr = V(8, 0, 0), .sl = V(-6, 0, 0)}, -0.2f},
            {0.45f, {}, 0.0f},
        };
        constexpr Key kHit[] = {
            {0.0f, {}, 0.0f},
            {0.08f, {.t = V(16, 0, 0), .h = V(14, 0, 6), .al = V(-12, 0, -25), .ar = V(-12, 0, 25), .fl = V(45, 0, 0), .fr = V(45, 0, 0),
                     .sl = V(-12, 0, 0), .sr = V(-12, 0, 0)}, -0.7f},
            {0.3f, {}, 0.0f},
        };
        // The death: the knees give, the body folds forward, then it falls on its back.
        constexpr Key kDie[] = {
            {0.0f, {}, 0.0f},
            {0.25f, {.p = V(-8, 0, 0), .t = V(-22, 0, 0), .h = V(-12, 0, 0), .al = V(30, 0, -20), .ar = V(30, 0, 20), .ll = V(32, 0, 0),
                     .lr = V(28, 0, 0), .fl = V(50, 0, 0), .fr = V(50, 0, 0), .sl = V(-60, 0, 0), .sr = V(-55, 0, 0)}, -3.0f},
            {0.7f, {.p = V(88, 0, 0), .t = V(4, 0, 0), .h = V(10, 20, 0), .al = V(0, 0, -80), .ar = V(0, 0, 80), .ll = V(-8, 0, 0),
                    .lr = V(14, 0, 0), .fl = V(20, 0, 0), .fr = V(35, 0, 0), .sl = V(-10, 0, 0), .sr = V(-40, 0, 0)}, -10.0f},
            {1.0f, {.p = V(90, 0, 0), .h = V(6, 25, 0), .al = V(0, 0, -85), .ar = V(0, 0, 85), .ll = V(-6, 0, 0), .lr = V(12, 0, 0),
                    .fl = V(10, 0, 0), .fr = V(25, 0, 0), .sl = V(-6, 0, 0), .sr = V(-35, 0, 0)}, -10.0f},
        };
        // The melee swing (a goblin's club): the club high behind the head, then down and across, the body following.
        constexpr Key kAttack[] = {
            {0.0f, {}, 0.0f},
            {0.16f, {.t = V(12, -24, 0), .h = V(-6, 10, 0), .al = V(25, 0, -25), .ar = V(165, 0, 14), .ll = V(-6, 0, 0), .lr = V(10, 0, 0),
                     .fl = V(30, 0, 0), .fr = V(70, 0, 0), .sr = V(-14, 0, 0)}, 0.4f},
            {0.27f, {.t = V(-26, 22, 0), .h = V(14, -8, 0), .al = V(-25, 0, -12), .ar = V(40, 0, -12), .ll = V(26, 0, 0), .lr = V(-14, 0, 0),
                     .fl = V(20, 0, 0), .fr = V(6, 0, 0), .sl = V(-22, 0, 0), .sr = V(-10, 0, 0)}, -1.2f},
            {0.5f, {}, 0.0f},
        };
        constexpr Key kFlinch[] = {
            {0.0f, {}, 0.0f},
            {0.07f, {.p = V(8, 0, 0), .t = V(28, 0, 8), .h = V(22, 12, 10), .al = V(-30, 0, -45), .ar = V(-30, 0, 45), .ll = V(22, 0, 0),
                     .lr = V(-6, 0, 0), .fl = V(60, 0, 0), .fr = V(60, 0, 0), .sl = V(-30, 0, 0)}, -1.0f},
            {0.18f, {.p = V(4, 0, 0), .t = V(14, 0, -4), .h = V(10, -6, -4), .al = V(-10, 0, -20), .ar = V(-10, 0, 20), .ll = V(8, 0, 0),
                     .fl = V(30, 0, 0), .fr = V(30, 0, 0), .sl = V(-12, 0, 0)}, -0.5f},
            {0.35f, {}, 0.0f},
        };
        constexpr Key kSlamRaise[] = {
            {0.0f, {.t = V(14, 0, 0), .h = V(-8, 0, 0), .al = V(168, 0, 12), .ar = V(168, 0, -12), .ll = V(-8, 0, 0), .lr = V(8, 0, 0),
                    .fl = V(30, 0, 0), .fr = V(30, 0, 0)}, 0.6f},
            {0.4f, {.t = V(18, 0, 0), .h = V(-12, 0, 0), .al = V(175, 0, 8), .ar = V(175, 0, -8), .ll = V(-8, 0, 0), .lr = V(8, 0, 0),
                    .fl = V(20, 0, 0), .fr = V(20, 0, 0)}, 0.9f},
        };
        constexpr Key kSlamStrike[] = {
            {0.0f, {.p = V(-10, 0, 0), .t = V(-30, 0, 0), .h = V(20, 0, 0), .al = V(30, 0, -10), .ar = V(30, 0, 10), .ll = V(45, 0, -8),
                    .lr = V(45, 0, 8), .sl = V(-55, 0, 0), .sr = V(-55, 0, 0)}, -2.4f},
            {0.4f, {.p = V(-8, 0, 0), .t = V(-24, 0, 0), .h = V(16, 0, 0), .al = V(24, 0, -10), .ar = V(24, 0, 10), .ll = V(36, 0, -8),
                    .lr = V(36, 0, 8), .fl = V(10, 0, 0), .fr = V(10, 0, 0), .sl = V(-45, 0, 0), .sr = V(-45, 0, 0)}, -1.9f},
        };
        constexpr Key kChargeCrouch[] = {
            {0.0f, {.p = V(-6, 0, 0), .t = V(-32, 0, 0), .h = V(26, 0, 0), .al = V(-45, 0, -12), .ar = V(-45, 0, 12), .ll = V(50, 0, 0),
                    .lr = V(6, 0, 0), .fl = V(20, 0, 0), .fr = V(20, 0, 0), .sl = V(-75, 0, 0), .sr = V(-60, 0, 0)}, -2.8f},
            {0.25f, {.p = V(-6, 0, 0), .t = V(-36, 0, 0), .h = V(30, 0, 0), .al = V(-55, 0, -14), .ar = V(-55, 0, 14), .ll = V(54, 0, 0),
                     .lr = V(6, 0, 0), .fl = V(25, 0, 0), .fr = V(25, 0, 0), .sl = V(-80, 0, 0), .sr = V(-64, 0, 0)}, -3.1f},
        };
        constexpr Key kChargeRun[] = {
            {0.0f, {.p = V(-10, 0, 0), .t = V(-38, 0, 0), .h = V(32, 0, 0), .al = V(-60, 0, -18), .ar = V(-60, 0, 18), .fl = V(30, 0, 0),
                    .fr = V(30, 0, 0)}, -0.5f},
            {0.3f, {.p = V(-10, 0, 0), .t = V(-38, 0, 0), .h = V(32, 0, 0), .al = V(-60, 0, -18), .ar = V(-60, 0, 18), .fl = V(30, 0, 0),
                    .fr = V(30, 0, 0)}, -0.5f},
        };

        // The crawl: one arm reaches ahead while the other pulls back under the body, the legs kick twice a cycle. The
        // pelvis turns the body face down; the lift brings it up to the surface that the feet hang 1.3 m under.
        constexpr Key kSwim[] = {
            {0.0f, {.p = V(-74, 8, 0), .t = V(-4, 0, 8), .h = V(48, 0, 0), .al = V(172, 0, -8), .ar = V(20, 0, 10), .ll = V(14, 0, 0), .lr = V(-12, 0, 0),
                    .fl = V(6, 0, 0), .fr = V(40, 0, 0), .sl = V(-8, 0, 0), .sr = V(-20, 0, 0)}, 5.0f},
            {0.25f, {.p = V(-74, 0, 0), .t = V(-4, 0, 0), .h = V(48, 0, 0), .al = V(95, 0, -10), .ar = V(75, 0, 38), .ll = V(-12, 0, 0), .lr = V(14, 0, 0),
                     .fl = V(30, 0, 0), .fr = V(60, 0, 0), .sl = V(-20, 0, 0), .sr = V(-8, 0, 0)}, 5.4f},
            {0.5f, {.p = V(-74, -8, 0), .t = V(-4, 0, -8), .h = V(48, 0, 0), .al = V(20, 0, -10), .ar = V(172, 0, 8), .ll = V(14, 0, 0), .lr = V(-12, 0, 0),
                    .fl = V(40, 0, 0), .fr = V(6, 0, 0), .sl = V(-8, 0, 0), .sr = V(-20, 0, 0)}, 5.0f},
            {0.75f, {.p = V(-74, 0, 0), .t = V(-4, 0, 0), .h = V(48, 0, 0), .al = V(75, 0, -38), .ar = V(95, 0, 10), .ll = V(-12, 0, 0), .lr = V(14, 0, 0),
                     .fl = V(60, 0, 0), .fr = V(30, 0, 0), .sl = V(-20, 0, 0), .sr = V(-8, 0, 0)}, 5.4f},
            {1.0f, {.p = V(-74, 8, 0), .t = V(-4, 0, 8), .h = V(48, 0, 0), .al = V(172, 0, -8), .ar = V(20, 0, 10), .ll = V(14, 0, 0), .lr = V(-12, 0, 0),
                    .fl = V(6, 0, 0), .fr = V(40, 0, 0), .sl = V(-8, 0, 0), .sr = V(-20, 0, 0)}, 5.0f},
        };
        constexpr Key kTread[] = {
            {0.0f, {.p = V(-8, 0, 0), .al = V(35, 0, -60), .ar = V(35, 0, 60), .ll = V(30, 0, -6), .lr = V(-6, 0, 6), .fl = V(25, 0, 0), .fr = V(25, 0, 0),
                    .sl = V(-40, 0, 0), .sr = V(-20, 0, 0)}, 0.0f},
            {0.8f, {.p = V(-8, 0, 0), .al = V(50, 0, -25), .ar = V(50, 0, 25), .ll = V(-6, 0, -6), .lr = V(30, 0, 6), .fl = V(45, 0, 0), .fr = V(45, 0, 0),
                    .sl = V(-20, 0, 0), .sr = V(-40, 0, 0)}, 0.6f},
            {1.6f, {.p = V(-8, 0, 0), .al = V(35, 0, -60), .ar = V(35, 0, 60), .ll = V(30, 0, -6), .lr = V(-6, 0, 6), .fl = V(25, 0, 0), .fr = V(25, 0, 0),
                    .sl = V(-40, 0, 0), .sr = V(-20, 0, 0)}, 0.0f},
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
            {1.0f, true, kSwim},
            {1.6f, true, kTread},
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

        BoneDesc B(int8_t parent, glm::vec3 pivot, glm::ivec3 lo, glm::ivec3 hi, glm::vec3 rest = glm::vec3(0.0f)) {
            return BoneDesc{parent, pivot, lo, hi, rest};
        }

        // The upper body: the layers of a cast and a swing (the legs keep walking under them).
        constexpr int kUpper[] = {T, H, AL, AR, FL, FR};
        constexpr int kAbove[] = {P, T, H, AL, AR, FL, FR};
        // A hit moves the knees too.
        constexpr int kHitBones[] = {P, T, H, AL, AR, FL, FR, LL, LR, SL, SR};
        constexpr int kBody[] = {P, T, H, AL, AR, LL, LR, FL, FR, SL, SR};
    }

    RigDesc HumanRig() {
        RigDesc r;
        r.bones[P] = B(-1, {0, 12, 0}, {-4, 0, -2}, {4, 3, 2});
        r.bones[T] = B(P, {0, 3, 0}, {-4, 0, -3}, {4, 8, 2});
        r.bones[H] = B(T, {0, 8, 0}, {-3, 0, -4}, {3, 6, 3});
        r.bones[AL] = B(T, {-5, 7.5f, 0}, {-2, -5, -2}, {2, 1, 2});   // a round shoulder over a 3-voxel arm
        r.bones[AR] = B(T, {5, 7.5f, 0}, {-2, -5, -2}, {2, 1, 2});
        r.bones[LL] = B(P, {-2, 0, 0}, {-2, -6, -2}, {2, 0, 2});
        r.bones[LR] = B(P, {2, 0, 0}, {-2, -6, -2}, {2, 0, 2});
        r.bones[FL] = B(AL, {0, -5, 0}, {-2, -5, -2}, {2, 0, 2}, {6, 0, 0});
        r.bones[FR] = B(AR, {0, -5, 0}, {-2, -5, -2}, {2, 0, 2}, {6, 0, 0});
        r.bones[SL] = B(LL, {0, -6, 0}, {-2, -6, -3}, {2, 0, 2});
        r.bones[SR] = B(LR, {0, -6, 0}, {-2, -6, -3}, {2, 0, 2});
        r.bones[C] = B(T, {0, 8, 2}, {-4, -14, 0}, {4, 0, 1});
        r.height = 29.0f;
        r.stride = 1.4f;
        return r;
    }

    RigDesc GoblinRig() {
        RigDesc r;
        r.bones[P] = B(-1, {0, 6, 0}, {-3, 0, -2}, {3, 2, 2});
        r.bones[T] = B(P, {0, 2, 0}, {-3, 0, -2}, {3, 5, 3}, {-24, 0, 0});           // the hunch
        r.bones[H] = B(T, {0, 5, -1}, {-5, 0, -5}, {5, 6, 3}, {20, 0, 0});           // the head up again
        r.bones[AL] = B(T, {-4, 4.5f, 0}, {-1, -5, -1}, {1, 0, 1}, {20, 0, -6});     // long arms hanging forward
        r.bones[AR] = B(T, {4, 4.5f, 0}, {-1, -5, -1}, {1, 0, 1}, {20, 0, 6});
        r.bones[LL] = B(P, {-1.5f, 0, 0}, {-1, -3, -1}, {1, 0, 1}, {18, 0, 0});      // bent knees
        r.bones[LR] = B(P, {1.5f, 0, 0}, {-1, -3, -1}, {1, 0, 1}, {18, 0, 0});
        r.bones[FL] = B(AL, {0, -5, 0}, {-2, -5, -2}, {2, 0, 2}, {16, 0, 0});   // big hands
        r.bones[FR] = B(AR, {0, -5, 0}, {-2, -5, -2}, {2, 0, 2}, {16, 0, 0});
        r.bones[SL] = B(LL, {0, -3, 0}, {-1, -3, -2}, {1, 0, 1}, {-26, 0, 0});
        r.bones[SR] = B(LR, {0, -3, 0}, {-1, -3, -2}, {1, 0, 1}, {-26, 0, 0});
        r.bones[C] = B(T, {0, 5, 3}, {-3, -6, 0}, {3, 0, 1});
        r.height = 19.0f;
        r.stride = 0.9f;
        return r;
    }

    glm::quat RestRotation(const RigDesc& rig, int bone) { return FromEuler(rig.bones[static_cast<size_t>(bone)].rest); }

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
        for (int k = 0; k < kBoneCount; ++k) p.local[k] = FromEuler(glm::mix(a.a[k], b.a[k], w));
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

    float CapeTarget(float speed, float air, float walkPhase) {
        // At rest the cape hangs a little off the back; speed lifts it back (up to 70 degrees at a run), the air more;
        // a walk makes it flap twice per cycle.
        const float lifted = std::min(70.0f, 4.0f + 10.0f * std::max(0.0f, speed));
        const float flap = 4.0f * std::min(1.0f, std::max(0.0f, speed) / 2.0f) * std::sin(walkPhase * 4.0f * 3.14159265f);
        return -(lifted + 30.0f * std::clamp(air, 0.0f, 1.0f)) + flap;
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
            a.speed = std::max(0.0f, in.speed);   // a figure first seen moving is no start: no lean jolt
            a.cape = CapeTarget(a.speed, in.onGround ? 0.0f : 1.0f, 0.0f);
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
            a.speed = 0.0f;
            a.accel = 0.0f;
            Pose dead = EvaluateClip(Clip::Die, a.deadAge);
            a.cape = -6.0f;   // the cape lies along the back
            a.capeRate = 0.0f;
            dead.local[C] = FromEuler(glm::vec3(a.cape, 0.0f, 0.0f));
            return dead;
        }

        const float before = a.speed;
        a.speed += (std::max(0.0f, in.speed) - a.speed) * std::min(1.0f, dt * 10.0f);
        if (dt > 0.0f) a.accel += ((a.speed - before) / dt - a.accel) * std::min(1.0f, dt * 6.0f);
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
        // The lean: into a start, back against a stop (at most 10 degrees), on the ground only.
        const float lean = std::clamp(-a.accel * 1.6f, -10.0f, 10.0f) * (1.0f - a.air);
        pose.local[T] = FromEuler(glm::vec3(lean, 0.0f, 0.0f)) * pose.local[T];
        // The swim: upright at rest, level with the speed.
        a.swim = std::clamp(a.swim + (in.swimming ? dt : -dt) / 0.25f, 0.0f, 1.0f);
        a.stroke = std::fmod(a.stroke + (0.3f + 0.25f * a.speed) * dt, 1.0f);
        if (a.swim > 0.0f) {
            const float level = std::clamp((a.speed - 0.3f) / 1.4f, 0.0f, 1.0f);
            pose = Blend(pose, Blend(EvaluateClip(Clip::Tread, a.time), EvaluateClip(Clip::Swim, a.stroke), level), a.swim);
        }

        // A layer at weight 0 is not evaluated (most frames).
        if (const float w = LayerWeight(a.castAge, ClipLength(Clip::Cast)); w > 0.0f) Overlay(pose, EvaluateClip(Clip::Cast, a.castAge), w, kUpper);
        if (const float w = LayerWeight(a.attackAge, ClipLength(Clip::Attack)); w > 0.0f) Overlay(pose, EvaluateClip(Clip::Attack, a.attackAge), w, kUpper);
        // A held action pose: blended in over 0.12 s; the pose it replaced blends out over the same time.
        if (in.special != a.special) {
            a.lastSpecial = a.special;
            a.special = in.special;
            a.specialAge = 0.0f;
        }
        a.specialAge += dt;
        const float blend = std::min(1.0f, a.specialAge / 0.12f);
        const auto bonesOf = [](Special s) { return s == Special::ChargeRun ? std::span<const int>(kAbove) : std::span<const int>(kBody); };
        if (a.lastSpecial != Special::None && blend < 1.0f)
            Overlay(pose, EvaluateClip(ClipOf(a.lastSpecial), a.time), 1.0f - blend, bonesOf(a.lastSpecial));
        if (a.special != Special::None) Overlay(pose, EvaluateClip(ClipOf(a.special), a.specialAge), blend, bonesOf(a.special));
        const Clip hit = in.flinch ? Clip::Flinch : Clip::Hit;
        if (const float w = LayerWeight(a.hitAge, ClipLength(hit)); w > 0.0f) Overlay(pose, EvaluateClip(hit, a.hitAge), w, kHitBones);

        // The cape: a damped spring after its target, in steps of at most 1/60 s (stable at any frame rate).
        const float target = CapeTarget(a.speed, a.air, a.walkPhase);
        for (float left = dt; left > 0.0f;) {
            const float h = std::min(left, 1.0f / 60.0f);
            a.capeRate += ((target - a.cape) * 90.0f - a.capeRate * 11.0f) * h;
            a.cape += a.capeRate * h;
            left -= h;
        }
        a.cape = std::clamp(a.cape, -100.0f, 20.0f);
        pose.local[C] = FromEuler(glm::vec3(a.cape, 0.0f, 0.0f));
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
            const glm::quat local = d.rest == glm::vec3(0.0f) ? pose.local[b] : FromEuler(d.rest) * pose.local[b];
            if (d.parent < 0) {
                origin[b] = feet + root * ((d.pivot + glm::vec3(0.0f, pose.lift * liftScale, 0.0f)) * voxelSize);
                rotation[b] = root * local;
            } else {
                origin[b] = origin[d.parent] + rotation[d.parent] * (d.pivot * voxelSize);
                rotation[b] = rotation[d.parent] * local;
            }
            out[b].position = origin[b] + rotation[b] * (glm::vec3(d.boxMin) * voxelSize);
            out[b].rotation = rotation[b];
            out[b].scale = voxelSize;
        }
        return out;
    }
}

namespace vortex::scene {

    MergedPart MergeChildPart(const RigDesc& rig, int parent, const voxel::VoxelVolume& parentVolume, int child,
                              const voxel::VoxelVolume& childVolume) {
        const BoneDesc& p = rig.bones[static_cast<size_t>(parent)];
        const BoneDesc& c = rig.bones[static_cast<size_t>(child)];
        const glm::quat rest = RestRotation(rig, child);
        const glm::quat back = glm::inverse(rest);
        // The child's box corners in the parent's voxels: the new box holds them and the parent's box.
        glm::vec3 lo = glm::vec3(p.boxMin), hi = glm::vec3(p.boxMax);
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 corner((i & 1) ? c.boxMax.x : c.boxMin.x, (i & 2) ? c.boxMax.y : c.boxMin.y, (i & 4) ? c.boxMax.z : c.boxMin.z);
            const glm::vec3 at = glm::vec3(c.pivot) + rest * corner;
            lo = glm::min(lo, at);
            hi = glm::max(hi, at);
        }
        MergedPart out;
        out.boxMin = glm::ivec3(glm::floor(lo));
        const glm::ivec3 boxMax = glm::ivec3(glm::ceil(hi));
        out.volume = voxel::VoxelVolume(boxMax - out.boxMin);
        const glm::ivec3 size = out.volume.Size();
        for (int z = 0; z < size.z; ++z)
            for (int y = 0; y < size.y; ++y)
                for (int x = 0; x < size.x; ++x) {
                    const glm::ivec3 at = glm::ivec3(x, y, z) + out.boxMin;   // in the parent's voxels
                    uint8_t id = parentVolume.Get(at - p.boxMin);
                    if (id == 0) {
                        const glm::vec3 local = back * (glm::vec3(at) + 0.5f - glm::vec3(c.pivot));
                        id = childVolume.Get(glm::ivec3(glm::floor(local)) - c.boxMin);
                    }
                    if (id != 0) out.volume.Set(x, y, z, id);
                }
        return out;
    }

    bool FarDetail(bool wasFar, float distance, float farDistance) {
        if (farDistance < 0.0f) return false;
        if (farDistance == 0.0f) return true;
        if (distance > farDistance + 1.0f) return true;
        if (distance < farDistance - 1.0f) return false;
        return wasFar;
    }
}

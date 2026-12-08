// engine/docs/design/characters.md "The rig" ([chr-1], [chr-5]): the rigid-part rig's clips, the animator's blending by speed and
// state, and the bones' world transforms. GPU-free.

#include <gtest/gtest.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>

import vortex.math;
import vortex.scene;

using namespace vortex;

namespace {
    float AngleBetween(const glm::quat& a, const glm::quat& b) {
        const float d = std::min(1.0f, std::abs(glm::dot(a, b)));
        return 2.0f * std::acos(d);
    }
    constexpr int kLegL = static_cast<int>(scene::Bone::LegL);
    constexpr int kArmR = static_cast<int>(scene::Bone::ArmR);
    constexpr int kPelvis = static_cast<int>(scene::Bone::Pelvis);
    constexpr int kHead = static_cast<int>(scene::Bone::Head);
    constexpr int kTorso = static_cast<int>(scene::Bone::Torso);
    constexpr int kShinL = static_cast<int>(scene::Bone::ShinL);
    constexpr int kForearmR = static_cast<int>(scene::Bone::ForearmR);
    constexpr int kCape = static_cast<int>(scene::Bone::Cape);
    const glm::quat kIdentity(1.0f, 0.0f, 0.0f, 0.0f);
}

TEST(Rig, AtRestTheHumanStandsOnItsFeetAndIsItsHeightTall) {
    const scene::RigDesc rig = scene::HumanRig();
    scene::Pose rest;
    const float vs = 1.0f / 16.0f;
    const auto t = scene::BoneTransforms(rig, rest, glm::vec3(10.0f, 2.0f, -3.0f), 0.0f, vs);
    // The shins' boxes reach the feet; the head's box reaches the height.
    EXPECT_NEAR(t[kShinL].position.y, 2.0f, 1e-5f);
    const scene::BoneDesc& head = rig.bones[kHead];
    EXPECT_NEAR(t[kHead].position.y + static_cast<float>(head.boxMax.y - head.boxMin.y) * vs, 2.0f + rig.height * vs, 1e-5f);
    for (const math::Transform& b : t) EXPECT_FLOAT_EQ(b.scale, vs);
}

TEST(Rig, YawTurnsTheWholeFigureAboutTheFeet) {
    const scene::RigDesc rig = scene::GoblinRig();
    scene::Pose rest;
    const glm::vec3 feet(1.0f, 0.0f, 1.0f);
    const auto a = scene::BoneTransforms(rig, rest, feet, 0.0f, 0.1f);
    const auto b = scene::BoneTransforms(rig, rest, feet, glm::half_pi<float>(), 0.1f);
    const glm::quat turn = glm::angleAxis(glm::half_pi<float>(), glm::vec3(0, 1, 0));
    for (int k = 0; k < scene::kBoneCount; ++k) {
        const glm::vec3 expected = feet + turn * (a[k].position - feet);
        EXPECT_NEAR(glm::length(b[k].position - expected), 0.0f, 1e-4f) << k;
    }
}

TEST(Rig, LoopingClipsWrapAndSingleClipsHoldTheirLastKey) {
    for (int c = 0; c < scene::kClipCount; ++c) {
        const scene::Clip clip = static_cast<scene::Clip>(c);
        const float len = scene::ClipLength(clip);
        const scene::Pose a = scene::EvaluateClip(clip, 0.0f);
        const scene::Pose end = scene::EvaluateClip(clip, len);
        const scene::Pose later = scene::EvaluateClip(clip, len * 3.25f);
        if (scene::ClipLoops(clip)) {
            const scene::Pose quarter = scene::EvaluateClip(clip, len * 0.25f);
            for (int k = 0; k < scene::kBoneCount; ++k) {
                EXPECT_LT(AngleBetween(a.local[k], end.local[k]), 2e-3f) << c;
                EXPECT_LT(AngleBetween(quarter.local[k], later.local[k]), 2e-3f) << c;
            }
        } else {
            for (int k = 0; k < scene::kBoneCount; ++k) EXPECT_LT(AngleBetween(end.local[k], later.local[k]), 2e-3f) << c;
        }
    }
}

TEST(Rig, SpeedBlendsIdleIntoWalkAndTheLegsSwingWithTheDistance) {
    const scene::RigDesc rig = scene::HumanRig();
    scene::Animator still, walker;
    scene::Pose standing, walking;
    float swing = 0.0f;
    for (int i = 0; i < 120; ++i) {
        standing = scene::Animate(still, {.speed = 0.0f}, 1.0f / 60.0f, rig);
        walking = scene::Animate(walker, {.speed = 3.0f}, 1.0f / 60.0f, rig);
        swing = std::max(swing, AngleBetween(walking.local[kLegL], glm::quat(1, 0, 0, 0)));
    }
    EXPECT_LT(AngleBetween(standing.local[kLegL], glm::quat(1, 0, 0, 0)), 0.01f);
    EXPECT_GT(swing, glm::radians(25.0f));
    // 2 s at 3 m/s with a 1.4 m stride: the phase moved about 4.3 cycles (it wraps in 0..1).
    EXPECT_GE(walker.walkPhase, 0.0f);
    EXPECT_LT(walker.walkPhase, 1.0f);
}

TEST(Rig, ACastRaisesTheRightArmThenLetsItDown) {
    const scene::RigDesc rig = scene::HumanRig();
    scene::Animator a;
    scene::Animate(a, {}, 1.0f / 60.0f, rig);
    const scene::Pose up = [&] {
        scene::Pose p;
        for (int i = 0; i < 9; ++i) p = scene::Animate(a, {.castSeq = 1}, 1.0f / 60.0f, rig);
        return p;
    }();
    EXPECT_GT(AngleBetween(up.local[kArmR], glm::quat(1, 0, 0, 0)), glm::radians(60.0f));
    scene::Pose after;
    for (int i = 0; i < 60; ++i) after = scene::Animate(a, {.castSeq = 1}, 1.0f / 60.0f, rig);
    EXPECT_LT(AngleBetween(after.local[kArmR], glm::quat(1, 0, 0, 0)), glm::radians(10.0f));
}

TEST(Rig, ADeadFigureFallsOverAndAFigureFirstSeenDeadLiesAtOnce) {
    const scene::RigDesc rig = scene::HumanRig();
    scene::Animator a;
    scene::Animate(a, {}, 1.0f / 60.0f, rig);
    scene::Pose p;
    for (int i = 0; i < 90; ++i) p = scene::Animate(a, {.dead = true}, 1.0f / 60.0f, rig);
    EXPECT_GT(AngleBetween(p.local[kPelvis], glm::quat(1, 0, 0, 0)), glm::radians(80.0f));
    EXPECT_LT(p.lift, -5.0f);
    scene::Animator b;
    const scene::Pose first = scene::Animate(b, {.dead = true}, 1.0f / 60.0f, rig);
    EXPECT_GT(AngleBetween(first.local[kPelvis], glm::quat(1, 0, 0, 0)), glm::radians(80.0f));
}

TEST(Rig, CountersSeenFirstPlayNothing) {
    const scene::RigDesc rig = scene::GoblinRig();
    scene::Animator a;
    const scene::Pose p = scene::Animate(a, {.castSeq = 7, .hitSeq = 3, .attackSeq = 9}, 1.0f / 60.0f, rig);
    EXPECT_LT(AngleBetween(p.local[kArmR], glm::quat(1, 0, 0, 0)), glm::radians(10.0f));
}

TEST(Rig, ASpecialPoseBlendsInIsHeldAndBlendsOut) {
    // [chr-4] A slam's wind-up raises both arms over the head and holds them; the flinch replaces the hit clip.
    const scene::RigDesc rig = scene::GoblinRig();
    scene::Animator a;
    scene::AnimInput in;
    scene::Animate(a, in, 1.0f / 60.0f, rig);
    in.special = scene::Special::SlamRaise;
    const scene::Pose start = scene::Animate(a, in, 1.0f / 60.0f, rig);
    scene::Pose held;
    for (int i = 0; i < 60; ++i) held = scene::Animate(a, in, 1.0f / 60.0f, rig);
    EXPECT_LT(AngleBetween(start.local[kArmR], glm::quat(1, 0, 0, 0)), glm::radians(40.0f));   // 1/60 s into a 0.12 s blend
    EXPECT_GT(AngleBetween(held.local[kArmR], glm::quat(1, 0, 0, 0)), glm::radians(150.0f));   // over the head after 1 s
    in.special = scene::Special::None;
    scene::Pose after;
    for (int i = 0; i < 30; ++i) after = scene::Animate(a, in, 1.0f / 60.0f, rig);
    EXPECT_LT(AngleBetween(after.local[kArmR], glm::quat(1, 0, 0, 0)), glm::radians(15.0f));
    // A flinch bends the head back further than a hit.
    scene::Animator h, f;
    scene::Animate(h, {}, 1.0f / 60.0f, rig);
    scene::Animate(f, {}, 1.0f / 60.0f, rig);
    const scene::Pose hit = scene::Animate(h, {.hitSeq = 1}, 0.07f, rig);
    const scene::Pose flinch = scene::Animate(f, {.hitSeq = 1, .flinch = true}, 0.07f, rig);
    EXPECT_GT(AngleBetween(flinch.local[kHead], glm::quat(1, 0, 0, 0)), AngleBetween(hit.local[kHead], glm::quat(1, 0, 0, 0)));
}

// [chr-5] The 12 bones: forearms, shins and the cape after the first 7, every parent before its children.
TEST(Rig, EveryParentComesBeforeItsChildAndEveryBoxHasVoxels) {
    for (const scene::RigDesc& rig : {scene::HumanRig(), scene::GoblinRig()}) {
        EXPECT_LT(rig.bones[0].parent, 0);
        for (int b = 1; b < scene::kBoneCount; ++b) {
            EXPECT_GE(rig.bones[b].parent, 0) << b;
            EXPECT_LT(rig.bones[b].parent, b) << b;
            EXPECT_TRUE(glm::all(glm::greaterThan(rig.bones[b].boxMax, rig.bones[b].boxMin))) << b;
        }
    }
    const scene::RigDesc h = scene::HumanRig();
    EXPECT_EQ(h.bones[static_cast<int>(scene::Bone::ForearmL)].parent, static_cast<int>(scene::Bone::ArmL));
    EXPECT_EQ(h.bones[kShinL].parent, kLegL);
    EXPECT_EQ(h.bones[kCape].parent, kTorso);
}

TEST(Rig, TheGoblinHunchesItsHeadForwardOfItsFeetAndItsArmsHangLow) {
    const scene::RigDesc rig = scene::GoblinRig();
    const float vs = 1.0f / 16.0f;
    const auto t = scene::BoneTransforms(rig, scene::Pose{}, glm::vec3(0.0f), 0.0f, vs);
    // The head's pivot (the neck) is in front of the feet (-z is forward) and below the unhunched height.
    const glm::vec3 neck = t[kHead].position - t[kHead].rotation * (glm::vec3(rig.bones[kHead].boxMin) * vs);
    EXPECT_LT(neck.z, -0.1f);
    EXPECT_LT(neck.y, (rig.bones[0].pivot.y + 2.0f + 5.0f) * vs);
    // The hand (the forearm's far end) hangs below the hips: long arms.
    const glm::vec3 hand = t[kForearmR].position - t[kForearmR].rotation * (glm::vec3(rig.bones[kForearmR].boxMin) * vs) +
                           t[kForearmR].rotation * glm::vec3(0.0f, -5.0f * vs, 0.0f);
    EXPECT_LT(hand.y, rig.bones[0].pivot.y * vs);
    // The bent knees still put the feet on the ground (within a voxel).
    EXPECT_NEAR(t[kShinL].position.y, 0.0f, vs);
}

TEST(Rig, TheWalkBendsTheKneeOfTheSwingingLegAndTheRunBendsItMore) {
    const scene::RigDesc rig = scene::HumanRig();
    scene::Animator walker, runner;
    float walkKnee = 0.0f, runKnee = 0.0f;
    for (int i = 0; i < 180; ++i) {
        const scene::Pose w = scene::Animate(walker, {.speed = 2.5f}, 1.0f / 60.0f, rig);
        const scene::Pose r = scene::Animate(runner, {.speed = 7.0f}, 1.0f / 60.0f, rig);
        if (i < 60) continue;
        walkKnee = std::max(walkKnee, AngleBetween(w.local[kShinL], kIdentity));
        runKnee = std::max(runKnee, AngleBetween(r.local[kShinL], kIdentity));
    }
    EXPECT_GT(walkKnee, glm::radians(35.0f));
    EXPECT_GT(runKnee, glm::radians(80.0f));
}

TEST(Rig, TheCapeLiftsWithSpeedSettlesAtRestAndDoesNotDependOnTheFrameRate) {
    const scene::RigDesc rig = scene::HumanRig();
    EXPECT_LT(scene::CapeTarget(6.0f, 0.0f, 0.0f), scene::CapeTarget(0.0f, 0.0f, 0.0f) - 40.0f);
    EXPECT_LT(scene::CapeTarget(0.0f, 1.0f, 0.0f), scene::CapeTarget(0.0f, 0.0f, 0.0f) - 20.0f);
    const auto run = [&](float dt) {
        scene::Animator a;
        float lowest = 0.0f;
        for (float t = 0.0f; t < 2.0f; t += dt) {
            scene::Animate(a, {.speed = 6.0f}, dt, rig);
            lowest = std::min(lowest, a.cape);
        }
        const float running = a.cape;
        for (float t = 0.0f; t < 2.0f; t += dt) scene::Animate(a, {.speed = 0.0f}, dt, rig);
        return std::array<float, 3>{running, a.cape, lowest};
    };
    const auto fast = run(1.0f / 144.0f), slow = run(1.0f / 20.0f);
    EXPECT_LT(fast[0], -50.0f);                                     // lifted back at a run
    EXPECT_NEAR(fast[1], scene::CapeTarget(0.0f, 0.0f, 0.0f), 2.0f);   // hangs again 2 s after the stop
    EXPECT_GT(fast[2], -100.0f);                                    // no wild overshoot
    EXPECT_NEAR(fast[0], slow[0], 8.0f);
    EXPECT_NEAR(fast[1], slow[1], 2.0f);
    // The pose carries the cape's angle.
    scene::Animator a;
    scene::Pose p;
    for (int i = 0; i < 120; ++i) p = scene::Animate(a, {.speed = 6.0f}, 1.0f / 60.0f, rig);
    EXPECT_GT(AngleBetween(p.local[kCape], kIdentity), glm::radians(40.0f));
}

TEST(Rig, TheBodyLeansIntoAStart) {
    const scene::RigDesc rig = scene::HumanRig();
    scene::Animator a;
    for (int i = 0; i < 60; ++i) scene::Animate(a, {.speed = 0.0f}, 1.0f / 60.0f, rig);
    // Torso forward is a negative rotation about x: its up axis tips to -z.
    scene::Pose p;
    for (int i = 0; i < 6; ++i) p = scene::Animate(a, {.speed = 4.0f}, 1.0f / 60.0f, rig);
    const glm::vec3 up = p.local[kTorso] * glm::vec3(0.0f, 1.0f, 0.0f);
    EXPECT_LT(up.z, -0.1f);
    EXPECT_GT(a.accel, 5.0f);
}

TEST(Rig, AGoblinSwingRaisesTheClubOverTheHeadThenBringsItDown) {
    const scene::RigDesc rig = scene::GoblinRig();
    scene::Animator a;
    scene::Animate(a, {}, 1.0f / 60.0f, rig);
    scene::Pose raised, struck;
    for (float t = 0.0f; t < 0.27f; t += 1.0f / 120.0f) {
        const scene::Pose p = scene::Animate(a, {.attackSeq = 1}, 1.0f / 120.0f, rig);
        if (a.attackAge <= 0.165f) raised = p;
        struck = p;
    }
    EXPECT_GT(AngleBetween(raised.local[kArmR], kIdentity), glm::radians(140.0f));
    EXPECT_LT(AngleBetween(struck.local[kArmR], kIdentity), glm::radians(70.0f));
    // A hit bends the knees too.
    scene::Animator h;
    scene::Animate(h, {}, 1.0f / 60.0f, rig);
    const scene::Pose hit = scene::Animate(h, {.hitSeq = 1}, 0.08f, rig);
    EXPECT_GT(AngleBetween(hit.local[kShinL], kIdentity), glm::radians(5.0f));
}

TEST(Rig, AFigureFirstSeenMovingDoesNotLeanAsIfItStarted) {
    // A goblin's figure made again when it comes back into view is already running: no start, no lean.
    const scene::RigDesc rig = scene::GoblinRig();
    scene::Animator a;
    scene::Animate(a, {.speed = 4.0f}, 1.0f / 60.0f, rig);
    for (int i = 0; i < 5; ++i) scene::Animate(a, {.speed = 4.0f}, 1.0f / 60.0f, rig);
    EXPECT_LT(std::abs(a.accel), 0.5f);
}

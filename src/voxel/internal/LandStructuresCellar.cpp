module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The ruin's cellar (engine/docs/design/structures.md "The ruin's cellar", [site-2]): the strong room under a fallen
// house. An open stair of stone goes down from the ground beside the ruin to a room of 9 x 10 m with a vault behind its
// back wall. Walls, floor and roof have a bedrock core between granite faces, as the shrine's have. Its frame: u to the
// stair's top, v to its left, turned in quarter turns; the lot's middle is the site's place. The records and RuinCellarOf
// come from the same numbers.

namespace vortex::voxel {

    namespace {
        constexpr float kRoomU = -4.75f;                        // the room's reference point on the lot's u axis
        constexpr float kBack = -4.0f, kFront = 5.0f;           // the room along u, from its reference point
        constexpr float kSide = 5.0f, kHigh = 4.0f;             // its half width and its clear height
        constexpr float kShell = 1.0f;                          // a wall: 0.25 m granite, 0.5 m bedrock, 0.25 m granite
        constexpr float kCover = 0.5f;                          // the earth over the roof at the lowest ground
        constexpr float kVaultDeep = 3.0f, kVaultHalf = 1.5f, kVaultHigh = 3.0f;
        constexpr float kDoorHalf = 1.0f, kDoorHigh = 2.5f;
        constexpr float kStairHalf = 1.25f, kStairWall = 0.5f;
        constexpr float kLanding = 1.5f;                        // the floor between the room's door and the first tread
        constexpr float kRise = 0.25f, kTread = 0.375f;
        constexpr int kSteps = 32;
        constexpr float kFace = 0.25f;

        struct CellarFrame {
            glm::vec2 at{0.0f};
            int turn = 0;
            float floor = 0.0f;
            glm::vec3 P(float u, float v, float h) const {
                const glm::vec2 p = at + landbuild::Turned(turn, {kRoomU + u, v});
                return {p.x, floor + h, p.y};
            }
            TowerBox Box(float u0, float v0, float u1, float v1, float h0, float h1) const {
                const glm::vec3 a = P(u0, v0, h0), b = P(u1, v1, h1);
                return {glm::min(a, b), glm::max(a, b)};
            }
        };
    }

    RuinCellar RuinCellarOf(const LandStructureSite& site) {
        RuinCellar c;
        if (site.kind != LandStructureKind::RuinCellar) return c;
        const CellarFrame f{site.at, site.turn, site.ground};
        c.placed = true;
        c.middle = f.P(0.0f, 0.0f, 0.0f);
        c.door = site.plan.walkFrom;
        c.room = f.Box(kBack, -kSide, kFront, kSide, 0.0f, kHigh);
        c.vaultDoor = f.Box(kBack - kShell, -kDoorHalf, kBack, kDoorHalf, 0.0f, kDoorHigh);
        c.vault = f.Box(kBack - kShell - kVaultDeep, -kVaultHalf, kBack - kShell, kVaultHalf, 0.0f, kVaultHigh);
        return c;
    }

    namespace landbuild {

        /// The ruin's cellar: the room's and the vault's shells, the stair's shaft with a curb round it, the treads, the
        /// tally slab and the lights, and what the bench checks (the walk, the sight line and the cores).
        void Builder::RuinCellar() {
            const uint8_t granite = Or(m.granite, m.stone), core = Or(m.bedrock, granite), ashlar = Or(m.ashlar, m.stone);
            const uint8_t quoin = Or(m.graniteQuoin, granite);
            const auto B = [&](float u0, float v0, float u1, float v1, float y0, float y1, uint8_t id) { Box(kRoomU + u0, v0, kRoomU + u1, v1, y0, y1, id); };
            const float back = kBack - kShell - kVaultDeep - kShell, vb = back + kShell, side = kSide + kShell, front = kFront + kShell;
            const float vaultSide = kVaultHalf + kShell;
            float lo = 0.0f, hi = 0.0f;
            Span(kRoomU + back, -side, kRoomU + front, side, lo, hi);
            const float F = std::floor((lo - kCover - kShell - kHigh) / vs) * vs;
            m_Site.ground = F;
            // Nested boxes: the outer granite (its top is meant to lie in the ground), the bedrock core, the inner face, the air.
            // The vault's core reaches into the room's, so no ring of granite leads round the door.
            Pillar(kRoomU + back, -vaultSide, kRoomU + kBack - kShell, vaultSide, F - kShell, F + kVaultHigh + kShell, granite);
            Pillar(kRoomU + kBack - kShell, -side, kRoomU + front, side, F - kShell, F + kHigh + kShell, granite);
            B(back + kFace, -vaultSide + kFace, kBack - 2.0f * kFace, vaultSide - kFace, F - kShell + kFace, F + kVaultHigh + kShell - kFace, core);
            B(kBack - kShell + kFace, -side + kFace, front - kFace, side - kFace, F - kShell + kFace, F + kHigh + kShell - kFace, core);
            B(vb - kFace, -kVaultHalf - kFace, kBack - kShell + kFace, kVaultHalf + kFace, F - kFace, F + kVaultHigh + kFace, granite);
            B(kBack - kFace, -kSide - kFace, kFront + kFace, kSide + kFace, F - kFace, F + kHigh + kFace, ashlar);
            B(vb, -kVaultHalf, kBack - kShell, kVaultHalf, F, F + kVaultHigh, 0);
            B(kBack, -kSide, kFront, kSide, F, F + kHigh, 0);
            // Quoined piers in the corners and along the side walls: the room reads as built, and its long walls are no
            // one plane.
            for (const float s : {-1.0f, 1.0f})
                for (const float u : {kBack, kBack + 4.25f, kFront - 0.5f}) {
                    const float v0 = s > 0.0f ? kSide - 0.25f : -kSide, v1 = v0 + 0.25f;
                    B(u, v0, u + 0.5f, v1, F, F + kHigh, quoin);
                }
            // The vault's door, lined with quoins; the seal stands in it.
            B(kBack - kShell, -kDoorHalf - kFace, kBack, kDoorHalf + kFace, F, F + kDoorHigh + kFace, quoin);
            Door(kRoomU + kBack - 0.5f * kShell, 0.0f, kDoorHalf, 0.5f * kShell, F, F + kDoorHigh);

            // The stair: its shaft's walls from under its foot to a curb of 0.5 m over the ground, in pieces of 3 treads.
            const float foot = front + kLanding;
            int steps = kSteps;
            for (int k = 1; k <= kSteps; ++k) {
                float a = 0.0f, b = 0.0f;
                const float u = foot + kTread * float(k);
                Range(kRoomU + u, -kStairHalf, kRoomU + u + 0.125f, kStairHalf, a, b);   // the ground just past the tread
                if (F + kRise * float(k) >= b) {
                    steps = k;
                    break;
                }
            }
            const float end = foot + kTread * float(steps);
            const float half = kStairHalf + kStairWall;
            const auto quarter = [](float y) { return std::ceil(y * 4.0f) * 0.25f; };
            for (float u0 = front; u0 < end - 0.01f; u0 += 3.0f * kTread) {
                const float u1 = std::min(u0 + 3.0f * kTread, end);
                for (const float s : {-1.0f, 1.0f}) {
                    const float v0 = s > 0.0f ? kStairHalf : -half, v1 = v0 + kStairWall;
                    float a = 0.0f, b = 0.0f;
                    Range(kRoomU + u0, v0, kRoomU + u1, v1, a, b);
                    const float top = quarter(b) + 0.5f;
                    B(u0, v0, u1, v1, F - kShell, top - 0.25f, granite);
                    B(u0, v0, u1, v1, top - 0.25f, top, quoin);
                }
            }
            {
                // The curb over the room's door, at the shaft's deep end.
                float a = 0.0f, b = 0.0f;
                Range(kRoomU + front - kStairWall, -half, kRoomU + front, half, a, b);
                const float top = quarter(b) + 0.5f;
                B(front - kStairWall, -half, front, half, F + kHigh + kShell, top - 0.25f, granite);
                B(front - kStairWall, -half, front, half, top - 0.25f, top, quoin);
            }
            float a = 0.0f, b = 0.0f;
            Range(kRoomU + front, -half, kRoomU + end, half, a, b);
            B(front, -kStairHalf, end, kStairHalf, F, b + 2.5f, 0);
            B(front, -kStairHalf, foot, kStairHalf, F - kShell, F, granite);
            for (int k = 0; k < steps; ++k) {
                const float u0 = foot + kTread * float(k);
                B(u0, -kStairHalf, u0 + kTread, kStairHalf, F - kShell, F + kRise * float(k + 1), granite);
            }
            // The room's door at the stair's foot.
            B(kFront, -kDoorHalf - kFace, front, kDoorHalf + kFace, F, F + kDoorHigh + kFace, quoin);
            Door(kRoomU + kFront + 0.5f * kShell, 0.0f, kDoorHalf, 0.5f * kShell, F, F + kDoorHigh);

            // The tally slab with its iron plate at the vault's back, and a chest beside it.
            B(vb, -0.75f, vb + 0.5f, 0.75f, F, F + 1.0f, granite);
            B(vb + 0.5f, -0.5f, vb + 0.625f, 0.5f, F + 0.25f, F + 0.875f, m.iron);
            B(vb, 1.0f, vb + 0.5f, 1.5f, F, F + 0.5f, Or(m.oakIron, m.wood));
            B(vb, -0.125f, vb + 0.25f, 0.125f, F + 2.0f, F + 2.25f, Or(m.torch, m.iron));
            Light(kRoomU + vb + 0.5f, 0.0f, F + 2.125f, glm::vec3(1.0f, 0.72f, 0.42f), 3.0f, 6.0f);
            // Two lanterns in the room and one in the shaft, so the stair shows that it leads somewhere.
            Lantern(kRoomU + 2.5f, kSide, 1.0f, F, 2.75f);
            Lantern(kRoomU + 2.5f, -kSide, -1.0f, F, 2.75f);
            Lantern(kRoomU + foot + 1.5f, kStairHalf, 1.0f, F, 2.75f);

            const glm::vec2 from = W(kRoomU + end + 0.75f, 0.0f);
            m_Site.plan.walkFrom = glm::vec3(from.x, G(kRoomU + end + 0.75f, 0.0f), from.y);
            const CellarFrame f{m_Site.at, m_Site.turn, F};
            for (const glm::vec2 t : {glm::vec2(3.5f, 0.0f), glm::vec2(2.0f, -3.5f), glm::vec2(2.0f, 3.5f), glm::vec2(kBack + 1.0f, 0.0f), glm::vec2(kBack - kShell - 1.0f, 0.0f)})
                m_Site.plan.walkTargets.push_back(f.P(t.x, t.y, 0.0f));
            m_Site.plan.sights.push_back({f.P(kFront, 0.0f, 1.6f), f.P(kBack, 0.0f, 1.25f), "vault"});
            for (const TowerBox& c : {f.Box(back + kFace, -1.0f, back + kShell - kFace, 1.0f, 0.0f, kVaultHigh),
                                      f.Box(kBack - kShell + kFace, 2.0f, kBack - kFace, 4.0f, 0.0f, kHigh),
                                      f.Box(-1.0f, kSide + kFace, 1.0f, side - kFace, 0.0f, kHigh),
                                      f.Box(-1.0f, -1.0f, 1.0f, 1.0f, kHigh + kFace, kHigh + kShell - kFace)})
                m_Site.plan.cores.push_back({c.min, c.max});
        }
    }
}

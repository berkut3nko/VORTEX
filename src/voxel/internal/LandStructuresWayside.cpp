module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The wayside kinds of the Builder (engine/docs/design/land.md "Wayside structures"; LandBuilder.cppm), and Build,
// which runs the kind of a site.

namespace vortex::voxel::landbuild {

    /// A burned stone ground floor (setting.md 5.1 "Ruin"): `plots` rooms side by side along v under one front, each
    /// with a door; the upper storeys are charred post stumps on the wall tops; one corner slumped into a rubble
    /// mound; a chimney stack stands at the back; charred beams lie on the scorched floors.
    void Builder::Farmstead(int plots) {
        const float t = 0.625f;
        const float A = plots == 1 ? 3.0f + 0.75f * R(1) : 3.5f;
        const float plotW = plots == 1 ? 8.0f + 2.0f * R(2) : 4.5f + 0.5f * R(2);
        const float B = 0.5f * plotW * float(plots);
        float lo = 0.0f, hi = 0.0f;
        Range(-A, -B, A, B, lo, hi);
        const Footing foot = Foundation(-A, -B, A, B, 0.5f, 1.0f, Support::Stone);
        const float bottom = foot.bottom, floor = foot.floor;
        const uint8_t charred = Or(m.charredWood, m.wood), scorched = Or(m.scorched, m.dirt), soot = Or(m.soot, m.stoneDark);
        // Clear the rooms (plants, bumps of ground) and lay the scorched floor.
        Box(-A + t, -B + t, A - t, B - t, floor, hi + 8.0f, 0);
        Box(-A + t, -B + t, A - t, B - t, floor - 0.5f, floor, scorched);
        const float base = (hi - floor) + 2.4f + 0.8f * R(3);
        const int slumped = int(Hash32(m_Hash + 77u) & 3u);   // the corner that fell
        const glm::vec2 corner(slumped & 1 ? A : -A, slumped & 2 ? B : -B);
        std::vector<float> plotBase(static_cast<size_t>(plots));
        for (int p = 0; p < plots; ++p) plotBase[size_t(p)] = base * (plots == 1 ? 1.0f : 0.7f + 0.45f * R(10u + uint32_t(p)));
        const auto plotOf = [&](float v) { return std::clamp(int(std::floor((v + B) / plotW)), 0, plots - 1); };
        // A wall piece's top over its own ground (the floor or higher: uphill pieces stand out of the slope).
        const auto ragged = [&](float u, float v, int k, uint32_t salt) {
            const float d = std::max(std::abs(u - corner.x), std::abs(v - corner.y));
            const float h = plotBase[size_t(plotOf(v))];
            const float local = std::max(floor, G(u, v));
            if (d < 2.5f) return local + 0.4f + 0.6f * R(salt + uint32_t(k));
            return local + h * (0.62f + 0.38f * R(salt + uint32_t(k)));
        };
        // The doors (one per plot, in its front wall) and the posts: where a wall piece kept 80 % of its plot's height,
        // a charred stump of the upper storey's frame stands on it.
        std::vector<float> doors(static_cast<size_t>(plots));
        for (int p = 0; p < plots; ++p) doors[size_t(p)] = -B + plotW * float(p) + 1.0f + (plotW - 3.25f) * R(20u + uint32_t(p));
        const auto post = [&](float u, float v, float top, int k) {
            if (top < std::max(floor, G(u, v)) + 0.8f * plotBase[size_t(plotOf(v))]) return;
            // A post on the front or back wall keeps 0.25 m from the side and party walls' ends beside it: a slot of a
            // voxel between them is no plan's.
            if (std::abs(u) > A - t)
                for (int p = 0; p <= plots; ++p) {
                    const float w = -B + plotW * float(p);
                    if (v + 0.1875f > w - t - 0.25f && v - 0.1875f < w + t + 0.25f) return;
                }
            const float h = 0.5f + 1.3f * R(40u + uint32_t(k));
            Box(u - 0.1875f, v - 0.1875f, u + 0.1875f, v + 0.1875f, top, top + h, charred);
        };
        const uint8_t body = m.stone;
        int k = 0;
        // The front (u = +A) and back walls run the whole length; the side and party walls fit between them. A door is
        // the front's pieces whose middles lie in its 1.25 m: its opening is their real extent.
        std::vector<float> doorLo(static_cast<size_t>(plots), 1.0e30f), doorHi(static_cast<size_t>(plots), -1.0e30f);
        Ruin(A - t, -B, A, B, bottom, floor + 0.5f, body, 0.375f, floor + 1.2f, [&](float v, int i) {
            for (int p = 0; p < plots; ++p)
                if (v > doors[size_t(p)] && v < doors[size_t(p)] + 1.25f) {
                    float p0 = 0.0f, p1 = 0.0f;
                    PieceAt(-B, B, kPiece, i, p0, p1);
                    doorLo[size_t(p)] = std::min(doorLo[size_t(p)], p0);
                    doorHi[size_t(p)] = std::max(doorHi[size_t(p)], p1);
                    return floor;
                }
            const float top = ragged(A, v, i, 100);
            if (i % 2 == 0) post(A - 0.3125f, v, top, k++);
            return top;
        });
        Ruin(-A, -B, -A + t, B, bottom, floor + 0.5f, body, 0.375f, floor + 1.2f, [&](float v, int i) {
            const float top = ragged(-A, v, i, 200);
            if (i % 2 == 1) post(-A + 0.3125f, v, top, k++);
            return top;
        });
        for (int p = 0; p <= plots; ++p) {
            const float v = -B + plotW * float(p);
            const float w0 = p == 0 ? v : (p == plots ? v - t : v - 0.5f * t);
            const float w1 = p == 0 ? v + t : (p == plots ? v : v + 0.5f * t);
            Ruin(-A + t, w0, A - t, w1, bottom, floor + 0.5f, body, 0.375f, floor + 1.2f, [&](float u, int i) {
                const float top = ragged(u, v, i, 300u + uint32_t(p) * 17u);
                if (i == 2) post(u, 0.5f * (w0 + w1), top, k++);
                return top;
            });
        }
        for (int p = 0; p < plots; ++p)
            if (doorHi[size_t(p)] > doorLo[size_t(p)])
            {
                Door(A - 0.5f * t, 0.5f * (doorLo[size_t(p)] + doorHi[size_t(p)]), 0.5f * (doorHi[size_t(p)] - doorLo[size_t(p)]), 0.5f * t, floor,
                     floor + 2.25f);
                Steps(foot, A + 1.0f, 0.5f * (doorLo[size_t(p)] + doorHi[size_t(p)]), 0.5f * (doorHi[size_t(p)] - doorLo[size_t(p)]), Or(m.stoneDark, m.stone));
            }
        // The chimney stack of the first plot: chimneys outlast the fire.
        const float cv = -B + 0.5f * plotW;
        Box(-A, cv - 0.625f, -A + 1.125f, cv + 0.625f, bottom, floor + base + 1.5f, m.stone);
        Box(-A, cv - 0.625f, -A + 1.125f, cv + 0.625f, floor + base + 1.5f, floor + base + 1.875f, soot);
        // Fallen beams on the floors and a heap of burned rubble, then the slumped corner's mound outside.
        for (int p = 0; p < plots; ++p) {
            const float c = -B + plotW * (float(p) + 0.5f);
            const float s = R(50u + uint32_t(p)) < 0.5f ? 1.0f : -1.0f;
            Beam(-A + t + 0.5f, c - s * (0.5f * plotW - t - 0.6f), A - t - 0.5f, c + s * (0.5f * plotW - t - 0.6f), 0.1875f, floor, floor + 0.375f, charred);
            Box(-0.75f, c - 0.5f, 0.5f, c + 0.75f, floor, floor + 0.375f, Or(m.gravel, m.stone));
        }
        Mound(corner.x + (corner.x > 0.0f ? 1.25f : -1.25f), corner.y, 1.0f, 1.25f, 0.5f, Or(m.rubbleCore, m.stone), m.stone);
    }

    /// A felled stage tower (setting.md 5.1 "Ruin": felled tower stumps): a hollow stone stump with a door, and its
    /// fallen stage lying in a line of blocks and a charred beam where it fell.
    void Builder::TowerStump() {
        const float S = 2.5f + 0.5f * R(1), t = 1.0f;
        float lo = 0.0f, hi = 0.0f;
        Range(-S, -S, S, S, lo, hi);
        const Footing foot = Foundation(-S, -S, S, S, 0.5f, 1.0f, Support::Stone);
        const float bottom = foot.bottom, floor = foot.floor;
        const float base = (hi - floor) + 4.5f + 3.0f * R(2);
        const uint8_t granite = Or(m.granite, m.stoneDark), ashlar = Or(m.ashlar, m.stone);
        Box(-S + t, -S + t, S - t, S - t, floor, hi + 12.0f, 0);
        Box(-S + t, -S + t, S - t, S - t, floor - 0.5f, floor + 0.25f, Or(m.gravel, m.stone));
        const auto top = [&](int k, uint32_t salt) { return floor + base * (0.7f + 0.3f * R(salt + uint32_t(k))); };
        // The door in the front wall (u = +S): its threshold, and a lintel 2.25 m over the floor that rests on the
        // pieces either side of the door.
        float doorLo = 1.0e30f, doorHi = -1.0e30f;
        Ruin(S - t, -S, S, S, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
            if (std::abs(v) < 0.75f) {
                float p0 = 0.0f, p1 = 0.0f;
                PieceAt(-S, S, kPiece, k, p0, p1);
                doorLo = std::min(doorLo, p0);
                doorHi = std::max(doorHi, p1);
                return floor;
            }
            return top(k, 100);
        });
        Box(S - t, doorLo - 0.5f, S, doorHi + 0.5f, floor + 2.25f, floor + 0.7f * base, ashlar);
        Door(S - 0.5f * t, 0.5f * (doorLo + doorHi), 0.5f * (doorHi - doorLo), 0.5f * t, floor, floor + 2.25f);
        Steps(foot, S + 1.0f, 0.5f * (doorLo + doorHi), 0.5f * (doorHi - doorLo), ashlar);
        Ruin(-S, -S, -S + t, S, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float, int k) { return top(k, 200); });
        Ruin(-S + t, -S, S - t, -S + t, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float, int k) { return top(k, 300); });
        Ruin(-S + t, S - t, S - t, S, bottom, floor + 1.0f, ashlar, 0.0f, 0.0f, [&](float, int k) { return top(k, 400); });
        // Granite quoins at the 4 corners, as high as the lower wall beside them.
        for (const float cu : {-S, S - t})
            for (const float cv : {-S, S - t}) Box(cu, cv, cu + t, cv + t, bottom, floor + base * 0.7f, granite);
        // The fallen stage: blocks along one of the 3 sides away from the door, 1-11 m out.
        static constexpr glm::vec2 kSides[3] = {{-1.0f, 0.0f}, {0.0f, 1.0f}, {0.0f, -1.0f}};
        const glm::vec2 d = kSides[Hash32(m_Hash + 5u) % 3u], side(-d.y, d.x);
        for (int k = 0; k < 5; ++k) {
            const float along = S + 1.5f + 2.0f * float(k);
            const float off = (R(60u + uint32_t(k)) - 0.5f) * 1.2f;
            const glm::vec2 c = d * along + side * off;
            const float w = 0.8f + 0.5f * R(70u + uint32_t(k)), l = 0.6f + 0.3f * R(80u + uint32_t(k));
            const glm::vec2 h = glm::abs(d) * l + glm::abs(side) * w;
            Mound(c.x, c.y, h.x, h.y, 0.25f + 0.6f * R(90u + uint32_t(k)), k % 2 == 0 ? ashlar : Or(m.rubbleCore, m.stone), k == 2 ? granite : ashlar);
        }
        const glm::vec2 b0 = d * (S + 1.0f) + side * 1.25f, b1 = d * (S + 9.0f) + side * 1.75f;
        float bLo = 0.0f, bHi = 0.0f;
        Range(std::min(b0.x, b1.x), std::min(b0.y, b1.y), std::max(b0.x, b1.x), std::max(b0.y, b1.y), bLo, bHi);
        Beam(b0.x, b0.y, b1.x, b1.y, 0.1875f, bLo - 0.125f, bHi + 0.25f, Or(m.charredWood, m.wood));
    }

    /// A wayside chime tower (setting.md 5.7): 4 log posts on stone footings, braces, a platform, a pyramid roof and an
    /// iron bell under it.
    void Builder::ChimeTower() {
        // The posts' outer faces (P + half) and inner faces lie on whole voxels from the middle at 0.1, 0.125 and 0.15 m:
        // the ring beams, the deck and the roof over them are then centred alike.
        const float P = 1.3125f, half = 0.1875f;
        float lo = 0.0f, hi = 0.0f;
        Range(-P - 0.5f, -P - 0.5f, P + 0.5f, P + 0.5f, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation, foot = hi + 0.375f;
        const float H = foot + 7.0f + 1.5f * R(1);
        const float deck = H - 2.25f;
        const uint8_t wood = m.wood, planks = m.planks;
        const uint8_t cover = R(2) < 0.5f ? Or(m.slate, m.planks) : m.planks;
        for (const float u : {-P, P})
            for (const float v : {-P, P}) {
                Box(u - 0.375f, v - 0.375f, u + 0.375f, v + 0.375f, bottom, foot, m.stone);
                Box(u - half, v - half, u + half, v + half, foot, H, wood);
            }
        // Ring beams over the footings, under the deck and at the top: each joins 2 posts.
        for (const float y : {foot + 2.5f, deck - 0.5f, H - 0.375f}) {
            for (const float u : {-P, P}) Box(u - half, -P - half, u + half, P + half, y, y + 0.375f, wood);
            for (const float v : {-P, P}) Box(-P - half, v - half, P + half, v + half, y, y + 0.375f, wood);
        }
        // Braces on the two sides from the lower ring to the one under the deck.
        for (const float u : {-P, P}) Beam(u, -P, u, P, 0.125f, foot + 2.75f, foot + 3.25f, wood, (deck - 0.5f) - (foot + 2.75f));
        Box(-P - half, -P - half, P + half, P + half, deck - 0.125f, deck + 0.125f, planks);
        // A rail on 3 sides of the deck (the front is open to the road).
        for (const float v : {-P, P}) Box(-P - half, v - 0.125f, P + half, v + 0.125f, deck + 0.875f, deck + 1.125f, wood);
        Box(-P - 0.125f, -P - half, -P + 0.125f, P + half, deck + 0.875f, deck + 1.125f, wood);
        // The roof sits on the top ring; the bell hangs from the roof's king post on a chain.
        Pyramid(0.0f, 0.0f, 2.0f, H - 0.25f, 0.9f, cover);
        Box(-0.0625f, -0.0625f, 0.0625f, 0.0625f, H - 1.25f, H - 0.125f, m.iron);
        Box(-0.3125f, -0.3125f, 0.3125f, 0.3125f, deck + 0.25f, H - 1.25f, m.iron);
    }

    /// A Ledgerwards waystone (setting.md 5.7): a granite slab on a plinth with an iron tally plate; sometimes under a
    /// small gable roof on two posts (a shrine).
    void Builder::Waystone() {
        const bool shrine = R(1) < 0.45f;
        const float pu = shrine ? 1.0f : 0.75f, pv = shrine ? 1.25f : 0.75f;
        float lo = 0.0f, hi = 0.0f;
        Range(-pu, -pv, pu, pv, lo, hi);
        m_Site.ground = lo;
        const uint8_t granite = Or(m.granite, m.stone);
        const float plinth = hi + 0.375f;
        Box(-pu, -pv, pu, pv, lo - kFoundation, plinth, granite);
        const float top = plinth + 1.8f + 0.6f * R(2);
        Box(-0.25f, -0.5f, 0.25f, 0.5f, plinth, top, granite);
        Box(-0.375f, -0.625f, 0.375f, 0.625f, top, top + 0.25f, granite);
        Box(0.25f, -0.25f, 0.375f, 0.25f, top - 0.9f, top - 0.4f, m.iron);
        if (shrine) {
            const float eave = top + 0.5f;
            for (const float v : {-1.0f, 1.0f}) Box(-0.125f, v - 0.125f, 0.125f, v + 0.125f, plinth, eave + 0.625f, m.wood);
            Box(-0.125f, -1.25f, 0.125f, 1.25f, eave + 0.25f, eave + 0.625f, m.wood);   // the ridge beam on the posts
            Gable(0.0f, 0.0f, 1.0f, 1.25f, eave, 0.8f, R(3) < 0.5f ? Or(m.slate, m.planks) : Or(m.thatch, m.planks));
        }
    }

    /// An open-backed hill-fort tower on a slope (setting.md 5.1 "Fort"), its front downhill, with stubs of the
    /// curtain wall on both sides and a timber floor on two joists; the tops ragged. Between the joists beside the floor a
    /// hoist's pad goes up and down ([phys-6]): from a stone landing at the open back to the floor.
    void Builder::HillTower() {
        const float S = 2.75f + 0.5f * R(1), t = 1.25f;
        const float L = 3.0f + 2.0f * R(2);
        float lo = 0.0f, hi = 0.0f;
        Range(-S, -S - L, S, S + L, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        const uint8_t granite = Or(m.granite, m.stoneDark), ashlar = Or(m.ashlar, m.stone);
        float tLo = 0.0f, tHi = 0.0f;
        Range(-S, -S, S, S, tLo, tHi);
        // The hoist, between the joists' inner faces and from the floor's edge to the side wall. Its landing lies level with the
        // highest ground at the open back; the joists over the way in leave 2 m.
        const float w0 = -S + 0.9375f, w1 = 0.3125f, inner = S - t;
        float gLo = 0.0f, gHi = 0.0f;
        Span(-S - 0.75f, 0.0f, w1, inner, gLo, gHi);
        const float landing = std::ceil(gHi / vs) * vs;
        const float joist = std::max(tHi + 2.5f, landing + 2.0f);
        const auto localTop = [&](float u0, float v0, float u1, float v1) {
            float a = 0.0f, b = 0.0f;
            Range(u0, v0, u1, v1, a, b);
            return b;
        };
        const float base = 3.5f + 3.0f * R(3);
        // The front, then the 2 sides back to the open back; side pieces stay over the joists they carry.
        Ruin(S - t, -S, S, S, bottom, tLo + 1.5f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
            return localTop(S - t, v - 0.5f, S, v + 0.5f) + base * (0.7f + 0.3f * R(100u + uint32_t(k)));
        });
        for (const float side : {-1.0f, 1.0f}) {
            const float v0 = side < 0.0f ? -S : S - t, v1 = side < 0.0f ? -S + t : S;
            Ruin(-S, v0, S - t, v1, bottom, tLo + 1.5f, ashlar, 0.0f, 0.0f, [&](float u, int k) {
                const float h = localTop(u - 0.5f, v0, u + 0.5f, v1) + base * (0.55f + 0.45f * R(200u + uint32_t(k) + (side > 0.0f ? 50u : 0u)));
                return std::max(h, joist + 0.75f);
            });
            // The curtain stub, along the contour, its end lower.
            const float c0 = side < 0.0f ? -S - L : S, c1 = side < 0.0f ? -S : S + L;
            Ruin(-0.5f, c0, 0.5f, c1, bottom, tLo + 1.5f, m.stone, 0.0f, 0.0f, [&](float v, int k) {
                const float out = std::abs(v) - S;
                return localTop(-0.5f, v - 0.5f, 0.5f, v + 0.5f) + (1.5f + 2.0f * R(300u + uint32_t(k))) * (1.0f - 0.5f * out / L);
            });
            Box(S - t, v0, S, v1, bottom, tLo + base * 0.6f, granite);   // a quoin at each front corner
        }
        for (const float u : {-S + 0.75f, 0.5f}) Box(u - 0.1875f, -S + t - 0.25f, u + 0.1875f, S - t + 0.25f, joist, joist + 0.375f, m.wood);
        Box(-S + 0.5f, -S + t, 0.75f, 0.0f, joist + 0.375f, joist + 0.5f, m.planks);

        // A gap round the pad: 0.25 m where a joist or the floor begins over it, or an edge would catch a rider's shoulder.
        const float deck = joist + 0.5f, thick = 0.25f;
        const float p0 = std::ceil((w0 + 0.25f) * 8.0f) * 0.125f, p1 = 0.0f, q0 = 0.25f, q1 = std::floor((inner - 0.125f) * 8.0f) * 0.125f;
        Box(-S - 0.75f, 0.0f, w1, inner, landing, joist, 0);
        Box(-S - 0.75f, 0.0f, w1, inner, bottom, landing, m.stone);
        Box(p0, q0, p1, q1, landing - thick, landing, 0);   // the pad's pit: natural ground may reach over its bottom
        // Its frame: two posts on the joists, a beam over the pad with the pulley under it, a lamp that shows it from afar.
        const float mid = 0.5f * (q0 + q1), beam = deck + 2.5f;
        for (const float u : {-S + 0.75f, 0.5f}) Box(u - 0.125f, mid - 0.125f, u + 0.125f, mid + 0.125f, joist + 0.375f, beam, m.wood);
        Box(-S + 0.625f, mid - 0.125f, 0.625f, mid + 0.125f, beam, beam + 0.25f, m.wood);
        const float wheel = 0.5f * (p0 + p1);
        Box(wheel - 0.25f, mid - 0.125f, wheel + 0.25f, mid + 0.125f, beam - 0.25f, beam, m.iron);
        Box(0.375f, mid - 0.375f, 0.625f, mid - 0.125f, beam - 0.25f, beam, Or(m.torch, m.iron));
        Light(0.5f, mid - 0.25f, beam - 0.375f, glm::vec3(1.0f, 0.72f, 0.42f), 3.0f, 7.0f);

        LandLift lift;
        const glm::vec2 a = W(p0, q0), b = W(p1, q1), away = Turned(m_Site.turn, {-1.0f, 0.0f}), floor = Turned(m_Site.turn, {0.0f, -1.0f});
        lift.min = {std::min(a.x, b.x), landing - thick, std::min(a.y, b.y)};
        lift.max = {std::max(a.x, b.x), landing, std::max(a.y, b.y)};
        lift.travel = deck - landing;
        lift.out = glm::ivec2(int(std::lround(away.x)), int(std::lround(away.y)));
        lift.off = glm::ivec2(int(std::lround(floor.x)), int(std::lround(floor.y)));
        m_Site.lifts.push_back(lift);
    }

    /// A breached border wall (setting.md 7, the Border Centuries): faces of stone over a rubble core, stepping with
    /// the ground, a slumped breach and rubble mounds on both sides of it.
    void Builder::WallRun() {
        const float B = 5.0f + 3.0f * R(1), t = 1.0f + 0.25f * R(2);
        float lo = 0.0f, hi = 0.0f;
        Range(-0.5f * t, -B, 0.5f * t, B, lo, hi);
        m_Site.ground = lo;
        const float breach = (R(3) - 0.5f) * B, width = 2.5f + 1.5f * R(4);
        const float face = 0.375f;
        const uint8_t core = Or(m.rubbleCore, m.stone);
        const int pieces = Pieces(2.0f * B, kPiece);
        for (int k = 0; k < pieces; ++k) {
            float v0 = 0.0f, v1 = 0.0f;
            PieceAt(-B, B, kPiece, k, v0, v1);
            const float v = 0.5f * (v0 + v1);
            float a = 0.0f, b = 0.0f;
            Range(-0.5f * t, v0, 0.5f * t, v1, a, b);
            const bool broken = std::abs(v - breach) < 0.5f * width;
            const float end = std::min(1.0f, (B - std::abs(v)) / 2.0f);   // the run's ends fall away
            const float h = broken ? 0.25f + 0.55f * R(10u + uint32_t(k)) : (1.0f + (1.5f + 1.2f * R(20u + uint32_t(k))) * end);
            const float coreTop = b + h, faceTop = broken ? coreTop - 0.25f : coreTop;
            Box(-0.5f * t, v0, -0.5f * t + face, v1, lo - kFoundation, faceTop, m.stone);
            Box(0.5f * t - face, v0, 0.5f * t, v1, lo - kFoundation, faceTop, m.stone);
            Box(-0.5f * t + face, v0, 0.5f * t - face, v1, lo - kFoundation, coreTop, core);
            if (!broken && h > 2.0f) Box(-0.5f * t, v0, 0.5f * t, v1, coreTop, coreTop + 0.125f, Or(m.moss, m.grass));
        }
        for (const float side : {-1.0f, 1.0f}) {
            Mound(side * (0.5f * t + 1.0f), breach, 1.0f, 0.5f * width, 0.35f + 0.4f * R(side > 0.0f ? 30u : 31u), core, m.stone);
        }
    }

    /// A roadside well (setting.md 5.7): a stone curb round a lined shaft with water at its foot, 2 posts, a crossbeam,
    /// a rope and bucket, and a small gable roof.
    void Builder::Well() {
        const float O = 1.0f, t = 0.375f, I = O - t;
        float lo = 0.0f, hi = 0.0f;
        Range(-O, -O, O, O, lo, hi);
        m_Site.ground = lo;
        const float curb = hi + 0.875f, shaft = lo - 4.0f;
        Box(-I, -I, I, I, shaft + 1.0f, curb + 4.0f, 0);
        Box(-I, -I, I, I, shaft, shaft + 0.5f, m.stone);
        Box(-I, -I, I, I, shaft + 0.5f, shaft + 1.0f, m.water);
        Box(-O, -O, O, -I, shaft, curb, m.stone);
        Box(-O, I, O, O, shaft, curb, m.stone);
        Box(-O, -I, -I, I, shaft, curb, m.stone);
        Box(I, -I, O, I, shaft, curb, m.stone);
        const float T = curb + 1.75f, mid = 0.5f * (I + O);
        for (const float v : {-mid, mid}) Box(-0.125f, v - 0.125f, 0.125f, v + 0.125f, curb, T, m.wood);
        Box(-0.125f, -O, 0.125f, O, T - 0.25f, T + 0.5f, m.wood);
        Gable(0.0f, 0.0f, 1.0f, 1.25f, T - 0.125f, 0.7f, R(1) < 0.5f ? Or(m.thatch, m.planks) : m.planks);
        Box(-0.0625f, -0.0625f, 0.0625f, 0.0625f, T - 1.25f, T - 0.25f, m.wood);
        Box(-0.25f, -0.25f, 0.25f, 0.25f, T - 1.625f, T - 1.25f, m.planks);
    }

    /// A roofless hall of the Unmaking (setting.md 5.1 "Ruin": stone ground floors without their upper storeys): its
    /// long side along u, the door in the tall front gable (u = +A), ragged side and back walls, one back corner slumped
    /// into a rubble mound outside, a granite tally block at the back, and 3 grave slabs beside it.
    void Builder::RuinedHall() {
        const float t = 0.75f, A = 4.5f + 0.5f * R(1), B = 3.0f;
        float lo = 0.0f, hi = 0.0f;
        Range(-A, -B, A, B, lo, hi);
        const Footing foot = Foundation(-A, -B, A, B, 0.5f, 1.0f, Support::Stone);
        const float bottom = foot.bottom, floor = foot.floor;
        const uint8_t ashlar = Or(m.ashlar, m.stone), granite = Or(m.granite, m.stoneDark);
        Box(-A + t, -B + t, A - t, B - t, floor, hi + 12.0f, 0);
        Box(-A + t, -B + t, A - t, B - t, floor - 0.5f, floor, Or(m.gravel, m.stone));
        const float base = (hi - floor) + 3.5f + 2.0f * R(2);
        const float side = R(3) < 0.5f ? -1.0f : 1.0f;   // the side whose back corner fell
        const auto local = [&](float u, float v) { return std::max(floor, G(u, v)); };
        // The front: a gable that rises to the middle, the door's pieces left out, a lintel over the door that rests on the
        // pieces either side (each stands at least 2.8 m over the floor).
        float doorLo = 1.0e30f, doorHi = -1.0e30f;
        Ruin(A - t, -B, A, B, bottom, floor + 0.5f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
            if (std::abs(v) < 0.75f) {
                float p0 = 0.0f, p1 = 0.0f;
                PieceAt(-B, B, kPiece, k, p0, p1);
                doorLo = std::min(doorLo, p0);
                doorHi = std::max(doorHi, p1);
                return bottom;
            }
            return local(A, v) + base * (0.8f + 0.2f * R(100u + uint32_t(k))) + 2.5f * (1.0f - std::abs(v) / B);
        });
        Box(A - t, doorLo - 0.5f, A, doorHi + 0.5f, floor + 2.25f, floor + 2.75f, granite);
        Door(A - 0.5f * t, 0.5f * (doorLo + doorHi), 0.5f * (doorHi - doorLo), 0.5f * t, floor, floor + 2.25f);
        Steps(foot, A + 1.0f, 0.5f * (doorLo + doorHi), 0.5f * (doorHi - doorLo), granite);
        Ruin(-A, -B, -A + t, B, bottom, floor + 0.5f, ashlar, 0.0f, 0.0f, [&](float v, int k) {
            const float slump = v * side > B - 2.5f ? 0.25f : 1.0f;
            return local(-A, v) + base * slump * (0.5f + 0.4f * R(200u + uint32_t(k)));
        });
        for (const float s : {-1.0f, 1.0f}) {
            const float v0 = s < 0.0f ? -B : B - t, v1 = s < 0.0f ? -B + t : B;
            Ruin(-A + t, v0, A - t, v1, bottom, floor + 0.5f, ashlar, 0.0f, 0.0f, [&](float u, int k) {
                const float slump = s == side && u < -A + 2.5f ? 0.25f : 1.0f;
                return local(u, s * B) + base * slump * (0.4f + 0.5f * R(300u + uint32_t(k) + (s > 0.0f ? 50u : 0u)));
            });
        }
        // The tally block against the back wall, its top slab, and the fallen corner's mound outside the back wall.
        Box(-A + t, -1.0f, -A + t + 1.0f, 1.0f, floor, floor + 1.0f, granite);
        Box(-A + t, -1.125f, -A + t + 1.25f, 1.125f, floor + 1.0f, floor + 1.25f, granite);
        Mound(-A - 1.25f, side * (B - 1.25f), 1.0f, 1.25f, 0.6f, Or(m.rubbleCore, m.stone), ashlar);
        // Grave slabs on the side away from the mound.
        for (int g = 0; g < 3; ++g) {
            const float u = -2.0f + 2.0f * float(g), v = -side * (B + 1.25f);
            float a = 0.0f, b = 0.0f;
            Range(u - 0.375f, v - 0.125f, u + 0.375f, v + 0.125f, a, b);
            Box(u - 0.375f, v - 0.125f, u + 0.375f, v + 0.125f, a - 0.75f, b + 0.625f + 0.375f * R(400u + uint32_t(g)), granite);
        }
    }

    /// A woodcutter's camp (setting.md 5.7, the timber highland): a gable-roofed shelter on 4 posts and 2 eave plates
    /// at the back, a log pile, a chopping block with an axe, a fire ring and a felled trunk at the front.
    void Builder::WoodcutterCamp() {
        float lo = 0.0f, hi = 0.0f;
        Range(-3.5f, -3.5f, 3.5f, 3.75f, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        const float cu = -2.0f;
        float sLo = 0.0f, sHi = 0.0f;
        Range(cu - 1.5f, -1.75f, cu + 1.5f, 1.75f, sLo, sHi);
        const float eave = sHi + 2.0f;
        for (const float u : {cu - 1.25f, cu + 1.25f}) {
            for (const float v : {-1.5f, 1.5f}) Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, bottom, eave, m.wood);
            Box(u - 0.125f, -1.75f, u + 0.125f, 1.75f, eave, eave + 0.25f, m.wood);
            // Knee braces from the posts up to the plate (settlements.md "Relief").
            Beam(u, -1.375f, u, -0.75f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
            Beam(u, 1.375f, u, 0.75f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
        }
        Gable(cu, 0.0f, 1.625f, 1.75f, eave + 0.25f, 0.8f, R(1) < 0.5f ? Or(m.thatch, m.planks) : m.planks);
        // A bedroll under the roof.
        Box(cu - 0.75f, -1.0f, cu + 0.5f, 0.0f, sLo - 0.25f, sHi + 0.25f, Or(m.thatch, m.planks));
        // The log pile: a stack on its own base, 3 logs on top.
        {
            float a = 0.0f, b = 0.0f;
            Range(0.5f, -3.25f, 2.5f, -1.25f, a, b);
            const float top = b + 0.75f;
            Box(0.5f, -3.25f, 2.5f, -1.25f, bottom, top, m.wood);
            for (int k = 0; k < 3; ++k) Box(0.5f + 0.75f * float(k), -3.25f, 1.0f + 0.75f * float(k), -1.25f, top, top + 0.5f, m.wood);
        }
        // The chopping block and the axe in it.
        {
            float a = 0.0f, b = 0.0f;
            Range(2.5f, 0.75f, 3.25f, 1.5f, a, b);
            const float top = b + 0.625f;
            Box(2.5f, 0.75f, 3.25f, 1.5f, bottom, top, m.wood);
            Box(2.75f, 1.0f, 2.875f, 1.25f, top, top + 0.125f, m.iron);
        }
        // The fire ring: a stone bed, 4 stones round the embers.
        {
            const float fu = 0.5f, fv = 2.0f;
            float a = 0.0f, b = 0.0f;
            Range(fu - 0.625f, fv - 0.625f, fu + 0.625f, fv + 0.625f, a, b);
            const float bed = b;
            Box(fu - 0.625f, fv - 0.625f, fu + 0.625f, fv + 0.625f, bottom, bed, m.stone);
            Box(fu - 0.625f, fv - 0.625f, fu + 0.625f, fv - 0.375f, bed, bed + 0.375f, m.stone);
            Box(fu - 0.625f, fv + 0.375f, fu + 0.625f, fv + 0.625f, bed, bed + 0.375f, m.stone);
            Box(fu - 0.625f, fv - 0.375f, fu - 0.375f, fv + 0.375f, bed, bed + 0.375f, m.stone);
            Box(fu + 0.375f, fv - 0.375f, fu + 0.625f, fv + 0.375f, bed, bed + 0.375f, m.stone);
            Box(fu - 0.375f, fv - 0.375f, fu + 0.375f, fv + 0.375f, bed, bed + 0.125f, Or(m.torch, m.charredWood));
        }
        // A felled trunk lying along u.
        {
            float a = 0.0f, b = 0.0f;
            Range(-3.0f, 3.25f, 3.0f, 3.5f, a, b);
            Box(-3.0f, 3.125f, 3.0f, 3.625f, a - 0.25f, b + 0.375f, m.wood);
        }
    }

    /// A shepherd's hut (setting.md 5.7): a stone hut with a thatched gable roof and a door to the front, its bed inside,
    /// and a dry-stone sheep pen beside it with a gate in its front wall.
    void Builder::ShepherdHut() {
        float lo = 0.0f, hi = 0.0f;
        Range(-3.0f, -4.75f, 3.0f, 7.25f, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        const float A = 2.0f, B = 2.25f, cv = -2.5f, t = 0.5f;
        float hLo = 0.0f, hHi = 0.0f;
        Range(-A, cv - B, A, cv + B, hLo, hHi);
        const Footing foot = Foundation(-A, cv - B, A, cv + B, 0.5f, 1.0f, Support::Stone);
        m_Site.ground = lo;   // the pen's walls stand from the whole site's lowest ground
        const float floor = foot.floor, eave = hHi + 2.25f;
        Box(-A + t, cv - B + t, A - t, cv + B - t, floor, hHi + 10.0f, 0);
        Box(-A + t, cv - B + t, A - t, cv + B - t, floor - 0.25f, floor, m.dirt);
        Box(A - t, cv - B, A, cv + B, bottom, eave, m.stone);
        Box(-A, cv - B, -A + t, cv + B, bottom, eave, m.stone);
        Box(-A + t, cv - B, A - t, cv - B + t, bottom, eave, m.stone);
        Box(-A + t, cv + B - t, A - t, cv + B, bottom, eave, m.stone);
        {
            // Relief: a plinth course over the highest ground, quoins, a door frame.
            const Faces F{A, B, cv};
            Course(F, bottom, hHi + 0.375f, Or(m.stoneDark, m.stone));
            Quoins(F, hHi + 0.375f, eave, Or(m.graniteQuoin, m.stoneDark));
            DoorFrame(F, cv - 0.5f, cv + 0.5f, floor, floor + 2.0f);
        }
        Door(A - 0.5f * t, cv, 0.5f, 0.5f * t, floor, floor + 2.0f);
        Steps(foot, A + 1.0f, cv, 0.5f, m.stone);
        Gable(0.0f, cv, A + 0.375f, B, eave, 0.9f, R(1) < 0.7f ? Or(m.thatch, m.planks) : Or(m.slate, m.planks));
        Box(-A + t, cv - B + t, -A + t + 0.75f, cv - B + t + 1.75f, floor, floor + 0.375f, Or(m.thatch, m.planks));
        // The pen: dry-stone walls round [-3, 3] x [0.75, 7.25], each 1 m piece 0.875 m over its own ground; a 1.5 m gate
        // in the front wall.
        const float p0 = 0.75f, p1 = 7.25f, P = 3.0f, w = 0.5f;
        const auto penTop = [&](float u0, float v0, float u1, float v1) {
            float a = 0.0f, b = 0.0f;
            Range(u0, v0, u1, v1, a, b);
            return b + 0.875f;
        };
        const float gate = 0.5f * (p0 + p1);
        Ruin(P - w, p0, P, p1, bottom, bottom, m.stone, 0.0f, 0.0f, [&](float v, int) {
            return std::abs(v - gate) < 0.75f ? bottom : penTop(P - w, v - 0.5f, P, v + 0.5f);
        });
        Ruin(-P, p0, -P + w, p1, bottom, bottom, m.stone, 0.0f, 0.0f, [&](float v, int) { return penTop(-P, v - 0.5f, -P + w, v + 0.5f); });
        for (const float v0 : {p0, p1 - w})
            Ruin(-P + w, v0, P - w, v0 + w, bottom, bottom, m.stone, 0.0f, 0.0f, [&](float u, int) { return penTop(u - 0.5f, v0, u + 0.5f, v0 + w); });
    }

    /// A ring of Ledgerwards marker stones (setting.md 6.3: the order keeps the waystones of the ledger roads): 9 standing
    /// granite stones on a 4.5 m circle round a tally slab and its cap; 2 of them fallen and lying outward. No lintels: a
    /// plain ring, no real monument's form.
    void Builder::StoneRing() {
        float lo = 0.0f, hi = 0.0f;
        Range(-5.5f, -5.5f, 5.5f, 5.5f, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        const uint8_t granite = Or(m.granite, m.stoneDark);
        const auto range = [&](float u0, float v0, float u1, float v1, float& a, float& b) { Range(u0, v0, u1, v1, a, b); };
        {
            float a = 0.0f, b = 0.0f;
            range(-0.75f, -0.5f, 0.75f, 0.5f, a, b);
            Box(-0.75f, -0.5f, 0.75f, 0.5f, bottom, b + 0.75f, granite);
            Box(-0.875f, -0.625f, 0.875f, 0.625f, b + 0.75f, b + 1.0f, granite);
        }
        // The stones' places: 40 degrees apart on the circle (a literal cos / sin table: no libm), snapped to whole
        // quarter metres, each square with its middle on a voxel plane.
        static constexpr float kCos[9] = {1.0f, 0.76604444f, 0.17364818f, -0.5f, -0.93969262f, -0.93969262f, -0.5f, 0.17364818f, 0.76604444f};
        static constexpr float kSin[9] = {0.0f, 0.64278761f, 0.98480775f, 0.8660254f, 0.34202014f, -0.34202014f, -0.8660254f, -0.98480775f, -0.64278761f};
        const int fallenA = int(Hash32(m_Hash + 11u) % 9u), fallenB = (fallenA + 3 + int(Hash32(m_Hash + 12u) % 3u)) % 9;
        for (int k = 0; k < 9; ++k) {
            const float u = std::floor(4.5f * kCos[k] * 4.0f + 0.5f) * 0.25f, v = std::floor(4.5f * kSin[k] * 4.0f + 0.5f) * 0.25f;
            if (k == fallenA || k == fallenB) {
                // Lying outward along the nearer axis, 2 m long, half sunk.
                const bool alongU = std::abs(kCos[k]) >= std::abs(kSin[k]);
                const float su = alongU ? (kCos[k] > 0.0f ? 1.0f : -1.0f) : 0.0f, sv = alongU ? 0.0f : (kSin[k] > 0.0f ? 1.0f : -1.0f);
                const float u0 = alongU ? (su > 0.0f ? u - 0.5f : u - 1.5f) : u - 0.375f, u1 = alongU ? (su > 0.0f ? u + 1.5f : u + 0.5f) : u + 0.375f;
                const float v0 = alongU ? v - 0.375f : (sv > 0.0f ? v - 0.5f : v - 1.5f), v1 = alongU ? v + 0.375f : (sv > 0.0f ? v + 1.5f : v + 0.5f);
                float a = 0.0f, b = 0.0f;
                range(u0, v0, u1, v1, a, b);
                Box(u0, v0, u1, v1, a - 0.25f, b + 0.5f, granite);
                continue;
            }
            float a = 0.0f, b = 0.0f;
            range(u - 0.375f, v - 0.375f, u + 0.375f, v + 0.375f, a, b);
            Box(u - 0.375f, v - 0.375f, u + 0.375f, v + 0.375f, bottom, b + 1.75f + 1.0f * R(600u + uint32_t(k)), granite);
        }
    }

    void Builder::Build(uint32_t hash) {
        m_Hash = hash;
        switch (m_Site.kind) {
        case LandStructureKind::Farmstead: Farmstead(1); break;
        case LandStructureKind::BurnedRow: Farmstead(2 + int(Hash32(hash + 3u) & 1u)); break;
        case LandStructureKind::TowerStump: TowerStump(); break;
        case LandStructureKind::ChimeTower: ChimeTower(); break;
        case LandStructureKind::Waystone: Waystone(); break;
        case LandStructureKind::HillTower: HillTower(); break;
        case LandStructureKind::WallRun: WallRun(); break;
        case LandStructureKind::Well: Well(); break;
        case LandStructureKind::RuinedHall: RuinedHall(); break;
        case LandStructureKind::WoodcutterCamp: WoodcutterCamp(); break;
        case LandStructureKind::ShepherdHut: ShepherdHut(); break;
        case LandStructureKind::StoneRing: StoneRing(); break;
        case LandStructureKind::House: House(); break;
        case LandStructureKind::Garden: Garden(); break;
        case LandStructureKind::Field: Field(); break;
        case LandStructureKind::Pen: Pen(); break;
        case LandStructureKind::Longhouse: Longhouse(); break;
        case LandStructureKind::Smithy: Smithy(); break;
        case LandStructureKind::Market: Market(); break;
        case LandStructureKind::VillageGate: VillageGate(); break;
        case LandStructureKind::Barn: Barn(); break;
        case LandStructureKind::Chapel: Chapel(); break;
        case LandStructureKind::GoblinDungeon: GoblinDungeon(); break;
        case LandStructureKind::VillageWall: VillageWall(); break;
        case LandStructureKind::SummitTower: SummitTower(); break;
        case LandStructureKind::TallyShrine: TallyShrine(); break;
        case LandStructureKind::Footpath: Footpath(); break;
        case LandStructureKind::SmugglersCamp: SmugglersCamp(); break;
        case LandStructureKind::FloodedCave: FloodedCave(); break;
        case LandStructureKind::RuinCellar: RuinCellar(); break;
        case LandStructureKind::MineMaze: MineMaze(); break;
        }
        const glm::vec2 lo = glm::vec2(float(m_Site.min.x), float(m_Site.min.z)) * vs - m_Site.at;
        const glm::vec2 hi = glm::vec2(float(m_Site.max.x), float(m_Site.max.z)) * vs - m_Site.at;
        const glm::vec2 far = glm::max(glm::abs(lo), glm::abs(hi));
        m_Site.radius = std::sqrt(far.x * far.x + far.y * far.y);
    }
}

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

// The lived-in and village kinds of the Builder (engine/docs/design/settlements.md; LandBuilder.cppm), and the
// village ring's arcs.

namespace vortex::voxel::landbuild {

    /// A lived-in house (setting.md 5.1: framed houses on stone ground floors) in 3 sizes: small (5 x 6 m, one stone
    /// storey), middle (6 x 8 m) and large (7 x 10 m) with a timber upper storey of wattle and daub on a sill beam.
    void Builder::House() {
        const int size = int(Hash32(m_Hash + 21u) % 3u);
        const float A = size == 0 ? 2.5f : (size == 1 ? 3.0f : 3.5f), B = size == 0 ? 3.0f : (size == 1 ? 4.0f : 5.0f), t = 0.5f;
        const Footing foot = Foundation(-A, -B, A, B, 1.0f, 1.5f, Support::Stone);
        const float floor = foot.floor, bottom = foot.bottom;
        const float stoneTop = floor + 2.75f, eave = size == 0 ? stoneTop : stoneTop + 2.5f;
        Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, m.planks);
        Walls(A, B, 0.0f, t, bottom, stoneTop, m.stone);
        if (size > 0) {
            // The upper storey: a sill beam on the stone walls, daub panels between corner posts, a top plate; the plank
            // floor rests on the stone walls.
            Box(-A + t, -B + t, A - t, B - t, stoneTop - 0.25f, stoneTop, m.planks);
            Walls(A, B, 0.0f, 0.375f, stoneTop, stoneTop + 0.25f, m.wood);
            const float d0 = stoneTop + 0.25f, d1 = eave - 0.25f;
            const uint8_t daub = Or(m.wattleDaub, m.planks);
            Box(A - 0.375f, -B + 0.375f, A, B - 0.375f, d0, d1, daub);
            Box(-A, -B + 0.375f, -A + 0.375f, B - 0.375f, d0, d1, daub);
            Box(-A + 0.375f, -B, A - 0.375f, -B + 0.375f, d0, d1, daub);
            Box(-A + 0.375f, B - 0.375f, A - 0.375f, B, d0, d1, daub);
            for (const float u : {-A, A - 0.375f})
                for (const float v : {-B, B - 0.375f}) Box(u, v, u + 0.375f, v + 0.375f, d0, d1, m.wood);
            Walls(A, B, 0.0f, 0.375f, d1, eave, m.wood);
            for (const float v : {-0.5f * B, 0.5f * B}) Box(A - 0.375f, v - 0.375f, A, v + 0.375f, d0 + 0.75f, d0 + 1.5f, 0);
        }
        const float pitch = 0.9f;
        const float pick = R(1);
        const uint8_t cover = pick < 0.45f ? Or(m.thatch, m.planks) : (pick < 0.8f ? Or(m.roofTile, m.planks) : Or(m.slate, m.planks));
        Gable(0.0f, 0.0f, A + 0.375f, B, eave, pitch, cover);
        const float dv = size == 0 ? 0.0f : (R(2) < 0.5f ? -1.0f : 1.0f);
        // Relief (settlements.md "Relief"), varied by the plan's hash: a plinth course, quoins on most, frames round the
        // door and the windows, beam ends under the eaves; on the 2 larger sizes a jettied sill beam, posts, a rail,
        // braces and a top plate a voxel proud of the daub; ivy up the back or a side of some.
        {
            const Faces F{A, B, 0.0f};
            Course(F, bottom, floor + 0.5f, R(30) < 0.5f ? Or(m.stoneDark, m.stone) : Or(m.granite, m.stoneDark));
            if (R(31) < 0.7f) Quoins(F, floor + 0.5f, stoneTop, Or(m.graniteQuoin, m.stoneDark));
            for (const int face : {2, 3}) WindowFrame(F, face, -0.5f, 0.5f, floor + 1.0f, floor + 1.75f);
            DoorFrame(F, dv - 0.625f, dv + 0.625f, floor, floor + 2.25f);
            // Beam ends: over the upper storey's posts on the 2 larger sizes, else 1.25 m either side of the middle; a
            // quarter metre or more from the quoins and the door's frame.
            if (size == 0) {
                for (const float v : {-1.25f, 1.25f}) BeamEnds(F, {v}, eave);
            }
            if (size > 0) {
                const float d0 = stoneTop + 0.25f, d1 = eave - 0.25f;
                Course(F, stoneTop, d0, m.wood);
                Course(F, d1, eave, m.wood);
                // Corner posts, proud of both faces.
                for (const float su : {-1.0f, 1.0f})
                    for (const float sv : {-1.0f, 1.0f}) {
                        const float vEdge = sv * B, uEdge = su * A;
                        Proud(F, su > 0.0f ? 0 : 1, std::min(vEdge - sv * 0.375f, vEdge + sv * vs), std::max(vEdge - sv * 0.375f, vEdge + sv * vs), d0, d1, m.wood);
                        Proud(F, sv > 0.0f ? 2 : 3, std::min(uEdge, uEdge - su * 0.375f), std::max(uEdge, uEdge - su * 0.375f), d0, d1, m.wood);
                    }
                // The front: a post either side of each window and one in the middle; sills under the windows.
                for (const float v : {-0.5f * B, 0.5f * B}) {
                    Proud(F, 0, v - 0.625f, v - 0.375f, d0, d1, m.wood);
                    Proud(F, 0, v + 0.375f, v + 0.625f, d0, d1, m.wood);
                    Proud(F, 0, v - 0.375f, v + 0.375f, d0 + 0.625f, d0 + 0.75f, m.wood);
                }
                Proud(F, 0, -0.125f, 0.125f, d0, d1, m.wood);
                for (const float v : {-0.5f * B - 0.5f, -0.5f * B + 0.5f, 0.0f, 0.5f * B - 0.5f, 0.5f * B + 0.5f})
                    Proud(F, 0, v - 0.125f, v + 0.125f, eave - 0.25f, eave, m.wood, 0.375f);
                // The back: posts at the middle and the quarters, a rail, braces from the corners.
                for (const float v : {-0.5f * B, 0.0f, 0.5f * B}) {
                    Proud(F, 1, v - 0.125f, v + 0.125f, d0, d1, m.wood);
                    Proud(F, 1, v - 0.125f, v + 0.125f, eave - 0.25f, eave, m.wood, 0.375f);
                }
                Proud(F, 1, -B + 0.375f, B - 0.375f, d0 + 1.0f, d0 + 1.125f, m.wood);
                const bool rising = R(32) < 0.5f;
                for (const float s : {-1.0f, 1.0f}) {
                    const float c = s * (B - 0.375f), q = s * (0.5f * B + 0.125f);
                    // Each brace runs a voxel into the sill beam and the top plate, so its ends meet them on whole voxels
                    // whatever the floor's height.
                    if (rising) Brace(F, 1, c, d0 - 0.125f, q, d1 - 0.125f);
                    else Brace(F, 1, q, d0 - 0.125f, c, d1 - 0.125f);
                }
                // The sides: a middle post, a rail and 2 braces down to it.
                for (const int face : {2, 3}) {
                    Proud(F, face, -0.125f, 0.125f, d0, d1, m.wood);
                    Proud(F, face, -A + 0.375f, A - 0.375f, d0 + 1.0f, d0 + 1.125f, m.wood);
                    Brace(F, face, -A + 0.375f, d1 - 0.125f, -0.125f, d0 - 0.125f);
                    Brace(F, face, A - 0.375f, d1 - 0.125f, 0.125f, d0 - 0.125f);
                }
            }
            // Ivy on some: up the back, or up one side clear of its window.
            const float pick = R(33);
            const float ivyTop = (size > 0 ? stoneTop : eave) - 0.5f;
            if (pick < 0.25f) Ivy(F, 1, -B + 1.0f, -0.5f, floor + 0.5f, ivyTop, 400u);
            else if (pick < 0.45f) Ivy(F, R(34) < 0.5f ? 2 : 3, -A + 1.0f, -1.0f, floor + 0.5f, ivyTop, 420u);
        }
        Door(A - 0.5f * t, dv, 0.625f, 0.5f * t, floor, floor + 2.25f);
        Steps(foot, A + 1.5f, dv, 0.625f, Or(m.stoneDark, m.stone));
        for (const float s : {-1.0f, 1.0f}) Box(-0.5f, s < 0.0f ? -B : B - t, 0.5f, s < 0.0f ? -B + t : B, floor + 1.0f, floor + 1.75f, 0);
        // Inside: a table and 2 stools, the hearth and its chimney against the back wall.
        Table(0.25f, -dv, 0.75f, 0.5f, floor, floor + 0.875f);
        for (const float v : {-dv - 1.125f, -dv + 0.75f}) Box(0.0f, v, 0.375f, v + 0.375f, floor, floor + 0.5f, m.planks);
        Hearth(-A + t, 0.0f, floor, eave + pitch * 1.25f + 1.0f, size > 0 ? -A + 0.375f : -A + t);
        // The walk: from the door path to the back corner on the side away from the table.
        const float sgn = dv >= 0.0f ? 1.0f : -1.0f;
        Walk(A + 1.0f, dv, floor, {{-A + t + 0.5f, sgn * (B - t - 0.5f)}});
        // Furniture (settlements.md "Furniture"): the bed along the side wall on the table's side, a chest at its foot,
        // a shelf over it on the back wall, a lantern high on the other side wall; 1 m before the door stays clear.
        const float bedWall = -sgn * (B - t);
        Bed(-A + t, bedWall, -sgn, floor);
        Chest(-A + t + 2.0f, sgn > 0.0f ? bedWall : bedWall - 0.5f, floor);
        Shelf(-A + t, sgn > 0.0f ? bedWall : bedWall - 0.875f, sgn > 0.0f ? bedWall + 0.875f : bedWall, floor + 1.5f);
        Lantern(-0.5f, sgn * (B - t), sgn, floor);
        // The dooryard (settlements.md "Fences and hay"): on the pad, a post-and-rail fence 1.25 m before the front with a
        // gate where the door path meets it, its sides back to posts clear of the eaves; a woodpile for the hearth behind
        // the back wall, clear of the eaves too (what stands under them would carry the roof off centre).
        const float yu = A + 1.25f;
        RailRun(yu, -B, yu + 0.25f, dv - 1.0f, 1.0f, PostStart | PostEnd | GateEnd, floor);
        RailRun(yu, dv + 1.0f, yu + 0.25f, B, 1.0f, PostStart | PostEnd | GateStart, floor);
        RailRun(A + 0.5f, -B, yu, -B + 0.25f, 1.0f, PostStart, floor);
        RailRun(A + 0.5f, B - 0.25f, yu, B, 1.0f, PostStart, floor);
        const float w0 = sgn > 0.0f ? 0.75f : -2.5f;
        Box(-A - 1.0f, w0, -A - 0.5f, w0 + 1.75f, floor, floor + 1.0f, m.wood);
        for (int k = 0; k < 3; ++k) Box(-A - 1.0f, w0 + 0.625f * float(k), -A - 0.5f, w0 + 0.625f * float(k) + 0.375f, floor + 1.0f, floor + 1.375f, m.wood);
    }

    /// A kitchen garden: a wattle fence round beds of plants, a gate gap at the front, a scarecrow.
    void Builder::Garden() {
        const float A = 3.0f, B = 4.0f, w = 0.25f;
        float lo = 0.0f, hi = 0.0f;
        Range(-A, -B, A, B, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        const uint8_t wattle = Or(m.wattleDaub, m.wood);
        Fence(A - w, -B, A, -1.0f, 0.875f, wattle, [](float) { return false; });
        Fence(A - w, 1.0f, A, B, 0.875f, wattle, [](float) { return false; });
        Fence(-A, -B, -A + w, B, 0.875f, wattle, [](float) { return false; });
        for (const float v0 : {-B, B - w}) Fence(-A + w, v0, A - w, v0 + w, 0.875f, wattle, [](float) { return false; });
        // Stakes through the wattle every metre, a voxel proud of both faces and 0.25 m over the top (settlements.md
        // "Relief").
        const auto stake = [&](float u0, float v0, float u1, float v1) {
            float a = 0.0f, b = 0.0f;
            Range(u0 - 1.0f, v0 - 1.0f, u1 + 1.0f, v1 + 1.0f, a, b);
            Box(u0, v0, u1, v1, bottom, b + 0.875f + 0.25f, m.wood);
        };
        // On the joints between the fence's pieces, so each stake holds the ends of both.
        const auto joints = [&](float a0, float a1) {
            std::vector<float> out;
            for (int k = 1; k < Pieces(a1 - a0, kPiece); ++k) out.push_back(a0 + PieceStep(a1 - a0, kPiece) * float(k));
            return out;
        };
        for (const auto& run : {std::array<float, 2>{-B, -1.0f}, std::array<float, 2>{1.0f, B}})
            for (const float v : joints(run[0], run[1])) stake(A - w - vs, v - 0.125f, A + vs, v + 0.125f);
        for (const float v : joints(-B, B)) stake(-A - vs, v - 0.125f, -A + w + vs, v + 0.125f);
        for (const float u : joints(-A + w, A - w)) {
            stake(u - 0.125f, -B - vs, u + 0.125f, -B + w + vs);
            stake(u - 0.125f, B - w - vs, u + 0.125f, B + vs);
        }
        // The gate posts either side of the 1.5 m gap, where the path from the house meets the fence.
        for (const float v0 : {-1.0f, 0.75f}) {
            float a = 0.0f, b = 0.0f;
            Range(A - w, v0, A, v0 + 0.25f, a, b);
            Box(A - w, v0, A, v0 + 0.25f, bottom, b + 1.25f, m.wood);
        }
        // Beds of dug earth with rows of greens and flowers (plants: no collision).
        for (const float v0 : {-3.25f, 0.5f}) {
            float a = 0.0f, b = 0.0f;
            Range(-2.25f, v0, 1.75f, v0 + 2.75f, a, b);
            Box(-2.25f, v0, 1.75f, v0 + 2.75f, a - 0.5f, b + 0.25f, m.dirt);
            for (int k = 0; k < 4; ++k) {
                const float u = -2.0f + 1.0f * float(k);
                Box(u, v0 + 0.25f, u + 0.5f, v0 + 2.5f, b + 0.25f, b + 0.625f, k == 3 ? Or(m.flowerYellow, m.fern) : Or(m.fern, m.grass));
            }
        }
        // The scarecrow: a post, a short crossbar, a straw head.
        {
            float a = 0.0f, b = 0.0f;
            Range(2.125f, -0.125f, 2.375f, 0.125f, a, b);
            Box(2.125f, -0.125f, 2.375f, 0.125f, bottom, b + 1.75f, m.wood);
            Box(2.125f, -0.375f, 2.375f, 0.375f, b + 1.25f, b + 1.375f, m.wood);
            Box(2.0f, -0.25f, 2.5f, 0.25f, b + 1.75f, b + 2.25f, Or(m.thatch, m.planks));
        }
    }

    /// A field (settlements.md "New kinds"): 11 furrows of 1 m along v, each in pieces of about 2 m on their own ground,
    /// a row of crops on each; a low fence along the 2 ends at v = -B and v = +B.
    void Builder::Field() {
        const float A = 6.0f, B = 8.0f, w = 0.5f;
        float lo = 0.0f, hi = 0.0f;
        Range(-A, -B, A, B, lo, hi);
        m_Site.ground = lo;
        // A dry-stone wall round it with a gate of 2 m between piers in the front, where the way from the road or the
        // house meets it.
        StoneWall(A - w, -B, A, B, 0.75f, [](float v) { return std::abs(v) < 1.0f; });
        StoneWall(-A, -B, -A + w, B, 0.75f, [](float) { return false; });
        for (const float v0 : {-B, B - w}) StoneWall(-A + w, v0, A - w, v0 + w, 0.75f, [](float) { return false; });
        const float pick = R(1);
        if (pick < 0.4f) {
            // A mown hay meadow: 3 haystacks on the stubble.
            for (const glm::vec2 s : {glm::vec2(-2.5f, -4.0f), glm::vec2(1.5f, 0.5f), glm::vec2(-2.0f, 4.5f)}) Haystack(s.x, s.y, 1.25f, 2.5f);
            return;
        }
        const uint8_t crop = pick < 0.7f ? Or(m.reed, m.grass) : (pick < 0.88f ? Or(m.fern, m.grass) : Or(m.flowerYellow, m.grass));
        const float tall = crop == m.reed ? 0.75f : 0.5f;
        for (int row = 0; row < 11; ++row) {
            const float u0 = -5.5f + float(row);
            const int pieces = Pieces(2.0f * B - 1.0f, 2.0f);
            for (int k = 0; k < pieces; ++k) {
                float v0 = 0.0f, v1 = 0.0f;
                PieceAt(-B + 0.5f, B - 0.5f, 2.0f, k, v0, v1);
                float a = 0.0f, b = 0.0f;
                Range(u0, v0, u0 + 1.0f, v1, a, b);
                Box(u0, v0, u0 + 1.0f, v1, a - 0.5f, b + 0.125f, m.dirt);
                Box(u0 + 0.25f, v0, u0 + 0.75f, v1, b + 0.125f, b + 0.125f + tall, crop);
            }
        }
    }

    /// A pen (settlements.md "New kinds"): a wattle fence round 6 x 8 m with a gate gap at the front, a water trough
    /// inside against the back.
    void Builder::Pen() {
        const float A = 3.0f, B = 4.0f, w = 0.25f;
        float lo = 0.0f, hi = 0.0f;
        Range(-A, -B, A + 0.5f, B, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        // Post and rail round it, a gate of 1.75 m in the front between taller posts.
        RailRun(A - w, -B, A, -0.875f, 1.0f, PostStart | PostEnd | GateEnd);
        RailRun(A - w, 0.875f, A, B, 1.0f, PostStart | PostEnd | GateStart);
        RailRun(-A, -B, -A + w, B, 1.0f, PostStart | PostEnd);
        for (const float v0 : {-B, B - w}) RailRun(-A + w, v0, A - w, v0 + w, 1.0f, PostStart | PostEnd);
        float a = 0.0f, b = 0.0f;
        Range(-A + w, -1.0f, -A + w + 0.75f, 1.0f, a, b);
        Box(-A + w, -1.0f, -A + w + 0.75f, 1.0f, bottom, b + 0.5f, m.wood);
        Box(-A + w + 0.125f, -0.875f, -A + w + 0.625f, 0.875f, b + 0.25f, b + 0.5f, m.water);
        // A heap of hay in the back corner for the beasts.
        Range(-A + w, B - w - 1.25f, -A + w + 1.0f, B - w, a, b);
        Box(-A + w, B - w - 1.25f, -A + w + 1.0f, B - w, a - 0.25f, b + 0.75f, Hay());
    }

    /// The village's longhouse, its inn: one long hall with 2 doors to the street, 2 hearths, a long table with benches
    /// and a sign on a post.
    void Builder::Longhouse() {
        const float A = 3.5f, B = 8.0f, t = 0.5f;
        const Footing foot = Foundation(-A, -B, A, B, 1.0f, 1.5f, Support::Stone);
        const float floor = foot.floor, bottom = foot.bottom, eave = floor + 3.25f;
        Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, m.planks);
        Walls(A, B, 0.0f, t, bottom, eave, m.stone);
        const float pitch = 0.9f;
        Gable(0.0f, 0.0f, A + 0.375f, B, eave, pitch, R(1) < 0.6f ? Or(m.thatch, m.planks) : Or(m.roofTile, m.planks));
        {
            // Relief (settlements.md "Relief"): a plinth course, quoins, frames round the doors and the windows, beam ends
            // under the eaves, ivy up the back of some.
            const Faces F{A, B, 0.0f};
            Course(F, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
            Quoins(F, floor + 0.5f, eave, Or(m.graniteQuoin, m.stoneDark));
            for (const float v : {-4.0f, 4.0f}) DoorFrame(F, v - 0.625f, v + 0.625f, floor, floor + 2.25f);
            for (const float v : {-6.0f, -1.5f, 1.5f, 6.0f}) WindowFrame(F, 0, v - 0.5f, v + 0.5f, floor + 1.0f, floor + 1.75f);
            for (const float v : {-6.5f, -5.5f, -2.0f, 2.0f, 5.5f, 6.5f}) BeamEnds(F, {v}, eave);
            if (R(33) < 0.5f) Ivy(F, 1, -B + 1.0f, -2.5f, floor + 0.5f, eave - 0.5f, 440u);
        }
        for (const float v : {-4.0f, 4.0f}) {
            Door(A - 0.5f * t, v, 0.625f, 0.5f * t, floor, floor + 2.25f);
            Steps(foot, A + 1.5f, v, 0.625f, Or(m.stoneDark, m.stone));
        }
        for (const float v : {-6.0f, -1.5f, 1.5f, 6.0f}) Box(A - t, v - 0.5f, A, v + 0.5f, floor + 1.0f, floor + 1.75f, 0);
        Table(0.0f, 0.0f, 0.5f, 4.0f, floor, floor + 0.875f);
        for (const float u : {-1.25f, 0.875f}) Box(u, -3.5f, u + 0.375f, 3.5f, floor, floor + 0.5f, m.planks);
        for (const float v : {-4.5f, 4.5f}) Hearth(-A + t, v, floor, eave + pitch * 1.25f + 1.0f, -A + t);
        Box(A + 0.5f, -0.125f, A + 0.75f, 0.125f, bottom, floor + 3.0f, m.wood);
        Box(A + 0.5f, -0.375f, A + 0.75f, 0.375f, floor + 2.0f, floor + 2.75f, m.planks);
        Walk(A + 1.0f, -4.0f, floor, {{-A + t + 0.75f, -B + t + 0.75f}, {-A + t + 0.75f, B - t - 0.75f}});
        // The inn's counter across one end with barrels behind it and a shelf over it, a lantern high on each end wall.
        Box(-1.5f, -B + t + 0.625f, 1.5f, -B + t + 1.125f, floor, floor + 1.0f, m.planks);
        for (const float u : {-1.25f, -0.375f, 0.5f}) Barrel(u, -B + t, floor);
        Box(-1.5f, -B + t, 1.5f, -B + t + 0.375f, floor + 1.625f, floor + 1.75f, m.planks);
        Lantern(1.5f, -B + t, -1.0f, floor);
        Lantern(0.0f, B - t, 1.0f, floor);
        for (const float v : {5.5f, 6.5f}) Crate(1.75f, v, floor);
    }

    /// The smithy: stone back and side walls, the front open under an eave plate on 2 posts, a forge with coals and a
    /// brick chimney, an anvil on a block, a water trough.
    void Builder::Smithy() {
        const float A = 3.0f, B = 3.5f, t = 0.5f;
        const Footing foot = Foundation(-A, -B, A, B, 1.0f, 1.0f, Support::Stone);
        const float floor = foot.floor, bottom = foot.bottom, eave = floor + 3.0f;
        Steps(foot, A + 1.0f, 0.0f, 1.0f, Or(m.stoneDark, m.stone));
        Box(-A + t, -B + t, A, B - t, floor - 0.25f, floor, m.dirt);
        Box(-A, -B, -A + t, B, bottom, eave, m.stone);
        Box(-A + t, -B, A, -B + t, bottom, eave, m.stone);
        Box(-A + t, B - t, A, B, bottom, eave, m.stone);
        Box(A - 0.25f, -B + t, A, B - t, eave - 0.25f, eave, m.wood);
        for (const float v : {-1.25f, 1.25f}) Box(A - 0.25f, v - 0.125f, A, v + 0.125f, bottom, eave - 0.25f, m.wood);
        {
            // Relief: a plinth course round the 3 stone walls, quoins, beam ends under the eaves, ivy up a side of some.
            const Faces F{A, B, 0.0f};
            Proud(F, 1, -B - vs, B + vs, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
            Proud(F, 2, -A, A, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
            Proud(F, 3, -A, A, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
            Quoins(F, floor + 0.5f, eave, Or(m.graniteQuoin, m.stoneDark));
            for (const float v : {-2.0f, 0.0f, 2.0f}) BeamEnds(F, {v}, eave);
            if (R(33) < 0.5f) Ivy(F, R(34) < 0.5f ? 2 : 3, -A + 1.0f, A - 1.25f, floor + 0.5f, eave - 0.5f, 460u);
        }
        const float pitch = 0.8f;
        Gable(0.0f, 0.0f, A + 0.375f, B, eave, pitch, R(1) < 0.5f ? Or(m.slate, m.planks) : m.planks);
        // The forge in the back corner, its coals, its chimney.
        Box(-A + t, -B + t, -A + t + 1.25f, -B + t + 1.5f, floor, floor + 0.875f, m.stone);
        Box(-A + t + 0.25f, -B + t + 0.25f, -A + t + 1.0f, -B + t + 1.25f, floor + 0.875f, floor + 1.0f, Or(m.torch, m.charredWood));
        Box(-A + t, -B + t, -A + t + 0.75f, -B + t + 0.75f, floor + 2.0f, eave + pitch * 1.25f + 1.0f, Or(m.brick, m.stone));
        Box(0.5f, -0.25f, 1.0f, 0.25f, floor, floor + 0.5f, m.wood);
        Box(0.375f, -0.125f, 1.125f, 0.125f, floor + 0.5f, floor + 0.75f, m.iron);
        Box(-1.0f, 2.0f, 0.0f, B - t, floor, floor + 0.625f, m.wood);
        Box(-0.875f, 2.125f, -0.125f, B - t - 0.125f, floor + 0.25f, floor + 0.625f, m.water);
        Walk(A + 0.5f, 0.0f, floor, {{-A + t + 0.75f, 1.0f}});
        // The forge's glow, a tool shelf high on the back wall, a barrel of quench water by the front.
        Light(-A + t + 0.625f, -B + t + 0.75f, floor + 1.25f, glm::vec3(1.0f, 0.45f, 0.15f), 5.0f, 7.0f);
        Shelf(-A + t, -0.5f, 1.0f, floor + 2.125f);
        Barrel(1.25f, 2.375f, floor);
    }

    /// A well round a lined shaft at (cu, cv) with its curb on `floor`: 2 posts, a crossbeam, a small roof.
    void Builder::WellAt(float cu, float cv, float floor) {
        const float O = 1.0f, t = 0.375f, I = O - t, curb = floor + 0.875f, shaft = floor - 4.0f;
        Box(cu - I, cv - I, cu + I, cv + I, shaft + 1.0f, floor, 0);
        Box(cu - I, cv - I, cu + I, cv + I, shaft, shaft + 0.5f, m.stone);
        Box(cu - I, cv - I, cu + I, cv + I, shaft + 0.5f, shaft + 1.0f, m.water);
        Box(cu - O, cv - O, cu + O, cv - I, shaft, curb, m.stone);
        Box(cu - O, cv + I, cu + O, cv + O, shaft, curb, m.stone);
        Box(cu - O, cv - I, cu - I, cv + I, shaft, curb, m.stone);
        Box(cu + I, cv - I, cu + O, cv + I, shaft, curb, m.stone);
        const float T = curb + 1.75f, mid = 0.5f * (I + O);
        for (const float v : {-mid, mid}) Box(cu - 0.125f, cv + v - 0.125f, cu + 0.125f, cv + v + 0.125f, curb, T, m.wood);
        Box(cu - 0.125f, cv - O, cu + 0.125f, cv + O, T - 0.25f, T + 0.5f, m.wood);
        Gable(cu, cv, 1.0f, 1.25f, T - 0.125f, 0.7f, Or(m.slate, m.planks));
    }

    /// The village plaza and market (settlements.md "The town planner"): paving of 16 x 16 m cut level, its middle the spawn
    /// with nothing within 4 m of it; a well at (6.5, 6.5), 3 roofed stalls with counters along the back, crates and barrels.
    void Builder::Market() {
        const float S = 8.0f;
        const Footing foot = Foundation(-S, -S, S, S, 0.0f, 0.0f, Support::Earth);
        const float floor = foot.floor, bottom = foot.bottom;
        Box(-S, -S, S, S, floor - 0.25f, floor, Or(m.gravel, m.stone));
        WellAt(6.5f, 6.5f, floor);
        for (const float cv : {-4.0f, 0.0f, 4.0f}) {
            const float cu = -6.5f, eave = floor + 2.25f;
            for (const float u : {cu - 1.0f, cu + 0.75f}) {
                for (const float v : {cv - 1.25f, cv + 1.0f}) Box(u, v, u + 0.25f, v + 0.25f, bottom, eave, m.wood);
                Box(u, cv - 1.375f, u + 0.25f, cv + 1.375f, eave, eave + 0.25f, m.wood);
            }
            // Knee braces from each post up to its plate (settlements.md "Relief").
            for (const float u : {cu - 1.0f, cu + 0.75f}) {
                // Each runs a voxel into its plate, so the ends meet on whole voxels whatever the floor's height.
                Beam(u + 0.125f, cv - 1.0f, u + 0.125f, cv - 0.5f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
                Beam(u + 0.125f, cv + 1.0f, u + 0.125f, cv + 0.5f, 0.125f, eave - 0.5f, eave - 0.25f, m.wood, 0.375f);
            }
            Gable(cu, cv, 1.375f, 1.375f, eave + 0.25f, 0.6f, R(10u + uint32_t(cv + 8.0f)) < 0.5f ? Or(m.thatch, m.planks) : m.planks);
            Box(cu + 0.5f, cv - 1.0f, cu + 0.75f, cv + 1.0f, floor, floor + 0.875f, m.planks);
            // The stall's stock behind its counter: a crate and a barrel side by side.
            Box(cu - 0.5f, cv - 0.75f, cu + 0.25f, cv, floor, floor + 0.75f, m.planks);
            Barrel(cu - 0.5f, cv, floor);
        }
        for (const float u : {2.5f, 3.5f}) Box(u, -7.5f, u + 0.75f, -6.75f, floor, floor + 0.75f, m.planks);
        Box(2.625f, -7.375f, 3.125f, -6.875f, floor + 0.75f, floor + 1.25f, m.planks);
        for (const float u : {-1.0f, 0.0f}) Box(u, 6.75f, u + 0.75f, 7.5f, floor, floor + 1.0f, Or(m.oakIron, m.wood));
    }

    /// A village gate on a road (u along the road): 2 posts beside it with a lintel over it, and palisades of
    /// sharpened logs either side along v.
    void Builder::VillageGate() {
        float lo = 0.0f, hi = 0.0f;
        Range(-0.25f, -9.0f, 0.25f, 9.0f, lo, hi);
        m_Site.ground = lo;
        const float bottom = lo - kFoundation;
        float pLo = 0.0f, pHi = 0.0f;
        Range(-0.25f, -3.0f, 0.25f, 3.0f, pLo, pHi);
        const float top = pHi + 4.0f;
        for (const float v : {-3.0f, 2.5f}) Box(-0.25f, v, 0.25f, v + 0.5f, bottom, top, m.wood);
        Box(-0.25f, -3.0f, 0.25f, 3.0f, top, top + 0.375f, m.wood);
        for (const float v : {-3.0f, 2.5f}) Box(-0.125f, v + 0.125f, 0.125f, v + 0.375f, top + 0.375f, top + 0.625f, Or(m.torch, m.wood));
        for (const float s : {-1.0f, 1.0f})
            for (int k = 0; k < 12; ++k) {
                const float v0 = s > 0.0f ? 3.0f + 0.5f * float(k) : -3.5f - 0.5f * float(k), v1 = v0 + 0.5f;
                float a = 0.0f, b = 0.0f;
                Range(-0.25f, v0, 0.25f, v1, a, b);
                const float h = b + 2.5f + ((k & 1) ? 0.5f : 0.0f);
                Box(-0.25f, v0, 0.25f, v1, bottom, h, m.wood);
                // A sharpened tip: the middle of the log's thickness, its whole width (a taller neighbour meets it face to face).
                Box(-0.125f, v0, 0.125f, v1, h, h + 0.375f, m.wood);
            }
    }

    /// A barn (settlements.md "More structure types"): a stone plinth under plank walls, a wide door to the yard, a
    /// gable roof, hay stacked at the back.
    void Builder::Barn() {
        const float A = 3.5f, B = 5.0f, t = 0.5f;
        const Footing foot = Foundation(-A, -B, A, B, 1.0f, 1.5f, Support::Timber);
        const float floor = foot.floor, bottom = foot.bottom, plinth = floor + 1.0f, eave = floor + 4.0f;
        Steps(foot, A + 1.5f, 0.0f, 1.25f, m.planks);
        Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, m.dirt);
        Walls(A, B, 0.0f, t, bottom, plinth, m.stone);
        Walls(A, B, 0.0f, 0.25f, plinth, eave, m.planks);
        {
            // Relief: a plinth course, battens over the planks' joints, corner posts and a top plate a voxel proud, a
            // frame round the wide door, beam ends under the eaves.
            const Faces F{A, B, 0.0f};
            Course(F, bottom, floor + 0.5f, Or(m.stoneDark, m.stone));
            Course(F, eave - 0.25f, eave, m.wood);
            for (const float su : {-1.0f, 1.0f})
                for (const float sv : {-1.0f, 1.0f}) {
                    const float vEdge = sv * B, uEdge = su * A;
                    Proud(F, su > 0.0f ? 0 : 1, std::min(vEdge - sv * 0.375f, vEdge + sv * vs), std::max(vEdge - sv * 0.375f, vEdge + sv * vs), plinth, eave - 0.25f, m.wood);
                    Proud(F, sv > 0.0f ? 2 : 3, std::min(uEdge, uEdge - su * 0.375f), std::max(uEdge, uEdge - su * 0.375f), plinth, eave - 0.25f, m.wood);
                }
            for (float a = -B + 0.875f; a < B - 0.875f; a += 0.75f) {
                if (std::abs(a + 0.125f) >= 2.0f) Proud(F, 0, a, a + 0.25f, plinth, eave - 0.25f, m.wood);
                Proud(F, 1, a, a + 0.25f, plinth, eave - 0.25f, m.wood);
            }
            for (float a = -A + 0.875f; a < A - 0.875f; a += 0.75f)
                for (const int face : {2, 3}) Proud(F, face, a, a + 0.25f, plinth, eave - 0.25f, m.wood);
            DoorFrame(F, -1.25f, 1.25f, floor, floor + 3.0f);
            for (const float v : {-4.125f, -3.375f, 2.625f, 3.375f}) Proud(F, 0, v, v + 0.25f, eave - 0.25f, eave, m.wood, 0.375f);
            for (const float v : {-4.125f, -3.375f, 2.625f, 3.375f}) Proud(F, 1, v, v + 0.25f, eave - 0.25f, eave, m.wood, 0.375f);
        }
        Gable(0.0f, 0.0f, A + 0.375f, B, eave, 0.9f, R(1) < 0.6f ? Or(m.thatch, m.planks) : m.planks);
        Door(A - 0.25f, 0.0f, 1.25f, 0.25f, floor, floor + 3.0f);
        const uint8_t hay = Hay();
        Box(-A + t, -B + t, -A + t + 1.5f, -B + t + 3.0f, floor, floor + 1.5f, hay);
        Box(-A + t, -B + t, -A + t + 1.0f, -B + t + 2.0f, floor + 1.5f, floor + 2.375f, hay);
        Barrel(A - t - 0.625f, B - t - 0.625f, floor);
        Walk(A + 1.0f, 0.0f, floor, {{-A + t + 0.5f, B - t - 0.5f}});
        // The hay loft (settlements.md "Fences and hay"): a plank deck over the back half between the plank walls, its front
        // edge on a beam and 2 posts, 2.375 m over the floor so a walk passes under it; bales in 2 layers along its back.
        const float deck = floor + 2.375f, inner = A - 0.25f, side = B - 0.25f;
        Box(-inner, -side, -0.5f, side, deck, deck + 0.125f, m.planks);
        Box(-0.75f, -side, -0.5f, side, deck - 0.25f, deck, m.wood);
        for (const float v : {-2.125f, 1.875f}) Box(-0.75f, v, -0.5f, v + 0.25f, floor, deck - 0.25f, m.wood);
        for (const float s : {-1.0f, 1.0f}) {
            for (int k = 0; k < 5; ++k) {
                const float v0 = s < 0.0f ? -side + 0.75f * float(k) : side - 0.5f - 0.75f * float(k);
                Bale(-inner, v0, deck + 0.125f, true);
            }
            for (int k = 0; k < 4; ++k) {
                const float v0 = s < 0.0f ? -side + 0.375f + 0.75f * float(k) : side - 0.875f - 0.75f * float(k);
                Bale(-inner, v0, deck + 0.625f, true);
            }
        }
        // A hay cart inside by the door: a plank bed on 2 wheels and 2 legs, side boards, a load of hay.
        const float c0 = 0.0f, c1 = 2.0f, cv0 = B - t - 1.875f, cv1 = cv0 + 1.25f;
        Box(c0, cv0, c1, cv1, floor + 0.5f, floor + 0.625f, m.planks);
        for (const float u : {c0, c1 - 0.25f}) Box(u, cv0 + 0.5f, u + 0.25f, cv0 + 0.75f, floor, floor + 0.5f, m.wood);
        Box(0.625f, cv0 - 0.125f, 1.375f, cv0, floor, floor + 0.75f, m.wood);
        Box(0.625f, cv1, 1.375f, cv1 + 0.125f, floor, floor + 0.75f, m.wood);
        for (const float v : {cv0, cv1 - 0.125f}) Box(c0, v, c1, v + 0.125f, floor + 0.625f, floor + 1.0f, m.planks);
        Box(c0, cv0 + 0.125f, c1, cv1 - 0.125f, floor + 0.625f, floor + 1.5f, hay);
        // Bales stacked against the outside of a side wall, on the pad.
        for (int k = 0; k < 3; ++k) Bale(-2.75f + 1.25f * float(k), B, floor, true);
        for (int k = 0; k < 2; ++k) Bale(-2.125f + 1.25f * float(k), B, floor + 0.5f, true);
    }

    /// The Ledgerwards' chapter house (settlements.md "More structure types"; setting.md 4.2: no real sacred forms): a
    /// stone hall with a door in its long front, a granite tally block at the back, benches, 2 lanterns, and a stone
    /// chime tower at one front corner with an open belfry, a pyramid roof and an iron bell.
    void Builder::Chapel() {
        const float A = 3.0f, B = 4.5f, t = 0.5f;
        // The footprint holds the chime tower 1 m off the front corner: its yard is part of the pad.
        const Footing foot = Foundation(-A, -B - 2.5f, A, B, 0.5f, 1.5f, Support::Stone);
        const float floor = foot.floor, bottom = foot.bottom, eave = floor + 4.0f;
        const uint8_t granite = Or(m.granite, m.stoneDark);
        Steps(foot, A + 1.5f, 0.0f, 0.625f, granite);
        Box(-A + t, -B + t, A - t, B - t, floor - 0.25f, floor, Or(m.gravel, m.stone));
        Walls(A, B, 0.0f, t, bottom, eave, Or(m.ashlar, m.stone));
        {
            // Relief: a granite plinth course, quoins, a corbel course under the eaves, frames round the door and the
            // tall windows; the tower's own plinth and quoins.
            const Faces F{A, B, 0.0f};
            Course(F, bottom, floor + 0.5f, granite);
            Quoins(F, floor + 0.5f, eave - 0.25f, Or(m.graniteQuoin, granite));
            Course(F, eave - 0.25f, eave, granite);
            DoorFrame(F, -0.625f, 0.625f, floor, floor + 2.5f);
            for (const float v : {-2.5f, 2.5f}) WindowFrame(F, 0, v - 0.375f, v + 0.375f, floor + 1.25f, floor + 2.75f);
            const Faces T{1.0f, 0.75f, -B - 1.75f, A - 1.0f};
            Course(T, bottom, floor + 0.5f, granite);
            Quoins(T, floor + 0.5f, eave + 1.5f, Or(m.graniteQuoin, granite));
        }
        Gable(0.0f, 0.0f, A + 0.375f, B, eave, 0.9f, Or(m.slate, m.planks));
        Door(A - 0.5f * t, 0.0f, 0.625f, 0.5f * t, floor, floor + 2.5f);
        for (const float v : {-2.5f, 2.5f}) Box(A - t, v - 0.375f, A, v + 0.375f, floor + 1.25f, floor + 2.75f, 0);
        // The tally block and its slab against the back wall, 2 rows of benches with an aisle to it.
        Box(-A + t, -0.75f, -A + t + 0.75f, 0.75f, floor, floor + 1.0f, granite);
        Box(-A + t, -1.0f, -A + t + 1.0f, 1.0f, floor + 1.0f, floor + 1.25f, granite);
        for (const float u : {-0.75f, 0.75f})
            for (const float s : {-1.0f, 1.0f}) Box(u, s < 0.0f ? -B + t + 0.5f : 0.75f, u + 0.375f, s < 0.0f ? -0.75f : B - t - 0.5f, floor, floor + 0.5f, m.planks);
        Lantern(-1.0f, -B + t, -1.0f, floor, 2.5f);
        Lantern(-1.0f, B - t, 1.0f, floor, 2.5f);
        // The chime tower 1 m off the front corner (v < 0): stone to 2 m over the eave, then 4 posts, a pyramid roof.
        const float T = eave + 2.0f, top = T + 2.0f;
        const float c1 = -B - 1.0f, c0 = c1 - 1.5f;   // the tower's faces along v
        Box(A - 2.0f, c0, A, c1, bottom, T, Or(m.ashlar, m.stone));
        for (const float u : {A - 2.0f, A - 0.25f})
            for (const float v : {c0, c1 - 0.25f}) Box(u, v, u + 0.25f, v + 0.25f, T, top, m.wood);
        Box(A - 2.0f, c0, A, c1, top, top + 0.25f, m.wood);
        Pyramid(A - 1.0f, c0 + 0.75f, 1.0f, top + 0.125f, 1.0f, Or(m.slate, m.planks));
        Box(A - 1.25f, c0 + 0.5f, A - 0.75f, c0 + 1.0f, T + 0.75f, top, m.iron);
        Walk(A + 1.0f, 0.0f, floor, {{-A + t + 1.25f, B - t - 0.5f}, {-A + t + 1.25f, -B + t + 0.5f}});
    }

    /// An arc of the village ring (settlements.md "The village ring"): a dry-stone wall in pieces of about 1 m along each
    /// chord, each on its own ground (a footing course 1 voxel proud, a ragged top, a timber post through every third
    /// piece), gates where the routes cross (2 posts, and a lintel over a road), breaches (a gap of 4 pieces with low
    /// rubble, broken stumps either side, a fallen section lying outward), and a shallow ditch outside in 3 bands (0.3,
    /// 0.6 and 0.3 m deep). Nothing within 3.5 m of a route, nothing in water.
    void Builder::VillageWall() {
        RingSpec preset;
        if (m_Ring == nullptr) {
            // The bench's arc: 4 chords of a ring of 70 m whose middle vertex is the site, a road gate there.
            preset.radii = glm::vec2(70.0f);
            const int c0 = m_Site.turn * (kRingChords / 4);
            preset.centre = m_Site.at - RingDirections()[size_t(c0)] * preset.radii;
            preset.k0 = c0 - 2;
            preset.k1 = c0 + 2;
            preset.openings.push_back({m_Site.at, 2.5f, true});
            preset.preset = true;
            m_Ring = &preset;
        }
        const RingSpec& rs = *m_Ring;
        const auto& dirs = RingDirections();
        const auto vertex = [&](int k) { return rs.centre + dirs[size_t(((k % kRingChords) + kRingChords) % kRingChords)] * rs.radii; };
        const auto L = [&](glm::vec2 w) { return Turned((4 - m_Site.turn) & 3, w - m_Site.at); };
        const auto ground = [&](glm::vec2 w) { return LandHeight(m_Map, m_Land, w.x, w.y); };
        const auto wet = [&](glm::vec2 w) { return LandWaterLevel(m_Map, m_Land, w.x, w.y) > kNoLandWater; };
        const auto nearRoute = [&](glm::vec2 w, float r) {
            for (const glm::vec2& p : rs.clear)
                if ((p.x - w.x) * (p.x - w.x) + (p.y - w.y) * (p.y - w.y) < r * r) return true;
            return false;
        };
        enum class Piece : uint8_t { Wall, Stump, Breach, Gate, Clear };
        struct Run {
            glm::vec2 a, b, out;
            Piece piece;
            int opening;
            float lo, hi;
        };
        std::vector<Run> runs;
        float lowest = 1.0e30f;
        for (int k = rs.k0; k < rs.k1; ++k) {
            const glm::vec2 a = vertex(k), b = vertex(k + 1), mid = 0.5f * (a + b);
            const glm::vec2 chord = b - a;
            const float len = std::sqrt(chord.x * chord.x + chord.y * chord.y);
            // Out: the chord's normal away from the middle.
            glm::vec2 out = glm::vec2(chord.y, -chord.x) / len;
            if (out.x * (mid.x - rs.centre.x) + out.y * (mid.y - rs.centre.y) < 0.0f) out = -out;
            const int n = Pieces(len, 1.0f);
            // A breach on every eighth chord and about 1 in 12 of the others, with no opening near it: its middle 4 pieces,
            // a stump either side. So no one walks far along the wall to a way through.
            bool opened = false;
            for (const RingOpening& o : rs.openings) {
                const glm::vec2 d = o.at - mid;
                if (d.x * d.x + d.y * d.y < (0.5f * len + 6.0f) * (0.5f * len + 6.0f)) opened = true;
            }
            const int chordIndex = ((k % kRingChords) + kRingChords) % kRingChords;
            const uint32_t ck = Hash32(m_Hash + 0x7269u + uint32_t(chordIndex) * 2654435761u);
            const bool breached = !opened && n >= 6 && (rs.preset ? k == rs.k0 : chordIndex % 8 == 4 || ck % 12u == 0u);
            const int b0 = n / 2 - 2;
            for (int i = 0; i < n; ++i) {
                const glm::vec2 p0 = a + chord * (float(i) / float(n)), p1 = a + chord * (float(i + 1) / float(n));
                const glm::vec2 pm = 0.5f * (p0 + p1);
                Run r{p0, p1, out, Piece::Wall, -1, 0.0f, 0.0f};
                for (size_t o = 0; o < rs.openings.size(); ++o) {
                    const glm::vec2 d = rs.openings[o].at - pm;
                    if (d.x * d.x + d.y * d.y < (rs.openings[o].half + 0.5f) * (rs.openings[o].half + 0.5f)) {
                        r.piece = Piece::Gate;
                        r.opening = int(o);
                    }
                }
                if (r.piece == Piece::Wall && (wet(pm) || wet(p0) || wet(p1) || nearRoute(pm, 3.5f))) r.piece = Piece::Clear;
                if (r.piece == Piece::Wall && breached && i >= b0 - 1 && i <= b0 + 4) r.piece = (i >= b0 && i <= b0 + 3) ? Piece::Breach : Piece::Stump;
                r.lo = 1.0e30f;
                r.hi = -1.0e30f;
                for (const glm::vec2 q : {p0, p1, pm, pm + out * 0.5f, pm - out * 0.5f}) {
                    r.lo = std::min(r.lo, ground(q));
                    r.hi = std::max(r.hi, ground(q));
                }
                lowest = std::min(lowest, r.lo);
                runs.push_back(r);
            }
        }
        // The site's ground: the lowest under what it builds; an arc that builds no wall is no site.
        lowest = 1.0e30f;
        for (const Run& r : runs)
            if (r.piece == Piece::Wall || r.piece == Piece::Stump) lowest = std::min(lowest, r.lo);
        if (lowest > 1.0e29f) {
            if (m_Ring == &preset) m_Ring = nullptr;
            return;
        }
        m_Site.ground = lowest;
        const uint8_t stone = m.stone, dark = Or(m.stoneDark, m.stone), rubble = Or(m.rubbleCore, m.stoneDark);
        const auto beam = [&](glm::vec2 p, glm::vec2 q, float half, float y0, float y1, uint8_t id) {
            const glm::vec2 a = L(p), b = L(q);
            Beam(a.x, a.y, b.x, b.y, half, y0, y1, id);
        };
        for (size_t i = 0; i < runs.size(); ++i) {
            const Run& r = runs[i];
            const float bottom = r.lo - kFoundation;
            const float rag = R(900u + uint32_t(i));
            if (r.piece == Piece::Wall) {
                const float top = r.hi + 1.75f + 0.375f * rag;
                beam(r.a, r.b, 0.5f, bottom, r.hi + 0.375f, dark);          // the footing course, a voxel proud
                beam(r.a, r.b, 0.375f, r.hi + 0.375f, top, stone);
                if (i % 3 == 0) {
                    // A timber post set through the wall, standing out of its top and a voxel proud of both faces.
                    const glm::vec2 d = (r.b - r.a) * (0.375f / std::sqrt((r.b - r.a).x * (r.b - r.a).x + (r.b - r.a).y * (r.b - r.a).y));
                    beam(r.a, r.a + d, 0.5f, r.hi + 0.375f, top + 0.625f, m.wood);
                }
            } else if (r.piece == Piece::Stump) {
                beam(r.a, r.b, 0.5f, bottom, r.hi + 0.375f, dark);
                beam(r.a, r.b, 0.375f, r.hi + 0.375f, r.hi + 0.625f + 0.75f * rag, stone);
                // Rubble fallen from the broken top at its foot, inside and outside, beside the breach's way through.
                for (const float s : {-1.0f, 1.0f}) {
                    const glm::vec2 foot = 0.5f * (r.a + r.b) + r.out * (s * 0.5f), end = foot + r.out * (s * 0.75f);
                    const float g0 = std::min(ground(foot), ground(end)), g1 = std::max(ground(foot), ground(end));
                    beam(foot, end, 0.375f, g0 - 0.5f, g1 + 0.375f, rubble);
                }
            }
        }
        // Gates: a post at each end of a run of opening pieces, a lintel over a road; the walk's targets.
        glm::vec2 inside(0.0f);
        bool haveInside = false;
        std::vector<glm::vec2> targets;
        for (size_t i = 0; i < runs.size(); ++i) {
            if (runs[i].piece != Piece::Gate || (i > 0 && runs[i - 1].piece == Piece::Gate)) continue;
            size_t j = i;
            while (j + 1 < runs.size() && runs[j + 1].piece == Piece::Gate) ++j;
            const glm::vec2 e1 = runs[i].a, e2 = runs[j].b;
            const RingOpening& o = rs.openings[size_t(runs[i].opening)];
            float lo = 1.0e30f, hi = -1.0e30f;
            for (size_t k = i; k <= j; ++k) {
                lo = std::min(lo, runs[k].lo);
                hi = std::max(hi, runs[k].hi);
            }
            const float top = hi + (o.road ? 4.25f : 2.75f);
            const glm::vec2 along = (e2 - e1) / std::sqrt((e2 - e1).x * (e2 - e1).x + (e2 - e1).y * (e2 - e1).y);
            if (i > 0) beam(e1 - along * 0.5f, e1, 0.5f, lo - kFoundation, top + 0.25f, m.wood);
            if (j + 1 < runs.size()) beam(e2, e2 + along * 0.5f, 0.5f, lo - kFoundation, top + 0.25f, m.wood);
            if (o.road && i > 0 && j + 1 < runs.size()) beam(e1, e2, 0.375f, top - 0.375f, top, m.wood);
            const glm::vec2 mid = 0.5f * (e1 + e2);
            targets.push_back(mid);
            m_Site.gates.emplace_back(mid.x, ground(mid), mid.y);
            m_Site.gateSpans.push_back({e1, e2, lo, o.road});
            if (!haveInside) {
                inside = mid - runs[i].out * 5.0f;
                targets.push_back(mid + runs[i].out * 6.5f);
                haveInside = true;
            }
        }
        // Breaches: a fallen section of wall lying outward from the first stump; the breach's middle is a target.
        for (size_t i = 0; i + 1 < runs.size(); ++i) {
            if (runs[i].piece != Piece::Stump || runs[i + 1].piece != Piece::Breach) continue;
            const glm::vec2 foot = runs[i].b + runs[i].out * 0.75f, end = foot + runs[i].out * 2.5f;
            const float g = std::min(ground(foot), ground(end));
            beam(foot, end, 0.375f, g - 0.5f, std::max(ground(foot), ground(end)) + 0.5f, stone);
            size_t j = i + 1;
            while (j + 1 < runs.size() && runs[j + 1].piece == Piece::Breach) ++j;
            const glm::vec2 mid = 0.5f * (runs[i + 1].a + runs[j].b);
            targets.push_back(mid);
            if (!haveInside) {
                inside = mid - runs[i].out * 5.0f;
                targets.push_back(mid + runs[i].out * 6.5f);
                haveInside = true;
            }
        }
        // The ditch outside, in 3 bands; none at a gate or by a route, none in water.
        static constexpr float kBand[3][3] = {{2.25f, 0.5f, 0.3125f}, {3.5f, 0.75f, 0.625f}, {4.75f, 0.5f, 0.3125f}};
        for (const Run& r : runs) {
            if (r.piece == Piece::Gate || r.piece == Piece::Clear) continue;
            const glm::vec2 along = (r.b - r.a) / std::sqrt((r.b - r.a).x * (r.b - r.a).x + (r.b - r.a).y * (r.b - r.a).y);
            for (const auto& band : kBand) {
                const glm::vec2 p = r.a + r.out * band[0] - along * 0.25f, q = r.b + r.out * band[0] + along * 0.25f;
                const glm::vec2 pm = 0.5f * (p + q);
                if (wet(p) || wet(q) || wet(pm) || nearRoute(pm, 4.0f)) continue;
                // Only on gentle ground: the bands' steps stay under a stride where the slope across them is under 1 in 8.
                const glm::vec2 c = 0.5f * (r.a + r.b);
                if (std::abs(ground(c + r.out * 5.25f) - ground(c + r.out * 1.75f)) > 3.5f * 0.125f) continue;
                const float g0 = std::min(std::min(ground(p), ground(q)), ground(pm));
                const float g1 = std::max(std::max(ground(p), ground(q)), ground(pm));
                beam(p, q, band[1], g0 - band[2], g1 + 4.0f, 0);
            }
        }
        if (haveInside) {
            m_Site.plan.walkFrom = glm::vec3(inside.x, ground(inside), inside.y);
            for (const glm::vec2& t : targets) m_Site.plan.walkTargets.emplace_back(t.x, ground(t), t.y);
        }
        if (m_Ring == &preset) m_Ring = nullptr;
    }
}

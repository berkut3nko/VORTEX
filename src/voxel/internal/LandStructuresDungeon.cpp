module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <bit>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The goblin mine of the Builder (LandBuilder.cppm; goblin-mines.md "The plan"): planned in the cave only.

namespace vortex::voxel::landbuild {

    // Heights over F, the floor of the shift hall and the ledge: the Great Dig's and its side halls' floor, and the Mother
    // Lode's.
    constexpr float kDig = -8.0f, kLode = -12.0f;
    // [trap-1] The swinging log where the low drift starts (traps.md): its pivot across the passage under a beam, the log
    // swinging along it. The passage is 2.5 m wide there.
    constexpr float kLogU = 44.0f, kLogPivot = 2.375f;   // the beam 0.125 m under the roof (no top under the ground)

    /// The goblin mine (goblin-mines.md "The level design"). The frame's middle is the shift hall's (the cave's chamber on
    /// the map), +u into the hill, F the floor of the shift hall. On the map the cave's own tunnel is the adit, the yard
    /// before its mouth. Off the map (a bench preset) the halls are dug under the ground and a ramp of 1 in 2.5 climbs 30 m
    /// to the yard. One way goes round: the ledge at F, the ramp, the Great Dig at F - 8, the low drift, the Mother Lode at
    /// F - 12, and the back stair up to the gallery over the Dig that ends in a drop onto the ramp.
    void Builder::GoblinDungeon() {
        const LandCave& cave = m_Map.cave;
        const glm::vec2 chamber = m_Land.origin + glm::vec2(cave.x[1], cave.z[1]);
        const glm::vec2 offset = m_Site.at - chamber;
        const bool inCave = cave.placed && offset.x * offset.x + offset.y * offset.y < 1.0f;
        const auto snap = [&](float y) { return std::floor(y / vs + 0.5f) * vs; };
        constexpr float kDoor = -5.0f, kRamp = 30.0f, kGrade = 2.5f;
        const float F = inCave ? snap(cave.y[1] - 0.55f * cave.radius) : snap(G(kDoor - kRamp, 0.0f) - kRamp / kGrade);
        const float D = F + kDig, L = F + kLode;
        m_Site.ground = F;

        // A place of the mine: its air for the cameras and the tests (FortPlan::rooms).
        const auto room = [&](const char* name, glm::vec3 lo, glm::vec3 hi, glm::vec3 eye, glm::vec3 look) {
            const glm::vec2 a = W(lo.x, lo.y), b = W(hi.x, hi.y), e = W(eye.x, eye.y), l = W(look.x, look.y);
            FortRoom r;
            r.name = name;
            r.box = {glm::vec3(std::min(a.x, b.x), lo.z, std::min(a.y, b.y)), glm::vec3(std::max(a.x, b.x), hi.z, std::max(a.y, b.y))};
            r.eye = {e.x, eye.z, e.y};
            r.look = {l.x, look.z, l.y};
            r.floor = lo.z;
            m_Site.plan.rooms.push_back(r);
        };
        const auto at = [&](float u, float v, float y) {
            const glm::vec2 p = W(u, v);
            return glm::vec3(p.x, y, p.y);
        };

        // The halls: (u, v, height over F), and the passages between them.
        RockOver(-7.0f, -18.0f, 11.0f, 18.0f, F - 1.0f, F + 8.0f);
        RockOver(10.0f, -14.0f, 56.0f, 16.5f, L - 1.0f, D + 20.0f);
        RockOver(18.0f, 14.0f, 42.0f, 32.0f, D - 1.0f, D + 8.0f);
        RockOver(24.0f, -34.0f, 44.0f, -14.0f, D - 1.0f, D + 12.0f);
        RockOver(52.0f, -13.0f, 82.5f, 13.0f, L - 1.0f, L + 17.0f);
        Hall(-5.0f, -6.0f, 9.0f, 6.0f, F, 6.0f, 0.75f, 2.0f);            // the shift hall (the chamber)
        Hall(-4.0f, 8.0f, 5.0f, 16.0f, F, 4.0f, 0.5f, 1.0f);             // the bunks
        Hall(-4.0f, -16.0f, 5.0f, -8.0f, F, 4.0f, 0.5f, 1.0f);           // the store
        Hall(12.0f, -12.0f, 42.0f, 12.0f, D, 17.0f, 1.0f, 5.0f);         // the Great Dig
        Hall(20.0f, 16.0f, 40.0f, 30.0f, D, 5.0f, 1.0f, 1.5f);           // the pillar gallery
        Hall(26.0f, -32.0f, 42.0f, -16.0f, D, 9.0f, 1.0f, 3.0f);         // the smelter
        Hall(54.0f, -11.0f, 80.0f, 11.0f, L, 14.0f, 1.0f, 4.0f);         // the Mother Lode
        Cell(-2.0f, 6.0f, 2.0f, 8.0f, F, 3.25f);                         // the shift hall to the bunks and the store
        Cell(-2.0f, -8.0f, 2.0f, -6.0f, F, 3.25f);
        Cell(9.0f, -4.0f, 12.0f, 4.0f, F, 5.0f);                         // ... and to the ledge
        Cell(5.0f, 9.0f, 12.0f, 12.0f, F, 3.0f);                         // the bunks' and the store's own ways to the ledge
        Cell(5.0f, -12.0f, 12.0f, -9.0f, F, 3.0f);

        // The ledge across the Dig's entrance side at F, and the rock ramp from it along the +v wall: 1 in 2.5.
        Box(11.0f, -12.0f, 15.0f, 12.0f, D - 0.5f, F, m.stone);
        Beam(15.0f, 11.0f, 35.0f, 11.0f, 2.0f, D - 0.5f, F, m.stone, kDig);
        // The gallery's 2 mouths: one under the ramp, one past its foot; the smelter's 2.
        Cell(20.0f, 9.0f, 24.0f, 16.0f, D, 3.0f);
        Cell(36.0f, 12.0f, 40.0f, 16.0f, D, 3.5f);
        Cell(28.5f, -16.0f, 32.5f, -12.0f, D, 4.0f);
        Cell(36.5f, -16.0f, 40.5f, -12.0f, D, 4.0f);

        // The low drift: the log's narrow place, then a ramp of 1 in 2 down to the Lode.
        Cell(42.0f, -2.0f, 43.0f, 2.0f, D, 3.5f);
        Cell(43.0f, -1.25f, 45.0f, 1.25f, D, kLogPivot + 0.375f);
        Cell(45.0f, -2.0f, 46.0f, 2.0f, D, 3.5f);
        Beam(46.0f, 0.0f, 54.0f, 0.0f, 2.0f, D - kFoundation, D, m.stone, kLode - kDig);
        Beam(46.0f, 0.0f, 54.0f, 0.0f, 2.0f, D, D + 3.5f, 0, kLode - kDig);
        Box(53.0f, -2.0f, 54.0f, 2.0f, L + 1.0f, L + 4.25f, 0);   // a clean mouth: a slope meets the rough wall in crumbs

        // The back stair in the rock between the Lode and the Dig: 3 flights of 4 m, then a gallery at F along the Dig's +v
        // wall, open to it, that ends over the rock ramp: a drop of 2 to 3 m, so it is a way out and no way in. A plank wall
        // shuts the stair's head.
        Cell(51.0f, 4.0f, 54.0f, 6.0f, L, 2.75f);
        const auto flight = [&](float u0, float u1, float v0, float y0) {
            // 16 steps of 0.25 m from u0 (low) to u1, and the air over them.
            const float tread = (u1 - u0) / 16.0f;
            for (int k = 0; k < 16; ++k) {
                const float a = u0 + tread * float(k), b = a + tread, y = y0 + 0.25f * float(k + 1);
                Box(std::min(a, b), v0, std::max(a, b), v0 + 2.0f, y - 1.0f, y, m.stone);
                Box(std::min(a, b), v0, std::max(a, b), v0 + 2.0f, y, y + 2.75f, 0);
            }
        };
        flight(51.0f, 45.0f, 4.0f, L);
        Cell(43.25f, 4.0f, 45.0f, 9.0f, D, 2.75f);
        flight(45.0f, 51.0f, 7.0f, D);
        Cell(51.0f, 7.0f, 52.75f, 12.0f, D + 4.0f, 2.75f);
        flight(51.0f, 45.0f, 10.0f, D + 4.0f);
        Cell(43.25f, 10.0f, 45.0f, 14.5f, F, 2.75f);   // past the metre that the Dig's rough wall takes
        Box(20.0f, 12.0f, 43.25f, 14.5f, F - 1.0f, F, m.stone);
        Box(20.0f, 12.0f, 43.25f, 14.5f, F, F + 3.0f, 0);

        // Rock left standing: 6 pillars in the gallery, 4 in the Lode, up through the rough roof.
        const uint8_t dark = Or(m.stoneDark, m.stone);
        for (const float u : {24.5f, 29.0f, 33.5f})
            for (const float v : {19.5f, 24.5f}) {
                Pillar(u, v, u + 2.5f, v + 2.5f, D, D + 6.0f, dark);
                Box(u - 0.25f, v - 0.25f, u + 2.75f, v + 2.75f, D, D + 0.75f, dark);
            }
        for (const float u : {61.0f, 69.0f})
            for (const float v : {-7.0f, 5.0f}) {
                Pillar(u, v, u + 2.0f, v + 2.0f, L, L + 15.0f, dark);
                Box(u - 0.25f, v - 0.25f, u + 2.25f, v + 2.25f, L, L + 1.0f, dark);
            }

        MineYardAndAdit(F, inCave);
        MineTimber(F);
        MineGear(F);
        MineStory(F);

        // The places, for the cameras (goblin-mines.md "The visual style") and the tests: (u, v, height).
        room("shift", {-5, -6, F}, {9, 6, F + 6}, {-3.5f, 0, F + 1.6f}, {9, 0, F + 1.2f});
        room("bunks", {-4, 8, F}, {5, 16, F + 4}, {0, 8.5f, F + 1.6f}, {1, 15, F + 1});
        room("store", {-4, -16, F}, {5, -8, F + 4}, {0, -8.5f, F + 1.6f}, {1, -15, F + 1});
        room("dig", {12, -12, D}, {42, 12, F + 9}, {14.5f, 1.75f, F + 1.6f}, {36, -2, D + 3.5f});
        room("scaffold", {15, -12, D}, {27.5f, -8.75f, F + 5}, {34, 4, D + 1.6f}, {21, -11, D + 5.5f});
        room("gallery", {20, 16, D}, {40, 30, D + 5}, {37.75f, 23.5f, D + 1.6f}, {22, 22.5f, D + 1.5f});
        room("smelter", {26, -32, D}, {42, -16, D + 9}, {31, -16.25f, D + 1.6f}, {34.5f, -30, D + 2.5f});
        room("drift", {42, -2, D}, {46, 2, D + 3.5f}, {40.5f, 0.5f, D + 1.6f}, {54, 0, L + 1});
        room("lode", {54, -11, L}, {80, 11, F + 2}, {54.5f, -1.5f, L + 1.7f}, {79, 1, L + 4.5f});
        room("stair", {43.25f, 4, L}, {54, 12, F + 2.75f}, {50, 5, L + 2.5f}, {45, 5, D + 1});
        room("gallery-walk", {20, 12, F}, {43, 14.5f, F + 3}, {40, 13, F + 1.6f}, {20, 2, D + 2});

        // The reach check: from the yard to every hall, both ends of each ramp, every deck, and the back stair behind its
        // plank wall (from the Lode).
        for (const glm::vec3 t : {glm::vec3(2, 0, F), glm::vec3(0, 12, F), glm::vec3(0, -12, F), glm::vec3(13.5f, 0, F), glm::vec3(13.5f, 10.5f, F),
                                  glm::vec3(36.5f, 10.5f, D), glm::vec3(28, 0, D), glm::vec3(21, -11, D + 2.75f), glm::vec3(21, -11, D + 5.375f),
                                  glm::vec3(21, -11, F), glm::vec3(25, -11, F + 2.625f), glm::vec3(28, 23, D), glm::vec3(38, 18, D),
                                  glm::vec3(30.5f, -20, D), glm::vec3(40, -18, D), glm::vec3(44, 0, D), glm::vec3(56, 0, L), glm::vec3(67, 0, L),
                                  glm::vec3(65, -10, L + 5.125f), glm::vec3(44, 6.5f, D), glm::vec3(44, 12, F)})
            m_Site.plan.walkTargets.push_back(at(t.x, t.y, t.z));
        // Where the goblins stand, the chief last: the shift hall, the bunks, the Dig, the gallery, the smelter, the Lode.
        for (const glm::vec3 t : {glm::vec3(4, 2, F), glm::vec3(6, -2.5f, F), glm::vec3(1, 11, F), glm::vec3(24, -4, D), glm::vec3(30, 3, D),
                                  glm::vec3(37, -2, D), glm::vec3(31.5f, 23, D), glm::vec3(31, -20, D), glm::vec3(36, -23, D), glm::vec3(66, -3, L),
                                  glm::vec3(66, 4, L), glm::vec3(71, 0, L)})
            m_Site.homes.push_back(at(t.x, t.y, t.z));
        for (const glm::vec3 t : {glm::vec3(2, 0, F), glm::vec3(13.5f, 0, F), glm::vec3(13.5f, 10.5f, F), glm::vec3(36.5f, 10.0f, D),
                                  glm::vec3(33, 0, D), glm::vec3(30.5f, -10, D), glm::vec3(30.5f, -20, D), glm::vec3(30.5f, -10, D), glm::vec3(40.5f, 0, D),
                                  glm::vec3(56, 0, L), glm::vec3(67, 0, L)})
            m_Site.way.push_back(at(t.x, t.y, t.z));
    }

    /// The yard and the adit: the headframe over the way in, the palisade with its totems, a spoil heap and a fallen shed
    /// outside; timber sets every 2.5 m with a lamp at every third and the cart track inside, down to the shift hall.
    void Builder::MineYardAndAdit(float F, bool inCave) {
        const LandCave& cave = m_Map.cave;
        const auto snap = [&](float y) { return std::floor(y / vs + 0.5f) * vs; };
        constexpr float kDoor = -5.0f, kRamp = 30.0f, kGrade = 2.5f;
        glm::vec2 mouth(kDoor - kRamp, 0.0f), end(kDoor, 0.0f);
        float sill = F + kRamp / kGrade, half = 1.75f;
        if (inCave) {
            mouth = Turned((4 - m_Site.turn) & 3, m_Land.origin + glm::vec2(cave.x[0], cave.z[0]) - m_Site.at);
            mouth = {snap(mouth.x), snap(mouth.y)};
            // The cave's floor falls evenly from its mouth to the chamber's middle; the adit ends where the hall starts.
            sill = cave.y[0] - 0.55f * cave.radius;
            const float t = (kDoor - mouth.x) / (0.0f - mouth.x);
            end = mouth + (glm::vec2(0.0f) - mouth) * t;
        } else {
            Beam(end.x, end.y, mouth.x, mouth.y, 1.875f, F - kFoundation, F, m.stone, kRamp / kGrade);
            Beam(end.x, end.y, mouth.x, mouth.y, 1.875f, F, F + 3.25f, 0, kRamp / kGrade);
        }
        Box(kDoor - 1.0f, snap(end.y) - 2.0f, kDoor, snap(end.y) + 2.0f, F + 1.0f, F + 3.75f, 0);   // the adit's clean mouth
        const float foot = inCave ? sill + (F - sill) * (kDoor - mouth.x) / (0.0f - mouth.x) : F;
        const float length = std::sqrt((end.x - mouth.x) * (end.x - mouth.x) + (end.y - mouth.y) * (end.y - mouth.y));
        const glm::vec2 d = (end - mouth) / length, n(-d.y, d.x);
        const auto floorAt = [&](float s) { return sill + (foot - sill) * s / length; };
        TrackRun(mouth + d * 0.5f, end, floorAt(0.5f), foot);
        TrackRun(mouth + d * 0.5f, {mouth.x - 1.0f, mouth.y}, floorAt(0.5f), G(mouth.x - 1.0f, mouth.y));   // ... and out to the yard's track
        int k = 0;
        for (float s = 0.75f; s < length - 0.5f; s += 2.5f, ++k) {
            const glm::vec2 c = mouth + d * s;
            TimberSet(c, d, half, floorAt(s), 2.625f);
            // None at the hall's mouth: the hall's own lamp stands there, and a long adit's 4th made 13 lights in one view.
            if (k % 3 != 1 || s > length - 2.5f) continue;
            // The lamp hangs from the cap beside a post.
            const glm::vec2 l = c + n * (half - 0.4375f);
            const float y = floorAt(s) + 2.125f;
            Beam(l.x - 0.125f * d.x, l.y - 0.125f * d.y, l.x + 0.125f * d.x, l.y + 0.125f * d.y, 0.125f, y, y + 0.25f, Or(m.torch, m.iron));
            Light(l.x - 0.25f * n.x, l.y - 0.25f * n.y, y, glm::vec3(1.0f, 0.62f, 0.32f), kLampPower, kLampRadius);
        }

        // The yard.
        const float u = mouth.x, v = mouth.y;
        Entrance(u - 2.375f, v);
        Headframe(u - 6.0f, v, 4.5f);
        MineYardGear(u, v);
        Mound(u - 3.5f, v + 9.0f, 2.0f, 2.5f, 1.75f, Or(m.tuff, m.stone), Or(m.stoneDark, m.stone));
        // The shed: 2 posts that still stand, its roof fallen against them.
        float lo = 0.0f, hi = 0.0f;
        const float su = u - 4.5f, sv = v - 9.5f;
        Range(su - 1.5f, sv - 1.5f, su + 1.5f, sv + 1.5f, lo, hi);
        for (const float s : {-1.25f, 1.0f}) Box(su + 1.0f, sv + s, su + 1.25f, sv + s + 0.25f, lo - 0.5f, hi + 2.0f, m.wood);
        Box(su + 1.0f, sv - 1.25f, su + 1.25f, sv + 1.25f, hi + 2.0f, hi + 2.25f, m.wood);
        const float eave = snap(std::min(G(su - 1.25f, sv - 1.0f), G(su - 1.25f, sv + 1.0f))) - 0.25f;
        Beam(su - 1.25f, sv, su + 1.25f, sv, 1.25f, eave, eave + 0.5f, m.planks, hi + 2.0f - eave);
        const glm::vec2 from = W(u - 4.0f, v);
        m_Site.plan.walkFrom = glm::vec3(from.x, G(u - 4.0f, v), from.y);
        m_Site.way = {m_Site.plan.walkFrom, glm::vec3(W(end.x, end.y).x, foot, W(end.x, end.y).y)};   // down the adit's middle
        FortRoom yard;
        const glm::vec2 ya = W(u - 12.0f, v - 10.0f), yb = W(u, v + 10.0f), eye = W(u - 18.0f, v + 5.0f), look = W(u - 2.0f, v - 1.0f);
        yard.name = "yard";
        yard.floor = G(u - 4.0f, v);
        yard.box = {glm::vec3(std::min(ya.x, yb.x), yard.floor, std::min(ya.y, yb.y)), glm::vec3(std::max(ya.x, yb.x), yard.floor + 10.0f, std::max(ya.y, yb.y))};
        yard.eye = {eye.x, yard.floor + 4.5f, eye.y};
        yard.look = {look.x, yard.floor + 3.5f, look.y};
        m_Site.plan.rooms.push_back(yard);
        FortRoom adit = yard;
        const glm::vec2 aa = W(std::min(mouth.x, end.x), std::min(mouth.y, end.y) - half), ab = W(std::max(mouth.x, end.x), std::max(mouth.y, end.y) + half);
        const glm::vec2 e = mouth + d * 0.25f, l = W(end.x, end.y), w = W(e.x, e.y);
        adit.name = "adit";
        adit.floor = foot;
        adit.box = {glm::vec3(std::min(aa.x, ab.x), F, std::min(aa.y, ab.y)), glm::vec3(std::max(aa.x, ab.x), sill + 3.0f, std::max(aa.y, ab.y))};
        adit.eye = {w.x, sill + 1.6f, w.y};
        adit.look = {l.x, foot + 1.0f, l.y};
        m_Site.plan.rooms.push_back(adit);
    }

    /// The timber inside: the sets of the mouths and the drift, the scaffolds of the Dig and the Lode, the tracks, the rail
    /// along the gallery over the Dig (none where it ends over the ramp) and the plank wall at the back stair's head.
    void Builder::MineTimber(float F) {
        const float D = F + kDig, L = F + kLode;
        const glm::vec2 alongU(1.0f, 0.0f), alongV(0.0f, 1.0f);
        Scaffold(15.0f, -12.0f, 1.0f, 5, D, {2.75f, 5.375f, 8.0f, 10.625f});
        Scaffold(57.0f, -11.0f, 1.0f, 4, L, {2.625f, 5.125f});
        TimberSet({11.75f, 10.5f}, alongU, 1.5f, F, 2.875f);
        TimberSet({11.75f, -10.5f}, alongU, 1.5f, F, 2.875f);
        for (const float v : {12.5f, 15.5f}) {
            TimberSet({22.0f, v}, alongV, 2.0f, D, 2.875f);
            TimberSet({38.0f, v}, alongV, 2.0f, D, 3.375f);
        }
        for (const float u : {30.5f, 38.5f})
            for (const float v : {-12.5f, -15.5f}) TimberSet({u, v}, alongV, 2.0f, D, 3.875f);
        TimberSet({42.5f, 0.0f}, alongU, 2.0f, D, 3.375f);
        for (const float u : {47.0f, 49.5f, 52.0f}) TimberSet({u, 0.0f}, alongU, 2.0f, D - 0.5f * (u - 46.0f), 3.125f);
        // The shift hall's 4 props, which carry its roof beams.
        for (const float u : {-1.5f, 4.5f}) TimberSet({u, 0.0f}, alongU, 4.5f, F, 4.5f);

        // [trap-1] The log's beam across the low drift, its pivot under it (LandTrapsOf).
        Box(kLogU - 0.125f, -1.25f, kLogU + 0.125f, 1.25f, D + kLogPivot, D + kLogPivot + 0.25f, m.wood);

        // The tracks: through the shift hall to the ledge's edge; on the Dig's floor from under it to the smelter.
        TrackRun({-5.0f, 0.0f}, {14.0f, 0.0f}, F, F);
        TrackBuffer(14.25f, 0.0f, true, F);
        TrackRun({17.0f, 2.0f}, {28.5f, 2.0f}, D, D);
        TrackBuffer(16.75f, 2.0f, true, D);
        TrackRun({28.5f, 2.0f}, {30.0f, 1.375f}, D, D);
        TrackRun({30.0f, 1.375f}, {30.5f, 0.0f}, D, D);
        TrackRun({30.5f, -23.0f}, {30.5f, 0.0f}, D, D);
        TrackBuffer(30.5f, -23.25f, false, D);

        // The gallery walk's rail, and the planks across the stair's head.
        for (float u = 23.5f; u < 42.0f; u += 2.5f) Box(u, 12.0f, u + 0.25f, 12.25f, F, F + 1.0f, m.wood);
        Box(23.5f, 12.0f, 41.25f, 12.125f, F + 1.0f, F + 1.125f, m.wood);
        Box(43.0f, 12.0f, 43.25f, 14.5f, F, F + 2.75f, m.planks);
    }

    /// What stands in the halls: bunks and a table, stores, the toll desk, the smelter's cold furnaces and cookfire, the
    /// chief's throne on its hoard, the crystal vein and the keel floor, and the lamps (goblin-mines.md "The visual style":
    /// at most 30 lights).
    void Builder::MineGear(float F) {
        const float D = F + kDig, L = F + kLode;
        const uint8_t dark = Or(m.stoneDark, m.stone), bone = Or(m.barkPale, m.stone);
        // The shift hall: the toll desk, the rack of pegs.
        Table(-2.5f, -3.75f, 1.0f, 0.5f, F, F + 0.875f);
        Box(2.0f, -6.0f, 7.0f, -5.75f, F, F + 2.0f, m.planks);
        LampPost(-3.5f, -2.5f, F);
        for (const float v : {-4.5f, 4.5f}) LampPost(7.0f, v, F);
        // The bunks: 4 beds of 2 levels along the back wall, the set table.
        for (const float u : {-3.75f, 1.25f}) {
            Bed(u, 16.0f, 1.0f, F);
            for (const float a : {u, u + 1.75f}) Box(a, 15.125f, a + 0.25f, 15.375f, F + (a == u ? 0.875f : 0.5f), F + 1.5f, m.wood);
            Box(u, 15.125f, u + 2.0f, 16.0f, F + 1.5f, F + 1.75f, Or(m.thatch, m.planks));
        }
        Table(2.5f, 12.0f, 1.0f, 0.5f, F, F + 0.875f);
        LampPost(-3.0f, 12.5f, F);
        // The store: crates, barrels and a stack of props.
        for (const float u : {-3.75f, -3.0f, -2.25f}) Crate(u, -15.75f, F);
        Crate(-3.375f, -15.75f, F + 0.75f);
        for (const float v : {-15.75f, -14.75f, -13.75f}) Barrel(4.25f, v, F);
        for (int k = 0; k < 3; ++k) Box(-3.75f, -12.0f + 0.25f * float(k), -0.75f - 0.25f * float(k & 1), -11.75f + 0.25f * float(k), F, F + 0.25f, m.wood);
        LampPost(2.5f, -13.0f, F);

        // The ledge, the ramp, the Dig's floor and the mouths.
        LampPost(14.5f, 4.25f, F);
        LampPost(14.5f, -4.25f, F);
        LampPost(26.5f, -10.5f, D + 10.625f);
        // Low and of a small reach: every pixel that a lamp reaches costs a shadow ray, and a basket that fills the hall costs
        // a quarter more lighting. Beside the line from the ledge to the broken seal.
        FireBasket(27.0f, -3.5f, D + 6.0f, D + 17.0f, 11.0f, 26.0f);
        LampPost(40.5f, 3.0f, D);
        LampPost(34.5f, -11.25f, D);

        // The gallery, the smelter.
        LampPost(22.0f, 23.25f, D);
        LampPost(37.0f, 26.5f, D);
        Furnace(27.0f, -31.75f, D, false);
        Furnace(38.0f, -31.75f, D, true);
        Cookfire(33.5f, -27.0f, D);
        Light(34.0f, -24.5f, D + 4.0f, glm::vec3(1.0f, 0.42f, 0.16f), 20.0f, 16.0f);   // what the fire throws at the furnaces

        // The Mother Lode: the throne on its dais, the hoard, the crystal vein up the back wall, the keel floor.
        if (m.bedrock != 0) Box(63.5f, -4.5f, 74.0f, 4.5f, L - 0.25f, L, m.bedrock);
        // Inlaid lines, so the black keel reads as a floor.
        for (int k = 0; k < 7; ++k) Box(63.5f + 1.75f * float(k) - (k == 6 ? 0.25f : 0.0f), -4.5f, 63.75f + 1.75f * float(k) - (k == 6 ? 0.25f : 0.0f), 4.5f, L - 0.25f, L, Or(m.granite, m.stone));
        for (const float v : {-4.5f, -1.625f, 1.375f, 4.25f}) Box(63.5f, v, 74.0f, v + 0.25f, L - 0.25f, L, Or(m.granite, m.stone));
        Box(74.0f, -3.0f, 78.0f, 3.0f, L, L + 0.5f, dark);
        // The foreman's desk turned to a throne: one half on its end as the back, the other the seat, its drawers to the hall.
        Box(77.0f, -1.0f, 77.25f, 1.0f, L + 0.5f, L + 2.875f, m.planks);
        for (const float v : {-1.0f, 0.75f}) Box(77.25f, v, 77.5f, v + 0.25f, L + 0.5f, L + 2.875f, m.wood);
        Box(76.0f, -0.875f, 77.0f, 0.875f, L + 0.5f, L + 1.0f, m.wood);
        Box(75.875f, -1.0f, 77.0f, 1.0f, L + 1.0f, L + 1.125f, m.planks);
        for (const float v : {-0.75f, 0.125f}) Box(75.875f, v, 76.0f, v + 0.625f, L + 0.625f, L + 0.875f, Or(m.oakIron, m.wood));
        Box(77.0f, -0.25f, 77.375f, 0.25f, L + 2.875f, L + 3.25f, bone);
        Box(74.5f, 1.5f, 76.25f, 2.75f, L + 0.5f, L + 0.875f, m.gold);
        Box(74.875f, 1.75f, 75.875f, 2.5f, L + 0.875f, L + 1.25f, m.gold);
        Box(74.75f, -2.5f, 76.0f, -1.5f, L + 0.5f, L + 1.0f, m.iron);
        const uint8_t crystal = Or(m.crystal, m.torch);
        for (int k = 0; k < 10; ++k) {
            const float v = -9.0f + 1.75f * float(k), y = L + 1.5f + 0.875f * float(k) + 0.75f * R(700u + uint32_t(k));
            const float thick = 1.25f + 0.75f * R(720u + uint32_t(k));
            Pillar(79.5f, v, 81.25f, v + 1.75f, std::floor(y * 4.0f) * 0.25f, std::floor((y + thick) * 4.0f) * 0.25f, crystal);
        }
        Light(77.5f, 0.0f, L + 8.0f, glm::vec3(0.5f, 0.78f, 1.0f), 40.0f, 22.0f);   // the vein's cold light over the hall
        LampPost(59.0f, -5.0f, L);
        LampPost(74.0f, -4.5f, L);
        LampPost(74.0f, 4.25f, L);
        // The back stair: a stronger lamp at the foot of each flight, for the risers face down the flight.
        LampPost(53.625f, 5.625f, L, 10.0f, 9.0f);
        LampPost(43.625f, 6.5f, D, 10.0f, 9.0f);
        LampPost(52.375f, 9.5f, D + 4.0f, 10.0f, 9.0f);
        LampPost(41.0f, 14.0f, F);
    }

    /// The yard's gear: the name board on the headframe's front, a cart on its side with its ore spilt, and the cart track
    /// that comes out of the hill, each piece on its own ground.
    void Builder::MineYardGear(float u, float v) {
        float lo = 0.0f, hi = 0.0f;
        Range(u - 6.25f, v - 4.5f, u - 5.75f, v + 4.5f, lo, hi);   // the headframe's own ground (Headframe)
        const float foot = hi + 4.5f;
        Box(u - 6.5f, v - 3.75f, u - 6.25f, v + 3.75f, foot, foot + 3.5f, m.planks);
        for (const float y : {foot - 0.125f, foot + 3.375f}) Box(u - 6.625f, v - 3.875f, u - 6.25f, v + 3.875f, y, y + 0.25f, m.wood);
        // 2 voxels for each voxel of the font, so the name is read from the trail.
        Letters("LOWBELL", u - 6.5f, v - 3.375f, {0.0f, 1.0f}, foot + 3.125f, Or(m.charredWood, m.soot), 0.25f);
        Letters("MINE", u - 6.5f, v - 1.875f, {0.0f, 1.0f}, foot + 1.625f, Or(m.charredWood, m.soot), 0.25f);
        const glm::vec2 g = W(u - 7.5f, v);
        Note("mine_board", u - 7.5f, v, LandHeight(m_Map, m_Land, g.x, g.y) + 1.5f);
        TippedCart(u - 9.0f, v + 3.0f, -1.0f, Or(m.stoneDark, m.stone));
        for (float a = u - 1.0f; a > u - 9.0f; a -= 2.0f) TrackRun({a, v}, {a - 2.0f, v}, G(a, v), G(a - 2.0f, v));
    }

    /// What tells the story (goblin-mines.md "How the place tells it"), from the shift hall down to the Mother Lode: the
    /// helmets, the notes, the carts, the crane and the bell, the old cuts and the goblins' holes, the broken seal, the ore
    /// and the crystal that leads to the Lode.
    void Builder::MineStory(float F) {
        const float D = F + kDig, L = F + kLode;
        const uint8_t dark = Or(m.stoneDark, m.stone), bone = Or(m.barkPale, m.stone), granite = Or(m.granite, m.stone);
        const uint8_t crystal = Or(m.crystal, m.torch), boots = Or(m.soot, m.stoneDark), straw = Or(m.thatch, m.planks);
        const glm::vec2 alongU(1.0f, 0.0f), alongV(0.0f, 1.0f);

        // The shift hall: 20 pegs in 2 rows, 6 helmets left; the shift board with the crew's 20 marks; the ledger.
        for (int k = 0; k < 20; ++k) {
            const float u = 2.25f + 0.5f * float(k % 10), y = F + (k < 10 ? 1.75f : 1.125f);
            Box(u, -5.75f, u + 0.125f, -5.625f, y, y + 0.125f, m.wood);
            if (k != 1 && k != 4 && k != 7 && k != 12 && k != 16 && k != 19) continue;
            Box(u - 0.125f, -5.75f, u + 0.25f, -5.375f, y - 0.125f, y + 0.125f, m.iron);
            Box(u, -5.75f, u + 0.125f, -5.5f, y + 0.125f, y + 0.25f, m.iron);   // its crest
        }
        NoteBoard("mine_shifts", 5.0f, 5.5f, true, -1.0f, 2.0f, F);
        for (const float y : {1.875f, 1.375f}) Letters("||!||!", 6.375f, 5.125f, -alongU, F + y, Or(m.charredWood, m.soot), vs);
        Box(-2.75f, -4.0f, -2.125f, -3.5f, F + 0.875f, F + 1.0f, Or(m.oakIron, m.wood));
        Box(-2.625f, -3.875f, -2.25f, -3.625f, F + 1.0f, F + 1.125f, bone);
        Note("mine_ledger", -2.5f, -3.75f, F + 1.25f);
        Gear(MineTool::Pick, 7.375f, -5.5f, F, false);
        Gear(MineTool::Shovel, 7.875f, -5.5f, F, true);
        Gear(MineTool::Rope, 2.625f, -5.5f, F, true);

        // The bunks: the table still set, the letter, boots under the beds, a goblin's nest in one of them.
        for (const float u : {1.75f, 2.375f, 3.0f}) {
            Box(u, 11.625f, u + 0.25f, 11.875f, F + 0.875f, F + 1.0f, m.iron);
            Box(u, 12.125f, u + 0.25f, 12.375f, F + 0.875f, F + 1.0f, straw);   // the bread
        }
        Box(3.0f, 11.875f, 3.375f, 12.125f, F + 0.875f, F + 1.0f, bone);
        Note("mine_letter", 2.75f, 12.0f, F + 1.25f);
        for (const float u : {-3.25f, -2.5f, 2.5f}) {
            for (const float a : {0.0f, 0.375f}) Box(u + a, 14.875f, u + a + 0.125f, 15.125f, F, F + 0.25f, boots);
        }
        Box(1.5f, 15.125f, 2.75f, 15.875f, F + 0.5f, F + 0.75f, straw);
        Box(1.75f, 15.25f, 2.0f, 15.5f, F + 0.75f, F + 0.875f, bone);
        // The store's tools.
        Gear(MineTool::Pick, -3.5f, -9.5f, F, false);
        Gear(MineTool::Sledge, -3.5f, -10.25f, F, false);
        Gear(MineTool::Bucket, 4.5f, -12.75f, F, true);
        Gear(MineTool::Rope, 3.25f, -15.5f, F, true);

        // The Great Dig: the shift bell on its beam from wall to wall, the crane over a full cart, more carts and tools.
        Box(32.75f, -13.5f, 33.25f, 13.5f, F + 3.25f, F + 3.75f, m.wood);
        Bell(33.0f, -3.0f, F + 3.25f);
        Crane(22.0f, 5.0f, -1.0f, D, 7.0f, 3.0f, 2.25f, dark);
        OreCart(22.0f, 2.0f, D, true, Or(m.iron, dark));
        OreCart(18.5f, 2.0f, D, true, 0);
        Gear(MineTool::Shovel, 24.5f, 4.5f, D, true);
        Gear(MineTool::Bucket, 20.5f, 5.5f, D, true);
        // The far wall: 2 old faces cut square beside the goblins' holes, which follow no ore.
        for (const float v : {-11.0f, -8.75f}) Box(41.5f, v, 43.25f, v + 1.75f, D, D + 2.5f, 0);
        Box(41.0f, -6.25f, 43.0f, -5.375f, D + 0.5f, D + 1.375f, 0);
        Box(41.0f, -5.0f, 42.875f, -4.375f, D + 1.75f, D + 2.5f, 0);
        Box(41.0f, -4.125f, 43.125f, -3.5f, D, D + 0.75f, 0);
        Box(41.0f, -5.875f, 41.75f, -5.25f, D, D + 0.375f, dark);
        Box(40.75f, -4.75f, 41.375f, -4.25f, D, D + 0.25f, Or(m.tuff, m.stone));
        Gear(MineTool::Pick, 41.25f, -9.125f, D, false);
        OreVein(42.75f, -12.0f, 42.75f, -6.5f, 1.25f, D + 0.75f, 1.0f, 0.75f, m.iron);
        OreVein(14.0f, -12.75f, 28.0f, -12.75f, 1.0f, D + 3.0f, 3.5f, 0.75f, m.iron);

        // The pillar gallery: gold through the pillars, iron in both end walls. The far wall stays plain.
        OreVein(24.0f, 20.75f, 36.5f, 20.75f, 1.5f, D + 1.25f, 1.0f, 0.5f, m.gold);
        OreVein(40.5f, 18.5f, 40.5f, 28.0f, 1.0f, D + 0.75f, 1.5f, 0.75f, m.iron);
        OreVein(19.5f, 18.0f, 19.5f, 28.0f, 1.0f, D + 2.25f, -1.0f, 0.5f, m.gold);
        OreCart(38.5f, 22.5f, D - 0.125f, false, Or(m.gold, m.stone));
        Gear(MineTool::Pick, 24.125f, 22.375f, D, true);
        Gear(MineTool::Sledge, 33.0f, 23.75f, D, false);
        Gear(MineTool::Bucket, 20.75f, 25.0f, D, true);

        // The smelter: chalk on the cold furnace, moulds with their last pigs, a coal heap, the empty cart at the track's end.
        Letters("||!", 27.75f, -28.75f, alongU, D + 2.875f, bone, vs);
        Note("mine_furnace", 28.5f, -27.5f, D + 1.5f);
        Box(31.0f, -31.5f, 37.0f, -30.0f, D, D + 0.25f, Or(m.sand, m.stone));
        for (float u = 31.375f; u < 36.5f; u += 0.75f) Box(u, -31.25f, u + 0.375f, -30.25f, D + 0.125f, D + 0.25f, u < 33.5f ? m.iron : uint8_t(0));
        Box(26.25f, -20.5f, 28.25f, -17.5f, D, D + 0.5f, Or(m.charredWood, boots));
        Box(26.25f, -20.0f, 27.625f, -18.0f, D + 0.5f, D + 1.0f, Or(m.charredWood, boots));
        Gear(MineTool::Shovel, 28.75f, -19.0f, D, false);
        OreCart(30.5f, -22.125f, D, false, 0);

        // The seal of the low drift: a granite wall across its mouth, broken through; its left half still holds the tally.
        Box(41.375f, -3.5f, 42.0f, -1.625f, D, D + 3.25f, granite);
        Box(41.375f, -1.625f, 42.0f, -1.375f, D + 0.75f, D + 2.5f, granite);
        Box(41.375f, 1.75f, 42.0f, 3.5f, D, D + 1.25f, granite);
        Box(41.375f, 2.5f, 42.0f, 3.5f, D + 1.25f, D + 2.25f, granite);
        for (const float y : {3.0f, 2.125f, 1.25f}) Letters(y > 1.5f ? "|||" : "||", 41.375f, -3.25f, alongV, D + y, bone, vs);
        Note("mine_seal", 40.75f, -2.5f, D + 1.5f);
        Box(40.5f, 1.75f, 41.125f, 2.25f, D, D + 0.5f, granite);
        Box(40.625f, -2.0f, 41.0f, -1.625f, D, D + 0.25f, granite);

        // The miners' chalk arrows on the drift's walls: they point out, up to the Dig.
        const auto arrow = [&](float u, float v) {
            const float y = std::floor((D - 0.5f * (u - 46.0f) + 1.5f) * 8.0f) * 0.125f;
            Box(u, v, u + 1.25f, v + 0.125f, y, y + 0.125f, bone);
            for (const float s : {1.0f, 2.0f})
                for (const float a : {-s, s}) Box(u + 0.125f * s, v, u + 0.125f * s + 0.25f, v + 0.125f, y + 0.125f * a, y + 0.125f * a + 0.125f, bone);
        };
        arrow(47.5f, 1.875f);
        arrow(50.0f, -2.0f);

        // The crystal that the last shift followed: a small vein at each choice of way, on the side that leads to the Lode,
        // and one up every flight of the back stair.
        OreVein(9.5f, 4.0f, 9.5f, 5.75f, 0.75f, F + 1.0f, 0.75f, 0.5f, crystal);
        OreVein(15.5f, 12.75f, 19.0f, 12.75f, 1.0f, F + 1.0f, -0.75f, 0.5f, crystal);
        OreVein(42.5f, 2.0f, 42.5f, 4.0f, 0.75f, D + 2.5f, 0.75f, 0.5f, crystal);
        OreVein(50.5f, 2.25f, 53.5f, 2.25f, 0.25f, D - 1.25f, -1.5f, 0.5f, crystal);
        OreVein(58.0f, 11.75f, 79.0f, 11.75f, 1.0f, L + 2.0f, 5.0f, 0.5f, crystal);
        OreVein(51.0f, 3.875f, 45.0f, 3.875f, 0.125f, L + 1.25f, 4.0f, 0.375f, crystal);
        OreVein(45.0f, 9.125f, 51.0f, 9.125f, 0.125f, D + 1.25f, 4.0f, 0.375f, crystal);
        OreVein(51.0f, 12.125f, 45.0f, 12.125f, 0.125f, D + 5.25f, 4.0f, 0.375f, crystal);

        // The Mother Lode: a cart of gold beside the throne, helmets of the crew before it.
        OreCart(76.25f, 5.5f, L - 0.125f, true, m.gold);
        for (const float v : {-2.75f, 2.5f}) Box(74.125f, v, 74.5f, v + 0.375f, L + 0.5f, L + 0.75f, m.iron);
        Gear(MineTool::Pick, 75.5f, -2.875f, L + 0.5f, false);
    }
}

namespace vortex::voxel {

    LandTraps LandTrapsOf(const LandStructureSite& site) {
        if (site.kind == LandStructureKind::SummitTower) return SummitTowerCourseOf(site).traps;
        if (site.kind == LandStructureKind::MineMaze) return MineMazeTrapsOf(site);
        LandTraps traps;
        if (site.kind != LandStructureKind::GoblinDungeon) return traps;
        // The builder's frame: (u, v) about the site's place in quarter turns, the floor its ground.
        const glm::vec2 at = site.at + landbuild::Turned(site.turn, {landbuild::kLogU, 0.0f});
        const glm::vec2 across = landbuild::Turned(site.turn, {0.0f, 1.0f});
        const float floor = site.ground + landbuild::kDig;   // the low drift starts on the Great Dig's floor
        LandTrapBlade log;
        log.pivot = {at.x, floor + landbuild::kLogPivot, at.y};
        log.axis = glm::ivec3(int(std::lround(across.x)), 0, int(std::lround(across.y)));
        log.arm = 1.5f;                      // the log's top 1 m over the floor, its bottom 0.5 m
        log.head = {2.0f, 0.5f, 0.5f};
        log.swing = 512;                     // 45 degrees each way along the tunnel
        log.periodTicks = 168;               // a swing of 1.4 s
        log.phaseTicks = 0;
        log.floor = floor;
        log.spanHalf = 0.25f;
        log.radius = 1.125f;                 // the passage's width less a capsule's radius each side
        log.log = true;
        traps.blades.push_back(log);
        return traps;
    }

    std::vector<MineCover> MineRockCoverOf(const LandMap& map, const LandGeneratorSettings& land, const LandStructureSite& site) {
        std::vector<MineCover> out;
        if (site.kind != LandStructureKind::GoblinDungeon && site.kind != LandStructureKind::FloodedCave) return out;
        for (const FortRoom& r : site.plan.rooms) {
            const std::string_view name(r.name);
            if (name == "yard" || name == "adit" || name == "scaffold") continue;
            MineCover c;
            c.hall = r.name;
            c.cover = 1.0e30f;
            for (float z = r.box.min.z - 1.0f; z <= r.box.max.z + 1.0f; z += 1.0f)
                for (float x = r.box.min.x - 1.0f; x <= r.box.max.x + 1.0f; x += 1.0f) {
                    const float over = LandHeight(map, land, x, z) - (r.box.max.y + 1.0f);
                    if (over < c.cover) c = {r.name, over, {x, z}};
                }
            out.push_back(c);
        }
        return out;
    }
}

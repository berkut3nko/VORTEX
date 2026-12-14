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

// The goblins' dungeon of the Builder (LandBuilder.cppm): planned in the cave only.

namespace vortex::voxel::landbuild {

    // [trap-1] The swinging log of the tunnel from the pit room to the boss hall (traps.md): its pivot across the tunnel
    // under a beam, the log swinging along it.
    constexpr float kLogU = 18.5f, kLogPivot = 2.375f;   // the beam 0.125 m under the tunnel roof (no top under the ground)

    /// The goblins' dungeon (land.md "The goblin dungeon ([land-7c])"). The frame's middle is the guard room's (the cave's
    /// chamber on the map), +u into the hill. On the map the cave's own tunnel is the way in, with a palisade and 2 totems
    /// at its mouth, and a stone fill raises the guard room's floor to the tunnel's floor at the chamber. Off the map (a
    /// bench preset) the rooms are dug under the ground and a ramp of 1 in 2.5 climbs 19.5 m behind the guard room to the
    /// surface, where the palisade and the totems stand. Every room is a carved cell on a stone floor; the rock is the
    /// terrain's, and where a cell meets open air its floor reaches 1.5 m under the lowest ground of its footprint.
    void Builder::GoblinDungeon() {
        const LandCave& cave = m_Map.cave;
        const glm::vec2 chamber = m_Land.origin + glm::vec2(cave.x[1], cave.z[1]);
        const glm::vec2 offset = m_Site.at - chamber;
        const bool inCave = cave.placed && offset.x * offset.x + offset.y * offset.y < 1.0f;
        const auto snap = [&](float y) { return std::floor(y / vs + 0.5f) * vs; };
        constexpr float kBack = -4.5f, kRamp = 19.5f, kGrade = 2.5f, kTunnel = 2.75f;
        const float F = inCave ? snap(cave.y[1] - 0.55f * cave.radius) : snap(G(kBack - kRamp, 0.0f) - kRamp / kGrade);
        m_Site.ground = F;

        // The cells: the rooms and the tunnels between them, 2.5 m wide and 2.75 m high, all on one floor.
        Cell(-4.5f, -4.5f, 4.5f, 4.5f, F, 3.5f);       // the guard room (the chamber)
        Cell(4.5f, -1.25f, 8.5f, 1.25f, F, kTunnel);
        Cell(8.5f, -4.0f, 16.5f, 4.0f, F, 3.5f);       // the pit room
        Cell(16.5f, -1.25f, 20.5f, 1.25f, F, kTunnel);
        Cell(20.5f, -5.0f, 31.5f, 5.0f, F, 5.0f);      // the boss hall
        Cell(-1.25f, -8.5f, 1.25f, -4.5f, F, kTunnel);
        Cell(-3.0f, -14.5f, 3.0f, -8.5f, F, 3.0f);     // the store
        Cell(-1.25f, 4.5f, 1.25f, 8.5f, F, kTunnel);
        Cell(-3.5f, 8.5f, 3.5f, 15.5f, F, 3.0f);       // the sleeping den
        Cell(14.0f, 4.0f, 16.5f, 8.0f, F, kTunnel);
        Cell(11.5f, 8.0f, 17.5f, 14.0f, F, 3.75f);     // the shaman room

        // The way in.
        glm::vec2 start(0.0f);
        if (inCave) {
            // The palisade 2 m outside the cave's mouth, across the frame's u.
            const glm::vec2 mouth = Turned((4 - m_Site.turn) & 3, m_Land.origin + glm::vec2(cave.x[0], cave.z[0]) - m_Site.at);
            const float mu = snap(mouth.x), mv = snap(mouth.y);
            Entrance(mu - 2.375f, mv);
            start = {mu - 4.0f, mv};
        } else {
            const float top = kBack - kRamp;
            Beam(kBack, 0.0f, top, 0.0f, 1.25f, F - kFoundation, F, m.stone, kRamp / kGrade);
            Beam(kBack, 0.0f, top, 0.0f, 1.25f, F, F + kTunnel, 0, kRamp / kGrade);
            Entrance(top - 0.375f, 0.0f);
            start = {top - 2.0f, 0.0f};
        }

        // The guard room: a table with stools, a weapon rack, 2 standing torches.
        Table(1.5f, -2.5f, 1.0f, 0.5f, F, F + 0.875f);
        for (const float u : {0.75f, 1.875f}) Box(u, -1.625f, u + 0.375f, -1.25f, F, F + 0.5f, m.wood);
        Box(-3.875f, 1.5f, -3.625f, 1.75f, F, F + 1.5f, m.wood);
        Box(-3.875f, 3.25f, -3.625f, 3.5f, F, F + 1.5f, m.wood);
        Box(-3.875f, 1.75f, -3.625f, 3.25f, F + 1.25f, F + 1.5f, m.wood);
        for (const float v : {2.125f, 2.5f, 2.875f}) Box(-3.875f, v, -3.75f, v + 0.125f, F, F + 1.875f, m.iron);
        StandingTorch(3.75f, 3.75f, F);
        StandingTorch(-3.75f, -3.75f, F);

        // The store: crates and barrels along its walls.
        Crate(-2.75f, -14.25f, F);
        Crate(-2.0f, -14.25f, F);
        Crate(-2.75f, -14.25f, F + 0.75f);
        Crate(-2.75f, -13.5f, F);
        Barrel(2.0f, -14.25f, F);
        Barrel(2.0f, -13.625f, F);
        Barrel(1.375f, -14.25f, F);
        Crate(2.0f, -12.5f, F);
        StandingTorch(2.5f, -9.0f, F);

        // The sleeping den: straw beds round a cookfire.
        const uint8_t straw = Or(m.thatch, m.planks);
        for (const float u : {-3.25f, 2.5f})
            for (const float v : {9.0f, 11.25f}) Box(u, v, u + 0.75f, v + 1.75f, F, F + 0.25f, straw);
        Box(-0.875f, 14.5f, 0.875f, 15.25f, F, F + 0.25f, straw);
        Cookfire(0.0f, 12.5f, F);

        // The pit across the room, 3 m wide and 6 m deep, a rope bridge over it and a scaffold down into it.
        Box(11.0f, -4.0f, 14.0f, 4.0f, F - 6.0f, F, 0);
        Box(11.0f, -4.0f, 14.0f, 4.0f, F - 7.5f, F - 6.0f, Or(m.mud, m.dirt));
        Box(11.0f, -0.75f, 14.0f, 0.75f, F - 0.25f, F, m.planks);
        for (const float s : {-1.0f, 1.0f}) {
            const float v0 = s < 0.0f ? -1.0f : 0.75f;
            for (const float u : {10.75f, 14.0f}) Box(u, v0, u + 0.25f, v0 + 0.25f, F, F + 1.125f, m.wood);
            Box(11.0f, s < 0.0f ? -1.0f : 0.875f, 14.0f, s < 0.0f ? -0.875f : 1.0f, F + 0.875f, F + 1.0f, m.wood);
        }
        for (const float u : {11.25f, 12.5f})
            for (const float v : {-3.75f, -2.5f}) Box(u, v, u + 0.25f, v + 0.25f, F - 6.0f, F - 0.25f, m.wood);
        for (const float y : {F - 4.5f, F - 3.0f, F - 1.5f}) Box(11.25f, -3.75f, 12.75f, -2.25f, y - 0.125f, y, m.planks);
        StandingTorch(9.0f, 3.5f, F);
        StandingTorch(16.0f, -3.5f, F);

        // The shaman room: a fire pit of embers in a stone ring, a cauldron, a totem, piles of bones.
        Cookfire(14.5f, 11.75f, F);
        Box(12.0f, 12.75f, 12.75f, 13.5f, F, F + 0.75f, m.iron);
        Box(12.125f, 12.875f, 12.625f, 13.375f, F + 0.5f, F + 0.75f, Or(m.slag, m.water));
        Totem(16.75f, 13.25f, F, F);
        const uint8_t bone = Or(m.barkPale, m.stone);
        for (const glm::vec2 b : {glm::vec2(11.75f, 8.25f), glm::vec2(16.75f, 8.75f)}) {
            Box(b.x, b.y, b.x + 0.75f, b.y + 0.5f, F, F + 0.25f, bone);
            Box(b.x + 0.125f, b.y + 0.125f, b.x + 0.5f, b.y + 0.375f, F + 0.25f, F + 0.375f, bone);
        }

        // The boss hall: a dais, a stone throne with a bone crown, a gold hoard, 4 torches.
        const uint8_t granite = Or(m.granite, m.stoneDark);
        Box(28.0f, -3.0f, 31.5f, 3.0f, F, F + 0.5f, Or(m.stoneDark, m.stone));
        Box(30.75f, -0.75f, 31.5f, 0.75f, F + 0.5f, F + 2.75f, granite);
        Box(30.0f, -0.75f, 30.75f, 0.75f, F + 0.5f, F + 1.0f, granite);
        for (const float v : {-0.75f, 0.5f}) Box(30.0f, v, 30.75f, v + 0.25f, F + 1.0f, F + 1.5f, granite);
        Box(30.75f, -0.5f, 31.25f, 0.5f, F + 2.75f, F + 3.0f, bone);
        for (const float v : {-0.5f, -0.0625f, 0.375f}) Box(30.875f, v, 31.125f, v + 0.125f, F + 3.0f, F + 3.375f, bone);
        Box(28.5f, 1.75f, 30.0f, 2.75f, F + 0.5f, F + 0.875f, m.gold);
        Box(28.75f, 2.0f, 29.5f, 2.5f, F + 0.875f, F + 1.25f, m.gold);
        for (const float u : {21.5f, 27.0f})
            for (const float v : {-4.25f, 4.25f}) StandingTorch(u, v, F);

        // [trap-1] The log in the tunnel to the boss hall: a beam across its roof, the log's pivot under it (LandTrapsOf).
        Box(kLogU - 0.125f, -1.25f, kLogU + 0.125f, 1.25f, F + kLogPivot, F + kLogPivot + 0.25f, m.wood);

        // The reach check: from outside the palisade to the floor of every room and the pit room's far side.
        const glm::vec2 a = W(start.x, start.y);
        m_Site.plan.walkFrom = glm::vec3(a.x, G(start.x, start.y), a.y);
        for (const glm::vec2 t : {glm::vec2(0.0f, 0.0f), glm::vec2(0.0f, -11.5f), glm::vec2(0.0f, 10.5f), glm::vec2(9.75f, 0.0f),
                                  glm::vec2(15.25f, 0.0f), glm::vec2(13.0f, 10.0f), glm::vec2(24.0f, 0.0f)}) {
            const glm::vec2 b = W(t.x, t.y);
            m_Site.plan.walkTargets.emplace_back(b.x, F, b.y);
        }
    }
}

namespace vortex::voxel {

    LandTraps LandTrapsOf(const LandStructureSite& site) {
        if (site.kind == LandStructureKind::SummitTower) return SummitTowerCourseOf(site).traps;
        LandTraps traps;
        if (site.kind != LandStructureKind::GoblinDungeon) return traps;
        // The builder's frame: (u, v) about the site's place in quarter turns, the floor its ground.
        const glm::vec2 at = site.at + landbuild::Turned(site.turn, {landbuild::kLogU, 0.0f});
        const glm::vec2 across = landbuild::Turned(site.turn, {0.0f, 1.0f});
        LandTrapBlade log;
        log.pivot = {at.x, site.ground + landbuild::kLogPivot, at.y};
        log.axis = glm::ivec3(int(std::lround(across.x)), 0, int(std::lround(across.y)));
        log.arm = 1.5f;                      // the log's top 1 m over the floor, its bottom 0.5 m
        log.head = {2.0f, 0.5f, 0.5f};
        log.swing = 512;                     // 45 degrees each way along the tunnel
        log.periodTicks = 168;               // a swing of 1.4 s
        log.phaseTicks = 0;
        log.floor = site.ground;
        log.spanHalf = 0.25f;
        log.radius = 1.125f;                 // the tunnel's width less a capsule's radius each side
        log.log = true;
        traps.blades.push_back(log);
        return traps;
    }
}

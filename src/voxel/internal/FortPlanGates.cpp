module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module vortex.voxel;

import :fortplanner;

// Hollowkeep's rooms on its terraces (engine/docs/design/castle-siege.md "The castle on its hill"): the rooms' places,
// the 2 ward gates, the timber walkway, the hall and the chapel, the lean-tos. FortPlanner::Plan (Fort.cpp) runs the steps in order.

namespace vortex::voxel::fortplan {

    void FortPlanner::Pads() {
        // Each room stands as one rigid piece on one terrace, its long side along the hill (castle-siege.md "The castle on
        // its hill" 10). Turned 3 quarters, a room's west side faces south, its north side faces up the hill.
        const auto& l = plan.levels;
        keepPad = place({89.0f, 27.0f}, {112.0f, 53.0f}, {kKeepDesignX, kKeepDesignZ}, {kKeepX, kKeepZ}, 3, l[6] - kKeepDesignFloor);
        hallPad = place({47.0f, 29.5f}, {73.4f, 51.0f}, {64.0f, 40.0f}, {-7.0f, -2.5f}, 3, l[4] - 4.0f);
        chapelPad = place({73.5f, 37.0f}, {81.0f, 44.0f}, {77.0f, 40.5f}, {8.5f, 1.0f}, 3, l[3] - 4.0f);
        magePad = place({36.0f, 29.0f}, {46.0f, 42.0f}, {41.0f, 37.0f}, {-25.5f, -16.5f}, 3, l[5] - 4.0f);
        armoryPad = place({82.0f, 0.0f}, {96.0f, 7.0f}, {89.0f, 1.25f}, {-34.5f, -23.75f}, 3, l[5]);
        marketPad = place({63.5f, 15.75f}, {69.5f, 20.5f}, {65.25f, 18.75f}, {39.0f, -9.5f}, 3, 0.0f);
        plain();
    }

    void FortPlanner::Gatehouses() {
        // G2 and G3 (castle-siege.md "Gates and doors"), the gates of the 2 ward walls: 2 gate towers and between them a
        // gatehouse over an arched passage 3 m wide. Its chamber lies at the wall walk's level, between the towers' walk
        // doors: from there the levers run the portcullises and the murder holes open. G2 has 2 portcullises with the holes
        // between them and double leaves behind; G3 has 1 portcullis.
        // G1, the outer gate in the curtain's front run, has double leaves and no portcullis.
        plan.closed.push_back(box3({gateAt.x - 1.5f, gateLevel, gateAt.y - 2.0f}, {gateAt.x + 1.25f, gateLevel + 3.5f, gateAt.y + 2.0f}));
        for (const float s : {-1.75f, 1.75f}) {
            leaf(s < 0.0f ? "outer gate, left leaf" : "outer gate, right leaf", {gateAt.x + 0.75f, gateLevel, gateAt.y + s}, {gateAt.x + 0.75f, gateLevel, gateAt.y}, 2.5f, {gateAt.x - 1.25f, gateLevel, gateAt.y});
            if (s < 0.0f) bar({gateAt.x - 0.5f, gateLevel, gateAt.y - 1.0f});
        }
        constexpr float kHalf = 1.5f, kSide = 2.75f, kChamber = 1.75f, kRoof = 8.5f;
        for (int w = 0; w < 2; ++w) {
            const glm::vec2 c = wardGate[size_t(w)], n(1.0f, 0.0f);
            const float top = plan.levels[size_t(w == 0 ? kWardEdgeA : kWardEdgeB)], back = w == 0 ? 7.75f : 5.0f, roof = top + kRoof;
            const size_t k = size_t(w == 0 ? kWardEdgeA : kWardEdgeB) - 1;
            fbox(c.x - back, c.y - kSide, c.x - 1.0f, c.y + kSide, top - 0.75f, roof, m.ashlar);
            fbox(c.x - 1.0f, c.y - kChamber, c.x + 1.5f, c.y + kChamber, top - 0.75f, roof, m.ashlar);
            // The crown: a parapet with merlons, where no tower stands beside it.
            fbox(c.x + 1.0f, c.y - kChamber, c.x + 1.5f, c.y + kChamber, roof, roof + kParapet, m.ashlar);
            fbox(c.x - back, c.y - kSide, c.x - back + 0.5f, c.y + kSide, roof, roof + kParapet, m.ashlar);
            for (const float s : {-kSide, kSide - 0.5f}) {
                fbox(c.x - back, c.y + s, c.x - 2.5f, c.y + s + 0.5f, roof, roof + kParapet, m.ashlar);
                for (float x = c.x - back; x < c.x - 3.0f; x += 1.5f) fbox(x, c.y + s, x + 0.75f, c.y + s + 0.5f, roof + kParapet, roof + kParapet + kMerlon, m.ashlar);
            }
            for (const float s : {-1.5f, 0.75f}) fbox(c.x + 1.0f, c.y + s, c.x + 1.5f, c.y + s + 0.75f, roof + kParapet, roof + kParapet + kMerlon, m.ashlar);
            const std::vector<glm::vec2>& e = edges[k];
            for (const float s : {-4.25f, 4.25f}) {
                const glm::vec2 at = c + glm::vec2(0.0f, s);
                const size_t t = block(FortBlock::GateTower, at, n, 2.5f, top, top + kWardWalk + 5.0f);
                plan.records[t].caps = kWallPlainFace;
                // One door into the chamber, one onto the ward wall: past the edge's corner on the line of the next run.
                walkDoor(t, at, {0.0f, s < 0.0f ? 1.0f : -1.0f}, top + kWardWalk);
                size_t j = 0;
                while (j + 2 < e.size() && e[j + 1].y <= c.y) ++j;
                if (s < 0.0f && j > 0) walkDoor(t, e[j], (e[j - 1] - e[j]) / Length(e[j - 1] - e[j]), top + kWardWalk);
                else walkDoor(t, at, {0.0f, s < 0.0f ? -1.0f : 1.0f}, top + kWardWalk);
                towerRoof(t, FortBlock::GateTower, 3.0f);
            }
            if (w == 0) {
                // The terrace below G2 narrows to nothing at the north tower's corner, and the old gate and the drain lie behind
                // it: a bastion carries the way round the corner, 1.6 m wide, between the tower and a parapet.
                const std::vector<glm::vec2>& rim = edges[k - 1];
                const float floor = plan.levels[k], foot = plan.levels[k - 1];
                const glm::vec2 tower = c + glm::vec2(0.0f, -4.25f);
                size_t j = 0;
                while (j + 2 < rim.size() && rim[j + 1].y <= tower.y) ++j;
                const glm::vec2 d = (rim[j + 1] - rim[j]) / Length(rim[j + 1] - rim[j]), out(d.y, -d.x);
                glm::vec2 corner = tower;
                for (const float x : {-2.5f, 2.5f})
                    for (const float z : {-2.5f, 2.5f})
                        if (const glm::vec2 p = tower + glm::vec2(x, z); Dot(p - corner, out) > 0.0f) corner = p;
                const auto on = [&](float along, float off) { return corner + d * along + out * off; };
                constexpr float kEnd = 3.5f, kWay = 1.6f;
                const float edge = Dot(rim[j] - corner, out);   // the terrace wall's line
                beam(on(-kEnd, 1.0f), on(kEnd, 1.0f), 0.9f, foot - 1.0f, floor, m.ashlar, 0.0f);
                // The terrace wall's parapet goes with it: it would shut the bastion off from the terrace.
                beam(on(-kEnd, 0.65f), on(kEnd, 0.65f), 1.05f, floor, floor + 3.0f, 0, 0.0f);
                beam(on(-kEnd, kWay + 0.2f), on(kEnd, kWay + 0.2f), 0.15f, floor - 0.25f, floor + 1.0f, m.ashlar, 0.0f);
                for (const float end : {-kEnd + 0.15f, kEnd - 0.15f}) beam(on(end, edge), on(end, kWay + 0.35f), 0.15f, floor - 0.25f, floor + 1.0f, m.ashlar, 0.0f);
            }
            // The jambs beside the grooves are ashlar, not the towers' granite foot: the gate by force breaks a way round a
            // dropped portcullis there (castle-siege.md R1).
            const float outer = c.x + 1.0f, inner = c.x - 4.5f;
            const auto jamb = [&](float x0, float x1, glm::vec3 behind) {
                fbox(x0, c.y - kSide, x1, c.y - kHalf, top, top + 2.25f, m.ashlar);
                // A granite bed under it: the blasts that clear the jamb's foot would else dig through the floor of the way round.
                fbox(x0, c.y - kSide, x1, c.y - kHalf, top - 0.75f, top, m.granite);
                plan.jambs.push_back({box3({x0, top, c.y - kSide}, {x1, top + 2.25f, c.y - kHalf}), behind});
            };
            jamb(outer - 1.25f, outer + 1.0f, P3(c.x - 2.0f, top, c.y));
            if (w == 0) jamb(inner - 1.25f, inner + 1.25f, P3(c.x - 7.0f, top, c.y));
            arch(c, n, -back - 0.25f, 2.5f, kHalf, top);
            fbox(c.x - 4.0f, c.y - kChamber, c.x + 0.5f, c.y + kChamber, top + kWardWalk, top + 8.0f, 0);
            // A portcullis: its groove through the passage and up beside the chamber; its lever stands 3 m and more behind it.
            const auto portcullis = [&](float x, glm::vec2 lever, const char* name) {
                fbox(x - 0.25f, c.y - kChamber, x + 0.25f, c.y + kChamber, top, top + 7.25f, 0);
                plan.gates.push_back({P3(x, top, c.y - kHalf), P3(x, top, c.y + kHalf), 3.5f, P3(lever.x, top + kWardWalk, lever.y), name, "in the room above"});
                plan.closed.push_back(box3({x - 0.25f, top, c.y - kChamber}, {x + 0.25f, top + 3.75f, c.y + kChamber}));
            };
            // A gilt band leads from each lever along the chamber's wall, over the tower's door, to its gate's groove. The same
            // band stands beside the gate in the passage, on both its sides: who meets a shut gate sees that its lever is above.
            const auto band = [&](float gate, float lever, float side) {
                const float y = top + kWardWalk, in = c.y + side * kChamber, out = in + side * vs, way = gate > lever ? -0.25f : 0.25f;
                const float z0 = std::min(in, out), z1 = std::max(in, out);
                fbox(lever - 0.25f, std::min(in, in - side * 0.75f), lever + 0.25f, std::max(in, in - side * 0.75f), y - vs, y, m.gold);
                fbox(lever - vs, z0, lever + vs, z1, y, y + 2.375f, m.gold);
                fbox(std::min(lever, gate + way), z0, std::max(lever, gate + way), z1, y + 2.25f, y + 2.375f, m.gold);
                for (const float x : {gate - 0.5f, gate + 0.375f}) fbox(x, c.y + kHalf, x + vs, c.y + kHalf + vs, top + 0.5f, top + 2.25f, m.gold);
            };
            portcullis(outer, {c.x - 2.5f, c.y - 1.25f}, w == 0 ? "outer portcullis" : "upper ward's portcullis");
            if (w == 0) portcullis(inner, {c.x - 0.875f, c.y + 1.25f}, "inner portcullis");
            band(outer, c.x - 2.5f, -1.0f);
            if (w == 0) band(inner, c.x - 0.875f, 1.0f);
            for (const float x : {c.x - 3.25f, c.x - 2.5f, c.x - 1.75f}) {
                if (w == 1 && x != c.x - 2.5f) continue;
                fbox(x - 0.25f, c.y - 0.25f, x + 0.25f, c.y + 0.25f, top + 3.0f, top + kWardWalk, 0);
                if (w == 0 && x == c.x - 2.5f) continue;
                plan.cauldrons.push_back({P3(x, top + kWardWalk, c.y + 1.0f), P3(x, top + kWardWalk, c.y), P3(x, top, c.y)});
            }
            plan.walkTargets.push_back(P3(c.x - 0.375f, top + kWardWalk, c.y - 0.875f));
            if (w == 0) {
                plan.guardLever = plan.gates.front().lever;
                for (const float s : {-kHalf, kHalf}) {
                    leaf(s < 0.0f ? "middle ward gate, left leaf" : "middle ward gate, right leaf", {c.x - 6.0f, top, c.y + s}, {c.x - 6.0f, top, c.y}, 2.5f, {c.x - 7.5f, top, c.y});
                    if (s < 0.0f) bar({c.x - 7.25f, top, c.y - 0.875f});
                }
            }
        }
        mark(FortPart::Gatehouse);
    }

    void FortPlanner::Walkway() {
        // The timber walkway (castle-siege.md "Weak spots on walls", fortress.md "Collapse-to-ramp set pieces"): a deck 1.5 m
        // wide from the middle ward's upper terrace over the street below it to the walk of the lower ward wall. It touches
        // nothing but its 2 struts: clear of the terrace's wall, a voxel over the walk with a plank step beyond its end.
        constexpr float kZ = -3.0f;
        const auto edgeAt = [&](int k) {
            const std::vector<glm::vec2>& e = edges[size_t(k - 1)];
            size_t j = 0;
            while (j + 2 < e.size() && e[j + 1].y <= kZ) ++j;
            return e[j].x + (e[j + 1].x - e[j].x) * (kZ - e[j].y) / (e[j + 1].y - e[j].y);
        };
        const float terrace = std::round(edgeAt(3) * 8.0f) * 0.125f, wallAt = std::round(edgeAt(kWardEdgeA) * 8.0f) * 0.125f;
        const float landing = plan.levels[3], walk = plan.levels[2] + kWardWalk, deckTop = walk + 0.25f + vs;
        const glm::vec2 start(terrace + 1.0f, kZ), from(terrace + 2.0f, kZ), edge(wallAt - 1.5f, kZ), to(wallAt - 0.5f, kZ);
        const float span = Length(edge - from), slope = (deckTop - landing) / span;
        const glm::vec2 dir = (edge - from) / span, side(-dir.y, dir.x);
        fbox(terrace - 0.625f, kZ - 1.0f, terrace + 1.25f, kZ + 1.0f, landing, landing + 2.25f, 0);   // the way through the terrace's parapet
        beam({to.x + 0.125f, kZ}, {to.x + 0.5f, kZ}, 0.75f, walk, walk + vs, m.planks, 0.0f);
        beam(start, from, 0.75f, landing - 0.25f, landing, m.planks, 0.0f);
        plan.records.back().trim |= FortTrim_Free;
        beam(from, edge, 0.75f, landing - 0.25f, landing, m.planks, deckTop - landing);
        plan.records.back().trim |= FortTrim_Free;
        beam(edge, to, 0.75f, deckTop - 0.25f, deckTop, m.planks, 0.0f);
        plan.records.back().trim |= FortTrim_Free;
        for (const float s : {-0.625f, 0.625f}) beam(from + side * s, edge + side * s, 0.125f, landing - 0.5f, landing - 0.25f, m.wood, deckTop - landing);
        // The struts at the span's middle: the island search floods 12 m round a cut, so the whole deck lies in reach.
        const glm::vec2 strut = from + dir * (span * 0.5f);
        const float foot = plan.levels[2], under = landing + slope * span * 0.5f - 0.25f;
        for (const float s : {-0.625f, 0.625f}) beam(strut + side * s - dir * 0.1875f, strut + side * s + dir * 0.1875f, 0.1875f, foot - 0.5f, under, m.wood, 0.0f);
        plan.walkway = true;
        plan.walkwayStrut = P(strut.x, strut.y);
        plan.walkwayGround = Y(foot);
        plan.walkwayDeck = Y(under + 0.25f);
        plan.walkTargets.push_back(P3(strut.x, under + 0.25f, kZ));
        mark(FortPart::Walkway);
    }

    void FortPlanner::Hall() {
        // Letters carved 1 voxel deep into the inner face of an east wall at plan x `face` (castle-interiors.md "Data"), a
        // line of glyphs centred on z `cz` with its top at `top`, reading south. The start and the top lie on voxel edges.
        const auto carve = [&](const char* text, float face, float cz, float top, uint8_t id) {
            const int columns = int(std::string_view(text).size()) * kFortGlyphAdvance - 1;
            const float z0 = cz - float(columns / 2) * vs;
            FortRecord r;
            r.shape = FortShape::Carve;
            r.id = id;
            r.a = glm::round(P(face, z0) / vs) * vs;
            r.b = Dir(0.0f, 1.0f);
            r.hi = std::round(Y(top) / vs) * vs;
            r.text = uint8_t(plan.texts.size());
            plan.texts.emplace_back(text);
            const glm::vec2 lo = glm::min(P(face, z0 - vs), P(face + vs, z0 + float(columns + 1) * vs));
            const glm::vec2 hi = glm::max(P(face, z0 - vs), P(face + vs, z0 + float(columns + 1) * vs));
            r.min = glm::ivec3(C(lo.x), C(r.hi) - kFortGlyphHeight - 1, C(lo.y));
            r.max = glm::ivec3(C(hi.x), C(r.hi) + 1, C(hi.y));
            plan.records.push_back(r);
        };
        // The hall (D1, 12 x 8 m, 2 storeys) on the upper ward and the chapel on the middle ward, ashlar shells under slate gables.
        const auto gable = [&](float cx, float cz, bool alongX, float half, float length, float eave) {
            // The slopes fall 1 m per metre, so the ridge stands `half` over the eaves.
            const float reach = std::max(half, length + 0.25f) * 2.0f + 0.5f + vs;
            const glm::vec2 ridge = glm::abs(alongX ? Dir(1.0f, 0.0f) : Dir(0.0f, 1.0f));
            plan.records.push_back(FortGableRecord(P(cx, cz), ridge, half, length, Y(eave), 1.0f, m.slate, reach, vs));
        };
        const auto hallShell = [&](float x0, float z0, float x1, float z1, float floor, float wallTop) {
            fbox(x0, z0, x1, z1, floor - 1.0f, wallTop, m.ashlar);
            fbox(x0 + 0.75f, z0 + 0.75f, x1 - 0.75f, z1 - 0.75f, floor - 0.25f, floor, m.planks);
            fbox(x0 + 0.75f, z0 + 0.75f, x1 - 0.75f, z1 - 0.75f, floor, wallTop, 0);
        };
        use(hallPad);
        hallShell(58.0f, 36.0f, 70.0f, 44.0f, 4.0f, 12.0f);
        // The upper floor (castle-interiors.md "The king's hall"): the servants' loft over the west end and the north
        // gallery; the rest of the hall is open to the roof.
        fbox(58.75f, 36.75f, 62.25f, 43.25f, 7.75f, 8.0f, m.planks);   // the loft
        fbox(62.25f, 36.75f, 69.25f, 38.25f, 7.75f, 8.0f, m.planks);   // the gallery
        fbox(58.75f, 36.75f, 60.0f, 41.0f, 7.75f, 8.0f, 0);             // the loft's stair well
        for (int k = 0; k < 15; ++k) {
            const float z0 = 41.0f - 0.25f * float(k + 1), top = 4.0f + 0.25f * float(k + 1);
            fbox(58.75f, z0, 60.0f, z0 + 0.25f, 4.0f, std::min(top, 7.75f), m.planks);
        }
        fbox(63.25f, 35.5f, 64.75f, 37.0f, 4.0f, 6.25f, 0);   // the door to the core, north
        for (const float x : {60.5f, 67.5f})
            for (const float y : {5.25f, 9.0f}) fbox(x - 0.375f, 35.5f, x + 0.375f, 37.0f, y, y + 1.5f, 0);   // windows
        gable(64.0f, 40.0f, true, 4.75f, 6.25f, 11.25f);
        mark(FortPart::Rooms);
        // The hall's fit-out (castle-interiors.md "The king's hall"): the gallery's rail, the dais and the throne under
        // its canopy, the law on the east gable, the fireplace and its stack, the banners and the benches. The aisle
        // z 39.5-40.75 from the north door to the dais and 1.5 m round D1 stay clear.
        {
            for (int k = 0; k < 5; ++k) {   // the rail: oak posts 1.75 m apart and 2 rails, 1 m high
                const float x = 62.25f + 1.75f * float(k);
                fbox(std::min(x, 69.125f), 38.125f, std::min(x, 69.125f) + 0.125f, 38.25f, 8.0f, 8.875f, m.wood);
            }
            fbox(62.25f, 38.125f, 69.25f, 38.25f, 8.875f, 9.0f, m.wood);
            fbox(62.25f, 38.125f, 69.25f, 38.25f, 8.375f, 8.5f, m.wood);
            fbox(66.75f, 37.75f, 69.25f, 42.25f, 4.0f, 4.25f, m.ashlar);   // the dais: 2 steps of 0.25 m
            fbox(67.25f, 37.75f, 69.25f, 42.25f, 4.25f, 4.5f, m.ashlar);
            fbox(68.125f, 39.625f, 68.875f, 40.375f, 4.5f, 5.0f, m.wood);   // the throne's seat, facing west
            fbox(68.875f, 39.625f, 69.125f, 40.375f, 4.5f, 6.25f, m.wood);   // its back
            fbox(68.75f, 39.875f, 68.875f, 40.25f, 6.0f, 6.125f, m.gold);   // the crest: a gold anvil of 3 x 3 voxels
            fbox(68.75f, 40.0f, 68.875f, 40.125f, 5.875f, 6.0f, m.gold);
            fbox(68.75f, 39.875f, 68.875f, 40.25f, 5.75f, 5.875f, m.gold);
            for (const float z : {39.25f, 40.625f}) fbox(67.75f, z, 67.875f, z + 0.125f, 4.5f, 7.125f, m.wood);   // the canopy's posts
            fbox(67.75f, 39.25f, 69.25f, 40.75f, 7.125f, 7.25f, m.clothCrimson);
            // The fireplace on the south wall: jambs and a hood of ashlar, a soot back cut 0.25 m into the wall, a stone
            // hearth flush with the floor, embers; its stack leaves the roof at 17.25.
            for (const float x : {63.5f, 66.25f}) fbox(x, 42.5f, x + 0.25f, 43.25f, 4.0f, 5.5f, m.ashlar);
            fbox(63.5f, 42.5f, 66.5f, 43.25f, 5.5f, 7.0f, m.ashlar);
            fbox(63.75f, 43.25f, 66.25f, 43.5f, 4.0f, 6.0f, m.soot);
            fbox(63.75f, 42.5f, 66.25f, 43.25f, 3.875f, 4.0f, m.ashlarDark);
            fbox(64.625f, 42.75f, 65.375f, 43.25f, 4.0f, 4.125f, m.torch);
            fbox(64.5f, 43.25f, 65.5f, 44.25f, 12.0f, 17.25f, m.brick);
            // 3 banners hanging from the rail, each with a gold anvil.
            for (const float x : {63.5f, 65.5f, 67.5f}) {
                fbox(x - 0.375f, 38.25f, x + 0.375f, 38.375f, 6.5f, 8.875f, m.clothCrimson);
                fbox(x - 0.125f, 38.375f, x + 0.25f, 38.5f, 7.875f, 8.0f, m.gold);
                fbox(x, 38.375f, x + 0.125f, 38.5f, 7.75f, 7.875f, m.gold);
                fbox(x - 0.125f, 38.375f, x + 0.25f, 38.5f, 7.625f, 7.75f, m.gold);
            }
            // 2 oak benches on 2 legs each; the north one in 2 halves, so the way from the north door stays open.
            const auto bench = [&](float x0, float x1, float z0) {
                fbox(x0, z0, x1, z0 + 0.375f, 4.375f, 4.5f, m.wood);
                for (const float x : {x0, x1 - 0.125f}) fbox(x, z0 + 0.125f, x + 0.125f, z0 + 0.25f, 4.0f, 4.375f, m.wood);
            };
            bench(62.0f, 63.125f, 37.5f);
            bench(64.875f, 66.0f, 37.5f);
            bench(62.0f, 66.0f, 42.125f);
            // The law of the ridge over the throne (beat 1): 4 lines carved into the east gable's inner face, centred
            // on z 40, reading south (left to right for a player facing the throne).
            int line = 0;
            for (const char* text : {"WHO HOLDS", "THE HALL", "HOLDS", "THE RIDGE"}) {
                const float top = 11.875f - 0.75f * float(line++);   // the last line clears the gallery rail (9.0)
                carve(text, 69.25f, 40.0f, top, m.ashlarDark);
            }
            plan.walkTargets.push_back(P3(68.0f, 4.5f, 40.0f));    // the dais
            plan.walkTargets.push_back(P3(65.5f, 8.0f, 37.5f));    // the gallery
            plan.walkTargets.push_back(P3(60.5f, 8.0f, 39.0f));    // the loft
        }
        mark(FortPart::Interiors);
        use(chapelPad);
        hallShell(74.0f, 38.0f, 80.0f, 43.0f, 4.0f, 9.0f);
        fbox(73.5f, 39.75f, 75.0f, 41.25f, 4.0f, 6.5f, 0);   // the chapel's door, west
        fbox(79.0f, 40.125f, 80.5f, 40.875f, 5.5f, 7.75f, 0);   // its east window
        gable(77.0f, 40.5f, true, 3.25f, 3.25f, 8.25f);
        // The bell (castle-siege.md "Other interactions") on a frame of 2 posts by the hall, inside G3.
        use(hallPad);
        for (const float z : {33.0f, 35.0f}) fbox(71.75f, z - 0.125f, 72.25f, z + 0.125f, 4.0f, 7.5f, m.wood);
        fbox(71.75f, 32.875f, 72.25f, 35.125f, 7.5f, 7.75f, m.wood);
        fbox(71.625f, 33.625f, 72.375f, 34.375f, 6.5f, 7.5f, m.iron);
        plan.bellRope = P3(72.0f, 4.0f, 34.0f);   // its rope (a mechanism of the template) hangs under it
        plain();
        mark(FortPart::Rooms);
    }

    void FortPlanner::LeanTos() {
        // The lean-tos: the stables in the gate yard and the forge on the upper ward against the curtain's inner face, the
        // armory under the shield wall against a wall of its own.
        const auto lean = [&](glm::vec2 a, glm::vec2 b, glm::vec2 out, float floor, FortBuilding kind, uint8_t roof) {
            constexpr float kDepth = 4.5f, kRoof = 7.05f;
            FortRecord r;
            r.shape = FortShape::LeanTo;
            r.building = kind;
            r.a = P(a.x, a.y);
            r.b = P(b.x, b.y);
            r.out = Dir(out.x, out.y);
            r.half = kDepth;
            r.lo = Y(floor);
            r.hi = Y(floor + kRoof);
            r.height = 1.0f;
            r.id = roof;
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            for (const glm::vec2 q : {a, b, a + out * (kDepth + 0.5f), b + out * (kDepth + 0.5f)}) {
                lo = glm::min(lo, P(q.x, q.y));
                hi = glm::max(hi, P(q.x, q.y));
            }
            float low = r.lo;   // its foundation goes down to the ground under it
            for (float t = 0.0f; t <= 1.0f; t += 0.125f)
                for (float w = 0.0f; w <= kDepth + 0.5f; w += 1.0f) low = std::min(low, ground(r.a + (r.b - r.a) * t + r.out * w));
            SetFortBounds(r, vs, lo - 0.75f, hi + 0.75f, low - 1.5f, r.hi + 2.0f);
            plan.records.push_back(r);
        };
        const auto along = [&](int run, float t0, float t1, float floor, FortBuilding kind, uint8_t roof) {
            const glm::vec2 d = (Node(run + 1) - Node(run)) / Length(Node(run + 1) - Node(run)), in = -OutOf(Node(run), Node(run + 1));
            const glm::vec2 from = Node(run) + in * 1.25f;
            // The building's front lies on the right of its line or on its left: the kit mirrors, so either will do.
            lean(from + d * t0, from + d * t1, in, floor, kind, roof);
        };
        along(0, 3.0f, 9.0f, plan.levels[0], FortBuilding::Stables, m.thatch);
        along(8, 3.25f, 8.75f, plan.levels[4], FortBuilding::Forge, m.roofTile);
        use(armoryPad);
        fbox(82.75f, 0.75f, 95.25f, 1.25f, -1.5f, 7.25f, m.ashlar);
        lean({82.75f, 1.25f}, {95.25f, 1.25f}, {0.0f, 1.0f}, 0.0f, FortBuilding::Armory, m.planks);
        plain();
        mark(FortPart::LeanTos);
    }
}

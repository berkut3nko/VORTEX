module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

module vortex.voxel;

import vortex.core;
import :fortrecords;
import :fortplanner;

// Hollowkeep's fort plan and stamper (engine/docs/design/fortress.md, [fort-1]). The plan turns the baked site into
// records; the stamper decides each voxel of a record from the record and its column's ground only, so a chunk's
// voxels never depend on the chunks around it.

namespace vortex::voxel {

    using namespace fortplan;

    namespace {
        /// The carving font: 3 x 5 voxels per glyph, a row per byte (bit 2 the left column), row 0 at the top.
        constexpr uint8_t kLetters[26][5] = {
            {2, 5, 7, 5, 5}, {6, 5, 6, 5, 6}, {3, 4, 4, 4, 3}, {6, 5, 5, 5, 6}, {7, 4, 6, 4, 7}, {7, 4, 6, 4, 4}, {3, 4, 5, 5, 3},
            {5, 5, 7, 5, 5}, {7, 2, 2, 2, 7}, {1, 1, 1, 5, 2}, {5, 5, 6, 5, 5}, {4, 4, 4, 4, 7}, {5, 7, 5, 5, 5}, {6, 5, 5, 5, 5},
            {2, 5, 5, 5, 2}, {6, 5, 6, 4, 4}, {2, 5, 5, 6, 3}, {6, 5, 6, 5, 5}, {3, 4, 2, 1, 6}, {7, 2, 2, 2, 2}, {5, 5, 5, 5, 7},
            {5, 5, 5, 5, 2}, {5, 5, 5, 7, 5}, {5, 5, 2, 5, 5}, {5, 5, 2, 2, 2}, {7, 1, 2, 4, 7}};
        constexpr uint8_t kDigits[10][5] = {{7, 5, 5, 5, 7}, {2, 6, 2, 2, 7}, {6, 1, 2, 4, 7}, {6, 1, 2, 1, 6}, {5, 5, 7, 1, 1},
                                            {7, 4, 6, 1, 6}, {3, 4, 7, 5, 7}, {7, 1, 2, 2, 2}, {7, 5, 7, 5, 7}, {7, 5, 7, 1, 6}};
    }

    bool FortGlyph(char c, int column, int row) {
        if (column < 0 || column >= kFortGlyphWidth || row < 0 || row >= kFortGlyphHeight) return false;
        // Tally marks: '|' 2 marks (the left and right columns), '!' 1 mark, each 3 voxels high; so "||!" is a group of 5
        // marks 1 voxel apart.
        static constexpr uint8_t kTwoMarks[5] = {5, 5, 5, 0, 0}, kOneMark[5] = {4, 4, 4, 0, 0};
        const uint8_t* rows = c >= 'A' && c <= 'Z' ? kLetters[c - 'A'] : c >= '0' && c <= '9' ? kDigits[c - '0'] : c == '|' ? kTwoMarks : c == '!' ? kOneMark : nullptr;
        return rows != nullptr && ((rows[row] >> (kFortGlyphWidth - 1 - column)) & 1) != 0;
    }

    const FortRoom* FindFortRoom(const FortPlan& plan, std::string_view name) {
        for (const FortRoom& r : plan.rooms)
            if (name == r.name) return &r;
        return nullptr;
    }

    glm::vec2 FortPadPoint(const FortPad& pad, glm::vec2 design) { return pad.to + QuarterTurn(design - pad.from, pad.turn); }

    glm::vec3 FortPlanPoint(const FortPlan& plan, glm::vec3 f) {
        const glm::vec2 p = plan.frameOrigin + plan.east * f.x + plan.south * f.z;
        return glm::vec3(p.x, plan.base + f.y, p.y);
    }

    glm::vec3 FortFramePoint(const FortPlan& plan, glm::vec3 f) {
        for (size_t i = plan.pads.size(); i-- > 0;) {
            const FortPad& pad = plan.pads[i];
            if (f.x < pad.lo.x || f.x > pad.hi.x || f.z < pad.lo.y || f.z > pad.hi.y) continue;
            const glm::vec2 p = FortPadPoint(pad, {f.x, f.z});
            return FortPlanPoint(plan, {p.x, f.y + pad.lift, p.y});
        }
        return FortPlanPoint(plan, f);
    }

    float FortGroundAt(const FortPlan& plan, float x, float z, float natural) {
        float g = natural;
        for (const FortRecord& r : plan.records) {
            if (!IsTerrain(r)) continue;
            float d = 0.0f, top = 0.0f;
            g = TerrainSurface(r, glm::vec2(x, z), g, d, top);
        }
        return g;
    }

    void ShapeFortGround(const FortRecord& r, float vs, int x0, int z0, float* ground) {
        if (!IsTerrain(r) || r.max.x <= x0 || r.min.x >= x0 + kChunkSize || r.max.z <= z0 || r.min.z >= z0 + kChunkSize) return;
        const float inv = 1.0f / vs;
        for (int z = std::max(r.min.z, z0); z < std::min(r.max.z, z0 + kChunkSize); ++z)
            for (int x = std::max(r.min.x, x0); x < std::min(r.max.x, x0 + kChunkSize); ++x) {
                float& g = ground[(x - x0) + (z - z0) * kChunkSize];
                float d = 0.0f, top = 0.0f;
                g = TerrainSurface(r, glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs), g * vs, d, top) * inv;
            }
    }

    FortPlan PlanFort(const LandMap& map, const LandGeneratorSettings& land) { return FortPlanner(map, land).Plan(); }

    const char* FortPartName(FortPart part) {
        switch (part) {
        case FortPart::None: return "none";
        case FortPart::Ditch: return "ditch";
        case FortPart::Bridge: return "bridge";
        case FortPart::Curtain: return "curtain";
        case FortPart::InnerWall: return "inner-wall";
        case FortPart::Towers: return "towers";
        case FortPart::GateTowers: return "gate-towers";
        case FortPart::Gatehouse: return "gatehouse";
        case FortPart::Culvert: return "culvert";
        case FortPart::LeanTos: return "lean-tos";
        case FortPart::Walkway: return "walkway";
        case FortPart::Keep: return "keep";
        case FortPart::Scaffolds: return "scaffolds";
        case FortPart::Rooms: return "rooms";
        case FortPart::Site: return "site";
        case FortPart::Barbican: return "barbican";
        case FortPart::Ramp: return "ramp";
        case FortPart::Stairs: return "stairs";
        case FortPart::WeakSpots: return "weak-spots";
        case FortPart::Tunnel: return "tunnel";
        case FortPart::Interiors: return "interiors";
        case FortPart::KeepWall: return "keep-wall";
        case FortPart::Terraces: return "terraces";
        }
        return "?";
    }

    uint64_t FortPlanHash(const FortPlan& plan) { return FortPlanHashAt(plan, kFortStampRevision); }

    uint64_t FortPlanHashAt(const FortPlan& plan, uint32_t stampRevision) {
        HashStream hs(plan.placed ? 0x666f7274ull : 0ull);
        for (const FortRecord& r : plan.records) {
            hs.Put(uint64_t(r.shape) | uint64_t(r.block) << 8 | uint64_t(r.id) << 16);
            for (const float f : {r.a.x, r.a.y, r.b.x, r.b.y, r.lo, r.hi, r.half, r.gapLo, r.gapHi, r.walkLeft, r.walkRight, r.walkLeftU, r.walkRightU,
                                  r.clearAt, r.flatA, r.flatB, r.height, r.grateTo, r.bulkheadAt})
                hs.PutFloat(f);
            if (r.shape == FortShape::Block)
                for (const float f : {r.walkLeftV, r.walkRightV, r.walkLeftDir.x, r.walkLeftDir.y, r.walkRightDir.x, r.walkRightDir.y}) hs.PutFloat(f);
            hs.Put(uint64_t(r.caps) | uint64_t(r.trim) << 8 | uint64_t(r.roof) << 16 | uint64_t(r.building) << 24 | uint64_t(r.text) << 32);
            for (const float f : {r.length, r.out.x, r.out.y, r.patchLo, r.patchHi}) hs.PutFloat(f);
            if (IsTerrain(r)) {
                hs.Put(uint64_t(r.corners) | uint64_t(r.fill) << 8 | uint64_t(r.cover) << 16);
                for (int i = 0; i < int(r.corners); ++i)
                    for (const float f : {r.points[size_t(i)].x, r.points[size_t(i)].y, r.points[size_t(i)].z}) hs.PutFloat(f);
                for (const float run : r.runs) hs.PutFloat(run);
            }
            if (r.shape == FortShape::Cavern) hs.Put(uint64_t(r.fill) | uint64_t(r.cover) << 8);
            hs.Put(uint64_t(uint32_t(r.min.x)) | uint64_t(uint32_t(r.min.y)) << 32);
            hs.Put(uint64_t(uint32_t(r.min.z)) | uint64_t(uint32_t(r.max.x)) << 32);
            hs.Put(uint64_t(uint32_t(r.max.y)) | uint64_t(uint32_t(r.max.z)) << 32);
        }
        hs.Put(stampRevision);
        for (const std::string& t : plan.texts) {
            hs.Put(t.size());
            for (const char c : t) hs.Put(uint64_t(uint8_t(c)));
        }
        for (const float f : {plan.guardLever.x, plan.guardLever.y, plan.guardLever.z}) hs.PutFloat(f);
        for (const FortGate& g : plan.gates)
            for (const float f : {g.a.x, g.a.y, g.a.z, g.b.x, g.b.y, g.b.z, g.height, g.lever.x, g.lever.y, g.lever.z}) hs.PutFloat(f);
        for (const FortLight& l : plan.lights)
            for (const float f : {l.at.x, l.at.y, l.at.z, l.color.x, l.color.y, l.color.z, l.intensity, l.radius}) hs.PutFloat(f);
        for (const FortPropSpot& o : plan.props) {
            hs.Put(uint64_t(o.kind) | uint64_t(o.alongX) << 8);
            for (const float f : {o.at.x, o.at.y, o.at.z}) hs.PutFloat(f);
        }
        return hs.Value();
    }

    float FortWalk(const FortRecord& wall, float t) {
        const float len = Length(wall.b - wall.a);
        const float ramp = len - wall.flatA - wall.flatB;
        if (t <= wall.flatA || ramp <= 0.0f) return wall.lo;
        if (t >= len - wall.flatB) return wall.hi;
        return wall.lo + (wall.hi - wall.lo) * (t - wall.flatA) / ramp;
    }

    FortStair FortStairOf(const FortRecord& r) {
        FortStair s;
        if (r.shape == FortShape::Spiral) {
            s.centre = r.a;
            s.radius = r.half;
            s.foot = r.lo;
            s.top = r.hi;
            // The step that comes up to the top faces `b`.
            if (r.b.x != 0.0f || r.b.y != 0.0f) {
                const int top = (int(std::floor((r.hi - r.lo) / 0.25f + 0.5f)) - 1) % 12;
                s.phase = ((top - Sector(r.b)) % 12 + 12) % 12;
            }
        } else if (r.shape == FortShape::Block) {
            // A tower's stair in its middle, wide to 0.75 m short of its shell (a gate tower's 1 m: its room is 1.5 m);
            // the keep's in its back corner away from the door, against its 3 m shell, turned so that its step flush with
            // each floor faces the room.
            // The mage tower's beside its middle, so its rooms keep their middles.
            const bool isKeep = r.block == FortBlock::Keep;
            s.radius = isKeep ? 1.5f : (r.block == FortBlock::GateTower ? 1.0f : 1.25f);
            const float k = isKeep ? -(r.half - 3.0f - s.radius) : 0.0f;
            const glm::vec2 side(-r.b.y, r.b.x);
            s.centre = r.a + r.b * k + side * k;
            if (r.block == FortBlock::MageTower) s.centre = r.a - side * kMageTowerStairOffset;
            s.foot = r.lo;
            s.top = r.hi;
            s.phase = isKeep ? 7 : 0;
            if (!isKeep && r.walkLeft > -1.0e29f && r.walkRight > -1.0e29f && r.walkLeft != r.walkRight) {
                // 2 wall walks at 2 heights: each one's landing is the half of the tower on its side, so the stair turns
                // until the step at each landing's height lies on that landing's half.
                const auto middle = [&](float level, int phase) {   // the sine of the step's middle from the block's axis
                    const int k = ((int(std::floor((level - r.lo) / 0.25f + 0.5f)) - 1 - phase) % 12 + 12) % 12;
                    return kTurn[k][1] + kTurn[(k + 1) % 12][1];
                };
                float best = -1.0e30f;
                for (int phase = 0; phase < 12; ++phase) {
                    const float share = std::min(middle(r.walkLeft, phase), -middle(r.walkRight, phase));
                    if (share > best + 1.0e-3f) {
                        best = share;
                        s.phase = phase;
                    }
                }
            }
        }
        return s;
    }

    bool FortRows(const FortPlan& plan, int x0, int z0, int x1, int z1, int& lo, int& hi, const float* ground, float vs) {
        bool any = false;
        float cur[kChunkSize * kChunkSize];
        if (ground) std::copy(ground, ground + kChunkSize * kChunkSize, cur);
        for (const FortRecord& r : plan.records) {
            if (r.max.x <= x0 || r.min.x >= x1 || r.max.z <= z0 || r.min.z >= z1) continue;
            if (ground && IsTerrain(r)) {
                // The rows it cuts or fills in these columns: from 1 m under the lower of the ground before and after it to
                // 0.75 m over the higher (a kerb).
                float before[kChunkSize * kChunkSize];
                std::copy(cur, cur + kChunkSize * kChunkSize, before);
                ShapeFortGround(r, vs, x0, z0, cur);
                for (int z = std::max(r.min.z, z0); z < std::min(r.max.z, z0 + kChunkSize); ++z)
                    for (int x = std::max(r.min.x, x0); x < std::min(r.max.x, x0 + kChunkSize); ++x) {
                        const size_t i = size_t((x - x0) + (z - z0) * kChunkSize);
                        const int a = int(std::floor(std::min(before[i], cur[i]) - 1.0f / vs)), b = int(std::ceil(std::max(before[i], cur[i]) + 0.75f / vs)) + 1;
                        lo = any ? std::min(lo, a) : a;
                        hi = any ? std::max(hi, b) : b;
                        any = true;
                    }
                continue;
            }
            lo = any ? std::min(lo, r.min.y) : r.min.y;
            hi = any ? std::max(hi, r.max.y) : r.max.y;
            any = true;
        }
        return any;
    }

    void StampFort(const FortPlan& plan, const WorldMaterials& m, float vs, const glm::ivec3& coord, const float* natural, Chunk& chunk) {
        FortStamper(plan, m, vs, coord, natural, chunk).Stamp();
    }
}

namespace vortex::voxel::fortplan {

    FortPlanner::FortPlanner(const LandMap& map, const LandGeneratorSettings& land)
        : map(map), land(land), site(map.site), m(land.materials), vs(land.voxelSize), summit(land.origin + glm::vec2(site.x, site.z)) {}

    FortPlan FortPlanner::Plan() {
        if (!site.placed) return std::move(plan);
        plan.placed = true;
        plan.site = site;
        plan.origin = land.origin;
        Frame();
        Terrain();
        Walls();
        Stairs();
        Blocks();
        KeepTower();
        Pads();
        Gatehouses();
        Walkway();
        Hall();
        LeanTos();
        Market();
        WeakSpots();
        Undercroft();
        SecretStair();
        Cistern();
        Kitchen();
        Jail();
        Armory();
        LivingRooms();
        MageTower();
        LightsAndProps();
        Spawns();
        SiegeChecks();
        Rooms();
        return std::move(plan);
    }

    void FortPlanner::box(glm::vec3 lo, glm::vec3 hi, uint8_t id) {
        plan.records.push_back(FortBoxRecord(glm::vec2(lo.x, lo.z), glm::vec2(hi.x, hi.z), lo.y, hi.y, id, vs));
    }

    // A box in plan metres (x, z in the frame, heights over the floor).
    void FortPlanner::fbox(float x0, float z0, float x1, float z1, float y0, float y1, uint8_t id) {
        const glm::vec2 a = P(x0, z0), b = P(x1, z1);
        box(glm::vec3(std::min(a.x, b.x), Y(y0), std::min(a.y, b.y)), glm::vec3(std::max(a.x, b.x), Y(y1), std::max(a.y, b.y)), id);
    }

    // A beam in plan metres from a to b (x, z), its heights over the floor.
    void FortPlanner::beam(glm::vec2 a, glm::vec2 b, float half, float y0, float y1, uint8_t id, float rise) {
        plan.records.push_back(FortBeamRecord(P(a.x, a.y), P(b.x, b.y), half, Y(y0), Y(y1), id, rise, vs));
    }

    // The lowest and highest ground in a world rectangle, sampled every half metre.
    void FortPlanner::groundRange(glm::vec2 lo, glm::vec2 hi, float& gLo, float& gHi) const {
        gLo = 1.0e30f;
        gHi = -1.0e30f;
        for (float z = lo.y; z <= hi.y + 0.25f; z += 0.5f)
            for (float x = lo.x; x <= hi.x + 0.25f; x += 0.5f) {
                const float g = ground(glm::vec2(std::min(x, hi.x), std::min(z, hi.y)));
                gLo = std::min(gLo, g);
                gHi = std::max(gHi, g);
            }
    }

    void FortPlanner::mark(FortPart part) {
        for (size_t i = marked; i < plan.records.size(); ++i) plan.records[i].part = part;
        marked = plan.records.size();
    }

    // A door from a wall walk into a block: where the walk's centre line (through `on`, along `dir`, both in plan
    // metres) leaves the block's D shape, found by halving the interval (+, -, *, / only).
    void FortPlanner::walkDoor(size_t bi, glm::vec2 on, glm::vec2 dir, float walk) {
        FortRecord& t = plan.records[bi];
        const glm::vec2 o = t.b, side(-o.y, o.x), q = P(on.x, on.y) - t.a, dw = Dir(dir.x, dir.y);
        const glm::vec2 p0(Dot(q, o), Dot(q, side)), d(Dot(dw, o), Dot(dw, side));
        const auto dist = [](glm::vec2 x) {
            const float au = std::abs(x.x), av = std::abs(x.y);
            return x.x <= 0.0f ? std::max(au, av) : std::max(std::max(x.x, av), (x.x + av) * 0.70710678f);
        };
        float t0 = 0.0f, t1 = 8.0f;
        for (int i = 0; i < 40; ++i) {
            const float tm = 0.5f * (t0 + t1);
            (dist(p0 + d * tm) < t.half ? t0 : t1) = tm;
        }
        const glm::vec2 at = p0 + d * t1;
        // A block holds 2 walk doors: a second one on the first one's side takes the other place.
        if (at.y > 0.0f ? t.walkLeft < -1.0e29f : t.walkRight > -1.0e29f) {
            t.walkLeft = Y(walk);
            t.walkLeftU = at.x;
            t.walkLeftV = at.y;
            t.walkLeftDir = d;
        } else {
            t.walkRight = Y(walk);
            t.walkRightU = at.x;
            t.walkRightV = at.y;
            t.walkRightDir = d;
        }
    }

    size_t FortPlanner::block(FortBlock kind, glm::vec2 c, glm::vec2 out, float half, float floor, float top) {
        FortRecord r;
        r.shape = FortShape::Block;
        r.block = kind;
        r.a = P(c.x, c.y);
        r.b = Dir(out.x, out.y);
        r.half = half;
        r.lo = Y(floor);
        r.hi = Y(top);
        const float reach = (half + kBatterMax + 0.25f) * (std::abs(r.b.x) + std::abs(r.b.y)) + vs;
        float gLo = 0.0f, gHi = 0.0f;
        groundRange(r.a - reach, r.a + reach, gLo, gHi);
        const float crown = kind == FortBlock::Keep ? 2.5f + kMerlon : kParapet + kMerlon;
        SetFortBounds(r, vs, r.a - reach, r.a + reach, std::min(gLo, r.lo - 0.5f) - kFoundation - 1.0f, r.hi + crown + vs);
        plan.records.push_back(r);
        return plan.records.size() - 1;
    }

    size_t FortPlanner::tunnel(glm::vec2 a, glm::vec2 b, float lo, float hi, float half, float height) {
        FortRecord r;
        r.shape = FortShape::Tunnel;
        r.a = P(a.x, a.y);
        r.b = P(b.x, b.y);
        r.lo = Y(lo);
        r.hi = Y(hi);
        r.half = half;
        r.height = height;
        const float reach = half + 0.5f;
        float gLo = 0.0f, gHi = 0.0f;
        groundRange(glm::min(r.a, r.b) - reach, glm::max(r.a, r.b) + reach, gLo, gHi);
        SetFortBounds(r, vs, glm::min(r.a, r.b) - reach, glm::max(r.a, r.b) + reach, std::min(std::min(r.lo, r.hi), gLo) - 0.5f,
                  std::max(r.lo, r.hi) + height + 0.5f);
        plan.records.push_back(r);
        return plan.records.size() - 1;
    }

    // A spiral stair from lo up to hi; its top step faces `out` (plan metres; none: any way).
    void FortPlanner::spiral(glm::vec2 c, float lo, float hi, float height, glm::vec2 out) {
        FortRecord sp;
        sp.shape = FortShape::Spiral;
        sp.a = P(c.x, c.y);
        sp.lo = Y(lo);
        sp.hi = Y(hi);
        sp.half = 1.25f;
        sp.b = Dir(out.x, out.y);
        sp.height = height;
        SetFortBounds(sp, vs, sp.a - (sp.half + 0.5f), sp.a + (sp.half + 0.5f), sp.lo - 0.5f, sp.hi + 2.5f);
        plan.records.push_back(sp);
    }
}

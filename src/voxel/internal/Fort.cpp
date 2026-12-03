module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

module vortex.voxel;

// Hollowkeep's fort plan and stamper (engine/docs/design/fortress.md, [fort-1]). The plan turns the baked site into
// records; the stamper decides each voxel of a record from the record and its column's ground only, so a chunk's
// voxels never depend on the chunks around it.

namespace vortex::voxel {

    namespace {
        constexpr float kFoundation = 1.5f;      // every part reaches this far under its own column's ground
        constexpr float kWallBatter = 2.5f;      // a wall's batter ends this high over its column's ground
        constexpr float kBlockBatter = 3.0f;     // a tower's or the keep's
        constexpr float kBatterRun = 3.0f;       // 1 m out per 3 m up: 18.4 degrees
        constexpr float kBatterMax = 1.0f;       // below that the flare is buried
        constexpr float kParapet = 1.2f, kMerlon = 0.75f;
        constexpr float kClearOverGround = 14.0f;   // the ditch clears this high over the ground (trees, rocks)

        float Cross(glm::vec2 x, glm::vec2 y) { return x.x * y.y - x.y * y.x; }
        float Dot(glm::vec2 x, glm::vec2 y) { return x.x * y.x + x.y * y.y; }
        float Length(glm::vec2 v) { return std::sqrt(v.x * v.x + v.y * v.y); }

        /// Merlons 2 m wide with embrasures of 0.75 m, by the distance along the parapet.
        bool Merlon(float along) { return along - 2.75f * std::floor(along / 2.75f) < 2.0f; }

        /// How far a battered face stands out at height y under the batter's top.
        float Batter(float y, float top) { return y < top ? std::min(kBatterMax, (top - y) / kBatterRun) : 0.0f; }

        /// Quoins: alternate courses of 0.75 x 0.375 m and 0.375 x 0.75 m blocks at a square corner; du and dv are the
        /// distances in from the corner's two faces.
        bool Quoin(float du, float dv, float course) {
            const bool even = int(std::floor(course / 0.375f)) % 2 == 0;
            return even ? (du < 0.75f && dv < 0.375f) : (du < 0.375f && dv < 0.75f);
        }

        /// The 12 directions of a spiral stair's steps, 30 degrees apart, as literals (no libm function decides a voxel).
        constexpr float kTurn[12][2] = {{1.0f, 0.0f},   {0.8660254f, 0.5f},   {0.5f, 0.8660254f},   {0.0f, 1.0f},
                                        {-0.5f, 0.8660254f}, {-0.8660254f, 0.5f}, {-1.0f, 0.0f},  {-0.8660254f, -0.5f},
                                        {-0.5f, -0.8660254f}, {0.0f, -1.0f},  {0.5f, -0.8660254f}, {0.8660254f, -0.5f}};

        /// The sector (0..11) of q around a spiral stair's middle.
        int Sector(glm::vec2 q) {
            for (int k = 0; k < 12; ++k) {
                const glm::vec2 a(kTurn[k][0], kTurn[k][1]), b(kTurn[(k + 1) % 12][0], kTurn[(k + 1) % 12][1]);
                if (Cross(a, q) >= 0.0f && Cross(q, b) > 0.0f) return k;
            }
            return 0;
        }

        /// A spiral stair (fortress.md "Towers"): in a sector whose lowest step tops `base` (0.25 m per sector, 3 m a turn),
        /// a voxel at `rel` over the stair's foot is step when it lies within 0.5 m under the next step's top, so the
        /// steps overlap and carry each other.
        bool Step(float rel, float base) {
            const float top = std::floor((rel - base) / 3.0f + 1.0f) * 3.0f + base;
            return rel >= top - 0.5f;
        }

        /// A splayed arrow slit through a shell, by the depth into the shell (0 at the outer face): 0.14 m wide outside,
        /// 1 m wide at the inner face.
        bool Slit(float lateral, float depthIn, float shell) { return lateral < 0.07f + 0.43f * std::clamp(depthIn / shell, 0.0f, 1.0f); }

        /// The ground-plane direction away from the game's sun (0.45, 0.7, 0.35): faces turned this way take damp.
        constexpr float kShadeX = -0.78935f, kShadeZ = -0.61394f;

        /// A number in [0, 1) from 2 integers (ragged edges: repair patches, unfinished tops).
        float Ragged(int a, int b) {
            uint32_t h = uint32_t(a) * 0x9e3779b1u ^ (uint32_t(b) + 0x7f4a7c15u) * 0x85ebca77u;
            h ^= h >> 15;
            h *= 0x2c1b3c6du;
            h ^= h >> 12;
            return float(h >> 8) * (1.0f / 16777216.0f);
        }

        /// Damp on a battered base: the outer 0.25 m of a face turned from the sun, up to 1-1.5 m over the ground.
        bool Damp(float outward, float depthIn, float aboveGround, int along) {
            return outward > 0.25f && depthIn < 0.25f && aboveGround < 1.5f - 0.5f * Ragged(along, 7);
        }

        uint64_t Mix(uint64_t x) {
            x ^= x >> 30;
            x *= 0xbf58476d1ce4e5b9ull;
            x ^= x >> 27;
            x *= 0x94d049bb133111ebull;
            return x ^ (x >> 31);
        }

        /// Coursed masonry: blocks 0.75 x 0.375 m, each course offset by half a block; about 1 in 5 darker, 1 in 7 warmer.
        uint8_t Tone(const WorldMaterials& m, float along, float ym) {
            const int course = int(std::floor(ym / 0.375f));
            const int block = int(std::floor((along + 50.0f + ((course & 1) != 0 ? 0.375f : 0.0f)) / 0.75f));
            const float h = Ragged(block * 131 + course, course * 7 + 3);
            return h < 0.2f ? m.ashlarDark : h < 0.34f ? m.ashlarWarm : m.ashlar;
        }

        bool IsTerrain(const FortRecord& r) { return r.shape == FortShape::Crag || r.shape == FortShape::Road; }

        /// The horizontal distance from p to a Crag's outline: negative inside.
        float OutlineDistance(const FortRecord& r, glm::vec2 p) {
            float best = 1.0e30f;
            bool inside = false;
            for (int i = 0, j = int(r.corners) - 1; i < int(r.corners); j = i++) {
                const glm::vec2 a(r.points[size_t(j)].x, r.points[size_t(j)].y), b(r.points[size_t(i)].x, r.points[size_t(i)].y);
                if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y)) inside = !inside;
                const glm::vec2 d = b - a;
                const float t = std::clamp(Dot(p - a, d) / std::max(Dot(d, d), 1.0e-6f), 0.0f, 1.0f);
                best = std::min(best, Length(p - (a + d * t)));
            }
            return inside ? -best : best;
        }

        /// A terrain record's surface at p (metres) over the ground g; `d` gets the distance out of its outline or bed
        /// (negative or 0 on it) and `top` its own level there.
        float TerrainSurface(const FortRecord& r, glm::vec2 p, float g, float& d, float& top) {
            if (r.shape == FortShape::Crag) {
                d = OutlineDistance(r, p);
                top = r.hi;
            } else {
                float best = 1.0e30f;
                top = r.points[0].z;
                for (int i = 0; i + 1 < int(r.corners); ++i) {
                    const glm::vec3 a = r.points[size_t(i)], b = r.points[size_t(i + 1)];
                    // A segment whose box lies farther than the nearest so far cannot be nearer.
                    const float gx = std::max({std::min(a.x, b.x) - p.x, p.x - std::max(a.x, b.x), 0.0f});
                    const float gz = std::max({std::min(a.y, b.y) - p.y, p.y - std::max(a.y, b.y), 0.0f});
                    if (std::max(gx, gz) >= best) continue;
                    const glm::vec2 a2(a.x, a.y), ab = glm::vec2(b.x, b.y) - a2;
                    const float t = std::clamp(Dot(p - a2, ab) / std::max(Dot(ab, ab), 1.0e-6f), 0.0f, 1.0f);
                    const float dist = Length(p - (a2 + ab * t));
                    if (dist < best) {
                        best = dist;
                        top = a.z + (b.z - a.z) * t;
                    }
                }
                d = best - r.half;
            }
            if (d <= 0.0f) return top;
            return std::clamp(g, top - kFortRockFace * d, top + kFortRockFace * d);
        }
    }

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

    glm::vec3 FortFramePoint(const FortPlan& plan, glm::vec3 f) {
        const glm::vec2 p = plan.frameOrigin + plan.east * f.x + plan.south * f.z;
        return glm::vec3(p.x, plan.base + f.y, p.y);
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

    namespace {
        /// The plan's levels (castle-siege.md "Heights and sections") at plan point (x, z), for the frame's choice: the
        /// keep's crag, the Horn crag, the core, the barbican and the outer ward; -1e30 outside the castle.
        float DesignLevel(float x, float z) {
            if (x >= 89.0f && x <= 115.0f && z >= 27.5f && z <= 52.5f) return 12.0f;
            if ((x - 21.0f) * (x - 21.0f) + (z - 39.5f) * (z - 39.5f) <= 64.0f) return 10.0f;
            if (x >= 29.0f && x <= 90.0f && z >= 27.0f && z <= 49.0f) return 4.0f;
            if (x >= 1.0f && x <= 13.0f && z >= 1.0f && z <= 19.0f) return -1.0f;
            if (x >= -2.5f && x <= 114.5f && z >= -2.5f && z <= 23.0f) return 0.0f;
            if (x >= 9.0f && x <= 116.0f && z >= 23.0f && z <= 53.0f) return 0.0f;
            return -1.0e30f;
        }
    }

    FortPlan PlanFort(const LandMap& map, const LandGeneratorSettings& land) {
        FortPlan plan;
        const LandSite& site = map.site;
        if (!site.placed) return plan;
        plan.placed = true;
        plan.site = site;
        plan.origin = land.origin;
        const WorldMaterials& m = land.materials;
        const float vs = land.voxelSize;
        const auto V = [vs](float metres) { return int(std::floor(metres / vs)); };
        // A box holds the voxels whose centres lie in it, the rule of every other shape (a wall, a block, a beam, a roof),
        // so a box and a block whose faces the plan puts in one plane end on one voxel plane at any voxel size.
        const auto C = [vs](float metres) { return int(std::ceil(metres / vs - 0.5f)); };
        const glm::vec2 summit = land.origin + glm::vec2(site.x, site.z);
        const auto natural = [&](glm::vec2 p) { return LandHeight(map, land, p.x, p.y); };

        // 1. The frame (castle-siege.md "Plan (top view)"): plan metres, x east and z south, heights over the outer ward's
        // floor; the keep's middle at (102, 40) on the site's summit. Of the 4 turns from the gate's axis and the floor's
        // heights 8-24 m under the summit, the plan takes the pair that moves the least ground (sampled every 4 m; a cut
        // counts twice a fill: a deep cut is a canyon) and keeps the ring road and the camp in the open.
        constexpr float kKeepX = 102.0f, kKeepZ = 40.0f;
        {
            const glm::vec2 gate = LandSiteGateAxis(site);
            float bestCost = 1.0e30f;
            for (int turn = 0; turn < 4; ++turn) {
                glm::vec2 east = -gate;
                for (int k = 0; k < turn; ++k) east = glm::vec2(-east.y, east.x);
                const glm::vec2 south(-east.y, east.x);
                std::vector<float> offsets;
                for (float fz = -2.0f; fz <= 53.0f; fz += 4.0f)
                    for (float fx = -2.0f; fx <= 115.0f; fx += 4.0f) {
                        const float level = DesignLevel(fx, fz);
                        if (level < -1.0e29f) continue;
                        offsets.push_back(natural(summit + east * (fx - kKeepX) + south * (fz - kKeepZ)) - level);
                    }
                const auto moved = [](float o) { return o > 0.0f ? 2.0f * o : -o; };
                // The ring road (castle-siege.md "Plan (top view)"): every 4 m from the camp to the drawbridge, the land on its line
                // and 4 m and 7 m to each side; the camp's pad. The road runs in the open: a turn whose road would cut into a
                // slope beside it, or whose camp stands on steep ground, scores badly.
                const auto at = [&](float x, float z) { return natural(summit + east * (x - kKeepX) + south * (z - kKeepZ)); };
                std::vector<float> line;
                std::vector<std::array<float, 4>> sides;
                for (float t = 0.0f; t <= 190.0f; t += 4.0f) {
                    const bool west = t >= 138.0f;
                    const glm::vec2 q = west ? glm::vec2(-12.0f, 64.0f - (t - 138.0f)) : glm::vec2(126.0f - t, 64.0f);
                    const glm::vec2 n = west ? glm::vec2(1.0f, 0.0f) : glm::vec2(0.0f, 1.0f);
                    line.push_back(at(q.x, q.y));
                    sides.push_back({at(q.x + n.x * 4.0f, q.y + n.y * 4.0f), at(q.x - n.x * 4.0f, q.y - n.y * 4.0f), at(q.x + n.x * 7.0f, q.y + n.y * 7.0f),
                                     at(q.x - n.x * 7.0f, q.y - n.y * 7.0f)});
                }
                float campLo = 1.0e30f, campHi = -1.0e30f;
                for (float z = 62.0f; z <= 76.0f; z += 2.0f)
                    for (float x = 118.0f; x <= 132.0f; x += 2.0f) {
                        campLo = std::min(campLo, at(x, z));
                        campHi = std::max(campHi, at(x, z));
                    }
                for (int k = 0; k <= 16; ++k) {
                    const float base = site.keepGround - 24.0f + float(k);
                    float cost = 0.0f;
                    for (const float o : offsets) cost += moved(o - base);
                    std::vector<float> h(line.size());
                    for (size_t i = 0; i < line.size(); ++i) h[i] = line[i] - base;
                    h.back() = -1.0f;
                    for (size_t i = h.size() - 1; i-- > 0;) h[i] = std::clamp(h[i], h[i + 1] - 4.0f / 9.0f, h[i + 1] + 4.0f / 9.0f);
                    for (size_t i = 0; i < line.size(); ++i) {
                        cost += 4.0f * moved(line[i] - base - h[i]);
                        for (const float s : sides[i]) cost += 4.0f * std::max(0.0f, s - base - h[i] - 1.5f);
                    }
                    cost += 40.0f * (campHi - campLo) + 20.0f * moved(campLo - base - h[0]);
                    if (cost < bestCost - 0.01f) {
                        bestCost = cost;
                        plan.turn = turn;
                        plan.east = east;
                        plan.south = south;
                        plan.base = base;
                    }
                }
            }
        }
        const glm::vec2 E = plan.east, S = plan.south;
        plan.frameOrigin = summit - E * kKeepX - S * kKeepZ;
        const float H0 = plan.base;
        const auto P = [&](float x, float z) { return plan.frameOrigin + E * x + S * z; };
        const auto Dir = [&](float x, float z) { return E * x + S * z; };
        const auto Y = [H0](float h) { return H0 + h; };
        const auto P3 = [&](float x, float h, float z) { return FortFramePoint(plan, glm::vec3(x, h, z)); };
        plan.keep = P(kKeepX, kKeepZ);
        plan.keepGround = Y(12.0f);
        plan.axis = -E;                  // the keep's door and the outer gate face west
        plan.across = S;
        plan.gatePoint = P(0.0f, 12.0f);
        plan.gateGround = Y(-1.0f);
        plan.innerGate = P(84.0f, 25.5f);
        plan.bridgeSpan = 10.0f;
        const auto ground = [&](glm::vec2 p) { return FortGroundAt(plan, p.x, p.y, natural(p)); };

        const auto setBounds = [&](FortRecord& r, glm::vec2 lo, glm::vec2 hi, float y0, float y1) {
            r.min = glm::ivec3(V(lo.x), V(y0), V(lo.y));
            r.max = glm::max(glm::ivec3(V(hi.x) + 1, V(y1) + 1, V(hi.y) + 1), r.min + 1);
        };
        const auto boxRecord = [&](glm::vec3 lo, glm::vec3 hi, uint8_t id, glm::ivec3 vmin, glm::ivec3 vmax) {
            FortRecord r;
            r.shape = FortShape::Box;
            r.id = id;
            r.a = glm::vec2(lo.x, lo.z);
            r.b = glm::vec2(hi.x, hi.z);
            r.lo = lo.y;
            r.hi = hi.y;
            r.min = vmin;
            r.max = glm::max(vmax, r.min + 1);
            plan.records.push_back(r);
        };
        const auto box = [&](glm::vec3 lo, glm::vec3 hi, uint8_t id) {
            boxRecord(lo, hi, id, glm::ivec3(C(lo.x), C(lo.y), C(lo.z)), glm::ivec3(C(hi.x), C(hi.y), C(hi.z)));
        };
        // A box in plan metres (x, z in the frame, heights over the floor).
        const auto fbox = [&](float x0, float z0, float x1, float z1, float y0, float y1, uint8_t id) {
            const glm::vec2 a = P(x0, z0), b = P(x1, z1);
            box(glm::vec3(std::min(a.x, b.x), Y(y0), std::min(a.y, b.y)), glm::vec3(std::max(a.x, b.x), Y(y1), std::max(a.y, b.y)), id);
        };
        // The lowest and highest ground in a world rectangle, sampled every half metre.
        const auto groundRange = [&](glm::vec2 lo, glm::vec2 hi, float& gLo, float& gHi) {
            gLo = 1.0e30f;
            gHi = -1.0e30f;
            for (float z = lo.y; z <= hi.y + 0.25f; z += 0.5f)
                for (float x = lo.x; x <= hi.x + 0.25f; x += 0.5f) {
                    const float g = ground(glm::vec2(std::min(x, hi.x), std::min(z, hi.y)));
                    gLo = std::min(gLo, g);
                    gHi = std::max(gHi, g);
                }
        };
        size_t marked = 0;
        const auto mark = [&](FortPart part) {
            for (size_t i = marked; i < plan.records.size(); ++i) plan.records[i].part = part;
            marked = plan.records.size();
        };
        // A number in [0, 1) from the site and k: the crags' outlines differ per map.
        const auto jitter = [&](int k) { return Ragged(V(summit.x) * 31 + k, V(summit.y)); };

        // 2. The terrain (castle-siege.md "What the stamper must learn"): the mound and its scarps, the wards' floors, the
        // Horn and the Anvil, the ditch, the camp and the ring road. Each record's faces drop sheer to the ground
        // the records before it left.
        const auto terrainBounds = [&](FortRecord& r, glm::vec2 lo, glm::vec2 hi, float yLo, float yHi) {
            float gLo = yLo, gHi = yHi;
            for (float z = lo.y - 24.0f; z <= hi.y + 24.0f; z += 2.0f)
                for (float x = lo.x - 24.0f; x <= hi.x + 24.0f; x += 2.0f) {
                    const float g = ground(glm::vec2(x, z));
                    gLo = std::min(gLo, g);
                    gHi = std::max(gHi, g);
                }
            const float reach = std::min(24.0f, std::max(yHi - gLo, gHi - yLo) / kFortRockFace + 1.0f);
            setBounds(r, lo - reach, hi + reach, std::min(gLo, yLo) - 1.5f, std::max(gHi, yHi) + 1.0f);
        };
        const auto crag = [&](const std::vector<glm::vec2>& outline, float top, uint8_t face, uint8_t fill, uint8_t cover) {
            FortRecord r;
            r.shape = FortShape::Crag;
            r.id = face;
            r.fill = fill;
            r.cover = cover;
            r.hi = Y(top);
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            for (const glm::vec2 q : outline) {
                const glm::vec2 w = P(q.x, q.y);
                r.points.push_back(glm::vec3(w.x, w.y, 0.0f));
                ++r.corners;
                lo = glm::min(lo, w);
                hi = glm::max(hi, w);
            }
            terrainBounds(r, lo, hi, r.hi, r.hi);
            plan.records.push_back(r);
        };
        // A crag's outline round (cx, cz): `count` corners on an ellipse of radii (rx, rz), each pushed out by up to `rough`.
        const auto rough = [&](float cx, float cz, float rx, float rz, int count, float roughness, int salt) {
            static constexpr float kRing[12][2] = {{1.0f, 0.0f},   {0.8660254f, 0.5f},   {0.5f, 0.8660254f},   {0.0f, 1.0f},
                                                   {-0.5f, 0.8660254f}, {-0.8660254f, 0.5f}, {-1.0f, 0.0f},  {-0.8660254f, -0.5f},
                                                   {-0.5f, -0.8660254f}, {0.0f, -1.0f},  {0.5f, -0.8660254f}, {0.8660254f, -0.5f}};
            std::vector<glm::vec2> out;
            for (int k = 0; k < 12; k += 12 / count) {
                const float grow = 1.0f + roughness * jitter(salt + k) / std::max(rx, rz);
                out.emplace_back(cx + kRing[k][0] * rx * grow, cz + kRing[k][1] * rz * grow);
            }
            return out;
        };
        crag({{-2.5f, -2.5f}, {117.5f, -2.5f}, {117.5f, 27.0f}, {117.5f, 53.0f}, {29.0f, 53.0f}, {10.0f, 51.0f}, {9.0f, 23.0f}, {-2.5f, 23.0f}}, 0.0f,
             m.basalt, m.stone, m.dirt);
        crag({{1.25f, 1.25f}, {13.0f, 1.25f}, {13.0f, 19.0f}, {1.25f, 19.0f}}, -1.0f, m.stone, m.stone, m.gravel);
        crag({{29.0f, 28.5f}, {90.0f, 28.5f}, {90.0f, 49.0f}, {70.0f, 50.0f + jitter(1)}, {50.0f, 49.5f + jitter(2)}, {29.0f, 49.0f}}, 4.0f, m.basalt,
             m.stone, m.dirt);
        crag(rough(21.0f, 39.5f, 8.0f, 8.5f, 12, 1.5f, 10), 10.0f, m.basalt, m.basalt, m.basalt);
        {
            // The Anvil: a rectangle of 10 corners round the keep, each corner pushed out by up to 1.5 m.
            std::vector<glm::vec2> o = {{89.0f, 27.5f}, {102.0f, 27.0f}, {115.0f, 27.5f}, {115.5f, 40.0f}, {115.0f, 52.5f},
                                        {108.0f, 53.0f}, {96.0f, 53.0f}, {89.0f, 52.5f}, {88.5f, 46.0f}, {89.0f, 34.0f}};
            for (size_t k = 0; k < o.size(); ++k) {
                const glm::vec2 d = glm::vec2(o[k].x - kKeepX, o[k].y - kKeepZ);
                o[k] += d / Length(d) * (1.5f * jitter(20 + int(k)));
            }
            o[8].x = 88.5f;   // the timber stair's landing stays where it is
            o[9].x = 89.0f;
            crag(o, 12.0f, m.basalt, m.basalt, m.basalt);
        }
        crag({{-8.0f, -4.0f}, {-3.0f, -4.0f}, {-3.0f, 24.0f}, {-8.0f, 24.0f}}, -6.0f, m.basalt, m.basalt, m.gravel);
        // The ring road and the camp at its foot: from the camp west under the core's cliffs, then north along the ditch to
        // the drawbridge. The bed follows the land where it can, climbs or falls at most 1 in 9 and ends level with the
        // drawbridge (its last 4 m level); the camp is a pad at the road's first height.
        float campLevel = 0.0f, campX = 124.0f;
        {
            std::vector<glm::vec2> line;   // plan x, z every 4 m
            for (float t = 0.0f; t <= 190.0f; t += 4.0f) line.push_back(t < 138.0f ? glm::vec2(126.0f - t, 64.0f) : glm::vec2(-12.0f, 64.0f - (t - 138.0f)));
            line.emplace_back(-12.0f, 10.0f);
            std::vector<float> h(line.size());
            for (size_t i = 0; i < line.size(); ++i) h[i] = ground(P(line[i].x, line[i].y)) - H0;
            h.back() = -1.0f;
            h[h.size() - 2] = -1.0f;
            for (size_t i = h.size() - 2; i-- > 0;) {
                const float rise = Length(line[i + 1] - line[i]) / 9.0f;
                h[i] = std::clamp(h[i], h[i + 1] - rise, h[i + 1] + rise);
            }
            // The camp and the road's foot stand in the open: the road starts at the first point of its south leg whose
            // land 4 m and 7 m to each side lies at most 2 m over the bed (castle-siege.md "Plan (top view)"), keeping 100 m or
            // more of road; the camp's pad lies 10 m out from it.
            size_t first = 0;
            for (size_t i = 0; i < line.size(); ++i) {
                float cut = -1.0e30f;
                for (const float s : {-7.0f, -4.0f, 4.0f, 7.0f}) cut = std::max(cut, natural(P(line[i].x, line[i].y + s)) - H0 - h[i]);
                if (cut <= 2.0f || 4.0f * float(line.size() - 1 - i) <= 100.0f) {
                    first = i;
                    break;
                }
            }
            line.erase(line.begin(), line.begin() + std::ptrdiff_t(first));
            h.erase(h.begin(), h.begin() + std::ptrdiff_t(first));
            campLevel = h[0];
            campX = line[0].x;
            crag({{campX - 7.0f, 67.0f}, {campX + 7.0f, 67.0f}, {campX + 7.0f, 81.0f}, {campX - 7.0f, 81.0f}}, campLevel, m.stone, m.stone, m.gravel);
            FortRecord r;
            r.shape = FortShape::Road;
            r.id = m.basalt;
            r.fill = m.stone;
            r.cover = m.gravel;
            r.half = 2.0f;
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            float yLo = 1.0e30f, yHi = -1.0e30f;
            for (size_t i = 0; i < line.size(); ++i) {
                const glm::vec2 w = P(line[i].x, line[i].y);
                r.points.push_back(glm::vec3(w.x, w.y, Y(h[i])));
                ++r.corners;
                lo = glm::min(lo, w);
                hi = glm::max(hi, w);
                yLo = std::min(yLo, Y(h[i]));
                yHi = std::max(yHi, Y(h[i]));
            }
            terrainBounds(r, lo - r.half, hi + r.half, yLo, yHi);
            plan.records.push_back(r);
        }
        mark(FortPart::Site);

        // 3. Walls (fortress.md "Walls"): the curtain 2.5 m thick with its walk 8.8 m over the outer ward, the barbican's
        // walls at the same walk, the core's walls 2 m thick with their walk 8.8 m over the core (12.8). Each run between
        // towers is one Wall record; `out` is the side attackers stand on.
        const auto wall = [&](glm::vec2 a, glm::vec2 b, float half, float walkA, float walkB, glm::vec2 out, float flatA, float flatB) {
            FortRecord r;
            r.shape = FortShape::Wall;
            r.a = P(a.x, a.y);
            r.b = P(b.x, b.y);
            r.half = half;
            r.lo = Y(walkA);
            r.hi = Y(walkB);
            r.out = Dir(out.x, out.y);
            r.flatA = flatA;
            r.flatB = flatB;
            const float len = Length(r.b - r.a);
            const glm::vec2 d = (r.b - r.a) / len, n = r.out;
            float runLow = 1.0e30f;
            for (float t = -half; t <= len + half + 0.25f; t += 0.5f) {
                const glm::vec2 p = r.a + d * std::min(t, len + half);
                for (const float s : {-half - 0.5f, 0.0f, half + 1.0f, half + kBatterMax + 1.25f}) runLow = std::min(runLow, ground(p + n * s));
            }
            const float reach = half + kBatterMax + 1.25f + vs;
            setBounds(r, glm::min(r.a, r.b) - reach, glm::max(r.a, r.b) + reach, runLow - kFoundation - 1.0f, std::max(r.lo, r.hi) + kParapet + kMerlon + vs);
            plan.records.push_back(r);
            return plan.records.size() - 1;
        };
        const auto gap = [&](size_t i, float t0, float t1) {
            plan.records[i].gapLo = t0;
            plan.records[i].gapHi = t1;
        };
        constexpr float kWalk = 8.8f, kCoreWalk = 12.8f;
        const glm::vec2 north(0.0f, -1.0f), southOut(0.0f, 1.0f), west(-1.0f, 0.0f), eastOut(1.0f, 0.0f);
        // The curtain: north from the gatehouse past T1-T4 to the corner tower T5, east down to T6 and into the Anvil.
        const float curtainX[] = {23.5f, 32.0f, 54.0f, 78.0f, 100.0f, 112.0f};
        std::array<size_t, 5> northRuns{};
        for (int k = 0; k < 5; ++k) northRuns[size_t(k)] = wall({curtainX[k], 0.0f}, {curtainX[k + 1], 0.0f}, 1.25f, kWalk, kWalk, north, 4.5f, 4.5f);
        const size_t eastRun = wall({112.0f, 0.0f}, {112.0f, 18.0f}, 1.25f, kWalk, kWalk, eastOut, 4.5f, 4.5f);
        wall({112.0f, 18.0f}, {112.0f, 29.5f}, 1.25f, kWalk, kWalk, eastOut, 4.5f, 1.5f);
        for (const int k : {0, 1}) {
            plan.records[northRuns[size_t(k)]].trim |= FortTrim_Hoarding;   // the hoardings by the gatehouse
            plan.records[northRuns[size_t(k)]].max.y += V(3.0f) + 1;
        }
        mark(FortPart::Curtain);
        // The barbican: its west wall with the outer gate G1 between 2 gate towers, its north and south walls, the east
        // wall to the outer ward and the spur wall that bends the way from G1 to G2.
        const size_t barbicanNorth = wall({0.0f, 0.0f}, {14.0f, 0.0f}, 1.25f, kWalk, kWalk, north, 1.5f, 1.5f);
        plan.records[barbicanNorth].trim |= FortTrim_Hoarding;
        plan.records[barbicanNorth].max.y += V(3.0f) + 1;
        wall({0.0f, 0.0f}, {0.0f, 6.5f}, 1.25f, kWalk, kWalk, west, 1.5f, 1.5f);
        const size_t westG1 = wall({0.0f, 6.5f}, {0.0f, 17.5f}, 1.25f, kWalk, kWalk, west, 1.5f, 1.5f);
        gap(westG1, 3.5f, 7.5f);
        wall({0.0f, 17.5f}, {0.0f, 20.0f}, 1.25f, kWalk, kWalk, west, 1.5f, 1.5f);
        wall({0.0f, 20.0f}, {15.5f, 20.0f}, 1.0f, kWalk, kWalk, southOut, 1.5f, 1.5f);
        wall({15.5f, 9.0f}, {15.5f, 20.0f}, 1.0f, kWalk, kWalk, west, 1.5f, 1.5f);
        wall({8.0f, 8.0f}, {8.0f, 20.0f}, 1.0f, kWalk, kWalk, west, 1.5f, 1.5f);
        mark(FortPart::Barbican);
        // The core's walls: north over the ramp, west to the Horn, south on the cliff; the Anvil closes its east.
        wall({29.0f, 29.0f}, {84.0f, 29.0f}, 1.0f, kCoreWalk, kCoreWalk, north, 1.5f, 1.5f);
        wall({31.0f, 28.0f}, {31.0f, 47.0f}, 1.0f, kCoreWalk, kCoreWalk, west, 1.5f, 1.5f);
        wall({8.0f, 47.0f}, {90.5f, 47.0f}, 1.0f, kCoreWalk, kCoreWalk, southOut, 1.5f, 1.5f);
        // The Horn's west wall: where the land stands as high as the wards (the world map's plain), it closes the outer
        // ward's west lobe and the Horn crag from the barbican's south wall to the core's, rising from the curtain's walk.
        wall({9.0f, 19.0f}, {9.0f, 48.0f}, 1.0f, kWalk, kCoreWalk, west, 1.5f, 1.5f);
        mark(FortPart::InnerWall);
        // The walled ramp: a wall whose walk is the way up, 4 m in 54 m along the core's north wall, its parapet on the
        // outer ward's side.
        wall({30.0f, 25.0f}, {84.5f, 25.0f}, 2.25f, 0.0f, 4.0f, north, 0.5f, 2.5f);
        // A stair off its north side down into the outer ward by G3 (the defenders' short way to the walls and the postern).
        fbox(78.0f, 22.5f, 79.5f, 23.25f, 3.75f, 6.5f, 0);
        for (int k = 0; k < 15; ++k) fbox(78.0f, 22.5f - 0.25f * float(k + 1), 79.5f, 22.75f - 0.25f * float(k), -0.5f, 3.5f - 0.25f * float(k), m.ashlar);
        mark(FortPart::Ramp);

        // 4. Blocks: the flank towers, the gate towers, the Horn tower, the keep.
        const auto block = [&](FortBlock kind, glm::vec2 c, glm::vec2 out, float half, float floor, float top) {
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
            setBounds(r, r.a - reach, r.a + reach, std::min(gLo, r.lo - 0.5f) - kFoundation - 1.0f, r.hi + crown + vs);
            plan.records.push_back(r);
            return plan.records.size() - 1;
        };
        // A door from a wall walk into a block: where the walk's centre line (through `on`, along `dir`, both in plan
        // metres) leaves the block's D shape, found by halving the interval (+, -, *, / only).
        const auto walkDoor = [&](size_t bi, glm::vec2 on, glm::vec2 dir, float walk) {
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
            if (at.y > 0.0f) {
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
        };
        const auto towerRoof = [&](size_t bi, FortBlock footprint, float half) {
            const FortRecord t = plan.records[bi];
            FortRecord r;
            r.shape = FortShape::Roof;
            r.roof = FortRoof::Cone;
            r.block = footprint;
            r.a = t.a;
            r.b = t.b;
            r.half = half;
            r.lo = t.hi + kParapet + kMerlon;
            r.height = 2.0f;
            r.id = m.slate;
            const float reach = half * (std::abs(t.b.x) + std::abs(t.b.y)) + 0.5f + vs;
            setBounds(r, t.a - reach, t.a + reach, r.lo - 0.5f, r.lo + r.height * half + vs);
            plan.records.push_back(r);
        };
        const float towerTop = kWalk + 6.0f;
        for (int k = 1; k <= 4; ++k) {
            const float x = curtainX[k];
            const size_t t = block(FortBlock::Tower, {x, 0.0f}, north, 3.5f, 0.0f, towerTop);
            walkDoor(t, {x, 0.25f}, {1.0f, 0.0f}, kWalk);
            walkDoor(t, {x, 0.25f}, {-1.0f, 0.0f}, kWalk);
            towerRoof(t, FortBlock::Tower, 3.75f);
        }
        {
            const size_t t5 = block(FortBlock::Tower, {112.0f, 0.0f}, {0.70710678f, -0.70710678f}, 3.5f, 0.0f, towerTop);
            walkDoor(t5, {111.75f, 0.25f}, {-1.0f, 0.0f}, kWalk);
            walkDoor(t5, {111.75f, 0.25f}, {0.0f, 1.0f}, kWalk);
            towerRoof(t5, FortBlock::Tower, 3.75f);
            const size_t t6 = block(FortBlock::Tower, {112.0f, 18.0f}, eastOut, 3.5f, 0.0f, towerTop);
            walkDoor(t6, {111.75f, 18.0f}, {0.0f, -1.0f}, kWalk);
            walkDoor(t6, {111.75f, 18.0f}, {0.0f, 1.0f}, kWalk);
            towerRoof(t6, FortBlock::Tower, 3.75f);
        }
        mark(FortPart::Towers);
        // G1's 2 gate towers on the barbican's west wall, and the Horn tower on its crag (its door to the core's west walk
        // at its first floor, 13 m).
        for (const float z : {6.5f, 17.5f}) {
            const size_t g = block(FortBlock::GateTower, {0.0f, z}, west, 2.5f, -1.0f, 13.0f);
            plan.records[g].trim = FortTrim_Machicolations;
            walkDoor(g, {0.25f, z}, {0.0f, 1.0f}, kWalk);
            walkDoor(g, {0.25f, z}, {0.0f, -1.0f}, kWalk);
            towerRoof(g, FortBlock::GateTower, 3.25f);
        }
        const size_t horn = block(FortBlock::Tower, {21.0f, 39.5f}, west, 3.5f, 10.0f, 24.0f);
        plan.records[horn].trim |= FortTrim_NoBackDoor;
        walkDoor(horn, {21.0f, 39.5f}, {1.0f, 0.0f}, 13.0f);
        towerRoof(horn, FortBlock::Tower, 3.75f);
        mark(FortPart::GateTowers);

        // 5. G2, the gatehouse (castle-siege.md "Room list"): 10 x 10 m on the curtain's line, its passage 4 m wide along x
        // from the barbican's court into the outer ward; the murder room over the vault (floor 5 m) and the winch room at
        // the walks' level (8.8 m) with doors onto the barbican's north and east walks and the curtain.
        {
            fbox(14.0f, -1.25f, 24.0f, 9.0f, -1.5f, 4.0f, m.granite);
            fbox(14.0f, -1.25f, 24.0f, 9.0f, 4.0f, 14.0f, m.ashlar);
            // The crown: a parapet 0.5 m thick with merlons round the flat top.
            for (int side = 0; side < 4; ++side) {
                const float x0 = side == 1 ? 23.5f : 14.0f, x1 = side == 0 ? 14.5f : 24.0f;
                const float z0 = side == 3 ? 8.5f : -1.25f, z1 = side == 2 ? -0.75f : 9.0f;
                fbox(x0, z0, x1, z1, 14.0f, 14.0f + kParapet, m.ashlar);
                const bool alongX = side >= 2;
                const float from = alongX ? 14.0f : -1.25f, to = alongX ? 24.0f : 9.0f;
                for (float a = from; a < to; a += 2.75f) {
                    const float b = std::min(to, a + 2.0f);
                    if (alongX) fbox(a, z0, b, z1, 14.0f + kParapet, 14.0f + kParapet + kMerlon, m.ashlar);
                    else fbox(x0, a, x1, b, 14.0f + kParapet, 14.0f + kParapet + kMerlon, m.ashlar);
                }
            }
            // The passage: walls to 2.5 m and a barrel vault to 4.5 m.
            fbox(14.0f, 3.0f, 24.0f, 7.0f, 0.0f, 2.5f, 0);
            {
                FortRecord v;
                v.shape = FortShape::Vault;
                const glm::vec2 a = P(14.0f, 3.0f), b = P(24.0f, 7.0f);
                v.a = glm::min(a, b);
                v.b = glm::max(a, b);
                v.id = std::abs(E.x) > 0.5f ? 0 : 1;   // along the passage (plan x)
                v.lo = Y(2.5f);
                v.half = 2.0f;
                setBounds(v, v.a, v.b, v.lo, v.lo + v.half);
                plan.records.push_back(v);
            }
            // The outer portcullis' groove across the passage at x = 15, and its slot up into the murder room.
            fbox(14.75f, 2.75f, 15.25f, 7.25f, 0.0f, 8.55f, 0);
            // Steps from the barbican's court (-1 m) up to the passage.
            for (int k = 0; k < 4; ++k) fbox(10.0f + 0.75f * float(k), 3.0f, 14.0f, 7.0f, -1.5f, -0.75f + 0.25f * float(k), m.ashlar);
            // The rooms: the murder room (5-8.55 m) and the winch room (8.8-13 m) over it.
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 4.5f, 5.0f, m.planks);
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 5.0f, 8.55f, 0);
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 8.55f, 8.8f, m.planks);
            fbox(15.0f, 0.0f, 23.0f, 8.0f, 8.8f, 13.0f, 0);
            // A stone stair along the east wall from the murder room up to the winch room (16 steps), its well open.
            fbox(21.5f, 4.0f, 23.0f, 8.0f, 8.55f, 8.8f, 0);
            for (int k = 0; k < 16; ++k) {
                const float z1 = 8.0f - 0.25f * float(k), top = 5.0f + 3.8f * float(k + 1) / 16.0f;
                fbox(21.5f, z1 - 0.25f, 23.0f, z1, 5.0f, top, m.ashlar);
            }
            fbox(14.75f, 2.75f, 15.25f, 7.25f, 4.5f, 5.0f, 0);   // the slot through the murder room's floor
            // The inner portcullis' groove 6 m further in (x = 21) and its slot; 5 murder holes between the grooves through
            // the vault's crown into the murder room (castle-siege.md "Gates and doors").
            fbox(20.75f, 2.75f, 21.25f, 7.25f, 0.0f, 8.55f, 0);
            for (const float x : {16.0f, 17.0f, 18.0f, 19.0f, 20.0f}) fbox(x - 0.25f, 4.75f, x + 0.25f, 5.25f, 4.0f, 5.0f, 0);
            plan.gates.push_back({P3(15.0f, 0.0f, 3.0f), P3(15.0f, 0.0f, 7.0f), 4.0f, P3(19.25f, 5.0f, 1.0f)});
            plan.gates.push_back({P3(21.0f, 0.0f, 3.0f), P3(21.0f, 0.0f, 7.0f), 4.0f, P3(17.5f, kWalk, 1.0f)});
            // The doors onto the walks: the barbican's north walk (west), the curtain's (east), the barbican's east walk
            // (south).
            fbox(14.0f, -0.25f, 15.0f, 0.75f, kWalk, kWalk + 2.25f, 0);
            fbox(23.0f, -0.25f, 24.25f, 0.75f, kWalk, kWalk + 2.25f, 0);
            fbox(15.25f, 8.0f, 16.25f, 9.25f, kWalk, kWalk + 2.25f, 0);
            // The lever stands by the north wall, 4 m from the outer portcullis (fortress.md: 3 m and more).
            plan.guardLever = P3(19.25f, 5.0f, 1.0f);
        }
        mark(FortPart::Gatehouse);

        // The jambs beside G2's grooves are ashlar, not the batter's granite: the gate by force bores or blasts a way round
        // a dropped portcullis there (castle-siege.md R1).
        fbox(14.0f, 1.75f, 16.0f, 2.75f, 0.0f, 2.25f, m.ashlar);
        fbox(20.0f, 1.75f, 22.0f, 2.75f, 0.0f, 2.25f, m.ashlar);
        // 6. G1: the passage through the barbican's west wall between its gate towers, 4 m wide and 4 m high, a lintel and
        // the parapet over it; the drawbridge's deck over the ditch on 2 trestles (a fixed bridge until [mech-3]).
        {
            fbox(-1.25f, 10.0f, 1.25f, 14.0f, 3.0f, kWalk, m.ashlar);
            fbox(-1.25f, 10.0f, -0.75f, 14.0f, kWalk, kWalk + kParapet, m.ashlar);
            fbox(-1.25f, 10.0f, 1.25f, 14.0f, -1.5f, -1.0f, m.granite);
            fbox(-3.0f, 10.0f, 1.25f, 14.0f, -1.0f, 3.0f, 0);   // the passage cut down to the barbican's floor
            fbox(-10.0f, 10.0f, -1.25f, 14.0f, -1.25f, -1.0f, m.planks);
            for (const float x : {-7.0f, -4.0f})
                for (const float z : {10.25f, 13.75f}) fbox(x - 0.25f, z - 0.25f, x + 0.25f, z + 0.25f, -6.5f, -1.25f, m.wood);
            for (const float x : {-7.0f, -4.0f}) fbox(x - 0.25f, 10.0f, x + 0.25f, 14.0f, -1.5f, -1.25f, m.wood);
        }
        // 7. G3, the inner gate (castle-siege.md "Room list"): a square gate tower 8 x 10 m at the core's corner; its passage
        // 3 m wide enters from the ramp going east and turns south into the core (the dog-leg).
        {
            fbox(84.0f, 21.0f, 92.0f, 31.0f, -1.5f, 6.0f, m.granite);
            fbox(84.0f, 21.0f, 92.0f, 31.0f, 6.0f, 18.0f, m.ashlar);
            for (int side = 0; side < 4; ++side) {
                const float x0 = side == 1 ? 91.5f : 84.0f, x1 = side == 0 ? 84.5f : 92.0f;
                const float z0 = side == 3 ? 30.5f : 21.0f, z1 = side == 2 ? 21.5f : 31.0f;
                fbox(x0, z0, x1, z1, 18.0f, 18.0f + kParapet, m.ashlar);
                const bool alongX = side >= 2;
                const float from = alongX ? 84.0f : 21.0f, to = alongX ? 92.0f : 31.0f;
                for (float a = from; a < to; a += 2.75f) {
                    const float b = std::min(to, a + 2.0f);
                    if (alongX) fbox(a, z0, b, z1, 18.0f + kParapet, 18.0f + kParapet + kMerlon, m.ashlar);
                    else fbox(x0, a, x1, b, 18.0f + kParapet, 18.0f + kParapet + kMerlon, m.ashlar);
                }
            }
            fbox(84.0f, 23.5f, 88.5f, 26.5f, 4.0f, 7.5f, 0);
            fbox(85.5f, 23.5f, 88.5f, 31.0f, 4.0f, 7.5f, 0);
            // The upper room at the core's walk (12.8 m), its door onto the core's north walk.
            fbox(85.0f, 22.0f, 91.0f, 30.0f, 12.8f, 17.0f, 0);
            // The portcullis' groove before the turn (x = 85) and its slot; the murder room over the passage (8 m) with 2 holes
            // over the turn and a stair up to the upper room; its lever 3.5 m from the portcullis.
            fbox(85.0f, 22.0f, 91.0f, 30.0f, 8.0f, 12.3f, 0);
            fbox(84.75f, 23.25f, 85.25f, 26.75f, 4.0f, 11.5f, 0);
            for (const float z : {25.0f, 28.5f}) fbox(86.75f, z - 0.25f, 87.25f, z + 0.25f, 7.5f, 8.0f, 0);
            fbox(89.75f, 24.75f, 91.0f, 29.75f, 12.3f, 12.8f, 0);
            for (int k = 0; k < 19; ++k) {
                const float z1 = 29.75f - 0.25f * float(k), top = 8.0f + 4.8f * float(k + 1) / 19.0f;
                fbox(89.75f, z1 - 0.25f, 91.0f, z1, 8.0f, top, m.ashlar);
            }
            plan.gates.push_back({P3(85.0f, 4.0f, 23.5f), P3(85.0f, 4.0f, 26.5f), 3.5f, P3(88.5f, 8.0f, 23.5f)});
            // The defenders' way in from the core: a stair up the passage's east side to the murder room.
            fbox(88.5f, 26.5f, 89.5f, 30.5f, 4.0f, 10.5f, 0);
            for (int k = 0; k < 16; ++k) {
                const float z1 = 30.5f - 0.25f * float(k), top = 4.0f + 0.25f * float(k + 1);
                fbox(88.5f, z1 - 0.25f, 89.5f, z1, 3.5f, top, m.ashlar);
            }
            fbox(84.0f, 28.75f, 85.0f, 29.75f, kCoreWalk, kCoreWalk + 2.25f, 0);
        }
        mark(FortPart::Gatehouse);

        // G3's jamb beside its groove, ashlar as G2's.
        fbox(84.0f, 22.25f, 86.0f, 23.25f, 4.0f, 6.25f, m.ashlar);
        // 8. The keep (fortress.md "Towers") on the Anvil, 16 x 16 m and 22 m high, its door west towards the core; the
        // sanctum is its ground floor (fight.md "Siege").
        const size_t keepBlock = block(FortBlock::Keep, {kKeepX, kKeepZ}, west, 8.0f, 12.0f, 34.0f);
        plan.records[keepBlock].trim = FortTrim_Machicolations;
        {
            const glm::vec2 axis = plan.records[keepBlock].b, side(-axis.y, axis.x);
            const float top = Y(34.0f);
            const auto roof = [&](glm::vec2 c, float half, float eave, float pitch) {
                FortRecord r;
                r.shape = FortShape::Roof;
                r.roof = FortRoof::Cone;
                r.block = FortBlock::Keep;
                r.a = c;
                r.b = axis;
                r.half = half;
                r.lo = eave;
                r.height = pitch;
                r.id = m.slate;
                const float reach = half * (std::abs(axis.x) + std::abs(axis.y)) + 0.5f + vs;
                setBounds(r, c - reach, c + reach, eave - 0.5f, eave + pitch * half + vs);
                plan.records.push_back(r);
            };
            // The middle spire stays clear of the stair's shaft, so the stair comes out onto the roof walk.
            roof(plan.keep, 2.25f, top, 2.75f);
            for (const float du : {-6.75f, 6.75f})
                for (const float dv : {-6.75f, 6.75f}) roof(plan.keep + axis * du + side * dv, 1.5f, top + 2.5f + kMerlon, 2.0f);
        }
        mark(FortPart::Keep);

        // 9. The keep's timber stair (castle-siege.md "Room list", fortress.md N5): 1.5 m wide from the core's floor at its
        // south wall north up the Anvil's face to a landing at the keep's door, 8 m up; posts under each 2 m.
        {
            // Each step a timber crib from the core's floor, planks on top.
            for (int k = 0; k < 32; ++k) {
                const float z1 = 46.0f - 0.25f * float(k), top = 4.0f + 0.25f * float(k + 1);
                fbox(86.25f, z1 - 0.25f, 87.75f, z1, 3.5f, top - 0.25f, m.wood);
                fbox(86.25f, z1 - 0.25f, 87.75f, z1, top - 0.25f, top, m.planks);
            }
            fbox(86.25f, 37.0f, 89.0f, 41.0f, 3.5f, 11.75f, m.wood);
            fbox(86.25f, 37.0f, 93.0f, 41.0f, 11.75f, 12.0f, m.planks);
        }
        // A stone stair against the core's west wall from its floor north up to the wall walk (8.8 m in 35 steps); from
        // the walk a plank deck crosses the Horn crag to the Horn tower's door at its first floor (13 m).
        {
            for (int k = 0; k < 35; ++k) {
                const float z1 = 45.75f - 0.25f * float(k), top = 4.0f + kWalk * float(k + 1) / 35.0f;
                fbox(32.0f, z1 - 0.25f, 33.5f, z1, 3.5f, top, m.ashlar);
            }
            fbox(30.0f, 38.75f, 30.75f, 40.25f, kCoreWalk, kCoreWalk + 2.25f, 0);
            fbox(24.5f, 38.75f, 30.75f, 40.25f, 12.75f, 13.0f, m.planks);
        }
        // The rock stair (castle-siege.md "Room list"): 1 m wide, cut into the Anvil's west face from the core's floor by G3
        // south up to the crag's top, 8 m in 32 steps; the keep stair's landing bridges it.
        fbox(87.5f, 31.25f, 90.5f, 32.75f, 4.0f, 6.25f, 0);
        for (int k = 0; k < 32; ++k) {
            const float z0 = 32.75f + 12.25f * float(k) / 32.0f, z1 = 32.75f + 12.25f * float(k + 1) / 32.0f;
            fbox(89.5f, z0, 90.5f, z1, 4.0f + 0.25f * float(k + 1), 15.0f, 0);
        }
        fbox(86.25f, 37.0f, 93.0f, 41.0f, 11.75f, 12.0f, m.planks);
        mark(FortPart::Stairs);

        // The Horn walkway (castle-siege.md "Weak spots on walls", fortress.md "Collapse-to-ramp set pieces"): a timber deck
        // 1.5 m wide from the Horn tower's north door (13 m) down to the barbican's walk at its south-east corner. It touches
        // nothing but its 2 struts: 0.375 m clear of the tower, a voxel over the walk with a plank step beyond its end.
        {
            const auto fbeam = [&](glm::vec2 a, glm::vec2 b, float half, float y0, float y1, uint8_t id, float rise) {
                FortRecord r;
                r.shape = FortShape::Beam;
                r.a = P(a.x, a.y);
                r.b = P(b.x, b.y);
                r.half = half;
                r.lo = Y(y0);
                r.hi = Y(y1);
                r.id = id;
                r.height = rise;
                setBounds(r, glm::min(r.a, r.b) - half - vs, glm::max(r.a, r.b) + half + vs, r.lo + std::min(0.0f, rise), r.hi + std::max(0.0f, rise));
                plan.records.push_back(r);
            };
            walkDoor(horn, {21.0f, 39.5f}, {0.0f, -1.0f}, 13.0f);
            const float landing = 13.0f, walk = kWalk, deckTop = walk + 0.25f + vs;
            // A level piece straight out of the door (its end parallel to the tower's face), then the slope to the walk.
            const glm::vec2 door(21.0f, 36.0f - 0.375f), from(21.0f, 34.0f), edge(16.0f, 21.75f), to(16.0f, 19.5f);
            const float span = Length(edge - from), slope = (deckTop - landing) / span;
            const glm::vec2 dir = (edge - from) / span, side(-dir.y, dir.x);
            fbox(14.875f, 20.0f, 17.125f, 21.5f, walk, walk + 2.25f, 0);   // the doorway through the south wall's parapet, clear of the deck
            fbeam({16.0f, 19.25f}, {16.0f, 18.75f}, 0.75f, walk, walk + vs, m.planks, 0.0f);
            fbeam(door, from - glm::vec2(0.0f, 0.375f), 0.75f, landing - 0.25f, landing, m.planks, 0.0f);
            plan.records.back().trim |= FortTrim_Free;
            fbeam(from, edge, 0.75f, landing - 0.25f, landing, m.planks, deckTop - landing);
            plan.records.back().trim |= FortTrim_Free;
            fbeam(edge, to, 0.75f, deckTop - 0.25f, deckTop, m.planks, 0.0f);
            plan.records.back().trim |= FortTrim_Free;
            const glm::vec2 beamEnd = edge - dir * 0.5f;
            const float beamRise = slope * Length(beamEnd - from);
            for (const float s : {-0.625f, 0.625f}) fbeam(from + side * s, beamEnd + side * s, 0.125f, landing - 0.5f, landing - 0.25f, m.wood, beamRise);
            // The struts at the span's middle: the island search floods 12 m round a cut, so the whole deck lies in reach.
            const float along = span * 0.5f;
            const glm::vec2 strut = from + dir * along;
            const float foot = std::min(ground(P(strut.x + side.x * 0.625f, strut.y + side.y * 0.625f)), ground(P(strut.x - side.x * 0.625f, strut.y - side.y * 0.625f))) - H0;
            const float under = landing + slope * along - 0.25f;
            for (const float s : {-0.625f, 0.625f})
                fbeam(strut + side * s - dir * 0.1875f, strut + side * s + dir * 0.1875f, 0.1875f, foot - 0.5f, under, m.wood, 0.0f);
            plan.walkway = true;
            plan.walkwayStrut = P(strut.x, strut.y);
            plan.walkwayGround = Y(foot);
            plan.walkwayDeck = Y(under + 0.25f);
            plan.walkTargets.push_back(P3((from.x + edge.x) * 0.5f, (landing + deckTop) * 0.5f, (from.y + edge.y) * 0.5f));
        }
        mark(FortPart::Walkway);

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
        // 10. The core's buildings: the hall (D1, 12 x 8 m, 2 storeys) and the chapel, ashlar shells under slate gables.
        const auto gable = [&](float cx, float cz, bool alongX, float half, float length, float eave) {
            FortRecord r;
            r.shape = FortShape::Roof;
            r.roof = FortRoof::Gable;
            r.block = FortBlock::Tower;
            r.a = P(cx, cz);
            r.b = alongX ? Dir(1.0f, 0.0f) : Dir(0.0f, 1.0f);
            r.b = glm::abs(r.b);
            r.half = half;
            r.length = length;
            r.lo = Y(eave);
            r.height = 1.0f;
            r.id = m.slate;
            const float extent = std::max(half, length + 0.25f);
            const float reach = extent * 2.0f + 0.5f + vs;
            setBounds(r, r.a - reach, r.a + reach, r.lo - 0.5f, r.lo + half + vs);
            plan.records.push_back(r);
        };
        const auto hallShell = [&](float x0, float z0, float x1, float z1, float floor, float wallTop) {
            fbox(x0, z0, x1, z1, floor - 1.0f, wallTop, m.ashlar);
            fbox(x0 + 0.75f, z0 + 0.75f, x1 - 0.75f, z1 - 0.75f, floor - 0.25f, floor, m.planks);
            fbox(x0 + 0.75f, z0 + 0.75f, x1 - 0.75f, z1 - 0.75f, floor, wallTop, 0);
        };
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
        hallShell(74.0f, 38.0f, 80.0f, 43.0f, 4.0f, 9.0f);
        fbox(73.5f, 39.75f, 75.0f, 41.25f, 4.0f, 6.5f, 0);   // the chapel's door, west
        fbox(79.0f, 40.125f, 80.5f, 40.875f, 5.5f, 7.75f, 0);   // its east window
        gable(77.0f, 40.5f, true, 3.25f, 3.25f, 8.25f);
        // The bell (castle-siege.md "Other interactions") on a frame of 2 posts between the hall and the chapel.
        for (const float z : {33.0f, 35.0f}) fbox(71.75f, z - 0.125f, 72.25f, z + 0.125f, 4.0f, 7.5f, m.wood);
        fbox(71.75f, 32.875f, 72.25f, 35.125f, 7.5f, 7.75f, m.wood);
        fbox(71.625f, 33.625f, 72.375f, 34.375f, 6.5f, 7.5f, m.iron);
        mark(FortPart::Rooms);

        // 11. The outer ward's lean-tos against the curtain's inner face, between the towers' skirts.
        {
            struct Span {
                float x0, x1;
                FortBuilding kind;
            };
            for (const Span s : {Span{43.0f, 49.25f, FortBuilding::Forge}, Span{58.75f, 64.75f, FortBuilding::Stables},
                                 Span{82.75f, 95.25f, FortBuilding::Armory}}) {
                FortRecord r;
                r.shape = FortShape::LeanTo;
                r.building = s.kind;
                r.a = P(s.x0, 1.25f);
                r.b = P(s.x1, 1.25f);
                r.out = Dir(0.0f, 1.0f);
                r.half = 4.5f;
                r.lo = Y(0.0f);
                r.hi = Y(kWalk - 1.75f);
                r.height = s.kind == FortBuilding::Barracks ? 2.0f : 1.0f;
                r.id = s.kind == FortBuilding::Stables ? m.thatch : s.kind == FortBuilding::Forge ? m.roofTile : m.planks;
                const glm::vec2 lo = glm::min(P(s.x0, 0.75f), P(s.x1, 6.25f)), hi = glm::max(P(s.x0, 0.75f), P(s.x1, 6.25f));
                setBounds(r, lo - 0.5f, hi + 0.5f, Y(-1.5f), r.hi + 2.0f);
                plan.records.push_back(r);
            }
        }
        mark(FortPart::LeanTos);
        // The market (castle-interiors.md "The market"): 7 stalls on the outer ward's street, the market cross between S2
        // and S3. The street z 11-17.5, the old gate's lane x 65.5-70.5 and the ramp stair's foot stay clear.
        {
            struct Stall {
                float x0, z0;
                bool north;      // a north stall: its counter on its south side (the street's side)
                uint8_t awning;  // 0: torn (2 posts, no awning)
                int goods;       // 0 bread, 1 fish, 2 casks, 3 pots, 4 cloth, 5 fruit, 6 hooks
            };
            const Stall stalls[] = {{56.5f, 8.5f, true, m.clothOchre, 0},   {60.0f, 8.5f, true, m.clothIndigo, 1},  {72.5f, 8.5f, true, m.clothCrimson, 2},
                                    {58.0f, 18.5f, false, m.clothOchre, 3}, {62.0f, 18.5f, false, m.clothIndigo, 4}, {66.0f, 18.5f, false, m.clothCrimson, 5},
                                    {70.0f, 18.5f, false, 0, 6}};
            for (const Stall& s : stalls) {
                const float x0 = s.x0, x1 = s.x0 + 2.5f, z0 = s.z0, z1 = s.z0 + 1.5f;
                // Plan z of the street's side and of the back, and the counter's 0.5 m along the street.
                const float front = s.north ? z1 : z0, back = s.north ? z0 : z1, in = s.north ? -1.0f : 1.0f;
                const float c0 = std::min(front, front + 0.5f * in), c1 = std::max(front, front + 0.5f * in);
                fbox(x0, c0, x1, c1, 0.875f, 1.0f, m.wood);   // the counter's top and its front board
                const float fb0 = s.north ? z1 - 0.125f : z0, fb1 = fb0 + 0.125f;
                fbox(x0 + 0.125f, fb0, x1 - 0.125f, fb1, 0.0f, 0.875f, m.planks);
                // 4 posts: 2.5 m at the front, 2.25 m at the back; a torn stall keeps its 2 front posts only.
                for (const float x : {x0, x1 - 0.125f}) {
                    fbox(x, fb0, x + 0.125f, fb1, 0.0f, 2.5f, m.wood);
                    if (s.awning != 0) fbox(x, std::min(back, back - 0.125f * in), x + 0.125f, std::max(back, back - 0.125f * in), 0.0f, 2.25f, m.wood);
                }
                if (s.awning != 0) {
                    // The awning: stripes 0.5 m wide along x, the stall's colour and ochre (crimson on an ochre stall), in 2
                    // steps from 2.5 at the front to 2.25 at the back.
                    const uint8_t second = s.awning == m.clothOchre ? m.clothCrimson : m.clothOchre;
                    const float mid = 0.5f * (z0 + z1);
                    for (int k = 0; k < 5; ++k) {
                        const float sx = x0 + 0.5f * float(k);
                        const uint8_t id = k % 2 == 0 ? s.awning : second;
                        fbox(sx, std::min(front, mid), sx + 0.5f, std::max(front, mid), 2.375f, 2.5f, id);
                        fbox(sx, std::min(back, mid), sx + 0.5f, std::max(back, mid), 2.25f, 2.375f, id);
                    }
                }
                // The goods on the counter (y 1.0) and behind it.
                const float gz0 = std::min(front + 0.125f * in, front + 0.375f * in), gz1 = std::max(front + 0.125f * in, front + 0.375f * in);
                const float bz0 = std::min(back - 0.75f * in, back - 0.125f * in), bz1 = std::max(back - 0.75f * in, back - 0.125f * in);
                switch (s.goods) {
                case 0:   // loaves and a flour sack
                    for (int k = 0; k < 4; ++k) fbox(x0 + 0.375f + 0.5f * float(k), gz0, x0 + 0.625f + 0.5f * float(k), gz1, 1.0f, 1.125f, m.wood);
                    fbox(x1 - 1.0f, bz0, x1 - 0.375f, bz1, 0.0f, 0.5f, m.thatch);
                    break;
                case 1:   // a tub of water behind the counter, fish on it
                    fbox(x0 + 0.5f, bz0, x0 + 1.25f, bz1, 0.0f, 0.5f, m.wood);
                    fbox(x0 + 0.625f, std::min(bz0 + 0.125f, bz1 - 0.125f), x0 + 1.125f, std::max(bz0 + 0.125f, bz1 - 0.125f), 0.125f, 0.5f, m.water);
                    for (int k = 0; k < 3; ++k) fbox(x0 + 0.5f + 0.625f * float(k), gz0, x0 + 0.875f + 0.625f * float(k), gz0 + 0.125f, 1.0f, 1.125f, m.stone);
                    break;
                case 2:   // small casks on the counter and on the ground
                    for (int k = 0; k < 3; ++k) fbox(x0 + 0.375f + 0.75f * float(k), gz0, x0 + 0.75f + 0.75f * float(k), gz1, 1.0f, 1.375f, m.wood);
                    fbox(x0 + 0.5f, bz0, x0 + 1.25f, bz1, 0.0f, 0.75f, m.wood);
                    break;
                case 3:   // pots
                    for (int k = 0; k < 4; ++k) fbox(x0 + 0.375f + 0.5f * float(k), gz0, x0 + 0.625f + 0.5f * float(k), gz1, 1.0f, 1.25f + 0.125f * float(k % 2), m.brick);
                    break;
                case 4:   // bolts of cloth
                    for (int k = 0; k < 3; ++k) {
                        const uint8_t bolt = k == 0 ? m.clothCrimson : k == 1 ? m.clothOchre : m.clothIndigo;
                        fbox(x0 + 0.375f + 0.5f * float(k), gz0, x0 + 0.875f + 0.5f * float(k), gz1, 1.0f, 1.125f, bolt);   // side by side
                    }
                    break;
                case 5:   // baskets of fruit
                    for (int k = 0; k < 3; ++k) {
                        const float bx = x0 + 0.375f + 0.75f * float(k);
                        fbox(bx, gz0, bx + 0.375f, gz1, 1.0f, 1.125f, m.wood);
                        fbox(bx, gz0, bx + 0.375f, gz1, 1.125f, 1.25f, m.leavesAutumn);
                    }
                    break;
                default:   // the ironmonger's: a bar between the 2 posts with empty hooks
                    fbox(x0, fb0, x1, fb1, 2.0f, 2.125f, m.wood);
                    for (int k = 0; k < 5; ++k) fbox(x0 + 0.375f + 0.375f * float(k), fb0, x0 + 0.5f + 0.375f * float(k), fb1, 1.875f, 2.0f, m.iron);
                    break;
                }
                plan.walkTargets.push_back(P3(0.5f * (x0 + x1), 0.0f, s.north ? z1 + 0.75f : z0 - 0.75f));   // the stall's front
            }
            // The market cross at (65.25, 18.75): a round step 1 m across, a granite shaft 0.375 m square to 2.5 m, its arm,
            // and the board on its east side.
            for (int k = 0; k < 8; ++k) {
                const float dz = -0.4375f + 0.125f * float(k), half = std::floor(std::sqrt(0.25f - dz * dz) / vs + 0.5f) * vs;
                fbox(65.25f - half, 18.75f + dz - 0.0625f, 65.25f + half, 18.75f + dz + 0.0625f, 0.0f, 0.25f, m.granite);
            }
            fbox(65.0625f, 18.5625f, 65.4375f, 18.9375f, 0.25f, 2.5f, m.granite);
            fbox(65.0625f, 18.3125f, 65.4375f, 19.1875f, 1.875f, 2.125f, m.granite);
            fbox(65.4375f, 18.5f, 65.5625f, 19.0f, 1.125f, 1.625f, m.wood);
        }
        mark(FortPart::Interiors);

        // The tunnel's turns, for its torches (section 12's lights): plan x, z, the floor there, and the face's normal.
        struct TunnelTorch {
            float x, z, floor;
            glm::vec2 n;
        };
        std::vector<TunnelTorch> tunnelTorches;
        // 12. Weak spots and hidden ways (castle-siege.md "Weak spots on walls", "Room list"): the filled-in old gate, the
        // repair patch, the drain, the shored bay over tuff, the latrine chute, the well, the undercroft and the cistern
        // under the sanctum, the secret stair tunnel with its tuff plug, the postern.
        const auto tunnel = [&](glm::vec2 a, glm::vec2 b, float lo, float hi, float half, float height) {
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
            setBounds(r, glm::min(r.a, r.b) - reach, glm::max(r.a, r.b) + reach, std::min(std::min(r.lo, r.hi), gLo) - 0.5f,
                      std::max(r.lo, r.hi) + height + 0.5f);
            plan.records.push_back(r);
            return plan.records.size() - 1;
        };
        // A spiral stair from lo up to hi; its top step faces `out` (plan metres; none: any way).
        const auto spiral = [&](glm::vec2 c, float lo, float hi, float height, glm::vec2 out) {
            FortRecord sp;
            sp.shape = FortShape::Spiral;
            sp.a = P(c.x, c.y);
            sp.lo = Y(lo);
            sp.hi = Y(hi);
            sp.half = 1.25f;
            sp.b = Dir(out.x, out.y);
            sp.height = height;
            setBounds(sp, sp.a - (sp.half + 0.5f), sp.a + (sp.half + 0.5f), sp.lo - 0.5f, sp.hi + 2.5f);
            plan.records.push_back(sp);
        };
        {
            // f: the old gate at x 68, filled with 1.75 m of brick from the outer face in a granite arch; behind it its old
            // passage is a niche open to the outer ward.
            // The arch and its infill come out through the batter, so the brick shows from outside.
            fbox(66.0f, -2.25f, 70.0f, 1.25f, -1.5f, 4.5f, m.granite);
            fbox(66.75f, -2.25f, 69.25f, 0.5f, 0.0f, 3.5f, m.brick);
            fbox(66.75f, 0.5f, 69.25f, 1.375f, 0.0f, 3.5f, 0);
            // r: the repair patch in the east curtain (brick in its outer face, a gap in its parapet).
            plan.records[eastRun].patchLo = 6.0f;
            plan.records[eastRun].patchHi = 11.5f;
            plan.records[eastRun].trim |= FortTrim_Ivy;   // an old face: ivy over the patch's neighbours
            for (const int k : {1, 3, 4}) plan.records[northRuns[size_t(k)]].trim |= FortTrim_Ivy;   // the north curtain, clear of the old gate
            // g: the drain at x 104 (clear of the towers' skirts): an iron grate in a granite frame in the scarp under the curtain, a crawl down through
            // the wall to an oak bulkhead and a room under the outer ward, a spiral up to its floor.
            const size_t crawl = tunnel({104.0f, -2.75f}, {104.0f, 6.0f}, -1.0f, -3.75f, 0.5f, 1.0f);
            plan.records[crawl].grateTo = 0.25f;
            plan.records[crawl].bulkheadAt = 8.25f;
            const size_t room = tunnel({104.0f, 6.0f}, {104.0f, 9.5f}, -3.75f, -3.75f, 2.0f, 2.5f);
            plan.records[room].caps = 3;
            spiral({104.0f, 7.75f}, -3.75f, 0.0f, 2.5f, {0.0f, 1.0f});   // out into the ward, away from the curtain
            plan.culvert = true;
            plan.culvertMouth = P(104.0f, -2.5f);
            plan.culvertFloor = Y(-1.0f);
            plan.culvertExit = P(104.0f, 7.75f);
            plan.culvertExitHeight = Y(0.0f);
            // m: the shored bay (x 39-41): a straight joint either side through the whole wall and its hoarding,
            // a cellar under it in the tuff band (y -7 to -2) that reaches out to the scarp's face, the bay standing on 2
            // wood props. Cutting both lets it fall (castle-siege.md R4).
            fbox(36.0f, -8.0f, 46.0f, 1.5f, -7.0f, -2.0f, m.tuff);
            fbox(39.0f, -2.5f, 41.0f, 1.5f, -4.0f, -0.5f, 0);
            for (const float x : {38.875f, 41.0f}) fbox(x, -3.25f, x + 0.125f, 1.5f, -0.5f, 12.0f, 0);
            fbox(39.0f, -2.5f, 41.0f, -2.25f, -0.5f, 0.0f, 0);
            fbox(39.0f, 1.25f, 41.0f, 1.5f, -0.5f, 0.0f, 0);
            for (const float x : {39.5f, 40.5f}) fbox(x - 0.1875f, -0.1875f, x + 0.1875f, 0.1875f, -4.0f, -0.5f, m.wood);
            plan.shoredBay = P3(40.0f, -1.0f, 0.0f);   // the props' tops: a blast there floods the whole bay (12 m up)
            // l: the latrine chute: a plank seat in the core's alley over a 1 m shaft down through the south wall's
            // foundation, out through the rock to the cliff.
            fbox(59.5f, 45.5f, 60.5f, 46.5f, -4.0f, 3.75f, 0);
            fbox(59.5f, 46.5f, 60.5f, 60.0f, -4.0f, -3.0f, 0);
            fbox(59.25f, 45.25f, 60.75f, 46.75f, 3.75f, 4.0f, m.planks);
            plan.chuteSeat = P3(60.0f, 3.75f, 46.0f);
            // w: the well: a ring 0.9 m high and a round shaft of 1.5 m down to -24 m, water in its last 2 m.
            fbox(48.75f, 38.75f, 51.25f, 41.25f, 3.0f, 4.9f, m.ashlar);
            for (const float y0 : {-24.0f}) {
                fbox(49.25f, 39.5f, 50.75f, 40.5f, y0, 4.9f, 0);
                fbox(49.5f, 39.25f, 50.5f, 40.75f, y0, 4.9f, 0);
                fbox(49.25f, 39.5f, 50.75f, 40.5f, y0, y0 + 2.0f, m.water);
                fbox(49.5f, 39.25f, 50.5f, 40.75f, y0, y0 + 2.0f, m.water);
            }
            // The undercroft (6 x 4 m) and the cistern (3.5 x 3 m with a pool) under the sanctum, a spiral down from the
            // sanctum; the tunnel leaves the cistern by its south wall (the hidden door's place).
            fbox(96.5f, 43.0f, 102.5f, 47.0f, 7.0f, 10.5f, 0);
            fbox(102.5f, 43.0f, 106.0f, 46.5f, 7.0f, 10.0f, 0);
            fbox(104.5f, 43.0f, 106.0f, 44.5f, 6.5f, 7.0f, 0);
            fbox(104.5f, 43.0f, 106.0f, 44.5f, 6.5f, 6.875f, m.water);
            // Inside the sanctum's 3 m shell (the keep's room is 5 m either side of its middle), out towards its middle.
            spiral({98.5f, 43.5f}, 7.0f, 12.0f, 3.5f, {0.70710678f, -0.70710678f});
            // The secret stair tunnel: 1 m wide and 2.25 m high, south out of the keep, west under the Anvil's south rim,
            // south through the mound to the foot of its face, where a tuff plug closes it.
            const float foot = std::clamp(natural(P(92.0f, 60.0f)) - H0, -16.0f, -2.0f);
            const float mouthZ = 53.0f + (0.0f - foot) / kFortRockFace + 0.5f;
            // 3 sloping legs, then 1.75 m level to the mouth (the plug stands on a level floor).
            const std::array<glm::vec2, 4> legs = {glm::vec2(105.0f, 46.5f), glm::vec2(105.0f, 50.5f), glm::vec2(92.0f, 50.5f), glm::vec2(92.0f, mouthZ - 1.75f)};
            float total = 0.0f;
            for (int k = 0; k < 3; ++k) total += Length(legs[size_t(k + 1)] - legs[size_t(k)]);
            float run = 0.0f;
            for (int k = 0; k < 3; ++k) {
                const float len = Length(legs[size_t(k + 1)] - legs[size_t(k)]);
                const float f0 = 7.0f + (foot - 7.0f) * run / total, f1 = 7.0f + (foot - 7.0f) * (run + len) / total;
                tunnel(legs[size_t(k)], legs[size_t(k + 1)], f0, f1, 0.5f, 2.25f);
                run += len;
                if (k > 0) fbox(legs[size_t(k)].x - 0.5f, legs[size_t(k)].y - 0.5f, legs[size_t(k)].x + 0.5f, legs[size_t(k)].y + 0.5f, f0, f0 + 2.0f, 0);   // the turn
                // A torch on each turn's outer face: the first turn's south face, the second's north face.
                if (k == 1) tunnelTorches.push_back({legs[1].x, legs[1].y + 0.5f, f0, {0.0f, -1.0f}});
                if (k == 2) tunnelTorches.push_back({legs[2].x, legs[2].y - 0.5f, f0, {0.0f, 1.0f}});
            }
            tunnel(legs[3], {92.0f, mouthZ}, foot, foot, 0.5f, 2.25f);
            fbox(91.5f, mouthZ - 1.5f, 92.5f, mouthZ, foot, foot + 2.25f, m.tuff);
            // The cleft (castle-siege.md "Attacker routes (unopposed times for 1 player, (e); the simulation measures them)"): a ledge before the plug, then steps of 0.25 m cut up
            // and out to the land.
            fbox(91.25f, mouthZ, 92.75f, mouthZ + 1.0f, foot - 1.0f, foot, m.basalt);
            fbox(91.25f, mouthZ, 92.75f, mouthZ + 1.0f, foot, std::max(foot + 2.5f, ground(P(92.0f, mouthZ + 0.5f)) - H0 + 0.5f), 0);
            float cleftZ = mouthZ + 1.0f, cleftY = foot;
            for (int k = 0; k < 96 && cleftY < ground(P(92.0f, cleftZ + 0.125f)) - H0; ++k, cleftZ += 0.25f) {
                cleftY += 0.25f;
                fbox(91.25f, cleftZ, 92.75f, cleftZ + 0.25f, cleftY - 1.0f, cleftY, m.basalt);
                fbox(91.25f, cleftZ, 92.75f, cleftZ + 0.25f, cleftY, std::max(cleftY + 2.5f, ground(P(92.0f, cleftZ + 0.125f)) - H0 + 0.5f), 0);
            }
            plan.tunnelMouth = P3(92.0f, foot, mouthZ);
            plan.cleftTop = P3(92.0f, cleftY, cleftZ + 0.5f);
            plan.walkTargets.push_back(P3(98.5f, 7.0f + (foot - 7.0f) * 10.5f / total, 50.5f));
            plan.walkTargets.push_back(P3(99.0f, 7.0f, 44.0f));
            plan.walkTargets.push_back(P3(104.0f, -3.75f, 8.75f));
            // P: the postern, a door 1 x 2 m through the east curtain under T6 onto the scarp's top.
            fbox(110.75f, 23.5f, 113.25f, 24.5f, 0.0f, 2.25f, 0);
        }
        mark(FortPart::WeakSpots);

        // The kitchen (castle-interiors.md "The kitchen"): a room cut into the rock under the hall, lined with warm ashlar,
        // its ceiling the hall's floor slab (3.0-4.0). The service spiral comes down from the hall in its south-west corner
        // behind an ashlar partition; the partition's door has its bar on the spiral's side. The well passage runs west to
        // a grated window into the well's shaft; the slop drain runs south and west to the latrine chute.
        {
            fbox(58.5f, 36.5f, 69.5f, 43.5f, 0.25f, 3.0f, m.ashlarWarm);
            fbox(58.75f, 36.75f, 69.25f, 43.25f, 0.5f, 3.0f, 0);
            for (const float x : {62.875f, 66.375f}) fbox(x - 0.375f, 39.625f, x + 0.375f, 40.375f, 0.5f, 3.0f, m.ashlar);   // the pillars
            // The spiral's partition and its door (1 m wide, 2 m high).
            fbox(61.75f, 40.5f, 62.0f, 43.25f, 0.5f, 3.0f, m.ashlar);
            fbox(58.75f, 40.5f, 61.75f, 40.75f, 0.5f, 3.0f, m.ashlar);
            fbox(61.75f, 41.25f, 62.0f, 42.25f, 0.5f, 2.5f, 0);
            {
                FortOpening door;
                door.at = P(61.875f, 41.75f);
                door.across = Dir(0.0f, 1.0f);
                door.half = 0.5f;
                door.depth = 0.125f;
                door.sill = Y(0.5f);
                door.head = Y(2.5f);
                door.record = int(plan.records.size()) - 1;
                plan.openings.push_back(door);
            }
            spiral({60.0f, 42.25f}, 0.5f, 4.0f, 2.5f, {1.0f, 0.0f});   // its top step faces the hall's floor, east
            // The hearth under the hall's fireplace: a recess in the south wall with a soot back, a dark hearth stone,
            // embers, an iron spit on 2 fire dogs and an iron cauldron with a lip.
            fbox(64.0f, 43.25f, 67.0f, 44.0f, 0.25f, 3.0f, m.soot);
            fbox(64.25f, 43.25f, 66.75f, 43.75f, 0.5f, 1.75f, 0);
            fbox(64.25f, 42.75f, 66.75f, 43.75f, 0.375f, 0.5f, m.ashlarDark);
            fbox(64.625f, 43.25f, 65.125f, 43.625f, 0.5f, 0.625f, m.torch);
            for (const float x : {64.25f, 65.375f}) fbox(x, 43.375f, x + 0.125f, 43.5f, 0.5f, 1.0f, m.iron);
            fbox(64.25f, 43.375f, 65.5f, 43.5f, 1.0f, 1.125f, m.iron);
            fbox(65.75f, 42.625f, 66.5f, 43.375f, 0.5f, 1.25f, m.iron);
            fbox(65.625f, 42.5f, 66.625f, 43.5f, 1.125f, 1.25f, m.iron);
            fbox(65.875f, 42.75f, 66.375f, 43.25f, 0.625f, 1.25f, 0);
            // The oven: a brick dome of 1.5 x 1.5 x 1.25 m, its mouth to the north.
            fbox(67.5f, 41.5f, 69.0f, 43.0f, 0.5f, 1.25f, m.brick);
            fbox(67.625f, 41.625f, 68.875f, 42.875f, 1.25f, 1.5f, m.brick);
            fbox(67.875f, 41.875f, 68.625f, 42.625f, 1.5f, 1.75f, m.brick);
            fbox(67.75f, 41.75f, 68.75f, 42.75f, 0.625f, 1.25f, 0);
            fbox(68.0f, 41.5f, 68.5f, 41.75f, 0.625f, 1.125f, 0);
            // The larder behind a plank partition with a 1 m gap: shelves on its north and east walls, 3 casks, sacks, hams
            // and cheeses on the shelves.
            fbox(66.75f, 36.75f, 66.875f, 39.875f, 0.5f, 3.0f, m.planks);
            fbox(66.75f, 39.75f, 67.5f, 39.875f, 0.5f, 3.0f, m.planks);
            fbox(68.5f, 39.75f, 69.25f, 39.875f, 0.5f, 3.0f, m.planks);
            for (const float y : {1.25f, 2.0f}) {
                fbox(66.875f, 36.75f, 69.25f, 37.125f, y - 0.125f, y, m.planks);
                fbox(68.875f, 37.125f, 69.25f, 39.75f, y - 0.125f, y, m.planks);
            }
            for (int k = 0; k < 3; ++k) fbox(66.875f, 37.375f + 0.75f * float(k), 67.5f, 37.875f + 0.75f * float(k), 0.5f, 1.25f, m.wood);   // the casks
            fbox(68.25f, 37.25f, 68.75f, 37.75f, 0.5f, 1.0f, m.thatch);   // sacks
            fbox(68.375f, 38.25f, 68.875f, 38.75f, 0.5f, 1.0f, m.thatch);
            for (int k = 0; k < 4; ++k) {
                const float x = 67.25f + 0.5f * float(k);
                fbox(x, 36.875f, x + 0.125f, 37.0f, 1.25f, 1.375f, k % 2 == 0 ? m.wood : m.sand);   // hams and cheeses
                fbox(69.0f, 37.5f + 0.5f * float(k), 69.125f, 37.625f + 0.5f * float(k), 2.0f, 2.125f, k % 2 == 0 ? m.sand : m.wood);
            }
            // The work table at 0.9 on 4 legs, a chopping block, shelves on the north wall.
            fbox(62.0f, 38.25f, 64.5f, 39.0f, 0.775f, 0.9f, m.planks);
            for (const float x : {62.0f, 64.375f})
                for (const float z : {38.25f, 38.875f}) fbox(x, z, x + 0.125f, z + 0.125f, 0.5f, 0.775f, m.wood);
            fbox(64.875f, 38.375f, 65.375f, 38.875f, 0.5f, 1.25f, m.wood);
            for (const float y : {1.5f, 2.25f}) fbox(59.0f, 36.75f, 62.0f, 37.125f, y - 0.125f, y, m.planks);
            // The well passage: 1 m wide, 2 m of head room, lined with ashlar, west to an end wall whose window (sill 0.75 m
            // over the floor) opens into the well's shaft behind 2 iron bars that leave 3 gaps of 0.25 m; a windlass over
            // the window.
            fbox(50.75f, 39.25f, 58.75f, 40.75f, 0.25f, 2.75f, m.ashlar);
            fbox(51.0f, 39.5f, 58.75f, 40.5f, 0.5f, 2.5f, 0);
            fbox(50.75f, 39.5f, 51.0f, 40.5f, 1.25f, 2.25f, 0);
            for (const float z : {39.75f, 40.125f}) fbox(50.75f, z, 50.875f, z + 0.125f, 1.25f, 2.25f, m.iron);
            for (const float z : {39.5f, 40.375f}) fbox(51.0f, z, 51.125f, z + 0.125f, 0.5f, 2.375f, m.wood);
            fbox(51.0f, 39.5f, 51.125f, 40.5f, 2.25f, 2.375f, m.wood);
            // The slop drain (weak spot R6b): a 0.25 m duct from the kitchen's floor south through the wall, then west to
            // the latrine chute's shaft.
            fbox(63.25f, 43.25f, 63.5f, 45.75f, 0.5f, 0.75f, 0);
            fbox(60.5f, 45.5f, 63.5f, 45.75f, 0.5f, 0.75f, 0);
            plan.walkTargets.push_back(P3(63.0f, 0.5f, 40.5f));   // the kitchen
            plan.walkTargets.push_back(P3(68.0f, 0.5f, 38.0f));   // the larder
            plan.walkTargets.push_back(P3(51.5f, 0.5f, 40.0f));   // the window in the well passage
        }
        mark(FortPart::Interiors);

        // Letters carved 1 voxel deep into a face (castle-interiors.md "Data"): a line from `start` (plan x, z, on the face)
        // reading along `dir` (plan), its top at `top`; the face's layer lies on the right of `dir`, (dir.y, -dir.x).
        const auto carveLine = [&](const char* text, glm::vec2 start, glm::vec2 dir, float top, uint8_t id) {
            const int columns = int(std::string_view(text).size()) * kFortGlyphAdvance - 1;
            const glm::vec2 right(dir.y, -dir.x);
            FortRecord r;
            r.shape = FortShape::Carve;
            r.id = id;
            r.a = glm::round(P(start.x, start.y) / vs) * vs;
            r.b = Dir(dir.x, dir.y);
            r.hi = std::round(Y(top) / vs) * vs;
            r.text = uint8_t(plan.texts.size());
            plan.texts.emplace_back(text);
            const glm::vec2 c0 = start - dir * vs - right * vs, c1 = start + dir * (float(columns + 1) * vs) + right * (2.0f * vs);
            const glm::vec2 lo = glm::min(P(c0.x, c0.y), P(c1.x, c1.y)), hi = glm::max(P(c0.x, c0.y), P(c1.x, c1.y));
            r.min = glm::ivec3(C(lo.x), C(r.hi) - kFortGlyphHeight - 1, C(lo.y));
            r.max = glm::ivec3(C(hi.x), C(r.hi) + 1, C(hi.y));
            plan.records.push_back(r);
        };
        // The jail (castle-interiors.md "The jail"): a cell block cut into the Anvil's basalt under the keep, from the
        // undercroft by a passage. 4 cells north of a row of iron bars (cell 2's gate stands open), the guard room and the
        // corridor south of them; Wick's cell holds his pallet, his bucket, his tally marks, his name and his dig niche.
        {
            fbox(97.5f, 35.5f, 101.0f, 39.0f, 7.0f, 9.5f, 0);    // the lord's cell (Wick's)
            fbox(101.25f, 35.5f, 103.0f, 39.0f, 7.0f, 9.5f, 0);  // cell 2
            fbox(103.25f, 35.5f, 104.75f, 39.0f, 7.0f, 9.5f, 0); // cell 3
            fbox(105.0f, 35.5f, 106.5f, 39.0f, 7.0f, 9.5f, 0);   // cell 4
            fbox(97.5f, 39.0f, 106.5f, 39.25f, 7.0f, 9.5f, 0);   // the bars' row
            fbox(97.5f, 39.25f, 101.0f, 41.75f, 7.0f, 9.5f, 0);  // the guard room
            fbox(101.0f, 39.25f, 106.5f, 41.0f, 7.0f, 9.5f, 0);  // the corridor
            fbox(100.0f, 41.75f, 101.0f, 43.0f, 7.0f, 9.25f, 0); // the passage from the undercroft
            // The bars: an iron row along z 39.0-39.125 with a slot of 1 voxel every 0.25 m under its top rail, so 1 voxel
            // bars stand 0.25 m apart; cell 2's gate stands open (0.75 m).
            fbox(97.5f, 39.0f, 106.5f, 39.125f, 7.0f, 9.5f, m.iron);
            for (int k = 0; k < 36; ++k) {
                const float x = 97.625f + 0.25f * float(k);
                fbox(x, 39.0f, x + 0.125f, 39.125f, 7.0f, 9.375f, 0);
            }
            fbox(101.75f, 39.0f, 102.5f, 39.125f, 7.0f, 9.5f, 0);
            // Wick's cell: a straw pallet, a bucket, a dig niche 1 m deep in the north wall at x 99.
            fbox(97.75f, 35.75f, 98.75f, 37.25f, 7.0f, 7.25f, m.thatch);
            fbox(100.3125f, 35.8125f, 100.6875f, 36.1875f, 7.0f, 7.375f, m.wood);
            fbox(100.4375f, 35.9375f, 100.5625f, 36.0625f, 7.125f, 7.375f, 0);
            fbox(98.5f, 34.5f, 99.5f, 35.5f, 7.0f, 8.5f, 0);
            // His tally marks in groups of 5 (cut 1 voxel deep): 4 rows on the east wall, beside the niche on the north wall,
            // and a row over his name on the west wall; "WICK" carved at 8.5.
            for (int row = 0; row < 4; ++row) {
                const float top = 9.25f - 0.5f * float(row);
                carveLine("||!||!", {101.0f, 35.75f}, {0.0f, 1.0f}, top, 0);
                carveLine("||", {97.625f, 35.5f}, {1.0f, 0.0f}, top, 0);
                carveLine("||!", {99.625f, 35.5f}, {1.0f, 0.0f}, top, 0);
            }
            carveLine("||!||!", {97.5f, 38.75f}, {0.0f, -1.0f}, 9.25f, 0);
            carveLine("WICK", {97.5f, 38.375f}, {0.0f, -1.0f}, 8.5f, 0);
            // Cells 3 and 4: chains on their north walls.
            for (const float x : {103.75f, 104.125f, 105.5f, 105.875f}) fbox(x, 35.5f, x + 0.125f, 35.625f, 7.75f, 9.0f, m.iron);
            // The guard room: a table and 2 stools, a key board with empty iron pegs on the west wall, a weapon rack with
            // 2 spears on the south wall.
            fbox(98.0f, 39.75f, 99.25f, 40.5f, 7.625f, 7.75f, m.planks);
            for (const float x : {98.0f, 99.125f})
                for (const float z : {39.75f, 40.375f}) fbox(x, z, x + 0.125f, z + 0.125f, 7.0f, 7.625f, m.wood);
            fbox(99.1875f, 40.8125f, 99.5625f, 41.1875f, 7.0f, 7.5f, m.wood);
            fbox(99.4375f, 39.9375f, 99.8125f, 40.3125f, 7.0f, 7.5f, m.wood);
            fbox(97.5f, 39.75f, 97.625f, 40.75f, 7.875f, 8.625f, m.wood);
            for (const float z : {39.875f, 40.25f, 40.625f}) fbox(97.625f, z, 97.75f, z + 0.125f, 8.25f, 8.375f, m.iron);
            for (const float y : {7.5f, 8.5f}) fbox(97.75f, 41.625f, 99.0f, 41.75f, y, y + 0.125f, m.wood);
            for (const float x : {97.75f, 98.875f}) fbox(x, 41.5f, x + 0.125f, 41.75f, 7.0f, 8.75f, m.wood);
            for (const float x : {98.125f, 98.5f}) {
                fbox(x, 41.5f, x + 0.125f, 41.625f, 7.0f, 8.875f, m.wood);
                fbox(x, 41.5f, x + 0.125f, 41.625f, 8.875f, 9.125f, m.iron);
            }
            plan.walkTargets.push_back(P3(99.0f, 7.0f, 40.5f));      // the guard room
            plan.walkTargets.push_back(P3(106.0f, 7.0f, 40.0f));     // the corridor's end
            plan.walkTargets.push_back(P3(102.125f, 7.0f, 37.0f));   // cell 2, through its open gate
        }
        mark(FortPart::Interiors);
        // The armory (castle-interiors.md "The armory"): the east lean-to keeps its kit (walls, roof, posts) with a hearth
        // and one storey. Its forge corner in the west end has embers on the hearth, an anvil, a quench tub and a
        // grindstone; spear racks on the back wall, 2 armour stands and 6 shields on the east wall.
        {
            fbox(83.5f, 2.375f, 84.0f, 2.75f, 0.75f, 0.875f, m.torch);   // the embers in front of the hood
            fbox(85.375f, 2.375f, 85.625f, 2.625f, 0.0f, 0.5f, m.wood);  // the anvil on its block
            fbox(85.25f, 2.375f, 85.75f, 2.625f, 0.5f, 0.75f, m.iron);
            fbox(84.75f, 3.25f, 85.5f, 4.0f, 0.0f, 0.625f, m.wood);      // the quench tub
            fbox(84.875f, 3.375f, 85.375f, 3.875f, 0.125f, 0.5f, m.water);
            for (const float x : {83.0f, 83.875f}) fbox(x, 4.5f, x + 0.125f, 4.625f, 0.0f, 0.75f, m.wood);   // the grindstone's frame
            fbox(83.125f, 4.5f, 83.875f, 4.625f, 0.125f, 0.875f, m.stone);
            // The spear racks: 2 oak rails at 0.5 and 1.75, 3 spears, the rest empty iron pegs.
            for (const float y : {0.5f, 1.75f}) fbox(87.5f, 1.5f, 93.5f, 1.625f, y, y + 0.125f, m.wood);
            for (const float x : {87.5f, 93.375f}) fbox(x, 1.5f, x + 0.125f, 1.625f, 0.0f, 2.0f, m.wood);
            for (const float x : {88.0f, 88.5f, 89.0f}) {
                fbox(x, 1.625f, x + 0.125f, 1.75f, 0.0f, 2.5f, m.wood);
                fbox(x, 1.625f, x + 0.125f, 1.75f, 2.5f, 2.75f, m.iron);
            }
            for (int k = 0; k < 7; ++k) fbox(90.0f + 0.5f * float(k), 1.625f, 90.125f + 0.5f * float(k), 1.75f, 1.75f, 1.875f, m.iron);
            // 2 armour stands: an iron torso 0.5 x 0.75 m on an oak post.
            for (const float x : {91.0f, 93.0f}) {
                fbox(x - 0.125f, 3.875f, x + 0.125f, 4.125f, 0.0f, 1.0f, m.wood);
                fbox(x - 0.25f, 3.875f, x + 0.25f, 4.125f, 1.0f, 1.75f, m.iron);
            }
            // 6 round shields of 0.5 m on the east wall's inner face, in 2 rows of 3.
            for (const float y : {1.25f, 2.25f})
                for (const float z : {2.0f, 3.0f, 4.0f}) {
                    fbox(94.875f, z + 0.125f, 95.0f, z + 0.375f, y, y + 0.5f, m.oakIron);
                    fbox(94.875f, z, 95.0f, z + 0.5f, y + 0.125f, y + 0.375f, m.oakIron);
                }
            plan.walkTargets.push_back(P3(89.0f, 0.0f, 4.0f));   // the armory
        }
        mark(FortPart::Interiors);
        // The living rooms (castle-interiors.md "The living rooms"): the keep's floors (the sanctum at 12, the guard hall at
        // 17.25, the king's and the queen's chambers at 23.25, the solar at 29.25; its spiral at (105.5, 43.5)), the
        // chapel and the servants' loft over the hall. The sanctum keeps its floor clear south of z 36.25, the guard hall
        // 1.5 m round D2, and no piece stands in the keep's stair shaft.
        {
            // The sanctum: 3 open strongboxes along the north wall, their lids raised against it.
            for (const float x : {98.5f, 100.625f, 102.75f}) {
                fbox(x, 35.25f, x + 0.75f, 36.0f, 12.0f, 12.75f, m.oakIron);
                fbox(x + 0.125f, 35.375f, x + 0.625f, 35.875f, 12.125f, 12.75f, 0);
                fbox(x, 35.0f, x + 0.75f, 35.25f, 12.75f, 13.5f, m.oakIron);
            }
            // The guard hall: a spear rack on the west wall (2 rails, 4 spears), a table with 2 benches.
            for (const float y : {17.75f, 18.75f}) fbox(97.0f, 36.0f, 97.125f, 39.25f, y, y + 0.125f, m.wood);
            for (const float z : {36.5f, 37.25f, 38.0f, 38.75f}) {
                fbox(97.125f, z, 97.25f, z + 0.125f, 17.25f, 19.5f, m.wood);
                fbox(97.125f, z, 97.25f, z + 0.125f, 19.5f, 19.75f, m.iron);
            }
            fbox(102.25f, 37.625f, 103.75f, 38.375f, 18.0f, 18.125f, m.planks);
            for (const float x : {102.25f, 103.625f})
                for (const float z : {37.625f, 38.25f}) fbox(x, z, x + 0.125f, z + 0.125f, 17.25f, 18.0f, m.wood);
            for (const float z : {36.875f, 38.75f}) {
                fbox(102.25f, z, 103.75f, z + 0.375f, 17.625f, 17.75f, m.wood);
                for (const float x : {102.25f, 103.625f}) fbox(x, z + 0.125f, x + 0.125f, z + 0.25f, 17.25f, 17.625f, m.wood);
            }
            // Floor 23: a plank partition at x 102 with a door 1 m wide and 2.25 m high.
            fbox(102.0f, 34.0f, 102.25f, 46.0f, 23.25f, 29.0f, m.planks);
            fbox(102.0f, 38.5f, 102.25f, 39.5f, 23.25f, 25.5f, 0);
            {
                FortOpening door;
                door.at = P(102.125f, 39.0f);
                door.across = Dir(0.0f, 1.0f);
                door.half = 0.5f;
                door.depth = 0.125f;
                door.sill = Y(23.25f);
                door.head = Y(25.5f);
                door.record = int(plan.records.size()) - 1;
                plan.openings.push_back(door);
            }
            // A 4-post bed against the north wall: a frame, a straw mattress, 4 posts, a canopy and curtains of cloth.
            const auto bed = [&](float x0, float x1, float z0, float z1, float floor, uint8_t cloth) {
                fbox(x0, z0, x1, z1, floor, floor + 0.375f, m.wood);
                fbox(x0 + 0.125f, z0 + 0.125f, x1 - 0.125f, z1 - 0.125f, floor + 0.375f, floor + 0.5f, m.thatch);
                for (const float x : {x0, x1 - 0.125f})
                    for (const float z : {z0, z1 - 0.125f}) fbox(x, z, x + 0.125f, z + 0.125f, floor, floor + 2.0f, m.wood);
                fbox(x0, z0, x1, z1, floor + 2.0f, floor + 2.125f, cloth);
                fbox(x0 + 0.125f, z1 - 0.125f, x1 - 0.125f, z1, floor + 1.25f, floor + 2.0f, cloth);
            };
            // A chest: an oak box 0.5 m high with an iron band.
            const auto chest = [&](float x0, float z0, float x1, float z1, float floor) {
                fbox(x0, z0, x1, z1, floor, floor + 0.5f, m.wood);
                fbox(x0, z0, x1, z1, floor + 0.375f, floor + 0.5f, m.oakIron);
            };
            // The king's bedchamber: the bed with crimson curtains, 2 chests at its foot, the desk with the letter and a stool,
            // the wardrobe, the empty crown stand (beat 7).
            bed(96.5f, 98.75f, 34.0f, 36.25f, 23.25f, m.clothCrimson);
            chest(96.75f, 36.5f, 97.5f, 37.0f, 23.25f);
            chest(97.875f, 36.5f, 98.625f, 37.0f, 23.25f);
            fbox(99.875f, 34.0f, 101.125f, 34.75f, 23.875f, 24.0f, m.planks);
            for (const float x : {99.875f, 101.0f}) fbox(x, 34.0f, x + 0.125f, 34.75f, 23.25f, 23.875f, m.wood);
            fbox(100.3125f, 35.0625f, 100.6875f, 35.4375f, 23.25f, 23.75f, m.wood);
            fbox(96.0f, 40.0f, 96.75f, 41.75f, 23.25f, 25.25f, m.wood);
            fbox(96.75f, 40.875f, 96.875f, 41.0f, 24.25f, 24.375f, m.iron);
            fbox(100.375f, 44.375f, 100.625f, 44.625f, 23.25f, 24.25f, m.wood);
            fbox(100.25f, 44.25f, 100.75f, 44.75f, 24.25f, 24.375f, m.clothCrimson);
            // The queen's chamber: the bed with indigo curtains, a cradle, a chest.
            bed(105.5f, 107.75f, 34.0f, 36.25f, 23.25f, m.clothIndigo);
            fbox(103.625f, 35.25f, 104.375f, 35.75f, 23.25f, 23.625f, m.wood);
            fbox(103.75f, 35.375f, 104.25f, 35.625f, 23.375f, 23.625f, m.thatch);
            chest(106.0f, 36.5f, 107.25f, 37.0f, 23.25f);
            // The solar: a long table along z with 6 chairs, a loom by the west window, the tapestry on the north wall.
            fbox(102.75f, 37.5f, 103.75f, 42.0f, 30.0f, 30.125f, m.planks);
            for (const float x : {102.75f, 103.625f})
                for (const float z : {37.5f, 41.875f}) fbox(x, z, x + 0.125f, z + 0.125f, 29.25f, 30.0f, m.wood);
            for (const float z : {38.0f, 39.5f, 41.0f})
                for (const float x : {102.125f, 104.0f}) {
                    fbox(x, z, x + 0.375f, z + 0.375f, 29.25f, 29.75f, m.wood);
                    const float back = x < 103.0f ? x : x + 0.25f;   // the back away from the table
                    fbox(back, z, back + 0.125f, z + 0.375f, 29.75f, 30.5f, m.wood);
                }
            for (const float z : {36.75f, 38.25f}) fbox(97.0f, z, 97.125f, z + 0.125f, 29.25f, 31.0f, m.wood);
            for (const float y : {29.75f, 30.875f}) fbox(97.0f, 36.75f, 97.125f, 38.375f, y, y + 0.125f, m.wood);
            fbox(97.0f, 36.875f, 97.125f, 38.25f, 29.875f, 30.875f, m.clothOchre);
            fbox(97.5f, 37.0f, 97.875f, 38.125f, 29.25f, 29.625f, m.wood);
            fbox(100.5f, 34.0f, 103.5f, 34.125f, 30.0f, 32.0f, m.clothIndigo);
            fbox(100.375f, 34.0f, 103.625f, 34.125f, 32.0f, 32.125f, m.wood);
            // The chapel: an ashlar altar under the east window with a crimson cloth and 2 candles, the window glazed,
            // 2 benches by the aisle, and the queen's slab in the floor with "ELSA" carved flush (beat 9).
            fbox(78.5f, 39.75f, 79.25f, 41.25f, 4.0f, 5.0f, m.ashlar);
            fbox(78.5f, 40.0f, 79.25f, 41.0f, 5.0f, 5.125f, m.clothCrimson);
            fbox(78.375f, 40.0f, 78.5f, 41.0f, 4.5f, 5.125f, m.clothCrimson);
            for (const float z : {39.875f, 41.0f}) fbox(78.875f, z, 79.0f, z + 0.125f, 5.0f, 5.125f, m.torch);
            fbox(79.5f, 40.125f, 79.625f, 40.875f, 5.5f, 7.75f, m.glass);
            for (const float z : {38.75f, 41.875f}) {
                fbox(75.5f, z, 77.0f, z + 0.375f, 4.375f, 4.5f, m.wood);
                for (const float x : {75.5f, 76.875f}) fbox(x, z + 0.125f, x + 0.125f, z + 0.25f, 4.0f, 4.375f, m.wood);
            }
            fbox(75.875f, 40.125f, 78.0f, 41.0f, 3.75f, 4.0f, m.ashlar);
            {
                FortRecord r;
                r.shape = FortShape::Carve;
                r.id = m.ashlarDark;
                r.a = glm::round(P(76.0f, 40.25f) / vs) * vs;
                r.b = Dir(1.0f, 0.0f);
                r.out = Dir(0.0f, 1.0f);
                r.hi = std::round(Y(4.0f) / vs) * vs;
                r.text = uint8_t(plan.texts.size());
                plan.texts.emplace_back("ELSA");
                const glm::vec2 a = P(75.875f, 40.125f), b = P(78.0f, 41.0f);
                const glm::vec2 lo = glm::min(a, b), hi = glm::max(a, b);
                r.min = glm::ivec3(C(lo.x), C(r.hi) - 2, C(lo.y));
                r.max = glm::ivec3(C(hi.x), C(r.hi) + 1, C(hi.y));
                plan.records.push_back(r);
            }
            // The servants' quarters in the hall's loft: 4 straw pallets along its south wall, 2 chests, a peg rail. The
            // way from the loft's stair to the gallery (x 60-62.25, z 36.75-40.5) stays clear.
            for (int k = 0; k < 4; ++k) fbox(58.75f + 0.875f * float(k), 41.625f, 59.375f + 0.875f * float(k), 43.25f, 8.0f, 8.25f, m.thatch);
            chest(60.25f, 40.75f, 61.0f, 41.25f, 8.0f);   // at the pallets' feet, clear of the way from the stair to the gallery
            chest(61.25f, 40.75f, 62.0f, 41.25f, 8.0f);
            fbox(58.75f, 41.25f, 58.875f, 43.25f, 9.5f, 9.625f, m.wood);
            for (const float z : {41.5f, 42.125f, 42.75f}) fbox(58.875f, z, 59.0f, z + 0.125f, 9.5f, 9.625f, m.wood);
            plan.walkTargets.push_back(P3(99.0f, 23.25f, 40.0f));    // the bedchamber
            plan.walkTargets.push_back(P3(104.0f, 23.25f, 38.0f));   // the queen's chamber
            plan.walkTargets.push_back(P3(101.0f, 29.25f, 40.0f));   // the solar
            plan.walkTargets.push_back(P3(77.0f, 4.0f, 40.5f));      // the chapel
        }
        mark(FortPart::Interiors);

        // The mage tower (castle-interiors.md "The mage tower"): an octagon on the core's floor west of the well, its stair
        // on its west side, 4 floors (the alchemy floor, the library, the study, the observatory's deck) under an open
        // cupola. Its ground door faces south into the core; its north door opens at the walks' level onto a plank bridge
        // to the core's north walk. The shored bay's lane, the lane by the stone stair and the well stay clear.
        {
            constexpr float kTowerX = 41.0f, kTowerZ = 37.0f, kTowerHalf = 4.5f, kDeck = 17.2f;
            const size_t tower = block(FortBlock::MageTower, {kTowerX, kTowerZ}, north, kTowerHalf, 4.0f, kDeck);
            walkDoor(tower, {kTowerX, kTowerZ}, north, kCoreWalk);
            const auto beam = [&](glm::vec2 a, glm::vec2 b, float half, float y0, float y1, uint8_t id, float rise) {
                FortRecord r;
                r.shape = FortShape::Beam;
                r.a = P(a.x, a.y);
                r.b = P(b.x, b.y);
                r.half = half;
                r.lo = Y(y0);
                r.hi = Y(y1);
                r.id = id;
                r.height = rise;
                setBounds(r, glm::min(r.a, r.b) - half - vs, glm::max(r.a, r.b) + half + vs, r.lo + std::min(0.0f, rise), r.hi + std::max(0.0f, rise));
                plan.records.push_back(r);
            };
            // The bridge from the north walk's inner edge (the core's north wall: 2 m thick on z 29) to the north door: planks
            // on 2 stringers, an oak rail on 2 posts each side.
            fbox(40.25f, 30.0f, 41.75f, 32.5f, 12.55f, kCoreWalk, m.planks);
            for (const float x : {40.25f, 41.5f}) fbox(x, 30.0f, x + 0.25f, 32.5f, 12.3f, 12.55f, m.wood);
            for (const float x : {40.25f, 41.625f}) {
                for (const float z : {30.0f, 32.375f}) fbox(x, z, x + 0.125f, z + 0.125f, kCoreWalk, kCoreWalk + 1.0f, m.wood);
                fbox(x, 30.0f, x + 0.125f, 32.5f, kCoreWalk + 0.875f, kCoreWalk + 1.0f, m.wood);
            }
            plan.walkTargets.push_back(P3(41.0f, kCoreWalk, 31.5f));   // the bridge
            // Alchemy (4.0): the athanor, a brick cone with its fire mouth to the west and embers in it, its flue up the shell
            // through every floor to over the deck; a stone bench on the east wall with alembics and jars; a brick scar.
            fbox(42.75f, 34.25f, 44.25f, 35.75f, 4.0f, 4.75f, m.brick);
            fbox(42.875f, 34.375f, 44.125f, 35.625f, 4.75f, 5.5f, m.brick);
            fbox(43.0f, 34.5f, 44.0f, 35.5f, 5.5f, 6.0f, m.brick);
            fbox(43.0f, 34.5f, 44.0f, 35.5f, 4.0f, 4.625f, 0);       // its chamber
            fbox(42.75f, 34.75f, 43.0f, 35.25f, 4.0f, 4.5f, 0);      // its mouth
            fbox(43.25f, 34.75f, 43.75f, 35.25f, 4.0f, 4.125f, m.torch);
            fbox(43.25f, 34.75f, 43.75f, 35.25f, 6.0f, 18.5f, m.brick);
            fbox(43.25f, 34.75f, 43.75f, 35.25f, 18.25f, 18.5f, m.soot);
            fbox(43.375f, 34.875f, 43.625f, 35.125f, 4.625f, 18.5f, 0);   // the flue's draught
            fbox(43.75f, 36.0f, 44.25f, 38.25f, 4.0f, 4.875f, m.ashlar);   // the bench
            for (const float z : {36.125f, 37.875f}) fbox(43.875f, z, 44.125f, z + 0.25f, 4.875f, 5.25f, m.glass);   // alembics
            fbox(43.875f, 37.0f, 44.125f, 37.25f, 4.875f, 5.375f, m.glass);
            for (const float z : {36.625f, 37.5f}) fbox(43.875f, z, 44.0f, z + 0.125f, 4.875f, 5.125f, m.stoneDark);   // jars
            fbox(41.25f, 35.25f, 42.25f, 36.0f, 3.875f, 4.0f, m.brick);   // the scar in the floor
            plan.walkTargets.push_back(P3(43.5f, 4.0f, 37.0f));   // alchemy
            // The library (8.4): shelves on 5 walls (north, east, south-east, south, south-west; the stair and the flue have
            // the others) with book spines in 3 cloths and wood, a lectern, a table with a lamp.
            const float library = 4.0f + kMageTowerStorey, study = library + kMageTowerStorey;
            const auto shelf = [&](glm::vec2 a, glm::vec2 b, glm::vec2 in) {
                const float len = Length(b - a);
                const glm::vec2 d = (b - a) / len, s = a + d * 0.1875f + in * 0.1875f;
                const float run = len - 0.375f, slot = run / 4.0f;
                for (const float y : {0.0f, 0.75f, 1.5f, 2.125f}) beam(s, s + d * run, 0.1875f, library + y, library + y + 0.125f, m.wood, 0.0f);
                const uint8_t spines[4] = {m.clothCrimson, m.clothOchre, m.clothIndigo, m.wood};
                for (int k = 0; k < 3; ++k)
                    for (int j = 0; j < 4; ++j) {
                        if ((j + k) % 4 == 3) continue;   // an empty slot
                        const float base = library + 0.75f * float(k) + 0.125f, h = 0.375f + 0.125f * float((j * 3 + k) % 2);
                        beam(s + d * (slot * float(j)), s + d * (slot * float(j + 1)), 0.125f, base, base + h, spines[(j + 2 * k) % 4], 0.0f);
                    }
            };
            const float face = 3.25f * 0.41421356f;   // half an inner face
            shelf({kTowerX - face, 33.75f}, {kTowerX + face, 33.75f}, {0.0f, 1.0f});
            shelf({44.25f, kTowerZ - face}, {44.25f, kTowerZ + face}, {-1.0f, 0.0f});
            shelf({44.25f, kTowerZ + face}, {kTowerX + face, 40.25f}, {-0.70710678f, -0.70710678f});
            shelf({kTowerX + face, 40.25f}, {kTowerX - face, 40.25f}, {0.0f, -1.0f});
            shelf({kTowerX - face, 40.25f}, {37.75f, kTowerZ + face}, {0.70710678f, -0.70710678f});
            fbox(40.875f, 34.875f, 41.125f, 35.125f, library, library + 0.975f, m.wood);   // the lectern and its open book
            fbox(40.75f, 34.75f, 41.25f, 35.25f, library + 0.975f, library + 1.1f, m.wood);
            fbox(40.875f, 34.875f, 41.125f, 35.125f, library + 1.1f, library + 1.225f, m.clothCrimson);
            fbox(40.625f, 38.875f, 41.625f, 39.5f, library + 0.75f, library + 0.875f, m.wood);   // the table
            for (const float x : {40.625f, 41.5f})
                for (const float z : {38.875f, 39.375f}) fbox(x, z, x + 0.125f, z + 0.125f, library, library + 0.75f, m.wood);
            fbox(41.0f, 39.125f, 41.125f, 39.25f, library + 0.875f, library + 1.0f, m.torch);   // the lamp
            plan.walkTargets.push_back(P3(43.5f, library, 37.0f));   // the library
            // The study (12.8): Ysolde's desk with her journal and a stool; the half-knit ring standing on an oak cradle, a
            // vertical ring of radius 1 m and 1 voxel, its west half plain iron, its east half crystal with gaps (never a
            // conjured id: nothing expires it); 2 crystal focus stones on oak stands.
            fbox(42.5f, 38.375f, 43.5f, 38.875f, study + 0.625f, study + 0.75f, m.wood);
            for (const float x : {42.5f, 43.375f})
                for (const float z : {38.375f, 38.75f}) fbox(x, z, x + 0.125f, z + 0.125f, study, study + 0.625f, m.wood);
            fbox(43.0f, 38.5f, 43.25f, 38.75f, study + 0.75f, study + 0.875f, m.clothCrimson);   // the journal
            fbox(42.625f, 38.5f, 42.75f, 38.625f, study + 0.75f, study + 0.875f, m.iron);          // an inkwell
            fbox(42.8125f, 37.75f, 43.1875f, 38.125f, study, study + 0.5f, m.wood);              // the stool
            {
                // Each row spans every x the ring has inside its band, on the voxel grid: rows overlap their neighbours, so
                // the ring is one piece, and the 2 halves mirror each other voxel for voxel. The gaps are in its south layer.
                constexpr float kRingX = 42.5f, kRingZ = 35.625f, kRingY = 14.0f, kOut = 1.0625f, kIn = 0.9375f;
                fbox(kRingX - 0.25f, kRingZ - 0.125f, kRingX + 0.25f, kRingZ + 0.125f, study, kRingY - kOut, m.wood);
                for (int k = 0; k < 17; ++k) {
                    const float y0 = kRingY - kOut + vs * float(k), d0 = y0 - kRingY, d1 = d0 + vs;
                    const float nearDy = d0 * d1 <= 0.0f ? 0.0f : std::min(std::abs(d0), std::abs(d1)), farDy = std::max(std::abs(d0), std::abs(d1));
                    const float outer = std::ceil(std::sqrt(std::max(0.0f, kOut * kOut - nearDy * nearDy)) / vs) * vs;
                    const float inner = std::floor(std::sqrt(std::max(0.0f, kIn * kIn - farDy * farDy)) / vs) * vs;
                    fbox(kRingX - outer, kRingZ - vs, kRingX - inner, kRingZ + vs, y0, y0 + vs, m.iron);
                    fbox(kRingX + inner, kRingZ - vs, kRingX + outer, kRingZ + vs, y0, y0 + vs, m.crystal);
                    if (k % 4 == 1) fbox(kRingX + inner, kRingZ, kRingX + outer, kRingZ + vs, y0, y0 + vs, 0);
                }
            }
            for (const glm::vec2 c : {glm::vec2(40.75f, 39.5f), glm::vec2(44.0f, 36.25f)}) {
                fbox(c.x - 0.0625f, c.y - 0.0625f, c.x + 0.0625f, c.y + 0.0625f, study, study + 1.0f, m.wood);
                fbox(c.x - 0.125f, c.y - 0.125f, c.x + 0.125f, c.y + 0.125f, study + 1.0f, study + 1.25f, m.crystal);
            }
            fbox(40.6875f, 39.4375f, 40.8125f, 39.5625f, study + 1.25f, study + 1.375f, m.torch);   // the west stone's glow
            plan.walkTargets.push_back(P3(43.5f, study, 37.0f));   // the study
            // The observatory (17.2): 8 oak posts on the parapet's corners carry a slate cone to about 21.75; an armillary
            // sphere of 3 iron rings (octagons of 0.75 m) on a stone post; a gold telescope 1.5 m long on an oak tripod,
            // pointing north-east and up.
            for (int k = 0; k < 8; ++k) {
                const float c = k < 4 ? 4.25f : 1.76f, s = k < 4 ? 1.76f : 4.25f;
                const float u = (k & 1) != 0 ? -c : c, v = (k & 2) != 0 ? -s : s;   // u north, v east
                fbox(kTowerX + v - 0.125f, kTowerZ - u - 0.125f, kTowerX + v + 0.125f, kTowerZ - u + 0.125f, kDeck + 1.0f, kDeck + 2.55f, m.wood);
            }
            {
                const FortRecord& t = plan.records[tower];
                FortRecord r;
                r.shape = FortShape::Roof;
                r.roof = FortRoof::Cone;
                r.block = FortBlock::MageTower;
                r.a = t.a;
                r.b = t.b;
                r.half = 4.75f;
                r.lo = Y(kDeck + 2.55f);
                r.height = 0.42f;
                r.id = m.slate;
                const float reach = r.half * (std::abs(t.b.x) + std::abs(t.b.y)) + 0.5f + vs;
                setBounds(r, t.a - reach, t.a + reach, r.lo - 0.5f, r.lo + r.height * r.half + vs);
                plan.records.push_back(r);
            }
            // An octagonal ring of apothem `a` round c, 1 voxel thick: plane 0 stands across z, 1 across x, 2 lies level.
            const auto ring = [&](glm::vec3 c, float a, int plane, uint8_t id) {
                const float k = a * 0.41421356f, t = 0.5f * vs;
                const glm::vec2 corner[8] = {{k, a}, {a, k}, {a, -k}, {k, -a}, {-k, -a}, {-a, -k}, {-a, k}, {-k, a}};
                const glm::vec2 along = plane == 0 ? glm::vec2(1.0f, 0.0f) : glm::vec2(0.0f, 1.0f), base(c.x, c.z);
                for (int i = 0; i < 8; ++i) {
                    const glm::vec2 p = corner[i], q = corner[(i + 1) % 8];
                    // A diagonal side is about 2 voxels across (level) or 2 voxels high (standing), so its voxels meet face to face.
                    const bool diagonal = p.x != q.x && p.y != q.y;
                    if (plane == 2) {
                        beam(base + p, base + q, diagonal ? 2.25f * t : t, c.y - t, c.y + t, id, 0.0f);
                    } else if (p.x == q.x) {
                        const glm::vec2 m0 = base + along * p.x - (glm::vec2(1.0f) - along) * t - along * t, m1 = base + along * p.x + glm::vec2(t);
                        fbox(m0.x, m0.y, m1.x, m1.y, c.y + std::min(p.y, q.y), c.y + std::max(p.y, q.y), id);
                    } else {
                        const float thick = diagonal ? 2.0f * t : t;
                        beam(base + along * p.x, base + along * q.x, t, c.y + p.y - thick, c.y + p.y + thick, id, q.y - p.y);
                    }
                }
            };
            {
                // The middle on a voxel's centre: each ring's 1-voxel sides then fall on one voxel row whatever their shape.
                const glm::vec3 c(42.3125f, kDeck + 1.3f, 38.8125f);
                fbox(c.x - 0.1875f, c.z - 0.1875f, c.x + 0.1875f, c.z + 0.1875f, kDeck, c.y - 0.75f, m.ashlar);
                for (int plane = 0; plane < 3; ++plane) ring(c, 0.75f, plane, m.iron);
            }
            fbox(41.1875f, 35.1875f, 41.3125f, 35.3125f, kDeck, kDeck + 1.25f, m.wood);   // the tripod
            fbox(41.0f, 35.1875f, 41.5f, 35.3125f, kDeck, kDeck + 0.125f, m.wood);
            fbox(41.1875f, 35.0f, 41.3125f, 35.5f, kDeck, kDeck + 0.125f, m.wood);
            // The telescope in 2 parts that meet over the tripod: the draw tube and the main tube, each under 1 m.
            beam({40.875f, 35.625f}, {41.25f, 35.25f}, 0.09375f, kDeck + 0.9f, kDeck + 1.0875f, m.gold, 0.2f);
            beam({41.25f, 35.25f}, {41.9375f, 34.5625f}, 0.125f, kDeck + 1.1f, kDeck + 1.35f, m.gold, 0.367f);
            plan.walkTargets.push_back(P3(43.5f, kDeck, 37.0f));   // the deck
        }
        mark(FortPart::Interiors);

        // 12. Lights and props (fortress.md "Movable props"; castle-siege.md "Interactions"): torches on iron brackets in
        // the gate passages, braziers in the murder room, the hall's torches; crates, barrels, beams and planks where the
        // design keeps them.
        {
            const glm::vec3 kFlame(1.0f, 0.6f, 0.28f), kEmbers(1.0f, 0.42f, 0.16f);
            const auto cell = [&](glm::vec3 at, uint8_t id) {   // the one voxel holding `at`
                const glm::ivec3 v(V(at.x), V(at.y), V(at.z));
                boxRecord(at, at, id, v, v + 1);
            };
            // A torch on an iron bracket 2 voxels out of a face at plan (x, z), `n` out of it (plan), its flame at height y.
            const auto torch = [&](float x, float z, glm::vec2 n, float y) {
                const glm::vec2 face = P(x, z), nw = Dir(n.x, n.y);
                const glm::vec2 p1 = face + nw * (0.5f * vs), p2 = face + nw * (1.5f * vs);
                cell(glm::vec3(p1.x, Y(y) - vs * 0.5f, p1.y), m.iron);
                cell(glm::vec3(p2.x, Y(y) - vs * 0.5f, p2.y), m.iron);
                cell(glm::vec3(p2.x, Y(y) + vs * 0.5f, p2.y), m.torch);
                const glm::vec2 l = p2 + nw * 0.3f;
                plan.lights.push_back({glm::vec3(l.x, Y(y) + 0.35f, l.y), kFlame, 3.0f, 6.0f});
            };
            const auto brazier = [&](float x, float z, float floor, float radius = 7.0f) {
                fbox(x - 0.125f, z - 0.125f, x + 0.125f, z + 0.125f, floor, floor + 0.5f, m.iron);
                fbox(x - 0.25f, z - 0.25f, x + 0.25f, z + 0.25f, floor + 0.5f, floor + 0.75f, m.iron);
                fbox(x - 0.125f, z - 0.125f, x + 0.125f, z + 0.125f, floor + 0.75f, floor + 0.875f, m.torch);
                plan.lights.push_back({P3(x, floor + 1.4f, z), kEmbers, 3.5f, radius});
            };
            torch(-1.0f, 10.0f, {0.0f, 1.0f}, 1.25f);      // G1, both sides, outside its leaves
            torch(-1.0f, 14.0f, {0.0f, -1.0f}, 1.25f);
            torch(23.5f, 3.0f, {0.0f, 1.0f}, 2.0f);       // G2's passage, past its leaves
            torch(23.5f, 7.0f, {0.0f, -1.0f}, 2.0f);
            for (const TunnelTorch& tt : tunnelTorches) torch(tt.x, tt.z, tt.n, tt.floor + 1.5f);   // the tunnel's 2 turns
            brazier(16.0f, 1.0f, 5.0f);                   // the murder room
            brazier(19.5f, 7.5f, 5.0f);
            torch(84.75f, 26.5f, {0.0f, -1.0f}, 6.0f);     // G3's passage at its turn
            torch(85.5f, 29.0f, {1.0f, 0.0f}, 6.0f);
            // The hall: its fireplace's embers (castle-interiors.md "The king's hall"), a torch on the east gable south of the law.
            plan.lights.push_back({P3(65.0f, 4.75f, 43.0f), kEmbers, 3.5f, 6.0f});
            torch(69.25f, 42.75f, {-1.0f, 0.0f}, 10.0f);
            plan.lights.push_back({P3(64.875f, 1.0f, 42.875f), kEmbers, 3.0f, 5.0f});   // the kitchen's hearth
            brazier(98.25f, 41.0f, 7.0f);                  // the jail's guard room
            torch(106.5f, 40.25f, {-1.0f, 0.0f}, 8.5f);    // the jail's corridor
            plan.lights.push_back({P3(83.75f, 1.25f, 2.875f), kEmbers, 3.0f, 5.0f});   // the armory's forge
            // The living rooms (castle-interiors.md "The living rooms"): the sanctum's, the bedchamber's and the solar's
            // braziers and the chapel's candles, each radius 5 m. The guard hall has none (open question 13).
            brazier(106.0f, 36.0f, 12.0f, 5.0f);
            brazier(97.0f, 39.0f, 23.25f, 5.0f);
            brazier(98.0f, 44.0f, 29.25f, 5.0f);
            plan.lights.push_back({P3(78.75f, 5.5f, 40.5f), kFlame, 2.0f, 5.0f});
            // The mage tower: the athanor's embers, the library's lamp, the study's focus stones (blue-violet).
            plan.lights.push_back({P3(42.875f, 4.375f, 35.0f), kEmbers, 3.0f, 5.0f});
            plan.lights.push_back({P3(41.0625f, 9.75f, 39.1875f), glm::vec3(1.0f, 0.72f, 0.42f), 3.0f, 5.0f});
            plan.lights.push_back({P3(40.75f, 14.4f, 39.5f), glm::vec3(0.6f, 0.45f, 1.0f), 2.5f, 5.0f});
            torch(94.0f, 37.0f, {-1.0f, 0.0f}, 15.5f);    // the keep's door
            torch(58.0f, 40.0f, {-1.0f, 0.0f}, 6.5f);     // the core's west side, by the hall
            const auto prop = [&](FortProp kind, float x, float z, float floor, bool planX) {
                if (plan.props.size() >= 48) return;
                const glm::vec2 d = Dir(planX ? 1.0f : 0.0f, planX ? 0.0f : 1.0f);
                plan.props.push_back({kind, P3(x, floor, z), std::abs(d.x) > 0.5f});
            };
            // The barbican: 2 beams and 2 barrels by the spur wall's gap.
            prop(FortProp::Beam, 4.0f, 3.0f, -1.0f, true);
            prop(FortProp::Beam, 4.0f, 4.0f, -1.0f, true);
            prop(FortProp::Barrel, 11.5f, 17.5f, -1.0f, true);
            prop(FortProp::Barrel, 10.5f, 17.5f, -1.0f, true);
            // The outer ward's supply stacks by the lean-tos.
            for (int k = 0; k < 6; ++k) prop(FortProp::Crate, 52.0f + 1.0f * float(k % 3), 9.0f + 1.0f * float(k / 3), 0.0f, true);
            for (int k = 0; k < 5; ++k) prop(FortProp::Barrel, 73.0f + 0.875f * float(k), 7.0f, 0.0f, true);   // behind the cooper's stall
            for (int k = 0; k < 6; ++k) prop(FortProp::Plank, 98.0f, 10.0f + 0.5f * float(k), 0.0f, true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Beam, 98.0f, 14.0f + 0.5f * float(k), 0.0f, true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Ladder, 104.0f, 10.0f + 0.75f * float(k), 0.0f, false);
            prop(FortProp::Cart, 42.0f, 12.0f, 0.0f, true);
            prop(FortProp::HayWagon, 46.0f, 12.0f, 0.0f, true);
            // The core: crates and barrels by the hall, 2 tables in it.
            for (int k = 0; k < 4; ++k) prop(FortProp::Crate, 52.0f + 1.0f * float(k), 33.0f, 4.0f, true);
            for (int k = 0; k < 3; ++k) prop(FortProp::Barrel, 76.0f + 0.875f * float(k), 33.5f, 4.0f, true);
            prop(FortProp::Table, 64.0f, 38.75f, 4.0f, true);
            prop(FortProp::Table, 64.0f, 41.5f, 4.0f, true);
            // Stones for the murder holes (crates of them) in G2's murder room, barrels by G3, crates by the postern.
            for (int k = 0; k < 4; ++k) prop(FortProp::Crate, 16.5f + 1.0f * float(k), 4.0f, 5.0f, true);
            prop(FortProp::Barrel, 80.0f, 26.0f, 4.0f, true);
            prop(FortProp::Barrel, 80.0f, 27.0f, 4.0f, true);
            prop(FortProp::Crate, 108.0f, 22.0f, 0.0f, true);
            prop(FortProp::Crate, 108.0f, 26.0f, 0.0f, true);
            // The keep's upper hall: 2 crates.
            prop(FortProp::Crate, 99.0f, 37.0f, 17.25f, true);
            prop(FortProp::Crate, 99.0f, 43.0f, 17.25f, true);
        }
        mark(FortPart::Rooms);

        // 13. The spawns and the reach check (land.md "Structure bench"): from D1 every ward, the gates' passages, the
        // walks and the sanctum.
        plan.defenderSpawn = P3(64.0f, 4.0f, 40.0f);
        plan.fallbackSpawn = P3(kKeepX - 2.0f, 17.25f, kKeepZ + 2.0f);
        plan.camp = P3(campX, campLevel, 74.0f);
        plan.arrive = P3(-12.0f, -1.0f, 12.0f);
        plan.walkFrom = plan.defenderSpawn;
        for (const glm::vec3 t : {glm::vec3(kKeepX, 12.0f, kKeepZ), glm::vec3(60.0f, 0.0f, 12.0f), glm::vec3(6.0f, -1.0f, 5.0f), glm::vec3(-12.0f, -1.0f, 12.0f),
                                  glm::vec3(campX, campLevel, 74.0f), glm::vec3(19.0f, 5.0f, 4.0f), glm::vec3(19.0f, 8.8f, 4.0f), glm::vec3(47.0f, 4.0f, 36.0f),
                                  glm::vec3(87.0f, 12.8f, 25.0f), glm::vec3(21.0f, 13.0f, 39.5f), glm::vec3(90.0f, 12.0f, 44.5f), glm::vec3(88.0f, 8.0f, 27.0f)})
            plan.walkTargets.push_back(P3(t.x, t.y, t.z));
        // Each block's roof (an unfinished tower has none) and the keep's floors, beside the stair's step that comes up to
        // them: a stair that stops short or opens into a roof leaves them out of reach.
        for (const FortRecord& r : plan.records) {
            if (r.shape != FortShape::Block || (r.trim & FortTrim_Unfinished) != 0) continue;
            const FortStair st = FortStairOf(r);
            const glm::vec2 side(-r.b.y, r.b.x);
            std::vector<float> levels;
            if (r.block == FortBlock::Keep)
                for (float f = r.lo + 5.25f; f < r.hi - 2.5f; f += 6.0f) levels.push_back(f);
            levels.push_back(r.hi);
            for (const float level : levels) {
                const int rank = (int(std::floor((level - r.lo) / 0.25f + 1.0e-3f)) - 1) % 12;
                const int s = ((rank - st.phase) % 12 + 12) % 12;
                const glm::vec2 mid(kTurn[s][0] + kTurn[(s + 1) % 12][0], kTurn[s][1] + kTurn[(s + 1) % 12][1]), d = mid / Length(mid);
                const glm::vec2 p = st.centre + (r.b * d.x + side * d.y) * (st.radius + 0.5f);
                plan.walkTargets.push_back(glm::vec3(p.x, level, p.y));
            }
        }
        // 13. The siege checks' data (castle-siege.md "Static checks first (the structure bench)"): what shuts, the wards,
        // the attacker routes the bench can walk (R1 the gates, R2 the old gate, R3 the climb, R4 the mine, R5 the tunnel;
        // R6's chute needs the Updraft, no walk) and the defence points.
        {
            const auto wbox = [&](float x0, float z0, float x1, float z1, float y0, float y1) {
                const glm::vec3 a = P3(x0, y0, z0), b = P3(x1, y1, z1);
                return FortBox{glm::min(a, b), glm::max(a, b)};
            };
            // A spell stair (Rising Spire's) down and out from (x, z) at height y along (dx, dz), 1 step of 0.25 m a 0.25 m.
            const auto stair = [&](float x, float z, float y, float dx, float dz, float half) {
                std::vector<FortBox> out;
                for (int k = 0; k < 48; ++k) {
                    const float a = 0.25f * float(k), b = 0.25f * float(k + 1);
                    const float x0 = x + dx * a - std::abs(dz) * half, x1 = x + dx * b + std::abs(dz) * half;
                    const float z0 = z + dz * a - std::abs(dx) * half, z1 = z + dz * b + std::abs(dx) * half;
                    out.push_back(wbox(std::min(x0, x1), std::min(z0, z1), std::max(x0, x1), std::max(z0, z1), y - b - 40.0f, y - a));
                }
                return out;
            };
            plan.closed = {wbox(-1.25f, 10.0f, 1.25f, 14.0f, -1.0f, 3.0f), wbox(14.75f, 2.75f, 15.25f, 7.25f, 0.0f, 4.5f),
                           wbox(20.75f, 2.75f, 21.25f, 7.25f, 0.0f, 4.5f), wbox(84.75f, 23.25f, 85.25f, 26.75f, 4.0f, 7.5f),
                           wbox(110.75f, 23.5f, 113.25f, 24.5f, 0.0f, 2.25f)};
            const glm::vec3 sanctum = P3(kKeepX, 12.0f, kKeepZ), ward = P3(60.0f, 0.0f, 12.0f);
            plan.wards = {ward, P3(6.0f, -1.0f, 5.0f), P3(47.0f, 4.0f, 36.0f), sanctum};
            // The land on every side: the north slope, past the road's west leg, under the Horn, the summit south and east of
            // the Anvil, the east hill.
            for (const glm::vec2 o : {glm::vec2(56.0f, -14.0f), glm::vec2(-18.0f, 36.0f), glm::vec2(20.0f, 62.0f), glm::vec2(92.0f, 56.0f), glm::vec2(92.0f, 66.0f), glm::vec2(100.0f, 60.0f),
                                      glm::vec2(122.0f, 34.0f), glm::vec2(126.0f, 8.0f)})
                plan.outside.push_back(P3(o.x, 0.0f, o.y));
            plan.routes.push_back({"R1 gates", {}, {}, plan.camp, sanctum});
            plan.routes.push_back({"R2 old gate", {wbox(66.75f, -2.25f, 69.25f, 0.5f, 0.0f, 3.5f)}, stair(68.0f, -2.25f, 0.0f, 0.0f, -1.0f, 1.25f),
                                   P3(68.0f, -3.0f, -5.375f), ward});
            {
                // The climb starts on its stair 4 m out over the scarp's top (a spire's stair from the land below).
                const int k = 16;
                plan.routes.push_back({"R3 climb", {}, stair(113.25f, 9.0f, kWalk, 1.0f, 0.0f, 0.75f), P3(113.375f + 0.25f * float(k), kWalk - 0.25f * float(k), 9.0f),
                                       P3(100.0f, 0.0f, 12.0f)});
            }
            {
                std::vector<FortBox> ramp;
                for (int k = 0; k < 16; ++k) ramp.push_back(wbox(39.0f, 1.5f + 0.25f * float(k), 41.0f, 1.75f + 0.25f * float(k), -4.5f, -4.0f + 0.25f * float(k + 1)));
                plan.routes.push_back({"R4 mine", {wbox(39.25f, -9.0f, 40.75f, -2.5f, -4.0f, -1.75f), wbox(39.0f, -2.5f, 41.0f, 1.5f, -4.0f, 12.0f), wbox(39.0f, 1.5f, 41.0f, 5.75f, -4.0f, 3.0f)}, ramp,
                                       P3(40.0f, -4.0f, -6.0f), P3(40.0f, 0.0f, 8.0f)});
            }
            {
                const glm::vec3 mouth = plan.tunnelMouth;
                const glm::vec2 o = glm::vec2(mouth.x, mouth.z) - plan.frameOrigin;
                const float mz = Dot(o, S), foot = mouth.y - H0;
                plan.routes.push_back({"R5 tunnel", {wbox(91.5f, mz - 1.5f, 92.5f, mz, foot, foot + 2.25f)}, {}, plan.cleftTop, sanctum});
            }
            // R6b the slop drain (castle-interiors.md "The kitchen"): an attacker lifted up the chute stands on a ledge at
            // the duct's level, carves the duct out to a passage and comes into the kitchen; the barred door ends it there.
            plan.routes.push_back({"R6b slop drain", {wbox(60.5f, 45.25f, 63.75f, 46.25f, 0.5f, 2.5f), wbox(62.75f, 43.25f, 63.75f, 46.25f, 0.5f, 2.5f)},
                                   {wbox(59.5f, 45.5f, 60.5f, 46.5f, 0.25f, 0.5f)}, P3(60.0f, 0.5f, 46.0f), P3(63.0f, 0.5f, 40.5f)});
            // The times of "Defender routes"; G2's winch room (12 s there), the barbican's walk (10 s) and the postern (8 s) take
            // this layout's walk: the core reaches the barbican over the Horn walkway, the outer ward by G3's ramp.
            plan.defences = {{"G2's winch room", P3(19.0f, kWalk, 4.0f), 16.0f}, {"the barbican's walk", P3(7.0f, kWalk, 0.25f), 17.0f},
                             {"G3's murder room", P3(88.5f, 8.0f, 24.0f), 5.0f}, {"the north walk at T2", P3(60.0f, kWalk, 0.25f), 13.0f},
                             {"the postern", P3(110.0f, 0.0f, 24.0f), 10.0f}, {"the sanctum", sanctum, 9.0f}};
        }
        // 14. The rooms (castle-interiors.md "Data"): each room's air, a camera's eye and the point it looks at, its floor.
        {
            const auto room = [&](const char* name, glm::vec3 lo, glm::vec3 hi, glm::vec3 eye, glm::vec3 look) {
                const glm::vec3 a = P3(lo.x, lo.y, lo.z), b = P3(hi.x, hi.y, hi.z);
                plan.rooms.push_back({name, FortBox{glm::min(a, b), glm::max(a, b)}, P3(eye.x, eye.y, eye.z), P3(look.x, look.y, look.z), Y(lo.y)});
            };
            room("hall", {58.75f, 4.0f, 36.75f}, {69.25f, 12.0f, 43.25f}, {61.75f, 9.25f, 42.75f}, {68.5f, 7.0f, 39.5f});
            room("market", {56.0f, 0.0f, 8.0f}, {80.0f, 6.0f, 21.0f}, {78.75f, 5.0f, 12.0f}, {62.0f, 0.5f, 17.0f});
            room("chapel", {74.75f, 4.0f, 38.75f}, {79.25f, 9.0f, 42.25f}, {75.0f, 6.0f, 42.0f}, {79.0f, 5.0f, 40.0f});
            room("sanctum", {97.0f, 12.0f, 35.0f}, {107.0f, 17.0f, 45.0f}, {98.0f, 14.75f, 44.0f}, {104.5f, 12.5f, 36.5f});
            room("kitchen", {58.75f, 0.5f, 36.75f}, {69.25f, 3.0f, 43.25f}, {63.5f, 2.375f, 37.375f}, {65.5f, 1.0f, 43.0f});
            room("jail", {97.5f, 7.0f, 35.5f}, {106.5f, 9.5f, 41.75f}, {106.0f, 8.75f, 40.5f}, {99.0f, 7.75f, 37.0f});
            room("armory", {83.0f, 0.0f, 1.5f}, {95.0f, 4.75f, 5.5f}, {94.25f, 2.5f, 5.0f}, {85.0f, 1.0f, 2.5f});
            room("guard-hall", {97.0f, 17.25f, 35.0f}, {107.0f, 22.75f, 45.0f}, {98.0f, 19.5f, 44.25f}, {103.0f, 17.75f, 37.0f});
            room("bedchamber", {96.0f, 23.25f, 34.0f}, {102.0f, 28.75f, 46.0f}, {101.5f, 25.5f, 45.5f}, {97.75f, 24.0f, 35.5f});
            room("queen", {102.25f, 23.25f, 34.0f}, {108.0f, 28.75f, 46.0f}, {102.75f, 25.5f, 41.5f}, {106.5f, 24.0f, 35.0f});
            room("solar", {96.0f, 29.25f, 34.0f}, {108.0f, 33.5f, 46.0f}, {99.0f, 31.75f, 45.5f}, {102.0f, 30.25f, 34.5f});
            room("tower-alchemy", {37.75f, 4.0f, 33.75f}, {44.25f, 8.15f, 40.25f}, {39.5f, 6.0f, 39.5f}, {43.5f, 4.75f, 35.0f});
            room("tower-library", {37.75f, 8.4f, 33.75f}, {44.25f, 12.55f, 40.25f}, {39.75f, 10.75f, 39.5f}, {43.5f, 9.25f, 35.5f});
            room("tower-study", {37.75f, 12.8f, 33.75f}, {44.25f, 16.7f, 40.25f}, {39.75f, 14.75f, 39.5f}, {42.5f, 14.0f, 35.5f});
            room("tower-deck", {36.5f, 17.2f, 32.5f}, {45.5f, 21.75f, 41.5f}, {38.5f, 19.25f, 39.25f}, {43.0f, 17.75f, 35.5f});
            // The readable notes (castle-interiors.md "Readable notes") whose room exists.
            const auto readable = [&](const char* id, const char* in, glm::vec3 at) {
                if (FindFortRoom(plan, in) != nullptr) plan.readables.push_back({id, P3(at.x, at.y, at.z)});
            };
            readable("kitchen_list", "kitchen", {65.5f, 0.5f, 42.75f});
            readable("ysolde_journal", "tower-study", {43.5f, 12.8f, 39.0f});
            readable("king_letter", "bedchamber", {100.5f, 23.25f, 35.0f});
            readable("armory_tally", "armory", {88.0f, 0.0f, 4.5f});
            readable("market_board", "market", {65.75f, 0.0f, 18.25f});
        }
        return plan;
    }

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
        }
        return "?";
    }

    uint64_t FortPlanHash(const FortPlan& plan) { return FortPlanHashAt(plan, kFortStampRevision); }

    uint64_t FortPlanHashAt(const FortPlan& plan, uint32_t stampRevision) {
        uint64_t h = Mix(plan.placed ? 0x666f7274ull : 0ull);
        const auto put = [&](uint64_t v) { h = Mix(h ^ v) + 0x9e3779b97f4a7c15ull; };
        const auto putf = [&](float f) { put(std::bit_cast<uint32_t>(f)); };
        for (const FortRecord& r : plan.records) {
            put(uint64_t(r.shape) | uint64_t(r.block) << 8 | uint64_t(r.id) << 16);
            for (const float f : {r.a.x, r.a.y, r.b.x, r.b.y, r.lo, r.hi, r.half, r.gapLo, r.gapHi, r.walkLeft, r.walkRight, r.walkLeftU, r.walkRightU,
                                  r.clearAt, r.flatA, r.flatB, r.height, r.grateTo, r.bulkheadAt})
                putf(f);
            if (r.shape == FortShape::Block)
                for (const float f : {r.walkLeftV, r.walkRightV, r.walkLeftDir.x, r.walkLeftDir.y, r.walkRightDir.x, r.walkRightDir.y}) putf(f);
            put(uint64_t(r.caps) | uint64_t(r.trim) << 8 | uint64_t(r.roof) << 16 | uint64_t(r.building) << 24 | uint64_t(r.text) << 32);
            for (const float f : {r.length, r.out.x, r.out.y, r.patchLo, r.patchHi}) putf(f);
            if (IsTerrain(r)) {
                put(uint64_t(r.corners) | uint64_t(r.fill) << 8 | uint64_t(r.cover) << 16);
                for (int i = 0; i < int(r.corners); ++i)
                    for (const float f : {r.points[size_t(i)].x, r.points[size_t(i)].y, r.points[size_t(i)].z}) putf(f);
            }
            put(uint64_t(uint32_t(r.min.x)) | uint64_t(uint32_t(r.min.y)) << 32);
            put(uint64_t(uint32_t(r.min.z)) | uint64_t(uint32_t(r.max.x)) << 32);
            put(uint64_t(uint32_t(r.max.y)) | uint64_t(uint32_t(r.max.z)) << 32);
        }
        put(stampRevision);
        for (const std::string& t : plan.texts) {
            put(t.size());
            for (const char c : t) put(uint64_t(uint8_t(c)));
        }
        for (const float f : {plan.guardLever.x, plan.guardLever.y, plan.guardLever.z}) putf(f);
        for (const FortGate& g : plan.gates)
            for (const float f : {g.a.x, g.a.y, g.a.z, g.b.x, g.b.y, g.b.z, g.height, g.lever.x, g.lever.y, g.lever.z}) putf(f);
        for (const FortLight& l : plan.lights)
            for (const float f : {l.at.x, l.at.y, l.at.z, l.color.x, l.color.y, l.color.z, l.intensity, l.radius}) putf(f);
        for (const FortPropSpot& o : plan.props) {
            put(uint64_t(o.kind) | uint64_t(o.alongX) << 8);
            for (const float f : {o.at.x, o.at.y, o.at.z}) putf(f);
        }
        return h;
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
        const glm::ivec3 c0 = coord * kChunkSize, c1 = c0 + kChunkSize;
        const auto set = [&](int x, int y, int z, uint8_t id) { chunk.ids[Chunk::VoxelIndex(x - c0.x, y - c0.y, z - c0.z)] = id; };
        // Each record stands on the ground the terrain records before it left (they come first in the plan).
        float ground[kChunkSize * kChunkSize];
        std::copy(natural, natural + kChunkSize * kChunkSize, ground);
        for (const FortRecord& r : plan.records) {
            const glm::ivec3 lo = glm::max(r.min, c0), hi = glm::min(r.max, c1);
            if (lo.x >= hi.x || lo.z >= hi.z) continue;
            if (lo.y >= hi.y) {
                ShapeFortGround(r, vs, c0.x, c0.z, ground);
                continue;
            }
            switch (r.shape) {
            case FortShape::Crag:
            case FortShape::Road:
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                        float d = 0.0f, top = 0.0f;
                        const float S = TerrainSurface(r, glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs), g, d, top);
                        if (d > 0.0f && std::abs(S - g) < 0.5f * vs) continue;   // past its faces
                        const bool road = r.shape == FortShape::Road;
                        // A road's kerb: 0.5 m over its bed's edge where the bed stands on fill; none across its ends (the
                        // drawbridge's deck, the camp's pad), or it stands in the way as a lip a player cannot step over.
                        const auto nearEnd = [&](const glm::vec3& e) {
                            const glm::vec2 q = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - glm::vec2(e.x, e.y);
                            const float reach = r.half + 2.5f;   // the end's cap and the sides the deck or the pad meets
                            return Dot(q, q) < reach * reach;
                        };
                        const bool kerb = road && d > -0.5f && d <= 0.0f && S > g + 0.25f && !nearEnd(r.points[0]) &&
                                          !nearEnd(r.points[size_t(r.corners) - 1]);
                        const float bottom = std::min(g, S) - (d <= 0.0f || S < g ? 1.0f : 0.0f);
                        const int y0 = std::max(lo.y, int(std::floor(bottom / vs))), y1 = std::min(hi.y, int(std::ceil((std::max(g, S) + (kerb ? 0.5f : 0.25f)) / vs)));
                        for (int y = y0; y < y1; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            if (ym >= S) {
                                set(x, y, z, kerb && ym < S + 0.5f ? r.id : 0);
                                continue;
                            }
                            const float depth = S - ym;
                            uint8_t id = r.fill;
                            if (d <= 0.0f && depth < 0.25f && r.cover != 0) id = r.cover;
                            else if (!road && d > -1.0f) id = r.id;   // the faces and the rim
                            set(x, y, z, id);
                        }
                    }
                ShapeFortGround(r, vs, c0.x, c0.z, ground);
                break;

            case FortShape::Box:
                for (int z = lo.z; z < hi.z; ++z)
                    for (int y = lo.y; y < hi.y; ++y)
                        for (int x = lo.x; x < hi.x; ++x) set(x, y, z, r.id);
                break;

            case FortShape::Carve: {
                if (size_t(r.text) >= plan.texts.size()) break;
                const std::string& text = plan.texts[r.text];
                // The record decides its own 1-voxel layer; its bounds only limit the loop. A floor's layer is the row
                // under `hi`, a wall's the voxels whose centres lie within 1 voxel on the right of `b`, (b.y, -b.x).
                const bool floor = r.out.x != 0.0f || r.out.y != 0.0f;
                const int floorRow = int(std::round(r.hi / vs)) - 1;
                const glm::vec2 depth(r.b.y, -r.b.x);
                for (int z = lo.z; z < hi.z; ++z)
                    for (int y = lo.y; y < hi.y; ++y)
                        for (int x = lo.x; x < hi.x; ++x) {
                            if (floor && y != floorRow) continue;
                            const glm::vec2 q = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                            if (!floor) {
                                const float d = Dot(q, depth);
                                if (d < 0.0f || d >= vs) continue;
                            }
                            const int column = int(std::floor(Dot(q, r.b) / vs));
                            const int row = int(std::floor(floor ? Dot(q, r.out) / vs : (r.hi - (float(y) + 0.5f) * vs) / vs));
                            if (column < 0 || size_t(column / kFortGlyphAdvance) >= text.size()) continue;
                            if (FortGlyph(text[size_t(column / kFortGlyphAdvance)], column % kFortGlyphAdvance, row)) set(x, y, z, r.id);
                        }
                break;
            }

            case FortShape::Trench:
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                        if (int(std::floor((g + kClearOverGround) / vs)) <= lo.y || int(std::floor(r.lo / vs)) >= hi.y) continue;
                        const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                        float off = 0.0f;
                        if (!LandSiteOutsideCurtain(plan.site, p.x - plan.origin.x, p.y - plan.origin.y, off) || off < 4.0f || off > 10.0f) continue;
                        const float bottom = r.lo + std::max(0.0f, std::abs(off - 7.0f) - 1.5f);
                        if (g <= bottom + 0.25f) continue;
                        const int y0 = std::max(lo.y, int(std::floor(bottom / vs))), y1 = std::min(hi.y, int(std::floor((g + kClearOverGround) / vs)));
                        for (int y = y0; y < y1; ++y) set(x, y, z, 0);
                    }
                break;

            case FortShape::Wall: {
                const float len = Length(r.b - r.a);
                const glm::vec2 d = (r.b - r.a) / len;
                glm::vec2 n(d.y, -d.x);
                if (r.out.x != 0.0f || r.out.y != 0.0f) {
                    if (Dot(n, r.out) < 0.0f) n = -n;   // outward, the side the plan names
                } else if (Dot(n, (r.a + r.b) * 0.5f - plan.keep) < 0.0f) {
                    n = -n;   // outward, away from the keep
                }
                const int buttresses = len > 10.0f ? int(std::floor(len / 7.0f)) : 0;
                const float spacing = len / float(buttresses + 1);
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                        const float t = Dot(p - r.a, d), s = Dot(p - r.a, n);
                        if (t < -r.half || t > len + r.half || (t >= r.gapLo && t <= r.gapHi)) continue;
                        if (s < -r.half || s > r.half + kBatterMax + 1.25f) continue;
                        const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                        const float batterTop = g + kWallBatter;
                        const int k = int(std::floor(t / spacing + 0.5f));
                        const float tb = float(k) * spacing;
                        const bool buttress = k >= 1 && k <= buttresses && std::abs(t - tb) <= 0.75f &&
                                               !(r.gapHi >= r.gapLo && tb > r.gapLo - 3.0f && tb < r.gapHi + 3.0f) && std::abs(tb - r.clearAt) > 3.0f;
                        const float walk = FortWalk(r, t);
                        const int y0 = std::max(lo.y, int(std::floor((g - kFoundation) / vs)));
                        const bool hoard = (r.trim & FortTrim_Hoarding) != 0;
                        const float beat = t + 50.0f - 2.0f * std::floor((t + 50.0f) / 2.0f);
                        for (int y = y0; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            // The hoarding: putlog beams through the holes, a plank floor level with the walk (a drop slot
                            // by the face every 2 m), an outer plank wall with slits, posts on the parapet and a pent roof
                            // of planks falling 0.6 per metre outward.
                            if (hoard && s > r.half - 0.5f && ym >= walk - 0.5f) {
                                const float out = s - r.half, roofY = walk + 2.6f - std::max(0.0f, out) * 0.6f;
                                uint8_t id = 255;
                                if (out > 1.75f) id = 255;
                                else if (ym >= roofY - 0.25f && ym < roofY) id = m.planks;
                                else if (out <= 0.0f) {
                                    if (ym >= walk + kParapet && ym < roofY && beat < 0.25f) id = m.wood;   // posts
                                } else if (out <= 1.5f) {
                                    if (ym < walk - 0.25f) id = beat >= 1.0f && beat < 1.25f ? m.wood : 255;
                                    else if (ym < walk) id = out <= 0.375f && beat < 0.5f ? 0 : m.planks;
                                    else if (out > 1.25f && ym < walk + 1.75f)
                                        id = beat >= 0.9f && beat < 1.0f && ym >= walk + 0.5f && ym < walk + 1.5f ? 0 : m.planks;
                                    else if (ym < roofY - 0.25f) id = 0;
                                }
                                if (id != 255) {
                                    set(x, y, z, id);
                                    continue;
                                }
                                if (out > 0.0f) continue;
                            }
                            if (ym < walk) {
                                const float flare = Batter(ym, batterTop);
                                // Courses a voxel proud: the plinth over the batter, a string course every 3 m, the walk's.
                                const float overBatter = ym - batterTop;
                                const bool band = ym >= walk - 0.25f || (overBatter >= 0.0f && overBatter - 3.0f * std::floor(overBatter / 3.0f) < 0.25f);
                                float outer = r.half + std::max(flare, band ? 0.125f : 0.0f);
                                if (buttress && ym < walk - 2.0f) {
                                    const float depth = ym < batterTop ? 1.0f + flare : std::max(0.25f, 1.0f - 0.25f * std::floor((ym - batterTop) / 2.0f));
                                    outer = std::max(outer, r.half + depth);
                                }
                                // Stone corbels under the hoarding's putlog beams: 2 steps out under each beam.
                                if (hoard && s > outer && beat >= 1.0f && beat < 1.25f && ym >= walk - 1.0f && ym < walk - 0.5f &&
                                    s - r.half <= (ym < walk - 0.75f ? 0.25f : 0.5f)) {
                                    set(x, y, z, m.ashlar);
                                    continue;
                                }
                                // Ivy on the old faces: in strands up from the foot of the face, each to its own height.
                                if ((r.trim & FortTrim_Ivy) != 0 && !buttress && ym >= batterTop && s > outer && s <= outer + vs && (t < r.patchLo - 1.0f || t > r.patchHi + 1.0f)) {
                                    const int strand = int(std::floor((t + 50.0f) * 1.5f));
                                    const float reach = batterTop + 1.0f + 5.0f * Ragged(strand, 17);
                                    if (Ragged(strand, 29) < 0.55f && ym < reach && Ragged(int(std::floor((t + 50.0f) * 4.0f)), int(std::floor(ym * 4.0f))) < 0.8f)
                                        set(x, y, z, m.leaves);
                                    continue;
                                }
                                if (s > outer) continue;
                                // Putlog holes (0.25 m square, every 2 m) just under the curtain's walk, for hoardings and
                                // scaffolds.
                                const float beat = t + 50.0f - 2.0f * std::floor((t + 50.0f) / 2.0f);
                                if (r.half > 1.2f && s > r.half - 0.25f && s <= r.half && ym >= walk - 0.5f && ym < walk - 0.25f && beat >= 1.0f &&
                                    beat < 1.25f) {
                                    set(x, y, z, 0);
                                    continue;
                                }
                                uint8_t id = m.rubbleCore;
                                // The repair patch: brick in the outer face, its lower edge ragged.
                                if (t >= r.patchLo && t <= r.patchHi && s > r.half - 0.75f && s <= r.half &&
                                    ym >= walk - 4.5f + 1.5f * Ragged(int(std::floor(t * 2.0f)), 3)) {
                                    set(x, y, z, m.brick);
                                    continue;
                                }
                                if (band && s > r.half && ym >= batterTop)
                                    id = m.graniteQuoin;   // the proud courses in a darker dressed stone
                                else if (ym < batterTop || s > r.half)
                                    id = Damp(n.x * kShadeX + n.y * kShadeZ, outer - s, ym - g, int(std::floor(t * 2.0f))) ? m.graniteDamp : m.granite;
                                else if (s > r.half - 0.25f || s < -r.half + 0.25f)
                                    id = Tone(m, t, ym);   // the faces: coursed blocks of 3 tones
                                else if (s > r.half - 0.75f || s < -r.half + 0.75f || ym >= walk - 0.5f)
                                    id = m.ashlar;
                                set(x, y, z, id);
                            } else if (s >= r.half - 0.5f && s <= r.half && (ym < walk + kParapet || (ym < walk + kParapet + kMerlon && Merlon(t + 50.0f)))) {
                                // An arrow slit (one voxel wide) through every second merlon.
                                const float along = t + 50.0f, merlon = std::floor(along / 2.75f);
                                const bool slit = int(merlon) % 2 == 0 && std::abs(along - (merlon * 2.75f + 1.0f)) < 0.07f && ym >= walk + 0.5f &&
                                                  ym < walk + kParapet + kMerlon - 0.25f;
                                // A doorway through the parapet onto the hoarding every 4 m.
                                const float door = t + 50.0f - 4.0f * std::floor((t + 50.0f) / 4.0f);
                                const bool doorway = (hoard && door >= 1.75f && door < 2.5f && ym < walk + 2.0f) || (t >= r.patchLo + 0.5f && t <= r.patchHi - 0.5f);
                                set(x, y, z, slit || doorway ? 0 : m.ashlar);
                            }
                        }
                    }
                break;
            }

            case FortShape::Vault: {
                const float centre = r.id == 0 ? (r.a.y + r.b.y) * 0.5f : (r.a.x + r.b.x) * 0.5f;
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                        if (p.x < r.a.x || p.x >= r.b.x || p.y < r.a.y || p.y >= r.b.y) continue;
                        const float lateral = (r.id == 0 ? p.y : p.x) - centre;
                        for (int y = lo.y; y < hi.y; ++y) {
                            const float rise = (float(y) + 0.5f) * vs - r.lo;
                            if (rise >= 0.0f && lateral * lateral + rise * rise < r.half * r.half) set(x, y, z, 0);
                        }
                    }
                break;
            }

            case FortShape::Tunnel: {
                const float len = Length(r.b - r.a);
                const glm::vec2 d = (r.b - r.a) / len, n(-d.y, d.x);
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                        const float t = Dot(p - r.a, d), s = Dot(p - r.a, n);
                        if (t < 0.0f || t > len || std::abs(s) > r.half + 0.25f) continue;
                        const float floorY = r.lo + (r.hi - r.lo) * t / len;
                        const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                        const bool capA = (r.caps & 1) != 0 && t < 0.25f, capB = (r.caps & 2) != 0 && t > len - 0.25f;
                        for (int y = lo.y; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            if (ym >= floorY + r.height + 0.25f) continue;
                            if (ym < floorY - 0.25f) {
                                if (ym >= g - 0.25f) set(x, y, z, m.ashlar);   // a footing where the ground lies lower
                                continue;
                            }
                            uint8_t id = t < 2.0f * r.grateTo ? m.granite : m.ashlar;   // the lining; a granite frame at the mouth
                            if (std::abs(s) < r.half && ym >= floorY && ym < floorY + r.height) {
                                id = 0;
                                if (t < r.grateTo && s + 50.0f - 0.25f * std::floor((s + 50.0f) / 0.25f) < 0.125f) id = m.iron;
                                else if (r.bulkheadAt >= 0.0f && t >= r.bulkheadAt && t < r.bulkheadAt + 0.25f) id = m.oakIron;
                                else if (capB || (capA && !(std::abs(s) < 0.5f && ym < floorY + 1.0f))) id = m.ashlar;
                            }
                            set(x, y, z, id);
                        }
                    }
                break;
            }

            case FortShape::Spiral: {
                // A 0.25 m lining round the shaft.
                const float lining = (r.half + 0.25f) * (r.half + 0.25f);
                const int phase = FortStairOf(r).phase;
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 q = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                        const float r2 = Dot(q, q);
                        if (r2 >= lining) continue;
                        const bool shaft = r2 < r.half * r.half, newel = r2 < 0.04f;
                        const float base = shaft && !newel ? 0.25f * float((Sector(q) + phase) % 12 + 1) : 0.0f;
                        for (int y = lo.y; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs, rel = ym - r.lo;
                            if (rel < -0.25f || ym >= r.hi + 2.25f) continue;
                            if (!shaft) {
                                if (rel >= r.height && ym < r.hi) set(x, y, z, m.ashlar);   // the shaft's lining above the room
                                continue;
                            }
                            if (rel < 0.0f) set(x, y, z, m.ashlar);
                            else if (ym < r.hi && (newel || Step(rel, base))) set(x, y, z, m.ashlar);
                            else set(x, y, z, 0);
                        }
                    }
                break;
            }

            case FortShape::Roof: {
                const glm::vec2 o = r.b, side(-o.y, o.x);
                const float shell = (std::ceil(r.height) + 1.0f) * vs;   // worldgen.md C5: rise per voxel of run, plus one
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 q = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                        const float u = Dot(q, o), v = Dot(q, side), au = std::abs(u), av = std::abs(v);
                        float d = 0.0f;
                        bool rafter = false, tie = false, king = false, gableEnd = false;
                        if (r.roof == FortRoof::Gable) {
                            if (au > r.length + 0.25f) continue;
                            d = av;
                            const float beat = u + 50.0f - std::floor(u + 50.0f);
                            rafter = beat < 0.25f || d < 0.125f;
                            tie = u + 50.0f - 2.0f * std::floor((u + 50.0f) / 2.0f) < 0.25f;
                            king = tie && d < 0.125f;
                            gableEnd = au >= r.length - 0.25f && au <= r.length;
                        } else {
                            const bool square = r.block == FortBlock::Keep;
                            d = square || u <= 0.0f ? std::max(au, av) : std::max(std::max(u, av), (u + av) * 0.70710678f);
                            if (r.block == FortBlock::MageTower) d = std::max(std::max(au, av), (au + av) * 0.70710678f);   // an octagon
                            for (int k = 0; k < 12 && !rafter; ++k) {
                                const glm::vec2 dir(kTurn[k][0], kTurn[k][1]);
                                rafter = Dot(dir, q) > 0.0f && std::abs(Cross(dir, q)) < 0.125f;
                            }
                            tie = au < 0.125f || av < 0.125f;
                            king = Dot(q, q) < 0.0625f;
                        }
                        if (d > r.half) continue;
                        const float surface = r.lo + r.height * (r.half - d);
                        for (int y = lo.y; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            if (ym >= surface || ym < r.lo) continue;
                            if (ym >= surface - shell) set(x, y, z, r.id);
                            else if (gableEnd) set(x, y, z, m.ashlar);
                            else if (ym >= surface - shell - 0.25f && rafter) set(x, y, z, m.wood);
                            else if (ym < r.lo + 0.25f && tie && d < r.half - 0.25f) set(x, y, z, m.wood);
                            else if (king) set(x, y, z, m.wood);
                        }
                    }
                break;
            }

            case FortShape::Beam: {
                const float len = Length(r.b - r.a);
                const glm::vec2 d = (r.b - r.a) / len, n(-d.y, d.x);
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 p = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                        const float t = Dot(p, d), s = Dot(p, n);
                        if (t < 0.0f || t > len || std::abs(s) > r.half) continue;
                        const float up = r.height * t / len;   // a sloped beam rises `height` from a to b
                        for (int y = lo.y; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            if (ym >= r.lo + up && ym < r.hi + up) set(x, y, z, r.id);
                        }
                    }
                break;
            }

            case FortShape::LeanTo: {
                const float len = Length(r.b - r.a);
                const glm::vec2 d = (r.b - r.a) / len, in = r.out;
                const float depth = r.half;
                const bool granary = r.building == FortBuilding::Granary;
                const bool hearth = r.building == FortBuilding::Forge || r.building == FortBuilding::Kitchen || r.building == FortBuilding::Armory;
                const bool earth = r.building == FortBuilding::Stables || r.building == FortBuilding::Forge || r.building == FortBuilding::Kitchen;
                const float floorTop = r.lo + (granary ? 0.75f : 0.0f);
                const int storeys = int(r.height);
                const float shell = 2.0f * vs;   // 1 in 2: worldgen.md C5
                const int doorBay = int(std::floor(len / 4.0f));
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 p = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                        const float t = Dot(p, d), w = Dot(p, in);
                        if (t < -0.25f || t > len + 0.25f || w < -0.25f || w > depth + 0.5f) continue;
                        const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                        const float roofY = r.hi - 0.5f * std::max(0.0f, w);
                        const bool inside = t >= 0.0f && t <= len && w >= 0.0f && w <= depth;
                        const bool front = w >= depth - 0.25f, end = t < 0.25f || t > len - 0.25f;
                        const int bay = int(std::floor(t / 2.0f));
                        const float inBay = t - 2.0f * float(bay);
                        const bool post = inBay < 0.25f || t > len - 0.25f || w < 0.25f;
                        const bool chimney = hearth && std::abs(t - 1.0f) < 0.375f && std::abs(w - 0.75f) < 0.375f;
                        const bool flue = hearth && std::abs(t - 1.0f) < 0.125f && std::abs(w - 0.75f) < 0.125f;
                        const bool fire = hearth && std::abs(t - 1.0f) < 0.75f && w < 1.5f;
                        const bool stair = storeys > 1 && t > len - 4.25f && t < len - 0.25f && w >= 0.25f && w < 1.25f;
                        const bool staddle = granary && std::abs(inBay - 1.0f) < 0.25f && (std::abs(w - 0.5f) < 0.25f || std::abs(w - (depth - 0.5f)) < 0.25f);
                        const float top = chimney ? roofY + 1.5f : roofY;
                        const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo) - 0.5f) / vs)));
                        for (int y = y0; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            if (ym >= top) break;
                            if (chimney && ym >= floorTop) {
                                set(x, y, z, flue && ym >= floorTop + 1.0f ? 0 : m.brick);
                                continue;
                            }
                            if (ym >= roofY - shell) {
                                set(x, y, z, r.id);   // the roof, overhanging 0.25 m at the ends and 0.5 m at the front
                                continue;
                            }
                            // The front's frame stands a voxel proud of its infill: posts, the sill, the storey plates, the braces
                            // and the joists' ends.
                            if (w > depth && w <= depth + vs && t >= 0.0f && t <= len && ym >= floorTop && ym < roofY - shell) {
                                const float rel = ym - floorTop, storeyRel = rel - 3.0f * std::floor(rel / 3.0f);
                                const bool brace = (bay == 0 || t > len - 2.0f) && std::abs((t > len - 2.0f ? len - t : t) - storeyRel * 0.6667f) < 0.15f;
                                const bool joistEnd = storeys > 1 && rel >= 2.75f && rel < 3.0f && t + 50.0f - std::floor(t + 50.0f) < 0.25f;
                                const bool door = bay == doorBay && inBay >= 0.25f && inBay < 1.75f && rel < 2.25f;
                                if (!door && (inBay < 0.25f || t > len - 0.25f || rel < 0.25f || storeyRel >= 2.75f || brace || joistEnd)) set(x, y, z, m.wood);
                                continue;
                            }
                            if (!inside) continue;
                            if (ym >= roofY - shell - 0.25f && t + 50.0f - std::floor(t + 50.0f) < 0.25f) {
                                set(x, y, z, m.wood);   // rafters every metre
                                continue;
                            }
                            if (ym < floorTop) {
                                if (granary) {
                                    if (ym >= g - 0.5f && staddle) set(x, y, z, m.ashlar);
                                    else if (ym >= floorTop - 0.25f) set(x, y, z, m.planks);
                                    continue;
                                }
                                if (ym < g - 0.5f) continue;
                                const bool rim = front || end;
                                set(x, y, z, ym >= floorTop - 0.25f && !rim ? (earth ? m.dirt : m.planks) : (rim ? m.ashlar : m.rubbleCore));
                                continue;
                            }
                            const float rel = ym - floorTop;
                            if (fire && rel < 0.75f) {
                                set(x, y, z, m.brick);   // the hearth (forge) or the oven (kitchen)
                                continue;
                            }
                            if (stair && rel < 3.25f && rel < (t - (len - 4.25f)) * 0.8125f) {
                                set(x, y, z, m.planks);   // a straight stair along the end wall to the upper floor
                                continue;
                            }
                            if (storeys > 1 && rel >= 3.0f && rel < 3.25f && !stair && !(front || end)) {
                                set(x, y, z, m.planks);   // the upper floor
                                continue;
                            }
                            if (storeys > 1 && rel >= 2.75f && rel < 3.0f && !stair && !(front || end) && t + 50.0f - std::floor(t + 50.0f) < 0.25f) {
                                set(x, y, z, m.wood);   // its joists
                                continue;
                            }
                            if (front || end) {
                                // The frame: posts every bay, the sill, a plate at each storey, a brace in the end bays.
                                const float storeyRel = rel - 3.0f * std::floor(rel / 3.0f);
                                const bool sill = rel < 0.25f, plate = storeyRel >= 2.75f;
                                const bool brace = front && (bay == 0 || t > len - 2.0f) && std::abs((t > len - 2.0f ? len - t : t) - storeyRel * 0.6667f) < 0.15f;
                                const bool framePost = front ? post : (w < 0.25f || w > depth - 0.25f);
                                // Openings: the door in the middle bay, windows in every other bay, on each storey.
                                const bool door = front && bay == doorBay && inBay >= (r.building == FortBuilding::Stables ? 0.25f : 0.5f) &&
                                                  inBay < (r.building == FortBuilding::Stables ? 1.75f : 1.5f) && rel < 2.25f && rel >= 0.25f;
                                const bool window = front && bay != doorBay && bay % 2 == 1 && inBay >= 0.625f && inBay < 1.375f && storeyRel >= 1.25f &&
                                                    storeyRel < 2.0f;
                                if (door || window) set(x, y, z, 0);
                                else if (framePost || sill || plate || brace) set(x, y, z, m.wood);
                                else set(x, y, z, m.wattleDaub);
                                continue;
                            }
                            set(x, y, z, 0);   // inside
                        }
                    }
                break;
            }

            case FortShape::Scaffold: {
                constexpr float kLift = 2.5f;
                const float len = Length(r.b - r.a);
                const glm::vec2 d = (r.b - r.a) / len, n = r.out;
                const float rise0 = r.height;   // the ground flight's rise to the lowest deck (0: the deck lies on the ground; < 0: none)
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 p = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                        const float t = Dot(p, d), s = Dot(p, n);
                        if (t < -0.25f || t > len + 0.25f || s < 0.0f || s > 3.75f) continue;
                        const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                        const float inBay = t + 50.0f - 2.0f * std::floor((t + 50.0f) / 2.0f);
                        const bool atBay = inBay < 0.25f || t > len - 0.25f;
                        const bool innerRow = s >= 1.25f && s < 1.5f, outerRow = s >= 3.5f && s < 3.75f;
                        const bool deckRow = s >= 1.25f && s < 3.75f, lane = s >= 1.75f && s < 2.5f;
                        // A flight's run from its foot: from a's end on even lifts, from b's on odd ones and the ground's.
                        const float runEven = t - 0.5f, runOdd = (len - 0.5f) - t;
                        // Under the top 2.5 m of the flight that comes up to a deck: the deck is open there, no putlog crosses.
                        const auto underFlight = [&](int deckLift) {
                            if (deckLift >= 1) {
                                const float run = (deckLift - 1) % 2 == 0 ? runEven : runOdd;
                                return run >= 0.0f && run < kLift;
                            }
                            return rise0 > 0.0f && runOdd >= 0.0f && runOdd >= rise0 - kLift && runOdd < rise0;
                        };
                        const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo) - 0.25f) / vs)));
                        for (int y = y0; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            if (ym >= r.hi + 1.25f) break;
                            // Standards from the ground to 1 m over the top deck.
                            if ((innerRow || outerRow) && atBay) {
                                if (ym >= g - 0.25f) set(x, y, z, m.wood);
                                continue;
                            }
                            const int lift = int(std::floor((ym - r.lo) / kLift));   // the deck under this height (-1: below the lowest)
                            const float deck = r.lo + kLift * float(lift), rel = ym - deck;
                            const bool topDeck = deck >= r.hi - 0.01f;
                            if (lift < 0) {
                                if (rise0 == 0.0f) {
                                    if (deckRow && ym >= g - 0.25f) set(x, y, z, m.planks);   // the lowest deck stands on the ground
                                    continue;
                                }
                                // The ground flight, solid from the ground up to its step.
                                if (lane && runOdd >= 0.0f && runOdd < rise0 && ym < r.lo - rise0 + (std::floor(runOdd / 0.25f) + 1.0f) * 0.25f) {
                                    set(x, y, z, m.planks);
                                    continue;
                                }
                            }
                            if (topDeck) {
                                if (rel < 0.25f && !(lane && underFlight(lift))) set(x, y, z, m.planks);   // out to the face
                                else if (outerRow && rel >= 1.125f) set(x, y, z, m.wood);                    // the top rail
                                continue;
                            }
                            // The flight from this deck to the next: 0.25 m steps every 0.25 m.
                            const float run = lift % 2 == 0 ? runEven : runOdd;
                            if (lift >= 0 && lane && run >= 0.0f && run < kLift && rel < (std::floor(run / 0.25f) + 1.0f) * 0.25f) {
                                set(x, y, z, m.planks);
                                continue;
                            }
                            // The next deck's ledgers along both rows of standards and its putlogs at each bay.
                            if (rel >= kLift - 0.25f && (lift >= 0 || (lift == -1 && rise0 != 0.0f)) && ((innerRow || outerRow) || (atBay && !underFlight(lift + 1)))) {
                                set(x, y, z, m.wood);
                                continue;
                            }
                            if (lift >= 0 && rel < 0.25f && deckRow && !(lane && underFlight(lift))) set(x, y, z, m.planks);
                        }
                    }
                break;
            }

            case FortShape::Block: {
                const glm::vec2 o = r.b, side(-o.y, o.x);
                if (r.block == FortBlock::MageTower) {
                    // An octagon with a plain shell (no batter: it stands free on the core's floor), granite quoins on its 8
                    // corners, plank floors on joists every storey, an ashlar deck with a parapet 1 m high, the stair in
                    // its shaft, slits on 3 of its diagonal faces, the door at its back and the walk's door on its front.
                    const float R = r.half, inner = R - kMageTowerShell, height = r.hi - r.lo;
                    const FortStair stair = FortStairOf(r);
                    const glm::vec2 shaft(Dot(stair.centre - r.a, o), Dot(stair.centre - r.a, side));
                    const float walk = std::max(r.walkLeft, r.walkRight);
                    for (int z = lo.z; z < hi.z; ++z)
                        for (int x = lo.x; x < hi.x; ++x) {
                            const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                            const float u = Dot(p - r.a, o), v = Dot(p - r.a, side), au = std::abs(u), av = std::abs(v);
                            const float straight = std::max(au, av), diagonal = (au + av) * 0.70710678f;
                            const float dist = std::max(straight, diagonal);
                            if (dist > R) continue;
                            const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                            const glm::vec2 sq = glm::vec2(u, v) - shaft;
                            const float sr2 = Dot(sq, sq);
                            const bool inShaft = sr2 < stair.radius * stair.radius, newel = sr2 < 0.04f;
                            const float stepBase = inShaft && !newel ? 0.25f * float((Sector(sq) + stair.phase) % 12 + 1) : 0.0f;
                            const bool joistColumn = u + 50.0f - std::floor(u + 50.0f) < 0.25f;
                            const bool backDoor = av < 0.5f && u < 0.0f, frontDoor = walk > -1.0e29f && av < 0.5f && u > 0.0f;
                            // A slit on the diagonal faces away from the front's right (the athanor's flue stands there).
                            const bool slitFace = !(u > 0.0f && v > 0.0f) && diagonal > straight;
                            const float slitLateral = std::abs(au - av) * 0.70710678f;
                            const float along = straight >= diagonal ? (au >= av ? v : u) : (au - av) * 0.70710678f;
                            // A corner: where a straight face meets a diagonal one; courses of 0.375 m alternate 0.5 and 0.25 m.
                            const float corner = std::abs(straight - diagonal);
                            const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo - 0.5f) - kFoundation) / vs)));
                            for (int y = y0; y < hi.y; ++y) {
                                const float ym = (float(y) + 0.5f) * vs, rel = ym - r.lo;
                                const bool quoin = corner < (int(std::floor((rel + 50.0f) / 0.375f)) % 2 == 0 ? 0.5f : 0.25f) && dist > R - 0.5f;
                                if (ym >= r.hi) {
                                    if (dist >= R - 0.5f && ym < r.hi + 1.0f) set(x, y, z, quoin ? m.graniteQuoin : m.ashlar);
                                    continue;
                                }
                                if (dist > inner) {
                                    if (rel >= 0.0f && ((backDoor && rel < 2.25f) || (frontDoor && ym >= walk && ym < walk + 2.25f))) {
                                        set(x, y, z, 0);
                                        continue;
                                    }
                                    const float inStorey = rel - kMageTowerStorey * std::floor(rel / kMageTowerStorey);
                                    if (slitFace && rel >= 0.0f && inStorey >= 0.75f && inStorey < 2.25f && ym < r.hi - 0.5f &&
                                        Slit(slitLateral, R - diagonal, kMageTowerShell)) {
                                        set(x, y, z, 0);
                                        continue;
                                    }
                                    uint8_t id = dist > R - 0.25f ? Tone(m, along, ym) : m.ashlar;
                                    if (rel < 0.0f) id = m.granite;
                                    else if (quoin) id = m.graniteQuoin;
                                    set(x, y, z, id);
                                    continue;
                                }
                                uint8_t id = 0;
                                if (inShaft && rel >= 0.0f) id = newel || Step(rel, stepBase) ? m.ashlar : 0;
                                else if (rel < -0.5f) id = m.rubbleCore;
                                else if (rel < 0.0f) id = m.ashlar;
                                else if (ym >= r.hi - 0.5f) id = m.ashlar;   // the deck
                                else {
                                    // The floor over this voxel: planks in its 0.25 m, joists in the 0.25 m under them.
                                    const float above = kMageTowerStorey * std::ceil(rel / kMageTowerStorey) - rel;
                                    if (kMageTowerStorey * std::ceil(rel / kMageTowerStorey) < height - 0.25f) {
                                        if (above <= 0.25f) id = m.planks;
                                        else if (above <= 0.5f && joistColumn) id = m.wood;
                                    }
                                }
                                set(x, y, z, id);
                            }
                        }
                    break;
                }
                const bool isKeep = r.block == FortBlock::Keep;
                const float R = r.half;
                const float first = isKeep ? 5.0f : 3.0f, step = isKeep ? 6.0f : 3.0f;
                const FortStair stair = FortStairOf(r);
                const glm::vec2 shaft(Dot(stair.centre - r.a, o), Dot(stair.centre - r.a, side));
                const float shaftR2 = stair.radius * stair.radius;
                const float towerShell = r.block == FortBlock::GateTower ? 1.0f : 1.5f;
                for (int z = lo.z; z < hi.z; ++z)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                        const float u = Dot(p - r.a, o), v = Dot(p - r.a, side);
                        const float au = std::abs(u), av = std::abs(v);
                        const float square = std::max(au, av);
                        const float dist = isKeep || u <= 0.0f ? square : std::max(std::max(u, av), (u + av) * 0.70710678f);
                        if (dist > R + kBatterMax + 0.25f) continue;
                        const float g = ground[(x - c0.x) + (z - c0.z) * kChunkSize] * vs;
                        // The batter is a skirt at the block's foot: 3 m over the lower of the column's ground and the
                        // floor, so a high ground beside a tower does not raise it up to a wall walk's door.
                        const float batterTop = std::min(g, r.lo) + kBlockBatter;
                        // What depends on the column only: the stair, the corners, the openings' geometry.
                        const glm::vec2 q(u, v), sq = q - shaft;
                        const float sr2 = Dot(sq, sq);
                        const bool inShaft = sr2 < shaftR2, newel = sr2 < 0.04f;
                        const float stepBase = inShaft && !newel ? 0.25f * float((Sector(sq) + stair.phase) % 12 + 1) : 0.0f;
                        const bool turret = isKeep && R - au < 2.5f && R - av < 2.5f;
                        const bool squareCorner = isKeep || u < 0.0f;
                        const float along = au >= av ? v : u;
                        const bool machi = (r.trim & FortTrim_Machicolations) != 0 && !turret;
                        const bool corbel = machi && (along + 50.0f) - 1.5f * std::floor((along + 50.0f) / 1.5f) < 0.75f;
                        const float parapetIn = machi ? R + 0.25f : R - 0.5f, parapetOut = machi ? R + 0.75f : R;
                        const bool joistColumn = u + 50.0f - std::floor(u + 50.0f) < 0.25f;
                        const bool frontDoor = av < (isKeep ? 1.0f : 0.5f) && (isKeep ? u > 0.0f : u < 0.0f) && (r.trim & FortTrim_NoBackDoor) == 0;
                        // A walk door: within 0.5 m either side of its walk's centre line, on the line's way out.
                        const auto onWalk = [&](float du, float dv, glm::vec2 d) {
                            const float qu = u - du, qv = v - dv;
                            return std::abs(qu * d.y - qv * d.x) < 0.5f && u * d.x + v * d.y > 0.0f;
                        };
                        const bool leftDoor = !isKeep && r.walkLeft > -1.0e29f && onWalk(r.walkLeftU, r.walkLeftV, r.walkLeftDir);
                        const bool rightDoor = !isKeep && r.walkRight > -1.0e29f && onWalk(r.walkRightU, r.walkRightV, r.walkRightDir);
                        // Slits and windows through the shell: the lateral offset and depth from each face's direction.
                        float slitLateral[4], slitDepth[4];
                        int slits = 0;
                        const auto addSlit = [&](glm::vec2 dir) {
                            const float radial = Dot(q, dir);
                            if (radial <= 0.0f) return;
                            slitLateral[slits] = std::abs(Cross(dir, q));
                            slitDepth[slits] = R - radial;
                            ++slits;
                        };
                        float windowOff = 1.0e30f;   // the keep's upper storeys: distance from the nearest window's middle
                        float windowRadial = 0.0f;
                        if (isKeep) {
                            for (const glm::vec2 dir : {glm::vec2(1, 0), glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1)}) {
                                const float radial = Dot(q, dir), off = std::abs(std::abs(Cross(dir, q)) - 2.5f);
                                if (radial > 0.0f && off < windowOff) {
                                    windowOff = off;
                                    windowRadial = radial;
                                }
                            }
                            for (const glm::vec2 dir : {glm::vec2(-1, 0), glm::vec2(0, 1), glm::vec2(0, -1), glm::vec2(1, 0)}) addSlit(dir);
                        } else {
                            for (const glm::vec2 dir : {glm::vec2(1, 0), glm::vec2(0.70710678f, 0.70710678f), glm::vec2(0.70710678f, -0.70710678f)}) addSlit(dir);
                        }
                        const int y0 = std::max(lo.y, int(std::floor((std::min(g, r.lo - 0.5f) - kFoundation) / vs)));
                        // An unfinished tower: its shell stops raggedly in its top 2 m; no roof slab, no crown.
                        const bool unfinished = (r.trim & FortTrim_Unfinished) != 0;
                        const float builtTo = unfinished ? r.hi - 2.0f + 1.75f * Ragged(x >> 2, z >> 2) : r.hi;
                        // How far this column's face turns from the sun (damp on the batter), once per column.
                        const glm::vec2 radial = o * u + side * v;
                        const float shadeFacing = (radial.x * kShadeX + radial.y * kShadeZ) / std::max(Length(radial), 1.0e-3f);
                        const int dampAlong = int(std::floor((u + v) * 2.0f));
                        for (int y = y0; y < hi.y; ++y) {
                            const float ym = (float(y) + 0.5f) * vs;
                            // Inside, the top storey is open from 2 m under the top; the shell stops at its ragged height.
                            if (unfinished && (ym >= builtTo || (dist < R - towerShell && ym >= r.hi - 2.0f))) continue;
                            if (ym >= r.hi) {
                                const float crown = turret ? r.hi + 2.5f : r.hi;
                                if (turret && ym < crown && dist <= R) {
                                    set(x, y, z, m.ashlar);
                                } else if (dist <= parapetOut && dist >= parapetIn && ym >= crown &&
                                           (ym < crown + (turret ? 0.0f : kParapet) || (ym < crown + (turret ? 0.0f : kParapet) + kMerlon && Merlon(along + 50.0f)))) {
                                    set(x, y, z, m.ashlar);
                                }
                                continue;
                            }
                            const float rel = ym - r.lo - first;
                            // A landing at each wall walk; the storey floors keep out of the 2.5 m over it, so its door is clear,
                            // and out of the 2 m under it, so no floor lies under a landing with less than a head's room.
                            const bool landing = (v > 0.0f && ym >= r.walkLeft - 0.25f && ym < r.walkLeft) || (v <= 0.0f && ym >= r.walkRight - 0.25f && ym < r.walkRight);
                            const bool overWalk = (ym >= r.walkLeft - 2.25f && ym < r.walkLeft + 2.5f) || (ym >= r.walkRight - 2.25f && ym < r.walkRight + 2.5f);
                            const bool floorRow = !overWalk && rel >= 0.0f && rel - step * std::floor(rel / step) < 0.25f;
                            const bool joistRow = !overWalk && joistColumn && rel + 0.25f >= 0.0f &&
                                                  (rel + 0.25f) - step * std::floor((rel + 0.25f) / step) < 0.25f;
                            const bool band = (rel >= 0.0f && rel - step * std::floor(rel / step) < 0.25f) || (isKeep && ym >= r.lo + 8.0f && ym < r.lo + 8.25f);
                            // The door: at the back of a tower (to the bailey), at the front of the keep (to the gate),
                            // through the shell and the batter in front of it.
                            if (frontDoor && ym >= r.lo && ym < r.lo + (isKeep ? 2.4f : 2.25f) && dist >= R - (isKeep ? 3.0f : towerShell)) {
                                set(x, y, z, 0);
                                continue;
                            }
                            // Machicolations: 3 stepped corbels (0.25, 0.5, 0.75 m out) in the top 1.125 m; nothing
                            // between them, so the gallery behind the parapet has drop holes.
                            if (corbel && dist > R && ym >= r.hi - 1.125f) {
                                const float out = ym < r.hi - 0.75f ? 0.25f : (ym < r.hi - 0.375f ? 0.5f : 0.75f);
                                if (dist <= R + out) {
                                    set(x, y, z, m.ashlar);
                                    continue;
                                }
                            }
                            // Doors from the wall walks into a flank tower, on each walk's centre line, through the shell and the
                            // 0.25 m outside it (a curtain's parapet that reaches into the tower is cut there too).
                            const bool walkDoor = dist <= R + 0.25f && dist >= R - towerShell &&
                                                  ((leftDoor && ym >= r.walkLeft && ym < r.walkLeft + 2.25f) ||
                                                   (rightDoor && ym >= r.walkRight && ym < r.walkRight + 2.25f));
                            if (walkDoor) {
                                set(x, y, z, 0);
                                continue;
                            }
                            const float outer = R + std::max(Batter(ym, batterTop), band && ym >= batterTop ? 0.125f : 0.0f);
                            // A voxel proud of the shell over the batter: quoins at the square corners, dressed surrounds round
                            // the slits and the keep's windows.
                            if (dist > R && dist <= R + vs && ym >= batterTop && ym < r.hi - 1.25f) {
                                bool proud = squareCorner && au > R - 0.75f && av > R - 0.75f && Quoin(R + vs - au, R + vs - av, ym - r.lo);
                                const float floorAt = ym < r.lo + first ? r.lo : r.lo + first + step * std::floor((ym - r.lo - first) / step) + 0.25f;
                                const float inStorey = ym - floorAt;
                                if (isKeep && floorAt >= r.lo + 8.0f) {
                                    proud = proud || (windowOff < 0.625f && inStorey >= 0.75f && inStorey < 2.5f && windowOff >= 0.375f) ||
                                            (windowOff < 0.625f && inStorey >= 0.75f && inStorey < 0.9f);
                                } else {
                                    for (int i = 0; i < slits && !proud; ++i)
                                        proud = slitLateral[i] < 0.375f && slitLateral[i] >= 0.07f && inStorey >= 0.5f && inStorey < 2.5f;
                                }
                                if (proud) {
                                    set(x, y, z, m.graniteQuoin);
                                    continue;
                                }
                            }
                            if (dist > outer) continue;
                            const float shell = isKeep ? (ym < r.lo + 8.0f ? 3.0f : 2.0f) : towerShell;
                            if (dist < R - shell) {
                                uint8_t id = 0;
                                if (inShaft && ym >= r.lo) id = newel || Step(ym - r.lo, stepBase) ? m.ashlar : 0;
                                else if (ym < r.lo - 0.5f) id = m.rubbleCore;
                                else if (ym < r.lo) id = isKeep ? m.bedrock : m.ashlar;
                                else if (ym >= r.hi - 0.5f) id = m.ashlar;
                                else if (floorRow || landing) id = m.planks;
                                else if (joistRow) id = m.wood;
                                set(x, y, z, id);
                                continue;
                            }
                            // Openings by storey: slits splaying inward; the keep's upper storeys have round-headed windows.
                            const float storeyFloor = ym < r.lo + first ? r.lo : r.lo + first + step * std::floor((ym - r.lo - first) / step) + 0.25f;
                            const float inStorey = ym - storeyFloor;
                            bool opening = false;
                            if (dist <= R && inStorey >= 0.75f && inStorey < 2.25f) {
                                if (isKeep && storeyFloor >= r.lo + 8.0f) {
                                    const float head = inStorey - 1.775f;
                                    opening = windowRadial > R - shell - 0.01f && windowOff < 0.375f && inStorey >= 0.9f &&
                                              (head < 0.0f || windowOff * windowOff + head * head < 0.140625f);
                                } else {
                                    // The keep's front slit only above the door's storey.
                                    const int count = isKeep && storeyFloor <= r.lo ? slits - (Dot(q, glm::vec2(1, 0)) > 0.0f ? 1 : 0) : slits;
                                    for (int i = 0; i < count && !opening; ++i) opening = Slit(slitLateral[i], slitDepth[i], shell);
                                    // Gate towers: cross slits, the cross bar 0.75 m wide at the slit's middle.
                                    if (r.block == FortBlock::GateTower && inStorey >= 1.375f && inStorey < 1.5f && u > 0.0f && av < 0.375f) opening = true;
                                }
                            }
                            if (opening) {
                                set(x, y, z, 0);
                                continue;
                            }
                            uint8_t id = dist > R - 0.25f ? Tone(m, along, ym) : m.ashlar;   // the faces: coursed blocks of 3 tones
                            if (ym < batterTop || dist > R || (isKeep && ym < r.lo + 8.0f)) {
                                id = Damp(shadeFacing, outer - dist, ym - g, dampAlong) ? m.graniteDamp : m.granite;
                            }
                            else if (squareCorner && Quoin(R - au, R - av, ym - r.lo)) id = m.graniteQuoin;
                            set(x, y, z, id);
                        }
                    }
                break;
            }
            }
        }
    }
}

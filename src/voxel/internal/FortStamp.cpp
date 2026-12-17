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

import vortex.core;
import vortex.math;
import :fortplanner;

// Hollowkeep's stamper (engine/docs/design/fortress.md, [fort-1]): FortStamper writes one chunk's voxels record by
// record, one step per shape; a voxel depends on its record and its column's ground only. The buildings' shapes
// (LeanTo, Scaffold, Block) are in FortStampBuildings.cpp.

namespace vortex::voxel::fortplan {

    FortStamper::FortStamper(const FortPlan& plan, const WorldMaterials& m, float vs, const glm::ivec3& coord, const float* natural, Chunk& chunk)
        : plan(plan), m(m), vs(vs), c0(coord * kChunkSize), c1(c0 + kChunkSize), chunk(chunk) {
        // Each record stands on the ground the terrain records before it left (they come first in the plan).
        std::copy(natural, natural + kChunkSize * kChunkSize, ground);
    }

    void FortStamper::Stamp() {
        for (const FortRecord& r : plan.records) {
            const glm::ivec3 lo = glm::max(r.min, c0), hi = glm::min(r.max, c1);
            if (lo.x >= hi.x || lo.z >= hi.z) continue;
            if (lo.y >= hi.y) {
                ShapeFortGround(r, vs, c0.x, c0.z, ground);
                continue;
            }
            switch (r.shape) {
            case FortShape::Crag:
            case FortShape::Road: Terrain(r, lo, hi); break;
            case FortShape::Box: Box(r, lo, hi); break;
            case FortShape::Carve: Carve(r, lo, hi); break;
            case FortShape::Trench: Trench(r, lo, hi); break;
            case FortShape::Wall: Wall(r, lo, hi); break;
            case FortShape::Vault: Vault(r, lo, hi); break;
            case FortShape::Cavern: Cavern(r, lo, hi); break;
            case FortShape::Vein: Vein(r, lo, hi); break;
            case FortShape::Tunnel: Tunnel(r, lo, hi); break;
            case FortShape::Spiral: Spiral(r, lo, hi); break;
            case FortShape::Roof: Roof(r, lo, hi); break;
            case FortShape::Beam: Beam(r, lo, hi); break;
            case FortShape::LeanTo: LeanTo(r, lo, hi); break;
            case FortShape::Scaffold: Scaffold(r, lo, hi); break;
            case FortShape::Block: Block(r, lo, hi); break;
            }
        }
    }

    void FortStamper::Terrain(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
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
                // A rock's flank: its own stone as a skin, grass on the treads of its ledges.
                const bool rock = !r.runs.empty();
                bool tread = false;
                if (rock && d > 0.0f) {
                    const glm::vec2 p((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs);
                    float steepest = 0.0f;
                    for (const glm::vec2 e : {glm::vec2(0.25f, 0.0f), glm::vec2(0.0f, 0.25f)}) {
                        float dn = 0.0f, tn = 0.0f;
                        steepest = std::max(steepest, std::abs(TerrainSurface(r, p + e, g, dn, tn) - S));
                    }
                    tread = steepest < 0.3f;
                }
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
                    else if (rock) id = d <= 0.0f ? r.fill : depth < 0.25f && tread ? m.grass : depth < 1.0f ? r.id : r.fill;
                    else if (d > 0.0f && (r.trim & FortTrim_EarthBank) != 0)
                        id = S < g && S - top > 1.3f * d + 1.5f ? m.stone : depth < 0.25f ? m.grass : m.dirt;   // an earth bank; steeper, the hill's own rock
                    else if (!road && d > -1.0f) id = r.id;   // the faces and the rim
                    set(x, y, z, id);
                }
            }
        ShapeFortGround(r, vs, c0.x, c0.z, ground);
    }

    void FortStamper::Box(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        for (int z = lo.z; z < hi.z; ++z)
            for (int y = lo.y; y < hi.y; ++y)
                for (int x = lo.x; x < hi.x; ++x) set(x, y, z, r.id);
    }

    void FortStamper::Carve(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        if (size_t(r.text) >= plan.texts.size()) return;
        const std::string& text = plan.texts[r.text];
        // The record decides its own 1-voxel layer; its bounds only limit the loop. A floor's layer is the row
        // under `hi`, a wall's the voxels whose centres lie within 1 voxel on the right of `b`, (b.y, -b.x).
        const bool floor = r.out.x != 0.0f || r.out.y != 0.0f;
        const float dot = r.half > 0.0f ? r.half : vs;   // the size of one voxel of the font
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
                    const int column = int(std::floor(Dot(q, r.b) / dot));
                    const int row = int(std::floor(floor ? Dot(q, r.out) / dot : (r.hi - (float(y) + 0.5f) * vs) / dot));
                    if (column < 0 || size_t(column / kFortGlyphAdvance) >= text.size()) continue;
                    if (FortGlyph(text[size_t(column / kFortGlyphAdvance)], column % kFortGlyphAdvance, row)) set(x, y, z, r.id);
                }
    }

    void FortStamper::Trench(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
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
    }

    void FortStamper::Wall(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        const float len = Length(r.b - r.a);
        const glm::vec2 d = (r.b - r.a) / len;
        glm::vec2 n(d.y, -d.x);
        if (r.out.x != 0.0f || r.out.y != 0.0f) {
            if (Dot(n, r.out) < 0.0f) n = -n;   // outward, the side the plan names
        } else if (Dot(n, (r.a + r.b) * 0.5f - plan.keep) < 0.0f) {
            n = -n;   // outward, away from the keep
        }
        const bool plainFace = (r.caps & 1) != 0, plainParapet = (r.caps & 2) != 0;
        const int buttresses = len > 10.0f && !plainFace ? int(std::floor(len / 7.0f)) : 0;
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
                // On a plain face each merlon and its embrasure stand level, over the higher end of their stretch of walk.
                const float stretch = 2.75f * std::floor((t + 50.0f) / 2.75f) - 50.0f;
                const float rest = plainFace ? std::max(FortWalk(r, stretch), FortWalk(r, stretch + 2.75f)) : walk;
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
                        // Courses a voxel proud: the plinth over the batter, a string course every 3 m, the walk's (a plain face: the
                        // walk's only).
                        const float overBatter = ym - batterTop;
                        const bool band = ym >= walk - 0.25f || (!plainFace && overBatter >= 0.0f && overBatter - 3.0f * std::floor(overBatter / 3.0f) < 0.25f);
                        // One column on a wall at any angle: a second one would hang beside a band at another height.
                        float outer = r.half + std::max(flare, band ? 0.125f * std::max(std::abs(n.x), std::abs(n.y)) : 0.0f);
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
                    } else if (s >= r.half - 0.5f && s <= r.half && (ym < rest + kParapet || (!plainParapet && ym < rest + kParapet + kMerlon && Merlon(t + 50.0f)))) {
                        // An arrow slit (one voxel wide) through every second merlon.
                        const float along = t + 50.0f, merlon = std::floor(along / 2.75f);
                        const bool slit = !plainParapet && int(merlon) % 2 == 0 && std::abs(along - (merlon * 2.75f + 1.0f)) < 0.07f && ym >= rest + 0.5f &&
                                          ym < rest + kParapet + kMerlon - 0.25f;
                        // A doorway through the parapet onto the hoarding every 4 m.
                        const float door = t + 50.0f - 4.0f * std::floor((t + 50.0f) / 4.0f);
                        const bool doorway = (hoard && door >= 1.75f && door < 2.5f && ym < walk + 2.0f) || (t >= r.patchLo + 0.5f && t <= r.patchHi - 0.5f);
                        set(x, y, z, slit || doorway ? 0 : m.ashlar);
                    }
                }
            }
    }

    void FortStamper::Cavern(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        // Integers only: the record's bounds hold the steps, so the nominal box is the bounds less them.
        const int step = int(std::lround(r.half / vs)), vault = int(std::lround(r.height / vs));
        const int metre = std::max(1, int(std::lround(1.0f / vs)));
        const int coarse = 2 * metre, fine = std::max(1, metre / 2), big = step * 5 / 8;
        const int edge = step + (r.fill != 0 ? kCavernSkin : 0);
        const glm::ivec3 b0(r.min.x + edge, r.min.y, r.min.z + edge), b1 = r.max - edge;
        const int surface = r.min.y + int(std::lround(r.length / vs));
        // How far the face `salt` steps out where (p, q) are the two coordinates along it.
        const auto out = [&](int p, int q, int salt) {
            const uint32_t h = Hash3(math::FloorDiv(p, coarse), math::FloorDiv(q, coarse), salt, 0x63617665u);
            const uint32_t k = Hash3(math::FloorDiv(p, fine), math::FloorDiv(q, fine), salt, 0x726f636bu);
            return int(h % uint32_t(big + 1)) + int(k % uint32_t(step - big + 1));
        };
        // The rock's layers: in every 3 m one pale band of 0.75 to 1.25 m. They dip 1 in 16 along x and 1 in 32 along z, and
        // shift by a voxel or two from metre to metre. The roof stays dark: pale rock is weak under its own weight.
        const int layer = 3 * metre, vaultFoot = b1.y - vault;
        const auto rock = [&](int x, int y, int z, int shift) {
            if (r.fill == 0) return;
            const uint8_t was = get(x, y, z);
            if (was != m.stone && was != m.stoneDark) return;
            const int row = y + shift, k = math::FloorDiv(row, layer);
            const int cut = layer - metre * 3 / 4 - int(Hash3(k, 0, 0, 0x62616e64u) % uint32_t(metre / 2 + 1));
            set(x, y, z, r.cover != 0 && y < vaultFoot && row - k * layer >= cut ? r.cover : r.fill);
        };
        for (int z = lo.z; z < hi.z; ++z)
            for (int x = lo.x; x < hi.x; ++x) {
                const int shift = math::FloorDiv(x, 16) + math::FloorDiv(z, 32) + int(Hash3(math::FloorDiv(x, metre), math::FloorDiv(z, metre), 7, 0x62616e64u) % 3u);
                const int ox = std::max({b0.x - x, x - b1.x + 1, 0}), oz = std::max({b0.z - z, z - b1.z + 1, 0});
                // How far in from the nearest wall, for the vault. Its ragged edge is one value a column, so its rock always hangs
                // from the roof and no crumb floats.
                const int ix = std::min(x - b0.x, b1.x - 1 - x), iz = std::min(z - b0.z, b1.z - 1 - z);
                const int in = std::max(0, std::min(ix, iz));
                const int roof = out(x, z, 0);
                const int arch = vault - (ix < iz ? out(z, in, 5) : out(x, in, 6));
                for (int y = lo.y; y < hi.y; ++y) {
                    const int oy = std::max(y - b1.y + 1, 0), corner = in + b1.y - 1 - y;
                    const bool stands = (ox > 0 && ox > out(z, y, x < b0.x ? 1 : 2)) || (oz > 0 && oz > out(x, y, z < b0.z ? 3 : 4)) || oy > roof ||
                                        ox + oz + oy > step ||   // the corners round off
                                        corner < arch;
                    if (stands) rock(x, y, z, shift);
                    else set(x, y, z, y < surface ? m.water : 0);
                }
            }
    }

    void FortStamper::Vein(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
        const float len = Length(r.b - r.a);
        if (len <= 0.0f) return;
        const glm::vec2 d = (r.b - r.a) / len, n(-d.y, d.x);
        const int metre = std::max(1, int(std::lround(1.0f / vs))), lump = std::max(1, metre / 4);
        for (int z = lo.z; z < hi.z; ++z)
            for (int x = lo.x; x < hi.x; ++x) {
                const glm::vec2 q = glm::vec2((float(x) + 0.5f) * vs, (float(z) + 0.5f) * vs) - r.a;
                const float t = Dot(q, d), s = Dot(q, n);
                if (t < 0.0f || t > len || std::abs(s) > r.half) continue;
                // The band wanders by a lump up or down from metre to metre.
                const int wander = int(Hash3(int(std::floor(t)), int(r.id), 0, 0x7665696eu) % 3u) - 1;
                const float bottom = r.lo + r.height * t / len + float(wander * lump) * vs, top = bottom + (r.hi - r.lo);
                for (int y = lo.y; y < hi.y; ++y) {
                    const float ym = (float(y) + 0.5f) * vs;
                    if (ym < bottom || ym >= top) continue;
                    if (Hash3(math::FloorDiv(x, lump), math::FloorDiv(y, lump), math::FloorDiv(z, lump), 0x6c756d70u) % 8u >= 5u) continue;
                    const uint8_t was = get(x, y, z);
                    if (was == m.stone || was == m.stoneDark || (was != 0 && was == m.tuff)) set(x, y, z, r.id);
                }
            }
    }

    void FortStamper::Vault(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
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
    }

    void FortStamper::Tunnel(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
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
    }

    void FortStamper::Spiral(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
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
    }

    void FortStamper::Roof(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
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
    }

    void FortStamper::Beam(const FortRecord& r, const glm::ivec3& lo, const glm::ivec3& hi) {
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
    }
}

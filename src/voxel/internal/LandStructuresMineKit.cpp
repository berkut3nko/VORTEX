module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string_view>
#include <vector>

module vortex.voxel;

import vortex.core;
import :fort;
import :fortrecords;
import :landbuilder;

// The mines' gear of the Builder (LandBuilder.cppm; goblin-mines.md "The kit: timber and gear"): carts, the crane, the bell,
// furnaces, tools, note boards, veins and letters.

namespace vortex::voxel::landbuild {

    /// Letters cut 1 voxel deep into a face (FortShape::Carve): the text starts at (u, v) on the face and reads along `dir` (a
    /// unit step along u or v), its top at y; the face looks to the left of `dir`. `dot` is the size of one voxel of the font.
    void Builder::Letters(std::string_view text, float u, float v, glm::vec2 dir, float y, uint8_t id, float dot) {
        const float width = float(int(text.size()) * kFortGlyphAdvance - 1) * dot, height = float(kFortGlyphHeight) * dot;
        FortRecord r;
        r.shape = FortShape::Carve;
        r.id = id;
        r.a = W(u, v);
        r.b = Turned(m_Site.turn, dir);
        r.hi = y;
        r.half = dot > vs ? dot : 0.0f;
        r.text = uint8_t(m_Site.plan.texts.size());
        m_Site.plan.texts.emplace_back(text);
        const glm::vec2 depth(r.b.y, -r.b.x), p = r.a, q = r.a + r.b * width + depth * vs;
        SetFortBounds(r, vs, glm::min(p, q) - vs, glm::max(p, q) + vs, y - height, y);
        Add(r);
    }

    /// A vein in the rock from (u0, v0) to (u1, v1), `half` either side, its lower edge at y0 there and `rise` higher at its
    /// end, `thick` high (FortShape::Vein).
    void Builder::OreVein(float u0, float v0, float u1, float v1, float half, float y0, float rise, float thick, uint8_t id) {
        Add(FortVeinRecord(W(u0, v0), W(u1, v1), half, y0, y0 + thick, id, rise, vs));
    }

    /// Names a readable note at (u, v) and height y (FortPlan::readables; its text is the game's assets/lore/<id>.txt).
    void Builder::Note(const char* id, float u, float v, float y) {
        const glm::vec2 p = W(u, v);
        m_Site.plan.readables.push_back({id, glm::vec3(p.x, y, p.y)});
    }

    /// A board on 2 posts with a pale sheet, its middle at (u, v), 2 `half` long along u (or v) and 2.25 m high; its face looks
    /// towards `side` (+1 or -1) along the other axis. The note `id` is read before it.
    void Builder::NoteBoard(const char* id, float u, float v, bool alongU, float side, float half, float floor) {
        // A box given by its distances along the board and out of its back.
        const auto box = [&](float a0, float a1, float d0, float d1, float y0, float y1, uint8_t mat) {
            const float lo = std::min(side * d0, side * d1), hi = std::max(side * d0, side * d1);
            if (alongU) Box(u + a0, v + lo, u + a1, v + hi, floor + y0, floor + y1, mat);
            else Box(u + lo, v + a0, u + hi, v + a1, floor + y0, floor + y1, mat);
        };
        for (const float a : {-half, half - 0.25f}) box(a, a + 0.25f, 0.0f, 0.25f, 0.0f, 2.25f, m.wood);
        box(-half + 0.25f, half - 0.25f, 0.125f, 0.25f, 0.75f, 2.125f, m.planks);
        box(-half + 0.5f, half - 0.5f, 0.25f, 0.375f, 0.875f, 2.0f, Or(m.barkPale, m.planks));
        Note(id, alongU ? u : u + side * 1.0f, alongU ? v + side * 1.0f : v, floor + 1.5f);
    }

    /// An ore cart on a track, its middle at (u, v), its length along u (or v): 1.25 x 1 x 1 m, planks with an iron rim on 2
    /// axles, filled with `load` (0: empty).
    void Builder::OreCart(float u, float v, float floor, bool alongU, uint8_t load) {
        const auto box = [&](float a0, float a1, float b0, float b1, float y0, float y1, uint8_t id) {
            if (alongU) Box(u + a0, v + b0, u + a1, v + b1, floor + y0, floor + y1, id);
            else Box(u + b0, v + a0, u + b1, v + a1, floor + y0, floor + y1, id);
        };
        for (const float a : {-0.5f, 0.25f}) box(a, a + 0.25f, -0.5f, 0.5f, 0.125f, 0.375f, m.iron);
        box(-0.625f, 0.625f, -0.5f, 0.5f, 0.375f, 1.0f, m.planks);
        box(-0.625f, 0.625f, -0.5f, 0.5f, 1.0f, 1.125f, m.iron);
        box(-0.5f, 0.5f, -0.375f, 0.375f, 0.5f, 1.125f, 0);
        if (load == 0) return;
        box(-0.5f, 0.5f, -0.375f, 0.375f, 0.5f, 1.0f, load);
        box(-0.375f, 0.25f, -0.25f, 0.25f, 1.0f, 1.25f, load);
    }

    /// A cart on its side on open ground, its mouth towards `side` along v, with what it carried spilt before it.
    void Builder::TippedCart(float u, float v, float side, uint8_t load) {
        float lo = 0.0f, hi = 0.0f;
        Range(u - 0.625f, v - 0.5f, u + 0.625f, v + 0.5f, lo, hi);
        const auto box = [&](float a0, float a1, float d0, float d1, float y0, float y1, uint8_t id) {
            Box(u + a0, std::min(v + side * d0, v + side * d1), u + a1, std::max(v + side * d0, v + side * d1), y0, y1, id);
        };
        box(-0.625f, 0.625f, -0.375f, 0.25f, lo - 0.25f, hi + 1.0f, m.planks);
        box(-0.625f, 0.625f, 0.25f, 0.375f, lo - 0.25f, hi + 1.0f, m.iron);
        box(-0.5f, 0.5f, -0.25f, 0.375f, hi + 0.125f, hi + 0.875f, 0);
        for (const float a : {-0.5f, 0.25f}) box(a, a + 0.25f, -0.625f, -0.375f, lo - 0.25f, hi + 1.0f, m.iron);
        int k = 0;
        for (const float a : {-0.75f, -0.25f, 0.25f}) {
            constexpr float d = 0.25f;   // against the cart's rim
            float l = 0.0f, h = 0.0f;
            Range(u + a, v + std::min(side * d, side * (d + 0.5f)), u + a + 0.5f, v + std::max(side * d, side * (d + 0.5f)), l, h);
            box(a, a + 0.5f, d, d + 0.5f, l - 0.25f, h + 0.25f + 0.125f * float(k++ & 1), load);
        }
    }

    /// A timber crane at (u, v), `height` high, its jib `reach` metres out towards `side` along v: a mast on a cross of
    /// beams, a brace, a winch drum at its foot, and a rope down to an ore bucket `bucket` metres over the floor.
    void Builder::Crane(float u, float v, float side, float floor, float height, float reach, float bucket, uint8_t load) {
        const auto box = [&](float a0, float a1, float d0, float d1, float y0, float y1, uint8_t id) {
            Box(u + a0, std::min(v + side * d0, v + side * d1), u + a1, std::max(v + side * d0, v + side * d1), floor + y0, floor + y1, id);
        };
        box(-1.0f, 1.0f, -0.25f, 0.25f, 0.0f, 0.375f, m.wood);
        box(-0.25f, 0.25f, -1.0f, 1.0f, 0.0f, 0.375f, m.wood);
        box(-0.25f, 0.25f, -0.25f, 0.25f, 0.375f, height, m.wood);
        box(-0.125f, 0.125f, -0.75f, reach + 0.25f, height - 0.375f, height - 0.125f, m.wood);
        Beam(u, v + side * 0.25f, u, v + side * (0.5f * reach), 0.125f, floor + height - 0.875f - 0.5f * reach, floor + height - 0.5f - 0.5f * reach, m.wood,
             0.5f * reach + 0.25f);
        // The winch: a drum of rope between 2 iron rims, held by the mast.
        box(-0.5f, 0.5f, -0.75f, -0.25f, 0.875f, 1.375f, Or(m.thatch, m.wood));
        for (const float a : {-0.625f, 0.5f}) box(a, a + 0.125f, -0.875f, -0.25f, 0.75f, 1.5f, m.iron);
        box(0.0f, 0.125f, -0.75f, -0.625f, 1.375f, height - 0.375f, Or(m.barkPale, m.wood));
        // The rope and the bucket: under 1 t, for the rope holds it by 2 x 2 voxels of wood's strength (thatch would tear).
        const uint8_t rope = Or(m.barkPale, m.wood);
        box(-0.125f, 0.125f, reach - 0.125f, reach + 0.125f, bucket + 0.75f, height - 0.375f, rope);
        box(-0.375f, 0.375f, reach - 0.375f, reach + 0.375f, bucket, bucket + 0.625f, m.planks);
        box(-0.25f, 0.25f, reach - 0.25f, reach + 0.25f, bucket + 0.125f, bucket + 0.625f, load);
        box(-0.375f, 0.375f, reach - 0.125f, reach + 0.125f, bucket + 0.625f, bucket + 0.75f, m.wood);   // its handle
    }

    /// The shift bell: iron, 1.5 m across and high, hollow with a clapper, on 2 straps round a timber 0.5 m square whose
    /// underside lies at `beam`.
    void Builder::Bell(float u, float v, float beam) {
        for (const float a : {-0.5f, 0.25f}) Box(u - 0.375f, v + a, u + 0.375f, v + a + 0.25f, beam - 0.25f, beam + 0.625f, m.iron);
        Box(u - 0.25f, v - 0.25f, u + 0.25f, v + 0.25f, beam, beam + 0.5f, m.wood);   // the timber inside the straps
        const float top = beam - 0.25f;
        Box(u - 0.375f, v - 0.5f, u + 0.375f, v + 0.5f, top, top + 0.125f, m.iron);
        Box(u - 0.5f, v - 0.5f, u + 0.5f, v + 0.5f, top - 0.375f, top, m.iron);
        Box(u - 0.625f, v - 0.625f, u + 0.625f, v + 0.625f, top - 1.125f, top - 0.25f, m.iron);   // it overlaps the crown by a voxel: edges alone carry nothing
        Box(u - 0.75f, v - 0.75f, u + 0.75f, v + 0.75f, top - 1.5f, top - 1.0f, m.iron);   // thin: the beam carries some 5 t
        Box(u - 0.5f, v - 0.5f, u + 0.5f, v + 0.5f, top - 1.125f, top - 0.375f, 0);
        Box(u - 0.625f, v - 0.625f, u + 0.625f, v + 0.625f, top - 1.5f, top - 1.125f, 0);
        Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, top - 1.625f, top - 0.375f, m.iron);
    }

    /// A tool of the crew at (u, v): a pick, a shovel or a sledge standing on its end, a coil of rope, a bucket.
    void Builder::Gear(MineTool tool, float u, float v, float floor, bool alongU) {
        // `a` runs along the head, `b` across it.
        const auto box = [&](float a0, float a1, float b0, float b1, float y0, float y1, uint8_t id) {
            if (alongU) Box(u + a0, v + b0, u + a1, v + b1, floor + y0, floor + y1, id);
            else Box(u + b0, v + a0, u + b1, v + a1, floor + y0, floor + y1, id);
        };
        switch (tool) {
        case MineTool::Pick:
            box(0.0f, 0.125f, 0.0f, 0.125f, 0.0f, 1.125f, m.wood);
            box(-0.25f, 0.375f, 0.0f, 0.125f, 1.0f, 1.125f, m.iron);
            for (const float a : {-0.375f, 0.375f}) box(a, a + 0.125f, 0.0f, 0.125f, 0.875f, 1.0f + 0.125f, m.iron);   // its points bend down
            break;
        case MineTool::Shovel:
            box(0.0f, 0.125f, 0.0f, 0.125f, 0.0f, 0.875f, m.wood);
            box(-0.125f, 0.25f, 0.0f, 0.125f, 0.875f, 1.25f, m.iron);
            break;
        case MineTool::Sledge:
            box(0.0f, 0.125f, 0.0f, 0.125f, 0.25f, 1.0f, m.wood);
            box(-0.25f, 0.375f, -0.125f, 0.25f, 0.0f, 0.25f, m.iron);
            break;
        case MineTool::Rope:
            box(-0.25f, 0.375f, -0.25f, 0.375f, 0.0f, 0.25f, Or(m.thatch, m.planks));
            box(0.0f, 0.125f, 0.0f, 0.125f, 0.125f, 0.25f, 0);
            break;
        case MineTool::Bucket:
            box(-0.125f, 0.25f, -0.125f, 0.25f, 0.0f, 0.375f, m.planks);
            box(0.0f, 0.125f, 0.0f, 0.125f, 0.125f, 0.375f, 0);
            break;
        }
    }

    /// A furnace: a brick stack of 3 x 3 x 5 m from (u0, v0) with iron bands, a sooty chimney to 8 m, an arched mouth towards
    /// +v, and from it a channel 2.5 m long between 2 stone curbs, its slag still glowing or cold.
    void Builder::Furnace(float u0, float v0, float floor, bool glows) {
        const uint8_t brick = Or(m.brick, m.stone), soot = Or(m.soot, m.stoneDark), cold = Or(m.basalt, m.stoneDark);
        const float v1 = v0 + 3.0f, u1 = u0 + 3.0f;
        Box(u0, v0, u1, v1, floor, floor + 5.0f, brick);
        for (const float y : {1.75f, 3.25f, 4.75f}) Box(u0 - 0.125f, v0 - 0.125f, u1 + 0.125f, v1 + 0.125f, floor + y, floor + y + 0.25f, y > 4.0f ? soot : m.iron);
        Box(u0 + 0.5f, v0 + 0.25f, u0 + 2.5f, v0 + 2.25f, floor + 5.0f, floor + 5.75f, soot);
        Box(u0 + 0.75f, v0 + 0.5f, u0 + 2.25f, v0 + 2.0f, floor + 5.75f, floor + 8.0f, brick);
        Box(u0 + 0.625f, v0 + 0.375f, u0 + 2.375f, v0 + 2.125f, floor + 7.5f, floor + 8.0f, soot);
        // The mouth: a ring of soot round a hollow 1 m wide and 1 m deep, its upper corners cut.
        Box(u0 + 0.625f, v1 - 0.125f, u0 + 2.375f, v1, floor, floor + 1.625f, soot);
        Box(u0 + 1.0f, v1 - 1.0f, u0 + 2.0f, v1, floor, floor + 1.125f, 0);
        Box(u0 + 1.25f, v1 - 1.0f, u0 + 1.75f, v1, floor + 1.125f, floor + 1.375f, 0);
        // The channel.
        for (const float u : {u0 + 0.875f, u0 + 1.875f}) Box(u, v1 - 0.25f, u + 0.25f, v1 + 2.5f, floor, floor + 0.25f, m.stone);
        Box(u0 + 1.125f, v1 - 0.75f, u0 + 1.875f, v1 + 2.5f, floor - 0.125f, floor, cold);
        Box(u0 + 1.125f, v1 + 2.375f, u0 + 1.875f, v1 + 2.75f, floor, floor + 0.125f, cold);
        if (glows) Box(u0 + 1.375f, v1 - 0.75f, u0 + 1.625f, v1 + 1.75f, floor - 0.125f, floor, Or(m.ironHot, cold));
    }
}

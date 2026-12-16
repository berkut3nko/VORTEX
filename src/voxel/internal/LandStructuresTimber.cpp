module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

module vortex.voxel;

import vortex.core;
import :fortrecords;
import :landbuilder;

// The mines' timber and rock helpers of the Builder (LandBuilder.cppm; goblin-mines.md "The kit: timber and gear").

namespace vortex::voxel::landbuild {

    /// Rock over [u0, u1] x [v0, v1] from y0 to y1 where the ground over it lies lower than y1: a mine under a hill that falls
    /// away keeps its walls and its roof. Nothing where the hill covers it. It comes before every hall.
    void Builder::RockOver(float u0, float v0, float u1, float v1, float y0, float y1) {
        float lo = 0.0f, hi = 0.0f;
        Range(u0, v0, u1, v1, lo, hi);
        if (lo < y1) Pillar(u0, v0, u1, v1, y0, y1, m.stone);
    }

    /// A hall of a mine over [u0, u1] x [v0, v1]: a stone floor to `floor` (as Cell's, 1 m wider on every side: the rough
    /// walls step out over it) and a Cavern's air `height` over it, its walls and roof up to `rough` out and its upper edges
    /// cut back by about `vault`, its rock in dark and pale bands. Timber stands inside the nominal box and under the vault, so no rock buries it.
    void Builder::Hall(float u0, float v0, float u1, float v1, float floor, float height, float rough, float vault) {
        float lo = 0.0f, hi = 0.0f;
        Range(u0 - rough, v0 - rough, u1 + rough, v1 + rough, lo, hi);
        Box(u0 - rough, v0 - rough, u1 + rough, v1 + rough, std::min(floor, lo) - kFoundation, floor, m.stone);
        const glm::vec2 a = W(u0, v0), b = W(u1, v1);
        Add(FortCavernRecord(glm::min(a, b), glm::max(a, b), floor, floor + height, rough, vault, Or(m.stoneDark, m.stone), Or(m.tuff, m.stone), vs));
    }

    /// A timber set across a passage at `at` that runs along the unit vector `dir`: 2 posts whose outer faces lie `half`
    /// either side, a cap on them up to `height` over `floor`, and 2 braces from the posts to the cap.
    void Builder::TimberSet(glm::vec2 at, glm::vec2 dir, float half, float floor, float height) {
        const glm::vec2 n(-dir.y, dir.x);
        constexpr float t = 0.125f;   // half a timber
        for (const float s : {-1.0f, 1.0f}) {
            const glm::vec2 post = at + n * (s * (half - t));
            Beam(post.x - dir.x * t, post.y - dir.y * t, post.x + dir.x * t, post.y + dir.y * t, t, floor - 0.25f, floor + height - 0.25f, m.wood);
            const glm::vec2 foot = at + n * (s * (half - 2.0f * t)), head = at + n * (s * (half - 0.875f));
            Beam(foot.x, foot.y, head.x, head.y, t, floor + height - 1.125f, floor + height - 0.75f, m.wood, 0.625f);
        }
        const glm::vec2 a = at - n * half, b = at + n * half;
        Beam(a.x, a.y, b.x, b.y, t, floor + height - 0.25f, floor + height, m.wood);
    }

    /// Rails from a to b on sleepers every 0.75 m, the floor rising from `ya` to `yb`: 2 iron rails 0.125 m wide and high,
    /// 0.75 m apart, let into the floor, so a rail on a slope or a bend rests on it all along. They lie flat enough to walk over.
    void Builder::TrackRun(glm::vec2 a, glm::vec2 b, float ya, float yb) {
        const float length = std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y));
        if (length < 0.5f) return;
        const glm::vec2 d = (b - a) / length, n(-d.y, d.x);
        for (float s = 0.375f; s < length; s += 0.75f) {
            const glm::vec2 c = a + d * s, p = c - n * 0.625f, q = c + n * 0.625f;
            const float y = ya + (yb - ya) * s / length;
            Beam(p.x, p.y, q.x, q.y, 0.125f, y - 0.125f, y + 0.125f, m.wood);
        }
        for (const float s : {-0.4375f, 0.4375f}) {
            const glm::vec2 p = a + n * s, q = b + n * s;
            Beam(p.x, p.y, q.x, q.y, 0.0625f, ya - 0.375f, ya + 0.25f, m.iron, yb - ya);
        }
    }

    /// The bumper at a track's end: 2 posts and a beam across them.
    void Builder::TrackBuffer(float u, float v, bool alongU, float floor) {
        for (const float s : {-0.625f, 0.375f}) {
            if (alongU) Box(u, v + s, u + 0.25f, v + s + 0.25f, floor, floor + 0.75f, m.wood);
            else Box(u + s, v, u + s + 0.25f, v + 0.25f, floor, floor + 0.75f, m.wood);
        }
        if (alongU) Box(u, v - 0.75f, u + 0.25f, v + 0.75f, floor + 0.75f, floor + 1.0f, m.wood);
        else Box(u - 0.75f, v, u + 0.75f, v + 0.25f, floor + 0.75f, floor + 1.0f, m.wood);
    }

    /// A scaffold along +u from u0 in `bays` of 2.5 m, its back on the wall at v = wall and the hall towards `side` (+1 or -1
    /// along v): plank decks 2 m deep at the heights of `decks` over `floor` (each at most 2.75 m over the one before), on
    /// joists from post to post, and a strip of 1.25 m before them with a ramp of 1 in 2 from each level to the next. Every
    /// ramp starts at the same end, so a walk goes up, back along the deck, and up again. 4 bays at least.
    void Builder::Scaffold(float u0, float wall, float side, int bays, float floor, const std::vector<float>& decks) {
        constexpr float kBay = 2.5f, kDeep = 2.0f, kStrip = 1.25f, kPlank = 0.125f, kJoist = 0.25f, kPost = 0.25f;
        const float u1 = u0 + kBay * float(bays);
        // A box given by its distances from the wall.
        const auto box = [&](float a0, float a1, float d0, float d1, float y0, float y1, uint8_t id) {
            Box(a0, std::min(wall + side * d0, wall + side * d1), a1, std::max(wall + side * d0, wall + side * d1), y0, y1, id);
        };
        const auto postAt = [&](int k) { return k == bays ? u1 - kPost : u0 + kBay * float(k); };
        const int rampBays = 3;   // the bays the ramps and their landings take
        const float top = floor + decks.back();
        for (int k = 0; k <= bays; ++k) {
            const float p = postAt(k);
            box(p, p + kPost, 0.0f, kPost, floor, top - kPlank - kJoist, m.wood);
            box(p, p + kPost, kDeep - kPost, kDeep, floor, top - kPlank - kJoist, m.wood);
            if (k <= rampBays) box(p, p + kPost, kDeep + kStrip - kPost, kDeep + kStrip, floor, top - kPlank - kJoist, m.wood);
        }
        float below = floor;
        for (size_t l = 0; l < decks.size(); ++l) {
            const float y = floor + decks[l], rise = y - below;
            const float start = u0 + 1.25f, end = start + 2.0f * rise, strip = u0 + kBay * float(rampBays);
            // The joists reach out over the strip only where a landing lies on them: between, the ramp needs the head room.
            for (int k = 0; k <= bays; ++k) {
                const float p = postAt(k);
                const bool landing = k <= rampBays && (p + kPost <= start ? l + 1 < decks.size() : p + kPost > end);
                box(p, p + kPost, 0.0f, kDeep + (landing ? kStrip : 0.0f), y - kPlank - kJoist, y - kPlank, m.wood);
            }
            box(u0, u1, 0.0f, kDeep, y - kPlank, y, m.planks);
            // The strip: a landing at the ramp's foot on every deck but the last, the ramp from the level below, a landing at
            // its head.
            if (l + 1 < decks.size()) box(u0, start, kDeep, kDeep + kStrip, y - kPlank, y, m.planks);
            box(end, strip + (strip < u1 ? kPost : 0.0f), kDeep, kDeep + kStrip, y - kPlank, y, m.planks);
            const float mid = wall + side * (kDeep + 0.5f * kStrip);
            Beam(start, mid, end, mid, 0.5f * kStrip, below - 0.25f, below, m.planks, rise);
            // A joist under the ramp at each post it passes.
            for (int k = 1; k < rampBays; ++k) {
                const float p = postAt(k), under = below + 0.5f * (p - start) - 0.25f;
                if (p <= start || p + kPost >= end || under - kJoist <= below + 0.25f) continue;
                box(p, p + kPost, kDeep - kPost, kDeep + kStrip, under - kJoist, under, m.wood);
            }
            // Hand rails: along the strip's outer edge over the landings, along the deck's edge past the strip.
            const float rail = y + 1.0f;
            if (u1 - strip > 1.0f) {
                for (int k = rampBays; k <= bays; ++k) box(postAt(k), postAt(k) + kPost, kDeep - kPost, kDeep, y, rail, m.wood);
                box(strip + kPost, u1 - kPost, kDeep - kPlank, kDeep, rail - kPlank, rail, m.wood);
            }
            // Cross braces in the bays past the ramps, leaning one way and then the other.
            for (int k = rampBays; k < bays; ++k) {
                const float a = postAt(k) + kPost, b = postAt(k + 1), v = wall + side * (kDeep - 0.1875f);
                const bool up = ((k + int(l)) & 1) == 0;
                Beam(up ? a : b, v, up ? b : a, v, 0.0625f, below - 0.125f, below + 0.25f, m.wood, rise - kPlank - kJoist - 0.25f);
            }
            below = y;
        }
    }

    /// A headframe over a shaft or a mouth, 8 m high, its middle at (u, v) and the way through along u: 2 upright legs, 2
    /// raking legs towards +u, beams between them, and a wheel of planks 2 m across on the cross beam.
    void Builder::Headframe(float u, float v, float half) {
        float lo = 0.0f, hi = 0.0f;
        Range(u - 0.25f, v - half, u + 0.25f, v + half, lo, hi);
        const float top = hi + 8.0f;
        for (const float s : {-1.0f, 1.0f}) {
            const float p = v + s * (half - 0.25f);
            Box(u - 0.25f, p - 0.25f, u + 0.25f, p + 0.25f, lo - kFoundation, top - 0.5f, m.wood);
            // The raking leg: steps of 1 m up and 0.5 m in, each half a metre thick, so each stands on the one below.
            bool stands = false;
            for (int k = 0; k < 7; ++k) {
                const float a = u + 3.5f - 0.5f * float(k);
                float l = 0.0f, h = 0.0f;
                Range(a - 0.375f, p - 0.25f, a + 0.375f, p + 0.25f, l, h);
                if (!stands && h >= hi + float(k) + 1.0f) continue;   // on a steep yard the leg starts higher
                Box(a - 0.375f, p - 0.1875f, a + 0.375f, p + 0.1875f, stands ? hi + float(k) - 0.25f : l - kFoundation, hi + float(k) + 1.0f, m.wood);
                stands = true;
            }
            for (const float y : {hi + 3.5f, hi + 5.5f}) Box(u + 0.25f, p - 0.125f, u + 3.5f - 0.5f * (y - hi), p + 0.125f, y, y + 0.25f, m.wood);
        }
        Box(u - 0.25f, v - half, u + 0.25f, v + half, top - 0.5f, top, m.wood);
        Box(u - 0.25f, v - half + 0.5f, u + 0.25f, v + half - 0.5f, hi + 4.5f, hi + 5.0f, m.wood);
        // The wheel on the cross beam: an octagon of planks round an iron hub, along u.
        const float y = top;
        Box(u - 0.5f, v - 0.125f, u + 0.5f, v + 0.125f, y, y + 2.0f, m.planks);
        Box(u - 1.0f, v - 0.125f, u + 1.0f, v + 0.125f, y + 0.5f, y + 1.5f, m.planks);
        Box(u - 0.75f, v - 0.125f, u + 0.75f, v + 0.125f, y + 0.25f, y + 1.75f, m.planks);
        Box(u - 0.25f, v - 0.25f, u + 0.25f, v + 0.25f, y + 0.75f, y + 1.25f, m.iron);
    }

    /// A hall's one large light: an iron basket of burning coal at `y`, 1.25 m across, on an iron rod from the rock over
    /// `roof`. It shows the hall's far walls and its roof, which the lamps leave dark.
    void Builder::FireBasket(float u, float v, float y, float roof, float radius, float power) {
        Box(u - 0.625f, v - 0.625f, u + 0.625f, v + 0.625f, y, y + 0.25f, m.iron);
        Box(u - 0.5f, v - 0.5f, u + 0.5f, v + 0.5f, y + 0.25f, y + 0.625f, Or(m.torch, m.iron));
        Pillar(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, y + 0.25f, roof + 1.25f, m.iron);
        Light(u + 1.25f, v, y + 0.25f, glm::vec3(1.0f, 0.6f, 0.3f), power, radius);   // beside it, or the basket shades the floor
    }

    /// A lamp on a post: a timber of 2.125 m with a burning lamp on it. Adds its light.
    void Builder::LampPost(float u, float v, float floor, float radius, float power) {
        Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, floor, floor + 2.125f, m.wood);
        Box(u - 0.125f, v - 0.125f, u + 0.125f, v + 0.125f, floor + 2.125f, floor + 2.375f, Or(m.torch, m.iron));
        Light(u, v, floor + 2.5f, glm::vec3(1.0f, 0.62f, 0.32f), power, radius);
    }
}

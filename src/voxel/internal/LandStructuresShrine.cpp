module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

module vortex.voxel;

import vortex.core;
import vortex.math;
import :fortrecords;
import :landbuilder;

// The tally shrine (engine/docs/design/structures.md "The tally shrine", [site-1]): a Ledgerwards chapter shrine on a
// stepped plinth. A square hall with walls of 0.5 m of ashlar on each side of 1 m of bedrock, a roof slab with a bedrock
// core under a slate pyramid, an open door at the front, device niches in the side walls and a vault behind the back
// wall. Its frame: the hall's middle, u to the door, v to its left, turned in quarter turns like every structure; the
// layout and the element pair come from the site's hash. The records and TallyShrineOf come from the same shape, so
// [pz-5]'s devices always stand where the stone leaves room for them. The footpath to the road is in its own sites
// (Footpath), planned with the shrine.

namespace vortex::voxel {

    namespace {

        constexpr float kWall = 2.0f;          // a wall: 0.5 m of ashlar, 1 m of bedrock, 0.5 m of ashlar
        constexpr float kFace = 0.5f;
        constexpr float kHigh = 5.0f;          // the hall's clear height over its floor
        constexpr float kPlinth = 0.5f;        // the hall's floor over the pad: two steps of 0.25 m
        constexpr float kFront = 2.5f;         // the pad before the plinth's lower step
        constexpr float kDoorHalf = 1.0f, kDoorHigh = 3.0f;
        constexpr float kVaultDeep = 3.0f, kVaultHalf = 1.5f, kVaultHigh = 3.0f, kVaultDoorHigh = 2.5f;
        constexpr float kAnnex = kVaultDeep + kWall;          // the vault's annex behind the hall's back face
        constexpr float kAnnexHalf = kVaultHalf + kWall;
        constexpr float kNicheHalf = 0.75f, kNicheDeep = 0.375f, kNicheLo = 0.5f, kNicheHi = 2.5f;
        constexpr float kGlyph = 1.5f;         // a niche's glyph over the floor
        constexpr float kEye = 1.6f;           // the sight lines' start over the sill

        struct NichePlace {
            float u;      // the niche's middle along the side wall
            float side;   // +1: the wall at v = +I, -1: at v = -I
        };

        struct ShrineShape {
            ShrineLayout layout = ShrineLayout::Pair;
            std::array<ShrineElement, 2> elements{};
            float H = 6.0f;   // the hall's outer half size
            float I = 4.0f;   // its inner half size
            std::vector<NichePlace> niches;
            float Back() const { return -H - kAnnex; }
        };

        ShrineShape ShapeOf(uint32_t hash) {
            ShrineShape s;
            s.layout = ShrineLayout(Hash32(hash + 0x6c61u) % uint32_t(kShrineLayouts));
            static constexpr std::array<std::array<uint8_t, 2>, 6> kPairs = {{{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}}};
            const auto& pair = kPairs[Hash32(hash + 0x656cu) % 6u];
            s.elements = {ShrineElement(pair[0]), ShrineElement(pair[1])};
            s.H = s.layout == ShrineLayout::Pair ? 6.0f : 7.0f;
            s.I = s.H - kWall;
            switch (s.layout) {
            case ShrineLayout::Pair: s.niches = {{0.0f, 1.0f}, {0.0f, -1.0f}}; break;
            case ShrineLayout::Cross: s.niches = {{2.25f, 1.0f}, {-2.25f, 1.0f}, {2.25f, -1.0f}, {-2.25f, -1.0f}}; break;
            case ShrineLayout::Screen: s.niches = {{2.0f, 1.0f}, {2.0f, -1.0f}, {-3.0f, 1.0f}}; break;
            }
            return s;
        }

        // The stone screen of the Screen layout: across the hall at u in [kScreenU0, kScreenU1], an arch of kDoorHalf
        // either side of the axis up to kDoorHigh.
        constexpr float kScreenU0 = -1.375f, kScreenU1 = -0.875f;

        /// The shrine's frame turned into the world (as the summit tower's): (u, v) in metres, heights over the floor.
        struct ShrineFrame {
            glm::vec2 at{0.0f};
            int turn = 0;
            float floor = 0.0f;
            glm::vec2 W(float u, float v) const { return at + landbuild::Turned(turn, {u, v}); }
            glm::vec3 P(float u, float v, float h) const {
                const glm::vec2 p = W(u, v);
                return {p.x, floor + h, p.y};
            }
            TowerBox Box(float u0, float v0, float u1, float v1, float h0, float h1) const {
                const glm::vec2 a = W(u0, v0), b = W(u1, v1);
                return {glm::vec3(std::min(a.x, b.x), floor + h0, std::min(a.y, b.y)), glm::vec3(std::max(a.x, b.x), floor + h1, std::max(a.y, b.y))};
            }
        };

    }

    const char* ShrineLayoutName(ShrineLayout layout) {
        switch (layout) {
        case ShrineLayout::Pair: return "pair";
        case ShrineLayout::Cross: return "cross";
        case ShrineLayout::Screen: return "screen";
        }
        return "?";
    }

    const char* ShrineElementName(ShrineElement element) {
        switch (element) {
        case ShrineElement::Metal: return "metal";
        case ShrineElement::Thermal: return "thermal";
        case ShrineElement::Pressure: return "pressure";
        case ShrineElement::Frost: return "frost";
        }
        return "?";
    }

    TallyShrine TallyShrineOf(const LandStructureSite& site) {
        TallyShrine t;
        if (site.kind != LandStructureKind::TallyShrine) return t;
        const ShrineShape s = ShapeOf(site.hash);
        ShrineFrame f;
        f.at = site.at;
        f.turn = site.turn;
        f.floor = site.ground;
        t.placed = true;
        t.layout = s.layout;
        t.elements = s.elements;
        t.floor = site.ground;
        t.door = site.plan.walkFrom;
        t.eye = f.P(s.I, 0.0f, kEye);
        t.hall = f.Box(-s.I, -s.I, s.I, s.I, 0.0f, kHigh);
        t.vaultDoor = f.Box(-s.H, -kDoorHalf, -s.I, kDoorHalf, 0.0f, kVaultDoorHigh);
        t.vaultGlyph = f.P(-s.I, 0.0f, 1.25f);
        t.vault = f.Box(s.Back() + kWall, -kVaultHalf, -s.H, kVaultHalf, 0.0f, kVaultHigh);
        t.tally = f.P(s.Back() + kWall + 0.25f, 0.0f, 1.0f);
        if (s.layout == ShrineLayout::Screen) t.screen = f.Box(kScreenU0, -kDoorHalf, kScreenU1, kDoorHalf, 0.0f, kDoorHigh);
        for (size_t k = 0; k < s.niches.size(); ++k) {
            const NichePlace& n = s.niches[k];
            const float face = n.side * s.I, back = n.side * (s.I + kNicheDeep);
            ShrineNiche niche;
            niche.box = f.Box(n.u - kNicheHalf, std::min(face, back), n.u + kNicheHalf, std::max(face, back), kNicheLo, kNicheHi);
            niche.glyph = f.P(n.u, back, kGlyph);
            niche.stand = f.P(n.u, n.side * (s.I - 1.25f), 0.0f);
            const float c0 = n.side * (s.I + kFace), c1 = n.side * (s.I + kFace + 1.0f);
            niche.core = f.Box(n.u - kNicheHalf, std::min(c0, c1), n.u + kNicheHalf, std::max(c0, c1), kNicheLo, kNicheHi);
            niche.element = s.elements[k % 2];
            t.niches.push_back(niche);
        }
        return t;
    }

    namespace landbuild {

        /// The tally shrine (structures.md "The tally shrine"). Its pad and plinth (the foundation rule), the hall and the
        /// vault's annex with bedrock cores, the roof slab and the slate roofs, the door, the vault door, the niches, the
        /// screen, the tally slab, the lights, and what the bench checks: the walk, the sight lines and the cores.
        void Builder::TallyShrine() {
            const ShrineShape s = ShapeOf(m_Hash);
            const float H = s.H, I = s.I, back = s.Back();
            const uint8_t granite = Or(m.granite, m.stone), core = Or(m.bedrock, granite), ashlar = Or(m.ashlar, m.stone);
            const uint8_t quoin = Or(m.graniteQuoin, granite), slate = Or(m.slate, m.planks), damp = Or(m.graniteDamp, granite);
            // The footprint: the plinth's lower step round the hall and the annex; the pad reaches kFront before it.
            const Footing foot = Foundation(back - 1.0f, -H - 1.0f, H + 1.0f, H + 1.0f, 0.5f, kFront, Support::Stone);
            const float P = foot.floor, F = P + kPlinth, E = F + kHigh, bottom = foot.bottom;
            m_Site.ground = F;
            // The building's floor is the plinth's top, the doors' sill: the footing the rule noted (its pad) becomes the
            // upper plinth round the hall and round the annex, at F (the bench's footing check reads the plinth's top).
            {
                const FortFooting pad = m_Site.plan.footings.back();
                m_Site.plan.footings.pop_back();
                Note(-H - 0.5f, -H - 0.5f, H + 0.5f, H + 0.5f, F, pad.lo, pad.hi);
                Note(back - 0.5f, -kAnnexHalf - 0.5f, -H - 0.5f, kAnnexHalf + 0.5f, F, pad.lo, pad.hi);
            }
            // The stepped plinth: 2 steps of 0.25 m round the hall and the annex; its top is the hall's floor.
            Box(-H - 1.0f, -H - 1.0f, H + 1.0f, H + 1.0f, bottom, P + 0.25f, granite);
            Box(back - 1.0f, -kAnnexHalf - 1.0f, -H, kAnnexHalf + 1.0f, bottom, P + 0.25f, granite);
            Box(-H - 0.5f, -H - 0.5f, H + 0.5f, H + 0.5f, bottom, F, granite);
            Box(back - 0.5f, -kAnnexHalf - 0.5f, -H, kAnnexHalf + 0.5f, bottom, F, granite);
            Box(-I, -I, I, I, F - 0.25f, F, ashlar);   // the hall's paving
            // The annex is solid to the vault's floor round a bedrock core (it reaches into the back wall's outer face, so
            // no way under the vault door leads past it).
            Box(back + kFace, -kAnnexHalf + kFace, -H + kFace, kAnnexHalf - kFace, bottom, F - 0.25f, core);
            // The hall's walls: ashlar faces round a bedrock core that reaches into the roof slab's core.
            Walls(H, H, 0.0f, kWall, bottom, E, ashlar);
            const float c0 = H - kFace - 1.0f, c1 = H - kFace;   // the core's band in each wall
            Box(c0, -c1, c1, c1, bottom, E + 0.5f, core);
            Box(-c1, -c1, -c0, c1, bottom, E + 0.5f, core);
            Box(-c0, c0, c0, c1, bottom, E + 0.5f, core);
            Box(-c0, -c1, c0, -c0, bottom, E + 0.5f, core);
            // The annex's walls round the vault, their cores joined to the hall's back wall core.
            Box(back, -kAnnexHalf, back + kWall, kAnnexHalf, bottom, F + kVaultHigh, ashlar);
            Box(back + kWall, kVaultHalf, -H, kAnnexHalf, bottom, F + kVaultHigh, ashlar);
            Box(back + kWall, -kAnnexHalf, -H, -kVaultHalf, bottom, F + kVaultHigh, ashlar);
            Box(back + kFace, -kAnnexHalf + kFace, back + kFace + 1.0f, kAnnexHalf - kFace, bottom, F + kVaultHigh + 0.5f, core);
            Box(back + kFace + 1.0f, kVaultHalf + kFace, -H + kFace, kAnnexHalf - kFace, bottom, F + kVaultHigh + 0.5f, core);
            Box(back + kFace + 1.0f, -kAnnexHalf + kFace, -H + kFace, -kVaultHalf - kFace, bottom, F + kVaultHigh + 0.5f, core);
            // The air of the hall and of the vault.
            Box(-I, -I, I, I, F, E, 0);
            Box(back + kWall, -kVaultHalf, -H, kVaultHalf, F, F + kVaultHigh, 0);
            // The roof slabs (structures.md open question 2: no way in through the roof), a bedrock core 0.25 m in.
            Box(-H, -H, H, H, E, E + 1.0f, granite);
            Box(-H + 0.25f, -H + 0.25f, H - 0.25f, H - 0.25f, E + 0.25f, E + 0.75f, core);
            Box(back, -kAnnexHalf, -H, kAnnexHalf, F + kVaultHigh, F + kVaultHigh + 1.0f, granite);
            Box(back + 0.25f, -kAnnexHalf + 0.25f, -H, kAnnexHalf - 0.25f, F + kVaultHigh + 0.25f, F + kVaultHigh + 0.75f, core);
            // Relief: quoins up the hall's corners and a cornice a voxel proud round the slab's top.
            const Faces hall{H, H, 0.0f};
            Quoins(hall, F, E, quoin);
            Course(hall, E + 0.75f, E + 1.0f, quoin);
            // The slate roofs: a pyramid over the hall, a gable over the annex (its ridge across the axis).
            Pyramid(0.0f, 0.0f, H + 0.375f, E + 1.0f, 0.5f, slate);
            // The gable's eave on the hall's side stops 0.5 m out from the back wall, clear of the pyramid's overhang (the
            // bench's roof centring reads what lies under the pyramid's eaves).
            Gable(-H - 0.5f * kAnnex - 0.25f, 0.0f, 0.5f * kAnnex - 0.25f, kAnnexHalf + 0.375f, F + kVaultHigh + 1.0f, 0.5f, slate);

            // The open door (structures.md "The types": the puzzle must be seen from outside), lined with granite.
            Box(H - kWall, -kDoorHalf - 0.25f, H, kDoorHalf + 0.25f, F, F + kDoorHigh + 0.25f, 0);
            Box(H - kWall, -kDoorHalf - 0.25f, H, -kDoorHalf, F, F + kDoorHigh, granite);
            Box(H - kWall, kDoorHalf, H, kDoorHalf + 0.25f, F, F + kDoorHigh, granite);
            Box(H - kWall, -kDoorHalf - 0.25f, H, kDoorHalf + 0.25f, F + kDoorHigh, F + kDoorHigh + 0.25f, granite);
            Proud(hall, 0, -kDoorHalf - 0.5f, -kDoorHalf - 0.25f, F, F + kDoorHigh + 0.5f, quoin);
            Proud(hall, 0, kDoorHalf + 0.25f, kDoorHalf + 0.5f, F, F + kDoorHigh + 0.5f, quoin);
            Proud(hall, 0, -kDoorHalf - 0.5f, kDoorHalf + 0.5f, F + kDoorHigh + 0.25f, F + kDoorHigh + 0.5f, quoin);
            Door(H - 0.5f * kWall, 0.0f, kDoorHalf, 0.5f * kWall, F, F + kDoorHigh);
            // The vault door through the back wall: [pz-5]'s Seal stands in it. Lined as the door; under it the back wall's
            // core stays bedrock.
            Box(-H, -kDoorHalf - 0.25f, -I, kDoorHalf + 0.25f, F, F + kVaultDoorHigh + 0.25f, 0);
            Box(-H, -kDoorHalf - 0.25f, -I, -kDoorHalf, F, F + kVaultDoorHigh, granite);
            Box(-H, kDoorHalf, -I, kDoorHalf + 0.25f, F, F + kVaultDoorHigh, granite);
            Box(-H, -kDoorHalf - 0.25f, -I, kDoorHalf + 0.25f, F + kVaultDoorHigh, F + kVaultDoorHigh + 0.25f, granite);
            Door(-H + 0.5f * kWall, 0.0f, kDoorHalf, 0.5f * kWall, F, F + kVaultDoorHigh);

            // The device niches: a recess in the inner face, its back lined with damp granite (where [pz-5]'s glyph
            // shows), a granite lintel over it; the bedrock core stays whole behind it.
            for (const NichePlace& n : s.niches) {
                const float face = n.side * I, backFace = n.side * (I + kNicheDeep), lining = n.side * (I + kFace);
                Box(n.u - kNicheHalf, std::min(face, backFace), n.u + kNicheHalf, std::max(face, backFace), F + kNicheLo, F + kNicheHi, 0);
                Box(n.u - kNicheHalf, std::min(backFace, lining), n.u + kNicheHalf, std::max(backFace, lining), F + kNicheLo, F + kNicheHi, damp);
                Box(n.u - kNicheHalf - 0.25f, std::min(face, lining), n.u + kNicheHalf + 0.25f, std::max(face, lining), F + kNicheHi, F + kNicheHi + 0.25f,
                    granite);
            }
            // The Screen layout's screen with its arch: a sheet of bedrock between faces of one voxel. The thicket that [pz-5]
            // puts into the arch is burned with a blast, and a screen that breaks would fall into the way.
            if (s.layout == ShrineLayout::Screen) {
                const auto wall = [&](float v0, float v1, float y0) {
                    Box(kScreenU0, v0, kScreenU1, v1, y0, E, ashlar);
                    Box(kScreenU0 + 0.125f, v0, kScreenU1 - 0.125f, v1, y0, E, core);
                };
                wall(-I, -kDoorHalf, F);
                wall(kDoorHalf, I, F);
                wall(-kDoorHalf, kDoorHalf, F + kDoorHigh);
                Door(0.5f * (kScreenU0 + kScreenU1), 0.0f, kDoorHalf, 0.5f * (kScreenU1 - kScreenU0), F, F + kDoorHigh);
            }
            // The tally slab at the vault's back, an iron tally plate on its front.
            const float vb = back + kWall;
            Box(vb, -0.75f, vb + 0.5f, 0.75f, F, F + 1.0f, granite);
            Box(vb + 0.5f, -0.5f, vb + 0.625f, 0.5f, F + 0.25f, F + 0.875f, m.iron);
            // The lights: a lantern on each side wall near the door, a torch over the tally slab.
            Lantern(I - 0.75f, I, 1.0f, F, 2.75f);
            Lantern(I - 0.75f, -I, -1.0f, F, 2.75f);
            Box(vb, -0.125f, vb + 0.25f, 0.125f, F + 2.0f, F + 2.25f, Or(m.torch, m.iron));
            Light(vb + 0.5f, 0.0f, F + 2.125f, glm::vec3(1.0f, 0.72f, 0.42f), 3.0f, 6.0f);

            // Steps down from a platform's edge; the walk starts on the ground past them (the footpath starts there too).
            const float edge = H + 1.0f + kFront;
            const float end = Steps(foot, edge, 0.0f, 1.25f, granite);
            const glm::vec2 from = W(end + 0.75f, 0.0f);
            m_Site.plan.walkFrom = glm::vec3(from.x, G(end + 0.75f, 0.0f), from.y);
            const auto target = [&](float u, float v) {
                const glm::vec2 p = W(u, v);
                m_Site.plan.walkTargets.emplace_back(p.x, F, p.y);
            };
            for (const NichePlace& n : s.niches) target(n.u, n.side * (I - 1.25f));
            target(-I + 1.25f, 0.0f);
            target(-H - 1.25f, 0.0f);
            // The sight lines (puzzles.md "Readability" 5) and the cores the bench checks.
            ShrineFrame f;
            f.at = m_Site.at;
            f.turn = m_Site.turn;
            f.floor = F;
            const glm::vec3 eye = f.P(I, 0.0f, kEye);
            for (size_t k = 0; k < s.niches.size(); ++k) {
                const NichePlace& n = s.niches[k];
                m_Site.plan.sights.push_back({eye, f.P(n.u, n.side * (I + kNicheDeep), kGlyph), "niche"});
                const float a = n.side * (I + kFace), b = n.side * (I + kFace + 1.0f);
                const TowerBox c = f.Box(n.u - kNicheHalf, std::min(a, b), n.u + kNicheHalf, std::max(a, b), kNicheLo, kNicheHi);
                m_Site.plan.cores.push_back({c.min, c.max});
            }
            m_Site.plan.sights.push_back({eye, f.P(-I, 0.0f, 1.25f), "vault"});
            for (const TowerBox& c : {f.Box(back + kFace, -kVaultHalf, back + kFace + 1.0f, kVaultHalf, 0.0f, kVaultHigh),
                                      f.Box(-1.0f, -1.0f, 1.0f, 1.0f, kHigh + 0.25f, kHigh + 0.75f)})
                m_Site.plan.cores.push_back({c.min, c.max});
        }

        /// A piece of footpath: a gravel bed 1.5 m wide along its line (the planner's points every 2 m on the natural
        /// ground; the bench's: 12 m along +u), cut or filled to the line with a stone kerb where it stands on fill.
        void Builder::Footpath() {
            std::vector<glm::vec3> line;
            if (m_Path != nullptr) line = *m_Path;
            else
                for (float u = -6.0f; u <= 6.01f; u += 2.0f) {
                    const glm::vec2 p = W(u, 0.0f);
                    line.emplace_back(p.x, p.y, LandHeight(m_Map, m_Land, p.x, p.y));
                }
            if (line.size() < 2) return;
            FortRecord r;
            r.shape = FortShape::Road;
            r.id = Or(m.stone, m.dirt);
            r.fill = Or(m.dirt, m.stone);
            r.cover = Or(m.gravel, m.dirt);
            r.half = 0.75f;
            glm::vec2 lo(1.0e30f), hi(-1.0e30f);
            float yLo = 1.0e30f, yHi = -1.0e30f;
            for (const glm::vec3& p : line) {
                r.points.push_back(p);
                ++r.corners;
                lo = glm::min(lo, glm::vec2(p.x, p.y));
                hi = glm::max(hi, glm::vec2(p.x, p.y));
                yLo = std::min(yLo, p.z);
                yHi = std::max(yHi, p.z);
            }
            const float reach = r.half + 1.0f;
            for (float z = lo.y - reach; z <= hi.y + reach + 0.01f; z += 0.5f)
                for (float x = lo.x - reach; x <= hi.x + reach + 0.01f; x += 0.5f) {
                    const float g = LandHeight(m_Map, m_Land, x, z);
                    yLo = std::min(yLo, g);
                    yHi = std::max(yHi, g);
                }
            SetFortBounds(r, vs, lo - reach, hi + reach, yLo - 1.5f, yHi + 1.0f);
            // The site's ground: the line's lowest point (the bounds reach 1.5 m under the lowest ground round it).
            m_Site.ground = line.front().z;
            for (const glm::vec3& p : line) m_Site.ground = std::min(m_Site.ground, p.z);
            Add(r);
        }
    }
}

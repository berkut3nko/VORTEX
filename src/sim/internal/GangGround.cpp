module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.math;
import vortex.voxel;
import :castplan;

// [foe-7] What the gang does to the ground (engine/docs/design/enemies.md "[foe-7]: the counters and the ground"): a fire
// pot's burning pitch, and the cold that quenches it. World operations only: every peer applies the same integers.

namespace vortex::sim {
    using namespace castplan;

    namespace {
        constexpr double kPitchMetres = 1.75;       // the pitch's disc (the ring that hurts is 2.5 m)
        constexpr double kStepMetres = 1.0;         // the disc follows the floor this far up or down from the landing
    }

    std::optional<AppliedOp> LightGangFire(Simulation& simulation, CastContext& ctx, std::span<const SpellTarget> targets, const glm::vec3& at) {
        voxel::World& world = simulation.World();
        if (!simulation.Config().spread) return std::nullopt;   // with no fire rule the pitch would never burn out
        const double vs = static_cast<double>(world.VoxelSize());
        const glm::ivec3 middle = world.WorldToVoxel(glm::dvec3(at) + glm::dvec3(0.0, 0.5 * vs, 0.0));
        const int32_t r = static_cast<int32_t>(kPitchMetres / vs), step = static_cast<int32_t>(kStepMetres / vs);
        const glm::ivec3 lo = middle - glm::ivec3(r, step, r), hi = middle + glm::ivec3(r + 1, step + 1, r + 1);
        for (const SpawnArea& spawn : ctx.spawns)   // no fire lights in any team's spawn area
            if (BoxesMeet(lo, hi, spawn.min, spawn.max)) return std::nullopt;
        if (ctx.registry.LiveVoxels(0) + static_cast<uint32_t>(4 * r * r) > kMaxConjuredPerRegion) return std::nullopt;
        VoxelCache cache(world, ctx.walls);
        const FillGuard guard(simulation, ctx.tuning, targets, lo, hi - glm::ivec3(1));
        std::vector<glm::ivec3> cells;
        for (int32_t z = -r; z <= r; ++z)
            for (int32_t x = -r; x <= r; ++x) {
                if (x * x + z * z > r * r) continue;
                glm::ivec3 ground;
                const glm::ivec3 column = middle + glm::ivec3(x, 0, z);
                if (!GroundUnder(cache, column, step, step, ground)) continue;
                const glm::ivec3 cell = ground + glm::ivec3(0, 1, 0);
                if (cache.Get(cell) == 0 && !guard.Takes(cell)) cells.push_back(cell);
            }
        if (cells.empty()) return std::nullopt;
        glm::ivec3 min, max;
        CellBox(cells, min, max);
        voxel::VoxelMask mask(max - min);
        for (const glm::ivec3& c : cells) mask.Set(c - min, true);
        AppliedOp pitch;
        pitch.op = WorldOp::MapMasked(voxel::Map_Pitch, min, std::move(mask));
        pitch.result = ApplyOp(world, pitch.op, &pitch.edits);
        // The fire rule burns it out from now on; the owner's expiry is the backstop, as for a Pitchfall.
        KnitOwnerInfo owner;
        owner.expiryMap = voxel::Map_Unknit;
        owner.spell = kSpellCount;   // no spell's: the hazard scan leaves it out, the pot's ring does the damage
        owner.dueTick = simulation.Tick() + kPitchBackstopTicks;
        if (!pitch.edits.empty()) ctx.registry.Record(ctx.registry.NewOwner(owner), pitch.edits, simulation.Materials());
        return pitch;
    }

    bool KegCarves(const glm::vec3& at, std::span<const glm::vec2> wakes) {
        const float reach = kKegWakeMetres + kKegCarveMetres;
        for (const glm::vec2& w : wakes)
            if (glm::length(glm::vec2(at.x, at.z) - w) < reach) return false;
        return true;
    }

    std::optional<AppliedOp> QuenchGangFire(Simulation& simulation, const glm::vec3& at) {
        const voxel::World& world = simulation.World();
        const double vs = static_cast<double>(world.VoxelSize());
        const voxel::SphereQ sphere = voxel::QuantizeSphere(glm::dvec3(at) / vs, static_cast<double>(GangItemRadius(GangItem::FirePot)) / vs);
        voxel::ShapeQ shape;
        shape.kind = voxel::kShapeSphere;
        shape.a = sphere.center;
        shape.radiusQ = sphere.radius;
        AppliedOp applied;
        applied.op = WorldOp::Map(voxel::Map_Douse, shape);
        applied.result = ApplyOp(simulation.World(), applied.op, &applied.edits);
        if (applied.result.Complete() && applied.edits.empty()) return std::nullopt;
        return applied;
    }
}

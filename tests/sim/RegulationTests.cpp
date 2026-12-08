// Spell regulation (docs/design/magic.md "Regulation", fight.md "Regulation"): the stone each destructive cast
// removes from a wall (air or knit where stone or planks stood) and the health each hit takes, measured on one yard so the documented figures stay true.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <utility>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr double kEye = 1.62;
    constexpr float kVs = 0.125f;
    constexpr int G = 96;   // flat ground: voxels y < 96, its top at 12 m
    constexpr double kGround = G * 0.125;

    sim::SimulationConfig RegulationConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVs;
        config.world.windowSize = {8, 6, 8};
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    /// A wall 8 m deep in front of the caster; a voxel of it that is now air, or knit in a carved socket, was removed
    /// (rime and heat change a voxel's id but remove nothing).
    struct WallYard {
        WallYard(int wallX, bool planks) : simulation(RegulationConfig()), lo(wallX, G, -32), hi(wallX + 64, G + 32, 32) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(G, ids.grass, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
            const voxel::WorldMaterials& m = simulation.WorldMaterialIds();
            simulation.World().FillBox(lo, hi, planks ? m.planks : m.stone);
            table = sim::BuildSpellTable(kVs);
            ctx.walls = sim::WindowWalls(simulation.World());
        }

        /// Casts `spell` level at the wall and runs its follow-ups for one second after the flight.
        uint32_t CastAndCount(sim::SpellId spell, uint16_t charge = 1000) {
            sim::SpellCast c;
            c.player = 1;
            c.team = 1;
            c.spell = spell;
            c.chargePermille = charge;
            c.eye = Eye();
            c.dir = glm::vec3(1.0f, 0.0f, 0.0f);
            const sim::CastSpellResult r = sim::CastSpell(simulation, table, c, ctx, {});
            EXPECT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
            const uint32_t last = simulation.Tick() + r.flightTicks + 60;
            while (simulation.Tick() <= last) {
                sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
                simulation.StepPhysics();
                if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            }
            return Removed();
        }

        uint32_t Removed() {
            const uint8_t knit = simulation.WorldMaterialIds().knitIron;
            uint32_t n = 0;
            for (int z = lo.z; z < hi.z; ++z)
                for (int y = lo.y; y < hi.y; ++y)
                    for (int x = lo.x; x < hi.x; ++x) {
                        const uint8_t id = simulation.World().GetVoxel({x, y, z});
                        n += id == 0 || id == knit ? 1u : 0u;
                    }
            return n;
        }

        static glm::dvec3 Eye() { return {0.0625, kGround + kEye, 0.0625}; }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        glm::ivec3 lo, hi;
        bool initialized = false;
    };
}

// The left-click blast at the wall's face and every spell that carves stone (fight.md and magic.md "Regulation"): the
// blast keeps the regulation of 2026-12-01 (radius 1 m); since the owner's revision of the same day every carving bar
// spell removes at least what it removed before the regulation.
TEST(Regulation, DestructiveCastsRemoveTheDocumentedStone) {
    uint32_t blastRemoved = 0;
    {
        WallYard yard(32, false);   // the face at 4 m
        ASSERT_TRUE(yard.initialized);
        const sim::PlayerTuning tuning;
        const glm::dvec3 hit(4.0, kGround + kEye, 0.0625);
        const sim::BlastResult blast =
            sim::BlastAt(yard.simulation, voxel::QuantizeSphere(hit / static_cast<double>(kVs), static_cast<double>(tuning.castRadius / kVs)),
                         voxel::QuantizePower(tuning.castPower), yard.simulation.WorldMaterialIds().stone);
        ASSERT_FALSE(blast.ops.empty());
        blastRemoved = yard.Removed();
        std::printf("regulation: blast removed %u voxels\n", blastRemoved);
        EXPECT_GT(blastRemoved, 1000u);
        EXPECT_LE(blastRemoved, 1200u);
    }
    struct Case {
        sim::SpellId spell;
        const char* name;
        int wallX;
        bool planks;
        uint32_t least;   ///< removed before the regulation
        uint16_t charge = 1000;
    };
    // Meltdown Beam is spell 9 at a full charge (under it the Fireball, the basic spell: a small crater, no regulation).
    const Case cases[] = {
        {sim::kRebarLance, "rebar lance", 32, false, 138},
        {sim::kMeltdownBeam, "meltdown beam (a full charge)", 32, false, 294, 1300},
        {sim::kMeltdownBeam, "fireball (a tap of spell 9)", 32, false, 100},
        {sim::kShatterSpike, "shatter spike", 32, false, 55},
        {sim::kPunch, "punch (planks)", 12, true, 449},
    };
    for (const Case& c : cases) {
        WallYard yard(c.wallX, c.planks);
        ASSERT_TRUE(yard.initialized);
        const uint32_t removed = yard.CastAndCount(c.spell, c.charge);
        std::printf("regulation: %s removed %u voxels\n", c.name, removed);
        EXPECT_GE(removed, c.least) << c.name;
    }
}

// The health one cast takes from one player: the blast's centre, and for every spell its direct, zone, splash and
// scorch damage plus the Burning it starts. Every offensive bar spell takes more than one blast; no spell takes less
// than before the regulation. The click-to-effect time at 15 m (the projectile's flight and, for zone damage, the
// zone lead) and the mana are printed for the design's table.
TEST(Regulation, BarSpellsHitHarderThanTheBlast) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    const sim::FightRules rules;
    std::printf("regulation: blast centre %d, 0 flight ticks\n", rules.blast.centre);
    EXPECT_EQ(rules.blast.centre, 42);
    const auto PerCast = [&t](sim::SpellId s) {
        const sim::SpellDef& d = t.spells[s];
        return uint32_t{d.directDamage} + d.zoneDamage + d.splashDamage + d.scorchDamage + uint32_t{d.burnTicks} * t.burnHpPerSecond / 60u;
    };
    for (sim::SpellId s = 0; s < 16; ++s) {
        const sim::SpellDef& d = t.spells[s];
        const uint32_t speed = t.forms[static_cast<size_t>(sim::FormOf(s))].speedMs;
        const uint32_t flight = d.noProjectile || speed == 0 ? 0u : std::min<uint32_t>((15u * 60u + speed - 1u) / speed, t.maxFlightTicks);
        const uint32_t zone = d.zoneDamage > 0 ? std::max<uint32_t>(flight, t.zoneLeadTicks) : flight;
        std::printf("regulation: spell %u: %u per cast (direct %u zone %u splash %u scorch %u burn %u ticks), flight %u ticks, damage at %u ticks, mana %u\n",
                    s, PerCast(s), d.directDamage, d.zoneDamage, d.splashDamage, d.scorchDamage, d.burnTicks, flight, zone, (d.manaCost + 59u) / 60u);
    }
    // Before the regulation of 2026-12-01.
    const std::pair<sim::SpellId, uint32_t> before[] = {
        {sim::kMoltenPour, 20}, {sim::kPitchfall, 20}, {sim::kMeteorLeap, 15},  {sim::kRuneTrap, 15}, {sim::kWildfire, 20},
        {sim::kPermafrostClimb, 15}, {sim::kRebarLance, 30}, {sim::kMeltdownBeam, 45}, {sim::kShatterSpike, 25},
        {sim::kFirestormSweep, 15}, {sim::kPunch, 25}, {sim::kFlashFreeze, 10}};
    for (const auto& [s, old] : before) {
        const sim::SpellDef& d = t.spells[s];
        EXPECT_GE(uint32_t{d.directDamage} + d.zoneDamage + d.splashDamage + d.scorchDamage, old) << int(s);
    }
    const sim::SpellId offensive[] = {sim::kRebarLance, sim::kMeltdownBeam, sim::kShatterSpike, sim::kFirestormSweep,
                                      sim::kPitchfall,  sim::kPunch,        sim::kMeteorLeap,   sim::kWildfire};
    for (const sim::SpellId s : offensive) EXPECT_GT(PerCast(s), static_cast<uint32_t>(rules.blast.centre)) << int(s);
    // The Fireball (spell 9 under a full charge; the owner's LMB rework of 2026-12-08) is the basic spell: it hits lighter
    // than the old blast, for a fifth of the cheapest bar spell's mana, so it is spammed, not saved.
    const sim::SpellDef& f = t.fireball;
    const uint32_t fireball = uint32_t{f.directDamage} + f.zoneDamage + f.splashDamage + f.scorchDamage + uint32_t{f.burnTicks} * t.burnHpPerSecond / 60u;
    std::printf("regulation: fireball: %u per cast (splash %u burn %u ticks), %u m/s, mana %u\n", fireball, f.splashDamage, f.burnTicks, f.speedMs,
                (f.manaCost + 59u) / 60u);
    EXPECT_LT(fireball, static_cast<uint32_t>(rules.blast.centre));
    EXPECT_GE(fireball, 20u);
    EXPECT_LE(f.manaCost, 5u * 60u);
    EXPECT_EQ(t.fireballBelowPermille, t.chargeMaxPermille) << "only a full charge casts the beam";
    std::printf("regulation: pitch %u/s, burning %u/s, hazard cap %u/s, mana %u back per second\n", t.pitchHpPerSecond, t.burnHpPerSecond,
                t.hazardCapHpPerSecond, t.manaPerTick);
    EXPECT_GE(t.hazardCapHpPerSecond, 15u);
}

// Falls under 8 m take nothing, and no fall takes more than 25.
TEST(Regulation, FallsUnderEightMetresAreFreeAndAnyFallTakesAtMost25) {
    const sim::FightRules rules;
    const auto Speed = [](double metres) { return -static_cast<float>(std::sqrt(2.0 * 9.81 * metres)); };
    EXPECT_EQ(sim::FallDamage(rules, Speed(7.9)), 0);
    EXPECT_GT(sim::FallDamage(rules, Speed(9.0)), 0);
    EXPECT_LE(sim::FallDamage(rules, Speed(60.0)), 25);
    EXPECT_EQ(sim::FallDamage(rules, -200.0f), 25);
    for (const double m : {8.0, 10.0, 12.0, 16.0, 20.0, 40.0})
        std::printf("regulation: a fall of %.0f m takes %d\n", m, sim::FallDamage(rules, Speed(m)));
}

// The charge (magic.md "Charged casts"): a hold under 12 ticks is a tap, 2 s (120 ticks) or more is +30 %, linear between,
// integers only; a charged spell scales its damage and its areas and keeps its mana cost.
TEST(Regulation, AChargeScalesTheSpellFromATapToThirtyPercentAtTwoSeconds) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    EXPECT_EQ(sim::ChargePermille(t, 0), 1000);
    EXPECT_EQ(sim::ChargePermille(t, 11), 1000) << "a tap";
    EXPECT_EQ(sim::ChargePermille(t, 12), 1000);
    EXPECT_EQ(sim::ChargePermille(t, 66), 1150) << "half way";
    EXPECT_EQ(sim::ChargePermille(t, 119), 1297);
    EXPECT_EQ(sim::ChargePermille(t, 120), 1300);
    EXPECT_EQ(sim::ChargePermille(t, 255), 1300) << "the cap";
    uint16_t last = 1000;
    for (uint32_t ticks = 0; ticks <= 130; ++ticks) {
        const uint16_t p = sim::ChargePermille(t, ticks);
        EXPECT_GE(p, last) << ticks;
        last = p;
    }
    EXPECT_FLOAT_EQ(sim::ChargeFraction(t, 5), 0.0f);
    EXPECT_FLOAT_EQ(sim::ChargeFraction(t, 120), 1.0f);

    const sim::SpellDef& lance = t.spells[sim::kRebarLance];
    const sim::SpellDef tap = sim::ChargedSpell(lance, 1000);
    EXPECT_EQ(tap.directDamage, lance.directDamage);
    EXPECT_EQ(tap.zone.radiusQ, lance.zone.radiusQ);
    const sim::SpellDef full = sim::ChargedSpell(lance, 1300);
    EXPECT_EQ(full.directDamage, lance.directDamage * 1300u / 1000u);
    EXPECT_EQ(full.zone.radiusQ, lance.zone.radiusQ * 1300u / 1000u);
    EXPECT_EQ(full.manaCost, lance.manaCost) << "the mana cost does not change";
    const sim::SpellDef& freeze = t.spells[sim::kFlashFreeze];
    const sim::SpellDef frozen = sim::ChargedSpell(freeze, 1300);
    EXPECT_EQ(frozen.floeRadiusQ, freeze.floeRadiusQ * 1300u / 1000u);
    EXPECT_EQ(frozen.burstDiscRadius, freeze.burstDiscRadius * 1300u / 1000u);
    EXPECT_EQ(frozen.zone.durationTicks, freeze.zone.durationTicks) << "durations stay";
    EXPECT_NE(sim::SpellTableHash(t), [&] {
        sim::SpellTable other = t;
        other.chargeMaxPermille = 1250;
        return sim::SpellTableHash(other);
    }()) << "the charge is in buildHash";
}

// No single spell kills from full health, at full charge: its direct, zone, splash and scorch damage plus its Burning.
TEST(Regulation, NoSingleSpellKillsFromFullHealthAtFullCharge) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    const sim::FightRules rules;
    const uint16_t full = sim::ChargePermille(t, t.chargeFullTicks);
    EXPECT_EQ(full, 1300);
    for (sim::SpellId s = 0; s < 16; ++s) {
        const sim::SpellDef d = sim::ChargedSpell(t.spells[s], full);
        const uint32_t total = uint32_t{d.directDamage} + d.zoneDamage + d.splashDamage + d.scorchDamage + uint32_t{d.burnTicks} * t.burnHpPerSecond / 60u;
        std::printf("regulation: spell %u at full charge: %u\n", s, total);
        EXPECT_LT(total, static_cast<uint32_t>(rules.maxHealth)) << int(s);
    }
    // The Fireball at its largest charge (one permille under the beam's).
    const sim::SpellDef f = sim::ChargedSpell(t.fireball, static_cast<uint16_t>(t.fireballBelowPermille - 1u));
    const uint32_t fireball = uint32_t{f.directDamage} + f.zoneDamage + f.splashDamage + f.scorchDamage + uint32_t{f.burnTicks} * t.burnHpPerSecond / 60u;
    std::printf("regulation: the fireball at its largest charge: %u\n", fireball);
    EXPECT_LT(fireball, static_cast<uint32_t>(rules.maxHealth));
}

// The area raise of 2026-12-04 (+25 %): the offensive spells' areas grew, the build spells and the blast kept theirs.
TEST(Regulation, OffensiveAreasGrewAQuarter) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    const auto M = [](double metres) { return static_cast<uint16_t>(std::lround(metres / 0.125 * 16.0)); };
    EXPECT_EQ(t.spells[sim::kRebarLance].zone.radiusQ, M(0.625));
    EXPECT_EQ(t.spells[sim::kRuneTrap].zone.radiusQ, M(1.875));
    EXPECT_EQ(t.spells[sim::kRuneTrap].burstRadiusQ, M(2.5));
    EXPECT_EQ(t.spells[sim::kPitchfall].splashRadiusQ, M(1.25));
    EXPECT_EQ(t.spells[sim::kMeltdownBeam].heatRadiusQ, 80);
    EXPECT_EQ(t.spells[sim::kMeltdownBeam].directDamage, 56);
    EXPECT_EQ(t.spells[sim::kFirestormSweep].drawHalfWidthQ, M(2.5));
    EXPECT_EQ(t.spells[sim::kMeteorLeap].zone.radiusQ, M(3.125));
    EXPECT_EQ(t.spells[sim::kMeteorLeap].shatterRadiusQ, M(2.5));
    EXPECT_EQ(t.spells[sim::kPunch].zone.radiusQ, M(1.25));
    EXPECT_EQ(t.spells[sim::kShatterSpike].zone.radiusQ, M(1.25));
    EXPECT_EQ(t.spells[sim::kFlashFreeze].floeRadiusQ, M(3.75));
    EXPECT_EQ(t.spells[sim::kFlashFreeze].zone.radiusQ, M(3.75));
    EXPECT_EQ(sim::FightRules{}.blast.centre, 42) << "the blast keeps its regulation";
    const sim::PlayerTuning tuning;
    EXPECT_FLOAT_EQ(tuning.castRadius, 1.0f) << "the blast's radius stays 1 m";
}

// Spell regulation (docs/design/magic.md "Regulation", fight.md "Regulation"): the stone each destructive cast
// removes from a wall (air or knit where stone or planks stood) and the health each hit takes, measured on one yard so the documented figures stay true.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iterator>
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
        uint32_t CastAndCount(sim::SpellId spell, uint16_t charge = 1000, sim::CastSpellResult* result = nullptr, uint64_t* followUp = nullptr) {
            sim::SpellCast c;
            c.player = 1;
            c.team = 1;
            c.spell = spell;
            c.chargePermille = charge;
            c.eye = Eye();
            c.dir = glm::vec3(1.0f, 0.0f, 0.0f);
            const sim::CastSpellResult r = sim::CastSpell(simulation, table, c, ctx, {});
            EXPECT_EQ(r.refusal, sim::SpellRefusal::None) << sim::ToString(r.refusal);
            if (result != nullptr) *result = r;
            const uint32_t last = simulation.Tick() + r.flightTicks + 60;
            while (simulation.Tick() <= last) {
                const sim::ScheduledResult s = sim::RunScheduled(simulation, table, ctx, simulation.Tick(), {});
                if (followUp != nullptr)
                    for (const sim::BlastResult& g : s.groups) *followUp = std::max(*followUp, sim::CastWorkOf(g).Total());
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

        uint64_t Hash() {
            const voxel::World& w = simulation.World();
            return voxel::WorldHash(w, w.WindowMinChunk(), w.WindowMinChunk() + w.WindowSize()).hash;
        }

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
    // Spell 9 is the Fireball, the basic spell: a small crater, no regulation (the Meltdown Beam went on 2026-12-09).
    const Case cases[] = {
        {sim::kRebarLance, "rebar lance", 32, false, 138},
        {sim::kFireball, "fireball (a tap)", 32, false, 100},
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
    // Before the regulation of 2026-12-01. Ice Peaks (spell 7 since 2026-12-14) hurts only by its Frost over time.
    const std::pair<sim::SpellId, uint32_t> before[] = {
        {sim::kMoltenPour, 20}, {sim::kPitchfall, 20}, {sim::kMeteorLeap, 15},  {sim::kRuneTrap, 15}, {sim::kWildfire, 20},
        {sim::kRebarLance, 30}, {sim::kShatterSpike, 25},
        {sim::kFirestormSweep, 15}, {sim::kPunch, 25}, {sim::kFlashFreeze, 10}};
    for (const auto& [s, old] : before) {
        const sim::SpellDef& d = t.spells[s];
        EXPECT_GE(uint32_t{d.directDamage} + d.zoneDamage + d.splashDamage + d.scorchDamage, old) << int(s);
    }
    const sim::SpellId offensive[] = {sim::kRebarLance, sim::kShatterSpike, sim::kFirestormSweep,
                                      sim::kPitchfall,  sim::kPunch,        sim::kMeteorLeap,   sim::kWildfire};
    for (const sim::SpellId s : offensive) EXPECT_GT(PerCast(s), static_cast<uint32_t>(rules.blast.centre)) << int(s);
    // The Fireball (spell 9; the owner's LMB rework of 2026-12-08) is the basic spell: it hits lighter than the old blast,
    // for a third of the cheapest bar spell's mana, so it is spammed, not saved.
    const sim::SpellDef& f = t.spells[sim::kFireball];
    const uint32_t fireball = uint32_t{f.directDamage} + f.zoneDamage + f.splashDamage + f.scorchDamage + uint32_t{f.burnTicks} * t.burnHpPerSecond / 60u;
    std::printf("regulation: fireball: %u per cast (splash %u burn %u ticks), %u m/s, mana %u\n", fireball, f.splashDamage, f.burnTicks, f.speedMs,
                (f.manaCost + 59u) / 60u);
    EXPECT_LT(fireball, static_cast<uint32_t>(rules.blast.centre));
    EXPECT_GE(fireball, 20u);
    EXPECT_LE(f.manaCost, 10u * 60u);   // [foe-1]: 10 with the regeneration delay (5 before)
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

// No single spell kills from full health, at full charge or overcharged (magic.md "The overcharge"): its direct, zone,
// splash and scorch damage plus its Burning, at the largest scale a hold gives it.
TEST(Regulation, NoSingleSpellKillsFromFullHealthAtFullCharge) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    const sim::FightRules rules;
    EXPECT_EQ(sim::ChargePermille(t, t.chargeFullTicks), 1300);
    for (sim::SpellId s = 0; s < 16; ++s) {
        const uint16_t largest = sim::CastPermille(t, s, 255);
        const sim::SpellDef d = sim::ChargedDef(t, s, largest);   // the Fireball by its charge curve ([foe-1])
        const uint32_t total = uint32_t{d.directDamage} + d.zoneDamage + d.splashDamage + d.scorchDamage + uint32_t{d.burnTicks} * t.burnHpPerSecond / 60u;
        std::printf("regulation: spell %u at %u permille: %u\n", s, largest, total);
        EXPECT_LT(total, static_cast<uint32_t>(rules.maxHealth)) << int(s);
    }
}

// The area raise of 2026-12-04 (+25 %): the offensive spells' areas grew, the build spells and the blast kept theirs.
TEST(Regulation, OffensiveAreasGrewAQuarter) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    const auto M = [](double metres) { return static_cast<uint16_t>(std::lround(metres / 0.125 * 16.0)); };
    EXPECT_EQ(t.spells[sim::kRebarLance].zone.radiusQ, M(0.625));
    EXPECT_EQ(t.spells[sim::kRuneTrap].zone.radiusQ, M(1.875));
    EXPECT_EQ(t.spells[sim::kRuneTrap].burstRadiusQ, M(2.5));
    EXPECT_EQ(t.spells[sim::kPitchfall].splashRadiusQ, M(1.25));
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

// --- The overcharge (magic.md "The overcharge", the owner's request of 2026-12-09) ------------------------------------

namespace {
    /// The spells that overcharge: the bar spells that fire at the press, but the Dash.
    constexpr sim::SpellId kOvercharging[] = {sim::kPitchfall, sim::kMeteorLeap, sim::kRuneTrap, sim::kRebarLance,
                                              sim::kFireball,  sim::kShatterSpike, sim::kPunch};
    bool OverchargingSpell(sim::SpellId s) { return std::find(std::begin(kOvercharging), std::end(kOvercharging), s) != std::end(kOvercharging); }

    uint32_t DamageOf(const sim::SpellTable& t, const sim::SpellDef& d) {
        return uint32_t{d.directDamage} + d.zoneDamage + d.splashDamage + d.scorchDamage + uint32_t{d.burnTicks} * t.burnHpPerSecond / 60u;
    }

    uint32_t HitOf(const sim::SpellDef& d) { return uint32_t{d.directDamage} + d.zoneDamage + d.splashDamage + d.scorchDamage; }
}

// The table names every spell that overcharges at 1500; the drawn spells (Molten Pour, Rising Spire, Wildfire, Updraft,
// Ice Peaks, Barricade Wave, Firestorm Sweep, Flash Freeze), the Dash and the spells not built do not; it is in
// buildHash.
TEST(Overcharge, TheTableNamesTheSpellsThatOvercharge) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    for (sim::SpellId s = 0; s < sim::kSpellCount; ++s) {
        EXPECT_EQ(t.overchargePermille[s], OverchargingSpell(s) ? 1500 : 0) << int(s);
        EXPECT_EQ(sim::Overcharges(t, s), OverchargingSpell(s)) << int(s);
    }
    EXPECT_FALSE(sim::Overcharges(t, sim::kSpellCount)) << "an id out of the table";
    sim::SpellTable other = t;
    other.overchargePermille[sim::kFireball] = 1400;
    EXPECT_NE(sim::SpellTableHash(t), sim::SpellTableHash(other)) << "the overcharge is in buildHash";
}

// The overcharge comes at exactly 120 ticks held (2 s at 60 Hz), not at 119: 119 is the charge's 1297, 120 is 1500.
TEST(Overcharge, ComesAtExactly120TicksAndNotAt119) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    ASSERT_EQ(t.chargeFullTicks, 120);
    for (const sim::SpellId s : kOvercharging) {
        EXPECT_FALSE(sim::Overcharged(t, s, 119)) << int(s);
        EXPECT_TRUE(sim::Overcharged(t, s, 120)) << int(s);
        EXPECT_TRUE(sim::Overcharged(t, s, 255)) << int(s);
        if (sim::ChargeCurveOf(t, s) != nullptr) continue;   // the Fireball: its curve (FireballCurve.*)
        EXPECT_EQ(sim::CastPermille(t, s, 0), 1000) << int(s);
        EXPECT_EQ(sim::CastPermille(t, s, 11), 1000) << "a tap: " << int(s);
        EXPECT_EQ(sim::CastPermille(t, s, 66), 1150) << int(s);
        EXPECT_EQ(sim::CastPermille(t, s, 119), 1297) << int(s);
        EXPECT_EQ(sim::CastPermille(t, s, 120), 1500) << int(s);
        EXPECT_EQ(sim::CastPermille(t, s, 255), 1500) << "the cap: " << int(s);
    }
}

// The drawn spells and the Dash are unchanged: a hold of any length casts them as the charge did before (1300 at most),
// and their definition held 255 ticks equals the fully charged one.
TEST(Overcharge, DrawnSpellsAreUnchanged) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    for (sim::SpellId s = 0; s < 16; ++s) {
        if (OverchargingSpell(s)) continue;
        for (const uint32_t ticks : {0u, 11u, 66u, 119u, 120u, 200u, 255u}) {
            EXPECT_EQ(sim::CastPermille(t, s, ticks), sim::ChargePermille(t, ticks)) << int(s) << " " << ticks;
            EXPECT_FALSE(sim::Overcharged(t, s, ticks)) << int(s) << " " << ticks;
        }
        const sim::SpellDef held = sim::ChargedSpell(t.spells[s], sim::CastPermille(t, s, 255));
        const sim::SpellDef full = sim::ChargedSpell(t.spells[s], t.chargeMaxPermille);
        EXPECT_EQ(DamageOf(t, held), DamageOf(t, full)) << int(s);
        EXPECT_EQ(held.zone.radiusQ, full.zone.radiusQ) << int(s);
        EXPECT_EQ(held.pierceBudget, full.pierceBudget) << int(s);
        EXPECT_EQ(held.fillCap, full.fillCap) << int(s);
        EXPECT_EQ(held.burstDiscRadius, full.burstDiscRadius) << int(s);
    }
}

// The same mana: an overcharged definition costs what a tap costs, SpellManaCost has no charge, and a cast's charged
// mana is the tap's.
TEST(Overcharge, CostsTheSameMana) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    for (const sim::SpellId s : kOvercharging) {
        if (sim::ChargeCurveOf(t, s) != nullptr) continue;   // the Fireball pays its curve's mana (FireballCurve.*)
        EXPECT_EQ(sim::ChargedSpell(t.spells[s], 1500).manaCost, t.spells[s].manaCost) << int(s);
        EXPECT_EQ(sim::SpellManaCost(t, s, {}), t.spells[s].manaCost) << int(s);
    }
    for (const sim::SpellId s : {sim::kRebarLance, sim::kShatterSpike}) {
        sim::CastSpellResult tap, over;
        {
            WallYard yard(32, false);
            ASSERT_TRUE(yard.initialized);
            yard.CastAndCount(s, 1000, &tap);
        }
        {
            WallYard yard(32, false);
            ASSERT_TRUE(yard.initialized);
            yard.CastAndCount(s, sim::CastPermille(yard.table, s, 120), &over);
        }
        EXPECT_EQ(over.manaCost, tap.manaCost) << int(s);
        EXPECT_EQ(over.manaCost, t.spells[s].manaCost) << int(s);
    }
}

// Each overcharging spell is about 1.5 times as great: its hit at least 1.45 times the tap's and at most 1.5 times
// (Burning, a duration, stays); every area 1.5 times (rounded down); the bores and the blasts remove at least 1.5 times
// the tap's stone (a wider and longer bore, a larger sphere: more than 1.5 times the volume).
TEST(Overcharge, EachSpellIsAboutHalfAgainAsGreat) {
    const sim::SpellTable t = sim::BuildSpellTable(kVs);
    for (const sim::SpellId s : kOvercharging) {
        if (sim::ChargeCurveOf(t, s) != nullptr) continue;   // the Fireball grows by its curve (FireballCurve.*)
        const sim::SpellDef& tap = t.spells[s];
        const sim::SpellDef over = sim::ChargedSpell(tap, sim::CastPermille(t, s, 120));
        std::printf("overcharge: spell %u hit %u -> %u (with Burning %u -> %u)\n", s, HitOf(tap), HitOf(over), DamageOf(t, tap), DamageOf(t, over));
        EXPECT_GE(HitOf(over) * 100u, HitOf(tap) * 145u) << int(s);
        EXPECT_LE(HitOf(over) * 2u, HitOf(tap) * 3u) << int(s);
        const std::pair<uint16_t, uint16_t> areas[] = {{tap.zone.radiusQ, over.zone.radiusQ},         {tap.splashRadiusQ, over.splashRadiusQ},
                                                       {tap.blowRadiusQ, over.blowRadiusQ},           {tap.heatRadiusQ, over.heatRadiusQ},
                                                       {tap.burstRadiusQ, over.burstRadiusQ},         {tap.pierceRadiusQ, over.pierceRadiusQ},
                                                       {tap.shatterRadiusQ, over.shatterRadiusQ},     {tap.rimeRadiusQ, over.rimeRadiusQ}};
        for (const auto& [a, b] : areas) EXPECT_EQ(b, static_cast<uint16_t>(uint32_t{a} * 1500u / 1000u)) << int(s);
        EXPECT_EQ(over.zone.durationTicks, tap.zone.durationTicks) << "durations stay: " << int(s);
        EXPECT_EQ(over.burnTicks, tap.burnTicks) << int(s);
    }
    struct Case {
        sim::SpellId spell;
        const char* name;
        int wallX;
        bool planks;
    };
    const Case cases[] = {{sim::kRebarLance, "rebar lance", 32, false},
                          {sim::kFireball, "fireball", 32, false},
                          {sim::kShatterSpike, "shatter spike", 32, false},
                          {sim::kPunch, "punch (planks)", 12, true}};
    for (const Case& c : cases) {
        uint32_t tap = 0, over = 0;
        {
            WallYard yard(c.wallX, c.planks);
            ASSERT_TRUE(yard.initialized);
            tap = yard.CastAndCount(c.spell, 1000);
        }
        {
            WallYard yard(c.wallX, c.planks);
            ASSERT_TRUE(yard.initialized);
            over = yard.CastAndCount(c.spell, sim::CastPermille(yard.table, c.spell, 120));
        }
        std::printf("overcharge: %s removed %u voxels on a tap, %u overcharged (x %.2f)\n", c.name, tap, over,
                    tap > 0 ? static_cast<double>(over) / tap : 0.0);
        EXPECT_GT(tap, 0u) << c.name;
        EXPECT_GE(over * 2u, tap * 3u) << c.name;
    }
}

// The overcharged Fireball carves oak (6.5) where a tap does not: the Meltdown Beam's role at a full charge.
TEST(Overcharge, TheOverchargedFireballCarvesOak) {
    for (const bool overcharged : {false, true}) {
        WallYard yard(32, false);
        ASSERT_TRUE(yard.initialized);
        const uint8_t oakId = yard.simulation.WorldMaterialIds().oakIron;
        yard.simulation.World().FillBox(yard.lo, yard.hi, oakId);
        const uint16_t permille = overcharged ? sim::CastPermille(yard.table, sim::kFireball, 120) : 1000;
        yard.CastAndCount(sim::kFireball, permille);
        uint32_t carved = 0;
        for (int z = yard.lo.z; z < yard.hi.z; ++z)
            for (int y = yard.lo.y; y < yard.hi.y; ++y)
                for (int x = yard.lo.x; x < yard.hi.x; ++x) carved += yard.simulation.World().GetVoxel({x, y, z}) == 0 ? 1u : 0u;
        std::printf("overcharge: the fireball at %u carved %u oak voxels\n", permille, carved);
        if (overcharged) EXPECT_GT(carved, 100u);
        else EXPECT_EQ(carved, 0u);
    }
}

// Two simulations fed the same overcharged casts end with equal hashes (the ops stay integer-exact).
TEST(Overcharge, TwoSimulationsGiveEqualHashes) {
    uint64_t hashes[2] = {0, 0};
    for (uint64_t& h : hashes) {
        WallYard yard(32, false);
        ASSERT_TRUE(yard.initialized);
        for (const sim::SpellId s : {sim::kRebarLance, sim::kFireball, sim::kShatterSpike, sim::kPunch})
            yard.CastAndCount(s, sim::CastPermille(yard.table, s, 120));
        h = yard.Hash();
    }
    EXPECT_EQ(hashes[0], hashes[1]);
    std::printf("overcharge: hash %016llx\n", static_cast<unsigned long long>(hashes[0]));
}

// An overcharged cast fits the cast work budget (sim::kCastWorkPerTick, shred.md R5): the work charged at T_run (search,
// visits and every op now or scheduled) and the largest follow-up group's work, tap and overcharged, into a stone wall
// (planks for Punch). The bores grow most (budget x 1.5 cubed): the Rebar Lance is the largest.
TEST(CastBudget, AnOverchargedCastFitsTheBudget) {
    struct Case {
        sim::SpellId spell;
        const char* name;
        int wallX;
        bool planks;
    };
    const Case cases[] = {{sim::kRebarLance, "rebar lance", 32, false}, {sim::kFireball, "fireball", 32, false},
                          {sim::kShatterSpike, "shatter spike", 32, false}, {sim::kPunch, "punch (planks)", 12, true},
                          {sim::kPitchfall, "pitchfall", 32, false},      {sim::kRuneTrap, "rune trap", 32, false},
                          {sim::kMeteorLeap, "meteor leap", 32, false}};
    for (const Case& c : cases) {
        uint64_t work[2] = {0, 0}, followUp[2] = {0, 0};
        for (int k = 0; k < 2; ++k) {
            WallYard yard(c.wallX, c.planks);
            ASSERT_TRUE(yard.initialized);
            sim::CastSpellResult r;
            yard.CastAndCount(c.spell, k == 0 ? 1000 : sim::CastPermille(yard.table, c.spell, 120), &r, &followUp[k]);
            work[k] = sim::CastWorkOf(r).Total();
        }
        std::printf("overcharge: %s cast work %llu tap, %llu overcharged (x %.2f); largest follow-up %llu, %llu\n", c.name,
                    static_cast<unsigned long long>(work[0]), static_cast<unsigned long long>(work[1]),
                    work[0] > 0 ? static_cast<double>(work[1]) / static_cast<double>(work[0]) : 0.0, static_cast<unsigned long long>(followUp[0]),
                    static_cast<unsigned long long>(followUp[1]));
        EXPECT_GT(work[1], 0u) << c.name;
        EXPECT_LE(work[1], sim::kCastWorkPerTick) << c.name;
        EXPECT_LE(followUp[1], sim::kCastWorkPerTick) << c.name;
    }
}

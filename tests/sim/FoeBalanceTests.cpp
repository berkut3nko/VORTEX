// [foe-1] The balance fix of engine/docs/design/enemies.md: the chief's larger capsule, each spell's own damage to goblins
// (as to a player in the same place), Burning on goblins, and the chief's time to kill against the design's targets.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <span>
#include <string>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;
    constexpr int kGroundVoxels = 96;
    constexpr float kGround = kGroundVoxels * kVoxel;

    sim::SimulationConfig FoeYardConfig() {
        sim::SimulationConfig config;
        config.chunkCapacity = 1024;
        config.maxParticles = 0;
        config.jobThreads = 2;
        config.world.voxelSize = kVoxel;
        config.world.windowSize = {8, 6, 8};
        config.physics.maxBodies = 1024;
        config.physics.maxBodyPairs = 2048;
        config.physics.maxContactConstraints = 2048;
        config.physics.threads = 1;
        return config;
    }

    /// Flat ground; one cast at a target 6 m away, then its follow-ups for 3 s.
    struct FoeYard {
        FoeYard() : simulation(FoeYardConfig()) {
            voxel::MaterialLibrary scratch;
            const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
            initialized = simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone));
            if (!initialized) return;
            simulation.World().LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
            table = sim::BuildSpellTable(kVoxel);
            ctx.walls = sim::WindowWalls(simulation.World());
        }

        struct Dealt {
            uint32_t hit = 0, burn = 0;   // the damage other than Burning, and Burning's
        };

        /// Casts `spell` from (0, ground, 3) at a target with feet at (0, ground, -3): an enemy player (team 2) or a goblin of
        /// a player's capsule, and sums what it takes.
        Dealt CastAt(sim::SpellId spell, uint16_t chargePermille, bool goblin) {
            Dealt out;
            const glm::vec3 casterFeet(0.0f, kGround, 3.0f), targetFeet(0.0f, kGround, -3.0f);
            std::vector<sim::SpellTarget> targets = {sim::SpellTarget{1, 1, casterFeet}};
            if (!goblin) targets.push_back(sim::SpellTarget{2, 2, targetFeet});
            std::vector<sim::SpellStopper> goblins;
            if (goblin) goblins.push_back(sim::SpellStopper{7, targetFeet, ctx.tuning.radius, ctx.tuning.height});
            const auto add = [&](std::span<const sim::SpellDamage> damage) {
                for (const sim::SpellDamage& d : damage) {
                    if (goblin ? d.goblin != 7 : d.player != 2) continue;
                    (d.cause == 3 ? out.burn : out.hit) += d.amount;
                }
            };
            sim::SpellCast cast;
            cast.player = 1;
            cast.team = 1;
            cast.spell = spell;
            cast.inputTick = simulation.Tick();
            cast.eye = glm::dvec3(casterFeet) + glm::dvec3(0.0, ctx.tuning.eyeHeight, 0.0);
            cast.dir = glm::vec3(glm::normalize(glm::dvec3(targetFeet) + glm::dvec3(0.0, 0.9, 0.0) - cast.eye));
            cast.chargePermille = chargePermille;
            cast.stoppers = goblins;
            const sim::CastSpellResult r = sim::CastSpell(simulation, table, cast, ctx, targets);
            EXPECT_EQ(r.refusal, sim::SpellRefusal::None) << "spell " << int(spell);
            add(r.damage);
            const uint32_t last = simulation.Tick() + 180;
            while (simulation.Tick() < last) {
                simulation.StepPhysics();
                add(sim::RunScheduled(simulation, table, ctx, simulation.Tick(), targets, goblins).damage);
            }
            return out;
        }

        sim::Simulation simulation;
        sim::SpellTable table;
        sim::CastContext ctx;
        bool initialized = false;
    };
}

TEST(GoblinSize, ChiefIsLarger) {
    const sim::GoblinRules rules;
    EXPECT_EQ(rules.chiefHealth, 360) << "3x the 120 of before";
    EXPECT_FLOAT_EQ(rules.chiefHeight, 1.65f);
    EXPECT_FLOAT_EQ(rules.chiefRadius, 0.53f);
    EXPECT_FLOAT_EQ(rules.chiefScale, 1.5f);
    EXPECT_FLOAT_EQ(rules.slamTrigger, 3.0f);
    EXPECT_FLOAT_EQ(rules.slamRadius, 4.0f);
    const voxel::GoblinHome homes[2] = {{{0.0f, 0.0f, -5.0f}, true}, {{3.0f, 0.0f, -5.0f}, false}};
    sim::GoblinSet set = sim::MakeGoblins(homes, homes[0].feet, rules);
    EXPECT_EQ(set.goblins[0].maxHealth, 360);
    EXPECT_EQ(set.goblins[1].maxHealth, 50);
    EXPECT_FLOAT_EQ(sim::GoblinSize(rules, set.goblins[0]).height, 1.65f);
    EXPECT_FLOAT_EQ(sim::GoblinSize(rules, set.goblins[1]).radius, 0.35f);
    // The stoppers carry each goblin's capsule.
    const std::vector<sim::SpellStopper> stoppers = sim::GoblinStoppers(set, rules);
    ASSERT_EQ(stoppers.size(), 2u);
    EXPECT_FLOAT_EQ(stoppers[0].height, 1.65f);
    EXPECT_FLOAT_EQ(stoppers[0].radius, 0.53f);
    EXPECT_FLOAT_EQ(stoppers[1].height, 1.1f);
    // A ray at 1.4 m meets the chief, not the small goblin; one 0.5 m to the side of the chief's axis still meets it.
    double distance = 0.0;
    EXPECT_EQ(sim::RayGoblin(set, glm::dvec3(0.0, 1.4, 0.0), glm::vec3(0.0f, 0.0f, -1.0f), 60.0, distance, rules), 1);
    EXPECT_EQ(sim::RayGoblin(set, glm::dvec3(3.0, 1.4, 0.0), glm::vec3(0.0f, 0.0f, -1.0f), 60.0, distance, rules), 0);
    EXPECT_EQ(sim::RayGoblin(set, glm::dvec3(0.5, 0.8, 0.0), glm::vec3(0.0f, 0.0f, -1.0f), 60.0, distance, rules), 1);
    EXPECT_EQ(sim::RayGoblin(set, glm::dvec3(3.45, 0.8, 0.0), glm::vec3(0.0f, 0.0f, -1.0f), 60.0, distance, rules), 0);
    // A blast reads the chief's capsule: 0.9 m from its axis it is inside it.
    std::vector<sim::GoblinDamage> damage;
    const int32_t q = static_cast<int32_t>(16.0f / kVoxel);
    sim::GoblinsInBlast(set, {60, 1200}, glm::ivec3(0, static_cast<int32_t>(1.5f * q), static_cast<int32_t>(-5.0f * q)), kVoxel, damage, rules);
    ASSERT_FALSE(damage.empty());
    EXPECT_EQ(damage[0].goblin, 1);
    // The slam reaches 4 m.
    EXPECT_GT(sim::GoblinSlamDamageAt({0.0f, 0.0f, 0.0f}, {3.8f, 0.0f, 0.0f}, rules), 0);
    EXPECT_EQ(sim::GoblinSlamDamageAt({0.0f, 0.0f, 0.0f}, {4.0f, 0.0f, 0.0f}, rules), 0);
}

TEST(GoblinSize, TheChiefNeedsItsHeadRoom) {
    // A 1.4 m gap under a slab from z -1.5 to -3 m, the player in the open beyond it: a goblin (1.1 m) walks under the
    // slab, the chief (1.65 m) does not pass under it.
    sim::Simulation simulation(FoeYardConfig());
    voxel::MaterialLibrary scratch;
    const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
    ASSERT_TRUE(simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone)));
    voxel::World& world = simulation.World();
    world.LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
    const int gapTop = kGroundVoxels + static_cast<int>(1.4f / kVoxel);
    for (int z = -24; z <= -12; ++z)
        for (int x = -24; x <= 24; ++x)
            for (int y = gapTop; y < gapTop + 3; ++y) world.SetVoxel({x, y, z}, ids.stone);
    const sim::GoblinRules rules;
    for (const bool chief : {false, true}) {
        const voxel::GoblinHome home{{0.0f, kGround, 0.0f}, chief};
        sim::GoblinSet set = sim::MakeGoblins(std::span<const voxel::GoblinHome>(&home, 1), home.feet, rules);
        sim::GoblinTarget player{1, {0.0f, kGround, -4.5f}, true};
        std::vector<sim::GoblinHit> hits;
        for (uint32_t tick = 1; tick < 600; ++tick) sim::StepGoblins(set, world, std::span(&player, 1), tick, 1.0f / 60.0f, hits, rules);
        if (chief) EXPECT_GT(set.goblins[0].feet.z, -1.5f + 0.5f) << "the chief stays out from under the slab (edge at z -1.5)";
        else EXPECT_LT(set.goblins[0].feet.z, -3.0f) << "a goblin walks under it";
    }
}

TEST(GoblinDamage, SpellsDealTheirOwnDamage) {
    // Each spell's damage to a goblin equals its damage to an enemy player in the same place, tapped, charged and
    // overcharged.
    for (const uint16_t charge : {uint16_t{1000}, uint16_t{1300}, uint16_t{1500}}) {
        for (const sim::SpellId spell : {sim::kFireball, sim::kShatterSpike, sim::kRebarLance, sim::kPitchfall}) {
            FoeYard player, goblin;
            ASSERT_TRUE(player.initialized && goblin.initialized);
            const FoeYard::Dealt p = player.CastAt(spell, charge, false);
            const FoeYard::Dealt g = goblin.CastAt(spell, charge, true);
            EXPECT_GT(g.hit, 0u) << "spell " << int(spell) << " charge " << charge;
            EXPECT_EQ(g.hit, p.hit) << "spell " << int(spell) << " charge " << charge;
            // Pitchfall's pitch burns a player as a ground hazard; goblins take no ground hazard (enemies.md [foe-1]).
            if (spell != sim::kPitchfall) EXPECT_EQ(g.burn > 0, p.burn > 0) << "spell " << int(spell) << " charge " << charge;
        }
    }
    FoeYard tap;
    ASSERT_TRUE(tap.initialized);
    EXPECT_EQ(tap.CastAt(sim::kShatterSpike, 1000, true).hit, 45u) << "no flat 25 on top";
    FoeYard fireball;
    ASSERT_TRUE(fireball.initialized);
    EXPECT_EQ(fireball.CastAt(sim::kFireball, 1000, true).hit, 20u) << "the Fireball's splash";
}

TEST(GoblinDamage, BurningReachesGoblins) {
    FoeYard yard;
    ASSERT_TRUE(yard.initialized);
    const FoeYard::Dealt d = yard.CastAt(sim::kFireball, 1000, true);
    EXPECT_EQ(d.burn, 8u) << "8 a second for the Fireball's 1 s";
    EXPECT_TRUE(yard.ctx.goblinBurning.empty()) << "it burnt out";
}

TEST(ChiefTtk, WithinTargets) {
    const sim::SpellTable table = sim::BuildSpellTable(kVoxel);
    const sim::GoblinRules rules;
    double tapped = 0.0, charged = 0.0;
    for (const sim::ChiefTtkRow& row : sim::ChiefTtkRows(table)) {
        const sim::ChiefTtkResult r = sim::MeasureChiefTtk(table, rules, row);
        const double seconds = r.ticks / 60.0;
        std::printf("Chief: %s killed in %.2f s with %u casts, mana %u (burn %u of %u; refused %u, %s; waits %u; target %.1f s)\n",
                    row.name.c_str(), seconds, r.casts, r.manaLeft / 60u, r.burnDamage, r.damage, r.refused, sim::ToString(r.lastRefusal),
                    r.waits, static_cast<double>(row.targetSeconds));
        EXPECT_TRUE(r.killed) << row.name;
        EXPECT_EQ(r.refused, 0u) << row.name << ": " << sim::ToString(r.lastRefusal);
        EXPECT_EQ(r.chiefHealth, 360);
        EXPECT_NEAR(seconds, row.targetSeconds, row.targetSeconds * 0.15) << row.name;
        if (row.name == "fireball") EXPECT_GE(seconds, 10.0) << "Fireball spam takes 10 s or more";
        if (row.name == "fireball") tapped = seconds;
        if (row.name == "fireball-charged") charged = seconds;
    }
    EXPECT_GT(charged, 0.0);
    EXPECT_LE(charged, tapped * 0.6) << "held Fireballs beat tapped ones clearly";
}

// [foe-6] The gang's time to kill, measured as the chief's (one player, in reach, no misses, from a full pool). Each member
// dies to one player with each row, and the leader lasts longer than every other member.
TEST(GangTtk, EveryMemberDiesToOnePlayer) {
    const sim::SpellTable table = sim::BuildSpellTable(kVoxel);
    const sim::GoblinRules rules;
    std::map<std::string, double> leader, slowest;   // per spell: the leader's time, the slowest other member's
    for (const sim::ChiefTtkRow& row : sim::GangTtkRows(table)) {
        const sim::ChiefTtkResult r = sim::MeasureChiefTtk(table, rules, row);
        const double seconds = r.ticks / 60.0;
        std::printf("Gang: %s killed in %.2f s with %u casts of %d health, mana %u (burn %u of %u; refused %u; waits %u)\n", row.name.c_str(),
                    seconds, r.casts, r.chiefHealth, r.manaLeft / 60u, r.burnDamage, r.damage, r.refused, r.waits);
        EXPECT_TRUE(r.killed) << row.name;
        EXPECT_EQ(r.refused, 0u) << row.name << ": " << sim::ToString(r.lastRefusal);
        const std::string spell = row.name.substr(row.name.find(' ') + 1);
        if (row.foe == sim::FoeKind::Leader) leader[spell] = seconds;
        else slowest[spell] = std::max(slowest[spell], seconds);
    }
    ASSERT_EQ(leader.size(), 3u);
    for (const auto& [spell, seconds] : leader) EXPECT_GT(seconds, slowest[spell]) << spell << ": the leader lasts longest";
}

TEST(CastRate, ALateBurstIsCapturedAtTheServerRate) {
    // Input ticks 12 apart (the gap holds) that all reach the server in one of its ticks: castBurst pass, then one a gap.
    const sim::SpellTable table = sim::BuildSpellTable(kVoxel);
    sim::CastContext ctx;
    sim::SpellCast cast;
    cast.player = 1;
    cast.spell = sim::kFireball;
    const uint32_t serverTick = 1000;
    uint32_t captured = 0;
    for (uint32_t i = 0; i < 16; ++i) {
        const uint32_t inputTick = 700 + i * table.spellGapTicks;
        if (sim::CheckCapture(ctx, table, cast, inputTick, serverTick) != sim::SpellRefusal::None) continue;
        sim::TakeCapture(ctx, table, cast, inputTick, serverTick);
        ++captured;
    }
    EXPECT_EQ(captured, uint32_t{table.castBurst});
    // A gap of server ticks later one more passes, and a steady rate of one a gap never meets the rule.
    EXPECT_EQ(sim::CheckCapture(ctx, table, cast, 2000, serverTick + table.spellGapTicks - 1), sim::SpellRefusal::TooSoon);
    for (uint32_t i = 0; i < 20; ++i) {
        const uint32_t t = serverTick + (i + 2) * table.spellGapTicks;
        ASSERT_EQ(sim::CheckCapture(ctx, table, cast, t + 2000, t), sim::SpellRefusal::None) << i;
        sim::TakeCapture(ctx, table, cast, t + 2000, t);
    }
    // Offline (one clock) the gap alone decides, as before.
    sim::CastContext offline;
    for (uint32_t i = 0; i < 20; ++i) {
        const uint32_t t = 100 + i * table.spellGapTicks;
        ASSERT_EQ(sim::CheckCapture(offline, table, cast, t), sim::SpellRefusal::None) << i;
        sim::TakeCapture(offline, table, cast, t);
    }
}

TEST(FireballCurve, GrowsExponentiallyWithTheHold) {
    const sim::SpellTable t = sim::BuildSpellTable(kVoxel);
    ASSERT_NE(sim::ChargeCurveOf(t, sim::kFireball), nullptr);
    EXPECT_EQ(sim::ChargeCurveOf(t, sim::kShatterSpike), nullptr);
    const auto at = [&](uint32_t ticks) { return sim::ChargedDef(t, sim::kFireball, sim::CastPermille(t, sim::kFireball, ticks)); };
    const sim::SpellDef tap = at(0), full = at(t.chargeFullTicks);
    EXPECT_EQ(tap.splashDamage, 8);
    EXPECT_EQ(tap.manaCost, 240) << "a tap: 4 mana";
    EXPECT_EQ(sim::SpellManaCost(t, sim::kFireball, {}), 240u) << "the charge-free price is a tap's";
    EXPECT_EQ(full.splashDamage, 60);
    EXPECT_EQ(full.manaCost, 720) << "the full hold: 12 mana";
    EXPECT_EQ(full.splashRadiusQ, t.spells[sim::kFireball].splashRadiusQ * 3 / 2) << "the overcharge's area";
    EXPECT_EQ(at(t.chargeFullTicks + 60).splashDamage, 60) << "it stays at the top";
    // Each step of 12 ticks multiplies the damage by the same ratio (7.5^0.1, about 1.22), and damage a mana grows.
    uint32_t lastDamage = 0;
    double lastPerMana = 0.0;
    for (uint32_t h = 12; h <= t.chargeFullTicks; h += 12) {
        const uint16_t p = sim::CastPermille(t, sim::kFireball, h), q = sim::CastPermille(t, sim::kFireball, h - 12);
        if (h > 12) EXPECT_NEAR(static_cast<double>(p) / q, 1.223, 0.01) << h;
        const sim::SpellDef d = at(h);
        const uint32_t damage = uint32_t{d.splashDamage} + uint32_t{d.burnTicks} * t.burnHpPerSecond / 60u;
        const double perMana = damage / (d.manaCost / 60.0);
        EXPECT_GE(damage, lastDamage) << h;
        EXPECT_GT(perMana, lastPerMana * 0.98) << h;
        lastDamage = damage;
        lastPerMana = perMana;
    }
    const auto perMana = [&](const sim::SpellDef& d) {
        return (uint32_t{d.splashDamage} + uint32_t{d.burnTicks} * t.burnHpPerSecond / 60u) / (d.manaCost / 60.0);
    };
    EXPECT_GT(perMana(full), 2.0 * perMana(tap)) << "one held Fireball beats a spray of taps for the same mana";
    // The charged-cast contract: no Fireball kills a player of 100 from full health (its splash and its Burning).
    EXPECT_LT(uint32_t{full.splashDamage} + uint32_t{full.burnTicks} * t.burnHpPerSecond / 60u, 100u);
}

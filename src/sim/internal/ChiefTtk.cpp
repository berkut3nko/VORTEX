module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.voxel;

// [foe-1] The chief's time-to-kill pilot (ChiefTtk.cppm; enemies.md "Time to kill the chief").

namespace vortex::sim {

    namespace {
        constexpr float kVoxel = 0.125f;
        constexpr int kGroundVoxels = 96;   // flat ground: its top at 12 m

        SimulationConfig YardConfig() {
            SimulationConfig config;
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
    }

    std::vector<ChiefTtkRow> ChiefTtkRows(const SpellTable& table) {
        std::vector<ChiefTtkRow> rows;
        // The Fireball tapped (its charge curve's first point: splash 8, 4 mana) and held to the curve's top.
        rows.push_back({"fireball", {}, kFireball, CastPermille(table, kFireball, 0), 0, 6.0f, 23.9f});
        rows.push_back({"shatter-spike", {}, kShatterSpike, 1000, 0, 6.0f, 5.3f});
        // The Lance and the Punch: 5.3 s of mana, and a few casts lost to the caster's zone cap (4 live a player; a refusal
        // still takes the 12-tick gap, as on the server).
        rows.push_back({"rebar-lance", {}, kRebarLance, 1000, 0, 6.0f, 5.9f});
        rows.push_back({"punch", {}, kPunch, 1000, 0, 3.0f, 6.1f});
        rows.push_back({"pitchfall", {}, kPitchfall, 1000, 0, 6.0f, 13.3f});
        // The Fireball charged (magic.md "The Fireball's charge curve"): every ball held 2 s, splash 60, 12 mana.
        rows.push_back({"fireball-charged", {}, kFireball, CastPermille(table, kFireball, table.chargeFullTicks),
                        table.chargeFullTicks, 6.0f, 8.1f});
        // The good play: the pool on the 15-mana spells (3 damage a mana), then overcharged Shatter Spikes, each held 2 s
        // while the regeneration runs.
        rows.push_back({"good-play", {kRebarLance, kShatterSpike, kPunch, kRebarLance, kShatterSpike, kPunch}, kShatterSpike,
                        CastPermille(table, kShatterSpike, table.chargeFullTicks), table.chargeFullTicks, 3.0f, 6.5f});
        return rows;
    }

    std::vector<ChiefTtkRow> GangTtkRows(const SpellTable& table) {
        std::vector<ChiefTtkRow> rows;
        static constexpr FoeKind kMembers[] = {FoeKind::Leader, FoeKind::Potter, FoeKind::Lookout, FoeKind::Trapper, FoeKind::Powderman};
        for (const FoeKind kind : kMembers) {
            const std::string who = ToString(kind);
            rows.push_back({who + " fireball", {}, kFireball, CastPermille(table, kFireball, 0), 0, 6.0f, 0.0f, kind});
            rows.push_back({who + " fireball-charged", {}, kFireball, CastPermille(table, kFireball, table.chargeFullTicks),
                            table.chargeFullTicks, 6.0f, 0.0f, kind});
            rows.push_back({who + " shatter-spike", {}, kShatterSpike, 1000, 0, 6.0f, 0.0f, kind});
        }
        return rows;
    }

    ChiefTtkResult MeasureChiefTtk(const SpellTable& table, const GoblinRules& rules, const ChiefTtkRow& row, uint32_t maxTicks) {
        ChiefTtkResult out;
        Simulation simulation(YardConfig());
        voxel::MaterialLibrary scratch;
        const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
        if (!simulation.Initialize(voxel::CreateFlatGenerator(kGroundVoxels, ids.grass, ids.stone))) return out;
        const float ground = static_cast<float>(kGroundVoxels) * kVoxel;
        simulation.World().LoadBlocking(glm::dvec3(0.0, ground, 0.0));

        const glm::vec3 chiefFeet(0.0f, ground, -row.distance * 0.5f);
        const glm::vec3 casterFeet(0.0f, ground, row.distance * 0.5f);
        const voxel::GoblinHome home{chiefFeet, true};
        GoblinSet set = MakeGoblins(std::span<const voxel::GoblinHome>(&home, 1), chiefFeet, rules);
        if (row.foe != FoeKind::Chief) {
            // One member of the gang alone, standing where the chief would: the others would stop the casts.
            GangState gangState;
            GoblinSet gang = MakeGang(chiefFeet, 1001, gangState);
            std::erase_if(gang.goblins, [&](const Goblin& g) { return g.kind != row.foe; });
            if (gang.goblins.empty()) return out;
            gang.goblins.resize(1);
            gang.goblins[0].home = gang.goblins[0].feet = chiefFeet;
            gang.firstId = gang.goblins[0].id;   // a set finds a goblin by its id less firstId
            set = std::move(gang);
        }
        Goblin& chief = set.goblins[0];
        out.chiefHealth = chief.maxHealth;
        const GoblinBody body = GoblinSize(rules, chief);

        CastContext ctx;
        ctx.walls = WindowWalls(simulation.World());
        constexpr uint8_t kPlayer = 1;
        const std::vector<SpellTarget> targets = {SpellTarget{kPlayer, 1, casterFeet}};
        const glm::dvec3 eye = glm::dvec3(casterFeet) + glm::dvec3(0.0, ctx.tuning.eyeHeight, 0.0);
        // The aim walks over 8 points inside the chief's capsule, as a player's does: a lance needs fresh terrain behind
        // its target to bore, and the same point every time leaves only its own pegs there.
        const auto aimAt = [&](uint32_t n) {
            constexpr double kX[4] = {-0.6, -0.2, 0.2, 0.6}, kY[2] = {0.1, -0.1};
            return glm::dvec3(chiefFeet) + glm::dvec3(kX[n % 4] * body.radius, body.height * (0.5 + kY[(n / 4) % 2]), 0.0);
        };

        const auto deal = [&](std::span<const SpellDamage> damage, uint32_t tick) {
            for (const SpellDamage& d : damage) {
                if (d.goblin != chief.id || d.amount == 0 || chief.state == GoblinState::Dead) continue;
                const int16_t before = chief.health;
                DamageGoblin(set, d.goblin, static_cast<int16_t>(d.amount), kPlayer, tick, rules);
                const uint32_t taken = static_cast<uint32_t>(before - chief.health);
                out.damage += taken;
                if (d.cause == 3) out.burnDamage += taken;   // DamageCause::Lava: Burning
            }
        };

        size_t opened = 0;
        uint32_t firstCast = 0, lastCast = 0;
        bool started = false;
        const uint32_t start = simulation.Tick();
        while (simulation.Tick() - start < maxTicks && chief.state != GoblinState::Dead) {
            const uint32_t tick = simulation.Tick();
            const bool opening = opened < row.opening.size();
            const SpellId spell = opening ? row.opening[opened] : row.spam;
            const uint16_t charge = opening ? CastPermille(table, spell, 0) : row.chargePermille;
            CasterState& caster = ctx.casters[kPlayer];
            const bool held = opening || row.holdTicks == 0 || !started || tick - lastCast >= row.holdTicks;
            // As the server: a Spell edge is captured only after the gap and with the mana for it (ServerMagic).
            if (held && tick >= caster.spellReadyTick && ManaAt(table, caster, tick) >= SpellManaCostAt(table, spell, SpellGesture{}, charge)) {
                SpellCast cast;
                cast.player = kPlayer;
                cast.team = 1;
                cast.spell = spell;
                cast.inputTick = tick;
                cast.eye = eye;
                cast.dir = glm::vec3(glm::normalize(aimAt(out.casts + out.refused + out.waits) - eye));
                cast.chargePermille = charge;
                const std::vector<SpellStopper> stoppers = GoblinStoppers(set, rules);
                cast.stoppers = stoppers;
                if (CheckCapture(ctx, table, cast, tick) == SpellRefusal::None) {
                    TakeCapture(ctx, table, cast, tick);
                    const CastSpellResult r = CastSpell(simulation, table, cast, ctx, targets);
                    if (r.refusal == SpellRefusal::None) {
                        ++out.casts;
                        if (!started) firstCast = tick;
                        started = true;
                        lastCast = tick;
                        if (opening) ++opened;
                        deal(r.damage, tick);
                    } else if (r.refusal == SpellRefusal::TooManyZones) {
                        ++out.waits;   // the caster's zones are at their cap: a player waits for one to end
                    } else {
                        ++out.refused;
                        out.lastRefusal = r.refusal;
                    }
                }
            }
            simulation.StepPhysics();
            const std::vector<SpellStopper> goblins = GoblinStoppers(set, rules);
            const ScheduledResult scheduled = RunScheduled(simulation, table, ctx, simulation.Tick(), targets, goblins);
            deal(scheduled.damage, simulation.Tick());
        }
        out.killed = chief.state == GoblinState::Dead;
        out.ticks = started ? simulation.Tick() - firstCast : 0u;
        out.manaLeft = ManaAt(table, ctx.casters[kPlayer], simulation.Tick());
        return out;
    }
}

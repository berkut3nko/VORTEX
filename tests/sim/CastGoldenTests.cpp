// The op stream of every spell (cleanup.md P2 and R5): each of the 16 spells, tapped and drawn, cast in one
// fixed yard (walls, an iron block, a pool, a hole, a ceiling, an enemy and a spawn area), and the follow-ups to
// 90 ticks after each cast. Everything a cast and its follow-ups emit goes into one hash: the refusal, every
// counter of SpellStats, the work, the ops now and scheduled (every field, masks bit by bit), the zones, the
// cancels, the damage and the world at the end. A change to the planners that changes any of it moves the hash.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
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
    constexpr int kG = 96;   // flat ground: voxels y < 96, its top at 12 m
    constexpr double kGround = kG * kVoxel;

    sim::SimulationConfig GoldenConfig() {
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

    struct Hasher {
        uint64_t h = 1469598103934665603ull;
        void Bytes(const void* p, size_t n) {
            const auto* b = static_cast<const uint8_t*>(p);
            for (size_t i = 0; i < n; ++i) {
                h ^= b[i];
                h *= 1099511628211ull;
            }
        }
        void U(uint64_t v) { Bytes(&v, sizeof v); }
        void I(int64_t v) { Bytes(&v, sizeof v); }
        void F(double v) { Bytes(&v, sizeof v); }
        void V(const glm::ivec3& v) {
            I(v.x);
            I(v.y);
            I(v.z);
        }
        void Shape(const voxel::ShapeQ& s) {
            U(s.kind);
            V(s.a);
            V(s.b);
            U(s.radiusQ);
            U(s.halfHeightQ);
        }
        void Sphere(const voxel::SphereQ& s) {
            V(s.center);
            U(s.radius);
        }
        void Mask(const voxel::VoxelMask& m) {
            const glm::ivec3 size = m.Size();
            V(size);
            U(m.Count());
            uint64_t word = 0;
            int bits = 0;
            for (int z = 0; z < size.z; ++z)
                for (int y = 0; y < size.y; ++y)
                    for (int x = 0; x < size.x; ++x) {
                        word = (word << 1) | (m.Get(x, y, z) ? 1u : 0u);
                        if (++bits == 64) {
                            U(word);
                            word = 0;
                            bits = 0;
                        }
                    }
            U(word);
        }
        void Op(const sim::WorldOp& op) {
            U(static_cast<uint8_t>(op.kind));
            Sphere(op.sphere);
            U(op.power);
            U(op.id);
            U(op.from);
            V(op.min);
            V(op.max);
            U(op.netId);
            Mask(op.mask);
            F(op.velocity.x);
            F(op.velocity.y);
            F(op.velocity.z);
            U(op.map);
            Shape(op.shape);
            U(op.axis);
        }
        void Zone(const sim::Zone& z) {
            U(z.zoneId);
            U(static_cast<uint8_t>(z.kind));
            U(z.teamMask);
            Shape(z.shape);
            U(z.startTick);
            U(z.duration);
            I(z.strength[0]);
            I(z.strength[1]);
        }
        void Damage(const sim::SpellDamage& d) {
            U(d.player);
            U(d.amount);
            U(d.source);
            U(d.spell);
            U(d.cause);
            U(d.goblin);
        }
        void Group(const sim::BlastResult& g) {
            U(g.ops.size());
            for (const sim::AppliedOp& a : g.ops) {
                Op(a.op);
                U(a.result.changed);
                U(a.edits.size());
            }
        }
        void Action(const sim::ScheduledAction& a) {
            U(a.tick);
            U(a.seq);
            U(static_cast<uint8_t>(a.kind));
            U(a.owner);
            U(a.hasOwner ? 1u : 0u);
            Op(a.op);
            U(a.zoneId);
            U(a.damage);
            U(a.spell);
            U(a.casterTeam);
            U(a.caster);
            U(a.hasHitVoxel ? 1u : 0u);
            V(a.hitVoxel);
            Op(a.site.carve);
            V(a.site.islandMin);
            V(a.site.islandMax);
            V(a.site.floodMin);
            V(a.site.floodMax);
            F(a.site.center.x);
            F(a.site.center.y);
            F(a.site.center.z);
            F(a.site.radius);
            U(a.target);
            U(a.sweep);
            U(a.belowQ);
            U(a.lastStep ? 1u : 0u);
        }
        void Cast(const sim::CastSpellResult& r) {
            U(static_cast<uint8_t>(r.refusal));
            U(r.runTick);
            U(r.zoneTick);
            U(r.flightTicks);
            U(r.manaCost);
            U(r.drawnPointsQ.size());
            for (const glm::ivec3& p : r.drawnPointsQ) V(p);
            V(r.hitQ);
            U(r.face);
            U(r.dashStarted ? 1u : 0u);
            U(r.groups.size());
            for (const sim::BlastResult& g : r.groups) Group(g);
            U(r.zonesStarted.size());
            for (const sim::Zone& z : r.zonesStarted) Zone(z);
            U(r.zonesCancelled.size());
            for (const auto& [id, end] : r.zonesCancelled) {
                U(id);
                U(end);
            }
            U(r.damage.size());
            for (const sim::SpellDamage& d : r.damage) Damage(d);
            const sim::SpellStats& s = r.stats;
            for (const uint64_t v : {uint64_t{s.visits}, uint64_t{s.chunksRead}, uint64_t{s.planned}, uint64_t{s.ops}, uint64_t{s.bytes},
                                     uint64_t{s.path}, uint64_t{s.front}, uint64_t{s.boreSlices}, uint64_t{s.released}, uint64_t{s.dashSteps},
                                     uint64_t{s.drawnLengthQ}, uint64_t{s.steps}, uint64_t{s.riseShape}, uint64_t{s.sockets}, uint64_t{s.arcTicks},
                                     uint64_t{s.heated}, uint64_t{s.stoppedPlayer}, uint64_t{s.stoppedGoblin}, uint64_t{s.pierced}})
                U(v);
            U(r.work.search);
            U(r.work.neck);
            U(r.work.ops);
        }
        void Scheduled(const sim::ScheduledResult& r) {
            U(r.groups.size());
            for (const sim::BlastResult& g : r.groups) Group(g);
            U(r.damage.size());
            for (const sim::SpellDamage& d : r.damage) Damage(d);
            U(r.sitesRun);
            U(r.bodiesPushed);
            U(r.zonesStarted.size());
            for (const sim::Zone& z : r.zonesStarted) Zone(z);
            U(r.zonesCancelled.size());
            for (const auto& [id, end] : r.zonesCancelled) {
                U(id);
                U(end);
            }
            U(r.runeBursts.size());
            for (const auto& [id, player] : r.runeBursts) {
                U(id);
                U(player);
            }
            U(r.runesBroken);
            U(r.hazardHits);
        }
    };

    /// One cast of the golden script.
    struct GoldenCast {
        sim::SpellId spell = 0;
        glm::dvec3 eye{0.0};
        glm::dvec3 target{0.0};
        sim::GestureKind kind = sim::GestureKind::Tap;
        std::vector<glm::dvec3> points;   ///< metres; empty for a tap
        bool withState = false;            ///< a Dash or a Meteor Leap starts its move in the cast's state
        uint16_t charge = 1000;
    };

    glm::ivec3 Q(const glm::dvec3& m) {
        return {static_cast<int32_t>(std::llround(m.x / kVoxel * 16.0)), static_cast<int32_t>(std::llround(m.y / kVoxel * 16.0)),
                static_cast<int32_t>(std::llround(m.z / kVoxel * 16.0))};
    }

    /// Points from a to b every `step` metres at most (a gesture's points: at most 2 m apart).
    std::vector<glm::dvec3> Polyline(std::initializer_list<glm::dvec3> corners, double step = 1.0) {
        std::vector<glm::dvec3> out;
        const std::vector<glm::dvec3> c(corners);
        for (size_t i = 0; i + 1 < c.size(); ++i) {
            const double len = glm::length(c[i + 1] - c[i]);
            const int n = std::max(1, static_cast<int>(std::ceil(len / step)));
            for (int k = 0; k < n; ++k) out.push_back(c[i] + (c[i + 1] - c[i]) * (static_cast<double>(k) / n));
        }
        out.push_back(c.back());
        return out;
    }

    glm::dvec3 At(double x, double y, double z) { return {x, kGround + y, z}; }

    std::vector<GoldenCast> Script() {
        using sim::GestureKind;
        std::vector<GoldenCast> s;
        const auto tap = [&s](sim::SpellId spell, glm::dvec3 eye, glm::dvec3 target) { s.push_back({spell, eye, target}); };
        // Flow: taps and lobs (Fall) into the hole and onto the ground.
        tap(sim::kMoltenPour, At(8.1, 2.5, -3.0), At(8.1, -0.5, -8.1));
        s.push_back({sim::kMoltenPour, At(4.0, 1.6, -4.0), At(8.1, -0.5, -8.1), GestureKind::Fall, Polyline({At(5.0, 1.5, -5.0), At(8.1, -0.4, -8.1)})});
        tap(sim::kPitchfall, At(-2.0, 2.0, 10.0), At(-2.0, 0.0, 14.0));
        s.push_back({sim::kPitchfall, At(-6.0, 1.6, 8.0), At(-3.0, 0.0, 12.0), GestureKind::Fall, Polyline({At(-5.0, 1.5, 9.0), At(-3.0, 0.1, 12.0)})});
        s.push_back({sim::kMeteorLeap, At(-10.0, 1.62, -10.0), At(-6.0, 3.0, -6.0), GestureKind::Tap, {}, true});
        tap(sim::kRuneTrap, At(-2.0, 1.62, -8.0), At(0.0, 0.0, -8.0));
        // Plume: on the floor, at a wall (stairs to its top), under the ceiling, Rise stairs and a bridge.
        s.push_back({sim::kRisingSpire, At(0.0, 1.62, 6.0), At(0.0, 0.0, 9.0), GestureKind::Tap, {}, false, 1000});
        tap(sim::kRisingSpire, At(3.0, 1.62, 1.0), At(5.0, 1.0, 1.0));
        s.push_back({sim::kRisingSpire, At(-12.0, 1.62, 0.0), At(-9.0, 0.0, 0.0), GestureKind::Rise,
                     Polyline({At(-9.0, 0.05, 0.0), At(-7.0, 1.5, 0.0), At(-6.0, 2.6, 0.0)})});
        s.push_back({sim::kRisingSpire, At(7.0, 1.62, 1.5), At(8.5, 0.0, 1.5), GestureKind::Rise,
                     Polyline({At(8.5, 0.05, 1.5), At(10.5, 0.1, 1.5), At(12.5, 0.05, 1.5)})});
        tap(sim::kWildfire, At(-4.0, 1.62, 4.75), At(-4.0, 0.0, 4.75));
        s.push_back({sim::kWildfire, At(-12.0, 1.62, -4.0), At(-9.0, 0.0, -4.0), GestureKind::Rise,
                     Polyline({At(-9.0, 0.05, -4.0), At(-9.0, 1.0, -4.0), At(-9.0, 2.5, -4.0)})});
        tap(sim::kUpdraft, At(4.0, 2.0, 4.0), At(6.0, 0.0, 4.0));
        tap(sim::kIcePeaks, At(3.0, 1.62, 1.5), At(5.0, 0.8, 1.5));
        tap(sim::kIcePeaks, At(-4.0, 1.62, 3.5), At(-4.0, 0.0, 4.5));
        // Pierce: bores into stone, planks and iron; the Fireball (spell 9; a tap and an overcharge); a dash; a bore through the enemy.
        tap(sim::kRebarLance, At(2.5, 1.62, 0.5), At(5.0, 1.2, 0.5));
        tap(sim::kRebarLance, At(1.0, 1.62, -4.0), At(2.0, 1.4, -4.0));
        tap(sim::kFireball, At(2.5, 1.62, 3.5), At(5.0, 1.0, 3.5));
        s.push_back({sim::kFireball, At(2.5, 1.62, 3.0), At(5.0, 1.0, 3.0), GestureKind::Tap, {}, false, 1500});   // overcharged
        s.push_back({sim::kDash, At(-8.0, 1.62, 8.0), At(-4.0, 1.62, 8.0), GestureKind::Tap, {}, true});
        tap(sim::kShatterSpike, At(2.5, 1.62, 1.75), At(5.0, 2.0, 1.75));
        tap(sim::kShatterSpike, At(10.0, 1.62, -12.0), At(14.0, 1.62, -12.0));
        // Burst: taps and Lines.
        tap(sim::kBarricadeWave, At(-3.0, 2.0, -10.0), At(0.0, 0.0, -10.0));
        s.push_back({sim::kBarricadeWave, At(-3.0, 1.62, -13.0), At(0.0, 0.0, -13.0), GestureKind::Line,
                     Polyline({At(-1.0, 0.1, -14.0), At(2.0, 0.1, -14.0), At(3.0, 0.1, -12.0)})});
        tap(sim::kFirestormSweep, At(-12.0, 1.62, 12.0), At(-8.0, 1.0, 12.0));
        s.push_back({sim::kFirestormSweep, At(-12.0, 1.62, -12.0), At(-10.0, 0.0, -12.0), GestureKind::Line,
                     Polyline({At(-11.0, 0.1, -13.0), At(-7.0, 0.1, -13.0), At(-6.0, 0.1, -10.0)})});
        tap(sim::kPunch, At(1.0, 1.62, -4.0), At(3.0, 1.5, -4.0));
        s.push_back({sim::kPunch, At(1.0, 1.62, -3.0), At(3.0, 1.5, -3.0), GestureKind::Line, Polyline({At(1.5, 1.2, -1.0), At(1.5, 1.2, -4.5)})});
        tap(sim::kFlashFreeze, At(-5.0, 1.62, -6.0), At(-6.25, 0.0, -6.25));
        s.push_back({sim::kFlashFreeze, At(-4.0, 1.62, -4.0), At(-6.0, 0.0, -6.0), GestureKind::Line,
                     Polyline({At(-7.0, 0.05, -5.5), At(-5.5, 0.05, -5.5), At(-4.0, 0.1, -5.0)})});
        // Enemies stop a projectile; a bore passes through; a half charge; a cast into the enemy's spawn is refused.
        tap(sim::kPitchfall, At(12.0, 1.62, 4.0), At(16.0, 0.6, 4.0));
        tap(sim::kShatterSpike, At(12.0, 1.62, 3.0), At(16.0, 1.0, 4.0));
        s.push_back({sim::kRisingSpire, At(12.0, 1.62, 5.0), At(15.0, 0.5, 4.0), GestureKind::Tap, {}, false, 500});
        tap(sim::kBarricadeWave, At(12.0, 2.0, 12.0), At(14.0, 0.0, 14.0));
        return s;
    }

    struct GoldenRun {
        uint64_t hash = 0;
        std::vector<std::string> lines;
    };

    GoldenRun RunGolden(bool server) {
        GoldenRun run;
        sim::Simulation simulation(server ? sim::ServerConfig(GoldenConfig()) : GoldenConfig());
        voxel::MaterialLibrary scratch;
        const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(scratch);
        if (!simulation.Initialize(voxel::CreateFlatGenerator(kG, ids.grass, ids.stone))) return run;
        voxel::World& world = simulation.World();
        world.LoadBlocking(glm::dvec3(0.0, kGround, 0.0));
        // The yard: a stone block with an iron foot, planks, a pool, a hole and a ceiling on posts.
        world.FillBox({40, kG, 0}, {48, kG + 32, 16}, ids.stone);
        world.FillBox({40, kG, 24}, {48, kG + 16, 32}, ids.iron);
        world.FillBox({16, kG, -40}, {18, kG + 24, -24}, ids.planks);
        world.FillBox({-60, kG - 3, -60}, {-40, kG, -40}, ids.water);
        world.FillBox({60, kG - 6, -70}, {70, kG, -60}, 0);
        world.FillBox({-40, kG + 20, 30}, {-24, kG + 24, 46}, ids.stone);
        world.FillBox({-40, kG, 30}, {-38, kG + 20, 32}, ids.stone);
        world.FillBox({120, kG, 30}, {124, kG + 16, 34}, ids.wood);
        world.FillBox({80, kG - 8, 0}, {88, kG, 24}, 0);   // a trench for the bridge
        const std::vector<glm::dvec3> focus{glm::dvec3(0.0, kGround, 0.0)};
        simulation.Terrain().Update(focus, simulation.Config().colliderRadius);
        simulation.Terrain().Flush();

        const sim::SpellTable table = sim::BuildSpellTable(kVoxel);
        sim::CastContext ctx;
        ctx.walls = sim::WindowWalls(world);
        ctx.maxZones = 64;
        const std::pair<sim::TeamId, glm::dvec3> spawns[] = {{2, glm::dvec3(14.0, kGround, 14.0)}, {1, glm::dvec3(-14.0, kGround, 14.0)}};
        ctx.spawns = sim::SpawnAreasOf(spawns, world);
        const std::vector<sim::SpellTarget> targets = {{30, 2, glm::vec3(15.0f, static_cast<float>(kGround), 4.0f)},
                                                       {31, 1, glm::vec3(-9.0f, static_cast<float>(kGround), -12.0f)}};
        const sim::SpellStopper stoppers[] = {{7, glm::vec3(-2.0f, static_cast<float>(kGround), 12.5f)}};

        Hasher h;
        const auto tick = [&](uint32_t n) {
            for (uint32_t i = 0; i < n; ++i) {
                h.Scheduled(sim::RunScheduled(simulation, table, ctx, simulation.Tick(), targets));
                simulation.StepPhysics();
                if (simulation.Terrain().Stats().pending != 0) simulation.Jobs().WaitIdle();
            }
        };
        tick(5);
        uint8_t player = 1;
        for (const GoldenCast& g : Script()) {
            sim::SpellCast c;
            c.player = player++;
            c.team = 1;
            c.spell = g.spell;
            c.inputTick = simulation.Tick();
            c.eye = g.eye;
            c.dir = glm::vec3(glm::normalize(g.target - g.eye));
            c.chargePermille = g.charge;
            c.stoppers = stoppers;
            sim::PlayerState state;
            state.position = glm::vec3(g.eye - glm::dvec3(0.0, 1.62, 0.0));
            if (g.withState) c.casterState = &state;
            if (!g.points.empty()) {
                c.gesture.kind = g.kind;
                c.gesture.form = static_cast<uint8_t>(sim::FormOf(g.spell));
                for (const glm::dvec3& p : g.points) c.gesture.pointsQ.push_back(Q(p));
            }
            const sim::CastSpellResult r = sim::CastSpell(simulation, table, c, ctx, targets);
            h.Cast(r);
            h.U(ctx.schedule.size());
            for (const sim::ScheduledAction& a : ctx.schedule) h.Action(a);
            char line[200];
            std::snprintf(line, sizeof line, "spell %2u %-5s %-18s planned %5u ops %3u visits %6u chunks %3u front %4u path %4u zones %zu", g.spell,
                          g.points.empty() ? "tap" : "drawn", sim::ToString(r.refusal), r.stats.planned, r.stats.ops, r.stats.visits,
                          r.stats.chunksRead, r.stats.front, r.stats.path, r.zonesStarted.size());
            run.lines.push_back(line);
            tick(90);
        }
        tick(200);
        h.U(voxel::WorldHash(world, world.WindowMinChunk(), world.WindowMinChunk() + world.WindowSize()).hash);
        run.hash = h.h;
        return run;
    }

    // The golden hashes: the op streams as CastSpell emitted them before cleanup.md P2 and R5 (2026-12-07), re-pinned on
    // 2026-12-08 when a tap of spell 9 became the Fireball and the script gained a full-charge Meltdown Beam (0x0d08f4767b23df51
    // before), again when Permafrost Climb laid ledges and Punch reached 4 m (0xcb5531596b60c148 before), and again when
    // Molten Pour ran the pour grid (magic.md "Molten Pour's pour"; 0xd40ed8c09fd9eda2 before), and again when the grid's box
    // sweep joined its visits (0xc6de25fdf9cda2ab before; the ops are the same), and again when the caster's team mate
    // (target 31) got friendly fire's damage events (fight.md "Friendly fire"; 0x7c7b25e25b76c72a before, and still that
    // with target 31's events left out: the ops are the same), and again for [spread-S2] (0x78494780294d68cc for both
    // before): the Turning table maps more materials (Heat lights timber, Ignite lights every flammable class), and
    // ServerConfig now runs fire, so the server's pitch owners keep their expiry backstop (kPitchBackstopTicks) where the
    // offline run without fire keeps the spell's lifetime. This script runs no fire driver, so the two runs differ. And
    // again when the Meltdown Beam went and the overcharge came (magic.md "The overcharge": the script's full-charge beam
    // became an overcharged Fireball, the Fireball's power 4.375; 0xebf1ae5189d25da3 and 0x32f3e0e7587bb286 before). And
    // again for [foe-1] (enemies.md): the hash holds each cast's manaCost, and the Fireball costs 10 mana (5) and a stream
    // pulse of Molten Pour 3.75 (6.5); 0xfda1ee7e612c18b1 and 0x19c514dd49f291f0 before. And again when the Fireball took
    // its charge curve (magic.md "The Fireball's charge curve": the script's Fireballs at 1000 permille and at the full hold
    // now scale by the curve's area and pay its mana); 0x5bd801dd7eecda89 and 0x3d0e0d93ada33f68 before.
    // And again for gesture-free (magic.md "Casting: mana, gestures and projectiles"; 0xf2320ad6a6e7d203 and
    // 0xe04aa9b2bf9ecf52 before): the drawn Punch 1.2 m up was refused BadGesture and now casts, and no cast reads chunks
    // for a support check (fewer `chunks`); every other cast's ops are the same.
    // And again when Ice Peaks took spell 7 from Permafrost Climb (0x5ae3d1dc14a4c118 and 0x3da0c83d350d242d before; only
    // its two casts print other lines).
    constexpr uint64_t kOfflineGolden = 0x052306097afc3673;
    constexpr uint64_t kServerGolden = 0x9ae0c36983aaad6f;
}

TEST(CastGolden, EveryOpOfEverySpellIsAsBefore) {
    const GoldenRun offline = RunGolden(false);
    const GoldenRun server = RunGolden(true);
    for (const std::string& l : offline.lines) std::printf("offline %s\n", l.c_str());
    for (const std::string& l : server.lines) std::printf("server  %s\n", l.c_str());
    std::printf("CastGolden: offline 0x%016llx, server 0x%016llx\n", static_cast<unsigned long long>(offline.hash),
                static_cast<unsigned long long>(server.hash));
    ASSERT_FALSE(offline.lines.empty());
    EXPECT_EQ(offline.hash, kOfflineGolden);
    EXPECT_EQ(server.hash, kServerGolden);
}

TEST(CastGolden, TheScriptIsReproducible) {
    EXPECT_EQ(RunGolden(false).hash, RunGolden(false).hash);
}

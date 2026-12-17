// [castle-8] Hollowkeep's event on a world server (castle-siege.md "Entry: walk in from the open world", "Time limits and
// the reset"): an event zone with a fixed window round the dome loads when a player comes near; a player who walks into
// the band moves into it with no correction; a cast from outside the dome that would reach it is refused; the reset in
// place brings the pristine castle back to a client in view. One process, loopback links, one manual clock.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.sim;
import vortex.net;
import vortex.scene;

using namespace vortex;

namespace {
    /// SiegeTests.cpp's knoll map, 100 pixels (500 m) wider to the east: the map's centre (the world origin, where the
    /// players spawn) is about 220 m from the castle, past the band.
    voxel::LandSource WideKnollMap() {
        voxel::LandSource s;
        s.width = 300;
        s.height = 160;
        s.metresPerPixel = 5.0f;
        s.heights.resize(size_t(s.width) * size_t(s.height));
        s.biomes.resize(s.heights.size());
        s.regions.resize(s.heights.size());
        for (int z = 0; z < s.height; ++z)
            for (int x = 0; x < s.width; ++x) {
                const size_t i = size_t(z) * size_t(s.width) + size_t(x);
                if (z >= 140) {
                    s.heights[i] = -6.0f;
                    s.biomes[i] = uint8_t(voxel::LandBiome::Sea);
                    continue;
                }
                if (x < 70) {
                    s.heights[i] = 20.0f + float(std::min(70 - x, 30)) * 3.0f;
                    s.biomes[i] = uint8_t(voxel::LandBiome::Mountain);
                    s.regions[i] = 6;
                    continue;
                }
                s.heights[i] = 3.0f + float(std::min(x, 200) - 70) * 0.02f + float(140 - z) * 0.03f;
                s.biomes[i] = uint8_t(voxel::LandBiome::Grassland);
                s.regions[i] = 2;
                const float dx = float(x - 110), dz = float(z - 60);
                const float d = std::sqrt(dx * dx + dz * dz);
                if (d < 18.0f) {
                    s.heights[i] += 32.0f * (1.0f - d / 18.0f) - (dz > 0.0f ? dz * 0.2f : 0.0f);
                    s.biomes[i] = uint8_t(voxel::LandBiome::Mountain);
                    s.regions[i] = 6;
                }
            }
        s.starterRegion = 2;
        return s;
    }

    struct World {
        std::shared_ptr<const voxel::LandMap> map;
        sim::CastleEventPlan event;
        sim::RegionDesc region;
    };

    const World& WideWorld() {
        static const World w = [] {
            World out;
            out.map = std::make_shared<const voxel::LandMap>(voxel::BakeLand(WideKnollMap()));
            voxel::MaterialLibrary library;
            voxel::LandGeneratorSettings land;
            land.materials = voxel::RegisterDefaultWorldMaterials(library);
            land.origin = voxel::LandWorldOrigin(*out.map);
            out.event = sim::MakeCastleEventPlan(voxel::PlanFort(*out.map, land));
            sim::RegionDesc& r = out.region;
            r.templateId = sim::RegionTemplateId::Empty;
            r.seed = 7;
            r.playMinChunk = {-180, -95};
            r.playMaxChunk = {180, 95};
            r.heightRange = {-16.0f, 96.0f};
            r.terrain.voxelSize = 0.125f;
            r.terrain.materials = land.materials;
            sim::SetRegionLand(r, out.map);
            return out;
        }();
        return w;
    }

    net::ServerSettings WorldSettings() {
        net::ServerSettings s;
        s.session.region = WideWorld().region;
        s.session.packHidden = true;
        s.session.serverWindowChunks = 64;
        s.session.zoneWindowChunks = 56;
        s.session.castleEvent = true;
        s.castleResetTicks = 60;
        s.simulation.jobThreads = 3;
        s.simulation.physics.threads = 1;
        s.simulation.physics.maxBodies = 4096;
        s.simulation.physics.maxBodyPairs = 8192;
        s.simulation.physics.maxContactConstraints = 8192;
        return s;
    }

    struct Field {
        struct Bot {
            net::LoopbackTransport loop;
            std::unique_ptr<net::Client> client;
            std::unique_ptr<sim::Simulation> simulation;
            sim::PlayerInput input;
        };

        explicit Field(net::ServerSettings settings) : server(std::move(settings), serverLoop) {
            started = server.Start();
            dt = started ? static_cast<double>(server.Simulation().FixedTimeStep()) : 1.0 / 60.0;
        }

        Bot& AddBot() {
            auto bot = std::make_unique<Bot>();
            net::ClientSettings cs;
            const std::shared_ptr<const voxel::LandMap> map = WideWorld().map;
            cs.landMap = [map] { return map; };
            cs.windowChunks = 16;
            bot->client = std::make_unique<net::Client>(cs, bot->loop);
            net::LoopbackTransport::Connect(serverLoop, bot->loop);
            bots.push_back(std::move(bot));
            return *bots.back();
        }

        void ClientPass(Bot& bot) {
            if (bot.client->State() == net::ClientState::Welcomed && !bot.simulation) {
                sim::SimulationConfig base;
                base.jobThreads = 2;
                base.chunkCapacity = 8192;
                base.maxParticles = 0;
                base.physics.threads = 1;
                base.physics.maxBodies = 2048;
                base.physics.maxBodyPairs = 4096;
                base.physics.maxContactConstraints = 4096;
                bot.simulation = std::make_unique<sim::Simulation>(bot.client->MakeSimulationConfig(base));
                ASSERT_TRUE(bot.simulation->Initialize(bot.client->MakeGenerator()));
                ASSERT_TRUE(bot.client->Attach(*bot.simulation));
            }
            const uint32_t n = bot.client->TicksDue(dt);
            for (uint32_t i = 0; i < n; ++i) {
                bot.client->RunTick(bot.input);
                if (bot.simulation && bot.simulation->Terrain().Stats().pending != 0) bot.simulation->Jobs().WaitIdle();
            }
        }

        void Pass() {
            server.Advance(dt);
            for (const std::unique_ptr<Bot>& bot : bots) ClientPass(*bot);
        }
        bool Until(const std::function<bool()>& done, int maxPasses) {
            for (int i = 0; i < maxPasses; ++i) {
                if (done()) return true;
                Pass();
            }
            return done();
        }
        bool Settled() {
            if (server.QueuedCasts() > 0 || server.AwakeBodies() > 0) return false;
            for (const auto& bot : bots)
                if (!bot->simulation || bot->client->AppliedOpSeq() != server.LastOpSeq() || !bot->client->Synced()) return false;
                else if (!server.HashOver(bot->client->SyncWindow()).Complete()) return false;   // the zone loaded round it too
            return true;
        }
        /// Feet on the ground of the server's world at (x, z), in the zone of `slot`.
        glm::vec3 Ground(uint8_t slot, float x, float z) {
            const voxel::WorldRayHit hit = server.SimulationOf(slot).World().Raycast(glm::dvec3(x, 90.0, z), glm::vec3(0.0f, -1.0f, 0.0f), 120.0f);
            return glm::vec3(x, hit.hit ? static_cast<float>(hit.position.y) + 0.05f : 20.0f, z);
        }
        void ExpectAgree(Bot& bot) {
            const voxel::WorldHashResult server_ = server.HashOver(bot.client->SyncWindow());
            EXPECT_TRUE(server_.Complete());
            EXPECT_EQ(bot.client->Hash().hash, server_.hash);
            const net::EntityComparison e = net::CompareEntities(server.Entities(bot.client->Slot()), bot.client->Entities());
            EXPECT_TRUE(e.Agree(0.05f)) << e.Describe();
            EXPECT_EQ(bot.client->Stats().mismatchesModified + bot.client->Stats().mismatchesPristine, 0u);
            EXPECT_EQ(bot.client->Stats().entityMismatches, 0u);
        }

        double dt = 1.0 / 60.0;
        net::LoopbackTransport serverLoop;
        net::Server server;
        bool started = false;
        std::vector<std::unique_ptr<Bot>> bots;
    };

    bool Built(const net::Server& s) { return s.CastleWorldLine().find("(built)") != std::string::npos; }

    /// The team the client's roster gives its own slot (kNoTeam with no entry).
    sim::TeamId OwnRosterTeam(const net::Client& client) {
        for (const net::RosterEntry& e : client.RosterOf().players)
            if (e.slot == client.Slot()) return e.team;
        return sim::kNoTeam;
    }

    /// A client that joined, with the event zone built, standing at `feet` (a teleport, then the zones settle).
    void StandAt(Field& f, Field::Bot& bot, glm::vec2 xz) {
        const uint8_t slot = bot.client->Slot();
        ASSERT_TRUE(f.server.TeleportPlayer(slot, f.Ground(slot, xz.x, xz.y)));
        ASSERT_TRUE(f.Until([&] { return f.server.SimulationOf(slot).World().Stats().pendingChunks == 0; }, 20000));
        ASSERT_TRUE(f.server.TeleportPlayer(slot, f.Ground(slot, xz.x, xz.y)));
        ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
        // The teleport's corrections are over: 300 passes with none (a loaded machine cooks the colliders later).
        for (int round = 0; round < 20; ++round) {
            const uint64_t before = bot.client->Prediction().corrections;
            for (int i = 0; i < 300; ++i) f.Pass();
            if (bot.client->Prediction().corrections == before) break;
        }
        ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    }
}

// The event zone loads round the castle while a player is within 200 m; a player who walks from 132 m into the band moves
// into it at 120 m, with no correction and no snap, and gets the castle's mechanisms and props; walking out again past
// 124 m it moves back into a world zone.
TEST(EventZone, AWalkInTransfersAtTheBandWithNoCorrection) {
    const World& w = WideWorld();
    Field f(WorldSettings());
    ASSERT_TRUE(f.started);
    Field::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return bot.client->State() == net::ClientState::Playing; }, 1200));
    const uint8_t slot = bot.client->Slot();
    StandAt(f, bot, w.event.domeCentre + glm::vec2(0.0f, 150.0f));   // within kEventLoadMetres (200 m): the event zone loads
    ASSERT_TRUE(f.Until([&] { return Built(f.server); }, 20000)) << f.server.CastleWorldLine();
    const uint32_t eventZone = f.server.EventZoneId();
    ASSERT_NE(eventZone, 0u);
    // 132 m south of the centre (+z), outside the band: a world zone.
    const glm::vec2 centre = w.event.domeCentre;
    StandAt(f, bot, centre + glm::vec2(0.0f, 132.0f));
    ASSERT_NE(f.server.ZoneOfSlot(slot), eventZone);
    const uint64_t correctionsBefore = bot.client->Prediction().corrections, snapsBefore = bot.client->Prediction().snaps;
    // Walk north (yaw 0 looks along -z) into the band.
    bot.input.moveZ = 127;
    bot.input.yaw = 0;
    ASSERT_TRUE(f.Until([&] { return f.server.ZoneOfSlot(slot) == eventZone; }, 900)) << f.server.CastleWorldLine();
    const glm::vec3 at = f.server.GetPlayer(slot)->position;
    const float metres = glm::length(glm::vec2(at.x, at.z) - centre);
    EXPECT_LE(metres, 121.0f);
    EXPECT_GE(metres, 100.0f);
    bot.input.moveZ = 0;
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    EXPECT_EQ(bot.client->Prediction().corrections, correctionsBefore) << "max error " << bot.client->Prediction().maxError;
    EXPECT_EQ(bot.client->Prediction().snaps, snapsBefore);
    // The castle's bodies came at the move: the client holds what the event zone holds.
    const net::EntityComparison e = net::CompareEntities(f.server.Entities(slot), bot.client->Entities());
    EXPECT_GT(e.server, 10u);
    f.ExpectAgree(bot);
    EXPECT_EQ(OwnRosterTeam(*bot.client), sim::kSiegeAttackers) << "a member's roster";
    // Back out south past 124 m: a world zone again.
    bot.input.moveZ = -127;
    ASSERT_TRUE(f.Until([&] { return f.server.ZoneOfSlot(slot) != eventZone; }, 900)) << f.server.CastleWorldLine();
    bot.input.moveZ = 0;
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    // The owner's report of 2026-12-09: the roster that names the leaver's team went to the event's members only, so the
    // leaver kept team 2 and predicted its own Punch's shove (the server then took it back). The leaver gets its roster.
    EXPECT_EQ(OwnRosterTeam(*bot.client), sim::kNoTeam) << "the leaver's roster";
    EXPECT_EQ(bot.client->Prediction().snaps, snapsBefore);
    f.ExpectAgree(bot);
    EXPECT_FALSE(f.server.Failed());
}

// The dome guard: a blast aimed into the dome from the band is refused Outside; the same blast from inside the dome runs.
TEST(EventZone, ACastFromOutsideTheDomeIsRefused) {
    const World& w = WideWorld();
    Field f(WorldSettings());
    ASSERT_TRUE(f.started);
    Field::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return bot.client->State() == net::ClientState::Playing; }, 1200));
    const uint8_t slot = bot.client->Slot();
    StandAt(f, bot, w.event.domeCentre + glm::vec2(0.0f, 150.0f));   // within kEventLoadMetres (200 m): the event zone loads
    ASSERT_TRUE(f.Until([&] { return Built(f.server); }, 20000)) << f.server.CastleWorldLine();
    const glm::vec2 centre = w.event.domeCentre;
    // In the band, 104 m south: a member of the event zone, outside the dome. It looks north and a little down.
    StandAt(f, bot, centre + glm::vec2(0.0f, 104.0f));
    ASSERT_EQ(f.server.ZoneOfSlot(slot), f.server.EventZoneId());
    const uint32_t opsBefore = f.server.LastOpSeq();
    const auto cast = [&] {
        bot.input.yaw = 0;
        bot.input.pitch = -3000;
        bot.input.buttons = static_cast<uint8_t>(sim::PlayerButton_Cast);
        f.Until([] { return false; }, 6);
        bot.input.buttons = 0;
        f.Until([] { return false; }, 60);
    };
    cast();
    EXPECT_NE(f.server.CastleWorldLine().find("guard refused 1"), std::string::npos) << f.server.CastleWorldLine();
    EXPECT_GE(bot.client->Prediction().castsRejected, 1u);
    EXPECT_EQ(f.server.LastOpSeq(), opsBefore) << "no operation came of it";
    // Inside the dome, 90 m south: the same cast runs.
    StandAt(f, bot, centre + glm::vec2(0.0f, 90.0f));
    const uint32_t opsInside = f.server.LastOpSeq();
    f.Until([] { return false; }, 30);
    cast();
    EXPECT_GT(f.server.LastOpSeq(), opsInside);
    EXPECT_NE(f.server.CastleWorldLine().find("guard refused 1"), std::string::npos) << f.server.CastleWorldLine();
    EXPECT_FALSE(f.server.Failed());
}

// The reset in place: an edit inside the dome, then the reset: the edited chunk is the generator's again on the server and
// on the client in view (its ChunkData), the castle's bodies are made again, and every check agrees.
TEST(EventZone, TheResetBringsThePristineCastleBackToAClientInView) {
    const World& w = WideWorld();
    Field f(WorldSettings());
    ASSERT_TRUE(f.started);
    Field::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return bot.client->State() == net::ClientState::Playing; }, 1200));
    const uint8_t slot = bot.client->Slot();
    StandAt(f, bot, w.event.domeCentre + glm::vec2(0.0f, 150.0f));   // within kEventLoadMetres (200 m): the event zone loads
    ASSERT_TRUE(f.Until([&] { return Built(f.server); }, 20000)) << f.server.CastleWorldLine();
    const glm::vec2 centre = w.event.domeCentre;
    StandAt(f, bot, centre + glm::vec2(0.0f, 80.0f));
    ASSERT_EQ(f.server.ZoneOfSlot(slot), f.server.EventZoneId());
    // The castle stands open (castle-siege.md "Phases"): every portcullis up, G3's too (the playtest of 2026-12-09).
    const auto raised = [&] {
        uint32_t up = 0, all = 0;
        for (const auto [e, m] : f.server.SimulationOf(slot).Scene().Registry().view<const scene::Mechanism>().each()) {
            if (m.desc.kind != scene::MechanismKind::Portcullis) continue;
            ++all;
            up += m.track.count > 0 && m.track.Newest().targetPos == m.desc.maxPos ? 1u : 0u;
        }
        return std::pair{up, all};
    };
    EXPECT_EQ(raised(), std::pair(3u, 3u)) << "after the first build";
    // A gold box 70 m south of the centre, in the dome and in the client's window.
    const glm::vec3 feet = f.Ground(slot, centre.x, centre.y + 70.0f);
    const glm::ivec3 v = f.server.SimulationOf(slot).World().WorldToVoxel(glm::dvec3(feet));
    const glm::ivec3 c = voxel::VoxelToChunk(v);
    const net::SyncBox spot{c - glm::ivec3(1), glm::ivec3(3)};
    const voxel::WorldHashResult pristine = f.server.HashOver(spot);
    ASSERT_TRUE(pristine.Complete());
    voxel::MaterialLibrary library;
    const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(library);
    ASSERT_NE(f.server.ApplyOp(sim::WorldOp::Box(v, v + glm::ivec3(6), ids.gold)), 0u);
    ASSERT_NE(f.server.HashOver(spot).hash, pristine.hash);
    ASSERT_TRUE(f.server.IsModified(c));
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    f.ExpectAgree(bot);
    const size_t bodies = f.server.Entities(slot).size();
    ASSERT_GT(bodies, 10u);
    // The reset: the chunk is pristine again, everywhere.
    ASSERT_TRUE(f.server.ResetCastleNow());
    EXPECT_FALSE(f.server.IsModified(c));
    EXPECT_EQ(f.server.HashOver(spot).hash, pristine.hash);
    EXPECT_EQ(f.server.CastleResets(), 1u);
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    for (int i = 0; i < 600; ++i) f.Pass();   // the hash checks run over the window meanwhile
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    EXPECT_EQ(f.server.Entities(slot).size(), bodies) << "the template's mechanisms and props again";
    EXPECT_EQ(raised(), std::pair(3u, 3u)) << "after the reset";
    f.ExpectAgree(bot);
    const voxel::WorldHashResult client = bot.client->Hash();
    EXPECT_EQ(client.hash, f.server.HashOver(bot.client->SyncWindow()).hash);
    EXPECT_NE(f.server.CastleWorldLine().find("resets 1 (last: "), std::string::npos) << f.server.CastleWorldLine();
    EXPECT_FALSE(f.server.Failed());
}

// The reset is spread over ticks (castle-siege.md "Time limits and the reset", cleanup.md P1): at most 4 edited chunks
// of the dome are made again a tick, each whole; a member's cast into the dome meanwhile is refused; at the end every
// edited chunk is the generator's again on the server and on the client in view, the bodies are made again and every
// check agrees.
TEST(EventZone, TheResetIsSpreadOverTicksAndEveryChunkComesBack) {
    const World& w = WideWorld();
    Field f(WorldSettings());
    ASSERT_TRUE(f.started);
    Field::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return bot.client->State() == net::ClientState::Playing; }, 1200));
    const uint8_t slot = bot.client->Slot();
    StandAt(f, bot, w.event.domeCentre + glm::vec2(0.0f, 150.0f));   // within kEventLoadMetres (200 m): the event zone loads
    ASSERT_TRUE(f.Until([&] { return Built(f.server); }, 20000)) << f.server.CastleWorldLine();
    const glm::vec2 centre = w.event.domeCentre;
    StandAt(f, bot, centre + glm::vec2(0.0f, 80.0f));
    ASSERT_EQ(f.server.ZoneOfSlot(slot), f.server.EventZoneId());
    // A gold block of 15 x 15 m round a point 70 m south of the centre: in the dome, in the client's window, 2 layers of chunks.
    const glm::vec3 feet = f.Ground(slot, centre.x, centre.y + 70.0f);
    const glm::ivec3 v = f.server.SimulationOf(slot).World().WorldToVoxel(glm::dvec3(feet));
    const glm::ivec3 lo = v - glm::ivec3(60, 0, 60), hi = v + glm::ivec3(60, 36, 60);
    const glm::ivec3 cLo = voxel::VoxelToChunk(lo), cHi = voxel::VoxelToChunk(hi);
    const net::SyncBox spot{cLo - glm::ivec3(1), cHi - cLo + glm::ivec3(3)};
    const voxel::WorldHashResult pristine = f.server.HashOver(spot);
    ASSERT_TRUE(pristine.Complete());
    voxel::MaterialLibrary library;
    const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(library);
    ASSERT_NE(f.server.ApplyOp(sim::WorldOp::Box(lo, hi, ids.gold)), 0u);
    std::vector<glm::ivec3> edited;
    for (int y = cLo.y; y <= cHi.y; ++y)
        for (int z = cLo.z; z <= cHi.z; ++z)
            for (int x = cLo.x; x <= cHi.x; ++x)
                if (f.server.IsModified({x, y, z})) edited.push_back({x, y, z});
    ASSERT_GE(edited.size(), 16u);
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    f.ExpectAgree(bot);
    const size_t bodies = f.server.Entities(slot).size();
    ASSERT_GT(bodies, 10u);
    const uint64_t snapsBefore = bot.client->Prediction().snaps;
    const uint64_t rejectedBefore = bot.client->Prediction().castsRejected;
    const auto left = [&] {
        size_t n = 0;
        for (const glm::ivec3& c : edited) n += f.server.IsModified(c) ? 1u : 0u;
        return n;
    };
    // The reset tick: the despawns and the first 4 chunks.
    ASSERT_TRUE(f.server.StartCastleReset());
    EXPECT_TRUE(f.server.CastleResetRunning());
    size_t before = left();
    EXPECT_LT(before, edited.size());
    EXPECT_GE(before + 4, edited.size());
    // The member in the dome casts at the slab meanwhile: refused (the dome guard).
    bot.input.yaw = 0;
    bot.input.pitch = -3000;
    bot.input.buttons = static_cast<uint8_t>(sim::PlayerButton_Cast);
    int passes = 0;
    while (f.server.CastleResetRunning() && passes < 200) {
        f.Pass();
        ++passes;
        const size_t now = left();
        EXPECT_LE(before, now + 4) << "at most 4 chunks a tick";
        before = now;
        if (passes == 6) bot.input.buttons = 0;
        // No hash check may find a difference meanwhile: a chunk is made again whole, its data held from the checks.
        EXPECT_EQ(bot.client->Stats().mismatchesModified + bot.client->Stats().mismatchesPristine, 0u);
    }
    bot.input.buttons = 0;
    EXPECT_FALSE(f.server.CastleResetRunning());
    EXPECT_GE(passes, static_cast<int>((edited.size() + 3) / 4) - 1) << "spread over ticks";
    // The refusal travels back: a cast in the reset's last ticks is refused there, and its answer comes after the end.
    EXPECT_TRUE(f.Until([&] { return bot.client->Prediction().castsRejected > rejectedBefore; }, 60)) << "the member's cast was refused";
    EXPECT_EQ(left(), 0u);
    EXPECT_EQ(f.server.HashOver(spot).hash, pristine.hash);
    EXPECT_EQ(f.server.CastleResets(), 1u);
    EXPECT_NE(f.server.CastleWorldLine().find("at most 4 chunks"), std::string::npos) << f.server.CastleWorldLine();
    EXPECT_EQ(f.server.CastleWorldLine().find("guard refused 0,"), std::string::npos) << "the member's cast was refused: " << f.server.CastleWorldLine();
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    for (int i = 0; i < 600; ++i) f.Pass();   // the hash checks run over the window meanwhile
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    EXPECT_EQ(f.server.Entities(slot).size(), bodies) << "the template's mechanisms and props again";
    f.ExpectAgree(bot);
    EXPECT_EQ(bot.client->Hash().hash, f.server.HashOver(bot.client->SyncWindow()).hash);
    EXPECT_EQ(bot.client->Prediction().snaps, snapsBefore);
    EXPECT_FALSE(f.server.Failed());
}

// [world-5] Idle regeneration keeps away from the castle (open-world.md "Idle regeneration"): an edit in the dome stays
// after the idle time, while one just outside the dome heals; the castle's own reset then makes the dome's chunk again.
TEST(EventZone, IdleRegenerationLeavesTheDomeToTheCastleReset) {
    const World& w = WideWorld();
    net::ServerSettings settings = WorldSettings();
    settings.session.idleRegenTicks = 300;   // 5 s
    Field f(settings);
    ASSERT_TRUE(f.started);
    Field::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return bot.client->State() == net::ClientState::Playing; }, 1200));
    const uint8_t slot = bot.client->Slot();
    StandAt(f, bot, w.event.domeCentre + glm::vec2(0.0f, 150.0f));   // within kEventLoadMetres (200 m): the event zone loads
    ASSERT_TRUE(f.Until([&] { return Built(f.server); }, 20000)) << f.server.CastleWorldLine();
    const glm::vec2 centre = w.event.domeCentre;
    StandAt(f, bot, centre + glm::vec2(0.0f, 80.0f));
    ASSERT_EQ(f.server.ZoneOfSlot(slot), f.server.EventZoneId());
    voxel::MaterialLibrary library;
    const voxel::WorldMaterials ids = voxel::RegisterDefaultWorldMaterials(library);
    const auto editAt = [&](glm::vec2 xz) {
        const glm::vec3 feet = f.Ground(slot, xz.x, xz.y);
        const glm::ivec3 v = f.server.SimulationOf(slot).World().WorldToVoxel(glm::dvec3(feet));
        EXPECT_NE(f.server.ApplyOp(sim::WorldOp::Box(v, v + glm::ivec3(4), ids.gold)), 0u);
        return voxel::VoxelToChunk(v);
    };
    // One edit 70 m south of the centre (in the dome), one 16 m past the dome's edge on the side away from the spawn.
    const glm::ivec3 inDome = editAt(centre + glm::vec2(0.0f, 70.0f));
    const glm::vec2 away = glm::normalize(centre);   // the spawn is the world origin
    const glm::ivec3 outside = editAt(centre + away * (w.event.domeRadius + 16.0f));
    ASSERT_TRUE(f.server.IsModified(inDome));
    ASSERT_TRUE(f.server.IsModified(outside));
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    // The player walks back to the spawn (about 220 m from the centre): after the idle time the outside edit heals, the
    // dome's stays.
    StandAt(f, bot, glm::vec2(0.0f, 0.0f));
    ASSERT_TRUE(f.Until([&] { return !f.server.IsModified(outside); }, 3000)) << f.server.RegenLine();
    for (int i = 0; i < 400; ++i) f.Pass();
    EXPECT_TRUE(f.server.IsModified(inDome)) << "the dome is the castle's: " << f.server.RegenLine();
    EXPECT_GE(f.server.RegenCellsReset(), 1u);
    // The castle's reset makes it again, as before.
    ASSERT_NE(f.server.EventZoneId(), 0u) << "the event zone stays 60 s after the last player left 200 m";
    ASSERT_TRUE(f.server.ResetCastleNow());
    EXPECT_FALSE(f.server.IsModified(inDome));
    EXPECT_EQ(f.server.CastleResets(), 1u);
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 20000));
    f.ExpectAgree(bot);
    EXPECT_FALSE(f.server.Failed());
}

// Hollowkeep in a session and the siege (docs/design/fight.md "Siege", fortress.md): the server builds the hollowkeep
// template on the land generator's map, replicates the portcullis and its lever as mechanisms and the props as server
// bodies, a client agrees with it, and an attacker who holds the sanctum long enough wins the round. One process,
// loopback links, one manual clock (FightTests.cpp's FightField).

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.scene;
import vortex.sim;
import vortex.net;

using namespace vortex;

namespace {
    /// HollowkeepTests.cpp's map: a plain (the starter region) with a mountain knoll on it, a ridge to the west, the sea
    /// to the south. The bake puts the castle on the knoll.
    voxel::LandSource KnollMap() {
        voxel::LandSource s;
        s.width = 200;
        s.height = 160;
        s.metresPerPixel = 5.0f;
        s.heights.resize(size_t(200) * 160);
        s.biomes.resize(s.heights.size());
        s.regions.resize(s.heights.size());
        for (int z = 0; z < 160; ++z)
            for (int x = 0; x < 200; ++x) {
                const size_t i = size_t(z) * 200 + size_t(x);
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
                s.heights[i] = 3.0f + float(x - 70) * 0.02f + float(140 - z) * 0.03f;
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

    struct Castle {
        std::shared_ptr<const voxel::LandMap> map;
        voxel::FortPlan plan;
        sim::RegionDesc region;
    };

    /// The baked knoll and a hollowkeep region round the whole castle (castle-siege.md "Footprint"): the plan's frame from
    /// (-14, -10) to (132, 78) m in chunks of 4 m, -16..96 m.
    const Castle& KnollCastle() {
        static const Castle c = [] {
            Castle out;
            out.map = std::make_shared<const voxel::LandMap>(voxel::BakeLand(KnollMap()));
            voxel::MaterialLibrary library;
            voxel::LandGeneratorSettings land;
            land.materials = voxel::RegisterDefaultWorldMaterials(library);
            land.origin = voxel::LandWorldOrigin(*out.map);
            out.plan = voxel::PlanFort(*out.map, land);
            sim::RegionDesc& r = out.region;
            r.templateId = sim::RegionTemplateId::Hollowkeep;
            r.seed = 7;
            const glm::vec3 a = voxel::FortPlanPoint(out.plan, glm::vec3(-72.0f, 0.0f, -66.0f)), b = voxel::FortPlanPoint(out.plan, glm::vec3(76.0f, 0.0f, 70.0f));
            r.playMinChunk = glm::ivec2(int(std::floor(std::min(a.x, b.x) / 4.0f)), int(std::floor(std::min(a.z, b.z) / 4.0f)));
            r.playMaxChunk = glm::ivec2(int(std::ceil(std::max(a.x, b.x) / 4.0f)), int(std::ceil(std::max(a.z, b.z) / 4.0f)));
            r.heightRange = {-16.0f, 96.0f};
            r.terrain.voxelSize = 0.125f;
            r.terrain.materials = land.materials;
            sim::SetRegionLand(r, out.map);
            return out;
        }();
        return c;
    }

    /// Defenders in the hall (D1), attackers at the road's end before the drawbridge; a 2 s hold wins.
    sim::FightRules SiegeRules(const Castle& c) {
        sim::FightRules f;
        f.mode = sim::GameMode::Siege;
        f.teamSpawns = {glm::vec2(c.plan.defenderSpawn.x, c.plan.defenderSpawn.z), glm::vec2(c.plan.arrive.x, c.plan.arrive.z)};
        f.minPlayers = 2;
        f.countdownTicks = 1;
        f.endTicks = 60;
        f.endSession = false;
        f.holdTicks = 120;
        f.roundTicks = 60 * 60;
        return f;
    }

    net::ServerSettings SiegeSettings(const Castle& c) {
        net::ServerSettings s;
        s.session.region = c.region;
        s.session.packHidden = false;
        s.session.fight = SiegeRules(c);
        s.simulation.jobThreads = 2;
        s.simulation.physics.threads = 1;
        s.simulation.physics.maxBodies = 2048;
        s.simulation.physics.maxBodyPairs = 4096;
        s.simulation.physics.maxContactConstraints = 4096;
        return s;
    }

    /// A server and standing clients on loopback links, one manual clock.
    struct SiegeField {
        struct Bot {
            net::LoopbackTransport loop;
            std::unique_ptr<net::Client> client;
            std::unique_ptr<sim::Simulation> simulation;
            std::function<sim::PlayerInput()> control;   ///< the bot's input each tick (none: stands still)
        };

        explicit SiegeField(net::ServerSettings settings) : server(std::move(settings), serverLoop) {
            started = server.Start();
            dt = started ? static_cast<double>(server.Simulation().FixedTimeStep()) : 1.0 / 60.0;
        }

        Bot& AddBot() {
            auto bot = std::make_unique<Bot>();
            net::ClientSettings cs;
            const std::shared_ptr<const voxel::LandMap> map = KnollCastle().map;
            cs.landMap = [map] { return map; };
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
                bot.client->RunTick(bot.control ? bot.control() : sim::PlayerInput{});
                if (bot.simulation && bot.simulation->Terrain().Stats().pending != 0) bot.simulation->Jobs().WaitIdle();
            }
        }

        void Pass() {
            server.Advance(dt);
            if (server.Simulation().Terrain().Stats().pending != 0) server.Simulation().Jobs().WaitIdle();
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
            return true;
        }

        double dt = 1.0 / 60.0;
        net::LoopbackTransport serverLoop;
        net::Server server;
        bool started = false;
        std::vector<std::unique_ptr<Bot>> bots;
    };
}

TEST(Siege, ASiegeOnAPlainRegionIsRefused) {
    // The sanctum is Hollowkeep's: a siege on another template does not start.
    net::ServerSettings s = SiegeSettings(KnollCastle());
    s.session.region.templateId = sim::RegionTemplateId::Empty;
    net::LoopbackTransport loop;
    net::Server server(s, loop);
    EXPECT_FALSE(server.Start());
    // A defenders' spawn whose 6 m spawn area covers the sanctum would refuse the attackers' spells there.
    net::ServerSettings near = SiegeSettings(KnollCastle());
    near.session.fight.teamSpawns[0] = KnollCastle().plan.keep + KnollCastle().plan.across * 9.0f;
    net::LoopbackTransport loop2;
    net::Server server2(near, loop2);
    EXPECT_FALSE(server2.Start());
}

TEST(Siege, HollowkeepReplicatesItsPortcullisLeverAndPropsAndTheHoldWins) {
    const Castle& c = KnollCastle();
    ASSERT_TRUE(c.plan.placed);
    SiegeField f(SiegeSettings(c));
    ASSERT_TRUE(f.started);
    const sim::RegionTemplate& t = f.server.Template();
    ASSERT_TRUE(t.hasSanctum);
    ASSERT_EQ(t.mechanisms.size(), 23u) << "3 portcullises and their levers, 8 door leaves, 5 bars, 3 cauldrons, the bell's rope";
    EXPECT_GE(t.objects.size(), 4u) << "the props inside the play bounds";
    EXPECT_GE(t.lights.size(), 4u);
    // The sanctum is the keep's ground floor round the keep's middle.
    const float vs = 0.125f;
    const glm::vec3 lo = glm::vec3(t.sanctumMin) * vs, hi = glm::vec3(t.sanctumMax) * vs;
    EXPECT_LT(lo.x, c.plan.keep.x);
    EXPECT_GT(hi.x, c.plan.keep.x);
    EXPECT_NEAR(hi.x - lo.x, 9.5f, 0.25f);

    SiegeField::Bot& defender = f.AddBot();
    SiegeField::Bot& attacker = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 1200));
    ASSERT_EQ(f.server.Fighter(defender.client->Slot()).team, sim::kSiegeDefenders);
    ASSERT_EQ(f.server.Fighter(attacker.client->Slot()).team, sim::kSiegeAttackers);

    // Every client holds the server's bodies: both mechanisms and every prop, the same models, resting where the
    // server's rest.
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 1800));
    for (const auto& bot : f.bots) {
        const net::EntityComparison e = net::CompareEntities(f.server.Entities(), bot->client->Entities());
        EXPECT_EQ(e.server, t.objects.size() + t.mechanisms.size());
        EXPECT_EQ(e.missing, 0u);
        EXPECT_EQ(e.extra, 0u);
        EXPECT_EQ(e.modelMismatches, 0u);
        EXPECT_LT(e.maxRestError, 0.05f);
        EXPECT_EQ(bot->client->Hash().hash, f.server.Hash(bot->client->SyncWindow()).hash);
    }

    // The attacker stands in the sanctum, the defender outside: the hold starts, every client hears it, and 2 s win.
    const glm::vec3 room(c.plan.keep.x, c.plan.keepGround + 0.05f, c.plan.keep.y);
    ASSERT_TRUE(f.server.TeleportPlayer(attacker.client->Slot(), room));
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().holdSince != 0; }, 30));
    const uint32_t since = f.server.RoundState().holdSince;
    ASSERT_TRUE(f.Until([&] { return attacker.client->RoundOf().holdSince == since; }, 30));
    EXPECT_EQ(defender.client->RoundOf().holdTicks, 120u);
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Ended; }, 200));
    EXPECT_EQ(f.server.RoundState().winner, sim::kSiegeAttackers);
    EXPECT_EQ(f.server.RoundState().end, sim::RoundEnd::Held);
    EXPECT_GE(f.server.TickNumber() - 1 - since + 1, 120u);
    ASSERT_TRUE(f.Until([&] { return defender.client->RoundOf().phase == sim::RoundPhase::Ended; }, 30));
    EXPECT_EQ(defender.client->RoundOf().end, sim::RoundEnd::Held);
}

// [castle-6] Hollowkeep's event (castle-siege.md "The event"): nobody defends at the start; a player alone in the hall
// claims after 5 s (the team changes, the round goes to Muster on every client), and Muster turns Live once 45 s are over
// with an attacker in the dome.
TEST(CastleEventNet, AHallClaimMakesTheDefendersAndMusterTurnsLive) {
    const Castle& c = KnollCastle();
    net::ServerSettings s = SiegeSettings(c);
    s.session.fight.castleEvent = true;
    SiegeField f(s);
    ASSERT_TRUE(f.started);
    SiegeField::Bot& first = f.AddBot();
    SiegeField::Bot& second = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return second.client->State() == net::ClientState::Playing && first.client->State() == net::ClientState::Playing; }, 1200));
    EXPECT_EQ(f.server.RoundState().phase, sim::RoundPhase::Warmup) << "open: nobody defends yet";
    EXPECT_EQ(f.server.Fighter(first.client->Slot()).team, sim::kSiegeAttackers);
    ASSERT_TRUE(f.server.TeleportPlayer(first.client->Slot(), voxel::FortFramePoint(c.plan, {64.0f, 4.05f, 40.0f})));
    ASSERT_TRUE(f.server.TeleportPlayer(second.client->Slot(), c.plan.camp + glm::vec3(0.0f, 0.1f, 0.0f)));
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Muster; }, 600));
    EXPECT_EQ(f.server.Fighter(first.client->Slot()).team, sim::kSiegeDefenders);
    EXPECT_EQ(f.server.Fighter(second.client->Slot()).team, sim::kSiegeAttackers);
    ASSERT_TRUE(f.Until([&] { return second.client->RoundOf().phase == sim::RoundPhase::Muster; }, 60)) << "Muster (4) is a wire value";
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 2900));
}

// [castle-7] The compass's message: 10 B, round-trips, refuses a slot past 31, a kind past 7, unknown flags and a byte
// too few or too many.
TEST(CastleEvent, TheCurtainBoxHoldsTheTerracedWards) {
    // castle-siege.md "The castle on its hill": the terraces climb about 40 m, so the event's box reaches from the gate
    // yard's floor to the keep's highest room.
    const Castle& c = KnollCastle();
    const sim::CastleEventPlan plan = sim::MakeCastleEventPlan(c.plan);
    for (const char* name : {"sanctum", "guard-hall", "bedchamber", "solar"}) {
        const voxel::FortRoom* room = voxel::FindFortRoom(c.plan, name);
        ASSERT_NE(room, nullptr) << name;
        const glm::vec3 feet = (room->box.min + room->box.max) * 0.5f;
        EXPECT_TRUE(plan.curtain.Holds(glm::vec3(feet.x, room->floor + 0.05f, feet.z))) << "a defender in the " << name;
        EXPECT_TRUE(plan.curtain.Holds(glm::vec3(feet.x, room->box.max.y, feet.z))) << "the " << name << "'s ceiling";
    }
    EXPECT_TRUE(plan.curtain.Holds(c.plan.wards.at(1) + glm::vec3(0.0f, 0.05f, 0.0f))) << "a defender in the gate yard";
}

TEST(SiegeWire, ASiegeMarkRoundTripsAndRefusesBadValues) {
    net::SiegeMark m;
    m.mark = 31;
    m.kind = sim::SiegeMarkKind::Breach;
    m.place = 3;
    m.count = 2;
    m.x = -580;
    m.z = 1200;
    m.flags = net::SiegeMark::kFresh | net::SiegeMark::kSticky;
    const std::vector<uint8_t> bytes = net::Encode(m);
    ASSERT_EQ(bytes.size(), net::kSiegeMarkBytes);
    net::SiegeMark back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back, m);
    const auto with = [&](size_t at, uint8_t value) {
        std::vector<uint8_t> b = bytes;
        b[at] = value;
        net::SiegeMark out;
        return net::Decode(b, out);
    };
    EXPECT_FALSE(with(1, 32));
    EXPECT_FALSE(with(2, 8));
    EXPECT_FALSE(with(9, 4));
    std::vector<uint8_t> shorter(bytes.begin(), bytes.end() - 1), longer = bytes;
    longer.push_back(0);
    EXPECT_FALSE(net::Decode(shorter, back));
    EXPECT_FALSE(net::Decode(longer, back));
}

// [castle-6] The castle tail of a RoundUpdate, the roster's side and SpawnChoice round-trip and refuse bad values.
TEST(CastleEventWire, TheClaimTicketsSidesAndSpawnChoiceRoundTrip) {
    net::RoundUpdate u;
    u.mode = sim::GameMode::Siege;
    u.phase = sim::RoundPhase::Live;
    sim::CastleEventView& c = u.castle;
    c.flags = sim::CastleEventView::kEvent | sim::CastleEventView::kAbandoned;
    c.defenders = 1;
    c.claimSide = 0;
    c.claimTicks = 0;
    c.claimNeed = 300;
    c.contest = 0;
    c.pointsLost = 0b1010;
    c.escaped = 2;
    c.winnerSide = 3;
    c.resetTick = 0x01020304;
    c.domeX = -145;
    c.domeZ = -148;
    c.domeRadius = 96;
    c.tickets = {{2, 8}, {3, 65535}};
    const std::vector<uint8_t> bytes = net::Encode(u);
    ASSERT_EQ(bytes.size(), net::kRoundUpdateCastleBytes + 2 * net::kRoundUpdateSideBytes);
    net::RoundUpdate back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back, u);
    std::vector<uint8_t> cut(bytes.begin(), bytes.end() - 1), longer = bytes;
    longer.push_back(0);
    EXPECT_FALSE(net::Decode(cut, back));
    EXPECT_FALSE(net::Decode(longer, back));
    std::vector<uint8_t> badFlags = bytes;
    badFlags[net::kRoundUpdateBytes - 1] = 8;
    EXPECT_FALSE(net::Decode(badFlags, back)) << "an unknown flag";
    std::vector<uint8_t> noEvent = bytes;
    noEvent[net::kRoundUpdateBytes - 1] = sim::CastleEventView::kWaiting;
    EXPECT_FALSE(net::Decode(noEvent, back)) << "a flag without kEvent";
    std::vector<uint8_t> manySides = bytes;
    manySides[net::kRoundUpdateCastleBytes - 1] = 17;
    EXPECT_FALSE(net::Decode(manySides, back));
    // Without an event the tail is one byte.
    net::RoundUpdate plain;
    plain.mode = sim::GameMode::Siege;
    EXPECT_EQ(net::Encode(plain).size(), net::kRoundUpdateBytes);

    net::Roster roster;
    roster.players = {{0, 1, 2, 3, 4}, {3, 2, 0, 0, 255}};
    net::Roster r;
    ASSERT_TRUE(net::Decode(net::Encode(roster), r));
    EXPECT_EQ(r, roster);

    for (uint8_t point = 0; point <= net::kMaxSpawnChoice; ++point) {
        net::SpawnChoice s;
        ASSERT_TRUE(net::Decode(net::Encode(net::SpawnChoice{point}), s));
        EXPECT_EQ(s.point, point);
    }
    std::vector<uint8_t> far = net::Encode(net::SpawnChoice{});
    far[1] = net::kMaxSpawnChoice + 1;
    net::SpawnChoice s;
    EXPECT_FALSE(net::Decode(far, s));
    EXPECT_EQ(static_cast<uint8_t>(net::MessageType::SpawnChoice), 30u);
    EXPECT_EQ(static_cast<uint8_t>(net::CastRejection::Held), 15u);
    EXPECT_EQ(static_cast<uint8_t>(sim::DamageCause::Leave), 7u);
}

// [castle-6] The event on the clients: the claim's progress reaches them, the claimers get the defenders' side tag in
// the roster, Live brings the tickets, an attacker who dies stands up at the point it chose, and a hold wins with the
// winner's side and the escaped defender in the result.
TEST(CastleEventNet, TheClaimTicketsSpawnChoiceAndResultReachTheClients) {
    const Castle& c = KnollCastle();
    net::ServerSettings s = SiegeSettings(c);
    s.session.fight.castleEvent = true;
    s.session.fight.musterTicks = 300;
    s.session.fight.holdTicks = 120;
    SiegeField f(s);
    ASSERT_TRUE(f.started);
    SiegeField::Bot& first = f.AddBot();
    SiegeField::Bot& second = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return second.client->State() == net::ClientState::Playing && first.client->State() == net::ClientState::Playing; }, 1200));
    ASSERT_TRUE(f.Until([&] { return second.client->RoundOf().castle.Active(); }, 120)) << "the event's tail on every RoundUpdate";
    const sim::CastleEventView& seen = second.client->RoundOf().castle;
    EXPECT_EQ(seen.domeRadius, 96u);
    ASSERT_TRUE(f.server.TeleportPlayer(first.client->Slot(), voxel::FortFramePoint(c.plan, {64.0f, 4.05f, 40.0f})));
    ASSERT_TRUE(f.server.TeleportPlayer(second.client->Slot(), c.plan.camp + glm::vec3(0.0f, 0.1f, 0.0f)));
    ASSERT_TRUE(f.Until([&] { return second.client->RoundOf().castle.claimTicks >= 60; }, 200)) << "the claim's progress";
    EXPECT_EQ(second.client->RoundOf().castle.claimSide, first.client->SideOf(first.client->Slot()));
    EXPECT_NE(first.client->SideOf(first.client->Slot()), 0) << "a member of the event has a side tag";
    ASSERT_TRUE(f.Until([&] { return second.client->RoundOf().phase == sim::RoundPhase::Muster; }, 600));
    EXPECT_EQ(second.client->RoundOf().castle.defenders, first.client->SideOf(first.client->Slot()));
    ASSERT_TRUE(f.Until([&] { return second.client->RoundOf().phase == sim::RoundPhase::Live; }, 600));
    ASSERT_TRUE(f.Until([&] { return !second.client->RoundOf().castle.tickets.empty(); }, 60));
    EXPECT_EQ(second.client->RoundOf().castle.tickets[0].side, second.client->SideOf(second.client->Slot()));
    EXPECT_EQ(second.client->RoundOf().castle.tickets[0].tickets, 6u) << "4 D + 2 S with one defender and a side of one";

    // The attacker picks A3 and falls into the void: it stands up at A3, and its side pays a ticket.
    second.client->ChooseSpawn(3);
    const sim::CastleEventPlan plan = sim::MakeCastleEventPlan(c.plan);
    const glm::vec3 deep(c.plan.camp.x, static_cast<float>(f.server.Region().heightRange.x) + 1.0f, c.plan.camp.z);
    f.Until([&] { return false; }, 10);   // the SpawnChoice arrives
    ASSERT_TRUE(f.server.TeleportPlayer(second.client->Slot(), deep));
    ASSERT_TRUE(f.Until([&] { return f.server.Fighter(second.client->Slot()).dead; }, 60));
    ASSERT_TRUE(f.Until([&] { return !f.server.Fighter(second.client->Slot()).dead; }, 900));
    const glm::vec3 stood = f.server.GetPlayer(second.client->Slot())->position;
    EXPECT_LT(glm::length(glm::vec2(stood.x - plan.attackers[2].x, stood.z - plan.attackers[2].z)), 1.0f) << "at A3, the chosen point";
    ASSERT_TRUE(f.Until([&] { return !second.client->RoundOf().castle.tickets.empty() && second.client->RoundOf().castle.tickets[0].tickets == 5; }, 60));

    // The defender walks out of the curtain and the attacker holds the sanctum: the attackers win, 1 defender escaped.
    ASSERT_TRUE(f.server.TeleportPlayer(first.client->Slot(), c.plan.camp + glm::vec3(4.0f, 0.1f, 0.0f)));
    const glm::vec3 room(c.plan.keep.x, c.plan.keepGround + 0.05f, c.plan.keep.y);
    ASSERT_TRUE(f.server.TeleportPlayer(second.client->Slot(), room));
    ASSERT_TRUE(f.Until([&] { return second.client->RoundOf().phase == sim::RoundPhase::Ended; }, 400));
    EXPECT_EQ(second.client->RoundOf().end, sim::RoundEnd::Held);
    EXPECT_EQ(second.client->RoundOf().castle.winnerSide, second.client->SideOf(second.client->Slot()));
    EXPECT_EQ(second.client->RoundOf().castle.escaped, 1u);
}

namespace {
    /// The input that looks from `bot`'s eye at `target`.
    sim::PlayerInput LookFrom(const SiegeField::Bot& bot, const glm::vec3& target) {
        sim::PlayerInput in;
        const glm::vec3 eye = bot.client->Player().position + glm::vec3(0.0f, bot.client->Tuning().eyeHeight, 0.0f);
        sim::AimAngles(target - eye, in.yaw, in.pitch);
        return in;
    }

    /// `bot` presses Use once at `target` (the button held for 1 tick), then stands still for `passes` passes.
    void UseAt(SiegeField& f, SiegeField::Bot& bot, const glm::vec3& target, int passes) {
        bot.control = [&bot, target, first = true]() mutable {
            sim::PlayerInput in = LookFrom(bot, target);
            if (first) in.buttons = sim::PlayerButton_Use;
            first = false;
            return in;
        };
        f.Until([] { return false; }, passes);
        bot.control = nullptr;
    }

    /// The castle event with a short Muster: `first` claims the hall and defends, `second` attacks; returns once Live.
    bool StartLiveEvent(SiegeField& f, const Castle& c, SiegeField::Bot& first, SiegeField::Bot& second) {
        if (!f.Until([&] { return second.client->State() == net::ClientState::Playing && first.client->State() == net::ClientState::Playing; }, 1200)) return false;
        if (!f.server.TeleportPlayer(first.client->Slot(), voxel::FortFramePoint(c.plan, {64.0f, 4.05f, 40.0f}))) return false;
        if (!f.server.TeleportPlayer(second.client->Slot(), c.plan.camp + glm::vec3(0.0f, 0.1f, 0.0f))) return false;
        if (!f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Muster; }, 600)) return false;
        if (f.server.Fighter(first.client->Slot()).team != sim::kSiegeDefenders) return false;
        return f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600);
    }
}

// [castle-5] A defender tips a cauldron in G2's chamber (castle-siege.md "Other interactions"): the server pours a
// Pitchfall of no player through its hole; the cauldron is empty for 20 s, so a second tip pours nothing.
TEST(CastleEventNet, ACauldronPoursOnceAndRefillsLater) {
    const Castle& c = KnollCastle();
    net::ServerSettings s = SiegeSettings(c);
    s.session.fight.castleEvent = true;
    s.session.fight.musterTicks = 300;
    SiegeField f(s);
    ASSERT_TRUE(f.started);
    SiegeField::Bot& defender = f.AddBot();
    SiegeField::Bot& attacker = f.AddBot();
    ASSERT_TRUE(StartLiveEvent(f, c, defender, attacker));
    ASSERT_EQ(c.plan.cauldrons.size(), 3u);
    const voxel::FortCauldron& pot = c.plan.cauldrons[0];
    // Across the murder hole from the cauldron.
    const glm::vec3 across(c.plan.south.x, 0.0f, c.plan.south.y);
    ASSERT_TRUE(f.server.TeleportPlayer(defender.client->Slot(), pot.at - across * 1.9f + glm::vec3(0.0f, 0.05f, 0.0f)));
    f.Until([] { return false; }, 30);
    const uint32_t spells = f.server.Stats().spellCasts;
    UseAt(f, defender, pot.at + glm::vec3(0.0f, 0.4f, 0.0f), 30);
    EXPECT_EQ(f.server.Stats().cauldronPours, 1u);
    ASSERT_TRUE(f.Until([&] { return f.server.Stats().spellCasts > spells; }, 120)) << "the pour runs as a spell";
    UseAt(f, defender, pot.at + glm::vec3(0.0f, 0.4f, 0.0f), 30);
    EXPECT_EQ(f.server.Stats().cauldronPours, 1u) << "empty until kCauldronRefillTicks are over";
    EXPECT_EQ(f.server.Stats().spellsRefused, 0u);
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 1800));
    for (const auto& bot : f.bots) EXPECT_EQ(bot->client->Hash().hash, f.server.Hash(bot->client->SyncWindow()).hash);
}

// [castle-5] A defender pulls the bell's rope in Live: the compass marks the attacker inside the curtain on the defender's
// ring (a Ward mark from kBellPlace); an attacker's pull rings nothing.
TEST(CastleEventNet, TheBellMarksTheAttackersInsideForTheDefenders) {
    const Castle& c = KnollCastle();
    net::ServerSettings s = SiegeSettings(c);
    s.session.fight.castleEvent = true;
    s.session.fight.musterTicks = 300;
    SiegeField f(s);
    ASSERT_TRUE(f.started);
    SiegeField::Bot& defender = f.AddBot();
    SiegeField::Bot& attacker = f.AddBot();
    ASSERT_TRUE(StartLiveEvent(f, c, defender, attacker));
    ASSERT_NE(c.plan.bellRope, glm::vec3(0.0f));
    const glm::vec3 rope = c.plan.bellRope + glm::vec3(0.0f, 0.9f, 0.0f);
    ASSERT_TRUE(f.server.TeleportPlayer(attacker.client->Slot(), voxel::FortFramePoint(c.plan, {72.0f, 4.05f, 36.0f})));
    f.Until([] { return false; }, 30);
    UseAt(f, attacker, rope, 30);
    EXPECT_EQ(f.server.Stats().bellRings, 0u) << "only a defender rings the bell";

    ASSERT_TRUE(f.server.TeleportPlayer(defender.client->Slot(), voxel::FortFramePoint(c.plan, {70.5f, 4.05f, 34.0f})));
    ASSERT_TRUE(f.server.TeleportPlayer(attacker.client->Slot(), c.plan.wards.at(2) + glm::vec3(0.0f, 0.05f, 0.0f)));
    f.Until([] { return false; }, 30);
    UseAt(f, defender, rope, 10);
    EXPECT_EQ(f.server.Stats().bellRings, 1u) << "uses " << f.server.Stats().uses << ", refused " << f.server.Stats().usesRefused;
    const auto bellMark = [&] {
        for (const net::SiegeMark& m : defender.client->SiegeMarks())
            if (m.kind == sim::SiegeMarkKind::Ward && m.place >= sim::kBellPlace && m.place < sim::kBellPlace + sim::kBellMarks) return true;
        return false;
    };
    ASSERT_TRUE(f.Until(bellMark, 90)) << "the attacker in the upper ward on the defender's ring";
    ASSERT_TRUE(f.Until([&] { return !bellMark(); }, int(sim::kBellTicks) + 120)) << "the bell's marks go when it stops";
}

// [castle-5] A blast at a tunnel torch puts it out (castle-siege.md "Other interactions"): an EntityDespawn removes the
// light on every client; the other lights stay.
TEST(Siege, ABlastAtATunnelTorchPutsItOutOnEveryClient) {
    const Castle& c = KnollCastle();
    SiegeField f(SiegeSettings(c));
    ASSERT_TRUE(f.started);
    SiegeField::Bot& one = f.AddBot();
    SiegeField::Bot& two = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return f.Settled() && one.client->Stats().lightsSpawned > 0 && two.client->Stats().lightsSpawned > 0; }, 1800));
    ASSERT_GE(c.plan.fragileLights.size(), 2u);
    const glm::vec3 torch = c.plan.lights[c.plan.fragileLights[0]].at;
    const glm::vec3 v = torch / 0.125f;
    ASSERT_TRUE(f.server.QueueCast(voxel::SphereQ{glm::ivec3(glm::round(v * 16.0f)), 6 * 16}, 1600));
    ASSERT_TRUE(f.Until([&] { return f.server.Stats().lightsPutOut > 0; }, 120));
    EXPECT_EQ(f.server.Stats().lightsPutOut, 1u) << "the other torch is a turn away";
    ASSERT_TRUE(f.Until([&] { return one.client->Stats().lightsPutOut == 1 && two.client->Stats().lightsPutOut == 1; }, 120));
    ASSERT_TRUE(f.Until([&] { return f.Settled(); }, 1800));
    for (const auto& bot : f.bots) {
        const net::EntityComparison e = net::CompareEntities(f.server.Entities(), bot->client->Entities());
        EXPECT_EQ(e.missing, 0u);
        EXPECT_EQ(e.extra, 0u);
    }
}

// [castle-4] The route bots' steps (castle-siege.md "Bots"): R1 walks out of G2's inner notch past the open door's leaf; R4
// climbs to the mine's mouth first; R5 walks the tunnel's long leg and the undercroft; every route ends in the sanctum.
TEST(SiegeRoutes, EachRouteHasTheStepsItsBotNeeds) {
    const Castle& c = KnollCastle();
    ASSERT_TRUE(c.plan.placed);
    const std::vector<net::SiegeRoute> routes = net::MakeSiegeRoutes(c.plan);
    const auto route = [&](const char* name) -> const net::SiegeRoute* {
        for (const net::SiegeRoute& r : routes)
            if (r.name == name) return &r;
        return nullptr;
    };
    const auto names = [](const net::SiegeRoute& r) {
        std::vector<std::string> out;
        for (const net::SiegeStep& s : r.steps) out.push_back(s.name);
        return out;
    };
    for (const char* name : {"R1", "R2", "R3", "R4", "R5"}) {
        const net::SiegeRoute* r = route(name);
        ASSERT_NE(r, nullptr) << name;
        ASSERT_FALSE(r->steps.empty()) << name;
        EXPECT_EQ(r->steps.back().name, "sanctum") << name;
    }
    const std::vector<std::string> r1 = names(*route("R1"));
    const auto inner = std::find(r1.begin(), r1.end(), "G2 inner");
    ASSERT_NE(inner, r1.end());
    ASSERT_NE(inner + 1, r1.end());
    EXPECT_EQ(*(inner + 1), "G2 doors") << "the walk out of the inner notch";
    const net::SiegeRoute& r4 = *route("R4");
    EXPECT_EQ(r4.steps.front().name, "mouth stairs");
    EXPECT_EQ(r4.steps.front().kind, net::SiegeStep::Kind::Stairs);
    EXPECT_EQ(r4.steps[1].kind, net::SiegeStep::Kind::Breach);
    EXPECT_NEAR(r4.steps.front().at.y, r4.steps[1].box.min.y, 1.0e-4f) << "the stairs end on the bore's floor";
    const std::vector<std::string> r5 = names(*route("R5"));
    const auto tunnel = std::find(r5.begin(), r5.end(), "tunnel");
    ASSERT_NE(tunnel, r5.end()) << "the walk targets in the tunnel's 2 legs";
    const auto after = std::find_if(tunnel, r5.end(), [](const std::string& name) { return name != "tunnel"; });
    ASSERT_NE(after, r5.end());
    EXPECT_EQ(*after, "undercroft");
}

// [castle-6] The castle stands open in Open (castle-siege.md "Phases"): every portcullis rises, G3's too. With G3 down
// the way to the hall was shut while no cast inside the walls runs (the owner's playtest of 2026-12-09).
TEST(CastleEventNet, EveryPortcullisStandsOpenWhileTheCastleIsOpen) {
    const Castle& c = KnollCastle();
    net::ServerSettings s = SiegeSettings(c);
    s.session.fight.castleEvent = true;
    SiegeField f(s);
    ASSERT_TRUE(f.started);
    SiegeField::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Until([&] { return bot.client->State() == net::ClientState::Playing && bot.client->RoundOf().castle.Active(); }, 1200));
    const auto raised = [&] {
        uint32_t up = 0, all = 0;
        for (const auto [e, m] : f.server.Simulation().Scene().Registry().view<const scene::Mechanism>().each()) {
            if (m.desc.kind != scene::MechanismKind::Portcullis) continue;
            ++all;
            up += m.track.count > 0 && m.track.Newest().targetPos == m.desc.maxPos ? 1u : 0u;
        }
        return std::pair{up, all};
    };
    EXPECT_EQ(raised().second, 3u);
    EXPECT_EQ(raised().first, 3u) << "G2's outer and inner and G3's portcullis rise as the event opens";
    EXPECT_EQ(bot.client->RoundOf().phase, sim::RoundPhase::Warmup);
}

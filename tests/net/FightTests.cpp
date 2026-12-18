// docs/design/fight.md ([wp-7]): the fight on the wire (suite FightWire) and in a session (suite Fight): teams at
// the join, blast damage and kills, death (not stepped, casts refused Dead), respawn at the team spawn (never a
// correction), charges (NoCharge), the round to its score limit, falls and lava, a sandbox unchanged, and a 2v2
// match of fighting bots that ends with a winner. One process, loopback links, one manual clock (the `Match`
// harness of MovementTests.cpp as `FightField`).

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.sim;
import vortex.net;

using namespace vortex;

// --- FightWire ------------------------------------------------------------------------------------------------

namespace {
    template <typename T>
    void RefusesTrailingAndMissing(const std::vector<uint8_t>& bytes) {
        T out;
        std::vector<uint8_t> longer = bytes;
        longer.push_back(0);
        EXPECT_FALSE(net::Decode(longer, out));
        EXPECT_FALSE(net::Decode(std::span(bytes).first(bytes.size() - 1), out));
    }

    template <typename T>
    bool DecodesWith(std::vector<uint8_t> bytes, size_t at, uint8_t value) {
        bytes[at] = value;
        T out;
        return net::Decode(bytes, out);
    }
}

TEST(FightWire, MessagesRoundTripAndRefuseBadValues) {
    net::Roster roster;
    roster.players = {{0, 1, 3, 1}, {2, 2, 0, 4}, {5, 1, 65535, 2}};
    {
        const std::vector<uint8_t> bytes = net::Encode(roster);
        net::Roster r;
        ASSERT_TRUE(net::Decode(bytes, r));
        EXPECT_EQ(r, roster);
        RefusesTrailingAndMissing<net::Roster>(bytes);
        EXPECT_FALSE(DecodesWith<net::Roster>(bytes, 3, 3));        // team 3
        EXPECT_FALSE(DecodesWith<net::Roster>(bytes, 11, 0));       // slot 0 twice (9 B an entry since protocol 42)
        EXPECT_FALSE(DecodesWith<net::Roster>(bytes, 10, 3));       // look 3 (2 is the warden's robe since protocol 50)
        net::Roster many;
        for (uint8_t i = 0; i < 65; ++i) many.players.push_back({i, 1, 0, 0});
        std::vector<uint8_t> tooMany = net::Encode(many);           // the encoder keeps 64
        EXPECT_EQ(tooMany[1], 64);
        tooMany[1] = 65;
        for (int i = 0; i < 9; ++i) tooMany.push_back(0);
        net::Roster r2;
        EXPECT_FALSE(net::Decode(tooMany, r2));
    }
    net::RoundUpdate round;
    round.mode = sim::GameMode::Felling;
    round.phase = sim::RoundPhase::Ended;
    round.phaseEndTick = 123456;
    round.score = {7, 9};
    round.scoreLimit = 15;
    round.winner = sim::kDraw;
    round.end = sim::RoundEnd::Forfeit;
    round.overtime = true;
    {
        const std::vector<uint8_t> bytes = net::Encode(round);
        net::RoundUpdate r;
        ASSERT_TRUE(net::Decode(bytes, r));
        EXPECT_EQ(r, round);
        RefusesTrailingAndMissing<net::RoundUpdate>(bytes);
        EXPECT_TRUE(DecodesWith<net::RoundUpdate>(bytes, 1, 3));    // siege
        EXPECT_FALSE(DecodesWith<net::RoundUpdate>(bytes, 1, 4));   // mode 4
        EXPECT_TRUE(DecodesWith<net::RoundUpdate>(bytes, 2, 4));    // [castle-6] phase 4: Muster
        EXPECT_FALSE(DecodesWith<net::RoundUpdate>(bytes, 2, 5));   // phase 5
        EXPECT_FALSE(DecodesWith<net::RoundUpdate>(bytes, 13, 3));  // winner 3
        EXPECT_TRUE(DecodesWith<net::RoundUpdate>(bytes, 13, 2));
        EXPECT_TRUE(DecodesWith<net::RoundUpdate>(bytes, 14, 5));   // siege: Held
        EXPECT_TRUE(DecodesWith<net::RoundUpdate>(bytes, 14, 6));   // [castle-6] end 6: Broken
        EXPECT_FALSE(DecodesWith<net::RoundUpdate>(bytes, 14, 7));  // end 7
        EXPECT_FALSE(DecodesWith<net::RoundUpdate>(bytes, 15, 2));  // overtime 2
    }
    // Siege: the attackers' hold travels after the overtime byte.
    net::RoundUpdate siege;
    siege.mode = sim::GameMode::Siege;
    siege.phase = sim::RoundPhase::Live;
    siege.holdSince = 0x01020304;
    siege.holdTicks = 1800;
    {
        const std::vector<uint8_t> bytes = net::Encode(siege);
        net::RoundUpdate r;
        ASSERT_TRUE(net::Decode(bytes, r));
        EXPECT_EQ(r, siege);
        EXPECT_EQ(bytes[16], 0x04);   // holdSince, little end first
        RefusesTrailingAndMissing<net::RoundUpdate>(bytes);
    }
    net::KillNotice kill{98765, 3, 2, sim::DamageCause::Lava, net::KillNotice::kCredited};
    {
        const std::vector<uint8_t> bytes = net::Encode(kill);
        net::KillNotice k;
        ASSERT_TRUE(net::Decode(bytes, k));
        EXPECT_EQ(k, kill);
        RefusesTrailingAndMissing<net::KillNotice>(bytes);
        EXPECT_FALSE(DecodesWith<net::KillNotice>(bytes, 7, 0));    // cause 0
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 6));     // Goblin ([chr-3])
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 7));     // [castle-6] Leave
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 8));     // [trap-1] Trap
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 9));     // [foe-2] Gang
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 10));    // Frost (magic.md spell 14)
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 11));    // Drown (swimming.md "Breath")
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 12));    // Boss (summit-tower.md "The fight")
        EXPECT_FALSE(DecodesWith<net::KillNotice>(bytes, 7, 13));   // cause 13
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 7, 5));     // Crush (reserved for [si-2]) decodes
        EXPECT_FALSE(DecodesWith<net::KillNotice>(bytes, 8, 2));    // flags 2
        EXPECT_FALSE(DecodesWith<net::KillNotice>(bytes, 6, 4));    // killer slot 3 + 1 = the victim
        EXPECT_TRUE(DecodesWith<net::KillNotice>(bytes, 6, 0));     // no killer
    }
    // The owner block's flags and the two new rejections.
    net::Snapshot snap;
    snap.tick = 10;
    snap.hasOwner = true;
    snap.castRejected = net::CastRejection::Dead;
    snap.fight = {37, 2, 41, net::Snapshot::Fight::kDead | net::Snapshot::Fight::kProtected, 150, 4, 250, 3, 91};
    snap.others.push_back({3, glm::vec3(1.0f, 2.0f, 3.0f), 77, 1, static_cast<uint8_t>(55 | net::RemotePlayer::kDeadBit)});
    {
        const std::vector<uint8_t> bytes = net::Encode(snap);
        net::Snapshot s;
        ASSERT_TRUE(net::Decode(bytes, s));
        EXPECT_EQ(s.fight, snap.fight);
        EXPECT_EQ(s.castRejected, net::CastRejection::Dead);
        ASSERT_EQ(s.others.size(), 1u);
        EXPECT_EQ(s.others[0], snap.others[0]);
        const size_t flagsAt = net::kSnapshotHeaderBytes - 2 + 32 + 3;   // header without the counts, the old owner block, health/charges/chargeTicks
        EXPECT_FALSE(DecodesWith<net::Snapshot>(bytes, flagsAt, 16));
        EXPECT_TRUE(DecodesWith<net::Snapshot>(bytes, flagsAt, 15));   // protocol 30: kLeashed 8
        const size_t rejectedAt = net::kSnapshotHeaderBytes - 2 + 31;
        EXPECT_TRUE(DecodesWith<net::Snapshot>(bytes, rejectedAt, 15));   // [castle-6] Held is the last
        EXPECT_FALSE(DecodesWith<net::Snapshot>(bytes, rejectedAt, 16));
        EXPECT_FALSE(DecodesWith<net::Snapshot>(bytes, rejectedAt, 6)) << "6 is retired";
    }
    EXPECT_STREQ(net::ToString(net::CastRejection::NoCharge), "no charge");
    EXPECT_STREQ(net::ToString(net::CastRejection::Dead), "dead");
    EXPECT_EQ(net::kProtocolVersion, 50);   // 50: [mine-5] Look_Warden; 43: BossStatus, Boss 12; 46: [foe-7] FoeThrow::id and fate; 45: [phys-6] MechanismDesc_Rideable; 42: [foe-5] RosterEntry::look; 41: [swim-1] Drown 11, the breath; 38: [pz-3] Hello::name, QuestState; 37: [pz-2] the puzzle devices; 36: Ice Peaks, Frost 10, Map_Spike; 35: Welcome::maxWindowChunks; 34: [trap-1] the trap kinds, Trap 8; 33: [foe-2] foe kinds, FoeThrows; 32: [spread-S2] Map_Burn; 31: a zone's spared players; 30: kLeashed; 29: the stream flag; 28: [mech-2]; 27: [castle-6]'s event on the wire (26: charged casts; 25: the kill marker, [chr-4], Muster, SiegeMark)
}

TEST(FightWire, SizesAreAsDesigned) {
    net::Snapshot none, owner;
    owner.hasOwner = true;
    EXPECT_EQ(net::Encode(owner).size() - net::Encode(none).size(), 66u);   // the magic state is 19 B (mana, gap, burnTicks), killSeq 1 B, breath 1 B, spellCharge 1 B
    EXPECT_EQ(net::kSnapshotOwnerBytes, 66u);
    net::Snapshot one = owner;
    one.others.push_back({});
    EXPECT_EQ(net::Encode(one).size() - net::Encode(owner).size(), 20u);    // + statusBits (Leaping and Burning in bits 6-7), + charge
    net::Roster roster;
    roster.players.push_back({});
    EXPECT_EQ(net::Encode(roster).size(), 2u + 9u) << "9 B per player: the look since protocol 42, the shared area tag since 30 (the side tag since 27)";
    EXPECT_EQ(net::kSnapshotPlayerBytes, 20u);
    // The Welcome's fight fields are its 7 bytes before the zone lead ([mag-2]) and the window limit (the last byte):
    // without them it does not decode.
    net::Welcome w;
    w.region.terrain.voxelSize = 0.125f;
    w.fight = {sim::GameMode::Deathmatch, 100, 3, 72, 180};
    const std::vector<uint8_t> bytes = net::Encode(w);
    net::Welcome back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back.fight, w.fight);
    EXPECT_FALSE(net::Decode(std::span(bytes).first(bytes.size() - 9), back));
    EXPECT_EQ(bytes[bytes.size() - 9], 1);   // mode
    EXPECT_EQ(bytes[bytes.size() - 7], 3);   // max charges
    EXPECT_EQ(bytes[bytes.size() - 2], 24);  // [mag-2] the zone lead
    EXPECT_EQ(bytes[bytes.size() - 1], 0);   // the window limit: none
    net::Roster four;
    for (uint8_t i = 0; i < 4; ++i) four.players.push_back({i, static_cast<sim::TeamId>(1 + i % 2), 0, 0});
    EXPECT_EQ(net::Encode(four).size(), 38u);   // 9 B per player since protocol 42
    EXPECT_EQ(net::Encode(net::RoundUpdate{}).size(), 23u);   // siege: + holdSince, holdTicks; [castle-6] + the castle flags
    EXPECT_EQ(net::kRoundUpdateBytes, 23u);
    // [castle-6] With an event: the claim, the points, the result, the reset, the dome and 3 B per attacker side.
    net::RoundUpdate event;
    event.castle.flags = sim::CastleEventView::kEvent;
    EXPECT_EQ(net::Encode(event).size(), net::kRoundUpdateCastleBytes);
    EXPECT_EQ(net::kRoundUpdateCastleBytes, 43u);
    event.castle.tickets = {{2, 8}, {3, 6}};
    EXPECT_EQ(net::Encode(event).size(), 43u + 2u * net::kRoundUpdateSideBytes);
    EXPECT_EQ(net::Encode(net::SpawnChoice{}).size(), net::kSpawnChoiceBytes);
    EXPECT_EQ(net::Encode(net::KillNotice{}).size(), 9u);
}

// --- Fight: sessions ------------------------------------------------------------------------------------------

namespace {
    constexpr int kGround = 96;                    // flat ground: voxels y < 96 (12 m at 0.125 m)

    voxel::WorldMaterials DefaultIds() {
        voxel::MaterialLibrary scratch;
        return voxel::RegisterDefaultWorldMaterials(scratch);
    }

    /// 7 x 7 chunks of play (-16 .. 12 m at 0.125 m) on flat ground at 12 m.
    sim::RegionDesc FlatRegion() {
        sim::RegionDesc r;
        r.templateId = sim::RegionTemplateId::Empty;
        r.seed = 99;
        r.playMinChunk = {-4, -4};
        r.playMaxChunk = {3, 3};
        r.heightRange = {0.0f, 32.0f};
        r.generator = sim::RegionGenerator::Flat;
        r.flatGroundVoxels = kGround;
        r.terrain.voxelSize = 0.125f;
        r.terrain.materials = DefaultIds();
        return r;
    }

    /// A deathmatch on the flat region: team spawns at (-6, -2) and (6, -2), two players start it, a 1-tick countdown,
    /// a stronger blast.
    sim::FightRules FightRulesForTests() {
        sim::FightRules f;
        f.mode = sim::GameMode::Deathmatch;
        f.teamSpawns = {glm::vec2(-6.0f, -2.0f), glm::vec2(6.0f, -2.0f)};
        f.minPlayers = 2;
        f.countdownTicks = 1;
        f.endTicks = 60;
        f.endSession = false;
        // 80 at the centre (the game's 60 is sim's pin): the victim of the kill scenario falls into the first crater,
        // and the second blast, at the crater's floor, then still takes the rest of its health.
        f.blast = {80, 1200};
        return f;
    }

    net::ServerSettings Settings(sim::FightRules fight = FightRulesForTests()) {
        net::ServerSettings s;
        s.session.region = FlatRegion();
        s.session.packHidden = false;
        s.session.fight = fight;
        s.simulation.jobThreads = 2;
        s.simulation.physics.threads = 1;
        s.simulation.physics.maxBodies = 2048;
        s.simulation.physics.maxBodyPairs = 4096;
        s.simulation.physics.maxContactConstraints = 4096;
        return s;
    }

    /// A client's end of the link that can hold back what it receives or sends on a channel (review of [wp-7]: an
    /// event batch that arrives after its snapshot, inputs that arrive after a respawn). Held messages keep their
    /// order and are delivered (sent) once the hold is lifted; the other channels pass through.
    class HoldingTransport final : public net::ITransport {
    public:
        explicit HoldingTransport(net::ITransport& inner) : m_Inner(inner) {}
        std::array<bool, net::kChannelCount> holdReceive{}, holdSend{};

        void Send(net::PeerId peer, net::Channel channel, std::span<const uint8_t> data) override {
            const size_t c = static_cast<size_t>(channel);
            if (holdSend[c]) {
                m_Sends.push_back({peer, channel, std::vector<uint8_t>(data.begin(), data.end())});
                return;
            }
            m_Inner.Send(peer, channel, data);
        }
        /// Sends what holdSend kept, in order (call after clearing holdSend).
        void ReleaseSends() {
            for (const Held& h : m_Sends) m_Inner.Send(h.peer, h.channel, h.data);
            m_Sends.clear();
        }
        bool Poll(net::TransportEvent& out) override {
            for (size_t c = 0; c < net::kChannelCount; ++c) {
                if (holdReceive[c] || m_Received[c].empty()) continue;
                out = std::move(m_Received[c].front());
                m_Received[c].pop_front();
                return true;
            }
            while (m_Inner.Poll(out)) {
                const size_t c = static_cast<size_t>(out.channel);
                if (out.type == net::TransportEvent::Type::Received && (holdReceive[c] || !m_Received[c].empty())) {
                    m_Received[c].push_back(std::move(out));
                    continue;
                }
                return true;
            }
            return false;
        }
        double RoundTripSeconds(net::PeerId peer) const override { return m_Inner.RoundTripSeconds(peer); }
        size_t ReliableBytesInFlight(net::PeerId peer) const override { return m_Inner.ReliableBytesInFlight(peer); }
        size_t ChannelBytesInFlight(net::PeerId peer, net::Channel channel) const override { return m_Inner.ChannelBytesInFlight(peer, channel); }
        void Disconnect(net::PeerId peer) override { m_Inner.Disconnect(peer); }

    private:
        struct Held {
            net::PeerId peer = 0;
            net::Channel channel = net::Channel::State;
            std::vector<uint8_t> data;
        };
        net::ITransport& m_Inner;
        std::vector<Held> m_Sends;
        std::array<std::deque<net::TransportEvent>, net::kChannelCount> m_Received;
    };

    /// A server and player clients on loopback links, one manual clock (MovementTests.cpp's Match).
    struct FightField {
        struct Bot {
            net::LoopbackTransport loop;
            HoldingTransport hold{loop};
            std::unique_ptr<net::Client> client;
            std::unique_ptr<sim::Simulation> simulation;
            std::function<sim::PlayerInput(Bot&)> controls;
            uint32_t casts = 0;
        };

        explicit FightField(net::ServerSettings settings = Settings()) : server(std::move(settings), serverLoop) {
            started = server.Start();
            dt = started ? static_cast<double>(server.Simulation().FixedTimeStep()) : 1.0 / 60.0;
        }

        Bot& AddBot(std::function<sim::PlayerInput(Bot&)> controls = {}) {
            auto bot = std::make_unique<Bot>();
            net::ClientSettings cs;
            bot->client = std::make_unique<net::Client>(cs, bot->hold);
            bot->controls = controls ? std::move(controls) : [](Bot&) { return sim::PlayerInput{}; };
            net::LoopbackTransport::Connect(serverLoop, bot->loop);
            bots.push_back(std::move(bot));
            return *bots.back();
        }

        void ClientPass(Bot& bot) {
            if (bot.client->State() == net::ClientState::Welcomed && !bot.simulation) {
                sim::SimulationConfig base;
                base.jobThreads = 2;
                base.chunkCapacity = 4096;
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
                const sim::PlayerInput in = bot.client->Predicting() ? bot.controls(bot) : sim::PlayerInput{};
                const sim::PlayerStepResult r = bot.client->RunTick(in);
                bot.casts += r.cast ? 1u : 0u;
                if (bot.simulation && bot.simulation->Terrain().Stats().pending != 0) bot.simulation->Jobs().WaitIdle();
            }
        }

        void Pass() {
            clock += dt;
            server.Advance(dt);
            if (server.Simulation().Terrain().Stats().pending != 0) server.Simulation().Jobs().WaitIdle();
            for (const std::unique_ptr<Bot>& bot : bots) ClientPass(*bot);
        }
        void Passes(int count) {
            for (int i = 0; i < count; ++i) Pass();
        }
        bool Until(const std::function<bool()>& done, int maxPasses) {
            for (int i = 0; i < maxPasses; ++i) {
                if (done()) return true;
                Pass();
            }
            return done();
        }
        bool Join(int maxPasses = 600) {
            return Until([this] {
                for (const std::unique_ptr<Bot>& bot : bots)
                    if (!bot->client->Predicting()) return false;
                return true;
            }, maxPasses);
        }
        glm::vec3 Feet(uint8_t slot) const { return server.GetPlayer(slot).value_or(sim::PlayerState{}).position; }
        /// The bot leaves (its end of the link goes: the server sees it disconnect).
        void RemoveBot(size_t index) {
            bots[index]->client.reset();
            bots[index]->simulation.reset();
            bots.erase(bots.begin() + static_cast<std::ptrdiff_t>(index));
        }

        double clock = 0.0;
        double dt = 1.0 / 60.0;
        net::LoopbackTransport serverLoop;
        net::Server server;
        bool started = false;
        std::vector<std::unique_ptr<Bot>> bots;
    };

    /// Controls that aim the bot's eye at `target()` (feet, 0.1 m up) and press Cast on the ticks `cast` says.
    std::function<sim::PlayerInput(FightField::Bot&)> Aimer(std::function<glm::vec3()> target, std::function<bool(uint32_t tick)> cast) {
        return [target = std::move(target), cast = std::move(cast)](FightField::Bot& bot) {
            sim::PlayerInput in;
            const glm::vec3 eye = bot.client->Player().position + glm::vec3(0.0f, bot.client->Tuning().eyeHeight, 0.0f);
            sim::AimAngles(target() + glm::vec3(0.0f, 0.1f, 0.0f) - eye, in.yaw, in.pitch);
            if (cast(bot.client->PredictTick())) in.buttons = sim::PlayerButton_Cast;
            return in;
        };
    }

    /// What the kill scenario saw (one run feeds the tests that read it).
    struct KillRun {
        bool ok = false;
        uint32_t killsCounted = 0, killerKills = 0;
        std::array<uint16_t, 2> score{};
        bool victimSawDead = false;
        uint8_t respawnTicksSeen = 0, respawnTicksLater = 0;
        bool aliveAfter = false;
        int16_t healthAfter = 0;
        uint8_t lifeSeqAfter = 0;
        float fromSpawn = 1.0e9f;
        bool frozenWhileDead = false;
        net::CastRejection deadCast = net::CastRejection::None;
        uint64_t correctionsBefore = 0, correctionsAfter = 0, snapsBefore = 0, snapsAfter = 0;
        uint64_t respawns = 0, deathsSeen = 0;
        float errorAfterRespawn = 1.0e9f;
        net::Roster killerRoster;
        net::RoundUpdate killerRound;
        std::vector<net::KillNotice> notices, noticesAgain;
        bool deadBitSeen = false;
        uint8_t attackerHits = 0, attackerKillSeq = 0, victimHits = 0;   // the owner blocks' hit and kill markers
    };

    /// Slot 0 (team 1) kills slot 1 (team 2), 2.5 m in front of it, with blasts at its feet 20 ticks apart (80 + the rest;
    /// a third if the crater took the second); slot 1, dead,
    /// pushes every button and casts; it respawns at team 2's spawn 180 ticks later.
    KillRun RunKill() {
        KillRun out;
        FightField f;
        if (!f.started) return out;
        bool fire = false;
        uint32_t firstCast = 0;
        auto victimFeet = [&f] { return f.Feet(1); };
        FightField::Bot& attacker = f.AddBot(Aimer(victimFeet, [&](uint32_t tick) {
            return fire && (tick == firstCast || tick == firstCast + 20 || tick == firstCast + 40);
        }));
        bool victimPushes = false;
        FightField::Bot& victim = f.AddBot([&](FightField::Bot& bot) {
            sim::PlayerInput in;
            if (!victimPushes) return in;
            in.moveZ = 127;
            in.moveX = 50;
            const uint32_t t = bot.client->PredictTick();
            in.buttons = static_cast<uint8_t>(sim::PlayerButton_Jump | sim::PlayerButton_Run | ((t / 4) % 2 == 0 ? sim::PlayerButton_Cast : 0));
            return in;
        });
        if (!f.Join()) return out;
        if (!f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600)) return out;
        f.Passes(130);                                        // spawn protection (120 ticks) over
        // The victim stands 4 m in front of the attacker.
        f.server.TeleportPlayer(1, f.Feet(0) + glm::vec3(2.5f, 0.05f, 0.0f));
        f.Passes(60);
        firstCast = attacker.client->PredictTick() + 5;
        fire = true;
        if (!f.Until([&] { return f.server.Fighter(1).dead; }, 200)) {
            const net::ServerStats& st = f.server.Stats();
            std::printf("no kill: %u casts from inputs, %u run, %u missed, %u on cooldown, %u damage events (%u hp), victim health %d at (%.2f, %.2f, %.2f), "
                        "attacker at (%.2f, %.2f, %.2f), first cast tick %u\n",
                        st.castsFromInputs, st.castsRun, st.castsMissed, st.castsOnCooldown, st.damageEvents, st.damageTotal, f.server.Fighter(1).health,
                        f.Feet(1).x, f.Feet(1).y, f.Feet(1).z, f.Feet(0).x, f.Feet(0).y, f.Feet(0).z, firstCast);
            return out;
        }
        f.Passes(10);                                         // the death reaches the victim (the craters' corrections come before)
        out.correctionsBefore = victim.client->Prediction().corrections;
        out.snapsBefore = victim.client->Prediction().snaps;
        out.killsCounted = f.server.Stats().kills;
        out.killerKills = f.server.Fighter(0).kills;
        out.score = f.server.RoundState().score;
        fire = false;
        f.Passes(20);
        out.victimSawDead = victim.client->Fight().dead;
        out.attackerHits = attacker.client->Fight().hits;
        out.attackerKillSeq = attacker.client->Fight().killSeq;
        out.victimHits = victim.client->Fight().hits;
        out.respawnTicksSeen = victim.client->Fight().respawnTicks;
        for (const net::RemotePlayerView& o : attacker.client->RemotePlayers()) out.deadBitSeen = out.deadBitSeen || (o.slot == 1 && o.Dead());
        // Dead: every button pushed, nothing moves; its cast edges are refused Dead.
        const glm::vec3 frozen = f.Feet(1);
        victimPushes = true;
        f.Passes(40);
        out.frozenWhileDead = f.Feet(1) == frozen;
        out.deadCast = victim.client->LastCast().rejected;
        out.respawnTicksLater = victim.client->Fight().respawnTicks;
        victimPushes = false;
        out.killerRoster = attacker.client->RosterOf();
        out.killerRound = attacker.client->RoundOf();
        out.notices = attacker.client->TakeKillNotices();
        out.noticesAgain = attacker.client->TakeKillNotices();
        if (!f.Until([&] { return !f.server.Fighter(1).dead; }, 200)) return out;
        f.Passes(40);
        out.aliveAfter = !victim.client->Fight().dead;
        out.healthAfter = f.server.Fighter(1).health;
        out.lifeSeqAfter = victim.client->Fight().lifeSeq;
        const glm::vec3 feet = f.Feet(1);
        out.fromSpawn = glm::length(glm::vec2(feet.x, feet.z) - glm::vec2(6.0f, -2.0f));
        out.correctionsAfter = victim.client->Prediction().corrections;
        out.snapsAfter = victim.client->Prediction().snaps;
        out.respawns = victim.client->Prediction().respawns;
        out.deathsSeen = victim.client->Prediction().deathsSeen;
        out.errorAfterRespawn = victim.client->Prediction().lastError;
        out.ok = true;
        return out;
    }
}

TEST(Fight, TeamsAreBalancedAtJoin) {
    FightField f;
    ASSERT_TRUE(f.started);
    for (int i = 0; i < 3; ++i) f.AddBot();
    ASSERT_TRUE(f.Join());
    f.Passes(10);
    EXPECT_EQ(f.server.Fighter(0).team, 1);
    EXPECT_EQ(f.server.Fighter(1).team, 2);
    EXPECT_EQ(f.server.Fighter(2).team, 1);
    for (const auto& bot : f.bots) {
        const net::Roster& r = bot->client->RosterOf();
        ASSERT_EQ(r.players.size(), 3u);
        for (uint8_t s = 0; s < 3; ++s) EXPECT_EQ(bot->client->TeamOf(s), s == 1 ? 2 : 1);
    }
    // Each starts at its team's spawn (2 m ring), not the template's.
    for (uint8_t s = 0; s < 3; ++s) {
        const glm::vec3 feet = f.Feet(s);
        const glm::vec2 spawn = s == 1 ? glm::vec2(6.0f, -2.0f) : glm::vec2(-6.0f, -2.0f);
        EXPECT_LT(glm::length(glm::vec2(feet.x, feet.z) - spawn), 2.1f) << "slot " << int(s);
    }
}

TEST(Fight, ABlastKillsAndTheVictimRespawnsAtItsTeamSpawnAfter180Ticks) {
    const KillRun r = RunKill();
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.killsCounted, 1u);
    EXPECT_EQ(r.killerKills, 1);
    EXPECT_EQ(r.score, (std::array<uint16_t, 2>{1, 0}));
    EXPECT_TRUE(r.victimSawDead);
    EXPECT_GT(r.respawnTicksSeen, r.respawnTicksLater);       // counting down
    EXPECT_GT(r.respawnTicksSeen, 0);
    EXPECT_TRUE(r.aliveAfter);
    EXPECT_EQ(r.healthAfter, 100);
    EXPECT_EQ(r.lifeSeqAfter, 2);
    EXPECT_LT(r.fromSpawn, 2.1f);
}

TEST(Fight, TheAttackersOwnerBlockCountsItsHitsAndItsKill) {
    const KillRun r = RunKill();
    ASSERT_TRUE(r.ok);
    // Two or three blasts hit (the kill's included); one kill: the client's hit and kill markers follow these counters.
    EXPECT_GE(r.attackerHits, 2);
    EXPECT_EQ(r.attackerKillSeq, 1);
    EXPECT_EQ(r.victimHits, 0);
}

TEST(Fight, ADeadPlayerIsNotSteppedAndItsCastsAreRefusedDead) {
    const KillRun r = RunKill();
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.frozenWhileDead);
    EXPECT_EQ(r.deadCast, net::CastRejection::Dead);
}

TEST(Fight, ARespawnIsNotACorrection) {
    const KillRun r = RunKill();
    ASSERT_TRUE(r.ok);
    EXPECT_EQ(r.correctionsAfter, r.correctionsBefore);
    EXPECT_EQ(r.snapsAfter, r.snapsBefore);
    EXPECT_EQ(r.respawns, 1u);
    EXPECT_EQ(r.deathsSeen, 1u);
    EXPECT_LT(r.errorAfterRespawn, 0.02f);
}

TEST(Fight, TheClientSeesRosterRoundAndKills) {
    const KillRun r = RunKill();
    ASSERT_TRUE(r.ok);
    bool listed = false;
    for (const net::RosterEntry& e : r.killerRoster.players)
        if (e.slot == 0) listed = e.kills == 1;
    EXPECT_TRUE(listed);
    EXPECT_EQ(r.killerRound.score, (std::array<uint16_t, 2>{1, 0}));
    EXPECT_EQ(r.killerRound.phase, sim::RoundPhase::Live);
    ASSERT_EQ(r.notices.size(), 1u);
    EXPECT_EQ(r.notices[0].victim, 1);
    EXPECT_EQ(r.notices[0].killer, 1);                        // slot 0 + 1
    EXPECT_EQ(r.notices[0].cause, sim::DamageCause::Blast);
    EXPECT_EQ(r.notices[0].flags, net::KillNotice::kCredited);
    EXPECT_TRUE(r.noticesAgain.empty());
}

TEST(Fight, RemoteDeadPlayersCarryTheDeadBit) {
    const KillRun r = RunKill();
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(r.deadBitSeen);
}

TEST(Fight, CastsWithoutAChargeAreRefusedNoCharge) {
    FightField f;
    ASSERT_TRUE(f.started);
    uint32_t first = 0;
    std::vector<uint32_t> at;
    auto ground = [&f] { return f.Feet(0) + glm::vec3(0.0f, 0.0f, -5.0f); };
    f.AddBot(Aimer(ground, [&](uint32_t tick) { return std::find(at.begin(), at.end(), tick) != at.end(); }));
    f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    f.Passes(20);
    first = f.bots[0]->client->PredictTick() + 5;
    at = {first, first + 16, first + 32, first + 48};
    f.Passes(80);
    EXPECT_EQ(f.server.Stats().castsRun, 3u);
    EXPECT_EQ(f.server.Stats().castsRefusedNoCharge, 1u);
    EXPECT_EQ(f.bots[0]->client->LastCast().rejected, net::CastRejection::NoCharge);
    at = {first + 80};                                         // the first charge is back at first + 72
    f.Passes(40);
    EXPECT_EQ(f.server.Stats().castsRun, 4u);
    EXPECT_EQ(f.server.Stats().castsRefusedNoCharge, 1u);
}

TEST(Fight, ARoundEndsAtTheScoreLimit) {
    sim::FightRules rules = FightRulesForTests();
    rules.scoreLimit = 2;
    rules.respawnTicks = 30;
    rules.protectTicks = 10;
    rules.endSession = true;
    FightField f(Settings(rules));
    ASSERT_TRUE(f.started);
    bool fire = false;
    uint32_t firstCast = 0;
    f.AddBot(Aimer([&f] { return f.Feet(1); }, [&](uint32_t tick) { return fire && (tick == firstCast || tick == firstCast + 20 || tick == firstCast + 40); }));
    f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    for (int kill = 0; kill < 2; ++kill) {
        f.Passes(20);
        f.server.TeleportPlayer(1, f.Feet(0) + glm::vec3(2.5f, 0.05f, 0.0f));
        f.Passes(30);
        firstCast = f.bots[0]->client->PredictTick() + 5;
        fire = true;
        ASSERT_TRUE(f.Until([&] { return f.server.Stats().kills == static_cast<uint32_t>(kill + 1); }, 200)) << "kill " << kill;
        fire = false;
        if (kill == 0) ASSERT_TRUE(f.Until([&] { return !f.server.Fighter(1).dead; }, 200));
    }
    EXPECT_EQ(f.server.RoundState().phase, sim::RoundPhase::Ended);
    EXPECT_EQ(f.server.RoundState().winner, 1);
    EXPECT_EQ(f.server.RoundState().end, sim::RoundEnd::Score);
    f.Passes(10);
    for (const auto& bot : f.bots) {
        EXPECT_EQ(bot->client->RoundOf().phase, sim::RoundPhase::Ended);
        EXPECT_EQ(bot->client->RoundOf().winner, 1);
        EXPECT_EQ(bot->client->RoundOf().score, (std::array<uint16_t, 2>{2, 0}));
    }
    EXPECT_FALSE(f.server.SessionOver());
    ASSERT_TRUE(f.Until([&] { return f.server.SessionOver(); }, 120));
    f.Passes(5);
    EXPECT_EQ(f.server.ClientCount(), 0u);                    // end_session: every peer disconnected
}

TEST(Fight, SandboxSessionsKeepTodaysCasts) {
    FightField f(Settings(sim::SandboxRules()));
    ASSERT_TRUE(f.started);
    uint32_t first = 0;
    f.AddBot(Aimer([&f] { return f.Feet(0) + glm::vec3(0.0f, 0.0f, -5.0f); },
                   [&](uint32_t tick) { return first != 0 && tick >= first && tick < first + 160 && (tick - first) % 16 == 0; }));
    f.AddBot();
    ASSERT_TRUE(f.Join());
    f.Passes(20);
    first = f.bots[0]->client->PredictTick() + 5;
    f.Passes(200);
    EXPECT_EQ(f.server.Stats().castsRun, 10u);
    EXPECT_EQ(f.server.Stats().damageEvents, 0u);
    EXPECT_EQ(f.server.Stats().castsRefusedNoCharge, 0u);
    EXPECT_EQ(f.server.RoundState().phase, sim::RoundPhase::Warmup);
    const net::FightView& v = f.bots[0]->client->Fight();
    EXPECT_FALSE(v.Active());
    EXPECT_EQ(v.health, 100);
    EXPECT_EQ(v.charges, 0);
    EXPECT_FALSE(v.dead || v.protectedNow || v.spectator);
    EXPECT_EQ(f.server.Fighter(0).team, sim::kNoTeam);
}

TEST(Fight, FallsAndLavaHurtOnlyInALiveRound) {
    FightField f;
    ASSERT_TRUE(f.started);
    f.AddBot();
    ASSERT_TRUE(f.Join());
    f.Passes(20);
    // Warmup (one player): a 10 m fall hurts nobody.
    ASSERT_EQ(f.server.RoundState().phase, sim::RoundPhase::Warmup);
    f.server.TeleportPlayer(0, f.Feet(0) + glm::vec3(0.0f, 10.0f, 0.0f));
    f.Passes(120);
    EXPECT_EQ(f.server.Fighter(0).health, 100);
    EXPECT_TRUE(f.server.GetPlayer(0)->OnGround());
    f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    f.Passes(130);                                             // spawn protection over
    f.server.TeleportPlayer(0, f.Feet(0) + glm::vec3(0.0f, 10.0f, 0.0f));
    f.Passes(120);
    const int expected = 100 - sim::FallDamage(sim::FightRules{}, -std::sqrt(2.0f * 9.81f * 10.0f));
    EXPECT_NEAR(f.server.Fighter(0).health, expected, 2);
    EXPECT_LT(f.server.Fighter(0).health, 100);
    // Lava under slot 1's feet: 20 at once, 40 after 15 ticks.
    const glm::vec3 feet = f.Feet(1);
    const glm::ivec3 v = f.server.Simulation().World().WorldToVoxel(glm::dvec3(feet) - glm::dvec3(0.0, 0.05, 0.0));
    const uint8_t lava = f.server.Simulation().WorldMaterialIds().lava;
    ASSERT_NE(f.server.ApplyOp(sim::WorldOp::Box(v - glm::ivec3(6, 1, 6), v + glm::ivec3(7, 1, 7), lava)), 0u);
    ASSERT_TRUE(f.Until([&] { return f.server.Fighter(1).health < 100; }, 10));
    EXPECT_EQ(f.server.Fighter(1).health, 80);
    f.Passes(15);
    EXPECT_EQ(f.server.Fighter(1).health, 60);
}

// --- Breath (swimming.md "Breath") --------------------------------------------------------------------------------

namespace {
    /// A closed tank of water in the ground under x, z 0..4 m: from 4 m to 0.5 m under the surface.
    bool FillTank(FightField& f) {
        return f.server.ApplyOp(sim::WorldOp::Box({0, kGround - 32, 0}, {32, kGround - 4, 32}, f.server.Simulation().WorldMaterialIds().water)) != 0;
    }
    constexpr glm::vec3 kInTank(2.0f, 9.0f, 2.0f);

    sim::FightRules OpenWorldRules() {
        sim::FightRules rules = sim::SandboxRules();
        rules.pve = true;
        return rules;
    }
}

// The server's breath, tick by tick, is what the offline game's own sim::StepBreath gives for the same positions.
TEST(Breath, TheServerDrownsAPlayerOfTheOpenWorldAtTheExactTick) {
    FightField f(Settings(OpenWorldRules()));
    ASSERT_TRUE(f.started);
    FightField::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(FillTank(f));
    f.Passes(20);
    ASSERT_TRUE(f.server.TeleportPlayer(0, kInTank));
    sim::Breath offline = f.server.Fighter(0).breath;
    ASSERT_EQ(offline, sim::Breath{});
    uint64_t teleport = 0;   // the snaps of this test's own teleport
    int health = 100, under = 0, emptyAt = 0, hurtAt = 0;
    const float eye = sim::PlayerTuning{}.eyeHeight;
    while (!f.server.Fighter(0).dead && under < 2400) {
        const uint32_t before = f.server.TickNumber();
        f.Pass();
        ASSERT_EQ(f.server.TickNumber(), before + 1);
        const bool head = sim::HeadUnderWater(f.server.Simulation().World(), f.Feet(0), eye);
        under += head ? 1 : 0;
        health -= sim::StepBreath(offline, head);
        ASSERT_EQ(f.server.Fighter(0).breath, offline) << under;
        ASSERT_EQ(f.server.Fighter(0).health, health) << under;
        if (offline.left == 0 && emptyAt == 0) emptyAt = under;
        if (health < 100 && hurtAt == 0) hurtAt = under;
        if (under == 60) teleport = bot.client->Prediction().snaps;
        if (under == 600) EXPECT_NEAR(bot.client->Fight().breath, 128, 4) << "half the breath on the client";
        if (under == 1300) EXPECT_EQ(bot.client->Fight().breath, 0);
    }
    EXPECT_EQ(emptyAt, 1200);
    EXPECT_EQ(hurtAt, 1230);
    EXPECT_EQ(under, 1800);
    f.Passes(10);
    const std::vector<net::KillNotice> kills = bot.client->TakeKillNotices();
    ASSERT_EQ(kills.size(), 1u);
    EXPECT_EQ(kills[0].cause, sim::DamageCause::Drown);
    EXPECT_EQ(kills[0].killer, 0);
    // The new life starts with a full breath.
    ASSERT_TRUE(f.Until([&] { return !f.server.Fighter(0).dead; }, 300));
    EXPECT_EQ(f.server.Fighter(0).breath, sim::Breath{});
    EXPECT_EQ(f.server.Fighter(0).health, 100);
    f.Passes(10);
    EXPECT_EQ(bot.client->Fight().breath, 255);
    EXPECT_EQ(bot.client->Prediction().snaps, teleport);
}

TEST(Breath, ItHurtsInAFightAndGoesWithThePlayerWhoLeaves) {
    FightField f;
    ASSERT_TRUE(f.started);
    f.AddBot();
    f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    f.Passes(130);
    ASSERT_TRUE(FillTank(f));
    ASSERT_TRUE(f.server.TeleportPlayer(1, kInTank));
    ASSERT_TRUE(f.Until([&] { return f.server.Fighter(1).health < 100; }, 1300));
    EXPECT_EQ(f.server.Fighter(1).health, 95);
    EXPECT_EQ(f.server.Fighter(1).breath.left, 0);
    EXPECT_EQ(f.server.Fighter(0).breath, sim::Breath{});
    // It leaves under water; the next player of the slot has all its breath.
    f.RemoveBot(1);
    ASSERT_TRUE(f.Until([&] { return !f.server.GetPlayer(1).has_value(); }, 60));
    f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.server.GetPlayer(1).has_value());
    EXPECT_EQ(f.server.Fighter(1).breath, sim::Breath{});
}

TEST(Breath, ItStaysFullWhereNobodyIsHurt) {
    FightField f(Settings(sim::SandboxRules()));
    ASSERT_TRUE(f.started);
    FightField::Bot& bot = f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(FillTank(f));
    ASSERT_TRUE(f.server.TeleportPlayer(0, kInTank));
    f.Passes(120);
    EXPECT_TRUE(sim::HeadUnderWater(f.server.Simulation().World(), f.Feet(0), sim::PlayerTuning{}.eyeHeight));
    EXPECT_EQ(f.server.Fighter(0).breath, sim::Breath{});
    EXPECT_EQ(bot.client->Fight().breath, 255);
}

// --- Review of [wp-7]: death, respawn and late inputs; kill credit; the roster; felling --------------------------

namespace {
    /// Joins every bot, waits for the Live round and for the spawn protection (120 ticks) to end.
    bool LiveRound(FightField& f) {
        if (!f.Join()) return false;
        if (!f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600)) return false;
        f.Passes(130);
        return true;
    }

    /// Kills `slot` by the void (its feet half a metre above the region's floor; fight.md "Damage").
    bool KillByVoid(FightField& f, uint8_t slot) {
        const glm::vec3 feet = f.Feet(slot);
        if (!f.server.TeleportPlayer(slot, glm::vec3(feet.x, 0.5f, feet.z))) return false;
        return f.Until([&] { return f.server.Fighter(slot).dead; }, 10);
    }

    /// Walks a circle of about 2.5 m (the yaw turns every tick).
    sim::PlayerInput Circle(FightField::Bot& bot) {
        sim::PlayerInput in;
        in.moveZ = 127;
        in.yaw = static_cast<uint16_t>(bot.client->PredictTick() * 300u);
        return in;
    }

    constexpr size_t kEvents = static_cast<size_t>(net::Channel::Events);
    constexpr size_t kBulk = static_cast<size_t>(net::Channel::Bulk);
    constexpr size_t kState = static_cast<size_t>(net::Channel::State);
}

// The respawn is taken once the snapshot's events are applied: a platform built under the team spawn just before the
// respawn reaches the victim only after the respawn's snapshots, and its replay still stands on it.
TEST(Fight, ARespawnWhoseEventsArriveAfterItsSnapshotIsNotACorrection) {
    FightField f;
    ASSERT_TRUE(f.started);
    f.AddBot();
    FightField::Bot& victim = f.AddBot();
    ASSERT_TRUE(LiveRound(f));
    ASSERT_TRUE(KillByVoid(f, 1));
    ASSERT_TRUE(f.Until([&] { return victim.client->Fight().dead; }, 20));
    f.Passes(5);
    const net::PredictionStats before = victim.client->Prediction();
    const uint32_t respawnTick = f.server.Fighter(1).respawnTick;
    ASSERT_TRUE(f.Until([&] { return f.server.TickNumber() + 6 >= respawnTick; }, 400));
    victim.hold.holdReceive[kEvents] = true;
    // A 2 m stone platform (12 .. 14 m) over team 2's spawn ring (6, -2).
    const voxel::World& w = f.server.Simulation().World();
    const glm::ivec3 lo = w.WorldToVoxel(glm::dvec3(3.0, 12.0, -5.0)), hi = w.WorldToVoxel(glm::dvec3(9.0, 14.0, 1.0));
    ASSERT_NE(f.server.ApplyOp(sim::WorldOp::Box(lo, hi, f.server.Simulation().WorldMaterialIds().stone)), 0u);
    ASSERT_TRUE(f.Until([&] { return !f.server.Fighter(1).dead; }, 20));
    f.Passes(8);                                               // the respawn's snapshots are in, its events are not
    EXPECT_GT(f.Feet(1).y, 13.9f);                             // the server's player stands on the platform
    EXPECT_EQ(victim.client->Prediction().respawns, before.respawns);   // taken once its events are applied
    victim.hold.holdReceive[kEvents] = false;
    f.Passes(60);
    const net::PredictionStats& after = victim.client->Prediction();
    EXPECT_EQ(after.respawns, before.respawns + 1);
    EXPECT_EQ(after.corrections, before.corrections);
    EXPECT_EQ(after.snaps, before.snaps);
    EXPECT_GT(after.compared, before.compared + 10);
    EXPECT_LT(after.lastError, 0.02f);
    EXPECT_GT(victim.client->Player().position.y, 13.9f);
}

// A respawn sooner than the client's lead: the inputs it predicted before it saw the death are the server's first
// inputs of the new life, and the replay steps them.
TEST(Fight, ARespawnSoonerThanTheClientsLeadIsNotACorrection) {
    sim::FightRules rules = FightRulesForTests();
    rules.respawnTicks = 2;
    FightField f(Settings(rules));
    ASSERT_TRUE(f.started);
    f.AddBot();
    FightField::Bot& victim = f.AddBot(Circle);
    ASSERT_TRUE(LiveRound(f));
    const net::PredictionStats before = victim.client->Prediction();
    ASSERT_TRUE(KillByVoid(f, 1));
    ASSERT_TRUE(f.Until([&] { return !f.server.Fighter(1).dead; }, 20));
    f.Passes(60);
    const net::PredictionStats& after = victim.client->Prediction();
    std::printf("short respawn: %llu deaths seen, %llu respawns, %llu corrections (%llu before), lead %u ticks\n",
                static_cast<unsigned long long>(after.deathsSeen), static_cast<unsigned long long>(after.respawns),
                static_cast<unsigned long long>(after.corrections), static_cast<unsigned long long>(before.corrections),
                victim.client->PredictTick() - f.server.TickNumber());
    EXPECT_EQ(after.respawns, before.respawns + 1);
    EXPECT_EQ(after.corrections, before.corrections);
    EXPECT_EQ(after.snaps, before.snaps);
    EXPECT_LT(after.lastError, 0.02f);
}

// A player that joins in the warmup is moved to its team's spawn when the round starts: a respawn, never a correction.
TEST(Fight, AWarmupJoinerMovedAtTheRoundsFirstSpawnIsNotCorrected) {
    FightField f;
    ASSERT_TRUE(f.started);
    FightField::Bot& first = f.AddBot();
    ASSERT_TRUE(f.Join());
    f.Passes(20);
    ASSERT_EQ(f.server.RoundState().phase, sim::RoundPhase::Warmup);
    // 5 m away from the spawn ring: the round's spawn is a long teleport.
    ASSERT_TRUE(f.server.TeleportPlayer(0, f.Feet(0) + glm::vec3(0.0f, 0.05f, 5.0f)));
    f.Passes(60);
    const net::PredictionStats before = first.client->Prediction();
    f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    f.Passes(60);
    const net::PredictionStats& after = first.client->Prediction();
    EXPECT_EQ(after.respawns, before.respawns + 1);
    EXPECT_EQ(after.corrections, before.corrections);
    EXPECT_EQ(after.snaps, before.snaps);
    EXPECT_LT(glm::length(first.client->Player().position - f.Feet(0)), 0.02f);
}

// The round's first spawn reaches a warmup joiner before its prediction starts, and the newest snapshot whose events
// are in is one of the warmup: the prediction starts from that snapshot, and the spawn's snapshot is still a respawn.
TEST(Fight, AFirstSpawnSeenBeforeThePredictionStartsIsNotACorrection) {
    FightField f;
    ASSERT_TRUE(f.started);
    FightField::Bot& first = f.AddBot();
    first.hold.holdReceive[kState] = true;                     // no snapshot yet: the prediction does not start
    ASSERT_TRUE(f.Until([&] { return first.client->State() == net::ClientState::Playing && first.client->Synced(); }, 600));
    ASSERT_FALSE(first.client->Predicting());
    ASSERT_EQ(f.server.RoundState().phase, sim::RoundPhase::Warmup);
    ASSERT_TRUE(f.server.TeleportPlayer(0, f.Feet(0) + glm::vec3(0.0f, 0.05f, 5.0f)));
    f.Passes(3);
    first.hold.holdReceive[kEvents] = true;
    const voxel::World& w = f.server.Simulation().World();
    const glm::ivec3 lo = w.WorldToVoxel(glm::dvec3(-14.0, 12.0, 8.0)), hi = w.WorldToVoxel(glm::dvec3(-13.0, 13.0, 9.0));
    ASSERT_NE(f.server.ApplyOp(sim::WorldOp::Box(lo, hi, f.server.Simulation().WorldMaterialIds().stone)), 0u);
    f.AddBot();
    ASSERT_TRUE(f.Until([&] { return f.server.Fighter(0).lifeSeq == 1; }, 20));
    f.Passes(2);
    first.hold.holdReceive[kState] = false;                    // the warmup's snapshots and the spawn's arrive together
    ASSERT_TRUE(f.Until([&] { return first.client->Predicting(); }, 5));
    first.hold.holdReceive[kEvents] = false;
    f.Passes(60);
    const net::PredictionStats& after = first.client->Prediction();
    EXPECT_EQ(after.respawns, 1u);
    EXPECT_EQ(after.corrections, 0u);
    EXPECT_EQ(after.snaps, 0u);
    EXPECT_LT(glm::length(first.client->Player().position - f.Feet(0)), 0.02f);
}

// A player held over a chunk without a base (plan amendment 7) dies: its pending resume is dropped, so the inputs
// replayed at the respawn are not stepped a second time once the chunk is current again.
TEST(Fight, APlayerThatDiesWhileHeldIsNotSteppedTwiceAfterItsRespawn) {
    FightField f;
    ASSERT_TRUE(f.started);
    f.AddBot();
    bool walk = false;
    FightField::Bot& victim = f.AddBot([&walk](FightField::Bot& bot) { return walk ? Circle(bot) : sim::PlayerInput{}; });
    ASSERT_TRUE(LiveRound(f));
    // The victim's own copy of a ground voxel under its feet differs from the server's: the next HashCheck makes its
    // chunk Requested, and the repair's data is held back.
    const glm::vec3 feet = victim.client->Player().position;
    voxel::World& own = victim.simulation->World();
    const glm::ivec3 v = own.WorldToVoxel(glm::dvec3(feet.x + 0.5, 11.95, feet.z));
    const voxel::WorldMaterials ids = victim.simulation->WorldMaterialIds();
    victim.hold.holdReceive[kBulk] = true;
    uint32_t changed = sim::ApplyOp(own, sim::WorldOp::Box(v, v + glm::ivec3(1), ids.brick)).changed;
    if (changed == 0) changed = sim::ApplyOp(own, sim::WorldOp::Box(v, v + glm::ivec3(1), ids.stone)).changed;
    ASSERT_EQ(changed, 1u);
    const uint64_t takenBefore = victim.client->Prediction().syncTaken;
    ASSERT_TRUE(f.Until([&] { return victim.client->Prediction().syncTaken > takenBefore + 2; }, 400));
    ASSERT_TRUE(KillByVoid(f, 1));
    ASSERT_TRUE(f.Until([&] { return victim.client->Fight().dead; }, 20));
    walk = true;
    victim.hold.holdReceive[kBulk] = false;
    f.Passes(5);
    const net::PredictionStats before = victim.client->Prediction();
    ASSERT_TRUE(f.Until([&] { return !f.server.Fighter(1).dead; }, 300));
    f.Passes(60);
    const net::PredictionStats& after = victim.client->Prediction();
    EXPECT_EQ(after.respawns, before.respawns + 1);
    EXPECT_EQ(after.corrections, before.corrections);
    EXPECT_EQ(after.snaps, before.snaps);
    EXPECT_LT(after.lastError, 0.02f);
}

// Inputs of the dead time that reach the server only after the respawn (held back on the way): their cast edges are
// refused Dead, never a cast from the corpse with a charge of the new life.
TEST(Fight, ALateInputOfTheDeadTimeCastsNothingAfterTheRespawn) {
    FightField f;
    ASSERT_TRUE(f.started);
    f.AddBot();
    uint32_t castBefore = 0;
    FightField::Bot& victim = f.AddBot([&castBefore](FightField::Bot& bot) {
        sim::PlayerInput in;
        const uint32_t t = bot.client->PredictTick();
        if (t < castBefore && (t / 4) % 2 == 0) in.buttons = sim::PlayerButton_Cast;
        return in;
    });
    ASSERT_TRUE(LiveRound(f));
    ASSERT_TRUE(KillByVoid(f, 1));
    castBefore = f.server.Fighter(1).respawnTick;              // every input of the dead time toggles Cast
    victim.hold.holdSend[kState] = true;
    ASSERT_TRUE(f.Until([&] { return !f.server.Fighter(1).dead; }, 300));
    f.Passes(3);
    const net::ServerStats st = f.server.Stats();
    victim.hold.holdSend[kState] = false;
    victim.hold.ReleaseSends();
    f.Passes(20);
    const net::ServerStats& now = f.server.Stats();
    EXPECT_GT(now.inputsLate, st.inputsLate);
    EXPECT_EQ(now.castsFromInputs, st.castsFromInputs);
    EXPECT_EQ(now.castsFromLateInputs, st.castsFromLateInputs);
    EXPECT_GT(now.castsRefusedDead, st.castsRefusedDead);
    EXPECT_EQ(f.server.Fighter(1).charges, FightRulesForTests().maxCharges);
    EXPECT_EQ(f.server.QueuedCasts(), 0u);
}

// The attacker leaves and a new player takes its slot: the victim's later fall credits nobody.
TEST(Fight, AKillCreditNeverPassesToTheNextPlayerOfTheSlot) {
    sim::FightRules rules = FightRulesForTests();
    rules.creditTicks = 3000;                                  // the window outlasts the rejoin whatever it takes
    FightField f(Settings(rules));
    ASSERT_TRUE(f.started);
    bool fire = false;
    uint32_t firstCast = 0;
    f.AddBot(Aimer([&f] { return f.Feet(1); }, [&](uint32_t tick) { return fire && tick == firstCast; }));
    f.AddBot();
    f.AddBot();
    ASSERT_TRUE(LiveRound(f));
    ASSERT_EQ(f.server.Fighter(1).team, 2);
    f.server.TeleportPlayer(1, f.Feet(0) + glm::vec3(2.5f, 0.05f, 0.0f));
    f.Passes(60);
    firstCast = f.bots[0]->client->PredictTick() + 5;
    fire = true;
    ASSERT_TRUE(f.Until([&] { return f.server.Fighter(1).health < 100; }, 100));
    fire = false;
    ASSERT_FALSE(f.server.Fighter(1).dead);
    ASSERT_EQ(f.server.Fighter(1).lastAttacker, 1);
    f.RemoveBot(0);
    ASSERT_TRUE(f.Until([&] { return !f.server.GetPlayer(0).has_value(); }, 30));
    EXPECT_EQ(f.server.Fighter(1).lastAttacker, 0);
    f.AddBot();
    ASSERT_TRUE(f.Until([&] { return f.server.GetPlayer(0).has_value(); }, 300));
    ASSERT_TRUE(KillByVoid(f, 1));
    f.Passes(5);
    EXPECT_EQ(f.server.Stats().kills, 0u);
    EXPECT_EQ(f.server.Fighter(0).kills, 0);
    EXPECT_EQ(f.server.RoundState().score, (std::array<uint16_t, 2>{0, 0}));
}

// Two deaths in one tick: two kill notices, one roster.
TEST(Fight, TwoDeathsInOneTickSendOneRoster) {
    FightField f;
    ASSERT_TRUE(f.started);
    f.AddBot();
    f.AddBot();
    ASSERT_TRUE(LiveRound(f));
    for (const auto& bot : f.bots) (void)bot->client->TakeKillNotices();
    const uint32_t rosters = f.server.Stats().rostersSent;
    for (uint8_t slot = 0; slot < 2; ++slot) {
        const glm::vec3 feet = f.Feet(slot);
        ASSERT_TRUE(f.server.TeleportPlayer(slot, glm::vec3(feet.x, 0.5f, feet.z)));
    }
    f.Pass();
    ASSERT_TRUE(f.server.Fighter(0).dead && f.server.Fighter(1).dead);
    EXPECT_EQ(f.server.Stats().rostersSent, rosters + 1);
    f.Passes(3);
    for (const auto& bot : f.bots) EXPECT_EQ(bot->client->TakeKillNotices().size(), 2u);
}

// Felling: a crown cut while the round waits (warmup casts are free) stands again when the round goes Live.
TEST(Fight, AFellingCrownCutBeforeTheRoundStandsAgainWhenItGoesLive) {
    sim::FightRules rules = FightRulesForTests();
    rules.mode = sim::GameMode::Felling;
    rules.towers = {glm::vec2(-10.0f, 6.0f), glm::vec2(6.0f, 6.0f)};
    rules.countdownTicks = 30;
    FightField f(Settings(rules));
    ASSERT_TRUE(f.started);
    f.AddBot();
    ASSERT_TRUE(f.Join());
    f.Passes(20);
    ASSERT_EQ(f.server.RoundState().phase, sim::RoundPhase::Warmup);
    const voxel::World& w = f.server.Simulation().World();
    const sim::FellingTower tower = sim::BuildFellingTower(w, f.server.Simulation().WorldMaterialIds(), rules.towers[1], w.VoxelSize(), kGround);
    ASSERT_EQ(sim::CountSolid(w, tower.crownMin, tower.crownMax), tower.crownVoxels);
    ASSERT_NE(f.server.ApplyOp(sim::WorldOp::Box(tower.crownMin, tower.crownMax, 0)), 0u);
    ASSERT_EQ(sim::CountSolid(w, tower.crownMin, tower.crownMax), 0u);
    f.AddBot();
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    f.Passes(90);                                              // three crown checks
    EXPECT_EQ(f.server.RoundState().phase, sim::RoundPhase::Live);
    EXPECT_EQ(sim::CountSolid(w, tower.crownMin, tower.crownMax), tower.crownVoxels);
    // Every client holds the rebuilt tower.
    ASSERT_TRUE(f.Until([&] {
        for (const auto& bot : f.bots)
            if (bot->client->AppliedOpSeq() != f.server.LastOpSeq() || !bot->client->Synced()) return false;
        return true;
    }, 600));
    for (const auto& bot : f.bots) EXPECT_EQ(bot->client->Hash().hash, f.server.Hash(bot->client->SyncWindow()).hash);
}

// fight.md "Bots": four fighting pilots, two a side, play a round to its score limit (2) on the flat field.
TEST(Fight, ATwoVersusTwoBotMatchEndsWithAWinner) {
    sim::FightRules rules = FightRulesForTests();
    rules.minPlayers = 4;
    rules.scoreLimit = 2;
    rules.roundTicks = 120 * 60;
    FightField f(Settings(rules));
    ASSERT_TRUE(f.started);
    const auto start = std::chrono::steady_clock::now();
    for (uint64_t i = 0; i < 4; ++i) {
        net::PilotSettings ps;
        ps.fight = true;
        auto pilot = std::make_shared<net::BotPilot>(FlatRegion(), 0xb07 + i, ps);
        f.AddBot([pilot](FightField::Bot& bot) {
            net::Client& c = *bot.client;
            if (c.Fight().dead) return sim::PlayerInput{};
            const sim::TeamId own = c.TeamOf(c.Slot());
            std::vector<net::PilotTarget> enemies;
            for (const net::RemotePlayerView& o : c.RemotePlayers())
                if (c.TeamOf(o.slot) != sim::kNoTeam && c.TeamOf(o.slot) != own && !o.Dead()) enemies.push_back({o.slot, o.position});
            pilot->SetTargets(enemies);
            pilot->SetCanCast((c.Fight().charges > 0 || c.Fight().maxCharges == 0) && c.Player().cooldownTicks == 0);
            return pilot->Next(c.Player());
        });
    }
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Ended; }, 130 * 60));
    const sim::Round& round = f.server.RoundState();
    EXPECT_TRUE(round.winner == 1 || round.winner == 2) << "winner " << int(round.winner);
    // The session stays replicated: the bots stand, the world settles, every client's hash is the server's.
    for (const auto& bot : f.bots) bot->controls = [](FightField::Bot&) { return sim::PlayerInput{}; };
    ASSERT_TRUE(f.Until([&] {
        if (f.server.QueuedCasts() > 0 || f.server.AwakeBodies() > 0) return false;
        for (const auto& bot : f.bots)
            if (bot->client->AppliedOpSeq() != f.server.LastOpSeq() || !bot->client->Synced()) return false;
        return true;
    }, 1200));
    for (const auto& bot : f.bots) EXPECT_EQ(bot->client->Hash().hash, f.server.Hash(bot->client->SyncWindow()).hash);
    std::printf("2v2 bot match: team %d won %d-%d by %s at tick %u (%u kills, %u casts run) in %.1f s wall\n", round.winner, round.score[0],
                round.score[1], sim::ToString(round.end), f.server.TickNumber(), f.server.Stats().kills, f.server.Stats().castsRun,
                std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
}

// [world-4] open-world.md "Parties": an invite travels to the invitee, its yes makes one party on both clients, and a
// member's blasts hurt another member (even of the other team) only by friendly fire (fight.md "Friendly fire", decided
// 2026-12-09): a quarter by default, nothing with friendly_fire = 0.
TEST(PartyNet, AnInviteMakesAPartyAndMembersTakeOnlyFriendlyFire) {
    for (const uint16_t permille : {uint16_t{250}, uint16_t{0}}) {
        SCOPED_TRACE(permille);
        sim::FightRules rules = FightRulesForTests();
        rules.friendlyFirePermille = permille;
        FightField f(Settings(rules));
        ASSERT_TRUE(f.started);
        bool fire = false;
        uint32_t firstCast = 0;
        auto victimFeet = [&f] { return f.Feet(1); };
        FightField::Bot& attacker = f.AddBot(Aimer(victimFeet, [&](uint32_t tick) {
            return fire && (tick == firstCast || tick == firstCast + 20 || tick == firstCast + 40);
        }));
        FightField::Bot& victim = f.AddBot([](FightField::Bot&) { return sim::PlayerInput{}; });
        ASSERT_TRUE(f.Join());
        ASSERT_TRUE(f.Until([&] { return f.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
        f.Passes(130);
        f.server.TeleportPlayer(1, f.Feet(0) + glm::vec3(2.5f, 0.05f, 0.0f));
        f.Passes(60);
        attacker.client->InviteToParty(1);
        ASSERT_TRUE(f.Until([&] { return victim.client->PartyInviteFrom().has_value(); }, 60));
        EXPECT_EQ(*victim.client->PartyInviteFrom(), 0);
        victim.client->AnswerParty(true);
        ASSERT_TRUE(f.Until([&] { return attacker.client->Party().members.size() == 2 && victim.client->Party().members.size() == 2; }, 60));
        EXPECT_EQ(victim.client->Party().members, (std::vector<uint8_t>{0, 1}));
        EXPECT_EQ(f.server.Stats().partyJoins, 1u);
        firstCast = attacker.client->PredictTick() + 5;
        fire = true;
        f.Passes(120);
        EXPECT_FALSE(f.server.Fighter(1).dead);
        EXPECT_EQ(f.server.Fighter(0).hits, 0) << "friendly fire marks no hit";
        if (permille == 0) {
            EXPECT_EQ(f.server.Stats().friendlyHits, 0u);
            EXPECT_EQ(f.server.Fighter(1).health, 100);
            EXPECT_GT(f.server.Stats().partyDamageBlocked, 0u);
        } else {
            // Three blasts of at most 80 at the centre: at most 3 x 20 taken.
            EXPECT_GT(f.server.Stats().friendlyHits, 0u);
            EXPECT_LT(f.server.Fighter(1).health, 100);
            EXPECT_GE(f.server.Fighter(1).health, 100 - 3 * 20);
            EXPECT_EQ(f.server.Stats().partyDamageBlocked, 0u);
        }
    }
}

TEST(PartyNet, PartyMessagesRoundTripAndRefuseBadValues) {
    for (const net::PartyUpdate& u : {net::PartyUpdate{}, net::PartyUpdate{{3, 0, 7}}}) {
        net::PartyUpdate back;
        ASSERT_TRUE(net::Decode(net::Encode(u), back));
        EXPECT_EQ(back, u);
    }
    net::PartyUpdate bad;
    EXPECT_FALSE(net::Decode(net::Encode(net::PartyUpdate{{4}}), bad)) << "a party of one is no party";
    EXPECT_FALSE(net::Decode(net::Encode(net::PartyUpdate{{1, 2, 3, 4, 5}}), bad)) << "more than kMaxPartySize";
    net::PartyAnswer answer;
    ASSERT_TRUE(net::Decode(net::Encode(net::PartyAnswer{5, true}), answer));
    EXPECT_EQ(answer, (net::PartyAnswer{5, true}));
    std::vector<uint8_t> bytes = net::Encode(net::PartyAnswer{5, true});
    bytes[2] = 2;
    EXPECT_FALSE(net::Decode(bytes, answer));
    net::PartyInvite invite;
    ASSERT_TRUE(net::Decode(net::Encode(net::PartyInvite{9}), invite));
    EXPECT_EQ(invite.slot, 9);
    EXPECT_EQ(net::Encode(net::PartyInvite{9}).size(), 2u);
}

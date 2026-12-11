// docs/design/magic.md ([mag-2]): spells in a session. The server captures a Spell edge at its input's tick (dead,
// the capture checks, a charge, the form cooldown), runs it in the cast queue (sim::CastSpell: CastFx, the operations
// through EmitOp, ZoneStart with the lead, ZoneCancel, damage through DealDamage), runs its follow-ups every tick, and
// takes Attune while a player is dead or before its first spawn. A Dash starts at its Spell edge inside StepPlayer on
// the server and on the predicting client alike. One process, loopback links, one manual clock (FightTests.cpp's
// FightField as `SpellYard`).

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.sim;
import vortex.net;

using namespace vortex;

namespace {
    constexpr int kGround = 96;                    // flat ground: voxels y < 96 (12 m at 0.125 m)
    constexpr float kGroundMetres = kGround * 0.125f;

    voxel::WorldMaterials DefaultIds() {
        voxel::MaterialLibrary scratch;
        return voxel::RegisterDefaultWorldMaterials(scratch);
    }

    /// 7 x 7 chunks of play (-16 .. 12 m at 0.125 m) on flat ground at 12 m.
    sim::RegionDesc FlatRegion() {
        sim::RegionDesc r;
        r.templateId = sim::RegionTemplateId::Empty;
        r.seed = 41;
        r.playMinChunk = {-4, -4};
        r.playMaxChunk = {3, 3};
        r.heightRange = {0.0f, 32.0f};
        r.generator = sim::RegionGenerator::Flat;
        r.flatGroundVoxels = kGround;
        r.terrain.voxelSize = 0.125f;
        r.terrain.materials = DefaultIds();
        return r;
    }

    /// A deathmatch of two: spawns at (-6, -2) and (6, -2), a 1-tick countdown, no charge back during the test, a quick
    /// respawn and a blast that kills at its centre.
    sim::FightRules Duel() {
        sim::FightRules f;
        f.mode = sim::GameMode::Deathmatch;
        f.teamSpawns = {glm::vec2(-6.0f, -2.0f), glm::vec2(6.0f, -2.0f)};
        f.minPlayers = 2;
        f.countdownTicks = 1;
        f.endTicks = 60;
        f.endSession = false;
        f.chargeTicks = 6000;
        f.respawnTicks = 30;
        f.blast = {200, 1200};
        return f;
    }

    net::ServerSettings Settings(sim::FightRules fight = sim::SandboxRules()) {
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

    /// A peer that speaks the protocol by hand: it joins with a Hello and keeps every message it gets.
    struct StreamWatcher {
        net::LoopbackTransport loop;
        net::PeerId server = 0;
        std::vector<net::TransportEvent> received;
        void Poll() {
            net::TransportEvent e;
            while (loop.Poll(e)) {
                if (e.type == net::TransportEvent::Type::Connected) server = e.peer;
                if (e.type == net::TransportEvent::Type::Received) received.push_back(std::move(e));
            }
        }
        /// Every event of the opSeq stream received so far, with its opSeq.
        std::vector<std::pair<uint32_t, net::Event>> Events() const {
            std::vector<std::pair<uint32_t, net::Event>> out;
            for (const net::TransportEvent& e : received) {
                if (net::PeekType(e.data) != net::MessageType::EventBatch) continue;
                net::EventBatch batch;
                EXPECT_TRUE(net::Decode(e.data, batch));
                for (size_t i = 0; i < batch.events.size(); ++i) out.emplace_back(batch.firstOpSeq + static_cast<uint32_t>(i), batch.events[i]);
            }
            return out;
        }
    };

    /// A server and player clients on loopback links, one manual clock.
    struct SpellYard {
        struct Bot {
            net::LoopbackTransport loop;
            std::unique_ptr<net::Client> client;
            std::unique_ptr<sim::Simulation> simulation;
            std::function<sim::PlayerInput(Bot&)> controls;
            std::map<uint32_t, net::CastRejection> rejections;   ///< the owner block's word on each cast, by input tick
        };

        explicit SpellYard(net::ServerSettings settings = Settings()) : server(std::move(settings), serverLoop) {
            started = server.Start();
            dt = started ? static_cast<double>(server.Simulation().FixedTimeStep()) : 1.0 / 60.0;
        }

        Bot& AddBot(std::function<sim::PlayerInput(Bot&)> controls = {}, bool presentation = false) {
            auto bot = std::make_unique<Bot>();
            net::ClientSettings cs;
            cs.windowChunks = windowChunks;
            cs.presentation = presentation;   // keeps CastFx for TakeCastFx
            bot->client = std::make_unique<net::Client>(cs, bot->loop);
            bot->controls = controls ? std::move(controls) : [](Bot&) { return sim::PlayerInput{}; };
            net::LoopbackTransport::Connect(serverLoop, bot->loop);
            bots.push_back(std::move(bot));
            return *bots.back();
        }

        void Watch(StreamWatcher& w) {
            net::LoopbackTransport::Connect(serverLoop, w.loop);
            w.Poll();
            w.loop.Send(w.server, net::Channel::Events, net::Encode(net::Hello{net::kProtocolVersion, server.BuildHashValue()}));
            watchers.push_back(&w);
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
                bot.client->RunTick(in);
                if (bot.simulation && bot.simulation->Terrain().Stats().pending != 0) bot.simulation->Jobs().WaitIdle();
            }
            const net::Client::CastStatus cast = bot.client->LastCast();
            if (cast.tick != 0) bot.rejections[cast.tick] = cast.rejected;
        }

        void Pass() {
            clock += dt;
            server.Advance(dt);
            if (server.Simulation().Terrain().Stats().pending != 0) server.Simulation().Jobs().WaitIdle();
            for (const std::unique_ptr<Bot>& bot : bots) ClientPass(*bot);
            for (StreamWatcher* w : watchers) w->Poll();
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
        /// Every bot has every event and a synced window: its hash equals the server's over its box.
        bool HashesEqual() {
            if (!Until([this] {
                    for (const std::unique_ptr<Bot>& bot : bots)
                        if (bot->client->AppliedOpSeq() != server.LastOpSeq() || !bot->client->Synced()) return false;
                    return true;
                }, 600))
                return false;
            for (const std::unique_ptr<Bot>& bot : bots)
                if (bot->client->Hash().hash != server.Hash(bot->client->SyncWindow()).hash) return false;
            return true;
        }
        glm::vec3 Feet(uint8_t slot) const { return server.GetPlayer(slot).value_or(sim::PlayerState{}).position; }

        double clock = 0.0;
        double dt = 1.0 / 60.0;
        int32_t windowChunks = 0;                        ///< the bots' client window (0: the region's)
        net::LoopbackTransport serverLoop;
        net::Server server;
        bool started = false;
        std::vector<std::unique_ptr<Bot>> bots;
        std::vector<StreamWatcher*> watchers;
    };

    /// The bot's look at `target` (metres) from its predicted eye.
    sim::PlayerInput LookAt(const net::Client& client, const glm::vec3& target) {
        sim::PlayerInput in;
        const glm::vec3 eye = client.Player().position + glm::vec3(0.0f, client.Tuning().eyeHeight, 0.0f);
        sim::AimAngles(target - eye, in.yaw, in.pitch);
        return in;
    }

    /// Spells cast by input tick: the spell and where the bot looks, as an offset from its feet (metres).
    struct SpellPlan {
        std::map<uint32_t, std::pair<sim::SpellId, glm::vec3>> casts;
        /// By cast tick: the ticks the Charge button is held right before it (magic.md "Charged casts"; none: a tap).
        std::map<uint32_t, uint32_t> holds;
        std::function<sim::PlayerInput(SpellYard::Bot&)> Controls() {
            return [this](SpellYard::Bot& bot) {
                const uint32_t tick = bot.client->PredictTick();
                for (const auto& [at, ticks] : holds) {
                    if (tick >= at || tick + ticks < at) continue;
                    const auto& [spell, aim] = casts.at(at);
                    sim::PlayerInput in = LookAt(*bot.client, bot.client->Player().position + aim);
                    in.buttons = sim::PlayerButton_Charge;
                    in.spell = spell;
                    return in;
                }
                const auto it = casts.find(tick);
                if (it == casts.end()) return sim::PlayerInput{};
                sim::PlayerInput in = LookAt(*bot.client, bot.client->Player().position + it->second.second);
                in.buttons = sim::PlayerButton_Spell;
                in.spell = it->second.first;
                return in;
            };
        }
    };
}

// [foe-1] The owner's playtest of 2026-12-10 ("20 spell in sinle tick"): a burst of late inputs (a stalled client's, or
// a forged one) carries Spell edges spaced by the gap in their own ticks; the server captures them at its own cast rate
// (SpellTable::castBurst at once, then one per gap of server ticks), never all in one tick.
TEST(Magic, ABurstOfLateSpellEdgesIsCapturedAtTheServerRate) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    SpellYard::Bot& bot = y.AddBot();
    ASSERT_TRUE(y.Join());
    y.Passes(60);
    const sim::PlayerInput aim = LookAt(*bot.client, bot.client->Player().position + glm::vec3(4.0f, 0.0f, 0.0f));
    // The client stalls: the server runs on with no input from it.
    const uint32_t stalledAt = y.server.TickNumber();
    for (int i = 0; i < 300; ++i) {
        y.clock += y.dt;
        y.server.Advance(y.dt);
    }
    // Then its inputs of the stall arrive at once: 16 Fireball taps 12 ticks apart (64 mana of the pool's 100).
    const sim::SpellTable table = sim::BuildSpellTable(0.125f);
    const uint32_t first = stalledAt + 40;
    std::vector<sim::PlayerInput> inputs(16 * table.spellGapTicks);
    for (size_t i = 0; i < inputs.size(); ++i) {
        inputs[i] = aim;
        inputs[i].spell = sim::kFireball;
        if (i % table.spellGapTicks == 0) inputs[i].buttons = sim::PlayerButton_Spell;
    }
    ASSERT_LT(first + inputs.size(), y.server.TickNumber()) << "every input is late";
    constexpr net::PeerId kServerAsSeenByBot = 1;
    for (size_t at = 0; at < inputs.size(); at += net::kMaxBatchInputs) {
        net::InputBatch batch;
        batch.firstTick = first + static_cast<uint32_t>(at);
        batch.inputs.assign(inputs.begin() + static_cast<std::ptrdiff_t>(at),
                            inputs.begin() + static_cast<std::ptrdiff_t>(std::min<size_t>(at + net::kMaxBatchInputs, inputs.size())));
        bot.loop.Send(kServerAsSeenByBot, net::Channel::State, net::Encode(batch));
    }
    const uint32_t casts = y.server.Stats().spellCasts, refused = y.server.Stats().spellsRefused;
    for (int i = 0; i < 120; ++i) {
        y.clock += y.dt;
        y.server.Advance(y.dt);
    }
    const uint32_t ran = y.server.Stats().spellCasts - casts, refusedNow = y.server.Stats().spellsRefused - refused;
    std::printf("late burst: 16 Spell edges, %u run, %u refused\n", ran, refusedNow);
    EXPECT_LE(ran, uint32_t{table.castBurst}) << "at most the burst in one server tick";
    EXPECT_GE(refusedNow, 16u - table.castBurst);
}

// A Barricade Wave cast by a client: the server runs it in the cast queue and the stream carries its CastFx first, then
// its knit bands (MapMask with the Knit map) on their ticks; every client ends with the server's voxels.
TEST(Magic, ServerRunsASpellAndEmitsItsEvents) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& caster = y.AddBot(plan.Controls());
    SpellYard::Bot& other = y.AddBot();
    StreamWatcher watcher;
    y.Watch(watcher);
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    const uint32_t castTick = caster.client->PredictTick() + 5;
    plan.casts[castTick] = {sim::kBarricadeWave, glm::vec3(3.0f, 0.0f, 0.0f)};
    y.Passes(240);

    EXPECT_EQ(y.server.Stats().spellCasts, 1u);
    EXPECT_EQ(y.server.Stats().spellsRefused, 0u);
    EXPECT_GT(y.server.Stats().spellOps, 0u);
    ASSERT_TRUE(caster.rejections.contains(castTick));
    EXPECT_EQ(caster.rejections[castTick], net::CastRejection::None);

    std::optional<uint32_t> fxSeq;
    uint32_t bandsAfter = 0, magicOpsBefore = 0;
    for (const auto& [seq, event] : watcher.Events()) {
        if (const net::CastFx* fx = std::get_if<net::CastFx>(&event)) {
            EXPECT_FALSE(fxSeq.has_value()) << "one CastFx";
            fxSeq = seq;
            EXPECT_EQ(fx->spell, sim::kBarricadeWave);
            EXPECT_EQ(fx->slot, caster.client->Slot() + 1u);
            EXPECT_GT(fx->tick, 0u);
            continue;
        }
        const sim::WorldOp* op = std::get_if<sim::WorldOp>(&event);
        if (op == nullptr || op->kind != sim::WorldOpKind::MapMask) continue;
        if (!fxSeq) {
            ++magicOpsBefore;
            continue;
        }
        EXPECT_EQ(op->map, voxel::Map_Knit);
        ++bandsAfter;
    }
    ASSERT_TRUE(fxSeq.has_value());
    EXPECT_EQ(magicOpsBefore, 0u);
    EXPECT_GE(bandsAfter, 2u) << "the bands follow the CastFx on their ticks";
    EXPECT_EQ(caster.client->Stats().castFx, 1u);
    EXPECT_EQ(other.client->Stats().castFx, 1u);
    EXPECT_TRUE(y.HashesEqual());
}

// magic.md spell 11 and "PlayerState, StepPlayer and the physics call" step 1: the Dash starts at its Spell edge inside
// StepPlayer on the server and on the predicting client, at the input's tick: the client predicts it with no correction,
// and the server's run of the spell only traces the path and announces the Impulse (it never starts the dash again).
TEST(Magic, ADashStartsAtTheSpellEdgeOnBothSides) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& dasher = y.AddBot(plan.Controls());
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    const uint8_t slot = dasher.client->Slot();
    const glm::vec3 start = y.Feet(slot);
    const uint64_t corrections = dasher.client->Prediction().corrections;
    const uint32_t castTick = dasher.client->PredictTick() + 5;
    plan.casts[castTick] = {sim::kDash, glm::vec3(4.0f, 1.62f, 0.0f)};   // a level look along +x
    y.Passes(90);

    EXPECT_EQ(y.server.Stats().spellCasts, 1u);
    EXPECT_EQ(y.server.Stats().zonesEmitted, 1u) << "the Impulse along the path";
    const glm::vec3 end = y.Feet(slot);
    EXPECT_NEAR(end.x - start.x, 8.0f, 0.8f) << "one dash of 18 ticks, never two";
    EXPECT_NEAR(end.z, start.z, 0.05f);
    EXPECT_EQ(dasher.client->Prediction().corrections, corrections) << "the client predicted the dash from its own edge";
    EXPECT_LT(glm::length(dasher.client->Player().position - end), 0.05f);
    EXPECT_EQ(dasher.rejections[castTick], net::CastRejection::None);
}

// The Lift of an Updraft under its own caster reaches the client in the opSeq stream before its start tick (the lead):
// the client predicts the climb with no correction.
TEST(Magic, AnUpdraftUnderItsCasterIsPredictedWithoutACorrection) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& caster = y.AddBot(plan.Controls());
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    const uint8_t slot = caster.client->Slot();
    const float ground = y.Feet(slot).y;
    const uint64_t corrections = caster.client->Prediction().corrections;
    const uint32_t castTick = caster.client->PredictTick() + 5;
    plan.casts[castTick] = {sim::kUpdraft, glm::vec3(0.02f, -1.0f, 0.0f)};   // straight down at the own feet
    float top = ground;
    for (int i = 0; i < 360; ++i) {   // the climb, the hover and the fall back to the ground
        y.Pass();
        top = std::max(top, y.Feet(slot).y);
    }
    EXPECT_EQ(y.server.Stats().zonesEmitted, 1u);
    EXPECT_EQ(caster.client->Stats().zonesApplied, 1u);
    EXPECT_GT(top - ground, 3.0f) << "the Lift carried the caster up";
    EXPECT_EQ(caster.client->Prediction().corrections, corrections);
    EXPECT_NEAR(caster.client->Player().position.y, y.Feet(slot).y, 0.05f) << "both on the ground again";
}

// magic.md "Caps" and "Casting: mana, gestures and projectiles": a Spell edge inside the gap is refused at capture
// (TooSoon); a zone over the caster's cap is refused when the spell runs (TooManyZones: no mana is charged); a spell
// whose zone meets an enemy spawn area is refused (NearSpawn). Spells cost no charge.
TEST(Magic, CastRejectedOverTheCaps) {
    net::ServerSettings settings = Settings(Duel());
    settings.maxZonesPerPlayer = 1;
    SpellYard y(settings);
    ASSERT_TRUE(y.started);
    SpellPlan planA, planB;
    SpellYard::Bot& a = y.AddBot(planA.Controls());
    SpellYard::Bot& b = y.AddBot(planB.Controls());
    ASSERT_TRUE(y.Join());
    ASSERT_TRUE(y.Until([&] { return y.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    y.Passes(40);
    const uint8_t slotA = a.client->Slot(), slotB = b.client->Slot();
    ASSERT_EQ(y.server.Fighter(slotA).team, 1u);
    ASSERT_EQ(y.server.Fighter(slotB).team, 2u);
    ASSERT_EQ(y.server.Fighter(slotA).charges, 3u);
    const uint32_t t0 = a.client->PredictTick() + 5;
    planA.casts[t0] = {sim::kUpdraft, glm::vec3(2.0f, 0.0f, 0.0f)};        // its own Lift, 2 m ahead
    planA.casts[t0 + 6] = {sim::kUpdraft, glm::vec3(2.0f, 0.0f, 0.0f)};    // inside the 12-tick gap
    planA.casts[t0 + 40] = {sim::kPunch, glm::vec3(2.0f, 0.0f, 0.0f)};     // a second zone while its Lift lives
    const glm::vec3 enemySpawn(-5.0f, kGroundMetres, 1.0f);   // inside team 1's spawn area, beside its player
    const uint32_t tB = b.client->PredictTick() + 5;
    planB.casts[tB] = {sim::kUpdraft, enemySpawn - y.Feet(slotB)};
    y.Passes(120);

    EXPECT_EQ(a.rejections[t0], net::CastRejection::None);
    EXPECT_EQ(a.rejections[t0 + 6], net::CastRejection::TooSoon);
    EXPECT_EQ(a.rejections[t0 + 40], net::CastRejection::TooManyZones);
    EXPECT_EQ(b.rejections[tB], net::CastRejection::NearSpawn);
    EXPECT_EQ(y.server.Stats().spellCasts, 1u);
    EXPECT_EQ(y.server.Stats().spellsRefused, 3u);
    EXPECT_EQ(y.server.Fighter(slotA).charges, 3u) << "spells cost no charge";
    EXPECT_EQ(y.server.Fighter(slotB).charges, 3u);
    const sim::SpellTable table = sim::BuildSpellTable(0.125f);
    const sim::CasterState casterA = y.server.Caster(slotA), casterB = y.server.Caster(slotB);
    EXPECT_GE(casterA.spellReadyTick, t0 + 40 + table.spellGapTicks) << "the Punch's capture started the gap";
    EXPECT_EQ(casterA.mana, table.manaPool - table.spells[sim::kUpdraft].manaCost) << "the Updraft alone paid, at its T_run";
    EXPECT_EQ(sim::ManaAt(table, casterB, casterB.manaTick + 1000), table.manaPool) << "B paid nothing it did not get back";
    EXPECT_TRUE(y.HashesEqual());
}

// A new life starts with a full mana pool, refilled at the respawn ([mag-8]).
TEST(Magic, ARespawnRefillsTheManaPool) {
    SpellYard y(Settings(Duel()));
    ASSERT_TRUE(y.started);
    SpellYard::Bot& a = y.AddBot();
    ASSERT_TRUE(y.Until([&] { return a.client->State() == net::ClientState::Playing; }, 600));
    y.Passes(10);
    const uint8_t slotA = a.client->Slot();
    ASSERT_FALSE(y.server.Fighter(slotA).spawned) << "alone in the warmup: not spawned yet";

    // The second player starts the round.
    bool fire = false;
    SpellYard::Bot& b = y.AddBot([&](SpellYard::Bot& bot) {
        sim::PlayerInput in = LookAt(*bot.client, y.Feet(slotA) + glm::vec3(0.0f, 0.1f, 0.0f));
        if (fire && bot.client->PredictTick() % 20 == 0) in.buttons = sim::PlayerButton_Cast;
        return in;
    });
    ASSERT_TRUE(y.Join());
    ASSERT_TRUE(y.Until([&] { return y.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    y.Passes(140);                                           // past the spawn protection
    EXPECT_EQ(a.client->Magic().burnTicks, 0) << "not burning";
    fire = true;
    ASSERT_TRUE(y.Until([&] { return y.server.Fighter(slotA).dead; }, 600));
    fire = false;
    ASSERT_TRUE(y.Until([&] { return !y.server.Fighter(slotA).dead; }, 600));
    EXPECT_TRUE(b.client->Predicting());
    EXPECT_EQ(y.server.Caster(slotA).mana, 6000);
    EXPECT_EQ(y.server.Caster(slotA).manaTick, y.server.Fighter(slotA).lifeStartTick);
}

// --- casting by gesture ([mag-8], magic.md "Casting: mana, gestures and projectiles") ------------------------------

namespace {
    /// A Spell edge at `tick` with a gesture: the bot looks at the release point and sends the gesture with the edge.
    struct GesturePlan {
        uint32_t tick = 0;
        sim::SpellId spell = 0;
        sim::SpellGesture gesture;
        std::function<sim::PlayerInput(SpellYard::Bot&)> Controls() {
            return [this](SpellYard::Bot& bot) {
                if (tick == 0 || bot.client->PredictTick() != tick) return sim::PlayerInput{};
                bot.client->SetSpellGesture(gesture);
                const glm::vec3 release = glm::vec3(glm::dvec3(gesture.pointsQ.back()) / 128.0);
                sim::PlayerInput in = LookAt(*bot.client, release);
                in.buttons = sim::PlayerButton_Spell;
                in.spell = spell;
                return in;
            };
        }
    };

    glm::ivec3 GroundPointQ(const glm::vec3& feet, float dx, float dz) {
        return {static_cast<int32_t>(std::lround((feet.x + dx) * 128.0f)), kGround * 16, static_cast<int32_t>(std::lround((feet.z + dz) * 128.0f))};
    }

    sim::SpellGesture LineGesture(std::vector<glm::ivec3> points) {
        sim::SpellGesture g;
        g.kind = sim::GestureKind::Line;
        g.pointsQ = std::move(points);
        return g;
    }

    using VoxelSet = std::vector<glm::ivec3>;
    VoxelSet VoxelsOf(const voxel::World& world, uint8_t id, const glm::ivec3& min, const glm::ivec3& max) {
        VoxelSet out;
        for (int z = min.z; z < max.z; ++z)
            for (int y = min.y; y < max.y; ++y)
                for (int x = min.x; x < max.x; ++x)
                    if (world.GetVoxel({x, y, z}) == id) out.push_back({x, y, z});
        return out;
    }
}

// A wall drawn by a client: the server pairs the SpellGesture with the Spell edge by its input tick, builds the wall
// along the line, and its CastFx carries the flight and the points. The same cast run offline (sim::CastSpell and
// sim::RunScheduled on a flat world of its own) gives the same knit voxels.
TEST(Gesture, ADrawnWallIsTheSameOfflineAndOnTheServer) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    GesturePlan plan;
    SpellYard::Bot& caster = y.AddBot(plan.Controls());
    StreamWatcher watcher;
    y.Watch(watcher);
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    const uint8_t slot = caster.client->Slot();
    const glm::vec3 feet = y.Feet(slot);
    plan.spell = sim::kBarricadeWave;
    plan.gesture = LineGesture({GroundPointQ(feet, 3.0f, -2.0f), GroundPointQ(feet, 3.0f, 0.0f), GroundPointQ(feet, 4.0f, 1.5f)});
    plan.tick = caster.client->PredictTick() + 5;
    y.Passes(120);

    EXPECT_EQ(y.server.Stats().gestures, 1u);
    EXPECT_EQ(y.server.Stats().spellCasts, 1u);
    ASSERT_TRUE(caster.rejections.contains(plan.tick));
    EXPECT_EQ(caster.rejections[plan.tick], net::CastRejection::None);
    std::optional<net::CastFx> fx;
    for (const auto& [seq, event] : watcher.Events())
        if (const net::CastFx* f = std::get_if<net::CastFx>(&event)) fx = *f;
    ASSERT_TRUE(fx.has_value());
    EXPECT_EQ(fx->pointsQ, plan.gesture.pointsQ);
    EXPECT_GT(fx->flightTicks, 0u);
    EXPECT_EQ(fx->hitQ, plan.gesture.pointsQ.front());
    const sim::SpellTable table = sim::BuildSpellTable(0.125f);
    const int cost = static_cast<int>(sim::SpellManaCost(table, sim::kBarricadeWave, plan.gesture));
    sim::CasterState paid;   // [foe-1] the regeneration after the cast: the delay, the ramp, then manaPerTick
    paid.mana = static_cast<uint16_t>(6000 - cost);
    paid.manaTick = fx->tick;
    EXPECT_EQ(caster.client->Magic().mana, sim::ManaAt(table, paid, caster.client->Magic().tick))
        << "the drawn wall costs 10 mana and 5 a metre, then the mana comes back after the delay";

    const uint8_t knit = DefaultIds().knitIron;
    const glm::ivec3 centre = plan.gesture.pointsQ[1] >> 4;
    const glm::ivec3 lo = centre - glm::ivec3(40, 2, 40), hi = centre + glm::ivec3(40, 16, 40);
    const VoxelSet server = VoxelsOf(y.server.Simulation().World(), knit, lo, hi);
    EXPECT_GT(server.size(), 500u);

    sim::SimulationConfig config;
    config.chunkCapacity = 1024;
    config.maxParticles = 0;
    config.jobThreads = 2;
    config.world.voxelSize = 0.125f;
    config.world.windowSize = {8, 6, 8};
    config.physics.threads = 1;
    sim::Simulation offline(config);
    const voxel::WorldMaterials ids = DefaultIds();
    ASSERT_TRUE(offline.Initialize(voxel::CreateFlatGenerator(kGround, ids.grass, ids.stone)));
    offline.World().LoadBlocking(glm::dvec3(feet));
    sim::CastContext ctx;
    ctx.walls = sim::WindowWalls(offline.World());
    sim::SpellCast c;
    c.player = 1;
    c.team = 1;
    c.spell = sim::kBarricadeWave;
    c.eye = glm::dvec3(feet) + glm::dvec3(0.0, 1.62, 0.0);
    c.gesture = plan.gesture;
    const uint32_t t0 = offline.Tick();
    const sim::CastSpellResult r = sim::CastSpell(offline, table, c, ctx, {});
    ASSERT_EQ(r.refusal, sim::SpellRefusal::None);
    while (offline.Tick() < t0 + 90) {
        offline.StepPhysics();
        sim::RunScheduled(offline, table, ctx, offline.Tick(), {});
    }
    EXPECT_EQ(VoxelsOf(offline.World(), knit, lo, hi), server) << "the same wall offline and on the server";
    EXPECT_TRUE(y.HashesEqual());
}

// A drawn ice strip and a Punch along a stroke, cast by gesture in a session: every client ends with the server's
// voxels and zones, with no correction of the caster.
TEST(Magic, AGestureCastReplicatesWithEqualHashes) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    GesturePlan plan;
    SpellYard::Bot& caster = y.AddBot(plan.Controls());
    SpellYard::Bot& other = y.AddBot();
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    const uint8_t slot = caster.client->Slot();
    const glm::vec3 feet = y.Feet(slot);
    plan.spell = sim::kFlashFreeze;
    plan.gesture = LineGesture({GroundPointQ(feet, 2.0f, -3.0f), GroundPointQ(feet, 3.0f, -1.5f), GroundPointQ(feet, 4.0f, 0.0f),
                                GroundPointQ(feet, 4.0f, 2.0f)});
    plan.tick = caster.client->PredictTick() + 5;
    y.Passes(120);
    const net::CastRejection first = caster.rejections.contains(plan.tick) ? caster.rejections[plan.tick] : net::CastRejection::None;
    const glm::ivec3 stripStart = plan.gesture.pointsQ[0] >> 4;

    plan.spell = sim::kPunch;
    plan.gesture = LineGesture({GroundPointQ(feet, 1.5f, -1.0f), GroundPointQ(feet, 1.5f, 1.0f)});
    plan.tick = caster.client->PredictTick() + 5;
    y.Passes(120);

    EXPECT_EQ(y.server.Stats().gestures, 2u);
    EXPECT_GE(y.server.Stats().spellCasts, 1u);
    EXPECT_EQ(caster.rejections[plan.tick], net::CastRejection::None) << "the Punch";
    EXPECT_EQ(first, net::CastRejection::None) << "the Flash Freeze: every element is open";
    EXPECT_GT(VoxelsOf(y.server.Simulation().World(), DefaultIds().ice, stripStart - glm::ivec3(48, 4, 48), stripStart + glm::ivec3(48, 4, 48)).size(), 0u)
        << "the ice strip";
    EXPECT_EQ(other.client->Stats().castFx, caster.client->Stats().castFx);
    EXPECT_TRUE(y.HashesEqual());
}


// --- Flow, climbing, the rune and the rest of Metal ([mag-4]) ------------------------------------------------------

// Molten Pour, Rising Spire and Rebar Lance cast by a client: the server runs them, the stream carries their slag, its Set,
// the knit bands, the bores and the pegs, and both clients end with the server's voxels.
TEST(Magic, MetalSpellsReplicateWithEqualHashes) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& caster = y.AddBot(plan.Controls());
    SpellYard::Bot& other = y.AddBot();
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    uint32_t tick = caster.client->PredictTick() + 5;
    plan.casts[tick] = {sim::kMoltenPour, glm::vec3(3.0f, -1.6f, 0.0f)};
    plan.casts[tick + 40] = {sim::kRisingSpire, glm::vec3(-3.0f, -1.6f, 2.0f)};
    plan.casts[tick + 80] = {sim::kRebarLance, glm::vec3(-3.0f, -1.6f, -2.0f)};   // off the pour: a lance bores no conjured metal
    y.Passes(300);
    EXPECT_EQ(y.server.Stats().spellCasts, 3u);
    EXPECT_EQ(y.server.Stats().spellsRefused, 0u);
    EXPECT_EQ(other.client->Stats().castFx, 3u);
    EXPECT_TRUE(y.HashesEqual());
}

// A Rune Trap in a fight: the caster lobs the rune ahead of itself, and the enemy who walks onto it once it
// is armed bursts it: the server ends the rune (ZoneCancel), starts its Root and Chill with the lead, deals 15 and lays
// the ice; both clients hold the same zones and voxels.
TEST(Magic, ARuneBurstsUnderAnEnemyInASession) {
    SpellYard y(Settings(Duel()));
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& a = y.AddBot(plan.Controls());
    ASSERT_TRUE(y.Until([&] { return a.client->State() == net::ClientState::Playing; }, 600));
    y.Passes(10);
    glm::vec3 walkTo(0.0f);
    bool walk = false;
    SpellYard::Bot& b = y.AddBot([&](SpellYard::Bot& bot) {
        sim::PlayerInput in;
        if (!walk) return in;
        const glm::vec3 feet = bot.client->Player().position;
        const glm::vec3 to(walkTo.x - feet.x, 0.0f, walkTo.z - feet.z);
        if (glm::length(to) < 0.2f) return in;
        sim::AimAngles(glm::normalize(to), in.yaw, in.pitch);
        in.moveZ = 127;
        return in;
    });
    ASSERT_TRUE(y.Join());
    ASSERT_TRUE(y.Until([&] { return y.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    y.Passes(150);   // past the spawn protection
    const uint8_t slotA = a.client->Slot(), slotB = b.client->Slot();

    // A tap: the arc along the look lands about 3 m ahead of the caster, in its own half (the enemy's spawn is guarded).
    const glm::vec3 feetA = y.Feet(slotA);
    const glm::vec3 toward = glm::normalize(glm::vec3(y.Feet(slotB).x - feetA.x, 0.0f, y.Feet(slotB).z - feetA.z));
    const uint32_t tick = a.client->PredictTick() + 5;
    plan.casts[tick] = {sim::kRuneTrap, toward * 3.0f + glm::vec3(0.0f, -1.62f, 0.0f)};
    y.Passes(30);
    ASSERT_EQ(y.server.Stats().spellCasts, 1u) << "refused: " << static_cast<int>(a.rejections[tick]);
    const int16_t healthBefore = y.server.Fighter(slotB).health;
    // Onto the rune where it landed (the tap's arc carries past the aimed point).
    for (const sim::Zone& z : y.server.Simulation().Zones().All())
        if (z.kind == sim::ZoneKind::Rune) walkTo = glm::vec3(z.shape.a) * (0.125f / 16.0f);
    ASSERT_NE(walkTo, glm::vec3(0.0f)) << "the rune";
    walk = true;
    const bool burst = y.Until([&] { return y.server.Stats().runeBursts > 0; }, 900);
    ASSERT_TRUE(burst) << "the enemy walked onto the armed rune";
    walk = false;
    y.Passes(60);
    EXPECT_EQ(y.server.Stats().runeBursts, 1u);
    EXPECT_EQ(y.server.Fighter(slotB).health, healthBefore - 30);
    EXPECT_GE(b.client->Stats().zoneCancels, 1u);
    EXPECT_GE(b.client->Stats().zonesApplied, 3u) << "the rune, its Root and its Chill";
    EXPECT_TRUE(y.HashesEqual());
}

// --- Thermal ([mag-5], without fire spread) -------------------------------------------------------------------------

// Pitchfall, the Fireball (a tap and an overcharge), Wildfire and Firestorm Sweep cast by a client in a fight, aimed out of
// both spawn areas: the server runs them, the stream carries their pitch, Heat, blasts, Cool and the pitch's expiry, and
// both clients end with the server's voxels.
TEST(Magic, ThermalSpellsReplicateWithEqualHashes) {
    SpellYard y(Settings(Duel()));
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& a = y.AddBot(plan.Controls());
    ASSERT_TRUE(y.Until([&] { return a.client->State() == net::ClientState::Playing; }, 600));
    y.Passes(10);
    SpellYard::Bot& b = y.AddBot();
    ASSERT_TRUE(y.Join());
    ASSERT_TRUE(y.Until([&] { return y.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    y.Passes(150);   // past the spawn protection
    const uint8_t slotA = a.client->Slot();

    const uint32_t tick = a.client->PredictTick() + 5;
    plan.casts[tick] = {sim::kPitchfall, glm::vec3(0.0f, 0.0f, -11.0f)};
    plan.casts[tick + 60] = {sim::kFireball, glm::vec3(2.0f, 0.0f, -9.0f)};
    plan.casts[tick + 120] = {sim::kWildfire, glm::vec3(-2.0f, 0.0f, -10.0f)};
    plan.casts[tick + 180] = {sim::kFirestormSweep, glm::vec3(0.0f, 0.0f, -10.0f)};
    y.Passes(240);
    EXPECT_EQ(y.server.Stats().spellCasts, 4u);
    EXPECT_EQ(y.server.Stats().spellsRefused, 0u) << "pitchfall " << static_cast<int>(a.rejections[tick]) << ", fireball "
                                                  << static_cast<int>(a.rejections[tick + 60]) << ", wildfire "
                                                  << static_cast<int>(a.rejections[tick + 120]) << ", firestorm "
                                                  << static_cast<int>(a.rejections[tick + 180]);
    const glm::ivec3 centre = glm::ivec3(y.Feet(slotA) / 0.125f) + glm::ivec3(0, 0, -80);
    // The Firestorm's band still burns behind its front (pitch in any burn stage: [spread-S2] runs the fire rule).
    uint32_t pitchLeft = 0;
    for (uint8_t id = DefaultIds().pitch; id <= DefaultIds().pitchLast && id != 0; ++id)
        pitchLeft += static_cast<uint32_t>(VoxelsOf(y.server.Simulation().World(), id, centre - glm::ivec3(48, 8, 40), centre + glm::ivec3(48, 24, 72)).size());
    EXPECT_GT(pitchLeft, 0u) << "the Firestorm's band still burns behind its front";
    EXPECT_EQ(b.client->Stats().castFx, 4u);
    EXPECT_TRUE(y.HashesEqual());
    // The overcharged Fireball: spell 9 held 2 s over the wire; its larger Heat sphere and blast replicate alike.
    const uint32_t hold = sim::BuildSpellTable(voxel::kDefaultVoxelSize).chargeFullTicks + 4u;
    const uint32_t overTick = a.client->PredictTick() + 5 + hold;
    plan.casts[overTick] = {sim::kFireball, glm::vec3(3.0f, 0.0f, -9.0f)};
    plan.holds[overTick] = hold;
    y.Passes(hold + 60);
    EXPECT_EQ(y.server.Stats().spellCasts, 5u) << "overcharge " << static_cast<int>(a.rejections[overTick]);
    EXPECT_EQ(b.client->Stats().castFx, 5u);
    EXPECT_TRUE(y.HashesEqual());
    // The pitch burns out and the metal cools everywhere alike.
    y.Passes(300);
    for (uint8_t id = DefaultIds().pitch; id <= DefaultIds().pitchLast && id != 0; ++id)
        EXPECT_EQ(VoxelsOf(y.server.Simulation().World(), id, centre - glm::ivec3(64, 8, 64), centre + glm::ivec3(64, 24, 64)).size(), 0u) << int(id);
    EXPECT_TRUE(y.HashesEqual());
}

// Burning is the server's (protocol 17): the Fireball's splash sets it; the victim's owner block counts its ticks
// down for the status row, the caster sees the Burning bit in the victim's remote record, and both clear when it ends.
TEST(Magic, BurningShowsInTheOwnerBlockAndTheRemoteRecord) {
    SpellYard y(Settings(Duel()));
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& a = y.AddBot(plan.Controls());
    ASSERT_TRUE(y.Until([&] { return a.client->State() == net::ClientState::Playing; }, 600));
    y.Passes(10);
    SpellYard::Bot& b = y.AddBot();
    ASSERT_TRUE(y.Join());
    ASSERT_TRUE(y.Until([&] { return y.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    y.Passes(150);   // past the spawn protection
    const uint8_t slotA = a.client->Slot(), slotB = b.client->Slot();
    const auto remoteBurning = [&] {
        for (const net::RemotePlayerView& v : a.client->RemotePlayers())
            if (v.slot == slotB) return (v.statusBits & net::RemotePlayer::kBurningBit) != 0;
        return false;
    };
    EXPECT_EQ(b.client->Magic().burnTicks, 0);
    EXPECT_FALSE(remoteBurning());
    // The Fireball on a tap. The enemy stands 12 m off the line between the spawns first: in its own spawn area it would
    // stop the ball inside that area, where no spell reaches.
    const glm::vec3 middle = 0.5f * (y.Feet(slotA) + y.Feet(slotB));
    ASSERT_TRUE(y.server.TeleportPlayer(slotB, glm::vec3(middle.x, y.Feet(slotB).y, middle.z - 12.0f)));
    y.Passes(30);
    const uint32_t tick = a.client->PredictTick() + 5;
    plan.casts[tick] = {sim::kFireball, y.Feet(slotB) + glm::vec3(0.0f, 1.0f, 0.0f) - y.Feet(slotA)};
    ASSERT_TRUE(y.Until([&] { return b.client->Magic().burnTicks > 0; }, 180)) << "refused: " << static_cast<int>(a.rejections[tick]);
    EXPECT_LE(b.client->Magic().burnTicks, 60);
    EXPECT_TRUE(y.Until(remoteBurning, 60)) << "the caster sees it burn";
    EXPECT_TRUE(y.Until([&] { return b.client->Magic().burnTicks == 0 && !remoteBurning(); }, 300)) << "it burnt out";
    EXPECT_TRUE(y.HashesEqual());
}

// magic.md "The overcharge": the server counts the hold from the input levels and overcharges a cast held 120 ticks, not
// one held 119. Two Fireballs over the wire, held 119 and 120 ticks: the other client's CastFx carries the server's counts,
// sim::Overcharged of them is false and true, both cost the same mana on the server, the server's overcharged crater is
// larger (it ran at 1500, not 1297), and every client ends with the server's voxels.
TEST(Magic, AnOverchargedCastRunsOnTheServerAsTheCasterHeldIt) {
    SpellYard y(Settings(Duel()));
    ASSERT_TRUE(y.started);
    SpellPlan plan;
    SpellYard::Bot& a = y.AddBot(plan.Controls());
    ASSERT_TRUE(y.Until([&] { return a.client->State() == net::ClientState::Playing; }, 600));
    y.Passes(10);
    SpellYard::Bot& b = y.AddBot({}, true);
    ASSERT_TRUE(y.Join());
    ASSERT_TRUE(y.Until([&] { return y.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    y.Passes(150);   // past the spawn protection
    const sim::SpellTable table = sim::BuildSpellTable(voxel::kDefaultVoxelSize);
    b.client->TakeCastFx();
    const uint8_t slotA = a.client->Slot();
    // The server's solid voxels in a box round the caster: each Fireball lands on the ground 4 m ahead, 4 m apart.
    const voxel::World& world = y.server.Simulation().World();
    const float vs = world.VoxelSize();
    const glm::vec3 feet = y.Feet(slotA);
    const glm::ivec3 boxMin(glm::floor((feet + glm::vec3(-12.0f, -6.0f, -14.0f)) / vs));
    const glm::ivec3 boxMax(glm::floor((feet + glm::vec3(12.0f, 3.0f, 2.0f)) / vs));
    uint32_t casts = 0;
    uint32_t removed[2] = {0, 0};
    // [foe-1] The Fireball follows its charge curve: half the hold (60 ticks, area 949 permille) against the full one (1500).
    for (const uint32_t hold : {uint32_t{table.chargeFullTicks} / 2u, uint32_t{table.chargeFullTicks}}) {
        const bool over = hold == table.chargeFullTicks;
        const uint32_t tick = a.client->PredictTick() + 5 + hold;
        plan.casts[tick] = {sim::kFireball, glm::vec3(over ? 2.0f : -2.0f, -1.6f, -4.0f)};
        plan.holds[tick] = hold;
        const sim::CasterState before = y.server.Caster(slotA);
        const uint32_t solidBefore = sim::CountSolid(world, boxMin, boxMax);
        y.Passes(static_cast<int>(hold) + 90);
        ++casts;
        EXPECT_EQ(y.server.Stats().spellCasts, casts) << "hold " << hold << " refused: " << static_cast<int>(a.rejections[tick]);
        const sim::CasterState after = y.server.Caster(slotA);
        EXPECT_EQ(static_cast<int>(after.mana),
                  static_cast<int>(sim::ManaAt(table, before, after.manaTick)) -
                      static_cast<int>(sim::SpellManaCostAt(table, sim::kFireball, {}, sim::CastPermille(table, sim::kFireball, hold))))
            << "hold " << hold << ": the charge curve's mana at the hold";
        const uint32_t solidAfter = sim::CountSolid(world, boxMin, boxMax);
        removed[over ? 1 : 0] = solidBefore > solidAfter ? solidBefore - solidAfter : 0;
        const std::vector<net::CastFx> fx = b.client->TakeCastFx();
        ASSERT_EQ(fx.size(), 1u) << "hold " << hold;
        EXPECT_EQ(fx[0].spell, sim::kFireball);
        EXPECT_EQ(fx[0].charge, hold) << "the server counted the hold from the input levels";
        EXPECT_EQ(sim::Overcharged(table, fx[0].spell, fx[0].charge), hold >= table.chargeFullTicks) << "hold " << hold;
        EXPECT_EQ(sim::CastPermille(table, fx[0].spell, fx[0].charge), hold >= table.chargeFullTicks ? 3000 : 1095) << "the curve";
        EXPECT_TRUE(y.HashesEqual()) << "hold " << hold;
    }
    EXPECT_EQ(y.server.Stats().spellsRefused, 0u);
    // x 1500 / 949 in area: a server that ran both at one charge removes about the same.
    EXPECT_GT(removed[0], 0u);
    EXPECT_GT(removed[1] * 10u, removed[0] * 13u) << "removed " << removed[0] << " at 60 ticks, " << removed[1] << " at 120";
}

// magic.md "Charged casts", "Presentation": another player's charge rune shows the element of the spell being charged
// (the input's spell byte while the Charge button is held), not the element of the caster's last Spell edge, and its
// count runs with the server's. Two holds in a row with different elements, each released by a Spell edge: each shows
// its own element on the other client.
TEST(Magic, ARemoteChargeShowsTheChargedSpellsElementAndCount) {
    SpellYard y(Settings(Duel()));
    ASSERT_TRUE(y.started);
    uint32_t start = 0;
    glm::vec3 aim(0.0f);   // the other player's chest
    constexpr uint32_t kHold = 60;
    // Hold 1: Shatter Spike (Frost) from start, released at start + kHold; hold 2: spell 9 (Thermal; the Fireball) from
    // start + 150, released at start + 150 + kHold.
    const auto controls = [&](SpellYard::Bot& bot) {
        const uint32_t tick = bot.client->PredictTick();
        sim::PlayerInput in = LookAt(*bot.client, aim);
        if (start == 0 || tick < start) return in;
        const uint32_t k = tick - start;
        const auto phase = [&](uint32_t from, sim::SpellId spell) {
            if (k >= from && k < from + kHold) {
                in.buttons = sim::PlayerButton_Charge;
                in.spell = spell;
            } else if (k == from + kHold) {
                in.buttons = sim::PlayerButton_Spell;
                in.spell = spell;
            }
        };
        phase(0, sim::kShatterSpike);
        phase(150, sim::kFireball);
        return in;
    };
    SpellYard::Bot& a = y.AddBot(controls);
    ASSERT_TRUE(y.Until([&] { return a.client->State() == net::ClientState::Playing; }, 600));
    y.Passes(10);
    SpellYard::Bot& b = y.AddBot();
    ASSERT_TRUE(y.Join());
    ASSERT_TRUE(y.Until([&] { return y.server.RoundState().phase == sim::RoundPhase::Live; }, 600));
    y.Passes(150);   // past the spawn protection
    const uint8_t slotA = a.client->Slot();
    aim = y.Feet(b.client->Slot()) + glm::vec3(0.0f, 1.0f, 0.0f);
    start = a.client->PredictTick() + 5;
    std::vector<sim::Element> shown;   // the elements b shows while a charges, in order, each once
    uint32_t chargingPasses = 0, mostCharge = 0, overServer = 0;
    for (int i = 0; i < 420; ++i) {
        y.Pass();
        const std::optional<sim::PlayerState> server = y.server.GetPlayer(slotA);
        for (const net::RemotePlayerView& v : b.client->RemotePlayers()) {
            if (v.slot != slotA || !v.Charging()) continue;
            ++chargingPasses;
            const auto element = static_cast<sim::Element>(v.statusBits >> net::RemotePlayer::kElementShift & 3);
            if (shown.empty() || shown.back() != element) shown.push_back(element);
            mostCharge = std::max<uint32_t>(mostCharge, v.charge);
            // Drawn in the past: never ahead of the server's count while it still charges.
            if (server && (server->status & sim::PlayerStatus_Charging) != 0 && v.charge > server->spellCharge) ++overServer;
        }
    }
    EXPECT_GT(chargingPasses, 2 * kHold - 20);
    ASSERT_EQ(shown.size(), 2u) << "first shown element " << (shown.empty() ? -1 : static_cast<int>(shown[0]));
    EXPECT_EQ(shown[0], sim::Element::Frost);
    EXPECT_EQ(shown[1], sim::Element::Thermal);
    EXPECT_GE(mostCharge, kHold - 6);
    EXPECT_LE(mostCharge, kHold);
    EXPECT_EQ(overServer, 0u);
}

// [world-2b2] One magic zone id counter for the server: a sim zone made after a spell continues it, so a later spell's
// zone never takes the id of a live one (ZoneSet::Insert refuses a duplicate on every side, and the duplicate's cancel
// would end the first zone early).
TEST(Magic, MagicZoneIdsStayUniqueWhenANewSimZoneStarts) {
    net::ServerSettings settings = Settings();
    settings.session.region.playMinChunk = {-150, -150};
    settings.session.region.playMaxChunk = {150, 150};
    settings.session.serverWindowChunks = 64;
    settings.session.zoneWindowChunks = 56;
    SpellYard y(settings);
    ASSERT_TRUE(y.started);
    y.windowChunks = 16;
    SpellPlan plan;
    SpellYard::Bot& caster = y.AddBot(plan.Controls());
    SpellYard::Bot& other = y.AddBot();
    StreamWatcher watcher;
    y.Watch(watcher);
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    plan.casts[caster.client->PredictTick() + 5] = {sim::kDash, glm::vec3(4.0f, 1.62f, 0.0f)};
    y.Passes(90);
    // Another player far away: a new sim zone is made.
    ASSERT_TRUE(y.server.TeleportPlayer(other.client->Slot(), glm::vec3(110.0f, kGroundMetres + 0.02f, 0.0f)));
    ASSERT_TRUE(y.Until([&] { return y.server.ZoneCount() == 2; }, 600));
    plan.casts[caster.client->PredictTick() + 5] = {sim::kDash, glm::vec3(-4.0f, 1.62f, 0.0f)};
    y.Passes(90);
    std::vector<uint16_t> ids;
    for (const auto& [seq, event] : watcher.Events())
        if (const net::ZoneStartEvent* start = std::get_if<net::ZoneStartEvent>(&event)) ids.push_back(start->zone.zoneId);
    ASSERT_EQ(ids.size(), 2u);
    EXPECT_NE(ids[0], ids[1]);
    EXPECT_GT(ids[1], ids[0]);
}

// Molten Pour's stream (magic.md "The stream"): a client first charges Molten Pour for 30 ticks (Charge with its plain
// spell byte, the advanced mode's charge: no pulse), then holds the Charge level with the byte and kStreamSpellFlag for 60
// ticks and sends no Spell edge; the server pours a pulse on the hold's first tick and every streamPeriodTicks after it
// (5 pulses), charges each its mana, and stops at the release. Another client sees every pulse, and the terrain agrees.
TEST(Magic, AHeldStreamPoursPulsesOnTheServerAndReplicates) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    uint32_t charge = 0, start = 0;
    constexpr uint32_t kHold = 60, kCharge = 30;
    const auto controls = [&](SpellYard::Bot& bot) {
        const uint32_t tick = bot.client->PredictTick();
        sim::PlayerInput in = LookAt(*bot.client, bot.client->Player().position + glm::vec3(3.0f, -0.5f, 0.0f));
        if (charge != 0 && tick >= charge && tick < charge + kCharge) {
            in.buttons = sim::PlayerButton_Charge;
            in.spell = sim::kMoltenPour;
        }
        if (start != 0 && tick >= start && tick < start + kHold) {
            in.buttons = sim::PlayerButton_Charge;
            in.spell = static_cast<uint8_t>(sim::kMoltenPour | sim::kStreamSpellFlag);
        }
        return in;
    };
    SpellYard::Bot& caster = y.AddBot(controls);
    SpellYard::Bot& other = y.AddBot();
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    const uint8_t slot = caster.client->Slot();
    charge = caster.client->PredictTick() + 5;
    y.Passes(60);
    EXPECT_EQ(y.server.Stats().spellCasts, 0u) << "a charge of Molten Pour is no stream";
    EXPECT_FALSE(y.server.Caster(slot).streaming);
    start = caster.client->PredictTick() + 5;
    y.Passes(240);
    const uint32_t period = sim::BuildSpellTable(voxel::kDefaultVoxelSize).spells[sim::kMoltenPour].pour.streamPeriodTicks;
    ASSERT_GT(period, 0u);
    EXPECT_EQ(y.server.Stats().spellCasts, (kHold + period - 1) / period);
    EXPECT_EQ(y.server.Stats().spellsRefused, 0u);
    EXPECT_FALSE(y.server.Caster(slot).streaming) << "the release ended the stream";
    EXPECT_EQ(other.client->Stats().castFx, y.server.Stats().spellCasts);
    EXPECT_TRUE(y.HashesEqual());
}

// The playtest of 2026-12-10 ("molten pour locked to one direction (like west)"): a client streams Molten Pour at
// yaws of 0, 90, 180 and 270 degrees, one short hold each; the server pours every pulse along the yaw the input
// carries (the CastFx's landing lies along the look from its origin), and the terrain agrees.
TEST(Magic, AStreamPoursAlongTheClientsYaw) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    constexpr uint16_t kYaws[] = {0, 16384, 32768, 49152};
    constexpr uint32_t kHold = 12, kGap = 30;
    uint32_t start = 0;
    const int16_t down = sim::QuantizePitch(-0.45f);
    const auto controls = [&](SpellYard::Bot& bot) {
        const uint32_t tick = bot.client->PredictTick();
        sim::PlayerInput in;
        if (start == 0 || tick < start) return in;
        const uint32_t k = (tick - start) / (kHold + kGap);
        if (k >= std::size(kYaws)) return in;
        in.yaw = kYaws[k];
        in.pitch = down;
        if ((tick - start) % (kHold + kGap) < kHold) {
            in.buttons = sim::PlayerButton_Charge;
            in.spell = static_cast<uint8_t>(sim::kMoltenPour | sim::kStreamSpellFlag);
        }
        return in;
    };
    SpellYard::Bot& caster = y.AddBot(controls);
    y.AddBot();
    StreamWatcher watcher;
    y.Watch(watcher);
    ASSERT_TRUE(y.Join());
    y.Passes(30);
    const uint8_t slot = caster.client->Slot();
    start = caster.client->PredictTick() + 5;
    y.Passes(static_cast<int>(std::size(kYaws) * (kHold + kGap)) + 180);
    EXPECT_EQ(y.server.Stats().spellsRefused, 0u);
    std::vector<net::CastFx> pulses;
    for (const auto& [seq, event] : watcher.Events())
        if (const net::CastFx* fx = std::get_if<net::CastFx>(&event); fx != nullptr && fx->slot == slot + 1 && fx->spell == sim::kMoltenPour)
            pulses.push_back(*fx);
    ASSERT_EQ(pulses.size(), std::size(kYaws) * ((kHold + 11) / 12)) << "one pulse a hold";
    for (size_t i = 0; i < pulses.size(); ++i) {
        const glm::vec3 look = sim::LookDirection(kYaws[i], down);
        const glm::dvec2 flat = glm::normalize(glm::dvec2(look.x, look.z));
        const glm::dvec2 way(pulses[i].hitQ.x - pulses[i].originQ.x, pulses[i].hitQ.z - pulses[i].originQ.z);
        const double along = glm::dot(way, flat), across = std::abs(way.x * flat.y - way.y * flat.x);
        std::printf("stream: yaw %5u: the pulse lands %.0f q along the look, %.0f q across\n", unsigned{kYaws[i]}, along, across);
        EXPECT_GT(along, 128.0) << "yaw " << kYaws[i] << ": more than a metre ahead";
        EXPECT_LT(across, 0.15 * along) << "yaw " << kYaws[i] << ": on the look's line";
    }
    EXPECT_TRUE(y.HashesEqual());
}

// [spread-S2]: fire in a session. The server places a planks slab and a pitch puddle on it; its fire runs as masked
// map ops, every client burns the same voxels (equal hashes while it burns), the pitch is gone within the fire rule's
// bound, and the whole fire burns out.
TEST(Fire, APitchPuddleSetsPlanksOnFireAndEveryClientBurnsTheSame) {
    SpellYard y;
    ASSERT_TRUE(y.started);
    SpellYard::Bot& a = y.AddBot();
    y.AddBot();
    ASSERT_TRUE(y.Join());
    y.Passes(20);
    const voxel::WorldMaterials ids = DefaultIds();
    const voxel::SpreadTable& table = voxel::WorldSpreadTable();
    const glm::ivec3 feet = glm::ivec3(y.Feet(a.client->Slot()) / 0.125f);
    const glm::ivec3 lo(feet.x - 6, kGround, feet.z - 70);   // about 8 m from the players
    const glm::ivec3 hi = lo + glm::ivec3(12, 2, 12);
    const auto burning = [&] {
        uint32_t n = 0;
        for (int z = lo.z - 4; z < hi.z + 4; ++z)
            for (int y2 = lo.y - 1; y2 < hi.y + 4; ++y2)
                for (int x = lo.x - 4; x < hi.x + 4; ++x)
                    if (table.kind[y.server.Simulation().World().GetVoxel({x, y2, z})] == voxel::SpreadKind::Burning) ++n;
        return n;
    };
    ASSERT_NE(y.server.ApplyOp(sim::WorldOp::Box(lo, hi, ids.planks)), 0u);
    // Fire climbs and spreads sideways, never down: the puddle lies on the ground against the slab's side.
    ASSERT_NE(y.server.ApplyOp(sim::WorldOp::Box(lo - glm::ivec3(3, 0, 0), lo + glm::ivec3(0, 1, 3), ids.pitch)), 0u);
    const uint32_t laid = static_cast<uint32_t>(y.clock / y.dt);
    EXPECT_TRUE(y.Until([&] { return burning() > 9u; }, 600)) << "the fire leaves the puddle";
    EXPECT_GT(y.server.Stats().spreadOps, 0u);
    EXPECT_TRUE(y.HashesEqual()) << "every client burns the same voxels";
    // The pitch is gone within its bound (the fire rule's burn-out plus two steps of slack).
    const uint32_t bound = sim::kPitchBurnoutTicks + 2 * sim::kSpreadSlotTicks;
    const uint32_t passed = static_cast<uint32_t>(y.clock / y.dt) - laid;
    if (passed < bound) y.Passes(static_cast<int>(bound - passed));
    for (uint8_t id = ids.pitch; id <= ids.pitchLast && id != 0; ++id)
        EXPECT_EQ(VoxelsOf(y.server.Simulation().World(), id, lo - glm::ivec3(4), hi + glm::ivec3(4)).size(), 0u) << int(id);
    EXPECT_TRUE(y.HashesEqual());
    // The whole fire burns out.
    EXPECT_TRUE(y.Until([&] { return burning() == 0; }, 4000)) << burning() << " voxels still burn";
    EXPECT_TRUE(y.HashesEqual());
    std::printf("Fire: %u ops, %llu bytes\n", y.server.Stats().spreadOps, static_cast<unsigned long long>(y.server.Stats().spreadBytes));
    std::printf("%s\n", y.server.SpreadLine().c_str());
}

// --- Open-world PvP (fight.md "Open-world PvP", decided 2026-12-09) ----------------------------------------------------

namespace {
    /// Two players of no team on flat ground: bot B walks to `standAt` (metres), bot A punches toward it.
    struct PunchYard {
        explicit PunchYard(sim::FightRules rules) : y(Settings(rules)) {}
        SpellYard y;
        SpellPlan plan;
        glm::vec3 walkTo{0.0f};
        bool walk = false;
        SpellYard::Bot* a = nullptr;
        SpellYard::Bot* b = nullptr;
        bool Start() {
            if (!y.started) return false;
            a = &y.AddBot(plan.Controls());
            b = &y.AddBot([this](SpellYard::Bot& bot) {
                sim::PlayerInput in;
                if (!walk) return in;
                const glm::vec3 feet = bot.client->Player().position;
                const glm::vec3 to(walkTo.x - feet.x, 0.0f, walkTo.z - feet.z);
                if (glm::length(to) < 0.15f) return in;
                sim::AimAngles(glm::normalize(to), in.yaw, in.pitch);
                in.moveZ = 127;
                return in;
            });
            if (!y.Join()) return false;
            y.Passes(150);   // past the spawn protection
            walkTo = y.Feet(a->client->Slot()) + glm::vec3(2.5f, 0.0f, 0.0f);
            walk = true;
            const bool there = y.Until([&] {
                const glm::vec3 f = y.Feet(b->client->Slot());
                return glm::length(glm::vec2(f.x - walkTo.x, f.z - walkTo.z)) < 0.3f;
            }, 900);
            walk = false;
            y.Passes(30);
            return there;
        }
    };
}

// The owner's report of 2026-12-09: "Punch moved the caster forward and then back to its origin with no effect on the
// target". In the open world with `pvp` a Punch at another player of no team shoves and hurts it; the caster is never in
// its own shove (no correction); a sandbox without `pvp` shoves nobody and hurts nobody.
TEST(Fight, APunchInTheOpenWorldHitsAnotherPlayerAndNeverItsCaster) {
    for (const bool pvp : {true, false}) {
        SCOPED_TRACE(pvp ? "pvp" : "sandbox");
        sim::FightRules rules = sim::SandboxRules();
        rules.pve = true;
        rules.pvp = pvp;
        PunchYard p(rules);
        ASSERT_TRUE(p.Start());
        SpellYard& y = p.y;
        const uint8_t slotA = p.a->client->Slot(), slotB = p.b->client->Slot();
        const glm::vec3 feetA = y.Feet(slotA), feetB = y.Feet(slotB);
        const uint64_t corrections = p.a->client->Prediction().corrections;
        const int16_t healthB = y.server.Fighter(slotB).health;
        const uint32_t tick = p.a->client->PredictTick() + 5;
        p.plan.casts[tick] = {sim::kPunch, glm::vec3(feetB.x - feetA.x, 1.0f, feetB.z - feetA.z)};
        float drift = 0.0f;
        for (int i = 0; i < 90; ++i) {
            y.Pass();
            drift = std::max(drift, glm::length(p.a->client->Player().position - feetA));
        }
        ASSERT_EQ(y.server.Stats().spellCasts, 1u) << "refused: " << static_cast<int>(p.a->rejections[tick]);
        EXPECT_EQ(p.a->client->Prediction().corrections, corrections) << "no correction of the caster";
        EXPECT_LT(drift, 0.1f) << "the caster's own shove never moved it";
        EXPECT_LT(glm::length(y.Feet(slotA) - feetA), 0.1f);
        const float pushed = glm::length(glm::vec2(y.Feet(slotB).x - feetB.x, y.Feet(slotB).z - feetB.z));
        if (pvp) {
            EXPECT_GT(pushed, 1.0f) << "the target was shoved";
            EXPECT_LT(y.server.Fighter(slotB).health, healthB) << "the target was hurt";
        } else {
            EXPECT_LT(pushed, 0.1f);
            EXPECT_EQ(y.server.Fighter(slotB).health, healthB);
        }
    }
}

// The live world server ended its session (2026-12-08): a spell carved through the window's floor, a row no machine holds.
// Found by casting every spell at a flat ground 1 and 2 m over the floor of a full-height window: a charged Meltdown Beam
// (since removed; now the overcharged Fireball's blast, 1.125 m, at 1 m) bored down and Shatter Spike, Punch and Wildfire carved there. The server's worlds take whole edits
// (World::SetWholeEdits): the rows under the floor are no chunk anywhere, the op is complete, and the session goes on.
TEST(Magic, ACarveThroughTheWindowFloorKeepsTheSession) {
    struct Case {
        int ground;
        sim::SpellId spell;
        uint32_t hold;
    };
    for (const Case c : {Case{8, sim::kFireball, 124}, Case{8, sim::kShatterSpike, 0}}) {
        net::ServerSettings s = Settings();
        s.session.region.flatGroundVoxels = c.ground;
        SpellYard y(s);
        ASSERT_TRUE(y.started);
        SpellPlan plan;
        SpellYard::Bot& caster = y.AddBot(plan.Controls());
        ASSERT_TRUE(y.Join());
        y.Passes(30);
        const glm::vec3 feet = y.Feet(caster.client->Slot());
        const voxel::World& w = y.server.Simulation().World();
        const glm::ivec3 floorVoxel = w.WorldToVoxel(glm::dvec3(feet.x, 0.5 * w.VoxelSize(), feet.z));   // the window's lowest row
        ASSERT_NE(w.GetVoxel(floorVoxel), 0) << "solid ground down to the floor before the cast";
        const uint32_t castTick = caster.client->PredictTick() + c.hold + 10;
        plan.casts[castTick] = {c.spell, glm::vec3(0.1f, -10.0f, 0.2f)};
        if (c.hold != 0) plan.holds[castTick] = c.hold;
        y.Passes(static_cast<int>(c.hold) + 240);
        EXPECT_FALSE(y.server.Failed()) << "spell " << int(c.spell);
        EXPECT_EQ(y.server.Stats().incompleteOps, 0u);
        EXPECT_EQ(y.server.Stats().opsRefusedNotLoaded, 0u);
        EXPECT_EQ(y.server.Stats().spellCasts, 1u);
        EXPECT_GT(y.server.Stats().spellOps, 0u);
        EXPECT_TRUE(y.HashesEqual()) << "spell " << int(c.spell);
        EXPECT_EQ(w.GetVoxel(floorVoxel), 0) << "spell " << int(c.spell) << ": the carve reached the window's floor row (the case the test is for)";
    }
}

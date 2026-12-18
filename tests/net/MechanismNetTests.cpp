// Mechanisms and holding on the wire ([mech-1] card 8, docs/design/mechanisms.md "Replication", "One use key: E"):
// the mechanism spawn, MechanismMove, EntityHold, EntityRelease, the held spawn, the owner block's use result and the
// remote record's hold pitch. Sizes, round trips and refusals.

#include <gtest/gtest.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import vortex.net;

using namespace vortex;

namespace {
    std::vector<uint8_t> Bytes(const net::Event& event) {
        net::ByteWriter w;
        net::WriteEvent(w, event);
        return w.Take();
    }

    bool Decodes(std::span<const uint8_t> bytes, net::Event& out) {
        net::ByteReader in(bytes);
        return net::ReadEvent(in, out) && in.Remaining() == 0;
    }

    net::EntitySpawn MakeObjectSpawn(net::EntityKind kind) {
        net::EntitySpawn spawn;
        spawn.netId = 7;
        spawn.kind = kind;
        spawn.object.position = {1.0f, 2.0f, 3.0f};
        spawn.object.motion = 1;
        voxel::VoxelVolume volume(glm::ivec3(8, 16, 3));
        volume.FillBox(glm::ivec3(0), glm::ivec3(8, 16, 3), 9);
        spawn.object.volume = std::move(volume);
        return spawn;
    }

    net::MechanismState MakeDoorState(size_t segments) {
        net::MechanismState m;
        scene::MechanismDesc& d = m.desc;
        d.kind = scene::MechanismKind::Door;
        d.flags = scene::MechanismDesc_Usable;
        d.pivotQ = {0, 0, 24};
        d.axis = 2;
        d.minPos = -1024;
        d.maxPos = 1024;
        d.openTicks = d.closeTicks = 72;
        d.useBox = d.blockBox = {glm::ivec3(0), glm::ivec3(8, 16, 3)};
        d.hingeBox = {glm::ivec3(0), glm::ivec3(1, 16, 3)};
        d.pushAxis = 4;
        d.anchorCount = 2;
        d.anchors = {glm::ivec3(-1, 2, 1), glm::ivec3(-1, 13, 1)};
        m.spawnVoxel = {-36, 0, -90};
        m.quarterTurns = 1;
        m.modelOffset = {0, 0, 0};
        m.linkedNetId = 0;
        for (size_t i = 0; i < segments; ++i)
            m.segments.push_back({static_cast<uint32_t>(100 + i * 20), 0, static_cast<int16_t>(i % 2 ? 0 : 1024), 72, 0});
        return m;
    }
}

// [pz-2] puzzles.md "Devices": a puzzle device ends with its look and a seal's inputs; no other kind has the block.
TEST(Mechanisms, ThePuzzleBlockTravelsWithKindsSevenToEleven) {
    const size_t object = Bytes(MakeObjectSpawn(net::EntityKind::Object)).size();
    net::EntitySpawn spawn = MakeObjectSpawn(net::EntityKind::Mechanism);
    spawn.mechanism = MakeDoorState(1);
    scene::MechanismDesc& d = spawn.mechanism.desc;
    d.flags = scene::MechanismDesc_Warded;
    d.anchorCount = 0;
    d.minPos = 0;
    d.maxPos = 1024;
    net::Event back;
    for (const scene::MechanismKind kind : {scene::MechanismKind::Rune, scene::MechanismKind::Brazier, scene::MechanismKind::Plate, scene::MechanismKind::Scale}) {
        d.kind = kind;
        d.element = 3;
        d.form = 2;
        const std::vector<uint8_t> bytes = Bytes(spawn);
        EXPECT_EQ(bytes.size(), object + 64 + 24 + 11 + 2);
        ASSERT_TRUE(Decodes(bytes, back));
        EXPECT_TRUE(std::get<net::EntitySpawn>(back) == spawn);
        std::vector<uint8_t> bad = bytes;
        bad.back() = 1;
        bad.insert(bad.end(), {1, 0, 0, 0});
        EXPECT_FALSE(Decodes(bad, back)) << "only a seal has inputs";
        bad = bytes;
        bad[bad.size() - 2] |= 16;
        EXPECT_FALSE(Decodes(bad, back)) << "only a seal has an order";
        bad = bytes;
        bad[bad.size() - 2] |= 2 << 5;
        EXPECT_FALSE(Decodes(bad, back)) << "only a vane wants a quarter";
    }
    d.kind = scene::MechanismKind::Seal;
    d.inOrder = true;
    spawn.mechanism.inputNetIds = {11, 12, 13};
    std::vector<uint8_t> bytes = Bytes(spawn);
    EXPECT_EQ(bytes.size(), object + 64 + 24 + 11 + 2 + 12);
    ASSERT_TRUE(Decodes(bytes, back));
    EXPECT_TRUE(std::get<net::EntitySpawn>(back) == spawn);
    spawn.mechanism.inputNetIds.assign(scene::kMaxSealInputs + 1, 5);
    EXPECT_FALSE(Decodes(Bytes(spawn), back)) << "too many inputs";
    spawn.mechanism.inputNetIds.clear();
    d.inOrder = false;
    d.kind = scene::MechanismKind::Vane;
    d.maxPos = 4096;
    d.want = 4;
    ASSERT_TRUE(Decodes(Bytes(spawn), back));
    EXPECT_TRUE(std::get<net::EntitySpawn>(back) == spawn);
    d.want = 5;
    EXPECT_FALSE(Decodes(Bytes(spawn), back));
}

TEST(Mechanisms, WireSizes) {
    // MechanismMove: 16 B, round trip.
    const net::MechanismMove move{42, {300, 0, 1024, 36, scene::MechanismFlag_Locked}};
    EXPECT_EQ(Bytes(move).size(), 16u);
    net::Event back;
    ASSERT_TRUE(Decodes(Bytes(move), back));
    EXPECT_EQ(std::get<net::MechanismMove>(back), move);

    // A mechanism spawn: the object's spawn + 64 ([mech-5] with ownerTeam) + 24 + 11 per segment.
    const size_t object = Bytes(MakeObjectSpawn(net::EntityKind::Object)).size();
    for (const size_t segments : {size_t{1}, size_t{8}}) {
        net::EntitySpawn spawn = MakeObjectSpawn(net::EntityKind::Mechanism);
        spawn.mechanism = MakeDoorState(segments);
        const std::vector<uint8_t> bytes = Bytes(spawn);
        EXPECT_EQ(bytes.size(), object + 64 + 24 + 11 * segments) << segments;
        ASSERT_TRUE(Decodes(bytes, back)) << segments;
        EXPECT_TRUE(std::get<net::EntitySpawn>(back) == spawn) << segments;
    }

    // Refused: a segment count of 0 and 9, a mechanism kind of 4, one byte missing and one trailing.
    {
        net::EntitySpawn spawn = MakeObjectSpawn(net::EntityKind::Mechanism);
        spawn.mechanism = MakeDoorState(1);
        std::vector<uint8_t> good = Bytes(spawn);
        const size_t descAt = object;                  // the desc starts right after the object's bytes
        const size_t countAt = descAt + 64;
        std::vector<uint8_t> bad = good;
        bad[countAt] = 0;
        EXPECT_FALSE(Decodes(bad, back)) << "count 0";
        bad = good;
        bad[countAt] = 9;
        EXPECT_FALSE(Decodes(bad, back)) << "count 9";
        bad = good;
        bad[descAt] = 4;
        EXPECT_FALSE(Decodes(bad, back)) << "kind 4";
        bad = good;
        bad[descAt] = static_cast<uint8_t>(scene::MechanismKind::Rune);
        EXPECT_FALSE(Decodes(bad, back)) << "a puzzle device without its block";
        bad.assign(good.begin(), good.end() - 1);
        EXPECT_FALSE(Decodes(bad, back)) << "one byte missing";
        bad = good;
        bad.push_back(0);
        EXPECT_FALSE(Decodes(bad, back)) << "one trailing byte";
        // [mech-5] ownerTeam: a team travels, a team past kTeamCount is refused.
        spawn.mechanism.desc.ownerTeam = sim::kSiegeAttackers;
        ASSERT_TRUE(Decodes(Bytes(spawn), back));
        EXPECT_EQ(std::get<net::EntitySpawn>(back).mechanism.desc.ownerTeam, sim::kSiegeAttackers);
        spawn.mechanism.desc.ownerTeam = sim::kTeamCount + 1;
        EXPECT_FALSE(Decodes(Bytes(spawn), back)) << "ownerTeam 3";
    }

    // EntityHold 12 B, EntityRelease 44 B; round trips (the release velocity as QuantizeVelocity gives it).
    const net::EntityHold hold{42, 3, 16384, 500};
    EXPECT_EQ(Bytes(hold).size(), 12u);
    ASSERT_TRUE(Decodes(Bytes(hold), back));
    EXPECT_EQ(std::get<net::EntityHold>(back), hold);
    net::EntityRelease release{42, 510, static_cast<uint8_t>(sim::HoldEnd::Throw), {1.5f, 2.0f, -3.0f},
                               glm::angleAxis(0.5f, glm::vec3(0.0f, 1.0f, 0.0f)), {1.0f, 0.3f, -6.0f}};
    EXPECT_EQ(Bytes(release).size(), 44u);
    ASSERT_TRUE(Decodes(Bytes(release), back));
    net::EntityRelease expected = release;
    expected.velocity = net::QuantizeVelocity(release.velocity);
    EXPECT_EQ(std::get<net::EntityRelease>(back), expected);
    for (const uint8_t reason : {uint8_t{0}, uint8_t{7}}) {
        net::EntityRelease r = release;
        r.reason = reason;
        EXPECT_FALSE(Decodes(Bytes(r), back)) << "reason " << int(reason);
    }

    // A held object's spawn: its unheld spawn + 7; never held and resting at once.
    net::EntitySpawn held = MakeObjectSpawn(net::EntityKind::Object);
    held.object.flags = net::kObjectHeld;
    held.object.holder = 2;
    held.object.relYaw = 100;
    held.object.holdSince = 77;
    EXPECT_EQ(Bytes(held).size(), object + 7);
    ASSERT_TRUE(Decodes(Bytes(held), back));
    EXPECT_TRUE(std::get<net::EntitySpawn>(back) == held);
    held.object.flags = net::kObjectHeld | net::kObjectResting;
    EXPECT_FALSE(Decodes(Bytes(held), back)) << "held and resting";

    // HoldEvent turns a sim::HoldChange into the right event.
    sim::HoldChange change;
    change.hold = true;
    change.holder = 1;
    change.relYaw = 5;
    change.tick = 9;
    EXPECT_EQ(std::get<net::EntityHold>(net::HoldEvent(change, 42)), (net::EntityHold{42, 1, 5, 9}));
    change.hold = false;
    change.reason = static_cast<uint8_t>(sim::HoldEnd::Drop);
    EXPECT_TRUE(std::holds_alternative<net::EntityRelease>(net::HoldEvent(change, 42)));
}

TEST(Mechanisms, SnapshotCarriesTheUseResultAndTheHoldPitch) {
    EXPECT_EQ(net::kSnapshotOwnerBytes, 66u) << "[wp-7]'s 39 + lastUseTick 4 + useResult 1 + [mag-8]'s magic state 19 + killSeq 1 + breath 1 + spellCharge 1";
    EXPECT_EQ(net::kSnapshotPlayerBytes, 20u) << "[wp-7]'s 17 + holdPitch 1 + [mag-2]'s statusBits 1 + charge 1";
    EXPECT_EQ(net::kProtocolVersion, 50u);   // 50: [mine-5] Look_Warden; 43: BossStatus, Boss 12; 46: [foe-7] FoeThrow::id and fate; 45: [phys-6] MechanismDesc_Rideable; 42: [foe-5] RosterEntry::look; 41: [swim-1] Drown 11, the breath; 38: [pz-3] Hello::name, QuestState; 37: [pz-2] the puzzle devices; 36: Ice Peaks, Frost 10, Map_Spike; 35: Welcome::maxWindowChunks; 34: [trap-1] the trap kinds, Trap 8; 33: [foe-2] foe kinds, FoeThrows; 32: [spread-S2]; 31: a zone's spared players; 30: kLeashed; 29: the stream flag; 28: [mech-2] ropes in sessions and [mech-5] (27: [castle-6])

    net::Snapshot s;
    s.tick = 10;
    s.hasOwner = true;
    s.lastUseTick = 1234;
    s.useResult = sim::UseResult::Locked;
    net::RemotePlayer other;
    other.slot = 3;
    other.holdPitch = -64;
    s.others.push_back(other);
    std::vector<uint8_t> bytes = net::Encode(s);
    net::Snapshot back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back.lastUseTick, 1234u);
    EXPECT_EQ(back.useResult, sim::UseResult::Locked);
    ASSERT_EQ(back.others.size(), 1u);
    EXPECT_EQ(back.others[0], other);

    // Without the owner block and the player: the owner part is kSnapshotOwnerBytes, a player kSnapshotPlayerBytes.
    net::Snapshot bare = s;
    bare.hasOwner = false;
    bare.others.clear();
    net::Snapshot onePlayer = bare;
    onePlayer.others.push_back(other);
    EXPECT_EQ(net::Encode(s).size() - net::Encode(onePlayer).size(), net::kSnapshotOwnerBytes);
    EXPECT_EQ(net::Encode(onePlayer).size() - net::Encode(bare).size(), net::kSnapshotPlayerBytes);

    // Refused: a use result above kMaxUseResult, a hold pitch of 65 and -65.
    const size_t useAt = net::kSnapshotHeaderBytes - 2 + 45;   // header without the two counts; [mech-1]'s last owner byte
    std::vector<uint8_t> bad = bytes;
    bad[useAt] = 7;
    EXPECT_FALSE(net::Decode(bad, back)) << "use result 7";
    for (const int8_t pitch : {int8_t{65}, int8_t{-65}}) {
        net::Snapshot p = s;
        p.others[0].holdPitch = pitch;
        EXPECT_FALSE(net::Decode(net::Encode(p), back)) << int(pitch);
    }
}

// --- the server: mechanisms and holding in a session ([mech-1] card 9) ------------------------------------------

namespace {
    constexpr int kYardGround = 96;               // flat ground: voxels y < 96 (12 m at 0.125 m)
    constexpr float kYardVoxel = 0.125f;

    voxel::WorldMaterials YardIds() {
        voxel::MaterialLibrary scratch;
        return voxel::RegisterDefaultWorldMaterials(scratch);
    }

    sim::RegionDesc YardRegion(sim::RegionTemplateId templateId) {
        sim::RegionDesc r;
        r.templateId = templateId;
        r.seed = 515;
        r.playMinChunk = {-7, -7};
        r.playMaxChunk = {7, 7};
        r.heightRange = {0.0f, 32.0f};
        r.generator = sim::RegionGenerator::Flat;
        r.flatGroundVoxels = kYardGround;
        r.terrain.voxelSize = kYardVoxel;
        r.terrain.materials = YardIds();
        return r;
    }

    /// The yard (a playground with `mechanisms = 1`), or the empty template for the holding tests.
    net::ServerSettings YardSettings(bool yard) {
        net::ServerSettings s;
        s.session.region = YardRegion(yard ? sim::RegionTemplateId::Playground : sim::RegionTemplateId::Empty);
        s.session.packHidden = false;
        s.session.mechanisms = yard;
        s.simulation.jobThreads = 2;
        s.simulation.physics.threads = 1;
        s.simulation.physics.maxBodies = 2048;
        s.simulation.physics.maxBodyPairs = 4096;
        s.simulation.physics.maxContactConstraints = 4096;
        return s;
    }

    /// A peer that speaks the protocol by hand: it sends inputs, and keeps every event (with its opSeq), snapshot and
    /// baseline entity the server sent it.
    struct YardPeer {
        net::LoopbackTransport loop;
        net::PeerId server = 0;
        bool disconnected = false;
        bool welcomed = false;
        net::Welcome welcome;
        std::vector<std::pair<uint32_t, net::Event>> events;
        std::vector<net::Snapshot> snapshots;
        std::vector<net::BaselineEntity> baseline;

        void Poll() {
            net::TransportEvent e;
            while (loop.Poll(e)) {
                if (e.type == net::TransportEvent::Type::Connected) server = e.peer;
                if (e.type == net::TransportEvent::Type::Disconnected) disconnected = true;
                if (e.type != net::TransportEvent::Type::Received) continue;
                switch (net::PeekType(e.data).value_or(net::MessageType{})) {
                    case net::MessageType::Welcome: welcomed = net::Decode(e.data, welcome); break;
                    case net::MessageType::EventBatch: {
                        net::EventBatch b;
                        EXPECT_TRUE(net::Decode(e.data, b));
                        for (size_t i = 0; i < b.events.size(); ++i) events.emplace_back(b.firstOpSeq + static_cast<uint32_t>(i), b.events[i]);
                        break;
                    }
                    case net::MessageType::Snapshot: {
                        net::Snapshot s;
                        EXPECT_TRUE(net::Decode(e.data, s));
                        snapshots.push_back(std::move(s));
                        break;
                    }
                    case net::MessageType::BaselineEntity: {
                        net::BaselineEntity b;
                        EXPECT_TRUE(net::Decode(e.data, b));
                        baseline.push_back(std::move(b));
                        break;
                    }
                    default: break;
                }
            }
        }
        void Send(net::Channel channel, const std::vector<uint8_t>& bytes) { loop.Send(server, channel, bytes); }
        void Input(const sim::PlayerInput& in) {
            net::InputBatch b;
            b.firstTick = in.tick;
            b.inputs = {in};
            Send(net::Channel::State, net::Encode(b));
        }
        template <typename T>
        std::vector<T> Events() const {
            std::vector<T> out;
            for (const auto& [seq, e] : events)
                if (const T* t = std::get_if<T>(&e)) out.push_back(*t);
            return out;
        }
        uint8_t Slot() const { return welcome.slot; }
    };

    /// A server on a loopback transport and its raw peers; Step() is one server tick, each peer's input (if it has
    /// controls) sent for the tick the server simulates next.
    struct YardServer {
        net::LoopbackTransport serverLoop;
        net::Server server;
        bool started = false;
        std::vector<std::unique_ptr<YardPeer>> peers;
        std::vector<std::function<std::optional<sim::PlayerInput>()>> controls;

        explicit YardServer(net::ServerSettings settings) : server(std::move(settings), serverLoop) { started = server.Start(); }

        YardPeer& Join() {
            peers.push_back(std::make_unique<YardPeer>());
            controls.emplace_back();
            YardPeer& p = *peers.back();
            net::LoopbackTransport::Connect(serverLoop, p.loop);
            p.Poll();
            p.Send(net::Channel::Events, net::Encode(net::Hello{net::kProtocolVersion, server.BuildHashValue()}));
            for (int i = 0; i < 10 && !p.welcomed; ++i) Tick();
            EXPECT_TRUE(p.welcomed);
            return p;
        }

        void Tick() {
            server.Tick();
            if (server.Simulation().Terrain().Stats().pending != 0) server.Simulation().Jobs().WaitIdle();
            for (const std::unique_ptr<YardPeer>& p : peers) p->Poll();
        }

        void Step(int ticks = 1) {
            for (int t = 0; t < ticks; ++t) {
                for (size_t i = 0; i < peers.size(); ++i) {
                    if (!controls[i] || peers[i]->disconnected) continue;
                    if (std::optional<sim::PlayerInput> in = controls[i]()) {
                        in->tick = server.TickNumber();
                        peers[i]->Input(*in);
                    }
                }
                Tick();
            }
        }

        sim::Simulation& Sim() { return server.Simulation(); }
        glm::vec3 Feet(const YardPeer& p) { return server.GetPlayer(p.Slot())->position; }
    };

    float EyeHeight() { return net::ServerSettings{}.player.eyeHeight; }

    /// The look from `feet`'s eye at `target`.
    sim::PlayerInput LookAt(const glm::vec3& feet, const glm::dvec3& target) {
        const glm::dvec3 eye = glm::dvec3(feet) + glm::dvec3(0.0, static_cast<double>(EyeHeight()), 0.0);
        const glm::dvec3 d = glm::normalize(target - eye);
        sim::PlayerInput in;
        in.yaw = sim::QuantizeYaw(static_cast<float>(std::atan2(-d.x, -d.z)));
        in.pitch = sim::QuantizePitch(static_cast<float>(std::asin(std::clamp(d.y, -1.0, 1.0))));
        return in;
    }

    glm::dvec3 BodyCentre(sim::Simulation& simulation, scene::Entity e) {
        const scene::Transform& t = *simulation.Scene().TryGet<scene::Transform>(e);
        const glm::vec3 size = glm::vec3(simulation.Scene().TryGet<scene::VoxelBody>(e)->model->Volume().Size()) * simulation.World().VoxelSize();
        return glm::dvec3(t.current.position + t.current.rotation * (0.5f * size));
    }

    scene::Entity EntityOfNetId(sim::Simulation& simulation, uint32_t netId) {
        for (const auto [e, id] : simulation.Scene().Registry().view<const scene::NetId>().each())
            if (id.value == netId) return e;
        return scene::kNoEntity;
    }

    uint32_t NetIdOfEntity(sim::Simulation& simulation, scene::Entity e) {
        const scene::NetId* id = simulation.Scene().TryGet<scene::NetId>(e);
        return id ? id->value : 0;
    }

    scene::Entity FindMechanism(sim::Simulation& simulation, scene::MechanismKind kind) {
        for (const auto [e, m] : simulation.Scene().Registry().view<const scene::Mechanism>().each())
            if (m.desc.kind == kind) return e;
        return scene::kNoEntity;
    }

    /// The world centre of a mechanism's use box now.
    glm::dvec3 UseBoxCentre(sim::Simulation& simulation, scene::Entity e) {
        const scene::Mechanism& m = *simulation.Scene().TryGet<scene::Mechanism>(e);
        const float vs = simulation.World().VoxelSize();
        const sim::MechanismPose pose = sim::PoseAt(m, sim::PositionAt(m, simulation.Tick()), vs);
        const glm::vec3 local = (glm::vec3(m.desc.useBox.min + m.desc.useBox.max) * 0.5f - glm::vec3(m.modelOffset)) * vs;
        return pose.position + glm::dvec3(pose.rotation * local);
    }

    /// Puts `p`'s player where its eye's look at `target` picks `entity` (FindUseTarget on the server's world) and
    /// returns that look; the peer's controls hold it. False when no spot around the target works.
    bool StandAt(YardServer& y, YardPeer& p, size_t index, scene::Entity entity, const glm::dvec3& target, sim::PlayerInput& look) {
        voxel::World& world = y.Sim().World();
        for (const double r : {1.4, 1.8, 1.1})
            for (int k = 0; k < 16; ++k) {
                const double a = 6.283185307179586 * k / 16.0;
                const glm::dvec3 at = target + glm::dvec3(std::cos(a) * r, 0.0, std::sin(a) * r);
                const voxel::WorldRayHit ground = world.Raycast(glm::dvec3(at.x, target.y + 1.0, at.z), glm::vec3(0.0f, -1.0f, 0.0f), 6.0f);
                if (!ground.hit) continue;
                const glm::vec3 feet(static_cast<float>(at.x), static_cast<float>(ground.voxel.y + 1) * world.VoxelSize() + 0.02f,
                                     static_cast<float>(at.z));
                if (!y.server.TeleportPlayer(p.Slot(), feet)) return false;
                y.controls[index] = [&y, &p, target] { return std::optional<sim::PlayerInput>(LookAt(y.Feet(p), target)); };
                y.Step(10);
                const glm::vec3 now = y.Feet(p);
                if (glm::distance(now, feet) > 0.3f) continue;
                look = LookAt(now, target);
                sim::UseTarget t;
                const glm::dvec3 eye = glm::dvec3(now) + glm::dvec3(0.0, static_cast<double>(EyeHeight()), 0.0);
                if (sim::FindUseTarget(y.Sim(), eye, sim::LookDirection(look.yaw, look.pitch), y.Sim().Tick(), t) && t.entity == entity)
                    return true;
            }
        return false;
    }

    /// A crate on the flat ground at `centre` (x, z), at rest after the ticks it took.
    uint32_t RestingCrate(YardServer& y, double x, double z) {
        const double half = 0.375;
        const uint32_t netId = y.server.SpawnCrate(glm::dvec3(x - half, static_cast<double>(kYardGround) * kYardVoxel + 0.05, z - half));
        for (int i = 0; i < 600 && y.server.AwakeBodies() != 0; ++i) y.Step();
        return netId;
    }

    /// One press of `buttons` on top of `look` (the edge goes with the next Step; the controls then hold the look).
    void Press(YardServer& y, size_t index, sim::PlayerInput look, uint8_t buttons) {
        y.controls[index] = [look, buttons, first = true]() mutable {
            sim::PlayerInput in = look;
            in.buttons = first ? buttons : 0;
            first = false;
            return std::optional<sim::PlayerInput>(in);
        };
        y.Step(2);
    }

    const net::Snapshot& LastSnapshot(const YardPeer& p) { return p.snapshots.back(); }

    /// The player at (0, ground, 0) facing -z, the crate at (0, -2): picked up. Returns the crate's NetId.
    uint32_t PickUpACrate(YardServer& y, YardPeer& p, size_t index, sim::PlayerInput& look) {
        const glm::vec3 feet(0.0f, static_cast<float>(kYardGround) * kYardVoxel + 0.02f, 0.0f);
        EXPECT_TRUE(y.server.TeleportPlayer(p.Slot(), feet));
        y.controls[index] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
        y.Step(5);
        const uint32_t crate = RestingCrate(y, 0.0, -2.0);
        EXPECT_NE(crate, 0u);
        const scene::Entity e = EntityOfNetId(y.Sim(), crate);
        EXPECT_TRUE(sim::IsHoldable(y.Sim(), e, true));
        look = LookAt(y.Feet(p), BodyCentre(y.Sim(), e));
        Press(y, index, look, sim::PlayerButton_Use);
        return crate;
    }
}

TEST(Use, RefusalReachesTheUser) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.controls[0] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    y.Step(10);
    // Looking at the sky: NoTarget for the edge's input tick.
    sim::PlayerInput sky;
    sky.pitch = 30000;
    const uint32_t pressTick = y.server.TickNumber();
    Press(y, 0, sky, sim::PlayerButton_Use);
    y.Step(4);
    ASSERT_FALSE(p.snapshots.empty());
    EXPECT_EQ(LastSnapshot(p).lastUseTick, pressTick);
    EXPECT_EQ(LastSnapshot(p).useResult, sim::UseResult::NoTarget);
    // Late inputs more than kUseStaleTicks old: Stale (31 ticks, still in the state history; 40, no longer kept).
    for (const uint32_t age : {31u, 40u}) {
        y.controls[0] = nullptr;
        y.Step(static_cast<int>(age) + 2);
        sim::PlayerInput late = sky;
        late.tick = y.server.TickNumber() - age;
        late.buttons = sim::PlayerButton_Use;
        p.Input(late);
        y.Tick();
        const uint32_t useTick = late.tick;
        late.tick += 1;
        late.buttons = 0;
        p.Input(late);
        for (int i = 0; i < 4; ++i) y.Tick();
        EXPECT_EQ(LastSnapshot(p).lastUseTick, useTick) << age;
        EXPECT_EQ(LastSnapshot(p).useResult, sim::UseResult::Stale) << age;
    }
    EXPECT_EQ(y.server.Stats().usesRefused, 3u);
}

TEST(Mechanisms, GateNeverGoesToRubbleOverBudget) {
    net::ServerSettings settings = YardSettings(true);
    settings.entityEventBurstBytes = 256;          // the yard's spawns alone spend it: the budget stays spent
    settings.entityEventBytesPerTick = 0;
    YardServer y(std::move(settings));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.Step(5);
    ASSERT_EQ(y.server.Stats().mechanisms, 3u);
    const scene::Entity gate = FindMechanism(y.Sim(), scene::MechanismKind::Portcullis);
    ASSERT_NE(gate, scene::kNoEntity);
    const uint32_t gateId = NetIdOfEntity(y.Sim(), gate);
    // A server cast at the gate's centre (an aimed hit: within kMechanismHitRadius of its model).
    const float vs = y.Sim().World().VoxelSize();
    const glm::dvec3 centre = BodyCentre(y.Sim(), gate);
    const uint32_t modelsBefore = y.server.Stats().objectModels;
    ASSERT_TRUE(y.server.QueueCast(voxel::QuantizeSphere(centre / static_cast<double>(vs), 0.5 / vs), voxel::QuantizePower(100.0f)));
    y.Step(3);
    const net::ServerStats& st = y.server.Stats();
    EXPECT_EQ(st.modelsToRubble, 0u) << "a mechanism is never let go as rubble";
    EXPECT_GT(st.objectModels, modelsBefore);
    EXPECT_GE(st.mechanismModelsOverBudget, 1u);
    bool sent = false;
    for (const net::ObjectModel& m : p.Events<net::ObjectModel>()) {
        sent = sent || m.netId == gateId;
        if (m.netId == gateId) EXPECT_EQ(m.motion, static_cast<uint8_t>(physics::MotionType::Kinematic));
    }
    EXPECT_TRUE(sent) << "the gate's model reaches the client";
    EXPECT_NE(EntityOfNetId(y.Sim(), gateId), scene::kNoEntity);
}

TEST(Mechanisms, LateUseUsesTheStateAtItsTick) {
    YardServer y(YardSettings(true));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.Step(5);
    const scene::Entity door = FindMechanism(y.Sim(), scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    const uint32_t doorId = NetIdOfEntity(y.Sim(), door);
    const glm::dvec3 target = UseBoxCentre(y.Sim(), door);
    sim::PlayerInput look;
    ASSERT_TRUE(StandAt(y, p, 0, door, target, look));
    const glm::vec3 at = y.Feet(p);
    // No more inputs: the server repeats the last one (no edge) and keeps the player where it stands.
    y.controls[0] = nullptr;
    const uint32_t useTick = y.server.TickNumber();
    y.Step(3);
    // Then it is somewhere else, out of reach of the door.
    glm::vec3 out = at - glm::vec3(target);
    out.y = 0.0f;
    const glm::vec3 away = at + glm::normalize(out) * 6.0f;
    ASSERT_TRUE(y.server.TeleportPlayer(p.Slot(), glm::vec3(away.x, at.y, away.z)));
    y.Step(7);
    {
        const glm::vec3 now = y.Feet(p);
        const glm::dvec3 eye = glm::dvec3(now) + glm::dvec3(0.0, static_cast<double>(EyeHeight()), 0.0);
        sim::UseTarget t;
        EXPECT_FALSE(sim::FindUseTarget(y.Sim(), eye, sim::LookDirection(look.yaw, look.pitch), y.Sim().Tick(), t) && t.entity == door)
            << "with the state now the use would miss";
    }
    const uint32_t movesBefore = y.server.Stats().mechanismMoves;
    sim::PlayerInput late = look;
    late.tick = useTick;
    late.buttons = sim::PlayerButton_Use;
    p.Input(late);
    y.Step(4);
    EXPECT_GT(y.server.Stats().mechanismMoves, movesBefore);
    bool moved = false;
    for (const net::MechanismMove& m : p.Events<net::MechanismMove>()) moved = moved || m.netId == doorId;
    EXPECT_TRUE(moved);
    EXPECT_EQ(LastSnapshot(p).lastUseTick, useTick);
    EXPECT_EQ(LastSnapshot(p).useResult, sim::UseResult::None);
}

TEST(Hold, ServerPicksUpAndDrops) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, p, 0, look);
    ASSERT_NE(crate, 0u);
    const std::vector<net::EntityHold> holds = p.Events<net::EntityHold>();
    ASSERT_EQ(holds.size(), 1u);
    EXPECT_EQ(holds[0].netId, crate);
    EXPECT_EQ(holds[0].holder, p.Slot());
    y.Step(2);
    EXPECT_EQ(LastSnapshot(p).useResult, sim::UseResult::None);
    for (const net::EntityWake& w : p.Events<net::EntityWake>()) EXPECT_NE(w.netId, crate) << "the hold is the wake";
    // Held: dragged, so not resting, sampled in the snapshots and awake for 60 ticks.
    const size_t snapshotsBefore = p.snapshots.size();
    y.Step(60);
    for (const net::EntityInfo& e : y.server.Entities())
        if (e.netId == crate) EXPECT_FALSE(e.resting);
    size_t heldSamples = 0;
    for (size_t i = snapshotsBefore; i < p.snapshots.size(); ++i)
        for (const net::BodySample& b : p.snapshots[i].bodies) heldSamples += b.netId == crate ? 1u : 0u;
    EXPECT_GT(heldSamples, 0u);
    EXPECT_EQ(y.server.AwakeBodies(), 1u);
    // A model answer carries the hold, never the rest.
    p.Send(net::Channel::Events, net::Encode(net::ModelRequest{{crate}}));
    y.Step(4);
    bool answered = false;
    for (const net::BaselineEntity& b : p.baseline)
        if (b.spawn.netId == crate) {
            answered = true;
            EXPECT_TRUE(b.spawn.object.flags & net::kObjectHeld);
            EXPECT_FALSE(b.spawn.object.flags & net::kObjectResting);
            EXPECT_EQ(b.spawn.object.holder, p.Slot());
        }
    EXPECT_TRUE(answered);
    // The second Use: a drop, then samples, then a rest.
    Press(y, 0, look, sim::PlayerButton_Use);
    const std::vector<net::EntityRelease> releases = p.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 1u);
    EXPECT_EQ(releases[0].reason, static_cast<uint8_t>(sim::HoldEnd::Drop));
    bool sampled = false, rested = false;
    for (int i = 0; i < 600 && !rested; ++i) {
        y.Step();
        for (const net::BodySample& b : LastSnapshot(p).bodies) sampled = sampled || b.netId == crate;
        for (const net::EntityRest& r : p.Events<net::EntityRest>()) rested = rested || r.netId == crate;
    }
    EXPECT_TRUE(sampled);
    EXPECT_TRUE(rested);
    EXPECT_EQ(y.server.Stats().pickups, 1u);
    EXPECT_EQ(y.server.Stats().drops, 1u);
}

TEST(Hold, ThrowRunsNoCast) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, p, 0, look);
    ASSERT_EQ(p.Events<net::EntityHold>().size(), 1u);
    y.Step(20);
    const uint64_t hash = y.server.Hash().hash;
    const net::ServerStats before = y.server.Stats();
    const uint32_t castTick = LastSnapshot(p).lastCastTick;
    const glm::vec3 velocity = y.server.GetPlayer(p.Slot())->velocity;
    Press(y, 0, look, sim::PlayerButton_Cast);
    y.Step(4);
    std::vector<net::EntityRelease> releases = p.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 1u);
    EXPECT_EQ(releases[0].netId, crate);
    EXPECT_EQ(releases[0].reason, static_cast<uint8_t>(sim::HoldEnd::Throw));
    // A dragged body leaves with its own velocity plus the throw (mechanisms.md "The drag"): it moved little while
    // its holder stood, so the throw is most of it.
    const glm::vec3 lookDir = sim::LookDirection(look.yaw, look.pitch);
    const glm::vec3 expected = net::QuantizeVelocity(velocity + lookDir * sim::kThrowSpeed);
    EXPECT_LT(glm::length(releases[0].velocity - expected), 1.5f);
    EXPECT_GT(glm::dot(releases[0].velocity, lookDir), sim::kThrowSpeed - 1.5f);
    EXPECT_EQ(y.server.Stats().castsQueued, before.castsQueued);
    EXPECT_EQ(y.server.Stats().castsRun, before.castsRun);
    EXPECT_EQ(y.server.Hash().hash, hash);
    EXPECT_EQ(LastSnapshot(p).lastCastTick, castTick);
    // Use and Cast in one input while holding: one release (a throw), no use, no cast.
    for (int i = 0; i < 600 && y.server.AwakeBodies() != 0; ++i) y.Step();
    const scene::Entity e = EntityOfNetId(y.Sim(), crate);
    ASSERT_NE(e, scene::kNoEntity);
    const glm::dvec3 c = BodyCentre(y.Sim(), e);
    const float ground = static_cast<float>(kYardGround) * kYardVoxel + 0.02f;
    ASSERT_TRUE(y.server.TeleportPlayer(p.Slot(), glm::vec3(static_cast<float>(c.x), ground, static_cast<float>(c.z) + 2.0f)));
    y.controls[0] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    y.Step(5);
    look = LookAt(y.Feet(p), BodyCentre(y.Sim(), e));
    Press(y, 0, look, sim::PlayerButton_Use);
    ASSERT_EQ(p.Events<net::EntityHold>().size(), 2u);
    y.Step(20);
    const net::ServerStats mid = y.server.Stats();
    Press(y, 0, look, static_cast<uint8_t>(sim::PlayerButton_Use | sim::PlayerButton_Cast));
    y.Step(4);
    releases = p.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 2u);
    EXPECT_EQ(releases[1].reason, static_cast<uint8_t>(sim::HoldEnd::Throw));
    EXPECT_EQ(y.server.Stats().castsQueued, mid.castsQueued);
    EXPECT_EQ(y.server.Stats().pickups, mid.pickups);
    EXPECT_EQ(y.server.Stats().drops, mid.drops);
    EXPECT_EQ(y.server.Stats().throws, 2u);
}

TEST(Hold, HolderDeathDrops) {
    net::ServerSettings settings = YardSettings(false);
    sim::FightRules f;
    f.mode = sim::GameMode::Deathmatch;
    f.teamSpawns = {glm::vec2(-6.0f, 4.0f), glm::vec2(6.0f, 4.0f)};
    f.minPlayers = 2;
    f.countdownTicks = 1;
    f.endTicks = 60;
    f.endSession = false;
    f.protectTicks = 0;                            // the void kills at once
    settings.session.fight = f;
    YardServer y(std::move(settings));
    ASSERT_TRUE(y.started);
    YardPeer& holder = y.Join();
    YardPeer& other = y.Join();
    y.controls[0] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    y.controls[1] = y.controls[0];
    y.Step(60);                                    // the round goes Live
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, holder, 0, look);
    ASSERT_EQ(holder.Events<net::EntityHold>().size(), 1u);
    // Into the void: the holder dies at its next step.
    const glm::vec3 feet = y.Feet(holder);
    ASSERT_TRUE(y.server.TeleportPlayer(holder.Slot(), glm::vec3(feet.x, 1.0f, feet.z)));
    y.Step(3);
    EXPECT_GE(y.server.Stats().deaths, 1u);
    const std::vector<net::EntityRelease> releases = other.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 1u);
    EXPECT_EQ(releases[0].netId, crate);
    EXPECT_EQ(releases[0].reason, static_cast<uint8_t>(sim::HoldEnd::HolderDead));
}

TEST(Hold, HolderLeavingDrops) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    YardPeer& holder = y.Join();
    YardPeer& other = y.Join();
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, holder, 0, look);
    ASSERT_EQ(other.Events<net::EntityHold>().size(), 1u);
    holder.loop.Disconnect(holder.server);
    y.controls[0] = nullptr;
    y.Step(3);
    const std::vector<net::EntityRelease> releases = other.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 1u);
    EXPECT_EQ(releases[0].netId, crate);
    // The teleport leaves the crate behind: the drag lets it go after 1 s (Pinned) before the move, else the move does.
    EXPECT_TRUE(releases[0].reason == static_cast<uint8_t>(sim::HoldEnd::Pinned) || releases[0].reason == static_cast<uint8_t>(sim::HoldEnd::HolderGone));
    EXPECT_EQ(y.server.Stats().releases[4], 1u);
}

TEST(Hold, AHeldBodyIsDraggedAwakeAndNeverRests) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, p, 0, look);
    ASSERT_NE(crate, 0u);
    const scene::Entity e = EntityOfNetId(y.Sim(), crate);
    const physics::BodyId body = y.Sim().Scene().TryGet<scene::RigidBody>(e)->body;
    // Dragged on the server (mechanisms.md "The drag in a session"): dynamic in Layer::Dragged, one awake body for
    // the snapshots and the piece caps however still it is, never rested.
    y.controls[0] = [look] {
        sim::PlayerInput in = look;
        in.moveX = 60;
        return std::optional<sim::PlayerInput>(in);
    };
    for (int i = 0; i < 60; ++i) {
        y.Step();
        EXPECT_EQ(y.server.AwakeBodies(), 1u);
        EXPECT_EQ(sim::CountPieces(y.Sim()).awakeBodies, 1u);
        EXPECT_EQ(y.Sim().Physics().GetLayer(body), physics::Layer::Dragged);
    }
    const auto rests = [&] {
        const std::vector<net::EntityRest> all = p.Events<net::EntityRest>();
        return std::count_if(all.begin(), all.end(), [&](const net::EntityRest& r) { return r.netId == crate; });
    };
    const auto restsBefore = rests();
    y.controls[0] = [look] { return std::optional<sim::PlayerInput>(look); };
    y.Step(120);    // standing still with it: still awake, no EntityRest
    EXPECT_EQ(y.server.AwakeBodies(), 1u);
    EXPECT_EQ(rests(), restsBefore);
    EXPECT_NE(y.Sim().Scene().TryGet<scene::Held>(e), nullptr);
}

TEST(Hold, NoOneLosesTheirFloor) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    YardPeer& a = y.Join();
    YardPeer& b = y.Join();
    y.controls[0] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    y.controls[1] = y.controls[0];
    const float ground = static_cast<float>(kYardGround) * kYardVoxel + 0.02f;
    ASSERT_TRUE(y.server.TeleportPlayer(a.Slot(), glm::vec3(0.0f, ground, 0.0f)));
    ASSERT_TRUE(y.server.TeleportPlayer(b.Slot(), glm::vec3(4.0f, ground, 0.0f)));
    y.Step(5);
    const uint32_t crate = RestingCrate(y, 0.0, -2.0);
    const scene::Entity e = EntityOfNetId(y.Sim(), crate);
    ASSERT_NE(e, scene::kNoEntity);
    const glm::dvec3 centre = BodyCentre(y.Sim(), e);
    // B stands on the crate; A's Use at it: Busy.
    ASSERT_TRUE(y.server.TeleportPlayer(b.Slot(), glm::vec3(0.0f, ground + 0.8f, -2.0f)));
    y.Step(20);
    const sim::PlayerInput look = LookAt(y.Feet(a), centre);
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(3);
    EXPECT_EQ(LastSnapshot(a).useResult, sim::UseResult::Busy);
    EXPECT_TRUE(a.Events<net::EntityHold>().empty());
    // B steps off; A's Use 20 ticks later is still Busy, 35 ticks later it holds it.
    ASSERT_TRUE(y.server.TeleportPlayer(b.Slot(), glm::vec3(4.0f, ground, 0.0f)));
    y.Step(18);
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(3);
    EXPECT_EQ(LastSnapshot(a).useResult, sim::UseResult::Busy);
    y.Step(12);
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(3);
    EXPECT_EQ(LastSnapshot(a).useResult, sim::UseResult::None);
    ASSERT_EQ(a.Events<net::EntityHold>().size(), 1u);
    EXPECT_EQ(a.Events<net::EntityHold>()[0].holder, a.Slot());
}

TEST(Hold, AutoDropEchoIsConsumed) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, p, 0, look);
    ASSERT_EQ(p.Events<net::EntityHold>().size(), 1u);
    y.controls[0] = [look] { return std::optional<sim::PlayerInput>(look); };
    // The crate caged in stone while its holder walks 3 m back: over 2.5 m from its hold point for 1 s, an auto-drop
    // (Pinned; the drag's far rule).
    y.Step(60);
    const voxel::WorldMaterials ids = YardIds();
    const glm::dvec3 c = BodyCentre(y.Sim(), EntityOfNetId(y.Sim(), crate));
    const auto V = [](double m) { return static_cast<int>(std::floor(m / static_cast<double>(kYardVoxel))); };
    const auto box = [&](double outer, uint8_t id) {
        return sim::WorldOp::Box(glm::ivec3(V(c.x - outer), V(c.y - outer), V(c.z - outer)),
                                 glm::ivec3(V(c.x + outer) + 1, V(c.y + outer) + 1, V(c.z + outer) + 1), id);
    };
    ASSERT_NE(y.server.ApplyOp(box(0.75, ids.stone)), 0u);
    ASSERT_NE(y.server.ApplyOp(box(0.55, 0)), 0u);
    y.controls[0] = [look] {
        sim::PlayerInput in = look;
        in.moveZ = -127;
        return std::optional<sim::PlayerInput>(in);
    };
    y.Step(50);
    y.controls[0] = [look] { return std::optional<sim::PlayerInput>(look); };
    for (int i = 0; i < 150 && p.Events<net::EntityRelease>().empty(); ++i) y.Step();
    const std::vector<net::EntityRelease> releases = p.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 1u);
    EXPECT_EQ(releases[0].netId, crate);
    EXPECT_EQ(releases[0].reason, static_cast<uint8_t>(sim::HoldEnd::Pinned));
    // A Cast edge and a Use edge inside the echo window (input ticks right after the release): consumed.
    const net::ServerStats before = y.server.Stats();
    const uint64_t hash = y.server.Hash().hash;
    sim::PlayerInput down = look;
    down.pitch = -12000;
    Press(y, 0, down, sim::PlayerButton_Cast);
    EXPECT_EQ(y.server.Stats().castsQueued, before.castsQueued);
    EXPECT_EQ(y.server.Stats().echoEdges, before.echoEdges + 1);
    const scene::Entity e = EntityOfNetId(y.Sim(), crate);
    ASSERT_NE(e, scene::kNoEntity);
    Press(y, 0, LookAt(y.Feet(p), BodyCentre(y.Sim(), e)), sim::PlayerButton_Use);
    EXPECT_EQ(y.server.Stats().echoEdges, before.echoEdges + 2);
    EXPECT_EQ(y.server.Stats().pickups, before.pickups);
    EXPECT_EQ(y.server.Stats().uses, before.uses);
    y.Step(2);
    EXPECT_EQ(y.server.Hash().hash, hash);
    // After the window the same edge acts: one cast.
    y.Step(30);
    Press(y, 0, down, sim::PlayerButton_Cast);
    y.Step(3);
    EXPECT_EQ(y.server.Stats().castsQueued, before.castsQueued + 1);
    EXPECT_EQ(y.server.Stats().echoEdges, before.echoEdges + 2);
}

// --- the client: mechanism copies, prediction at mechanisms, holding ([mech-1] card 10) ------------------------

namespace {
    /// A server and predicting bots (net::Client) on impaired loopbacks, one manual clock (EntityTests' Arena with the
    /// yard's settings): a pass is one tick of server time; each client runs the ticks its own clock gives it.
    struct YardArena {
        struct Bot {
            net::LoopbackTransport loop;
            std::unique_ptr<net::ImpairedTransport> link;
            std::unique_ptr<net::Client> client;
            std::unique_ptr<sim::Simulation> simulation;
            sim::PlayerInput look;             ///< what the bot sends every tick (buttons: levels)
            uint8_t pressOnce = 0;             ///< buttons held for the next tick only
            net::PeerId peer = 0;
        };

        double clock = 0.0;
        double dt = 1.0 / 60.0;
        net::Impairment impairment;
        net::LoopbackTransport serverLoop;
        net::ImpairedTransport serverLink;
        net::Server server;
        bool started = false;
        std::vector<std::unique_ptr<Bot>> bots;

        explicit YardArena(net::ServerSettings settings, net::Impairment im = {})
            : impairment(std::move(im)), serverLink(serverLoop, this->impairment, 31, [this] { return clock; }),
              server(std::move(settings), serverLink) {
            started = server.Start();
            dt = started ? static_cast<double>(server.Simulation().FixedTimeStep()) : 1.0 / 60.0;
        }

        Bot& AddBot(std::function<bool(uint32_t, const net::Event&)> drop = {}) {
            auto bot = std::make_unique<Bot>();
            bot->link = std::make_unique<net::ImpairedTransport>(bot->loop, impairment, 700 + bots.size(), [this] { return clock; });
            net::ClientSettings cs;
            cs.testDropEntityEvent = std::move(drop);
            bot->client = std::make_unique<net::Client>(cs, *bot->link);
            bot->peer = net::LoopbackTransport::Connect(serverLoop, bot->loop);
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
                sim::PlayerInput in{};
                if (bot.client->Predicting()) {
                    in = bot.look;
                    in.buttons = static_cast<uint8_t>(in.buttons | bot.pressOnce);
                    bot.pressOnce = 0;
                }
                bot.client->RunTick(in);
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

        bool Join(int maxPasses = 1200) {
            for (int i = 0; i < maxPasses; ++i) {
                bool all = true;
                for (const std::unique_ptr<Bot>& bot : bots) all = all && bot->client->Predicting() && bot->client->Synced();
                if (all) return true;
                Pass();
            }
            return false;
        }

        /// Teleports the bot's player to `feet` and waits until its prediction took the server's state and settled.
        void Place(Bot& bot, const glm::vec3& feet) {
            bot.look.moveX = bot.look.moveZ = 0;
            ASSERT_TRUE(server.TeleportPlayer(bot.client->Slot(), feet));
            Passes(90);
        }

        glm::vec3 Feet(const Bot& bot) { return server.GetPlayer(bot.client->Slot())->position; }
    };

    sim::RegionDesc ArenaYardRegion(bool yard) {
        sim::RegionDesc r = YardRegion(yard ? sim::RegionTemplateId::Playground : sim::RegionTemplateId::Empty);
        if (!yard) {
            r.playMinChunk = {-4, -4};
            r.playMaxChunk = {4, 4};
        }
        return r;
    }

    net::ServerSettings ArenaYardSettings(bool yard) {
        net::ServerSettings s = YardSettings(yard);
        s.session.region = ArenaYardRegion(yard);
        return s;
    }

    net::Impairment DelayEachWay(double seconds) {
        net::Impairment im;
        im.delaySeconds = seconds;
        return im;
    }

    /// A spot on the ground where the eye's look at `target` picks `entity` on the server's world now (no player
    /// there yet: a pure ray test), or nullopt.
    std::optional<glm::vec3> UseSpot(sim::Simulation& simulation, scene::Entity entity, const glm::dvec3& target) {
        voxel::World& world = simulation.World();
        for (const double r : {1.4, 1.8, 1.1})
            for (int k = 0; k < 16; ++k) {
                const double a = 6.283185307179586 * k / 16.0;
                const glm::dvec3 at = target + glm::dvec3(std::cos(a) * r, 0.0, std::sin(a) * r);
                const voxel::WorldRayHit ground = world.Raycast(glm::dvec3(at.x, target.y + 1.0, at.z), glm::vec3(0.0f, -1.0f, 0.0f), 6.0f);
                if (!ground.hit) continue;
                const glm::vec3 feet(static_cast<float>(at.x), static_cast<float>(ground.voxel.y + 1) * world.VoxelSize() + 0.02f,
                                     static_cast<float>(at.z));
                // The capsule's column is air.
                bool clear = true;
                for (float y = 0.2f; y < 1.8f && clear; y += 0.2f)
                    clear = world.GetVoxel(world.WorldToVoxel(glm::dvec3(feet) + glm::dvec3(0.0, y, 0.0))) == 0;
                if (!clear) continue;
                const sim::PlayerInput look = LookAt(feet, target);
                const glm::dvec3 eye = glm::dvec3(feet) + glm::dvec3(0.0, static_cast<double>(EyeHeight()), 0.0);
                sim::UseTarget t;
                if (sim::FindUseTarget(simulation, eye, sim::LookDirection(look.yaw, look.pitch), simulation.Tick(), t) && t.entity == entity)
                    return feet;
            }
        return std::nullopt;
    }

    /// The bot stands at the door's use spot and looks at its use box. False when there is no spot.
    bool AtTheDoor(YardArena& a, YardArena::Bot& bot, scene::Entity door) {
        const glm::dvec3 target = UseBoxCentre(a.server.Simulation(), door);
        const std::optional<glm::vec3> spot = UseSpot(a.server.Simulation(), door, target);
        if (!spot) return false;
        a.Place(bot, *spot);
        bot.look = LookAt(a.Feet(bot), target);
        a.Passes(10);
        return true;
    }

    /// A crate at rest on the flat ground with its centre at (x, z).
    uint32_t ArenaCrate(YardArena& a, double x, double z) {
        const double half = 0.375;
        const uint32_t netId = a.server.SpawnCrate(glm::dvec3(x - half, static_cast<double>(kYardGround) * kYardVoxel + 0.05, z - half));
        for (int i = 0; i < 600 && a.server.AwakeBodies() != 0; ++i) a.Pass();
        a.Passes(30);
        return netId;
    }

    float Ground() { return static_cast<float>(kYardGround) * kYardVoxel + 0.02f; }

    /// The bot's copy of `netId` (kNoEntity without one).
    scene::Entity CopyOn(YardArena::Bot& bot, uint32_t netId) { return bot.client->CopyOf(netId); }
}

TEST(Mechanisms, LateJoinerDerivesTheSamePosition) {
    YardArena a(ArenaYardSettings(true));
    ASSERT_TRUE(a.started);
    YardArena::Bot& user = a.AddBot();
    ASSERT_TRUE(a.Join());
    const scene::Entity door = FindMechanism(a.server.Simulation(), scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    const uint32_t doorId = NetIdOfEntity(a.server.Simulation(), door);
    ASSERT_TRUE(AtTheDoor(a, user, door));
    // An open, then a close that reverses it mid-swing: two segments.
    user.pressOnce = sim::PlayerButton_Use;
    a.Passes(16);
    user.pressOnce = sim::PlayerButton_Use;
    a.Passes(2);
    YardArena::Bot& late = a.AddBot();
    ASSERT_TRUE(a.Join());
    const scene::Mechanism* s = a.server.Simulation().Scene().TryGet<scene::Mechanism>(door);
    ASSERT_NE(s, nullptr);
    EXPECT_GE(s->track.count, 3u) << "the rest, the open and the close";
    for (YardArena::Bot* bot : {&user, &late}) {
        const scene::Entity copy = CopyOn(*bot, doorId);
        ASSERT_NE(copy, scene::kNoEntity);
        const scene::Mechanism* c = bot->simulation->Scene().TryGet<scene::Mechanism>(copy);
        ASSERT_NE(c, nullptr);
        EXPECT_EQ(c->track.Newest(), s->track.Newest());
        const uint32_t now = a.server.TickNumber();
        for (uint32_t t = now; t < now + 60; ++t) EXPECT_EQ(sim::PositionAt(*c, t), sim::PositionAt(*s, t)) << "tick " << t;
    }
    EXPECT_GE(user.client->Stats().mechanismMoves, 2u);
}

TEST(Mechanisms, NoCorrectionWalkingThroughAnOpeningGate) {
    YardArena a(ArenaYardSettings(true), DelayEachWay(0.05));   // 100 ms round trip
    ASSERT_TRUE(a.started);
    YardArena::Bot& user = a.AddBot();
    ASSERT_TRUE(a.Join());
    const scene::Entity door = FindMechanism(a.server.Simulation(), scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    ASSERT_TRUE(AtTheDoor(a, user, door));
    a.Passes(60);
    const uint64_t before = user.client->Prediction().corrections;
    // Use the door and walk into it while it opens.
    user.pressOnce = sim::PlayerButton_Use;
    a.Passes(2);
    user.look.pitch = 0;
    user.look.moveZ = 127;
    a.Passes(150);
    EXPECT_EQ(user.client->Prediction().corrections, before);
    EXPECT_EQ(user.client->Stats().mechanismLateEvents, 0u);
    EXPECT_EQ(user.client->LastUse().result, sim::UseResult::None);
    EXPECT_GE(user.client->Stats().mechanismMoves, 1u);
}

TEST(Mechanisms, CorrectionOnlyWhenTheEventIsLate) {
    YardArena a(ArenaYardSettings(true), DelayEachWay(0.2));    // 400 ms: the lead is clamped at 20 ticks
    ASSERT_TRUE(a.started);
    YardArena::Bot& user = a.AddBot();
    YardArena::Bot& away = a.AddBot();
    ASSERT_TRUE(a.Join(2400));
    const scene::Entity door = FindMechanism(a.server.Simulation(), scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    a.Place(away, glm::vec3(10.0f, Ground(), 10.0f));
    ASSERT_TRUE(AtTheDoor(a, user, door));
    a.Passes(90);
    const uint64_t awayBefore = away.client->Prediction().corrections;
    user.pressOnce = sim::PlayerButton_Use;
    a.Passes(2);
    user.look.pitch = 0;
    user.look.moveZ = 127;
    a.Passes(150);
    EXPECT_GE(user.client->Stats().mechanismLateEvents, 1u) << "a 400 ms round trip is longer than the lead";
    EXPECT_EQ(away.client->Prediction().corrections, awayBefore);
}

TEST(Mechanisms, EntityCheckCoversTheSegment) {
    YardArena a(ArenaYardSettings(true));
    ASSERT_TRUE(a.started);
    YardArena::Bot& user = a.AddBot();
    bool dropped = false;
    YardArena::Bot& faulty = a.AddBot([&dropped](uint32_t, const net::Event& e) {
        if (dropped || !std::holds_alternative<net::MechanismMove>(e)) return false;
        dropped = true;
        return true;
    });
    ASSERT_TRUE(a.Join());
    const scene::Entity door = FindMechanism(a.server.Simulation(), scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    const uint32_t doorId = NetIdOfEntity(a.server.Simulation(), door);
    ASSERT_TRUE(AtTheDoor(a, user, door));
    user.pressOnce = sim::PlayerButton_Use;
    for (int i = 0; i < 1200 && faulty.client->Stats().mechanismsRepaired == 0; ++i) a.Pass();
    EXPECT_TRUE(dropped);
    EXPECT_GE(faulty.client->Stats().entityMismatches, 1u);
    EXPECT_EQ(faulty.client->Stats().mechanismsRepaired, 1u);
    a.Passes(120);
    const scene::Entity copy = CopyOn(faulty, doorId);
    ASSERT_NE(copy, scene::kNoEntity);
    const scene::Mechanism* c = faulty.simulation->Scene().TryGet<scene::Mechanism>(copy);
    const scene::Mechanism* s = a.server.Simulation().Scene().TryGet<scene::Mechanism>(door);
    ASSERT_NE(c, nullptr);
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(c->track.Newest(), s->track.Newest()) << "the repaired copy has the server's segment";
}

TEST(Hold, PredictedPickupIsConfirmed) {
    YardArena a(ArenaYardSettings(false), DelayEachWay(0.05));
    ASSERT_TRUE(a.started);
    YardArena::Bot& bot = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Place(bot, glm::vec3(0.0f, Ground(), 0.0f));
    const uint32_t crate = ArenaCrate(a, 0.0, -2.0);
    ASSERT_NE(crate, 0u);
    const scene::Entity copy = CopyOn(bot, crate);
    ASSERT_NE(copy, scene::kNoEntity);
    bot.look = LookAt(a.Feet(bot), BodyCentre(*bot.simulation, copy));
    a.Passes(10);
    const uint64_t corrections = bot.client->Prediction().corrections;
    // The Use press: held on the client from its own tick, before the server answered.
    bot.pressOnce = sim::PlayerButton_Use;
    a.Pass();
    EXPECT_EQ(bot.client->HeldNetId(), crate);
    EXPECT_TRUE(bot.client->HoldPending());
    EXPECT_NE(bot.simulation->Scene().TryGet<scene::Held>(copy), nullptr);
    for (int i = 0; i < 60 && bot.client->HoldPending(); ++i) a.Pass();
    EXPECT_FALSE(bot.client->HoldPending());
    EXPECT_EQ(bot.client->HeldNetId(), crate);
    EXPECT_EQ(bot.client->Stats().holdsConfirmed, 1u);
    EXPECT_EQ(bot.client->Stats().holdRefused, 0u);
    // Walking with it: no correction, the copy stays kinematic.
    bot.look.moveX = 90;
    for (int i = 0; i < 120; ++i) {
        a.Pass();
        const scene::RigidBody* rigid = bot.simulation->Scene().TryGet<scene::RigidBody>(copy);
        ASSERT_NE(rigid, nullptr);
        EXPECT_EQ(rigid->motion, physics::MotionType::Kinematic);
    }
    EXPECT_EQ(bot.client->Prediction().corrections, corrections);
    // The drop: the copy follows the server's samples before and after the release (one motion: no restart).
    bot.look.moveX = 0;
    a.Passes(10);
    bot.pressOnce = sim::PlayerButton_Use;
    for (int i = 0; i < 60 && bot.client->HeldNetId() != 0; ++i) a.Pass();
    EXPECT_EQ(bot.client->HeldNetId(), 0u);
    EXPECT_EQ(bot.simulation->Scene().TryGet<scene::Held>(copy), nullptr);
    EXPECT_EQ(bot.client->Stats().holdReleases, 1u);
    a.Passes(6);
    EXPECT_TRUE(bot.client->Bodies().HasSamples(crate));
    const scene::RigidBody* rigid = bot.simulation->Scene().TryGet<scene::RigidBody>(copy);
    ASSERT_NE(rigid, nullptr);
    EXPECT_EQ(rigid->motion, physics::MotionType::Kinematic);
}

TEST(Hold, RefusedPickupIsUndone) {
    YardArena a(ArenaYardSettings(false), DelayEachWay(0.05));
    ASSERT_TRUE(a.started);
    YardArena::Bot& stander = a.AddBot();
    YardArena::Bot& grabber = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Place(grabber, glm::vec3(0.0f, Ground(), 0.0f));
    a.Place(stander, glm::vec3(4.0f, Ground(), 0.0f));
    const uint32_t crate = ArenaCrate(a, 0.0, -2.0);
    ASSERT_NE(crate, 0u);
    // The stander on the crate: the server refuses the grab (Busy); the grabber's client cannot know.
    a.Place(stander, glm::vec3(0.0f, Ground() + 0.8f, -2.0f));
    const scene::Entity copy = CopyOn(grabber, crate);
    ASSERT_NE(copy, scene::kNoEntity);
    const glm::vec3 restAt = grabber.simulation->Scene().TryGet<scene::Transform>(copy)->current.position;
    grabber.look = LookAt(a.Feet(grabber), BodyCentre(*grabber.simulation, copy));
    a.Passes(10);
    const uint32_t castsBefore = a.server.Stats().castsQueued;
    grabber.pressOnce = sim::PlayerButton_Use;
    a.Pass();
    ASSERT_TRUE(grabber.client->HoldPending()) << "the client predicted the pick-up";
    // A Cast press made and released while it is pending: latched, never sent (the grab failed).
    grabber.pressOnce = sim::PlayerButton_Cast;
    a.Pass();
    for (int i = 0; i < 60 && grabber.client->HoldPending(); ++i) a.Pass();
    a.Passes(20);
    EXPECT_FALSE(grabber.client->HoldPending());
    EXPECT_EQ(grabber.client->HeldNetId(), 0u);
    EXPECT_EQ(grabber.client->Stats().holdRefused, 1u);
    EXPECT_EQ(grabber.client->LastUse().result, sim::UseResult::Busy);
    EXPECT_EQ(grabber.simulation->Scene().TryGet<scene::Held>(copy), nullptr);
    EXPECT_LT(glm::distance(grabber.simulation->Scene().TryGet<scene::Transform>(copy)->current.position, restAt), 1.0e-4f);
    EXPECT_EQ(a.server.Stats().castsQueued, castsBefore) << "the latched press never reached the server";
}

TEST(Hold, CopiesFollowTheServersDragWithoutSnaps) {
    YardArena a(ArenaYardSettings(false), DelayEachWay(0.03));
    ASSERT_TRUE(a.started);
    YardArena::Bot& holder = a.AddBot();
    YardArena::Bot& watcher = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Place(holder, glm::vec3(0.0f, Ground(), 0.0f));
    a.Place(watcher, glm::vec3(6.0f, Ground(), 3.0f));
    const uint32_t crate = ArenaCrate(a, 0.0, -2.0);
    const scene::Entity mine = CopyOn(holder, crate);
    ASSERT_NE(mine, scene::kNoEntity);
    holder.look = LookAt(a.Feet(holder), BodyCentre(*holder.simulation, mine));
    a.Passes(10);
    holder.pressOnce = sim::PlayerButton_Use;
    a.Pass();
    for (int i = 0; i < 60 && holder.client->HoldPending(); ++i) a.Pass();
    ASSERT_EQ(holder.client->HeldNetId(), crate);
    a.Passes(60);
    const scene::Entity seen = CopyOn(watcher, crate);
    ASSERT_NE(seen, scene::kNoEntity);
    ASSERT_NE(watcher.simulation->Scene().TryGet<scene::Held>(seen), nullptr);
    const scene::Entity server = EntityOfNetId(a.server.Simulation(), crate);
    ASSERT_NE(server, scene::kNoEntity);

    // The largest change of a copy's motion in one pass: a snap shows as a jump of it.
    struct Motion {
        glm::vec3 last{0.0f}, lastStep{0.0f};
        bool any = false, anyStep = false;
        float jump = 0.0f;
        void Add(const glm::vec3& now) {
            if (any) {
                const glm::vec3 step = now - last;
                if (anyStep) jump = std::max(jump, glm::distance(step, lastStep));
                anyStep = true;
                lastStep = step;
            }
            any = true;
            last = now;
        }
    };
    const auto at = [](sim::Simulation& sim, scene::Entity e) { return sim.Scene().TryGet<scene::Transform>(e)->current.position; };
    Motion own, other;
    // Walking at full speed for 1 s: the watcher's copy moves with the server's samples, the holder's own picture
    // stays near the server's body (the client runs ahead of the server by its lead).
    holder.look.moveX = 127;
    const glm::vec3 seenFrom = at(*watcher.simulation, seen);
    float ownWorst = 0.0f;
    for (int i = 0; i < 60; ++i) {
        a.Pass();
        own.Add(at(*holder.simulation, mine));
        other.Add(at(*watcher.simulation, seen));
        ownWorst = std::max(ownWorst, glm::distance(at(*holder.simulation, mine), at(a.server.Simulation(), server)));
    }
    const float moved = glm::distance(at(*watcher.simulation, seen), seenFrom);
    // Standing still for 1 s: the picture settles on the server's pose.
    holder.look.moveX = 0;
    a.Passes(60);
    const float settled = glm::distance(at(*holder.simulation, mine), at(a.server.Simulation(), server));
    // The drop while walking: neither copy jumps when the release is applied.
    holder.look.moveX = 127;
    a.Passes(10);
    own.any = own.anyStep = false;
    other.any = other.anyStep = false;
    holder.pressOnce = sim::PlayerButton_Use;
    for (int i = 0; i < 60; ++i) {
        a.Pass();
        own.Add(at(*holder.simulation, mine));
        other.Add(at(*watcher.simulation, seen));
    }
    std::printf("[ drag copies ] watcher's copy moved %.2f m in 1 s; own picture up to %.2f m from the server's body while "
                "walking, %.3f m after 1 s still; largest change of the motion in a pass: own %.3f m, watcher %.3f m\n",
                moved, ownWorst, settled, own.jump, other.jump);
    EXPECT_GT(moved, 2.0f);
    EXPECT_LT(ownWorst, 1.0f);
    EXPECT_LT(settled, 0.1f);
    EXPECT_LT(own.jump, 0.1f);
    EXPECT_LT(other.jump, 0.1f);
    EXPECT_EQ(watcher.simulation->Scene().TryGet<scene::Held>(seen), nullptr);
    EXPECT_EQ(holder.client->HeldNetId(), 0u);
}

TEST(Hold, TheOwnPictureCollidesWithAPillarOnATurn) {
    YardArena a(ArenaYardSettings(false), DelayEachWay(0.03));
    ASSERT_TRUE(a.started);
    YardArena::Bot& holder = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Place(holder, glm::vec3(0.0f, Ground(), 0.0f));
    const uint32_t crate = ArenaCrate(a, 0.0, -2.0);
    const scene::Entity mine = CopyOn(holder, crate);
    ASSERT_NE(mine, scene::kNoEntity);
    holder.look = LookAt(a.Feet(holder), BodyCentre(*holder.simulation, mine));
    a.Passes(10);
    holder.pressOnce = sim::PlayerButton_Use;
    a.Pass();
    for (int i = 0; i < 60 && holder.client->HoldPending(); ++i) a.Pass();
    ASSERT_EQ(holder.client->HeldNetId(), crate);
    a.Passes(60);

    // A stone pillar (0.5 m square, 3 m high) on the chord between the hold point ahead (-z) and the one to the right
    // (+x). The look's sweep misses it at both yaws, so only the collision keeps the crate out of it.
    const glm::ivec3 pillarMin(4, kYardGround, -8), pillarMax(8, kYardGround + 24, -4);
    ASSERT_NE(a.server.ApplyOp(sim::WorldOp::Box(pillarMin, pillarMax, YardIds().stone)), 0u);
    a.Passes(60);
    const glm::vec3 lo = glm::vec3(pillarMin) * kYardVoxel, hi = glm::vec3(pillarMax) * kYardVoxel;
    // The deepest point of the crate's box inside the pillar (a grid of 9^3 points over the box).
    const auto depth = [&](sim::Simulation& sim, scene::Entity e) {
        const physics::BodyState s = sim.Physics().GetState(sim.Scene().TryGet<scene::RigidBody>(e)->body);
        const glm::vec3 size = glm::vec3(sim.Scene().TryGet<scene::VoxelBody>(e)->model->Volume().Size()) * kYardVoxel;
        float deepest = 0.0f;
        for (int i = 0; i <= 8; ++i)
            for (int j = 0; j <= 8; ++j)
                for (int k = 0; k <= 8; ++k) {
                    const glm::vec3 p = s.position + s.rotation * (size * glm::vec3(i, j, k) / 8.0f);
                    float d = 1.0e9f;
                    for (int axis = 0; axis < 3; ++axis) d = std::min(d, std::min(p[axis] - lo[axis], hi[axis] - p[axis]));
                    deepest = std::max(deepest, d);
                }
        return deepest;
    };
    const scene::Entity server = EntityOfNetId(a.server.Simulation(), crate);
    ASSERT_NE(server, scene::kNoEntity);
    ASSERT_EQ(depth(*holder.simulation, mine), 0.0f);

    // A quarter turn to the right in 1/6 s, then held there for 1.5 s.
    const uint16_t from = holder.look.yaw;
    float own = 0.0f, onServer = 0.0f;
    for (int i = 0; i < 100; ++i) {
        if (i < 10) holder.look.yaw = static_cast<uint16_t>(from - 16384 * (i + 1) / 10);
        a.Pass();
        own = std::max(own, depth(*holder.simulation, mine));
        onServer = std::max(onServer, depth(a.server.Simulation(), server));
    }
    std::printf("[ drag pillar ] deepest overlap with the pillar: own picture %.3f m, server body %.3f m\n", own, onServer);
    EXPECT_EQ(holder.client->HeldNetId(), crate) << "the hold point is less than 2.5 m away";
    // Jolt's contacts let a body pressed by the capped spring sink a few cm: the server's body is the measure.
    EXPECT_LT(onServer, 0.08f);
    EXPECT_LT(own, 0.08f) << "the holder's own picture went into the pillar";
}

TEST(Hold, LateJoinerSeesTheHold) {
    YardArena a(ArenaYardSettings(false));
    ASSERT_TRUE(a.started);
    YardArena::Bot& holder = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Place(holder, glm::vec3(0.0f, Ground(), 0.0f));
    const uint32_t crate = ArenaCrate(a, 0.0, -2.0);
    const scene::Entity mine = CopyOn(holder, crate);
    ASSERT_NE(mine, scene::kNoEntity);
    holder.look = LookAt(a.Feet(holder), BodyCentre(*holder.simulation, mine));
    a.Passes(10);
    holder.pressOnce = sim::PlayerButton_Use;
    a.Pass();
    for (int i = 0; i < 60 && holder.client->HoldPending(); ++i) a.Pass();
    ASSERT_EQ(holder.client->HeldNetId(), crate);
    YardArena::Bot& late = a.AddBot();
    ASSERT_TRUE(a.Join());
    const scene::Entity seen = CopyOn(late, crate);
    ASSERT_NE(seen, scene::kNoEntity);
    const scene::Held* h = late.simulation->Scene().TryGet<scene::Held>(seen);
    const scene::Held* s = a.server.Simulation().Scene().TryGet<scene::Held>(EntityOfNetId(a.server.Simulation(), crate));
    ASSERT_NE(h, nullptr);
    ASSERT_NE(s, nullptr);
    EXPECT_EQ(h->holder, s->holder);
    EXPECT_EQ(h->relYaw, s->relYaw);
    for (const net::EntityInfo& e : late.client->Entities())
        if (e.netId == crate) EXPECT_FALSE(e.resting);
    holder.pressOnce = sim::PlayerButton_Use;
    for (int i = 0; i < 600 && late.simulation->Scene().TryGet<scene::Held>(seen); ++i) a.Pass();
    EXPECT_EQ(late.simulation->Scene().TryGet<scene::Held>(seen), nullptr);
    bool rested = false;
    for (int i = 0; i < 600 && !rested; ++i) {
        a.Pass();
        for (const net::EntityInfo& e : late.client->Entities()) rested = rested || (e.netId == crate && e.resting);
    }
    EXPECT_TRUE(rested) << "after the drop the copy follows the server's samples to its rest";
}

TEST(Hold, EntityCheckCoversTheHold) {
    YardArena a(ArenaYardSettings(false));
    ASSERT_TRUE(a.started);
    YardArena::Bot& holder = a.AddBot();
    bool dropped = false;
    YardArena::Bot& faulty = a.AddBot([&dropped](uint32_t, const net::Event& e) {
        if (dropped || !std::holds_alternative<net::EntityHold>(e)) return false;
        dropped = true;
        return true;
    });
    ASSERT_TRUE(a.Join());
    a.Place(holder, glm::vec3(0.0f, Ground(), 0.0f));
    a.Place(faulty, glm::vec3(6.0f, Ground(), 3.0f));
    const uint32_t crate = ArenaCrate(a, 0.0, -2.0);
    const scene::Entity mine = CopyOn(holder, crate);
    ASSERT_NE(mine, scene::kNoEntity);
    holder.look = LookAt(a.Feet(holder), BodyCentre(*holder.simulation, mine));
    a.Passes(10);
    holder.pressOnce = sim::PlayerButton_Use;
    const auto heldThere = [&] {
        const scene::Entity e = CopyOn(faulty, crate);
        return e != scene::kNoEntity && faulty.simulation->Scene().TryGet<scene::Held>(e) != nullptr;
    };
    for (int i = 0; i < 1500 && !heldThere(); ++i) a.Pass();
    EXPECT_TRUE(dropped);
    const scene::Entity seen = CopyOn(faulty, crate);
    ASSERT_NE(seen, scene::kNoEntity);
    EXPECT_NE(faulty.simulation->Scene().TryGet<scene::Held>(seen), nullptr) << "the model answer re-made it held";
    EXPECT_GE(faulty.client->Stats().entityMismatches, 1u);
}

TEST(Mechanisms, DentedDoorKeepsItsLayerOnEverySide) {
    YardArena a(ArenaYardSettings(true));
    ASSERT_TRUE(a.started);
    YardArena::Bot& user = a.AddBot();
    ASSERT_TRUE(a.Join());
    sim::Simulation& server = a.server.Simulation();
    const scene::Entity door = FindMechanism(server, scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    const uint32_t doorId = NetIdOfEntity(server, door);
    ASSERT_TRUE(AtTheDoor(a, user, door));
    const float vs = server.World().VoxelSize();
    const auto dent = [&](double radius, double up) {
        const glm::dvec3 centre = BodyCentre(server, door) + glm::dvec3(0.0, up, 0.0);
        ASSERT_TRUE(a.server.QueueCast(voxel::QuantizeSphere(centre / static_cast<double>(vs), radius / vs), voxel::QuantizePower(6.0f)));
    };
    const auto compare = [&](const char* when) {
        const scene::Mechanism* s = server.Scene().TryGet<scene::Mechanism>(door);
        const scene::Entity copy = CopyOn(user, doorId);
        ASSERT_NE(s, nullptr) << when << ": the door was freed (the dent was too strong)";
        ASSERT_NE(copy, scene::kNoEntity) << when;
        const scene::Mechanism* c = user.simulation->Scene().TryGet<scene::Mechanism>(copy);
        ASSERT_NE(c, nullptr) << when;
        EXPECT_EQ(c->modelOffset, s->modelOffset) << when;
        EXPECT_EQ(c->track.Newest(), s->track.Newest()) << when;
        const uint32_t now = a.server.TickNumber();
        for (uint32_t t = now; t < now + 120; ++t) {
            EXPECT_EQ(sim::MechanismLayer(*c, t), sim::MechanismLayer(*s, t)) << when << " tick " << t;
            EXPECT_EQ(sim::PositionAt(*c, t), sim::PositionAt(*s, t)) << when << " tick " << t;
        }
    };
    const uint32_t modelsBefore = user.client->Stats().models;
    // Mid-swing: the open is under way when the dent lands.
    user.pressOnce = sim::PlayerButton_Use;
    a.Passes(30);
    dent(0.3, 0.0);
    a.Passes(20);
    compare("mid-swing");
    std::printf("[ dent ] after 1: server models %u casts run %u, client models %u\n", a.server.Stats().objectModels,
                a.server.Stats().castsRun, user.client->Stats().models);
    // At rest.
    a.Passes(120);
    dent(0.3, 0.5);                                  // above the first dent
    a.Passes(20);
    compare("at rest");
    std::printf("[ dent ] after 2: server models %u casts run %u, client models %u\n", a.server.Stats().objectModels,
                a.server.Stats().castsRun, user.client->Stats().models);
    EXPECT_GE(user.client->Stats().models, modelsBefore + 2) << "both dents reached the client as models";
}

// [world-2b2] A holder that moves to another sim zone lets its body go in the zone it leaves (the drag's Pinned, or
// HolderGone at the move): the body stays there for the players of that zone, the holder's client drops its copy, and
// gets it again when it comes back. Holds are stepped only in the holder's zone (entity handles are per zone).
TEST(Hold, AHeldBodyStaysInItsZoneWhenTheHolderMovesAway) {
    net::ServerSettings settings = YardSettings(false);
    settings.session.region.playMinChunk = {-150, -150};
    settings.session.region.playMaxChunk = {150, 150};
    settings.session.serverWindowChunks = 64;
    settings.session.zoneWindowChunks = 56;
    YardServer y(settings);
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    YardPeer& q = y.Join();
    y.controls[1] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, p, 0, look);
    ASSERT_NE(crate, 0u);
    y.Step(10);
    ASSERT_EQ(p.Events<net::EntityHold>().size(), 1u);
    const auto has = [](const std::vector<net::EntityInfo>& list, uint32_t netId) {
        return std::any_of(list.begin(), list.end(), [netId](const net::EntityInfo& e) { return e.netId == netId; });
    };
    const float ground = static_cast<float>(kYardGround) * kYardVoxel + 0.02f;
    const auto waitFor = [&](const std::function<bool()>& done) {
        for (int i = 0; i < 2400 && !done(); ++i) y.Step();
        return done();
    };
    // p walks off 110 m east into a zone of its own: the crate falls in the spawn's zone and stays there.
    ASSERT_TRUE(y.server.TeleportPlayer(p.Slot(), glm::vec3(110.0f, ground, 0.0f)));
    ASSERT_TRUE(waitFor([&] { return y.server.ZoneCount() == 2 && y.server.ZoneOfSlot(p.Slot()) != y.server.ZoneOfSlot(q.Slot()); }));
    y.Step(60);
    EXPECT_TRUE(has(y.server.Entities(q.Slot()), crate));
    EXPECT_FALSE(has(y.server.Entities(p.Slot()), crate));
    const std::vector<net::EntityRelease> releases = p.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 1u);
    EXPECT_EQ(releases[0].netId, crate);
    // The teleport leaves the crate behind: the drag lets it go after 1 s (Pinned) before the move, else the move does.
    EXPECT_TRUE(releases[0].reason == static_cast<uint8_t>(sim::HoldEnd::Pinned) || releases[0].reason == static_cast<uint8_t>(sim::HoldEnd::HolderGone));
    const std::vector<net::EntityDespawn> gone = p.Events<net::EntityDespawn>();
    ASSERT_EQ(gone.size(), 1u);
    EXPECT_EQ(gone[0].netId, crate);
    EXPECT_TRUE(q.Events<net::EntityDespawn>().empty());   // the others keep it
    // p comes back: the zones merge and p's client gets the crate again.
    const size_t spawnsBefore = p.Events<net::EntitySpawn>().size();
    ASSERT_TRUE(y.server.TeleportPlayer(p.Slot(), glm::vec3(2.0f, ground, 3.0f)));
    ASSERT_TRUE(waitFor([&] { return y.server.ZoneCount() == 1; }));
    y.Step(10);
    const std::vector<net::EntitySpawn> spawns = p.Events<net::EntitySpawn>();
    ASSERT_EQ(spawns.size(), spawnsBefore + 1);
    EXPECT_EQ(spawns.back().netId, crate);
    EXPECT_TRUE(has(y.server.Entities(p.Slot()), crate));
    EXPECT_FALSE(y.server.Failed());
}

namespace {
    net::ServerSettings ZonedYardSettings() {
        net::ServerSettings settings = YardSettings(false);
        settings.session.region.playMinChunk = {-150, -150};
        settings.session.region.playMaxChunk = {150, 150};
        settings.session.serverWindowChunks = 64;
        settings.session.zoneWindowChunks = 56;
        return settings;
    }
}

// [world-2b2] A player's crates stay its own across a move between sim zones: the cap still removes the oldest, which
// lies in the zone the player left.
TEST(Hold, ACrateDroppedBeforeAMoveStaysItsOwnersCrate) {
    net::ServerSettings settings = ZonedYardSettings();
    settings.maxCratesPerPlayer = 1;
    YardServer y(settings);
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    YardPeer& q = y.Join();
    y.controls[1] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    const float ground = static_cast<float>(kYardGround) * kYardVoxel + 0.02f;
    const auto idsOf = [](const std::vector<net::EntityInfo>& list) {
        std::vector<uint32_t> ids;
        for (const net::EntityInfo& e : list) ids.push_back(e.netId);
        return ids;
    };
    ASSERT_TRUE(y.server.TeleportPlayer(p.Slot(), glm::vec3(3.0f, ground, 3.0f)));
    y.controls[0] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    y.Step(10);
    const std::vector<uint32_t> before = idsOf(y.server.Entities(q.Slot()));
    Press(y, 0, sim::PlayerInput{}, sim::PlayerButton_Crate);
    y.Step(30);
    std::vector<uint32_t> after = idsOf(y.server.Entities(q.Slot()));
    ASSERT_EQ(after.size(), before.size() + 1);
    const uint32_t first = after.back();
    // p walks off into a zone of its own and drops another crate there: the cap removes the first one.
    ASSERT_TRUE(y.server.TeleportPlayer(p.Slot(), glm::vec3(110.0f, ground, 0.0f)));
    for (int i = 0; i < 2400 && y.server.ZoneOfSlot(p.Slot()) == y.server.ZoneOfSlot(q.Slot()); ++i) y.Step();
    ASSERT_NE(y.server.ZoneOfSlot(p.Slot()), y.server.ZoneOfSlot(q.Slot()));
    y.Step(60);
    Press(y, 0, sim::PlayerInput{}, sim::PlayerButton_Crate);
    y.Step(30);
    after = idsOf(y.server.Entities(q.Slot()));
    EXPECT_EQ(std::count(after.begin(), after.end(), first), 0) << "the first crate is the cap's oldest";
    EXPECT_EQ(idsOf(y.server.Entities(p.Slot())).size(), 1u) << "the second crate, in p's zone";
}

// [world-2b2] A holder that moves into a loaded sim zone lets its body go (HolderGone) with the echo of an auto-drop:
// a Use edge its client made before it saw the release is consumed, never a grab in the new zone.
TEST(Hold, AUseEdgeRightAfterAMoveWithAHeldBodyIsAnEcho) {
    YardServer y(ZonedYardSettings());
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    YardPeer& q = y.Join();
    y.controls[1] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    const float ground = static_cast<float>(kYardGround) * kYardVoxel + 0.02f;
    // q first: a loaded zone 110 m east.
    ASSERT_TRUE(y.server.TeleportPlayer(q.Slot(), glm::vec3(110.0f, ground, 0.0f)));
    for (int i = 0; i < 2400 && y.server.ZoneCount() != 2; ++i) y.Step();
    for (int i = 0; i < 2400 && y.server.ZoneOfSlot(q.Slot()) == y.server.ZoneOfSlot(p.Slot()); ++i) y.Step();
    ASSERT_NE(y.server.ZoneOfSlot(q.Slot()), y.server.ZoneOfSlot(p.Slot()));
    y.Step(120);
    sim::PlayerInput look;
    const uint32_t crate = PickUpACrate(y, p, 0, look);
    ASSERT_NE(crate, 0u);
    y.Step(5);
    ASSERT_EQ(p.Events<net::EntityHold>().size(), 1u);
    // p beside q: q's zone holds that spot, so p moves in the same tick, holding the crate.
    ASSERT_TRUE(y.server.TeleportPlayer(p.Slot(), glm::vec3(112.0f, ground, 0.0f)));
    ASSERT_EQ(y.server.ZoneOfSlot(p.Slot()), y.server.ZoneOfSlot(q.Slot()));
    const uint32_t echoes = y.server.Stats().echoEdges;
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(10);
    EXPECT_EQ(y.server.Stats().echoEdges, echoes + 1) << "the edge is the release's echo";
    const std::vector<net::EntityRelease> releases = p.Events<net::EntityRelease>();
    ASSERT_EQ(releases.size(), 1u);
    EXPECT_EQ(releases[0].reason, static_cast<uint8_t>(sim::HoldEnd::HolderGone));
    EXPECT_EQ(p.Events<net::EntityHold>().size(), 1u) << "no grab in the new zone";
}

// --- [mech-2] session part: ropes on the wire and in a session --------------------------------------------------------

TEST(Ropes, WireSizes) {
    net::EntitySpawn spawn;
    spawn.netId = 9;
    spawn.kind = net::EntityKind::Rope;
    spawn.rope.anchorVoxel = {-30, 120, -1000};
    spawn.rope.loadNetId = 12;
    spawn.rope.attachQ = {48, 128, 48};
    spawn.rope.length = 1.25f;
    spawn.rope.flags = scene::RopeFlag_Cleat;
    spawn.rope.cut = true;
    spawn.rope.cutFraction = 30000;
    spawn.rope.cutTick = 777;
    EXPECT_EQ(Bytes(spawn).size(), 41u) << "6 B of spawn + 35 B of rope state ([mech-5] the holder byte)";
    net::Event back;
    ASSERT_TRUE(Decodes(Bytes(spawn), back));
    EXPECT_TRUE(std::get<net::EntitySpawn>(back) == spawn);
    const net::RopeCut cut{9, 801, 65535, static_cast<uint8_t>(sim::RopeCutCause::Released)};
    EXPECT_EQ(Bytes(cut).size(), 12u);
    ASSERT_TRUE(Decodes(Bytes(cut), back));
    EXPECT_EQ(std::get<net::RopeCut>(back), cut);
    EXPECT_EQ(static_cast<uint8_t>(net::EventKind::RopeCut), 44);
    EXPECT_EQ(static_cast<uint8_t>(net::EntityKind::Rope), 4);
    // Refused: a cause of 0 and 6, rope flags 16, a cut byte of 2, a holder on a load rope, one byte missing.
    for (const uint8_t cause : {uint8_t{0}, uint8_t{6}}) {
        net::RopeCut bad = cut;
        bad.cause = cause;
        EXPECT_FALSE(Decodes(Bytes(bad), back)) << int(cause);
    }
    const std::vector<uint8_t> bytes = Bytes(spawn);
    const size_t flagsAt = 6 + 12 + 4 + 6 + 4;
    std::vector<uint8_t> bad = bytes;
    bad[flagsAt] = 16;
    EXPECT_FALSE(Decodes(bad, back)) << "flags 16";
    bad = bytes;
    bad.back() = 3;
    EXPECT_FALSE(Decodes(bad, back)) << "a holder on a rope that is no tether";
    // [mech-5] A tether: its holder (slot + 1) travels; a tether needs a holder and a load and is no chain.
    net::EntitySpawn tether = spawn;
    tether.rope.flags = scene::RopeFlag_Tether;
    tether.rope.cut = false;
    tether.rope.cutFraction = 0;
    tether.rope.cutTick = 0;
    tether.rope.holder = 3;
    ASSERT_TRUE(Decodes(Bytes(tether), back));
    EXPECT_TRUE(std::get<net::EntitySpawn>(back) == tether);
    EXPECT_EQ(std::get<net::EntitySpawn>(back).rope.holder, 3);
    net::EntitySpawn badTether = tether;
    badTether.rope.holder = 0;
    EXPECT_FALSE(Decodes(Bytes(badTether), back)) << "a tether with no holder";
    badTether = tether;
    badTether.rope.loadNetId = 0;
    EXPECT_FALSE(Decodes(Bytes(badTether), back)) << "a tether with no load";
    net::EntitySpawn climb = spawn;
    climb.rope.flags = scene::RopeFlag_Climb;
    climb.rope.loadNetId = 0;
    ASSERT_TRUE(Decodes(Bytes(climb), back)) << "a fixed climbing rope has no load";
    EXPECT_TRUE(std::get<net::EntitySpawn>(back) == climb);
    climb.rope.length = net::kRopeMaxLength * 2.0f;
    EXPECT_FALSE(Decodes(Bytes(climb), back)) << "a rope over kRopeMaxLength";
    bad = bytes;
    bad[flagsAt + 1] = 2;
    EXPECT_FALSE(Decodes(bad, back)) << "cut 2";
    bad.assign(bytes.begin(), bytes.end() - 1);
    EXPECT_FALSE(Decodes(bad, back)) << "one byte missing";
}

namespace {
    /// The server's ropes in entity order: 0 the cage, 1 the chandelier, 2 the portcullis chain (the yard's order).
    std::vector<scene::Entity> ServerRopes(sim::Simulation& simulation) { return sim::RopesInOrder(simulation.Scene()); }

    /// The middle of a rope now.
    glm::dvec3 RopeMiddle(sim::Simulation& simulation, scene::Entity rope) {
        glm::dvec3 a, b;
        EXPECT_TRUE(sim::RopeEnds(simulation, rope, a, b));
        return (a + b) * 0.5;
    }

    /// A server cast of 0.3 m at `at` (it cuts the ropes its sphere reaches).
    void CastAt(net::Server& server, const glm::dvec3& at) {
        const double vs = static_cast<double>(server.Simulation().World().VoxelSize());
        EXPECT_TRUE(server.QueueCast(voxel::QuantizeSphere(at / vs, 0.3 / vs), voxel::QuantizePower(1.0f)));
    }

    /// The bot's rope whose anchor is `anchorVoxel` (kNoEntity when it has none).
    scene::Entity ClientRope(YardArena::Bot& bot, const glm::ivec3& anchorVoxel) {
        for (const auto [e, r] : bot.simulation->Scene().Registry().view<const scene::Rope>().each())
            if (r.anchorVoxel == anchorVoxel) return e;
        return scene::kNoEntity;
    }
}

TEST(Ropes, TheYardsRopesReachEveryClientAndACutFallsEverywhere) {
    YardArena a(ArenaYardSettings(true));
    ASSERT_TRUE(a.started);
    YardArena::Bot& bot = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Passes(30);
    sim::Simulation& server = a.server.Simulation();
    const std::vector<scene::Entity> ropes = ServerRopes(server);
    ASSERT_EQ(ropes.size(), 3u);
    EXPECT_EQ(a.server.Stats().ropes, 3u);
    EXPECT_EQ(bot.client->Stats().ropesSpawned, 3u);
    // Every client rope is linked to the copy of its server rope's load or mechanism.
    for (const scene::Entity rope : ropes) {
        const scene::Rope& s = server.Scene().Registry().get<scene::Rope>(rope);
        const scene::Entity c = ClientRope(bot, s.anchorVoxel);
        ASSERT_NE(c, scene::kNoEntity);
        const scene::Rope& r = bot.simulation->Scene().Registry().get<scene::Rope>(c);
        EXPECT_EQ(r.flags, s.flags);
        EXPECT_EQ(r.load, CopyOn(bot, NetIdOfEntity(server, s.load)));
        glm::dvec3 sa, sb, ca, cb;
        ASSERT_TRUE(sim::RopeEnds(server, rope, sa, sb));
        ASSERT_TRUE(sim::RopeEnds(*bot.simulation, c, ca, cb));
        EXPECT_LT(glm::distance(sa, ca), 1e-6);
        EXPECT_LT(glm::distance(sb, cb), 0.05) << "the load's copy is where the server's body is";
    }
    // The cage's rope cut by a cast's sphere: the RopeCut reaches the client, the cage falls on the server and its copy.
    const scene::Entity cageRope = ropes[0];
    const scene::Entity cage = server.Scene().Registry().get<scene::Rope>(cageRope).load;
    const uint32_t cageId = NetIdOfEntity(server, cage);
    const double cageY = BodyCentre(server, cage).y;
    CastAt(a.server, RopeMiddle(server, cageRope));
    a.Passes(120);
    EXPECT_TRUE(server.Scene().Registry().get<scene::Rope>(cageRope).cut);
    EXPECT_GE(a.server.Stats().ropeCuts, 1u);
    EXPECT_GE(bot.client->Stats().ropeCuts, 1u);
    const scene::Entity clientCageRope = ClientRope(bot, server.Scene().Registry().get<scene::Rope>(cageRope).anchorVoxel);
    ASSERT_NE(clientCageRope, scene::kNoEntity);
    EXPECT_TRUE(bot.simulation->Scene().Registry().get<scene::Rope>(clientCageRope).cut);
    EXPECT_LT(BodyCentre(server, cage).y, cageY - 0.5) << "the cage fell";
    const scene::Entity cageCopy = CopyOn(bot, cageId);
    ASSERT_NE(cageCopy, scene::kNoEntity);
    EXPECT_LT(BodyCentre(*bot.simulation, cageCopy).y, cageY - 0.5) << "and its copy with it";
    EXPECT_FALSE(server.Scene().Registry().get<scene::Rope>(ropes[1]).cut) << "the chandelier's rope is out of the sphere";
}

TEST(Ropes, ACutChainJamsTheGateOnEveryClient) {
    YardArena a(ArenaYardSettings(true), DelayEachWay(0.03));
    ASSERT_TRUE(a.started);
    YardArena::Bot& bot = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Passes(30);
    sim::Simulation& server = a.server.Simulation();
    const std::vector<scene::Entity> ropes = ServerRopes(server);
    ASSERT_EQ(ropes.size(), 3u);
    const scene::Entity chain = ropes[2];
    const scene::Entity gate = server.Scene().Registry().get<scene::Rope>(chain).load;
    ASSERT_NE(server.Scene().TryGet<scene::Mechanism>(gate), nullptr);
    const uint32_t gateId = NetIdOfEntity(server, gate);
    const uint32_t castTick = a.server.TickNumber();
    CastAt(a.server, RopeMiddle(server, chain));
    a.Passes(120);
    const scene::Mechanism& s = *server.Scene().TryGet<scene::Mechanism>(gate);
    EXPECT_NE(s.track.Newest().flags & scene::MechanismFlag_Jammed, 0);
    EXPECT_GE(s.track.Newest().startTick, castTick + sim::kMechanismLeadMin) << "the jam starts after the lead";
    const scene::Entity copy = CopyOn(bot, gateId);
    ASSERT_NE(copy, scene::kNoEntity);
    const scene::Mechanism* c = bot.simulation->Scene().TryGet<scene::Mechanism>(copy);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->track.Newest(), s.track.Newest()) << "the jam reached the client";
    EXPECT_GE(bot.client->Stats().ropeCuts, 1u);
}

TEST(Ropes, EOnACleatReleasesTheChandelier) {
    YardServer y(YardSettings(true));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.Step(5);
    const std::vector<scene::Entity> ropes = ServerRopes(y.Sim());
    ASSERT_EQ(ropes.size(), 3u);
    const scene::Entity lamp = ropes[1];
    const glm::ivec3 anchor = y.Sim().Scene().Registry().get<scene::Rope>(lamp).anchorVoxel;
    ASSERT_NE(y.Sim().Scene().Registry().get<scene::Rope>(lamp).flags & scene::RopeFlag_Cleat, 0);
    sim::PlayerInput look;
    ASSERT_TRUE(StandAt(y, p, 0, lamp, sim::RopeAnchorPoint(y.Sim().World(), anchor), look));
    const size_t before = p.Events<net::RopeCut>().size();
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(4);
    EXPECT_TRUE(y.Sim().Scene().Registry().get<scene::Rope>(lamp).cut);
    const std::vector<net::RopeCut> cuts = p.Events<net::RopeCut>();
    ASSERT_EQ(cuts.size(), before + 1);
    EXPECT_EQ(cuts.back().cause, static_cast<uint8_t>(sim::RopeCutCause::Released));
    EXPECT_EQ(cuts.back().fraction, 0u) << "released at the anchor end";
    EXPECT_EQ(LastSnapshot(p).useResult, sim::UseResult::None);
    // A second E: the rope is cut, no target any more.
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(4);
    EXPECT_EQ(p.Events<net::RopeCut>().size(), before + 1);
}

// A clear of an area (the dragon's reset here; the idle regeneration takes the same way) takes a rope whose anchor is in
// it and whose load hangs below it: the rope goes, and its load falls free, held by nothing.
TEST(Ropes, AClearedRopeLetsGoOfItsLoad) {
    YardArena a(ArenaYardSettings(true));
    ASSERT_TRUE(a.started);
    YardArena::Bot& bot = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Passes(30);
    sim::Simulation& server = a.server.Simulation();
    const std::vector<scene::Entity> ropes = ServerRopes(server);
    ASSERT_EQ(ropes.size(), 3u);
    const scene::Rope& cageRope = server.Scene().Registry().get<scene::Rope>(ropes[0]);
    const scene::Entity cage = cageRope.load;
    const double vs = static_cast<double>(server.World().VoxelSize());
    const glm::dvec3 anchor = (glm::dvec3(cageRope.anchorVoxel) + 0.5) * vs;
    const double cageY = BodyCentre(server, cage).y;
    ASSERT_LT(cageY, anchor.y - 1.0);

    // The arena in the air 15 m over the anchor and 5 m beside it: a player who falls from it lands below it, never on it.
    // The fight's box starts just under the anchor, so the cage is outside it.
    const float ground = static_cast<float>(kYardGround) * kYardVoxel;
    sim::BossArena arena;
    arena.centre = glm::vec3(anchor) + glm::vec3(5.0f, 15.0f, 0.0f);
    arena.ledgeFloor = arena.centre.y;
    arena.galleryFloor = static_cast<float>(anchor.y) - 0.3f;
    arena.perch = arena.centre + glm::vec3(14.0f, 4.5f, 0.0f);
    arena.gather = {arena.centre.x + 20.0f, ground, arena.centre.z};
    sim::BossRules rules;
    rules.lostTicks = 5;
    rules.leash = 1.0f;   // the player who falls is out of the fight at once
    a.server.PlaceDragon(arena, rules);
    // It stands on the arena for one tick (it wakes the dragon), then falls.
    const uint8_t slot = bot.client->Slot();
    for (int i = 0; i < 4000 && a.server.Dragon().fights == 0; ++i) {
        if (i % 10 == 0) a.server.TeleportPlayer(slot, arena.centre + glm::vec3(0.0f, 0.1f, 0.0f));
        a.Pass();
    }
    ASSERT_EQ(a.server.Dragon().fights, 1u);
    for (int i = 0; i < 600 && a.server.Dragon().losses == 0; ++i) a.Pass();
    ASSERT_EQ(a.server.Dragon().losses, 1u);
    a.Passes(10);
    EXPECT_EQ(server.Scene().TryGet<scene::Rope>(ropes[0]), nullptr) << "the cage's rope is cleared";
    ASSERT_TRUE(server.Scene().IsValid(cage)) << "the cage is outside the box";
    a.Passes(120);
    EXPECT_LT(BodyCentre(server, cage).y, cageY - 0.5) << "the cage fell: no constraint holds it";
    EXPECT_FALSE(a.server.Failed());
}

TEST(Ropes, ALateJoinerSeesTheCutRope) {
    YardArena a(ArenaYardSettings(true));
    ASSERT_TRUE(a.started);
    a.AddBot();
    ASSERT_TRUE(a.Join());
    sim::Simulation& server = a.server.Simulation();
    const std::vector<scene::Entity> ropes = ServerRopes(server);
    ASSERT_EQ(ropes.size(), 3u);
    CastAt(a.server, RopeMiddle(server, ropes[0]));
    a.Passes(30);
    ASSERT_TRUE(server.Scene().Registry().get<scene::Rope>(ropes[0]).cut);
    YardArena::Bot& late = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Passes(10);
    EXPECT_EQ(late.client->Stats().ropesSpawned, 3u);
    const scene::Rope& s = server.Scene().Registry().get<scene::Rope>(ropes[0]);
    const scene::Entity c = ClientRope(late, s.anchorVoxel);
    ASSERT_NE(c, scene::kNoEntity);
    const scene::Rope& r = late.simulation->Scene().Registry().get<scene::Rope>(c);
    EXPECT_TRUE(r.cut);
    EXPECT_NEAR(r.cutFraction, s.cutFraction, 1e-4f);
    EXPECT_EQ(r.cutTick, s.cutTick);
    const scene::Entity lamp = ClientRope(late, server.Scene().Registry().get<scene::Rope>(ropes[1]).anchorVoxel);
    ASSERT_NE(lamp, scene::kNoEntity);
    EXPECT_FALSE(late.simulation->Scene().Registry().get<scene::Rope>(lamp).cut);
}

// --- [mech-3] the siege kit in a session: the gatehouse kit, the winch, locked mechanisms ---------------------------

namespace {
    net::ServerSettings GatehouseSettings() {
        net::ServerSettings s = YardSettings(true);
        s.session.gatehouse = true;
        return s;
    }

    /// The world centre of a mechanism's body now.
    glm::dvec3 MechanismCentre(sim::Simulation& simulation, scene::Entity e) {
        const scene::Mechanism& m = *simulation.Scene().TryGet<scene::Mechanism>(e);
        const float vs = simulation.World().VoxelSize();
        const sim::MechanismPose pose = sim::PoseAt(m, sim::PositionAt(m, simulation.Tick()), vs);
        const glm::vec3 size(simulation.Scene().TryGet<scene::VoxelBody>(e)->model->Volume().Size());
        return pose.position + glm::dvec3(pose.rotation * ((0.5f * size - glm::vec3(m.modelOffset)) * vs));
    }
}

TEST(Mechanisms, TheGatehouseKitReachesEveryClient) {
    net::ServerSettings settings = ArenaYardSettings(true);
    settings.session.gatehouse = true;
    YardArena a(std::move(settings));
    ASSERT_TRUE(a.started);
    YardArena::Bot& bot = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Passes(30);
    sim::Simulation& server = a.server.Simulation();
    EXPECT_EQ(a.server.Stats().ropes, 6u) << "the yard's 3, the drawbridge's 2 chains and the climbing rope";
    EXPECT_EQ(bot.client->Stats().ropesSpawned, 6u);
    EXPECT_EQ(bot.simulation->Climbs().size(), 1u) << "[mech-5] the climbing rope gives every client its climb volume";
    EXPECT_EQ(bot.simulation->Climbs(), a.server.Simulation().Climbs());
    for (const scene::MechanismKind kind : {scene::MechanismKind::Drawbridge, scene::MechanismKind::Winch, scene::MechanismKind::Button}) {
        const scene::Entity e = FindMechanism(server, kind);
        ASSERT_NE(e, scene::kNoEntity) << int(kind);
        const scene::Entity copy = CopyOn(bot, NetIdOfEntity(server, e));
        ASSERT_NE(copy, scene::kNoEntity) << int(kind);
        const scene::Mechanism* c = bot.simulation->Scene().TryGet<scene::Mechanism>(copy);
        ASSERT_NE(c, nullptr);
        EXPECT_EQ(c->desc.kind, kind);
        EXPECT_EQ(c->track.Newest(), server.Scene().TryGet<scene::Mechanism>(e)->track.Newest());
    }
    // The drawbridge up (p = maxPos) stands against the wall, above the ground; down, it lies on it.
    const scene::Entity bridge = FindMechanism(server, scene::MechanismKind::Drawbridge);
    const scene::Mechanism& m = *server.Scene().TryGet<scene::Mechanism>(bridge);
    const float vs = server.World().VoxelSize();
    const glm::vec3 size(server.Scene().TryGet<scene::VoxelBody>(bridge)->model->Volume().Size());
    const auto centreAt = [&](int16_t p) {
        const sim::MechanismPose pose = sim::PoseAt(m, p, vs);
        return pose.position + glm::dvec3(pose.rotation * ((0.5f * size - glm::vec3(m.modelOffset)) * vs));
    };
    EXPECT_GT(centreAt(m.desc.maxPos).y, centreAt(m.desc.minPos).y + 1.0) << "it rises, not into the ditch";
    // Both chains cut: the bridge jams down on the server and on the client.
    std::vector<scene::Entity> chains;
    for (const scene::Entity rope : ServerRopes(server))
        if (server.Scene().Registry().get<scene::Rope>(rope).load == bridge) chains.push_back(rope);
    ASSERT_EQ(chains.size(), 2u);
    for (const scene::Entity chain : chains) {
        CastAt(a.server, RopeMiddle(server, chain));
        a.Passes(30);
    }
    a.Passes(60);
    EXPECT_TRUE(server.Scene().Registry().get<scene::Rope>(chains[0]).cut);
    EXPECT_TRUE(server.Scene().Registry().get<scene::Rope>(chains[1]).cut);
    EXPECT_NE(m.track.Newest().flags & scene::MechanismFlag_Jammed, 0);
    const scene::Mechanism* c = bot.simulation->Scene().TryGet<scene::Mechanism>(CopyOn(bot, NetIdOfEntity(server, bridge)));
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->track.Newest(), m.track.Newest()) << "the jam reached the client";
}

TEST(Mechanisms, HoldingEOnTheWinchRaisesTheDrawbridge) {
    YardServer y(GatehouseSettings());
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.Step(5);
    const scene::Entity winch = FindMechanism(y.Sim(), scene::MechanismKind::Winch);
    const scene::Entity bridge = FindMechanism(y.Sim(), scene::MechanismKind::Drawbridge);
    ASSERT_NE(winch, scene::kNoEntity);
    ASSERT_NE(bridge, scene::kNoEntity);
    const uint32_t bridgeId = NetIdOfEntity(y.Sim(), bridge);
    sim::PlayerInput look;
    ASSERT_TRUE(StandAt(y, p, 0, winch, UseBoxCentre(y.Sim(), winch), look));
    const scene::Mechanism& m = *y.Sim().Scene().TryGet<scene::Mechanism>(bridge);
    const glm::dvec3 down = MechanismCentre(y.Sim(), bridge);
    // E held for 3 s: the bridge is on its way up (9 s alone), and every move went out as a MechanismMove.
    y.controls[0] = [look] {
        sim::PlayerInput in = look;
        in.buttons = sim::PlayerButton_Use;
        return std::optional<sim::PlayerInput>(in);
    };
    y.Step(180);
    EXPECT_TRUE(sim::IsMoving(m, y.Sim().Tick()));
    EXPECT_EQ(sim::TargetAt(m, y.Sim().Tick()), m.desc.maxPos);
    // Let go: it stops where it is, after the release hysteresis and the lead.
    y.controls[0] = [look] { return std::optional<sim::PlayerInput>(look); };
    y.Step(60);
    const int16_t stopped = sim::PositionAt(m, y.Sim().Tick());
    EXPECT_FALSE(sim::IsMoving(m, y.Sim().Tick()));
    EXPECT_GT(stopped, m.desc.minPos);
    EXPECT_LT(stopped, m.desc.maxPos);
    EXPECT_GT(MechanismCentre(y.Sim(), bridge).y, down.y + 0.1);
    std::vector<net::MechanismMove> moves;
    for (const net::MechanismMove& move : p.Events<net::MechanismMove>())
        if (move.netId == bridgeId) moves.push_back(move);
    ASSERT_EQ(moves.size(), 2u) << "one raise, one stop";
    EXPECT_EQ(moves[0].segment.targetPos, m.desc.maxPos);
    EXPECT_EQ(moves[1].segment.startPos, moves[1].segment.targetPos);
    EXPECT_EQ(moves[1].segment, m.track.Newest());
}

TEST(Mechanisms, LockedMechanismsComeFromTheSessionFile) {
    net::ServerSettings settings = YardSettings(true);
    settings.session.lockedMechanisms = {0};
    YardServer y(std::move(settings));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.Step(5);
    const scene::Entity door = FindMechanism(y.Sim(), scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    const scene::Mechanism& m = *y.Sim().Scene().TryGet<scene::Mechanism>(door);
    EXPECT_NE(m.desc.flags & scene::MechanismDesc_Locked, 0) << "the yard's mechanism 0 is its door";
    sim::PlayerInput look;
    ASSERT_TRUE(StandAt(y, p, 0, door, UseBoxCentre(y.Sim(), door), look));
    const scene::MechanismSegment before = m.track.Newest();
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(4);
    EXPECT_EQ(LastSnapshot(p).useResult, sim::UseResult::Locked);
    EXPECT_EQ(m.track.Newest(), before);
}

// [mech-5] team_locks: the door is the defenders'; a player on no team (no fight here) is refused, as an attacker would be.
TEST(Mechanisms, TeamLocksComeFromTheSessionFile) {
    net::ServerSettings settings = YardSettings(true);
    settings.session.teamLocks = {{uint8_t{0}, sim::kSiegeDefenders}};
    YardServer y(std::move(settings));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.Step(5);
    const scene::Entity door = FindMechanism(y.Sim(), scene::MechanismKind::Door);
    ASSERT_NE(door, scene::kNoEntity);
    const scene::Mechanism& m = *y.Sim().Scene().TryGet<scene::Mechanism>(door);
    EXPECT_EQ(m.desc.ownerTeam, sim::kSiegeDefenders);
    EXPECT_EQ(m.desc.flags & scene::MechanismDesc_Locked, 0) << "a team lock is no Locked flag";
    sim::PlayerInput look;
    ASSERT_TRUE(StandAt(y, p, 0, door, UseBoxCentre(y.Sim(), door), look));
    const scene::MechanismSegment before = m.track.Newest();
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(4);
    EXPECT_EQ(LastSnapshot(p).useResult, sim::UseResult::Locked);
    EXPECT_EQ(m.track.Newest(), before);
}

// Building doors (mechanisms.md "Building doors"): the server builds the doors near its players once their chunks are
// loaded and replicates them as mechanisms; E opens one, and the peer gets its MechanismMove. A door outside the loaded
// window is never built.
TEST(BuildingDoors, TheServerBuildsTheDoorsNearItsPlayerAndEOpensOne) {
    YardServer y(YardSettings(false));
    ASSERT_TRUE(y.started);
    const float sill = static_cast<float>(kYardGround) * kYardVoxel;
    voxel::LandStructures plan;
    for (const float x : {3.0f, 40.0f}) {
        voxel::LandStructureSite site;
        site.kind = voxel::LandStructureKind::House;
        site.group = voxel::LandStructureGroup::Village;
        voxel::FortOpening o;
        o.at = {x, 0.0f};
        o.across = {0.0f, 1.0f};
        o.half = 0.625f;
        o.depth = 0.25f;
        o.sill = sill;
        o.head = sill + 2.25f;
        site.plan.openings.push_back(o);
        plan.sites.push_back(site);
    }
    y.server.SetBuildingDoors(sim::PlanBuildingDoors(plan, kYardVoxel, YardIds()));
    y.Step(20);
    EXPECT_NE(y.server.DoorLine().find("built 0,"), std::string::npos) << "no player: no door";

    YardPeer& p = y.Join();
    y.controls[0] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    y.Step(30);
    ASSERT_EQ(y.server.BuildingDoorsLive(p.Slot()), 1u);
    uint32_t door = 0;
    for (const net::EntitySpawn& s : p.Events<net::EntitySpawn>())
        if (s.kind == net::EntityKind::Mechanism && s.mechanism.desc.kind == scene::MechanismKind::Door) door = s.netId;
    ASSERT_NE(door, 0u) << "the door's spawn reached the peer";
    EXPECT_NE(y.server.DoorLine().find("built 1,"), std::string::npos) << y.server.DoorLine();

    const scene::Entity e = EntityOfNetId(y.Sim(), door);
    ASSERT_NE(e, scene::kNoEntity);
    sim::PlayerInput look;
    ASSERT_TRUE(StandAt(y, p, 0, e, glm::dvec3(3.0, static_cast<double>(sill) + 1.2, 0.0), look));
    Press(y, 0, look, sim::PlayerButton_Use);
    y.Step(60);
    bool moved = false;
    for (const net::MechanismMove& m : p.Events<net::MechanismMove>()) moved = moved || m.netId == door;
    EXPECT_TRUE(moved) << "the door's MechanismMove reached the peer";
    const scene::Mechanism* m = y.Sim().Scene().TryGet<scene::Mechanism>(e);
    ASSERT_NE(m, nullptr);
    EXPECT_EQ(std::abs(sim::PositionAt(*m, y.Sim().Tick())), 1024);
    EXPECT_EQ(y.server.BuildingDoorsLive(p.Slot()), 1u) << "the door 40 m east lies outside the loaded window";
    EXPECT_FALSE(y.server.Failed());
}

// [trap-1] Traps (traps.md "Fairness in a session"): a swinging log of the door plan over a standing player. The server
// builds it and replicates it as a Blade-kind mechanism, sends each strike's Shove zone ahead of its start, and every
// strike's damage goes through DealDamage with the cause Trap (a sandbox with pve); the push carries the player off the
// log's line, and no strike kills from full health.
TEST(Traps, TheServerSwingsALogAndItsDamageGoesThroughDealDamage) {
    net::ServerSettings settings = YardSettings(false);
    settings.session.fight.pve = true;
    YardServer y(std::move(settings));
    ASSERT_TRUE(y.started);
    YardPeer& p = y.Join();
    y.controls[0] = [] { return std::optional<sim::PlayerInput>(sim::PlayerInput{}); };
    y.Step(30);
    const glm::vec3 feet = y.Feet(p);
    voxel::LandStructures plan;
    voxel::LandStructureSite site;
    site.kind = voxel::LandStructureKind::GoblinDungeon;
    site.group = voxel::LandStructureGroup::Dungeon;
    // The mine's log hangs 44 m along +u from the site's place and its floor 8 m under the site's: over the feet, on voxel
    // edges.
    const glm::vec2 over = glm::floor(glm::vec2(feet.x, feet.z) / kYardVoxel + 0.5f) * kYardVoxel;
    site.at = over - glm::vec2(44.0f, 0.0f);
    site.ground = static_cast<float>(kYardGround) * kYardVoxel + 8.0f;
    plan.sites.push_back(site);
    std::vector<sim::BuildingDoor> doors = sim::PlanBuildingDoors(plan, kYardVoxel, YardIds());
    ASSERT_EQ(doors.size(), 1u);
    ASSERT_EQ(doors[0].trap, sim::TrapKind::Blade);
    y.server.SetBuildingDoors(std::move(doors));
    y.Step(400);

    bool spawned = false;
    for (const net::EntitySpawn& s : p.Events<net::EntitySpawn>())
        spawned = spawned || (s.kind == net::EntityKind::Mechanism && s.mechanism.desc.kind == scene::MechanismKind::Blade);
    EXPECT_TRUE(spawned) << "the log's spawn reached the peer";
    int shoves = 0;
    for (const net::ZoneStartEvent& z : p.Events<net::ZoneStartEvent>()) shoves += z.zone.kind == sim::ZoneKind::Shove ? 1 : 0;
    EXPECT_GE(shoves, 1) << "the strike's Shove zone reached the peer";
    const net::ServerStats& stats = y.server.Stats();
    EXPECT_GE(stats.trapHits, 1u) << y.server.TrapLine();
    EXPECT_EQ(stats.trapDamage, stats.trapHits * static_cast<uint32_t>(sim::kBladeDamage)) << "every strike through DealDamage";
    EXPECT_GT(y.server.Fighter(p.Slot()).health, 0);
    EXPECT_EQ(stats.deaths, 0u);
    const glm::vec3 after = y.Feet(p);
    EXPECT_GT(std::abs(after.x - feet.x), 0.75f) << "the log's push carried the feet along the tunnel";
    EXPECT_NE(y.server.TrapLine().find("1 blades"), std::string::npos) << y.server.TrapLine();
    std::printf("%s\n", y.server.TrapLine().c_str());
    EXPECT_FALSE(y.server.Failed());
}

// [trap-1] The wire carries the trap kinds and the cause (protocol 34).
TEST(Traps, TheWireCarriesTheTrapKindsAndTheCause) {
    net::KillNotice k;
    k.tick = 77;
    k.victim = 1;
    k.cause = sim::DamageCause::Trap;
    net::KillNotice back;
    ASSERT_TRUE(net::Decode(net::Encode(k), back));
    EXPECT_EQ(back.cause, sim::DamageCause::Trap);
    EXPECT_EQ(static_cast<uint8_t>(sim::DamageCause::Trap), 8);
    EXPECT_GE(net::kProtocolVersion, 34);   // the trap kinds and the cause came with 34
    EXPECT_EQ(static_cast<uint8_t>(scene::MechanismKind::Drop), 12);
    EXPECT_EQ(static_cast<uint8_t>(scene::MechanismKind::Blade), 16);
}

// --- riding ([phys-6], docs/design/interactions.md "Riding moving mechanisms") --------------------------------------

namespace {
    /// A door plan with one rideable slide on a cycle without waits: a pad of 3 x 0.25 x 3 m whose top starts 0.25 m over
    /// the ground with its middle at (x, z), `metres` along model axis `axis` and back, 2 m/s at its fastest.
    std::vector<sim::BuildingDoor> ShuttlePlan(float x, float z, uint8_t axis, float metres) {
        const voxel::WorldMaterials ids = YardIds();
        const glm::ivec3 size{24, 2, 24};
        voxel::VoxelVolume volume(size);
        volume.FillBox(glm::ivec3(0), size, ids.planks);
        sim::BuildingDoor d;
        d.key = sim::kLiftKeyBase;
        d.trap = sim::TrapKind::Lift;
        d.middle = glm::dvec3(x, static_cast<double>(kYardGround) * kYardVoxel, z);
        d.leaf.model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, "shuttle");
        d.leaf.spawnVoxel = glm::ivec3(static_cast<int>(std::lround(x / kYardVoxel)) - 12, kYardGround, static_cast<int>(std::lround(z / kYardVoxel)) - 12);
        scene::MechanismDesc& m = d.leaf.desc;
        m.kind = scene::MechanismKind::Portcullis;
        m.flags = scene::MechanismDesc_Warded | scene::MechanismDesc_Rideable;
        m.axis = axis;
        m.maxPos = static_cast<int16_t>(std::lround(metres / kYardVoxel * 16.0f));
        m.openTicks = m.closeTicks = static_cast<uint16_t>((m.maxPos * 90 + sim::kRideMaxSpeedQ - 1) / sim::kRideMaxSpeedQ);
        m.useBox = m.blockBox = m.hingeBox = {glm::ivec3(0), size};
        m.pushAxis = 4;
        d.outTicks = static_cast<uint16_t>(m.openTicks + 20);
        d.periodTicks = static_cast<uint16_t>(2 * d.outTicks);
        std::vector<sim::BuildingDoor> plan;
        plan.push_back(std::move(d));
        return plan;
    }

    /// A bot rides the shuttle for 20 s over `link`, then walks about on it (`walk`); its prediction keeps every tick.
    void RideTheShuttle(const net::Impairment& link, uint8_t axis, float metres, bool walk) {
        YardArena a(ArenaYardSettings(false), link);
        ASSERT_TRUE(a.started);
        YardArena::Bot& bot = a.AddBot();
        ASSERT_TRUE(a.Join());
        a.Place(bot, {6.0f, Ground(), 6.0f});
        a.server.SetBuildingDoors(ShuttlePlan(0.0f, 0.0f, axis, metres));
        a.Passes(60);
        const scene::Entity pad = FindMechanism(a.server.Simulation(), scene::MechanismKind::Portcullis);
        ASSERT_NE(pad, scene::kNoEntity);
        const auto travel = [&] {
            const scene::Mechanism* m = a.server.Simulation().Scene().TryGet<scene::Mechanism>(pad);
            return glm::vec3(sim::PoseAt(*m, sim::PositionAt(*m, a.server.TickNumber()), kYardVoxel).position) + glm::vec3(1.5f, 0.25f, 1.5f);
        };
        ASSERT_TRUE(a.server.TeleportPlayer(bot.client->Slot(), travel() + glm::vec3(0.0f, 0.05f, 0.0f)));
        a.Passes(120);
        const net::PredictionStats before = bot.client->Prediction();
        float low = 1.0e9f, high = -1.0e9f, off = 0.0f;
        for (int i = 0; i < 1200; ++i) {
            bot.look.moveX = walk ? static_cast<int8_t>(i % 80 < 20 ? 100 : i % 80 < 40 ? 0 : i % 80 < 60 ? -100 : 0) : int8_t{0};
            a.Pass();
            const glm::vec3 feet = a.Feet(bot), top = travel();
            const float along = axis == 2 ? feet.y : feet.x;
            low = std::min(low, along);
            high = std::max(high, along);
            off = std::max(off, std::abs(feet.y - top.y));
            if (!walk) off = std::max(off, glm::length(glm::vec2(feet.x - top.x, feet.z - top.z)) - 0.1f);
        }
        const net::PredictionStats& p = bot.client->Prediction();
        std::printf("Ride: %.1f m travelled each way, feet off the pad's top by at most %.3f m, %llu corrections, worst error %.4f m\n",
                    static_cast<double>(high - low), static_cast<double>(off), static_cast<unsigned long long>(p.corrections - before.corrections),
                    static_cast<double>(p.maxError));
        EXPECT_GT(high - low, metres - 0.3f);
        EXPECT_LT(off, 0.12f) << "the rider stays where it stands on the pad";
        EXPECT_GT(p.compared, before.compared + 400u);
        EXPECT_EQ(p.corrections, before.corrections);
        EXPECT_EQ(p.snaps, before.snaps);
        EXPECT_LT(p.lastError, 0.02f);
        EXPECT_EQ(bot.client->Stats().mechanismLateEvents, 0u);
        EXPECT_FALSE(a.server.Failed());
    }

    net::Impairment LossyRide() {
        net::Impairment im = DelayEachWay(0.04);
        im.loss = 0.05;
        im.jitterSeconds = 0.03;
        return im;
    }
}

TEST(Movement, RiderOnAMovingPlatformHasNoCorrection) {
    RideTheShuttle(DelayEachWay(0.04), 0, 6.0f, false);   // 80 ms round trip
    RideTheShuttle(LossyRide(), 0, 6.0f, false);
}

TEST(Movement, RiderOnALiftHasNoCorrection) { RideTheShuttle(LossyRide(), 2, 4.0f, false); }

// A link that gets 100 ms slower makes the clock jump: the extra ticks move the client's lift copy and its rider at once.
// The lift is drawn as many ticks behind and makes them up over half a second, as the rider's view does.
TEST(Mechanisms, AClockJumpMovesNoLiftAtOnce) {
    YardArena a(ArenaYardSettings(false), DelayEachWay(0.04));
    ASSERT_TRUE(a.started);
    YardArena::Bot& bot = a.AddBot();
    ASSERT_TRUE(a.Join());
    a.Place(bot, {6.0f, Ground(), 6.0f});
    a.server.SetBuildingDoors(ShuttlePlan(0.0f, 0.0f, 2, 4.0f));
    a.Passes(60);
    const scene::Entity pad = FindMechanism(*bot.simulation, scene::MechanismKind::Portcullis);
    ASSERT_NE(pad, scene::kNoEntity);
    const scene::Mechanism* m = a.server.Simulation().Scene().TryGet<scene::Mechanism>(FindMechanism(a.server.Simulation(), scene::MechanismKind::Portcullis));
    ASSERT_NE(m, nullptr);
    const auto travel = [&] { return glm::vec3(sim::PoseAt(*m, sim::PositionAt(*m, a.server.TickNumber()), kYardVoxel).position) + glm::vec3(1.5f, 0.25f, 1.5f); };
    ASSERT_TRUE(a.server.TeleportPlayer(bot.client->Slot(), travel() + glm::vec3(0.0f, 0.05f, 0.0f)));
    a.Passes(120);
    const auto drawn = [&] {
        bot.client->PoseMechanismsForView();
        return bot.simulation->Scene().Registry().get<scene::Transform>(pad).current.position.y;
    };
    // One tick of the lift's way at full speed.
    float step = 0.0f;
    float last = drawn();
    for (int i = 0; i < 300; ++i) {
        a.Pass();
        const float now = drawn();
        step = std::max(step, std::abs(now - last));
        last = now;
    }
    ASSERT_GT(step, 0.005f);
    const uint32_t jumps = bot.client->Prediction().clockJumps;
    bot.link->Settings().delaySeconds += 0.1;
    float worst = 0.0f, riderOff = 0.0f;
    for (int i = 0; i < 300; ++i) {
        a.Pass();
        const float now = drawn();
        worst = std::max(worst, std::abs(now - last));
        last = now;
        riderOff = std::max(riderOff, std::abs(bot.client->PlayerViewPosition().y - (now + 0.25f)));
    }
    std::printf("Lift: %u clock jump(s); a tick of its way %.3f m, the largest drawn step %.3f m, the rider's view off its pad %.3f m\n",
                bot.client->Prediction().clockJumps - jumps, static_cast<double>(step), static_cast<double>(worst), static_cast<double>(riderOff));
    EXPECT_GT(bot.client->Prediction().clockJumps, jumps) << "the slower link makes the clock jump";
    EXPECT_LT(worst, 1.5f * step);
    EXPECT_LT(riderOff, 0.12f);
}

TEST(Movement, WalkingOnAMovingPlatformHasNoCorrection) { RideTheShuttle(LossyRide(), 0, 6.0f, true); }

// A rideable slide travels with its flag; a hinge with the flag, a fast one and one that damage can dent are refused.
TEST(Mechanisms, TheRideableFlagTravelsAndIsChecked) {
    net::EntitySpawn spawn = MakeObjectSpawn(net::EntityKind::Mechanism);
    spawn.mechanism = MakeDoorState(1);
    scene::MechanismDesc& d = spawn.mechanism.desc;
    d.kind = scene::MechanismKind::Portcullis;
    d.flags = scene::MechanismDesc_Warded | scene::MechanismDesc_Rideable;
    d.anchorCount = 0;
    d.minPos = 0;
    d.maxPos = 448;
    d.openTicks = d.closeTicks = 158;
    net::Event back;
    ASSERT_TRUE(Decodes(Bytes(spawn), back));
    EXPECT_TRUE(std::get<net::EntitySpawn>(back) == spawn);
    d.openTicks = 100;
    EXPECT_FALSE(Decodes(Bytes(spawn), back)) << "too fast";
    d.openTicks = 158;
    d.flags = scene::MechanismDesc_Rideable;
    EXPECT_FALSE(Decodes(Bytes(spawn), back)) << "not warded";
    d.flags = scene::MechanismDesc_Warded | scene::MechanismDesc_Rideable;
    d.kind = scene::MechanismKind::Drawbridge;
    EXPECT_FALSE(Decodes(Bytes(spawn), back)) << "a hinge";
}

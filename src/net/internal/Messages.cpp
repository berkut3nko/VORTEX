module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <variant>
#include <vector>

module vortex.net;

import vortex.voxel;
import vortex.sim;

namespace vortex::net {

    const char* ToString(RefuseReason reason) {
        switch (reason) {
            case RefuseReason::Protocol: return "another protocol version";
            case RefuseReason::Build: return "another build (generator, material table or player rule)";
            case RefuseReason::Full: return "the session is full";
            case RefuseReason::Malformed: return "malformed message";
        }
        return "unknown reason";
    }

    const char* ToString(CastRejection rejection) {
        switch (rejection) {
            case CastRejection::None: return "none";
            case CastRejection::Cooldown: return "cooldown";
            case CastRejection::Missed: return "out of range";
            case CastRejection::Outside: return "outside the play area";
            case CastRejection::NoCharge: return "no charge";
            case CastRejection::Dead: return "dead";
            case CastRejection::NotAttuned: return "not attuned";
            case CastRejection::TooMuchConjured: return "too much matter";
            case CastRejection::TooManyZones: return "too many zones";
            case CastRejection::TooMuchFire: return "too much fire";
            case CastRejection::NearSpawn: return "near spawn";
            case CastRejection::NoMana: return "no mana";
            case CastRejection::TooSoon: return "too soon";
            case CastRejection::BadGesture: return "bad gesture";
            case CastRejection::Held: return "the castle is held";
        }
        return "unknown";
    }

    CastRejection RejectionOf(sim::SpellRefusal refusal) {
        switch (refusal) {
            case sim::SpellRefusal::None: return CastRejection::None;
            case sim::SpellRefusal::NotBuilt: return CastRejection::NotAttuned;
            case sim::SpellRefusal::TooSoon: return CastRejection::TooSoon;
            case sim::SpellRefusal::NotAttuned: return CastRejection::NotAttuned;
            case sim::SpellRefusal::Missed: return CastRejection::Missed;
            case sim::SpellRefusal::Outside: return CastRejection::Outside;
            case sim::SpellRefusal::TooMuchConjured: return CastRejection::TooMuchConjured;
            case sim::SpellRefusal::TooManyZones: return CastRejection::TooManyZones;
            case sim::SpellRefusal::NearSpawn: return CastRejection::NearSpawn;
            case sim::SpellRefusal::Rooted: return CastRejection::Missed;
            case sim::SpellRefusal::NoMana: return CastRejection::NoMana;
            case sim::SpellRefusal::BadGesture: return CastRejection::BadGesture;
            case sim::SpellRefusal::Held: return CastRejection::Held;
        }
        return CastRejection::Missed;
    }

    CastRejection RejectionOf(sim::ActionRefusal refusal) {
        switch (refusal) {
            case sim::ActionRefusal::None: return CastRejection::None;
            case sim::ActionRefusal::Cooldown: return CastRejection::Cooldown;
            case sim::ActionRefusal::Missed: return CastRejection::Missed;
            case sim::ActionRefusal::Outside: return CastRejection::Outside;
        }
        return CastRejection::Missed;
    }
    static_assert(static_cast<uint8_t>(sim::ActionRefusal::Cooldown) == static_cast<uint8_t>(CastRejection::Cooldown));
    static_assert(static_cast<uint8_t>(sim::ActionRefusal::Missed) == static_cast<uint8_t>(CastRejection::Missed));
    static_assert(static_cast<uint8_t>(sim::ActionRefusal::Outside) == static_cast<uint8_t>(CastRejection::Outside));

    namespace {
        constexpr uint32_t kMaxProbes = 256;

        bool Begin(ByteReader& in, MessageType type) { return in.U8() == static_cast<uint8_t>(type) && !in.Failed(); }
        bool End(const ByteReader& in) { return in.AtEnd(); }
        bool Finite(const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

        void WriteInput(ByteWriter& w, const sim::PlayerInput& in) {
            w.U8(static_cast<uint8_t>(in.moveX));
            w.U8(static_cast<uint8_t>(in.moveZ));
            w.U16(in.yaw);
            w.I16(in.pitch);
            w.U8(in.buttons);
            w.U8(in.spell);
        }

        sim::PlayerInput ReadInput(ByteReader& r) {
            sim::PlayerInput in;
            in.moveX = static_cast<int8_t>(r.U8());
            in.moveZ = static_cast<int8_t>(r.U8());
            in.yaw = r.U16();
            in.pitch = r.I16();
            in.buttons = r.U8();
            in.spell = r.U8();
            return in;
        }
    }

    glm::quat QuantizeRotation(const glm::quat& q) {
        glm::quat n = glm::normalize(q);
        if (!std::isfinite(n.x) || !std::isfinite(n.y) || !std::isfinite(n.z) || !std::isfinite(n.w)) n = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        auto c = [](float v) { return static_cast<float>(static_cast<int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f))) / 32767.0f; };
        return glm::normalize(glm::quat(c(n.w), c(n.x), c(n.y), c(n.z)));
    }

    std::vector<uint8_t> Encode(const Hello& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::Hello));
        w.U16(m.protocolVersion);
        w.U64(m.buildHash);
        return w.Take();
    }

    std::vector<uint8_t> Encode(const Refuse& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::Refuse));
        w.U8(static_cast<uint8_t>(m.reason));
        return w.Take();
    }

    std::vector<uint8_t> Encode(const Welcome& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::Welcome));
        w.U8(m.slot);
        w.U32(m.tick);
        WriteRegion(w, m.region);
        w.F64(m.spawn.x);
        w.F64(m.spawn.y);
        w.F64(m.spawn.z);
        WritePlayerTuning(w, m.player);
        w.F32(m.tickSeconds);
        w.F32(m.gravity.x);
        w.F32(m.gravity.y);
        w.F32(m.gravity.z);
        w.U32(m.joinOpSeq);
        w.U16(static_cast<uint16_t>(m.probes.size()));
        for (const ProbeHash& p : m.probes) {
            w.I32(p.chunk.x);
            w.I32(p.chunk.y);
            w.I32(p.chunk.z);
            w.U64(p.hash);
        }
        // [wp-7] the fight fields (7 B).
        w.U8(static_cast<uint8_t>(m.fight.mode));
        w.U8(m.fight.maxHealth);
        w.U8(m.fight.maxCharges);
        w.U16(m.fight.chargeTicks);
        w.U16(m.fight.respawnTicks);
        w.U8(m.zoneLeadTicks);
        return w.Take();
    }

    std::vector<uint8_t> Encode(const InputBatch& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::Inputs));
        w.U32(m.firstTick);
        w.U8(static_cast<uint8_t>(m.inputs.size()));
        for (const sim::PlayerInput& in : m.inputs) WriteInput(w, in);
        return w.Take();
    }

    std::vector<uint8_t> Encode(const Snapshot& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::Snapshot));
        w.U32(m.tick);
        w.U32(m.lastOpSeq);
        w.U32(m.ackInputTick);
        w.U32(m.marginTick);
        w.I16(m.inputMargin);
        w.U8(m.hasOwner ? 1 : 0);
        if (m.hasOwner) {
            const sim::PlayerState& o = m.owner;
            for (const float f : {o.position.x, o.position.y, o.position.z, o.velocity.x, o.velocity.y, o.velocity.z}) w.F32(f);
            w.U8(o.flags);
            w.U8(o.cooldownTicks);
            w.U8(o.lastButtons);
            w.U32(m.lastCastTick);
            w.U8(static_cast<uint8_t>(m.castRejected));
            const Snapshot::Fight& f = m.fight;
            for (const uint8_t b : {f.health, f.charges, f.chargeTicks, f.flags, f.respawnTicks, f.lifeSeq, f.hits, f.killSeq}) w.U8(b);
            w.U32(m.lastUseTick);
            w.U8(static_cast<uint8_t>(m.useResult));
            for (const int16_t p : o.push) w.I16(p);
            for (const uint8_t b : {o.status, o.slowQ, o.slowLeft, o.rootLeft, o.pinLeft, o.ccGuardLeft, o.dashLeft}) w.U8(b);
            w.U8(static_cast<uint8_t>(o.dashDir[0]));
            w.U8(static_cast<uint8_t>(o.dashDir[1]));
            w.U16(m.mana);
            w.U8(m.spellGap);
            w.U8(m.burnTicks);
            w.U8(o.spellCharge);
        }
        w.U8(static_cast<uint8_t>(std::min<size_t>(m.others.size(), 255)));
        for (size_t i = 0; i < std::min<size_t>(m.others.size(), 255); ++i) {
            const RemotePlayer& p = m.others[i];
            w.U8(p.slot);
            w.F32(p.position.x);
            w.F32(p.position.y);
            w.F32(p.position.z);
            w.U16(p.yaw);
            w.U8(p.flags);
            w.U8(p.fight);
            w.U8(static_cast<uint8_t>(p.holdPitch));
            w.U8(p.statusBits);
            w.U8(p.charge);
        }
        const size_t bodies = std::min<size_t>(m.bodies.size(), 255);
        w.U8(static_cast<uint8_t>(bodies));
        for (size_t i = 0; i < bodies; ++i) {
            const BodySample& b = m.bodies[i];
            w.U32(b.netId);
            w.F32(b.position.x);
            w.F32(b.position.y);
            w.F32(b.position.z);
            glm::quat q = glm::normalize(b.rotation);
            if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) q = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
            for (const float c : {q.x, q.y, q.z, q.w}) w.I16(static_cast<int16_t>(std::lround(std::clamp(c, -1.0f, 1.0f) * 32767.0f)));
            const glm::vec3 v = QuantizeVelocity(b.velocity) * kVelocityQuanta;
            for (int a = 0; a < 3; ++a) w.I16(static_cast<int16_t>(std::lround(v[a])));
            w.U8(b.flags);
        }
        return w.Take();
    }

    uint64_t MechanismTerm(const scene::MechanismSegment& newest, uint8_t flags, const glm::ivec3& modelOffset) {
        uint64_t h = voxel::HashMix64(0x4D454348u, newest.startTick);
        h = voxel::HashMix64(h, static_cast<uint64_t>(static_cast<uint16_t>(newest.startPos)) |
                                    static_cast<uint64_t>(static_cast<uint16_t>(newest.targetPos)) << 16 |
                                    static_cast<uint64_t>(newest.durationTicks) << 32 | static_cast<uint64_t>(newest.flags) << 48);
        h = voxel::HashMix64(h, flags);
        h = voxel::HashMix64(h, static_cast<uint64_t>(static_cast<uint32_t>(modelOffset.x)) |
                                    static_cast<uint64_t>(static_cast<uint32_t>(modelOffset.y)) << 32);
        return voxel::HashMix64(h, static_cast<uint32_t>(modelOffset.z));
    }

    uint64_t HeldTerm(uint8_t holder, uint16_t relYaw, uint32_t since) {
        const uint64_t h = voxel::HashMix64(0x484F4C44u, static_cast<uint64_t>(holder) | static_cast<uint64_t>(relYaw) << 8);
        return voxel::HashMix64(h, since);
    }

    std::vector<uint8_t> EncodeBatch(uint32_t firstOpSeq, uint32_t tick, uint32_t count, std::span<const uint8_t> eventBytes) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::EventBatch));
        w.U32(firstOpSeq);
        w.U32(tick);
        w.U16(static_cast<uint16_t>(count));
        w.Bytes(eventBytes);
        return w.Take();
    }

    std::vector<uint8_t> Encode(const EventBatch& m) {
        ByteWriter events;
        for (const Event& e : m.events) WriteEvent(events, e);
        return EncodeBatch(m.firstOpSeq, m.tick, static_cast<uint32_t>(m.events.size()), events.Data());
    }

    std::optional<MessageType> PeekType(std::span<const uint8_t> bytes) {
        if (bytes.empty()) return std::nullopt;
        return static_cast<MessageType>(bytes[0]);
    }

    std::optional<uint16_t> PeekHelloProtocol(std::span<const uint8_t> bytes) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::Hello)) return std::nullopt;
        const uint16_t version = in.U16();
        if (in.Failed()) return std::nullopt;
        return version;
    }

    bool Decode(std::span<const uint8_t> bytes, Hello& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::Hello)) return false;
        out.protocolVersion = in.U16();
        out.buildHash = in.U64();
        return End(in);
    }

    bool Decode(std::span<const uint8_t> bytes, Refuse& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::Refuse)) return false;
        out.reason = static_cast<RefuseReason>(in.U8());
        return End(in);
    }

    bool Decode(std::span<const uint8_t> bytes, Welcome& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::Welcome)) return false;
        out.slot = in.U8();
        out.tick = in.U32();
        if (!ReadRegion(in, out.region)) return false;
        out.spawn.x = in.F64();
        out.spawn.y = in.F64();
        out.spawn.z = in.F64();
        if (!ReadPlayerTuning(in, out.player)) return false;
        out.tickSeconds = in.F32();
        out.gravity.x = in.F32();
        out.gravity.y = in.F32();
        out.gravity.z = in.F32();
        out.joinOpSeq = in.U32();
        const uint32_t probes = in.U16();
        if (in.Failed() || probes > kMaxProbes) return false;
        out.probes.clear();
        for (uint32_t i = 0; i < probes; ++i) {
            ProbeHash p;
            p.chunk.x = in.I32();
            p.chunk.y = in.I32();
            p.chunk.z = in.I32();
            p.hash = in.U64();
            out.probes.push_back(p);
        }
        const uint8_t mode = in.U8();
        out.fight.maxHealth = in.U8();
        out.fight.maxCharges = in.U8();
        out.fight.chargeTicks = in.U16();
        out.fight.respawnTicks = in.U16();
        out.zoneLeadTicks = in.U8();
        if (in.Failed() || mode > sim::kMaxGameMode || out.fight.maxHealth == 0 || out.zoneLeadTicks > Welcome::kMaxZoneLeadTicks) return false;
        out.fight.mode = static_cast<sim::GameMode>(mode);
        return End(in);
    }

    bool Decode(std::span<const uint8_t> bytes, EventBatch& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::EventBatch)) return false;
        out.firstOpSeq = in.U32();
        out.tick = in.U32();
        const uint32_t count = in.U16();
        if (in.Failed()) return false;
        out.events.clear();
        out.events.reserve(std::min<size_t>(count, in.Remaining() / 6));   // an event is at least 6 bytes (a despawn)
        // The masks of one batch decode to at most kMaxMaskVoxels in all (checked before each is
        // allocated): a few bytes of runs cannot be repeated into gigabytes.
        uint64_t maskBudget = kMaxMaskVoxels;
        for (uint32_t i = 0; i < count; ++i) {
            Event e;
            if (!ReadEvent(in, e, &maskBudget)) return false;
            out.events.push_back(std::move(e));
        }
        return End(in);
    }

    bool Decode(std::span<const uint8_t> bytes, InputBatch& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::Inputs)) return false;
        out.firstTick = in.U32();
        const uint32_t count = in.U8();
        if (in.Failed() || count == 0 || count > kMaxBatchInputs || in.Remaining() != count * kInputBytes) return false;
        out.inputs.clear();
        for (uint32_t i = 0; i < count; ++i) {
            sim::PlayerInput input = ReadInput(in);
            if ((input.buttons & ~sim::kPlayerButtonMask) != 0) return false;
            input.tick = out.firstTick + i;
            out.inputs.push_back(input);
        }
        return End(in);
    }

    bool Decode(std::span<const uint8_t> bytes, Snapshot& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::Snapshot)) return false;
        out.tick = in.U32();
        out.lastOpSeq = in.U32();
        out.ackInputTick = in.U32();
        out.marginTick = in.U32();
        out.inputMargin = in.I16();
        const uint8_t hasOwner = in.U8();
        if (in.Failed() || hasOwner > 1) return false;
        out.hasOwner = hasOwner != 0;
        out.owner = sim::PlayerState{};
        out.lastCastTick = 0;
        out.castRejected = CastRejection::None;
        out.fight = Snapshot::Fight{};
        out.lastUseTick = 0;
        out.useResult = sim::UseResult::None;
        out.mana = 0;
        out.spellGap = 0;
        out.burnTicks = 0;
        if (out.hasOwner) {
            sim::PlayerState& o = out.owner;
            for (float* f : {&o.position.x, &o.position.y, &o.position.z, &o.velocity.x, &o.velocity.y, &o.velocity.z}) *f = in.F32();
            o.flags = in.U8();
            o.cooldownTicks = in.U8();
            o.lastButtons = in.U8();
            out.lastCastTick = in.U32();
            const uint8_t rejected = in.U8();
            if (in.Failed() || rejected > kMaxCastRejection || rejected == kRetiredCastRejection) return false;
            out.castRejected = static_cast<CastRejection>(rejected);
            Snapshot::Fight& f = out.fight;
            for (uint8_t* b : {&f.health, &f.charges, &f.chargeTicks, &f.flags, &f.respawnTicks, &f.lifeSeq, &f.hits, &f.killSeq}) *b = in.U8();
            if (in.Failed() || f.flags > 7) return false;
            out.lastUseTick = in.U32();
            const uint8_t use = in.U8();
            if (in.Failed() || use > sim::kMaxUseResult) return false;
            out.useResult = static_cast<sim::UseResult>(use);
            for (int16_t& p : o.push) p = in.I16();
            for (uint8_t* b : {&o.status, &o.slowQ, &o.slowLeft, &o.rootLeft, &o.pinLeft, &o.ccGuardLeft, &o.dashLeft}) *b = in.U8();
            o.dashDir[0] = static_cast<int8_t>(in.U8());
            o.dashDir[1] = static_cast<int8_t>(in.U8());
            out.mana = in.U16();
            out.spellGap = in.U8();
            out.burnTicks = in.U8();
            o.spellCharge = in.U8();
            if (in.Failed() || out.mana > Snapshot::kMaxMana) return false;
            for (const int16_t p : o.push)
                if (p < -sim::kPushLimitCmS || p > sim::kPushLimitCmS) return false;
            if (!Finite(o.position) || !Finite(o.velocity)) return false;
        }
        const uint32_t count = in.U8();
        if (in.Failed() || in.Remaining() < count * kSnapshotPlayerBytes + 1) return false;
        out.others.clear();
        for (uint32_t i = 0; i < count; ++i) {
            RemotePlayer p;
            p.slot = in.U8();
            p.position.x = in.F32();
            p.position.y = in.F32();
            p.position.z = in.F32();
            p.yaw = in.U16();
            p.flags = in.U8();
            p.fight = in.U8();
            p.holdPitch = static_cast<int8_t>(in.U8());
            p.statusBits = in.U8();
            p.charge = in.U8();
            if (!Finite(p.position) || p.holdPitch < -64 || p.holdPitch > 64) return false;
            out.others.push_back(p);
        }
        const uint32_t bodies = in.U8();
        if (in.Failed() || in.Remaining() != bodies * kSnapshotBodyBytes) return false;
        out.bodies.clear();
        for (uint32_t i = 0; i < bodies; ++i) {
            BodySample b;
            b.netId = in.U32();
            b.position.x = in.F32();
            b.position.y = in.F32();
            b.position.z = in.F32();
            float q[4];
            for (float& c : q) c = static_cast<float>(in.I16()) / 32767.0f;
            b.rotation = glm::quat(q[3], q[0], q[1], q[2]);
            const float len = glm::length(b.rotation);
            if (!(len > 0.5f)) return false;
            b.rotation = b.rotation / len;
            for (int a = 0; a < 3; ++a) b.velocity[a] = static_cast<float>(in.I16()) / kVelocityQuanta;
            b.flags = in.U8();
            if (!Finite(b.position)) return false;
            out.bodies.push_back(b);
        }
        return End(in);
    }

    // --- chunk sync (stage 7a) -------------------------------------------------------------------

    namespace {
        bool ValidChunk(const glm::ivec3& c) {
            for (int a = 0; a < 3; ++a)
                if (c[a] < -kMaxSyncChunkCoordinate || c[a] > kMaxSyncChunkCoordinate) return false;
            return true;
        }
        bool ValidWindowSize(const glm::ivec3& s) {
            for (int a = 0; a < 3; ++a)
                if (s[a] <= 0 || s[a] > kMaxClientWindowChunks) return false;
            return true;
        }
        void WriteChunk(ByteWriter& w, const glm::ivec3& c) {
            w.I32(c.x);
            w.I32(c.y);
            w.I32(c.z);
        }
        glm::ivec3 ReadChunk(ByteReader& r) {
            glm::ivec3 c;
            c.x = r.I32();
            c.y = r.I32();
            c.z = r.I32();
            return c;
        }
        void WriteSize(ByteWriter& w, const glm::ivec3& s) {
            w.U16(static_cast<uint16_t>(s.x));
            w.U16(static_cast<uint16_t>(s.y));
            w.U16(static_cast<uint16_t>(s.z));
        }
        glm::ivec3 ReadSize(ByteReader& r) {
            glm::ivec3 s;
            s.x = r.U16();
            s.y = r.U16();
            s.z = r.U16();
            return s;
        }
    }

    bool IsValidChunkStream(std::span<const uint8_t> bytes) {
        constexpr uint32_t kVolume = 32 * 32 * 32;
        if (bytes.empty() || bytes[0] > 2) return false;
        if (bytes[0] == 0) return bytes.size() == 1;
        if (bytes[0] == 1) return bytes.size() == 2 && bytes[1] != 0;
        if ((bytes.size() - 1) % 3 != 0) return false;
        uint32_t total = 0;
        for (size_t p = 1; p + 2 < bytes.size(); p += 3) {
            const uint32_t run = static_cast<uint32_t>(bytes[p + 1]) | (static_cast<uint32_t>(bytes[p + 2]) << 8);
            if (run == 0 || total + run > kVolume) return false;
            total += run;
        }
        return total == kVolume;
    }

    std::vector<uint8_t> Encode(const WindowUpdate& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::WindowUpdate));
        w.U32(m.windowSeq);
        w.U8(m.flags);
        WriteChunk(w, m.minChunk);
        WriteSize(w, m.size);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, WindowUpdate& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::WindowUpdate)) return false;
        out.windowSeq = in.U32();
        out.flags = in.U8();
        out.minChunk = ReadChunk(in);
        out.size = ReadSize(in);
        if (!End(in) || (out.flags & ~(WindowUpdate::kReset | WindowUpdate::kTerrainMode)) != 0) return false;
        return ValidWindowSize(out.size) && ValidChunk(out.minChunk) && ValidChunk(out.minChunk + out.size);
    }

    std::vector<uint8_t> Encode(const WindowAck& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::WindowAck));
        w.U32(m.windowSeq);
        w.U32(m.asOfOpSeq);
        WriteSize(w, m.modified.Size());
        WriteMaskRuns(w, m.modified);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, WindowAck& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::WindowAck)) return false;
        out.windowSeq = in.U32();
        out.asOfOpSeq = in.U32();
        const glm::ivec3 size = ReadSize(in);
        if (in.Failed() || !ValidWindowSize(size)) return false;
        if (!ReadMaskRuns(in, size, out.modified)) return false;
        return End(in);
    }

    std::vector<uint8_t> Encode(const ChunkData& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::ChunkData));
        WriteChunk(w, m.chunk);
        w.U32(m.asOfOpSeq);
        w.Bytes(m.rle);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, ChunkData& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::ChunkData)) return false;
        out.chunk = ReadChunk(in);
        out.asOfOpSeq = in.U32();
        if (in.Failed() || !ValidChunk(out.chunk)) return false;
        const std::span<const uint8_t> rle = in.Bytes(in.Remaining());
        if (in.Failed() || !IsValidChunkStream(rle)) return false;
        out.rle.assign(rle.begin(), rle.end());
        return End(in);
    }

    std::vector<uint8_t> Encode(const ChunkRequest& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::ChunkRequest));
        w.U8(static_cast<uint8_t>(m.reason));
        w.U16(static_cast<uint16_t>(m.chunks.size()));
        for (const glm::ivec3& c : m.chunks) WriteChunk(w, c);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, ChunkRequest& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::ChunkRequest)) return false;
        const uint8_t reason = in.U8();
        if (in.Failed() || reason > kMaxChunkRequestReason) return false;
        out.reason = static_cast<ChunkRequestReason>(reason);
        const uint32_t count = in.U16();
        if (in.Failed() || count == 0 || count > kMaxChunkRequest || in.Remaining() != count * 12u) return false;
        out.chunks.clear();
        for (uint32_t i = 0; i < count; ++i) {
            out.chunks.push_back(ReadChunk(in));
            if (!ValidChunk(out.chunks.back())) return false;
        }
        return End(in);
    }

    std::vector<uint8_t> Encode(const ModelRequest& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::ModelRequest));
        w.U16(static_cast<uint16_t>(m.netIds.size()));
        for (const uint32_t id : m.netIds) w.U32(id);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, ModelRequest& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::ModelRequest)) return false;
        const uint32_t count = in.U16();
        if (in.Failed() || count == 0 || count > kMaxModelRequest || in.Remaining() != count * 4u) return false;
        out.netIds.clear();
        for (uint32_t i = 0; i < count; ++i) {
            out.netIds.push_back(in.U32());
            if (out.netIds.back() == 0) return false;
        }
        return End(in);
    }

    std::vector<uint8_t> Encode(const BaselineEntity& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::BaselineEntity));
        w.U32(m.asOfOpSeq);
        w.U32(m.tick);
        w.U32(m.restTick);
        WriteEvent(w, Event{m.spawn});
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, BaselineEntity& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::BaselineEntity)) return false;
        out.asOfOpSeq = in.U32();
        out.tick = in.U32();
        out.restTick = in.U32();
        Event event;
        uint64_t budget = kMaxMaskVoxels;
        if (in.Failed() || !ReadEvent(in, event, &budget)) return false;
        const EntitySpawn* spawn = std::get_if<EntitySpawn>(&event);
        if (!spawn || spawn->netId == 0) return false;
        out.spawn = *spawn;
        return End(in);
    }

    std::vector<uint8_t> Encode(const BaselineEnd& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::BaselineEnd));
        w.U32(m.asOfOpSeq);
        w.U32(m.count);
        const size_t zones = std::min<size_t>(m.zones.size(), kMaxBaselineZones);
        w.U8(static_cast<uint8_t>(zones));
        for (size_t i = 0; i < zones; ++i) WriteZone(w, m.zones[i]);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, BaselineEnd& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::BaselineEnd)) return false;
        out.asOfOpSeq = in.U32();
        out.count = in.U32();
        const uint32_t zones = in.U8();
        if (in.Failed() || zones > kMaxBaselineZones) return false;
        out.zones.clear();
        for (uint32_t i = 0; i < zones; ++i) {
            sim::Zone z;
            if (!ReadZone(in, z)) return false;
            out.zones.push_back(z);
        }
        return End(in);
    }

    std::vector<uint8_t> Encode(const BaselineNear& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::BaselineNear));
        w.U32(m.asOfOpSeq);
        w.U32(m.count);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, BaselineNear& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::BaselineNear)) return false;
        out.asOfOpSeq = in.U32();
        out.count = in.U32();
        return End(in);
    }

    // --- checks and server terrain mode (stage 7b) ------------------------------------------------

    uint64_t EntityModelTerm(uint32_t netId, uint64_t modelHash) { return voxel::HashMix64(voxel::HashMix64(0x454e54ull, netId), modelHash); }

    std::vector<uint8_t> Encode(const TerrainAck& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::TerrainAck));
        w.U32(m.windowSeq);
        w.U32(m.asOfOpSeq);
        WriteSize(w, m.size);
        uint64_t cells = 0;
        for (const TerrainRun& r : m.runs) cells += r.count;
        w.VarU(cells);
        for (const TerrainRun& r : m.runs) {
            w.VarU(r.count);
            w.U8(static_cast<uint8_t>(r.code));
            if (r.code == TerrainCode::Uniform) w.U8(r.id);
        }
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, TerrainAck& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::TerrainAck)) return false;
        out.windowSeq = in.U32();
        out.asOfOpSeq = in.U32();
        out.size = ReadSize(in);
        if (in.Failed() || !ValidWindowSize(out.size)) return false;
        const uint64_t box = static_cast<uint64_t>(out.size.x) * static_cast<uint64_t>(out.size.y) * static_cast<uint64_t>(out.size.z);
        const uint64_t cells = in.VarU();
        if (in.Failed() || cells > box) return false;
        uint64_t total = 0;
        out.runs.clear();
        while (total < cells) {
            const uint64_t count = in.VarU();
            const uint8_t code = in.U8();
            if (in.Failed() || count == 0 || count > cells - total || code > kMaxTerrainCode) return false;
            TerrainRun r;
            r.count = static_cast<uint32_t>(count);
            r.code = static_cast<TerrainCode>(code);
            if (r.code == TerrainCode::Uniform) r.id = in.U8();
            if (in.Failed()) return false;
            out.runs.push_back(r);
            total += count;
        }
        return End(in);
    }

    std::vector<uint8_t> Encode(const HashCheck& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::HashCheck));
        w.U32(m.asOfOpSeq);
        w.U8(static_cast<uint8_t>(m.entries.size()));
        for (const HashCheckEntry& e : m.entries) {
            WriteChunk(w, e.chunk);
            w.U64(e.hash);
            w.U8(e.pristine ? uint8_t{1} : uint8_t{0});
        }
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, HashCheck& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::HashCheck)) return false;
        out.asOfOpSeq = in.U32();
        const uint32_t count = in.U8();
        if (in.Failed() || count == 0 || count > kMaxHashCheckEntries || in.Remaining() != count * kHashCheckEntryBytes) return false;
        out.entries.clear();
        for (uint32_t i = 0; i < count; ++i) {
            HashCheckEntry e;
            e.chunk = ReadChunk(in);
            e.hash = in.U64();
            const uint8_t flags = in.U8();
            if (in.Failed() || !ValidChunk(e.chunk) || (flags & ~uint8_t{1}) != 0) return false;
            e.pristine = (flags & 1u) != 0;
            out.entries.push_back(e);
        }
        return End(in);
    }

    std::vector<uint8_t> Encode(const EntityCheck& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::EntityCheck));
        w.U32(m.asOfOpSeq);
        w.U32(m.count);
        w.U32(m.idXor);
        w.U64(m.modelXor);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, EntityCheck& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::EntityCheck)) return false;
        out.asOfOpSeq = in.U32();
        out.count = in.U32();
        out.idXor = in.U32();
        out.modelXor = in.U64();
        return End(in);
    }

    std::vector<uint8_t> Encode(const EntityListRequest& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::EntityListRequest));
        w.U32(m.asOfOpSeq);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, EntityListRequest& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::EntityListRequest)) return false;
        out.asOfOpSeq = in.U32();
        return End(in);
    }

    std::vector<uint8_t> Encode(const EntityList& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::EntityList));
        w.U32(m.asOfOpSeq);
        w.U32(static_cast<uint32_t>(m.entries.size()));
        for (const EntityListEntry& e : m.entries) {
            w.U32(e.netId);
            w.U64(e.modelHash);
        }
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, EntityList& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::EntityList)) return false;
        out.asOfOpSeq = in.U32();
        const uint32_t count = in.U32();
        if (in.Failed() || count > kMaxEntityList || in.Remaining() != static_cast<size_t>(count) * kEntityListEntryBytes) return false;
        out.entries.clear();
        uint32_t previous = 0;
        for (uint32_t i = 0; i < count; ++i) {
            EntityListEntry e;
            e.netId = in.U32();
            e.modelHash = in.U64();
            if (in.Failed() || e.netId == 0 || e.netId <= previous) return false;
            previous = e.netId;
            out.entries.push_back(e);
        }
        return End(in);
    }

    // --- the fight ([wp-7], docs/design/fight.md "Wire") -------------------------------------------

    std::vector<uint8_t> Encode(const Roster& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::Roster));
        const size_t count = std::min<size_t>(m.players.size(), kMaxRosterPlayers);
        w.U8(static_cast<uint8_t>(count));
        for (size_t i = 0; i < count; ++i) {
            const RosterEntry& e = m.players[i];
            w.U8(e.slot);
            w.U8(e.team);
            w.U16(e.kills);
            w.U16(e.deaths);
            w.U8(e.side);
        }
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, Roster& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::Roster)) return false;
        const uint32_t count = in.U8();
        if (in.Failed() || count > kMaxRosterPlayers || in.Remaining() != static_cast<size_t>(count) * 7) return false;
        out.players.clear();
        std::array<bool, 256> seen{};
        for (uint32_t i = 0; i < count; ++i) {
            RosterEntry e;
            e.slot = in.U8();
            e.team = in.U8();
            e.kills = in.U16();
            e.deaths = in.U16();
            e.side = in.U8();
            if (in.Failed() || e.team > sim::kTeamCount || seen[e.slot]) return false;
            seen[e.slot] = true;
            out.players.push_back(e);
        }
        return End(in);
    }

    std::vector<uint8_t> Encode(const RoundUpdate& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::RoundUpdate));
        w.U8(static_cast<uint8_t>(m.mode));
        w.U8(static_cast<uint8_t>(m.phase));
        w.U32(m.phaseEndTick);
        w.U16(m.score[0]);
        w.U16(m.score[1]);
        w.U16(m.scoreLimit);
        w.U8(m.winner);
        w.U8(static_cast<uint8_t>(m.end));
        w.U8(m.overtime ? 1 : 0);
        w.U32(m.holdSince);
        w.U16(m.holdTicks);
        const sim::CastleEventView& c = m.castle;
        w.U8(c.flags);
        if (!c.Active()) return w.Take();
        w.U8(c.defenders);
        w.U8(c.claimSide);
        w.U16(c.claimTicks);
        w.U16(c.claimNeed);
        w.U8(c.contest);
        w.U8(c.pointsLost);
        w.U8(c.escaped);
        w.U8(c.winnerSide);
        w.U32(c.resetTick);
        w.U16(static_cast<uint16_t>(c.domeX));
        w.U16(static_cast<uint16_t>(c.domeZ));
        w.U8(c.domeRadius);
        const size_t count = std::min(c.tickets.size(), sim::kMaxCastleSides);
        w.U8(static_cast<uint8_t>(count));
        for (size_t i = 0; i < count; ++i) {
            w.U8(c.tickets[i].side);
            w.U16(c.tickets[i].tickets);
        }
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, RoundUpdate& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::RoundUpdate)) return false;
        const uint8_t mode = in.U8(), phase = in.U8();
        out.phaseEndTick = in.U32();
        out.score[0] = in.U16();
        out.score[1] = in.U16();
        out.scoreLimit = in.U16();
        out.winner = in.U8();
        const uint8_t end = in.U8(), overtime = in.U8();
        out.holdSince = in.U32();
        out.holdTicks = in.U16();
        sim::CastleEventView& c = out.castle;
        c = sim::CastleEventView{};
        c.flags = in.U8();
        if (!in.Failed() && c.Active()) {
            c.defenders = in.U8();
            c.claimSide = in.U8();
            c.claimTicks = in.U16();
            c.claimNeed = in.U16();
            c.contest = in.U8();
            c.pointsLost = in.U8();
            c.escaped = in.U8();
            c.winnerSide = in.U8();
            c.resetTick = in.U32();
            c.domeX = static_cast<int16_t>(in.U16());
            c.domeZ = static_cast<int16_t>(in.U16());
            c.domeRadius = in.U8();
            const uint8_t count = in.U8();
            if (in.Failed() || count > sim::kMaxCastleSides) return false;
            for (uint8_t i = 0; i < count; ++i) {
                sim::CastleSideTickets t;
                t.side = in.U8();
                t.tickets = in.U16();
                c.tickets.push_back(t);
            }
        }
        if (in.Failed() || (c.flags & ~sim::CastleEventView::kFlags) != 0 || (!c.Active() && c.flags != 0)) return false;
        if (in.Failed() || mode > sim::kMaxGameMode || phase > sim::kMaxRoundPhase || end > sim::kMaxRoundEnd || overtime > 1) return false;
        if (out.winner != 0 && out.winner != 1 && out.winner != 2 && out.winner != sim::kDraw) return false;
        out.mode = static_cast<sim::GameMode>(mode);
        out.phase = static_cast<sim::RoundPhase>(phase);
        out.end = static_cast<sim::RoundEnd>(end);
        out.overtime = overtime != 0;
        return End(in);
    }

    std::vector<uint8_t> Encode(const PartyInvite& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::PartyInvite));
        w.U8(m.slot);
        return w.Take();
    }

    std::vector<uint8_t> Encode(const PartyAnswer& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::PartyAnswer));
        w.U8(m.slot);
        w.U8(m.accept ? 1 : 0);
        return w.Take();
    }

    std::vector<uint8_t> Encode(const PartyUpdate& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::PartyUpdate));
        w.U8(static_cast<uint8_t>(m.members.size()));
        for (const uint8_t s : m.members) w.U8(s);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, PartyInvite& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::PartyInvite)) return false;
        out.slot = in.U8();
        return !in.Failed() && End(in);
    }

    bool Decode(std::span<const uint8_t> bytes, PartyAnswer& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::PartyAnswer)) return false;
        out.slot = in.U8();
        const uint8_t accept = in.U8();
        if (in.Failed() || accept > 1) return false;
        out.accept = accept == 1;
        return End(in);
    }

    bool Decode(std::span<const uint8_t> bytes, PartyUpdate& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::PartyUpdate)) return false;
        const uint8_t count = in.U8();
        if (in.Failed() || count == 1 || count > sim::kMaxPartySize) return false;   // a party of one is no party
        out.members.clear();
        for (uint8_t i = 0; i < count; ++i) out.members.push_back(in.U8());
        return !in.Failed() && End(in);
    }

    std::vector<uint8_t> Encode(const KillNotice& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::KillNotice));
        w.U32(m.tick);
        w.U8(m.victim);
        w.U8(m.killer);
        w.U8(static_cast<uint8_t>(m.cause));
        w.U8(m.flags);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, KillNotice& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::KillNotice)) return false;
        out.tick = in.U32();
        out.victim = in.U8();
        out.killer = in.U8();
        const uint8_t cause = in.U8();
        out.flags = in.U8();
        if (in.Failed() || cause == 0 || cause > sim::kMaxDamageCause || out.flags > 1) return false;
        if (out.killer != 0 && out.killer == out.victim + 1u) return false;
        out.cause = static_cast<sim::DamageCause>(cause);
        return End(in);
    }


    std::vector<uint8_t> Encode(const SpawnChoice& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::SpawnChoice));
        w.U8(m.point);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, SpawnChoice& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::SpawnChoice)) return false;
        out.point = in.U8();
        if (in.Failed() || out.point > kMaxSpawnChoice) return false;
        return End(in);
    }

    std::vector<uint8_t> Encode(const SiegeMark& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::SiegeMark));
        w.U8(m.mark);
        w.U8(static_cast<uint8_t>(m.kind));
        w.U8(m.place);
        w.U8(m.count);
        w.U16(static_cast<uint16_t>(m.x));
        w.U16(static_cast<uint16_t>(m.z));
        w.U8(m.flags);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, SiegeMark& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::SiegeMark)) return false;
        out.mark = in.U8();
        const uint8_t kind = in.U8();
        out.place = in.U8();
        out.count = in.U8();
        out.x = static_cast<int16_t>(in.U16());
        out.z = static_cast<int16_t>(in.U16());
        out.flags = in.U8();
        if (in.Failed() || out.mark >= sim::kSiegeMarks || kind > sim::kMaxSiegeMarkKind || out.flags > 3) return false;
        out.kind = static_cast<sim::SiegeMarkKind>(kind);
        return End(in);
    }

    // --- goblins ([chr-3]) ------------------------------------------------------------------------

    std::vector<uint8_t> Encode(const GoblinStates& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::GoblinStates));
        w.U32(m.tick);
        const size_t count = std::min(m.goblins.size(), kMaxGoblinRecords);
        w.U8(static_cast<uint8_t>(count));
        for (size_t i = 0; i < count; ++i) {
            const GoblinRecord& g = m.goblins[i];
            w.U16(g.id);
            for (int k = 0; k < 3; ++k) w.U32(static_cast<uint32_t>(static_cast<int32_t>(std::lround(static_cast<double>(g.feet[k]) * 256.0))));
            w.U8(g.yaw);
            w.U8(g.health);
            w.U8(g.flags);
            w.U8(g.attackSeq);
            w.U8(g.hitSeq);
            w.U8(g.action);
            w.U8(g.actionTicks);
            w.U8(g.maxHealth);
        }
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, GoblinStates& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::GoblinStates)) return false;
        out.tick = in.U32();
        const uint8_t count = in.U8();
        if (in.Failed() || count > kMaxGoblinRecords) return false;
        out.goblins.clear();
        for (uint8_t i = 0; i < count; ++i) {
            GoblinRecord g;
            g.id = in.U16();
            for (int k = 0; k < 3; ++k) g.feet[k] = static_cast<float>(static_cast<double>(static_cast<int32_t>(in.U32())) / 256.0);
            g.yaw = in.U8();
            g.health = in.U8();
            g.flags = in.U8();
            g.attackSeq = in.U8();
            g.hitSeq = in.U8();
            g.action = in.U8();
            g.actionTicks = in.U8();
            g.maxHealth = in.U8();
            if (in.Failed() || g.id == 0 || (g.flags & GoblinRecord::kStateMask) > sim::kMaxGoblinState || g.flags > 0x3F ||
                g.action > sim::kMaxGoblinAction)
                return false;
            out.goblins.push_back(g);
        }
        return !in.Failed() && End(in);
    }

    // --- casting ([mag-8]) -------------------------------------------------------------------------

    std::vector<uint8_t> Encode(const SpellGesture& m) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(MessageType::SpellGesture));
        w.U32(m.inputTick);
        w.U8(static_cast<uint8_t>(m.gesture.kind));
        w.U8(m.gesture.form);
        const size_t count = std::min<size_t>(m.gesture.pointsQ.size(), sim::kMaxGesturePoints);
        w.U8(static_cast<uint8_t>(count));
        for (size_t i = 0; i < count; ++i)
            for (int a = 0; a < 3; ++a) w.I32(m.gesture.pointsQ[i][a]);
        return w.Take();
    }

    bool Decode(std::span<const uint8_t> bytes, SpellGesture& out) {
        ByteReader in(bytes);
        if (!Begin(in, MessageType::SpellGesture)) return false;
        out.inputTick = in.U32();
        const uint8_t kind = in.U8();
        out.gesture.form = in.U8();
        const uint8_t count = in.U8();
        if (in.Failed() || kind > sim::kMaxGestureKind || out.gesture.form > sim::kAutoForm || count > sim::kMaxGesturePoints) return false;
        out.gesture.kind = static_cast<sim::GestureKind>(kind);
        out.gesture.pointsQ.assign(count, glm::ivec3(0));
        for (glm::ivec3& p : out.gesture.pointsQ)
            for (int a = 0; a < 3; ++a) p[a] = in.I32();
        return End(in);
    }
}

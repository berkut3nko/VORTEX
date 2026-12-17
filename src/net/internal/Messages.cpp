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
import :codec;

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
    }

    glm::quat QuantizeRotation(const glm::quat& q) {
        glm::quat n = glm::normalize(q);
        if (!Finite(n)) n = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        auto c = [](float v) { return static_cast<float>(static_cast<int16_t>(std::lround(std::clamp(v, -1.0f, 1.0f) * 32767.0f))) / 32767.0f; };
        return glm::normalize(glm::quat(c(n.w), c(n.x), c(n.y), c(n.z)));
    }

    std::vector<uint8_t> Encode(const Hello& m) {
        return Write(MessageType::Hello, [&](ByteWriter& w) {
            w.U16(m.protocolVersion);
            w.U64(m.buildHash);
            const size_t length = std::min(m.name.size(), sim::kMaxPlayerName);
            w.U8(static_cast<uint8_t>(length));
            for (size_t i = 0; i < length; ++i) w.U8(static_cast<uint8_t>(m.name[i]));
        });
    }

    std::vector<uint8_t> Encode(const Refuse& m) {
        return Write(MessageType::Refuse, [&](ByteWriter& w) { w.U8(static_cast<uint8_t>(m.reason)); });
    }

    std::vector<uint8_t> Encode(const Welcome& m) {
        return Write(MessageType::Welcome, [&](ByteWriter& w) {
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
            WriteList<uint16_t>(w, m.probes, [](ByteWriter& o, const ProbeHash& p) {
                WriteIvec3(o, p.chunk);
                o.U64(p.hash);
            });
            // [wp-7] the fight fields (7 B).
            w.U8(static_cast<uint8_t>(m.fight.mode));
            w.U8(m.fight.maxHealth);
            w.U8(m.fight.maxCharges);
            w.U16(m.fight.chargeTicks);
            w.U16(m.fight.respawnTicks);
            w.U8(m.zoneLeadTicks);
            w.U8(m.maxWindowChunks);
        });
    }

    std::vector<uint8_t> Encode(const InputBatch& m) {
        return Write(MessageType::Inputs, [&](ByteWriter& w) {
            w.U32(m.firstTick);
            WriteList<uint8_t>(w, m.inputs, WriteInput);
        });
    }

    std::vector<uint8_t> Encode(const Snapshot& m) {
        return Write(MessageType::Snapshot, [&](ByteWriter& w) {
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
                for (const uint8_t b : {f.health, f.charges, f.chargeTicks, f.flags, f.respawnTicks, f.lifeSeq, f.hits, f.killSeq, f.breath}) w.U8(b);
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
            WriteList<uint8_t>(
                w, m.others,
                [](ByteWriter& o, const RemotePlayer& p) {
                    o.U8(p.slot);
                    WriteVec3(o, p.position);
                    o.U16(p.yaw);
                    o.U8(p.flags);
                    o.U8(p.fight);
                    o.U8(static_cast<uint8_t>(p.holdPitch));
                    o.U8(p.statusBits);
                    o.U8(p.charge);
                },
                255);
            WriteList<uint8_t>(
                w, m.bodies,
                [](ByteWriter& o, const BodySample& b) {
                    o.U32(b.netId);
                    WriteVec3(o, b.position);
                    glm::quat q = glm::normalize(b.rotation);
                    if (!Finite(q)) q = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
                    for (const float c : {q.x, q.y, q.z, q.w}) o.I16(static_cast<int16_t>(std::lround(std::clamp(c, -1.0f, 1.0f) * 32767.0f)));
                    WriteVelocity(o, b.velocity);
                    o.U8(b.flags);
                },
                255);
        });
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

    uint64_t RopeTerm(const scene::Rope& rope) {
        uint64_t h = voxel::HashMix64(0x524F5045u, static_cast<uint64_t>(static_cast<uint32_t>(rope.anchorVoxel.x)) |
                                                       static_cast<uint64_t>(static_cast<uint32_t>(rope.anchorVoxel.y)) << 32);
        h = voxel::HashMix64(h, static_cast<uint64_t>(static_cast<uint32_t>(rope.anchorVoxel.z)));
        h = voxel::HashMix64(h, static_cast<uint64_t>(rope.flags) | static_cast<uint64_t>(rope.cut ? 1u : 0u) << 8 |
                                    static_cast<uint64_t>(rope.holder) << 16 | static_cast<uint64_t>(rope.cutTick) << 32);
        return h;
    }

    std::vector<uint8_t> EncodeBatch(uint32_t firstOpSeq, uint32_t tick, uint32_t count, std::span<const uint8_t> eventBytes) {
        return Write(MessageType::EventBatch, [&](ByteWriter& w) {
            w.U32(firstOpSeq);
            w.U32(tick);
            w.U16(static_cast<uint16_t>(count));
            w.Bytes(eventBytes);
        });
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
        if (!ReadType(in, MessageType::Hello)) return std::nullopt;
        const uint16_t version = in.U16();
        if (in.Failed()) return std::nullopt;
        return version;
    }

    bool Decode(std::span<const uint8_t> bytes, Hello& out) {
        return Read(bytes, MessageType::Hello, [&](ByteReader& in) {
            out.protocolVersion = in.U16();
            out.buildHash = in.U64();
            const uint8_t length = in.U8();
            if (in.Failed() || length > sim::kMaxPlayerName) return false;
            out.name.clear();
            for (uint8_t i = 0; i < length; ++i) out.name.push_back(static_cast<char>(in.U8()));
            return true;
        });
    }

    bool Decode(std::span<const uint8_t> bytes, Refuse& out) {
        return Read(bytes, MessageType::Refuse, [&](ByteReader& in) {
            out.reason = static_cast<RefuseReason>(in.U8());
            return true;
        });
    }

    bool Decode(std::span<const uint8_t> bytes, Welcome& out) {
        return Read(bytes, MessageType::Welcome, [&](ByteReader& in) {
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
            const bool probes = ReadList<uint16_t>(in, out.probes, {0, kMaxProbes}, [](ByteReader& r, ProbeHash& p) {
                p.chunk = ReadIvec3(r);
                p.hash = r.U64();
                return true;
            });
            if (!probes) return false;
            const uint8_t mode = in.U8();
            out.fight.maxHealth = in.U8();
            out.fight.maxCharges = in.U8();
            out.fight.chargeTicks = in.U16();
            out.fight.respawnTicks = in.U16();
            out.zoneLeadTicks = in.U8();
            out.maxWindowChunks = in.U8();
            if (in.Failed() || mode > sim::kMaxGameMode || out.fight.maxHealth == 0 || out.zoneLeadTicks > Welcome::kMaxZoneLeadTicks ||
                out.maxWindowChunks > kMaxClientWindowChunks || (out.maxWindowChunks & 1) != 0)
                return false;
            out.fight.mode = static_cast<sim::GameMode>(mode);
            return true;
        });
    }

    bool Decode(std::span<const uint8_t> bytes, EventBatch& out) {
        return Read(bytes, MessageType::EventBatch, [&](ByteReader& in) {
            out.firstOpSeq = in.U32();
            out.tick = in.U32();
            const uint32_t count = in.U16();
            if (in.Failed()) return false;
            out.events.clear();
            out.events.reserve(std::min<size_t>(count, in.Remaining() / 6));   // an event is at least 6 bytes (a despawn)
            // The masks of one batch decode to at most kMaxMaskVoxels in all (checked before each is
            // allocated): a few bytes of runs cannot be repeated into gigabytes.
            uint64_t maskBudget = kMaxMaskVoxels;
            return ReadItems(in, count, out.events, [&](ByteReader& r, Event& e) { return ReadEvent(r, e, &maskBudget); });
        });
    }

    bool Decode(std::span<const uint8_t> bytes, InputBatch& out) {
        return Read(bytes, MessageType::Inputs, [&](ByteReader& in) {
            out.firstTick = in.U32();
            uint32_t i = 0;
            return ReadList<uint8_t>(in, out.inputs, {1, kMaxBatchInputs, kInputBytes}, [&](ByteReader& r, sim::PlayerInput& input) {
                input = ReadInput(r);
                if ((input.buttons & ~sim::kPlayerButtonMask) != 0) return false;
                input.tick = out.firstTick + i++;
                return true;
            });
        });
    }

    bool Decode(std::span<const uint8_t> bytes, Snapshot& out) {
        return Read(bytes, MessageType::Snapshot, [&](ByteReader& in) {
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
                for (uint8_t* b : {&f.health, &f.charges, &f.chargeTicks, &f.flags, &f.respawnTicks, &f.lifeSeq, &f.hits, &f.killSeq, &f.breath}) *b = in.U8();
                if (in.Failed() || f.flags > 15) return false;   // kDead | kProtected | kSpectator | kLeashed (protocol 30)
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
            // The others' list is not last: at least its records and the bodies' count must follow.
            const uint32_t count = in.U8();
            if (in.Failed() || in.Remaining() < count * kSnapshotPlayerBytes + 1) return false;
            const bool others = ReadItems(in, count, out.others, [](ByteReader& r, RemotePlayer& p) {
                p.slot = r.U8();
                p.position = ReadVec3(r);
                p.yaw = r.U16();
                p.flags = r.U8();
                p.fight = r.U8();
                p.holdPitch = static_cast<int8_t>(r.U8());
                p.statusBits = r.U8();
                p.charge = r.U8();
                return Finite(p.position) && p.holdPitch >= -64 && p.holdPitch <= 64;
            });
            if (!others) return false;
            return ReadList<uint8_t>(in, out.bodies, {0, 255, kSnapshotBodyBytes}, [](ByteReader& r, BodySample& b) {
                b.netId = r.U32();
                b.position = ReadVec3(r);
                float q[4];
                for (float& c : q) c = static_cast<float>(r.I16()) / 32767.0f;
                b.rotation = glm::quat(q[3], q[0], q[1], q[2]);
                const float len = glm::length(b.rotation);
                if (!(len > 0.5f)) return false;
                b.rotation = b.rotation / len;
                b.velocity = ReadVelocity(r);
                b.flags = r.U8();
                return Finite(b.position);
            });
        });
    }

    // --- chunk sync (stage 7a) -------------------------------------------------------------------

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
        return Write(MessageType::WindowUpdate, [&](ByteWriter& w) {
            w.U32(m.windowSeq);
            w.U8(m.flags);
            WriteIvec3(w, m.minChunk);
            WriteSize(w, m.size);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, WindowUpdate& out) {
        return Read(bytes, MessageType::WindowUpdate, [&](ByteReader& in) {
            out.windowSeq = in.U32();
            out.flags = in.U8();
            out.minChunk = ReadIvec3(in);
            out.size = ReadSize(in);
            if ((out.flags & ~(WindowUpdate::kReset | WindowUpdate::kTerrainMode)) != 0) return false;
            return ValidWindowSize(out.size) && ValidChunk(out.minChunk) && ValidChunk(out.minChunk + out.size);
        });
    }

    std::vector<uint8_t> Encode(const WindowAck& m) {
        return Write(MessageType::WindowAck, [&](ByteWriter& w) {
            w.U32(m.windowSeq);
            w.U32(m.asOfOpSeq);
            WriteSize(w, m.modified.Size());
            WriteMaskRuns(w, m.modified);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, WindowAck& out) {
        return Read(bytes, MessageType::WindowAck, [&](ByteReader& in) {
            out.windowSeq = in.U32();
            out.asOfOpSeq = in.U32();
            const glm::ivec3 size = ReadSize(in);
            if (in.Failed() || !ValidWindowSize(size)) return false;
            return ReadMaskRuns(in, size, out.modified);
        });
    }

    std::vector<uint8_t> Encode(const ChunkData& m) {
        return Write(MessageType::ChunkData, [&](ByteWriter& w) {
            WriteIvec3(w, m.chunk);
            w.U32(m.asOfOpSeq);
            w.Bytes(m.rle);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, ChunkData& out) {
        return Read(bytes, MessageType::ChunkData, [&](ByteReader& in) {
            out.chunk = ReadIvec3(in);
            out.asOfOpSeq = in.U32();
            if (in.Failed() || !ValidChunk(out.chunk)) return false;
            const std::span<const uint8_t> rle = in.Bytes(in.Remaining());
            if (in.Failed() || !IsValidChunkStream(rle)) return false;
            out.rle.assign(rle.begin(), rle.end());
            return true;
        });
    }

    std::vector<uint8_t> Encode(const ChunkRequest& m) {
        return Write(MessageType::ChunkRequest, [&](ByteWriter& w) {
            w.U8(static_cast<uint8_t>(m.reason));
            WriteList<uint16_t>(w, m.chunks, WriteIvec3);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, ChunkRequest& out) {
        return Read(bytes, MessageType::ChunkRequest, [&](ByteReader& in) {
            const uint8_t reason = in.U8();
            if (in.Failed() || reason > kMaxChunkRequestReason) return false;
            out.reason = static_cast<ChunkRequestReason>(reason);
            return ReadList<uint16_t>(in, out.chunks, {1, kMaxChunkRequest, 12}, [](ByteReader& r, glm::ivec3& c) {
                c = ReadIvec3(r);
                return ValidChunk(c);
            });
        });
    }

    std::vector<uint8_t> Encode(const ModelRequest& m) {
        return Write(MessageType::ModelRequest, [&](ByteWriter& w) {
            WriteList<uint16_t>(w, m.netIds, [](ByteWriter& o, uint32_t id) { o.U32(id); });
        });
    }

    bool Decode(std::span<const uint8_t> bytes, ModelRequest& out) {
        return Read(bytes, MessageType::ModelRequest, [&](ByteReader& in) {
            return ReadList<uint16_t>(in, out.netIds, {1, kMaxModelRequest, 4}, [](ByteReader& r, uint32_t& id) {
                id = r.U32();
                return id != 0;
            });
        });
    }

    std::vector<uint8_t> Encode(const BaselineEntity& m) {
        return Write(MessageType::BaselineEntity, [&](ByteWriter& w) {
            w.U32(m.asOfOpSeq);
            w.U32(m.tick);
            w.U32(m.restTick);
            WriteEvent(w, Event{m.spawn});
        });
    }

    bool Decode(std::span<const uint8_t> bytes, BaselineEntity& out) {
        return Read(bytes, MessageType::BaselineEntity, [&](ByteReader& in) {
            out.asOfOpSeq = in.U32();
            out.tick = in.U32();
            out.restTick = in.U32();
            Event event;
            uint64_t budget = kMaxMaskVoxels;
            if (in.Failed() || !ReadEvent(in, event, &budget)) return false;
            const EntitySpawn* spawn = std::get_if<EntitySpawn>(&event);
            if (!spawn || spawn->netId == 0) return false;
            out.spawn = *spawn;
            return true;
        });
    }

    std::vector<uint8_t> Encode(const BaselineEnd& m) {
        return Write(MessageType::BaselineEnd, [&](ByteWriter& w) {
            w.U32(m.asOfOpSeq);
            w.U32(m.count);
            WriteList<uint8_t>(w, m.zones, WriteZone, kMaxBaselineZones);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, BaselineEnd& out) {
        return Read(bytes, MessageType::BaselineEnd, [&](ByteReader& in) {
            out.asOfOpSeq = in.U32();
            out.count = in.U32();
            return ReadList<uint8_t>(in, out.zones, {0, kMaxBaselineZones}, ReadZone);
        });
    }

    std::vector<uint8_t> Encode(const BaselineNear& m) {
        return Write(MessageType::BaselineNear, [&](ByteWriter& w) {
            w.U32(m.asOfOpSeq);
            w.U32(m.count);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, BaselineNear& out) {
        return Read(bytes, MessageType::BaselineNear, [&](ByteReader& in) {
            out.asOfOpSeq = in.U32();
            out.count = in.U32();
            return true;
        });
    }

    // --- checks and server terrain mode (stage 7b) ------------------------------------------------

    uint64_t EntityModelTerm(uint32_t netId, uint64_t modelHash) { return voxel::HashMix64(voxel::HashMix64(0x454e54ull, netId), modelHash); }

    std::vector<uint8_t> Encode(const TerrainAck& m) {
        return Write(MessageType::TerrainAck, [&](ByteWriter& w) {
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
        });
    }

    bool Decode(std::span<const uint8_t> bytes, TerrainAck& out) {
        return Read(bytes, MessageType::TerrainAck, [&](ByteReader& in) {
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
            return true;
        });
    }

    std::vector<uint8_t> Encode(const HashCheck& m) {
        return Write(MessageType::HashCheck, [&](ByteWriter& w) {
            w.U32(m.asOfOpSeq);
            WriteList<uint8_t>(w, m.entries, [](ByteWriter& o, const HashCheckEntry& e) {
                WriteIvec3(o, e.chunk);
                o.U64(e.hash);
                o.U8(e.pristine ? uint8_t{1} : uint8_t{0});
            });
        });
    }

    bool Decode(std::span<const uint8_t> bytes, HashCheck& out) {
        return Read(bytes, MessageType::HashCheck, [&](ByteReader& in) {
            out.asOfOpSeq = in.U32();
            return ReadList<uint8_t>(in, out.entries, {1, kMaxHashCheckEntries, kHashCheckEntryBytes}, [](ByteReader& r, HashCheckEntry& e) {
                e.chunk = ReadIvec3(r);
                e.hash = r.U64();
                const uint8_t flags = r.U8();
                if (r.Failed() || !ValidChunk(e.chunk) || (flags & ~uint8_t{1}) != 0) return false;
                e.pristine = (flags & 1u) != 0;
                return true;
            });
        });
    }

    std::vector<uint8_t> Encode(const EntityCheck& m) {
        return Write(MessageType::EntityCheck, [&](ByteWriter& w) {
            w.U32(m.asOfOpSeq);
            w.U32(m.count);
            w.U32(m.idXor);
            w.U64(m.modelXor);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, EntityCheck& out) {
        return Read(bytes, MessageType::EntityCheck, [&](ByteReader& in) {
            out.asOfOpSeq = in.U32();
            out.count = in.U32();
            out.idXor = in.U32();
            out.modelXor = in.U64();
            return true;
        });
    }

    std::vector<uint8_t> Encode(const EntityListRequest& m) {
        return Write(MessageType::EntityListRequest, [&](ByteWriter& w) { w.U32(m.asOfOpSeq); });
    }

    bool Decode(std::span<const uint8_t> bytes, EntityListRequest& out) {
        return Read(bytes, MessageType::EntityListRequest, [&](ByteReader& in) {
            out.asOfOpSeq = in.U32();
            return true;
        });
    }

    std::vector<uint8_t> Encode(const EntityList& m) {
        return Write(MessageType::EntityList, [&](ByteWriter& w) {
            w.U32(m.asOfOpSeq);
            WriteList<uint32_t>(w, m.entries, [](ByteWriter& o, const EntityListEntry& e) {
                o.U32(e.netId);
                o.U64(e.modelHash);
            });
        });
    }

    bool Decode(std::span<const uint8_t> bytes, EntityList& out) {
        return Read(bytes, MessageType::EntityList, [&](ByteReader& in) {
            out.asOfOpSeq = in.U32();
            uint32_t previous = 0;   // ids strictly ascending, none 0
            return ReadList<uint32_t>(in, out.entries, {0, kMaxEntityList, kEntityListEntryBytes}, [&](ByteReader& r, EntityListEntry& e) {
                e.netId = r.U32();
                e.modelHash = r.U64();
                if (r.Failed() || e.netId == 0 || e.netId <= previous) return false;
                previous = e.netId;
                return true;
            });
        });
    }

    // --- the fight ([wp-7], docs/design/fight.md "Wire") -------------------------------------------

    std::vector<uint8_t> Encode(const Roster& m) {
        return Write(MessageType::Roster, [&](ByteWriter& w) {
            WriteList<uint8_t>(
                w, m.players,
                [](ByteWriter& o, const RosterEntry& e) {
                    o.U8(e.slot);
                    o.U8(e.team);
                    o.U16(e.kills);
                    o.U16(e.deaths);
                    o.U8(e.side);
                    o.U8(e.area);
                    o.U8(e.look);
                },
                kMaxRosterPlayers);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, Roster& out) {
        return Read(bytes, MessageType::Roster, [&](ByteReader& in) {
            std::array<bool, 256> seen{};   // a slot at most once
            return ReadList<uint8_t>(in, out.players, {0, kMaxRosterPlayers, 9}, [&](ByteReader& r, RosterEntry& e) {
                e.slot = r.U8();
                e.team = r.U8();
                e.kills = r.U16();
                e.deaths = r.U16();
                e.side = r.U8();
                e.area = r.U8();
                const uint8_t look = r.U8();
                if (look > sim::Look_Smuggler) return false;
                e.look = static_cast<sim::PlayerLook>(look);
                if (r.Failed() || e.team > sim::kTeamCount || seen[e.slot]) return false;
                seen[e.slot] = true;
                return true;
            });
        });
    }

    std::vector<uint8_t> Encode(const RoundUpdate& m) {
        return Write(MessageType::RoundUpdate, [&](ByteWriter& w) {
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
            if (!c.Active()) return;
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
            WriteList<uint8_t>(
                w, c.tickets,
                [](ByteWriter& o, const sim::CastleSideTickets& t) {
                    o.U8(t.side);
                    o.U16(t.tickets);
                },
                sim::kMaxCastleSides);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, RoundUpdate& out) {
        return Read(bytes, MessageType::RoundUpdate, [&](ByteReader& in) {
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
                const bool tickets = ReadList<uint8_t>(in, c.tickets, {0, sim::kMaxCastleSides}, [](ByteReader& r, sim::CastleSideTickets& t) {
                    t.side = r.U8();
                    t.tickets = r.U16();
                    return true;
                });
                if (!tickets) return false;
            }
            if (in.Failed() || (c.flags & ~sim::CastleEventView::kFlags) != 0 || (!c.Active() && c.flags != 0)) return false;
            if (mode > sim::kMaxGameMode || phase > sim::kMaxRoundPhase || end > sim::kMaxRoundEnd || overtime > 1) return false;
            if (out.winner != 0 && out.winner != 1 && out.winner != 2 && out.winner != sim::kDraw) return false;
            out.mode = static_cast<sim::GameMode>(mode);
            out.phase = static_cast<sim::RoundPhase>(phase);
            out.end = static_cast<sim::RoundEnd>(end);
            out.overtime = overtime != 0;
            return true;
        });
    }

    std::vector<uint8_t> Encode(const PartyInvite& m) {
        return Write(MessageType::PartyInvite, [&](ByteWriter& w) { w.U8(m.slot); });
    }

    std::vector<uint8_t> Encode(const PartyAnswer& m) {
        return Write(MessageType::PartyAnswer, [&](ByteWriter& w) {
            w.U8(m.slot);
            w.U8(m.accept ? 1 : 0);
        });
    }

    std::vector<uint8_t> Encode(const PartyUpdate& m) {
        return Write(MessageType::PartyUpdate, [&](ByteWriter& w) {
            WriteList<uint8_t>(w, m.members, [](ByteWriter& o, uint8_t s) { o.U8(s); });
        });
    }

    bool Decode(std::span<const uint8_t> bytes, PartyInvite& out) {
        return Read(bytes, MessageType::PartyInvite, [&](ByteReader& in) {
            out.slot = in.U8();
            return true;
        });
    }

    bool Decode(std::span<const uint8_t> bytes, PartyAnswer& out) {
        return Read(bytes, MessageType::PartyAnswer, [&](ByteReader& in) {
            out.slot = in.U8();
            const uint8_t accept = in.U8();
            if (in.Failed() || accept > 1) return false;
            out.accept = accept == 1;
            return true;
        });
    }

    bool Decode(std::span<const uint8_t> bytes, PartyUpdate& out) {
        return Read(bytes, MessageType::PartyUpdate, [&](ByteReader& in) {
            const uint8_t count = in.U8();
            if (in.Failed() || count == 1 || count > sim::kMaxPartySize) return false;   // a party of one is no party
            return ReadItems(in, count, out.members, [](ByteReader& r, uint8_t& s) {
                s = r.U8();
                return true;
            });
        });
    }

    std::vector<uint8_t> Encode(const QuestState& m) {
        return Write(MessageType::QuestState, [&](ByteWriter& w) {
            WriteList<uint8_t>(w, m.quests, [](ByteWriter& o, const sim::QuestState& q) {
                o.U8(q.id);
                o.U8(q.step);
                o.U8(q.flags);
            });
        });
    }

    bool Decode(std::span<const uint8_t> bytes, QuestState& out) {
        return Read(bytes, MessageType::QuestState, [&](ByteReader& in) {
            const uint8_t count = in.U8();
            if (in.Failed() || count > sim::kMaxQuests) return false;
            uint8_t last = 0;
            return ReadItems(in, count, out.quests, [&](ByteReader& r, sim::QuestState& q) {
                q.id = r.U8();
                q.step = r.U8();
                q.flags = r.U8();
                if (q.id <= last || q.flags > (sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally | sim::Quest_Key)) return false;
                last = q.id;
                return true;
            });
        });
    }

    std::vector<uint8_t> Encode(const KillNotice& m) {
        return Write(MessageType::KillNotice, [&](ByteWriter& w) {
            w.U32(m.tick);
            w.U8(m.victim);
            w.U8(m.killer);
            w.U8(static_cast<uint8_t>(m.cause));
            w.U8(m.flags);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, KillNotice& out) {
        return Read(bytes, MessageType::KillNotice, [&](ByteReader& in) {
            out.tick = in.U32();
            out.victim = in.U8();
            out.killer = in.U8();
            const uint8_t cause = in.U8();
            out.flags = in.U8();
            if (in.Failed() || cause == 0 || cause > sim::kMaxDamageCause || out.flags > 1) return false;
            if (out.killer != 0 && out.killer == out.victim + 1u) return false;
            out.cause = static_cast<sim::DamageCause>(cause);
            return true;
        });
    }

    std::vector<uint8_t> Encode(const SpawnChoice& m) {
        return Write(MessageType::SpawnChoice, [&](ByteWriter& w) { w.U8(m.point); });
    }

    bool Decode(std::span<const uint8_t> bytes, SpawnChoice& out) {
        return Read(bytes, MessageType::SpawnChoice, [&](ByteReader& in) {
            out.point = in.U8();
            return !in.Failed() && out.point <= kMaxSpawnChoice;
        });
    }

    std::vector<uint8_t> Encode(const SiegeMark& m) {
        return Write(MessageType::SiegeMark, [&](ByteWriter& w) {
            w.U8(m.mark);
            w.U8(static_cast<uint8_t>(m.kind));
            w.U8(m.place);
            w.U8(m.count);
            w.U16(static_cast<uint16_t>(m.x));
            w.U16(static_cast<uint16_t>(m.z));
            w.U8(m.flags);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, SiegeMark& out) {
        return Read(bytes, MessageType::SiegeMark, [&](ByteReader& in) {
            out.mark = in.U8();
            const uint8_t kind = in.U8();
            out.place = in.U8();
            out.count = in.U8();
            out.x = static_cast<int16_t>(in.U16());
            out.z = static_cast<int16_t>(in.U16());
            out.flags = in.U8();
            if (in.Failed() || out.mark >= sim::kSiegeMarks || kind > sim::kMaxSiegeMarkKind || out.flags > 3) return false;
            out.kind = static_cast<sim::SiegeMarkKind>(kind);
            return true;
        });
    }

    // --- goblins ([chr-3]) ------------------------------------------------------------------------

    std::vector<uint8_t> Encode(const GoblinStates& m) {
        return Write(MessageType::GoblinStates, [&](ByteWriter& w) {
            w.U32(m.tick);
            WriteList<uint8_t>(
                w, m.goblins,
                [](ByteWriter& o, const GoblinRecord& g) {
                    o.U16(g.id);
                    for (int k = 0; k < 3; ++k) o.U32(static_cast<uint32_t>(static_cast<int32_t>(std::lround(static_cast<double>(g.feet[k]) * 256.0))));
                    o.U8(g.yaw);
                    o.U8(g.health);
                    o.U8(g.flags);
                    o.U8(g.attackSeq);
                    o.U8(g.hitSeq);
                    o.U8(g.action);
                    o.U8(g.actionTicks);
                    o.U8(g.maxHealth);
                    o.U8(g.kind);
                },
                kMaxGoblinRecords);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, GoblinStates& out) {
        return Read(bytes, MessageType::GoblinStates, [&](ByteReader& in) {
            out.tick = in.U32();
            return ReadList<uint8_t>(in, out.goblins, {0, kMaxGoblinRecords}, [](ByteReader& r, GoblinRecord& g) {
                g.id = r.U16();
                for (int k = 0; k < 3; ++k) g.feet[k] = static_cast<float>(static_cast<double>(static_cast<int32_t>(r.U32())) / 256.0);
                g.yaw = r.U8();
                g.health = r.U8();
                g.flags = r.U8();
                g.attackSeq = r.U8();
                g.hitSeq = r.U8();
                g.action = r.U8();
                g.actionTicks = r.U8();
                g.maxHealth = r.U8();
                g.kind = r.U8();
                return !r.Failed() && g.id != 0 && (g.flags & GoblinRecord::kStateMask) <= sim::kMaxGoblinState && g.flags <= 0x3F &&
                       g.action <= sim::kMaxGoblinAction && g.kind <= sim::kMaxFoeKind;
            });
        });
    }

    std::vector<uint8_t> Encode(const FoeThrows& m) {
        return Write(MessageType::FoeThrows, [&](ByteWriter& w) {
            WriteList<uint8_t>(
                w, m.throws,
                [](ByteWriter& o, const sim::FoeThrow& t) {
                    o.U16(t.foe);
                    o.U8(static_cast<uint8_t>(t.item));
                    for (int k = 0; k < 3; ++k) o.U32(static_cast<uint32_t>(static_cast<int32_t>(std::lround(static_cast<double>(t.from[k]) * 256.0))));
                    for (int k = 0; k < 3; ++k) o.U32(static_cast<uint32_t>(static_cast<int32_t>(std::lround(static_cast<double>(t.to[k]) * 256.0))));
                    o.U32(t.launchTick);
                    o.U8(static_cast<uint8_t>(std::min<uint32_t>(t.landTick - t.launchTick, 255u)));
                    o.U16(t.lifeTicks);
                    o.U16(t.id);
                    o.U8(static_cast<uint8_t>(t.fate));
                },
                kMaxFoeThrows);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, FoeThrows& out) {
        return Read(bytes, MessageType::FoeThrows, [&](ByteReader& in) {
            return ReadList<uint8_t>(in, out.throws, {0, kMaxFoeThrows}, [](ByteReader& r, sim::FoeThrow& t) {
                t.foe = r.U16();
                const uint8_t item = r.U8();
                for (int k = 0; k < 3; ++k) t.from[k] = static_cast<float>(static_cast<double>(static_cast<int32_t>(r.U32())) / 256.0);
                for (int k = 0; k < 3; ++k) t.to[k] = static_cast<float>(static_cast<double>(static_cast<int32_t>(r.U32())) / 256.0);
                t.launchTick = r.U32();
                const uint8_t flight = r.U8();
                t.landTick = t.launchTick + flight;
                t.lifeTicks = r.U16();
                t.item = static_cast<sim::GangItem>(item);
                t.id = r.U16();
                const uint8_t fate = r.U8();
                t.fate = static_cast<sim::ThrowFate>(fate);
                return !r.Failed() && t.foe != 0 && item != 0 && item <= sim::kMaxGangItem && flight != 0 && sim::IsGangItemId(t.id) && fate <= sim::kMaxThrowFate;
            });
        });
    }

    std::vector<uint8_t> Encode(const BossStatus& m) {
        return Write(MessageType::BossStatus, [&](ByteWriter& w) {
            const sim::BossView& v = m.view;
            const auto vec = [&](const glm::vec3& p) {
                for (int k = 0; k < 3; ++k) w.F32(p[k]);
            };
            w.U8(static_cast<uint8_t>(v.state));
            w.U8(static_cast<uint8_t>((v.phase & 3u) | (v.sealed ? 4u : 0u) | (v.direction < 0 ? 8u : 0u)));
            w.U8(v.place);
            w.U32(v.start);
            w.U32(v.end);
            w.F32(v.angle);
            w.I16(v.health);
            w.I16(v.maxHealth);
            w.U8(static_cast<uint8_t>(v.attack.kind));
            if (v.attack.kind != sim::BossAttackKind::None) {
                w.U32(v.attack.start);
                w.U16(static_cast<uint16_t>(v.attack.hit - v.attack.start));
                w.U16(static_cast<uint16_t>(v.attack.end - v.attack.start));
                vec(v.attack.from);
                vec(v.attack.to);
            }
            if (v.state == sim::BossState::Fire)
                for (const uint32_t t : v.islandBurn) w.U32(t);
            if (v.state == sim::BossState::Fall || v.state == sim::BossState::Return) vec(v.at);
        });
    }

    namespace {
        constexpr float kMaxBossReal = 1.0e6f;   // metres or radians: what is drawn from it stays finite
    }

    bool Decode(std::span<const uint8_t> bytes, BossStatus& out) {
        return Read(bytes, MessageType::BossStatus, [&](ByteReader& in) {
            sim::BossView v;
            bool finite = true;
            const auto real = [&] {
                const float f = in.F32();
                finite = finite && std::abs(f) <= kMaxBossReal;   // false for a NaN too
                return f;
            };
            const auto vec = [&](glm::vec3& p) {
                for (int k = 0; k < 3; ++k) p[k] = real();
            };
            const uint8_t state = in.U8(), flags = in.U8();
            v.place = in.U8();
            v.start = in.U32();
            v.end = in.U32();
            v.angle = real();
            v.health = in.I16();
            v.maxHealth = in.I16();
            const uint8_t attack = in.U8();
            if (in.Failed() || state > sim::kMaxBossState || (flags & 3u) == 0 || flags > 15 || v.place > sim::kBossPerch || v.health < 0 ||
                v.health > v.maxHealth || attack > sim::kMaxBossAttack)
                return false;
            v.state = static_cast<sim::BossState>(state);
            v.phase = flags & 3u;
            v.sealed = (flags & 4u) != 0;
            v.direction = (flags & 8u) != 0 ? -1 : 1;
            v.attack.kind = static_cast<sim::BossAttackKind>(attack);
            if (attack != 0) {
                v.attack.start = in.U32();
                v.attack.hit = v.attack.start + in.U16();
                v.attack.end = v.attack.start + in.U16();
                vec(v.attack.from);
                vec(v.attack.to);
                if (v.attack.end <= v.attack.hit) return false;
                if (v.attack.kind == sim::BossAttackKind::Strafe && glm::length(v.attack.to - v.attack.from) < 0.1f) return false;
            }
            // These states read one of the 4 places of the rim.
            if ((v.state == sim::BossState::Approach || v.state == sim::BossState::Cling) && v.place >= 4) return false;
            if (v.state == sim::BossState::Fire)
                for (uint32_t& t : v.islandBurn) t = in.U32();
            if (v.state == sim::BossState::Fall || v.state == sim::BossState::Return) vec(v.at);
            if (in.Failed() || !finite) return false;
            out.view = v;
            return true;
        });
    }

    // --- casting ([mag-8]) -------------------------------------------------------------------------

    std::vector<uint8_t> Encode(const SpellGesture& m) {
        return Write(MessageType::SpellGesture, [&](ByteWriter& w) {
            w.U32(m.inputTick);
            w.U8(static_cast<uint8_t>(m.gesture.kind));
            w.U8(m.gesture.form);
            WriteList<uint8_t>(
                w, m.gesture.pointsQ,
                [](ByteWriter& o, const glm::ivec3& p) {
                    for (int a = 0; a < 3; ++a) o.I32(p[a]);
                },
                sim::kMaxGesturePoints);
        });
    }

    bool Decode(std::span<const uint8_t> bytes, SpellGesture& out) {
        return Read(bytes, MessageType::SpellGesture, [&](ByteReader& in) {
            out.inputTick = in.U32();
            const uint8_t kind = in.U8();
            out.gesture.form = in.U8();
            if (in.Failed() || kind > sim::kMaxGestureKind || out.gesture.form > sim::kAutoForm) return false;
            out.gesture.kind = static_cast<sim::GestureKind>(kind);
            return ReadList<uint8_t>(in, out.gesture.pointsQ, {0, sim::kMaxGesturePoints}, [](ByteReader& r, glm::ivec3& p) {
                for (int a = 0; a < 3; ++a) p[a] = r.I32();
                return true;
            });
        });
    }
}

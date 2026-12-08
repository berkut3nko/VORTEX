module;

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>
#include <vector>

module vortex.net:codec;

import :wire;
import :messages;

// The shared frame, list and finite helpers of the message and event codecs (Messages.cpp, Wire.cpp;
// cleanup.md R4). An internal partition: nothing outside vortex.net sees it. Helpers only arrange the
// reads and writes each codec did by hand: no byte, limit or refusal rule lives here.

namespace vortex::net {

    inline bool Finite(const glm::vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }
    inline bool Finite(const glm::quat& q) { return std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z) && std::isfinite(q.w); }

    /// Three int32 (a chunk or a point in q).
    inline void WriteIvec3(ByteWriter& w, const glm::ivec3& v) {
        w.I32(v.x);
        w.I32(v.y);
        w.I32(v.z);
    }
    inline glm::ivec3 ReadIvec3(ByteReader& in) {
        const int32_t x = in.I32(), y = in.I32(), z = in.I32();
        return {x, y, z};
    }

    /// Three uint16 (a window, mask or model size).
    inline void WriteSize(ByteWriter& w, const glm::ivec3& s) {
        w.U16(static_cast<uint16_t>(s.x));
        w.U16(static_cast<uint16_t>(s.y));
        w.U16(static_cast<uint16_t>(s.z));
    }
    inline glm::ivec3 ReadSize(ByteReader& in) {
        const int32_t x = in.U16(), y = in.U16(), z = in.U16();
        return {x, y, z};
    }

    /// Three float32, raw bits.
    inline void WriteVec3(ByteWriter& w, const glm::vec3& v) {
        w.F32(v.x);
        w.F32(v.y);
        w.F32(v.z);
    }
    inline glm::vec3 ReadVec3(ByteReader& in) {
        const float x = in.F32(), y = in.F32(), z = in.F32();
        return {x, y, z};
    }

    /// A velocity as three int16 in 1/kVelocityQuanta m/s (QuantizeVelocity first).
    inline void WriteVelocity(ByteWriter& w, const glm::vec3& velocity) {
        const glm::vec3 v = QuantizeVelocity(velocity) * kVelocityQuanta;
        for (int a = 0; a < 3; ++a) w.I16(static_cast<int16_t>(std::lround(v[a])));
    }
    inline glm::vec3 ReadVelocity(ByteReader& in) {
        glm::vec3 v;
        for (int a = 0; a < 3; ++a) v[a] = static_cast<float>(in.I16()) / kVelocityQuanta;
        return v;
    }

    /// A message: its type byte, then the body `body(ByteWriter&)` writes.
    template <typename Body>
    std::vector<uint8_t> Write(MessageType type, Body&& body) {
        ByteWriter w;
        w.U8(static_cast<uint8_t>(type));
        std::forward<Body>(body)(w);
        return w.Take();
    }

    /// The type byte: false for another type or no byte.
    inline bool ReadType(ByteReader& in, MessageType type) { return in.U8() == static_cast<uint8_t>(type) && !in.Failed(); }

    /// Reads a message of `type`: refuses another type byte, a body `body(ByteReader&)` refuses
    /// (returns false), and missing or trailing bytes (a reader that failed or did not end at the end).
    template <typename Body>
    bool Read(std::span<const uint8_t> bytes, MessageType type, Body&& body) {
        ByteReader in(bytes);
        if (!ReadType(in, type)) return false;
        if (!std::forward<Body>(body)(in)) return false;
        return in.AtEnd();
    }

    /// A list's count as `Count` (uint8_t, uint16_t or uint32_t), little endian as ByteWriter writes it.
    template <typename Count>
    void WriteCount(ByteWriter& w, size_t count) {
        static_assert(sizeof(Count) == 1 || sizeof(Count) == 2 || sizeof(Count) == 4);
        if constexpr (sizeof(Count) == 1) w.U8(static_cast<uint8_t>(count));
        else if constexpr (sizeof(Count) == 2) w.U16(static_cast<uint16_t>(count));
        else w.U32(static_cast<uint32_t>(count));
    }

    template <typename Count>
    uint32_t ReadCount(ByteReader& in) {
        static_assert(sizeof(Count) == 1 || sizeof(Count) == 2 || sizeof(Count) == 4);
        if constexpr (sizeof(Count) == 1) return in.U8();
        else if constexpr (sizeof(Count) == 2) return in.U16();
        else return in.U32();
    }

    /// A counted list: the count as `Count`, then `one(ByteWriter&, item)` per item. `limit` clamps the
    /// list (the first `limit` items go); without one every item goes and the count is cast to `Count`
    /// (callers keep their lists in range).
    template <typename Count, typename Items, typename One>
    void WriteList(ByteWriter& w, const Items& items, One&& one, size_t limit = std::numeric_limits<size_t>::max()) {
        const size_t count = items.size() < limit ? items.size() : limit;
        WriteCount<Count>(w, count);
        for (size_t i = 0; i < count; ++i) one(w, items[i]);
    }

    /// What a decoder accepts for a list's count (always give `max`: 0 refuses every item).
    /// `recordBytes` != 0: the list ends the message and the bytes left after the count must be
    /// exactly `count * recordBytes`.
    struct ListLimit {
        uint32_t min = 0;
        uint32_t max = 0;
        size_t recordBytes = 0;
    };

    /// `count` items into `out` (cleared first), each by `one(ByteReader&, T&)`; false at the first
    /// item `one` refuses.
    template <typename T, typename One>
    bool ReadItems(ByteReader& in, uint32_t count, std::vector<T>& out, One&& one) {
        out.clear();
        for (uint32_t i = 0; i < count; ++i) {
            T item{};
            if (!one(in, item)) return false;
            out.push_back(std::move(item));
        }
        return true;
    }

    /// A counted list as WriteList writes it: refuses a failed read and a count outside `limit`.
    template <typename Count, typename T, typename One>
    bool ReadList(ByteReader& in, std::vector<T>& out, const ListLimit& limit, One&& one) {
        const uint32_t count = ReadCount<Count>(in);
        if (in.Failed() || count < limit.min || count > limit.max) return false;
        if (limit.recordBytes != 0 && in.Remaining() != static_cast<size_t>(count) * limit.recordBytes) return false;
        return ReadItems(in, count, out, std::forward<One>(one));
    }
}

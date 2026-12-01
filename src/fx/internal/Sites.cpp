module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <span>
#include <tuple>
#include <unordered_map>
#include <vector>

module vortex.fx;

namespace vortex::fx {

    namespace {
        constexpr int64_t kBias = 1 << 20;
        constexpr uint64_t kMask = (1ull << 21) - 1;

        int64_t FloorDiv(int64_t a, int64_t b) { return a >= 0 ? a / b : -((-a + b - 1) / b); }
    }

    uint64_t SiteKey(const glm::ivec3& v) {
        // y first, so the key orders sites bottom to top, then z, then x.
        const uint64_t x = static_cast<uint64_t>(static_cast<int64_t>(v.x) + kBias) & kMask;
        const uint64_t y = static_cast<uint64_t>(static_cast<int64_t>(v.y) + kBias) & kMask;
        const uint64_t z = static_cast<uint64_t>(static_cast<int64_t>(v.z) + kBias) & kMask;
        return (y << 42) | (z << 21) | x;
    }

    glm::ivec3 SiteVoxel(uint64_t key) {
        const int64_t x = static_cast<int64_t>(key & kMask) - kBias;
        const int64_t z = static_cast<int64_t>((key >> 21) & kMask) - kBias;
        const int64_t y = static_cast<int64_t>((key >> 42) & kMask) - kBias;
        return {static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(z)};
    }

    EffectSites::EffectSites(uint32_t capacity) : m_Capacity(capacity) { m_Sites.reserve(std::min<uint32_t>(capacity, 4096u)); }

    bool EffectSites::Set(const glm::ivec3& voxel, SiteKind kind, uint8_t heat, double expires) {
        if (kind == SiteKind::None) {
            Erase(voxel);
            return true;
        }
        const uint64_t key = SiteKey(voxel);
        auto it = m_Sites.find(key);
        if (it != m_Sites.end()) {
            --m_Counts[static_cast<uint32_t>(it->second.kind)];
            it->second = Entry{kind, heat, expires};
            ++m_Counts[static_cast<uint32_t>(kind)];
            if (expires > 0.0) PushDue(key, expires);
            return true;
        }
        if (m_Sites.size() >= m_Capacity) {
            ++m_Refused;
            return false;
        }
        m_Sites.emplace(key, Entry{kind, heat, expires});
        ++m_Counts[static_cast<uint32_t>(kind)];
        if (expires > 0.0) PushDue(key, expires);
        return true;
    }

    void EffectSites::Erase(const glm::ivec3& voxel) {
        const auto it = m_Sites.find(SiteKey(voxel));
        if (it == m_Sites.end()) return;
        --m_Counts[static_cast<uint32_t>(it->second.kind)];
        m_Sites.erase(it);
    }

    SiteKind EffectSites::KindAt(const glm::ivec3& voxel) const {
        const auto it = m_Sites.find(SiteKey(voxel));
        return it == m_Sites.end() ? SiteKind::None : it->second.kind;
    }

    void EffectSites::PushDue(uint64_t key, double expires) {
        // Stale entries (a site replaced or erased since) stay until they come due; when they outnumber the sites,
        // the queue is rebuilt from the live expiries so it never grows past twice the capacity.
        if (m_Due.size() >= 2u * static_cast<size_t>(m_Capacity)) {
            m_Due.clear();
            for (const auto& [k, entry] : m_Sites)
                if (entry.expires > 0.0) m_Due.push_back({entry.expires, k});
            std::make_heap(m_Due.begin(), m_Due.end(), std::greater<>());
        }
        m_Due.push_back({expires, key});
        std::push_heap(m_Due.begin(), m_Due.end(), std::greater<>());
    }

    void EffectSites::Expire(double now) {
        while (!m_Due.empty() && m_Due.front().expires <= now) {
            const Due due = m_Due.front();
            std::pop_heap(m_Due.begin(), m_Due.end(), std::greater<>());
            m_Due.pop_back();
            // Only the entry that still carries this expiry: a site set again since has its own queue entry.
            const auto it = m_Sites.find(due.key);
            if (it == m_Sites.end() || it->second.expires != due.expires) continue;
            --m_Counts[static_cast<uint32_t>(it->second.kind)];
            m_Sites.erase(it);
        }
    }

    void EffectSites::Clear() {
        m_Sites.clear();
        m_Due.clear();
        for (uint32_t& c : m_Counts) c = 0;
    }

    void EffectSites::Nearest(const glm::ivec3& viewer, int32_t radius, uint32_t kinds, uint32_t max, std::vector<Site>& out) const {
        out.clear();
        if (max == 0 || radius < 0) return;
        struct Candidate {
            int64_t d2;
            uint64_t key;
            Entry entry;
        };
        static thread_local std::vector<Candidate> candidates;
        candidates.clear();
        const int64_t r2 = static_cast<int64_t>(radius) * radius;
        for (const auto& [key, entry] : m_Sites) {
            if ((kinds & SiteBit(entry.kind)) == 0) continue;
            const glm::ivec3 v = SiteVoxel(key);
            const int64_t dx = v.x - viewer.x, dy = v.y - viewer.y, dz = v.z - viewer.z;
            const int64_t d2 = dx * dx + dy * dy + dz * dz;
            if (d2 > r2) continue;
            candidates.push_back({d2, key, entry});
        }
        const auto less = [](const Candidate& a, const Candidate& b) { return std::tie(a.d2, a.key) < std::tie(b.d2, b.key); };
        const size_t n = std::min<size_t>(max, candidates.size());
        std::partial_sort(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>(n), candidates.end(), less);
        out.reserve(n);
        for (size_t i = 0; i < n; ++i)
            out.push_back(Site{SiteVoxel(candidates[i].key), candidates[i].entry.kind, candidates[i].entry.heat, candidates[i].entry.expires});
    }

    void EffectSites::Clusters(const glm::ivec3& viewer, int32_t radius, uint32_t kinds, int32_t cellVoxels, uint32_t max,
                               std::vector<SiteCluster>& out) const {
        out.clear();
        if (max == 0 || radius < 0 || cellVoxels <= 0) return;
        struct Sum {
            uint32_t count = 0, heat = 0;
            glm::dvec3 sum{0.0};
            int32_t top = 0;
        };
        static thread_local std::unordered_map<uint64_t, Sum> cells;
        cells.clear();
        const int64_t r2 = static_cast<int64_t>(radius) * radius;
        for (const auto& [key, entry] : m_Sites) {
            if ((kinds & SiteBit(entry.kind)) == 0) continue;
            const glm::ivec3 v = SiteVoxel(key);
            const int64_t dx = v.x - viewer.x, dy = v.y - viewer.y, dz = v.z - viewer.z;
            if (dx * dx + dy * dy + dz * dz > r2) continue;
            const glm::ivec3 cell(static_cast<int32_t>(FloorDiv(v.x, cellVoxels)), static_cast<int32_t>(FloorDiv(v.y, cellVoxels)),
                                  static_cast<int32_t>(FloorDiv(v.z, cellVoxels)));
            Sum& s = cells[SiteKey(cell)];
            s.top = s.count == 0 ? v.y : std::max(s.top, v.y);
            ++s.count;
            s.heat += entry.heat;
            s.sum += glm::dvec3(v) + glm::dvec3(0.5);
        }
        out.reserve(cells.size());
        for (const auto& [key, s] : cells) {
            SiteCluster c;
            c.cell = SiteVoxel(key);
            c.count = s.count;
            c.heat = s.heat;
            c.centre = s.sum / static_cast<double>(s.count);
            c.top = s.top;
            out.push_back(c);
        }
        const glm::dvec3 eye = glm::dvec3(viewer) + glm::dvec3(0.5);
        const auto order = [&eye](const SiteCluster& a, const SiteCluster& b) {
            if (a.count != b.count) return a.count > b.count;
            const glm::dvec3 da = a.centre - eye, db = b.centre - eye;
            const double la = glm::dot(da, da), lb = glm::dot(db, db);
            if (la != lb) return la < lb;
            return SiteKey(a.cell) < SiteKey(b.cell);
        };
        std::sort(out.begin(), out.end(), order);
        if (out.size() > max) out.resize(max);
    }

    uint32_t TakeSpawns(float& carry, float rate, float dt, uint32_t cap) {
        if (!(rate > 0.0f) || !(dt > 0.0f) || !std::isfinite(rate * dt)) return 0;
        const float total = carry + rate * dt;
        const float whole = std::floor(total);
        if (whole >= static_cast<float>(cap)) {
            carry = 0.0f;
            return cap;
        }
        carry = total - whole;
        return static_cast<uint32_t>(whole);
    }

    void PickByWeight(std::span<const float> weights, uint32_t count, float phase, std::vector<uint32_t>& out) {
        out.clear();
        if (count == 0) return;
        double sum = 0.0;
        for (const float w : weights) sum += w > 0.0f ? static_cast<double>(w) : 0.0;
        if (!(sum > 0.0)) return;
        const double step = sum / static_cast<double>(count);
        double next = std::clamp(static_cast<double>(phase), 0.0, 0.999999) * step;
        double acc = 0.0;
        out.reserve(count);
        for (uint32_t i = 0; i < weights.size() && out.size() < count; ++i) {
            if (!(weights[i] > 0.0f)) continue;
            acc += static_cast<double>(weights[i]);
            while (next < acc && out.size() < count) {
                out.push_back(i);
                next += step;
            }
        }
    }
}

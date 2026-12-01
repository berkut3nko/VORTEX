module;

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

export module vortex.fx:sites;

export namespace vortex::fx {

    /// @brief What a lasting effect site looks like (fx-budget.md "Lasting sites"). Presentation only.
    enum class SiteKind : uint8_t {
        None = 0,
        Flame,      ///< a burning timber or leaf voxel: flames and embers, smoke over a large fire, a warm light
        Pitch,      ///< a burning pitch film: low flames
        Hot,        ///< hot metal or slag: heat wisps and a slow glow pulse
        Frost,      ///< ice, floe and rimed matter: cold glints
        Smoulder,   ///< charred timber just after its fire went out: thin smoke for a few seconds
    };
    inline constexpr uint32_t kSiteKindCount = 6;
    constexpr uint32_t SiteBit(SiteKind kind) { return 1u << static_cast<uint32_t>(kind); }

    /// @brief One site: a voxel, its look, a heat 0..255 (the burn stage's glow) and an expiry time (0: none).
    struct Site {
        glm::ivec3 voxel{0};
        SiteKind kind = SiteKind::None;
        uint8_t heat = 0;
        double expires = 0.0;
    };

    /// @brief The sites of `kinds` in one cube of `cellVoxels` (EffectSites::Clusters).
    struct SiteCluster {
        glm::ivec3 cell{0};        ///< cube coordinates (floor of voxel / cellVoxels)
        uint32_t count = 0;        ///< sites in the cube
        uint32_t heat = 0;         ///< sum of their heats
        glm::dvec3 centre{0.0};    ///< mean voxel coordinate (voxel units, voxel corners)
        int32_t top = 0;           ///< highest voxel row of the sites in the cube
    };

    /**
     * @brief The voxels that carry a lasting look (fire, pitch, hot metal, frost, smoulder), fed from the edits a peer
     * applied (fx-budget.md "Lasting sites"). Presentation only: nothing it holds decides a voxel, an op or a hash.
     * @details A fixed capacity: a site past it is refused and counted, never an old one evicted. Each frame the
     * caller asks for the nearest sites (emitters) and, less often, for clusters (lights, smoke).
     * Selections are deterministic: ties go by the voxel's key.
     */
    class EffectSites {
    public:
        explicit EffectSites(uint32_t capacity = 16384);

        /// @brief Sets or replaces the site at `voxel`; `SiteKind::None` erases it. False when the set is full.
        bool Set(const glm::ivec3& voxel, SiteKind kind, uint8_t heat = 255, double expires = 0.0);
        void Erase(const glm::ivec3& voxel);
        /// @brief The kind at `voxel`, None if no site.
        SiteKind KindAt(const glm::ivec3& voxel) const;
        /// @brief Removes every site whose expiry is set and at or before `now`. Visits only the due expiries (a
        /// queue by time), never the whole set: its cost per frame does not grow with the sites held.
        void Expire(double now);
        void Clear();

        uint32_t Size() const { return static_cast<uint32_t>(m_Sites.size()); }
        uint32_t Capacity() const { return m_Capacity; }
        /// @brief Sites refused because the set was full, since construction.
        uint64_t Refused() const { return m_Refused; }
        /// @brief Sites per kind now.
        uint32_t Count(SiteKind kind) const { return m_Counts[static_cast<uint32_t>(kind)]; }

        /// @brief At most `max` sites of `kinds` within `radius` voxels of `viewer`, nearest first (ties by key).
        void Nearest(const glm::ivec3& viewer, int32_t radius, uint32_t kinds, uint32_t max, std::vector<Site>& out) const;

        /// @brief Sites of `kinds` within `radius` voxels of `viewer`, grouped by cubes of `cellVoxels`: at most `max`
        /// clusters, the largest first (ties by the nearer cube, then the cube's key).
        void Clusters(const glm::ivec3& viewer, int32_t radius, uint32_t kinds, int32_t cellVoxels, uint32_t max,
                      std::vector<SiteCluster>& out) const;

    private:
        struct Entry {
            SiteKind kind = SiteKind::None;
            uint8_t heat = 0;
            double expires = 0.0;
        };
        struct Due {
            double expires;
            uint64_t key;
            bool operator>(const Due& o) const { return expires > o.expires; }
        };
        void PushDue(uint64_t key, double expires);

        std::unordered_map<uint64_t, Entry> m_Sites;
        /// Min-heap of expiries; an entry whose site was replaced or erased since is skipped when it comes due.
        std::vector<Due> m_Due;
        uint32_t m_Capacity;
        uint64_t m_Refused = 0;
        uint32_t m_Counts[kSiteKindCount]{};
    };

    /// @brief Packs a voxel (each axis within +-2^20) into the key EffectSites orders ties by.
    uint64_t SiteKey(const glm::ivec3& voxel);
    glm::ivec3 SiteVoxel(uint64_t key);

    /// @brief Spawns this frame for an average `rate` per second: floor(carry + rate * dt), at most `cap`; the rest
    /// stays in `carry` (dropped above the cap, so a slow frame never bursts).
    uint32_t TakeSpawns(float& carry, float rate, float dt, uint32_t cap);

    /// @brief Systematic sampling: `count` indices into `weights`, each index as often as its share of the sum (a
    /// site twice as hot gets twice the particles), starting at `phase` in [0, 1). Indices come in ascending order;
    /// zero or negative weights are never picked; nothing when the sum is 0.
    void PickByWeight(std::span<const float> weights, uint32_t count, float phase, std::vector<uint32_t>& out);
}

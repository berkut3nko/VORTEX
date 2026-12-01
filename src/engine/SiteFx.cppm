module;

#include <glm/glm.hpp>

#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

export module vortex.engine:sitefx;

import vortex.core;
import vortex.voxel;
import vortex.fx;
import vortex.graphics;
import vortex.sim;

export namespace vortex {

    /// @brief Caps of the lasting-site effects (fx-budget.md "Lasting sites"). Every count here is a hard cap.
    struct SiteFxBudget {
        uint32_t capacity = 16384;          ///< sites held; a site past it is refused and counted
        float radiusMetres = 40.0f;         ///< sites farther from the camera emit nothing
        uint32_t emitters = 96;             ///< nearest sites that emit, refreshed every `refreshSeconds`
        float refreshSeconds = 0.1f;
        float clusterSeconds = 0.25f;       ///< lights and smoke are chosen this often
        float spawnsPerSecond = 720.0f;     ///< steady particles a second, all sites together
        uint32_t spawnsPerFrame = 24;       ///< and in one frame
        float smokePerSecond = 36.0f;       ///< smoke puffs a second, all fires together
        uint32_t smokeClusters = 6;
        uint32_t smokeMinSites = 24;        ///< burning sites in a 2 m cube before it smokes
        uint32_t lights = 4;                ///< effect lights from fires and hot metal (merged with blasts into 8)
        uint32_t burstsPerFeed = 48;        ///< one-shot bursts (ignite, burnout, quench, frost forming) per fed edit list
        float smoulderSeconds = 6.0f;       ///< thin smoke over charred timber after its fire went out
    };

    /// @brief The run's numbers of the lasting-site effects (the `FxSites:` exit line).
    struct SiteFxStats {
        uint32_t sitesMax = 0;
        std::array<uint32_t, fx::kSiteKindCount> kindMax{};
        uint64_t refused = 0;
        uint64_t spawns = 0, smoke = 0, bursts = 0;
        uint32_t spawnsPerSecondMax = 0;
        uint32_t lightsMax = 0;
        RunStats updateMs;
    };

    /**
     * @brief Lasting looks of spreading magic (fx-budget.md "Lasting sites"): flames and embers on burning voxels by
     * their stage, smoke over a large fire, warm effect lights, smoke over fresh char, heat wisps over hot metal and
     * slag, cold glints and sinking mist over ice and rime, and one-shot bursts where a look begins or ends.
     * @details Fed with the edits a peer applied (Engine::PresentSpread, Engine::PresentBlast), so a session client
     * shows what its own applied operations made. Each frame it checks its nearest sites against the world (a site
     * whose voxel changed without an edit it saw is corrected), spawns under fixed caps and adds its lights.
     * Presentation only: it reads the world, never writes it.
     */
    class SiteEffects {
    public:
        explicit SiteEffects(const SiteFxBudget& budget = {});

        /// @brief Notes the looks the edits begin or end and spawns their one-shot bursts.
        /// @param bursts false for edits that only clear sites (a carve through a fire: its debris is the picture).
        void Feed(sim::Simulation& sim, std::span<const voxel::VoxelEdit> edits, bool bursts, fx::ParticleSystem& particles);
        /// @brief Steady emission near `camera`, the light and smoke choice, expiry. Call once per frame.
        void Update(sim::Simulation& sim, const glm::dvec3& camera, float dt, fx::ParticleSystem& particles);
        /// @brief Appends this frame's effect lights.
        void AppendLights(std::vector<graphics::PointLight>& lights) const;

        const fx::EffectSites& Sites() const { return m_Sites; }
        const SiteFxStats& Stats() const { return m_Stats; }
        const SiteFxBudget& Budget() const { return m_Budget; }
        /// @brief Whether any site was ever held (the exit line is written only then).
        bool Used() const { return m_Stats.sitesMax > 0; }

    private:
        struct Look {
            fx::SiteKind kind = fx::SiteKind::None;
            uint8_t heat = 0;
            bool charred = false;   ///< charred timber: a smoulder site when its fire just went out
            bool air = false;
        };
        struct Emitter {
            fx::Site site;
            glm::dvec3 position{0.0};   ///< world metres: the middle of its open face
            glm::vec3 normal{0.0f, 1.0f, 0.0f};
        };
        struct FireLight {
            glm::dvec3 position{0.0};
            glm::vec3 color{1.0f};
            float intensity = 0.0f, radius = 0.0f;
            glm::dvec3 clipMin{0.0}, clipMax{0.0};
            float phase = 0.0f;
        };

        void BuildLooks(sim::Simulation& sim);
        void RefreshEmitters(sim::Simulation& sim, const glm::dvec3& camera);
        void RefreshClusters(sim::Simulation& sim, const glm::dvec3& camera);
        float Random();

        SiteFxBudget m_Budget;
        fx::EffectSites m_Sites;
        std::array<Look, 256> m_Looks{};
        bool m_LooksBuilt = false;
        double m_Time = 0.0;
        double m_NextRefresh = 0.0, m_NextClusters = 0.0;
        std::vector<fx::Site> m_Nearest;
        std::vector<Emitter> m_Emitters;
        std::vector<float> m_Weights;
        std::vector<uint32_t> m_Picks;
        std::vector<fx::SiteCluster> m_Clusters;
        struct Smoke {
            glm::dvec3 position{0.0};
            float rate = 0.0f;
            float spread = 0.5f;
        };
        std::vector<Smoke> m_Smoke;
        std::vector<FireLight> m_Lights;
        std::vector<graphics::PointLight> m_FrameLights;
        float m_Carry = 0.0f, m_SmokeCarry = 0.0f;
        uint64_t m_Seed = 0x9e3779b97f4a7c15ull;
        double m_SecondStart = 0.0;
        uint32_t m_SecondSpawns = 0;
        SiteFxStats m_Stats;
    };

    /// @brief The `FxSites:` exit line.
    std::string FormatSiteFxLine(const SiteFxStats& stats, const SiteFxBudget& budget);
}

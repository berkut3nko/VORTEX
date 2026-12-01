module;

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

module vortex.engine;

namespace vortex {

    namespace {
        using fx::SiteKind;

        constexpr uint32_t kFireKinds = fx::SiteBit(SiteKind::Flame) | fx::SiteBit(SiteKind::Pitch);
        constexpr uint32_t kAllKinds = kFireKinds | fx::SiteBit(SiteKind::Hot) | fx::SiteBit(SiteKind::Frost) | fx::SiteBit(SiteKind::Smoulder);
        /// The cube a light or a smoke column stands for: 16 voxels (2 m at 0.125 m).
        constexpr int32_t kClusterVoxels = 16;
        /// Steady emission pauses while the pool is this full: blasts keep their particles.
        constexpr float kPoolPause = 0.75f;

        fx::EmitterDesc Tongue(float heat) {
            // A flame tongue: an additive soft sprite that rises and shrinks; hotter stages burn taller and brighter.
            fx::EmitterDesc d = fx::effects::Flame();
            d.particle.colorStart = glm::vec4(glm::mix(glm::vec3(1.0f, 0.42f, 0.1f), glm::vec3(1.0f, 0.72f, 0.3f), heat), 1.0f);
            d.particle.colorEnd = glm::vec4(0.7f, 0.08f, 0.02f, 0.0f);
            d.particle.sizeStart = 0.12f + 0.16f * heat;
            d.particle.sizeEnd = 0.03f;
            d.particle.lifetime = 0.35f + 0.4f * heat;
            d.particle.emissive = 3.0f + 3.0f * heat;
            d.positionJitter = glm::vec3(0.06f, 0.02f, 0.06f);
            d.speedMin = 0.5f + 0.5f * heat;
            d.speedMax = 1.0f + 1.2f * heat;
            d.spread = 0.3f;
            return d;
        }

        fx::EmitterDesc Ember() {
            // An ember: a spark that rises on the fire's draught, slows and drifts down as it cools.
            fx::EmitterDesc d = fx::effects::Sparks(glm::vec3(1.0f, 0.55f, 0.18f));
            d.particle.gravity = 0.12f;
            d.particle.drag = 1.2f;
            d.particle.lifetime = 1.6f;
            d.particle.sizeStart = 0.025f;
            d.particle.sizeEnd = 0.01f;
            d.particle.emissive = 8.0f;
            d.particle.flags = fx::ParticleFlag_Additive | fx::ParticleFlag_Unlit;
            d.spread = 0.5f;
            d.speedMin = 1.2f;
            d.speedMax = 2.8f;
            d.positionJitter = glm::vec3(0.06f);
            return d;
        }

        fx::EmitterDesc Wisp(const glm::vec3& color, float alpha, float size, float lifetime) {
            // A soft smoke wisp: smouldering char, steam, cooling metal.
            fx::EmitterDesc d = fx::effects::Smoke();
            d.particle.colorStart = glm::vec4(color, alpha);
            d.particle.colorEnd = glm::vec4(color * 1.3f, 0.0f);
            d.particle.sizeStart = size;
            d.particle.sizeEnd = size * 4.0f;
            d.particle.lifetime = lifetime;
            d.speedMin = 0.3f;
            d.speedMax = 0.8f;
            d.positionJitter = glm::vec3(0.05f);
            return d;
        }

        fx::EmitterDesc FireSmoke() {
            // The column over a large fire: dark, broad and slow.
            fx::EmitterDesc d = fx::effects::Smoke();
            d.particle.colorStart = glm::vec4(0.035f, 0.032f, 0.03f, 0.4f);
            d.particle.colorEnd = glm::vec4(0.12f, 0.12f, 0.125f, 0.0f);
            d.particle.sizeStart = 0.45f;
            d.particle.sizeEnd = 1.6f;
            d.particle.lifetime = 3.5f;
            d.particle.gravity = -0.18f;
            d.speedMin = 0.6f;
            d.speedMax = 1.4f;
            d.spread = 0.35f;
            return d;
        }

        fx::EmitterDesc HeatMote() {
            // Heat over hot metal and slag: a faint orange mote that rises slowly and fades.
            fx::EmitterDesc d = fx::effects::Magic(glm::vec3(1.0f, 0.38f, 0.1f));
            d.particle.sizeStart = 0.05f;
            d.particle.sizeEnd = 0.015f;
            d.particle.lifetime = 0.9f;
            d.particle.gravity = -0.08f;
            d.particle.emissive = 3.0f;
            d.direction = glm::vec3(0.0f, 1.0f, 0.0f);
            d.spread = 0.4f;
            d.speedMin = 0.3f;
            d.speedMax = 0.7f;
            d.positionJitter = glm::vec3(0.05f, 0.0f, 0.05f);
            return d;
        }

        fx::EmitterDesc Glint() {
            // A cold glint on ice or rime: a tiny white-blue twinkle that stays where it lit.
            fx::EmitterDesc d = fx::effects::Magic(glm::vec3(0.75f, 0.9f, 1.0f));
            d.particle.sizeStart = 0.045f;
            d.particle.sizeEnd = 0.0f;
            d.particle.lifetime = 0.35f;
            d.particle.gravity = 0.0f;
            d.particle.emissive = 4.0f;
            d.speedMin = 0.0f;
            d.speedMax = 0.05f;
            d.positionJitter = glm::vec3(0.05f);
            return d;
        }

        fx::EmitterDesc ColdMist() {
            // Cold air off ice: a pale, thin disc that sinks and spreads.
            fx::EmitterDesc d = fx::effects::Dust(glm::vec3(0.82f, 0.9f, 0.98f));
            d.particle.colorStart = glm::vec4(0.82f, 0.9f, 0.98f, 0.16f);
            d.particle.colorEnd = glm::vec4(0.9f, 0.95f, 1.0f, 0.0f);
            d.particle.sizeStart = 0.18f;
            d.particle.sizeEnd = 0.6f;
            d.particle.lifetime = 1.6f;
            d.particle.gravity = 0.03f;
            d.direction = glm::vec3(0.0f, -1.0f, 0.0f);
            d.spread = 1.2f;
            d.speedMin = 0.05f;
            d.speedMax = 0.25f;
            return d;
        }

        fx::EmitterDesc FrostForm() {
            // Frost forming: pale crystals that burst out and settle.
            fx::EmitterDesc d = fx::effects::Magic(glm::vec3(0.7f, 0.88f, 1.0f));
            d.particle.sizeStart = 0.06f;
            d.particle.sizeEnd = 0.01f;
            d.particle.lifetime = 0.7f;
            d.particle.gravity = 0.15f;
            d.particle.emissive = 3.0f;
            d.speedMin = 0.3f;
            d.speedMax = 1.0f;
            d.positionJitter = glm::vec3(0.06f);
            return d;
        }

        fx::EmitterDesc Steam() { return Wisp(glm::vec3(0.82f, 0.84f, 0.86f), 0.4f, 0.2f, 1.4f); }

        float Flicker(double t, float phase) {
            const float a = static_cast<float>(std::sin(t * 11.0 + phase));
            const float b = static_cast<float>(std::sin(t * 23.7 + 2.3 * phase));
            return 0.82f + 0.18f * (0.6f * a + 0.4f * b);
        }
    }

    SiteEffects::SiteEffects(const SiteFxBudget& budget) : m_Budget(budget), m_Sites(budget.capacity) {}

    float SiteEffects::Random() {
        // Presentation noise (xorshift): never feeds back into a decision.
        m_Seed ^= m_Seed << 13;
        m_Seed ^= m_Seed >> 7;
        m_Seed ^= m_Seed << 17;
        return static_cast<float>((m_Seed >> 40) & 0xFFFFFFu) / 16777216.0f;
    }

    void SiteEffects::BuildLooks(sim::Simulation& sim) {
        m_LooksBuilt = true;
        const voxel::MaterialLibrary& materials = sim.Materials();
        const voxel::WorldMaterials& ids = sim.WorldMaterialIds();
        m_Looks[0].air = true;
        for (uint32_t id = 1; id < 256; ++id) {
            const voxel::Material& m = materials.Get(voxel::kWorldPalette, static_cast<uint8_t>(id));
            const std::string_view name = materials.Name(voxel::kWorldPalette, static_cast<uint8_t>(id));
            Look& look = m_Looks[id];
            if ((m.flags & voxel::MaterialFlag_Burning) != 0) {
                // The glow of the stage: kindle stages 1-4, burn stages 5 down to 1.5, pitch 2 down to 0.8.
                const bool film = (m.flags & voxel::MaterialFlag_Film) != 0;
                look.kind = film ? SiteKind::Pitch : SiteKind::Flame;
                look.heat = static_cast<uint8_t>(std::clamp(m.emissive / (film ? 2.0f : 5.0f), 0.1f, 1.0f) * 255.0f);
            } else if ((m.flags & voxel::MaterialFlag_Hot) != 0) {
                look.kind = SiteKind::Hot;
                look.heat = static_cast<uint8_t>(std::clamp(m.emissive / 5.0f, 0.1f, 1.0f) * 255.0f);
            } else if (id == ids.ice || id == ids.floe || name.ends_with("_rimed")) {
                look.kind = SiteKind::Frost;
                look.heat = 255;
            }
            look.charred = id == ids.charredWood;
        }
    }

    void SiteEffects::Feed(sim::Simulation& sim, std::span<const voxel::VoxelEdit> edits, bool bursts, fx::ParticleSystem& particles) {
        if (edits.empty()) return;
        if (!m_LooksBuilt) BuildLooks(sim);
        const voxel::World& world = sim.World();
        uint32_t budget = bursts ? m_Budget.burstsPerFeed : 0u;
        // One-shot pictures where a look begins or ends; a stride spreads a large edit list's bursts over all of it.
        const size_t stride = std::max<size_t>(1, edits.size() / std::max<size_t>(1, m_Budget.burstsPerFeed));
        static const fx::EmitterDesc kFlame = Tongue(0.8f), kEmber = Ember(), kSteam = Steam(), kFrost = FrostForm(),
                                     kSparks = fx::effects::Sparks(glm::vec3(1.0f, 0.5f, 0.15f));
        for (size_t i = 0; i < edits.size(); ++i) {
            const voxel::VoxelEdit& e = edits[i];
            const Look& before = m_Looks[e.oldId];
            const Look& after = m_Looks[e.newId];
            if (after.kind != SiteKind::None) {
                m_Sites.Set(e.voxel, after.kind, after.heat);
            } else if (after.charred && (before.kind == SiteKind::Flame)) {
                m_Sites.Set(e.voxel, SiteKind::Smoulder, 255, m_Time + m_Budget.smoulderSeconds);
            } else {
                m_Sites.Erase(e.voxel);
            }
            if (budget == 0 || before.kind == after.kind || i % stride != 0) continue;
            const glm::dvec3 centre = world.VoxelCenter(e.voxel);
            const double vs = static_cast<double>(world.VoxelSize());
            const fx::EmitterDesc* desc = nullptr;
            glm::dvec3 at = centre;
            uint32_t count = 2;
            const bool wasFire = before.kind == SiteKind::Flame || before.kind == SiteKind::Pitch;
            if (after.kind == SiteKind::Flame || after.kind == SiteKind::Pitch) {
                desc = &kFlame;   // ignition: a small flare
                at += glm::dvec3(0.0, 0.5 * vs, 0.0);
                count = 3;
            } else if (wasFire && (after.air || after.charred)) {
                desc = &kEmber;   // burnout: embers and ash rise
            } else if ((wasFire || before.kind == SiteKind::Hot) && after.kind != SiteKind::Hot) {
                desc = &kSteam;   // quenched or cooled: a hiss of steam
                count = 1;
            } else if (after.kind == SiteKind::Frost) {
                desc = &kFrost;   // frost forming
            } else if (after.kind == SiteKind::Hot) {
                desc = &kSparks;  // metal heating
            } else if (before.kind == SiteKind::Frost && !after.air) {
                desc = &kSteam;   // thawed
                count = 1;
            }
            if (desc == nullptr) continue;
            particles.Burst(*desc, at, count);
            m_Stats.bursts += count;
            --budget;
        }
        m_Stats.sitesMax = std::max(m_Stats.sitesMax, m_Sites.Size());
        m_Stats.refused = m_Sites.Refused();
        for (uint32_t k = 0; k < fx::kSiteKindCount; ++k)
            m_Stats.kindMax[k] = std::max(m_Stats.kindMax[k], m_Sites.Count(static_cast<SiteKind>(k)));
    }

    void SiteEffects::RefreshEmitters(sim::Simulation& sim, const glm::dvec3& camera) {
        const voxel::World& world = sim.World();
        const double vs = static_cast<double>(world.VoxelSize());
        const int32_t radius = static_cast<int32_t>(std::ceil(m_Budget.radiusMetres / vs));
        m_Sites.Nearest(world.WorldToVoxel(camera), radius, kAllKinds, m_Budget.emitters, m_Nearest);
        m_Emitters.clear();
        static constexpr std::array<glm::ivec3, 6> kFaces{glm::ivec3(0, 1, 0),  glm::ivec3(1, 0, 0),  glm::ivec3(-1, 0, 0),
                                                         glm::ivec3(0, 0, 1),  glm::ivec3(0, 0, -1), glm::ivec3(0, -1, 0)};
        for (const fx::Site& site : m_Nearest) {
            // The world decides: a voxel that changed by an edit this set never saw (a cooling, an expiry) is corrected.
            const uint8_t id = world.GetVoxel(site.voxel);
            const Look& look = m_Looks[id];
            if (site.kind == SiteKind::Smoulder) {
                if (!look.charred) {
                    m_Sites.Erase(site.voxel);
                    continue;
                }
            } else if (look.kind != site.kind) {
                if (look.kind == SiteKind::None) m_Sites.Erase(site.voxel);
                else m_Sites.Set(site.voxel, look.kind, look.heat);
                continue;
            }
            // Flames and smoke leave by the top face if it is open, else by a side; frost shows on any open face.
            // A site with no open face (inside a burning wall) emits nothing.
            const size_t faces = site.kind == SiteKind::Frost ? 6 : 5;
            for (size_t f = 0; f < faces; ++f) {
                if (world.GetVoxel(site.voxel + kFaces[f]) != 0) continue;
                Emitter e;
                e.site = site;
                e.site.heat = site.kind == SiteKind::Smoulder ? site.heat : look.heat;
                e.normal = glm::vec3(kFaces[f]);
                e.position = world.VoxelCenter(site.voxel) + glm::dvec3(kFaces[f]) * (0.5 * vs);
                m_Emitters.push_back(e);
                break;
            }
        }
        m_Weights.resize(m_Emitters.size());
        for (size_t i = 0; i < m_Emitters.size(); ++i) {
            const float heat = static_cast<float>(m_Emitters[i].site.heat) / 255.0f;
            switch (m_Emitters[i].site.kind) {
                case SiteKind::Flame: m_Weights[i] = 0.5f + 1.5f * heat; break;
                case SiteKind::Pitch: m_Weights[i] = 0.4f + 0.6f * heat; break;
                case SiteKind::Hot: m_Weights[i] = 0.25f * heat; break;
                case SiteKind::Frost: m_Weights[i] = 0.08f; break;
                case SiteKind::Smoulder: m_Weights[i] = 0.25f; break;
                default: m_Weights[i] = 0.0f; break;
            }
        }
    }

    void SiteEffects::RefreshClusters(sim::Simulation& sim, const glm::dvec3& camera) {
        const voxel::World& world = sim.World();
        const double vs = static_cast<double>(world.VoxelSize());
        const int32_t radius = static_cast<int32_t>(std::ceil(m_Budget.radiusMetres / vs));
        const glm::ivec3 viewer = world.WorldToVoxel(camera);
        const glm::dvec3 origin = world.VoxelToWorld(glm::ivec3(0));
        m_Lights.clear();
        m_Smoke.clear();
        const auto toWorld = [&](const glm::dvec3& v) { return origin + v * vs; };
        const auto addLight = [&](const fx::SiteCluster& c, const glm::vec3& color, float intensity, float range) {
            FireLight light;
            light.position = toWorld(glm::dvec3(c.centre.x, static_cast<double>(c.top) + 1.0 + 0.5 / vs, c.centre.z));
            light.color = color;
            light.intensity = intensity;
            light.radius = range;
            light.phase = static_cast<float>((c.cell.x * 73856093) ^ (c.cell.y * 19349663) ^ (c.cell.z * 83492791)) * 1.0e-6f;
            // The axis clip box, as a blast flash's: the first wall along each axis ends the light.
            for (int axis = 0; axis < 3; ++axis)
                for (int side = 0; side < 2; ++side) {
                    glm::vec3 direction(0.0f);
                    direction[axis] = side == 0 ? -1.0f : 1.0f;
                    const voxel::WorldRayHit hit = world.Raycast(light.position, direction, range);
                    const double extent = hit.hit ? hit.distance + 0.5 * vs : range;
                    (side == 0 ? light.clipMin : light.clipMax)[axis] = light.position[axis] + (side == 0 ? -extent : extent);
                }
            m_Lights.push_back(light);
        };
        // Fires: the largest clusters light their surroundings and smoke.
        m_Sites.Clusters(viewer, radius, kFireKinds, kClusterVoxels, std::max(m_Budget.lights, m_Budget.smokeClusters), m_Clusters);
        for (const fx::SiteCluster& c : m_Clusters) {
            const float heat = static_cast<float>(c.heat) / 255.0f;
            if (m_Lights.size() < m_Budget.lights)
                addLight(c, glm::vec3(1.0f, 0.5f, 0.18f), std::min(2.0f + 1.6f * std::sqrt(heat), 24.0f),
                         std::clamp(2.0f + 0.25f * std::sqrt(static_cast<float>(c.count)), 2.0f, 7.0f));
            if (m_Smoke.size() < m_Budget.smokeClusters && c.count >= m_Budget.smokeMinSites) {
                Smoke smoke;
                smoke.position = toWorld(glm::dvec3(c.centre.x, static_cast<double>(c.top) + 2.0, c.centre.z));
                smoke.rate = 2.0f + 10.0f * std::min(static_cast<float>(c.count), 400.0f) / 400.0f;
                smoke.spread = static_cast<float>(0.25 * kClusterVoxels * vs);
                m_Smoke.push_back(smoke);
            }
        }
        // Hot metal and slag: a dim red light for a large hot surface, after the fires.
        if (m_Lights.size() < m_Budget.lights) {
            m_Sites.Clusters(viewer, radius, fx::SiteBit(SiteKind::Hot), kClusterVoxels, m_Budget.lights - static_cast<uint32_t>(m_Lights.size()),
                             m_Clusters);
            for (const fx::SiteCluster& c : m_Clusters) {
                if (c.count < 16) break;
                addLight(c, glm::vec3(1.0f, 0.3f, 0.08f), std::min(0.8f * std::sqrt(static_cast<float>(c.heat) / 255.0f), 8.0f), 3.0f);
                m_Lights.back().phase = -1.0f;   // a slow pulse, no flicker
            }
        }
    }

    void SiteEffects::Update(sim::Simulation& sim, const glm::dvec3& camera, float dt, fx::ParticleSystem& particles) {
        const auto start = std::chrono::steady_clock::now();
        m_Time += static_cast<double>(dt);
        m_FrameLights.clear();
        if (m_Sites.Size() == 0 && m_Lights.empty()) return;
        if (!m_LooksBuilt) BuildLooks(sim);
        m_Sites.Expire(m_Time);
        // The two scans over every site never share a frame: a cluster pass due with an emitter refresh waits one frame.
        bool scanned = false;
        if (m_Time >= m_NextRefresh) {
            m_NextRefresh = m_Time + m_Budget.refreshSeconds;
            RefreshEmitters(sim, camera);
            scanned = true;
        }
        if (!scanned && m_Time >= m_NextClusters) {
            m_NextClusters = m_Time + m_Budget.clusterSeconds;
            RefreshClusters(sim, camera);
        }

        const bool poolFree = static_cast<float>(particles.AliveCount()) < kPoolPause * static_cast<float>(particles.Capacity());
        uint32_t spawned = 0;
        if (poolFree && !m_Emitters.empty()) {
            float rate = 0.0f;
            for (const float w : m_Weights) rate += w;
            rate = std::min(rate * 10.0f, m_Budget.spawnsPerSecond);
            const uint32_t n = fx::TakeSpawns(m_Carry, rate, dt, m_Budget.spawnsPerFrame);
            fx::PickByWeight(m_Weights, n, Random(), m_Picks);
            static const fx::EmitterDesc kEmber = Ember(), kHeat = HeatMote(), kGlint = Glint(), kMist = ColdMist(),
                                         kSmoulder = Wisp(glm::vec3(0.16f, 0.15f, 0.14f), 0.3f, 0.12f, 2.4f);
            for (const uint32_t index : m_Picks) {
                const Emitter& e = m_Emitters[index];
                const float heat = static_cast<float>(e.site.heat) / 255.0f;
                const float roll = Random();
                switch (e.site.kind) {
                    case SiteKind::Flame:
                        // Kindle stages (heat rising to 0.8) are mostly tongues; late burn stages mostly embers.
                        if (roll < 0.2f + 0.3f * (1.0f - heat)) spawned += particles.Burst(kEmber, e.position, 1);
                        else spawned += particles.Burst(Tongue(heat), e.position, 1);
                        break;
                    case SiteKind::Pitch: spawned += particles.Burst(Tongue(0.35f * heat), e.position, 1); break;
                    case SiteKind::Hot: spawned += particles.Burst(kHeat, e.position, 1); break;
                    case SiteKind::Frost:
                        spawned += particles.Burst(roll < 0.7f ? kGlint : kMist, e.position + glm::dvec3(e.normal) * 0.02, 1);
                        break;
                    case SiteKind::Smoulder: spawned += particles.Burst(kSmoulder, e.position, 1); break;
                    default: break;
                }
            }
            // Smoke over the large fires, shared by them in turn.
            float smokeRate = 0.0f;
            for (const Smoke& s : m_Smoke) smokeRate += s.rate;
            smokeRate = std::min(smokeRate, m_Budget.smokePerSecond);
            const uint32_t puffs = fx::TakeSpawns(m_SmokeCarry, smokeRate, dt, 4);
            if (puffs > 0 && !m_Smoke.empty()) {
                static fx::EmitterDesc smoke = FireSmoke();
                for (uint32_t p = 0; p < puffs; ++p) {
                    const Smoke& s = m_Smoke[static_cast<size_t>(Random() * static_cast<float>(m_Smoke.size())) % m_Smoke.size()];
                    smoke.positionJitter = glm::vec3(s.spread, 0.2f, s.spread);
                    m_Stats.smoke += particles.Burst(smoke, s.position, 1);
                }
            }
        }
        m_Stats.spawns += spawned;
        if (m_Time - m_SecondStart >= 1.0) {
            m_Stats.spawnsPerSecondMax = std::max(m_Stats.spawnsPerSecondMax, m_SecondSpawns);
            m_SecondSpawns = 0;
            m_SecondStart = m_Time;
        }
        m_SecondSpawns += spawned;

        for (const FireLight& light : m_Lights) {
            graphics::PointLight p;
            p.position = light.position;
            p.color = light.color;
            const float wave = light.phase < 0.0f ? 0.85f + 0.15f * static_cast<float>(std::sin(m_Time * 2.0)) : Flicker(m_Time, light.phase);
            p.intensity = light.intensity * wave;
            p.radius = light.radius;
            p.effect = true;
            p.clipMin = light.clipMin;
            p.clipMax = light.clipMax;
            m_FrameLights.push_back(p);
        }
        m_Stats.lightsMax = std::max(m_Stats.lightsMax, static_cast<uint32_t>(m_FrameLights.size()));
        m_Stats.updateMs.Add(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
    }

    void SiteEffects::AppendLights(std::vector<graphics::PointLight>& lights) const {
        lights.insert(lights.end(), m_FrameLights.begin(), m_FrameLights.end());
    }

    std::string FormatSiteFxLine(const SiteFxStats& s, const SiteFxBudget& b) {
        const auto k = [&s](SiteKind kind) { return s.kindMax[static_cast<size_t>(kind)]; };
        return std::format("FxSites: {} sites max (flame {}, pitch {}, hot {}, frost {}, smoulder {}), {} refused; {} steady particles "
                           "(max {}/s), {} smoke, {} burst particles; {} lights max; update p50 {:.3f} ms, max {:.3f} ms over {} frames "
                           "(caps: {} sites, {} emitters within {:.0f} m, {:.0f}/s, {} lights)",
                           s.sitesMax, k(SiteKind::Flame), k(SiteKind::Pitch), k(SiteKind::Hot), k(SiteKind::Frost), k(SiteKind::Smoulder),
                           s.refused, s.spawns, s.spawnsPerSecondMax, s.smoke, s.bursts, s.lightsMax, s.updateMs.Percentile(50),
                           s.updateMs.Max(), s.updateMs.Count(), b.capacity, b.emitters, b.radiusMetres, b.spawnsPerSecond, b.lights);
    }
}

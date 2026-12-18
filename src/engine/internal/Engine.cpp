module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

module vortex.engine;

namespace vortex {

    void EngineConfig::ApplyCommandLine(const CommandLine& args) {
        if (args.Has("--headless")) {
            headless = true;
            render.eyeAdaptation = false;   // exposure.md [eye-2]: stable pictures in every gate; --eye-adaptation turns it on
        }
        if (args.Has("--eye-adaptation")) render.eyeAdaptation = true;
        if (args.Has("--validation")) validation = true;
        if (args.Has("--no-audio")) audioOutput = audio::AudioOutput::Off;
        exitAfterFrames = static_cast<uint32_t>(args.GetInt("--frames", static_cast<int>(exitAfterFrames)));
        screenshotPath = args.GetString("--screenshot", screenshotPath);
        width = static_cast<uint32_t>(args.GetInt("--width", static_cast<int>(width)));
        height = static_cast<uint32_t>(args.GetInt("--height", static_cast<int>(height)));
        render.renderScale = args.GetFloat("--scale", render.renderScale);
        render.ambientDistance = args.GetFloat("--ao-distance", render.ambientDistance);
        if (args.Has("--no-shadows")) render.sunShadows = false;
        if (args.Has("--no-ao")) render.ambientOcclusion = false;
        if (args.Has("--no-emissive")) render.emissiveLighting = false;
        if (args.Has("--no-taa")) render.taa = false;
        if (args.Has("--no-checkerboard")) render.checkerboardLighting = false;
        if (args.Has("--no-light-shadows")) render.lightShadows = false;
        if (args.Has("--no-water-depth")) render.waterDepth = false;
        if (args.Has("--no-land-tint")) render.landTint = false;
        // exposure.md "The light floor": the floor's luminance (linear, before exposure); 0 = none, the baseline of its checks.
        if (args.Has("--light-floor")) {
            const float floor = args.GetFloat("--light-floor", -1.0f);
            if (!std::isfinite(floor) || floor < 0.0f || floor > 1.0f) Log::Warn("--light-floor expects 0..1: {} ignored", floor);
            else render.lightFloor = floor;
        }
        // perf.md "Point lights": the cap of shadowed lights in the lighting pass, for measuring.
        if (args.Has("--max-lights")) {
            const int n = args.GetInt("--max-lights", -1);
            if (n < 0) Log::Warn("--max-lights expects a count: {} ignored", n);
            else render.maxLights = static_cast<uint32_t>(n);
        }
        // perf.md P1: --no-vsync is immediate (else mailbox, else FIFO), for measuring; --present wins over it.
        if (args.Has("--no-vsync")) render.present = graphics::PresentPreference::Immediate;
        if (const std::optional<std::string> name = args.Get("--present")) {
            if (!graphics::ParsePresentPreference(*name, render.present))
                Log::Warn("--present expects fifo, relaxed or immediate: '{}' ignored", *name);
        }
        // perf.md T1b: thread counts for measuring (0 = the default, hardware - 1 each).
        for (auto [flag, field] : {std::pair{"--job-threads", &jobThreads}, std::pair{"--physics-threads", &physicsThreads}}) {
            if (!args.Has(flag)) continue;
            const int n = args.GetInt(flag, 0);
            if (n < 0) Log::Warn("{} expects a count (0 = default): {} ignored", flag, n);
            else *field = static_cast<unsigned>(n);
        }
        // perf.md "Lighting history": frames of lighting history where an object moved lately (0 = off, for A/B looks).
        if (args.Has("--motion-history")) {
            const int frames = args.GetInt("--motion-history", 3);
            if (frames < 0 || frames > 255) Log::Warn("--motion-history expects 0-255 frames: {} ignored", frames);
            else render.motionHistory = static_cast<float>(frames);
        }
        // lod.md "Distance budgets" (perf.md L1), for A/B looks and measuring: --no-distance-budgets is the look before
        // them; each budget on its own (a distance of 0 turns it off).
        if (args.Has("--no-distance-budgets")) {
            render.farPeriodDistance = 0.0f;
            render.detailDistance = 0.0f;
            render.shadowCasterBudget = false;
            render.subPixelCulling = false;
        }
        for (auto [flag, field] : {std::pair{"--far-period-distance", &render.farPeriodDistance}, std::pair{"--detail-distance", &render.detailDistance}}) {
            if (!args.Has(flag)) continue;
            const float metres = args.GetFloat(flag, -1.0f);
            if (!(metres >= 0.0f) || !std::isfinite(metres)) Log::Warn("{} expects metres (0 = off): {} ignored", flag, metres);
            else *field = metres;
        }
        if (args.Has("--no-caster-budget")) render.shadowCasterBudget = false;
        if (args.Has("--no-subpixel-culling")) render.subPixelCulling = false;
        if (const std::optional<std::string> name = args.Get("--debug-view")) {
            // In graphics::DebugView order.
            constexpr std::string_view kNames[] = {"none", "albedo", "normal", "depth", "lighting", "steps", "motion", "material"};
            const auto* found = std::find(std::begin(kNames), std::end(kNames), std::string_view(*name));
            if (found != std::end(kNames)) render.debugView = static_cast<graphics::DebugView>(found - std::begin(kNames));
            else Log::Warn("--debug-view expects none, albedo, normal, depth, lighting, steps, motion or material: '{}' ignored", *name);
        }
    }

    namespace {
        /// The GPU's actual clock file (Intel: gt_act_freq_mhz) of the first /sys/class/drm/card<N>, sorted by path;
        /// empty if there is none. Connectors (card0-eDP-1) are skipped.
        std::filesystem::path FindGpuClockFile() {
            std::error_code ec;
            std::vector<std::filesystem::path> cards;
            for (std::filesystem::directory_iterator it("/sys/class/drm", ec), end; !ec && it != end; it.increment(ec)) {
                const std::string name = it->path().filename().string();
                if (name.size() <= 4 || name.compare(0, 4, "card") != 0) continue;
                if (!std::all_of(name.begin() + 4, name.end(), [](char c) { return c >= '0' && c <= '9'; })) continue;
                cards.push_back(it->path());
            }
            std::sort(cards.begin(), cards.end());
            for (const std::filesystem::path& card : cards) {
                const std::filesystem::path file = card / "gt_act_freq_mhz";
                if (std::filesystem::exists(file, ec) && !ec) return file;
            }
            return {};
        }

        /// water.md: lamps whose light comes this near to a camera under water glow there (metres; past it the water has
        /// taken their light).
        constexpr float kWaterGlowReach = 16.0f;

        /// One integer from a sysfs file; nullopt if it cannot be read.
        std::optional<long> ReadInteger(const std::filesystem::path& file) {
            std::ifstream in(file);
            long value = 0;
            if (!(in >> value)) return std::nullopt;
            return value;
        }
    }

    struct Engine::Impl {
        explicit Impl(const EngineConfig& c) : config(c), sim(SimulationConfigFor(c)) {}

        /// The simulation of an offline game: the engine's own settings, everything else default.
        static sim::SimulationConfig SimulationConfigFor(const EngineConfig& c) {
            if (c.simulation) {
                // A session's: the world and steps are the server's; thread counts only when asked for.
                sim::SimulationConfig config = *c.simulation;
                if (c.jobThreads != 0) config.jobThreads = c.jobThreads;
                if (c.physicsThreads != 0) config.physics.threads = c.physicsThreads;
                return config;
            }
            sim::SimulationConfig config;
            config.jobThreads = c.jobThreads;
            config.physics.threads = c.physicsThreads;
            config.chunkCapacity = c.chunkCapacity;
            config.maxParticles = c.maxParticles;
            config.fixedTimeStep = c.fixedTimeStep;
            config.colliderRadius = c.colliderRadius;
            config.fallOutDepth = c.fallOutDepth;
            config.world = c.world;
            config.scene = c.scene;
            config.spread = c.spread;
            return config;
        }

        EngineConfig config;
        Input input;
        // World, physics, terrain colliders, scene and the tick counter. Declared before the
        // renderer, which draws from its chunk store.
        sim::Simulation sim;
        sim::SpreadDriver spread;           // the offline fire (SimulationConfig::spread)
        std::vector<voxel::VoxelEdit> spreadEdits;

        graphics::Window window;
        graphics::Device device;
        graphics::Renderer renderer;
        graphics::UiLayer ui;
        HudCanvas hud;
        // Sound (docs/design/audio.md): presentation only, beside the renderer.
        audio::AudioSystem audio;
        SoundEffects sounds;
        // Lasting looks of spreading magic (fx-budget.md "Lasting sites"): fed by the presented edits.
        SiteEffects siteFx;
        bool hudOverflowReported = false;
        glm::dvec4 playBounds{0.0};   // [wp-5]: (min x, min z, max x, max z) in world metres; zero = none
        std::unique_ptr<voxel::MapBaker> map;   // docs/design/map.md: null until Engine::SetMapExtent
        std::shared_ptr<const voxel::LandTint> landTint;   // docs/design/land-detail.md: null until Engine::SetLandTint

        std::vector<graphics::InstanceDesc> instances;
        std::vector<graphics::PointLight> lights;
        std::vector<graphics::PointLight> gameEffectLights;   // the game's, refilled every frame
        std::vector<fx::GpuParticle> gpuParticles;
        bool exitRequested = false;
        float stepAlpha = 0.0f;
        std::function<uint32_t(double, uint32_t)> tickSource;
        std::function<double()> tickPhase;
        bool tickSourceOverReported = false;
        bool initialized = false;
        // Run-wide statistics for the `Perf:` exit line (perf.md M0).
        PerfSummary perf;
        // Run-wide effect statistics for the `Fx:` exit line ([wp-8]).
        FxSummary fx;
        // The `Lights:` exit line: shadowed lights in the frame input and in the lighting pass, per frame.
        RunStats lightsDrawn;
        uint32_t sceneLightsMax = 0, lightsDrawnMax = 0;
        uint32_t motionFrames = 0, motionSpheresMax = 0, motionPairsMax = 0;   // perf.md "Lighting history"
        // The `Budgets:` exit line (lod.md "Distance budgets"): instances on the last frame, sub-pixel culls at most.
        uint32_t instancesLast = 0, castingLast = 0, subPixelMax = 0;
        // The shared link models of ropes and chains ([mech-2] "Drawing a rope"), baked on the first rope drawn.
        std::shared_ptr<voxel::VoxelModel> ropeLink, chainLink;
        bool blastLog = false;   // Engine::SetBlastLog
        Engine::FrameTimes lastFrameTimes;   // Engine::LastFrameTimes
        // exposure.md [eye-2]: the followed exposure, fed by the renderer's luma readback.
        fx::EyeAdaptation eye;
        // water.md "The view under water"
        voxel::CameraWaterTracker cameraWater;
        std::vector<graphics::WaterGlow> waterGlows;
        std::vector<uint32_t> glowLights;
        std::vector<glm::dvec3> glowPositions;
        std::vector<float> glowShares;
        RunStats cameraWaterMs;                // per frame under water: the tracker and the lamps
        uint64_t lumaSerial = 0;           // the renderer's serial of the last measure stepped
        float eyeDt = 0.0f;                // seconds since that step
        float eyeMin = 0.0f, eyeMax = 0.0f;   // the exposure's range over the run (the Exposure: line)
        double eyeStepUs = 0.0;            // the follow's cost, summed and at most (the Exposure: line)
        double eyeStepMaxUs = 0.0;
        uint32_t eyeSteps = 0;
        // Fog of fog.md stage 1: the style, the blast-dust puffs on the engine's own clock (frame dt: headless runs are
        // reproducible) and their GPU records of this frame.
        fx::FogStyleId fogStyle = fx::FogStyleId::Default;
        fx::FogPuffs fogPuffs;
        std::vector<Engine::BlastMark> blastMarks;   // the last kBlastMarks presented blasts (ambient.md "Wildlife")
        uint64_t blastSerial = 0;
        std::vector<fx::GpuFogPuff> gpuFogPuffs;
        double fogTime = 0.0;
        uint64_t lastTimingSerial = 0;
        // The GPU clock, read every 60 frames (perf.md M0: an integrated GPU's clock explains its timings).
        std::filesystem::path gpuClockFile;
        bool gpuClockChecked = false;
        RunStats gpuClock;
    };

    Engine::Engine(const EngineConfig& config) : m_Impl(std::make_unique<Impl>(config)) { SetFogStyle(fx::FogStyleId::Default, 0.0f); }

    Engine::~Engine() {
        Impl& s = *m_Impl;
        s.audio.Shutdown();         // voices first: they hold decoded sounds
        if (s.device.IsInitialized()) s.device.WaitIdle();
        s.sim.Shutdown();           // entities (bodies, model chunk slots), terrain colliders, world, physics
        s.ui.Shutdown();
        s.renderer.Shutdown();
        s.device.Shutdown();
        s.window.Shutdown();
    }

    bool Engine::Initialize(std::shared_ptr<voxel::IWorldGenerator> generator) {
        Impl& s = *m_Impl;
        Log::Init();
        if (!s.sim.Initialize(std::move(generator))) return false;
        Log::Info("Jobs: {} worker thread(s)", s.sim.Jobs().ThreadCount());   // beside Jolt's "Physics initialized" line

        graphics::Window* window = nullptr;
        if (!s.config.headless) {
            graphics::WindowConfig wc;
            wc.title = s.config.title;
            wc.width = s.config.width;
            wc.height = s.config.height;
            if (!s.window.Initialize(wc, &s.input)) return false;
            window = &s.window;
        }
        graphics::DeviceConfig dc;
        dc.appName = s.config.title;
        dc.validation = s.config.validation;
        if (!s.device.Initialize(dc, window)) return false;
        if (!s.renderer.Initialize(s.device, window, s.config.width, s.config.height, s.sim.Chunks().Capacity(), s.config.render)) return false;
        if (!s.ui.Initialize(s.device, window, s.renderer.BackbufferFormat(), s.renderer.BackbufferImageCount())) return false;
        s.renderer.SetUiLayer(&s.ui);
        // Sound never stops the game from starting: a missing manifest or device is logged and the game runs silent.
        audio::AudioConfig ac;
        ac.output = s.config.audioOutput;
        if (ac.output == audio::AudioOutput::Device && s.config.headless) ac.output = audio::AudioOutput::Offline;
        ac.root = s.config.audioRoot.empty() ? Paths::Asset("audio") : s.config.audioRoot;
        ac.volumes = s.config.audioVolumes;
        s.audio.Initialize(ac);
        if (s.audio.Output() != audio::AudioOutput::Off) {
            s.sounds.Bind(s.audio, s.sim.Materials());
            // The sounds of every fight, decoded on miniaudio's job thread at the start (about 18 MB of 16-bit PCM), so
            // their first play never decodes on the main thread; the rest decode on their first play.
            constexpr std::string_view kPreload[] = {"sfx.foot.",  "sfx.blast.", "sfx.cast.",        "sfx.break.",       "sfx.impact.",
                                                     "sfx.chaff.", "sfx.rubble.", "sfx.player.jump", "sfx.player.land.", "ui.menu.",
                                                     "sfx.voice."};
            s.audio.Preload(kPreload);
        }
        s.initialized = true;
        return true;
    }

    void Engine::Explode(const glm::dvec3& center, float radius, float power) {
        PresentBlast(sim::Blast(m_Impl->sim, sim::BlastDesc{center, radius, power}));
    }

    void Engine::PresentOutcome(const sim::ActionOutcome& outcome) {
        for (const sim::BlastResult& blast : outcome.blasts) PresentBlast(blast);
    }

    sim::SpreadDriver& Engine::Spread() { return m_Impl->spread; }

    void Engine::PresentSpread(std::span<const voxel::VoxelEdit> edits, std::span<const sim::BlastResult> released) {
        sim::Simulation& sim = m_Impl->sim;
        m_Impl->siteFx.Feed(sim, edits, true, sim.Particles());
        for (const sim::BlastResult& blast : released)
            if (!blast.ops.empty()) PresentBlast(blast);
    }

    void Engine::PresentBlast(const sim::BlastResult& blast) {
        sim::Simulation& sim = m_Impl->sim;
        // A bore (a Pierce spell's CarveCapsule) has no sphere: it is shown as a blast of the left-click size at its entry,
        // so a spell that bores hits with the same flash, burst and sound as the blast (the owner's revision of 2026-12-01).
        const bool bore = !blast.deferred && !(blast.radius > 0.0f) && !blast.ops.empty() && blast.ops[0].op.kind == sim::WorldOpKind::CarveCapsule;
        sim::BlastResult cue;
        if (bore) {
            const double toMetres = static_cast<double>(sim.World().VoxelSize()) / static_cast<double>(voxel::kQuantaPerVoxel);
            cue.center = glm::dvec3(blast.ops[0].op.shape.a) * toMetres;
            cue.radius = kBoreCueRadius;
        }
        m_Impl->sounds.Blast(bore ? cue : blast, sim);
        // Presentation that reacts to blasts (the wildlife, ambient.md) reads the last few by serial.
        if (!blast.deferred && (bore || blast.radius > 0.0f)) {
            const sim::BlastResult& mark = bore ? cue : blast;
            std::vector<BlastMark>& marks = m_Impl->blastMarks;
            if (marks.size() >= kBlastMarks) marks.erase(marks.begin());
            marks.push_back({mark.center, mark.radius, ++m_Impl->blastSerial});
        }
        // The dust of a blast with a sphere ([fog-1]): offline and every session cast this client presents.
        if (!blast.deferred && blast.radius > 0.0f) m_Impl->fogPuffs.Add(blast.center, blast.radius, m_Impl->fogTime);
        // Spell maps (pitch, heat, frost) start lasting looks with a burst; a carve or a detach only ends them.
        for (const sim::AppliedOp& applied : blast.ops) {
            const bool mapped = applied.op.kind == sim::WorldOpKind::MapShape || applied.op.kind == sim::WorldOpKind::MapMask;
            m_Impl->siteFx.Feed(sim, applied.edits, mapped, sim.Particles());
        }
        const uint32_t slotsBefore = sim.Chunks().UsedCount();
        const scene::RubbleStats rubbleBefore = sim.Scene().Rubble();
        const uint64_t crumbledBefore = rubbleBefore.crumbledByCap + rubbleBefore.crumbledByBake;
        const auto start = std::chrono::steady_clock::now();
        sim::PresentBlast(sim, blast);
        if (bore) sim::PresentBlast(sim, cue);
        // One line per blast (docs/design/shred.md stage 0): where the main-thread time went and
        // how much the renderer has to upload (an edited chunk goes up whole; a rubble model
        // takes new slots of the same size). Its own cost counts as presentation. Edits come
        // chunk by chunk (World::EditRegion), so runs are collapsed before the short list is sorted.
        std::vector<glm::ivec3> chunks;
        for (const sim::AppliedOp& applied : blast.ops)
            for (const voxel::VoxelEdit& edit : applied.edits) {
                const glm::ivec3 chunk = voxel::VoxelToChunk(edit.voxel);
                if (chunks.empty() || chunks.back() != chunk) chunks.push_back(chunk);
            }
        std::sort(chunks.begin(), chunks.end(), [](const glm::ivec3& a, const glm::ivec3& b) {
            return std::tie(a.x, a.y, a.z) < std::tie(b.x, b.y, b.z);
        });
        chunks.erase(std::unique(chunks.begin(), chunks.end()), chunks.end());
        const uint32_t slotsAfter = sim.Chunks().UsedCount();
        const scene::RubbleStats rubble = sim.Scene().Rubble();
        const size_t skipped = blast.Report().skipped.size();
        const double presentMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        const uint32_t rubbleSlots = slotsAfter > slotsBefore ? slotsAfter - slotsBefore : 0u;
        const double uploadMb = static_cast<double>((chunks.size() + rubbleSlots) * sizeof(voxel::Chunk)) / 1.0e6;
        const sim::BlastTimes& t = blast.times;
        const sim::IslandSearchStats& q = blast.search;
        const uint32_t carved = (!blast.ops.empty() && blast.ops[0].op.kind == sim::WorldOpKind::CarveSphere) ? blast.ops[0].result.changed : 0u;
        // Every presented blast feeds the `Fx:` line, late searches included: the frame pays for them too.
        FxSummary& fx = m_Impl->fx;
        ++fx.blasts;
        fx.carve.Add(t.carveMs);
        fx.search.Add(t.searchMs);
        fx.neck.Add(t.neckMs);
        fx.ops.Add(t.opsMs);
        fx.objects.Add(t.objectsMs);
        fx.present.Add(presentMs);
        if (!m_Impl->blastLog) return;
        if (blast.deferred && blast.ops.empty() && blast.deferredGivenUp == 0) return;
        // The island search: the cell graph (shred.md stage 4, the default) or the stage-1 voxel search.
        const std::string search =
            q.graph ? std::format("islands {:.2f} (graph: {} seeds, {} box component(s), {} flood(s) of {} node visits in {:.2f} ms; {} graph(s) "
                                  "built in {:.2f} ms, {} used, {} over-full cell(s); {} island node(s) re-labelled in {:.2f} ms; cache {} "
                                  "chunk(s), {:.1f} MB)",
                                  t.searchMs, q.seedNodes, q.boxComponents, q.graphFloods, q.nodeVisits, t.graphFloodMs, q.graphsBuilt,
                                  t.graphBuildMs, q.chunkGraphs, q.overfullCells, q.relabelledNodes, t.relabelMs, sim.TerrainGraphs().Size(),
                                  static_cast<double>(sim.TerrainGraphs().Stats().bytes) / 1.0e6)
                    : std::format("islands {:.2f} ({} box voxels) + flood {:.2f} ({} visits)", t.searchMs, q.boxVoxels, t.floodMs, q.floodVisits);
        const std::string attached =
            q.graph ? std::format("box face: {} merged, attached {} limit / {} face / {} known / {} budget / {} unloaded, {} over the limit", q.merged,
                                  q.attachedByLimit, q.attachedByFace, q.attachedByKnown, q.attachedByBudget, q.attachedByUnloaded, q.faceOversize)
                    : std::format("face {} candidate(s): {} proven, {} merged, attached {} limit / {} known / {} budget / {} unloaded, {} over the limit",
                                  q.faceCandidates, q.facePieces + q.faceCrumbs, q.merged, q.attachedByLimit, q.attachedByKnown, q.attachedByBudget,
                                  q.attachedByUnloaded, q.faceOversize);
        // The load check (shred.md Part 4b): its network, work and what it released.
        std::string neck;
        if (q.neckRan) {
            std::string pieces;
            for (const voxel::NeckCut& c : q.neckCuts)
                pieces += std::format(" [{} voxels: load {} > cut {} MU, {} faces{}]", c.voxels, c.load, c.cut, c.faces, c.insideCell ? ", inside a cell" : "");
            std::string waits;
            if (q.neckLoading + q.neckBeyondWindow > 0)
                waits = std::format(", {} loading / {} beyond-window chunk(s) taken as support{}", q.neckLoading, q.neckBeyondWindow,
                                    q.neckDeferred ? ", re-check queued" : "");
            neck = std::format("; neck {} nodes ({} split), {} loads, {} anchors ({} solid chunk(s)), {} arcs, {} ext visits, {} flow work, {} piece(s) + "
                               "{} crumb(s){}{}{}{}{}{}{} in {:.2f} ms + {:.2f} ms of graph builds",
                               q.neckNodes, q.neckSplit, q.neckLoads, q.neckAnchors, q.neckSolidChunks, q.neckArcs, q.neckExteriorVisits, q.neckFlowWork,
                               q.neckPieces, q.neckCrumbs, pieces, q.neckOversize ? std::format(", {} oversize", q.neckOversize) : std::string(),
                               q.neckDeferredParts ? std::format(", {} part(s) left for a later cast (cap)", q.neckDeferredParts) : std::string(),
                               q.neckSkipped ? ", SKIPPED (network limit)" : "", q.neckFlowBudget ? ", FLOW BUDGET SPENT" : "",
                               q.neckExteriorBudget ? std::format(", {} exterior flood(s) cut by the budget", q.neckExteriorBudget) : std::string(),
                               waits, t.neckMs, t.neckBuildMs);
        }
        Log::Info("Blast{}: {:.2f} ms = carve {:.2f} ({} voxels{}) + {}{} + ops {:.2f} + objects {:.2f} + present {:.2f}; {} island(s) ({} across the "
                  "island box face), {} crumb(s) of {} voxels; {}; {} oversize island(s); {} decode(s); {}{}{}{}{} edited chunk(s) + {} rubble "
                  "slot(s) = {:.2f} MB to upload; rubble {} small, {}/{} bodies, {}/{} slots{}",
                  blast.deferred ? " (late search)" : "", t.carveMs + t.searchMs + t.floodMs + t.opsMs + t.objectsMs + presentMs, t.carveMs,
                  carved, blast.carveReplayed ? ", replayed" : "", search, neck, t.opsMs, t.objectsMs, presentMs, blast.IslandCount(), q.facePieces,
                  blast.crumbs, blast.CrumbVoxels(), attached, q.oversizeIslands, q.chunksDecoded,
                  blast.islandsSearched ? "" : (q.floodDeferred ? "flood deferred (chunk not loaded); " : "search deferred (box not loaded); "),
                  skipped == 0 ? "" : std::format("{} skipped chunk(s); ", skipped),
                  blast.deferredDropped ? "an older deferred search dropped; " : "", blast.deferredGivenUp ? "given up; " : "",
                  chunks.size(), rubbleSlots, uploadMb, rubble.small, rubble.bodies, sim.Config().scene.maxRubbleBodies, rubble.slots,
                  sim.Config().scene.maxRubbleSlots,
                  rubble.crumbledByCap + rubble.crumbledByBake > crumbledBefore
                      ? std::format(", {} piece(s) crumbled by the budget", rubble.crumbledByCap + rubble.crumbledByBake - crumbledBefore)
                      : std::string());
        if (q.referenceMismatch != 0) Log::Error("Blast: the graph and the voxel island search differed (checkIslandSearch)");
    }

    int Engine::Run(Application& app) {
        Impl& s = *m_Impl;
        if (!s.initialized) return 1;
        // Generation throughput is measured from here: OnInit usually loads the start blocking.
        const double generationStart = NowSeconds();
        voxel::WorldStats generationAtFill;
        double generationSeconds = 0.0;
        app.OnInit(*this);

        sim::Simulation& sim = s.sim;
        const float fixedDt = sim.FixedTimeStep();
        // The offline fire's tick: a logical step every few ticks, its site checks and landings, then their pictures.
        const auto StepSpread = [&]() {
            s.spreadEdits.clear();
            const std::vector<sim::BlastResult> released = s.spread.Tick(sim, &s.spreadEdits);
            if (!s.spreadEdits.empty() || !released.empty()) PresentSpread(s.spreadEdits, released);
        };
        double last = NowSeconds();
        double accumulator = 0.0;
        uint32_t frame = 0;
        // Streaming progress, logged once each (view-distance.md stage 1 gates).
        bool surfaceFilled = false, windowFilled = false;
        const double streamStart = NowSeconds();
        if (!s.gpuClockChecked) {
            s.gpuClockChecked = true;
            s.gpuClockFile = FindGpuClockFile();
            if (s.gpuClockFile.empty()) Log::Info("GPU clock: not available");
        }

        while (!s.exitRequested) {
            const double frameStart = NowSeconds();
            ProfileScope frameScope("CPU: frame");
            if (!s.config.headless) {
                s.window.PollEvents();
                if (s.window.ShouldClose()) break;
            } else {
                s.input.NewFrame();
            }

            const double now = NowSeconds();
            // Headless runs use a fixed frame time so they are reproducible (a tick source still gets
            // the wall clock: a network client's clock follows the server's, which is real time).
            const double wallDt = std::min(now - last, 0.25);
            float dt = s.config.headless ? fixedDt : static_cast<float>(std::min(now - last, 0.1));
            last = now;

            const glm::uvec2 size = s.renderer.OutputSize();
            s.hud.Begin(glm::vec2(size));
            s.gameEffectLights.clear();
            s.ui.BeginFrame(size, dt);
            s.ui.UpdateInputCapture(s.input);

            // --- streaming -------------------------------------------------------------------
            {
                const double worldStart = NowSeconds();
                ProfileScope scope("CPU: world");
                // The world window follows the camera, and the camera keeps the ground around
                // the player. Bodies ask for their own colliders and are frozen while they have
                // none (TerrainColliders::GuardBodies).
                const glm::dvec3 focus[] = {camera.position};
                if (s.config.windowFollowsCamera) sim.UpdateStreaming(camera.position, focus);
                else sim.UpdateStreaming(focus);   // a session: the window is the region's
                // Island searches of earlier blasts whose box has loaded since (sim::Blast had
                // asked the world for it): what broke off falls now.
                for (const sim::BlastResult& late : sim::RetryIslandSearches(sim)) PresentBlast(late);
                const voxel::World& world = sim.World();
                if (!surfaceFilled && world.IsFilled(voxel::LoadScope::Surface)) {
                    surfaceFilled = true;
                    Log::Info("World: surface filled in {} frames ({:.1f} s)", frame, NowSeconds() - streamStart);
                }
                if (!windowFilled && world.IsFilled(voxel::LoadScope::Everything)) {
                    windowFilled = true;
                    Log::Info("World: window filled in {} frames ({:.1f} s)", frame, NowSeconds() - streamStart);
                    generationAtFill = world.Stats();
                    generationSeconds = NowSeconds() - generationStart;
                }
                s.perf.cpuWorld.Add((NowSeconds() - worldStart) * 1000.0);
            }

            // --- fixed-step simulation -------------------------------------------------------
            {
                const double simulationStart = NowSeconds();
                ProfileScope scope("CPU: simulation");
                sim.Scene().BeginFrame();   // what was drawn last frame becomes "previous"
                if (s.tickSource) {
                    // The source's clock decides (a network client); the accumulator only gives the
                    // view an interpolation fraction. The source is asked for at most what a frame
                    // runs and keeps the rest (a tick it hands out and is not run is lost to it).
                    const uint32_t due = s.tickSource(wallDt, kMaxSourceTicksPerFrame);
                    if (due > kMaxSourceTicksPerFrame && !s.tickSourceOverReported) {
                        s.tickSourceOverReported = true;
                        Log::Error("Engine: the tick source returned {} ticks, more than the {} asked for (the rest is lost)", due,
                                   kMaxSourceTicksPerFrame);
                    }
                    const uint32_t ticks = std::min(due, kMaxSourceTicksPerFrame);
                    for (uint32_t i = 0; i < ticks; ++i) {
                        app.OnFixedUpdate(*this, fixedDt);
                        if (sim.Config().spread) StepSpread();
                        sim.StepPhysics();
                    }
                    accumulator = s.tickPhase ? std::clamp(s.tickPhase(), 0.0, 1.0) * static_cast<double>(fixedDt)
                                              : std::clamp(accumulator + wallDt - static_cast<double>(ticks) * fixedDt, 0.0, static_cast<double>(fixedDt));
                } else {
                    accumulator += dt;
                    int steps = 0;
                    while (accumulator >= fixedDt && steps < 4) {
                        app.OnFixedUpdate(*this, fixedDt);
                        if (sim.Config().spread) StepSpread();
                        // Guard, physics step, pose sync; the tick is counted. Whatever the game or
                        // the last frame's update created or moved since the last guard is checked
                        // before it is simulated.
                        sim.StepPhysics();
                        accumulator -= fixedDt;
                        ++steps;
                    }
                    if (steps == 4) accumulator = 0.0;   // do not spiral when the frame is too slow
                }
                s.stepAlpha = static_cast<float>(std::min(accumulator / fixedDt, 1.0));
                s.perf.cpuSimulation.Add((NowSeconds() - simulationStart) * 1000.0);
            }

            app.OnUpdate(*this, dt);
            // The map follows the world after the game's frame (its reveals and edits), before the frame is drawn.
            if (s.map) s.map->Update(sim.World(), glm::dvec2(camera.position.x, camera.position.z));
            // Sound follows the camera the game has just placed; what moved, opened or landed this frame sounds.
            s.audio.SetListener(camera.position, camera.Forward(), glm::vec3(0.0f, 1.0f, 0.0f));
            s.sounds.Watch(sim, dt);
            s.audio.Update(dt);
            const double particlesStart = NowSeconds();
            s.siteFx.Update(sim, camera.position, dt, sim.Particles());
            sim.Particles().Update(dt, [&world = sim.World()](const glm::dvec3& p) { return world.IsSolidAt(p); });
            s.fx.particlesUpdate.Add((NowSeconds() - particlesStart) * 1000.0);
            app.OnGui(*this);
            s.ui.EndFrame();

            // --- render ----------------------------------------------------------------------
            s.instances.clear();
            GatherInstances(sim.Scene(), s.instances);
            if (!sim.Scene().Registry().view<const scene::Rope>().empty()) {
                if (!s.ropeLink) {
                    const voxel::WorldMaterials& ids = sim.WorldMaterialIds();
                    const auto link = [&sim](uint8_t material, const char* name) {
                        voxel::VoxelVolume volume(glm::ivec3(1, 1, 8));
                        volume.FillBox(glm::ivec3(0), glm::ivec3(1, 1, 8), material);
                        auto model = std::make_shared<voxel::VoxelModel>(std::move(volume), voxel::kWorldPalette, name);
                        model->Bake(sim.Chunks());
                        return model;
                    };
                    s.ropeLink = link(ids.planks, "rope link");
                    s.chainLink = link(ids.iron, "chain link");
                }
                GatherRopes(sim, *s.ropeLink, *s.chainLink, s.instances);
            }
            s.lights.clear();
            GatherLights(sim.Scene(), s.lights);
            s.siteFx.AppendLights(s.lights);
            s.lights.insert(s.lights.end(), s.gameEffectLights.begin(), s.gameEffectLights.end());
            const double buildStart = NowSeconds();
            sim.Particles().BuildRenderData(sim.World().WindowOrigin(), camera.position, s.gpuParticles);
            s.fx.particlesBuild.Add((NowSeconds() - buildStart) * 1000.0);
            s.fx.particlesMax = std::max(s.fx.particlesMax, sim.Particles().AliveCount());
            s.fx.particlesCapacity = sim.Particles().Capacity();

            graphics::FrameInput in;
            in.camera = camera;
            in.sun = sun;
            in.sky = sky;
            in.fog = fog;
            in.world = &sim.World();
            in.store = &sim.Chunks();
            in.materials = &sim.Materials();
            in.instances = s.instances;
            in.lights = s.lights;
            in.particles = s.gpuParticles;
            // [fog-1] The puffs on the engine's clock; their records relative to the render origin, culled to the screen.
            s.fogTime += dt;
            s.fogPuffs.Update(s.fogTime);
            s.gpuFogPuffs.clear();
            if (s.renderer.Settings().fogPreset != graphics::FogPreset::Off && s.fogPuffs.Alive() > 0) {
                const voxel::World& world = sim.World();
                const glm::uvec2 render = s.renderer.Stats().renderSize;
                const glm::vec2 renderSize = render.x > 0 && render.y > 0 ? glm::vec2(render) : glm::vec2(size) * s.renderer.Settings().renderScale;
                const glm::dvec3 origin = world.WindowOrigin();
                const glm::vec3 eye = glm::vec3(camera.position - origin);
                const glm::mat4 view = glm::lookAt(eye, eye + camera.Forward(), camera.Up());
                const glm::mat4 viewProj = math::PerspectiveReverseZ(camera.fovY, renderSize.x / std::max(renderSize.y, 1.0f), camera.nearPlane) * view;
                s.fogPuffs.Build(origin, viewProj, eye, renderSize, s.fogTime, s.gpuFogPuffs);
            }
            in.fogPuffs = s.gpuFogPuffs;
            // water.md: the side of a water surface the camera is on, the eye kept clear of it, and the lamps that glow there.
            {
                const glm::uvec2 render = s.renderer.Stats().renderSize;
                const glm::vec2 extent = render.x > 0 && render.y > 0 ? glm::vec2(render) : glm::max(glm::vec2(size), glm::vec2(1.0f));
                const float clearance = graphics::NearPlaneReach(camera, extent.x / extent.y) + 0.005f;
                const auto waterStart = std::chrono::steady_clock::now();
                in.water = s.cameraWater.Update(sim.World(), sim.Materials(), camera.position, clearance, dt);
                in.camera.position = in.water.eye;
                s.waterGlows.clear();
                if (in.water.liquid != 0) {
                    graphics::SelectWaterGlows(s.lights, in.water.eye, kWaterGlowReach, s.glowLights);
                    s.glowPositions.clear();
                    for (const uint32_t index : s.glowLights) s.glowPositions.push_back(s.lights[index].position);
                    s.cameraWater.LightShares(sim.World(), s.glowPositions, dt, s.glowShares);
                    for (size_t i = 0; i < s.glowLights.size(); ++i) {
                        const graphics::PointLight& light = s.lights[s.glowLights[i]];
                        s.waterGlows.push_back({light.position, light.color * (light.intensity * s.glowShares[i]), light.radius});
                    }
                    s.cameraWaterMs.Add(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - waterStart).count());
                }
                in.waterGlows = s.waterGlows;
            }
            in.hud = s.hud.Quads();
            in.map = s.map ? &s.map->Image() : nullptr;
            in.landTint = s.landTint.get();
            in.hudDim = s.hud.BackgroundDim();
            in.hudVignette = s.hud.Vignette();
            in.hudVignetteColour = s.hud.VignetteColour();
            in.playBounds = s.playBounds;
            if (s.hud.Overflowed() && !s.hudOverflowReported) {
                s.hudOverflowReported = true;
                Log::Warn("HUD: more than {} quads in one frame; the rest were dropped", HudCanvas::kMaxQuads);
            }
            in.time = now;
            in.deltaTime = dt;
            // exposure.md [eye-2]: with adaptation on the followed exposure replaces the ambient's night factor (it would
            // count twice); off, the eye forgets and the next start takes its first measure at once.
            if (s.renderer.Settings().eyeAdaptation) {
                s.eyeDt += dt;
                uint64_t serial = 0;
                const std::span<const float> luma = s.renderer.LumaReadback(serial);
                if (serial != s.lumaSerial && !luma.empty()) {
                    const auto start = std::chrono::steady_clock::now();
                    const bool first = !s.eye.HasMeasure();
                    s.lumaSerial = serial;
                    const float e = s.eye.Step(fx::LumaLogMean(luma, fx::kLumaWidth, fx::kLumaHeight), s.eyeDt);
                    s.eyeDt = 0.0f;
                    s.eyeMin = first ? e : std::min(s.eyeMin, e);
                    s.eyeMax = first ? e : std::max(s.eyeMax, e);
                    const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
                    s.eyeStepUs += us;
                    s.eyeStepMaxUs = std::max(s.eyeStepMaxUs, us);
                    ++s.eyeSteps;
                }
                if (s.eye.HasMeasure()) in.sky.exposureScale = s.eye.Exposure();
            } else if (s.eye.HasMeasure()) {
                s.eye.Reset();
                s.eyeDt = 0.0f;
            }

            ++frame;
            const bool lastFrame = s.config.exitAfterFrames != 0 && frame >= s.config.exitAfterFrames;
            if (lastFrame && !s.config.screenshotPath.empty()) s.renderer.RequestScreenshot(s.config.screenshotPath);
            s.renderer.RenderFrame(in);
            {
                const graphics::RenderStats& rs = s.renderer.Stats();
                s.perf.fenceWait.Add(rs.fenceWaitMs);
                s.fx.effectLightsMax = std::max(s.fx.effectLightsMax, rs.effectLights);
                s.lightsDrawn.Add(static_cast<double>(rs.lights));
                s.sceneLightsMax = std::max(s.sceneLightsMax, rs.sceneLights);
                s.lightsDrawnMax = std::max(s.lightsDrawnMax, rs.lights);
                if (rs.motionSpheres > 0) ++s.motionFrames;
                s.motionSpheresMax = std::max(s.motionSpheresMax, rs.motionSpheres);
                s.motionPairsMax = std::max(s.motionPairsMax, rs.motionPairs);
                s.instancesLast = rs.instancesUploaded;
                s.castingLast = rs.instancesCasting;
                s.subPixelMax = std::max(s.subPixelMax, rs.instancesSubPixel);
                // The pass times of a frame slot arrive once (two frames later): count each reading once.
                s.lastFrameTimes.gpuSumMs = 0.0;
                if (rs.timingSerial != s.lastTimingSerial) {
                    s.lastTimingSerial = rs.timingSerial;
                    for (const graphics::PassTiming& p : rs.passes) {
                        s.perf.GpuPass(p.name).Add(p.milliseconds);
                        if (p.name != "upload") s.lastFrameTimes.gpuSumMs += p.milliseconds;
                    }
                }
            }

            // Lifetimes and light fades advance after the frame was drawn, so a flash is seen
            // at full intensity on its first frame.
            // Rubble clean-up runs there too; then whatever lies far below the loaded world goes.
            sim.Scene().SetViewer(camera.position);
            sim.UpdateLifetimes(dt);

            if (frame % 60 == 0 && !s.gpuClockFile.empty()) {
                if (const std::optional<long> mhz = ReadInteger(s.gpuClockFile)) {
                    Log::Info("GPU clock: {} MHz (frame {})", *mhz, frame);
                    s.gpuClock.Add(static_cast<double>(*mhz));
                }
            }

            Profiler::EndFrame();
            s.lastFrameTimes.cpuFrameMs = (NowSeconds() - frameStart) * 1000.0;
            s.perf.cpuFrame.Add(s.lastFrameTimes.cpuFrameMs);
            if (lastFrame) break;
        }

        app.OnShutdown(*this);
        if (s.config.exitAfterFrames != 0) {
            const voxel::WorldStats ws = sim.World().Stats();
            // Store-full loads / decodes: chunks drawn as a rock stand-in for want of a slot (must be 0).
            // Refused regions: save files of another voxel size or unreadable (their edits are not shown, never overwritten).
            Log::Info("World: {} dense, {} uniform, {} empty chunks; store {}/{}, {} store-full loads, {} store-full decodes; "
                      "{} refused region file(s) ({} with unwritten edits)",
                      ws.denseChunks, ws.uniformChunks, ws.emptyChunks, sim.Chunks().UsedCount(), sim.Chunks().Capacity(), ws.storeFullLoads,
                      ws.storeFullDecodes, ws.refusedRegions, ws.unwrittenRegions);
            const voxel::World& world = sim.World();
            Log::Info("World: window {} x {} x {} chunks (rows {}..{}{}), {} packed chunks in {:.1f} MiB, {} pending; "
                      "{} unloads inside the view radius",
                      world.WindowSize().x, world.WindowSize().y, world.WindowSize().z, world.WindowMinChunk().y,
                      world.WindowMinChunk().y + world.WindowSize().y, world.FullHeight() ? ", fixed" : ", follows the camera",
                      ws.packedChunks, static_cast<double>(ws.packedBytes) / (1024.0 * 1024.0), ws.pendingChunks, ws.unloadsInsideRadius);
            Log::Info("World: {} window moves, recentre {:.3f} ms last, {:.3f} ms max; {} packed decodes in {:.2f} ms ({} revealed), "
                      "{} packed again", ws.recenters, ws.lastRecenterMs, ws.maxRecenterMs, ws.decodes, ws.decodeMs, ws.reveals, ws.repacks);
            if (!windowFilled) Log::Info("World: window not filled after {} frames ({} unfilled columns)", frame, ws.unfilledColumns);
            // Chunks generated from the start of the run until the window was filled (or until now).
            const voxel::WorldStats& gen = windowFilled ? generationAtFill : ws;
            const double genSeconds = std::max(windowFilled ? generationSeconds : NowSeconds() - generationStart, 1.0e-6);
            // The wall rate is capped by the integration budget per frame (maxIntegrationsPerUpdate
            // Dense results); the rate per worker-second is the generator's own speed.
            Log::Info("World: generation {} chunks ({} dense) in {:.2f} s {}: {:.0f} chunks/s, {:.0f} dense chunks/s; "
                      "{:.0f} chunks per worker-second in the generator; voxel {:.3f} m, view radius {:.1f} m",
                      gen.generatedChunks, gen.generatedDense, genSeconds, windowFilled ? "until the window was filled" : "(window not filled)",
                      static_cast<double>(gen.generatedChunks) / genSeconds, static_cast<double>(gen.generatedDense) / genSeconds,
                      gen.generateMs > 0.0 ? static_cast<double>(gen.generatedChunks) * 1000.0 / gen.generateMs : 0.0,
                      static_cast<double>(world.VoxelSize()), world.ViewRadius());
            const physics::TerrainColliderStats ts = sim.Terrain().Stats();
            Log::Info("Physics: {} bodies ({} awake, {} frozen), {} terrain colliders; scene: {} voxel objects, {} rubble",
                      sim.Physics().BodyCount(), sim.Physics().ActiveBodyCount(), ts.frozenBodies, ts.colliders,
                      sim.Scene().VoxelObjectCount(), sim.Scene().DebrisCount());
            // Last frame, plus the median of the profiler's history: a single frame is a noisy
            // sample (clock scaling of an integrated GPU), the median is what to compare runs by.
            const std::vector<Profiler::Timer> timers = Profiler::SnapshotTimers();
            for (const graphics::PassTiming& pass : s.renderer.Stats().passes) {
                float median = pass.milliseconds;
                int samples = 0;
                const std::string timerName = std::format("GPU: {}", pass.name);
                for (const Profiler::Timer& timer : timers) {
                    if (timer.name != timerName || timer.samples <= 0) continue;
                    samples = std::min(timer.samples, Profiler::kHistory);
                    std::vector<float> sorted(static_cast<size_t>(samples));
                    for (int i = 0; i < samples; ++i) {
                        sorted[static_cast<size_t>(i)] =
                            timer.history[static_cast<size_t>((timer.cursor - 1 - i + 2 * Profiler::kHistory) % Profiler::kHistory)];
                    }
                    std::sort(sorted.begin(), sorted.end());
                    median = sorted[sorted.size() / 2];
                }
                Log::Info("GPU {:<10} {:.2f} ms (median {:.2f} ms over {} frames)", pass.name, pass.milliseconds, median, samples);
            }
            Log::Info("HUD: {} quads drawn on the last frame", s.renderer.Stats().hudQuads);
            if (s.map) {
                const voxel::MapBakeStats& ms = s.map->Stats();
                Log::Info("Map: baked {} columns ({} incomplete), {} texels known, max {:.2f} ms and {} columns in one frame (budget {}), "
                          "scan max {:.3f} ms, {:.3f} ms a frame on average; {} of {} cells explored",
                          ms.columnsBaked, ms.incomplete, ms.KnownTexels(s.map->Image()), ms.maxFrameMs, ms.maxColumnsInFrame,
                          voxel::kBakeColumnsPerFrame, ms.maxScanMs, ms.updates > 0 ? ms.totalMs / static_cast<double>(ms.updates) : 0.0,
                          s.map->Explored().Count(), s.map->Explored().CellsX() * s.map->Explored().CellsZ());
            }
        }
        // Every run, windowed included, leaves its numbers (docs/verify.md "Game (offline, headless)", the `Perf:` line).
        Log::Info("{}", FormatPerfLine(s.perf, s.renderer.PresentModeLabel()));
        if (s.fx.blasts > 0) Log::Info("{}", FormatFxLine(s.fx));
        if (s.cameraWaterMs.Count() > 0)
            Log::Info("Water view: {} frames under water, its camera step p50 {:.1f} p99 {:.1f} us", s.cameraWaterMs.Count(),
                      s.cameraWaterMs.Percentile(50) * 1000.0, s.cameraWaterMs.Percentile(99) * 1000.0);
        Log::Info("Fog: preset {} style {}, puffs at most {} (added {}, replaced {})", graphics::FogPresetName(s.renderer.Settings().fogPreset),
                  fx::FogStyleName(s.fogStyle), s.fogPuffs.MaxAlive(), s.fogPuffs.Added(), s.fogPuffs.Replaced());
        Log::Info("Lights: scene at most {} shadowed, lighting pass p50 {:.0f} max {} (cap {})", s.sceneLightsMax, s.lightsDrawn.Percentile(50),
                  s.lightsDrawnMax, s.config.render.maxLights);
        Log::Info("Motion: {} frames with moving objects, spheres at most {}, light pairs at most {} (lighting history there {} frames)",
                  s.motionFrames, s.motionSpheresMax, s.motionPairsMax, s.config.render.motionHistory);
        {
            const graphics::RenderSettings& r = s.config.render;
            Log::Info("Budgets: far period beyond {:.0f} m, detail distance {:.0f} m, caster budget {}, sub-pixel culling {}; last frame {} of {} "
                      "instances cast shadows, at most {} not drawn (sub-pixel)",
                      r.farPeriodDistance, r.detailDistance, r.shadowCasterBudget ? "on" : "off", r.subPixelCulling ? "on" : "off",
                      s.castingLast, s.instancesLast, s.subPixelMax);
        }
        if (s.siteFx.Used()) Log::Info("{}", FormatSiteFxLine(s.siteFx.Stats(), s.siteFx.Budget()));
        if (s.audio.Output() != audio::AudioOutput::Off) {
            Log::Info("{}", s.audio.SummaryLine());
            const SoundEffects::Stats& e = s.sounds.Counters();
            Log::Info("Audio: events: {} blasts, {} breaks, {} islands, {} impacts, {} mechanism moves, {} rope cuts, {} pick-ups", e.blasts,
                      e.breaks, e.islands, e.impacts, e.mechanisms, e.ropes, e.holds);
        }
        if (s.gpuClock.Count() > 0) {
            const std::optional<long> maxMhz = ReadInteger(s.gpuClockFile.parent_path() / "gt_max_freq_mhz");
            Log::Info("GPU clock: {} samples, p50 {:.0f} MHz, min {:.0f}, max {:.0f}{}", s.gpuClock.Count(), s.gpuClock.Percentile(50),
                      s.gpuClock.Percentile(0), s.gpuClock.Max(), maxMhz ? std::format(", gt_max {} MHz", *maxMhz) : std::string());
        }
        const uint32_t errors = s.device.ValidationErrorCount();
        if (errors > 0) Log::Error("{} Vulkan validation error(s) were reported during the run", errors);
        return errors > 0 ? 2 : 0;
    }

    bool Engine::ValidationLayerMissing() const { return m_Impl->device.ValidationMissing(); }

    bool Engine::TerrainReady(const glm::dvec3& position) const {
        return m_Impl->sim.IsInitialized() && m_Impl->sim.Terrain().IsReady(position);
    }
    bool Engine::TerrainReady(const math::AABB& bounds) const {
        return m_Impl->sim.IsInitialized() && m_Impl->sim.Terrain().IsReady(bounds);
    }
    physics::TerrainColliderStats Engine::TerrainStats() const {
        return m_Impl->sim.IsInitialized() ? m_Impl->sim.Terrain().Stats() : physics::TerrainColliderStats{};
    }
    float Engine::StepAlpha() const { return m_Impl->stepAlpha; }
    void Engine::SetTickSource(std::function<uint32_t(double seconds, uint32_t maxTicks)> source, std::function<double()> phase) {
        m_Impl->tickSource = std::move(source);
        m_Impl->tickPhase = std::move(phase);
    }
    void Engine::RequestExit() { m_Impl->exitRequested = true; }
    const EngineConfig& Engine::Config() const { return m_Impl->config; }
    sim::Simulation& Engine::Simulation() { return m_Impl->sim; }
    uint32_t Engine::Tick() const { return m_Impl->sim.Tick(); }
    JobSystem& Engine::Jobs() { return m_Impl->sim.Jobs(); }
    Input& Engine::GetInput() { return m_Impl->input; }
    voxel::MaterialLibrary& Engine::Materials() { return m_Impl->sim.Materials(); }
    const voxel::WorldMaterials& Engine::WorldMaterialIds() const { return m_Impl->sim.WorldMaterialIds(); }
    voxel::ChunkStore& Engine::Chunks() { return m_Impl->sim.Chunks(); }
    voxel::World& Engine::World() { return m_Impl->sim.World(); }
    physics::PhysicsWorld& Engine::Physics() { return m_Impl->sim.Physics(); }
    fx::ParticleSystem& Engine::Particles() { return m_Impl->sim.Particles(); }
    graphics::Renderer& Engine::Renderer() { return m_Impl->renderer; }
    graphics::Window* Engine::Window() { return m_Impl->config.headless ? nullptr : &m_Impl->window; }
    HudCanvas& Engine::Hud() { return m_Impl->hud; }
    std::vector<graphics::PointLight>& Engine::EffectLights() { return m_Impl->gameEffectLights; }

    void Engine::SetLandTint(std::shared_ptr<const voxel::LandTint> tint) {
        if (tint && !tint->Empty())
            Log::Info("Land tint: {} x {} texels, {} KiB, baked in {:.2f} s", tint->width, tint->height, tint->texels.size() * 8 / 1024, tint->seconds);
        m_Impl->landTint = std::move(tint);
    }

    bool Engine::SetMapExtent(const voxel::MapExtent& extent) {
        Impl& s = *m_Impl;
        auto map = std::make_unique<voxel::MapBaker>();
        std::string why;
        if (!map->Start(extent, s.sim.Materials(), s.sim.WorldMaterialIds(), &why)) {
            Log::Warn("Map: extent too large ({}), the map is off", why);
            s.map.reset();
            return false;
        }
        Log::Info("Map: extent {},{} size {}x{} texels (1 m), {} KiB", extent.originMetres.x, extent.originMetres.y, extent.sizeMetres.x,
                  extent.sizeMetres.y, map->Image().Words().size() * 4 / 1024);
        s.map = std::move(map);
        return true;
    }

    voxel::MapBaker* Engine::Map() { return m_Impl->map.get(); }

    glm::vec2 Engine::HudCursor() const {
        const Impl& s = *m_Impl;
        const glm::vec2 cursor(static_cast<float>(s.input.MouseX()), static_cast<float>(s.input.MouseY()));
        if (s.config.headless) return cursor;
        // Input reports screen coordinates; the HUD is laid out in framebuffer pixels.
        const glm::ivec2 window = s.window.WindowSize();
        const glm::ivec2 framebuffer = s.window.FramebufferSize();
        if (window.x <= 0 || window.y <= 0) return cursor;
        return cursor * glm::vec2(framebuffer) / glm::vec2(window);
    }

    bool Engine::WindowFocused() const { return !m_Impl->config.headless && m_Impl->window.IsFocused(); }
    void Engine::SetImGuiInput(bool enabled) { m_Impl->ui.SetInputEnabled(enabled); }

    void Engine::SetPlayBounds(const std::optional<sim::PlayArea>& bounds) {
        if (!bounds || !bounds->Bounded()) {
            m_Impl->playBounds = glm::dvec4(0.0);
            return;
        }
        m_Impl->playBounds = glm::dvec4(bounds->min.x, bounds->min.y, bounds->max.x, bounds->max.y);
    }
    scene::Scene& Engine::Scene() { return m_Impl->sim.Scene(); }
    audio::AudioSystem& Engine::Audio() { return m_Impl->audio; }
    SoundEffects& Engine::Sounds() { return m_Impl->sounds; }

    void Engine::SetFogStyle(fx::FogStyleId style, float seaLevel) {
        const fx::FogStyle table = fx::FogStyleOf(style);
        m_Impl->fogStyle = style;
        fog.mistDensity = table.mistDensity;
        fog.mistFalloff = table.mistFalloff;
        fog.mistBase = seaLevel + table.mistBaseAboveSea;
        fog.addMax = table.addMax;
        fog.phaseG = kFogPhaseG;
        fog.sunScatter = kFogSunScatter;
    }
    fx::FogStyleId Engine::FogStyle() const { return m_Impl->fogStyle; }
    const fx::FogPuffs& Engine::FogPuffs() const { return m_Impl->fogPuffs; }
    std::span<const Engine::BlastMark> Engine::RecentBlasts() const { return m_Impl->blastMarks; }

    void Engine::SetBlastLog(bool on) { m_Impl->blastLog = on; }
    Engine::FrameTimes Engine::LastFrameTimes() const { return m_Impl->lastFrameTimes; }

    std::string Engine::ExposureLine() {
        const graphics::RenderStats& stats = m_Impl->renderer.Stats();
        const graphics::RenderSettings& rs = m_Impl->renderer.Settings();
        const std::string mean = stats.screenshotMean >= 0.0f ? std::format("{:.3f}", stats.screenshotMean) : std::string("-");
        const Impl& s = *m_Impl;
        std::string adaptation = "adaptation off";
        if (rs.eyeAdaptation && s.eye.HasMeasure())
            adaptation = std::format("adaptation on (target x{:.2f}, log2 luminance {:.2f}, x{:.2f}..x{:.2f} over the run, {} steps, "
                                     "{:.1f} us mean, {:.1f} us max)",
                                     s.eye.Target(), s.eye.Measured(), s.eyeMin, s.eyeMax, s.eyeSteps,
                                     s.eyeStepUs / std::max<uint32_t>(s.eyeSteps, 1u), s.eyeStepMaxUs);
        else if (rs.eyeAdaptation)
            adaptation = "adaptation on (no measure yet)";
        return std::format("Exposure: x{:.2f} (setting x{:.2f}, {} x{:.2f}), {}, light floor {:.4f} (dark brightness {} %), screen mean {}",
                           stats.exposure, rs.exposure, rs.eyeAdaptation && s.eye.HasMeasure() ? "eye" : "ambient",
                           stats.exposure / std::max(rs.exposure, 1.0e-6f), adaptation, stats.lightFloor,
                           static_cast<int>(std::lround(rs.darkBrightness * 100.0f)), mean);
    }

    void Engine::SetEyeAdaptation(bool on) { m_Impl->renderer.Settings().eyeAdaptation = on; }
    bool Engine::EyeAdaptationOn() const { return m_Impl->renderer.Settings().eyeAdaptation; }
    const voxel::CameraWater& Engine::ViewWater() const { return m_Impl->cameraWater.State(); }
    uint32_t Engine::ViewWaterGlows() const { return static_cast<uint32_t>(m_Impl->waterGlows.size()); }
    float Engine::EyeExposure() const { return m_Impl->eye.HasMeasure() ? m_Impl->eye.Exposure() : 0.0f; }
    float Engine::EyeTarget() const { return m_Impl->eye.HasMeasure() ? m_Impl->eye.Target() : 0.0f; }

    const FxSummary& Engine::Fx() const { return m_Impl->fx; }
    void Engine::AddSkippedBlast() { ++m_Impl->fx.skipped; }

    void Engine::ApplySettings(const GameSettings& settings, const GameSettings& previous) {
        graphics::RenderSettings& rs = m_Impl->renderer.Settings();
        if (settings.renderScale != previous.renderScale) rs.renderScale = std::clamp(settings.renderScale, 0.25f, 2.0f);
        if (settings.vsync != previous.vsync)
            rs.present = settings.vsync ? graphics::PresentPreference::FifoRelaxed : graphics::PresentPreference::Immediate;
        if (settings.playBounds != previous.playBounds) rs.playBounds = settings.playBounds;
        // [ui-1] The fog preset and the sky detail change at once (both are per-frame uniforms and a pipeline pick).
        if (settings.fog != previous.fog) rs.fogPreset = static_cast<graphics::FogPreset>(std::clamp(static_cast<int>(settings.fog), 1, 3));
        if (settings.skyDetail != previous.skyDetail) rs.skyDetail = settings.skyDetail;
        if (settings.darkBrightness != previous.darkBrightness)   // exposure.md "The light floor"
            rs.darkBrightness = static_cast<float>(std::clamp(settings.darkBrightness, 50, 200)) / 100.0f;
        if (settings.eyeAdaptation != previous.eyeAdaptation) rs.eyeAdaptation = settings.eyeAdaptation;   // exposure.md [eye-2]
        if (settings.fovDegrees != previous.fovDegrees)
            camera.fovY = glm::radians(static_cast<float>(std::clamp(settings.fovDegrees, 50, 110)));
        const std::pair<int, int> volumes[] = {{settings.masterVolume, previous.masterVolume}, {settings.sfxVolume, previous.sfxVolume},
                                               {settings.ambienceVolume, previous.ambienceVolume}, {settings.uiVolume, previous.uiVolume},
                                               {settings.musicVolume, previous.musicVolume}};
        for (uint32_t bus = 0; bus < audio::kBusCount; ++bus)
            if (volumes[bus].first != volumes[bus].second)
                m_Impl->audio.SetBusVolume(static_cast<audio::Bus>(bus), static_cast<float>(std::clamp(volumes[bus].first, 0, 100)) / 100.0f);
    }

    Engine::LivePerf Engine::LivePerformance() const {
        LivePerf perf;
        for (const Profiler::Timer& timer : Profiler::SnapshotTimers()) {
            if (timer.name == "CPU: frame") {
                perf.cpuFrameMs = timer.avgMs;
                break;
            }
        }
        for (const graphics::PassTiming& pass : m_Impl->renderer.Stats().passes)
            if (pass.name != "upload") perf.gpuMs += pass.milliseconds;
        return perf;
    }
}

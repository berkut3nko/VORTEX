module;

#include <glm/glm.hpp>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

export module vortex.sim:spread;

import vortex.voxel;
import :simulation;
import :worldop;
import :blast;

export namespace vortex::sim {

    // --- fire (docs/design/spread.md "The step schedule and budgets", "Destruction and the load check",
    //     "[spread-S2]: fire in a session") -------------------------------------------------------------------------
    //  The driver keeps an index of the chunks that hold burning ids and advances the fire in logical steps, one in
    //  every kSpreadSlotTicks ticks while its work credit allows: every stepped chunk is decided from the old ids of it
    //  and its neighbours (voxel::StepBox) and written whole. A burnout queues a site check (the island search and the
    //  load check of the chunk), and a released piece that holds fire lights the floor under it when it would land.
    //  The index, the credit and the queues decide only when and where the rule runs, never what a voxel becomes.
    //  [spread-S2] A step writes only through MapMask ops (Map_Burn, Map_Douse; at most one of each per changed chunk),
    //  so a session server emits what the offline game applies: the same ops, in the same order.

    inline constexpr uint32_t kSpreadSlotTicks = 6;               ///< a logical step at most every 6 ticks: 10 Hz at 60 Hz
    inline constexpr int64_t kSpreadWorkPerStep = 2'000'000;      ///< the credit one slot adds (work units)
    /// [spread-S2] The byte credit: one slot adds kSpreadBytesPerStep (30 KB/s at 10 Hz) up to kSpreadBytesBurst; a step
    /// is charged the encoded size of its ops whole, and the slots wait while the credit is below 0 (at most 8 slots of
    /// debt).
    inline constexpr int64_t kSpreadBytesPerStep = 3072, kSpreadBytesBurst = 24 * 1024;
    /// [spread-S2] While a driver holds this many burning voxels, a step lights no new voxel (the front waits).
    inline constexpr uint32_t kMaxBurningVoxels = 40'000;
    inline constexpr uint32_t kMaxSitesPerStep = 8, kMaxQueuedSites = 256;
    /// Kindle caps: refused while this many chunks within kKindleLocalMetres of the hit hold fire, or this many anywhere.
    inline constexpr uint32_t kKindleLocalChunks = 16, kKindleGlobalChunks = 128;
    inline constexpr double kKindleLocalMetres = 32.0, kKindleRadiusMetres = 0.5, kLandingRadiusMetres = 0.375;
    /// A released piece lights the floor only when it holds this many burning voxels.
    inline constexpr uint32_t kLandingMinBurning = 8;
    /// The longest a pitch voxel burns while the credit never holds a slot: b1 waits at most a pace, b2..b4 a pace
    /// each (4 x 10 steps), plus the slot the first step waits for.
    inline constexpr uint32_t kPitchBurnoutTicks = (4u * 10u + 1u) * kSpreadSlotTicks;
    /// [spread-S2] A pitch fill's registry expiry (Unknit) when the fire rule burns it: the longest burn after the fill
    /// lands plus two slots (the first step's alignment), so a fire the credits slowed still ends on time. At full rate
    /// the rule burns the pitch out first.
    inline constexpr uint32_t kPitchBackstopTicks = kPitchBurnoutTicks + 2u * kSpreadSlotTicks;

    struct SpreadStats {
        uint32_t steps = 0;           ///< logical steps with something awake
        uint32_t slotsWaited = 0;     ///< slots skipped: the credit was spent
        uint32_t hardCapSteps = 0;    ///< steps that left the neighbours out: over twice the credit
        uint32_t silentSteps = 0;     ///< steps with nothing awake (the step index still advances)
        uint32_t awakeMax = 0, steppedMax = 0;
        uint64_t evaluated = 0, ignited = 0, burnedOut = 0, quenched = 0;
        uint64_t recooks = 0, recooksSkipped = 0;   ///< written chunks whose collider shape changed / did not
        uint32_t sites = 0, sitesDropped = 0, releases = 0;
        uint32_t landingsEmitted = 0, landingsDropped = 0;
        uint32_t kindles = 0, kindlesRefused = 0;
        uint64_t guarded = 0;   ///< ignitions the spawn guard (noFire) held back
        uint32_t slotsWaitedBytes = 0;   ///< slots skipped: the byte credit was spent
        uint64_t ops = 0, bytes = 0;     ///< the step's MapMask ops and their encoded size
        uint32_t bytesMax = 0;           ///< the most bytes one step wrote
        uint64_t withheld = 0;           ///< ignitions the burning cap withheld
        uint32_t mismatched = 0;         ///< cells neither Map_Burn nor Map_Douse gives (a bug; left as they were)
        uint32_t dormant = 0, adopted = 0;   ///< burning chunks that left the window, chunks taken over
        double msSum = 0.0, msMax = 0.0;   ///< wall time of the steps (logged only)
        uint32_t peakBurningVoxels = 0;
        /// The lowest world voxel row a step lit (Kindles and landings not counted): fire never goes down.
        int32_t lowestStepIgnition = 2147483647;
        /// The lowest world voxel row a Kindle or a landing lit.
        int32_t lowestKindleRow = 2147483647;
    };

    enum class KindleResult : uint8_t { Done, TooMuchFire, Nothing };

    class SpreadDriver {
    public:
        /**
         * @brief Once per tick of a simulation with SimulationConfig::spread, between the game's step and the physics.
         * @details Every tick: the landing ignitions due. Every kSpreadSlotTicks ticks: the chunks edits changed are
         * re-counted, the credit refills, and one logical step runs when it is not spent (nothing burning: the step
         * index advances alone), then up to kMaxSitesPerStep site checks.
         * @param stepEdits If not null, every voxel the step and the landing ignitions changed (for PresentSpread).
         * @return The site checks that ran and the landing ignitions, in order (present them as blasts).
         */
        /// @param ops If not null, the operations the landing ignitions and the step applied, in order (a server emits
        /// them before the returned site checks' groups).
        std::vector<BlastResult> Tick(Simulation& simulation, std::vector<voxel::VoxelEdit>* stepEdits = nullptr,
                                      std::vector<AppliedOp>* ops = nullptr);
        /// @brief Applies MapShape(Map_Ignite, a sphere of `radiusMetres` at `center`) unless a cap refuses it; indexes
        /// what it lit. Nothing: no voxel changed.
        KindleResult Kindle(Simulation& simulation, const glm::dvec3& center, double radiusMetres = kKindleRadiusMetres,
                            std::vector<voxel::VoxelEdit>* edits = nullptr, std::vector<AppliedOp>* ops = nullptr);
        /// @brief Indexes `chunk` from the world now (a zone takes over a burning chunk another zone dropped).
        void Adopt(const voxel::World& world, const glm::ivec3& chunk);
        /// @brief Drops `chunk` from the index (another zone steps it now).
        void Forget(const glm::ivec3& chunk);
        /// @brief Whether `chunk` is in the index (awake or dormant).
        bool Indexes(const glm::ivec3& chunk) const { return m_Index.contains(KeyOf(chunk)); }
        /// @brief Whether `chunk` is indexed and dormant (it left the window while burning).
        bool IsDormant(const glm::ivec3& chunk) const;
        /// @brief Every indexed chunk (awake or dormant), in (y, z, x) order.
        std::vector<glm::ivec3> IndexedChunks() const;
        /// @brief The dormant chunks, in (y, z, x) order.
        std::vector<glm::ivec3> DormantChunks() const;
        /// @brief With `mayIndex` set (a zoned server): the burning chunks that left the window since the last call (they
        /// stay in the index, dormant). Empty without `mayIndex`.
        std::vector<glm::ivec3> TakeDropped() { return std::exchange(m_Dropped, {}); }
        /// @brief If set, a chunk enters the index only when this returns true (a server: no chunk another zone steps).
        std::function<bool(const glm::ivec3&)> mayIndex;
        /// @brief Voxel boxes [min, max) where fire never lights a voxel (a server: every team's spawn area; magic.md
        /// "Readability rules" 10, spread.md "[spread-S2]: fire in a session" item 11). A voxel that already burns
        /// there burns out as usual.
        std::vector<std::pair<glm::ivec3, glm::ivec3>> noFire;
        uint32_t StepIndex() const { return m_S; }      ///< s of the last logical step
        uint32_t BurningVoxels() const;
        uint32_t BurningChunks() const;
        const SpreadStats& Stats() const { return m_Stats; }
        /// @brief Sets the credit (tests: a spent credit holds slots).
        void SetCredit(int64_t credit) { m_Credit = credit; }
        /// @brief Sets the byte credit (tests).
        void SetByteCredit(int64_t credit) { m_ByteCredit = credit; }
        /// @brief Tests: compute and write the stepped chunks in reverse order (the voxels must not change).
        bool reverseOrder = false;

    private:
        using Key = std::tuple<int, int, int>;   ///< (y, z, x): the step's chunk order
        struct Entry {
            uint32_t burning = 0;
            voxel::BlockMask live{};
            bool dormant = false;   ///< not loaded: not stepped, counted again when loaded
        };
        struct Landing {
            glm::ivec3 from{0};                  ///< the lowest burning voxel of the piece
        };
        static Key KeyOf(const glm::ivec3& c) { return {c.y, c.z, c.x}; }
        static glm::ivec3 ChunkOf(const Key& k) { return {std::get<2>(k), std::get<0>(k), std::get<1>(k)}; }
        void Recount(const voxel::World& world, const glm::ivec3& chunk);
        void Step(Simulation& simulation, std::vector<voxel::VoxelEdit>* stepEdits, std::vector<AppliedOp>* ops);
        /// The planned step of one chunk: its old ids and the rule's new ids, written as MapMask ops (Burn, then Douse).
        void WriteChunk(Simulation& simulation, const glm::ivec3& chunk, const uint8_t* newIds, std::vector<voxel::VoxelEdit>* stepEdits,
                        std::vector<AppliedOp>* ops, std::vector<WorldOp>& planned);
        void QueueSite(const glm::ivec3& chunk);
        void RunSites(Simulation& simulation, std::vector<BlastResult>& out);
        void RunLandings(Simulation& simulation, uint32_t tick, std::vector<voxel::VoxelEdit>* stepEdits, std::vector<AppliedOp>* ops);
        bool CapsRefuse(const voxel::World& world, const glm::dvec3& center) const;
        bool MeetsNoFire(const glm::ivec3& min, const glm::ivec3& max) const;   ///< a noFire box meets [min, max)
        bool InNoFire(const glm::ivec3& voxel) const;

        std::map<Key, Entry> m_Index;
        uint32_t m_S = 0;
        int64_t m_Credit = kSpreadWorkPerStep;
        int64_t m_ByteCredit = kSpreadBytesBurst;
        std::vector<glm::ivec3> m_Dropped;
        std::deque<glm::ivec3> m_Sites;
        std::set<Key> m_SiteSet;
        std::multimap<uint32_t, Landing> m_Landings;
        int64_t m_FallSq1024 = 0;
        SpreadStats m_Stats;
    };

    /// @brief `Spread: s S, steps N (waited W, silent Q, hard cap H), awake A max, stepped T max, evaluated E, ignited I,
    /// burned out B, quenched Q, recooks R (skipped K), sites X (dropped Y), releases Z, landings L (dropped M), ms avg U
    /// max V, ops O, bytes Y (max Z, waited W), withheld H, mismatched M, dormant D, adopted A, table T` (T =
    /// SpreadTableHash in hex).
    std::string FormatSpreadLine(const SpreadStats& stats, uint32_t s);
}

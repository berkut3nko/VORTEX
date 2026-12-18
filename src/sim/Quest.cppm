module;

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

export module vortex.sim:quest;

import vortex.voxel;
import vortex.scene;
import :simulation;
import :spell;
import :mechanism;
import :puzzle;

// Quests and progress ([pz-3], engine/docs/design/puzzles.md "Quests and progress"): a quest is a chain of steps with one
// condition each. The plan comes from the land plan, so a server and its clients name the same places without a byte on the
// wire. The server alone (offline: the game) moves a QuestBook; a client shows the QuestStates it was sent. GPU-free.
export namespace vortex::sim {
    /// @brief What ends a step.
    enum class QuestStepKind : uint8_t {
        Seal = 1,    ///< the seal of puzzle site `site` is open while the player (or a near party member) is near it
        Reach = 2,   ///< the feet enter the goal box
        Trial = 3,   ///< the feet leave the start box and reach the goal box within `ticks`
        Tally = 4,   ///< the player holds `count` tallies
        Board = 5,   ///< the player uses the tally board
        Bounty = 6,  ///< the smugglers' leader falls near the player, who hurt a member of the gang ([foe-5])
        Deliver = 7, ///< the player carries a crate of the smugglers' goods to within kQuestDeliverMetres of the board
    };
    const char* ToString(QuestStepKind kind);

    enum QuestFlag : uint8_t {
        Quest_Taken = 1,   ///< its first step is done
        Quest_Done = 2,
        Quest_Tally = 4,   ///< it gave its tally
        Quest_Key = 8,     ///< it gave its key
    };

    /// @brief How far a player may be from a seal (and from a party member at it) to count, metres.
    inline constexpr float kQuestPartyMetres = 16.0f;
    /// @brief The most between a player's feet and a seal's middle, up or down, for the seal to count, metres.
    inline constexpr float kQuestSealHeight = 4.0f;
    /// @brief [foe-5] How far from the fallen leader a player may stand for the bounty, metres.
    inline constexpr float kBountyMetres = 30.0f;
    /// @brief [foe-5] How near the tally board a carried crate counts: the chapel's hall and its door, metres.
    inline constexpr float kQuestDeliverMetres = 8.0f;
    /// @brief How far the eye reaches the tally board, metres.
    inline constexpr float kQuestBoardReach = 3.0f;
    /// @brief The most quests of a plan and of a QuestState message.
    inline constexpr size_t kMaxQuests = 32;
    /// @brief The quest of puzzle site `key` has the id kSealQuestBase + key (keys 1 .. 255 - kSealQuestBase).
    inline constexpr uint8_t kSealQuestBase = 64;

    struct QuestStep {
        QuestStepKind kind = QuestStepKind::Board;
        std::string text;                     ///< the HUD's line
        voxel::TowerBox start;                ///< Trial
        voxel::TowerBox goal;                 ///< Reach, Trial
        uint32_t ticks = 0;                   ///< Trial
        uint8_t count = 0;                    ///< Tally
        uint32_t site = 0;                    ///< Seal: the puzzle site's key
        glm::vec3 at{0.0f};                   ///< where the step leads: the goal's middle, the seal's
        bool hasPlace = false;                ///< `at` is set (the map and the distance show it)
    };

    struct Quest {
        uint8_t id = 0;                       ///< saved and sent: never reused for another quest
        uint8_t after = 0;                    ///< opens once this quest is done (0: at once)
        std::string name;
        std::string story;                    ///< what the board says while it runs
        uint8_t reward = Quest_Tally;         ///< Quest_Tally, Quest_Key, both or 0
        bool first = false;                   ///< shown before the other open quests: what a fight just gave
        std::vector<QuestStep> steps;
    };

    struct QuestPlan {
        std::vector<Quest> quests;
        bool hasBoard = false;
        voxel::TowerBox board;                ///< the tally block and the wall over it: what E aims at
        glm::vec3 boardAt{0.0f};              ///< the slab's middle
        glm::vec3 boardStand{0.0f};           ///< the floor in front of it
        bool Empty() const { return quests.empty(); }
        const Quest* Find(uint8_t id) const;
    };

    /// @brief The quests of a world map: the chain of the tally shrines and the summit tower, given by the board in the
    /// village chapel. Empty without a chapel and a second place to go to.
    QuestPlan MakeQuestPlan(const voxel::LandStructures& structures);
    /// @brief One more quest of one step: the seal of puzzle site `key` at `middle` gives a tally. False when the plan is
    /// full or the key has no id.
    bool AddSealQuest(QuestPlan& plan, uint32_t key, std::string name, const glm::vec3& middle);
    /// @brief The seal quests of `sites`, in place of those the plan has: one for each site with a seal, under its template's name.
    void SetSealQuests(QuestPlan& plan, std::span<const PuzzlePlacement> sites);
    /// @brief Bumped when MakeQuestPlan gives another chain for the same map: part of net::BuildHash, so both sides of a
    /// session name the same steps.
    inline constexpr uint32_t kQuestPlanRevision = 2;

    /// @brief One quest of one player, as it is sent and saved.
    struct QuestState {
        uint8_t id = 0;
        uint8_t step = 0;    ///< the steps done
        uint8_t flags = 0;   ///< QuestFlag
        friend bool operator==(const QuestState&, const QuestState&) = default;
    };

    /// @brief The tallies (Quest_Tally) or keys (Quest_Key) among `states`.
    uint32_t CountQuestFlag(std::span<const QuestState> states, QuestFlag flag);
    /// @brief [foe-5] What finished quests changed on a player's figure, as the Roster carries it.
    enum PlayerLook : uint8_t { Look_Mage = 0, Look_Smuggler = 1, Look_Warden = 2 };
    /// @brief The quest that gives `look` is done: the smugglers' cache, or the last seal of the mine's maze (Look_Warden).
    bool HasLook(std::span<const QuestState> states, PlayerLook look);
    /// @brief The look shown: Look_Warden before Look_Smuggler before Look_Mage.
    PlayerLook LookOf(std::span<const QuestState> states);
    /// @brief The quest shown now: the first of the plan that is open and not done, a quest with `first` before the others,
    /// seal quests last; null when there is none. `goods`: crates of goods lie ready, so a quest to deliver one comes before all.
    const Quest* CurrentQuest(const QuestPlan& plan, std::span<const QuestState> states, uint8_t* step = nullptr, bool goods = false);
    /// @brief The open quest whose step is a timed run, shown or not; null when there is none.
    const Quest* CurrentTrial(const QuestPlan& plan, std::span<const QuestState> states, uint8_t* step = nullptr);
    /// @brief The further progress of both per quest (the most steps, every flag), by id.
    std::vector<QuestState> MergeQuests(std::span<const QuestState> a, std::span<const QuestState> b);

    /// @brief The clock of one Trial step: armed in the start box, runs from the tick the feet leave it.
    struct TrialClock {
        uint8_t quest = 0;       ///< whose trial this is (another quest's clears it)
        bool armed = false;
        uint32_t started = 0;    ///< the tick it started, 0: it does not run
        enum class Change : uint8_t { None, Started, Failed, Done };
        /// @brief One test of `step` at `tick`.
        Change Step(const QuestStep& step, uint8_t questId, const glm::vec3& feet, uint32_t tick);
        bool Running() const { return started != 0; }
        /// @brief Ticks left at `tick` while it runs.
        uint32_t Left(const QuestStep& step, uint32_t tick) const;
    };

    struct QuestEvent {
        enum class Kind : uint8_t { Step = 1, Done = 2, TrialStarted = 3, TrialFailed = 4 };
        Kind kind = Kind::Step;
        uint8_t quest = 0;
        uint8_t step = 0;   ///< the steps done now
    };

    /// @brief What a QuestBook reads of the world.
    struct QuestInput {
        uint32_t tick = 0;
        glm::vec3 feet{0.0f};
        std::span<const glm::vec3> mates;                    ///< the feet of the other party members
        std::function<bool(uint32_t site)> sealOpen;         ///< empty: no seal is open
        bool bounty = false;                                 ///< [foe-5] the leader's bounty is this player's
        bool goods = false;                                  ///< [foe-5] the player holds a crate of the smugglers' goods
    };

    // ---- The smugglers' goods ([foe-5], engine/docs/design/enemies.md "`[foe-5]` as built") ---------------------------
    inline constexpr size_t kGoodsCrates = 3;         ///< crates the leader drops
    inline constexpr uint32_t kGoodsTicks = 18000;    ///< a crate that nobody holds goes after 300 s
    /// @brief Up to kGoodsCrates corners (metres) for crates of `size` voxels round `at`: on the ground, in free air, apart.
    std::vector<glm::dvec3> GoodsSpots(const voxel::World& world, const glm::vec3& at, const glm::ivec3& size);

    /// @brief One player's progress.
    class QuestBook {
    public:
        void Load(std::span<const QuestState> states);
        /// @brief Every quest with progress, by id.
        const std::vector<QuestState>& States() const { return m_States; }
        /// @brief Tests the current step of every open quest; a step that is done opens the next one in the same call.
        std::vector<QuestEvent> Step(const QuestPlan& plan, const QuestInput& in);
        /// @brief The player used the tally board: the Board step of every open quest is done.
        std::vector<QuestEvent> UseBoard(const QuestPlan& plan);
        uint32_t Tallies() const { return CountQuestFlag(m_States, Quest_Tally); }
        const TrialClock& Trial() const { return m_Trial; }

    private:
        std::vector<QuestEvent> Advance(const QuestPlan& plan, const QuestInput* in);   ///< null: the board was used
        QuestState& StateOf(uint8_t id);
        std::vector<QuestState> m_States;
        TrialClock m_Trial;
    };

    /// @brief The look from `eye` along `dir` (unit length) meets the board's front within kQuestBoardReach; `distance`: where.
    bool AimsAtBoard(const QuestPlan& plan, const glm::dvec3& eye, const glm::vec3& dir, double* distance = nullptr);
    /// @brief A use at `tick` reads the board: the look meets it, no wall is before it and no use target is in reach (a crate
    /// before the board is picked up first). One rule for the server, the prompt and the offline game; `hooks` as FindUseTarget's.
    bool ReadsBoard(const Simulation& simulation, const QuestPlan& plan, const glm::dvec3& eye, const glm::vec3& dir, uint32_t tick,
                    const UseTargetHooks* hooks = nullptr);

    // ---- The save file ------------------------------------------------------------------------------------------------
    /// @brief The longest player name, bytes.
    inline constexpr size_t kMaxPlayerName = 24;
    /// @brief 1 to kMaxPlayerName letters, digits, '-' or '_'.
    bool ValidPlayerName(std::string_view name);
    /// @brief The most names a store keeps; a further new name is kept for its connection only.
    inline constexpr size_t kMaxQuestNames = 4096;

    /// @brief Progress by player name, and its text: one line `name <tab> quest <tab> step <tab> flags` per quest.
    class QuestStore {
    public:
        /// @brief Merges `states` into the name's. False for a bad name or a full store.
        bool Put(const std::string& name, std::span<const QuestState> states);
        /// @brief The name's progress, null for an unknown name.
        const std::vector<QuestState>* Find(const std::string& name) const;
        size_t Size() const { return m_Names.size(); }
        std::string Format() const;
        /// @brief Reads a file's text into the store; returns the number of lines skipped as malformed.
        uint32_t Parse(std::string_view text);
        /// @brief Reads `path` (a missing file is an empty store). False when it exists and cannot be read.
        bool Load(const std::string& path);
        /// @brief Writes `path` through a file beside it and a rename, so a crash leaves the old or the new file.
        bool Save(const std::string& path) const;

    private:
        std::map<std::string, std::vector<QuestState>> m_Names;
        std::vector<std::string> m_Other;   ///< lines that were skipped (a newer build's, a typing error): written back as they were
    };

    // ---- The second hint line (puzzles.md "Readability" 4), from the mechanisms alone --------------------------------
    inline constexpr double kPuzzleHelpMetres = 12.0;
    inline constexpr uint32_t kPuzzleHelpTicks = 3600;
    /// @brief A spell that works a device of this look (the one its template's solution casts).
    SpellId SpellForDevice(scene::MechanismKind kind, uint8_t element, uint8_t form);

    /// @brief Finds the player who stands before a puzzle and makes no progress.
    class PuzzleHelp {
    public:
        /// @brief Every tick or frame: the spell to name once an unlit device was within kPuzzleHelpMetres for
        /// kPuzzleHelpTicks and no device there came nearer to its end.
        std::optional<SpellId> Update(const Simulation& simulation, const glm::vec3& feet, uint32_t tick);

    private:
        bool m_Near = false;
        uint32_t m_Since = 0;
        std::vector<std::pair<scene::Entity, int32_t>> m_Seen;   ///< the devices near the last time, with their positions
    };
}

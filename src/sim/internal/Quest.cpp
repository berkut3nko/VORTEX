module;

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

module vortex.sim;

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.scene;

// Quests and progress ([pz-3], engine/docs/design/puzzles.md "Quests and progress").
namespace vortex::sim {

    namespace {
        constexpr uint8_t kQuestShrines = 1, kQuestRace = 2, kQuestStair = 3, kQuestBounty = 4, kQuestCache = 5, kQuestGoods = 6;
        constexpr float kRunSpeed = 7.0f;       ///< m/s: the player's run on open ground
        constexpr float kRaceSlack = 2.0f;      ///< the race's time over the straight line at a run: water, slopes, the doors
        constexpr float kRaceSpare = 10.0f;     ///< seconds more
        constexpr float kTicksPerSecond = 60.0f;

        constexpr uint8_t kStairTallies = 2;    ///< what the high stair asks for first

        glm::vec3 Middle(const voxel::TowerBox& b) { return 0.5f * (b.min + b.max); }

        /// The box with room for feet that stand a little under or over its floor.
        voxel::TowerBox ForFeet(voxel::TowerBox b) {
            b.min.y -= 0.25f;
            return b;
        }

        QuestStep BoardStep(const QuestPlan& plan, std::string text) {
            QuestStep s;
            s.kind = QuestStepKind::Board;
            s.text = std::move(text);
            s.at = plan.boardAt;
            s.hasPlace = true;
            return s;
        }

        QuestStep ReachStep(const voxel::TowerBox& goal, std::string text) {
            QuestStep s;
            s.kind = QuestStepKind::Reach;
            s.text = std::move(text);
            s.goal = ForFeet(goal);
            s.at = Middle(goal);
            s.hasPlace = true;
            return s;
        }

        bool Near(const glm::vec3& a, const glm::vec3& b, float metres) {
            const glm::vec3 d = a - b;
            return glm::dot(d, d) <= metres * metres;
        }

        const QuestState* StateIn(std::span<const QuestState> states, uint8_t id) {
            for (const QuestState& s : states)
                if (s.id == id) return &s;
            return nullptr;
        }

        bool IsDone(std::span<const QuestState> states, uint8_t id) {
            const QuestState* s = StateIn(states, id);
            return s != nullptr && (s->flags & Quest_Done) != 0;
        }

        bool IsOpen(const Quest& q, std::span<const QuestState> states) { return (q.after == 0 || IsDone(states, q.after)) && !IsDone(states, q.id); }
    }

    const char* ToString(QuestStepKind kind) {
        switch (kind) {
            case QuestStepKind::Seal: return "seal";
            case QuestStepKind::Reach: return "reach";
            case QuestStepKind::Trial: return "trial";
            case QuestStepKind::Tally: return "tally";
            case QuestStepKind::Board: return "board";
            case QuestStepKind::Bounty: return "bounty";
            case QuestStepKind::Deliver: return "deliver";
        }
        return "?";
    }

    namespace {
        /// The step an open quest is at. A map with fewer places has a shorter quest of the same id: its last step then.
        uint8_t StepOf(const Quest& q, const QuestState* s) {
            return static_cast<uint8_t>(std::min<size_t>(s ? s->step : 0u, q.steps.size() - 1));
        }
    }

    const Quest* QuestPlan::Find(uint8_t id) const {
        for (const Quest& q : quests)
            if (q.id == id) return &q;
        return nullptr;
    }

    QuestPlan MakeQuestPlan(const voxel::LandStructures& structures) {
        QuestPlan plan;
        const voxel::LandStructureSite* chapel = voxel::FindLandStructure(structures, voxel::LandStructureKind::Chapel);
        if (!chapel || chapel->plan.walkTargets.size() < 2) return plan;
        // The tally block stands at the back wall, between the two corners of the chapel's walk targets and 0.75 m past them.
        const glm::vec3 corners = 0.5f * (chapel->plan.walkTargets[0] + chapel->plan.walkTargets[1]);
        glm::vec3 in = corners - chapel->plan.walkFrom;
        in.y = 0.0f;
        if (glm::dot(in, in) < 1.0f) return plan;
        in = glm::normalize(in);
        const glm::vec3 side(-in.z, 0.0f, in.x);
        const glm::vec3 foot = corners + in * 0.75f;
        const glm::vec3 half = glm::abs(in) * 0.6f + glm::abs(side) * 1.0f;

        std::vector<voxel::TallyShrine> shrines;
        for (const voxel::LandStructureSite& site : structures.sites)
            if (const voxel::TallyShrine s = voxel::TallyShrineOf(site); s.placed) shrines.push_back(s);
        const auto away = [&](const voxel::TallyShrine& s) {
            const glm::vec3 d = s.door - foot;
            return d.x * d.x + d.z * d.z;
        };
        std::stable_sort(shrines.begin(), shrines.end(), [&](const voxel::TallyShrine& a, const voxel::TallyShrine& b) { return away(a) < away(b); });
        voxel::SummitTowerCourse tower;
        if (const voxel::LandStructureSite* site = voxel::FindLandStructure(structures, voxel::LandStructureKind::SummitTower)) tower = voxel::SummitTowerCourseOf(*site);
        if (shrines.empty() && !tower.placed) return plan;

        plan.hasBoard = true;
        plan.board = {foot - half, foot + half + glm::vec3(0.0f, 2.75f, 0.0f)};
        plan.boardAt = foot + glm::vec3(0.0f, 1.25f, 0.0f);
        plan.boardStand = foot - in * 1.4f;

        uint8_t last = 0;
        const auto add = [&](Quest q) {
            q.after = last;   // a map without one of the places leaves its quest out; the next one follows the last there is
            last = q.id;
            plan.quests.push_back(std::move(q));
        };
        if (!shrines.empty()) {
            Quest q;
            q.id = kQuestShrines;
            q.name = "THE LEDGER'S SHRINES";
            q.story = shrines.size() > 1 ? "The Ledgerwards keep count in shrines outside the village. Stand in the halls of the two nearest, then come back to this board."
                                         : "The Ledgerwards keep count in a shrine outside the village. Stand in its hall, then come back to this board.";
            q.steps.push_back(BoardStep(plan, "READ THE TALLY BOARD IN THE CHAPEL"));
            q.steps.push_back(ReachStep(shrines[0].hall, shrines.size() > 1 ? "STAND IN THE NEAR SHRINE" : "STAND IN THE SHRINE"));
            if (shrines.size() > 1) q.steps.push_back(ReachStep(shrines[1].hall, "STAND IN THE FAR SHRINE"));
            q.steps.push_back(BoardStep(plan, "RETURN TO THE TALLY BOARD"));
            add(std::move(q));
        }
        if (shrines.size() > 1) {
            Quest q;
            q.id = kQuestRace;
            q.name = "THE COURIER'S RUN";
            q.steps.push_back(BoardStep(plan, "READ THE TALLY BOARD IN THE CHAPEL"));
            QuestStep run;
            run.kind = QuestStepKind::Trial;
            run.text = "RUN FROM THE NEAR SHRINE TO THE FAR ONE";
            run.start = ForFeet(shrines[0].hall);
            run.goal = ForFeet(shrines[1].hall);
            const glm::vec3 d = Middle(shrines[1].hall) - Middle(shrines[0].hall);
            const float seconds = std::sqrt(d.x * d.x + d.z * d.z) / kRunSpeed * kRaceSlack + kRaceSpare;
            run.ticks = static_cast<uint32_t>(std::ceil(seconds / 5.0f) * 5.0f * kTicksPerSecond);
            run.at = Middle(shrines[1].hall);
            run.hasPlace = true;
            q.story = std::format("A courier ran from the near shrine to the far one in {} seconds. The clock starts when you leave the near hall. Run, dash, freeze the water: any way counts.",
                                  run.ticks / static_cast<uint32_t>(kTicksPerSecond));
            q.steps.push_back(std::move(run));
            q.steps.push_back(BoardStep(plan, "RETURN TO THE TALLY BOARD"));
            add(std::move(q));
        }
        if (tower.placed) {
            Quest q;
            q.id = kQuestStair;
            q.name = "THE HIGH STAIR";
            q.story = "The last count is kept at the top of the summit tower. Each turn of its stair asks for a spell. Stand at the top, then come back to this board.";
            QuestStep tallies;
            tallies.kind = QuestStepKind::Tally;
            tallies.count = static_cast<uint8_t>(std::min<size_t>(plan.quests.size(), kStairTallies));
            tallies.text = std::format("COLLECT {} TALLIES", tallies.count);
            q.steps.push_back(std::move(tallies));
            q.steps.push_back(ReachStep({tower.door - glm::vec3(3.0f, 1.0f, 3.0f), tower.door + glm::vec3(3.0f, 3.0f, 3.0f)}, "GO TO THE SUMMIT TOWER'S DOOR"));
            q.steps.push_back(ReachStep(tower.top, "CLIMB TO THE TOP OF THE SUMMIT TOWER"));
            q.steps.push_back(BoardStep(plan, "RETURN TO THE TALLY BOARD"));
            add(std::move(q));
        }
        if (!structures.smugglers.Empty()) {
            // [foe-5] The bounty is open from the start (a player may meet the gang first); the cache and the goods follow it.
            const voxel::SmugglerStop* camp = nullptr;   // the one nearest the board: where the search starts
            const auto d2 = [&](const glm::vec3& p) { return (p.x - foot.x) * (p.x - foot.x) + (p.z - foot.z) * (p.z - foot.z); };
            for (const voxel::SmugglerStop& s : structures.smugglers.stops)
                if (s.camp && (camp == nullptr || d2(s.middle) < d2(camp->middle))) camp = &s;
            Quest q;
            q.id = kQuestBounty;
            q.name = "THE SMUGGLERS' BOUNTY";
            q.story = "Six smugglers walk the forest east of the village, from camp to camp. A count stands on their leader's head for everyone who fights them.";
            q.reward = Quest_Tally | Quest_Key;
            QuestStep fight;
            fight.kind = QuestStepKind::Bounty;
            fight.text = "DEFEAT THE SMUGGLERS' LEADER IN THE EASTERN FOREST";
            if (camp != nullptr) {
                fight.at = camp->middle;
                fight.hasPlace = true;
            }
            q.steps.push_back(std::move(fight));
            plan.quests.push_back(std::move(q));

            // The cache: the ruined hall nearest the trail.
            const voxel::LandStructureSite* ruin = nullptr;
            float best = 0.0f;
            for (const voxel::LandStructureSite& site : structures.sites) {
                if (site.kind != voxel::LandStructureKind::RuinedHall) continue;
                for (const glm::vec3& p : structures.smugglers.points) {
                    const glm::vec2 d = glm::vec2(p.x, p.z) - site.at;
                    const float away2 = glm::dot(d, d);
                    if (ruin != nullptr && away2 >= best) continue;
                    ruin = &site;
                    best = away2;
                }
            }
            if (ruin != nullptr) {
                Quest cache;
                cache.id = kQuestCache;
                cache.after = kQuestBounty;
                cache.name = "THE SMUGGLERS' CACHE";
                cache.story = "The leader's key has a mark on it: a gable without a roof. The smugglers keep their own clothes and their count book in the old hall in the forest.";
                cache.reward = 0;
                cache.first = true;
                const glm::vec3 at(ruin->at.x, ruin->ground, ruin->at.y);
                cache.steps.push_back(ReachStep({at - glm::vec3(3.0f, 1.5f, 3.0f), at + glm::vec3(3.0f, 3.5f, 3.0f)}, "TAKE THE KEY TO THE RUINED HALL"));
                plan.quests.push_back(std::move(cache));
            }
            Quest goods;
            goods.id = kQuestGoods;
            goods.after = kQuestBounty;
            goods.name = "STOLEN GOODS";
            goods.story = "The smugglers' crates belong to the village. When their leader falls the crates lie round him. Carry one to this board.";
            QuestStep carry;
            carry.kind = QuestStepKind::Deliver;
            carry.text = "CARRY A CRATE TO THE TALLY BOARD";
            carry.at = plan.boardAt;
            carry.hasPlace = true;
            goods.steps.push_back(std::move(carry));
            plan.quests.push_back(std::move(goods));
        }
        return plan;
    }

    bool AddSealQuest(QuestPlan& plan, uint32_t key, std::string name, const glm::vec3& middle) {
        if (key == 0 || key > 255u - kSealQuestBase || plan.quests.size() >= kMaxQuests || plan.Find(static_cast<uint8_t>(kSealQuestBase + key))) return false;
        Quest q;
        q.id = static_cast<uint8_t>(kSealQuestBase + key);
        q.name = std::move(name);
        q.story = "A seal shuts this vault. The glyphs on its runes name the spells that open it. The count is behind the seal.";
        QuestStep s;
        s.kind = QuestStepKind::Seal;
        s.text = "OPEN THE SEAL";
        s.site = key;
        s.at = middle;
        s.hasPlace = true;
        q.steps.push_back(std::move(s));
        plan.quests.push_back(std::move(q));
        return true;
    }

    void SetSealQuests(QuestPlan& plan, std::span<const PuzzlePlacement> sites) {
        std::erase_if(plan.quests, [](const Quest& q) { return q.id > kSealQuestBase; });
        for (const PuzzlePlacement& p : sites) {
            if (!p.tally) continue;
            for (const PuzzleDeviceSpec& d : p.t.devices) {
                if (d.kind != scene::MechanismKind::Seal) continue;
                std::string name = p.t.name;
                for (char& c : name) c = c == '-' ? ' ' : static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
                if (!AddSealQuest(plan, p.key, std::move(name), glm::vec3(d.middle))) Log::Warn("Quest: site {} gives no tally", p.key);
                break;
            }
        }
    }

    uint32_t CountQuestFlag(std::span<const QuestState> states, QuestFlag flag) {
        return static_cast<uint32_t>(std::count_if(states.begin(), states.end(), [&](const QuestState& s) { return (s.flags & flag) != 0; }));
    }

    bool HasLook(std::span<const QuestState> states, PlayerLook look) {
        switch (look) {
            case Look_Mage: return true;
            case Look_Smuggler: return IsDone(states, kQuestCache);
            case Look_Warden: return IsDone(states, static_cast<uint8_t>(kSealQuestBase + kMazePuzzleKey + 2));
        }
        return false;
    }

    PlayerLook LookOf(std::span<const QuestState> states) {
        return HasLook(states, Look_Warden) ? Look_Warden : HasLook(states, Look_Smuggler) ? Look_Smuggler : Look_Mage;
    }

    std::vector<glm::dvec3> GoodsSpots(const voxel::World& world, const glm::vec3& at, const glm::ivec3& size) {
        const double vs = static_cast<double>(world.VoxelSize());
        std::vector<glm::dvec3> spots;
        // Two rings of eight columns round the place: the crates lie round the leader, never on him.
        constexpr std::array<glm::ivec2, 8> kRound = {{{2, 0}, {-2, 0}, {0, 2}, {0, -2}, {2, 2}, {-2, -2}, {2, -2}, {-2, 2}}};
        for (int ring = 1; ring <= 2 && spots.size() < kGoodsCrates; ++ring) {
            for (const glm::ivec2& r : kRound) {
                if (spots.size() >= kGoodsCrates) break;
                const glm::dvec3 from(static_cast<double>(at.x) + r.x * ring * 0.8, static_cast<double>(at.y) + 2.0, static_cast<double>(at.z) + r.y * ring * 0.8);
                const voxel::WorldRayHit hit = world.Raycast(from, {0.0f, -1.0f, 0.0f}, 5.0f);
                if (!hit.hit || hit.distance <= 0.0f) continue;   // no ground there, or the column starts inside a tree
                glm::ivec3 lo = hit.voxel + glm::ivec3(-size.x / 2, 1, -size.z / 2);
                // Over a slope's high side: at most four voxels up until the box is free.
                for (int up = 0; up <= 4; ++up, ++lo.y) {
                    bool free = true;
                    for (int y = 0; y < size.y && free; ++y)
                        for (int z = 0; z < size.z && free; ++z)
                            for (int x = 0; x < size.x && free; ++x) free = world.GetVoxel(lo + glm::ivec3(x, y, z)) == 0;
                    if (!free) continue;
                    spots.push_back(glm::dvec3(lo) * vs);
                    break;
                }
            }
        }
        return spots;
    }

    const Quest* CurrentQuest(const QuestPlan& plan, std::span<const QuestState> states, uint8_t* step, bool goods) {
        const auto rank = [goods](const Quest& q) { return goods && q.steps.front().kind == QuestStepKind::Deliver ? 2 : q.first ? 1 : 0; };
        const Quest* shown = nullptr;
        for (const Quest& q : plan.quests)
            if (IsOpen(q, states) && (shown == nullptr || rank(q) > rank(*shown))) shown = &q;
        if (shown != nullptr && step) *step = StepOf(*shown, StateIn(states, shown->id));
        return shown;
    }

    const Quest* CurrentTrial(const QuestPlan& plan, std::span<const QuestState> states, uint8_t* step) {
        for (const Quest& q : plan.quests) {
            if (!IsOpen(q, states)) continue;
            const uint8_t at = StepOf(q, StateIn(states, q.id));
            if (q.steps[at].kind != QuestStepKind::Trial) continue;
            if (step) *step = at;
            return &q;
        }
        return nullptr;
    }

    std::vector<QuestState> MergeQuests(std::span<const QuestState> a, std::span<const QuestState> b) {
        std::map<uint8_t, QuestState> all;
        for (const std::span<const QuestState> part : {a, b})
            for (const QuestState& s : part) {
                QuestState& m = all[s.id];
                m.id = s.id;
                m.step = std::max(m.step, s.step);
                m.flags |= s.flags;
            }
        std::vector<QuestState> out;
        for (const auto& [id, s] : all) out.push_back(s);
        return out;
    }

    TrialClock::Change TrialClock::Step(const QuestStep& step, uint8_t questId, const glm::vec3& feet, uint32_t tick) {
        if (quest != questId) *this = TrialClock{questId};
        if (step.start.Contains(feet)) {   // back at the start: the clock waits again
            armed = true;
            started = 0;
            return Change::None;
        }
        if (!Running()) {
            if (!armed) return Change::None;
            armed = false;
            started = std::max(tick, 1u);
            return Change::Started;
        }
        if (tick - started > step.ticks) {
            started = 0;
            return Change::Failed;
        }
        if (!step.goal.Contains(feet)) return Change::None;
        *this = TrialClock{};
        return Change::Done;
    }

    uint32_t TrialClock::Left(const QuestStep& step, uint32_t tick) const {
        const uint32_t gone = tick >= started ? tick - started : 0u;
        return Running() && gone < step.ticks ? step.ticks - gone : 0u;
    }

    void QuestBook::Load(std::span<const QuestState> states) {
        m_States = MergeQuests(states, {});
        m_Trial = {};
    }

    QuestState& QuestBook::StateOf(uint8_t id) {
        const auto it = std::lower_bound(m_States.begin(), m_States.end(), id, [](const QuestState& s, uint8_t v) { return s.id < v; });
        if (it != m_States.end() && it->id == id) return *it;
        return *m_States.insert(it, QuestState{id, 0, 0});
    }

    std::vector<QuestEvent> QuestBook::Advance(const QuestPlan& plan, const QuestInput* in) {
        std::vector<QuestEvent> events;
        bool timed = false;   // one clock: the first open trial has it
        for (const Quest& q : plan.quests) {
            while (IsOpen(q, m_States)) {
                const QuestState* now = StateIn(m_States, q.id);
                const uint8_t at = StepOf(q, now);
                const QuestStep& step = q.steps[at];
                bool done = false;
                switch (step.kind) {
                    case QuestStepKind::Board: done = in == nullptr; break;
                    case QuestStepKind::Tally: done = Tallies() >= step.count; break;
                    case QuestStepKind::Bounty: done = in != nullptr && in->bounty; break;
                    case QuestStepKind::Deliver: done = in != nullptr && in->goods && Near(in->feet, step.at, kQuestDeliverMetres); break;
                    case QuestStepKind::Reach: done = in != nullptr && step.goal.Contains(in->feet); break;
                    case QuestStepKind::Trial: {
                        if (in == nullptr || timed) break;
                        timed = true;
                        const TrialClock::Change c = m_Trial.Step(step, q.id, in->feet, in->tick);
                        if (c == TrialClock::Change::Started) events.push_back({QuestEvent::Kind::TrialStarted, q.id, at});
                        if (c == TrialClock::Change::Failed) events.push_back({QuestEvent::Kind::TrialFailed, q.id, at});
                        done = c == TrialClock::Change::Done;
                        break;
                    }
                    case QuestStepKind::Seal: {
                        if (in == nullptr || !in->sealOpen || !in->sealOpen(step.site)) break;
                        // On the seal's level: a hall over a vault is not at its seal.
                        if (std::abs(in->feet.y - step.at.y) > kQuestSealHeight) break;
                        done = Near(in->feet, step.at, kQuestPartyMetres);
                        for (const glm::vec3& mate : in->mates)
                            done = done || (Near(mate, step.at, kQuestPartyMetres) && Near(in->feet, mate, kQuestPartyMetres));
                        break;
                    }
                }
                if (!done) break;
                QuestState& s = StateOf(q.id);
                s.step = static_cast<uint8_t>(at + 1);
                s.flags |= Quest_Taken;
                const bool last = s.step >= q.steps.size();
                if (last) s.flags |= static_cast<uint8_t>(Quest_Done | q.reward);
                events.push_back({last ? QuestEvent::Kind::Done : QuestEvent::Kind::Step, q.id, s.step});
            }
        }
        return events;
    }

    std::vector<QuestEvent> QuestBook::Step(const QuestPlan& plan, const QuestInput& in) { return Advance(plan, &in); }
    std::vector<QuestEvent> QuestBook::UseBoard(const QuestPlan& plan) { return Advance(plan, nullptr); }

    bool AimsAtBoard(const QuestPlan& plan, const glm::dvec3& eye, const glm::vec3& dir, double* distance) {
        if (!plan.hasBoard) return false;
        const glm::dvec3 front = glm::dvec3(plan.boardStand - plan.boardAt), from = eye - glm::dvec3(plan.boardAt);
        if (front.x * from.x + front.z * from.z <= 0.0) return false;   // behind it, outside the chapel's wall
        double enter = 0.0, leave = kQuestBoardReach;
        for (int a = 0; a < 3; ++a) {
            const double lo = static_cast<double>(plan.board.min[a]) - eye[a], hi = static_cast<double>(plan.board.max[a]) - eye[a];
            const double d = dir[a];
            if (std::abs(d) < 1.0e-6) {
                if (lo > 0.0 || hi < 0.0) return false;
                continue;
            }
            enter = std::max(enter, std::min(lo / d, hi / d));
            leave = std::min(leave, std::max(lo / d, hi / d));
        }
        if (distance) *distance = enter;
        return enter <= leave;
    }

    bool ReadsBoard(const Simulation& simulation, const QuestPlan& plan, const glm::dvec3& eye, const glm::vec3& dir, uint32_t tick, const UseTargetHooks* hooks) {
        double distance = 0.0;
        if (!AimsAtBoard(plan, eye, dir, &distance)) return false;
        const voxel::WorldRayHit wall = simulation.World().Raycast(eye, dir, kQuestBoardReach);
        if (wall.hit && static_cast<double>(wall.distance) < distance - 0.25) return false;
        UseTarget target;
        return !FindUseTarget(simulation, eye, dir, tick, target, hooks) || target.kind == UseTargetKind::None || target.kind == UseTargetKind::Info;
    }

    // ---- The save file ------------------------------------------------------------------------------------------------

    bool ValidPlayerName(std::string_view name) {
        return !name.empty() && name.size() <= kMaxPlayerName && std::all_of(name.begin(), name.end(), [](char c) {
            return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
        });
    }

    bool QuestStore::Put(const std::string& name, std::span<const QuestState> states) {
        if (!ValidPlayerName(name)) return false;
        const auto it = m_Names.find(name);
        if (it == m_Names.end() && m_Names.size() >= kMaxQuestNames) return false;
        std::vector<QuestState>& mine = it == m_Names.end() ? m_Names[name] : it->second;
        mine = MergeQuests(mine, states);
        return true;
    }

    const std::vector<QuestState>* QuestStore::Find(const std::string& name) const {
        const auto it = m_Names.find(name);
        return it == m_Names.end() ? nullptr : &it->second;
    }

    std::string QuestStore::Format() const {
        std::string out = "# Shredborne quests: name, quest, steps done, flags (1 taken, 2 done, 4 tally, 8 key)\n";
        for (const auto& [name, states] : m_Names)
            for (const QuestState& s : states) out += std::format("{}\t{}\t{}\t{}\n", name, s.id, s.step, s.flags);
        for (const std::string& line : m_Other) out += line + '\n';
        return out;
    }

    uint32_t QuestStore::Parse(std::string_view text) {
        uint32_t skipped = 0;
        for (size_t start = 0; start < text.size();) {
            const size_t end = std::min(text.find('\n', start), text.size());
            std::string_view line = text.substr(start, end - start);
            start = end + 1;
            if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
            if (line.empty() || line.front() == '#') continue;
            std::array<std::string_view, 4> part{};
            size_t parts = 0;
            for (size_t at = 0; at <= line.size() && parts < 5;) {
                const size_t tab = std::min(line.find('\t', at), line.size());
                if (parts < 4) part[parts] = line.substr(at, tab - at);
                ++parts;
                at = tab + 1;
            }
            std::array<uint8_t, 3> v{};
            bool ok = parts == 4;
            for (size_t i = 0; i < 3 && ok; ++i) {
                const std::string_view p = part[i + 1];
                const auto [stop, ec] = std::from_chars(p.data(), p.data() + p.size(), v[i]);
                ok = ec == std::errc() && stop == p.data() + p.size() && !p.empty();
            }
            ok = ok && v[0] != 0 && v[2] <= (Quest_Taken | Quest_Done | Quest_Tally | Quest_Key);
            const QuestState s{v[0], v[1], v[2]};
            if (!ok || !Put(std::string(part[0]), std::span<const QuestState>(&s, 1))) {
                ++skipped;
                m_Other.emplace_back(line);
            }
        }
        return skipped;
    }

    bool QuestStore::Load(const std::string& path) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec) && !ec) return true;
        const uint64_t size = ec ? 0u : std::filesystem::file_size(path, ec);
        std::string text;
        if (!ec) {
            text.resize(static_cast<size_t>(size));
            std::ifstream in(path, std::ios::binary);
            in.read(text.data(), static_cast<std::streamsize>(text.size()));
            if (!in || in.gcount() != static_cast<std::streamsize>(text.size())) ec = std::make_error_code(std::errc::io_error);
        }
        if (ec) {
            Log::Warn("Quest: {}: cannot be read: {}", path, ec.message());
            return false;
        }
        if (const uint32_t skipped = Parse(text); skipped > 0) Log::Warn("Quest: {}: {} line(s) not understood, kept as they are", path, skipped);
        return true;
    }

    bool QuestStore::Save(const std::string& path) const {
        const std::filesystem::path file(path), part(path + ".part");
        std::error_code ec;
        if (file.has_parent_path()) std::filesystem::create_directories(file.parent_path(), ec);
        {
            std::ofstream out(part, std::ios::binary | std::ios::trunc);
            out << Format();
            out.close();
            if (!out) {
                Log::Warn("Quest: {}: cannot be written", part.string());
                return false;
            }
        }
        std::filesystem::rename(part, file, ec);
        if (ec) Log::Warn("Quest: {}: {}", path, ec.message());
        return !ec;
    }

    // ---- The second hint line -----------------------------------------------------------------------------------------

    SpellId SpellForDevice(scene::MechanismKind kind, uint8_t element, uint8_t form) {
        if (kind == scene::MechanismKind::Brazier) return kFireball;
        return MakeSpell(static_cast<Form>(form & 3), static_cast<Element>(element & 3));
    }

    std::optional<SpellId> PuzzleHelp::Update(const Simulation& simulation, const glm::vec3& feet, uint32_t tick) {
        const float vs = simulation.World().VoxelSize();
        const scene::Mechanism* best = nullptr;
        double bestD2 = 0.0;
        bool progress = false;
        std::vector<std::pair<scene::Entity, int32_t>> seen;
        for (const auto [entity, m] : simulation.Scene().Registry().view<const scene::Mechanism>().each()) {
            if (m.desc.kind < scene::MechanismKind::Rune || m.desc.kind > scene::MechanismKind::Vane || m.track.count == 0) continue;
            const MechanismPose pose = PoseAt(m, 0, vs);
            const glm::dvec3 d = pose.position + glm::dvec3(pose.rotation * (glm::vec3(m.desc.blockBox.min + m.desc.blockBox.max) * 0.5f * vs)) - glm::dvec3(feet);
            const double d2 = glm::dot(d, d);
            if (d2 > kPuzzleHelpMetres * kPuzzleHelpMetres) continue;
            // A device that comes nearer to its end is progress; one that only comes into the circle is none.
            const int32_t position = static_cast<int32_t>(PositionAt(m, tick));
            const auto old = std::find_if(m_Seen.begin(), m_Seen.end(), [e = entity](const auto& s) { return s.first == e; });
            progress = progress || (old != m_Seen.end() && position > old->second);
            seen.emplace_back(entity, position);
            if (m.desc.kind == scene::MechanismKind::Seal || DeviceShownLit(m, tick)) continue;
            if (best && (d2 > bestD2 || (d2 == bestD2 && m.spawnVoxel.x >= best->spawnVoxel.x))) continue;
            best = &m;
            bestD2 = d2;
        }
        if (!best || !m_Near || progress || tick < m_Since) m_Since = tick;
        m_Near = best != nullptr;
        m_Seen = std::move(seen);
        if (!best || tick - m_Since < kPuzzleHelpTicks) return std::nullopt;
        return SpellForDevice(best->desc.kind, best->desc.element, best->desc.form);
    }
}

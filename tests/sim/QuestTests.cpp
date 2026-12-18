// Quests and progress ([pz-3], engine/docs/design/puzzles.md "Quests and progress"): every step kind's condition, the party's
// credit at a seal, the trial's clock, the chain of a map with a chapel, two shrines and a summit tower, the save file, and
// the second hint line.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

import vortex.core;
import vortex.math;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;

using namespace vortex;

namespace {
    constexpr float kVoxel = 0.125f;

    voxel::TowerBox BoxAt(float x, float z, float half = 2.0f) { return {{x - half, 0.0f, z - half}, {x + half, 4.0f, z + half}}; }

    sim::QuestStep StepOf(sim::QuestStepKind kind) {
        sim::QuestStep s;
        s.kind = kind;
        return s;
    }

    /// Quest 1: board, reach (20, 0), board, for a tally. Quest 2 (after 1): one tally, a trial from (0, 0) to (40, 0) in
    /// 300 ticks, for a key.
    sim::QuestPlan TwoQuests() {
        sim::QuestPlan plan;
        plan.hasBoard = true;
        sim::Quest a;
        a.id = 1;
        a.steps = {StepOf(sim::QuestStepKind::Board), StepOf(sim::QuestStepKind::Reach), StepOf(sim::QuestStepKind::Board)};
        a.steps[1].goal = BoxAt(20.0f, 0.0f);
        sim::Quest b;
        b.id = 2;
        b.after = 1;
        b.reward = sim::Quest_Key;
        b.steps = {StepOf(sim::QuestStepKind::Tally), StepOf(sim::QuestStepKind::Trial)};
        b.steps[0].count = 1;
        b.steps[1].start = BoxAt(0.0f, 0.0f);
        b.steps[1].goal = BoxAt(40.0f, 0.0f);
        b.steps[1].ticks = 300;
        plan.quests = {a, b};
        return plan;
    }

    sim::QuestInput At(float x, float z, uint32_t tick = 1) {
        sim::QuestInput in;
        in.feet = {x, 1.0f, z};
        in.tick = tick;
        return in;
    }

    sim::QuestState StateOf(const sim::QuestBook& book, uint8_t id) {
        for (const sim::QuestState& s : book.States())
            if (s.id == id) return s;
        return {id, 0, 0};
    }

    voxel::LandStructureSite SiteOf(voxel::LandStructureKind kind, glm::vec2 at) {
        voxel::LandStructureSite s;
        s.kind = kind;
        s.at = at;
        s.ground = 12.0f;
        s.plan.walkFrom = {at.x + 6.0f, 12.0f, at.y};
        return s;
    }

    /// The land plan of a small map: the chapel faces +x at the origin, a near and a far shrine, a tower.
    voxel::LandStructures SmallMap(bool tower = true) {
        voxel::LandStructures map;
        voxel::LandStructureSite chapel = SiteOf(voxel::LandStructureKind::Chapel, {0.0f, 0.0f});
        chapel.plan.walkFrom = {4.0f, 12.5f, 0.0f};
        chapel.plan.walkTargets = {{-1.25f, 12.5f, 3.5f}, {-1.25f, 12.5f, -3.5f}};
        map.sites = {SiteOf(voxel::LandStructureKind::TallyShrine, {0.0f, 300.0f}), chapel, SiteOf(voxel::LandStructureKind::TallyShrine, {70.0f, 100.0f})};
        if (tower) {
            voxel::MaterialLibrary lib;
            map.sites.push_back(voxel::PlanSummitTower(voxel::RegisterDefaultWorldMaterials(lib), kVoxel, {-200.0f, 100.0f}, 0, 12.0f, 10.0f));
        }
        return map;
    }
}

TEST(Quests, BoardAndReachStepsFollowEachOtherAndGiveATally) {
    const sim::QuestPlan plan = TwoQuests();
    sim::QuestBook book;
    EXPECT_TRUE(book.Step(plan, At(20.0f, 0.0f)).empty()) << "the first step waits for the board";
    EXPECT_TRUE(book.States().empty()) << "a quest without progress is not sent";
    ASSERT_EQ(book.UseBoard(plan).size(), 1u);
    EXPECT_EQ(StateOf(book, 1), (sim::QuestState{1, 1, sim::Quest_Taken}));
    EXPECT_TRUE(book.UseBoard(plan).empty()) << "a second press changes nothing";
    EXPECT_TRUE(book.Step(plan, At(10.0f, 0.0f)).empty());
    EXPECT_EQ(book.Step(plan, At(19.0f, 1.0f)).size(), 1u);
    EXPECT_EQ(book.Tallies(), 0u);
    const std::vector<sim::QuestEvent> events = book.UseBoard(plan);
    ASSERT_EQ(events.size(), 2u) << "the quest ends, and the tally it gave ends the first step of the next one";
    EXPECT_EQ(events[0].kind, sim::QuestEvent::Kind::Done);
    EXPECT_EQ(StateOf(book, 1), (sim::QuestState{1, 3, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally}));
    EXPECT_EQ(StateOf(book, 2), (sim::QuestState{2, 1, sim::Quest_Taken}));
    EXPECT_EQ(book.Tallies(), 1u);
}

TEST(Quests, AQuestOpensOnlyAfterTheOneBefore) {
    const sim::QuestPlan plan = TwoQuests();
    sim::QuestBook book;
    uint8_t step = 9;
    ASSERT_EQ(sim::CurrentQuest(plan, book.States(), &step), &plan.quests[0]);
    EXPECT_EQ(step, 0);
    // A tally from elsewhere does not open the second one early.
    const std::array<sim::QuestState, 1> other = {{{70, 1, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally}}};
    book.Load(other);
    book.Step(plan, At(0.0f, 0.0f));
    EXPECT_EQ(StateOf(book, 2).step, 0);
    const std::array<sim::QuestState, 1> first = {{{1, 3, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally}}};
    book.Load(first);
    ASSERT_EQ(sim::CurrentQuest(plan, book.States()), &plan.quests[1]);
}

TEST(Quests, ATrialRunsFromTheStartBoxAndFailsWhenItsTimeIsOver) {
    const sim::QuestPlan plan = TwoQuests();
    const std::array<sim::QuestState, 2> states = {{{1, 3, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally}, {2, 1, sim::Quest_Taken}}};
    sim::QuestBook book;
    book.Load(states);
    EXPECT_TRUE(book.Step(plan, At(40.0f, 0.0f, 10)).empty()) << "the goal without the start counts nothing";
    EXPECT_TRUE(book.Step(plan, At(0.0f, 0.0f, 20)).empty());
    EXPECT_FALSE(book.Trial().Running());
    std::vector<sim::QuestEvent> e = book.Step(plan, At(5.0f, 0.0f, 30));
    ASSERT_EQ(e.size(), 1u);
    EXPECT_EQ(e[0].kind, sim::QuestEvent::Kind::TrialStarted);
    EXPECT_EQ(book.Trial().Left(plan.quests[1].steps[1], 130), 200u);
    // Too late by one tick.
    e = book.Step(plan, At(40.0f, 0.0f, 331));
    ASSERT_EQ(e.size(), 1u);
    EXPECT_EQ(e[0].kind, sim::QuestEvent::Kind::TrialFailed);
    EXPECT_TRUE(book.Step(plan, At(40.0f, 0.0f, 340)).empty());
    // Back in the start box the clock waits again, also while it runs; the last tick still counts.
    book.Step(plan, At(0.0f, 0.0f, 400));
    book.Step(plan, At(5.0f, 0.0f, 410));
    book.Step(plan, At(0.0f, 0.0f, 420));
    EXPECT_FALSE(book.Trial().Running());
    book.Step(plan, At(5.0f, 0.0f, 500));
    e = book.Step(plan, At(40.0f, 0.0f, 800));
    ASSERT_EQ(e.size(), 1u);
    EXPECT_EQ(e[0].kind, sim::QuestEvent::Kind::Done);
    EXPECT_EQ(StateOf(book, 2).flags, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Key);
    EXPECT_EQ(sim::CountQuestFlag(book.States(), sim::Quest_Key), 1u);
    EXPECT_EQ(sim::CurrentQuest(plan, book.States()), nullptr);
}

TEST(Quests, AnOpenSealCreditsThePlayerAtItAndAPartyMemberBesideThem) {
    sim::QuestPlan plan;
    ASSERT_TRUE(sim::AddSealQuest(plan, 3, "RUNE PAIR", {100.0f, 1.0f, 0.0f}));
    EXPECT_FALSE(sim::AddSealQuest(plan, 3, "AGAIN", {0.0f, 0.0f, 0.0f}));
    EXPECT_FALSE(sim::AddSealQuest(plan, 0, "NO KEY", {0.0f, 0.0f, 0.0f}));
    EXPECT_FALSE(sim::AddSealQuest(plan, 192, "NO ID", {0.0f, 0.0f, 0.0f}));
    const auto credited = [&](float x, std::vector<glm::vec3> mates, bool open) {
        sim::QuestBook book;
        sim::QuestInput in = At(x, 0.0f);
        in.mates = mates;
        in.sealOpen = [&](uint32_t site) { return open && site == 3; };
        book.Step(plan, in);
        return book.Tallies() == 1;
    };
    EXPECT_TRUE(credited(85.0f, {}, true));
    EXPECT_FALSE(credited(85.0f, {}, false));
    EXPECT_FALSE(credited(83.0f, {}, true)) << "17 m away";
    EXPECT_TRUE(credited(75.0f, {{90.0f, 1.0f, 0.0f}}, true)) << "15 m from a party member who is 10 m from the seal";
    EXPECT_FALSE(credited(70.0f, {{90.0f, 1.0f, 0.0f}}, true)) << "20 m from the party member";
    EXPECT_FALSE(credited(75.0f, {{80.0f, 1.0f, 0.0f}}, true)) << "nobody is at the seal";
    sim::QuestBook above;
    sim::QuestInput in = At(98.0f, 0.0f);
    in.feet.y = 7.5f;
    in.sealOpen = [](uint32_t) { return true; };
    above.Step(plan, in);
    EXPECT_EQ(above.Tallies(), 0u) << "in a hall over the seal";
}

TEST(Quests, TheMapsChainCanBeFinishedInItsOrder) {
    const sim::QuestPlan plan = sim::MakeQuestPlan(SmallMap());
    ASSERT_TRUE(plan.hasBoard);
    ASSERT_EQ(plan.quests.size(), 3u);
    // The board: the slab of the tally block, at the back wall.
    EXPECT_NEAR(plan.boardAt.x, -2.0f, 0.01f);
    EXPECT_NEAR(plan.boardAt.y, 13.75f, 0.01f);
    const glm::dvec3 eye = glm::dvec3(plan.boardStand) + glm::dvec3(0.0, 1.62, 0.0);
    EXPECT_TRUE(sim::AimsAtBoard(plan, eye, {-1.0f, 0.0f, 0.0f})) << "level";
    EXPECT_TRUE(sim::AimsAtBoard(plan, eye, glm::normalize(glm::vec3(plan.boardAt) - glm::vec3(eye))));
    EXPECT_FALSE(sim::AimsAtBoard(plan, eye, {1.0f, 0.0f, 0.0f}));
    EXPECT_FALSE(sim::AimsAtBoard(plan, eye + glm::dvec3(4.0, 0.0, 0.0), {-1.0f, 0.0f, 0.0f})) << "out of reach";

    sim::QuestBook book;
    uint32_t tick = 100;
    for (int guard = 0; guard < 40; ++guard) {
        uint8_t step = 0;
        const sim::Quest* q = sim::CurrentQuest(plan, book.States(), &step);
        if (!q) break;
        const sim::QuestStep& s = q->steps[step];
        SCOPED_TRACE(s.text);
        EXPECT_FALSE(s.text.empty());
        if (s.kind != sim::QuestStepKind::Tally) { EXPECT_TRUE(s.hasPlace); }
        sim::QuestInput in;
        in.tick = tick += 60;
        if (s.kind == sim::QuestStepKind::Board) {
            EXPECT_FALSE(book.UseBoard(plan).empty());
            continue;
        }
        if (s.kind == sim::QuestStepKind::Trial) {
            // At least the time a run along the straight line takes, and at most three times that.
            const glm::vec3 d = 0.5f * (s.goal.min + s.goal.max - s.start.min - s.start.max);
            const float run = std::sqrt(d.x * d.x + d.z * d.z) / 7.0f * 60.0f;
            EXPECT_GT(static_cast<float>(s.ticks), run * 1.5f);
            EXPECT_LT(static_cast<float>(s.ticks), run * 3.0f + 900.0f);
            in.feet = 0.5f * (s.start.min + s.start.max);
            book.Step(plan, in);
            in.feet = in.feet + glm::vec3(30.0f, 0.0f, 0.0f);
            book.Step(plan, in);
            in.tick = tick += 600;
        }
        in.feet = s.at;
        EXPECT_FALSE(book.Step(plan, in).empty());
    }
    EXPECT_EQ(sim::CurrentQuest(plan, book.States()), nullptr);
    EXPECT_EQ(book.Tallies(), 3u);
    for (size_t i = 0; i + 1 < plan.quests.size(); ++i) EXPECT_EQ(plan.quests[i + 1].after, plan.quests[i].id);
    // The near shrine is the near one.
    EXPECT_NEAR(plan.quests[0].steps[1].at.x, 70.0f, 8.0f);
}

TEST(Quests, AMapWithoutItsPlacesHasFewerQuestsOrNone) {
    EXPECT_TRUE(sim::MakeQuestPlan({}).Empty());
    const sim::QuestPlan noTower = sim::MakeQuestPlan(SmallMap(false));
    EXPECT_EQ(noTower.quests.size(), 2u);
    voxel::LandStructures map = SmallMap();
    map.sites.erase(map.sites.begin());   // one shrine: no race, and the stair asks for one tally
    const sim::QuestPlan oneShrine = sim::MakeQuestPlan(map);
    ASSERT_EQ(oneShrine.quests.size(), 2u);
    EXPECT_EQ(oneShrine.quests[1].steps[0].count, 1);
    map.sites.clear();
    map.sites.push_back(SmallMap().sites[1]);
    EXPECT_TRUE(sim::MakeQuestPlan(map).Empty()) << "a chapel alone";
}

// [foe-5] (enemies.md "`[foe-5]` as built") The smugglers' quests of a map with their trail.
TEST(Quests, TheSmugglersBountyOpensTheCacheAndTheGoods) {
    voxel::LandStructures map = SmallMap();
    const size_t chain = sim::MakeQuestPlan(map).quests.size();
    map.sites.push_back(SiteOf(voxel::LandStructureKind::RuinedHall, {-300.0f, 0.0f}));
    map.sites.push_back(SiteOf(voxel::LandStructureKind::RuinedHall, {250.0f, 60.0f}));
    for (int k = 0; k < 40; ++k) map.smugglers.points.emplace_back(240.0f + static_cast<float>(k), 12.0f, 0.0f);
    for (const float x : {279.0f, 240.0f}) {
        voxel::SmugglerStop camp;
        camp.at = camp.middle = {x, 12.0f, 0.0f};
        camp.camp = true;
        map.smugglers.stops.push_back(camp);
    }
    const sim::QuestPlan plan = sim::MakeQuestPlan(map);
    ASSERT_EQ(plan.quests.size(), chain + 3);
    const sim::Quest& bounty = plan.quests[chain];
    const sim::Quest& cache = plan.quests[chain + 1];
    const sim::Quest& goods = plan.quests[chain + 2];
    EXPECT_NEAR(bounty.steps[0].at.x, 240.0f, 0.01f) << "the camp nearest the board";
    EXPECT_NEAR(cache.steps[0].at.x, 250.0f, 0.01f) << "the ruined hall nearest the trail";

    // The gang before the board: the bounty needs no other quest.
    sim::QuestBook book;
    sim::QuestInput in = At(250.0f, 60.0f);
    in.feet.y = 12.0f;
    in.goods = true;
    EXPECT_TRUE(book.Step(plan, in).empty()) << "neither the cache nor the goods count before the bounty";
    EXPECT_EQ(sim::CurrentQuest(plan, book.States()), &plan.quests[0]);
    sim::QuestInput fell = At(260.0f, 0.0f);
    fell.bounty = true;
    ASSERT_EQ(book.Step(plan, fell).size(), 1u);
    EXPECT_EQ(StateOf(book, bounty.id).flags, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally | sim::Quest_Key);
    EXPECT_EQ(sim::CurrentQuest(plan, book.States()), &cache) << "what the fight gave comes before the chain";
    EXPECT_EQ(sim::CurrentQuest(plan, book.States(), nullptr, true), &goods) << "the crates do not wait";
    EXPECT_EQ(sim::LookOf(book.States()), sim::Look_Mage);
    in.goods = false;
    ASSERT_EQ(book.Step(plan, in).size(), 1u);
    EXPECT_EQ(sim::LookOf(book.States()), sim::Look_Smuggler);
    EXPECT_EQ(book.Tallies(), 1u) << "the cache gives a look, no tally";
    std::vector<sim::QuestState> sealed(book.States().begin(), book.States().end());
    sealed.push_back({static_cast<uint8_t>(sim::kSealQuestBase + sim::kMazePuzzleKey + 1), 1, sim::Quest_Done});
    EXPECT_EQ(sim::LookOf(sealed), sim::Look_Smuggler) << "a lock on the way gives no look";
    sealed.push_back({static_cast<uint8_t>(sim::kSealQuestBase + sim::kMazePuzzleKey + 2), 1, sim::Quest_Done});
    EXPECT_EQ(sim::LookOf(sealed), sim::Look_Warden) << "the maze's last seal";
    EXPECT_EQ(sim::CurrentQuest(plan, book.States()), &plan.quests[0]) << "crates that are gone do not hide the chain";
    EXPECT_EQ(sim::CurrentQuest(plan, book.States(), nullptr, true), &goods);
    // The crate at the board, not the player alone and not the crate elsewhere.
    in.feet = plan.boardStand;
    EXPECT_TRUE(book.Step(plan, in).empty());
    in.goods = true;
    in.feet.x += 20.0f;
    EXPECT_TRUE(book.Step(plan, in).empty());
    in.feet = plan.boardStand;
    ASSERT_EQ(book.Step(plan, in).size(), 1u);
    EXPECT_EQ(book.Tallies(), 2u);
    fell.bounty = true;
    EXPECT_TRUE(book.Step(plan, fell).empty()) << "a second gang gives no second bounty";
}

TEST(Quests, TheSaveFileGivesTheSameProgressBack) {
    sim::QuestStore store;
    const std::array<sim::QuestState, 2> a = {{{1, 4, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally}, {2, 1, sim::Quest_Taken}}};
    const std::array<sim::QuestState, 1> b = {{{66, 1, 7}}};
    ASSERT_TRUE(store.Put("mage-1a2b", a));
    ASSERT_TRUE(store.Put("Runa", b));
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "vortex-quest-test";
    std::filesystem::remove_all(dir);
    const std::string file = (dir / "quests.tsv").string();
    sim::QuestStore missing;
    EXPECT_TRUE(missing.Load(file)) << "no file yet is an empty store";
    ASSERT_TRUE(store.Save(file));
    ASSERT_TRUE(store.Save(file)) << "over the old one";
    EXPECT_FALSE(std::filesystem::exists(file + ".part"));
    sim::QuestStore back;
    ASSERT_TRUE(back.Load(file));
    std::filesystem::remove_all(dir);
    EXPECT_EQ(back.Size(), 2u);
    ASSERT_NE(back.Find("mage-1a2b"), nullptr);
    EXPECT_TRUE(std::ranges::equal(*back.Find("mage-1a2b"), a));
    ASSERT_NE(back.Find("Runa"), nullptr);
    EXPECT_TRUE(std::ranges::equal(*back.Find("Runa"), b));
    EXPECT_EQ(back.Format(), store.Format());
}

TEST(Quests, ASavedStepPastAShorterQuestsEndIsItsLastStep) {
    sim::QuestPlan plan;
    plan.hasBoard = true;
    sim::Quest q;
    q.id = 1;
    q.steps.resize(2);   // two Board steps
    plan.quests.push_back(q);
    const std::vector<sim::QuestState> longer = {{1, 3, sim::Quest_Taken}};
    uint8_t step = 9;
    ASSERT_NE(sim::CurrentQuest(plan, longer, &step), nullptr);
    EXPECT_EQ(step, 1);
    sim::QuestBook book;
    book.Load(longer);
    book.UseBoard(plan);
    EXPECT_EQ(book.Tallies(), 1u);
}

TEST(Quests, MalformedLinesAreSkippedAndNamesAreChecked) {
    sim::QuestStore s;
    EXPECT_EQ(s.Parse("# head\r\nRuna\t1\t2\t1\r\n\nRuna\t2\nRuna\t1\t2\t1\t5\nRuna\t300\t1\t1\nRuna\t0\t1\t1\nbad name\t1\t1\t1\nRuna\t3\t1\t99\nRuna\t4\t-1\t1\n\t1\t1\t1\n"), 8u);
    ASSERT_NE(s.Find("Runa"), nullptr);
    EXPECT_EQ(s.Find("Runa")->size(), 1u);
    // A newer build's lines stay in the file.
    EXPECT_NE(s.Format().find("Runa\t3\t1\t99\n"), std::string::npos);
    EXPECT_NE(s.Format().find("Runa\t1\t2\t1\t5\n"), std::string::npos);
    EXPECT_FALSE(sim::ValidPlayerName(""));
    EXPECT_FALSE(sim::ValidPlayerName("a\tb"));
    EXPECT_FALSE(sim::ValidPlayerName(std::string(sim::kMaxPlayerName + 1, 'a')));
    EXPECT_TRUE(sim::ValidPlayerName(std::string(sim::kMaxPlayerName, 'a')));
    EXPECT_FALSE(s.Put("a b", {}));
}

TEST(Quests, TwoSavesOfOneNameKeepTheFurtherProgress) {
    sim::QuestStore s;
    const std::array<sim::QuestState, 2> far = {{{1, 4, 7}, {2, 1, 1}}};
    const std::array<sim::QuestState, 2> near = {{{1, 2, 1}, {3, 1, 1}}};
    s.Put("Runa", far);
    s.Put("Runa", near);
    const std::array<sim::QuestState, 3> both = {{{1, 4, 7}, {2, 1, 1}, {3, 1, 1}}};
    EXPECT_TRUE(std::ranges::equal(*s.Find("Runa"), both));
}

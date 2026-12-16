// Quests in a session ([pz-3], docs/design/puzzles.md "Quests and progress"): the messages, a player who finishes a quest
// with the tally board and gets the progress back under its name, and what a late or nameless player gets.

#include <gtest/gtest.h>

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.physics;
import vortex.scene;
import vortex.sim;
import vortex.net;

using namespace vortex;

#include "FieldHarness.h"

namespace {
    constexpr float kVoxel = 0.125f;
    const glm::vec3 kBoardStand(10.0f, kGround * kVoxel + 0.05f, 10.0f);
    const glm::vec3 kGoal(20.0f, kGround * kVoxel + 0.05f, 10.0f);

    /// One quest: the board, the goal, the board; a tally.
    sim::QuestPlan BoardPlan() {
        sim::QuestPlan plan;
        plan.hasBoard = true;
        plan.boardStand = kBoardStand;
        plan.boardAt = kBoardStand + glm::vec3(0.0f, 1.25f, -1.5f);
        plan.board = {plan.boardAt - glm::vec3(1.0f, 1.25f, 0.5f), plan.boardAt + glm::vec3(1.0f, 1.5f, 0.5f)};
        sim::Quest q;
        q.id = 1;
        q.steps.resize(3);
        q.steps[1].kind = sim::QuestStepKind::Reach;
        q.steps[1].goal = {kGoal - glm::vec3(1.5f), kGoal + glm::vec3(1.5f)};
        plan.quests.push_back(q);
        return plan;
    }

    /// Looks at the board and presses E every half second while `press` is set.
    std::function<sim::PlayerInput(Field::Bot&)> Presser(const bool& press) {
        return [&press, n = 0](Field::Bot& b) mutable {
            sim::PlayerInput in;
            const glm::vec3 eye = b.client->Player().position + glm::vec3(0.0f, 1.62f, 0.0f);
            sim::AimAngles(glm::normalize(BoardPlan().boardAt - eye), in.yaw, in.pitch);
            if (press && ++n % 30 == 1) in.buttons = sim::PlayerButton_Use;
            return in;
        };
    }

    bool Until(Field& f, const std::function<bool()>& done, int passes = 900) {
        for (int i = 0; i < passes && !done(); ++i) f.Pass();
        return done();
    }

    net::ClientSettings Named(const std::string& name) {
        net::ClientSettings cs;
        cs.playerName = name;
        return cs;
    }
}

TEST(QuestWire, HelloCarriesANameAndQuestStateItsQuests) {
    net::Hello h{net::kProtocolVersion, 7, "mage-1a2b"}, back;
    ASSERT_TRUE(net::Decode(net::Encode(h), back));
    EXPECT_EQ(back.name, h.name);
    EXPECT_EQ(net::Encode(h).size(), 12u + h.name.size());
    std::vector<uint8_t> bytes = net::Encode(h);
    bytes[11] = static_cast<uint8_t>(sim::kMaxPlayerName + 1);
    bytes.resize(12 + sim::kMaxPlayerName + 1, 'a');
    EXPECT_FALSE(net::Decode(bytes, back)) << "a name over the limit";

    net::QuestState q, got;
    for (uint8_t i = 1; i <= sim::kMaxQuests; ++i) q.quests.push_back({i, 3, 7});
    ASSERT_TRUE(net::Decode(net::Encode(q), got));
    EXPECT_EQ(got, q);
    EXPECT_EQ(net::Encode(q).size(), 98u);
    q.quests.push_back({200, 1, 1});
    EXPECT_FALSE(net::Decode(net::Encode(q), got)) << "over the cap";
    EXPECT_FALSE(net::Decode(net::Encode(net::QuestState{{{2, 0, 0}, {1, 0, 0}}}), got)) << "not by id";
    EXPECT_FALSE(net::Decode(net::Encode(net::QuestState{{{0, 0, 0}}}), got)) << "no quest 0";
    EXPECT_FALSE(net::Decode(net::Encode(net::QuestState{{{1, 0, 16}}}), got)) << "an unknown flag";
}

TEST(QuestSession, AQuestIsFinishedAtTheBoardAndKeptUnderThePlayersName) {
    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "vortex-quest-net-test";
    std::filesystem::remove_all(dir);
    net::ServerSettings settings = Settings();
    settings.questFile = (dir / "quests.tsv").string();
    const std::vector<sim::QuestState> done = {{1, 3, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally}};
    {
        Field f(settings, Lossy());
        ASSERT_TRUE(f.started);
        f.server.SetQuests(BoardPlan());
        bool press = true;
        Field::Bot& a = f.AddBot(Presser(press), Named("Runa"));
        Field::Bot& b = f.AddBot(Stand);
        ASSERT_TRUE(f.Join());
        const uint8_t slot = a.client->Slot();
        EXPECT_TRUE(a.client->Quests().empty()) << "no progress, no message";
        // Out of reach the board takes nothing.
        ASSERT_TRUE(f.server.TeleportPlayer(slot, kBoardStand + glm::vec3(0.0f, 0.0f, 6.0f)));
        f.Passes(120);
        EXPECT_TRUE(f.server.QuestsOf(slot).empty());
        ASSERT_TRUE(f.server.TeleportPlayer(slot, kBoardStand));
        ASSERT_TRUE(Until(f, [&] { return !a.client->Quests().empty(); }));
        EXPECT_EQ(a.client->Quests(), (std::vector<sim::QuestState>{{1, 1, sim::Quest_Taken}}));
        ASSERT_TRUE(f.server.TeleportPlayer(slot, kGoal));
        ASSERT_TRUE(Until(f, [&] { return a.client->Quests()[0].step == 2; }));
        ASSERT_TRUE(f.server.TeleportPlayer(slot, kBoardStand));
        ASSERT_TRUE(Until(f, [&] { return a.client->Quests() == done; }));
        EXPECT_EQ(f.server.QuestsOf(slot), done);
        EXPECT_TRUE(b.client->Quests().empty()) << "one player's progress goes to that player only";
        EXPECT_TRUE(f.server.QuestsOf(b.client->Slot()).empty());
        f.Passes(10);
        EXPECT_FALSE(f.server.Failed());
    }
    {
        // Another run of the server over the same file.
        Field f(settings);
        ASSERT_TRUE(f.started);
        f.server.SetQuests(BoardPlan());
        Field::Bot& a = f.AddBot(Stand, Named("Runa"));
        Field::Bot& other = f.AddBot(Stand, Named("Olek"));
        Field::Bot& bad = f.AddBot(Stand, Named("no spaces"));
        ASSERT_TRUE(f.Join());
        f.Passes(10);
        EXPECT_EQ(a.client->Quests(), done);
        EXPECT_TRUE(other.client->Quests().empty());
        EXPECT_TRUE(bad.client->Quests().empty()) << "a bad name joins as no name";
    }
    std::filesystem::remove_all(dir);
}

// [foe-5] (enemies.md "`[foe-5]` as built") A gang's leader falls: the player near who hurt the gang has the bounty, one who
// only watched has none; the crates of goods lie there, the cache gives the look every client sees, and the board takes one
// crate out of the player's hands.
TEST(QuestSession, TheSmugglersLeaderGivesABountyGoodsAndTheWayToTheCache) {
    constexpr float kFloor = kGround * kVoxel;
    Field f(Settings(), Lossy());
    ASSERT_TRUE(f.started);
    sim::QuestPlan plan;
    plan.hasBoard = true;
    const glm::vec3 camp(16.0f, kFloor, 0.0f), board(24.0f, kFloor, 0.0f), ruin(0.0f, kFloor, 20.0f);
    const auto add = [&](uint8_t id, uint8_t after, uint8_t reward, sim::QuestStepKind kind, const glm::vec3& at) {
        sim::Quest q;
        q.id = id;
        q.after = after;
        q.reward = reward;
        q.first = after != 0;
        sim::QuestStep s;
        s.kind = kind;
        s.at = at;
        s.goal = {at - glm::vec3(2.0f), at + glm::vec3(2.0f)};
        q.steps.push_back(s);
        plan.quests.push_back(q);
    };
    add(4, 0, sim::Quest_Tally | sim::Quest_Key, sim::QuestStepKind::Bounty, camp);
    add(5, 4, 0, sim::QuestStepKind::Reach, ruin);
    add(6, 4, sim::Quest_Tally, sim::QuestStepKind::Deliver, board);
    f.server.SetQuests(plan);
    std::optional<glm::vec3> grab;
    int n = 0;
    Field::Bot& a = f.AddBot([&](Field::Bot& b) {
        sim::PlayerInput in;
        if (!grab) return in;
        sim::AimAngles(glm::normalize(*grab - (b.client->Player().position + glm::vec3(0.0f, 1.62f, 0.0f))), in.yaw, in.pitch);
        if (b.client->HeldNetId() == 0 && ++n % 40 == 1) in.buttons = sim::PlayerButton_Use;
        return in;
    });
    Field::Bot& b = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    const uint8_t slotA = a.client->Slot(), slotB = b.client->Slot();
    f.server.PlaceGang(camp);
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, glm::vec3(10.0f, kFloor + 0.05f, 0.0f)));
    ASSERT_TRUE(f.server.TeleportPlayer(slotB, glm::vec3(10.0f, kFloor + 0.05f, 3.0f)));
    uint16_t leader = 0;
    for (const sim::Goblin& g : f.server.Gang().goblins)
        if (g.kind == sim::FoeKind::Leader) leader = g.id;
    ASSERT_NE(leader, 0);
    const size_t before = f.server.Entities().size();
    f.server.StrikeFoe(slotA, leader, 2000);
    ASSERT_TRUE(Until(f, [&] { return a.client->Quests().size() == 1; }));
    EXPECT_EQ(a.client->Quests()[0], (sim::QuestState{4, 1, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally | sim::Quest_Key}));
    EXPECT_TRUE(f.server.QuestsOf(slotB).empty()) << "the one who only watched";
    ASSERT_TRUE(Until(f, [&] { return f.server.Entities().size() == before + sim::kGoodsCrates; }));
    ASSERT_TRUE(f.Settle());
    f.draining = false;
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, ruin + glm::vec3(0.0f, 0.05f, 0.0f)));
    ASSERT_TRUE(Until(f, [&] { return a.client->LookOf(slotA) == sim::Look_Smuggler && b.client->LookOf(slotA) == sim::Look_Smuggler; }));
    EXPECT_EQ(b.client->LookOf(slotB), sim::Look_Mage);
    // The crate in the hands is what the board takes.
    const std::vector<net::EntityInfo> bodies = f.server.Entities();
    const glm::vec3 crate = bodies.back().position + glm::vec3(0.4f);
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, glm::vec3(crate.x + 1.6f, kFloor + 0.05f, crate.z)));
    f.Passes(60);
    EXPECT_EQ(f.server.QuestsOf(slotA).size(), 2u) << "the player alone near the board";
    grab = crate;
    ASSERT_TRUE(Until(f, [&] { return f.server.QuestsOf(slotA).size() == 3; })) << f.server.QuestLine();
    ASSERT_TRUE(Until(f, [&] { return a.client->Quests() == f.server.QuestsOf(slotA) && a.client->HeldNetId() == 0; }));
    grab.reset();
    EXPECT_EQ(sim::CountQuestFlag(a.client->Quests(), sim::Quest_Tally), 2u);
    EXPECT_EQ(f.server.Entities().size(), before + sim::kGoodsCrates - 1) << "the board keeps the crate";
    EXPECT_NE(f.server.QuestLine().find("3 crates of goods dropped, 1 delivered"), std::string::npos) << f.server.QuestLine();
    EXPECT_FALSE(f.server.Failed());
}

// A player who carries a crate of goods into another sim zone has it there: the zone it leaves gives the crate away, the
// new one lays a crate at the player's feet, and the clients agree with their zones.
TEST(QuestSession, ACrateOfGoodsComesAlongIntoAnotherZone) {
    constexpr float kFloor = kGround * kVoxel;
    sim::RegionDesc region = WideRegion();
    region.playMinChunk = {-150, -150};
    region.playMaxChunk = {150, 150};
    net::ServerSettings settings = Settings(region);
    settings.session.serverWindowChunks = 64;
    settings.session.zoneWindowChunks = 56;
    Field f(settings);
    ASSERT_TRUE(f.started);
    const glm::vec3 camp(116.0f, kFloor, 0.0f);
    sim::QuestPlan plan;
    plan.hasBoard = true;
    plan.boardAt = {-60.0f, kFloor, 0.0f};
    sim::Quest bounty;
    bounty.id = 4;
    bounty.reward = sim::Quest_Tally | sim::Quest_Key;
    sim::QuestStep step;
    step.kind = sim::QuestStepKind::Bounty;
    step.at = camp;
    bounty.steps.push_back(step);
    plan.quests.push_back(bounty);
    f.server.SetQuests(plan);
    std::optional<glm::vec3> grab;
    int n = 0;
    net::ClientSettings cs;
    cs.windowChunks = 16;
    Field::Bot& a = f.AddBot([&](Field::Bot& b) {
        sim::PlayerInput in;
        if (!grab) return in;
        sim::AimAngles(glm::normalize(*grab - (b.client->Player().position + glm::vec3(0.0f, 1.62f, 0.0f))), in.yaw, in.pitch);
        if (b.client->HeldNetId() == 0 && ++n % 40 == 1) in.buttons = sim::PlayerButton_Use;
        return in;
    }, cs);
    Field::Bot& b = f.AddBot(Stand, cs);
    ASSERT_TRUE(f.Join());
    const uint8_t slotA = a.client->Slot(), slotB = b.client->Slot();
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, glm::vec3(110.0f, kFloor + 0.05f, 0.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.ZoneOfSlot(slotA) != f.server.ZoneOfSlot(slotB) && a.client->Synced(); }, 2400)) << f.server.WorldLine();
    f.server.PlaceGang(camp);
    uint16_t leader = 0;
    for (const sim::Goblin& g : f.server.Gang().goblins)
        if (g.kind == sim::FoeKind::Leader) leader = g.id;
    const size_t before = f.server.Entities(slotB).size();
    f.server.StrikeFoe(slotA, leader, 2000);
    ASSERT_TRUE(Until(f, [&] { return f.server.Entities(slotA).size() == sim::kGoodsCrates; }));
    f.Passes(120);
    const glm::vec3 crate = f.server.Entities(slotA).back().position + glm::vec3(0.4f);
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, glm::vec3(crate.x + 1.6f, kFloor + 0.05f, crate.z)));
    f.Passes(30);
    grab = crate;
    ASSERT_TRUE(Until(f, [&] { return a.client->HeldNetId() != 0; }));
    const uint32_t held = a.client->HeldNetId();
    f.Passes(30);   // the server has the hold too
    ASSERT_EQ(a.client->HeldNetId(), held);
    grab.reset();
    // Put far away: the crate lies at the player's new place. The two on the ground follow when their zone ends.
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, glm::vec3(4.0f, kFloor + 0.05f, 4.0f)));
    ASSERT_EQ(f.server.ZoneOfSlot(slotA), f.server.ZoneOfSlot(slotB));
    ASSERT_TRUE(Until(f, [&] { return f.server.Entities(slotB).size() == before + 1 && a.client->HeldNetId() == 0; })) << f.server.QuestLine();
    const net::EntityInfo came = f.server.Entities(slotB).back();
    EXPECT_NE(came.netId, held) << "a new body: the one it left is gone";
    EXPECT_LT(glm::length(came.position - glm::vec3(4.0f, kFloor, 4.0f)), 4.0f);
    ASSERT_TRUE(f.Settle());
    for (const Field::Bot* bot : {&a, &b}) {
        const net::EntityComparison e = net::CompareEntities(f.server.Entities(bot->client->Slot()), bot->client->Entities());
        EXPECT_TRUE(e.Agree(0.05f)) << e.Describe();
    }
    // Nobody takes it: it goes after its time.
    ASSERT_TRUE(Until(f, [&] { return f.server.Entities(slotB).size() == before; }, static_cast<int>(sim::kGoodsTicks) + 600));
    EXPECT_FALSE(f.server.Failed());
}

// Crates on the ground outlive the zone they fell in: a zone that ends because its players went to another one gives them
// to the zone that holds their place.
TEST(QuestSession, GoodsOnTheGroundOutliveTheirZone) {
    constexpr float kFloor = kGround * kVoxel;
    sim::RegionDesc region = WideRegion();
    region.playMinChunk = {-150, -150};
    region.playMaxChunk = {150, 150};
    net::ServerSettings settings = Settings(region);
    settings.session.serverWindowChunks = 64;
    settings.session.zoneWindowChunks = 56;
    Field f(settings);
    ASSERT_TRUE(f.started);
    sim::QuestPlan plan;
    sim::Quest bounty;
    bounty.id = 4;
    sim::QuestStep step;
    step.kind = sim::QuestStepKind::Bounty;
    bounty.steps.push_back(step);
    plan.quests.push_back(bounty);
    f.server.SetQuests(plan);
    net::ClientSettings cs;
    cs.windowChunks = 16;
    Field::Bot& a = f.AddBot(Stand, cs);
    Field::Bot& b = f.AddBot(Stand, cs);
    ASSERT_TRUE(f.Join());
    const uint8_t slotA = a.client->Slot(), slotB = b.client->Slot();
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, glm::vec3(110.0f, kFloor + 0.05f, 0.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.ZoneOfSlot(slotA) != f.server.ZoneOfSlot(slotB) && a.client->Synced(); }, 2400));
    f.server.PlaceGang(glm::vec3(90.0f, kFloor, 0.0f));
    uint16_t leader = 0;
    for (const sim::Goblin& g : f.server.Gang().goblins)
        if (g.kind == sim::FoeKind::Leader) leader = g.id;
    f.server.StrikeFoe(slotA, leader, 2000);
    ASSERT_TRUE(Until(f, [&] { return f.server.Entities(slotA).size() == sim::kGoodsCrates; }));
    const size_t before = f.server.Entities(slotB).size();
    // The fighter goes back to the other player: the zone of the fight ends, and the spawn's window holds the crates.
    ASSERT_TRUE(f.server.TeleportPlayer(slotA, glm::vec3(10.0f, kFloor + 0.05f, 0.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.ZoneCount() == 1; }, 4800)) << f.server.WorldLine();
    ASSERT_TRUE(f.Settle());
    EXPECT_EQ(f.server.Entities(slotB).size(), before + sim::kGoodsCrates) << f.server.WorldLine();
    for (const net::EntityInfo& e : f.server.Entities(slotB)) EXPECT_NEAR(e.position.x, 90.0f, 5.0f);
    for (const Field::Bot* bot : {&a, &b}) {
        const net::EntityComparison e = net::CompareEntities(f.server.Entities(bot->client->Slot()), bot->client->Entities());
        EXPECT_TRUE(e.Agree(0.05f)) << e.Describe();
    }
    EXPECT_FALSE(f.server.Failed());
}

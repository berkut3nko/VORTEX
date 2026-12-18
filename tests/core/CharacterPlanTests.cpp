// engine/docs/design/characters.md ([chr-2], [chr-3]): the villagers' places and walks from the village plan and the tick,
// the goblins' homes from the dungeon plan, and the dialogue file format.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

import vortex.core;
import vortex.voxel;

using namespace vortex;

namespace {
    voxel::LandStructureSite SiteOf(voxel::LandStructureKind kind, glm::vec2 at, int turn, voxel::LandStructureGroup group) {
        voxel::LandStructureSite s;
        s.kind = kind;
        s.group = group;
        s.at = at;
        s.turn = turn;
        s.ground = 9.5f;
        return s;
    }

    voxel::LandStructures Village() {
        voxel::LandStructures st;
        st.sites.push_back(SiteOf(voxel::LandStructureKind::Market, {0.0f, 0.0f}, 1, voxel::LandStructureGroup::Village));
        voxel::LandStructureSite smithy = SiteOf(voxel::LandStructureKind::Smithy, {20.0f, -6.0f}, 2, voxel::LandStructureGroup::Village);
        smithy.plan.walkFrom = glm::vec3(16.0f, 9.75f, -6.0f);
        st.sites.push_back(smithy);
        for (int i = 0; i < 3; ++i) {
            voxel::LandStructureSite house = SiteOf(voxel::LandStructureKind::House, {30.0f + 12.0f * float(i), 8.0f}, 3, voxel::LandStructureGroup::Village);
            house.plan.walkFrom = glm::vec3(30.0f + 12.0f * float(i), 10.0f, 4.0f);
            st.sites.push_back(house);
        }
        return st;
    }
}

TEST(Villagers, ThePlanPlacesTheSmithTradersGuardAndTheNearestHouses) {
    const std::vector<voxel::Villager> v = voxel::PlanVillagers(Village());
    ASSERT_EQ(v.size(), 6u);   // smith, 2 traders, the guard, 2 villagers (no longhouse, no gate)
    EXPECT_EQ(v[0].id, "smith");
    EXPECT_EQ(v[1].id, "trader_1");
    EXPECT_EQ(v[2].id, "trader_2");
    EXPECT_EQ(v[3].id, "guard");
    EXPECT_EQ(v[4].id, "villager_1");
    EXPECT_EQ(v[5].id, "villager_2");
    // The smith stands 1 m out of its door (the door faces away from the smithy's middle).
    EXPECT_NEAR(v[0].home.x, 15.0f, 1e-4f);
    EXPECT_NEAR(v[0].home.y, 9.75f, 1e-4f);
    // The nearest house first; no villager stands in the spawn area (4 m round the plaza's middle).
    EXPECT_NEAR(v[4].home.x, 30.0f, 1e-4f);
    for (const voxel::Villager& w : v) {
        EXPECT_GT(glm::length(glm::vec2(w.home.x, w.home.z)), 4.0f) << w.id;
        EXPECT_GT(glm::length(glm::vec2(w.away.x, w.away.z)), 4.0f) << w.id;
    }
    EXPECT_TRUE(voxel::PlanVillagers(voxel::LandStructures{}).empty());
}

TEST(Villagers, TheWalkIsAFunctionOfTheTickAndStaysBetweenItsEnds) {
    const std::vector<voxel::Villager> v = voxel::PlanVillagers(Village());
    for (const voxel::Villager& w : v) {
        bool walked = false, stood = false;
        for (uint32_t tick = 0; tick < 60u * 60u; tick += 7) {
            const voxel::VillagerPose a = voxel::VillagerAt(w, tick);
            const voxel::VillagerPose b = voxel::VillagerAt(w, tick);
            EXPECT_EQ(a.position, b.position);
            EXPECT_EQ(a.yaw, b.yaw);
            walked |= a.walking;
            stood |= !a.walking;
            const float along = glm::length(a.position - w.home) + glm::length(a.position - w.away);
            EXPECT_LE(along, glm::length(w.away - w.home) + 1e-3f) << w.id;
            const voxel::VillagerPose next = voxel::VillagerAt(w, tick + 1);
            EXPECT_LE(glm::length(next.position - a.position), 1.2f / 60.0f + 1e-3f) << w.id;
        }
        EXPECT_TRUE(walked) << w.id;
        EXPECT_TRUE(stood) << w.id;
    }
}

TEST(Goblins, TheDungeonPlanGivesAtMostTwelveHomesWithOneChief) {
    voxel::LandStructures st;
    voxel::LandStructureSite d = SiteOf(voxel::LandStructureKind::GoblinDungeon, {100.0f, 50.0f}, 0, voxel::LandStructureGroup::Dungeon);
    for (int r = 0; r < 7; ++r) d.plan.walkTargets.emplace_back(100.0f + 4.0f * float(r), -3.0f, 50.0f);
    st.sites.push_back(d);
    glm::vec3 middle(0.0f);
    const std::vector<voxel::GoblinHome> homes = voxel::PlanGoblins(st, &middle);
    ASSERT_EQ(homes.size(), voxel::kMaxGoblins);
    int chiefs = 0;
    for (const voxel::GoblinHome& h : homes) {
        chiefs += h.chief ? 1 : 0;
        EXPECT_FLOAT_EQ(h.feet.y, -3.0f);
    }
    EXPECT_EQ(chiefs, 1);
    EXPECT_NEAR(middle.x, 112.0f, 1e-4f);
    EXPECT_TRUE(voxel::PlanGoblins(voxel::LandStructures{}).empty());
}

TEST(Dialogue, ParsesNodesLinesAndAnswers) {
    const char* text =
        "# a comment\n"
        "name: Old Bram\n"
        "@start\n"
        "Welcome, traveller.\n"
        "The goblins are back in the cave.\n"
        "> Where is the cave? -> cave\n"
        "> Goodbye. -> end\n"
        "@cave\n"
        "North of the village, under the hill.\n"
        "> Thanks. -> end\n";
    Dialogue d;
    std::string error;
    ASSERT_TRUE(ParseDialogue(text, d, error)) << error;
    EXPECT_EQ(d.name, "Old Bram");
    ASSERT_EQ(d.nodes.size(), 2u);
    EXPECT_EQ(d.nodes[0].lines.size(), 2u);
    ASSERT_EQ(d.nodes[0].answers.size(), 2u);
    EXPECT_EQ(d.nodes[0].answers[0].text, "Where is the cave?");
    EXPECT_EQ(d.nodes[0].answers[0].target, 1);
    EXPECT_EQ(d.nodes[0].answers[1].target, -1);
}

// goblin-mines.md "The story": the 6 notes of the mine and the 4 of its maze are 1 page of at most 3 lines. They belong to the game, so an
// engine alone has none.
TEST(Dialogue, EveryMineNoteParses) {
    const std::filesystem::path lore = std::filesystem::path(VORTEX_TEST_SOURCE_DIR) / ".." / "assets" / "lore";
    if (!std::filesystem::exists(lore)) GTEST_SKIP() << "no game round this engine";
    for (const char* id : {"mine_board", "mine_shifts", "mine_ledger", "mine_letter", "mine_furnace", "mine_seal", "maze_shaft", "maze_warren", "maze_vault", "maze_exit"}) {
        std::ifstream file(lore / (std::string(id) + ".txt"));
        ASSERT_TRUE(file.good()) << id;
        std::stringstream text;
        text << file.rdbuf();
        Dialogue d;
        std::string error;
        ASSERT_TRUE(ParseDialogue(text.str(), d, error)) << id << ": " << error;
        ASSERT_EQ(d.nodes.size(), 1u) << id;
        EXPECT_GE(d.nodes[0].lines.size(), 1u) << id;
        EXPECT_LE(d.nodes[0].lines.size(), 3u) << id;
        EXPECT_TRUE(d.nodes[0].answers.empty()) << id;
        for (const std::string& line : d.nodes[0].lines) EXPECT_LE(line.size(), 90u) << id << ": " << line;
    }
}

TEST(Dialogue, RefusesBadFiles) {
    Dialogue d;
    std::string error;
    EXPECT_FALSE(ParseDialogue("@start\nHello\n", d, error));                                  // no name
    EXPECT_FALSE(ParseDialogue("name: A\nHello\n", d, error));                                 // text before a node
    EXPECT_FALSE(ParseDialogue("name: A\n@s\n> x -> nowhere\n", d, error));                    // a missing node
    EXPECT_FALSE(ParseDialogue("name: A\n@s\n> a -> end\n> b -> end\n> c -> end\n> d -> end\n", d, error));
    EXPECT_FALSE(ParseDialogue("name: A\n@s\n> no arrow\n", d, error));
    EXPECT_FALSE(ParseDialogue("name: A\n@s\n@s\n", d, error));
    EXPECT_NE(error.find("line 3"), std::string::npos);
}

// engine/docs/design/characters.md "Goblins" ([chr-3]): the GoblinStates message's bytes and refusals, and the damage
// cause on the kill feed.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

import vortex.core;
import vortex.voxel;
import vortex.sim;
import vortex.net;

using namespace vortex;

TEST(GoblinWire, StatesRoundTripAtTheirSizes) {
    net::GoblinStates m;
    m.tick = 123456;
    EXPECT_EQ(net::Encode(m).size(), net::kGoblinStatesHeaderBytes);
    m.goblins.push_back({7, glm::vec3(-12.5f, 3.25f, 100.0078125f), 200, 30,
                         static_cast<uint8_t>(static_cast<uint8_t>(sim::GoblinState::Chase) | net::GoblinRecord::kMoving), 4, 9});
    m.goblins.push_back({12, glm::vec3(1.0f, -2.0f, 3.0f), 0, 80,
                         static_cast<uint8_t>(static_cast<uint8_t>(sim::GoblinState::Dead) | net::GoblinRecord::kChief | net::GoblinRecord::kGone), 0, 1});
    const std::vector<uint8_t> bytes = net::Encode(m);
    EXPECT_EQ(bytes.size(), net::kGoblinStatesHeaderBytes + 2 * net::kGoblinRecordBytes);
    net::GoblinStates back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back, m);   // the feet are multiples of 1/256 m: exact
    // Trailing or missing bytes, an id of 0, a state over Dead, unknown flag bits: refused.
    std::vector<uint8_t> longer = bytes;
    longer.push_back(0);
    EXPECT_FALSE(net::Decode(longer, back));
    EXPECT_FALSE(net::Decode(std::span(bytes).first(bytes.size() - 1), back));
    net::GoblinStates bad = m;
    bad.goblins[0].id = 0;
    EXPECT_FALSE(net::Decode(net::Encode(bad), back));
    bad = m;
    bad.goblins[0].flags = 6;
    EXPECT_FALSE(net::Decode(net::Encode(bad), back));
    bad = m;
    bad.goblins[0].flags = 0x40;
    EXPECT_FALSE(net::Decode(net::Encode(bad), back));
    EXPECT_EQ(net::kProtocolVersion, 34);   // 34: [trap-1] Trap 8; 32: [spread-S2] Map_Burn; 31: a zone's spared players; 30: kLeashed; 29: the stream flag
}

TEST(GoblinWire, TheActionBytesRoundTripAndAnUnknownActionIsRefused) {
    net::GoblinStates m;
    m.tick = 77;
    net::GoblinRecord r{3, glm::vec3(4.0f, 5.0f, 6.0f), 64, 90, static_cast<uint8_t>(sim::GoblinState::Attack) | net::GoblinRecord::kChief, 2, 7};
    r.action = static_cast<uint8_t>(sim::GoblinAction::SlamWindup);
    r.actionTicks = 31;
    r.maxHealth = 120;
    m.goblins.push_back(r);
    r.id = 4;
    r.action = static_cast<uint8_t>(sim::GoblinAction::Charge);
    r.actionTicks = 255;
    r.maxHealth = 50;
    m.goblins.push_back(r);
    const std::vector<uint8_t> bytes = net::Encode(m);
    ASSERT_EQ(bytes.size(), net::kGoblinStatesHeaderBytes + 2 * 22u);
    EXPECT_EQ(net::kGoblinRecordBytes, 22u);
    // The three new bytes close each record: action, actionTicks, maxHealth.
    EXPECT_EQ(bytes[net::kGoblinStatesHeaderBytes + 19], static_cast<uint8_t>(sim::GoblinAction::SlamWindup));
    EXPECT_EQ(bytes[net::kGoblinStatesHeaderBytes + 20], 31);
    EXPECT_EQ(bytes[net::kGoblinStatesHeaderBytes + 21], 120);
    net::GoblinStates back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back, m);
    net::GoblinStates bad = m;
    bad.goblins[1].action = sim::kMaxGoblinAction + 1;
    EXPECT_FALSE(net::Decode(net::Encode(bad), back));
}

TEST(GoblinWire, AKillNoticeCarriesTheGoblinCause) {
    net::KillNotice k;
    k.tick = 9;
    k.victim = 2;
    k.cause = sim::DamageCause::Goblin;
    net::KillNotice back;
    ASSERT_TRUE(net::Decode(net::Encode(k), back));
    EXPECT_EQ(back, k);
    EXPECT_EQ(static_cast<uint8_t>(sim::DamageCause::Goblin), 6);
}

TEST(GoblinWire, ThePveKeyReadsAndWritesInASandboxOnly) {
    net::SessionConfig config;
    std::string error;
    ASSERT_TRUE(net::ParseSession("template = playground\nplay_min = -12 -12\nplay_max = 12 12\npve = 1\n", config, error)) << error;
    EXPECT_TRUE(config.fight.pve);
    EXPECT_FALSE(config.fight.Active());
    net::SessionConfig again;
    ASSERT_TRUE(net::ParseSession(net::FormatSession(config), again, error)) << error;
    EXPECT_TRUE(again.fight.pve);
}

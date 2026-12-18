// engine/docs/design/characters.md "Goblins" ([chr-3]): the GoblinStates message's bytes and refusals, and the damage
// cause on the kill feed.

#include <gtest/gtest.h>

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <limits>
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
    EXPECT_EQ(net::kProtocolVersion, 50);   // 50: [mine-5] Look_Warden; 43: BossStatus, Boss 12; 46: [foe-7] FoeThrow::id and fate; 45: [phys-6] MechanismDesc_Rideable; 42: [foe-5] RosterEntry::look; 41: [swim-1] Drown 11, the breath; 38: [pz-3] Hello::name, QuestState; 37: [pz-2] the puzzle devices; 36: Ice Peaks, Frost 10, Map_Spike; 35: Welcome::maxWindowChunks; 34: [trap-1] the trap kinds, Trap 8; 33: [foe-2] foe kinds, FoeThrows; 32: [spread-S2] Map_Burn; 31: a zone's spared players; 30: kLeashed; 29: the stream flag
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
    ASSERT_EQ(bytes.size(), net::kGoblinStatesHeaderBytes + 2 * 23u);
    EXPECT_EQ(net::kGoblinRecordBytes, 23u);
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

// [foe-2] / [foe-3] (enemies.md): the record's kind byte closes it, and the gang's throws travel whole.
TEST(GoblinWire, TheKindByteClosesTheRecordAndAnUnknownKindIsRefused) {
    net::GoblinStates m;
    m.tick = 5;
    net::GoblinRecord r{1001, glm::vec3(300.0f, 40.0f, -20.0f), 10, 60, static_cast<uint8_t>(sim::GoblinState::Chase), 1, 0};
    r.kind = static_cast<uint8_t>(sim::FoeKind::Powderman);
    r.action = static_cast<uint8_t>(sim::GoblinAction::ThrowWindup);
    r.maxHealth = 70;
    m.goblins.push_back(r);
    const std::vector<uint8_t> bytes = net::Encode(m);
    ASSERT_EQ(bytes.size(), net::kGoblinStatesHeaderBytes + net::kGoblinRecordBytes);
    EXPECT_EQ(bytes.back(), static_cast<uint8_t>(sim::FoeKind::Powderman));
    net::GoblinStates back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back, m);
    net::GoblinStates bad = m;
    bad.goblins[0].kind = sim::kMaxFoeKind + 1;
    EXPECT_FALSE(net::Decode(net::Encode(bad), back));
    bad = m;
    bad.goblins[0].action = static_cast<uint8_t>(sim::GoblinAction::Horn);
    EXPECT_TRUE(net::Decode(net::Encode(bad), back));
}

TEST(GoblinWire, FoeThrowsRoundTripAndRefuseNonsense) {
    net::FoeThrows m;
    sim::FoeThrow t;
    t.foe = 1003;
    t.item = sim::GangItem::FirePot;
    t.from = {1.5f, 41.5f, -2.25f};
    t.to = {10.0f, 40.0f, 3.5f};
    t.launchTick = 123456;
    t.landTick = 123456 + 52;
    t.lifeTicks = 180;
    t.id = 2001;
    m.throws.push_back(t);
    t.item = sim::GangItem::Keg;
    t.id = 3000;
    t.fate = sim::ThrowFate::Shoved;
    t.landTick = t.launchTick + 72;
    m.throws.push_back(t);
    const std::vector<uint8_t> bytes = net::Encode(m);
    EXPECT_EQ(bytes.size(), 2u + 2u * net::kFoeThrowBytes);
    net::FoeThrows back;
    ASSERT_TRUE(net::Decode(bytes, back));
    EXPECT_EQ(back, m);
    for (const auto mutate : {+[](sim::FoeThrow& x) { x.foe = 0; }, +[](sim::FoeThrow& x) { x.item = sim::GangItem::None; },
                              +[](sim::FoeThrow& x) { x.item = static_cast<sim::GangItem>(sim::kMaxGangItem + 1); },
                              +[](sim::FoeThrow& x) { x.landTick = x.launchTick; }, +[](sim::FoeThrow& x) { x.id = 1003; },
                              +[](sim::FoeThrow& x) { x.fate = static_cast<sim::ThrowFate>(sim::kMaxThrowFate + 1); }}) {
        net::FoeThrows bad = m;
        mutate(bad.throws[1]);
        EXPECT_FALSE(net::Decode(net::Encode(bad), back));
    }
    EXPECT_EQ(static_cast<uint8_t>(sim::DamageCause::Gang), 9);
    net::KillNotice k;
    k.tick = 9;
    k.victim = 2;
    k.cause = sim::DamageCause::Gang;
    net::KillNotice kback;
    ASSERT_TRUE(net::Decode(net::Encode(k), kback));
    EXPECT_EQ(kback.cause, sim::DamageCause::Gang);
    // magic.md spell 14: Frost is cause 10. swimming.md "Breath": Drown is cause 11. The dragon's is the last one.
    EXPECT_EQ(static_cast<uint8_t>(sim::DamageCause::Frost), 10);
    EXPECT_EQ(static_cast<uint8_t>(sim::DamageCause::Drown), 11);
    EXPECT_EQ(static_cast<uint8_t>(sim::DamageCause::Boss), sim::kMaxDamageCause);
    k.cause = sim::DamageCause::Frost;
    ASSERT_TRUE(net::Decode(net::Encode(k), kback));
    EXPECT_EQ(kback.cause, sim::DamageCause::Frost);
    k.cause = static_cast<sim::DamageCause>(sim::kMaxDamageCause + 1);
    EXPECT_FALSE(net::Decode(net::Encode(k), kback));
}

// summit-tower.md "The fight": every state's view travels whole, and nonsense is refused.
TEST(GoblinWire, TheDragonsViewRoundTrips) {
    const auto bytes = [](const sim::BossView& v) { return net::Encode(net::BossStatus{v}); };
    net::BossStatus back;
    sim::BossView v;
    v.start = 7000;
    v.end = 7240;
    v.place = 2;
    v.angle = -1.25f;
    v.direction = -1;
    v.phase = 3;
    v.health = 1234;
    v.maxHealth = 6500;
    v.sealed = true;
    for (uint8_t state = 0; state <= sim::kMaxBossState; ++state) {
        v.state = static_cast<sim::BossState>(state);
        v.attack = {};
        v.islandBurn = {};
        v.at = glm::vec3(0.0f);
        size_t size = net::kBossStatusBytes;
        if (v.state == sim::BossState::Lap || v.state == sim::BossState::Cling) {
            v.attack = {sim::BossAttackKind::Breath, 7010, 7070, 7160, {1.0f, 2.0f, 3.5f}, {-4.0f, 5.0f, 6.0f}};
            size += 32;
        }
        if (v.state == sim::BossState::Fire) {
            v.islandBurn = {0, 7100, 0, 0, 7120, 0, 0, 7180};
            size += 32;
        }
        if (v.state == sim::BossState::Fall || v.state == sim::BossState::Return) {
            v.at = {10.0f, 150.0f, -3.0f};
            size += 12;
        }
        const std::vector<uint8_t> b = bytes(v);
        EXPECT_EQ(b.size(), size) << sim::ToString(v.state);
        ASSERT_TRUE(net::Decode(b, back)) << sim::ToString(v.state);
        EXPECT_EQ(back.view, v) << sim::ToString(v.state);
        EXPECT_FALSE(net::Decode(std::span(b).first(b.size() - 1), back));
    }
    v.state = sim::BossState::Cling;
    for (const auto mutate : {+[](sim::BossView& x) { x.state = static_cast<sim::BossState>(sim::kMaxBossState + 1); }, +[](sim::BossView& x) { x.place = sim::kBossPerch + 1; },
                              +[](sim::BossView& x) { x.phase = 0; }, +[](sim::BossView& x) { x.health = -1; }, +[](sim::BossView& x) { x.health = 6501; },
                              +[](sim::BossView& x) { x.angle = std::numeric_limits<float>::infinity(); },
                              +[](sim::BossView& x) { x.angle = std::numeric_limits<float>::quiet_NaN(); },
                              +[](sim::BossView& x) { x.angle = 2.0e38f; },
                              +[](sim::BossView& x) { x.state = sim::BossState::Lap, x.attack = {sim::BossAttackKind::Strafe, 10, 20, 30, glm::vec3(-3.0e38f), glm::vec3(3.0e38f)}; },
                              +[](sim::BossView& x) { x.attack.kind = sim::BossAttackKind::Stomp; },
                              +[](sim::BossView& x) { x.attack = {sim::BossAttackKind::Bite, 10, 20, 20, {}, {}}; },
                              +[](sim::BossView& x) { x.place = 4; },
                              +[](sim::BossView& x) { x.state = sim::BossState::Approach, x.place = sim::kBossPerch; },
                              +[](sim::BossView& x) { x.state = sim::BossState::Lap, x.attack = {sim::BossAttackKind::Strafe, 10, 20, 30, {}, {}}; }}) {
        sim::BossView bad = v;
        mutate(bad);
        EXPECT_FALSE(net::Decode(bytes(bad), back));
    }
}

TEST(GoblinWire, TheGangKeyReadsAndWritesTheCamp) {
    net::SessionConfig config;
    std::string error;
    ASSERT_TRUE(net::ParseSession("template = playground\nplay_min = -12 -12\nplay_max = 12 12\npve = 1\ngang = 300 -20\n", config, error)) << error;
    EXPECT_TRUE(config.gang);
    EXPECT_EQ(config.gangCamp, glm::vec2(300.0f, -20.0f));
    net::SessionConfig again;
    ASSERT_TRUE(net::ParseSession(net::FormatSession(config), again, error)) << error;
    EXPECT_TRUE(again.gang);
    EXPECT_EQ(again.gangCamp, config.gangCamp);
    net::SessionConfig none;
    ASSERT_TRUE(net::ParseSession("template = playground\nplay_min = -12 -12\nplay_max = 12 12\n", none, error)) << error;
    EXPECT_FALSE(none.gang);
    EXPECT_FALSE(net::ParseSession("template = playground\nplay_min = -12 -12\nplay_max = 12 12\ngang = 300\n", none, error));
}

// [foe-4] The session key `gangs`: one gang on the land map's trail, never beside a fixed camp or on another generator.
TEST(GoblinWire, TheGangsKeyNeedsALandMapAndNoFixedCamp) {
    const std::string land = "template = empty\ngenerator = land\nland_map = assets/world\nplay_min = -12 -12\nplay_max = 12 12\npve = 1\n";
    net::SessionConfig config;
    std::string error;
    ASSERT_TRUE(net::ParseSession(land + "gangs = 1\n", config, error)) << error;
    EXPECT_EQ(config.gangs, 1u);
    net::SessionConfig again;
    ASSERT_TRUE(net::ParseSession(net::FormatSession(config), again, error)) << error;
    EXPECT_EQ(again.gangs, 1u);
    net::SessionConfig none;
    ASSERT_TRUE(net::ParseSession(land + "gangs = 0\n", none, error)) << error;
    EXPECT_EQ(none.gangs, 0u);
    EXPECT_FALSE(net::ParseSession(land + "gangs = 2\n", none, error));
    EXPECT_FALSE(none.boss);
    ASSERT_TRUE(net::ParseSession(land + "boss = 1\n", config, error)) << error;
    ASSERT_TRUE(net::ParseSession(net::FormatSession(config), again, error)) << error;
    EXPECT_TRUE(again.boss);
    EXPECT_FALSE(net::ParseSession(land + "pve = 0\nboss = 1\n", none, error)) << "the dragon could hurt nobody";
    EXPECT_FALSE(net::ParseSession("template = playground\nplay_min = -12 -12\nplay_max = 12 12\nboss = 1\n", none, error));
    EXPECT_FALSE(net::ParseSession(land + "gangs = 1\ngang = 300 -20\n", none, error));
    EXPECT_FALSE(net::ParseSession("template = playground\nplay_min = -12 -12\nplay_max = 12 12\ngangs = 1\n", none, error));
}

// Puzzles in a session ([pz-2], docs/design/puzzles.md "Where state lives"): the server lays a site near its players,
// decides its state and replicates its devices; a site keeps its state when it changes its sim zone; an idle cell takes it
// back to its start; a late joiner sees it as it is.

#include <gtest/gtest.h>

#include <entt/entt.hpp>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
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

    /// 1.2 km of flat play with sim zones, as a world server.
    net::ServerSettings ZonedField() {
        sim::RegionDesc region = WideRegion();
        region.playMinChunk = {-150, -150};
        region.playMaxChunk = {150, 150};
        net::ServerSettings s = Settings(region);
        s.session.serverWindowChunks = 64;
        s.session.zoneWindowChunks = 56;
        return s;
    }

    sim::PuzzleTemplate Template(const net::PuzzleSiteDesc& site) {
        sim::PuzzleTemplate t;
        EXPECT_TRUE(sim::BuildPuzzleTemplate(site.name, DefaultIds(), kVoxel, site.origin, t));
        return t;
    }

    /// The first device of `kind` in the sim zone of `slot`.
    const scene::Mechanism* DeviceOf(net::Server& server, uint8_t slot, scene::MechanismKind kind) {
        for (const auto [e, m, id] : server.SimulationOf(slot).Scene().Registry().view<const scene::Mechanism, const scene::NetId>().each())
            if (m.desc.kind == kind) return &m;
        return nullptr;
    }

    /// Every puzzle device of the bot's zone has a copy with the same look, motion and inputs; their number.
    size_t DevicesAgree(net::Server& server, const Field::Bot& bot) {
        size_t n = 0;
        const uint32_t tick = server.TickNumber();
        const uint8_t slot = bot.client->Slot();
        for (const auto [e, m, id] : server.SimulationOf(slot).Scene().Registry().view<const scene::Mechanism, const scene::NetId>().each()) {
            if (!scene::IsPuzzleKind(m.desc.kind)) continue;
            const scene::Entity copy = bot.client->CopyOf(id.value);
            const scene::Mechanism* c = copy != scene::kNoEntity ? bot.simulation->Scene().TryGet<scene::Mechanism>(copy) : nullptr;
            EXPECT_NE(c, nullptr) << "no copy of device " << id.value;
            if (!c) return 0;
            EXPECT_TRUE(c->desc == m.desc);
            EXPECT_EQ(c->inputCount, m.inputCount);
            EXPECT_EQ(sim::PositionAt(*c, tick), sim::PositionAt(m, tick));
            for (uint8_t i = 0; i < c->inputCount; ++i) EXPECT_EQ(c->inputs[i], bot.client->CopyOf(m.inputNetIds[i])) << "input " << int(i);
            ++n;
        }
        return n;
    }

    bool Until(Field& f, const std::function<bool()>& done, int passes = 2400) {
        for (int i = 0; i < passes && !done(); ++i) f.Pass();
        return done();
    }

    glm::vec3 Beside(const net::PuzzleSiteDesc& site, float dx = 0.0f) {
        return glm::vec3(glm::vec3(site.origin) * kVoxel) + glm::vec3(dx, 0.1f, 14.0f);
    }
    glm::vec3 Spot(const glm::dvec3& p) { return glm::vec3(p) + glm::vec3(0.0f, 0.05f, 0.0f); }
}

// A bot solves rune-pair with player inputs over a link that loses 5 %; a second bot watches, a third joins afterwards.
TEST(PuzzleSession, ABotSolvesAPuzzleUnderLossAndEveryClientAgrees) {
    Field f(Settings(), Lossy());
    ASSERT_TRUE(f.started);
    const net::PuzzleSiteDesc site{"rune-pair", 7, glm::ivec3(80, kGround, -80)};
    const sim::PuzzleTemplate t = Template(site);
    f.server.SetPuzzles(std::array{site});
    std::shared_ptr<net::PuzzlePilot> pilot;
    Field::Bot& a = f.AddBot([&](Field::Bot& b) { return pilot ? pilot->Next(*b.client, *b.simulation) : sim::PlayerInput{}; });
    Field::Bot& b = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Beside(site)));
    ASSERT_TRUE(f.server.TeleportPlayer(b.client->Slot(), Beside(site, 2.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleBuilt(site.key); })) << f.server.PuzzleLine();
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Spot(t.region.spawn)));
    f.Passes(120);
    ASSERT_TRUE(f.Drain());
    EXPECT_EQ(DevicesAgree(f.server, b), 3u);
    EXPECT_FALSE(f.server.PuzzleSolved(site.key));
    pilot = std::make_shared<net::PuzzlePilot>(0, t);
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleSolved(site.key); }, 3600)) << f.server.PuzzleLine();
    // [pz-3] The seal's tally goes to the player at it, not to the one 19 m away.
    f.Passes(60);
    const std::vector<sim::QuestState> tally = {{sim::kSealQuestBase + 7, 1, sim::Quest_Taken | sim::Quest_Done | sim::Quest_Tally}};
    EXPECT_EQ(a.client->Quests(), tally);
    EXPECT_TRUE(b.client->Quests().empty());
    Field::Bot& late = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    f.Passes(240);
    ASSERT_TRUE(f.Settle());
    for (const Field::Bot* bot : {&a, &b, &late}) {
        EXPECT_EQ(DevicesAgree(f.server, *bot), 3u);
        f.ExpectSameWorld(*bot);
    }
    EXPECT_FALSE(f.server.Failed());
}

// A site whose one rune is lit changes its sim zone: the rune is lit there too and keeps the rest of its hold, the other
// one is dark, and the seal opens when both are lit.
TEST(PuzzleSession, AHalfSolvedSiteKeepsItsStateWhenItsZoneEnds) {
    Field f(ZonedField());
    ASSERT_TRUE(f.started);
    // In the spawn zone's reach, but built by a player who stands past it, in a zone of its own.
    const net::PuzzleSiteDesc site{"rune-pair", 3, glm::ivec3(800, kGround, 0)};
    const sim::PuzzleTemplate t = Template(site);
    f.server.SetPuzzles(std::array{site});
    Field::Bot& a = f.AddBot(Stand);
    Field::Bot& b = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    const uint8_t sa = a.client->Slot(), sb = b.client->Slot();
    ASSERT_TRUE(f.server.TeleportPlayer(sa, Beside(site, 44.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.ZoneOfSlot(sa) != f.server.ZoneOfSlot(sb) && f.server.PuzzleDevicesLive(sa) == 3; })) << f.server.PuzzleLine();
    const uint32_t first = f.server.ZoneOfSlot(sa);
    ASSERT_EQ(f.server.PuzzleDevicesLive(sa), 3u);
    EXPECT_EQ(f.server.PuzzleDevicesLive(sb), 0u);
    // Ice in the cold rune's box: matter, so it stays.
    const auto cold = std::find_if(t.devices.begin(), t.devices.end(), [](const sim::PuzzleDeviceSpec& d) { return d.sensor.kind == sim::SensorKind::Cold; });
    ASSERT_NE(cold, t.devices.end());
    const auto laid = [&](const sim::PuzzleDeviceSpec& d, uint8_t id) { return f.server.ApplyOp(sim::WorldOp::Box(d.sensor.min, d.sensor.max, id)); };
    ASSERT_NE(laid(*cold, DefaultIds().ice), 0u);
    const auto lit = [&](uint8_t slot) {
        size_t n = 0;
        for (const auto [e, m] : f.server.SimulationOf(slot).Scene().Registry().view<const scene::Mechanism>().each())
            n += m.desc.kind == scene::MechanismKind::Rune && sim::PositionAt(m, f.server.TickNumber()) == m.desc.maxPos ? 1u : 0u;
        return n;
    };
    ASSERT_TRUE(Until(f, [&] { return lit(sa) == 1; }, 300)) << f.server.PuzzleLine();
    // The ice goes: the rune's hold runs.
    ASSERT_NE(laid(*cold, 0), 0u);
    const uint32_t stopped = f.server.TickNumber();
    // It comes nearer, into the spawn zone, where b is: its own zone ends, and the site is built in the other one.
    ASSERT_TRUE(f.server.TeleportPlayer(sa, Beside(site, -40.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.ZoneCount() == 1 && f.server.PuzzleDevicesLive(sb) == 3; })) << f.server.PuzzleLine();
    EXPECT_EQ(f.server.ZoneOfSlot(sa), f.server.ZoneOfSlot(sb));
    EXPECT_EQ(lit(sb), 1u);
    // Both leave and a comes back alone: whatever zone holds the site, its state is the same.
    ASSERT_TRUE(f.server.TeleportPlayer(sa, glm::vec3(-400.0f, kGroundMetres + 0.1f, 0.0f)));
    ASSERT_TRUE(f.server.TeleportPlayer(sb, glm::vec3(4.0f, kGroundMetres + 0.1f, 0.0f)));
    ASSERT_TRUE(Until(f, [&] { return !f.server.PuzzleBuilt(site.key) && f.server.ZoneOfSlot(sa) != f.server.ZoneOfSlot(sb); })) << f.server.PuzzleLine();
    ASSERT_TRUE(f.server.TeleportPlayer(sa, Beside(site)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleDevicesLive(sa) == 3; })) << f.server.PuzzleLine();
    EXPECT_NE(f.server.ZoneOfSlot(sa), first);
    EXPECT_EQ(lit(sa), 1u) << "lit from its first tick: the store kept it";
    ASSERT_TRUE(Until(f, [&] { return lit(sa) == 0; }));
    EXPECT_NEAR(static_cast<double>(f.server.TickNumber() - stopped), cold->sensor.holdTicks - sim::kRunePulseTicks, 60.0)
        << "its last seconds start by the tick its ice went, in whatever zone";
    ASSERT_NE(laid(*cold, DefaultIds().ice), 0u);
    EXPECT_FALSE(f.server.PuzzleSolved(site.key));
    const auto heat = std::find_if(t.devices.begin(), t.devices.end(), [](const sim::PuzzleDeviceSpec& d) { return d.sensor.kind == sim::SensorKind::Heat; });
    ASSERT_NE(heat, t.devices.end());
    ASSERT_NE(laid(*heat, DefaultIds().pitch), 0u);
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleSolved(site.key); }, 600)) << f.server.PuzzleLine();
    f.Passes(240);
    ASSERT_TRUE(f.Settle());
    EXPECT_EQ(DevicesAgree(f.server, a), 3u);
    EXPECT_EQ(f.server.CompareZoneCopies().differ, 0u);
    EXPECT_FALSE(f.server.Failed());
}

// A zone holds a site for a player 46 m away; a player of another zone who stands at the site takes it over.
TEST(PuzzleSession, TheZoneOfTheNearerPlayerTakesTheSite) {
    Field f(ZonedField());
    ASSERT_TRUE(f.started);
    const net::PuzzleSiteDesc site{"rune-pair", 3, glm::ivec3(800, kGround, 0)};
    f.server.SetPuzzles(std::array{site});
    Field::Bot& a = f.AddBot(Stand);
    Field::Bot& b = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    const uint8_t sa = a.client->Slot(), sb = b.client->Slot();
    ASSERT_TRUE(f.server.TeleportPlayer(sa, Beside(site, 44.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.ZoneOfSlot(sa) != f.server.ZoneOfSlot(sb) && f.server.PuzzleHeldFor(sa, site.key); })) << f.server.PuzzleLine();
    ASSERT_TRUE(f.server.TeleportPlayer(sb, Beside(site)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleHeldFor(sb, site.key); })) << f.server.PuzzleLine();
    ASSERT_NE(f.server.ZoneOfSlot(sa), f.server.ZoneOfSlot(sb)) << "the case needs two zones";
    EXPECT_FALSE(f.server.PuzzleHeldFor(sa, site.key));
    f.Passes(240);
    EXPECT_TRUE(f.server.PuzzleHeldFor(sb, site.key)) << "it stays there";
    ASSERT_TRUE(f.Settle());
    EXPECT_EQ(DevicesAgree(f.server, b), 3u);
    EXPECT_FALSE(f.server.Failed());
}

// Two players on the weight plate open its seal; when both are away for the idle time, the regeneration takes the matter
// and the state, and the next visitor finds the puzzle at its start.
TEST(PuzzleSession, AnIdleCellTakesThePuzzleBackToItsStart) {
    net::ServerSettings settings = ZonedField();
    settings.session.idleRegenTicks = 300;
    Field f(settings);
    ASSERT_TRUE(f.started);
    const net::PuzzleSiteDesc site{"weight-plate", 5, glm::ivec3(3200, kGround, 0)};
    const sim::PuzzleTemplate t = Template(site);
    f.server.SetPuzzles(std::array{site});
    Field::Bot& a = f.AddBot(Stand);
    Field::Bot& b = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    const uint8_t sa = a.client->Slot(), sb = b.client->Slot();
    const glm::ivec3 chunk = voxel::VoxelToChunk(site.origin - glm::ivec3(0, 1, 0));   // its floor
    ASSERT_TRUE(f.server.TeleportPlayer(sa, Beside(site)));
    ASSERT_TRUE(f.server.TeleportPlayer(sb, Beside(site, 2.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleBuilt(site.key); })) << f.server.PuzzleLine();
    const sim::Sensor& weight = t.devices.front().sensor;
    const glm::vec3 plate = Spot(glm::dvec3(weight.min.x + weight.max.x, 2 * weight.min.y, weight.min.z + weight.max.z) * 0.5 * static_cast<double>(kVoxel));
    ASSERT_TRUE(f.server.TeleportPlayer(sa, plate + glm::vec3(-0.4f, 0.2f, 0.0f)));
    f.Passes(120);
    EXPECT_FALSE(f.server.PuzzleSolved(site.key)) << "one player is too light";
    ASSERT_TRUE(f.server.TeleportPlayer(sb, plate + glm::vec3(0.4f, 0.2f, 0.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleSolved(site.key); }, 600)) << f.server.PuzzleLine();
    // The seal stays open while nobody is on the plate.
    ASSERT_TRUE(f.server.TeleportPlayer(sa, Beside(site)));
    ASSERT_TRUE(f.server.TeleportPlayer(sb, Beside(site, 2.0f)));
    f.Passes(900);
    EXPECT_TRUE(f.server.PuzzleSolved(site.key));
    EXPECT_TRUE(f.server.IsModified(chunk));
    ASSERT_TRUE(f.server.TeleportPlayer(sa, glm::vec3(2.0f, kGroundMetres + 0.1f, 0.0f)));
    ASSERT_TRUE(f.server.TeleportPlayer(sb, glm::vec3(4.0f, kGroundMetres + 0.1f, 0.0f)));
    ASSERT_TRUE(Until(f, [&] { return !f.server.IsModified(chunk) && !f.server.PuzzleSolved(site.key); }, 2400)) << f.server.RegenLine();
    ASSERT_TRUE(f.server.TeleportPlayer(sa, Beside(site)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleDevicesLive(sa) == 2; })) << f.server.PuzzleLine();
    const scene::Mechanism* seal = DeviceOf(f.server, sa, scene::MechanismKind::Seal);
    ASSERT_NE(seal, nullptr);
    EXPECT_EQ(sim::PositionAt(*seal, f.server.TickNumber()), 0);
    f.Passes(120);
    EXPECT_FALSE(f.server.PuzzleSolved(site.key));
    ASSERT_TRUE(f.Settle());
    EXPECT_EQ(DevicesAgree(f.server, a), 2u);
    EXPECT_EQ(f.server.CompareZoneCopies().differ, 0u);
    EXPECT_FALSE(f.server.Failed());
}

// Nobody is buried: a site waits while a player stands where its matter goes. An unknown template, a key used twice, a place
// on another site and one outside the play area are left out.
TEST(PuzzleSession, ASiteWaitsForAPlayerOnItsPadAndRefusesABadPlan) {
    Field f;
    ASSERT_TRUE(f.started);
    const net::PuzzleSiteDesc site{"rune-pair", 1, glm::ivec3(80, kGround, -80)};
    f.server.SetPuzzles(std::array{site, net::PuzzleSiteDesc{"no-such", 2, glm::ivec3(0, kGround, 240)}, net::PuzzleSiteDesc{"rune-pair", 1, glm::ivec3(0, kGround, 240)},
                                    net::PuzzleSiteDesc{"rune-pair", 3, site.origin + glm::ivec3(40, 0, 0)}, net::PuzzleSiteDesc{"rune-pair", 4, glm::ivec3(90000, kGround, 0)}});
    EXPECT_NE(f.server.PuzzleLine().find("1 sites planned"), std::string::npos) << f.server.PuzzleLine();
    Field::Bot& a = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), glm::vec3(10.0f, kGroundMetres + 0.1f, -10.0f)));
    f.Passes(120);
    EXPECT_FALSE(f.server.PuzzleBuilt(site.key));
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Beside(site)));
    EXPECT_TRUE(Until(f, [&] { return f.server.PuzzleBuilt(site.key); }, 300)) << f.server.PuzzleLine();
}

// Old ice, its crate and the plate under it in a session: the hatch's one crate is a replicated body, a bot's Fireball
// drops it on the plate, and a site that its players leave takes its crate away.
TEST(PuzzleSession, TheHatchsCrateIsReplicatedAndGoesWithItsSite) {
    Field f(Settings(), Lossy());
    ASSERT_TRUE(f.started);
    const net::PuzzleSiteDesc site{"old-ice-key", 9, glm::ivec3(80, kGround, -80)};
    const sim::PuzzleTemplate t = Template(site);
    ASSERT_EQ(t.hatches.size(), 1u);
    f.server.SetPuzzles(std::array{site});
    std::shared_ptr<net::PuzzlePilot> pilot;
    Field::Bot& a = f.AddBot([&](Field::Bot& b) { return pilot ? pilot->Next(*b.client, *b.simulation) : sim::PlayerInput{}; });
    Field::Bot& b = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    const auto crates = [&](const Field::Bot* copies) {
        size_t n = 0;
        for (const auto [e, body, id] : f.server.SimulationOf(a.client->Slot()).Scene().Registry().view<const scene::RigidBody, const scene::NetId>().each()) {
            if (f.server.SimulationOf(a.client->Slot()).Scene().TryGet<scene::Mechanism>(e)) continue;
            if (!copies || copies->client->CopyOf(id.value) != scene::kNoEntity) ++n;
        }
        return n;
    };
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Beside(site)));
    ASSERT_TRUE(f.server.TeleportPlayer(b.client->Slot(), Beside(site, 2.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleBuilt(site.key); })) << f.server.PuzzleLine();
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Spot(t.region.spawn)));
    f.Passes(240);
    ASSERT_TRUE(f.Drain());
    EXPECT_EQ(crates(nullptr), 1u);
    EXPECT_EQ(crates(&a), 1u);
    EXPECT_EQ(crates(&b), 1u);
    EXPECT_FALSE(f.server.PuzzleSolved(site.key));
    pilot = std::make_shared<net::PuzzlePilot>(0, t);
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleSolved(site.key); }, 3600)) << f.server.PuzzleLine();
    f.Passes(240);
    // A crate on a plate (a kinematic body) never sleeps, so the field does not settle before the site is gone.
    ASSERT_TRUE(f.Drain());
    for (const Field::Bot* bot : {&a, &b}) {
        EXPECT_EQ(DevicesAgree(f.server, *bot), t.devices.size());
        EXPECT_EQ(crates(bot), 1u);
    }
    pilot.reset();
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Beside(site, 90.0f)));
    ASSERT_TRUE(f.server.TeleportPlayer(b.client->Slot(), Beside(site, 92.0f)));
    ASSERT_TRUE(Until(f, [&] { return !f.server.PuzzleBuilt(site.key); })) << f.server.PuzzleLine();
    f.Passes(60);
    EXPECT_EQ(crates(nullptr), 0u);
    ASSERT_TRUE(f.Settle());
    f.ExpectSameWorld(a);
    f.ExpectSameWorld(b);
    EXPECT_FALSE(f.server.Failed());
}

// The gates of a timed run: the bot's own Dash, over a link that loses 5 %.
TEST(PuzzleSession, ABotRunsTheTimedGateWithItsDash) {
    Field f(Settings(), Lossy());
    ASSERT_TRUE(f.started);
    const net::PuzzleSiteDesc site{"timed-run", 5, glm::ivec3(80, kGround, -80)};
    const sim::PuzzleTemplate t = Template(site);
    f.server.SetPuzzles(std::array{site});
    std::shared_ptr<net::PuzzlePilot> pilot;
    Field::Bot& a = f.AddBot([&](Field::Bot& b) { return pilot ? pilot->Next(*b.client, *b.simulation) : sim::PlayerInput{}; });
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Beside(site)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleBuilt(site.key); })) << f.server.PuzzleLine();
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Spot(t.region.spawn)));
    f.Passes(120);
    pilot = std::make_shared<net::PuzzlePilot>(0, t);
    EXPECT_TRUE(Until(f, [&] { return f.server.PuzzleSolved(site.key); }, 3600)) << f.server.PuzzleLine();
    EXPECT_FALSE(f.server.Failed());
}

// [phys-1] A bot loads the basket of pulley-gate with a wall and goes through under the grid; a second client sees both pans move.
TEST(PuzzleSession, ABotRaisesTheGridWithAConjuredWeight) {
    Field f(Settings(), Lossy());
    ASSERT_TRUE(f.started);
    const net::PuzzleSiteDesc site{"pulley-gate", 12, glm::ivec3(80, kGround, -80)};
    const sim::PuzzleTemplate t = Template(site);
    f.server.SetPuzzles(std::array{site});
    std::shared_ptr<net::PuzzlePilot> pilot;
    Field::Bot& a = f.AddBot([&](Field::Bot& b) { return pilot ? pilot->Next(*b.client, *b.simulation) : sim::PlayerInput{}; });
    Field::Bot& b = f.AddBot(Stand);
    ASSERT_TRUE(f.Join());
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Beside(site)));
    ASSERT_TRUE(f.server.TeleportPlayer(b.client->Slot(), Beside(site, 2.0f)));
    ASSERT_TRUE(Until(f, [&] { return f.server.PuzzleBuilt(site.key); })) << f.server.PuzzleLine();
    ASSERT_TRUE(f.server.TeleportPlayer(a.client->Slot(), Spot(t.region.spawn)));
    f.Passes(120);
    pilot = std::make_shared<net::PuzzlePilot>(0, t);
    EXPECT_TRUE(Until(f, [&] { return f.server.PuzzleSolved(site.key); }, 1500)) << f.server.PuzzleLine();
    f.Passes(240);   // the seal and the grid come to rest
    ASSERT_TRUE(f.Settle());
    for (const Field::Bot* bot : {&a, &b}) {
        EXPECT_EQ(DevicesAgree(f.server, *bot), 4u);
        f.ExpectSameWorld(*bot);
    }
    EXPECT_FALSE(f.server.Failed());
}

// net::TickClock, net::ServerTime and net::RemotePlayers (docs/design/networking.md "Time and ticks", "Entity
// replication"): the client clock over simulated links, and other players drawn in the past.

#include <gtest/gtest.h>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

import vortex.core;
import vortex.net;

using namespace vortex;

namespace {
    constexpr double kTick = 1.0 / 60.0;

    /// Ticks the clock gives for `passes` passes of one tick each.
    uint32_t RunPasses(net::TickClock& clock, int passes) {
        uint32_t ticks = 0;
        for (int i = 0; i < passes; ++i) ticks += clock.TicksDue(kTick, kTick);
        return ticks;
    }

    /// A client clock, a server that counts ticks and a link between them, in steps of 1/240 s. Every second tick an
    /// input packet goes up; the server's snapshot of every second tick reports the newest margin.
    struct Link {
        explicit Link(net::ClockSettings settings = {}, double lead = 10.0) : clock(settings), next(1000 + static_cast<uint32_t>(lead)) {}

        net::TickClock clock;
        uint32_t next;                              ///< the tick the client makes next
        double now = 0.0;                           ///< ticks
        std::function<double(double)> up = [](double) { return 6.0; };    ///< delay of a packet sent at a time; < 0: lost
        double down = 6.0;
        bool serverRuns = true;
        uint32_t loseEvery = 0;                     ///< every so many snapshots one is lost
        double serverTick = 1000.0;
        double frame = 0.0;                         ///< the length of a long frame that runs

        struct Packet {
            double at = 0.0;
            uint32_t tick = 0;
        };
        struct Report {
            double at = 0.0;
            int32_t margin = 0;
            uint32_t tick = 0, snapshot = 0;
        };
        std::vector<Packet> inputs;
        std::vector<Report> reports;
        bool any = false;
        int32_t margin = 0;
        uint32_t marginTick = 0, sentTicks = 0, lastSnapshot = 1000;

        uint32_t jumps = 0, jumped = 0, holds = 0, held = 0, ticks = 0;
        int32_t lowest = std::numeric_limits<int32_t>::max(), highest = std::numeric_limits<int32_t>::min();
        double slowest = 1.0, fastest = 1.0;
        double viewWorst = 0.0;                     ///< how far the view (ticks + phase) was from moving evenly, in ticks a step

        void Watch() {
            jumps = jumped = holds = held = ticks = 0;
            lowest = std::numeric_limits<int32_t>::max();
            highest = std::numeric_limits<int32_t>::min();
            slowest = fastest = 1.0;
            viewWorst = 0.0;
        }

        /// One frame of `ticks`: the network and the server go on, the client makes its inputs afterwards.
        void LongFrame(double ticks) {
            frame = ticks;
            Run(ticks);
            frame = 0.0;
        }

        void Run(double forTicks) {
            constexpr double kStep = 0.25;
            const bool frozen = frame > 0.0;
            for (double t = 0.0; t < forTicks; t += kStep) {
                now += kStep;
                if (serverRuns) serverTick += kStep;
                const auto server = static_cast<uint32_t>(serverTick);
                std::erase_if(inputs, [&](const Packet& p) {
                    if (p.at > now) return false;
                    if (!any || p.tick > marginTick) {
                        any = true;
                        marginTick = p.tick;
                        margin = static_cast<int32_t>(p.tick) - static_cast<int32_t>(server);
                        lowest = std::min(lowest, margin);
                        highest = std::max(highest, margin);
                    }
                    return true;
                });
                if (server >= lastSnapshot + 2) {
                    lastSnapshot = server;
                    if (any && (loseEvery == 0 || server / 2 % loseEvery != 0)) reports.push_back({now + down, margin, marginTick, server});
                }
                if (frozen && t + kStep < forTicks) continue;
                std::erase_if(reports, [&](const Report& r) {
                    if (r.at > now) return false;
                    const net::ClockAction a = clock.Report(r.margin, r.tick, r.snapshot);
                    jumps += a.jumpTicks > 0 ? 1u : 0u;
                    jumped += a.jumpTicks;
                    holds += a.holdTicks > 0 ? 1u : 0u;
                    held += a.holdTicks;
                    return true;
                });
                const double before = clock.Phase();
                const uint32_t due = clock.TicksDue((frozen ? frame : kStep) * kTick, kTick, 8);
                uint32_t extras = 0;
                for (uint32_t i = 0; i < due; ++i) {
                    extras += clock.OnTick(next) ? 1u : 0u;
                    if (++sentTicks % 2 == 0)
                        if (const double delay = up(now); delay >= 0.0) inputs.push_back({now + delay, next});
                    ++next;
                    ++ticks;
                }
                viewWorst = std::max(viewWorst, std::abs(static_cast<double>(due - extras) + clock.Phase() - before - kStep));
                slowest = std::min(slowest, clock.Rate());
                fastest = std::max(fastest, clock.Rate());
            }
        }
    };
}

TEST(Clock, RunsOneTickPerTickWithoutReports) {
    net::TickClock clock;
    EXPECT_EQ(RunPasses(clock, 600), 600u);
    EXPECT_EQ(clock.Rate(), 1.0);
    EXPECT_EQ(clock.Target(), 2);
    // Half a tick at a time: one tick every second call, and the phase says where in the tick the time is.
    EXPECT_EQ(clock.TicksDue(kTick / 2, kTick), 0u);
    EXPECT_NEAR(clock.Phase(), 0.5, 1.0e-6);
    EXPECT_EQ(clock.TicksDue(kTick / 2, kTick), 1u);
    EXPECT_EQ(clock.TicksDue(-1.0, kTick), 0u);
}

// On a steady link the clock settles at the wanted margin, then runs at exactly the time's rate.
TEST(Clock, SettlesAtTheWantedMarginOnASteadyLink) {
    for (const double lead : {4.0, 10.0, 18.0}) {
        Link link({}, lead);
        link.Run(1200.0);
        link.Watch();
        link.Run(600.0);
        EXPECT_EQ(link.jumps, 0u) << lead;
        EXPECT_EQ(link.holds, 0u) << lead;
        EXPECT_GE(link.lowest, 1) << lead;
        EXPECT_LE(link.highest, 3) << lead;
        EXPECT_GE(link.slowest, 0.99) << lead;
        EXPECT_LE(link.fastest, 1.01) << lead;
    }
}

// The link gets 4 ticks slower: the inputs are on time again within half a second of the first late report.
TEST(Clock, JumpsForwardWhenTheLinkGetsSlower) {
    Link link;
    link.Run(900.0);
    link.up = [](double) { return 10.0; };
    link.Run(40.0);
    EXPECT_EQ(link.jumps, 1u);
    EXPECT_GE(link.jumped, 3u);
    EXPECT_LE(link.jumped, 5u);
    link.Watch();
    link.Run(300.0);
    EXPECT_EQ(link.jumps, 0u);
    EXPECT_GE(link.lowest, 1);
}

// The link gets 10 ticks faster: the surplus drains by a change of speed of at most 4 %. No hold, no jump.
TEST(Clock, ASurplusDrainsByAChangeOfSpeedNobodySees) {
    Link link({}, 22.0);
    link.up = [](double) { return 16.0; };
    link.Run(900.0);
    link.up = [](double) { return 6.0; };
    link.Watch();
    link.Run(900.0);
    EXPECT_EQ(link.holds, 0u);
    EXPECT_EQ(link.jumps, 0u);
    EXPECT_GE(link.slowest, 0.96 - 1.0e-9);
    EXPECT_LT(link.viewWorst, 0.25 * 0.04 + 1.0e-6);
    link.Watch();
    link.Run(120.0);
    EXPECT_GE(link.lowest, 1);
    EXPECT_LE(link.highest, 4);
}

// One late packet (a spike of 200 ms) moves neither the clock nor its margin.
TEST(Clock, OneSpikeMovesNothing) {
    Link link;
    link.Run(900.0);
    const double spikeAt = link.now + 10.0;
    link.up = [spikeAt](double at) { return at >= spikeAt && at < spikeAt + 2.0 ? 18.0 : 6.0; };
    link.Watch();
    link.Run(400.0);
    EXPECT_EQ(link.jumps, 0u);
    EXPECT_EQ(link.holds, 0u);
    EXPECT_EQ(link.slowest, 1.0);
    EXPECT_EQ(link.fastest, 1.0);
}

// A delay that wanders by 6 ticks every 0.5 to 2 s (a tunnel's queue): after the first seconds the margin covers it.
// No hold, few jumps, and few inputs late.
TEST(Clock, AWanderingDelayIsCoveredByTheMargin) {
    Link link;
    Rng rng(5);
    double until = 0.0, extra = 0.0;
    uint32_t packets = 0;
    link.up = [&](double at) {
        ++packets;
        if (at >= until) {
            until = at + 30.0 + static_cast<double>(rng.NextBounded(90));
            extra = static_cast<double>(rng.NextBounded(7));
        }
        return 6.0 + extra + static_cast<double>(rng.NextBounded(100)) / 100.0;
    };
    link.Run(600.0);
    link.Watch();
    link.Run(3600.0);
    std::printf("Wandering delay: %u jumps (%u ticks), %u holds, margin %d..%d\n", link.jumps, link.jumped, link.holds, link.lowest, link.highest);
    EXPECT_EQ(link.holds, 0u);
    EXPECT_LE(link.jumps, 6u);
    EXPECT_LE(link.highest, 13);
}

// The server reports the margin of a packet's newest input; the oldest new one in it is
// packetTicks - 1 less early, which the target adds.
TEST(Clock, TargetCoversThePacketInterval) {
    net::ClockSettings settings;
    settings.packetTicks = 2;
    net::TickClock clock(settings);
    EXPECT_EQ(clock.Target(), 3);
}

// The target follows the measured jitter: how much later than the mean the latest inputs come.
TEST(Clock, TargetGrowsWithJitter) {
    Link link;
    bool odd = false;
    link.up = [&odd](double) {
        odd = !odd;
        return odd ? 5.0 : 6.75;   // under the send interval: nothing overtakes
    };
    link.Run(900.0);
    link.Watch();
    link.Run(300.0);
    EXPECT_GT(link.clock.Jitter(), 0.4f);
    EXPECT_LT(link.clock.Jitter(), 3.0f);
    EXPECT_GE(link.lowest, 0);
}

// Inputs the server is about to drop (14 ticks early or more, for a second): the clock holds for the surplus, once.
// A server hitch of 9 ticks makes no hold.
TEST(Clock, HoldsOnlyForInputsTheServerWouldDrop) {
    Link hitch;
    hitch.Run(900.0);
    hitch.Watch();
    hitch.serverRuns = false;
    hitch.Run(9.0);
    hitch.serverRuns = true;
    hitch.serverTick += 9.0;
    hitch.Run(300.0);
    EXPECT_EQ(hitch.holds, 0u);

    Link ahead({}, 46.0);
    ahead.up = [](double) { return 40.0; };
    ahead.Run(900.0);
    ahead.up = [](double) { return 6.0; };
    ahead.Watch();
    ahead.Run(200.0);
    EXPECT_EQ(ahead.holds, 1u);
    EXPECT_GE(ahead.held, 20u);
    ahead.Watch();
    ahead.Run(300.0);
    EXPECT_EQ(ahead.holds, 0u);
    EXPECT_EQ(ahead.jumps, 0u);
    EXPECT_GE(ahead.lowest, 1);
    EXPECT_LE(ahead.highest, 5);
}

// Snapshots that go missing are lost packets: the margin grows by lossMargin, so that the next packet, which repeats
// the lost one's inputs, is still on time.
TEST(Clock, LossAddsMargin) {
    Link link;
    link.Run(900.0);
    EXPECT_EQ(link.clock.Target(), 2);
    link.loseEvery = 20;
    link.Run(900.0);
    EXPECT_NEAR(link.clock.Loss(), 0.025, 0.02);
    EXPECT_EQ(link.clock.Target(), 4);
    link.Watch();
    link.Run(300.0);
    EXPECT_GE(link.lowest, 3);
    link.loseEvery = 0;
    link.Run(900.0);
    EXPECT_EQ(link.clock.Target(), 2);
}

// The server time a client draws other players at (review of stage 4): it only moves forward,
// however late, early or out of order the snapshots arrive, and it follows the snapshots' ticks.
TEST(ServerTime, MovesOnlyForwardWithJitteredSnapshots) {
    net::ServerTime time;
    Rng rng(99);
    std::vector<std::pair<uint32_t, uint32_t>> inFlight;   // (arrival tick, snapshot tick)
    double previous = -1.0;
    uint32_t newest = 0;
    bool any = false;
    double worstLag = 0.0;
    for (uint32_t t = 0; t < 1200; ++t) {
        time.Advance(1.0);
        if (t % 2 == 0) inFlight.push_back({t + 3 + rng.NextBounded(5), t});   // 3-7 ticks on the way
        for (auto it = inFlight.begin(); it != inFlight.end();) {
            if (it->first != t) {
                ++it;
                continue;
            }
            if (!any || it->second > newest) {
                any = true;
                newest = it->second;
                time.Observe(it->second);
            }
            it = inFlight.erase(it);
        }
        if (!any) continue;
        EXPECT_GT(time.Now(), previous);
        previous = time.Now();
        if (t > 300) worstLag = std::max(worstLag, std::abs(time.Now() - (static_cast<double>(t) - 5.0)));
    }
    EXPECT_LT(worstLag, 2.5);   // about the mean delay behind the server, within the jitter
}

// Review of stage 5: a caller that can run only `maxTicks` a frame (the engine: 8) gets the rest of a
// long frame and of a jump on the next frames, never fewer ticks in all.
TEST(Clock, TicksAboveTheCapAreCarriedToTheNextCalls) {
    net::TickClock smooth, capped;
    uint32_t a = 0, b = 0;
    for (int i = 0; i < 24; ++i) a += smooth.TicksDue(kTick, kTick, 8);
    b += capped.TicksDue(24 * kTick + 1.0e-9, kTick, 8);   // a 0.4 s frame
    EXPECT_EQ(b, 8u);
    for (int i = 0; i < 6; ++i) b += capped.TicksDue(0.0, kTick, 8);
    EXPECT_EQ(a, b);
    EXPECT_EQ(capped.TicksDue(0.0, kTick, 8), 0u);

    // Three reports 18 ticks short of the wanted 2: a jump of 20, run as 8 + 8 + 4, each tick told apart as extra.
    net::TickClock clock;
    net::ClockAction jump;
    for (uint32_t t = 0; t < 3; ++t) {
        (void)clock.TicksDue(kTick, kTick, 8);
        EXPECT_FALSE(clock.OnTick(100 + t));
        jump = clock.Report(-18, 100 + t, 80 + 2 * t);
    }
    ASSERT_EQ(jump.jumpTicks, 20u);
    uint32_t tick = 103;
    for (const uint32_t expected : {8u, 8u, 4u, 0u}) {
        const uint32_t due = clock.TicksDue(0.0, kTick, 8);
        EXPECT_EQ(due, expected);
        for (uint32_t i = 0; i < due; ++i) EXPECT_TRUE(clock.OnTick(tick++));
    }
}

// A hitch of the client: the frame's cap leaves ticks owed, and a report that comes before they ran makes no jump. When a
// snapshot took the client forward meanwhile, the ticks it skipped are not run on top.
TEST(Clock, AHitchMakesNoJumpAndSkippedTicksAreNotOwed) {
    net::TickClock clock;
    uint32_t tick = 100;
    const auto run = [&](double ticks) {
        const uint32_t due = clock.TicksDue(ticks * kTick + 1.0e-9, kTick, 8);
        for (uint32_t i = 0; i < due; ++i) (void)clock.OnTick(tick++);
        return due;
    };
    for (uint32_t i = 0; i < 100; ++i) {
        run(2.0);
        EXPECT_EQ(clock.Report(2, tick - 1, 80 + 2 * i).jumpTicks, 0u);
    }
    EXPECT_EQ(run(20.0), 8u);
    EXPECT_EQ(clock.Report(2, tick - 9, 290).jumpTicks, 0u);    // an input from before the hitch
    EXPECT_EQ(clock.Report(-10, tick - 1, 292).jumpTicks, 0u);  // a late one of the hitch: one spike
    clock.Skip(10);
    EXPECT_EQ(run(0.0), 2u);
    EXPECT_EQ(run(0.0), 0u);
}

// The inputs that a client makes up for after a long frame are late by the frame, not by the link: at the start of a
// session, where a window of few reports has no spikes to leave out, they asked for a jump that a hold had to take back.
TEST(Clock, ALongFrameAtTheStartIsNotASlowLink) {
    for (const double before : {4.0, 20.0, 60.0, 400.0}) {
        Link link;
        link.Run(before);
        link.Watch();
        link.LongFrame(60.0);
        link.Run(300.0);
        EXPECT_EQ(link.jumped, 0u) << before << " ticks before the long frame";
        EXPECT_EQ(link.held, 0u) << before;
        link.Watch();
        link.Run(300.0);
        EXPECT_GE(link.lowest, 1) << before;
        EXPECT_LE(link.highest, 12) << before;
    }
}

// Other players are drawn 67 ms in the past on a good link. Past the newest sample they go on, slower and slower; a
// sample that then says otherwise is blended in, never a step.
TEST(RemotePlayers, InterpolatesInThePastCoastsAndBlendsBack) {
    net::RemotePlayers players;
    for (uint32_t t = 0; t <= 40; t += 2) {
        std::vector<net::RemotePlayer> others = {{3, glm::vec3(static_cast<float>(t), 0.0f, 0.0f), 100, 1}};
        if (t < 10) others.push_back({5, glm::vec3(0.0f, 0.0f, static_cast<float>(t)), 0, 0});
        players.Add(t, others, static_cast<double>(t), 4.0);
    }
    EXPECT_EQ(players.Count(), 1u);                              // slot 5 left at tick 10
    std::vector<net::RemotePlayerView> v = players.Sample(35.0);
    ASSERT_EQ(v.size(), 1u);
    EXPECT_EQ(v[0].slot, 3);
    EXPECT_NEAR(v[0].position.x, 31.0f, 1.0e-4f);
    EXPECT_NEAR(players.Sample(35.0, 8.0)[0].position.x, 27.0f, 1.0e-4f);
    // Past the newest sample: at full speed for 4 ticks, then slower, at most 10 ticks of way.
    EXPECT_NEAR(players.Sample(45.0)[0].position.x, 41.0f, 1.0e-4f);
    EXPECT_NEAR(players.Sample(48.0)[0].position.x, 44.0f, 1.0e-4f);
    const float later = players.Sample(54.0)[0].position.x;
    EXPECT_GT(later, 46.0f);
    EXPECT_LT(later, 50.0f);
    EXPECT_LT(players.Sample(400.0)[0].position.x, 50.0f + 1.0e-3f);
    // Before the oldest kept sample (16 are kept): the oldest.
    EXPECT_NEAR(players.Sample(0.0)[0].position.x, 10.0f, 1.0e-4f);
    // A stale or repeated tick adds nothing.
    players.Add(38, {{3, glm::vec3(100.0f), 0, 0}}, 41.0, 4.0);
    EXPECT_NEAR(players.Sample(35.0)[0].position.x, 31.0f, 1.0e-4f);

    // It ran at 6 m/s and stood still from tick 40 on; the sample of 48 arrives when it is drawn at 46: no step, and
    // the truth 12 ticks later.
    net::RemotePlayers stopped;
    for (uint32_t t = 0; t <= 40; t += 2)
        stopped.Add(t, {{3, glm::vec3(0.1f * static_cast<float>(t), 0.0f, 0.0f), 100, 1}}, static_cast<double>(t), 4.0);
    const float drawn = stopped.Sample(50.0)[0].position.x;
    EXPECT_GT(drawn, 4.4f);
    stopped.Add(48, {{3, glm::vec3(4.0f, 0.0f, 0.0f), 100, 1}}, 50.0, 4.0);
    EXPECT_NEAR(stopped.Sample(50.0)[0].position.x, drawn, 1.0e-4f);
    float previous = drawn;
    for (double at = 50.5; at <= 62.0; at += 0.5) {
        const float x = stopped.Sample(at)[0].position.x;
        EXPECT_LE(x, previous + 1.0e-4f);
        EXPECT_LT(previous - x, 0.06f);
        previous = x;
    }
    EXPECT_NEAR(previous, 4.0f, 1.0e-3f);
    // A death is never blended.
    stopped.Add(60, {{3, glm::vec3(5.0f, 0.0f, 0.0f), 100, 1, 0x80}}, 66.0, 4.0);
    EXPECT_NEAR(stopped.Sample(66.0)[0].position.x, 5.0f, 1.0e-4f);
}

// The delay other players are drawn at: 67 ms on a good link, what the gaps need on a bad one, and it grows fast,
// shrinks slowly and never steps. One long gap moves nothing.
TEST(ServerTime, TheDelayFollowsTheGapsBetweenArrivals) {
    net::ServerTime time;
    uint32_t tick = 1000;
    double previous = time.Delay(), worstStep = 0.0;
    const auto run = [&](int snapshots, const std::function<uint32_t(int)>& gap) {
        for (int i = 0; i < snapshots; ++i) {
            const uint32_t ticks = gap(i);
            for (uint32_t t = 0; t < ticks; ++t) {
                time.Advance(1.0);
                worstStep = std::max(worstStep, std::abs(time.Delay() - previous));
                previous = time.Delay();
            }
            tick += ticks;
            time.Observe(tick);
        }
    };
    run(300, [](int) { return 2u; });
    EXPECT_EQ(time.Delay(), net::ServerTime::kMinDelay);
    run(100, [](int i) { return i == 50 ? 20u : 2u; });
    EXPECT_EQ(time.Delay(), net::ServerTime::kMinDelay);
    run(150, [](int i) { return i % 6 == 0 ? 8u : 2u; });
    const double slow = time.Delay();
    EXPECT_GT(slow, 6.0);
    EXPECT_LE(slow, 9.5);
    run(700, [](int) { return 2u; });
    EXPECT_EQ(time.Delay(), net::ServerTime::kMinDelay);
    EXPECT_LE(worstStep, net::ServerTime::kGrow + 1.0e-9);
}

// Stage 6: replicated bodies drawn in the past. Hermite between samples (exact at a sample, the
// sampled velocity as the tangent), then on along the last velocity, slower and slower; a rest drops the samples of its tick or older and refuses every such sample - a
// snapshot that arrives after the EntityRest - and a newer one is a moving body's again. A stale rest
// (older than a kept sample: review of stage 6) keeps the newer samples and says the body moves; the
// gap from the last sample to the rest counts.
TEST(RemoteBodies, HermiteInThePastRestRefusesLateSamples) {
    net::RemoteBodies bodies;
    constexpr double dt = 1.0 / 60.0;
    auto pose = [](float x, float v) { return net::BodyPose{glm::vec3(x, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::vec3(v, 0.0f, 0.0f)}; };
    // Constant velocity 6 m/s: a sample every 2 ticks moves 0.2 m.
    for (uint32_t t = 10; t <= 24; t += 2) EXPECT_TRUE(bodies.Add(7, t, pose(0.1f * static_cast<float>(t), 6.0f)));
    EXPECT_FALSE(bodies.Add(7, 24, pose(9.0f, 0.0f)));          // not newer
    EXPECT_FALSE(bodies.Add(7, 23, pose(9.0f, 0.0f)));
    EXPECT_EQ(bodies.MaxGap(7), 2u);
    net::BodyPose out;
    ASSERT_TRUE(bodies.Sample(7, 24.0, dt, out));                // delay max(4, 2 x 2) = 4 ticks: tick 20, a sample
    EXPECT_NEAR(out.position.x, 2.0f, 1e-5f);
    ASSERT_TRUE(bodies.Sample(7, 25.0, dt, out));                // tick 21: between, on the line (Hermite of a line)
    EXPECT_NEAR(out.position.x, 2.1f, 1e-5f);
    ASSERT_TRUE(bodies.Sample(7, 29.0, dt, out));                // tick 25: one tick past the newest, extrapolated
    EXPECT_NEAR(out.position.x, 2.5f, 1e-4f);
    ASSERT_TRUE(bodies.Sample(7, 400.0, dt, out));               // far past it: 10 ticks of way at most
    EXPECT_NEAR(out.position.x, 3.4f, 1e-3f);
    bodies.SetDelay(6.0);                                        // the link's delay is the least of every body's
    EXPECT_EQ(bodies.Delay(7), 6.0);
    ASSERT_TRUE(bodies.Sample(7, 26.0, dt, out));
    EXPECT_NEAR(out.position.x, 2.0f, 1e-5f);
    bodies.SetDelay(4.0);

    EXPECT_TRUE(bodies.Rest(7, 30));                              // EntityRest at tick 30
    EXPECT_EQ(bodies.MaxGap(7), 6u);                              // the tail: last sample 24, rest 30
    EXPECT_FALSE(bodies.HasSamples(7));
    EXPECT_FALSE(bodies.Sample(7, 40.0, dt, out));
    EXPECT_FALSE(bodies.Add(7, 28, pose(5.0f, 1.0f)));           // a late snapshot: refused
    EXPECT_FALSE(bodies.Add(7, 30, pose(5.0f, 1.0f)));
    EXPECT_TRUE(bodies.Add(7, 32, pose(3.0f, 1.0f)));            // moving again
    EXPECT_TRUE(bodies.HasSamples(7));
    EXPECT_EQ(bodies.MaxGap(7), 6u);                              // a rest starts the gap over
    EXPECT_EQ(bodies.Received(7), 9u);
    EXPECT_TRUE(bodies.Add(7, 34, pose(3.2f, 1.0f)));
    EXPECT_FALSE(bodies.Rest(7, 33));                             // stale: the sample of 34 is newer
    EXPECT_TRUE(bodies.HasSamples(7));
    EXPECT_FALSE(bodies.Add(7, 33, pose(5.0f, 1.0f)));
    bodies.Remove(7);
    EXPECT_EQ(bodies.Count(), 0u);
}

// A sample that corrects a coasting body is blended in: the drawn position takes no step.
TEST(RemoteBodies, ALateSampleIsBlendedIn) {
    net::RemoteBodies bodies;
    constexpr double dt = 1.0 / 60.0;
    const auto pose = [](float x, float v) { return net::BodyPose{glm::vec3(x, 0.0f, 0.0f), glm::quat(1.0f, 0.0f, 0.0f, 0.0f), glm::vec3(v, 0.0f, 0.0f)}; };
    for (uint32_t t = 10; t <= 24; t += 2) EXPECT_TRUE(bodies.Add(7, t, pose(0.1f * static_cast<float>(t), 6.0f), static_cast<double>(t), dt));
    net::BodyPose before, after;
    ASSERT_TRUE(bodies.Sample(7, 32.0, dt, before));
    EXPECT_TRUE(bodies.Add(7, 30, pose(2.4f, 0.0f), 32.0, dt));   // it had stopped
    ASSERT_TRUE(bodies.Sample(7, 32.0, dt, after));
    EXPECT_NEAR(after.position.x, before.position.x, 1e-4f);
    ASSERT_TRUE(bodies.Sample(7, 50.0, dt, after));
    EXPECT_NEAR(after.position.x, 2.4f, 1e-4f);
}

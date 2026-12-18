// vortex_server: the session server of docs/design/networking.md (stages 3-6).
//
//   vortex_server --session <file> [--listen [PORT]] [--bind ADDR] [--room HEX | --new-room]
//                 [--seconds S] [--exit-when-empty] [--parent-pid PID] [--version]
//                 [--ticks N] [--drill N] [--clients N] [--enet] [--join-step K]
//                 [--loss P] [--delay-ms D] [--jitter-ms J] [--outage-ms A,B] [--threads T]
//                 [--stand] [--no-jumps] [--bot-casts N] [--bot-crates N] [--bot-use P] [--bot-through] [--bot-hold P] [--bot-puzzle NAME|world|all] [--bot-quests] [--quests FILE] [--realtime] [--hash-out <file>]
//                 [--drill-after N] [--drill-delay S] [--drill-sites K] [--drill-every T]
//                 [--client-window N] [--walk-across] [--precasts N] [--memory] [--max-join-p99-ticks N]
//                 [--bot-broken-chunk N[:X,Y,Z]] [--bot-broken-generator N] [--timeline FILE] [--broken-chunk-candidate]
//                 [--terrain-bulk-ceiling KIB] [--bulk-window-floor KIB] [--pacer-delivery-interval S]
//                 [--rendezvous [URL]] [--stun HOST:PORT ...] [--candidates KINDS] [--public A.B.C.D:PORT]
//                 [--fight] [--until-round-end] [--require-winner] [--round-seconds S] [--event-drill [WAIT]] [--bot-party] [--walk-out M | --walk-apart M] [--walk-angle DEG]
//                 [--boss-party SECONDS] [--land DIR] [--dungeon] [--dungeon-passive] [--min-goblin-kills K] [--split-dungeon M] [--castle-drill] [--castle-reset-seconds S] [--spawn-at X,Z]
//   vortex_server --nat-probe [--stun HOST:PORT ...] [--bind ADDR] [--listen PORT]
//   vortex_server --punch-test --room HEX [--stun HOST:PORT ...] [--candidates KINDS] [--public A.B.C.D:PORT]
//                 [--bind ADDR] [--listen PORT]
//
// NAT (engine/docs/design/rendezvous.md [nat-R0]): --nat-probe prints this machine's outside address
// and NAT class from two STUN servers (exit 0); --punch-test is the server side of the pair test: it
// prints a line to paste into `Shredborne --punch-test`, reads that program's line from stdin and
// punches until it reached the client or 5 minutes passed (exit 0 once the client's ENet connected over
// the punched path, else 1). Neither needs --session.
//
// Rendezvous (rendezvous.md [nat-R1]): with --listen and --room HEX or --new-room (the room code; a new one is
// printed at start), --rendezvous URL (or a bare --rendezvous: the URL in rendezvous.url next to the executable)
// registers the session's room on the Worker, waits for joins and punches toward every joining player
// (`Shredborne --join CODE`) on the listening socket; STUN (--stun, default the two public servers) gives
// the outside address, --candidates limits the kinds offered and --public adds a `given` one (a forwarded port).
// On exit it deletes the room (2 s at most). Logs NAT:, Rendezvous: and Punch: lines (docs/verify.md).
//
// Starts the server from a session file (region, template; see sessions/*.session), loads its
// whole window and applies the template.
//
// Network (stage 5): --listen [PORT] (default 27015) takes clients over UDP (ENet) on --bind ADDR
// (default every interface): game clients (`Shredborne --connect HOST[:PORT]`) or other
// tools. The server then runs on the wall clock until --seconds S have passed, until every client
// that joined has left (--exit-when-empty), or until Ctrl-C; every client that leaves is logged with
// the server's opSeq and world hash at that moment (a client logs its own at exit: equal when it had
// applied everything), and the server's last opSeq and hash are logged when it ends. A port that
// cannot be opened ends it with exit code 2. There is no token (open-world.md "No token"): anyone who
// reaches the UDP port can join, up to the session's max_clients.
//
// The fight ([wp-7], engine/docs/design/fight.md): a session file with `mode = deathmatch | felling` runs teams,
// damage, respawns and one round; --fight makes every in-process bot fight (aim and cast at enemies),
// --until-round-end runs until the round ends (--ticks is then the cap: not over by then is exit 1), then drains
// and compares as after --ticks; --require-winner fails a draw; --round-seconds S replaces the session's round_seconds (a
// short siege for a check: the defenders win when it runs out). A listening server whose round ended with
// end_session (the default for a fight) exits 0 (a live install's wrapper starts the next session). Logs Round:,
// Kill: and Fight: lines (docs/verify.md).
//
// The world mode ([world-2a], open-world.md "The world mode"): a session with server_window = N moves the server's
// window with its players. --walk-out M sends every bot M metres from the spawn (--walk-angle DEG from +x towards +z) and back; with --precasts the casts
// go 30 m either side of the spawn, and the run fails unless their chunks hash the same at the end (the edits left
// with the window and came back). Logs World: lines. [world-2b2]: with zone_window, --walk-apart M sends bot 0 M metres
// out (--walk-angle) and bot 1 the other way, both casting, while the others stay; the run logs the sim zones at most and
// fails unless every edited chunk is the same in every sim zone that holds it and in the edit store.
// [world-5] With idle_regen (or --idle-regen-seconds S) idle cells get their edited chunks back from the generator; the
// precasts' check then also passes when their chunks hash as before the casts (`World: the precasts' chunks healed`), and
// the run logs the `Regen:` line at the end.
//
// Hollowkeep's event on a world server ([castle-8], castle-siege.md "Entry: walk in from the open world"): --castle-drill (a
// session with castle_event = 1) sends every bot from the village to an attacker point, puts bot 0 in the hall (the
// claim), lets the bots fight once the round is Live (--round-seconds S its length), waits for the reset in place
// (--castle-reset-seconds S after the end, default 60) and sends every bot back to the village. Logs CastleDrill: and
// Castle: lines; the run fails unless every step came.
// --spawn-at X,Z (a check of the event with a game client): every slot without a siege bot spawn joins and respawns with its feet on
// the ground at (X, Z) instead of the session's spawn (ServerSettings::slotSpawns).
//
// Parties ([world-4], engine/docs/design/open-world.md "Parties"): --bot-party makes every in-process bot accept
// every invite and invite the nearest player while it has no party; the run fails (exit 1) unless an invite was
// accepted and every bot ends in a party. Logs Party: lines.
//
// Quests ([pz-3], engine/docs/design/puzzles.md "Quests and progress"): --quests FILE keeps the players' progress by name in
// FILE (read at the start, written on a change); --bot-quests lets bot 0 finish the map's chain (after --bot-puzzle).
// --boss-party SECONDS (engine/docs/design/summit-tower.md "The scripted party"): every bot is put into the summit tower's gallery,
// climbs the last stair and fights the dragon until it is slain; the run fails when that takes longer.
// The smugglers ([foe-7], engine/docs/design/enemies.md): --bot-gang puts every bot 16 m from the gang, fights it for a minute
// (a bot that died is put back), then stands 70 m away until its fires are out. The run fails without a hit on a bot,
// without a hit on the gang, or with a prediction snap that no teleport or respawn made.
// Puzzles ([pz-2], engine/docs/design/puzzles.md): --bot-puzzle NAME|world|all lays the named puzzle templates on level ground 50 to
// 110 m from the spawn (world: none, only the puzzles of the land's structures, [pz-5]; all: both); every bot is put at each in turn, bot 0 plays its solution with player inputs, the others watch.
// The run fails unless every puzzle is solved within a minute and every bot then holds every device as the server does.
//
// In-process bots: N clients (--clients N; the first joins at once, the others after step K of the
// drill) each with its own sim::Simulation built from the server's Welcome. By default they talk to
// the server through LoopbackTransport + ImpairedTransport on a simulated clock with the given loss,
// delay and jitter. With --enet (implied by --listen) each bot opens its own ENet socket to the
// server's UDP port on 127.0.0.1 and everything runs on the wall clock; --loss is then real datagram
// loss below ENet (each socket drops that fraction of what it receives; ENet resends), delay and
// jitter stay emulated on the sending side. --drill N runs N server-side blasts that free terrain
// (net::BlastDrill: in-box islands with crumbs, face-flood islands, weak-neck releases), one every 6
// ticks. After the ticks (default: until the drill is done) the clients drain the stream and the world
// hashes are compared.
// Every client is a player (stage 4): a bot pilot (net::BotPilot) walks, runs, strafes and jumps
// it through the session (--stand: it stands still; --no-jumps), and with --bot-casts N it casts at
// the ground ahead every N ticks (the server captures the cast at its input tick and casts the ray
// when the cast runs, stage 5); each client runs on its own clock (TicksDue), predicts its player
// and is corrected by the snapshots. The report gives every client's correction statistics.
// Stage 6: the drill's pieces (terrain that breaks off, of the replicated size) are server bodies with
// a NetId, its crates (one beside each structure, in its blast; one per site in the margin) too, and
// with --bot-crates N every bot drops a crate (the game's E key) every N ticks. After the drain (which
// also waits, at most 10 s, until no replicated body moves) the entity check compares every bot's
// copies with the server's objects: the same NetIds and models, and those at rest within 5 cm.
// --drill-every T runs a drill step every T ticks instead of 6. --drill-after N starts the drill only once N clients have joined (and --drill-delay S seconds more):
// a listening server then runs it beside a session with game clients and keeps running (until
// --seconds, --exit-when-empty or Ctrl-C); --drill-sites K uses only the first K sites (the play
// bounds' -x / -z corner, away from a template's middle). A listening server logs the NetIds and
// models of its objects (an entity list hash) next to its world hash whenever a client leaves and at
// the end (tools/session-check.sh compares them with the game clients').
// Stage 7a: joiners are synced chunk by chunk (the modified chunks of their window and the entity
// baseline on paced bulk; `Join:` lines on both sides). --client-window N gives the bots a window of N
// chunks (the game's is 48): on a region wider than that it follows the bot's player (M-b), the bots get
// the game's store (12 288 slots, 2048 kept free) and the session's packing, and the run fails if a bot's
// store fills or keeps fewer than 2048 free. --walk-across makes bot 0 run from the play bounds' -x
// edge to the +x edge along the middle z and back to the middle (the run lasts until it is done);
// --precasts N first runs N server casts spread along that line, before any bot joins, so the walker
// walks into chunks modified before. --memory logs the process's resident memory and the server
// world's chunk counts every 10 s of ticks and at the end. A bot's hash is compared with the
// server's over its sync box (its window inside the server's) at the same opSeq, once it is synced. Each bot also
// logs `Latency: bot N:` - server ticks from an event being made to the bot applying it, p99 and max for the events
// made while some bot was joining (connected until its join data was in) and for all events;
// --max-join-p99-ticks N makes a p99 of N ticks or more during the joins fail the run: it must be under N, as in the
// unit test (review of stage 7a; recheck 6: 15 = 250 ms).
// Stage 7b: every bot's HashChecks and EntityChecks are counted (`Checks: bot N:` lines, the server's
// `Checks: server:` line), and a bot that reports a hash or entity mismatch or a check out of its stream
// position fails the run (no fault was injected: the checks' false positives). --bot-broken-chunk N
// gives bot N a generator that makes one pristine chunk differently (by default the server-Dense
// pristine chunk nearest the spawn that is not a probe; N:X,Y,Z names one, refused unless it is
// pristine, server-Dense, not a probe and within 12 m of the spawn); that bot stands, and the run fails
// unless a HashCheck found the chunk and its repair was installed.
// --bot-broken-generator N (stage 7b M-b) gives bot N another build's terrain everywhere (the region's
// generator with the terrain seed + 1, or a flat region's ground 1.5 m higher): its probe chunks
// differ at the Welcome, so it plays in server terrain mode (the server sends its whole window); the
// run fails unless it did and still ends with the server's world and objects. Every bot in terrain
// mode logs a `Terrain: bot N:` line (why and since when, the acks, the data, held ticks) with the
// server's bytes for its join and per window step.
// Stage 8: the bots are net::Bot (shared with vortex_bot, which runs one bot per process); a broken-chunk bot
// stands until its chunk is repaired, then plays, and every bot's verdict is net::JudgeBot's. --timeline FILE
// writes `ops <last opSeq> <steady-clock ns> <clients joining>` after every pass that made events or changed the
// joining count (vortex_bot --timeline reads it: event latency on one host). --broken-chunk-candidate logs `Broken
// chunk candidate: X,Y,Z` (a pristine server-Dense chunk 3 m under the ground near the spawn) for vortex_bot
// --broken-chunk. The server's hashes are cached per chunk revision and warmed before anyone joins (a leave costs
// lookups); join, first-window and leave ticks are timed apart (`Ticks: tick N (...) took X ms`).
// A server that fails (networking.md: a broken server world ends the session) stops at once and
// reports. Exit code 0 when every bot's hash equals the server's, every entity check agrees and
// nothing failed; 1 otherwise; 2 on a bad command line, session file or port.

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <fstream>
#include <functional>
#include <future>
#include <limits>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#if defined(__linux__)
#include <sys/prctl.h>
#include <unistd.h>
#endif

import vortex.core;
import vortex.voxel;
import vortex.scene;
import vortex.physics;
import vortex.sim;
import vortex.net;
import vortex.https;

using namespace vortex;

namespace {
    /// Ctrl-C / SIGTERM: the server stops, reports and exits; a second one kills it (the handler
    /// puts the default back).
    std::atomic<bool> g_Stop{false};
    void OnSignal(int signal) {
        g_Stop = true;
        std::signal(signal, SIG_DFL);
    }

    /// A random rendezvous room code (std::random_device: the kernel's generator on Linux).
    net::RoomCode NewRoomCode() {
        std::random_device device;
        net::RoomCode t{};
        for (size_t i = 0; i < t.size(); i += 4) {
            const uint32_t v = device();
            for (size_t k = 0; k < 4 && i + k < t.size(); ++k) t[i + k] = static_cast<uint8_t>(v >> (8 * k));
        }
        return t;
    }

    bool IsLoopback(const std::string& address) { return address.rfind("127.", 0) == 0; }

    /// An in-process bot (stage 8: the bot itself is net::Bot, shared with vortex_bot): its transport
    /// chain and when it joined.
    struct BotClient {
        std::unique_ptr<net::LoopbackTransport> loop;
        std::unique_ptr<net::EnetTransport> udp;   ///< --enet: the bot's own UDP socket
        std::unique_ptr<net::ImpairedTransport> link;
        std::unique_ptr<net::Bot> bot;
        net::BotSettings settings;
        bool connected = false;
        uint32_t joinStep = 0;
        /// Its join: connected .. its join data in (ClientStats::joinDataTicks: the baseline ended, no
        /// chunk of its window waiting for the server; 0: not yet).
        uint32_t connectTick = 0, syncTick = 0;
    };

    /// The 99th percentile (nearest rank) of `v`; 0 when empty.
    uint32_t P99(const std::vector<uint32_t>& v) {
        std::vector<double> d(v.begin(), v.end());
        return static_cast<uint32_t>(net::PercentilesOf(std::move(d)).p99);
    }

    double Number(const CommandLine& args, const char* name, double fallback) {
        const std::optional<std::string> v = args.Get(name);
        return v ? std::atof(v->c_str()) : fallback;
    }

    /// After a hash difference: the chunks of `box` that differ between the server and the bot's world (the first 8).
    void LogDifferingChunks(const net::Server& server, const net::SyncBox& box, const voxel::World& world, size_t bot) {
        uint32_t differ = 0;
        std::string list;
        for (int z = box.min.z; z < box.Max().z; ++z)
            for (int y = box.min.y; y < box.Max().y; ++y)
                for (int x = box.min.x; x < box.Max().x; ++x) {
                    const glm::ivec3 c(x, y, z);
                    uint64_t mine = voxel::kAirChunkHash;
                    const bool loaded = voxel::ChunkHashAt(world, c, mine);
                    const voxel::WorldHashResult of = server.Hash(net::SyncBox{c, glm::ivec3(1)});
                    voxel::WorldHashResult own;
                    if (mine != voxel::kAirChunkHash) own.hash += voxel::WorldHashTerm(c, mine);
                    if (loaded && of.Complete() && own.hash == of.hash) continue;
                    if (++differ <= 8) list += std::format(" ({}, {}, {}){}", x, y, z, loaded ? "" : " not loaded");
                }
        Log::Info("Client {}: {} chunk(s) differ from the server's:{}", bot, differ, list);
    }

    /// [mech-1] Every server mechanism has a copy on the bot with the same newest segment and position now.
    bool MechanismsAgree(net::Server& server, const net::Bot& bot) {
        const sim::Simulation* b = bot.GetSimulation();
        if (!b) return false;
        const uint32_t t = server.TickNumber();
        // The mechanisms of the bot's own sim zone (the village's doors live in the spawn zone of a world server).
        for (const auto [e, m, id] : server.SimulationOf(bot.GetClient().Slot()).Scene().Registry().view<const scene::Mechanism, const scene::NetId>().each()) {
            const scene::Entity copy = bot.GetClient().CopyOf(id.value);
            const scene::Mechanism* c = copy != scene::kNoEntity ? b->Scene().TryGet<scene::Mechanism>(copy) : nullptr;
            if (!c || c->track.count == 0 || m.track.count == 0) return false;
            if (!(c->track.Newest() == m.track.Newest()) || sim::PositionAt(*c, t) != sim::PositionAt(m, t)) return false;
        }
        return true;
    }

    /// A mechanism on its way (a swinging blade) counts as at rest, and a client draws it some ticks before the server: its
    /// pose is no measure of the copy. MechanismsAgree compares its track at one tick; here it takes the server's pose.
    std::vector<net::EntityInfo> PosedAtOneTick(net::Server& server, uint8_t slot, std::vector<net::EntityInfo> copies) {
        const uint32_t t = server.TickNumber();
        const std::vector<net::EntityInfo> entities = server.Entities(slot);
        for (const auto [e, m, id] : server.SimulationOf(slot).Scene().Registry().view<const scene::Mechanism, const scene::NetId>().each()) {
            const uint32_t netId = id.value;
            const auto same = [netId](const net::EntityInfo& x) { return x.netId == netId; };
            const auto s = std::find_if(entities.begin(), entities.end(), same);
            const auto c = std::find_if(copies.begin(), copies.end(), same);
            if (s == entities.end() || c == copies.end() || (sim::PositionAt(m, t) == sim::PositionAt(m, t - 30) && sim::PositionAt(m, t) == sim::PositionAt(m, t + 30))) continue;
            c->position = s->position;
            c->rotation = s->rotation;
        }
        return copies;
    }

    /// [pz-2] The bot's sim zone holds the site `key`, and each device of the zone has a copy with the same look, inputs and motion.
    bool PuzzlesAgree(net::Server& server, const net::Bot& bot, uint32_t key) {
        if (!bot.GetSimulation() || !server.PuzzleHeldFor(bot.GetClient().Slot(), key) || !MechanismsAgree(server, bot)) return false;
        for (const auto [e, m, id] : server.SimulationOf(bot.GetClient().Slot()).Scene().Registry().view<const scene::Mechanism, const scene::NetId>().each()) {
            const scene::Mechanism* c = bot.GetSimulation()->Scene().TryGet<scene::Mechanism>(bot.GetClient().CopyOf(id.value));
            if (!c || !(c->desc == m.desc) || c->inputCount != m.inputCount) return false;
            for (uint8_t i = 0; i < m.inputCount; ++i)
                if (m.inputNetIds[i] == 0 || c->inputs[i] != bot.GetClient().CopyOf(m.inputNetIds[i])) return false;
        }
        return true;
    }

    /// [mech-1] Every held server body is held on the bot by the same holder with the same relYaw, and nothing else is.
    bool HoldsAgree(net::Server& server, const net::Bot& bot) {
        const sim::Simulation* b = bot.GetSimulation();
        if (!b) return false;
        size_t held = 0;
        for (const auto [e, h, id] : server.Simulation().Scene().Registry().view<const scene::Held, const scene::NetId>().each()) {
            ++held;
            const scene::Entity copy = bot.GetClient().CopyOf(id.value);
            const scene::Held* c = copy != scene::kNoEntity ? b->Scene().TryGet<scene::Held>(copy) : nullptr;
            if (!c || c->holder != h.holder || c->relYaw != h.relYaw) return false;
        }
        return b->Scene().Registry().view<const scene::Held>().size() == held;
    }
}

namespace {
    struct SiegeResult {
        std::string route;
        bool reached = false;
        double seconds = 0.0;
        uint32_t deaths = 0;
    };
    std::vector<SiegeResult> g_SiegeResults;
    std::vector<vortex::sim::TeamId> g_SiegeWins;
    std::vector<vortex::sim::RoundEnd> g_SiegeEnds;

    /// --siege-sim's specs: SPEC split at '|' (empty parts dropped).
    std::vector<std::string> SplitSpecs(const std::string& all) {
        std::vector<std::string> out;
        size_t at = 0;
        while (at <= all.size()) {
            const size_t end = std::min(all.find('|', at), all.size());
            if (end > at) out.push_back(all.substr(at, end - at));
            at = end + 1;
        }
        return out;
    }
}

int RunServer(int argc, char** argv, uint32_t run) {
    const CommandLine args(argc, argv);
    // --version (WP1): which build this is, before anything else starts (tools/install-live.sh never runs it).
    if (args.Has("--version")) {
        std::printf("vortex_server %s\n", DescribeBuild().c_str());
        return 0;
    }
    if (run == 0) {
        Log::Init();
        Log::Info("Build: {}", DescribeBuild());
    }
    // rendezvous.md [nat-R0]: --nat-probe, and --punch-test --room HEX (the pair test's server side);
    // no session is loaded for either.
    if (net::WantsNatTool(argc, argv)) return net::RunNatTool(argc, argv, net::PunchRole::Server);
    const std::optional<std::string> sessionPath = args.Get("--session");
    if (!sessionPath) {
        std::fprintf(stderr, "usage: vortex_server --nat-probe | --punch-test --room HEX [--stun HOST:PORT] [--candidates KINDS] [--public A.B.C.D:PORT]\n");
        std::fprintf(stderr, "usage: vortex_server --session <file> [--listen [PORT]] [--bind ADDR] [--seconds S] [--exit-when-empty] "
                             "[--room HEX | --new-room] [--ticks N] [--drill N] [--clients N] [--enet] [--join-step K] [--loss P] "
                             "[--delay-ms D] [--jitter-ms J] "
                             "[--boss-party SECONDS] [--outage-ms A,B] [--threads T] [--stand] [--no-jumps] [--bot-casts N] [--bot-crates N] [--bot-use P] [--bot-through] [--bot-hold P] [--bot-puzzle NAME|world|all] [--bot-quests] [--bot-gang] [--quests FILE] [--realtime] "
                             "[--hash-out <file>] [--drill-after N] [--drill-delay S] [--drill-sites K] [--drill-every T] "
                             "[--client-window N] [--walk-across] [--precasts N] [--memory] [--max-join-p99-ticks N] "
                             "[--bot-broken-chunk N[:X,Y,Z]] [--bot-broken-generator N] [--timeline FILE] [--broken-chunk-candidate] [--terrain-bulk-ceiling KIB] [--bulk-window-floor KIB] [--pacer-delivery-interval S] "
                             "[--rendezvous [URL]] [--stun HOST:PORT] [--candidates KINDS] [--public A.B.C.D:PORT]\n");
        std::fprintf(stderr, "usage: vortex_server --session <file> [--land DIR] --access-check\n");
        return 2;
    }
    net::SessionConfig session;
    std::string error;
    // --land DIR: the world map's folder instead of the session file's land_map (relative to the working folder).
    if (!net::LoadSessionFile(*sessionPath, session, error, args.GetString("--land", ""))) {
        Log::Error("{}", error);
        return 2;
    }
    // --access-check (mechanisms.md "The access check"): every usable mechanism on the session's map: the castle as an open
    // place and in its event, then every building door and village gate. Exit 3 unless each is reached and used with no fault.
    if (args.Has("--access-check")) {
        if (!session.region.land) {
            Log::Error("--access-check needs a session on the land (world.session)");
            return 2;
        }
        voxel::MaterialLibrary scratch;
        const voxel::LandGeneratorSettings land = sim::RegionLandSettings(session.region, *session.region.land, voxel::RegisterDefaultWorldMaterials(scratch));
        // The 3 checks build their own worlds: they run side by side, and report in this order.
        auto open = std::async(std::launch::async, [&] { return sim::CheckCastleAccess(session.region.land, land, false); });
        auto event = std::async(std::launch::async, [&] { return sim::CheckCastleAccess(session.region.land, land, true); });
        const std::optional<sim::AccessReport> doors = sim::CheckLandDoorAccess(session.region.land, land);
        bool proven = true;
        for (auto* castle : {&open, &event}) {
            const std::optional<sim::AccessReport> report = castle->get();
            if (!report) {
                Log::Error("Access: no castle on this map");
                return 3;
            }
            for (const std::string& line : sim::AccessLines(castle == &event ? "castle, event" : "castle, open", *report)) Log::Info("{}", line);
            proven = proven && report->Proven();
        }
        if (!doors) return 3;
        for (const std::string& line : sim::AccessLines("doors", *doors)) Log::Info("{}", line);
        return proven && doors->Proven() ? 0 : 3;
    }
    // [world-1] No token: a run that still gives one is told so instead of running open by surprise.
    if (args.Has("--token") || args.Has("--new-token")) {
        Log::Error("--token and --new-token are retired (open-world.md \"No token\"): anyone who reaches the port can join");
        return 2;
    }
    // The rendezvous room code (rendezvous.md): --room HEX, or --new-room makes one (printed at start).
    std::optional<net::RoomCode> room;
    if (const std::optional<std::string> hex = args.Get("--room")) {
        net::RoomCode code{};
        if (!net::ParseRoomCode(*hex, code)) {
            Log::Error("--room expects 32 hex digits: '{}'", *hex);
            return 2;
        }
        room = code;
    } else if (args.Has("--new-room")) {
        room = NewRoomCode();
        Log::Info("Server: new room code {} (players: --join {})", net::FormatRoomCode(*room), net::FormatRoomCode(*room));
    }

    // --listen [PORT]: a UDP port for clients from elsewhere (stage 5); --enet: the bots use UDP too.
    const bool listen = args.Has("--listen");
    uint16_t port = net::kDefaultPort;
    if (const std::optional<std::string> p = args.Get("--listen")) {
        std::string host;
        if (!net::ParseEndpoint("x:" + *p, net::kDefaultPort, host, port)) {
            Log::Error("--listen expects a UDP port (1-65535): '{}'", *p);
            return 2;
        }
    }
    // --rendezvous [URL] (rendezvous.md [nat-R1]): the room on the Worker; needs --listen and a room code.
    const bool rendezvous = args.Has("--rendezvous");
    std::string rendezvousUrl;
    net::NatFlags natFlags;
    if (rendezvous) {
        if (!listen) {
            Log::Error("--rendezvous needs --listen PORT");
            return 2;
        }
        if (!room) {
            Log::Error("--rendezvous needs --room HEX or --new-room");
            return 2;
        }
        std::string why;
        if (const std::optional<std::string> url = args.Get("--rendezvous")) {
            rendezvousUrl = *url;
        } else if (const std::optional<std::string> fromFile = net::ReadRendezvousUrlFile(Paths::ExecutableDir(), why)) {
            rendezvousUrl = *fromFile;
        } else {
            Log::Error("--rendezvous: no URL given and {}", why);
            return 2;
        }
        if (!net::ValidRendezvousUrl(rendezvousUrl)) {
            Log::Error("--rendezvous expects https://... or http://127.0.0.1:PORT: '{}'", rendezvousUrl);
            return 2;
        }
        if (!net::ParseNatFlags(argc, argv, net::PunchRole::Server, natFlags, why)) {
            Log::Error("{}", why);
            return 2;
        }
    }
    const bool enet = listen || args.Has("--enet");
    const double seconds = Number(args, "--seconds", 0.0);
    const bool exitWhenEmpty = args.Has("--exit-when-empty");

    const uint32_t drillSteps = static_cast<uint32_t>(Number(args, "--drill", 0));
    // A drill that waits for N clients (a listening server beside a session) instead of starting at once.
    const uint32_t drillAfter = static_cast<uint32_t>(Number(args, "--drill-after", 0));
    const double drillDelay = Number(args, "--drill-delay", 0.0);
    const uint32_t drillSites = static_cast<uint32_t>(Number(args, "--drill-sites", 0));
    // The siege simulation (castle-siege.md "The tool"): --siege-sim SPEC names the sides, for example att:R1,R2;def:1. Each
    // attacker is a route bot on team 2, each defender a defend bot on team 1 at the plan's defence points in turn. A def
    // part is a comma list of counts and point names (sanctum, g3, g2, t2, barbican, postern; leave: a defender that leaves
    // the dome at Live, for Forfeit); a part round:S sets the round's seconds. SPEC may hold several specs split by '|':
    // run K plays spec K modulo their count (the matrix of castle-siege.md "The tuning loop").
    struct SiegeBot {
        int32_t route = -1, defence = -1;
        sim::TeamId team = sim::kNoTeam;
        glm::vec2 spawn{std::numeric_limits<float>::quiet_NaN()};
        bool leave = false;
    };
    std::vector<SiegeBot> siegeBots;
    std::vector<std::string> siegeRouteNames;
    uint32_t siegeRoundSeconds = 0;
    const std::vector<std::string> siegeSpecs = SplitSpecs(args.GetString("--siege-sim", ""));
    const std::string siegeSpec = siegeSpecs.empty() ? std::string() : siegeSpecs[run % siegeSpecs.size()];
    if (!siegeSpec.empty()) {
        if (!session.region.land || session.fight.mode != sim::GameMode::Siege) {
            Log::Error("--siege-sim needs a siege session on the land (hollowkeep.session)");
            return 2;
        }
        voxel::MaterialLibrary scratch;
        const voxel::FortPlan plan = voxel::PlanFort(
            *session.region.land, sim::RegionLandSettings(session.region, *session.region.land, voxel::RegisterDefaultWorldMaterials(scratch)));
        const std::vector<net::SiegeRoute> routes = net::MakeSiegeRoutes(plan);
        for (const net::SiegeRoute& r : routes) siegeRouteNames.push_back(r.name);
        // Defence points in the order a few defenders hold them: the sanctum first, then the gates.
        const std::vector<std::string> defenceOrder = {"the sanctum", "G3's murder room", "G2's winch room", "the north walk at T2",
                                                       "the barbican's walk", "the postern"};
        const std::vector<std::string> defenceKeys = {"sanctum", "g3", "g2", "t2", "barbican", "postern"};
        std::vector<std::pair<std::string, bool>> defenders;   // the point's name, a leaver
        size_t at = 0;
        while (at <= siegeSpec.size()) {
            const size_t end = std::min(siegeSpec.find(';', at), siegeSpec.size());
            const std::string part = siegeSpec.substr(at, end - at);
            at = end + 1;
            if (part.rfind("att:", 0) == 0) {
                size_t p = 4;
                while (p <= part.size()) {
                    const size_t q = std::min(part.find(',', p), part.size());
                    const std::string name = part.substr(p, q - p);
                    p = q + 1;
                    const auto it = std::find(siegeRouteNames.begin(), siegeRouteNames.end(), name);
                    if (it == siegeRouteNames.end()) {
                        Log::Error("--siege-sim: no route '{}' in this castle", name);
                        return 2;
                    }
                    const net::SiegeRoute& route = routes[static_cast<size_t>(it - siegeRouteNames.begin())];
                    siegeBots.push_back({static_cast<int32_t>(it - siegeRouteNames.begin()), -1, sim::kSiegeAttackers, {route.start.x, route.start.z}});
                }
            } else if (part.rfind("def:", 0) == 0) {
                size_t p = 4;
                while (p <= part.size()) {
                    const size_t q = std::min(part.find(',', p), part.size());
                    const std::string token = part.substr(p, q - p);
                    p = q + 1;
                    const auto key = std::find(defenceKeys.begin(), defenceKeys.end(), token);
                    if (key != defenceKeys.end()) {
                        defenders.push_back({defenceOrder[size_t(key - defenceKeys.begin())], false});
                    } else if (token == "leave") {
                        defenders.push_back({defenceOrder[defenders.size() % defenceOrder.size()], true});
                    } else if (!token.empty() && std::all_of(token.begin(), token.end(), [](char c) { return c >= '0' && c <= '9'; })) {
                        for (int n = std::atoi(token.c_str()); n > 0; --n) defenders.push_back({defenceOrder[defenders.size() % defenceOrder.size()], false});
                    } else {
                        Log::Error("--siege-sim: '{}' is no defender count or point (sanctum, g3, g2, t2, barbican, postern, leave)", token);
                        return 2;
                    }
                }
            } else if (part.rfind("round:", 0) == 0) {
                siegeRoundSeconds = static_cast<uint32_t>(std::atoi(part.c_str() + 6));
                if (siegeRoundSeconds == 0 || siegeRoundSeconds > 3600) {
                    Log::Error("--siege-sim: round:S expects 1..3600");
                    return 2;
                }
            } else if (!part.empty()) {
                Log::Error("--siege-sim: '{}' is neither att:ROUTES, def:N nor round:S", part);
                return 2;
            }
        }
        for (const auto& [want, leave] : defenders) {
            int32_t index = -1;
            for (size_t k = 0; k < plan.defences.size(); ++k)
                if (want == plan.defences[k].name) index = static_cast<int32_t>(k);
            siegeBots.push_back({-1, index, sim::kSiegeDefenders, glm::vec2(std::numeric_limits<float>::quiet_NaN()), leave});
        }
        std::string sides;
        for (const SiegeBot& b : siegeBots)
            sides += b.route >= 0 ? std::format(" att {}", siegeRouteNames[static_cast<size_t>(b.route)])
                     : b.leave    ? std::string(" def leave")
                                  : std::format(" def {}", b.defence >= 0 ? plan.defences[size_t(b.defence)].name : std::string("?"));
        Log::Info("SiegeSim: run {} seed {}: sides{}{}", run, static_cast<uint64_t>(Number(args, "--seed", 1)) + run, sides,
                  siegeRoundSeconds != 0 ? std::format(" round {} s", siegeRoundSeconds) : std::string());
    }
    const bool siegeOpposed = std::any_of(siegeBots.begin(), siegeBots.end(), [](const SiegeBot& b) { return b.defence >= 0; });
    const uint32_t clientCount = !siegeBots.empty() ? static_cast<uint32_t>(siegeBots.size())
                                                    : static_cast<uint32_t>(Number(args, "--clients", drillSteps > 0 && !listen ? 2 : 0));
    const uint32_t joinStep = static_cast<uint32_t>(Number(args, "--join-step", drillSteps / 2));
    const uint32_t stepTicks = std::max<uint32_t>(1, static_cast<uint32_t>(Number(args, "--drill-every", 6)));
    // A listening server without a drill or bots runs until --seconds, --exit-when-empty or Ctrl-C.
    const bool openEnded = listen && (drillSteps == 0 || drillAfter > 0) && clientCount == 0 && !args.Has("--ticks");
    // A siege sim on the event (castle-siege.md "The event"): the claim, Muster (45 s), the round and its end.
    const uint32_t siegeTicks = session.fight.castleEvent
                                    ? 6000 + (siegeRoundSeconds != 0 ? siegeRoundSeconds * 60 : session.fight.roundTicks) + session.fight.endTicks
                                    : 30000;
    const uint32_t ticks = static_cast<uint32_t>(Number(args, "--ticks", drillSteps > 0 ? drillSteps * stepTicks : !siegeBots.empty() ? siegeTicks : 120));
    const unsigned threads = static_cast<unsigned>(Number(args, "--threads", 0));
    const bool realtime = enet || args.Has("--realtime");
    // [pz-2] --bot-puzzle: the puzzles in turn; only bot 0 plays.
    std::vector<std::string> puzzleNames;
    bool worldPuzzles = false;   // [pz-5] the puzzles of the land's structures too
    if (const std::string name = args.GetString("--bot-puzzle", ""); !name.empty()) {
        for (const std::string_view n : sim::PuzzleTemplateNames())
            if (name == "all" || name == n) puzzleNames.emplace_back(n);
        worldPuzzles = name == "all" || name == "world";
        if ((puzzleNames.empty() && !worldPuzzles) || clientCount == 0) {
            Log::Error("--bot-puzzle expects a puzzle template, world or all, and --clients 1 or more");
            return 2;
        }
    }
    const bool botQuests = args.Has("--bot-quests");   // [pz-3]
    if (botQuests && clientCount == 0) {
        Log::Error("--bot-quests needs --clients 1 or more");
        return 2;
    }
    const uint32_t bossSeconds = static_cast<uint32_t>(Number(args, "--boss-party", 0));
    if (bossSeconds > 0 && (clientCount == 0 || !session.boss)) {
        Log::Error("--boss-party needs --clients 1 or more and a session with boss = 1");
        return 2;
    }
    const bool botGang = args.Has("--bot-gang");   // [foe-7]
    if (botGang && clientCount == 0) {
        Log::Error("--bot-gang needs --clients 1 or more");
        return 2;
    }
    const bool stand = args.Has("--stand") || !puzzleNames.empty() || worldPuzzles || botQuests || bossSeconds > 0;
    net::PilotSettings pilotSettings;
    pilotSettings.jumps = !args.Has("--no-jumps");
    pilotSettings.castEveryTicks = static_cast<uint32_t>(Number(args, "--bot-casts", 0));
    pilotSettings.casts = pilotSettings.castEveryTicks > 0;
    pilotSettings.crateEveryTicks = static_cast<uint32_t>(Number(args, "--bot-crates", 0));
    // [mech-1] --bot-use P: a use at the yard's door, then its lever, every P ticks; --bot-hold P: a crate carried.
    pilotSettings.useEveryTicks = static_cast<uint32_t>(Number(args, "--bot-use", 0));
    pilotSettings.holdEveryTicks = static_cast<uint32_t>(Number(args, "--bot-hold", 0));
    pilotSettings.throughDoors = args.Has("--bot-through");   // after a use at a door: walk through it (the village gates)
    // [wp-7] --fight: every in-process bot fights (fight.md "Bots"); --until-round-end: the run lasts until the round
    // ends (a winner or a draw), --ticks stays the cap; --require-winner: a draw fails the run.
    pilotSettings.fight = args.Has("--fight");
    const bool untilRoundEnd = args.Has("--until-round-end") || siegeOpposed;
    const bool requireWinner = args.Has("--require-winner");
    // [castle-6] --event-drill [WAIT]: Hollowkeep's event on a castle session (event = castle) moved on by teleports, for a
    // headless check: WAIT ticks after the second player joins, slot 0 stands in the hall and claims; 600 ticks into Live
    // it walks out of the curtain (it escapes) and slot 1 stands in the sanctum (it holds). The other players stay where
    // they stood up (attacker points). Log lines: `Event drill: ...`.
    const bool eventDrill = args.Has("--event-drill");
    const uint32_t eventDrillWait = static_cast<uint32_t>(Number(args, "--event-drill", 600));
    const uint32_t roundSeconds = static_cast<uint32_t>(Number(args, "--round-seconds", 0));
    if (roundSeconds > 3600) {
        Log::Error("--round-seconds expects 1..3600");
        return 2;
    }
    // Stage 7a M-b: the bots' window, the walk across the region, casts before anyone joins.
    const int32_t clientWindow = static_cast<int32_t>(Number(args, "--client-window", 0));
    if (clientWindow < 0 || clientWindow > net::kMaxClientWindowChunks) {
        Log::Error("--client-window expects 0..{} chunks", net::kMaxClientWindowChunks);
        return 2;
    }
    const bool walkAcross = args.Has("--walk-across");
    // [world-2b2] --walk-apart M: bot 0 walks M metres out (--walk-angle), bot 1 the other way, casting as they go; the
    // others stay at the spawn. Every bot comes back.
    const float walkApart = static_cast<float>(Number(args, "--walk-apart", 0));
    // [world-2b2] --split-dungeon M: the first half of the bots fight in the goblin dungeon and come back to the village,
    // the others walk M metres out (--walk-angle), cast there and come back; the run lasts until all are back.
    const float splitDungeon = static_cast<float>(Number(args, "--split-dungeon", 0));
    // [castle-8] --castle-drill: the walk into Hollowkeep's event and out again (below); --castle-reset-seconds S: the
    // warning before the reset (ServerSettings::castleResetTicks).
    const bool castleDrill = args.Has("--castle-drill");
    const uint32_t castleResetSeconds = static_cast<uint32_t>(Number(args, "--castle-reset-seconds", 60));
    std::optional<glm::vec2> spawnAt;
    if (const std::optional<std::string> at = args.Get("--spawn-at")) {
        glm::vec2 v{};
        if (std::sscanf(at->c_str(), "%f,%f", &v.x, &v.y) != 2) {
            Log::Error("--spawn-at needs X,Z in metres");
            return 2;
        }
        spawnAt = v;
    }
    const uint32_t precasts = static_cast<uint32_t>(Number(args, "--precasts", 0));
    const bool memory = args.Has("--memory");
    // Review of stage 7a: an exit rule on the event latency during joins (networking.md "Testing":
    // p99 under 250 ms = 15 ticks while a client joins); 0 = logged only.
    const uint32_t maxJoinP99 = static_cast<uint32_t>(Number(args, "--max-join-p99-ticks", 0));

    net::Impairment impairment;
    impairment.loss = Number(args, "--loss", 0.0);
    impairment.delaySeconds = Number(args, "--delay-ms", 0.0) / 1000.0;
    impairment.jitterSeconds = Number(args, "--jitter-ms", 0.0) / 1000.0;
    impairment.duplicate = impairment.loss > 0.0 ? 0.01 : 0.0;
    impairment.reorder = impairment.loss > 0.0 ? 0.02 : 0.0;
    // Over UDP the loss is real: each socket drops that fraction of the datagrams it receives and
    // ENet resends; the emulation above ENet keeps the delay, jitter, duplicates and reordering.
    const double udpLoss = enet ? impairment.loss : 0.0;
    if (enet) impairment.loss = 0.0;
    if (const std::optional<std::string> outage = args.Get("--outage-ms")) {
        double a = 0.0, b = 0.0;
        if (std::sscanf(outage->c_str(), "%lf,%lf", &a, &b) == 2 && b > a) impairment.outages.push_back({a / 1000.0, b / 1000.0});
    }

    // The clock every transport reads: simulated time, one tick per step (loopback), or the wall clock
    // (--realtime, and always over UDP: ENet's resend timers are real time).
    double clock = 0.0;
    const auto wallStart = std::chrono::steady_clock::now();
    auto wallNow = [wallStart] { return std::chrono::duration<double>(std::chrono::steady_clock::now() - wallStart).count(); };
    auto now = [&clock, enet, wallNow] { return enet ? wallNow() : clock; };

    net::LoopbackTransport serverLoop;
    std::unique_ptr<net::EnetTransport> serverUdp;
    std::string bind;
    if (enet) {
        net::EnetSettings es;
        es.maxPeers = std::max<uint32_t>(session.maxClients + 8, clientCount + 8);   // room for peers that are refused
        es.receiveLoss = udpLoss;
        es.lossSeed = 0x5e7e7u;
        bind = listen ? args.GetString("--bind", "0.0.0.0") : std::string("127.0.0.1");
        std::string why;
        serverUdp = net::EnetTransport::Listen(bind, listen ? port : 0, es, &why);
        if (!serverUdp) {
            Log::Error("Server: {}", why);
            return 2;
        }
        port = serverUdp->Port();
        Log::Info("Server: listening on UDP {}:{} (ENet){}", bind, port, udpLoss > 0.0 ? std::format(", dropping {:.1f} % of what it receives", udpLoss * 100.0) : "");
        if (listen && !IsLoopback(bind))
            Log::Info("Server: anyone who can reach UDP {}:{} can join (no token; at most {} players)",
                      bind == "0.0.0.0" ? std::string("every interface") : bind, port, session.maxClients);
    }
    net::ITransport& serverBase = enet ? static_cast<net::ITransport&>(*serverUdp) : static_cast<net::ITransport&>(serverLoop);
    net::ImpairedTransport serverLink(serverBase, impairment, 0x5e7e7u, now);
    net::ServerSettings settings;
    settings.questFile = args.GetString("--quests", "");   // [pz-3]
    // [world-5] --idle-regen-seconds S: the idle time of the idle regeneration (open-world.md "Idle regeneration"; 0 off).
    if (args.Has("--idle-regen-seconds")) session.idleRegenTicks = static_cast<uint32_t>(Number(args, "--idle-regen-seconds", 0)) * 60;
    if (session.idleRegenTicks != 0 && session.zoneWindowChunks == 0) {
        Log::Error("--idle-regen-seconds needs a session with zone_window");
        return 2;
    }
    settings.session = session;
    for (size_t i = 0; i < siegeBots.size(); ++i) {
        settings.slotTeams.push_back(siegeBots[i].team);
        settings.slotSpawns.push_back(siegeBots[i].spawn);
    }
    if (spawnAt) settings.slotSpawns.resize(256, *spawnAt);   // --spawn-at: every other slot joins there
    // [wp-7] In-process bots drain after the round (the hashes are compared then): the session is not ended under them.
    if (untilRoundEnd) settings.session.fight.endSession = false;
    if (roundSeconds > 0) settings.session.fight.roundTicks = roundSeconds * 60;
    if (siegeRoundSeconds > 0) settings.session.fight.roundTicks = siegeRoundSeconds * 60;
    if (roundSeconds > 0) settings.castleRoundTicks = roundSeconds * 60;   // [castle-8] the event's round on a world server
    settings.castleResetTicks = std::max<uint32_t>(castleResetSeconds, 1) * 60;
    settings.simulation.jobThreads = threads;
    // The drill report reads every drill cast (review of stage 8: players' casts and the precasts share the
    // record; a limit of the drill's steps alone dropped the oldest drill casts in a 10-minute soak and the
    // report counted the wrong steps). Records are about 100 bytes.
    if (drillSteps > 0) settings.castRecordLimit = std::max<uint32_t>(settings.castRecordLimit, drillSteps + precasts + 65536u);
    // --terrain-bulk-ceiling KIB (stage 8, O2): the bulk window's ceiling for a peer in server terrain mode.
    if (const std::optional<std::string> kib = args.Get("--terrain-bulk-ceiling"))
        settings.terrainBulkCeilingBytes = static_cast<size_t>(std::max(0.0, std::atof(kib->c_str())) * 1024.0);
    // --bulk-window-floor KIB (stage 8, a measurement knob): the bulk window never goes under this (the ceiling is
    // raised to it): with the floor at the ceiling the window is fixed, which tells the pacer's share of a slow
    // join from the link's (networking.md "Stage 8 as built", O2 / O5).
    // --pacer-delivery-interval S (stage 8, a measurement knob): BulkPacerSettings::deliveryInterval; 0 = the 7a
    // pacer (its window sized by the smoothed drain rate alone).
    if (const std::optional<std::string> sec = args.Get("--pacer-delivery-interval")) {
        const double v = std::atof(sec->c_str());
        settings.bulkPacer.deliveryInterval = v > 0.0 ? v : 1.0e12;
    }
    if (const std::optional<std::string> kib = args.Get("--bulk-window-floor")) {
        settings.bulkPacer.floorBytes = std::max<size_t>(1200, static_cast<size_t>(std::max(0.0, std::atof(kib->c_str())) * 1024.0));
        settings.bulkPacer.ceilingBytes = std::max(settings.bulkPacer.ceilingBytes, settings.bulkPacer.floorBytes);
    }
    net::Server server(settings, serverLink);
    if (!server.Start()) return 1;
    // --walk-probe AX,AY,AZ,BX,BY,BZ: the siege bots' walk (sim::FindWalkPath) on the server's world, logged (a check of the
    // layout by hand: where a walk from A towards B ends).
    if (const std::optional<std::string> probe = args.Get("--walk-probe")) {
        float v[6] = {};
        if (std::sscanf(probe->c_str(), "%f,%f,%f,%f,%f,%f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
            const sim::Simulation& sim = server.Simulation();
            sim::WalkPathSettings ws;
            ws.maxNodes = 400000;
            const sim::WalkPath w = sim::FindWalkPath(sim.World(), *sim.World().Materials(), {v[0], v[1], v[2]}, {v[3], v[4], v[5]}, ws);
            Log::Info("Walk probe: {} after {} places, {:.1f} m; nearest ({:.1f}, {:.1f}, {:.1f})", w.found ? "found" : "none", w.expanded, w.length,
                      w.nearest.x, w.nearest.y, w.nearest.z);
            // The voxels on the line from the nearest place to the goal, every 0.25 m: runs of ids from 0.5 m under the feet.
            const voxel::World& vw = sim.World();
            const glm::vec3 g(v[3], v[4], v[5]);
            for (float t = 0.0f; t <= 1.0f; t += 0.25f / std::max(0.25f, glm::length(g - w.nearest))) {
                const glm::vec3 q = w.nearest + (g - w.nearest) * t;
                const glm::ivec3 base = vw.WorldToVoxel(glm::dvec3(q.x, w.nearest.y - 0.5, q.z));
                std::string runs;
                uint8_t last = 255;
                for (int y = 0; y < 24; ++y) {
                    const uint8_t id = vw.GetVoxel(base + glm::ivec3(0, y, 0));
                    if (id != last) runs += std::format(" {}:{}/{}", y, id, vw.Materials()->Get(voxel::kWorldPalette, id).flags);
                    last = id;
                }
                Log::Info("Walk probe: column ({:.2f}, {:.2f}) from {:.2f}:{}", q.x, q.z, w.nearest.y - 0.5f, runs);
            }
            for (size_t i = 0; i < w.points.size(); i += 4)
                Log::Info("Walk probe: ({:.1f}, {:.2f}, {:.1f})", w.points[i].x, w.points[i].y, w.points[i].z);
        }
        return 0;
    }
    const double dt = static_cast<double>(server.Simulation().FixedTimeStep());

    std::vector<BotClient> bots(clientCount);
    for (uint32_t i = 0; i < clientCount; ++i) {
        BotClient& bot = bots[i];
        bot.loop = std::make_unique<net::LoopbackTransport>();
        net::BotSettings& bs = bot.settings;
        bs.id = i;
        bs.client.presentation = i == 0;   // the first client also makes particles and rubble, as a game would
        bs.client.windowChunks = clientWindow;
        // A land region: the bots share the server's baked map (one process; the same files bake to the same map
        // in every process, which vortex_bot and the game check by baking their own).
        if (const std::shared_ptr<const voxel::LandMap> land = session.region.land) bs.client.landMap = [land] { return land; };
        bs.pilot = pilotSettings;
        bs.party = args.Has("--bot-party");
        bs.walkAcross = i == 0 && walkAcross;
        bs.walkOut = static_cast<float>(Number(args, "--walk-out", 0));   // [world-2a] every bot
        bs.walkAngle = static_cast<float>(Number(args, "--walk-angle", 0));
        bs.dungeon = args.Has("--dungeon");   // [chr-3] every bot walks into the goblin dungeon and fights
        bs.dungeonPassive = args.Has("--dungeon-passive");   // [chr-4] ... and never casts: the goblins and the chief reach it
        bs.stand = stand;
        if (i < siegeBots.size()) {
            bs.siegeRoute = siegeBots[i].route;
            bs.siegeDefence = siegeBots[i].defence;
            bs.siegeLeave = siegeBots[i].leave;
            bs.seed = 0x5e9e000u + 977u * (static_cast<uint64_t>(Number(args, "--seed", 1)) + run) + i;
        }
        if (splitDungeon > 0.0f) {
            const bool fighter = i < (clientCount + 1) / 2;
            bs.dungeon = fighter;
            bs.dungeonBack = fighter;
            bs.walkOut = fighter ? 0.0f : splitDungeon;
            bs.walkCasts = !fighter;
        }
        if (walkApart > 0.0f) {
            bs.walkOut = i < 2 ? walkApart : 0.0f;
            bs.walkAngle += i == 1 ? 180.0f : 0.0f;
            bs.walkCasts = i < 2;
            bs.stand = stand || i >= 2;
        }
        // A moving window streams in play: two workers each unless --threads says otherwise.
        bs.jobThreads = threads > 0 ? std::max(1u, threads / 2) : clientWindow > 0 ? 2u : 1u;
        bs.chunkCapacity = session.chunkCapacity;
        bs.packHidden = session.packHidden;
        bot.joinStep = i == 0 ? 0 : joinStep;
    }
    // [castle-8] --castle-drill: every bot walks from the village to an attacker point of Hollowkeep (the event zone takes it
    // at the band); then the drill puts bot 0 in the hall (the claim), the bots fight through Muster and Live until the
    // round ends, the castle resets in place, and every bot walks back to the village.
    std::optional<sim::CastleEventPlan> castlePlan;
    std::vector<glm::vec2> castleWay;   // the drill's way from the village to the band
    if (castleDrill) {
        if (!session.castleEvent || !session.region.land) {
            Log::Error("--castle-drill needs a session with castle_event = 1 on the land (world.session)");
            return 2;
        }
        voxel::MaterialLibrary scratch;
        const voxel::LandMap& land = *session.region.land;
        castlePlan = sim::MakeCastleEventPlan(voxel::PlanFort(land, sim::RegionLandSettings(session.region, land, voxel::RegisterDefaultWorldMaterials(scratch))));
        // The way out of the village: a walk path (sim::FindWalkPath, 1 m cells) on the spawn zone's world from the middle
        // of the play bounds to a point 112 m from the dome's centre on the line to it (in the band), one waypoint each 8 m.
        std::vector<glm::vec2>& way = castleWay;
        {
            const sim::RegionDesc& r = server.Region();
            const float chunk = static_cast<float>(voxel::kChunkSize) * r.terrain.voxelSize;
            const glm::vec2 mid = 0.5f * glm::vec2(r.playMinChunk + r.playMaxChunk) * chunk;
            const glm::vec2 c = castlePlan->domeCentre;
            const glm::vec2 band = c + 112.0f * glm::normalize(mid - c);
            const voxel::World& w = server.Simulation().World();
            const auto ground = [&](glm::vec2 xz) {
                const voxel::WorldRayHit hit = w.Raycast(glm::dvec3(xz.x, 120.0, xz.y), glm::vec3(0.0f, -1.0f, 0.0f), 200.0f);
                return glm::vec3(xz.x, hit.hit ? static_cast<float>(hit.position.y) + 0.05f : 10.0f, xz.y);
            };
            sim::WalkPathSettings ws;
            ws.cell = 8;
            ws.maxNodes = 400000;
            ws.greed = 1.5f;
            ws.reach = 3.0f;
            const auto t0 = std::chrono::steady_clock::now();
            const sim::WalkPath path = sim::FindWalkPath(w, *w.Materials(), ground(mid), ground(band), ws);
            for (size_t k = 8; k < path.points.size(); k += 8) way.push_back({path.points[k].x, path.points[k].z});
            way.push_back(band);
            Log::Info("CastleDrill: the way from the village to the band: {} ({:.0f} m, {} waypoints, {} places, {:.0f} ms)",
                      path.found ? "found" : "NOT FOUND", path.length, way.size(), path.expanded,
                      std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1000.0);
        }
        for (uint32_t i = 0; i < clientCount && !castlePlan->attackers.empty(); ++i) {
            const glm::vec3 a = castlePlan->attackers[i % castlePlan->attackers.size()];
            bots[i].settings.pilot.waypoints = way;
            bots[i].settings.pilot.waypoints.push_back({a.x, a.z});
            bots[i].settings.pilot.casts = false;
            bots[i].settings.pilot.stuckTicks = 900;
        }
        Log::Info("CastleDrill: {} bot(s) walk to the attacker points; the dome's centre ({:.1f}, {:.1f}), the hall ({:.1f}, {:.1f}, {:.1f})",
                  clientCount, castlePlan->domeCentre.x, castlePlan->domeCentre.y, 0.5f * (castlePlan->hall.min.x + castlePlan->hall.max.x),
                  castlePlan->hall.min.y, 0.5f * (castlePlan->hall.min.z + castlePlan->hall.max.z));
    }
    // --bot-broken-chunk N[:X,Y,Z] (stage 7b): one bot's generator makes one pristine chunk differently.
    glm::ivec3 brokenChunk{0};
    if (const std::optional<std::string> spec = args.Get("--bot-broken-chunk")) {
        int n = -1, x = 0, y = 0, z = 0;
        const int fields = std::sscanf(spec->c_str(), "%d:%d,%d,%d", &n, &x, &y, &z);
        if ((fields != 1 && fields != 4) || n < 0 || static_cast<uint32_t>(n) >= clientCount) {
            Log::Error("--bot-broken-chunk expects N or N:X,Y,Z with N a bot (0..{})", clientCount == 0 ? 0 : clientCount - 1);
            return 2;
        }
        if (fields == 4) {
            brokenChunk = glm::ivec3(x, y, z);
            std::string why;
            if (!net::UsableBrokenChunk(server, brokenChunk, &why)) {
                Log::Error("--bot-broken-chunk: chunk ({}, {}, {}) is {}", x, y, z, why);
                return 2;
            }
        } else {
            std::string why;
            if (!net::BrokenChunkCandidate(server, brokenChunk, &why)) {
                Log::Error("--bot-broken-chunk: {}", why);
                return 2;
            }
        }
        BotClient& bot = bots[static_cast<size_t>(n)];
        bot.settings.hasBrokenChunk = true;
        bot.settings.brokenChunk = brokenChunk;
        const uint8_t stone = server.Simulation().WorldMaterialIds().stone;
        bot.settings.client.wrapGenerator = [brokenChunk, stone](std::shared_ptr<voxel::IWorldGenerator> g) {
            return net::BreakChunks(std::move(g), {brokenChunk}, stone);
        };
        const double chunkMetres = static_cast<double>(voxel::kChunkSize) * static_cast<double>(server.Simulation().World().VoxelSize());
        Log::Info("Broken chunk: bot {}'s generator makes chunk ({}, {}, {}) differently ({:.1f} m from the spawn); it stands until it is "
                  "repaired", n, brokenChunk.x, brokenChunk.y, brokenChunk.z,
                  glm::distance((glm::dvec3(brokenChunk) + glm::dvec3(0.5)) * chunkMetres, glm::dvec3(server.Template().spawn)));
    }

    // --bot-broken-generator N (stage 7b M-b): one bot's build makes other terrain everywhere.
    if (const std::optional<std::string> spec = args.Get("--bot-broken-generator")) {
        int n = -1;
        if (std::sscanf(spec->c_str(), "%d", &n) != 1 || n < 0 || static_cast<uint32_t>(n) >= clientCount) {
            Log::Error("--bot-broken-generator expects N, a bot (0..{})", clientCount == 0 ? 0 : clientCount - 1);
            return 2;
        }
        BotClient& bot = bots[static_cast<size_t>(n)];
        if (bot.settings.hasBrokenChunk) {
            Log::Error("--bot-broken-generator: bot {} already has --bot-broken-chunk", n);
            return 2;
        }
        bot.settings.brokenGenerator = true;
        const sim::RegionDesc region = server.Region();
        const voxel::WorldMaterials ids = server.Simulation().WorldMaterialIds();
        bot.settings.client.wrapGenerator = [region, ids](std::shared_ptr<voxel::IWorldGenerator>) {
            sim::RegionDesc other = region;
            other.terrain.seed += 1;
            other.flatGroundVoxels += 12;
            return sim::MakeRegionGenerator(other, ids);
        };
        Log::Info("Broken generator: bot {} makes other terrain everywhere ({}); it must play in server terrain mode", n,
                  region.generator == sim::RegionGenerator::Flat ? "its flat ground 12 voxels higher" : "terrain seed + 1");
    }

    // --precasts: N server casts along the walker's line (x across the play bounds, the middle z) at
    // the ground, before anyone joins: the walker meets chunks that were modified before it came.
    uint32_t precastsRun = 0;                    // server casts before the drill's (its report skips them)
    std::optional<net::SyncBox> spawnBox;        // [world-2a] the precasts' chunks, hashed again at the end
    voxel::WorldHashResult spawnHash;
    voxel::WorldHashResult spawnPristine;        // [world-5] ... and before the casts (idle regeneration heals them)
    if (precasts > 0) {
        const sim::RegionDesc& r = server.Region();
        const voxel::World& w = server.Simulation().World();
        const double chunk = static_cast<double>(voxel::kChunkSize) * static_cast<double>(r.terrain.voxelSize);
        double x0 = static_cast<double>(r.playMinChunk.x) * chunk + 6.0, x1 = static_cast<double>(r.playMaxChunk.x) * chunk - 6.0;
        const double z = 0.5 * static_cast<double>(r.playMinChunk.y + r.playMaxChunk.y) * chunk;
        if (session.serverWindowChunks != 0) {
            // [world-2a] A moving window: the casts go 30 m either side of the spawn (the play bounds are the map).
            const double mid = 0.5 * (x0 + x1);
            x0 = mid - 30.0;
            x1 = mid + 30.0;
        }
        const double top = static_cast<double>(r.heightRange.y) - 1.0;
        if (session.serverWindowChunks != 0) {
            const double mid = 0.5 * (x0 + x1);
            const auto cx = static_cast<int32_t>(std::floor(mid / chunk)), cz = static_cast<int32_t>(std::floor(z / chunk));
            const glm::ivec2 rows = sim::RegionRows(r);
            spawnBox = net::SyncBox{glm::ivec3(cx - 10, rows.x, cz - 4), glm::ivec3(20, rows.y - rows.x, 8)};
            // Only with idle regeneration on: a hash before the casts builds chunks early and changes the store's use (G27).
            if (session.idleRegenTicks != 0) spawnPristine = server.HashOver(*spawnBox);
        }
        uint32_t queued = 0;
        for (uint32_t k = 0; k < precasts; ++k) {
            const double x = x0 + (x1 - x0) * (static_cast<double>(k) + 0.5) / static_cast<double>(precasts);
            const double zz = z + (k % 2 == 0 ? -3.0 : 3.0);      // either side of the line: the walker passes between
            const voxel::WorldRayHit hit = w.Raycast(glm::dvec3(x, top, zz), glm::vec3(0.0f, -1.0f, 0.0f), static_cast<float>(top - r.heightRange.x));
            if (!hit.hit) continue;
            queued += server.QueueCast(sim::BlastDesc{hit.position, 1.5f, 6.0f}) ? 1u : 0u;
            // One every 6 ticks, as the drill's (the cast budget is per tick).
            for (uint32_t t = 0; t < 6 && !server.Failed(); ++t) {
                server.Tick();
                clock += dt;
            }
        }
        for (uint32_t t = 0; server.QueuedCasts() > 0 && t < 6000 && !server.Failed(); ++t) {
            server.Tick();
            clock += dt;
        }
        precastsRun = queued;
        Log::Info("Precasts: {} of {} casts along z = {:.1f} m run before any client joined; opSeq {}, {} modified chunks", queued, precasts, z,
                  server.LastOpSeq(), server.ModifiedChunks());
        if (spawnBox) {
            spawnHash = server.HashOver(*spawnBox);
            Log::Info("World: the precasts' chunks hash {:016x} ({} chunks)", spawnHash.hash, spawnHash.solidChunks);
        }
    }

    std::unique_ptr<net::BlastDrill> drill;
    if (drillSteps > 0) {
        drill = std::make_unique<net::BlastDrill>(server.Region(), server.Simulation().WorldMaterialIds(), server.Simulation().World());
        if (drillSites > 0) drill->KeepSites(drillSites);
        Log::Info("Drill: {} steps on {} sites, one every {} ticks{}", drillSteps, drill->Sites(), stepTicks,
                  drillAfter > 0 ? std::format(", once {} client(s) joined (+{:.1f} s)", drillAfter, drillDelay) : std::string());
    }

    bool draining = false;                       // the drain: the players stand (no more casts)
    double passSeconds = dt;                     // time of the current pass (one tick, or the wall clock's)
    // Over UDP a bot that loads its region keeps the rest running (the server, the other bots): the
    // load's callback runs whole passes without it. On the loopback the clock is simulated and the
    // load stays outside it, as before.
    std::function<void()> nestedPass;
    auto anyLoading = [&bots] {
        for (const BotClient& b : bots)
            if (b.bot && b.bot->Loading()) return true;
        return false;
    };
    // Event latency (stage 7a: "event latency during joins"): the server tick every event went out
    // with ([opSeq - 1]); each bot measures the ticks until it applied it.
    std::vector<uint32_t> madeAt;
    auto stepClients = [&](uint32_t step) {
        while (madeAt.size() < server.LastOpSeq()) madeAt.push_back(server.TickNumber());
        const bool loading = anyLoading();
        for (BotClient& bot : bots) {
            if (bot.bot && bot.bot->Loading()) continue;
            if (loading && !bot.connected) continue;   // no new joins inside a load
            // The siege sim's teams and spawns are by slot (ServerSettings::slotTeams): bot i joins only after bot i - 1
            // took its slot, so under loss the joins cannot finish out of order.
            if (!bot.connected && !siegeBots.empty() && &bot != bots.data()) {
                const BotClient& before = *(&bot - 1);
                const net::ClientState st = before.bot ? before.bot->GetClient().State() : net::ClientState::Connecting;
                if (st != net::ClientState::Welcomed && st != net::ClientState::Playing) continue;
            }
            if (!bot.connected && step >= bot.joinStep) {
                const size_t i = static_cast<size_t>(&bot - bots.data());
                net::ITransport* base = bot.loop.get();
                if (enet) {
                    net::EnetSettings es;
                    es.receiveLoss = udpLoss;
                    es.lossSeed = 0xc1e47u + i;
                    std::string why;
                    // The bots reach the server where it listens (every interface: through 127.0.0.1).
                    const std::string botHost = bind.empty() || bind == "0.0.0.0" ? std::string("127.0.0.1") : bind;
                    bot.udp = net::EnetTransport::Connect(botHost, port, es, &why);
                    if (!bot.udp) {
                        Log::Error("Client {}: {}", i, why);
                        continue;
                    }
                    base = bot.udp.get();
                } else {
                    net::LoopbackTransport::Connect(serverLoop, *bot.loop);
                }
                bot.link = std::make_unique<net::ImpairedTransport>(*base, impairment, 0xc1e47u + i, now);
                bot.bot = std::make_unique<net::Bot>(bot.settings, *bot.link);
                bot.connected = true;
                bot.connectTick = server.TickNumber();
            }
            if (!bot.connected) continue;
            net::Client& client = bot.bot->GetClient();
            // One region load at a time (over UDP the others keep running inside it).
            if (loading && client.State() == net::ClientState::Welcomed && bot.bot->GetSimulation() == nullptr) continue;
            const bool hadSimulation = bot.bot->GetSimulation() != nullptr;
            bot.bot->Pass(passSeconds, !draining, [&nestedPass, enet] {
                if (enet) nestedPass();
            });
            // The rest of the load (after its last callback: the final checks) for everyone else too;
            // the passes inside the load have given them the time before.
            if (!hadSimulation && bot.bot->GetSimulation() != nullptr && enet) {
                nestedPass();
                passSeconds = 0.0;
            }
            const uint32_t tick = server.TickNumber();
            bot.bot->RecordApplied(static_cast<double>(tick));
            if (bot.bot->GetSimulation() && client.State() == net::ClientState::Playing && bot.syncTick == 0 &&
                client.Stats().joinDataTicks != 0)
                bot.syncTick = std::max(tick, bot.connectTick + 1);
        }
    };

    uint32_t step = 0;
    uint32_t drilledTick = 0xFFFFFFFFu;          // a pass that runs no tick must not queue the step again
    // --drill-after: the tick the drill starts on, once enough clients joined (0xFFFFFFFF: not yet).
    uint32_t drillStart = drillAfter > 0 ? 0xFFFFFFFFu : 0u;
    auto drillStep = [&](uint32_t t) {
        if (drill && drillStart == 0xFFFFFFFFu && server.ClientCount() >= drillAfter) {
            drillStart = t + static_cast<uint32_t>(std::lround(drillDelay / dt));
            Log::Info("Drill: {} client(s) joined at tick {}: the drill starts at tick {}", server.ClientCount(), t, drillStart);
        }
        if (drill && t >= drillStart && (t - drillStart) % stepTicks == 0 && step < drillSteps && t != drilledTick) {
            drilledTick = t;
            const net::DrillStep s = drill->Step(step);
            if (!net::RunDrillStep(server, s)) Log::Warn("Drill: step {} cast outside the play bounds", step);
            ++step;
        }
    };
    // The replicated objects at this opSeq, as a game client logs its copies (tools/session-check.sh).
    auto logEntities = [&server] {
        Log::Info("{}", net::ServerEntitiesLine(server));
        // Review of stage 8: the objects that are not resting, positions to 1 mm (scripts compare them with
        // 5 cm of tolerance: the rest hash covers resting objects only).
        Log::Info("{}", net::ServerAwakeLine(server));
        // Stage 8: the replicated bodies that are not resting, and why (a frozen body has no terrain
        // collider under it; one that is awake but frozen never sends an EntityRest).
        std::string awake;
        uint32_t count = 0;
        physics::PhysicsWorld& physics = server.Simulation().Physics();
        for (const auto [entity, id, body] : server.Simulation().Scene().Registry().view<const scene::NetId, const scene::RigidBody>().each()) {
            if (!sim::IsAwake(physics, body.body)) continue;
            const physics::BodyState st = physics.GetState(body.body);
            if (++count <= 4)
                awake += std::format("{}{} at ({:.1f}, {:.1f}, {:.1f}){}{}", count > 1 ? ", " : "", id.value, st.position.x, st.position.y,
                                     st.position.z, st.frozen ? " frozen" : "", st.active ? " active" : "");
        }
        if (count > 0) Log::Info("Session: {} replicated object(s) not resting: {}{}", count, awake, count > 4 ? ", ..." : "");
    };
    // Clients that left a listening server: logged with the server's opSeq and hash at that moment,
    // before its player's crates are despawned (the opSeq the client drained to).
    server.SetOnClientLeft([&server, &logEntities](uint8_t slot) {
        // Its hashes at this opSeq (the per-chunk cache: stage 8) and its join point (recheck of stage 8:
        // a slot is reused, so the scripts match a client to its leave line by slot and join point).
        Log::Info("{}", net::ServerLeaveLine(server, slot));
        logEntities();
    });
    size_t lastClients = 0, mostClients = 0;
    uint32_t lastReported = 0;
    auto watchClients = [&] {
        const size_t n = server.ClientCount();
        if (n < lastClients) {
            // The hashes are in the per-slot lines above (stage 8: no third hash of the window per leave).
            Log::Info("Session: {} client(s) left; server at opSeq {}, tick {}", lastClients - n, server.LastOpSeq(), server.TickNumber());
        }
        mostClients = std::max(mostClients, n);
        lastClients = n;
    };
    std::signal(SIGINT, OnSignal);
    std::signal(SIGTERM, OnSignal);
    // --parent-pid (review of stage 8): a script killed with SIGKILL runs no trap; its server must not keep
    // the port and the cores (Linux: SIGTERM when the parent is gone, which ends the run as Ctrl-C does).
    if (const std::optional<std::string> parent = args.Get("--parent-pid")) {
#if defined(__linux__)
        const pid_t pid = static_cast<pid_t>(std::atol(parent->c_str()));
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (pid <= 0 || getppid() != pid) {
            Log::Error("--parent-pid {}: that is not this process's parent (gone already?)", *parent);
            return 2;
        }
#else
        Log::Warn("--parent-pid is Linux only: ignored");
#endif
    }

    // --memory: the process's resident memory, the server world's chunks and each bot's store.
    uint32_t lastMemory = 0;
    auto logMemory = [&] {
        const voxel::WorldStats ws = server.Simulation().World().Stats();
        std::string line = std::format("Memory: tick {}, RSS {:.0f} MiB (every simulation of this process); server world {} dense / {} packed "
                                       "chunks, {:.1f} MiB RLE, store {} / {}",
                                       server.TickNumber(), net::ResidentMiB(), ws.denseChunks, ws.packedChunks,
                                       static_cast<double>(ws.packedBytes) / (1024.0 * 1024.0), server.Simulation().Chunks().UsedCount(),
                                       server.Simulation().Chunks().Capacity());
        for (size_t i = 0; i < bots.size(); ++i)
            if (bots[i].bot && bots[i].bot->GetSimulation())
                line += std::format("; bot {} store {} / {} (max {})", i, bots[i].bot->GetSimulation()->Chunks().UsedCount(),
                                    bots[i].bot->GetSimulation()->Chunks().Capacity(), bots[i].bot->GetClient().Stats().maxStoreUsed);
        Log::Info("{}", line);
    };
    // --timeline FILE (stage 8): the steady-clock time of each pass that made events or changed the
    // number of joining clients, for vortex_bot's event latency on the same host (one shared clock).
    std::ofstream timeline;
    if (const std::optional<std::string> path = args.Get("--timeline")) {
        timeline.open(*path, std::ios::out | std::ios::trunc);
        if (!timeline) {
            Log::Error("--timeline: could not write {}", *path);
            return 2;
        }
        timeline << "# vortex_server timeline: ops <last opSeq> <steady-clock ns at the pass start> <clients joining>\n";
    }
    uint32_t timelineOps = 0;
    size_t timelineJoining = 0;
    auto lastTimelineFlush = std::chrono::steady_clock::now();
    auto writeTimeline = [&](std::chrono::steady_clock::time_point passStart) {
        if (!timeline.is_open()) return;
        const size_t joining = server.JoiningClients();
        if (server.LastOpSeq() != timelineOps || joining != timelineJoining) {
            timelineOps = server.LastOpSeq();
            timelineJoining = joining;
            timeline << "ops " << timelineOps << ' '
                     << std::chrono::duration_cast<std::chrono::nanoseconds>(passStart.time_since_epoch()).count() << ' ' << joining << '\n';
        }
        if (passStart - lastTimelineFlush >= std::chrono::seconds(1)) {
            timeline.flush();
            lastTimelineFlush = passStart;
        }
    };
    // rendezvous.md [nat-R1]: the room and the punching (--rendezvous), made once the world is ready.
    std::unique_ptr<net::HttpsClient> https;
    std::unique_ptr<net::RendezvousHost> host;
    double lastWall = wallNow();                 // stage 8: the clock starts here, not before the preload
    double maxPassSeconds = 0.0;                 // wall clock of the server's work in one pass (UDP)
    net::DurationHistogram passBusy;             // ... every pass's, in 0.05 ms buckets (review of stage 8: its p99 beside the
                                                 // ticks'; recheck: a fixed histogram, a listening server runs for days)
    uint32_t slowPasses = 0;                     // ... passes longer than a tick
    size_t mostZones = 0;                        // [world-2b] sim zones at most
    // [world-2b2] --walk-apart: each walker's casts at its far point, hashed 180 ticks after the last (they ran by then),
    // and hashed again from the edit store at the end.
    struct FarEdit {
        uint32_t doneTick = 0;
        glm::ivec3 centre{0};
        bool recorded = false;
        net::SyncBox box;
        voxel::WorldHashResult hash;
    };
    std::vector<FarEdit> farEdits(bots.size());
    // The bots that cast at a far point: --walk-apart's first two, --split-dungeon's walkers.
    const auto farWalker = [&](size_t i) {
        if (walkApart > 0.0f) return i < 2;
        return splitDungeon > 0.0f && i >= (clientCount + 1) / 2;
    };
    // [world-2b2] --split-dungeon: passes in which each bot drew goblins (only the fighters' group may).
    std::vector<uint64_t> goblinPasses(bots.size(), 0);
    // [castle-6] --event-drill's steps (see the option).
    std::optional<voxel::FortPlan> drillFort;
    uint32_t eventDrillAt = 0, eventDrillStage = 0;
    auto eventDrillStep = [&] {
        if (!eventDrill || !session.fight.castleEvent || !session.region.land) return;
        if (!drillFort) {
            voxel::MaterialLibrary scratch;
            drillFort = voxel::PlanFort(*session.region.land, sim::RegionLandSettings(session.region, *session.region.land,
                                                                                      voxel::RegisterDefaultWorldMaterials(scratch)));
        }
        const uint32_t tick = server.TickNumber();
        const bool two = server.GetPlayer(0).has_value() && server.GetPlayer(1).has_value();
        if (eventDrillStage == 0 && two) {
            eventDrillStage = 1;
            eventDrillAt = tick + eventDrillWait;
            Log::Info("Event drill: 2 players at tick {}; the claim at tick {}", tick, eventDrillAt);
        } else if (eventDrillStage == 1 && tick >= eventDrillAt) {
            eventDrillStage = 2;
            const bool ok = server.TeleportPlayer(0, voxel::FortFramePoint(*drillFort, {64.0f, 4.05f, 40.0f}));
            Log::Info("Event drill: slot 0 into the hall at tick {} ({})", tick, ok ? "ok" : "failed");
        } else if (eventDrillStage == 2 && server.RoundState().phase == sim::RoundPhase::Live) {
            eventDrillStage = 3;
            eventDrillAt = tick + 600;
        } else if (eventDrillStage == 3 && tick >= eventDrillAt) {
            eventDrillStage = 4;
            const glm::vec3 out = voxel::FortPlanPoint(*drillFort, {66.0f, 0.0f, -2.0f});
            const voxel::WorldRayHit hit = server.Simulation().World().Raycast(glm::dvec3(out.x, 120.0, out.z), glm::vec3(0.0f, -1.0f, 0.0f), 200.0f);
            const bool left = hit.hit && server.TeleportPlayer(0, glm::vec3(out.x, float(hit.position.y) + 0.1f, out.z));
            const bool in = server.TeleportPlayer(1, glm::vec3(drillFort->keep.x, drillFort->keepGround + 0.05f, drillFort->keep.y));
            Log::Info("Event drill: slot 0 out of the curtain ({}), slot 1 into the sanctum ({}) at tick {}", left ? "ok" : "failed", in ? "ok" : "failed", tick);
        }
    };
    // The siege sim on the event (castle-siege.md "The tool"): once every bot stands, the defenders step into the hall and
    // claim (the attackers wait at their points); at Live a leaver walks out of the dome (a teleport: the claim dropped G2's
    // portcullises), so no defender is in it.
    // A bot's slot is the one the server gave it at the join (under loss the joins can finish out of order).
    bool siegeInHall = false, siegeLeft = false;
    auto siegeEventStep = [&] {
        if (siegeBots.empty() || !session.fight.castleEvent || !session.region.land) return;
        if (!drillFort) {
            voxel::MaterialLibrary scratch;
            drillFort = voxel::PlanFort(*session.region.land, sim::RegionLandSettings(session.region, *session.region.land,
                                                                                      voxel::RegisterDefaultWorldMaterials(scratch)));
        }
        const uint32_t tick = server.TickNumber();
        auto slotOf = [&](size_t i) -> std::optional<uint8_t> {
            if (i >= bots.size() || !bots[i].bot || bots[i].bot->GetClient().State() != net::ClientState::Playing) return std::nullopt;
            const uint8_t slot = bots[i].bot->GetClient().Slot();
            if (!server.GetPlayer(slot)) return std::nullopt;
            return slot;
        };
        if (!siegeInHall) {
            for (size_t i = 0; i < siegeBots.size(); ++i)
                if (!slotOf(i)) return;
            siegeInHall = true;
            float dx = 0.0f;
            for (size_t i = 0; i < siegeBots.size(); ++i) {
                if (siegeBots[i].defence < 0) continue;
                const uint8_t slot = *slotOf(i);
                const bool ok = server.TeleportPlayer(slot, voxel::FortFramePoint(*drillFort, {62.0f + dx, 4.05f, 40.0f}));
                dx += 1.5f;
                Log::Info("SiegeSim: defender {} (slot {}) into the hall at tick {} ({})", i, slot, tick, ok ? "ok" : "failed");
            }
        } else if (!siegeLeft && server.RoundState().phase == sim::RoundPhase::Live) {
            siegeLeft = true;
            for (size_t i = 0; i < siegeBots.size(); ++i) {
                if (!siegeBots[i].leave) continue;
                const std::optional<uint8_t> slot = slotOf(i);
                // 106 m from the dome's middle (the dome is 96 m round the curtain's middle), on the ground.
                const glm::vec3 out = voxel::FortPlanPoint(*drillFort, {108.0f, 0.0f, -2.0f});
                const voxel::WorldRayHit hit = server.Simulation().World().Raycast(glm::dvec3(out.x, 120.0, out.z), glm::vec3(0.0f, -1.0f, 0.0f), 200.0f);
                const bool ok = slot && hit.hit && server.TeleportPlayer(*slot, glm::vec3(out.x, float(hit.position.y) + 0.1f, out.z));
                Log::Info("SiegeSim: defender {} leaves the dome at tick {} ({})", i, tick, ok ? "ok" : "failed");
            }
        }
    };
    // [pz-2] --bot-puzzle's steps: per puzzle, every bot beside the pad until a zone laid and built it, then on it; bot 0
    // plays; then every bot must hold the devices as the server does.
    std::vector<sim::PuzzlePlacement> puzzleSites;
    size_t puzzleAt = 0, puzzlesSolved = 0;
    uint32_t puzzleStage = 0, puzzleSince = 0, puzzleSolvedTick = 0;
    bool puzzlesOk = true;
    auto groundAt = [&](double x, double z) -> std::optional<glm::dvec3> {
        const voxel::WorldRayHit hit = server.Simulation().World().Raycast(glm::dvec3(x, 150.0, z), glm::vec3(0.0f, -1.0f, 0.0f), 220.0f);
        return hit.hit ? std::optional<glm::dvec3>(hit.position) : std::nullopt;
    };
    if (!puzzleNames.empty()) {
        // The most level places: pads are up to 18 x 20 m, so a 26 m grid, and the ground 14 m south of each is measured too.
        std::vector<std::pair<double, glm::dvec3>> places;
        const sim::RegionDesc& r = server.Region();
        const double chunk = static_cast<double>(voxel::kChunkSize) * static_cast<double>(r.terrain.voxelSize);
        const glm::dvec2 mid = 0.5 * glm::dvec2(r.playMinChunk + r.playMaxChunk) * chunk;
        for (int ix = -4; ix <= 4; ++ix)
            for (int iz = -4; iz <= 4; ++iz) {
                const glm::dvec2 c = mid + 26.0 * glm::dvec2(ix, iz);
                const double away = glm::length(c - mid);
                if (away < 50.0 || away > 110.0) continue;
                double lo = 1.0e9, hi = -1.0e9, middle = 0.0;
                for (const double dx : {-8.0, -4.0, 0.0, 4.0, 8.0})
                    for (const double dz : {-9.0, -4.0, 0.0, 5.0, 10.0, 14.0})
                        if (const std::optional<glm::dvec3> g = groundAt(c.x + dx, c.y + dz)) {
                            lo = std::min(lo, g->y);
                            hi = std::max(hi, g->y);
                            if (dx == 0.0 && dz == 0.0) middle = g->y;
                        } else {
                            hi = 1.0e9;
                        }
                places.emplace_back(hi - lo, glm::dvec3(c.x, middle, c.y));
            }
        std::stable_sort(places.begin(), places.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        std::vector<net::PuzzleSiteDesc> pads;
        for (const auto& [rough, at] : places) {
            if (pads.size() == puzzleNames.size() || rough > 6.0) break;
            const size_t i = pads.size();
            net::PuzzleSiteDesc site{puzzleNames[i], static_cast<uint32_t>(i + 1), server.Simulation().World().WorldToVoxel(at + glm::dvec3(0.0, 0.01, 0.0))};
            if (server.PuzzlePlaceProblem(site).empty()) pads.push_back(std::move(site));
        }
        if (pads.size() < puzzleNames.size()) {
            Log::Error("--bot-puzzle: level ground for {} of {} puzzle(s) near the spawn", pads.size(), puzzleNames.size());
            return 2;
        }
        server.SetPuzzles(pads);
    }
    if (!puzzleNames.empty() || worldPuzzles)
        for (const sim::PuzzlePlacement& p : server.Puzzles())
            if (worldPuzzles || p.key < sim::kShrinePuzzleKey) puzzleSites.push_back(p);
    if (puzzleSites.empty() && worldPuzzles) {
        Log::Error("--bot-puzzle world: the land has no puzzle (it needs --land and sim zones)");
        return 2;
    }
    // After the last puzzle the bots go to the middle of the sites and rest there: the seals stand still, and every window is settled.
    bool puzzlesRested = puzzleSites.empty() && !botQuests;
    auto puzzleBusy = [&] { return !puzzlesRested; };
    // [pz-3] --bot-quests: bot 0 is put at each step's place and presses E at the board.
    bool questsDone = !botQuests, questsOk = true;
    uint32_t questStepSeen = 0xFFFFFFFFu, questSince = 0;
    auto questStep = [&] {
        net::Bot& bot = *bots[0].bot;
        const uint8_t slot = bot.GetClient().Slot();
        const uint32_t tick = server.TickNumber();
        const std::vector<sim::QuestState> states = server.QuestsOf(slot);
        uint8_t step = 0;
        const sim::Quest* quest = sim::CurrentQuest(server.Quests(), states, &step);
        // The chain ends before the smugglers' quests: they need a fight.
        if (quest && quest->steps[step].kind == sim::QuestStepKind::Bounty) quest = nullptr;
        const auto end = [&](bool ok) {
            bot.ClearPress();
            questsDone = true;
            questsOk = ok;
            const sim::QuestPlan& plan = server.Quests();
            const auto isBounty = [](const sim::Quest* q) { return q != nullptr && q->steps.front().kind == sim::QuestStepKind::Bounty; };
            const auto chain = static_cast<size_t>(std::count_if(plan.quests.begin(), plan.quests.end(), [&](const sim::Quest& q) {
                return q.id < sim::kSealQuestBase && !isBounty(&q) && !isBounty(plan.Find(q.after));
            }));
            const std::string line = std::format("Quest: bot 0: chain of {} {}, {} tallies, {} on its client", chain, ok ? "finished" : "NOT finished",
                                                 sim::CountQuestFlag(states, sim::Quest_Tally), sim::CountQuestFlag(bot.GetClient().Quests(), sim::Quest_Tally));
            if (ok) Log::Info("{}", line);
            else Log::Error("{}", line);
        };
        if (!quest || quest->id >= sim::kSealQuestBase) {
            // The client must hold the same progress (the last message is on its way for some ticks).
            if (questStepSeen != 0xFFFFFFFEu) {
                questStepSeen = 0xFFFFFFFEu;
                questSince = tick;
            }
            const bool same = bot.GetClient().Quests() == states;
            if (same || tick - questSince > 600) end(same && !states.empty() && !server.Quests().Empty());
            return;
        }
        const sim::QuestStep& s = quest->steps[step];
        const uint32_t id = uint32_t{quest->id} * 256u + step;
        if (id != questStepSeen) {
            questStepSeen = id;
            questSince = tick;
            bot.ClearPress();
            Log::Info("Quest: bot 0: quest {} step {}: {} ({})", quest->id, step + 1, s.text, sim::ToString(s.kind));
            if (s.kind == sim::QuestStepKind::Board) bot.PressUseAt(glm::dvec3(server.Quests().boardAt));
        }
        // A bot put outside its zone's window is held at the window's edge until its new zone is loaded: it is put there again.
        if ((tick - questSince) % 60 == 0 && (s.hasPlace || s.kind == sim::QuestStepKind::Board)) {
            const glm::vec3 place = s.kind == sim::QuestStepKind::Board ? server.Quests().boardStand + glm::vec3(0.0f, 0.05f, 0.0f)
                                    : s.kind == sim::QuestStepKind::Trial && tick - questSince < 180 ? 0.5f * (s.start.min + s.start.max)
                                                                                                      : s.at;
            const glm::vec3 off = server.GetPlayer(slot).value_or(sim::PlayerState{}).position - place;
            if (off.x * off.x + off.z * off.z > 1.0f || std::abs(off.y) > 3.0f) server.TeleportPlayer(slot, place);
        }
        if (tick - questSince > 3600) {
            const glm::vec3 feet = server.GetPlayer(slot).value_or(sim::PlayerState{}).position;
            Log::Error("Quest: bot 0: quest {} step {} is not done after 60 s: the bot is at ({:.1f}, {:.1f}, {:.1f}), the place at ({:.1f}, {:.1f}, {:.1f}) m", quest->id, step + 1,
                       feet.x, feet.y, feet.z, s.at.x, s.at.y, s.at.z);
            end(false);
        }
    };
    // --boss-party: into the gallery, the fight, then back to the gallery until the arena is made new and every window is settled.
    uint32_t bossStage = bossSeconds > 0 ? 0 : 3, bossSince = 0;
    bool bossOk = true;
    auto bossBusy = [&] { return bossStage < 3; };
    auto bossStep = [&] {
        if (!bossBusy()) return;
        for (const BotClient& b : bots)
            if (!b.bot || !b.bot->GetSimulation() || b.bot->GetClient().State() != net::ClientState::Playing) return;
        const uint32_t tick = server.TickNumber();
        const sim::BossArena& arena = server.DragonArena();
        const auto gather = [&] {   // a bot outside its zone's window waits at the edge until its new zone is loaded: it is put there again
            size_t there = 0;
            for (const BotClient& b : bots) {
                const uint8_t slot = b.bot->GetClient().Slot();
                if (glm::length(server.GetPlayer(slot).value_or(sim::PlayerState{}).position - arena.gather) < 4.0f) ++there;
                else if ((tick - bossSince) % 60 == 0) server.TeleportPlayer(slot, arena.gather + glm::vec3(0.0f, 0.05f, 0.0f));
            }
            return there == bots.size();
        };
        if (bossStage == 0) {
            if (bossSince == 0) bossSince = tick;
            if (!gather() || tick - bossSince < 300) return;
            for (const BotClient& b : bots) b.bot->SetBoss(arena);
            bossStage = 1;
            bossSince = tick;
            Log::Info("Boss: party of {} in the gallery at tick {}", bots.size(), tick);
        } else if (bossStage == 1) {
            if (tick % 600 == 0) {
                std::string places;
                for (const BotClient& b : bots) {
                    const glm::vec3 p = server.GetPlayer(b.bot->GetClient().Slot()).value_or(sim::PlayerState{}).position - arena.centre;
                    places += std::format(" ({:.1f}, {:.1f}, {:.1f}) {} hp;", p.x, p.y, p.z, server.Fighter(b.bot->GetClient().Slot()).health);
                }
                Log::Info("Boss: tick {}: {} in phase {}, {} health; party{}", tick, sim::ToString(server.Dragon().view.state), server.Dragon().view.phase,
                          server.Dragon().view.health, places);
            }
            const bool won = server.Dragon().wins > 0;
            if (!won && tick - bossSince < bossSeconds * 60) return;
            bossOk = won;
            uint32_t shots = 0, moves = 0;
            for (const BotClient& b : bots) {
                shots += b.bot->Boss()->Shots();
                moves += b.bot->Boss()->Moves();
                b.bot->ClearBoss();
            }
            const std::string line = std::format("Boss: party of {}: {} after {:.1f} s, {} shots, {} moves", bots.size(), won ? "won" : "NOT won",
                                                 static_cast<double>(tick - bossSince) / 60.0, shots, moves);
            if (won) Log::Info("{}", line);
            else Log::Error("{}", line);
            bossStage = 2;
            bossSince = tick;
        } else {
            const bool there = gather();
            bool settled = there && tick - bossSince > 600;
            for (const BotClient& b : bots) settled = settled && b.bot->GetClient().Synced();
            if (!settled && tick - bossSince < 3600) return;
            size_t agree = 0;
            for (const BotClient& b : bots) agree += b.bot->GetClient().Boss() == server.Dragon().view ? 1u : 0u;
            Log::Info("Boss: party: the dragon's view agrees on {} of {} client(s)", agree, bots.size());
            bossOk = bossOk && agree == bots.size();
            bossStage = 3;
        }
    };
    auto puzzleStep = [&] {
        if (!puzzleBusy()) return;
        for (const BotClient& b : bots)
            if (!b.bot || !b.bot->GetSimulation() || b.bot->GetClient().State() != net::ClientState::Playing || !b.bot->GetClient().Predicting()) return;
        const uint32_t tick = server.TickNumber();
        if (puzzleAt == puzzleSites.size()) {
            if (!questsDone) return questStep();
            if (puzzleStage == 0) {
                const sim::RegionDesc& r = server.Region();
                const glm::dvec2 mid = 0.5 * glm::dvec2(r.playMinChunk + r.playMaxChunk) * static_cast<double>(voxel::kChunkSize) * static_cast<double>(r.terrain.voxelSize);
                for (size_t i = 0; i < bots.size(); ++i) {
                    const double x = mid.x + 1.5 * static_cast<double>(i);
                    if (const std::optional<glm::dvec3> g = groundAt(x, mid.y)) server.TeleportPlayer(bots[i].bot->GetClient().Slot(), glm::vec3(*g) + glm::vec3(0.0f, 0.3f, 0.0f));
                }
                puzzleStage = 1;
                puzzleSince = tick;
            }
            bool synced = true;
            for (const BotClient& b : bots) synced = synced && b.bot->GetClient().Synced();
            puzzlesRested = tick - puzzleSince > 1800 || (synced && tick - puzzleSince > 600);
            return;
        }
        const sim::PuzzlePlacement& site = puzzleSites[puzzleAt];
        const auto slotOf = [&](size_t i) { return bots[i].bot->GetClient().Slot(); };
        // The bots side by side at `feet`, across the way they look into the site.
        const auto place = [&](const glm::dvec3& feet) {
            glm::dvec2 way(site.t.viewAt.x - site.t.view.x, site.t.viewAt.z - site.t.view.z);
            way = glm::length(way) > 0.0 ? glm::normalize(way) : glm::dvec2(0.0, -1.0);
            for (size_t i = 0; i < bots.size(); ++i) {
                const double side = 0.8 * (static_cast<double>(i) - 0.5 * static_cast<double>(bots.size() - 1));
                server.TeleportPlayer(slotOf(i), glm::vec3(feet + glm::dvec3(-way.y * side, 0.05, way.x * side)));
            }
        };
        const auto next = [&](uint32_t stage) {
            puzzleStage = stage;
            puzzleSince = tick;
        };
        const auto end = [&](bool ok) {
            puzzlesSolved += ok ? 1u : 0u;
            puzzlesOk = puzzlesOk && ok;
            bots[0].bot->ClearPuzzle();
            ++puzzleAt;
            next(0);
        };
        if (puzzleStage == 0) {
            next(1);
        } else if (puzzleStage == 1) {
            if (server.PuzzleBuilt(site.key)) {
                place(site.t.region.spawn);
                next(2);
            } else if (tick - puzzleSince > 1800) {
                Log::Error("Puzzle: bot 0: {} was not built within 30 s", site.t.name);
                end(false);
            } else if ((tick - puzzleSince) % 60 == 1) {
                // A bot put outside its zone's window is held at the window's edge until its new zone is loaded: it is put there again.
                // A pad's ground is the world's; a structure's door has its own height.
                glm::dvec3 feet = site.t.approach;
                if (site.key < sim::kShrinePuzzleKey)
                    if (const std::optional<glm::dvec3> g = groundAt(feet.x, feet.z)) feet.y = g->y + 0.25;
                const glm::dvec3 at(server.GetPlayer(slotOf(0)).value_or(sim::PlayerState{}).position);
                if (glm::length(glm::dvec2(at.x - feet.x, at.z - feet.z)) > 2.0 || std::abs(at.y - feet.y) > 3.0) place(feet);
            }
        } else if (puzzleStage == 2) {
            // Once every bot's world round it is current.
            bool ready = tick - puzzleSince > 120;
            for (const BotClient& b : bots) ready = ready && b.bot->GetClient().Synced();
            if (ready || tick - puzzleSince > 1800) {
                bots[0].bot->SetPuzzle(site.t);
                next(3);
            }
        } else if (puzzleStage == 3) {
            if (server.PuzzleSolved(site.key)) {
                Log::Info("Puzzle: bot 0: {} solved in {:.1f} s with {} casts", site.t.name, static_cast<double>(tick - puzzleSince) / 60.0,
                          bots[0].bot->Puzzle()->Casts());
                puzzleSolvedTick = tick;
                next(4);
            } else if (tick - puzzleSince > 3600) {
                const glm::vec3 at = bots[0].bot->GetClient().Player().position;
                Log::Error("Puzzle: bot 0: {} NOT solved after 60 s (step {}, {} casts, at ({:.2f}, {:.2f}, {:.2f}))", site.t.name, bots[0].bot->Puzzle()->Step() + 1,
                           bots[0].bot->Puzzle()->Casts(), at.x, at.y, at.z);
                end(false);
            }
        } else if (puzzleStage == 5) {
            // The quests are tested every few ticks: the bots stay until each has the open seal's tally.
            if (tick - puzzleSolvedTick >= 12) end(true);
        } else {
            size_t agree = 0;
            for (const BotClient& b : bots) agree += PuzzlesAgree(server, *b.bot, site.key) ? 1u : 0u;
            if (agree == bots.size()) {
                Log::Info("Puzzle: {}: every device agrees on {} client(s), {} ticks after it was solved", site.t.name, agree, tick - puzzleSolvedTick);
                next(5);
            } else if (tick - puzzleSince > 600) {
                Log::Error("Puzzle: {}: the devices DIFFER on {} of {} client(s)", site.t.name, bots.size() - agree, bots.size());
                end(false);
            }
        }
    };
    // [foe-7] --bot-gang: to the gang, a minute's fight, away from it.
    constexpr uint32_t kGangFightTicks = 3600, kGangRestTicks = 900, kGangArriveTicks = 3600;
    constexpr uint32_t kSnapGrace = 180;   // a teleport's and a respawn's own snap
    struct GangBot {
        uint32_t quietUntil = 0;
        uint8_t life = 0;
        uint64_t snaps = 0;
    };
    std::vector<GangBot> gangBots(bots.size());
    uint32_t gangStage = 0, gangSince = 0, gangReturns = 0;
    uint64_t gangSnaps = 0;
    bool gangDone = !botGang, gangOk = true;
    auto gangStep = [&] {
        if (gangDone) return;
        for (const BotClient& b : bots)
            if (!b.bot || !b.bot->GetSimulation() || b.bot->GetClient().State() != net::ClientState::Playing) return;
        const uint32_t tick = server.TickNumber();
        const std::optional<glm::vec3> at = server.GangAt();
        if (!at || !server.Region().land) {
            Log::Error("Gang: bots: the session has no smugglers on a land map (gangs = 1)");
            gangDone = true;
            gangOk = false;
            return;
        }
        const voxel::LandGeneratorSettings land = sim::RegionLandSettings(server.Region(), *server.Region().land, server.Simulation().WorldMaterialIds());
        const auto feetOf = [&](size_t i) { return server.GetPlayer(bots[i].bot->GetClient().Slot()).value_or(sim::PlayerState{}).position; };
        const auto away = [&](size_t i) { return glm::length(glm::vec2(feetOf(i).x - at->x, feetOf(i).z - at->z)); };
        const auto put = [&](size_t i, float metres) {
            const float a = 0.9f * static_cast<float>(i);
            const glm::vec2 p = glm::vec2(at->x, at->z) + metres * glm::vec2(std::cos(a), std::sin(a));
            server.TeleportPlayer(bots[i].bot->GetClient().Slot(), {p.x, voxel::LandHeight(*server.Region().land, land, p.x, p.y) + voxel::kMaxLandRelief + 0.5f, p.y});
            gangBots[i].quietUntil = tick + kSnapGrace;
        };
        const auto next = [&](uint32_t stage) {
            gangStage = stage;
            gangSince = tick;
        };
        for (size_t i = 0; i < bots.size(); ++i) {
            GangBot& g = gangBots[i];
            const net::Client& c = bots[i].bot->GetClient();
            if (c.Fight().lifeSeq != g.life) {
                g.life = c.Fight().lifeSeq;
                g.quietUntil = tick + kSnapGrace;
            }
            const uint64_t snaps = c.Prediction().snaps;
            if (gangStage > 0 && tick >= g.quietUntil) gangSnaps += snaps - g.snaps;
            g.snaps = snaps;
        }
        if (gangStage == 0) {
            bool ready = server.GangRover().present;
            for (size_t i = 0; i < bots.size(); ++i) {
                if (away(i) > 30.0f) {
                    ready = false;
                    if (tick % 60 == 0) put(i, 16.0f);
                }
                ready = ready && bots[i].bot->GetClient().Predicting() && tick >= gangBots[i].quietUntil;
            }
            if (ready) {
                Log::Info("Gang: bots: {} at the gang at ({:.1f}, {:.1f}, {:.1f}) m at tick {}", bots.size(), at->x, at->y, at->z, tick);
                for (const BotClient& b : bots) {
                    b.bot->SetWaypoints({glm::vec2(at->x, at->z)}, true);
                }
                next(1);
            } else if (tick - gangSince > kGangArriveTicks) {
                Log::Error("Gang: bots: NOT at the gang after 60 s");
                gangDone = true;
                gangOk = false;
            }
        } else if (gangStage == 1) {
            for (size_t i = 0; i < bots.size(); ++i)
                if (tick % 60 == 0 && !bots[i].bot->GetClient().Fight().dead && away(i) > 50.0f) {
                    put(i, 16.0f);
                    ++gangReturns;
                }
            // The gang alone attacks in the first half, so that every item gets thrown; then the bots strike back.
            if (tick - gangSince == kGangFightTicks / 2)
                for (const BotClient& b : bots) b.bot->FightFoes(true);
            if (tick - gangSince < kGangFightTicks) return;
            for (size_t i = 0; i < bots.size(); ++i) {
                bots[i].bot->FightFoes(false);
                put(i, 70.0f);
                const glm::vec3 feet = feetOf(i);
                bots[i].bot->SetWaypoints({glm::vec2(feet.x, feet.z)}, false);
            }
            next(2);
        } else if (tick - gangSince >= kGangRestTicks && (tick - gangSince) % 60u == 0) {
            // The simulated ticks run ahead of the wall clock: the run ends when a zone holds every client's whole box, or
            // the last comparison meets chunks that still load.
            for (const BotClient& b : bots)
                if (const net::Client& c = b.bot->GetClient(); !c.Synced() || !server.Hash(c.SyncWindow()).Complete()) return;
            const net::ServerStats& s = server.Stats();
            gangOk = s.gangHits > 0 && s.gangDamageTaken > 0 && gangSnaps == 0;
            const std::string line = std::format("Gang: bots: fought {} s: {} hits for {} hp, {} hp dealt to the gang, {} deaths, {} returns, {} craters, {} fires, {} snaps", kGangFightTicks / 60u,
                                                 s.gangHits, s.gangDamage, s.gangDamageTaken, s.deaths, gangReturns, s.gangCraters, s.gangFires, gangSnaps);
            if (gangOk) Log::Info("{}", line);
            else Log::Error("{} - the run fails", line);
            gangDone = true;
        }
    };
    // One pass: the server's due ticks (one simulated tick, or what the wall clock gives), then the bots.
    auto pass = [&] {
        const auto passStart = std::chrono::steady_clock::now();
        if (enet) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
            const double t = wallNow();
            passSeconds = t - lastWall;
            lastWall = t;
            const uint32_t before = server.TickNumber();
            // Drill steps are queued between ticks, on the tick they are due (Advance runs at most 2).
            drillStep(before);
            server.Advance(passSeconds);
            if (host) host->Update(wallNow(), *serverUdp);
            if (server.TickNumber() > before + 1) drillStep(before + 1);
            // How long the server's own work took (its ticks and the drill's edits): a pass over a
            // tick's length is a server hitch, which clients see as a growing input margin.
            const double busy = wallNow() - t;
            maxPassSeconds = std::max(maxPassSeconds, busy);
            if (server.TickNumber() > before) passBusy.Add(busy);
            slowPasses += busy > dt ? 1u : 0u;
            if (busy > 3.0 * dt)
                Log::Info("Server: a pass took {:.1f} ms at tick {} ({}){}", busy * 1000.0, server.TickNumber(),
                          server.TickNumber() > before ? std::format("{} tick(s)", server.TickNumber() - before) : std::string("no tick"),
                          drilledTick == before || drilledTick == before + 1 ? ", with a drill step" : "");
        } else {
            drillStep(server.TickNumber());
            server.Tick();
            clock += dt;
            passSeconds = dt;
        }
        serverLink.Flush();
        writeTimeline(passStart);
        stepClients(step);
        mostZones = std::max(mostZones, server.ZoneCount());
        eventDrillStep();
        siegeEventStep();
        for (size_t i = 0; splitDungeon > 0.0f && i < bots.size(); ++i)
            if (bots[i].bot && !bots[i].bot->GetClient().Goblins().goblins.empty()) ++goblinPasses[i];
        for (size_t i = 0; i < bots.size(); ++i) {
            if (!farWalker(i)) continue;
            FarEdit& f = farEdits[i];
            const net::BotPilot* pilot = bots[i].bot ? bots[i].bot->Pilot() : nullptr;
            if (f.recorded || pilot == nullptr || !pilot->TurnCastsDone()) continue;
            // Walkers of one group cast near each other: each box is hashed once every walker's casts are done.
            bool allDone = true;
            for (size_t j = 0; j < bots.size(); ++j)
                if (farWalker(j)) {
                    const net::BotPilot* other = bots[j].bot ? bots[j].bot->Pilot() : nullptr;
                    allDone = allDone && other != nullptr && other->TurnCastsDone();
                }
            if (!allDone) continue;
            const uint8_t slot = bots[i].bot->GetClient().Slot();
            if (f.doneTick == 0) {
                const std::optional<sim::PlayerState> st = server.GetPlayer(slot);
                if (!st) continue;
                f.doneTick = server.TickNumber();
                f.centre = voxel::VoxelToChunk(server.SimulationOf(slot).World().WorldToVoxel(glm::dvec3(st->position)));
                continue;
            }
            if (server.TickNumber() - f.doneTick < 180) continue;
            const glm::ivec2 rows = sim::RegionRows(server.Region());
            f.box = net::SyncBox{glm::ivec3(f.centre.x - 3, rows.x, f.centre.z - 3), glm::ivec3(7, rows.y - rows.x, 7)};
            f.hash = server.HashOver(f.box);
            f.recorded = true;
            Log::Info("World: bot {} cast at its far point, chunks ({}, {})..({}, {}): hash {:016x} ({} chunks, {})", i, f.box.min.x, f.box.min.z,
                      f.box.Max().x, f.box.Max().z, f.hash.hash, f.hash.solidChunks, f.hash.Complete() ? "loaded" : "NOT LOADED");
        }
        if (listen) {
            watchClients();
            // A status line every 10 s of a listening server.
            if (server.TickNumber() / 600 != lastReported) {
                lastReported = server.TickNumber() / 600;
                const net::ServerStats& st = server.Stats();
                // Stage 7a: no join log; the modified map is what a joiner may be sent.
                Log::Info("Server: tick {}, {} client(s), opSeq {}, {} modified chunks, backlog {:.1f} KiB, bulk {:.1f} KiB sent, {} casts "
                          "run ({} from players), {} snapshots sent",
                          server.TickNumber(), server.ClientCount(), server.LastOpSeq(), server.ModifiedChunks(),
                          static_cast<double>(server.BacklogBytes()) / 1024.0, static_cast<double>(st.bulkBytes) / 1024.0, st.castsRun,
                          st.castsFromInputs, st.snapshots);
            }
        }
        if (memory && server.TickNumber() / 600 != lastMemory) {
            lastMemory = server.TickNumber() / 600;
            logMemory();
        }
        if (!enet && realtime) std::this_thread::sleep_until(wallStart + std::chrono::duration<double>(clock));
    };
    nestedPass = pass;

    // [castle-8] --castle-drill's steps: 0 the walk in, 1 the claim and Muster, 2 the fight until the reset, 3 the walk out,
    // 4 done.
    int castleStep = 0;
    bool castleEntitiesChecked = false, castleEntitiesOk = true;
    uint32_t castleStepTick = 0;
    auto castleDrillStep = [&] {
        if (!castlePlan || castleStep >= 4) return;
        const uint32_t t = server.TickNumber();
        const uint32_t ez = server.EventZoneId();
        bool allDone = true, allIn = true;
        for (const BotClient& b : bots) {
            const bool playing = b.bot && b.bot->GetClient().State() == net::ClientState::Playing && b.bot->Pilot() != nullptr;
            allDone = allDone && playing && b.bot->Pilot()->Done();
            allIn = allIn && playing && ez != 0 && server.ZoneOfSlot(b.bot->GetClient().Slot()) == ez;
        }
        if (t % 1800 == 0)
            for (size_t i = 0; i < bots.size(); ++i) {
                const net::BotPilot* pilot = bots[i].bot ? bots[i].bot->Pilot() : nullptr;
                const std::optional<sim::PlayerState> st = bots[i].bot ? server.GetPlayer(bots[i].bot->GetClient().Slot()) : std::nullopt;
                if (pilot == nullptr || !st) continue;
                Log::Info("CastleDrill: step {}: bot {} at ({:.1f}, {:.1f}, {:.1f}) in zone {}, waypoint {}, {} reached, {} given up", castleStep, i,
                          st->position.x, st->position.y, st->position.z, server.ZoneOfSlot(bots[i].bot->GetClient().Slot()), pilot->WaypointIndex(),
                          pilot->WaypointsReached(), pilot->WaypointsGivenUp());
            }
        const glm::vec2 hall = 0.5f * (glm::vec2(castlePlan->hall.min.x, castlePlan->hall.min.z) + glm::vec2(castlePlan->hall.max.x, castlePlan->hall.max.z));
        const auto next = [&](const char* what) {
            ++castleStep;
            Log::Info("CastleDrill: {} at tick {} ({:.1f} s after the last step); {}", what, t, static_cast<double>(t - castleStepTick) / 60.0,
                      server.CastleWorldLine());
            castleStepTick = t;
        };
        if (castleStep <= 3 && allIn && !castleEntitiesChecked && server.QueuedCasts() == 0 && server.AwakeBodies() == 0) {
            // Once every member has every event and every chunk: each holds the event zone's bodies as the server does.
            bool caughtUp = true;
            for (const BotClient& b : bots) caughtUp = caughtUp && b.bot->GetClient().AppliedOpSeq() == server.LastOpSeq() && b.bot->GetClient().Synced();
            if (!caughtUp && t % 600 == 0)
                for (size_t i = 0; i < bots.size(); ++i)
                    Log::Info("CastleDrill: client {} at opSeq {} of {}, synced {} (chunks {}, {} not current); {} queued casts, {} awake bodies", i,
                              bots[i].bot->GetClient().AppliedOpSeq(), server.LastOpSeq(), bots[i].bot->GetClient().Synced(),
                              bots[i].bot->GetClient().Sync().Synced(), bots[i].bot->GetClient().Sync().NotCurrent(), server.QueuedCasts(), server.AwakeBodies());
            if (caughtUp) {
                castleEntitiesChecked = true;
                for (size_t i = 0; i < bots.size(); ++i) {
                    const net::Client& c = bots[i].bot->GetClient();
                    const net::EntityComparison e = net::CompareEntities(server.Entities(c.Slot()), c.Entities());
                    const bool agree = e.Agree(0.05f, 1.0e-3f, true);
                    castleEntitiesOk = castleEntitiesOk && agree && e.server > 0;
                    Log::Info("CastleDrill: entities of client {} in the event zone: {} - {}", i, e.Describe(), agree ? "agree" : "DIFFER");
                }
            }
        }
        if (castleStep == 0 && allDone && allIn) {
            // The claim: bot 0 stands in the hall (a teleport, as a respawn), the others stay at their attacker points.
            const uint8_t slot = bots[0].bot->GetClient().Slot();
            const voxel::WorldRayHit hit = server.SimulationOf(slot).World().Raycast(
                glm::dvec3(hall.x, static_cast<double>(castlePlan->hall.max.y) - 0.5, hall.y), glm::vec3(0.0f, -1.0f, 0.0f), 12.0f);
            const glm::vec3 feet(hall.x, hit.hit ? static_cast<float>(hit.position.y) + 0.05f : castlePlan->hall.min.y + 0.5f, hall.y);
            server.TeleportPlayer(slot, feet);
            bots[0].bot->SetWaypoints({hall}, false);
            next(std::format("every bot is at its attacker point in the event zone; bot 0 is put in the hall at ({:.1f}, {:.1f}, {:.1f})", feet.x,
                             feet.y, feet.z)
                     .c_str());
        } else if (castleStep == 1 && server.RoundState().phase == sim::RoundPhase::Live) {
            // A sortie: bot 0 (the defender) is put 14 m from bot 1 (an attacker) in the open, and both fight.
            const uint8_t s0 = bots[0].bot->GetClient().Slot(), s1 = bots.size() > 1 ? bots[1].bot->GetClient().Slot() : s0;
            const std::optional<sim::PlayerState> attacker = server.GetPlayer(s1);
            if (bots.size() > 1 && attacker) {
                const glm::vec2 a(attacker->position.x, attacker->position.z);
                const glm::vec2 out = a + 14.0f * glm::normalize(hall - a);
                const voxel::WorldRayHit hit = server.SimulationOf(s0).World().Raycast(glm::dvec3(out.x, attacker->position.y + 12.0, out.y),
                                                                                    glm::vec3(0.0f, -1.0f, 0.0f), 40.0f);
                server.TeleportPlayer(s0, glm::vec3(out.x, hit.hit ? static_cast<float>(hit.position.y) + 0.05f : attacker->position.y, out.y));
                bots[0].bot->SetWaypoints({out}, true);
                bots[1].bot->SetWaypoints({a}, true);
            }
            next("the round is Live: bot 0 makes a sortie 14 m from bot 1 and they fight");
        } else if (castleStep == 2 && server.CastleResets() >= 1) {
            const sim::RegionDesc& r = server.Region();
            const float chunk = static_cast<float>(voxel::kChunkSize) * r.terrain.voxelSize;
            const glm::vec2 mid = 0.5f * glm::vec2(r.playMinChunk + r.playMaxChunk) * chunk;
            for (size_t i = 0; i < bots.size(); ++i) {
                // A walk path from where it stands to the band's end of the way in (the event zone's world), then the way
                // in, the other way, and the village.
                std::vector<glm::vec2> back;
                const uint8_t slot = bots[i].bot->GetClient().Slot();
                const std::optional<sim::PlayerState> st = server.GetPlayer(slot);
                if (st && !castleWay.empty()) {
                    const voxel::World& w = server.SimulationOf(slot).World();
                    const glm::vec2 band = castleWay.back();
                    const voxel::WorldRayHit hit = w.Raycast(glm::dvec3(band.x, 120.0, band.y), glm::vec3(0.0f, -1.0f, 0.0f), 200.0f);
                    sim::WalkPathSettings ws;
                    ws.cell = 8;
                    ws.maxNodes = 400000;
                    ws.greed = 1.5f;
                    ws.reach = 3.0f;
                    const sim::WalkPath path = sim::FindWalkPath(w, *w.Materials(), st->position,
                                                                 glm::vec3(band.x, hit.hit ? static_cast<float>(hit.position.y) + 0.05f : st->position.y, band.y), ws);
                    for (size_t k = 8; k < path.points.size(); k += 8) back.push_back({path.points[k].x, path.points[k].z});
                    Log::Info("CastleDrill: bot {}'s way out from ({:.1f}, {:.1f}): {} ({:.0f} m, {} places)", i, st->position.x, st->position.z,
                              path.found ? "found" : "NOT FOUND", path.length, path.expanded);
                }
                back.insert(back.end(), castleWay.rbegin(), castleWay.rend());
                back.push_back(mid + glm::vec2(0.0f, 2.0f * static_cast<float>(i)));
                bots[i].bot->SetWaypoints(std::move(back), false);
            }
            next("Hollowkeep reset: every bot walks back to the village");
        } else if (castleStep == 3 && allDone) {
            bool anyIn = false;
            for (const BotClient& b : bots) anyIn = anyIn || server.ZoneOfSlot(b.bot->GetClient().Slot()) == ez;
            if (!anyIn) next("every bot is back in a world zone");
        }
    };
    auto castleBusy = [&] { return castlePlan && castleStep < 4 && server.TickNumber() < 108000; };

    // The per-chunk hash cache, warmed before anyone joins (a leave then hashes only what changed).
    {
        const auto t0 = std::chrono::steady_clock::now();
        (void)server.Hash();
        Log::Info("Server: window hashed in {:.1f} ms ({} chunk hashes cached)",
                  std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() * 1000.0, server.ChunkHashesComputed());
    }
    // --broken-chunk-candidate (stage 8): the chunk a vortex_bot --broken-chunk may break (tools/soak.sh).
    if (args.Has("--broken-chunk-candidate")) {
        glm::ivec3 c{0};
        std::string why;
        if (net::BrokenChunkCandidate(server, c, &why)) Log::Info("Broken chunk candidate: {},{},{}", c.x, c.y, c.z);
        else Log::Warn("Broken chunk candidate: none ({})", why);
    }
    if (rendezvous) {
        https = vortex::https::MakeCurlHttpsClient();
        std::random_device device;
        net::RendezvousHostSettings hs{{rendezvousUrl, *room, server.BuildHashValue(), net::kProtocolVersion},
                                       net::ResolveStunServers(natFlags.stun),
                                       natFlags.kinds,
                                       natFlags.given,
                                       net::LocalInterfaces(),
                                       serverUdp->Port(),
                                       static_cast<uint64_t>(device()) << 32 | device()};
        host = std::make_unique<net::RendezvousHost>(*https, std::move(hs), wallNow());
    }
    lastWall = wallNow();
    if (openEnded) {
        Log::Info("Server: waiting for clients ({}); {}", *sessionPath,
                  seconds > 0.0 ? std::format("stops after {:.0f} s", seconds)
                                : exitWhenEmpty ? std::string("stops when every client has left") : std::string("Ctrl-C stops it"));
        while (!g_Stop && !server.Failed()) {
            pass();
            if (seconds > 0.0 && wallNow() >= seconds) break;
            if (exitWhenEmpty && mostClients > 0 && server.ClientCount() == 0) break;
            // [wp-7] One round per session: with end_session the server ended it (every peer disconnected).
            if (server.SessionOver() && server.RoundState().phase == sim::RoundPhase::Ended && session.fight.endSession) break;
        }
    } else {
        // --walk-across, --walk-apart: the run lasts until the walkers are done too (at most 20 simulated minutes).
        // [world-2b2] --walk-apart: until both walkers are back.
        auto walking = [&] {
            const size_t walkers = walkAcross ? 1 : walkApart > 0.0f ? std::min<size_t>(bots.size(), 2) : splitDungeon > 0.0f ? bots.size() : 0;
            bool any = false;
            for (size_t i = 0; i < walkers; ++i)
                any = any || !bots[i].bot || !bots[i].bot->Pilot() || !bots[i].bot->Pilot()->Done();
            return any && server.TickNumber() < 72000;
        };
        // [wp-7] --until-round-end: until the round's Ended phase (the drain below then lets every bot catch up).
        auto roundOver = [&] { return server.RoundState().phase == sim::RoundPhase::Ended; };
        // The siege simulation without defenders: until every route bot is in the sanctum.
        auto siegeDone = [&] {
            if (siegeBots.empty() || siegeOpposed) return false;
            for (const BotClient& b : bots)
                if (!b.bot || !b.bot->Siege() || (!b.bot->Siege()->Defender() && b.bot->Siege()->ReachedTick() == 0)) return false;
            return true;
        };
        while ((untilRoundEnd ? !roundOver() : (server.TickNumber() < ticks || walking() || castleBusy() || bossBusy() || (puzzleBusy() && server.TickNumber() < 72000) || (!gangDone && server.TickNumber() < 36000))) && !g_Stop) {
            if (untilRoundEnd && server.TickNumber() >= ticks) break;
            if (siegeDone()) break;
            pass();
            castleDrillStep();
            puzzleStep();
            bossStep();
            gangStep();
            if (server.Failed()) break;          // the session has ended (logged); report and exit 1
            // [wp-7] With end_session the round's end ends the session: Tick does nothing more, so the tick
            // count never reaches --ticks (a run of --fight without --until-round-end waited for ever).
            if (server.SessionOver() && settings.session.fight.endSession) break;
        }
    }
    // --rendezvous: delete the room (2 s at most), then the HTTPS threads.
    if (host) {
        host->Close(wallNow());
        while (!host->Closed(wallNow())) {
            host->Update(wallNow(), *serverUdp);
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        host.reset();
        https.reset();
    }
    // Drain: the players stop, the queue empties and every client catches up (at most 10 s of time).
    draining = true;
    uint32_t drain = 0;
    auto settled = [&] {
        if (server.QueuedCasts() > 0) return false;
        // Stage 6: the replicated bodies come to rest too (the entity check compares rest poses).
        if (server.AwakeBodies() > 0) return false;
        // Stage 7a: and every bot is synced (its chunks current, no request out, its baseline in).
        for (const BotClient& bot : bots)
            if (!bot.bot || !bot.bot->GetSimulation() || bot.bot->GetClient().AppliedOpSeq() != server.LastOpSeq() || !bot.bot->GetClient().Synced())
                return false;
        // A correction in the last ticks needs one more snapshot: the final error is judged after it.
        for (const BotClient& bot : bots)
            if (const net::PredictionStats& p = bot.bot->GetClient().Prediction(); p.compared > 0 && p.lastError > net::BotGates{}.maxFinalError) return false;
        return true;
    };
    const uint32_t drainStart = server.TickNumber();
    const double drainWall = wallNow();
    // A moving client window (--client-window) may still be generating its far (cave) chunks when the
    // walk ends (a bot's workers, not its ticks, decide how long): its drain goes on while a bot's
    // world has chunks to load, up to two minutes of wall clock.
    // A bot in server terrain mode (stage 7b M-b) receives its whole window as bulk (megabytes, paced):
    // its drain goes on while it is not synced, up to three minutes of wall clock and 30 simulated.
    bool loadingLeft = clientWindow > 0;
    bool terrainLeft = true;
    auto drainMore = [&] {
        if (server.TickNumber() - drainStart < 600) return true;
        if ((server.TickNumber() - drainStart) % 60 == 0) {
            terrainLeft = false;
            for (const BotClient& bot : bots)
                if (bot.bot && bot.bot->GetSimulation() && bot.bot->GetClient().TerrainMode() && !bot.bot->GetClient().Synced()) terrainLeft = true;
        }
        if (terrainLeft && wallNow() - drainWall <= 180.0 && server.TickNumber() - drainStart < 108000) return true;
        if (!loadingLeft || wallNow() - drainWall > 120.0) return false;
        if ((server.TickNumber() - drainStart) % 60 == 0) {
            loadingLeft = false;
            for (const BotClient& bot : bots)
                if (bot.bot && bot.bot->GetSimulation() && bot.bot->GetSimulation()->World().Stats().pendingChunks > 0) loadingLeft = true;
        }
        return true;
    };
    // Ctrl-C skips it (and fails the run: the hashes were not compared after a drain).
    while (!openEnded && !g_Stop && !server.Failed() && !settled() && drainMore()) {
        pass();
        drain = server.TickNumber() - drainStart;
    }
    const bool interrupted = g_Stop && !openEnded;
    if (interrupted) Log::Warn("Server: stopped by a signal before the run ended: no drain, the run fails");
    const double wall = wallNow();

    // Report.
    const net::ServerStats& st = server.Stats();
    uint32_t kinds[3] = {0, 0, 0}, freed[3] = {0, 0, 0};
    uint32_t drillCast = 0;
    if (drill && server.Casts().size() >= settings.castRecordLimit)
        Log::Warn("Drill: the cast record is full ({} records): the oldest casts were dropped and the drill report below is off",
                  settings.castRecordLimit);
    for (size_t i = 0; i < server.Casts().size(); ++i) {
        const net::CastRecord& c = server.Casts()[i];
        if (c.player != 0) continue;           // a player's cast, not a drill step
        if (precastsRun > 0 && i < precastsRun) continue;   // --precasts, before the drill
        const uint32_t index = drillCast++;
        if (drill && index < drillSteps) {
            const int k = static_cast<int>(drill->Step(index).kind);
            ++kinds[k];
            const bool ok = k == 0 ? (c.inBoxIslands > 0 && c.crumbs > 0) : k == 1 ? c.facePieces > 0 : c.neckPieces > 0;
            freed[k] += ok ? 1u : 0u;
        }
    }
    Log::Info("Server: {} ticks ({} drain) in {:.2f} s wall, {} events / {:.1f} KiB ({} over the burst), {} casts run ({} rejected, {} "
              "past the budgets), work {} total / {} max per cast, waited for work on {} ticks, for bytes on {} ticks",
              server.TickNumber(), drain, wall, st.events, static_cast<double>(st.eventBytes) / 1024.0, st.oversizeEvents, st.castsRun,
              st.castsRejected, st.castsOverdue, st.castWork, st.maxCastWork, st.ticksWaitedForWork, st.ticksWaitedForBytes);
    Log::Info("Server: cast delay in ticks 0..6, 7+: {} {} {} {} {} {} {} {} (max {})", st.castDelay[0], st.castDelay[1], st.castDelay[2],
              st.castDelay[3], st.castDelay[4], st.castDelay[5], st.castDelay[6], st.castDelay[7], st.maxCastDelay);
    // Wall clock of the casts: logged only (shred.md R5), to see a miscalibrated work unit (est. 1 ms per 10 000).
    Log::Info("Server: cast wall time {:.1f} ms in all, {:.2f} ms max per cast, {:.2f} ms per 10 000 work units overall, {:.2f} max per cast",
              st.castSeconds * 1000.0, st.maxCastSeconds * 1000.0,
              st.castWork > 0 ? st.castSeconds * 1000.0 * 10000.0 / static_cast<double>(st.castWork) : 0.0, st.maxCastMsPer10k);
    Log::Info("Server: {} clients joined, {} left, {} refused, {} peers timed out, {} too slow, {} broken sync streams",
              st.clientsJoined, st.clientsDisconnected, st.clientsRefused, st.peersTimedOut, st.peersTooSlow, st.malformedRequests);
    Log::Info("Sync: {} modified chunks; {} window updates, {} acks marking {} chunks; {} ChunkData / {:.1f} KiB ({} dropped at dequeue), "
              "{} baseline entities / {:.1f} KiB ({} gone), {} chunk and {} model requests ({} ignored); bulk {:.1f} KiB, held {} times, "
              "window {:.1f}..{:.1f} KiB, {} over 16 KiB, {} past the window alone; {} near-set markers, {} repeated model requests; bulk "
              "work {:.1f} ms in all, at most {:.2f} ms in a tick",
              server.ModifiedChunks(), st.windowUpdates, st.windowAcks, st.ackedModified, st.chunkData,
              static_cast<double>(st.chunkDataBytes) / 1024.0, st.chunksDropped, st.baselineEntities, static_cast<double>(st.baselineBytes) / 1024.0,
              st.baselineDropped, st.chunkRequests, st.modelRequests, st.requestsIgnored, static_cast<double>(st.bulkBytes) / 1024.0, st.bulkHeld,
              static_cast<double>(st.minBulkWindow) / 1024.0, static_cast<double>(st.maxBulkWindow) / 1024.0, st.bulkOversize, st.bulkAlone,
              st.baselineNear, st.modelRequestRepeats, st.encodeSeconds * 1000.0, st.maxEncodeSecondsPerTick * 1000.0);
    if (drill)
        Log::Info("Drill: freed terrain in {}/{} mushroom, {}/{} bar, {}/{} neck-tower steps: {} Detach ({} in-box islands, {} face-flood "
                  "islands, {} neck releases), {} crumbs",
                  freed[0], kinds[0], freed[1], kinds[1], freed[2], kinds[2], st.islands, st.inBoxIslands, st.facePieces, st.neckPieces,
                  st.crumbs);
    Log::Info("Players: {} input packets ({} malformed), inputs {} queued / {} late / {} duplicate / {} too early; {} ticks repeated ({} "
              "stood), {} held; {} casts from inputs ({} from late inputs, {} refused by the cooldown, {} met no terrain at dequeue); {} snapshots, {:.1f} B each",
              st.inputPackets, st.malformedInputs, st.inputsQueued, st.inputsLate, st.inputsDuplicate, st.inputsTooEarly, st.ticksRepeated,
              st.ticksStood, st.heldTicks, st.castsFromInputs, st.castsFromLateInputs, st.castsOnCooldown, st.castsMissed, st.snapshots,
              st.snapshots ? static_cast<double>(st.snapshotBytes) / static_cast<double>(st.snapshots) : 0.0);
    const double tickSeconds = static_cast<double>(server.Simulation().FixedTimeStep());
    for (size_t i = 0; i < bots.size(); ++i) {
        if (!bots[i].bot) continue;              // never connected (reported below)
        Log::Info("{}", net::DescribeBotMovement(*bots[i].bot, tickSeconds));
        Log::Info("{}", net::DescribeBotObjects(*bots[i].bot));
    }
    {
        const sim::ReplicationStats& rs = server.Simulation().Replication().stats;
        Log::Info("Objects: {} server bodies from terrain pieces, {} object spawns, {} fragments as client rubble, {} models ({} let go "
                  "over the entity byte budget), {} rests, {} wakes, despawns {} destroyed / {} to rubble / {} broken; pieces: {} replicated, "
                  "{} over the tick budget, {} over the awake cap, {} over the byte budget, {} evicted ({} resting, {} awake), {} body "
                  "failures, at most {} live / {} awake; crates {} ({} refused); {} casts hit a body; entity events {:.1f} KiB; snapshots up "
                  "to {} B with {} bodies, {} bodies sent, {} left out",
                  st.detachBodies, st.objectSpawns, st.fragmentSpawns, st.objectModels, st.modelsToRubble, st.rests, st.wakes, st.despawns[1],
                  st.despawns[2], st.despawns[3], rs.pieces, rs.overTickBudget, rs.overAwakeCap, rs.overByteBudget,
                  rs.evictedResting + rs.evictedAwake, rs.evictedResting, rs.evictedAwake, rs.bodyFailures, rs.maxLive, rs.maxAwake, st.crates,
                  st.cratesRefused, st.castsAtBodies, static_cast<double>(st.entityEventBytes) / 1024.0, st.maxSnapshotBytes,
                  st.maxSnapshotBodies, st.bodySamples, st.bodiesLeftOut);
    }
    if (st.mechanisms > 0 || st.pickups > 0 || st.uses > 0) {
        Log::Info("Mechanisms: server: {} mechanisms, uses {} (refused {}), lead min {} max {}, moves {}, crushed {}, models over budget {}, "
                  "hits skipped {}",
                  st.mechanisms, st.uses, st.usesRefused, st.useLeadMin, st.useLeadMax, st.mechanismMoves, st.mechanismCrushed,
                  st.mechanismModelsOverBudget, st.mechanismHitsSkipped);
        const uint32_t autoDrops = st.releases[3] + st.releases[4] + st.releases[5] + st.releases[6];
        Log::Info("Hold: server: {} pickups, {} drops, {} throws, {} auto-drops (dead {}, gone {}, damaged {}, pinned {}), refused {}, echo "
                  "edges {}",
                  st.pickups, st.drops, st.throws, autoDrops, st.releases[3], st.releases[4], st.releases[5], st.releases[6], st.holdsRefused,
                  st.echoEdges);
    }
    Log::Info("Checks: server: {} hash checks ({} recent, {} modified, {} pristine entries), {} repairs requested / {} sent; {} entity "
              "checks, {} list requests ({} merged, {} lists delayed), {} lists / {:.1f} KiB; checks {:.2f} ms max per peer and tick, {:.1f} "
              "ms in all",
              st.hashChecksSent, st.hashCheckEntries[0], st.hashCheckEntries[1], st.hashCheckEntries[2], st.repairsRequested, st.repairsSent,
              st.entityChecksSent, st.entityListRequests, st.entityListsMerged, st.entityListsDelayed, st.entityListsSent,
              static_cast<double>(st.entityListBytes) / 1024.0, st.maxCheckSeconds * 1000.0, st.checkSeconds * 1000.0);
    if (st.terrainModePeers > 0)
        Log::Info("Terrain: server: {} peer(s) in server terrain mode, {} acks / {:.1f} KiB (entering chunks: {} uniform, {} data, {} packed "
                  "data), {} ChunkData / {:.2f} MiB to them; acks built in {:.2f} ms at most, {:.1f} ms in all (the {} step acks: {:.2f} ms "
                  "at most, {:.3f} ms on average); bulk queues sorted in {:.2f} ms at most, {:.1f} ms in all, {} queued chunks pruned (left "
                  "their window)",
                  st.terrainModePeers, st.terrainAcks, static_cast<double>(st.terrainAckBytes) / 1024.0, st.terrainUniform, st.terrainData,
                  st.terrainHidden, st.terrainChunkData, static_cast<double>(st.terrainChunkBytes) / (1024.0 * 1024.0),
                  st.maxTerrainAckSeconds * 1000.0, st.terrainAckSeconds * 1000.0, st.terrainStepAcks, st.maxTerrainStepAckSeconds * 1000.0,
                  st.terrainStepAcks > 0 ? st.terrainStepAckSeconds * 1000.0 / st.terrainStepAcks : 0.0, st.maxQueueSortSeconds * 1000.0,
                  st.queueSortSeconds * 1000.0,
                  st.queuePruned);
    Log::Info("Ticks: server: {} ticks, {:.2f} ms on average, p50 under {:.2f} ms, p99 under {:.2f} ms, {:.2f} ms at most, {} over 16.7 ms "
              "(wall clock; in-process bots share its cores); {} join ticks {:.2f} ms at most ({} colliders cooked in one at most), {} "
              "first-window ticks {:.2f} ms at most, {} leave ticks {:.2f} ms at most; spawn colliders {} built at start in {:.1f} ms",
              st.ticksTimed, st.ticksTimed > 0 ? st.tickSeconds * 1000.0 / st.ticksTimed : 0.0, st.TickPercentile(0.50) * 1000.0,
              st.TickPercentile(0.99) * 1000.0, st.maxTickSeconds * 1000.0, st.ticksOverBudget, st.helloTicks, st.maxHelloTickSeconds * 1000.0,
              st.maxHelloTickCooks, st.firstWindowTicks, st.maxFirstWindowTickSeconds * 1000.0, st.leaveTicks, st.maxLeaveTickSeconds * 1000.0,
              st.spawnColliders, st.spawnColliderSeconds * 1000.0);
    {
        // design/cleanup.md P0: where the tick time goes, over every tick and over the ticks above 16.7 ms.
        std::string phases;
        for (size_t i = 0; i < net::ServerStats::kTickPhases; ++i) {
            phases += std::format("{}{} {:.1f} / {:.1f} / {:.2f}", i == 0 ? "" : ", ", net::ServerStats::kTickPhaseNames[i],
                                  st.phaseSeconds[i] * 1000.0, st.phaseSlowSeconds[i] * 1000.0, st.phaseMaxSeconds[i] * 1000.0);
        }
        Log::Info("Ticks: phases in ms (all ticks / the {} ticks over 16.7 ms / the largest one): {}", st.ticksOverBudget, phases);
    }
    {
        // Stage 8: the histograms that replace the design's estimates (networking.md "Stage 8 measurements").
        const auto pct = [](const auto& h, double f) { return net::ServerStats::HistogramPercentile(h, f); };
        Log::Info("Server: cast cost per 10 000 work units p50 under {:.1f} ms, p99 under {:.1f} ms, {:.2f} ms at most; cast delay p50 / p99 "
                  "from the histogram above; snapshots p50 under {} B, p99 under {} B, {} B at most, {} bodies at most; bulk in flight to one "
                  "peer at most {:.1f} KiB, largest bulk message {:.1f} KiB",
                  pct(st.castCostHistogram, 0.5) * 0.1, pct(st.castCostHistogram, 0.99) * 0.1, st.maxCastMsPer10k,
                  pct(st.snapshotHistogram, 0.5) * 64, pct(st.snapshotHistogram, 0.99) * 64, st.maxSnapshotBytes, st.maxSnapshotBodies,
                  static_cast<double>(st.maxBulkInFlight) / 1024.0, static_cast<double>(st.maxBulkMessage) / 1024.0);
        std::string kinds;
        static constexpr std::pair<int, const char*> kKinds[] = {{1, "CarveSphere"}, {2, "FillSphere"}, {3, "SwapSphere"}, {4, "FillBox"},
                                                                 {5, "Detach"},    {6, "ClearMask"},    {32, "EntitySpawn"}, {33, "EntityDespawn"},
                                                                 {34, "EntityRest"}, {35, "ObjectModel"}, {36, "EntityWake"},
                                                                 {37, "MechanismMove"}, {41, "EntityHold"}, {42, "EntityRelease"}};
        for (const auto& [k, name] : kKinds) {
            if (st.eventsByKind[k] == 0) continue;
            kinds += std::format("{}{} {} / {:.1f} B avg / {} B max", kinds.empty() ? "" : ", ", name, st.eventsByKind[k],
                                 static_cast<double>(st.eventBytesByKind[k]) / st.eventsByKind[k], st.maxEventBytesByKind[k]);
        }
        Log::Info("Server: events by kind: {}", kinds);
    }
    if (memory) logMemory();
    const voxel::WorldStats ws = server.Simulation().World().Stats();
    Log::Info("Server: world {} dense / {} packed chunks, {:.1f} MiB RLE, store {} / {} slots, search errors {}, incomplete ops {}, "
              "{} ops and {} searches met chunks not loaded in their zone, RSS {:.0f} MiB (all simulations of this process)",
              ws.denseChunks, ws.packedChunks, static_cast<double>(ws.packedBytes) / (1024.0 * 1024.0),
              server.Simulation().Chunks().UsedCount(), server.Simulation().Chunks().Capacity(), st.searchErrors, st.incompleteOps,
              st.opsRefusedNotLoaded, st.searchesNotLoaded, net::ResidentMiB());

    const voxel::WorldHashResult sh = server.Hash();
    bool ok = !server.Failed() && sh.Complete() && !interrupted;
    // The entity check (stage 6): the same NetIds and models on every side, the same rest state, rest
    // poses within 5 cm and 1 mrad (review of stage 6).
    const std::vector<net::EntityInfo> serverEntities = server.Entities();
    Log::Info("Entities: server {} object(s), {} awake, id hash {:016x}", serverEntities.size(), server.AwakeBodies(),
              net::EntityListHash(serverEntities));
    for (size_t i = 0; i < bots.size(); ++i) {
        if (!bots[i].bot || !bots[i].bot->GetSimulation()) continue;
        // [world-2b] The bodies of the sim zone that holds the bot's player.
        const uint8_t slot = bots[i].bot->GetClient().Slot();
        const net::EntityComparison c = net::CompareEntities(server.Entities(slot), PosedAtOneTick(server, slot, bots[i].bot->GetClient().Entities()));
        const bool agree = c.Agree(0.05f);
        ok = ok && agree;
        Log::Info("Entities: client {}: {} - {}", i, c.Describe(), agree ? "agree" : "DIFFERENT");
    }
    // [mech-1] The mechanisms' positions and the holds, the same on every bot.
    if (server.Stats().mechanisms > 0 || !puzzleSites.empty() || pilotSettings.useEveryTicks > 0 || pilotSettings.holdEveryTicks > 0)
        for (size_t i = 0; i < bots.size(); ++i) {
            if (!bots[i].bot || !bots[i].bot->GetSimulation()) continue;
            const net::Bot& bot = *bots[i].bot;
            const net::ClientStats& cs = bot.GetClient().Stats();
            const bool mechanisms = MechanismsAgree(server, bot);
            const bool holds = HoldsAgree(server, bot);
            ok = ok && mechanisms && holds;
            Log::Info("Mechanisms: bot {}: {} uses, {} refused, positions {}", i, bot.UsePresses(), bot.UsesRefused(),
                      mechanisms ? "agree" : "DIFFERENT");
            if (pilotSettings.throughDoors) Log::Info("Mechanisms: bot {}: {} doors walked through, {} not passed", i, bot.DoorPasses(), bot.DoorPassesFailed());
            Log::Info("Mechanisms: bot {}: late events {}, corrections at mechanisms {}", i, cs.mechanismLateEvents, cs.mechanismCorrections);
            Log::Info("Hold: bot {}: {} pickups, {} drops, {} throws, {} refused, positions {} ({} errands given up)", i, cs.holdsConfirmed,
                      bot.Drops(), bot.Throws(), cs.holdRefused, holds ? "agree" : "DIFFERENT", bot.ErrandsGivenUp());
        }
    // What every client that drained must have reached (tools/session-check.sh compares against it).
    Log::Info("Session: server ends at opSeq {}, tick {}, world hash {:016x} ({} chunks)", server.LastOpSeq(), server.TickNumber(), sh.hash,
              sh.solidChunks);
    logEntities();
    std::string hashes = std::format("server {:016x} ({} chunks)", sh.hash, sh.solidChunks);
    for (size_t i = 0; i < bots.size(); ++i) {
        const BotClient& bot = bots[i];
        if (!bot.bot) {
            Log::Error("Client {}: never connected", i);
            ok = false;
            continue;
        }
        const net::Client& client = bot.bot->GetClient();
        sim::Simulation* simulation = bot.bot->GetSimulation();
        const voxel::WorldHashResult ch = client.Hash();
        const net::ClientStats& cs = client.Stats();
        // Stage 7a: compared over the bot's sync box (its window inside the server's) at the same opSeq,
        // once it is synced; for a fixed-window bot that box is the region's window.
        const voxel::WorldHashResult sb = server.Hash(client.SyncWindow());
        const bool equal = simulation && client.Synced() && ch.Complete() && sb.Complete() && ch.hash == sb.hash &&
                           client.AppliedOpSeq() == server.LastOpSeq();
        ok = ok && equal;
        Log::Info("Client {}: {} at opSeq {} / {}, joined at opSeq {}, {} events / {:.1f} KiB, {} duplicates, {} probe mismatches, {} skipped / "
                  "{} unsynced chunks, hash {:016x} {}",
                  i, simulation ? "attached" : "not attached", client.AppliedOpSeq(), server.LastOpSeq(), client.JoinOpSeq(), cs.eventsApplied,
                  static_cast<double>(cs.eventBytes) / 1024.0, cs.duplicateEvents, cs.probeMismatches, cs.skippedChunks, cs.unsyncedChunks, ch.hash,
                  equal ? "equal" : "DIFFERENT");
        if (simulation && ch.hash != sb.hash) LogDifferingChunks(server, client.SyncWindow(), simulation->World(), i);
        Log::Info("{}", net::DescribeBotJoin(*bot.bot, tickSeconds));
        {
            // Event latency (server ticks from an event being made to this bot applying it), for the
            // events made while some bot was joining (connected, its join data not in yet) and for all.
            const auto duringJoin = [&bots](uint32_t made) {
                for (const BotClient& b : bots)
                    if (b.connected && made >= b.connectTick && (b.syncTick == 0 || made < b.syncTick)) return true;
                return false;
            };
            std::vector<uint32_t> joinLat, allLat;
            for (const auto& [opSeq, applied] : bot.bot->Applied()) {
                if (opSeq == 0 || opSeq > madeAt.size()) continue;
                const uint32_t made = madeAt[opSeq - 1];
                const uint32_t latency = static_cast<uint32_t>(applied) - made;
                allLat.push_back(latency);
                if (duringJoin(made)) joinLat.push_back(latency);
            }
            const auto maxOf = [](const std::vector<uint32_t>& v) { return v.empty() ? 0u : *std::max_element(v.begin(), v.end()); };
            std::string joins;
            for (size_t j = 0; j < bots.size(); ++j)
                if (bots[j].connected)
                    joins += std::format("{}bot {} {}..{}", joins.empty() ? "" : ", ", j, bots[j].connectTick,
                                         bots[j].syncTick != 0 ? std::to_string(bots[j].syncTick) : std::string("not synced"));
            const bool latencyOk = maxJoinP99 == 0 || P99(joinLat) < maxJoinP99;     // under N ticks, as the unit test (recheck of 7a, 6)
            ok = ok && latencyOk;
            Log::Info("Latency: bot {}: events made during joins ({}): p99 {} ticks ({:.0f} ms), max {} over {} events; all events: p99 {} "
                      "ticks ({:.0f} ms), max {} over {}{}",
                      i, joins, P99(joinLat), P99(joinLat) * tickSeconds * 1000.0, maxOf(joinLat), joinLat.size(), P99(allLat),
                      P99(allLat) * tickSeconds * 1000.0, maxOf(allLat), allLat.size(),
                      latencyOk ? std::string() : std::format(" - NOT UNDER --max-join-p99-ticks {}", maxJoinP99));
        }
        {
            // Stage 7b / 8: the bot's own verdict (net::JudgeBot): no check found a difference no fault
            // made, the injected faults were found and repaired, the store gate, the checks ran. The
            // in-process bots join late in short runs: at least one check of each kind.
            net::BotGates gates;
            gates.maxStillSeconds = net::kWalkerMaxStillSeconds;   // a --walk-across walker that snags (G13)
            gates.maxDetourShare = net::kWalkerMaxDetourShare;
            gates.maxConfinedSeconds = net::kWalkerMaxConfinedSeconds;
            if (bossSeconds > 0) gates.maxRejectedCastShare = 0.2f;   // a party that shoots where the server refuses it
            const net::BotVerdict v = net::JudgeBot(*bot.bot, gates);
            ok = ok && v.ok;
            std::string reasons;
            for (const std::string& r : v.reasons) reasons += (reasons.empty() ? "" : "; ") + r;
            Log::Info("Checks: bot {}: {}{}{}", i, net::DescribeChecks(client), v.checksNote, v.ok ? "" : " - FAILED: " + reasons);
            if (client.TerrainMode()) {
                // Packing follows the server's (review of stage 7b): over the bot's sync box, a chunk the
                // server shows (Dense) must never be packed here (it would be drawn as a solid block);
                // resident here while packed there is the conservative side (near the player, or shown
                // after an operation near it).
                uint32_t packedShown = 0, residentHidden = 0;
                if (simulation) {
                    const voxel::World& sw = server.SimulationOf(client.Slot()).World();
                    const voxel::World& cw = simulation->World();
                    const net::SyncBox sbx = client.SyncWindow();
                    for (int z = sbx.min.z; z < sbx.Max().z; ++z)
                        for (int y = sbx.min.y; y < sbx.Max().y; ++y)
                            for (int x = sbx.min.x; x < sbx.Max().x; ++x) {
                                const voxel::CellState there = sw.StateOf({x, y, z}), here = cw.StateOf({x, y, z});
                                packedShown += there == voxel::CellState::Dense && here == voxel::CellState::Packed ? 1u : 0u;
                                residentHidden += there == voxel::CellState::Packed && here == voxel::CellState::Dense ? 1u : 0u;
                            }
                }
                if (packedShown > 0) ok = false;
                Log::Info("Terrain: bot {} packing: {} chunk(s) the server shows packed here{}, {} resident here that the server packs", i,
                          packedShown, packedShown > 0 ? " - DRAWN AS SOLID BLOCKS" : "", residentHidden);
                const net::TerrainPeerCost t = server.TerrainCost(client.Slot());
                const double perStep = t.steps > 0 ? static_cast<double>(t.stepBytes) / static_cast<double>(t.steps) / 1024.0 : 0.0;
                const auto avgKiB = [&t](size_t k) {
                    return t.ackSteps[k] > 0 ? static_cast<double>(t.ackStepBytes[k]) / static_cast<double>(t.ackSteps[k]) / 1024.0 : 0.0;
                };
                Log::Info("Terrain: bot {}: {}; server: join ack {:.1f} KiB + {} ChunkData / {:.2f} MiB ({} uniform chunks in the ack), {} "
                          "window steps, ack + data {:.1f} KiB per step on average, {:.1f} KiB at most, {} chunks still queued ({} at most, {} "
                          "outside its window); step acks (events channel) along x {} / {:.2f} KiB on average / {:.2f} KiB at most, along z {} "
                          "/ {:.2f} / {:.2f}, both {} / {:.2f} / {:.2f}; store at most {} slots",
                          i, net::DescribeTerrainMode(client), static_cast<double>(t.joinAckBytes) / 1024.0, t.joinChunks,
                          static_cast<double>(t.joinDataBytes) / (1024.0 * 1024.0), t.joinUniform, t.steps, perStep,
                          static_cast<double>(t.maxStepBytes) / 1024.0, t.queuedChunks, t.maxQueuedChunks, t.queuedOutsideWindow,
                          t.ackSteps[0], avgKiB(0), static_cast<double>(t.maxAckStepBytes[0]) / 1024.0, t.ackSteps[1], avgKiB(1),
                          static_cast<double>(t.maxAckStepBytes[1]) / 1024.0, t.ackSteps[2], avgKiB(2),
                          static_cast<double>(t.maxAckStepBytes[2]) / 1024.0, cs.maxStoreUsed);
            }
        }
        for (const std::string& line : net::DescribeBotWindow(*bot.bot)) Log::Info("{}", line);
        // The server's hash over the bot's sync box beside it (the region's hash for a fixed window).
        hashes += std::format(", client {} {:016x} (server {:016x} over its sync box)", i, ch.hash, sb.hash);
        if (bot.udp)
            Log::Info("Client {} UDP: {} of {} datagrams dropped on receive, RTT {:.1f} ms, {} messages sent / {} received", i,
                      bot.udp->Stats().datagramsDropped, bot.udp->Stats().datagramsReceived, bot.udp->RoundTripSeconds(1) * 1000.0,
                      bot.udp->Stats().messagesSent, bot.udp->Stats().messagesReceived);
    }
    if (serverUdp) {
        // The pass covers the server's ticks and the drill's rebuilds (net::RunDrillStep: FillBox and crates,
        // applied between ticks); Ticks: server: covers only Server::Tick (the casts run there).
        const net::Percentiles pp = passBusy.Summary();
        Log::Info("Server: longest pass {:.1f} ms of server work (ticks and drill edits), {} pass(es) longer than a tick; passes that ran a "
                  "tick: p50 {:.2f} ms, p99 {:.2f} ms over {}",
                  maxPassSeconds * 1000.0, slowPasses, pp.p50 * 1000.0, pp.p99 * 1000.0, pp.count);
    }
    if (serverUdp)
        Log::Info("Server UDP: {} of {} datagrams dropped on receive, {} messages sent / {} received, {:.1f} KiB sent", serverUdp->Stats().datagramsDropped,
                  serverUdp->Stats().datagramsReceived, serverUdp->Stats().messagesSent, serverUdp->Stats().messagesReceived,
                  static_cast<double>(serverUdp->Stats().bytesSent) / 1024.0);
    if (const std::optional<std::string> out = args.Get("--hash-out")) {
        std::ofstream file(*out);
        file << hashes << "\n";
    }
    // [mag-2] Spells and zones (magic.md): what the server cast, scheduled and announced.
    if (server.Stats().spellCasts + server.Stats().spellsRefused > 0) {
        Log::Info("{}", server.MagicLine());
        Log::Info("{}", server.ZonesLine());
    }
    // [chr-3] The goblins (characters.md "Goblins"): what they did; --min-goblin-kills K fails a run with fewer kills.
    bool goblinsOk = true;
    if (const std::string line = server.GoblinLine(); !line.empty()) {
        Log::Info("{}", line);
        const uint32_t minKills = static_cast<uint32_t>(Number(args, "--min-goblin-kills", 0));
        if (server.Stats().goblinKills < minKills) {
            Log::Error("Goblins: {} kills, fewer than --min-goblin-kills {}", server.Stats().goblinKills, minKills);
            goblinsOk = false;
        }
    }
    // [foe-3] The gang (enemies.md "[foe-3] and [foe-4]: the roving gang of smugglers"): what it did.
    if (const std::string line = server.GangLine(); !line.empty()) Log::Info("{}", line);
    if (const std::string line = server.BossLine(); !line.empty()) Log::Info("{}", line);
    if (bossBusy()) bossOk = false;
    // [wp-7] The fight (fight.md "Rules"): what it did, and --until-round-end / --require-winner.
    bool fightOk = true;
    if (session.fight.Active()) {
        Log::Info("{}", server.FightLine());
        const sim::Round& round = server.RoundState();
        if (untilRoundEnd && round.phase != sim::RoundPhase::Ended) {
            Log::Error("Round: not over after {} ticks", ticks);
            fightOk = false;
        } else if (requireWinner && round.winner != 1 && round.winner != 2) {
            Log::Error("Round: no winner ({}) and --require-winner", round.winner == sim::kDraw ? "a draw" : "not decided");
            fightOk = false;
        }
        for (size_t i = 0; i < bots.size(); ++i)
            if (bots[i].bot && bots[i].bot->Pilot())
                Log::Info("Fight: bot {} (slot {}, team {}): {} casts at enemies, {} kills, {} deaths", i, bots[i].bot->GetClient().Slot(),
                          server.Fighter(bots[i].bot->GetClient().Slot()).team, bots[i].bot->Pilot()->FightCasts(),
                          server.Fighter(bots[i].bot->GetClient().Slot()).kills, server.Fighter(bots[i].bot->GetClient().Slot()).deaths);
    }
    // [world-2a] A moving window: its line, and the precasts' edits are there again (they left with the window and came back).
    bool worldOk = true;
    if (!server.WorldLine().empty()) Log::Info("{}", server.WorldLine());
    if (const std::string doors = server.DoorLine(); !doors.empty()) Log::Info("{}", doors);
    if (const std::string traps = server.TrapLine(); !traps.empty()) Log::Info("{}", traps);
    if (!puzzleSites.empty()) {
        Log::Info("{}", server.PuzzleLine());
        puzzlesOk = puzzlesOk && !puzzleBusy();
        Log::Info("Puzzle: bots: {} of {} solved{}", puzzlesSolved, puzzleSites.size(), puzzlesOk ? "" : ", the run fails");
        worldOk = worldOk && puzzlesOk;
    }
    if (const std::string quests = server.QuestLine(); !quests.empty()) Log::Info("{}", quests);
    worldOk = worldOk && bossOk;
    if (botGang) worldOk = worldOk && gangDone && gangOk;
    if (botQuests) worldOk = worldOk && questsDone && questsOk && !puzzleBusy();
    // [castle-8] The event's line, and --castle-drill went through every step.
    if (!server.CastleWorldLine().empty()) Log::Info("{}", server.CastleWorldLine());
    if (castlePlan && castleStep < 4) {
        Log::Error("CastleDrill: stopped at step {} of 4 at tick {}", castleStep, server.TickNumber());
        worldOk = false;
    }
    if (castlePlan && (!castleEntitiesChecked || !castleEntitiesOk)) {
        Log::Error("CastleDrill: the event zone's entities {}", castleEntitiesChecked ? "differ on a client" : "were never compared");
        worldOk = false;
    }
    if (spawnBox) {
        const voxel::WorldHashResult again = server.HashOver(*spawnBox);
        const bool healed = session.idleRegenTicks != 0 && again.Complete() && spawnPristine.Complete() && again.hash == spawnPristine.hash &&
                            again.solidChunks == spawnPristine.solidChunks && spawnPristine.hash != spawnHash.hash;
        if (healed) {
            // [world-5] The bots were away longer than the idle time: the village's precasts got their chunks back from the
            // generator (open-world.md "Idle regeneration").
            Log::Info("World: the precasts' chunks healed: hash {:016x} ({} chunks), as before the casts", again.hash, again.solidChunks);
        } else if (again.Complete() && spawnHash.Complete() && again.hash == spawnHash.hash && again.solidChunks == spawnHash.solidChunks) {
            Log::Info("World: the precasts' edits came back: hash {:016x} ({} chunks)", again.hash, again.solidChunks);
        } else {
            Log::Error("World: the precasts' chunks hash {:016x} ({} chunks) at the end, {:016x} ({} chunks) after the casts", again.hash,
                       again.solidChunks, spawnHash.hash, spawnHash.solidChunks);
            worldOk = false;
        }
    }
    // [world-2b] Sim zones: how many there were at most, and every edited chunk the same in every zone that holds it
    // and in the edit store.
    if (session.zoneWindowChunks != 0) {
        const net::ZoneCopies copies = server.CompareZoneCopies();
        Log::Info("World: zones at most {}, {} at the end, {} moves; zone copies: {} edited chunks, {} copies compared, {} differ", mostZones,
                  server.ZoneCount(), server.ZoneMoves(), copies.chunks, copies.copies, copies.differ);
        if (copies.differ != 0) worldOk = false;
        for (size_t i = 0; i < bots.size(); ++i) {
            if (!farWalker(i)) continue;
            const FarEdit& f = farEdits[i];
            if (!f.recorded) {
                Log::Error("World: bot {} made no far edits (it never finished its casts at its far point)", i);
                worldOk = false;
                continue;
            }
            const voxel::WorldHashResult again = server.StoredHash(f.box);
            const bool same = f.hash.Complete() && again.Complete() && again.hash == f.hash.hash && again.solidChunks == f.hash.solidChunks;
            if (same) {
                Log::Info("World: bot {}'s far edits came back from the edit store: hash {:016x} ({} chunks)", i, again.hash, again.solidChunks);
            } else {
                Log::Error("World: bot {}'s far edits hash {:016x} ({} chunks) from the edit store, {:016x} ({} chunks) after the casts", i,
                           again.hash, again.solidChunks, f.hash.hash, f.hash.solidChunks);
                worldOk = false;
            }
        }
    }
    // [world-2b2] --split-dungeon: the goblins reach only the group in their sim zone (the fighters), never the walkers.
    if (splitDungeon > 0.0f) {
        uint64_t fighterPasses = 0, walkerPasses = 0;
        for (size_t i = 0; i < bots.size(); ++i) {
            const bool fighter = !farWalker(i);
            (fighter ? fighterPasses : walkerPasses) += goblinPasses[i];
            Log::Info("World: bot {} ({}) drew goblins in {} passes, {} GoblinStates", i, fighter ? "dungeon" : "walker", goblinPasses[i],
                      bots[i].bot ? bots[i].bot->GetClient().GoblinMessages() : 0u);
        }
        if (fighterPasses == 0 || walkerPasses != 0) {
            Log::Error("World: goblins drawn by the dungeon group in {} passes and by the walkers in {} (want > 0 and 0)", fighterPasses,
                       walkerPasses);
            worldOk = false;
        }
    }
    // [world-4] --bot-party: every bot ends in a party.
    bool partyOk = true;
    if (args.Has("--bot-party")) {
        uint32_t inParty = 0;
        for (const BotClient& b : bots)
            if (b.bot && !b.bot->GetClient().Party().members.empty()) ++inParty;
        Log::Info("Party: {} invites, {} joins, {} damage events blocked; {} of {} bots in a party", server.Stats().partyInvites,
                  server.Stats().partyJoins, server.Stats().partyDamageBlocked, inParty, bots.size());
        if (server.Stats().partyJoins == 0 || inParty != bots.size()) {
            Log::Error("Party: --bot-party and {} of {} bots in a party", inParty, bots.size());
            partyOk = false;
        }
    }
    // The siege simulation's lines (castle-siege.md "Log lines"): each route bot's end, the run's result.
    bool siegeOk = true;
    if (!siegeBots.empty()) {
        for (size_t i = 0; i < bots.size(); ++i) {
            const net::SiegePilot* p = bots[i].bot ? bots[i].bot->Siege() : nullptr;
            if (p == nullptr) {
                Log::Error("SiegeSim: bot {} has no siege pilot", i);
                siegeOk = false;
                continue;
            }
            if (p->Defender()) continue;
            g_SiegeResults.push_back({p->RouteName(), p->ReachedTick() != 0, static_cast<double>(p->ReachedTick()) / 60.0, p->Counters().deaths});
            if (p->ReachedTick() == 0) {
                Log::Info("SiegeSim: bot {} route {}: not in the sanctum after {:.1f} s (at '{}', blasts {}, fireballs {}, stairs {}, deaths {})", i,
                          p->RouteName(), static_cast<double>(p->Ticks()) / 60.0, p->StepName(), p->Counters().blasts, p->Counters().fireballs,
                          p->Counters().stairs, p->Counters().deaths);
                if (!siegeOpposed) siegeOk = false;
            }
        }
        const sim::Round& round = server.RoundState();
        const double end = static_cast<double>(server.TickNumber()) / 60.0;
        if (siegeOpposed) {
            const char* how = round.end == sim::RoundEnd::Held ? "held"
                              : round.end == sim::RoundEnd::Time ? "time"
                              : round.end == sim::RoundEnd::Forfeit ? "forfeit"
                              : round.end == sim::RoundEnd::Broken  ? "broken"
                                                                     : "none";
            const char* who = round.winner == sim::kSiegeAttackers ? "attackers" : round.winner == sim::kSiegeDefenders ? "defenders" : "nobody";
            Log::Info("SiegeSim: run {}: {} by {} at {:.1f} s", run, who, how, end);
            g_SiegeWins.push_back(round.winner);
            g_SiegeEnds.push_back(round.end);
            if (session.fight.castleEvent) {
                // [castle-7] The compass marks the run made, by kind (castle-siege.md "Siege compass").
                const std::array<uint32_t, 8>& m = server.Stats().siegeMarks;
                Log::Info("SiegeSim: marks run {}: breach {}, spawn {}, ward {}, gate {}, plug {}, digging {}, point lost {}", run, m[1], m[2], m[3], m[4],
                          m[5], m[6], m[7]);
            }
        } else {
            Log::Info("SiegeSim: run {}: unopposed, {} at {:.1f} s", run, siegeOk ? "every route in the sanctum" : "a route short", end);
        }
    }
    Log::Info("Session: {} ({})", ok ? "hashes equal" : "FAILED", hashes);
    return ok && fightOk && partyOk && worldOk && goblinsOk && siegeOk ? 0 : 1;
}

int main(int argc, char** argv) {
    const CommandLine args(argc, argv);
    // A matrix of siege specs (SPEC1|SPEC2...) runs each once unless --runs says otherwise.
    const uint32_t specs = static_cast<uint32_t>(SplitSpecs(args.GetString("--siege-sim", "")).size());
    const uint32_t runs = std::max<uint32_t>(1, static_cast<uint32_t>(Number(args, "--runs", std::max<uint32_t>(specs, 1))));
    int worst = 0;
    for (uint32_t run = 0; run < runs && !g_Stop; ++run) {
        const int rc = RunServer(argc, argv, run);
        worst = std::max(worst, rc);
        if (rc == 2) break;
    }
    // The siege simulation's summary over the runs (castle-siege.md "Log lines").
    if (!g_SiegeResults.empty()) {
        std::vector<std::string> names;
        for (const SiegeResult& r : g_SiegeResults)
            if (std::find(names.begin(), names.end(), r.route) == names.end()) names.push_back(r.route);
        for (const std::string& name : names) {
            std::vector<double> times;
            uint32_t n = 0, deaths = 0;
            for (const SiegeResult& r : g_SiegeResults) {
                if (r.route != name) continue;
                ++n;
                deaths += r.deaths;
                if (r.reached) times.push_back(r.seconds);
            }
            std::sort(times.begin(), times.end());
            const double median = times.empty() ? 0.0 : times[times.size() / 2];
            const double p90 = times.empty() ? 0.0 : times[std::min(times.size() - 1, times.size() * 9 / 10)];
            Log::Info("SiegeSim: summary: route {}: reached {} of {} runs, median {:.1f} s, p90 {:.1f} s, deaths {}", name, times.size(), n,
                      median, p90, deaths);
        }
        if (!g_SiegeWins.empty()) {
            uint32_t att = 0, def = 0;
            for (const sim::TeamId w : g_SiegeWins) {
                att += w == sim::kSiegeAttackers ? 1u : 0u;
                def += w == sim::kSiegeDefenders ? 1u : 0u;
            }
            Log::Info("SiegeSim: summary: {}: attackers won {} of {}, defenders {} of {}", args.GetString("--siege-sim", ""), att,
                      g_SiegeWins.size(), def, g_SiegeWins.size());
            // Each way a siege ends (castle-siege.md "Win conditions"): the siege gate's matrix is to have each once.
            std::array<uint32_t, 5> ends{};   // held, time, broken, forfeit, none
            for (const sim::RoundEnd e : g_SiegeEnds)
                ++ends[e == sim::RoundEnd::Held ? 0 : e == sim::RoundEnd::Time ? 1 : e == sim::RoundEnd::Broken ? 2 : e == sim::RoundEnd::Forfeit ? 3 : 4];
            Log::Info("SiegeSim: summary: ends held {}, time {}, broken {}, forfeit {}, none {}", ends[0], ends[1], ends[2], ends[3], ends[4]);
        }
    }
    return worst;
}

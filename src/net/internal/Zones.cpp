module;

#include <glm/glm.hpp>

#include <algorithm>
#include <cstdint>
#include <map>
#include <numeric>
#include <span>
#include <vector>

module vortex.net;

import :zones;

namespace vortex::net {

    namespace {
        struct Linked {
            std::vector<size_t> members;  // indices into the sorted members
            int32_t players = 0;
            int32_t firstKey = 0;
        };

    }

    int32_t MaxClientWindowChunks(uint32_t serverWindowChunks, uint32_t zoneWindowChunks) {
        const int64_t window = zoneWindowChunks > 0 ? zoneWindowChunks : serverWindowChunks;
        if (window == 0) return 0;
        // window - 2 x (n / 2 + 1 + margin + 1) - 2 x slack >= room, so n <= window - 2 x (2 + margin) - 2 x slack - room.
        const ZoneRules rules;
        int64_t n = window - 2 * (2 + int64_t{sim::kServerWindowMarginChunks}) - 2 * int64_t{rules.followSlack} - kLoneZoneRoomChunks;
        // A moving server window without zones has no lone zone to keep room in: it holds the 48-chunk clients it always
        // held (the leash's own room may be small then).
        if (zoneWindowChunks == 0) n = std::max<int64_t>(n, 48);
        return static_cast<int32_t>(std::clamp<int64_t>(n - (n & 1), 2, 128));
    }

    std::vector<ZoneGroup> PlanZones(std::span<const ZoneMember> input, std::span<const ZoneInfo> zones, const ZoneRules& rules) {
        std::vector<ZoneMember> members(input.begin(), input.end());
        std::sort(members.begin(), members.end(), [](const ZoneMember& a, const ZoneMember& b) { return a.key < b.key; });
        const size_t n = members.size();
        // Complete linkage, in key order (the spawn first): a member joins the first group whose every member is within
        // the merge distance of it (the split distance for one in its own sim zone), so no group is wider than that and
        // the leash never holds anyone inside a group. The spawn's group (wide) uses the wide distances, every other
        // group the lone ones: two players who drift apart get two lone zones, never one wide zone.
        const auto linked = [&](size_t i, size_t j, bool spawnGroup) {
            if (members[i].held || members[j].held) return false;   // the leash would hold it: a group of its own
            const glm::ivec2 d = glm::abs(members[i].chunk - members[j].chunk);
            const bool together = members[i].zone != 0 && members[i].zone == members[j].zone;
            const int32_t split = spawnGroup ? rules.splitChunks : rules.loneSplitChunks;
            const int32_t merge = spawnGroup ? rules.mergeChunks : rules.loneMergeChunks;
            return std::max(d.x, d.y) <= (together ? split : merge);
        };
        const auto add = [&members](Linked& g, size_t i) {
            if (g.members.empty()) g.firstKey = members[i].key;
            g.members.push_back(i);
            g.players += members[i].key != kSpawnMember ? 1 : 0;
        };
        std::vector<Linked> groups;
        for (size_t i = 0; i < n; ++i) {
            Linked* home = nullptr;
            for (Linked& g : groups)
                if (std::all_of(g.members.begin(), g.members.end(), [&](size_t j) { return linked(i, j, members[g.members.front()].key == kSpawnMember); })) {
                    home = &g;
                    break;
                }
            if (home == nullptr) home = &groups.emplace_back();
            add(*home, i);
        }
        const auto box = [&members](const std::vector<size_t>& idx, glm::ivec2& lo, glm::ivec2& hi) {
            lo = hi = members[idx.front()].chunk;
            for (const size_t i : idx) {
                lo = glm::min(lo, members[i].chunk);
                hi = glm::max(hi, members[i].chunk);
            }
        };
        std::sort(groups.begin(), groups.end(), [](const Linked& a, const Linked& b) { return a.firstKey < b.firstKey; });
        const auto sizeOf = [&zones](uint32_t id) {
            for (const ZoneInfo& z : zones)
                if (z.id == id) return z.size;
            return 0;
        };
        // The spawn's group chooses first, then the groups with more players (then the lower first key).
        std::vector<size_t> order(groups.size());
        std::iota(order.begin(), order.end(), size_t{0});
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
            const bool sa = members[groups[a].members.front()].key == kSpawnMember;
            const bool sb = members[groups[b].members.front()].key == kSpawnMember;
            if (sa != sb) return sa;
            return groups[a].players > groups[b].players;
        });
        std::vector<ZoneGroup> out(groups.size());
        std::vector<uint32_t> taken;
        for (const size_t gi : order) {
            const Linked& g = groups[gi];
            ZoneGroup& z = out[gi];
            glm::ivec2 lo, hi;
            box(g.members, lo, hi);
            z.middle = lo + (hi - lo) / 2;
            bool spawn = false;
            std::map<uint32_t, int32_t> score;
            for (const size_t i : g.members) {
                z.keys.push_back(members[i].key);
                spawn = spawn || members[i].key == kSpawnMember;
                // A held member counts for no zone: it leaves the zone it shares to the others and gets a new one.
                if (members[i].zone != 0 && !members[i].held) score[members[i].zone] += members[i].key != kSpawnMember ? 2 : 1;
            }
            // The spawn's group and a group wider than a lone window holds need a wide zone.
            const glm::ivec2 extent = hi - lo;
            z.size = spawn || std::max(extent.x, extent.y) > rules.Capacity(rules.lone) - 2 * rules.followSlack ? rules.wide : rules.lone;
            uint32_t best = 0;
            int32_t bestScore = 0;
            // The spawn keeps its zone (a join lands there, loaded): the players who leave it get a new one.
            if (spawn) {
                for (const size_t i : g.members)
                    if (members[i].key == kSpawnMember && members[i].zone != 0 && sizeOf(members[i].zone) >= z.size) best = members[i].zone;
            }
            for (const auto& [id, s] : score) {
                if (best != 0) break;
                if (std::find(taken.begin(), taken.end(), id) != taken.end() || sizeOf(id) < z.size) continue;
                if (s > bestScore) {
                    best = id;
                    bestScore = s;
                }
            }
            z.zone = best;
            if (best != 0) {
                taken.push_back(best);
                z.size = sizeOf(best);
            }
        }
        return out;
    }
}

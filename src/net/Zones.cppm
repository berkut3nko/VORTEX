module;

#include <glm/glm.hpp>

#include <cstdint>
#include <span>
#include <vector>

export module vortex.net:zones;

// [world-2b] The grouping of a session server's sim zones (docs/design/open-world.md "Zones"): which members share a
// sim zone and which zone each group keeps or gets. Pure: the server applies the plan (Server::Impl::PlanZonesNow).
export namespace vortex::net {

    /// The member that stands for the spawn point: one sim zone always holds it, so a join lands in a loaded world.
    inline constexpr int32_t kSpawnMember = -1;

    struct ZoneMember {
        int32_t key = 0;              ///< a player's slot, or kSpawnMember
        glm::ivec2 chunk{0};          ///< the feet's chunk (x, z)
        uint32_t zone = 0;            ///< the sim zone it is in, or is moving to (0: none)
        /// The leash would hold it at its zone's edge (Server::Impl::LeashPlayer): it is linked to no other member, so it
        /// gets a group of its own (the owner's playtest of 2026-12-05: no pull between players).
        bool held = false;
    };

    struct ZoneInfo {
        uint32_t id = 0;
        int32_t size = 0;             ///< window side, chunks
    };

    struct ZoneRules {
        int32_t lone = 72;            ///< a sim zone of a group without the spawn (`zone_window`)
        int32_t wide = 96;            ///< a sim zone of the spawn or of a wide group (`server_window`)
        /// The feet stay this far inside a window: half a client window, a chunk of slack, the flood margin and one more.
        int32_t inset = 29;
        /// The spawn's group: members of two sim zones join it when their feet come this close to every member (x and z);
        /// members of one sim zone part when their feet are further apart than splitChunks.
        int32_t mergeChunks = 20;
        int32_t splitChunks = 24;
        /// A group without the spawn: the same, with distances a lone window holds, so it never needs a wide zone.
        int32_t loneMergeChunks = 8;
        int32_t loneSplitChunks = 12;
        int32_t followSlack = 1;      ///< a window's follow slack: a lone window holds feet Capacity - 2 * this apart
        /// How far apart the feet of one window's members may be (x or z).
        int32_t Capacity(int32_t size) const { return size - 2 * inset; }
    };

    struct ZoneGroup {
        std::vector<int32_t> keys;    ///< ascending (the spawn first)
        uint32_t zone = 0;            ///< the sim zone it keeps or takes; 0: a new one of `size`
        int32_t size = 0;             ///< the window it has or needs (lone or wide)
        glm::ivec2 middle{0};         ///< the middle of its feet's box, chunks
    };

    /// Groups the members by complete linkage in key order: a member joins the first group whose every member's feet are
    /// within mergeChunks of its own (splitChunks for one in the same sim zone), else starts a group; so no group is wider
    /// than splitChunks. A held member joins no group and counts for no zone (its group gets a new one). Then each group picks its zone, the spawn's group first, then the groups with more players: the
    /// spawn's group keeps the spawn's zone; any other group the one that holds most of it (2 per player, 1 for the spawn;
    /// then the lower id) if it is big enough and not taken, else a new one. The spawn's group and a group whose feet are
    /// further apart than a lone window holds need a wide zone, any other a lone one. One result per group, in the order
    /// of the groups' first keys.
    std::vector<ZoneGroup> PlanZones(std::span<const ZoneMember> members, std::span<const ZoneInfo> zones, const ZoneRules& rules);

    /// The room (chunks) a lone zone keeps between its members' feet: `zone_window` 72 with 48-chunk clients, the world
    /// session's, gives 72 - 2 x 29 - 2 x 1 = 12. A wider client window takes room from the zone, so it is capped.
    inline constexpr int32_t kLoneZoneRoomChunks = 12;

    /// @brief The widest client window (chunks, even) a session server's zones hold with kLoneZoneRoomChunks of room:
    /// the zone window (else the moving server window) less the leash inset on both sides, the follow slack and the
    /// room (without zones at least 48, the window such a server always held). 0 when the server's window is fixed (no
    /// limit: the client's window is the region's or its own). The server
    /// sends it in `Welcome::maxWindowChunks`; at least 2, at most 128.
    int32_t MaxClientWindowChunks(uint32_t serverWindowChunks, uint32_t zoneWindowChunks);
}

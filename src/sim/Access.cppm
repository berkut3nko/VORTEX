module;

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

export module vortex.sim:access;

import vortex.voxel;
import vortex.scene;
import :simulation;
import :player;
import :region;
import :mechanism;
import :doors;

// The access check (docs/design/mechanisms.md "The access check"): can a player walk to every usable mechanism, does the
// look ray pick it there, does its use work, and is the way that it opens free? GPU-free; a tool and tests run it, no
// game rule reads it.

export namespace vortex::sim {

    struct AccessSettings {
        int drop = 8;          ///< voxels a step may fall (1 m)
        glm::ivec3 boxMin{0}, boxMax{0};   ///< voxels: the walk stays inside
        PlayerTuning tuning;
        uint32_t minPlaces = 3;            ///< a device needs this many standing places that pick it
        /// What the world itself opens again at a tick (StepCastleKeeper); true when it opened something. Empty: nothing.
        std::function<bool(Simulation&, uint32_t)> keeper;
        MechanismLabels labels;            ///< the names that the prompts in the report use
    };

    /// @brief One device that the check tries. `name` is for the report.
    struct AccessDevice {
        scene::Entity entity = scene::kNoEntity;
        std::string name;
    };

    /// @brief A place that nobody may be shut in: a room's floor.
    struct AccessPlace {
        glm::vec3 feet{0.0f};
        std::string name;
    };

    enum class AccessFaultKind : uint8_t {
        NoWay = 0,        ///< no walk from a public place to a standing place in reach
        NotPicked = 1,    ///< places in reach, but the look ray picks something else from all but a few of them
        Refused = 2,      ///< ApplyUse did not answer None
        NotMoved = 3,     ///< the lever moved and its gate did not, or it went the wrong way
        WayShut = 4,      ///< open, and no body walks through
        WayOpen = 5,      ///< shut, and a body walks through
        LockedOut = 6,    ///< shut, and a side of it has no way to open it again
        ShutIn = 7,       ///< with everything shut, no way out from a place
        RoomUnreached = 8,///< with everything as it stands, no way into a place
        Stuck = 9,        ///< a way that the flood finds, and a real player stops on it
        StaleException = 10,  ///< an exception that excuses nothing
    };
    const char* ToString(AccessFaultKind kind);

    struct AccessFault {
        AccessFaultKind kind = AccessFaultKind::NoWay;
        std::string device;
        std::string detail;
        glm::vec3 at{0.0f};
    };

    /// @brief A fault that the design wants (a siege rule). An exception that no fault matches is a fault itself.
    struct AccessException {
        AccessFaultKind kind = AccessFaultKind::NoWay;
        std::string device;
        std::string reason;
    };

    struct AccessReport {
        uint32_t devices = 0, reached = 0, used = 0, ways = 0, places = 0, standing = 0;
        uint32_t banned = 0;   ///< steps that the flood takes and a real player does not
        std::vector<AccessFault> faults;
        std::vector<AccessException> excused;
        /// One line per device: its place, the standing places that pick it, what the prompt says.
        std::vector<std::string> lines;
        /// No fault, and at least one device, each of them reached and used.
        bool Proven() const { return faults.empty() && devices > 0 && reached == devices && used == devices; }
    };

    /**
     * @brief Checks `devices` (usable mechanisms) from the `publicPlaces`.
     * @details 1. As the world stands: each place of `rooms` and each device has a walk with no jump, the look ray picks
     * the device (and StepPlayer walks the way to it), its use is accepted and moves what it is linked to the way its prompt says, and a door or gate lets a
     * body (the real player) through when open and holds it when shut. 2. Each door and gate shut alone: both its sides have a way to open it.
     * 3. Everything shut and barred: from each room and each device a player gets out to a public place with the devices that
     * it meets. The devices are used for real (their tracks change); the tick is the caller's clock and only counts up.
     */
    AccessReport CheckAccess(Simulation& simulation, std::span<const AccessDevice> devices, std::span<const glm::vec3> publicPlaces,
                             std::span<const AccessPlace> rooms, const AccessSettings& settings, std::span<const AccessException> exceptions = {});

    /// @brief What a check of one place needs.
    struct AccessSetup {
        std::vector<AccessDevice> devices;
        std::vector<glm::vec3> publicPlaces;
        std::vector<AccessPlace> rooms;
        AccessSettings settings;
        std::vector<AccessException> exceptions;
    };
    /// @brief Hollowkeep (docs/design/castle-siege.md "Gates and doors"): its devices by their names, every room, ward and
    /// defence point, the road's end as the public place. `made`: the entities of `castle.mechanisms`. `event`: the siege's
    /// rule, so nothing opens by itself and the gates shut the attackers out; else the castle as an open place, with its keeper.
    AccessSetup CastleAccess(const Simulation& simulation, const voxel::FortPlan& plan, const RegionTemplate& castle,
                             std::span<const scene::Entity> made, bool event);
    /// @brief One "Access: ..." line per fault and the summary, for a log.
    std::vector<std::string> AccessLines(const std::string& place, const AccessReport& report);

    /// @brief The whole check of Hollowkeep on `map`: its own world round the castle, the template's bodies, then CheckAccess.
    /// `event`: the siege's state (G2's gates down, no keeper). `fault`, for the check's own test, changes the world after the
    /// bodies are made. No value: the map has no castle.
    std::optional<AccessReport> CheckCastleAccess(std::shared_ptr<const voxel::LandMap> map, const voxel::LandGeneratorSettings& land, bool event,
                                                  const std::function<void(Simulation&, std::span<const scene::Entity>)>& fault = {});

    /// @brief The check of every building door and every village gate on `map`, each in its own world round the building.
    std::optional<AccessReport> CheckLandDoorAccess(std::shared_ptr<const voxel::LandMap> map, const voxel::LandGeneratorSettings& land);
}

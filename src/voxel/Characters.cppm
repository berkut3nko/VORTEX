module;

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

export module vortex.voxel:characters;

import :landstructures;
import :fort;

// Where the characters of the starter region stand (engine/docs/design/characters.md): the villagers from the village's
// plan and the goblins from the dungeon's plan. Both are functions of the plan alone, so every side places them alike;
// a villager's walk is a function of the tick alone.

export namespace vortex::voxel {

    /// @brief One villager: its dialogue file's id, the 2 ends of its walk (world metres; y the floor's height there)
    /// and the direction it looks while it stands at its place (radians, as sim::YawRadians).
    struct Villager {
        std::string id;               ///< "smith", "innkeeper", "trader_1", ... (assets/dialogue/<id>.txt)
        glm::vec3 home{0.0f};
        glm::vec3 away{0.0f};
        float homeYaw = 0.0f;
        uint32_t seed = 0;            ///< the stand lengths and the loop's start
    };
    inline constexpr size_t kMaxVillagers = 8;

    /// @brief The villagers of the village sites (`LandStructureGroup::Village`): the smith at the smithy's door, the
    /// innkeeper at the longhouse's door, 2 traders at the market's stalls, a guard at a gate, 2 villagers at the house
    /// doors nearest the market. At most kMaxVillagers, in that order; none without a market.
    std::vector<Villager> PlanVillagers(const LandStructures& structures);

    /// @brief Where a villager is at `tick` (60 ticks a second): it stands at home, walks to `away` at 1.2 m/s, stands
    /// there and walks back. `y` is lerped between the 2 floors (each side lays it on its ground).
    struct VillagerPose {
        glm::vec3 position{0.0f};
        float yaw = 0.0f;
        bool walking = false;
    };
    VillagerPose VillagerAt(const Villager& villager, uint32_t tick);

    /// @brief The castle people's list stays apart from the village's (castle-interiors.md "Castle people").
    inline constexpr size_t kMaxCastleFolk = 4;

    /// @brief Hollowkeep's castle people (castle-interiors.md "Castle people"): Wick in the jail, Brother Anselm in the
    /// chapel, Lessa in the mage tower's library and Dobbin by the market cross, each only when the plan has the room
    /// (`FortPlan::rooms`). `y` is the plan floor (world metres); each side lays a person on the floor under a ray from
    /// 1.5 m over it. At most kMaxCastleFolk, in that order; none for an unplaced plan.
    std::vector<Villager> PlanCastleFolk(const FortPlan& plan);

    /// @brief One goblin's home in the dungeon (world metres, the floor) and whether it is the chief.
    struct GoblinHome {
        glm::vec3 feet{0.0f};
        bool chief = false;
    };
    inline constexpr size_t kMaxGoblins = 12;

    /// @brief The goblins of the dungeon site (`LandStructureKind::GoblinDungeon`): around each room's walk target, 1 in
    /// the first room, 2 in the middle rooms, 3 in the last (the boss hall: the chief first). At most kMaxGoblins; none
    /// without a dungeon. `middle` is the dungeon's middle (world metres, the floor).
    std::vector<GoblinHome> PlanGoblins(const LandStructures& structures, glm::vec3* middle = nullptr);
}

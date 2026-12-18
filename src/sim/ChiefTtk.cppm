module;

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <vector>

export module vortex.sim:chiefttk;

import :spell;
import :goblins;

// [foe-1] The chief's time to kill (enemies.md "Time to kill the chief: now and after [foe-1]"): a pilot casts at a
// standing goblin chief on flat ground as a server does (the gap, the mana, CastSpell, RunScheduled with the goblins,
// the damage through DamageGoblin) and counts the ticks from its first cast to the kill. One player, in reach, no
// misses, from a full pool; the chief does not move or fight back (the table's dodges are left out). GPU-free: the test
// ChiefTtk.WithinTargets and the game's `--chief-ttk` call the same code.

export namespace vortex::sim {

    /// @brief One row of the table: an opening of tapped spells, then one spell spammed at a charge.
    struct ChiefTtkRow {
        std::string name;                     ///< the log's name ("fireball", "good-play", ...)
        std::vector<SpellId> opening;         ///< tapped first, in order, as fast as the gap and the mana allow
        SpellId spam = 0;                     ///< then this spell, again and again
        uint16_t chargePermille = 1000;       ///< the spammed spell's charge (ChargePermille of its hold)
        uint16_t holdTicks = 0;               ///< a charged cast needs this hold after the last cast (the regeneration runs)
        float distance = 6.0f;                ///< metres from the caster's feet to the chief's
        float targetSeconds = 0.0f;           ///< the table's time (c); the check accepts it within 15 %
        FoeKind foe = FoeKind::Chief;         ///< the target: the goblin chief, or that member of the smugglers' gang (MakeGang)
    };

    struct ChiefTtkResult {
        bool killed = false;
        uint32_t ticks = 0;                   ///< from the first cast to the kill (or the time out)
        uint32_t casts = 0;                   ///< casts that ran (no refusal)
        uint32_t refused = 0;                 ///< casts refused (Missed, NoMana, ...): a sound pilot has none
        uint32_t waits = 0;                   ///< casts refused for the caster's zone cap (TooManyZones): the pilot waits
        SpellRefusal lastRefusal = SpellRefusal::None;   ///< the reason of the last refused cast
        uint16_t manaLeft = 0;                ///< 1/60 mana at the kill
        uint32_t damage = 0, burnDamage = 0;  ///< all the damage dealt, and the Burning part of it
        int16_t chiefHealth = 0;              ///< the chief's maximum health
    };

    /// @brief The rows of the design's table: each spell spammed by one player, and the good play.
    /// The good play's charged casts take the table's full charge (chargeMaxPermille after chargeFullTicks).
    std::vector<ChiefTtkRow> ChiefTtkRows(const SpellTable& table);

    /// @brief [foe-6] The gang's rows: each member (Leader, Potter, Lookout, Trapper, Powderman) against the Fireball tapped,
    /// the Fireball held to full charge and the Shatter Spike. Measurements only: no target time (targetSeconds 0).
    std::vector<ChiefTtkRow> GangTtkRows(const SpellTable& table);

    /// @brief Runs `row` on a fresh flat yard (its own Simulation) with `table` and `rules`, at most `maxTicks`.
    ChiefTtkResult MeasureChiefTtk(const SpellTable& table, const GoblinRules& rules, const ChiefTtkRow& row, uint32_t maxTicks = 7200);
}

module;

#include <cstdint>
#include <utility>

module vortex.voxel;

namespace vortex::voxel {

    TurningTable BuildTurningTable(const WorldMaterials& ids) {
        TurningTable table;
        for (TurningMap& map : table.maps) {
            for (uint32_t id = 0; id < map.size(); ++id) map[id] = static_cast<uint8_t>(id);
        }
        // Maps without an entry here stay the identity until the ids they name exist.
        table.maps[Map_Knit][0] = ids.knitIron;
        table.maps[Map_Ablate][ids.knitIron] = 0;
        table.maps[Map_Ablate][ids.slag] = 0;
        // Molten Pour: air into slag, and slag sets into knit.
        table.maps[Map_Slag][0] = ids.slag;
        table.maps[Map_Set][ids.slag] = ids.knitIron;
        // Every conjuring's expiry: knit (plain or rimed), slag and ice go, floe turns back into water.
        TurningMap& unknit = table.maps[Map_Unknit];
        unknit[ids.knitIron] = 0;
        unknit[ids.knitIronRimed] = 0;
        unknit[ids.ice] = 0;
        unknit[ids.slag] = 0;
        unknit[ids.floe] = ids.water;
        // Rime and its Thaw: each rimeable id and its rimed twin; Shatter breaks every rimed id.
        const std::pair<uint8_t, uint8_t> rimed[] = {{ids.stone, ids.stoneRimed},
                                                     {ids.stoneDark, ids.stoneDarkRimed},
                                                     {ids.brick, ids.brickRimed},
                                                     {ids.iron, ids.ironRimed},
                                                     {ids.knitIron, ids.knitIronRimed}};
        for (const auto& [base, frosted] : rimed) {
            table.maps[Map_Rime][base] = frosted;
            table.maps[Map_Thaw][frosted] = base;
            table.maps[Map_Shatter][frosted] = 0;
        }
        // Freeze: air into ice and water into floe; FreezeWater leaves the air alone.
        table.maps[Map_Freeze][0] = ids.ice;
        table.maps[Map_Freeze][ids.water] = ids.floe;
        table.maps[Map_FreezeWater][ids.water] = ids.floe;
        table.maps[Map_Shatter][ids.ice] = 0;
        table.maps[Map_Shatter][ids.floe] = ids.water;
        // Ice Peaks: the spikes rise in air only; Heat melts them, a Shatter breaks them, their expiry unknits them.
        table.maps[Map_Spike][0] = ids.frostSpike;
        table.maps[Map_Shatter][ids.frostSpike] = 0;
        unknit[ids.frostSpike] = 0;
        // Thermal: Pitch lays a burning film on air; Heat makes metal hot (half its hardness), melts ice and floe and thaws
        // rime; Cool and Rime's quench make hot metal plain again; Freeze turns pitch into ice. A fill takes a film's cell,
        // and an expiry takes hot knit and pitch away.
        table.maps[Map_Pitch][0] = ids.pitch;
        TurningMap& heat = table.maps[Map_Heat];
        heat[ids.knitIron] = ids.knitIronHot;
        heat[ids.knitIronRimed] = ids.knitIronHot;
        heat[ids.iron] = ids.ironHot;
        heat[ids.ironRimed] = ids.ironHot;
        heat[ids.ice] = 0;
        heat[ids.floe] = ids.water;
        heat[ids.frostSpike] = 0;
        heat[ids.iceOld] = 0;
        for (const auto& [base, frosted] : rimed)
            if (base != ids.iron && base != ids.knitIron) heat[frosted] = base;
        table.maps[Map_Cool][ids.knitIronHot] = ids.knitIron;
        table.maps[Map_Cool][ids.ironHot] = ids.iron;
        table.maps[Map_Rime][ids.knitIronHot] = ids.knitIron;
        table.maps[Map_Rime][ids.ironHot] = ids.iron;
        unknit[ids.knitIronHot] = 0;
        for (uint32_t stage = ids.pitch; stage != 0 && stage <= ids.pitchLast; ++stage) {
            table.maps[Map_Freeze][stage] = ids.ice;
            table.maps[Map_Knit][stage] = ids.knitIron;
            table.maps[Map_Slag][stage] = ids.slag;
            unknit[stage] = 0;
        }
        // Fire (spread.md): Ignite lights every member of a fire class at its class's first kindle stage and scorches
        // ground cover. Douse saves a kindling voxel (its class's quench-early id), chars or clears a burning one (its
        // quench-late id), as the rule's quench does; Rime and Freeze carry Douse's rows except pitch's (Frost puts fire
        // out; Freeze already turns pitch into ice). [spread-S2]: Burn is one step of the rule where it changes a voxel
        // (a member lights, a stage advances, the last stage leaves its residue), and Heat lights what Ignite lights
        // except ground cover. The rows come from the spread table, so they match the rule for every class.
        const SpreadTable spread = BuildSpreadTable(ids);
        TurningMap& ignite = table.maps[Map_Ignite];
        TurningMap& burn = table.maps[Map_Burn];
        for (uint32_t id = 1; id < 256; ++id) {
            const SpreadKind kind = spread.kind[id];
            const SpreadClassDef& c = spread.classes[spread.cls[id]];
            if (kind == SpreadKind::Flammable) {
                ignite[id] = c.firstKindle;
                burn[id] = c.firstKindle;
                table.maps[Map_Heat][id] = c.firstKindle;
            } else if (kind == SpreadKind::GroundCover) {
                ignite[id] = ids.scorched;
            } else if (kind == SpreadKind::Burning) {
                burn[id] = spread.next[id];
                const uint8_t quenched = spread.stage[id] <= c.K ? c.quenchEarly : c.quenchLate;
                table.maps[Map_Douse][id] = quenched;
                if (spread.cls[id] == Class_Pitch) continue;
                table.maps[Map_Rime][id] = quenched;
                table.maps[Map_Freeze][id] = quenched;
            }
        }
        return table;
    }

    const TurningTable& WorldTurningTable() {
        static const TurningTable table = [] {
            MaterialLibrary scratch;
            return BuildTurningTable(RegisterDefaultWorldMaterials(scratch));
        }();
        return table;
    }

    uint64_t TurningTableHash(const TurningTable& table) {
        uint64_t h = HashMix64(0x5455524eull, kTurningMapCount);   // "TURN"
        for (const TurningMap& map : table.maps) {
            for (const uint8_t id : map) h = HashMix64(h, id);
        }
        return h;
    }
}

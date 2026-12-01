# The wayside fill's placement (`[land-7a]`, replaced by `[town-1]`)

Moved verbatim from [land.md](../../design/land.md) "Wayside structures" when the settlement planner
([settlements.md](../../design/settlements.md)) replaced it (2026-12-01).

**Placement.** On the fine grid less 24 m at its border, in two passes in a fixed order:
1. the roadside: every 30 m of road and trail, spots 5, 7, 13 and 19 m out on either side (a side by hash) for the
   roadside types (farmstead, burned row, chime tower, waystone, well, ruined hall, woodcutter camp);
2. a 50 m grid: up to 10 jittered tries per cell for any type.

A spot takes the first type, least placed first (ties by hash), whose rule holds: its distance to the nearest road
point; the relief over its body; no road, trail, site or stream bed under its footprint and 1 m round it; no water
within 3 m; ground from 2 m to 80 m. Every spot keeps 38 m from the others, 30 m plus its size from Hollowkeep's
curtain, out of the approach (100 m out from the gate, 50 m either side: the field, the bridge and the siege's
attacking spawn), 50 m from the village, 30 m from the landing and the cave's mouth and chamber, 20 m from the
landmark. Trees, plants and cairns keep 6 m, 1.5 m and 1 m from them.

**The first map (2026-11-30, m):** 132 sites (farmstead 3, burned row 1, tower stump 22, chime tower 1, waystone 5,
hill tower 22, wall run 24, well 5, ruined hall 7, woodcutter camp 1, shepherd hut 21, stone ring 20). The owner
(2026-12-01): the same random structures everywhere, with no sense.

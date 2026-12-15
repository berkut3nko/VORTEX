# Permafrost Climb, replaced by Ice Peaks (2026-12-14)

The owner replaced Permafrost Climb (spell 7, Plume x Frost) with Ice Peaks on 2026-12-14
([design/magic.md](../../design/magic.md) "Ice Peaks replace Permafrost Climb"). The text below was in design/magic.md
until then, verbatim. The ledges, the sheet (`PlanPermafrostClimb`, `PlanPermafrostSheet`), `wallProbe`, `rimeDepth`
and their tests (`Magic.PermafrostClimbLaysLedgesUpTheFacedWall`, `Magic.PermafrostClimbIcesAWallFaceAndRimesIt`,
`Magic.PermafrostClimbAtAWallsFootClimbsTheWall`, `Propagate.PlumeLeavesNoFrontCellHanging`) went with it.

## From "The sixteen spells" (the gesture table)

| Permafrost Climb (Plume x Frost)         | Rise    | Ice ledges from 0.75 m over S up to E's height on the face, every 0.75 m, alternating sides (a tap: from the wall's foot up 4 m)                                                                                                                                                                                                                                                                                       |

## From "Punch and Permafrost Climb, reworked (decided 2026-12-08)"

- **Permafrost Climb** laid the Plume's ice skin, one voxel flat on the face, in every form: a tap and the Rise stroke
  ran the same plume, so no form made ledges (the bar's "draw up a face: ledges" was false), and a skin of slick ice is
  nothing to stand on.
- **Permafrost Climb: ledges up the faced wall.** A hit face with a horizontal normal: a column of ice ledges from the
  floor at the wall's foot under the aim (at most `riseMax` down) up to `riseMax` = 4 m (a tap: 5 ledges; a full charge
  x 1.3: 5.2 m, 6 ledges), one every 0.75 m (`ledgeSpacing`), 0.75 m wide, 0.625 m out of the face (ice is slick: room
  to land), 0.25 m thick, alternating left and right of the line so the one above never hangs over the head. A ledge
  column stands only where the wall is behind it. The Rise stroke is the precise form: the ledges start 0.75 m above
  its start S (the aim moves to S, as Wildfire's) and climb to its end E's height (at most `riseMax`), following the
  stroke sideways. A ledge stops at the first solid cell out of the face. A floor or ceiling hit, or a face with no wall
  behind any ledge, keeps the old sheet (`CastPlanner::PlanPermafrostSheet`); bodies in every ledge cell refuse it
  (`Missed`). Open: the edge of the loaded world counts as a wall behind a ledge (`VoxelCache` reads it as `kWallId`). Ops as before: one `MapCells(Freeze)` with its Unknit expiry, the Rime box 2
  voxels into the face behind the ledges, Root and Chill over the box. `stats.steps` counts the ledges.

### Permafrost Climb at a wall's foot (decided 2026-12-09)

The owner's 4-player playtest (live game a1638d1): "permafrost seems un updated". The rework above is in that build
(engine ce786bd is an ancestor of 13750bc and of the live engine), and the server plans it: the server path and the
offline path are the same `PlanPermafrostClimb`. The HUD's name, hint and icon were the reworked ones. The cause: only
a hit on a face with a horizontal normal made ledges. Players aim at the ground in front of a wall, or draw the stroke
up from the floor at its foot (the Rise aims at its start S), and a floor hit laid the old flat sheet. Owner check 48
even listed "click at the floor: the old ring of ice at the base".

Decided (our recommended answer): **a floor hit at a wall's foot climbs the wall.** On a floor hit, the planner walks
the floor's air row from the hit's seed along the main horizontal axis of the stroke (S to E, in q) or, for a tap, of
the aim (the eye to the hit, in q), for at most `wallProbe` voxels (1.5 m), then along the other axis when it is not
zero (an oblique aim at a wall). The first solid cell with a second solid cell over it is the wall: its face (the
normal against the walk) is the face the ledges climb, from that floor. A one-voxel step (a kerb), a film or water in
the way, or the edge of the play area (the operator's walls) ends the walk; with no wall in reach the sheet stays, as
before. Integers only (the axes come from integer q vectors). No op, wire, protocol or player-rule change;
`SpellTableHash` changes (`wallProbe` is hashed); the cast golden hash does not (its Permafrost casts hit a face, or a
floor with no wall near). The bar's hint is now `wall or its foot: ledges, draw up: height`.

Test: `Magic.PermafrostClimbAtAWallsFootClimbsTheWall` (a tap at the floor 0.75 m out lays the same 5 ledges and no
sheet; a stroke from the floor up the face climbs it; an oblique aim climbs it; a kerb and open ground keep the sheet;
with `wallProbe` 0, the live build's rule, the same floor tap lays the sheet).

## From "The sixteen spells"

**14. Permafrost Climb (Plume x Frost): encases ladders, archers and murder holes.**
- At a wall (a horizontal face), or on the floor 1.5 m or less from its foot: a column of ice ledges, "Punch and
  Permafrost Climb, reworked" and "Permafrost Climb at a wall's foot"; the Plume below is the floor or ceiling form.
- Plume `rf` 3, `riseMax` 48. Ice over the `Rise` cells within 2 voxels of support and the `Front` cells that are
  skin or join the ice (a floor hit in the open makes a ring of ice at the base, never voxels hanging 6 m up), so
  openings up to 0.25 m deep (slits, murder holes) are plugged; ice ledges every metre (as Rising Spire's) with a
  0.3 s ghost.
- Ops: `MapMask(Freeze)`; `MapShape(Rime, box over the face, 2 voxels deep)` (primes it brittle). Registry: Unknit
  (ice) at 10 s, Thaw (rime) at 8 s, both usually the cheap form.
- Zones: **Root** 1.2 s, then **Chill** 3 s, over the plume's box, `T_z`, enemies; 15 damage. Their capsules are
  excluded from the ice, and presentation draws an encasing shell for the root.
- Bytes: ice 0.25-0.6 KB (a face sheet runs along its plane), Rime 27, Thaw 27, Unknit 27 B to 0.6 KB, 2 zones 80,
  `CastFx` 32: **0.45-1.4 KB**; work about **0.3 ms**.
- Counter: Wildfire melts it (and whoever stands on it); blasts; a Punch shatters the ledges.

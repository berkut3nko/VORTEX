# Land: Hollowkeep's greybox, the village's first placement and the bench's first findings

Moved verbatim from `docs/design/land.md` lines 305-335, 547-553, 661-675 at engine `1824d31` on 2026-12-07 (cleanup tour D3).
The text below is unchanged; corrections go only under "Errata" at the end.

### Hollowkeep's greybox

Since `[fort-1]` the land generator stamps the castle (fortress.md "The skeleton as built"); the parts and sizes
below are the greybox it grew from, kept by the stamped skeleton. The greybox built the castle as boxes (the draft's
section 9: greybox first), every box from 1.5 m below its own ground (`voxel::LandHeight`):
- the curtain (2.5 m thick) and the inner wall (2 m) along the site's polygons, one column every 0.5 m; each run's
  wall walk is its highest ground plus 8.8 m (8 m for the inner wall), so the walks step down the slope; a dark
  battered plinth to 1.2 m over the ground; a 1.2 m parapet with merlons every 2 m on the outer side;
- towers at every third corner of the curtain (none beside the gate): 6 x 6 m, 14 m over their highest ground,
  hollow from the bailey's ground, two timber floors, a door on the bailey side;
- the gatehouse on its pad, squared to the gate's direction: 14 x 8 m, 14 m high, a 4 m passage, the timber upper
  room (N3), the portcullis slot, the portcullis ([mech-1]) and its lever 6 m inside;
- the ditch across the neck: one trench outside the curtain's 4 edges around the gate, 4-10 m out along the ray from
  the keep, its floor level at 5 m under the gate's ground, 3 m wide, with 1:1 sides (nothing is dug where the ground
  already lies that low), cut on a 0.5 m grid of 0.6 m columns so no ground stands between the cuts; a level timber
  bridge on the gate's line from 3 m out of the gate to 1 m past the trench (`voxel::LandSiteBridgeSpan`), on two
  trestles, open to the sky (a cutting where the far bank rises); the castle road ends at its far end at the
  gatehouse pad's level and cuts through the neck where the ground is higher; the player arrives there (the
  drawbridge waits for [mech-3]);
- the keep on its pad: 16 x 16 m, 22 m high, 3 m walls (dark stone to 8 m, brick above), the sanctum's keel floor
  (bedrock), timber floors at 5, 11 and 17 m, a door towards the gate, merlons on top.

The game builds it at the start whenever the map has a site (`Hollowkeep: built N operations, M mechanisms at
(x, y, z) m in T s`; `--no-hollowkeep` leaves it out; `--camera hollowkeep` looks at it from the open side). On the
first map: the keep at map metres (2260.5, 524.5), 44.7 m, on a spur at the ridge's north end, the gate west to the
ridge, the curtain 16-34 m from the keep, 2773 operations in 1.7 s. Tests: `Hollowkeep.*` (every tall structure
reaches below its own ground; the wall walk steps; the portcullis and lever pass the authoring rule) and
`LandStarter.TheSiteKeepsTheNaturalSlope`. Not yet: the bell tower, the stables and their culvert, the scaffold, the
postern, doors as mechanisms, the objects of the draft's section 8, a session. The detailed castle that replaces this
greybox (wall anatomy, roofs, interiors, the bailey, 3 material tiers, bypass loops, set pieces) is designed in
[fortress.md](fortress.md), `[fort-1]`..`[fort-5]`.

**Placement** (deterministic from the map seed): the market first, at the open level spot nearest the village point;
then lots along every road and trail that starts at the village, every 2 m from 10 m to 90 m out on both sides, the lot's
front 3 m from the road's middle, turned to the nearest quarter turn that faces the road. The kinds come in a fixed
order (longhouse, smithy, chime tower, then houses and gardens by hash) until 14 buildings stand. A lot keeps 2 m from
every other lot, no road, trail or water under it or 1.5 m round it, and the relief of its body within its kind's range.
Then a gate on each road where it first lies 6 m or more past the farthest building, its posts clear of the road.
Wayside structures keep 38 m from every village site (the spacing of all sites).

**Hollowkeep's first findings (2026-11-30), fixed in the plan:** the bell turret's roof stood 3 voxels over its posts;
the winch drum was a voxel short of its posts; a voxel slot between the gatehouse and its stone stair; the curtain's
parapet stood in 2 towers' walk doors; one walk door lay behind its tower (never cut); one tower's back door faced the
keep's skirt and the inner wall; gate towers a voxel or two off the gatehouse's faces on flat ground (castle boxes
used another voxel rule). The walkway's free decks were reported unsupported; they are a set piece. A scaffold's stack of planks hung a voxel
over a slope at one end: the stack and the stone pile now reach from under the lowest ground of their footprint to
over the highest.

**The wayside structures' first findings (2026-11-30), fixed in the plan:** the wall run's breach mounds a voxel off the
wall's faces; farmstead and burned-row doors that did not match their 1 m pieces, charred beams a voxel over the floor at
some floor heights, uphill walls and floors buried on a slope; the tower stump's door and lintel at +-0.5 m instead of
the real piece's half length; the chime tower's roof a voxel off centre over its ring beams; the hill tower's twin
pieces a voxel apart in size; mound crowns that hung over lower columns or stood a voxel beside them. After the fixes
`--bench all` finds 0 defects in all 676 runs. The game supports only 0.125 m voxels (the owner, 2026-11-30): the bench
runs at that size, and the plans need not hold at others.

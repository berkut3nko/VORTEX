# Hollowkeep's terraced wards (2026-12-09 to 2026-12-15)

[[../../../../00 Docs Map|Docs map]] · [[../../README|docs index]] · [[../../design/castle-siege|castle siege]]

The rules of the castle with one terrace a ward, before the rebuild on the spur. The text is verbatim.

### The castle on its hill (`[castle-11]`)

The owner, 2026-12-09: "issues with castle ... how castle implemented into terrain and side wall of castle have some
chunk allocation defect such as solid stone chunk merged with castle wall, castle wall should have reachable
vulnerabilities. So with castle placement you broke base rule that structures should adapt to terrain, remove not box
of chunks to place structure, all changes should look human made by humans, not like remove mountains to place toilet
on flat terrain"; then, of stepped rock edges round one platform: "it also looks terrible, why you can't make adoptable
castle with slopes inside". The owner chose "follow the terrain" over "keep one platform".

Measured (world map, 2026-12-09): the site is no hilltop but a shelf on the east flank of a ridge. The land falls about
35 m to the plain in 60 m east of it (1:2), and the ridge's crest 130 m west stands 65 m over it. The planner had cut
one 120 x 55 m platform 24 m under the keep with sheer faces; the hill stood 10-29 m over the curtain's and the core's
feet beside them. Asked how the castle meets the hill (keep on the crest; terraces on the flank; a smaller castle),
the owner chose "stay on the flank, terraced", then: "we build extra routes around these terraces to make castle more
immersive".

The rules:

1. **A terrace per ward.** The barbican, the outer ward, the core, the Horn's rock and the keep's rock (the Anvil) are
   each one level terrace (`FortPlan::terraces`, over `base`, the outer ward's level). A ward's level is the middle of
   its land's lower and upper quartile (half cut, half fill), kept in order up the hill: the barbican at least 1 m under
   the outer ward, the core at least 4 m over it, the Horn 6 m and the keep 8 m over the core (`FortTerraces`). On a
   flat site the levels are the design's -1, 0, 4, 10, 12.
2. **Retaining walls.** The edge of the outer ward and of the core is a sheer face of granite masonry. A face may stand
   6-10 m. The Horn and the Anvil are rock, not masonry: their sides fall in ledges (rule 9).
3. **Heights over the terrace.** Every height of a part stays the design's height over its ward; the part is lifted by
   its ward's lift = terrace - design level. `FortPlan::pads` holds each ward's rectangle and lift; `voxel::FortLift`
   gives the lift of the last pad that holds a point, 0 outside every pad, and `FortFramePoint` adds it. A part that
   stands on one ward but reaches over another (a wall, a gate) is pinned to its own ward's lift. Inside one ward
   nothing changes; the event plan (its castle box spans the lowest to the highest lift), the template, the siege bots
   and the tests read the lifted heights from the plan. A point read outside its ward's pad (G3 north of the core's
   terrace) takes its builder's lift by name.
4. **Joints from the real difference.** Where 2 wards meet, the joint is sized from their levels: the wall walks
   (`FortWalk` ramps between the lifts at a run's ends), the walled ramp (outer ward to G3), the keep's timber stair and
   rock stair (core to the keep's landing), the ramp's side stair to the outer ward, G3's foot (built in the core's
   lift), the Horn walkway, the barbican's steps, the drawbridge (the ditch 5 m under the barbican).
5. **The frame from the hill.** Of the 4 turns from the gate's axis and the keep's places up to 8 m from the site's
   summit, the plan takes the one that moves the least ground, banks the least hill against its walls (land over a
   ward 2-10 m out of its outline is a ditch to dig), lifts or sinks the fewest wards off their land to keep the order
   (a heavy cost, not a rule) and keeps the ring road and the camp in the open.
6. **Walls stand free.** No land stands more than 2 m over a curtain's, barbican's, tower's or keep's foot 1.5-3 m out
   of its face (the structure bench's `face banked`, under "buried"). Where the hill rises outside a wall, a ditch or a
   berm at the ward's level runs along it; the planner never banks a face. Another ward's terrace beside a wall
   (`FortTrim_Ward`) is the plan's layout, not hill: the check skips it.
7. **Routes round the terraces.** Paths, stairs and ledges run round and between the terraces outside the walls (the
   owner's "extra routes"): along the foot of the retaining walls, up between levels beside them, to the postern and
   the sally points. They are attacker routes as well as walks: each is a siege route the bench walks
   (`FortPlan::routes`), and none bypasses a shut gate (the sealed check).

8. **The hill falls to the castle in banks** (`[castle-12]`; the owner's playtest of 2026-12-10, main `fe7820a`: "the
   castle does not adapt to the terrain", after land-8 gave every other land structure footings, plinths and banks).
   Where a terrace, a berm, a ditch, the bridge's apron, the camp or a road cuts into the hill, the hill does not
   stand in a sheer face round a box dug into it: it falls to the cut in a bank, 1 in 1 in earth (grass over dirt)
   and 2 in 1 in rock (the Anvil, the ditch before the barbican). At the east end, where the mountain stands far over
   the outer ward and the berms, the bank is 1.5 in 1 and shows the hill's stone: an earth bank would climb far up the
   mountain. A bank under 2 in 1 is uneven (`fortplan::BankRise`), never one flat plane. A terrace's corners carry the bank
   of each edge (`FortRecord::points`' third value; `fortplan::TerrainSurface` cuts to the lowest bank of the banked
   edges whose outer side the point is on, so the bank turns round a corner with no step). An edge that meets another
   ward (the Anvil and its foot on the outer ward's east and south, the barbican's inner sides and the outer ward's
   round them, every edge of the core and the Horn, the north berm's side under the outer ward) is that ward's face
   and stays sheer: a retaining wall over a lower ward or over the land is masonry or rock, as land.md's platforms.
   The records that lie lower come first (the north berm, the camp and the roads, then the ditch before the barbican,
   so the ring road's fill bank does not fill its edge, then the barbican, the outer ward, whose outline leaves the
   barbican out, the apron, the core and the Horn; the east berm, then the Anvil), so no bank cuts a higher ward: each terrace sets its own level inside its
   outline, also where a lower terrace's bank turns round a corner. A record reaches as far as it cuts or
   fills the ground the records before it left (at most 48 m). Where the berms and the camp stand over the land, they fill to it in
   an earth bank of 1 in 1 too (`FortRecord::length`), as the roads do. The structure bench's `hill cut sheer` (under
   buried, castles only) fails a point off every ward's terrace (whose face is a retaining wall), and not on a
   record's level part over ground another record shaped (a face the plan lays out: the ditch's counterscarp under
   the bridge's apron), whose neighbour 0.5 m away lies on ground the plan shaped more than 2 in 1 (and a voxel)
   lower; `face banked` counts a terrace's bank past its outline as hill. Walls and towers keep their footings 1.5 m
   under their own column's ground (`kFoundation`), so none floats where a bank meets it.

   As built (2026-12-10, on the world map's site, terraces -6.25 / 0 / 4 / 10 / 24 m):
   - **The north path**: a gravel path 3 m wide from the bridge's apron north past the ditch's end, then east 5.5 m out
     from the outer ward's north retaining wall (2-7 m high there; the plain lies at -7 to -2 m) to the north berm.
     Its bed follows the land at most 1 in 9 and ends level with the apron and with the berm.
   - **The north and east berms**: 1.25 m under the outer ward, cut where the hill stands 2 m or more over it (the
     drain's grate opens on the north berm). The bench walks from the camp to both berms (walk targets).
   - **The mine (R4)**: on the terraced site the diggers' floor under the mouth and a stair down north to the land.
   - **The tunnel's cleft (R5)**: steps of 0.25 m down from the cleft's top to the land where it falls away. The mouth
     is the last place down the Anvil's south flank where the rock still covers the tunnel from side to side.

9. **The keep's rock is a hill, not a block** (the owner, 2026-12-15, of the Anvil with sheer sides: "you built
   rectangle building and place on flat solid chunk to hide inconsistends"). The Anvil's top is level only under the
   keep and a narrow walk round it. From there the rock falls to the land in ledges of about 2.5 m, in the hill's stone
   with grass on the treads and basalt inside. Each corner of the rock carries its own run, the metres it goes out for
   each metre it falls (`FortRecord::runs`, 0 = sheer, blended along an edge); `fortplan::RockFall` shapes the ledges.
   The Horn's rock falls in the same way, more steeply, inside the walls round it.
   - **The keep's wall** (`FortPart::KeepWall`) follows the rock's edge in pieces of about 4 m. Its walk stands 3.5 m
     over the ground and slopes at most 1 in 2; its foot is in the ground under each column. It joins the core's south
     wall and the curtain's end, so the castle stays shut.
   - **No neck ditch.** The wall takes its place: the ditch had cut the hill away on 2 sides and left the rock as a box.
   - `Fort.TheKeepsRockFallsToTheHillInLedgesNotAsABox` fails on a rock with sheer sides;
     `Fort.TheKeepsWallStepsAlongTheRockAndClosesIt` holds the wall.
   - Open: the Anvil's west face over the core is still sheer, and the edges between the wards are still straight drops.

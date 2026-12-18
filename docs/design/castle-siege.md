# Castle siege: Hollowkeep v2, its siege event, routes and a siege simulation

[[../../../00 Docs Map|Docs map]] · [[../README|engine docs index]] · [[../ROADMAP|roadmap]] · [[fortress|fortress]] · [[fight|fight]] · [[event-areas|event areas]] · [[mechanisms|mechanisms]] · [[magic|magic]] · [[land|land]]

| | |
|---|---|
| Status | `[castle-1]`-`[castle-3]` built (2026-12-01 and -02, not reviewed). `[castle-4]`-`[castle-8]` built in part (2026-12-02 to -08, not reviewed). Each section says "As built" where the code differs from the design; what is open is in the stage rows. The stage reports ("The site as built" to "The event in the open world as built") are in [history/castle-siege/as-built-2026-12-07.md](../history/castle-siege/as-built-2026-12-07.md); the castle-finish work (2026-12-08) is in [history/castle-siege/as-built-2026-12-08.md](../history/castle-siege/as-built-2026-12-08.md); the routes work (2026-12-08) is in [history/castle-siege/as-built-2026-12-08b.md](../history/castle-siege/as-built-2026-12-08b.md); R1-R5 and the castle guide (2026-12-09) are in [history/castle-siege/as-built-2026-12-09.md](../history/castle-siege/as-built-2026-12-09.md). `[castle-11]` (the castle on its hill) built 2026-12-10, not reviewed. `[castle-9]`, `[castle-10]` designed; "The event" rewritten 2026-12-02 for the walk-in entry, the hall claim, the spawn points and the siege compass. |
| Decided | The owner, 2026-12-01: "castle redesign required cause medival castles always designed to tighten siedge process and infastructure looks almost as maze, with tunnel or secret route for escape, research Trosky castle as example, simultaneously plan event in this castle, first player group go inside, closes gates and start defending, design siedge simulation, routes for attakers and defenders"; and the same day: "fill castle with a lot of interactions, gates, doors, crates, ropes, weak spots on walls". The owner, 2026-12-02: "defenders spawn in the hall, they shouldn't spawn(only if they die, few spawn points in castle) some where when event starts, who came first to event area, or in hall gets role of defender, so player from open map seamless comes to area, can draw some spheric zone get sync and connected to session, server start sends them updates. Make some events triggers to show defenter from which side siedge happend(compass that show where players breach walls, spawn siedge players, from different castle side behind castle walls)". Us, 2026-12-01 and -02 (the owner may veto): "Decision" items 1-18 and the answers in "Open questions". |
| Next | `[castle-4]` (the opposed siege matrix on the spur; R1 to R5 reach the sanctum unopposed, and the siege gate is G30) and `[castle-5]` (the well, the other doors, the defend bots' use of bars, cauldrons and the bell); the order is in "Stages". |
| Open | "Open questions" 1-16, each with the answer we took. |
| History | [history/castle-siege/as-built-2026-12-07.md](../history/castle-siege/as-built-2026-12-07.md): the stage reports of `[castle-1]`-`[castle-8]` (moved 2026-12-07); [history/castle-siege/as-built-2026-12-08.md](../history/castle-siege/as-built-2026-12-08.md): the castle-finish work on `[castle-4]`-`[castle-7]` and the text it replaced; [history/castle-siege/as-built-2026-12-08b.md](../history/castle-siege/as-built-2026-12-08b.md): the routes work on `[castle-4]` (R2 to the sanctum, G30) and the text it replaced; [history/castle-siege/as-built-2026-12-09.md](../history/castle-siege/as-built-2026-12-09.md): R1, R2, R4 and R5 to the sanctum, the first siege matrix, the castle guide and its review |
| Marks | (e) is an estimate; a stage replaces it with a measurement. 1 voxel = 0.125 m. Heights are metres over the outer ward's floor. Code read at engine `bc40b94` (protocol 20, `sim::kPlayerRuleRevision` 6). |

Related: [fortress.md](fortress.md) (wall anatomy, materials, the stamper), [fight.md](fight.md) "Siege" (the
sanctum hold), [event-areas.md](event-areas.md) (areas, lifecycle, reset), [mechanisms.md](mechanisms.md) (doors,
gates, ropes, the siege kit), [magic.md](magic.md) (route spells, mana, "Regulation"), [land.md](land.md) "Structure
bench", [open-world.md](open-world.md) (parties), the game's
[roadmap-and-launch.md](../../../docs/product/roadmap-and-launch.md) section 3 (the castle event's loop).

This design replaces the layout of fortress.md "Siege and route-building blueprint" (one bailey, a straight gate) with
wards on terraces up a spur. Fortress.md stays the reference for the wall anatomy, the towers, the roofs, the
material matrix and the stamper. Fight.md "Siege" stays the base of the event rules; this design adds the walk-in
entry on the world server, the hall claim, the muster, sides from parties, the spawn points and the siege compass.

## Research: Trosky and what medieval sieges teach

Trosky (Bohemian Paradise, Czech Republic) is the model of the site, not of the buildings. The facts we use:

| Fact | Source |
|---|---|
| The castle stands on 2 basalt volcanic plugs. Baba, the lower one, is 47 m high and Panna, the higher one, 57 m (measured from the first courtyard). A tower stands on each. | [en.wikipedia: Trosky Castle](https://en.wikipedia.org/wiki/Trosky_Castle), [cs.wikipedia: Trosky (hrad)](https://cs.wikipedia.org/wiki/Trosky_(hrad)) |
| A walled core runs on the saddle between the 2 rocks. It holds 2 palaces; its walls are 1.5-2 m thick and up to about 15 m high. | [cs.wikipedia: Trosky (hrad)](https://cs.wikipedia.org/wiki/Trosky_(hrad)) |
| A fortified outer bailey runs along the north side of the core. | [cs.wikipedia: Trosky (hrad)](https://cs.wikipedia.org/wiki/Trosky_(hrad)) |
| The approach is a long path (about 500 m today) through 2 gates into 2 courtyards in turn. English Wikipedia says 3 rings of walls with no source; the official site describes the bailey and the core only. | [hrad-trosky.cz: areál hradu](https://www.hrad-trosky.cz/cs/o-hradu/areal-hradu), [en.wikipedia](https://en.wikipedia.org/wiki/Trosky_Castle) |
| The towers are reached only from the core, by narrow stairs; Panna's medieval access is not known. | [hrad-trosky.cz](https://www.hrad-trosky.cz/cs/o-hradu/areal-hradu) |
| Water: sources do not agree. One report names a 30 m well in the first courtyard and rock-cut cisterns; another says no trace of a well was found. | [tn.nova.cz](https://tn.nova.cz/zpravodajstvi/clanek/100779-tajemna-mista-1-trosky), [kudyznudy.cz](https://www.kudyznudy.cz/aktivity/hrad-trosky-symbol-ceskeho-raje) |
| A legend tells of a passage through rock fissures to a cave about 500 m east; no entrance from the castle was ever found. | [kudyznudy.cz](https://www.kudyznudy.cz/aktivity/hrad-trosky-symbol-ceskeho-raje) |
| Built about 1380-1390 by Čeněk of Vartenberk. The Hussites failed to take it in 1424 and 1428; a land army failed in 1438-1444; it fell in 1469, changed hands in the Thirty Years' War and burned in 1648. | [cs.wikipedia](https://cs.wikipedia.org/wiki/Trosky_(hrad)), [hrad-trosky.cz: historie](https://www.hrad-trosky.cz/cs/o-hradu/historie) |

General principles and the rule we take from each:

| Principle | Source | Our rule |
|---|---|---|
| A barbican is an outwork before the gate, joined to the walls by a walled neck | [Barbican](https://en.wikipedia.org/wiki/Barbican) | The barbican court is a killing pen before the main gate |
| 2 portcullises can trap attackers in the passage between them, under slits | [Portcullis](https://en.wikipedia.org/wiki/Portcullis) | The gatehouse has an outer and an inner portcullis |
| Murder holes in the passage vault: rocks, hot sand or water dropped on attackers | [Murder hole](https://en.wikipedia.org/wiki/Murder_hole) | Holes over both gate passages, with cauldrons and stone baskets |
| A bent entrance slows a rush and makes a killing zone | [Bent entrance](https://en.wikipedia.org/wiki/Bent_entrance) | 2 bends before the outer ward, 1 dog-leg before the core |
| Concentric castles: the inner wall stands higher and covers the outer one | [Concentric castle](https://en.wikipedia.org/wiki/Concentric_castle) | The core stands 4 m higher than the outer ward; the crags higher still |
| The keep is the refuge of last resort, entered at the first floor | [Keep](https://en.wikipedia.org/wiki/Keep) | The keep stands on the high crag; its door is reached by a timber stair that can fall |
| Posterns and sally ports let defenders strike out | [Sally port](https://en.wikipedia.org/wiki/Sally_port) | A postern in the east curtain |
| Escape tunnels are mostly legend, but real ones exist (Pevensey) | [Ley tunnel](https://en.wikipedia.org/wiki/Ley_tunnel) | 1 secret stair tunnel from the keep's undercroft, the only one |
| Water decides a long siege (Exeter, 1136); wells were cut very deep | [Rougemont Castle](https://en.wikipedia.org/wiki/Rougemont_Castle), [Castle well](https://en.wikipedia.org/wiki/Castle_well) | A rock-cut well in the core, a cistern in the keep: both are play objects |
| Mining: at Rochester (1215) miners burned the props under the keep's corner and it fell | [Rochester Castle](https://en.wikipedia.org/wiki/Rochester_Castle) | A shored wall bay over a soft rock band: cut the props, the bay falls |
| At Dover (1216) a mine brought down a gate tower; the defenders closed the gap with timber | [Kent HER: Dover](https://heritage.kent.gov.uk/Designation/DKE19127) | Defenders close breaches with props and metal walls |
| Approach along the wall with the unshielded right side toward it | weak: [a hobby blog](https://templarmilitaris.blogspot.com/2012/01/fighting-positions.html); the shield-on-the-left fact: [Shield wall](https://en.wikipedia.org/wiki/Shield_wall) | The road runs with the wall on the attackers' right on its 2 long legs. Kept as a layout rule, not as a claim of history |
| Clockwise spiral stairs "for the defender's sword arm" is a myth | [IFLScience](https://www.iflscience.com/why-do-medieval-staircases-usually-go-clockwise-we-promise-its-not-what-you-think-77070) | No rule on stair direction |

Hollowkeep v2 is our own fictional castle. Its crags are the Anvil (high, the keep) and the Horn (low, a tower).

## Decision

1. **A new layout on the same machinery.** Hollowkeep v2 stays stamped generator output (fortress.md Decision 1):
   `voxel::PlanFort` makes integer records, `voxel::StampFort` writes them per chunk, and `sim::HollowkeepTemplate`
   keeps mechanisms, props and lights. The plan's golden hash (`kFortGoldenHash`) changes; the wire does not.
2. **A site on a spur.** 7 terraces climb the spur the bake chose ("The castle on its hill"). Until 2026-12-15 the planner
   stamped 2 basalt crags on the site.
3. **One road to one outer gate.** The land's road climbs the spur to G1. Every other way in costs mana or blasts.
4. **3 wards and the keep, each holdable alone:** the lower, the middle and the upper ward. Each has its own gate and
   walls.
5. **The sanctum stays the keep's ground-floor room** (fight.md "Siege"), now on
   the highest terrace. The terraces' stairs reach it on foot, and 1 secret way from below (the tunnel).
6. **The first side to hold the hall for 5 s claims the castle** and defends it; every later side attacks. Ties go
   to the side that crossed the event dome first. The claim throws the Great Winch, which shuts G2 ("The event").
7. **6 attacker routes** with designed costs and counters; no route is free ("Routes").
8. **Interior lines for defenders:** wall walks, a timber walkway and a fall-back path give defenders
   8-26 s to every defence point ("Defender routes").
9. **Interactions are placed by the plan**, counted per ward and kept under the caps of CLAUDE.md "Replicated
   bodies": at most 48 mechanisms, 48 props, 24 ropes ("Interactions").
10. **Clients know the plan.** Each side makes the plan from its own bake, so a client knows where the bell, the
    wards, the mine zones and the defence points are without a byte on the wire.
11. **Uneven fights scale by integers:** attacker tickets and respawn delays follow the side sizes ("Uneven fights").
12. **A headless siege simulation** tunes the layout: route bots and defender bots on `vortex_server`, a structure
    bench check that every route opens and that the closed castle seals ("Siege simulation").
13. **The planner writes the routes as data** (`FortPlan` siege routes, defence points, ward boxes). They are not
    in `FortPlanHash`: they change no voxel. A layout change moves the routes with it.
14. **New materials: `basalt` and `tuff`** (appended ids; `voxel::MaterialTableHash` and `buildHash` change).
15. **Reset in place** on the world server: the event zone drops its edits and generates the dome's chunks again
    ("Time limits and the reset"). The fixed `hollowkeep.session` ends after its round, as today. The settle of
    roadmap-and-launch.md 3.5 comes later.
16. **Two protocol bumps:** `[castle-6]` (the event's phase, end, tickets, the claim and the spawn choice) and
    `[castle-7]` (the compass's `SiegeMark`). Bars, cauldrons and the bell are Lever-kind mechanisms that the server
    and the client recognise by their place in the plan, so `[castle-5]` adds no wire value. Every other stage
    changes only `buildHash` or nothing.
17. **Walk in, no start spawn** (the owner, 2026-12-02): the event runs on the world server in a sim zone round the
    castle; a player who crosses the event dome (96 m) takes part, with no new connection, no load and no teleport.
    Respawns only after a death: defenders at 4 points inside, attackers at 5 points round the castle ("The event").
18. **A siege compass for defenders:** server triggers from the ops, the respawns and the feet mark breaches,
    spawning attackers, attackers in a ward, gates under attack, the open tunnel, digging and lost spawn points.

## Castle layout v2

### Plan (top view)

Plan metres: x down the hill, z along it (looking down the hill, z runs to the right), heights over the lowest terrace.
`voxel::FortPlanPoint` gives world metres. On the world map x is east and z is south, the plan's (0, 0) is at world
(-187.5, -155.5) and its height 0 is 22.5 m.

| Terrace | Floor (m) | Ward | What stands on it |
|---|---|---|---|
| 1 the gate yard | 0 | lower | the outer gate G1 with its ramp, the market, the stables, the supplies |
| 2 | 6.25 | lower | the old gate (R2), the drain's room under it |
| 3 | 12.75 | middle | G2 in the ward wall, the postern, a wood pile |
| 4 | 18 | middle | the chapel, a wood shed, a hay rick and a trough at the foot of the ward wall, the start of the timber walkway, the shored bay (R4) in its curtain |
| 5 | 24 | upper | G3 in the ward wall, the hall over its kitchen, the well, the bell, the forge |
| 6 | 30.25 | upper | the armory under the shield wall, the mage tower |
| 7 | 38 | upper | the keep |

The levels are the world map's; another map gives its own ("The castle on its hill" 2).

| Place | Plan (x, z) | Note |
|---|---|---|
| G1 | (46.5, -15.75) | its floor 1.25 m under the yard |
| G2 | (26, -16) | a stair along the wall's foot leads up to it |
| G3 | (0.5, -16) | as G2 |
| The hall | (-7, -2.5) | the claim's room |
| The chapel | (8.5, 1) | - |
| The mage tower | (-25.5, -16.5) | a bridge leads from its upper door to the keep's terrace |
| The keep | (-30, -4) | 16 x 16 m, behind the shield wall |
| The armory | (-34.5, -23.75) | - |
| The old gate (R2) | (7.5, -37) | north curtain |
| The drain | (11.5, -37) | north curtain |
| The shored bay (R4) | (-20, -40) | north curtain |
| The repair patch (R3) | on the curtain between the corners (30, -35) and (12, -37) | north curtain |
| The postern | (-1, 36) | south curtain, middle ward |
| The tunnel's mouth (R5) | z 42, past the south curtain | under the keep's south slope |

The way up: the road, G1, the ramp to the gate yard, the stair at the yard's south end, the second terrace, G2, the
third terrace, the stair at its south end, the fourth terrace, G3, the fifth terrace, 2 more stairs at the south ends, the
keep. It crosses every terrace.

### The castle on its hill (`[castle-11]`)

The owner, 2026-12-15, of a castle whose wards stood on the plain: "it looks too bad, everything is offside, main
castle doesnt follow slop, only tower on some huge platrform, other side cutten in mointain, placew all casle on slope
find references how castle looks on slop and how build terraces achitecture". The owner then approved a rebuild: the whole
castle climbs the spur in terraces. The rules before it (2026-12-09 to 2026-12-15) are in
[history/castle-siege/terraced-wards-2026-12-15.md](../history/castle-siege/terraced-wards-2026-12-15.md).

**What real hill castles teach.** The uphill side is the weak side, so the keep and the highest, thickest wall (the
shield wall) stand there ([hillside castle](https://en.wikipedia.org/wiki/Hillside_castle),
[shield wall](https://en.wikipedia.org/wiki/Shield_wall_(castle)), [Katz](https://en.wikipedia.org/wiki/Burg_Katz)).
The wards step down from the keep, and the walls follow the rock
([Spiš](https://medievalheritage.eu/en/main-page/heritage/slovakia/spisske-podhradie-spis-castle/)). One way climbs from
gate to gate ([Hochosterwitz](https://en.wikipedia.org/wiki/Hochosterwitz_Castle)). Long stairs run along battered
terrace walls ([Potala](https://www.thehistoryofart.org/architecture/landmarks/potala-palace/)). A terrace is at least
as deep as the wall below it is high ([terracing
guide](https://www.snohomishcountywa.gov/6968/116721/Retaining-Walls-Terracing)).

The rules:

1. **The site is a spur, and the gate faces down it.** The bake picks the spur as before. The gate looks away from the
   neck (`LandSite::gate`), so the land's road comes up from the village to the lowest terrace. The bake levels no pad. The map's `points.json`
   holds the castle, the village and the cave in their places.
2. **7 terraces at the hill's own heights.** Each level is the mean of the land round the terrace's middle on the crest,
   at least 3 m over the one below (`FortPlan::levels`). No terrace stands on the plain, and none is a platform for the
   whole castle.
3. **The edges follow the contours.** The edge between 2 terraces runs on a contour between their levels, nearer the lower
   one. It is straight between rows 12 m apart, so it is masonry with corners and not a curve of ribs. A terrace is 5 m
   deep or more.
4. **Retaining walls.** Each edge is a battered wall with a smooth face and a plain parapet. The second and the fourth
   edge are ward walls: they stand 5.5 m over the terrace behind them.
5. **3 wards, 3 gates, one way.** The lower ward has terraces 1 and 2, the middle ward 3 and 4, the upper ward 5 to 7.
   The outer gate stands at the spur's foot. Each ward gate is an arch between 2 gate towers at the upper terrace's level,
   and a stair along the wall's foot leads to it. The stairs change ends, so the way up crosses every terrace. The last
   stair, to the keep's court, is steeper (1 in 1), so that its foot stands clear of the keep.
   The jambs that R1 breaks round a portcullis stand on a granite bed: the blasts do not open the floor.
6. **The curtain bends with the spur** (`kLandCastleOutline`). It has 14 corners and 6 flank towers about 35 m apart, and the
   gate towers hold the front. Each walk lies 7 m or more over the ground on both its sides and rises at most 1 in 2. A
   tower joins 2 walks at 2 heights, so the curtain steps down the hill at its towers. The merlons step.
7. **The uphill side is the strong side.** The shield wall is 4 m thick, and its walk is 9 m or more over the ground, 11 m
   behind the keep. The keep stands behind it at the edge of the top terrace, and its front foot goes down to the terrace
   below.
8. **The ground outside stays the hill.** The walls stand on their own column's ground. Only the road's last bend cuts or
   fills land outside the curtain. Where the hill outside is higher than the terrace, the outer wall holds it, at most
   6.5 m (the bench's `hill cut sheer`). A tower there is solid up to the hill and is entered from the walks.
9. **Room for life.** The streets run along the parapets. The ground between a street and the next retaining wall is kept
   for houses, the hall and the chapel.

10. **A pad for each room.** The hall, the chapel, the keep, the mage tower, the armory and the market cross are drawn in their
    own design metres ([castle-interiors.md](castle-interiors.md)). A pad (`FortPlan::pads`) sets a room down as one rigid
    piece: it turns by quarters and lifts, and never bends. `voxel::FortFramePoint` maps a design point by the last pad that
    holds it. The weak spots in the curtain are drawn on a straight wall and set on their run of the curtain the same way.

### The flooded cave way

The owner, 2026-12-15: "add flooded caves route to goblins cave though mountains under castle".
A natural cave leads from the castle to the goblin mines, about 230 m to the south
([goblin-mines.md](goblin-mines.md)). It comes beside the secret tunnel (R5).
The owner, 2026-12-16: "tunnel without enemies only problem of this route is breathing under water".

- **No enemy and no trap** stands in the way. Breath is its only difficulty.
- **The upper end: the cistern.** A wellhouse stands on terrace 4 in the upper ward, at world (-202.5, -135). A spiral stair
  goes down 24 m through the rock to a lobby and an oak door. The door has its bar on the stair's side, so only the castle
  opens it. Behind it lies a hall of 8 x 8 m with a pool, 2 pillars and a step into the water. The pool's far wall is broken,
  and the cave starts there, at `FortPlan::caveMouth` (-202.5, 22.75, -122).
- **The path** runs south for 169 m. It stays west of x = -190 as far as z = 20, because the ground falls on the straight line.
  It turns east there and ends in the far wall of the mine's pillar gallery, at (-170, 22.75, 47)
  ([goblin-mines.md](goblin-mines.md) "The mouth of the flooded cave").
- **The halls and the dives** (`landbuild::Builder::FloodedCave`), from the castle to the mine:

| Place | Length (m) | Air | Mark |
|---|---|---|---|
| The way in | 11 | a low gap over the water | the light of the hall ahead |
| The north hall | 18 | under the roof, a ledge | a lamp; a crystal beside the dive |
| The first dive | 15 | none | a crystal at its end |
| The low hall | 16 | under the roof, a ledge | a lamp |
| The second dive | 17 | none | a crystal at its start |
| The bell | 5 | a small dome | a crystal |
| The third dive | 17 | none | the lamp of the lake |
| The lake | 22 | a roof 5.5 m over the floor level, a ledge, 2 pillars of rock | a lamp |
| The long dive | 23 | none | 2 crystals at its start, 1 at its end |
| The south hall | 14 | under the roof, a ledge | a lamp |
| The last dive | 12 | none | a crystal at its start |
| The landing and the dry way | 28 | dry ground | 2 lamps |

- **The water** stands at y = 22.25, 0.5 m under the floor at both ends. Nothing in the world floods: the way keeps rock round
  it. Every room of the castle but the cistern lies higher, or has 4 m of rock or more to the way.
- **Breath.** The bench swims the way through the generated world (`voxel::FindSwimWay`, `vortex_land --bench flooded-cave`).
  It finds 5 dives, the longest 25.5 m from air to air. The limit is 35 m (`kCaveLongestDive`;
  [swimming.md](swimming.md) "Limits for level design").
- **The rock over it** is 8 m or more over every hall. The quick bench fails under that value.
- **Light.** The way has 7 lamps and 6 lights of crystals, each with the mine's light reach.
- **Who uses it.** Defenders use it as a way out, explorers as a short way, attackers as a long way in that ends at the barred
  door. The siege's sealed check walks from the cistern too (`FortPlan::below`).
- **Its place is fixed.** The cave is drawn for this hill. `voxel::PlanFloodedCave` adds it only when the castle and the mine
  stand where the drawing expects them. The bench fails when the world map has no flooded cave. So a change of either place
  needs a new drawing.

### Heights and sections

| Place | Floor (m over the lowest terrace) | Wall walk or top (m) | Note |
|---|---|---|---|
| The 7 terraces | 0, 6.25, 12.75, 18, 24, 30.25, 38 | - | the world map's levels |
| G1 | -1.25 | - | a ramp of 6 m climbs to the gate yard |
| The ward walls | 12.75 and 24 (the terrace behind each) | 5.5 over that terrace | level walks |
| The curtain | the hill | 7 or more over the ground on both its sides | rises at most 1 in 2, steps at the towers |
| The shield wall | the hill | 9 or more over the ground, 11 behind the keep | 4 m thick |
| G2's and G3's chambers | 5.5 over the terrace | roof 8.5 over the terrace | level with the ward wall's walk |
| The hall | 24 | gable | its kitchen lies 3.5 m under it |
| The keep (the sanctum's floor) | 38 | 60 | 22 m high |
| The undercroft, the cistern and the jail | 33 | - | in the rock under the sanctum, 5 m down |
| The secret tunnel | 17.5 at its level leg | - | 2.25 m high |
| The well | 24 | shaft 28 m down | 1.5 m across, water in its last 2 m |

### Room list

| Room | Ward | Size (m) | Function |
|---|---|---|---|
| The gate yard and the market | lower | about 15 deep | the first ground inside; 7 stalls, the stables |
| G1 | lower | passage 3.5 wide, 3.5 high | a barred double door between 2 gate towers; the curtain's walk goes over it |
| The second terrace | lower | - | the old gate's niche, the way to G2's stair |
| G2 | middle | passage 3 wide, about 10 long; a chamber over it | 2 portcullises 5.5 m apart, 3 murder holes, a barred double door |
| The middle ward | middle | terraces 3 and 4 | the chapel, the postern |
| The timber walkway | middle | 1.5 wide, on 2 struts | from terrace 4 over the street to the walk of G2's wall |
| G3 | upper | passage 3 wide, about 7 long; a chamber over it | 1 portcullis, 1 murder hole |
| The hall and its kitchen | upper | 12 x 8, 2 storeys; the kitchen under it | the claim's room; D1 |
| The mage tower | upper | an octagon 9 across | alchemy, library, study, observatory |
| The armory | upper | 12.5 x 4.5 | a forge and the racks |
| The keep | upper | 16 x 16, 22 high; shell 3 m low, 2 m high | the sanctum, the guard hall (D2), the bedchambers, the solar |
| The undercroft, the cistern, the jail | upper | 6 x 4, 3.5 x 3.5, 9 x 6.25 | under the sanctum; the tunnel's inner end |
| The wellhouse and the cistern of the cave way | upper | 4 x 5; under it a hall 8 x 8, 4 high | the upper end of the flooded cave way |
| The secret tunnel | outside | 1 wide, 2.25 high | a spiral down from the cistern, a sloping leg, a level leg, a tuff plug, a cleft with steps |
| The postern | middle | a door 1 x 2.25 in the south curtain | the defenders' sally |
| 6 flank towers | all | 7.5 across, the 2 at the shield wall 9 | doors onto both walks and to the ward behind (not where the hill buries the foot) |

### Towers that cover each other

The 6 flank towers stand about 35 m apart on the curtain's corners, and G1's 2 gate towers hold the front. The 4 gate towers of
G2 and G3 stand 7 to 10 m over the terrace below them. Each terrace's parapet covers the one under it. The keep's top covers
all 7.

### What the stamper must learn

| New record or rule | What it stamps | Stage |
|---|---|---|
| `FortShape::Crag` | a basalt plug from an integer outline (8-12 corners from the site's hash), a 70-degree face, joints as deco ids | `[castle-1]` |
| `FortShape::Scarp` | the rock-cut face along a wall run: the ground cut to a 70-degree basalt face, 5-6 m high | `[castle-1]` |
| `FortShape::Road` | the ring road as a cut-and-fill bed on the slope (1 in 10), with a low basalt kerb on the downhill side (none within 4.5 m of either end, where the drawbridge's deck and the camp's pad meet the bed) | `[castle-1]` |
| Ward walls on their own polygons | the core's walls and the barbican's walls as Wall runs, each with its walk height (fortress.md `FortWalk`) | `[castle-1]` |
| A bent passage | a passage (Vault) that turns 90 degrees inside a gate tower (G3) | `[castle-2]` |
| 2 portcullis slots in one passage | 2 grooves 6 m apart, 5 murder holes between them | `[castle-2]` |
| Stairs cut in rock | a straight stair (the scaffold's flight rule) cut into a Crag record | `[castle-2]` |
| A shored bay | a 3 m wall bay whose foundation stands on 2 wood props in a cellar over the `tuff` band | `[castle-3]` |
| A filled-in gate | a brick infill in a granite arch, the old passage behind it as air | `[castle-3]` |
| The latrine chute | a 1 x 1 m shaft through the core's south wall, from a plank seat to the cliff | `[castle-3]` |
| The well shaft | a 1.5 m round shaft, 28 m down, water voxels at its foot | `[castle-3]` |
| The stair tunnel | the culvert's Tunnel record with steps (0.25 m rise), and a tuff plug at its mouth | `[castle-3]` |

### Materials (appended ids)

| Material | Tier | Look | Hardness | Density kg/m^3 | C / S / T kg/m^2 | Why |
|---|---|---|---|---|---|---|
| basalt | 1 | dark grey, columnar joints | 7.5 | 2900 | as granite | crags and scarps: the blast does not carve them, Meltdown Beam bores them slowly |
| tuff | 2 | pale yellow-grey, soft | 1.5 (e) | 1400 | 20 000 / 5 000 / 1 000 (e) | the mine band and the tunnel's plug: fast to dig, weak under load |

Everything else is fortress.md's matrix. Terrain `stone` stays 3.0.

**Relief** (the owner's rule of 2026-12-02, built after `[castle-3]`). Plinth and string courses, the walk's course,
quoins and the dressed surrounds of slits and windows stand a voxel proud in `granite_quoin`. The outer 0.25 m of
every wall face is laid in blocks of 0.75 x 0.375 m, about 1 in 5 in `ashlar_dark` and 1 in 7 in `ashlar_warm` (2 more
appended materials with ashlar's hardness and bonds). Stone corbels carry the hoardings' putlog beams; the lean-tos'
timber frames stand proud; ivy (`leaves`, no collider) grows on parts of the north and east curtain, clear of the
weak spots.

### Footprint, voxels and chunks

- Footprint: about 136 x 80 m with the ditch, the road and the cleft (the castle inside the walls about 112 x 56 m).
  The session's play bounds grow from today's 148 x 120 m to about 160 x 128 m (40 x 32 chunks).
- Chunks: the castle's columns hold about 680 chunk columns; at 2-4 dense chunks per column (crags 8-12 m, walls
  9 m, the keep 22 m) the castle makes 1 400-2 000 dense chunks (e), against 780 today. With the window's other
  columns the session uses about 5 000 of 12 288 slots and the game stays under 7 000 (e). `[castle-1]` measures it
  by the `store a/b` line inside the keep.
- Stamp cost: under 2x a land chunk (fortress.md "Budgets"); the crags are cheap (one material, a solid interior).
- Released parts: every designed neck stays under worldgen.md's 45 000 voxels per part (the shored bay: 3 x 8 x 2 m
  = 24 576 voxels).
- Measured before the rooms (world map, dev build, with the relief): 317 records planned in 51 ms. A chunk round the castle's middle
  costs 158 us against 89 us without the castle (1.8 times a land chunk). The offline game's store holds 5 912-6 744
  of 12 288 slots in the castle's views, over the 6 500 aimed at; the castle adds about 1 550 slots in every view. The
  bench's fort run: 0 defects in every check, 4.0 s. `hollowkeep.session` covers 200 x 152 m, so that the ground
  before the old gate's stair lies in it; `-dm` covers 176 x 120 m (smaller bounds cut the road's west leg).

## The event

The plan coordinates in this section's older paragraphs are from the layout before 2026-12-16; the rules hold.

The owner, 2026-12-02: defenders do not spawn in the hall at the start; players walk in from the open map; the first
group in the event area or in the hall defends; crossing a round zone connects the player to the event; a compass shows
defenders where the siege happens; attackers spawn round the castle on different sides. This section is the design
that follows from it. Sides are parties ([world-4]): a party is one side, a player without a party is a side alone.

### Entry: walk in from the open world

Nobody spawns at the event's start. A player walks to the castle across the open map and crosses the **event dome**.

**Where the event runs.** On the world server (`mode = world`, open-world.md), not on a separate area server. The
player is connected already ([world-1]'s start without flags) and the world server already sends the terrain round the
feet ([world-2a]). So the hand-over changes the rules and the audience only: no new connection, no load screen, no
teleport. The fixed `hollowkeep.session` (`mode = siege`) stays for the bots, the gates (G22, G23, G30) and private
servers; it runs the same event rules, with its play bounds as the dome's box plus the band.

**The dome.**
- Its centre is plan (59, 32) at the outer ward's floor (the castle's middle; world (-145, 20.7, -148) on the world
  map). Its radius is 96 m: the castle's corners are 82 m from the centre, the attacker spawn points 44-77 m.
- Membership is by the quantised feet on x and z only (a circle on the ground, integer centimetres, squared in int64):
  a player who flies or climbs over the castle is still inside. The server decides it once per tick.
- The approach band is the ring from 96 m to 120 m. A player in the band is in the event zone (below) but not in the
  event: the player sees the fighters and the bodies, and takes no part.
- **What a player sees (decided):** a faint dome shell (the play-bounds curtain shader, `Engine::SetPlayBounds`, drawn
  as a half sphere) that shows within 24 m of it and fades with distance; it is grey in `Open`, amber in `Muster` and
  red in `Live`. Banner poles (a 4 m pole with a cloth, stamped by the planner, about 38 poles 16 m apart on the
  circle; a pole that would stand in a wall, a road or water is left out) mark it on the ground. No ground marks: a
  603 m ring of terrain edits changes trees, roads and villages for a line that the shell draws already.
- At the crossing the HUD shows one line for 3 s: `HOLLOWKEEP - <PHASE>` and the role (`YOU DEFEND`, `YOU ATTACK`,
  `OPEN - THE FIRST GROUP IN THE HALL DEFENDS`).

**The event zone.** The server keeps one sim zone for the castle ([world-2b2]'s sim zone):
- A fixed window of 72 x 72 chunks round the dome's centre (the band, 120 m, plus the 3-chunk flood margin, rounded
  up), with the Hollowkeep template (mechanisms, props, lights). It does not move.
- It loads when a player's feet come within 200 m of the centre (as [world-2b2]'s spawn is a member without a player,
  the castle is one while a player is within 200 m) and ends 60 s after the last one leaves 200 m, only in `Open`. A
  walk at 7 m/s from 200 m to the band takes about 11 s; the load takes about 3 s (e). Until 2026-12-09 the radius was
  300 m: the village, about 242 m from the dome, then kept the zone (14 400 slots) loaded all session, and the zone
  budget leashed players who walked out.
- Players come first: the zone loads only while the budget still has room for one more lone zone after it, and a
  player whose new zone does not fit ends it early (`Server::Impl::YieldEventZone`: nobody in it or on the way in, in
  `Open`, no conjured matter waiting; `Castle: the event zone N ended at tick T: a player's new zone needs its slots`).
- A player whose feet enter the band transfers into the event zone ([world-2b2]'s transfer: the zone is loaded, so
  the move happens between 2 ticks); a player who leaves the band transfers back into a world zone (a new zone loads
  while the player plays on in the event zone, as a split). The castle's 44 mechanisms and 48 props come to the player
  as `EntitySpawn` at the transfer, 24 m before the dome (about 30 KiB, 3 s at a walk).
- **Loose leash:** a member's client window (48 chunks) may stand past the event zone's fixed window. Chunks there come
  as `ChunkData` from the shared edit store, else the client generates them (open-world.md "The edit store": it feeds a
  client whose window enters a chunk that no sim zone holds). Casts still fit the zone's window
  (`sim::CastFitsRegion`, `insideWindow`): a cast whose centre is past it is refused `Outside`.
- **Rules by zone:** the world mode stays a sandbox (`sim::SandboxRules`); the event zone runs the siege rules
  (`GameMode::Siege`, this section) for players in the dome only. A player in the band takes no damage and deals none.
- **The dome guard:** a cast or spell of a player outside the dome whose op box meets the dome is refused `Outside`
  ([area-1]'s guard on the dome). Nobody shapes the castle from outside, and the castle stays pristine between events.
- Store: 72 x 72 columns at about 2.5 dense chunks per column near the castle are about 13 000 slots (e). With the
  spawn's wide zone (about 18 700) the server holds the castle and 3 lone zones (e); `[castle-8]` measures it.

**As built (`[castle-8]`, in part).** The session key `castle_event = 1` (`SessionConfig::castleEvent`; it needs
`zone_window` and `generator = land`) starts the event on `world.session` (`Server::Impl::StartCastleWorld`,
`ServerCastleWorld.cpp`): a round of `ServerSettings::castleRoundTicks` or 10 min, a hold of 30 s, 2 players at
least, as designed. These parts differ from the design:
- The event zone's window is 80 x 80 chunks, not 72: 72 left only about 117 m east of the centre before the leash.
  It asks for the curtain's box first and makes the bodies once that box is loaded (`BuildCastleBodies`).
  `EndIdleZones` never ends it, and `Server::ZoneCount` does not count it. It holds 14 404 store slots (m; the
  estimate was 12 575).
- The hand-over (`PlanZonesNow`, `MovePending`, `MovePlayer` -> `CastleMoved`): a player within 120 m of a built castle
  moves into the event zone; a member stays while within 124 m and is planned into a world zone from 108 m out.
- Rules by zone go through `CastleScope` (the event's rules, template and zone; `PlayersBySlot` and `SendToJoined` see
  the event zone's members only). The dome guard judges a spell at `SpellAimPoint` plus 8 m.
- Open (2026-12-04): the dome shell, the banner poles, the HUD line at the crossing, charges for the members' casts
  (they cast as in the sandbox), the event's `Live` for more than one attacker side, the leave rule, and the owner's
  windowed walk to the castle. The `[castle-6]` paragraph lists attacker sides beyond 2 and the leave rule as built on
  2026-12-04 on `hollowkeep-event.session`; this list does not say if they also work in the event on `world.session`.

**What this reuses and what is new.**

| Part | From | Use here |
|---|---|---|
| The connection, the start without flags | [world-1] | a player on the world server is connected before the castle |
| The edit store, the window round the players | [world-2a] | the event zone's terrain; the loose leash's chunks |
| Event audiences, `SkipEvent` | [world-2b1] | terrain ops in the dome reach every client whose window meets them; bodies and players reach the event zone's members |
| Sim zones, the transfer, the budgets, a member without a player | [world-2b2] (on `feature/zones`, not merged) | the event zone, the hand-over at the band, its slots in the budget |
| Parties as sides, no damage inside a party | [world-4] | the defenders' and attackers' sides |
| The guard, the approach band, the leave under fire | event-areas.md [area-1], decision 7 | the dome guard, the band, the leave rule below |

New: the event zone (a fixed window that loads by distance and carries a template), the loose leash, rules by zone, the
dome (data in the plan, the shell, the poles), membership by feet, the reset in place ("Time limits and the reset").
Not used: [area-1]'s prompt, the parked local world and its swap, `Hello::entry` and [area-2]'s rebuild of a whole
`net::Server`; an offline game has no server, so it has no event (below).

**Offline.** An offline game (no server, or `--offline`) draws the dome grey with the HUD line
`THE SIEGE NEEDS THE SERVER - PLAYING OFFLINE` at the crossing, and the castle stays a sandbox place, as today.

**Leaving.** A member who crosses the dome outward leaves the event. A leave within 5 s of damage from another side
counts as a death credited to that side (event-areas.md decision 7, cause `Leave`). The server keeps each slot's side
until the event ends: a player who comes back keeps the old side. So a defender cannot leave and come back as an
attacker.

### Phases

| Phase | Wire value | What happens | Ends |
|---|---|---|---|
| Open | `Warmup` (0) | The castle stands open: G1's bridge down, every gate up. No damage. Casts inside the castle box are refused (the held state of roadmap-and-launch.md 3.5). Players walk in and look round | a claim |
| Muster | `Muster` (4, new) | 45 s. The defenders close the gates and set up: their casts work inside the castle box (walls, barricades); attackers' casts inside the box stay refused. No damage | 45 s, and at least 1 attacker side in the dome |
| Live | `Live` (2) | 600 s. Damage counts in the dome; every route is open | a win, or time |
| Ended | `Ended` (3) | 10 s, the result on every member's screen | the reset |

### The guide

The owner's 4-player playtest (2026-12-09): players reached the castle, found a gate shut and magic off, and did not
know how to start the event. So, presentation only (no wire change; the client plans the castle as the server does):

- **The marker.** In `Open`, a world marker over the hall (`START THE EVENT HERE - THE HALL`, with the distance), on
  the screen's edge when the hall is out of view, and the map landmark `EVENT START` at the hall.
- **The lines.** In the dome in `Open`, three lines at the left: what the event is, how to start it (stand in the hall
  for the claim's 5 s), and that magic is off inside the walls until a group claims the hall. In `Muster`, an attacker
  reads when its magic comes back; a defender when the attack starts.
- **The prompt.** In the hall, over the crosshair: the claim's words and time, or the contest.
- **The refused cast.** `Cast not run:` says why magic is off and when it comes back (`sim::CastleHeldReason`).
- **The gates.** `Open` raises G2's two portcullises and G3's, as the phase table says (G3 stayed down before, so
  the way to the hall was shut while casts inside the walls are held).

As built (2026-12-09, reviewed): `sim::MakeCastleGuide` and `sim::CastleHeldReason` make the words from the
`CastleEventView` (`CastleGuide.*` sim tests); `SessionGame::DrawCastleGuide` draws them on the game HUD and logs
`Castle: guide: marker ...` when they change, and adds the map's landmark once the round shows the event (only the
landmarks change; the map's known texels stay). `Server::Impl::CastleGatesUp` raises every portcullis that is not on
its way up when the event opens, after each reset (the world server's `BuildCastleBodies` too) and when nobody came
to attack (`CastleEventNet.EveryPortcullisStandsOpenWhileTheCastleIsOpen`,
`EventZone.TheResetBringsThePristineCastleBackToAClientInView`). The offline game has no event and no guide. Owner
check 68 looks at it in a window.

### Roles: the claim at the hall

- **The claim.** In `Open`, a side claims the castle when a living member stands in the hall (D1's room: the hall's
  ground floor, a plan box) for 5 s (300 ticks) and no player of another side is inside the outer curtain. The HUD
  shows the progress to every player in the dome (`CLAIMING HOLLOWKEEP 3 S`).
- **Contested.** A player of another side inside the outer curtain stops the progress (it does not reset); the HUD
  says `CLAIM CONTESTED - 2 OTHERS INSIDE`.
- **Ties.** After 20 s of contest in one claim (counted in ticks, the pauses added), the side in the hall whose first
  member crossed the dome first claims (the server keeps each side's entry tick; equal ticks: the lower side id). This
  is the owner's "who came first". Players of other sides inside the outer curtain at that claim are moved out to the
  nearest attacker spawn point (a respawn teleport: a new `lifeSeq`, never a correction). This is the only move at the
  event's start, and it happens only after a contest.
- **A lone player** is a side of 1 and may claim. `Muster` then waits for attackers ("Time limits").
- **The result.** The claimer's side is the **defenders** (team 1, `sim::kSiegeDefenders`). Every other side in the
  dome, and every side that enters the dome later, is an **attacker side**. A player who enters the dome during
  `Muster` or `Live` is an attacker (the crossing line says it) unless the player is in the defenders' party.
- **The defenders' party.** A side joins the defenders only by the party invite of a defender ([world-4]; at most 4
  members). A member who leaves the party becomes an attacker side alone at its next respawn.
- **The Great Winch stays, as the gate-closing act.** The claim throws it: G2's 2 portcullises drop (until
  `[mech-3]`: the server sets the 2 levers), so the castle is shut when `Muster` starts. In `Muster` and `Live` the
  winch works by hand for every side (attackers inside can raise it). It is no longer the claim: the hall claim needs
  the claimers inside the walls, which is the owner's rule.

**As built (`[castle-6]`).** The rules are `vortex.sim:castle` (server state only): `sim::StepCastleEvent`,
`sim::MakeCastleEventPlan`, `sim::DefaultDefenderPoint`, `sim::DefaultAttackerPoint`, `sim::CastleTickets`,
`sim::CastleRespawnTicks`, `sim::CastleHoldTicks`, `sim::CastleSidesIn`, `sim::CastleCastHeld` and
`sim::MakeCastleHudText` (GPU-free; offline the game shows `sim::kCastleOfflineLine`). The server runs them with
`event = castle` (`FightRules::castleEvent`) on `hollowkeep-event.session` (61 x 60 chunks). Until the Great Winch
(`[mech-3]`) the claim drops G2's portcullises by their levers. Details the design did not fix:
- A side is a party (its leader's kept side) or a player alone (side 2000 + slot + 256 x the slot's leaves). Every
  attacker side is team 2 with its own side id; `sim::FighterState::side` decides friendly fire, so attacker sides
  hurt each other. `sim::CastleSideTag` gives each side the lowest free tag 1-255 for the roster and the
  `RoundUpdate`. When all tags are taken, the tags of sides with no member are freed (not the defenders', not the
  claimant's).
- The held box refuses a cast with `CastRejection::Held` (15). A blast is judged at its aim point; a spell at the
  point the caster looks at, 64 m at most.
- A death by the leave rule is `DamageCause::Leave` (7).
- The spawn choice is `SpawnChoice` (message 30, 2 B), kept for the next respawn only. The server checks it: a
  defender's lost point gives the default, and so does an attacker's point with a living enemy within 20 m.
- A headless game client with `--screenshot F` takes `F-castle-<phase>.png` 90 frames into each phase.
- Wire: protocol 25 (`RoundPhase::Muster` 4, `RoundEnd::Broken` 6) and protocol 27 (the castle tail of `RoundUpdate`,
  `sim::CastleEventView`: 23 B without an event, 43 B + 3 B per side with one; the side tag in `RosterEntry`).
- Forfeit: `sim::CastleEventRules::forfeitTicks` (1800) `Live` ticks with no defender in the dome end the round
  (`RoundEnd::Forfeit`, `sim::CastleForfeitWinner`): the attacker side with the most credited kills wins; a tie goes to
  the side that entered the dome first, then the lowest side id.
- The held box is judged where a spell's operations land (`sim::CastContext::held`, `sim::SpellRefusal::Held`), not
  where the caster looks: an arc or a stair drawn over the wall into it is refused.
- Open: the tie-break's move-out to the nearest point, each end kind once in the siege gate's runs, the owner's
  windowed check of the HUD.

### The gate-closing rule

- The claim drops G2's 2 portcullises (above). G1's bridge, G3's portcullis and every door keep their state: the
  defenders close them by hand in `Muster` (G3's lever is 5 s from the hall).
- In `Muster` and `Live` every gate works by its lever, winch or door for every side. A gate is no team lock:
  attackers inside can open it for their friends. A door barred from its inner side ("Interactions") refuses a use
  from the outer side.

### Win conditions

1. **Held** (attackers; fight.md's rule per side): a `Live` tick with exactly 1 attacker side in the sanctum and no
   defender holds it for that side; any other tick breaks the hold. 30 s (`hold_seconds`) of continuous hold wins for
   that side (`RoundEnd::Held`). 2 attacker sides in the sanctum are contested: the hold breaks.
2. **Time** (defenders): `round_seconds` (600) run out (`RoundEnd::Time`).
3. **Broken** (defenders, new `RoundEnd::Broken` 6): every attacker side has 0 tickets and no living player.
4. **Abandoned** (a handicap, not a win): no living defender inside the outer curtain for 20 s in `Live`. Then the
   hold needs only 10 s until a defender comes back inside.
5. **Forfeit**: no defender in the dome for 30 s: the attacker side with the most credited kills wins (`Forfeit`); no
   attacker side: the event ends with no winner.

Kills count in the score and give xp ([area-3]); they never end a siege.

### Spawn points

Nobody spawns at the start: each player is where the walk ended. A respawn happens only after a death in the dome.

| Point | Where | Room | Lost when | Note |
|---|---|---|---|---|
| D1 the hall | the hall's design point (64, 4, 40) | the hall's ground floor | an attacker alive in the room and no living defender there for 10 s | the claim's room |
| D2 the keep's guard hall | the keep's design point (100, 17.25, 42) | the guard hall, outside the sanctum box | as D1; also while an attacker side's hold runs | the last point |
| D3 the north flank's upper tower | under its roof, at the corner (-8, -40) | the tower's top | as D1 | covers the north slope |
| D4 G2's chamber | (25.6, 18.25, -16.9) | the chamber and its 2 gate towers | as D1 | the forward point; lost first |
| A1 north | (0, -54) | - | - | the north slope: the old gate (R2), the mine (R4) |
| A2 east | (58, -34) | - | - | beside the road: the gates (R1), the repair patch (R3) |
| A3 south-east | (22, 44) | - | - | the south slope: the tunnel (R5) |
| A4 south | (-24, 58) | - | - | the south slope under the keep |
| A5 west | (-60, -8) | - | - | the hill behind the shield wall |

- The plan stores the points (`FortPlan::defenders` with their rooms, `attackers`; D1 and D2 are also `defenderSpawn` and
  `fallbackSpawn`). An attacker point stands on the land (a ray from 40 m
  over it), at least 8 m from every wall, scarp foot and road, outside the outer curtain and inside the dome; the
  planner moves a point that fails out along its bearing from the centre, at most 12 m, and a plan test fails if it
  still fails. Each point is a 6 m spawn area for the spawn guard (no spell of the other sides reaches it).
- **A lost defender point** gives no respawn; it is regained after 10 s the other way (a living defender in the room
  and no attacker). The compass marks it ("Siege compass"). Attackers never spawn at a taken point: their respawns
  stay outside the walls.
- **Choice.** During the respawn delay a dead player picks a point with the keys 1-5 (the HUD lists the points with
  their bearing). The default for a defender is the free point nearest to the place of death. The default for an
  attacker is the point where the own side has the fewest living players within 30 m (ties: the one farthest from
  the defenders' living players), so one side's deaths spread round the castle. A point with a living player of
  another side within 20 m is never the default.
- **No free defender point:** a dead defender waits (`NO SPAWN - RETAKE A HALL`) until one is regained; the Abandoned
  rule runs as usual.
- The party spawn ([world-4]'s `PartySpawn`) does not apply in the dome: it would put attackers inside the walls.

### The escape tunnel in the event

- The tunnel is open to everyone who finds it. The defenders use it to sally (strike the attackers' points, cut the
  attackers' bridges from behind) and to escape. Its mouth lies inside the dome.
- A defender alive outside the outer curtain when the attackers win by `Held` counts as **escaped**: the result shows
  it, and it earns the survivor's xp ([area-3]), not a loss.
- Rule 4 above stops a "run away and wait for the time" defence: an empty castle falls in 10 s of hold.

### Siege compass (defenders)

A ring round the crosshair (radius 140 px at 1080 p, HUD quads, 35 % alpha) shows the defenders where the siege
happens. Each mark is a short wedge at its bearing from the player relative to the view (the top is ahead), coloured by
kind; the newest mark's text shows under the status line for 4 s. The ring shows only to defenders in `Muster` and
`Live`. The server decides every mark from what it already has; the client knows the places from its own plan
(Decision 10), so a mark sends a kind and an index.

| Mark | Trigger (server) | Stays | Text |
|---|---|---|---|
| Breach | After an op through `Server::Impl::EmitOp`, each wall bay whose box meets a chunk in the op's `EditReport::changed` is tested: the lines across the wall's thickness in the bay, from the floor to 2 m, that are air all the way through. 112 or more lines (1 m x 1.75 m) is a breach; the drain and the plug need 64 (1 x 1 m). The bays are the plan's wall runs cut into 4 m pieces (about 110 (e)) and the weak spots, each one bay | while the test holds (a seal clears it), bright for 10 s when new | `BREACH - NORTH CURTAIN (OLD GATE)` |
| Attackers spawn | an attacker respawn at A1-A5 | 15 s after the last respawn there; the count of respawns in it | `ATTACKERS SPAWN - EAST (3)` |
| Attackers in a ward | every 30 ticks: living attackers with their feet in a ward box (the barbican, the outer ward, the core, the keep, the tunnel) | while 1 or more are in it, and 5 s after; at the mean of their feet in 4 m steps | `3 IN THE OUTER WARD` |
| Gate under attack | an op whose box meets a gate's or a door's box (the plan's `closed` boxes and the doors), `[mech-1]`'s damage to its mechanism, or an attacker's Use on it | 10 s after the last | `G2 UNDER ATTACK` |
| Tunnel plug broken | the plug's bay test (as a breach, 64 lines) | until the event ends | `TUNNEL OPEN - THE CLEFT` |
| Digging | an op whose box meets the mine zone (R4's tuff band, plan data); replaces the listening gallery's HUD line | 10 s after the last | `DIGGING UNDER T1` |
| Spawn point lost | D1-D4 lost (above) | until it is regained | `D4 LOST - THE WINCH ROOM` |

- At most 32 marks; over the cap the oldest mark that is not sticky goes. The bell ("Other interactions") stays: its
  8 s of attacker positions is the close view, the compass the far one.
- **Attackers see** only the breaches their own side opened (the op's caster's side), for 10 s, so a party gathers at
  its breach; nothing else. The compass is the defenders' edge.
- **Cost:** a bay test reads at most 20 x 32 x 16 voxels (10 240) and runs only for bays that an op met: under 0.1 ms
  per op (e). Ward counts: 5 boxes x the players, every 30 ticks.
- **Wire:** `MessageType` `SiegeMark` (server -> client, events channel, to the defenders; a breach also to the side
  that opened it): `type u8, mark u8 (0-31), kind u8 (0 clear, 1 breach, 2 spawn, 3 ward, 4 gate, 5 plug, 6 digging,
  7 point lost), place u8 (the index in the plan's list of that kind), count u8, x i16, z i16 (plan metres x 4, ward
  marks only), flags u8 (1 new, 2 sticky)`, 11 B. Sent on a change only; a ward mark at most twice a second. Under
  0.3 kB/s per defender (e). The kinds are wire values.

**As built (`[castle-7]`, in part).** `sim::SiegeCompass` (server only, `vortex.sim:castle`) with
`sim::MakeSiegeCompassPlan`. Where it differs:
- `SiegeMark` is message 31 of protocol 25 and has 10 B, not 11. `net::Client::SiegeMarks()` keeps the marks by slot.
  The server logs `Compass: mark K <kind> place P count N at (x, z)` for each mark.
- The ring is 70 HUD pixels (times the text scale) round the crosshair; a square per mark; the text names the place
  by its index.
- The plan has 91 wall bays (a bay at a gate gap, a door, a gate or a weak spot is left out). A bay's lines run from
  0.25 m inside the inner face to 2.5 m past the outer face, 1.75 m high (`sim::BayLinesThrough`); 112 free lines
  (`sim::kBreachLines`) is a breach. The weak spots, the gates' breaches and the plug use the older rule: a breach
  opens when half of its colliders are gone. A bay test costs about 0.1 ms (e; 0.068 ms measured for lines 3.75 m
  deep).
- A new breach also goes, while fresh, to the side of its opener (`Server::Impl::opCaster`). An attacker sees the
  ring only while it holds a mark.
- A gate is marked (kind Gate) when a mechanism within 2 m of it is hit by a blast or a spell
  (`sim::BlastResult::mechanismHits`) or used by an attacker (`sim::SiegeCompass::OnGateTouch`).
- The bell's marks are Ward marks with places from `sim::kBellPlace` (64), at most `sim::kBellMarks` (8), one per
  attacker inside the outer curtain ("Other interactions").
- Open: the place names.

### Uneven fights (1v1v1, 2v1, 1v2)

Let `D` be the defenders' count and `S` an attacker side's count, at the start of `Live` and at each dome entry.

| Knob | Rule | 1 defender vs a side of 2 | 2 defenders vs 1 | 1 vs 1 vs 1 |
|---|---|---|---|---|
| Attacker side tickets | `4 D + 2 S` (a death costs 1; a new member in the dome adds `2`) | 8 | 10 | 6 each |
| Respawn delay (ticks) | `clamp(180 x own count / largest enemy side, 120, 600)` | def 2 s, att 6 s | def 6 s, att 2 s | 3 s all |
| Hold time | 30 s; 10 s when abandoned | - | - | - |

- A lone defender is not hopeless: the compass and the bell show where the attackers are, the interior lines are
  short, and a single gate closed in time costs a lone attacker 60-90 s.
- In 1v1v1 the 2 attacker sides fight each other too (friendly fire is off only inside a party). The second side
  can steal the first side's breach (the product's "initiative changes hands"). Their spawn defaults keep them on
  different points.
- The siege simulation tunes these numbers for each case ("Siege simulation"); the targets are there.

### Time limits and the reset

- `Open`: no limit (the castle is a place on the map). `Muster`: 45 s, extended while no attacker side is in the dome
  (the HUD says `WAITING FOR ATTACKERS`); after 10 min with no attacker the event goes back to `Open` and the gates
  open.
- `Live`: 600 s. `Ended`: 10 s.
- **Reset in place** (the world server has no area server to rebuild): after `Ended` the HUD tells every player in the
  dome `HOLLOWKEEP RESETS IN 60 S - LEAVE THE WALLS`. At 0, players still inside the castle's box are moved to the
  nearest attacker point (a respawn teleport). Then the server despawns the event zone's bodies, drops the edit
  store's entries of the dome's chunks, generates them again (the castle is stamped by the generator), sends each
  chunk that was edited as `ChunkData` to every client whose window holds it, and makes the template's mechanisms,
  props and lights again. The event goes back to `Open`. Target: under 3 s of server work, and 0.5-3 MiB per client
  in view (e: 300-1 000 edited chunks).
- **The reset is spread over ticks** (cleanup.md P1): no tick of it may cost a frame. The moves and the despawns run at
  the reset tick; then the server makes at most 4 edited chunks again a tick (generate, install in every zone, queue
  the `ChunkData`; about 0.3 ms a chunk on the Windows PC (m), more on the UHD 620 laptop (e)), and on the tick after
  the last one (at once when none was edited) it makes the bodies again and opens the castle. Chunks an operation
  edited meanwhile (an expiry of conjured matter) are made again too, looked for at most 3 times. Each chunk is made again whole within one tick, in every zone that holds it, so no zone copy and no hash
  check ever sees half a reset. Until the castle opens the event stays `Ended` (no zone end, no new round, no claim),
  the dome guard refuses every cast that may reach the dome, members' too (a chunk not made again yet must not be
  edited), the dead wait for the opening (a respawn would follow the old castle state), and a member whose feet the
  batch's made-again terrain holds is lifted. Members and clients see
  the castle come back over a fraction of a second (96 chunks: 24 ticks, 0.4 s); a chunk not made again yet stays as
  it was, the same on the server and the client, so its hash checks keep comparing it.
- The fixed `hollowkeep.session` ends its session after the round (`end_session = 1`), as today.
- As built (`ResetCastle`, `BeginCastleReset`, `ResetCastleChunks`, `FinishCastleReset`): the warning is
  `ServerSettings::castleResetTicks` (60 s); the batch is `kCastleResetChunksPerTick` (4), the looks
  `kCastleResetRescans` (3); a chunk sent again is out of a client's hash checks until its data went out
  (`Peer::resetHold`). `Server::ResetCastleNow` and `Server::StartCastleReset` run it for the tests. Measured
  (2026-12-07, Windows PC): 30-31 chunks over 9 ticks, at most 3.2-5.1 ms a tick.

## Routes

### Attacker routes (unopposed times for 1 player, (e); the simulation measures them)

Mana: 100, 10/s back (magic.md "Casting"). Blast: power 6.0, 1.0 m radius, 3 charges, 1 back per 1.2 s. Run 7 m/s. "Walk"
is the bench's walk with the breaches open, from the route's first step to its goal, on the world map (measured).

| Route | Way | Opens with | Goal | Walk (m) | Defenders' counter |
|---|---|---|---|---|---|
| R1 The gates | the road, G1, the gate yard, the second terrace, G2, the middle ward, G3, the upper ward, the keep | Meltdown Beam at G1's and G2's leaves; the ashlar jamb beside each portcullis, bored or blasted | the sanctum | 242.3 | murder holes and cauldrons over G2 and G3; both portcullises of G2 dropped with attackers between; the bars |
| R2 The old gate | from the north slope up spell stairs to the filled-in gate, into the second terrace; then R1's way from G2 | about 14 blasts on the brick (`Hollowkeep.BasicBlastsOpenTheOldGate`) | the lower ward | 167.0 | the north flank's towers; props or a Barricade Wave across the breach |
| R3 The climb | from the north slope up spell stairs to the gap in the repair patch's parapet | climbing | the gate yard | 46.5 | shove climbers with Punch; the towers' slits |
| R4 The mine | from the north slope into the tuff under the shored bay, cut its 2 props, over the fallen bay into terrace 4 | Meltdown Beam in tuff; 2 blasts on the props | the middle ward | 14.5 | the compass marks the digging; fill the bore |
| R5 The secret tunnel | the cleft on the south slope, the tuff plug, the tunnel, the spiral, the cistern | 2-3 blasts on the plug | the sanctum | 91.9 | the tunnel is 1 m wide; its torches go out |
| R6 The latrine chute | from the middle ward up the 1 m shaft in the upper ward's wall | Updraft; 1 blast on the seat | the hall | not walked | a blast or a held crate in the shaft |
| R6b The slop drain | from a ledge in the chute along the kitchen's drain | blasts in the duct | the kitchen | 9.1 | the kitchen's barred door |

A route that opens a lower ward leads on by the gates above it: a castle on terraces falls ward by ward. Only R5 passes
them all. How a player finds the tunnel: the cleft is a cut with steps in the south slope and the plug is tuff, a different
colour in the rock. The bench walks R1 to R5 and R6b ("Static checks first").

### Defender routes (from D1, the core's hall; run 7 m/s, stairs at half speed, (e))

From D1, the hall. The bench measures each walk (world map) against its time at 7 m/s plus 20 %.

| To | Walk (m) | Time (s) |
|---|---|---|
| G3's chamber | 34.5 | 8 |
| G2's chamber (the levers, the cauldrons) | 77.9 | 16 |
| The outer gate's walk | 211.0 | 26 |
| The north walk over the old gate | 159.3 | 20 |
| The postern | 108.3 | 16 |
| The sanctum | 77.8 | 14 |

The fall-back path is the order of the wards: the gate yard, G2, the middle ward, G3, the upper ward, the keep, and the tunnel
as the last way out. The timber walkway is the defenders' short line from terrace 4 to the walk of G2's wall: they reach G2's
chamber without its gate. Cutting its 2 struts drops it.

## Interactions

Every interaction is placed by the plan (`FortPlan` records and template spots), so its position comes from the site
and the layout above. Positions below use the plan's x, z frame.

### What exists in the engine today, and what is new

| Kind | Today | New for the castle | Authority | Wire | Budget |
|---|---|---|---|---|---|
| Doors, portcullises, levers | `[mech-1]` built offline and in sessions: Door, Portcullis, Lever, `MechanismMove`, the damage rule | more of them; a portcullis pair linked to one winch | server, on a Use edge | none | 48 mechanisms in the castle (the region cap is 128); `MechanismMove` 16 B per use |
| Bars (lock from one side) | `sim::UseResult::Locked` exists; `MechanismFlag_Locked` stays set once set, so it is no bar | a bar is a Lever-kind mechanism (a sliding beam model) linked to the door on its inner side; E on it throws it; while it is in, `sim::ApplyUse` refuses a use of the door from the outer side with `Locked`; the client reads the bar's pose for its prompt | server | none (existing kind, pose and refusal) | 1 mechanism per barred door |
| Winch, drawbridge, sally door | designed in `[mech-3]`, not built | G1's drawbridge, the keep's small drawbridge, the Great Winch, the postern | server | `[mech-3]`'s own | in the 48 |
| Hold and carry, throw | `[mech-1]` built: `EntityHold`, `EntityRelease` | supply stacks, barricade material, stones to throw | server | none | props: 48 (today's cap 40, raised); at rest they take no awake slot |
| Load ropes and chains | `[mech-2]` offline part built (load ropes, cuts); its session part not built | drawbridge and portcullis chains to cut, the crane, the keep hoist, the well rope | server | `[mech-2]`'s `EntityKind::Rope`, `RopeCut` | 24 ropes (the region cap is 32) |
| Climbable ropes (rope ladders, grapples) | none: a player cannot climb a ladder (fortress.md) | rope ladders that defenders hang and cut; grapples that attackers set | server | `[mech-2]` + `[mech-5]` climb volumes: a `StepPlayer` change, `sim::kPlayerRuleRevision` 7, `buildHash` | in the 24 ropes |
| Cauldrons (murder holes) | none | a Lever-kind mechanism with a cauldron model; when it is thrown, the server (which knows the cauldron's place from the plan) pours a pitch film under its holes as the Pitchfall op | server | none (an existing mechanism kind and op kind) | 3 mechanisms; 1 pour per 20 s each |
| The bell | none | a Lever-like mechanism; when it swings, every defender's HUD marks attackers inside the walls for 8 s | server (the swing); the HUD rule is client-side | none: the client knows the bell's place from its own plan | 1 mechanism; cooldown 60 s |
| The well | none | a mana spring: a defender within 2 m of the well head regains mana at 2x; a blast on the well head's designed neck fills the shaft and ends it | server (mana is server-only) | none | - |
| Torches | lights are template entities (`EntitySpawn` of kind Light) | E or a Frost or Pressure hit within 1 m puts a torch out (the light despawns, the flame voxel turns cold); E next to a lit torch lights it again | server | none (existing events and ops) | 14 lights in the castle |
| Weak spots | the load check, designed necks, the material table | the shored bay, the filled-in gate, the chute ("Weak spots") | server (`sim::Blast`, the load check) | none | each neck under 45 000 voxels |
| Thrown stones and dropped loads | thrown props shove, they do not hurt | they hurt with `[si-2]`'s crush damage | server | `[si-2]`'s | - |

### Gates and doors

| Id | Mechanism | Barred from | Opened by |
|---|---|---|---|
| G1 leaves | double door, oak_iron | the gate yard | E; Meltdown Beam |
| G2 outer portcullis | portcullis, iron | - | its lever in G2's chamber |
| G2 inner portcullis | portcullis, iron | - | its lever in G2's chamber |
| G2 leaves | double door behind the inner portcullis, oak_iron | the middle ward | E; Meltdown Beam |
| G3 portcullis | portcullis, iron | - | its lever in G3's chamber |
| The postern | door, oak_iron | the middle ward | E |
| The kitchen's door | door, oak_iron | the hall's spiral | E |
| The mage tower's ground door | door, oak_iron | the tower | E |
| The mage tower's upper door | door | - | E |
| The cistern's door | door, oak_iron | the wellhouse's stair | E |

9 leaves, 6 bars, 3 portcullises with 3 levers, 3 cauldrons and the bell's rope make 25 mechanisms. The template finds
them in `FortPlan::gates`, `leaves`, `cauldrons` and `bellRope`. G2's grooves stand 5.5 m apart, with 3 murder holes of 0.5 m
between them; G3 has 1 groove and 1 hole. The chamber over each passage lies at the ward wall's walk, with a door into each gate
tower; each tower has a door onto the wall's walk. Each lever stands 3 m or more from its gate. While a bar is thrown,
`sim::ApplyUse` answers `Locked` from the outer side (`TemplateMechanism::barFor`, `sim::DoorBar`, `sim::BarLever`); the
prompts are `[E] Bar the door` and `[E] Draw the bar`. The jamb beside each groove is ashlar (`FortPlan::jambs`): blasted, it
leaves a way round the bars (R1). Not built: G3's door, the keep's, the sanctum's and the towers' doors, a drawbridge and
the winches (`[mech-3]`).

### The open castle

Outside its event Hollowkeep is a place to explore, so nobody stays shut out or shut in:
- `sim::OpenCastle` raises every portcullis and draws every bar when the castle is made: offline, in `Open`, after each
  reset and when nobody came to attack.
- `sim::StepCastleKeeper` opens again what a player shut: a gate that is down, or a thrown bar, for 30 s
  (`kCastleKeeperTicks`). It moves the lever with its gate. The server runs it in `Open` only, the offline game always.
  In `Muster` and `Live` the gates belong to the defenders.
- **Which lever.** G2's chamber holds 2 levers, and each stands nearer the other gate's groove. A gilt band leads from each
  lever to its own groove, the lever has a gilt knob, and the prompts name the gate (mechanisms.md "Names: the gate and
  its lever"). The same band stands beside each gate in the passage.
- **The way up.** A gate tower's ground door leads to its stair, and the stair to the chamber. The shell of a gate tower is
  0.75 m thick (`voxel::kGateTowerShell`): at 1 m the ring round the stair was 0.5 m wide, and no player got in.
- **The drain's room.** Its stair stands 1.25 m from the wall where the drain comes in, and 0.75 m from the other walls, so
  a player walks round it.
- **The bastion at G2's north tower.** The second terrace narrows to nothing at the tower's corner. A bastion 7 m long carries a way
  1.6 m wide round it, so the terrace's north half (the old gate, the drain's stair) is in reach on foot.
- **The proof.** `sim::CheckCastleAccess` walks to every device and room (mechanisms.md "The access check").

### Crates, barrels and movable objects (48 props)

| Place | Props | Use |
|---|---|---|
| The gate yard | 4 crates, 4 planks, 2 beams, 1 cart, 1 hay wagon | barricades for a breach; attackers stack crates and set planks to climb |
| The second terrace | 3 barrels | cover at the foot of G2's wall |
| The middle ward | 4 crates, 3 barrels | close G2 and the postern from inside |
| The upper ward | 4 crates, 3 ladders, 2 tables in the hall | close G3 and the hall |
| The keep | 2 crates in the guard hall | block the sanctum's stair |
| Total | 33 | the cap is 48 |

### Ropes (24)

| Rope | Where | Kind | Cut by |
|---|---|---|---|
| G1 drawbridge chains (2) | barbican | mechanism chain | a blast or a cast's ray |
| Portcullis chains (3) | G2, G3 | mechanism chain: a cut drops and jams the gate (`[mech-2]`) | as above |
| Keep drawbridge chains (2) | keep | mechanism chain | as above |
| Crane rope (1) | outer ward, the treadwheel crane | load rope: a pallet of 4 crates | E on its cleat, a blast |
| Keep hoist (1) | from the core to the keep's door landing | load rope with a platform | as above |
| Well rope (1) | core | load rope with a bucket (looks only) | as above |
| Rope ladders (6 spots) | inner faces: 3 from the north curtain's walk to the outer ward, 1 from the core's wall to the ramp, 2 from the keep's upper hall windows | climbable (`[mech-5]`); a defender hangs it with E | E on its top cleat; any cut |
| Grapple points (8 spots) | merlons on the north and east curtain | climbable; an attacker carries a grapnel prop to the wall's foot under the spot and holds E for 3 s | E on the merlon's cleat; a blast on the merlon |

At most 24 ropes live at once; a grapple over the cap is refused (`HUD: TOO MANY ROPES`).

### Weak spots on walls

| Spot | Where | Material | Breaks by | Becomes |
|---|---|---|---|---|
| `f` the filled-in old gate | north curtain, terrace 2 | brick 2.5 in a granite arch | about 14 blasts | a breach 2.5 m wide into the lower ward |
| `r` the repair patch | north curtain, the gate yard | brick in the outer face, a gap in the parapet | blasts, or spell stairs to the gap | a breach, or a way onto the walk |
| `g` the drain | north curtain, terrace 2 | an iron grate in a granite frame, an oak bulkhead behind it | a power-9 shot or Meltdown Beam on the frame | a crawl into a room under terrace 2, a spiral up |
| `m` the shored bay | north curtain, terrace 4 | an ashlar bay 2 m wide on 2 wood props over a cellar in tuff | the mine (R4), then 2 blasts on the props | the bay falls as one piece |
| `l` the latrine chute | the upper ward's wall behind the hall | a 1 m shaft, a plank seat | 1 blast on the seat | a way into the hall |
| `w` the timber walkway | terrace 4 to the walk of G2's wall | planks on 2 wood struts | 2 blasts on the struts | the defenders' short line is cut |
| `t` the tunnel's plug | the south slope | tuff | 2-3 blasts | the way to the cistern |
| Rubble cores | every curtain run | ashlar faces over rubble_core | Meltdown Beam into a face (fortress.md N6) | a slump into a ramp |

A basic blast frees the shored bay and the walkway each as one piece under 45 000 voxels
(`Hollowkeep.CuttingTheShoredBaysPropsDropsTheBay`, `Hollowkeep.CuttingTheWalkwaysStrutsDropsItsDeck`). Not built: the
hoardings, the listening gallery, the repair patch's scaffold.

### Other interactions

- **Murder holes:** 5 over G2's passage, 2 over G3's turn, 2 in the cistern room's floor. Players shoot, pour and
  drop through them.
- **Cauldrons** (3: 2 in G2's guardroom, 1 over G3): E tips it; the server pours a pitch film under the holes (the
  Pitchfall op). Refill 20 s.
- **The bell** (`b`, the core): E swings it. For 8 s each defender's HUD marks every attacker inside the outer curtain
  (positions the client already has). Cooldown 60 s.
- **The well** (`w`): the mana spring for defenders; its head is a designed neck (a blast fills the shaft).
- **Torches** (14): the gate passages, the guardroom, the hall, the keep's stairs and the tunnel's 2 switchbacks.
  The tunnel is dark when its torches are out.

**As built (`[castle-5]`, in part; no wire value changed).** Cauldrons and the bell's rope are Lever-kind mechanisms
with no link and the scene tag `sim::FreeLever` (`sim::ApplyUse` answers `None`); the server acts on their throw by
their place in the template (`TemplateMechanism::cauldron`, `bell`).
- Cauldrons (`voxel::FortPlan::cauldrons`): 2 in G2's chamber, 1 in G3's. In `Live` (and in `Muster` for the
  defenders) a throw of a full cauldron queues
  `sim::CauldronCast`: a Pitchfall of no player (no mana) from the hole straight down. It is empty for 1200 ticks.
- The bell (`voxel::FortPlan::bellRope`, a rope under it): a defender's pull in `Muster` or `Live` rings it
  (`sim::SiegeCompass::OnBell`); again 3600 ticks later. For `sim::kBellTicks` (480) the compass puts each attacker
  inside the outer curtain on the defenders' ring. The server does it with the compass's `SiegeMark`, not a client
  rule.
- Torches (`sim::RegionTemplate::fragileLights`: the tunnel's 2): an operation that changes voxels within
  `sim::kLightPutOutMetres` (1 m) puts one out (`EntityDespawn` of its light, to every client); the reset in place on the world server lights them
  again; on the fixed session a torch stays out until the session ends.
- Not built: the well's mana; E on a torch; the other torches going out.

### Counts per ward

| Ward | Mechanisms | Props |
|---|---|---|
| Lower | 3 (G1's 2 leaves and bar) | 15 |
| Middle | 11 (G2's 2 portcullises, 2 levers, 2 leaves, bar and 2 cauldrons; the postern and its bar) | 7 |
| Upper | 9 (G3's portcullis, lever and cauldron; the kitchen's and the mage tower's ground door with their bars; its upper door; the bell's rope) | 11 |
| Total | 23 (cap 48) | 33 (cap 48) |

The plan has 25 to 28 lights (the cap is 28) and no ropes yet (`[castle-9]`).

## Siege simulation

A headless tool that plays sieges with bots, measures each route and each choke point, and tunes the layout. It runs
on `vortex_server` with no GPU, so every run is a server test.

### Static checks first (the structure bench)

The structure bench (land.md "Structure bench") gains 3 checks on the plan's route data. They run in G24's `quick`
set in under 1 s (e) more.

| Check | Rule |
|---|---|
| `sealed` | With every gate and door closed and no spell, no walk (the bench's `unreachable` walk) leads from the camp into any ward. With the gates open, the walk reaches the sanctum |
| `route` | For each attacker route, the plan with that route's breach boxes made air and its build steps made solid (the knit stairs, the bridge) lets the walk reach the route's ward, and the sanctum |
| `interior` | From D1 and D2 the walk reaches every defence point; each walk's length / 7 m/s is under its time in "Defender routes" plus 20 % |

As built (`[castle-3]`, `[castle-4]`): `FortPlan::closed`, `wards`, `routes`, `defences` and `outside` feed the checks
`unsealed`, `blocked routes` and `slow defences` (`BenchCheck::Sealed`, `Route`, `Interior`), each with a planted
fault in `Bench.TheSiegeChecksFireOnAnOpenGateABlockedRouteAndAFarDefence`. The sealed check walks from the camp and
from 11 points round the castle, climbs a jump's height (`BenchOptions::jumpStep` 1.0 m) and needs 1.875 m of head room
(`walkHead`). Routes R1 to R5 and R6b reach their goal; R6 needs Updraft and is not walked.

### Bots

| Part | What | New code |
|---|---|---|
| Walk paths | A* over standing places (the bench's rule: solid under, 2 m of air over, steps of 0.5 m) on the server's live `World` in a box round the bot; replanned every 2 s or when stuck for 1 s | `sim::FindWalkPath` (GPU-free, in Sim) |
| `RoutePilot` (attacker) | follows its route's steps from `FortPlan`: walk to a point; breach a box with blasts until the walk passes; build stairs or a bridge with a gesture (`SpellGesture`, as a player); bore with Meltdown Beam; use a mechanism (`--bot-use`); wait for mana | `net::BotPilot` grows a route mode |
| `DefendPilot` | holds a defence point; casts at attackers in sight (a ray from the eye: the CPU trace); uses cauldrons, levers and the bell; falls back to the next point of the fall-back path when its ward is lost; seals a breach with a Barricade Wave | `net::BotPilot` grows a defend mode |
| Mixed | `--fight` bots stay; route and defend bots fight with the same rules | - |

The bots use only player inputs, so a run is a real session: hashes, entities and checks are compared as in G11.

As built (`[castle-4]`, in part): `sim::FindWalkPath` uses standing places of 0.5 m (a footprint of 4 x 4 voxels with
at least 4 colliders under it and 1.875 m clear over it). Steps rise at most 0.5 m and fall at most 5 m; a short walk
that fails is tried again on a 0.25 m grid. Liquids, films and foliage are not solid for it; mechanisms and the plan's
doors that are not built yet are solid. The pilots are `net::SiegePilot` with routes from `net::MakeSiegeRoutes`, not
modes of `net::BotPilot`. A route bot breaches the softest voxels first with blasts and the rest with Meltdown Beam,
and builds Rising Spire stairs again when they expire. A defend bot holds a point and blasts the attackers it sees.
Stairs over one cast's 6 m go up in flights: the bot climbs each flight to its top before it casts the next. A
bot fires at a breach only from the breach's floor: below it, the bot climbs first (or builds the stairs again), and
its targets lie at its waist or higher (lower only when none is left there) and never in the box's lowest 0.375 m, so the sill it stands on stays. A bot
that comes back to a breach it did not get through (no advance for 10 s within 3 m) opens it more, at most 3 times;
a bot that fell under its stairs builds them again, at most 3 times per stairs step.
The walk takes mechanisms and unbuilt doors one voxel wider on x and z, so a path along a portcullis keeps the body
(0.6 m) off its bars. Since 2026-12-09: a breach shot passes only through gates and mechanisms (`Blocks(sim, false)`); props
without a `Lifetime` and at least 0.5 m across block the walk (R1's crates in the outer ward); a breach with no target
a spell takes is done after 1 s; a shot past a shut gate waits until the bot stands clear of it; the path's next point
is a far point on another level too (only one under 0.45 m away in plan, or a drop's landing within 1.5 m, counts as
reached). A stairs step with no room straight out searches one flight of up to 9.375 m round the top (every degree,
the top shifted up to 1 m along the wall, the run and the body's way onto it clear, the foot reachable on foot) and
climbs it in a straight line.

Since 2026-12-16, for the castle on its spur:

- A walk never drops through ground: a slope over a tunnel is no way into it (`sim::FindWalkPath`).
- A walk under 40 m that fails, or that goes a long way round, is tried on the 0.25 m grid. The shorter walk wins.
- A breach is open when a short walk leads through it. A walk round the castle by another gate does not count.
- With no shot that carves for 3 s, the bot takes any voxel of the breach that it sees, and last the stub on the floor.
  With none in reach for 10 s, the step is done.
- A stair of more than 9 m straight out becomes one slanted flight when the hill gives it a foot. A foot that no walk
  reaches is replaced by one on the bot's own floor.
- Since 2026-12-18: a bot that presses to move and stays within 10 cm for 1 s is pinned (a stair's corner, a
  portcullis's groove). It steps to one side, the other side each second, and jumps until it moves again. Without this
  rule, G30's R2 run got pinned on one PC and not on another: which corner pins a body follows from
  centimetres of its way there, and those centimetres differ from one machine to the next.

The siege matrix on the spur (2026-12-16, one attacker, unopposed, 5 % loss; every run `hashes equal`): R1 49 s,
R2 about 122 s (4 of 6 runs) or 285 s (2 of 6), R3 57 s, R4 126 s, R5 20 s to the sanctum. In a slow R2 run, pieces of
the outer portcullis stay in the passage of G2 and the bot goes back to its stairs twice.
The old castle's matrix is in ROADMAP "Now" of 2026-12-09.

### The tool

`vortex_server --session=engine/tools/server/sessions/hollowkeep.session --siege-sim SPEC [--runs N] [--seed S]
[--loss ... --delay-ms ... --jitter-ms ...]`, where `SPEC` names the sides, for example `att:R2,R4;def:2` (2 attackers
on R2 and R4 against 2 defenders) or `att:R1;att:R6;def:1` (1v1v1). `--runs N` repeats with seeds S..S+N-1.

As built: the tool sets each bot's team and spawn (`ServerSettings::slotTeams`, `slotSpawns`); a route bot starts at
its side's attacker point, a defender at D1. `--walk-probe A,B` runs the walk on the server's world and logs where it
ends. The siege gate is G30 ("The siege gate"); G29 is the map's gate.
On `hollowkeep-event.session` the tool runs the castle event: specs split by `|` are runs (`--runs` defaults to their
count); a spec may add `round:S` and name the defenders' points (`sanctum`, `g3`, `g2`, `t2`, `barbican`, `postern`)
or `leave` (the defender walks out at `Live`: the forfeit case). The defenders claim the hall, the bots join one at a
time, and the route bots wait for `Live`. The runs log `SiegeSim: marks run K: ...` and
`SiegeSim: summary: ends held H, time T, broken B, forfeit F, none N`.

### Log lines (docs/verify.md lists them when built)

- `SiegeSim: run K seed S: sides <spec>`
- `SiegeSim: bot N route R: <checkpoint> at T s (mana M, blasts B, deaths D)` for each checkpoint (a gate passed, a
  ward entered, the sanctum)
- `SiegeSim: choke <name>: passed at T s, held H s, deaths att A def D`
- `SiegeSim: defender N at <point> from T s` and `fell back to <point> at T s`
- `SiegeSim: run K: <winner> by <held|time|broken|forfeit> at T s`
- `SiegeSim: summary: route R: reached P of N runs, median T s, p90 T s, mana M, deaths D` and
  `SiegeSim: summary: <spec>: attackers won A of N, defenders D of N`

### The siege gate (G30; tier full; no UDP port)

`vortex_server --session=hollowkeep.session --siege-sim att:R1,R2,R3,R4,R5,R6 --runs 1` (unopposed), then
`--siege-sim att:R2;def:1 --runs 4 --loss 0.05 --delay-ms 40 --jitter-ms 30`. Must: exit 0; every route reaches the
sanctum unopposed within its band (90-240 s); `hashes equal`; every `Entities: ... agree`; no `Checks:` mismatch;
each opposed run ends with a winner line. About 10 min (e).

As built (G30; the number G29 went to the map): `vortex_server --session=hollowkeep-event.session --land assets/world --siege-sim
"att:R2;def:1;round:60|att:R1;def:leave;round:60" --loss 0.05 --delay-ms 40 --jitter-ms 30` runs the castle event
twice; `tools/lib/verify-gates.sh` `judge_G30` and docs/verify.md "Gate pass criteria" give its Must. Run 0 ends by
time (a defender holds), run 1 by forfeit (the defender leaves). Before them the gate runs R2's bot alone on
`hollowkeep.session` (`--siege-sim att:R2`, the same loss) and needs `SiegeSim: run 0: unopposed, every route in the
sanctum`; the two logs go into one `g30.log`. About 9 min.

### The tuning loop

1. Run the static checks (G24) and the unopposed set: each route inside 90-240 s, none under half the median.
2. Run the matrix: 1v1 on each route, 2v1, 1v2 and 1v1v1, 8 seeds each (about 40 min, a background run).
3. Read the summary: targets are attackers' wins 40-60 % in 1v1 and 2v2, and each side 30-70 % in the uneven cases;
   no route chosen by the route bots' fastest-first rule in more than half the wins; no choke with more than 40 % of
   all deaths.
4. Change one knob: a plan value (a weak spot's material or thickness, a wall height, a tower's place, the road's
   length), a rule value (tickets, respawn, hold, muster) or a prop's place. A plan change updates `kFortGoldenHash`.
5. Run again and record the result in ROADMAP "Performance and measured values".

## Stages

| ID | Stage | Depends on | Contracts | Est. | Acceptance | State | Commits (engine / game) | History |
|---|---|---|---|---|---|---|---|---|
| `[castle-1]` | The twin-crag site: Crag, Scarp and Road records, `basalt` and `tuff`, the ward walls on their polygons, towers by the 30 m rule, the Horn tower, the keep on the Anvil (the sanctum's box from the plan) | - | `kFortGoldenHash`, `MaterialTableHash` (`buildHash`); no protocol | 5-6 days | `Fort.GoldenHash` updated; bench `quick` with no new defect (Hollowkeep's baseline re-recorded with the reason); `Siege.*` pass with the new sanctum; `store a/b` in the keep and the chunk cost measured; screenshots of the approach and the core | Built, not reviewed: "The site as built"; bench 0 defects, `Siege.*` pass | `9a6eeb6`, `2e5d741` / `264fd8a`, `ccd5399` | [as built](../history/castle-siege/as-built-2026-12-07.md) |
| `[castle-2]` | The gate sequence: barbican court and spur wall, G2 with 2 portcullis slots and 5 murder holes, G3's dog-leg, the walled ramp, the keep's timber stair and rock stair, the Horn walkway | `[castle-1]` | `kFortGoldenHash` | 4-5 days | bench `quick` clean; the stairs and the walkway pass the bench's `steps` check; the walkway releases within limits | Built, not reviewed: "The gate sequence as built"; bench 0 defects | `5c1bdba` / `db61a8c` | [as built](../history/castle-siege/as-built-2026-12-07.md) |
| `[castle-3]` | Weak spots and hidden ways: the filled-in gate, the shored bay over tuff, the chute, the drain, the repair patch, the well, the cistern, the stair tunnel with its plug; `FortPlan` route data (routes, defence points, ward boxes, mine zones); the bench's `sealed`, `route` and `interior` checks | `[castle-2]` | `kFortGoldenHash` | 5-6 days | each neck releases its part within 45 000 voxels; `sealed`, `route`, `interior` pass with planted faults in their unit tests | Built, not reviewed: "Weak spots and hidden ways as built"; bench 0 defects in every check | - | [as built](../history/castle-siege/as-built-2026-12-07.md) |
| `[castle-4]` | The siege simulation: `sim::FindWalkPath`, the route and defend pilots, `--siege-sim`, the log lines, gate G29, the first tuning pass | `[castle-3]` | none | 6-8 days | G29 passes; the first matrix recorded in ROADMAP | Built in part (2026-12-02, not reviewed): "The siege simulation as built"; the tool, the pilots and the walk work, the opposed runs end with a winner and equal hashes; no route reaches the sanctum unopposed yet, so G29 is not in `tools/verify.sh`. 2026-12-08 (not reviewed): the tool runs the castle event (several specs, `round:S`, the defenders' points, `leave`), the bots join in turn, the pilot keeps a mana margin, the marks and summary lines; the siege gate (G29's number is the map's) and routes that reach the sanctum are open. 2026-12-08, routes (not reviewed): R2 reaches the sanctum unopposed in 32.6 s ("Bots"); the siege gate is G30 in `tools/verify.sh` (tier full); G2's and G3's jambs reach the passage. 2026-12-09 (not reviewed): R1, R2, R4 and R5 reach the sanctum unopposed; the first siege matrix is in ROADMAP. Open: R3 to the sanctum ("Bots") | - | [as built](../history/castle-siege/as-built-2026-12-07.md), [2026-12-08](../history/castle-siege/as-built-2026-12-08.md), [routes](../history/castle-siege/as-built-2026-12-08b.md), [2026-12-09](../history/castle-siege/as-built-2026-12-09.md) |
| `[castle-5]` | Interactions on today's mechanisms: every door, portcullis and lever placed; bars; the hidden door; cauldrons; props (cap 48) and stone baskets; the bell, the well, torches | `[castle-4]`, `[mech-1]` | none on the wire; the bar rule in `sim::ApplyUse` | 5-6 days | the caps test (44 mechanisms, 48 props, 14 lights); the bell and well rules in sim tests; a G29 run with the defend bots using cauldrons and bars; the `Join:` bytes recorded | Built in part (2026-12-02, not reviewed): "The interactions as built"; 5 door leaves, 3 bars with the Locked rule, 45 props, 2 tunnel torches; 2026-12-08 (not reviewed): 3 cauldrons and the bell's rope (`sim::FreeLever`; 23 mechanisms), the bell's marks on the compass, the tunnel's torches go out; the other doors, the well, E on a torch, the defend bots' use and the `Join:` bytes are open | - | [as built](../history/castle-siege/as-built-2026-12-07.md), [2026-12-08](../history/castle-siege/as-built-2026-12-08.md) |
| `[castle-6]` | The event rules on the fixed `hollowkeep.session`: the dome and the band (plan data; play bounds grow to the dome's box plus the band, about 240 x 240 m), membership by feet, the held castle box in `Open` and for attackers in `Muster`, the hall claim (contest, the first-entry tie-break, the Great Winch thrown), `Muster`, sides from parties, the spawn points D1-D4 and A1-A5 with loss, regain and the choice, tickets and respawn delays, the leave rule, the abandoned rule, escaped defenders, `Broken`, the HUD lines | `[castle-5]`, `[world-4]` | protocol 23 (the zones branch takes 22), or the next free number (`RoundPhase` `Muster` 4, `RoundEnd` `Broken` 6, `RoundUpdate` + tickets per side + the claim's side, progress and contest, `MessageType` 30 `SpawnChoice`, `Roster` team 0 = not in the event); the plan's spawn points and dome are data outside `FortPlanHash` | 6-8 days | `CastleEvent.*` sim tests (claim contested, the tie-break, intruders moved only after a contest, a lost and regained point, the spawn defaults on 2 sides, tickets, respawn delays, the leave death, abandoned hold); a `FortTests` test that every spawn point stands on open ground in the dome; G29's opposed runs end by each win kind once in the matrix | Built in part (2026-12-02, not reviewed): "The event rules as built"; the claim, the tie-break, Muster, the points, the defaults, tickets and Broken on `hollowkeep-event.session`, protocol 25; the open parts built on 2026-12-04 (not reviewed), protocol 27: attacker sides beyond 2, the held box, the leave rule, Abandoned, escaped defenders, the spawn choice, the HUD lines and the claim and tickets on the wire; Forfeit and the held box judged where ops land built on 2026-12-08 (not reviewed); the tie-break's move-out and each end kind once in the siege gate's runs are open | - | [as built](../history/castle-siege/as-built-2026-12-07.md), [2026-12-08](../history/castle-siege/as-built-2026-12-08.md) |
| `[castle-7]` | The siege compass: the plan's wall bays (about 110) and the weak spots' bays, the through-line test after `EmitOp`, the ward boxes, the gate and door boxes, the mine zone; the 7 mark kinds with their lifetimes; `SiegeMark` to the defenders (a breach also to the side that opened it); the HUD ring and its text line | `[castle-6]` | protocol 24, or the next free number (`MessageType` 31 `SiegeMark`, the mark kinds) | 4-5 days | `SiegeCompass.*` net tests: a blast through the old gate marks a breach and a Barricade Wave over it clears it; the plug, a gate hit, a ward count, a respawn and a lost point each mark once; attackers get only their own breach; the bay test's cost logged under 0.1 ms per op; a G29 line `SiegeSim: marks ...`; a screenshot of the ring in the owner's windowed check | Built in part (2026-12-02, not reviewed): "The siege compass as built"; the 7 mark kinds, `SiegeMark` (31, 10 B, protocol 25) to the defenders, the ring on the game's HUD; the wall bays, the through-line test and the breach for its opener built on 2026-12-04 (not reviewed); the gates' marks from mechanism hits and attackers' Use and the siege sim's marks line built on 2026-12-08 (not reviewed); the place names and the windowed check (owner check 46) are open | - | [as built](../history/castle-siege/as-built-2026-12-07.md), [2026-12-08](../history/castle-siege/as-built-2026-12-08.md) |
| `[castle-8]` | The event in the open world: the event zone on the world server (a fixed 72-chunk window round the dome, loaded within 300 m, the Hollowkeep template), the hand-over at the band by a zone transfer, the loose leash (`ChunkData` from the edit store past the zone's window), rules by zone, the dome guard, the dome shell and the banner poles, the offline HUD line, the reset in place | `[castle-7]`, `[world-2b2]` and `[world-3]` merged | `kFortGoldenHash` (the poles; `buildHash`); no protocol change (e) | 6-8 days | `EventZone.*` net tests (a walk-in transfers at the band with no correction, a cast from outside is refused, the reset brings the pristine castle back to a client in view); a `vortex_server --session=world.session` drill: 2 bots walk from the village to the castle, claim, fight and walk out, with `hashes equal`, `Entities: ... agree` and the store use logged; the reset's time and bytes measured | Built in part (2026-12-04, not reviewed): "The event in the open world as built"; the event zone, the hand-over, rules by zone, the dome guard, the loose leash, the reset in place, the drill; no protocol change; the dome shell, the poles and the HUD line are open | - | [as built](../history/castle-siege/as-built-2026-12-07.md) |
| `[castle-9]` | Siege kit and ropes: G1's and the keep's drawbridges, the Great Winch, the postern, the crane, the keep hoist, the chains, rope ladders and grapples | `[mech-2]` session part, `[mech-3]`, `[mech-5]` climb volumes | `[mech-2]`, `[mech-3]` protocols; `kPlayerRuleRevision` 7 with `[mech-5]` | 5-7 days after its dependencies | rope and winch drills with bots; G29 with chains cut; `Movement.NoCorrectionAbove2cmOnFlatGround` stays at 0 | Designed | - | - |
| `[castle-11]` | The castle on its hill: a terrace per ward with retaining walls, heights over each terrace, joints from the real levels, the frame from the hill, walls free of the hill, routes round the terraces | `[castle-8]` | `kFortGoldenHash`, `kLandStructuresGoldenHash` (`buildHash`); no protocol change | 3-4 days | the fort bench clean on the world map (`face banked` under buried); `Fort.*` with the terraces; `Bench.BuriedFiresOnACurtainBankedByTheLand` | Built (2026-12-10, not reviewed): "The castle on its hill" | - | - |
| `[castle-12]` | The hill falls to the castle in banks: each terrace edge that meets the land banks the hill (1 in 1 in earth, 2 in 1 in rock), edges between wards stay sheer, lower records first, the bench's `hill cut sheer` | `[castle-11]` | `kFortGoldenHash`, `kLandStructuresGoldenHash` (`buildHash`); no protocol change | 1-2 days | `Fort.TheHillMeetsTheTerracesInBanksNotSheerCuts`, `Fort.WallsAndTowersStandOnTheirGround`, `Bench.BuriedFiresOnATerraceCutSheerIntoTheHill`; the fort bench clean on the world map; G30 both runs | Built (2026-12-11, not reviewed): "The castle on its hill" 8 | - | - |
| `[castle-13]` | The castle on its spur: the gate faces down the spur, 7 terraces on the contours, 3 wards, a curtain that bends with the hill, the shield wall and the keep uphill; the shell first, then the rooms, the siege routes and the flooded cave way | `[castle-12]` | `kFortGoldenHash`, the land golden hashes (`buildHash`); no protocol change | - | the owner accepts the pictures of the shell; then G30 and the castle tests pass | Shell built 2026-12-15 (the owner accepted its shape); rooms, gates, hidden ways and siege routes built 2026-12-16 and the flooded cave way built 2026-12-17, not reviewed | - | [the layout before it](../history/castle-siege/layout-v2-2026-12-16.md) |
| `[castle-10]` | Tuning and polish: the full matrix, the uneven-fight targets, the spawn points' places, the compass's lifetimes | `[castle-8]` | none | 3-4 days | the targets of "The tuning loop" met or the owner accepts the gap | Designed | - | - |

Order: `[castle-1]` to `[castle-4]` first, so the simulation tunes the layout before the interactions and rules land.
`[castle-6]` and `[castle-7]` run on the fixed session, so bots and gates test them without the world mode;
`[castle-8]` moves the event into the open world once [world-2b2] and [world-3] are merged. `[castle-6]` and
`[castle-7]` bump the protocol once each ([chr-3] took 21 and the zones branch 22: 23 and 24, unless another stage takes a number first; then
each takes the next free one). `[castle-9]` waits for the mechanism stages it names. Total for `[castle-4]`-`[castle-8]`:
27-35 days (e).

## Rejected alternatives

| Rejected | Reason |
|---|---|
| Wait for a bake that finds twin plugs | Most maps would have no such site; stamping the crags keeps every map's castle |
| Copy Trosky's plan | The owner asked for research and inspiration; our wards, gates and routes are our own and fit the voxel grid |
| A fixed defender team chosen at the join | The owner's rule: the first group inside defends |
| Many escape tunnels | Real ones were rare; one secret way keeps it worth finding |
| Unlimited attacker respawns | A siege with no cost for a death never ends in `Broken`; tickets give the defenders a second way to win |
| Team-locked gates | A gate opened by a friend inside is a classic and costs no code |
| Bots that read the world's voxels to plan routes from scratch | Slow and hard to tune; the planner writes the routes from the same rules that place the weak spots |
| A separate area server with a join prompt and a load ([area-1], [area-2]) | The owner asked for a seamless walk-in; the world server already syncs the player, so only the rules change at the dome |
| The defender role to the first side that crosses the dome | A passer-by on the ring road would defend without meaning to; the hall claim needs the side inside, and the dome entry still breaks ties |
| One attacker camp | The owner: attackers spawn on different sides; one camp makes every siege come from the road |
| Forward attacker spawns in taken wards | A spawn inside the walls skips the walls; taken defender points only close for the defenders |
| The compass for attackers too | The marks are what the defenders know of their own walls; attackers see only their own breach |
| A ring of ground marks for the dome | A 603 m ring of terrain edits changes trees, roads and villages; the shell and the poles show it |

## Open questions (each with the answer we took)

1. **The castle's name and crags** -> Hollowkeep keeps its name; the crags are the Anvil and the Horn.
2. **Crag heights** -> 10 and 12 m over the outer ward (Trosky's 47-57 m would cost thousands of chunks).
3. **Is the drawbridge in the first event?** -> No: G1 has a fixed bridge until `[mech-3]`; the claim sets G2's 2 levers.
4. **Do intruders stay inside at the claim?** -> There are none after a normal claim (it needs no other side inside the
   curtain); after a tie-break they move to the nearest attacker point (decided again 2026-12-02).
5. **Tickets** -> `4 D + 2 S` per attacker side; the simulation re-sets it.
6. **Can defenders win by killing?** -> Yes, `Broken`, when every attacker side has 0 tickets and nobody alive.
7. **Escape** -> a defender outside the walls at the attackers' win counts as escaped (xp, no loss); an empty
   castle falls in 10 s of hold.
8. **Props cap** -> 48 (from 40); every prop rests at the start, so the awake cap of 64 is not touched.
9. **Fire in sessions** -> none (sessions have no spread); cauldrons pour pitch films, which expire.
10. **Settle or rebuild between events** -> the area server's rebuild now; the settle later with the product's
    held state.
11. **Where does the event run?** (2026-12-02, the owner's "seamless") -> On the world server, in an event zone round
    the castle; the fixed `hollowkeep.session` keeps the same rules for bots, gates and private servers.
12. **Dome or sphere, and how big?** (2026-12-02) -> A circle of 96 m on the ground (feet x and z), drawn as a half
    sphere shell with banner poles; a band of 24 m outside it hands the player over before the edge.
13. **Who defends?** (2026-12-02, the owner: "who came first to event area, or in hall") -> The first side to hold the
    hall for 5 s with no other side inside the curtain; after 20 s of contest, the side in the hall that crossed the
    dome first. A lone player may claim.
14. **The Great Winch** (2026-12-02) -> Kept as the gate-closing act: the claim throws it; it is no longer the claim.
15. **Spawn points** (2026-12-02, the owner: "only if they die, few spawn points in castle"; attackers "from different
    castle side") -> Nobody spawns at the start; defenders at D1-D4 inside (each lost to attackers in its room for
    10 s), attackers at A1-A5 outside on 5 sides, chosen with keys 1-5, the default spreading a side round the castle.
16. **The compass** (2026-12-02, the owner: "compass that show where players breach walls, spawn siedge players") ->
    A ring round the crosshair for defenders with 7 mark kinds from server triggers; attackers see only their own
    breach; one `SiegeMark` message of 11 B.

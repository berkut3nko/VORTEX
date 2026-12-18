# Notes: the tested contracts in full

[[../../../00 Docs Map|Docs map]] · [[../../../CLAUDE|working notes]] · [[../ARCHITECTURE|architecture]] · [[net|net notes]]

The full text of every tested contract: the rule, its details and its pinning tests. The game's `CLAUDE.md` section 5
keeps one or two lines per contract and points here. Moved verbatim from `CLAUDE.md` section 5 at game `7256b85` on
2026-12-07 (cleanup tour step D2; the old file: the game's `docs/history/claude-md/CLAUDE-2026-12-07.md`). Change
both sides of a contract together, and this file and `CLAUDE.md` in the same commit.

The pinning test follows each rule (suite.name; core = VortexCoreTests, sim = VortexSimTests, net = VortexNetTests,
graphics = VortexGraphicsTests, engine = VortexEngineTests). Why: ARCHITECTURE; traps: `engine/docs/notes/`.

## Rendering and data

- `engine/shaders/shared/trace.glsl` is compiled as GLSL and as C++ (through `vx_cpp.h`): CPU ray queries and GPU
  rendering are the same code. Use only constructs valid in both. `Trace.SingleChunkMatchesReferenceDDA`.
- `engine/shaders/include/common.glsl` holds `FrameUniforms`, mirrored by a C++ struct: add fields on both sides.
  `LayoutContract.FrameUniformsMatchTheGlslBlock` (`tests/graphics/ContractTests.cpp`).
- Descriptor bindings are resolved by name from SPIR-V reflection (`DescriptorWriter`): renaming a shader resource
  breaks the C++ that writes it. `ShaderContract.*`.
- A chunk is 32^3 voxels, 36 936 bytes: occupancy pyramid (8^3 cells, 4^3 blocks, voxel masks) plus block-ordered
  ids, the same bytes on CPU and GPU. `ChunkStore` slots are shared: 12 288; running out means missing chunks (the
  `store a/b` log line); the game stays under 7000. `Chunk.LayoutMatchesGpuContract`.
- Rendering is relative to `World::WindowOrigin()`. The world window is toroidal (positive modulo) and column-major
  (`(x + z*sx) * sy + y`), the same in `World.cpp` and `trace.glsl`. `World.GridEncodingMatchesShaderContract`.
- The game's window is full height (-48..128 m, fixed rows, follows x / z only). `u_Grid` is `World::GridWords()`:
  cells, column tops, content top, 4 x 4 region tops; a top may be too high, never too low. `0x80000000` (uniform,
  id 0) is a pending cell. `Packed` cells hold RLE bytes only: `GetChunk` returns nullptr for them, read voxels with
  `ReadChunk` / `GetVoxel`; packing is never a content change (WorldHash, saves).
  `ViewDistance.ColumnTopsAndPendingCellsDescribeTheGrid`, `ViewDistance.PackedAndUnpackedWorldsTakeTheSameEdits`.
- Above the build ceiling (top of the range) nothing is built: edits are refused whole (`EditReport::outOfBounds`),
  models refused, bodies removed (`Scene::DestroyAbove`). `ViewDistance.EditsAboveTheBuildCeilingAreRefusedWhole`,
  `Simulation.ModelsAboveTheBuildCeilingAreRefusedAndTheSkyAboveItIsAKillPlane`.
- The ground colour map ([ground-1], `design/land-detail.md`) is presentation only: the client bakes `voxel::LandTint`
  from the land map, and no voxel, hit or byte reads it. `Material::landTint` is packed as a negative
  `GpuMaterial::params.w` and is not in `MaterialTableHash`. The G-buffer's material word holds the index in bits 0..21
  and `VX_GBUFFER_WORLD` in bit 22: only the streaming world's voxels carry it. The generator and the map share one
  cover rule (`CoverOf`). `LayoutContract.LandTintConstantsMatchTheGlsl`,
  `LayoutContract.MaterialSurfaceKindsMatchTheGlslConstants`, `LandTint.*`, `LandTintShading.*`.
- The land's relief (`design/land-detail.md` "Relief") decides voxels, so the server and every client add the same:
  `voxel::PlanLandRelief` uses only `+ - * /`, `sqrt` and `floor` and is pinned by `LandSampling.GoldenHash`. Plans read
  `LandHeight` (no relief), and the relief is 0 at everything planned, so it never moves a site. `LandRelief.*`.
- Reverse-Z infinite projection: depth 0 is far, compare with GREATER.
  `ReverseZ.NearPlaneIsOneAndFarPointsApproachZero`.
- HUD: `vortex::HudQuad` == `VxHudQuad` (binding 10 `u_Hud`), `BitmapFont` 5 x 9 grid == `VX_HUD_CELLS_X/Y`,
  `FrameUniforms::settings.w` = HUD backdrop dim. HUD colours are display values (drawn after tone mapping). The game
  interface uses the HUD; ImGui is only for the F3 overlay and the editor: no game UI in ImGui.
  `LayoutContract.HudQuadMatchesVxHudQuad`, `LayoutContract.HudCellGridMatchesTheFont`.
- Fog ([fog-1], `engine/docs/design/fog.md`) is presentation only. `composite.frag` (preset `off`) and
  `composite_fog.frag` (`low` and up) are both `include/composite.glsl`; `off` keeps the old fog, and its SPIR-V
  differs from the previous commit only in the `FrameUniforms` type. `shared/fog.glsl` is GLSL and C++ (as
  `trace.glsl`). `fx::GpuFogPuff` == `VxFogPuff` (binding 11 `u_FogPuffs`, at most 8, composite_fog and particles).
  `LayoutContract.FogPuffMatchesVxFogPuff`, `FogShading.PuffMatchesNumericIntegral`, `FogShading.OverlappingPuffsKeepTheCap`.
- Under water ([water-2], `engine/docs/design/water.md`): `FrameUniforms::underwater` (x the liquid's id, 0 in air) and
  `voxel::CameraWaterTracker` pick `gbuffer_world_water.frag`, `lighting_water.frag` and `composite_water.frag` on the CPU;
  the last two share `include/lighting.glsl` and `include/composite.glsl` with the shaders for air under `VX_UNDERWATER`. A
  change to the G-buffer word or to a pass's bindings goes into both variants. `VX_SKIP_ID` is the constant 0 outside
  them; a world voxel of that id does not stop a ray, an object's voxel does. `VxTraceLiquid` == `voxel::TraceLiquid`.
  `voxel::LiquidMasks` (144 bytes for each slot, binding 13 `u_Liquid`) only saves steps: every id change of a chunk uploads
  its masks again. `Trace.LiquidMasks*`, `Trace.SkipIdSeesThroughTheCamerasWater`, `Trace.LiquidRayEndsAtTheBedOrAtTheSurface`, `CameraWater.*`, `WaterGlows.*`.
- Map quads (map.md "The HUD contract change"): `HudQuad::kind` (0 cells, 1 minimap look, 2 parchment look, bit 8 the
  circle mask; `VX_HUD_KIND_*`, `VX_HUD_FLAG_CIRCLE`); `u_Map` is binding 12 (`MapBuffer`: a 64-word header, two
  256-word colour tables, texels from word 576: bits 0-15 height dm, 16-23 id, 24 Known, 25 Explored). The map is local
  display only: never in `buildHash`, never on the wire. `LayoutContract.HudQuadKindsMatchTheGlslConstants`,
  `LayoutContract.MapHeaderMatchesTheGlslConstants`.
- `Model::Bake` is all-or-nothing: on failure nothing is allocated.
  `Scene.CreationFailuresReturnNoEntityAndLeakNothing`.

## World edits and blasts

- Terrain edits that replicate (`sim::WorldOp` / `sim::ApplyOp`, `World::CarveSphereQ / FillSphereQ / SwapSphereQ /
  ClearMask / FillBox / MapShapeQ / MapMaskQ / CarveCapsuleQ`) are integer-exact: spheres and capsules in 1/16 voxel
  with an int64 test, power in 1/16 hardness. No float decides which voxel changes; edit visit order is part of the
  contract; `WorldOpKind` values are wire format. A Pierce walk and its `CarveCapsule` agree (the op carves exactly
  the voxels the walk paid for). `Blast.TwoSimulationsFedTheSameOperationsHaveEqualHashes` (sim),
  `Magic.ClipEqualsWhole`, `CarveCapsule.ClipEqualsWholeAndKeepsTheHardVoxels`, `Pierce.WalkAndCapsuleAgree`.
- A blast is `sim::Blast` (carve, islands as `Detach` operations, damage, impulses; no particles; offline no entity
  for an island, on a session server an island of the replicated size that gets a slot becomes a server body with a
  NetId) + `Engine::PresentBlast` (particles, local rubble, flash). Keep pictures out of `sim::Blast` (Sim is
  GPU-free by the configure check). `Blast.OfflineCrumbsBecomeParticlesWithoutAnyEntityOrBody`.
- The island search runs on chunk graphs cached in the `Simulation`, rebuilt when `World::ChunkRevision` changes:
  every chunk edit goes through `World::EditRegion` (or bumps the revision), or searches go stale (a stale island node
  is caught and re-searched, a stale neighbour is not). `Structure.ChunkRevisionChangesWithEveryContentChange`,
  `Structure.StaleGraphNeverDetachesAttachedVoxels`.
- Graph builds and decodes depend on the cache's history: never budget or decide anything by `graphsBuilt` /
  `chunksDecoded`. `Neck.BudgetsCountWorkNotTime`, `CastBudget.CastWorkIsEqualColdAndWarm`.
- Tests compare the graph search with the stage-1 voxel search (`SimulationConfig::checkIslandSearch`).
  `Structure.GraphNeverDetachesWhatTheVoxelSearchKeeps`.
- The load check (`SimulationConfig::neckRule`; shred.md Part 4b) runs inside the graph island search: integer bond
  strengths per material (`Material::strength`, kg/m^2); the released set is the largest strictly overloaded set of a
  max-flow (unique whatever the order); it is emitted as `Detach` / `ClearMask` only. It never runs after FillBox,
  editor edits or generation (no "buildings fall on spawn"). `GraphNode` stays 72 bytes (`static_assert`). The
  stage-1 test arenas fail if the check releases anything in them (`IslandSearchChecks::neckReleases`).
  `Neck.MaxFlowReleasesTheLargestOverloadedSet`, `Neck.ReleasedSetIndependentOfArcOrder`,
  `Neck.NaturalTerrainNeverFails`.
- The game's plaza is the engine's `sim::PlaygroundTemplate` (template 1); the game applies it offline in its old
  order. No dedicated test: G3's log lines.
- Flow's arc ([mag-4], magic.md "Inputs every operator shares"): `sim::TraceArc` is integer only (1/4096 voxel, half gravity on the first
  step), so a server and an offline run give the same hit and flight. `Flow.ArcTraceIsIntegerAndReproducible`,
  `Flow.ArcMatchesTheParabola`. A rune ([mag-4]) acts on no step: only the server's trigger test in
  `sim::RunScheduled` reads it; its burst goes out as a `ZoneCancel` and zones with the lead.
  `Magic.ARuneBurstsOnceUnderTheFirstEnemy`.
- Spell ops ([mag-1], magic.md "Apply"): `WorldOpKind::MapShape` (7) and `MapMask` (8) decide every voxel from the
  voxel, its old id, the op's integers and one integer table (`voxel::TurningTable`); a mask holds only voxels that
  change, and its run axis is an encoding choice only. They are sim values: no event carries them until [mag-2].
  `Magic.ClipEqualsWhole`, `MapMask.DecidesFromTheOldIdOnly`, `MapMask.AxisOrderGivesTheSameVoxels`.
- The registry principle: conjured state that decides an op (`sim::KnitRegistry`, the schedule, the structure
  credit) lives only in the caster's `sim::CastContext` (the offline game; the server from [mag-2]) and goes out as
  self-contained ops; a scheduling error changes lifetimes for everyone, never splits peers.
  `KnitRegistry.ReplayGivesTheSameOps`, `KnitRegistry.ExpiryRemovesOnlyItsOwnMatter`.
- No load check after a knit fill; an op that turns a collider into a non-collider (an expiry, a blow) queues a site
  check per changed chunk on `sim::StructureCredit`. `KnitRegistry.FillRunsNoLoadCheckAndExpiryRunsASiteCheck`.
- Conjured pieces take no slot: a Detach that holds a `MaterialFlag_Conjured` id never asks `sim::TakePieceSlot`.
  `Magic.ConjuredPiecesNeverTakeASlot`.
- The absorb rule: a blast whose hit voxel is fresh conjured matter harder than its power carves nothing and emits one
  `MapShape(Ablate)` of 0.25 m (`sim::BlastAt`; the rules seam's blast goes through it). `Magic.ABlastOnFreshKnitIsAbsorbed`,
  `Magic.AnAbsorbedBlastAblatesThePlate`. Hot metal (`knit_iron_hot` 3.5, `iron_hot` 4.0, [mag-5]'s Heat) is half its
  base's hardness, so a blast carves it and the absorb rule never holds it. `Magic.TheFireballHeatsAndCarvesKnit`.
- Films ([mag-5]: pitch's burn stages `pitch_b1..b4`, `MaterialFlag_Film`) are no colliders, are not in the cell graph
  or the load check (`voxel::kNonStructuralFlags`), are open for the spell operators (`sim::IsOpenId`) and are passed by
  the server's spell ray; Freeze turns them into ice. Spread's fire class burns pitch out; its registry owner's
  expiry (Unknit) stays as a backstop ([spread-S2]). `Materials.ThermalIdsAreAppendedAndPitchIsAFilm`,
  `Magic.FrostFreezesPitchIntoIce`, `Magic.PitchBurnsThenExpires`.
- The spawn guard: no spell's op box or zone box meets an enemy spawn area, and no fill cell lies in any spawn area.
  `Magic.NoSpellReachesAnEnemySpawn`.
- Charged casts, the overcharge and enemy stops (magic.md "Charged casts", "The overcharge", "Enemies stop spells"): a
  cast's charge comes only from the input levels (`sim::CastPermille` of the spell and `PlayerStepResult::charge`; a late
  input reads `StateAt(tick - 1)`), scales the `SpellDef` by `sim::ChargedSpell` (integers, rounded down; mana
  unchanged); at 120 ticks a spell whose `SpellTable::overchargePermille` is not 0 runs at it (1500), at 119 at the
  charge (1297); the drawn spells and the Dash never overcharge; the Fireball instead follows its charge curve
  (`SpellTable::fireballCurve`, magic.md "The Fireball's charge curve": damage, area and mana from a tap's 400 permille
  and 4 mana to 3000 and 12 at 120 ticks, `sim::ChargedDef`, `sim::SpellManaCostAt`); the server captures Spell edges
  at most `castBurst` at once and one per gap of its own ticks ("The cast rate"); and no spell kills from full health at its largest
  scale. Flow, Plume and Burst projectiles stop at the first enemy capsule (a player or a `sim::SpellStopper` foe; one with a `velocity` is met on its way);
  Pierce hits every enemy on its line once; the caster, its team, its party and players of no team (`kNoTeam`) never stop a spell,
  except that under `pvp` (`SpellCast::pvp`, fight.md "Open-world PvP") players of no team outside the party are enemies. The server tests the
  players where they are when the cast runs (no rewind). While the Charge button is held the input's spell byte names
  the charged spell (StepPlayer reads it only on a Spell edge); the server sets the remote record's element bits from
  it, and the game draws every rune from the server's count (the own from the predicted state).
  `Regulation.*`, `Overcharge.*`, `EnemyStop.*`, `Player.ChargingWalksSlowlyAndHandsTheHoldToTheSpellEdge`,
  `Magic.ARemoteChargeShowsTheChargedSpellsElementAndCount`, `Magic.AnOverchargedCastRunsOnTheServerAsTheCasterHeldIt`.
- Spread ([spread-S1], [spread-S2]): fire state lives only in voxel ids (a burning id names its class and stage;
  `voxel::SpreadTable`, integers). `voxel::StepBox` decides a chunk from its padded old ids, the step index `s` and
  world coordinates only (`kPhase` is a position pattern); no randomness (the configure step refuses `Hash3`,
  `rand(`, `random`, `mt19937` in both `internal/Spread.cpp`). A step writes each chunk through
  `World::EditVoxelsInChunk` (an `EditRegion`) offline, and through at most two `MapMask` ops a chunk (`Map_Burn`,
  `Map_Douse`) when the caller asks for ops; for every cell the step changes, `Map_Burn[old]` or `Map_Douse[old]` is
  the rule's new id (`TurningTable.BurnAndDouseMatchTheRule`). `ChunkChange::shapeChanged` (a voxel changed its
  collider class) decides re-cooks; an edit that keeps the occupancy uploads only its 64 B id blocks
  (`ChunkStore::MarkDirtyBlocks`). Fire runs where `SimulationConfig::spread` is set: offline and on a session server
  (each sim zone has its own `SpreadDriver`; clients only apply the ops). A step waits for its work credit and for its
  byte credit (`kSpreadBytesPerStep`, burst `kSpreadBytesBurst`); above `kMaxBurningVoxels` it kindles nothing new.
  Fire ops never charge the cast queue. Every fire goes out: pitch burns out by the rule within `kPitchBurnoutTicks`,
  a pitch owner keeps an expiry backstop (`kPitchBackstopTicks`) that counts from its last landing, an unloaded
  burning chunk waits dormant and burns on when loaded again, and a zone that ends hands its fire to another zone.
  No fire lights in a spawn area of any team (`SpreadDriver::noFire`), and a building door whose jamb burns to air is
  freed by its anchors and lost.
  `SpreadRule.SymmetricSetupStaysSymmetric`, `Spread.ResultIndependentOfChunkOrderAndThreads`,
  `Spread.ShapeUnchangedSkipsRecook`, `Spread.PitchBurnsOutInASessionAndOffline`,
  `Spread.AnotherWorldFedTheOpsBurnsTheSame`, `Spread.ByteCreditAndBurningCapHoldTheFire`,
  `Spread.ADormantChunkBurnsOnWhenLoadedAgain`, `Spread.AFillThatLandsAfterItsLifetimeStillExpires`,
  `Spread.NoFireLightsInASpawnArea`, `BuildingDoors.ADoorWhoseJambBurnsAwayIsFreedAndLost`,
  `Fire.APitchPuddleSetsPlanksOnFireAndEveryClientBurnsTheSame`.

## Movement

- One movement rule: a player moves only through `sim::StepPlayer` (server, predicting client, offline game) from
  integer `sim::PlayerInput`s (button levels; edges derived against `PlayerState::lastButtons`), gated by
  `TerrainColliders::HasCollider` (never `IsReady`: re-cook timing differs per side). Tuning, tick length and gravity
  travel in `Welcome`; the character mask is `sim::kSessionCharacterLayers` on both sides; both sides call
  `TerrainColliders::FlushBox(sim::PlayerReach(feet))` before every player step (the client also before replays and
  restores), then `sim::PoseMechanisms` and `sim::PushOutOfMechanisms` at the step's tick ([mech-1]; the client also
  before replays: `Client::Impl::PrepareStep`). In a session the feet stay in `sim::PlayAreaOf(RegionDesc, tuning)` (play bounds less the radius; the
  outward wish is cut before Jolt moves, and both sides put walls that only characters meet at the play bounds,
  `sim::SetPlayAreaWalls`: a move is never undone); offline `sim::PlayArea{}` is unbounded. A change to what `StepPlayer`
  returns for the same inputs bumps `sim::kPlayerRuleRevision` (in buildHash; 12 since a rideable mechanism carries who stands on it (`PlayerZones::ride`, interactions.md "Riding moving mechanisms"); 11 since swimming, wading and the climb out (`sim::PlayerWaterAt`, `PlayerFlag_Swimming`, swimming.md); 10 since a zone spares its caster and party (`Zone::spared`, `PlayerZones::player`, fight.md "Open-world PvP"); 9 since the fall speed cap `kMaxFallCmS`, the gate over the step's sweep and the sky limit `kSkyLimitOverCeilingMetres` over a full-height window (2026-12-09); 8 since [mech-5]'s climbing (`PlayerZones::climbs`, `PlayerFlag_Climbing`, mechanisms.md "[mech-5] as built"); 7 since the charge's slow walk and count (magic.md "Charged casts": `PlayerButton_Charge` held walks at 60 %, no sprint, `PlayerState::spellCharge`, `PlayerStatus_Charging`, the Spell edge hands the count to `PlayerStepResult::charge`); 6 since the Pin zone and Meteor Leap's launch and flight ([mag-7]); 5 when the Spell edge left the cast cooldown ([mag-8]); 4 with Chill, Root, Release, the
  control guard, Fresh and slick ground ([mag-3]); 3 with push, zones and the dash ([mag-1]); 2 when foliage lost its
  terrain collision: `TerrainColliders` skip `MaterialFlag_Liquid | MaterialFlag_Foliage`, land.md "Nature";
  `TerrainColliders.FoliageHasNoCollision`). Zones (`sim::ZoneSet` in the
  `Simulation`) act inside `StepPlayer` on the players whose team bit their mask has and whom they do not spare (the
  stepping side passes the player's slot + 1: server and client alike), from the feet quantised to q, looked up at the tick being stepped (a replay
  passes its own tick, never `nextTick`); `PlayerState::push` decays in integers. Slick ground reads the voxel that holds
  the quantised feet less 8 q (`sim::GroundVoxel`), never the float feet's floor; a root or pin is followed by the
  control guard (Root and Pin do not apply while it runs) and a respawn is Fresh (`sim::StartFreshLife`). A Meteor
  Leap launches at its Spell edge along the input's look (`sim::StartLeap`, the pitch clamped to 15-80 degrees; a client
  picks that look with `sim::LeapAimToward`) and flies with no wish and no push decay until it lands
  (`PlayerStatus_Leaping`); the server traces the same launch for the slam (`sim::CastSpell`).
  Water is read from the voxel column that holds the quantised feet (`sim::PlayerWaterAt` on `PlayerZones::world`), a
  bank from one column ahead (`sim::BankAhead`); `PlayerFlag_Swimming` is part of the replayed state. With dry feet and a
  dry eye the step is bit for bit the one without the read: `Swim.DryLandIsTheSameWithAndWithoutTheWaterRead`,
  `Swim.OneScriptGivesTheSameStatesTwiceAndFromAnyRestoredTick`, `Movement.ASwimAcrossALakeNeedsNoCorrection`.
  `Player.AMeteorLeapReplayedGivesTheSameStates`, `Movement.MeteorLeapNoCorrection`,
  `Player.SlickGroundReadsTheSameVoxelAtASurface`, `Player.RootAndPinCannotChainPastTheGuard`,
  `Player.ARespawnedPlayerIgnoresRootPinAndImpulse`,
  `Player.ZonesAreEvaluatedInZoneOrderFromQuantisedFeet`, `Player.ADashAndAZoneReplayedGiveTheSameStates`,
  `Player.KnockbackStopsAtThePlayArea`.
  A rideable mechanism's carry (`sim::RideAt`) comes from the stepped tick's timetable and the quantised feet, never from a
  physics contact, and its body stands at the pose of tick + 1 with no velocity: the caller fills `PlayerZones::ride` with
  the state before the step, at replays too. `Ride.*`, `Movement.RiderOnAMovingPlatformHasNoCorrection`,
  `Movement.RiderOnALiftHasNoCorrection`, `Movement.WalkingOnAMovingPlatformHasNoCorrection`.
  `Movement.NoCorrectionAbove2cmOnFlatGround` (net) stays at 0 corrections; `Mechanism.PlayerStepIsTheSameReplayed`,
  `Mechanisms.NoCorrectionWalkingThroughAnOpeningGate`;
  `Session.ClientTakesTheServersTickGravityAndCharacterLayers`, `Movement.APlayerPastThePlayBoundsWalksBack`,
  `Player.AtThePlayAreasEdgeAFallingGroundNeitherSinksNorBobsTheFeet`, `Player.AtThePlayAreasEdgeASteepFaceNeitherHoldsNorSinksTheFeet`,
  `SessionFile.BuildHashSeesThePlayerRuleRevision`.
  A server that moves a player into another sim zone gives the new character the old one's Jolt state
  (`PhysicsWorld::SaveCharacterState` / `TakeCharacterState`), never a refresh: its client keeps one character.
  `Player.ANewCharacterMidClimbGoesOnAsTheOldOne`.

## Fight

[wp-7], `engine/docs/design/fight.md`.

- Health, damage, death, respawn, charges, teams, score and the round are the session server's only
  (`vortex.sim:combat`, `net::Server`); every damage goes through `Server::Impl::DealDamage` (kill credit, the feed,
  the score: one path); damage counts only in a `Live` round (in a sandbox: a goblin's with `pve`, a player's to another
  player with `pvp`, fight.md "Open-world PvP"). Friendly fire (fight.md "Friendly fire"): a team mate or a member of
  one party ([world-4], `sim::Parties`, server state only; a member respawns beside its living leader:
  `Server::Impl::PartySpawn`) takes `amount * friendly_fire / 1000` (integers, default 250, 0 = none) in
  `sim::ApplyDamage`, with no hit, no attacker and no credit; self-damage none. `Party.*`, `Combat.FriendlyFireTakesAQuarterAndSelfDamageNothing`,
  `PartyNet.AnInviteMakesAPartyAndMembersTakeOnlyFriendlyFire`, `Fight.APunchInTheOpenWorldHitsAnotherPlayerAndNeverItsCaster`. A dead player is never stepped (no change to
  `StepPlayer` for the fight); its cast edges are refused `Dead`, a cast without a charge `NoCharge`
  (no refund). A respawn is a server teleport with every button held; a new owner-block `lifeSeq` makes the client
  take the server's state and replay, never a correction or a snap. Burning and the hazard scan (pitch, hot metal, slag)
  are the server's too (`sim::CastContext::burning`, `sim::RunScheduled`), at most 15 HP/s together. A sandbox session (`mode = sandbox`, every old
  session file) is `sim::SandboxRules()` with its `pve`, `pvp` and `friendly_fire`: today's casts, no damage without
  `pve` / `pvp`, owner block health 100, charges 0. The owner block
  is `kSnapshotOwnerBytes` 66 (`burnTicks`: Burning's ticks left for the HUD, protocol 17; `killSeq`
  after `hits` for the kill marker, protocol 25; `breath` after `killSeq`, protocol 41; `spellCharge` after `burnTicks` as the last byte, protocol 26), the remote record
  20 (status bits with Leaping and Burning; the charge byte, protocol 26). `Combat.*`, `Felling.*`, `Rules.ABlastDamagesEnemiesInRangeOnly`,
  `Fight.ARespawnIsNotACorrection`, `Fight.ADeadPlayerIsNotSteppedAndItsCastsAreRefusedDead`,
  `Fight.SandboxSessionsKeepTodaysCasts`, `FightWire.SizesAreAsDesigned`.
- Goblins ([chr-3], `engine/docs/design/characters.md` "Goblins") are the session server's (`vortex.sim:goblins`, stepped after
  `StepFight`); damage to a goblin is a `DamageEvent` with `goblin` set and goes through `DealDamage` too; their hits are
  `DamageCause::Goblin`. A sandbox with `pve = 1` (`world.session`) takes only that cause: health, death and a respawn
  at the spawn (`Server::Impl::Lives`); players never hurt players there. Clients draw `GoblinStates` (29, events
  channel, taken on receipt; 22 B a goblin since protocol 25, with the chief's action); the offline game steps the same
  `sim::StepGoblins`. A chief's slam pushes through an Impulse zone (`sim::GoblinSlamZone`) started when its wind-up
  starts (the lead) and cancelled if the chief dies first; its id comes from the cast context's counter
  (`sim::TakeFreeZoneId`). Villagers are presentation
  (`voxel::PlanVillagers`, `voxel::VillagerAt` of the server tick): nothing is sent. [foe-3] The smugglers' gang
  (`vortex.sim:gang`, `engine/docs/design/enemies.md`) is the server's as the goblins: one more `sim::GoblinSet` whose ids
  start at 1001 (`GoblinSet::firstId`; one id names one foe), stepped after the goblins in the zone that holds its camp
  (session key `gang`); its hits are `DamageCause::Gang` (9) and count as the goblins' under `pve`; its throws go out as
  `FoeThrows` (32) before they land; its Root, Chill and Shove are zones that start at least the zone lead after they
  are issued (a cleave's Shove is cancelled when the leader dies in its wind-up). [foe-4] With the session key `gangs` it
  roves `LandStructures::smugglers`, which both sides plan from the map (nothing is sent): its place is a closed function
  of the tick and the rover's `delay`, it stands in the world only while a player is near and a zone holds its
  place, and a fight holds the clock. [foe-7] A thrown item has an id (2001-3000, the space of the foes' ids): a spell
  finds and names it as it names a foe, the owner notes a `GangCounter`, and only `sim::StepGang` changes the item; the
  changed item goes out again with its id and `ThrowFate`. Its Root or Chill zone ends through `ZoneCancel`. The gang's pitch (`MapMask` of
  `Map_Pitch`) and craters (`CarveSphere` through the cast queue) are world operations with no caster; they deal no damage, the
  gang's step does. The Blind is presentation. `GangCounters.*`, `GangGround.*`, `GangRoutes.*`, `RouteClock.*`, `Gang.*`, `Foes.*`, `GangSession.*`,
  `GoblinBrain.*`, `GoblinWire.*`,
  `Villagers.*`.
- Breath ([swim-1], `engine/docs/design/swimming.md` "Breath"): `sim::StepBreath` with the table `sim::kBreathRules`, on the
  server after each player's step and in the offline game, from `sim::HeadUnderWater` (the voxel at the eye). Its damage is
  `DamageCause::Drown` (11) through `DealDamage`, wherever players have lives (`Server::Impl::Lives`), in every round
  phase. The client shows the owner block's `breath` and predicts nothing. `Breath.*`.
- The dragon of the summit tower ([tower-4], `engine/docs/design/summit-tower.md` "The fight"): `sim::StepBoss` is the only
  function that moves its state, on the server in the sim zone that holds the arena's middle, offline in the game. A client holds `sim::BossView` (`BossStatus`)
  and takes the pose, the tells, the fire and the volumes from it and the tick (`sim::BossStanceAt`, `sim::BossStoppers`), so a new moving part is a function of the two or a
  field of the view. Its damage is `DamageCause::Boss` (12) through `DealDamage`, with no attacker; damage to it
  comes as `sim::kBossId` (3001) and counts from a member only. The stomp's push is an Impulse zone sent `BossRules::stompLead` (45) ticks ahead. The arena is made new in place
  from the generator after a fight (`MakeChunkPristine`), bodies and ropes first. The roof seal is the fight's (`sim::DoorSet::DriveSeal`). `Boss.*`,
  `BossSession.*`, `GoblinWire.*`, gate G42.
- Traps ([trap-1], `engine/docs/design/traps.md`): a trap's strike is `DamageCause::Trap` (8) through `DealDamage`, with
  no attacker and no credit; it counts where a goblin's does (`sim::IsFoeCause`: a `Live` round, or a sandbox with
  `pve`). A swinging blade (`MechanismKind::Blade`, a door-set mechanism on a cycle) strikes on its bottom ticks
  (`sim::BladeBottomTick`): `sim::TrapSet` sends a Shove zone along the swing `kTrapZoneLeadTicks` (30) ahead, and on
  its start tick the feet in the zone's shape take `kBladeDamage` (20, never a kill from full health, nor with the
  worst fall after it); the push is the zone's, so every peer's `StepPlayer` takes it with no correction. A crumbling
  block (`MechanismKind::Drop`) hurts no one: its fall is a ghost. The offline game steps the same `sim::TrapSet` on its
  own health. `Traps.*`.
- Puzzles ([pz-2], `engine/docs/design/puzzles.md`): the server alone decides a device's state (`sim::StepPuzzles`, after
  the spells and the fire of a tick, before `StepMechanisms`); a client shows it from the mechanism (`MechanismKind` 7-11 and 17,
  with the puzzle block in its spawn) and has no sensor. One sim zone holds a site (`sim::DeviceSet`), the server's one
  `sim::PuzzleStore` holds the state of every device, so a split, a merge or a zone's end loses nothing. A site's matter and
  a brazier's new fuel are ordinary terrain operations. The idle regeneration of a cell that a site meets takes it back to
  its start. Sensor counts and weights are integers. A scale ([phys-1]) compares
  them every 6 ticks; its 2 pans get one start tick and one duration (`Scale.*`). `sim::PuzzleTableHash` is in `buildHash`: a change of a template
  refuses older builds. A hatch's crate ([pz-4]) is a replicated body that asks `sim::TakePieceSlot`; a hatch has at most 1 live
  crate, and a site that is taken away destroys it. The sites in the land's structures ([pz-5]) are no bytes: both sides make
  `sim::PlanLandPuzzles` from the land plan, with integer turns (`sim::TurnPuzzle`). A key names its site kind for good: 1 to 32
  pads, 33 to 40 shrines, 41 to 48 cellars, 49 to 51 the maze's locks, for it is also the tally quest's number (no quest while
  `PuzzlePlacement::tally` is false). `LandPuzzles.*`, `Puzzles.*`, `Sensors.*`, `DeviceSet.*`, `PuzzleSession.*`,
  `Mechanisms.ThePuzzleBlockTravelsWithKindsSevenToEleven`.
- Quests ([pz-3], `engine/docs/design/puzzles.md` "Quests and progress"): the server alone moves a player's `sim::QuestBook`,
  from the feet, the seals and a Use edge at the tally board; a client shows the newest `QuestState` and decides nothing. Both
  sides make the same `sim::MakeQuestPlan` from the land plan; another chain for the same map bumps `sim::kQuestPlanRevision`,
  which is in `sim::PuzzleTableHash`. A quest id is saved and sent, so it is never reused. The quest file's line is `name <tab>
  quest <tab> step <tab> flags`; a file that cannot be read is never written over, and a line that is not understood is written back. `Quests.*`, `QuestWire.*`, `QuestSession.*`.
  `sim::ReadsBoard` is the one rule for a use that reads the board: `Hold.ACrateOrAWallBeforeTheTallyBoardHidesIt`.
- Siege (fight.md "Siege"): the sanctum is the hollowkeep template's (`RegionTemplate::sanctumMin` / `sanctumMax`,
  `sim::InSanctum` of the feet's voxel); the hold is the server's only (`sim::StepRound`'s `inSanctum`, `Round::holdSince`;
  continuous: a defender inside or no attacker breaks it); kills never end a siege, the time wins for team 1. A siege
  needs `template = hollowkeep`, and no team spawn's 6 m spawn area may meet the sanctum (the server does not start).
  `RoundUpdate` has `holdSince` and `holdTicks` (23 B with the castle flags). Hollowkeep's event (`event = castle`, castle-siege.md "The event";
  protocol 25) adds `RoundPhase::Muster` 4 and `RoundEnd::Broken` 6, and the defenders' siege compass sends `SiegeMark`
  (`MessageType` 31, 10 B). Protocol 27 ([castle-6]'s open parts) adds the castle tail of `RoundUpdate`
  (`sim::CastleEventView`: 23 B without an event, 43 B + 3 B per attacker side with one), the roster entry's side tag
  (7 B), `SpawnChoice` (`MessageType` 30, 2 B), `CastRejection::Held` 15 and `DamageCause::Leave` 7. Every attacker
  side is team 2 with its own side id (`sim::FighterState::side` decides friendly fire); `kSiegeDefenders` stays team 1.
  The event's rules and HUD text are GPU-free and the same on every server mode (`sim::StepCastleEvent`,
  `sim::MakeCastleEventView`, `sim::MakeCastleHudText`). `Siege.*`, `CastleEvent.*`, `CastleEventNet.*`,
  `CastleEventWire.*`, `SiegeCompass.*`, `FightWire.MessagesRoundTripAndRefuseBadValues`.
- Access (mechanisms.md "The access check"): every mechanism that takes E is reached on foot, with no jump and no spell, picked by
  `sim::FindUseTarget`, used by `sim::ApplyUse`, and an open way lets a body through. `sim::CheckAccess` proves it with
  `sim::StepPlayer` on the real world (gate G47 on the world map). A new mechanism joins the check in the same commit. An
  exception names 1 fault and its reason, and an exception without a fault is a fault. Outside the event `sim::OpenCastle` and
  `sim::StepCastleKeeper` keep the castle's gates open. Names come from the template (`TemplateMechanism::name`), never from a message.
  `Access.*`, `OpenCastle.*`.

## Sessions

- The client clock (`net::TickClock`, `net::ServerTime`): the speed stays within 1 +- 0.04; only a shortage or a surplus that lasts
  makes it skip or hold ticks. `Client::NextTickIsExtra` names a jump's tick: the view hides it in the drawn offset
  (`maxJumpOffset`), and the copies of bodies do not move on it; the mechanism copies are drawn `Impl::drawLag` ticks behind (`Client::PoseMechanismsForView`). The view takes its fraction from `TickClock::Phase`. The others
  are drawn `Client::RemoteDelayTicks` behind (4 to 15 ticks). `Clock.*`, `ServerTime.*`, `RemotePlayers.*`, `RemoteBodies.*`,
  `Fluency.ABadLinkStaysEven`, `Fluency.AGoodLinkKeepsItsShortDelay`, `Enet.ASlowerLinkMakesNoTransportDropStateMessages`, `Mechanisms.AClockJumpMovesNoLiftAtOnce`.
- Wire format (`engine/src/net`): the event kinds (`net::EventKind`: `sim::WorldOpKind` values 1-6, while 7 and 8 stay sim values until [mag-2], `EntitySpawn`,
  `EntityDespawn`, `EntityRest`, `ObjectModel`, `EntityWake`, [mech-1]'s `MechanismMove`, `EntityHold`,
  `EntityRelease`, [world-2b]'s `Skip`), `net::MessageType` (including 7a's chunk sync, 7b's
  `TerrainAck`, `HashCheck`, `EntityCheck`, `EntityListRequest`, `EntityList` and [wp-7]'s `Roster`, `RoundUpdate`,
  `KillNotice`, [chr-3]'s `GoblinStates`, [castle-7]'s `SiegeMark`), `sim::DamageCause`, `sim::GameMode`, `sim::RoundPhase`, `sim::RoundEnd`, [mech-1]'s `sim::UseResult` and `sim::HoldEnd`, the refusal, template
  (`sim::RegionTemplateId`) and generator values, `EntityKind` (with [mech-1]'s `Mechanism`), `scene::DespawnReason`, `PlayerButton`,
  `ChunkRequestReason`, `TerrainCode`, and the order of `net::ForEachEnteringChunk` (a `TerrainAck` codes the
  entering cells in it). Any byte change bumps `net::kProtocolVersion` (50: [mine-5] `sim::Look_Warden`; 49: joins 43 to 48; 43: [tower-4] `BossStatus` 34 and `DamageCause::Boss` 12; 46: [foe-7] a throw's `id` and `fate`; 45: [phys-6] `MechanismDesc_Rideable` 16 in the spawn's desc flags; 42: [foe-5] `RosterEntry::look`; 41: [swim-1] `DamageCause::Drown` 11 and the owner block's `breath`; 38: [pz-3] `Hello::name` and `QuestState` 33; 37: [pz-2] `MechanismKind` 7-11 with the puzzle block; 36: Ice Peaks' `DamageCause::Frost` 10 and `Map_Spike` 17; 35: `Welcome::maxWindowChunks`, the client window limit; 34: [trap-1] `DamageCause::Trap` 8, `MechanismKind` 12 `Drop` and 16 `Blade`; 33: [foe-2] / [foe-3] the record's kind byte, `FoeThrows` 32, the gang's actions, `DamageCause::Gang` 9; 32: [spread-S2] `Map_Burn` 16 and more Turning maps; 31: a zone's spared players, `Zone::spared`; 30: the owner block's fight flag `kLeashed` 8; 27: [castle-6]'s castle tail, side tag, `SpawnChoice` 30,
  `Held` 15 and `Leave` 7; 26: the charged casts' `PlayerButton_Charge` 64,
  the owner block's `spellCharge`, the remote record's `charge`, `CastFx::charge`; 25: the kill marker's `killSeq`, [chr-4]'s 22 B
  goblin record, [castle-6]'s Muster and Broken, [castle-7]'s `SiegeMark` 31; 23 and 24 are retired). The values: `net/Wire.cppm`
  (EventKind, EntityKind), `net/Messages.cppm` (MessageType, RefuseReason, ChunkRequestReason, TerrainCode,
  CastRejection, WindowUpdate flags), `sim/WorldOp.cppm` (WorldOpKind), `sim/Player.cppm` (PlayerButton),
  `sim/Region.cppm` (RegionTemplateId, RegionGenerator), `scene/Components.cppm` (DespawnReason), all under
  `engine/src/`; numbers listed in engine/docs/notes/net.md section 2. `Wire.*`, `Wire.MessagesRoundTripAndRefuseTrailingOrMissingBytes`.
- One opSeq stream for every client ([world-2b]): each logged event has an audience (`Server::Impl::Reaches`: all,
  a sim zone's slots, or the clients whose window meets the chunks a terrain operation changed); a client gets a
  `SkipEvent` for each run of opSeqs not for it and counts them as applied. Without `zone_window` every event goes to
  every client. `Client.ASkipEventCountsItsOpSeqsAsApplied`, `Wire.ASkipEventRoundTripsAndStandsForItsOpSeqs`.
- Sim zones ([world-2b2], session key `zone_window`; open-world.md "Zones"): one `sim::Simulation` per group of
  players (`net::PlanZones`), all on one tick and one opSeq stream. Every chunk an operation changes is saved to the
  shared edit store at once and copied whole into every other zone whose window holds it (`Server::Impl::MirrorChunks`),
  so no two zones hold different voxels for a chunk (`Server::CompareZoneCopies`). NetIds and magic zone ids come from
  one counter (`Server::Impl::SwitchZone`; a new zone continues it, `Magic.MagicZoneIdsStayUniqueWhenANewSimZoneStarts`).
  A spell's operators stop at its zone's window less the flood margin, so no op changes a chunk outside that zone.
  A body stays in its zone; at a move the mover's client alone gets a
  despawn of every body it leaves and a spawn of every body it meets (`Server::Impl::HandOverBodies`): a client never
  keeps a copy it gets no events for. That despawn is `DespawnReason::Left` (protocol 22): no tombstone, so a later
  spawn of the NetId is taken; every other despawn still tombstones. A mover's held body is released in the zone it
  leaves (`HolderGone`).
  The goblins step in the zone that holds the dungeon and reach only its clients (`Server::Impl::GoblinZone`).
  A player the leash would hold, with no zone to move to, is not held: the next tick's plan links it to no one
  (`net::ZoneMember::held`) and gives it a zone of its own; only a zone the budget refuses holds it. Parties put no
  bound on distance. `PartyNet.PartyMembersWhoWalkApartFeelNoPull`, `ZonePlan.*`, `WorldZones.AFarPlayerGetsItsOwnZoneAndEditsPassBetweenZones`,
  `WorldZones.BodiesSurviveAMoveAndComeBackToTheMover`, `Hold.AHeldBodyStaysInItsZoneWhenTheHolderMovesAway`.
- The castle event on the world server ([castle-8], session key `castle_event = 1`, castle-siege.md "The event in the
  open world as built"): one more sim zone, the event zone (a fixed 80 x 80 chunk window round Hollowkeep's dome, the
  hollowkeep template), made when a player comes within 300 m and ended 60 s after the last one leaves, only while the
  event is Open; `Server::ZoneCount` does not count it. A player moves into it at the band (96-120 m) by the normal
  zone move (no correction, no snap; bodies as `EntitySpawn`). The castle rules act only inside a `CastleScope`
  (`Rules()`, `Fighting()` = `Rules().Active()`, `PlayersBySlot`, `SendToJoined`, the casts of a member in the dome);
  the world stays a sandbox and a player in the band deals and takes no damage. A cast from outside whose aim is
  within the dome plus 8 m is refused `Outside`. After Ended the reset moves members out, despawns the bodies,
  makes every edited chunk of the dome again from the generator (as `ChunkData`, no hash check until it is sent) and
  makes the bodies again. No protocol change. `EventZone.*`, `WorldMode.ServerWindowSessionsAreCheckedAtParse`.
- A session's world comes from `Welcome`'s `RegionDesc` through `sim::RegionWorldConfig` on both sides (voxel size as
  raw bits, window = play bounds + 3 chunks, full height), memory only.
  A session with `server_window` ([world-2a]) moves the server's window with its players instead: every server use
  of the region's box goes through `Server::Impl::ServerBox`, the client windows are leashed inside it, and edits that
  leave it wait in the World's edit store. `WorldMode.AnEditLeavesWithTheWindowAndComesBack`.
  `Session.ClientBuildsItsWorldFromWelcomeAndRefusesAnyOther`, `Session.ServerWindowIsThePlayBoundsPlusThreeChunks`.
- The cast work budget (`sim::CastWorkOf`) charges only counters that follow from the voxels and the operations -
  never `graphsBuilt`, `chunksDecoded`, a time or the object half. `CastBudget.CastWorkIsEqualColdAndWarm`.
- `buildHash` covers `kProtocolVersion`, `voxel::kGeneratorGoldenHash` (update it when the terrain goldens are
  regenerated; its test prints the value), `voxel::MaterialTableHash`, `sim::kPlayerRuleRevision` and
  `voxel::kLandGoldenHash` (the world map's bake, starter region and sampling: `kLandBakeGoldenHash`,
  `kLandStarterGoldenHash`, `kLandSamplingGoldenHash`, and Hollowkeep's plan: `kFortGoldenHash`, `Fort.GoldenHash`; the wayside structures: `kLandStructuresGoldenHash`, `LandStructures.GoldenHash`, and the smugglers' trail: `kLandSmugglersGoldenHash`, `GangRoutes.GoldenHash`;
  a change to the land or fort code updates the one its test prints). A `Cavern` record's rough walls come from an
  integer hash of its cells, and so do the dark and pale bands that it paints in the rock round it (its `fill` and `cover`)
  and the lumps of a `Vein`, so every machine stamps the same mine. A `Vein` and the bands replace plain rock only
  (`Fort.VeinReplacesRockOnly`, `Fort.CavernPaintsTheRockRoundItInBands`). `LandStructures.GoblinDungeonGoldenHash` hashes its
  stamped chunks too, not its records alone.
  `Terrain.GeneratorGoldenHashNamesTheGoldenTables`, `SessionFile.BuildHashSeesTheMaterialTable`,
  `SessionFile.BuildHashSeesTheLandGoldenHash`, `Land.BakeGoldenHash`, `LandStarter.GoldenHash`, `LandSampling.GoldenHash`.
- A land region's map never travels (land.md "Decision" 3): the server bakes it from its session file's `land_map`,
  each client from its own files, and the client compares the baked map hash in `Welcome` (`sim::CheckRegionLand`;
  a difference fails the client with the reason). The bake and the sampling use no libm function: they must give the
  same bits on every machine. `LandSession.*`.

## Chunk sync

- A client applies a terrain op to a chunk only if the chunk is current and the opSeq is above its base
  (`net::ChunkSync`, live or replayed from its ring). The server's modified map is fed from the chunks each op changed
  (`EditReport::changed`, `Server::Impl::EmitOp`: every server path that applies a terrain op goes through it). Bulk
  is encoded when dequeued. `World::SetChunkEncoded` into a loading cell settles its column bookkeeping
  (`SettleLoading`); over a loaded chunk it reports the whole chunk as edited (physics: no body against the old
  collider). Hashes are compared only once a client is `Synced()`, over its sync box (its window inside the server's),
  at the same opSeq. `ChunkSync.AnEventIsAppliedOnlyAboveTheBase`,
  `World.SetChunkEncodedInstallsAnyChunkAndIsAContentChange`, `ClientWindow.HashesCompareOverTheSameBoxAtTheSameOpSeq`.

## Checks

- `HashCheck`, `EntityCheck` and `EntityList` are sent right after a peer's events and processed by the client at
  exactly their opSeq. A HashCheck compares only chunks current with a base at or below it; a mismatch only makes the
  chunk Requested (`ChunkRequest{Repair}`, 7a's path). The entity list carries ids and models; missing or wrong bodies
  are asked for (`ModelRequest`), never re-made from the list. `voxel::ChunkHash` values travel in `HashCheck` (keep
  its maximal-run definition when speeding it up). The server caches each object's model hash by its model pointer,
  so a replicated object's `VoxelModel` is never changed in place (a new model, as `ObjectModel` does). A check entry
  skipped while its chunk was loading is kept and compared once the chunk is current (`ChunkSync::CheckDeferred`;
  any operation over the chunk drops it - keep that, or it compares against an old hash). A chunk that differs again
  within 5 checks of its repair (or after 3) is logged and left current, never looped on. One `EntityList` per client
  per half check period (a list held by that gap counts once in `entityListsDelayed`: `SendChecks` runs every tick,
  latch per-event counters). A mismatch with no injected fault fails `vortex_server` (`Checks: bot N:` /
  `Checks: server:`), `vortex_bot` and `tools/session-check.sh` (the game's `Checks: slot N:`).
  `ChunkHash.EqualsTheVoxelByVoxelRunHash`, `ChunkSync.AHashCheckComparesCurrentChunksAtOrBelowItsOpSeqOnly`,
  `ChunkSync.AnEntrySkippedWhileItsChunkLoadsIsComparedOnceItIsCurrent`,
  `ChunkSync.AChunkThatKeepsDifferingIsNotRepairedInALoop`.

## Server terrain mode

- A client whose probes differ at the `Welcome`, or whose checks find 3 pristine chunks it generated differently,
  stops generating the server's terrain (`net::SessionGenerator`), flags every `WindowUpdate` with `kTerrainMode`
  (sticky: the server ends a peer that clears it) and gets a `TerrainAck` (uniform chunks inline, the rest as
  `ChunkData`). Data installs by the server's packing (`voxel::InstallMode`: `Content` shown, `HiddenContent` packed
  without a slot); a client's own column classes never decide. Requests for Unsynced chunks leave the slots the
  content still to come will take (NoBase, Requested, Awaiting unless it installs packed). A server-hidden chunk is
  shown when the server may show it (an edited face neighbour, an operation near it after its ack, or an operation
  the client skipped next to it: `World::ShowServerHiddenNeighbours`). Every window update prunes the server's bulk
  queue to the window; only its nearest 1024 entries are kept sorted.
  `Region250.AGeneratorBrokenEverywhereJoinsInServerTerrainMode`,
  `Region250.ThreePristineChunksSwitchToServerTerrainMode`, `TerrainMode.ANoiseRegionPacksAsTheServerDoes`, `ChunkSync.HiddenDataNextToAServerEditIsShown`.

## Replicated bodies

- A session server's bodies carry `scene::NetId`; every destruction of one reaches the server's `on_destroy<NetId>`
  observer (set `NetId::despawn` first: `sim::Despawn`), which makes the `EntityDespawn`. New pieces ask
  `sim::TakePieceSlot` (2 per tick, 64 awake replicated bodies of any kind, 256 live pieces, none while the entity
  byte budget is spent; over: client rubble; a cast's largest pieces ask first). A replicated body is in
  `Layer::Rubble` while it moves and `Layer::Dynamic` at rest or while it carries a player, on the server and every
  client; rest and wake are events (`EntityRest`, `EntityWake`), never inferred from samples.
  `sim::kSessionCharacterLayers` is Static | Dynamic; characters move no bodies in a session (`characterMovesBodies`
  false) and never meet Rubble. Entity events are not charged to the cast queue's byte credit (they follow from
  Jolt); their own budget decides only what is replicated. A client takes a snapshot's body samples only after the
  events it was built after; a copy at rest is at the `EntityRest` pose bit for bit; samples of that tick or older
  are refused. A player's cast hits the replicated body in front of the terrain. A mechanism ([mech-1]) is never
  `ToRubble`, never takes an awake slot or a snapshot sample, and moves by its segments (`MechanismMove`). A held body
  is dragged ([mech-1], mechanisms.md "The drag", "The drag in a session"): on the server and offline it stays dynamic
  in `Layer::Dragged` (meets the terrain and bodies, never a character, so it never carries its holder) and
  `sim::StepHeld` sets the velocities of a capped spring toward the hold point before every physics step; on the
  server it is awake (counted, never evicted, never rested) and sends samples; hold and release are events
  (`EntityHold`, `EntityRelease`), each works as a wake. Other players' copies stay kinematic in `Layer::Held` and
  move from the samples; the own holder's copy is dynamic in `Layer::Dragged` while its picture runs
  (`Client::Impl::DrawDrag`: `sim::DragVelocities` plus the correction toward the samples as a velocity, never a
  teleport), so it collides as the server's body does, and kinematic again when the picture ends.
  `Drag.NoCharacterMeetsIt`, `Hold.AHeldBodyIsDraggedAwakeAndNeverRests`,
  `Hold.CopiesFollowTheServersDragWithoutSnaps`, `Hold.TheOwnPictureCollidesWithAPillarOnATurn`, `Hold.ServerPicksUpAndDrops`. Session tests are reproducible bit
  for bit because colliders install in chunk order with a per-round cook budget: keep both. Offline nothing is
  replicated. `Entities.OneScriptGivesTheSameBodiesTwice`, `Replication.AtMostTwoNewServerBodiesPerTick`,
  `Replication.TheCapsLeaveNewPiecesToRubbleAndEvictTheOldestResting`, `Client.ASnapshotsSamplesWaitForItsEvents`,
  `Replication.OfflineBlastsReplicateNothing`.

## Verification

- `tools/verify.sh`'s judges (`tools/lib/verify-gates.sh`), `tools/session-check.sh`'s verdict
  (`tools/lib/session-verdict.sh`), `tools/soak.sh` and the game's expectations (exit 3) read the log lines
  [docs/verify.md](../../../docs/verify.md) lists: renaming or rewording one breaks a gate, so change the line, its judge and
  its fixture (`tools/tests/fixtures/`) together. A judge's check must be able to fire: each has a planted fault in
  its self-test. `Tools.VerifyAssertions`, `Tools.SessionCheckVerdict`. The documents' links, stage IDs, anchors,
  test names, ROADMAP's test count and CLAUDE.md's gate table against `tools/verify.sh --list`: `Tools.DocCheck`
  (`tools/doc-check.sh`; its planted faults `Tools.DocCheckSelftest`).

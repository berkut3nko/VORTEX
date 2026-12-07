# Shred: Part 4's "Propagation over ticks" (the stage-5 plan, superseded by the SI plan)

Moved verbatim from `docs/design/shred.md` lines 325-370 at engine `1824d31` on 2026-12-07 (cleanup tour D3).
The text below is unchanged; corrections go only under "Errata" at the end.

### Propagation over ticks (server or offline)

*Superseded by the SI plan except where a line says built: `CollapseBudget` and `StructuralSolver` are dropped; new
pieces ask `sim::TakePieceSlot`; what a check's part cap left is re-checked by [si-3]. Kept because code comments and
the SI plan refer to its rules.*

```cpp
struct CollapseBudget { uint32_t nodeVisitsPerTick = 20000; uint8_t solvesPerTick = 2;
                        uint8_t releasesPerTick = 6;        // Detach ops of any netId
                        uint8_t serverBodiesPerTick = 2;    // new netId != 0 pieces: 120/s at 60 Hz
                        uint32_t eventBytesPerTick = 400; };   // (e), tuned in stage 5
class StructuralSolver {                       // owned by sim::Simulation, server / offline only
    void MarkDirty(const glm::ivec3& minVoxel, const glm::ivec3& maxVoxel);  // from WorldOp::Bounds
    void Tick(Simulation&, OpBatch& out);      // solve within budget, emit Detach / ClearMask in order
};
```

- Every applied op marks its integer bounds dirty, so the dirty set replays. Dirty structures are solved round-robin
  by first-dirty tick, then by box index.
- Releases are queued, largest and lowest first; at most `releasesPerTick` per tick and inside the event byte
  budget (24 kB/s, burst 16 kB, networking.md "Time and ticks"). Queued parts stay static and solid until their turn
  (collapse.md "Run time", step 7). A release dirties its neighbours, so cascades unfold over ticks: a castle crumbles over
  0.5-2 s (e) instead of one spike.
- **New server bodies are limited by what a client can build**, not by the server: a client builds about 4 bodies
  per frame (0.3-0.5 ms each, collapse.md "Run time", e) inside fx-budget's 4 ms CPU (fx-budget.md "Targets"), which at 30 fps is
  about 120 per second. So `serverBodiesPerTick = 2` (120/s; built as `sim::TakePieceSlot`'s 2 per tick, [net-6]); further releases in the same tick are `netId 0`
  rubble (subject to stage 1e's caps, then particles).
- **Client side of a queued piece**: a client applies every op at once in `opSeq` order (it must: later ops may touch
  the same chunks). For a `Detach` whose body cannot be built this frame, the voxels are cleared, the piece volume is
  kept (`BuildDetachedPiece`), and dust is shown along the cut until the body exists; a `netId != 0` piece then
  appears at its latest snapshot pose (a kinematic copy, networking.md "Entity replication"), a `netId 0` piece at its start pose
  if it is built within 4 frames, otherwise as particles. Holding back the `Detach` itself was rejected: it would
  hold back every later op.
- Released groups are cut by collapse.md's bricks or by `Fracture`; pieces of at least the replicated threshold
  (0.512 m^3, `sim::kServerReplicatedPieceVolume`: 262 voxels at 0.125 m) become server bodies with a netId up to the
  64 awake / 256 live caps (networking.md "Entity replication"; built [net-6]); smaller or over-cap pieces are
  `netId 0` client rubble; under `MinPieceVoxels`, crumbs.
- After a release: `ActivateInBox(release bounds + 1 m)`. Bodies never count as support.
- `BlastResult` generalises to `OpBatch{cause: Blast | Collapse | Impact}` and `PresentBlast` to `PresentOps`, so
  collapse and impact releases get rubble and dust too; `Engine::Run` calls it next to `RetryIslandSearches`.
- Sleeping server bodies are evicted as `EntityDespawn{toRubble}` (networking.md "Entity replication"). Rubble lifetimes and caps
  are stage 1e, not here.

*Load flow (stage 7, an owner decision): resolved by Part 4b. What stays optional for stage 7, only if play shows the
need: a bending moment and a tip check per layer, necks that narrow sideways inside one cell, an editor neck report
("Stages"; the original note is in [history/shred/stage-4.md](../history/shred/stage-4.md)).*

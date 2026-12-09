# The Meltdown Beam, removed (2026-12-09)

The owner removed the rule "on a full charge spell 9 becomes the Meltdown Beam" on 2026-12-09, with the overcharge
([design/magic.md](../../design/magic.md) "The overcharge"): spell 9 is the Fireball at every charge, and Shatter Spike
covers small holes. The text below was in design/magic.md until then, verbatim. The code, the tests and G23's
`meltdown-beam` row went with it (G23's row is now `fireball`, overcharged).

## From "The Fireball and LMB, the hands (decided 2026-12-08)"

- **Spell 9 has two forms by its charge.** Under `SpellTable::fireballBelowPermille` (= `chargeMaxPermille`, 1300) it
  is the Fireball (`SpellTable::fireball`, a `SpellDef` outside the matrix); at it, Meltdown Beam (spell 7 in "The
  sixteen spells", unchanged, at x 1.3). The threshold in time: RMB held 120 ticks (`chargeFullTicks`, 2.0 s); a
  click under 12 ticks is a tap. `sim::CastsFireball` decides from the charge the server counts from the input levels,
  `sim::CastDef` gives the definition, `sim::SpellManaCost` takes the charge (5 mana under it, 25 at it). No new id,
  input, wire byte or player rule: no protocol bump (27), no `kPlayerRuleRevision` bump (7); `SpellTableHash` (in
  `buildHash`) covers the Fireball and the threshold, so old and new builds refuse each other.

- **Presentation** (client only): a bright ball with a flickering tail of flame that drifts up; the landing bursts in
  Thermal's style with the fire flash (`SpellFlight::fireball` from `CastSpellResult::fireball` offline, from the
  CastFx charge count online). The bar shows the Fireball's icon and cost, and over the bar `full charge: Meltdown Beam
  25`. The cast call still plays Meltdown Beam's line (`sfx.voice.meltdown_beam`) until a new line is recorded.
- **The bar:** spell 9 is FIGHT slot 1, the default selection: RMB casts the Fireball from the first frame; hold RMB 2 s
  for the beam. Rebar Lance moves to slot 2.

- **Open:** goblins take a spell's damage at `T_run`, before a ball lands (all projectiles; visible on the 0.6 s
  Fireball at 30 m): delay it by the flight. The advanced gesture mode's preview shows the tap cost of spell 9 while a
  still hold charges to the beam. The siege tool's breach and the bots stay on the server's blast.
- **Kept for now:** the server's blast on a Cast edge (`ResolveAction`), used by `vortex_bot`, the drills, the siege
  tool and the session scripts, so G11-G27 keep their edits. The siege tool holds Charge to a full charge before its
  beam.

Tests: `Magic.SpellNineIsTheFireballUnderAFullCharge`, `Magic.FireballBlastsAndBurns`,
`Magic.TheFireballHeatsAndCarvesKnit`, `EnemyStop.TheFireballStopsAtTheFirstEnemy`,
`Regulation.BarSpellsHitHarderThanTheBlast` (the Fireball under the blast's 42, at most 5 mana),
`Regulation.DestructiveCastsRemoveTheDocumentedStone` (the beam at a full charge, the Fireball's crater); G23's
`meltdown-beam` row casts at a full charge.

## From "The sixteen spells"

**7. Meltdown Beam (Pierce x Thermal): bores through armour; lights the room behind; the hardest single hit.**
- **A full charge only** (the owner's decision of 2026-12-08): spell 9 on a tap or a part charge is the Fireball, the
  basic spell ("The Fireball and LMB, the hands"); the beam below is spell 9 held to a full charge (2 s), so it always
  runs at x 1.3.
- Pierce `r` 2 (0.25 m), `power` 80 (5.0), budget 14 400, at most 64 voxels; metals read through Heat (knit 56, iron
  64). Depths (c, about 12.6 voxels per slice): stone 3.0 m, knit 2.5 m, iron 2.2 m.
- Ops, in order: `MapShape(Heat, capsule A..B, r 4)` **before** the carve (knit and iron become hot, so the beam cuts
  them; timber within 0.5 m catches), then `CarveCapsule(A, B, 2, 80)`; then the island search and load check.
  Registry: Cool at 4 s for what Heat turned (the cheap form: the same capsule).
- Players: **45 direct** + Burning 3 s at 8 HP/s = 69.
- Bytes 29 + 29 + carve results (0.5-1.5 KB, like a blast) + Cool 29 + `CastFx` 32 = **0.6-1.6 KB**; work 0.3-4.5 ms
  at a neck.
- Counter: distance (the shortest bore of the anti-metal tools), Frost quenches the hot walls.

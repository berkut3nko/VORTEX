# LOD history: stage 1 (distance budgets of the lighting pass and the instance lists)

Moved verbatim from `docs/design/lod.md` lines 134-155 ("Distance budgets (lighting and instances)") and 189-194
(stage 1 of "Stages") at engine `1824d31` on 2026-12-07, when cleanup.md P4 (perf.md L1) built the lighting and
instance budgets. The text below is unchanged; corrections go only under "Errata" at the end. The current document
holds the system as built.

---

### Distance budgets (lighting and instances)

All in `lighting.frag` from the `t` already reconstructed per pixel, thresholds in a new
`vec4 lodParams`:

- **Refresh period.** The 8x8 tile checkerboard traces every 2nd frame today
  (`((px.x>>3)+(px.y>>3)+frame) & 1`). Period becomes 4 beyond 30 m: trace only if
  `((tx + 2*ty + frame) & 3) == 0`, and only once `count >= 12`. Disoccluded pixels (count 0)
  still trace every frame.
- **AO.** Fade the occlusion to unoccluded between 0.6 D and D, no ambient / emissive ray beyond
  D (default 50 m). Point-light shadow rays are skipped beyond D as well.
- **Saving** = f x (AO 5.9 ms) + f x (rest / 2) with f = share of lit pixels beyond the
  thresholds: about 0.3 ms on flat ground, 2-3 ms facing a hillside. Risk: far lighting reacts up
  to 4 frames late (explosion flash on a distant wall).
- **Shadow-BVH membership.** An instance casts if it is within 15 m of the camera or
  `boundsRadius / distance >= 0.008` (3 px: a 0.5 m piece stops casting at 62 m, a 3-voxel piece
  at 23 m at 0.125 m). Partition `gpuInstances` casters-first **before** the instance upload and build the
  BVH over that prefix; leaf index = instance index stays valid, no shader change. Stateless, so
  a small shadow can pop at the threshold. Gain is unknown (the instance share of lighting was
  never isolated); add a BVH-leaf-visit counter first.
- **Sub-pixel draw culling.** Skip draw-list entries with `radius / distance < 0.0013`.


(from "Stages")

1. **Distance budgets** (about 2 days). Lighting period and AO cut, caster prefix + leaf-visit
   counter, sub-pixel culling, distance-scaled piece threshold, particle scaling and query radius.
   *Verify*: pass timers with the camera facing a hillside and on flat ground, before / after
   (target: lighting -2 ms on the hillside, no change in a near-only view); unit tests: a
   3-voxel piece at 60 m is outside the BVH prefix, `Damage` at 60 m creates no entity below 197
   voxels; headless and editor runs stay validation-clean with "Beam cut: ... 1 new object(s)".

---

## Errata

- The caster example "a 0.5 m piece stops casting at 62 m, a 3-voxel piece at 23 m" uses the piece's full width and
  half width; as built, the size is the bounding radius (half the box diagonal) against 3 render pixels, so a cube of
  3 voxels of 0.125 m stops casting at about 40 m and a 0.5 m cube at about 54 m (768 x 432, 60 degrees).
- The period-4 pattern `(tx + 2*ty + frame) & 3` over 8x8 tiles saved nothing on the Intel test GPU; it was built
  over 16x16 blocks (see the current document).
- The leaf-visit counter was not built: the caster prefix is measured with and without `--no-caster-budget`.
- "Far lighting reacts up to 4 frames late" is the delay of the first new sample. A settled far pixel keeps 24
  samples and gets a new one every 4th frame, so a change of light settles over about 96 frames (1.6 s at 60 fps)
  instead of 48. Terrain edits mark no motion sphere, so a far crater keeps its old AO and shadows that long.

## Review (2026-12-07, before the commit)

A fresh review read the change. No bug found: the BVH over the caster prefix keeps leaf index = instance index;
nothing keys on an instance index across frames (the previous transform travels in the instance, the G-buffer stores
no instance id, the motion boxes are taken before the reorder); an empty prefix gives a BVH of 0 nodes; a short
instance upload drops non-casters first and `casterCount` is clamped; a box that is not finite casts and is never
sub-pixel. The `lodParams` std140 member, the static_assert and `LayoutContract` agree. Findings, and what was done:

1. Look: beyond D no AO, so cave mouths, doorways and castle rooms seen from beyond 50 m get the full sky light.
   Kept (the plan's decision); in lod.md "Open questions" for the owner. Options if the owner rejects it: fade to a
   mean occlusion, or trace the AO ray beyond D on the far 1-in-4 frames.
2. Look: beyond D point lights light through walls in their range. Kept; in lod.md "Open questions". Option: keep
   the shadow ray beyond D on the far frames only.
3. Look: far lighting reacts 4 times slower, and a terrain edit or a new effect light marks no motion sphere, so a
   far flash or a new opening shows over about 96 frames, in 16x16 blocks. Kept; in lod.md "Open questions". Option:
   motion spheres for blast and edit boxes and for new effect lights.
4. Cost: a moving instance outside the caster prefix still takes a motion sphere (of 16). Not changed: the sphere
   also cuts the history of the piece's own pixels; measure in a fight scene first.
5. Cost on the UHD 620: `farPixel` is decided per pixel (count, `moved`), so during a camera pan a 16x16 block with
   some young pixels traces on frames it should skip. Not changed; measure while panning on the UHD 620.
6. The fade with z >= 1 or a tiny D becomes a hard step; z is the constant 0.6. No change.
7. `CastsShadow` has no hysteresis (a small shadow can pop at the threshold). Already stated in lod.md; no change.
8. With a lighting history under 6 frames the far period is off too. A comment in `lighting.frag` says so.
9. The `Budgets:` line is in the game's docs/verify.md "Log lines" (no gate reads it). No change.
10. Sub-pixel culling (under half a pixel) is below what TAA shows. No change.

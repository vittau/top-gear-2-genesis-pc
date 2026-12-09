# Task 38: detailed compound poles at N×

**Status: done; owner accepted the poles on 2026-12-08 ("Ficou bom o poste", after the smoothness fix in `cd4bd79`).**
See [Implementation](#implementation-2026-12-08) at the end. The owner highlighted the visible
detail mismatch in S4 review picture `05-pole-rain`: the cars/scenery are
promoted while poles still use their authored native bands. Keep this as an
explicit visual improvement, not an implicit consequence of finishing S4.
Read `AGENTS.md`, `HIGHRES.md` §14 and task 34 before implementation.
Only Opus, Fable or Sol may implement this S4 extension; use supervised Orca
orchestration, the shared heavy lock, ≤3 jobs, headless probes and no worker CI.

## Goal and evidence already available

Promote pole kinds `$BD/$83/$84` from their most detailed original ROM assets
at N×, with detail consistent with neighbouring promoted actors. Preserve
the captured authored size/position, variable shaft height and segment order.
No new art and no guest simulation/SAT/culling changes.

S4 intentionally leaves these compound objects native. Raw-ROM sites
`$B986/$B990/$B99A` build the head plus stacked shaft segments, using the
segment-height table at `$10AA4 + 2*level` and height `scale/16 + 3`.
The captured shaft record is `$FF8E76`; each component calls `$B584` directly,
so ordinary projection-latch promotion is insufficient. Re-read the raw ROM
before adding hooks or seeds; do not infer compound identity from a mutable
record at presentation time.

Starting evidence, kept under the ignored S4 build tree:

- `build/highres-check/lod/{canada,bavaria-rain}/`: mapper log and art snapshots.
- `build/s4/review/05-pole-rain.png`, `pole-occlusion.png`: the current visual
  mismatch and an exercised native-pole/promoted-actor overlap.
- `build/s4/final-{canada,rain}/.../drive-summary.json`: palette/priority,
  anchor, final-SAT and native-pole occlusion counters.

## Work

1. Capture one immutable compound identity and subpixel anchor for each pole,
   together with its head and shaft construction. Keep it aligned with the
   displayed endpoint's SAT and the existing 60-fps endpoint policy.
2. Determine valid detailed head/shaft assets from the ROM and track art;
   preserve total height, authored size bands, flips, palette and priority.
   Avoid seams, doubled caps or uneven segment thickness when minifying.
3. Integrate with S4's explicit coverage, native depth, plane priority and clip
   masks. Native/SAT and unknown-asset fallbacks remain counted and safe.
4. Extend the actor table to distinguish compound poles and compare native vs
   N× at near/middle/far distances. Include pole behind/in front of ordinary
   actors, hill clipping and the existing rain case.

## Acceptance

- Off/1× canonical hashes unchanged; 2P native; all four manifests empty.
- Pole identity/count, full height and anchor match the displayed 1× reference;
  floor(anchor) agrees with the native SAT and drawn-anchor error <1 output px.
- Detailed head/shaft improve the visible discrepancy raised by the owner,
  without repeated-segment seams or priority inversion. Include same-frame
  downscale pairs and a magnified overlap case for owner review.
- Short directed per-scale checks plus reused valid S4 road/stock evidence;
  measure incremental CPU cost with no dumps/audits/pacer work.
- Commit/push small changes and update HIGHRES/VALIDATION/status. Owner visual
  acceptance is required; do not claim the pole improvement is already done.

Tunnel/special artwork, HUD/weather work, full N× temporal qualification and
live scale changes remain separate. This brief does not launch a worker or
change the current S4 dispatch's implementation scope.

## Implementation (2026-12-08)

Done directly in this session (no worker), by Opus.

- **Path, raw ROM.** A pole is projected like any object, then enters the
  mapper `$B584` once with marker `$FF1878 = $FFFE`; `$B65E` dispatches
  `$84/$83/$BD` to `$B986/$B990/$B99A` → `$B9A2`, which reads the head
  record (A4: `$FF2D46/$FF2D42/$FF2E2A`) and the shaft record (D6:
  `$FF2F42/$FF2F3E/$FF2F3A`), sets marker `$FFFF` and calls `$B584` for each
  shaft segment (`word[$10AA4 + 2*level]` = 32 px at levels 0–5, 0 beyond)
  bottom-up while another fits under the top `ground − (scale>>4) − 3`, then
  for the head with its base one segment above the top. Levels ≥ 6 draw the
  head only.
- **Compound actor** (`game/tg2_actors.c`): the `$FFFE` call creates one actor
  with the ordinary sub-pixel anchor and captures the head's model 0, the
  shaft's model 0 and the guest models; the following `$FFFF` calls for that
  head/shaft record return the same actor, so all its native pieces belong to
  it (SAT, removal and occlusion work unchanged).
- **Art**: `pole_art()` composes, in model-0 texels, shaft segments and the
  head with the game's own stacking, for a height of `scale/16 + 3` native
  pixels at the drawn (continuous) size. `$FF17E0` is the depth row's scale
  and steps per row; the height uses the interpolated depth table half a row
  nearer (`height_scale`), through the middle of those steps (Canada near
  pole: 136 px vs native 141.6; before this choice 123).
- **Position check**: `tg2_actors_piece_expected()` reproduces the native
  stacking at the guest level, so the existing SAT/position gate stays exact.
- `TG2_ACTOR_POLES=0` keeps poles native (A/B only).

**Smoothness fix (owner: the pole "shook" in Las Vegas when driving
slowly).** Three causes, all specific to poles:

1. At 60 fps the pole flipped between the detailed and the native art every
   1–2 frames (fallback 7, position mismatch, ~25 % of Las Vegas pole frames).
   A synthesized picture interpolates each native piece separately, and the
   position gate expected the real picture's exact stacking. The anchor was
   also derived from the head piece at the ground, where the head never is,
   so the anchor was never interpolated. Now the anchor comes from the
   bottom shaft segment (or from the head, for levels ≥ 6). In a synthesized
   picture the gate accepts any piece that was emitted for the pole and
   belongs to its shaft or head model. The stock pairing sometimes moves a
   spare segment onto another pole's column; that piece is removed with the
   rest of the pole.
2. The height was rounded to whole model-0 texels: 4 output px steps at 4×
   on a near pole. The head is now a separate layer, painted over the shaft
   with area sampling at a fractional offset.
3. `height_scale` was not interpolated between the two pictures at 60 fps.
   It is now.

After the fix, Las Vegas at 60 fps has 0 pole position fallbacks (was 255
of ~2,900 frames), and each pole's drawn height grows steadily, never
shrinking. Ground-line steps of one native pixel remain. They are shared by
every prop (the horizon follows the track's relief).

Evidence (4×, 16:9, `--actors`):

| Run | Promoted poles | Position/palette/priority/SAT/row errors |
|---|---|---|
| Canada (`$BD`) | levels 0, 3, 6 | all 0 (477/477 SAT pieces) |
| Britain, Loch Ness (`$83`) | 21 (levels 3–7) | all 0; drive exit 0 |
| Las Vegas (`$83`, `$84`) | 39 + 20 | all 0 |
| Las Vegas, 60 fps | 55 + 44 (levels 1–10) | all 0, manifests empty |
| After the smoothness fix: Canada, Britain, Las Vegas at 30 and 60 fps | `$BD` 12/13, `$83` 21–33, `$84` 2–6; 0 pole fallbacks | all 0 |

The only failing gate on Canada/Las Vegas is "outside actor boxes"; a
Canada baseline with `TG2_ACTOR_POLES=0` fails it on all 10 pictures too
(sky gradients on in this Mac's `build/settings.ini`, see task 44).
`tools/regression.py --uncapped` passes unchanged (1×).

Owner check: accepted on Las Vegas after the smoothness fix. Widths follow the approved continuous
size, so a near pole is drawn at its projected width (thinner than the
frozen native level-0 art), as for every other promoted actor.

## Related fix found in the owner's test: start/finish banner (2026-12-08)

The red start/finish banner (`$8A`) crossed the whole widescreen picture
when it was near, past its poles. Fixed in `25f142c`; see
[WIDESCREEN.md](../WIDESCREEN.md), plane A. The owner accepted it ("Sim,
normal agora"). The banner is plane-A raster art, not a sprite, so it is not
an N× actor.

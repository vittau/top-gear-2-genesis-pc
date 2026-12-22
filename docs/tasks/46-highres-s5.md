# Task 46: high-resolution HUD, effects and tunnels (S5)

**Status: done, owner-accepted on 2026-12-22**; merged to `main`, not released. Implemented directly by
Opus, without workers.

## Owner rules

- Only the HUD, the effects and the tunnels change. **Car sprites stay as they
  are.**
- No smoothing filters: no "painted", 2xSaI or hq2x look. The HUD is redrawn as
  real vectors so it stays sharp.
- Avoid new raster art; none is used.
- Off/1x output stays byte-identical. 2P stays native.

## Result

Design and code pointers: [HIGHRES.md §16](../HIGHRES.md). The owner
accepted the look and asked for one fix, the spikes on glyph outlines (done).

| Check | Result |
|---|---|
| Stock regression, Off and On at 1× (`tools/regression.py --uncapped`) | All picture and audio hashes match; manifests empty |
| Two-player, 1× against 4× (`check_highres.py split --scale 4`) | 7,901 frames identical |
| Every HUD state and all 64 maps (`tools/test_hud_vectors.py`) | 386 of 386 drawn as vectors |
| 14 real races (`tools/hud_vector_probe.py`) | No HUD piece left native; manifests empty |
| CPU at 4×, 16:9, 60 fps (development Mac) | Rain and snow add 0.6–1.1 ms per frame; dry races show no measurable cost |

Not verified: tunnels were checked on Auckland only, and the new drawing has not
run on a real Steam Deck.

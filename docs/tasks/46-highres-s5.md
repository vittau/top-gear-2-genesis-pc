# Task 46: high-resolution HUD, effects and tunnels (S5)

**Status: in progress** (owner request, 2026-12-22). Implemented directly by
Opus, without workers.

## Owner rules

- Only the HUD, the effects and the tunnels change. **Car sprites stay as they
  are.**
- No smoothing filters: no "painted", 2xSaI or hq2x look. The HUD is redrawn as
  real vectors so it stays sharp.
- Avoid new raster art; none is used.
- Off/1x output stays byte-identical. 2P stays native.

# HUD image blending

Ordinary image quads retain the texture record's blend byte. Byte 2 selects
additive RGB; other values retain the existing alpha pipeline. Glyphs, road
compositing and generated map textures keep their existing paths.

The RGB equation is a project choice: `dst + texel.rgb * tint.rgb * coverage`,
clamped to the target range, where `coverage = texel.a * tint.a`. Destination
alpha stays unchanged. The metadata census below establishes values and names,
not an original rendering equation. No special destination-alpha mask pass is
implemented.

## Independent pack census

`make hud-blend-census DATA=/path/to/install` reads six uncompressed catalogs.
It prints counts and stored names without extracting pixels or writing assets.
Missing packs are skipped; with none present it reports SKIP. Names are the
stored, sometimes truncated labels, rather than reconstructed full aliases.

The supplied installation yielded:

| Pack | Byte 0 | Byte 1 | Byte 2 | Byte 3 | Byte 6 |
| --- | ---: | ---: | ---: | ---: | ---: |
| InGameFreeRoam.bun | 0 | 38 | 4 | 0 | 1 |
| InGameCommon.bun | 17 | 68 | 27 | 1 | 0 |
| InGameRace.bun | 0 | 38 | 4 | 0 | 1 |
| InGameDrag.bun | 0 | 21 | 25 | 0 | 0 |
| InGameDrift.bun | 0 | 38 | 4 | 0 | 1 |
| HUD_CustomTextures_ALL.bin | 0 | 99 | 0 | 0 | 0 |
| Total | 17 | 302 | 64 | 1 | 3 |

The 64 byte-2 records have 56 distinct stored names. Joining the authored package
resource hashes to these catalogs with the existing package reader identifies
the affected ordinary HUD art: the drift turbo red band
(3RDPERSON_TURBORED_1), DRAG_HEAT_FILL, DRAG_NOS_FILL and
DRAG_TURBO_RED_LINE_1/2. TACH_NOS_ALPHA also changes when the existing inferred
NOS arc is enabled. Availability still depends on the existing visibility rules.

Other byte-2 records include masks, world effects, GETAWAY_DISTANCE_BAR and
SS artwork. Their presence does not enable new HUD widgets or effects. SHIFTUP
and the redline families are byte 2 too, but the current package aliases do not
resolve to those records. This change does not repair aliases.
The separate compressed custom skin packs are outside this census.

`make hud-blend-test` uses made-up P8 data through texture lookup and the real
HUD draw. It checks tinted partial coverage, zero/full texture alpha, saturated
RGB, preserved destination alpha, other blend bytes and restored caller state.

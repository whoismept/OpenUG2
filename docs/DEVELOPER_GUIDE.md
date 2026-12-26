# OpenUG2 developer and agent guide

This is the working technical map for humans and coding agents joining OpenUG2.
It explains how the current engine fits together, where format facts live, and
which invariants must survive a change. Read [FORMATS.md](FORMATS.md) alongside
this guide: this file describes the engine; FORMATS describes the retail data.

OpenUG2 is an early clean-room reimplementation. It is not yet a complete
Underground 2 replacement, and a successful screenshot is not proof that a
parser, map or race path is correct.

## Start on the active branch

`development` is the working baseline for humans and coding agents. `main`
receives reviewed integrations and may lag behind active fixes. Read
[CONTRIBUTING.md](../CONTRIBUTING.md), fetch the current remote state and verify
the branch/commit before reproducing an issue or proposing a change. Base
contribution branches and pull requests on `development`; preserve local work
when switching or updating. Use `make debug` for interactive diagnostics.

## 1. Clean-room boundary

Allowed:

- independently describe byte layouts needed for interoperability;
- inspect legally owned retail data locally;
- write original parsers, tests, synthetic fixtures and aggregate measurements;
- cite public reverse-engineering documentation as research.

Never commit or paste:

- EA assets, archives, textures, meshes, audio or table dumps;
- the retail executable;
- disassembly/decompiler output or copied game code;
- screenshots that expose material the project is not permitted to redistribute.

Repository documentation uses synthetic structures and aggregate evidence only.
A local diagnostic may name an asset to attribute a bug, but do not turn a
retail-data transcript into a committed fixture.

## 2. Current product boundary

The supported reference is one source region at a time:

- `STREAML4RA`: closed-circuit and city/hill reference;
- `STREAML4RB`: airport/drag and sprint reference.

`--track ALL` is a research mode. STREAM bundles are overlapping route/event
supersets; unioning them creates incompatible authored layers in the same world
coordinates. Do not use ALL to prove placement, contact or gameplay.

The production render tier is `ordinary`. `--tier full` is experimental
vista research and can show opaque panorama sheets as hard-edged bands.

## 3. Recommended read order

For a new human or LLM developer:

1. `README.md` — supported paths, gaps, controls and contribution rules.
2. `docs/PROJECT_STATE.md`, when present locally — short live milestone index;
   it is intentionally gitignored and may not exist in a fresh clone.
3. This guide — subsystem boundaries and invariants.
4. `docs/GRAPHIFY_FINDINGS.md` — current architecture map and measurement
   roadmap; treat inferred edges as hypotheses.
5. `docs/FRONTEND_ASSETS.md` — when working on the retail menu/frontend asset
   graph; it records measured data-root evidence without copying retail bytes.
6. `docs/FORMATS.md` — only the format family relevant to the task.
7. The public header for the subsystem.
8. The smallest set of implementation functions named by the header/docs.

Do not begin by reading all of `main.c`. Find the call site, then
follow ownership into `world.c`, `physics.c`, `render.c`, `audio.c` or
`nfsu2.h`.

## 4. Source ownership

| file | owns | must not become |
|---|---|---|
| `src/main.c` | SDL/GL setup, orchestration, input, state transitions, camera glue, diagnostics | a second parser or physics engine |
| `src/camera.c/.h` | gameplay camera maths: views, per-car GLOBALB record, smoothers, shake, projection ([CAMERA.md](CAMERA.md)) | GL, SDL or world-query code |
| `src/nfsu2.h` | clean-room asset parsing, codecs, scene/path types, car profile extraction | renderer or world-state owner |
| `src/world.c/.h` | region lifetime, scene assembly, dedup, textures, nav/events, ground/contact queries | UI or car integrator |
| `src/render.c/.h` | GPU upload, batching, shader programs, matrices, PNG/font helpers | asset-format authority |
| `src/physics.c/.h` | pure horizontal arcade dynamics, sprung ride, mesh wall response, car contact | world query or GL code |
| `src/ai.c/.h` | circuit load and current kinematic opponents | player physics |
| `src/resource.c/.h` | read-only mapping and directory discovery | format parser |
| `src/audio.c/.h` | audio decode/playback and synthesis | vehicle powertrain authority |
| `src/debug.c/.h` | optional ImGui developer interface | production HUD/front end |
| `src/attrib.h` | conservative generic AttribSys diagnostics | proof of per-car fixed-offset fields |

Headers carry the contracts. Long historical comments are evidence notes, but
the executable control flow and current tests are authoritative when a stale
comment conflicts with them.

## 5. Startup and asset-to-frame flow

```text
data root
  ├─ resource discovery
  │    res_list_tracks / res_list_cars / res_list_circuits
  ├─ world_load
  │    ├─ map STREAM region bytes
  │    ├─ decode authored 0x135003 light sources into World.lights
  │    ├─ open regional/shared TPK indices
  │    ├─ n2_walk_meshes
  │    │    chunk object -> transform -> material ranges -> N2Mesh
  │    ├─ route vista objects into World.vista
  │    ├─ world_dedup
  │    ├─ terrain road-bias, XY bounds and ground grid
  │    └─ events -> nav -> welded CSR graph -> districts
  ├─ car load
  │    GEOMETRY.BIN + TEXTURES.BIN + GLOBALB wheel anchor
  ├─ GL context
  │    world_bind_textures -> upload_world_batches / category batches
  └─ fixed game loop
       input -> horizontal physics -> collisions -> wheel support -> ride
       -> race state -> camera -> render passes -> optional diagnostics
```

### Default instance-driven district flow

Normal free roam uses the instance-world path. With no track argument the
engine opens `STREAML4RA`; selecting any single `--track STREAM...` keeps the
same path. `--world2` remains a backward-compatible alias for old scripts and
`--track ALL` remains a separate legacy research union, never a playable map.

Without a developer `--spawn` override, `main` intersects companion region
polygons with section ids actually present in the selected STREAM bundle,
chooses a deterministic authored focus, builds the resident, then selects the
nearest ROAD triangle whose full car footprint has support, collision clearance
and headroom. This removes the old hard-coded L4RA `--spawn start` requirement.

For this path, `main` resolves the authored focus before `world_load_ex`.
`world_instance_build` reads companion district polygons, selects the smallest
containing home district and nearby district ids, then chooses one bundle that
has the home section. It builds a local prototype library from that bundle,
places in-range non-ground instances with their instance matrices, and emits
the one-time ROAD/TERRAIN fallback prototypes before the normal world pipeline:

The fixed-neighborhood diagnostic uses a 1000 m placement radius. At the
airport reference it emits 13,797 post-dedup meshes (2,149 eligible
placements), versus 12,017 at the former 700 m radius. Loading the whole bundle
at 7000 m emits 96,841 post-dedup meshes, confirming that the complete STREAM
superset cannot be one resident scene. Production `--world2` free-roam now uses
the M144 moving-resident policy documented below.

Instance model identity is the authored key, not the display name. The section
walker carries the three keys from each type record into `WInstPlacement`;
`winst_library_resolve` tries the primary then the explicit available alternatives.
Keyed records never fall back to a similarly named object. The bounded object
name is used for diagnostics and scenery classification. Name-only compatibility
is restricted to records with no keys. Multiple resident copies of the SAME
key still use the first copy; district-specific copy selection and live streaming
are separate, unimplemented work.

```text
single-STREAM authored focus
  -> companion polygon selection
  -> one home-section STREAM bundle
  -> local prototype library + instance placements
  -> world_dedup -> terrain bias -> bounds/ground grid -> nav -> textures/batches
```

After the completed ground grid exists, the provisional pose is resolved from
an authored ROAD/TERRAIN triangle. Once the car dimensions and collision scene
are available, the final free-roam pose is refined by the same patch, wall and
headroom rules used by safe-spawn diagnostics.

Use the GL-free audit for deterministic assembly evidence:

```sh
./nfsu2 DATA_ROOT --track STREAML4RA --instance-audit
```

It reports selected bundle/home district, region and instance totals, placed
meshes, missing-model and rejected-placement counts, triangle and scene-class
totals, keyed/explicit-LOD/name-only resolution counts, finite-coordinate failures,
and the ROAD/TERRAIN support result; it
exits before SDL/OpenGL initialization. Run it twice and compare the outputs,
normalizing only machine-specific absolute paths or elapsed time if present.
For a fixed render check, add `--spawn X,Y --heading DEG`, replace the audit
switch with `--shot OUTPUT.png`, and change only the heading (for example
`-101`, `-11`, `79`, or `169`). In this explicit-pose `--shot` mode, `--heading`
is the fixed camera direction (and seeds the parked car yaw); the requested
supported spawn is preserved, with no legacy showcase selection, race-grid
placement, or capture autopilot. `--instance-audit` remains GL-free and has no
camera output. Keep generated logs and captures outside Git.

### Region bytes and texture lifetime

`WRegion.data` owns each loaded STREAM buffer. Mesh parsing stores copied CPU
geometry, but `N2Tpk` stores offsets into the original bytes. Therefore the
region buffers must stay alive through `world_bind_textures`. That function
decodes/uploads each distinct key and only then frees `WRegion.data`.

`LOC4DYNTEX.BIN` is the shared lookup after the region-local TPK. Some
single-region bundles also consult a measured master-neighbour TPK. The last
fallback is `GLOBAL/InGameCommon.bun`, resolved relative to the TRACKS directory.
All original per-region binding attempts finish before this last fallback;
a common copy cannot preempt a later region's successful lookup, nor cause
ordinary meshes to borrow from unrelated regions in diagnostic multi-region mode.
The common library supplies textures only; its keys are not added to prototype
or submesh material selection. All STREAM buffers survive binding; the common
bytes and TPK index are freed/reset at its end. A missing
record and a decoded-but-noise-rejected texture are different failures; keep
those counters separate. A measured example is common key `2e95ce7d`,
`SFX_LIGHT_BEAMB` (32x256, tagged DXT3): the positional hanging-light material
references it, but the current decode is high-frequency colour noise and is
rejected. Do not force that key into instance material selection until its data
layout/offset is decoded correctly; the existing regional fallback is safer.

### Scene ownership

`N2Scene` owns a growable array of `N2Mesh`. Every mesh owns:

- `verts`: five floats per vertex, `{x,y,z,u,v}`;
- optional world prelight `vcol`;
- `u16` triangle indices;
- category, texture key and source semantic/name metadata.

`n2_free_scene` currently frees vertices and indices but not `vcol`; it is
used primarily by car scenes where `vcol == NULL`. A caller freeing world
meshes must also release `vcol`. Extending the generic helper is desirable,
but do not assume it already owns that path.

`World.scene` is ordinary gameplay geometry. `World.vista` is a separate
background-only scene and must never enter ground, collision, spawn or nav.

## 6. World parser invariants

### Object traversal

`n2_walk_meshes` recursively visits `0x80134010` objects. For each object:

1. read bounded asset name and semantic category;
2. read the `0x134011` world transform;
3. redirect measured panorama/LOD impostors to `World.vista`;
4. collect paired `0x134B01` vertex and `0x134B03` index leaves;
5. validate the `0x134B02 -> 0x134012` material partition;
6. emit one transformed `N2Mesh` per valid material range, or use the
   conservative whole-object fallback;
7. attach the original source name/class to every emitted range.

The object-accounting invariant is:

```text
objects seen = ordinary objects emitted + vista objects + objects with no mesh
```

Do not “fix” placement in the renderer. Track positions are baked into CPU
vertices in `n2_add_pair`; world batches draw with an identity model transform.
If OBJ output is coherent but the screen is not, compare the exact emitted
`BatchedVertex` run against its source mesh before changing matrices.

### Material ranges

Never bind the last texture slot to a whole road merely because it looks
reasonable on one object. Validate start/count/mat-id records and emit each
range with its positional slot. Preserve the fallback for malformed records;
partial success must not silently omit triangles.

### Corrupt vertices

Isolated NaN/huge vertices are source defects inside valid objects. The repair
mask is per source vertex and remains live until:

- all referenced triangles are filtered;
- unused bad vertices are parked on a good point;
- mesh bounds are safe.

The repair is not permission to clamp arbitrary geometry. If all vertices or
triangles are bad, reject the mesh and report it.

### Duplicate and terrain policy

`world_dedup` runs before bounds, the ground grid and GPU upload. Bounds and
counts are only a cheap grouping prefix; identity also compares material
ownership plus the complete index, vertex/UV and prelight payload byte-for-byte.
This matters after material splitting because different ranges share the same
source vertex pool and can have equal counts without being duplicate faces. Do
not replace the exact comparison with an epsilon merge: nearby distinct
authored layers can be meaningful.

Terrain receives a small -0.05 m world-space bias after dedup so coplanar road
strips win the depth test and ground selector. This is current engine policy,
not a decoded file-format field.

## 7. Rendering

### Tracked GL state

`gl_state.{c,h}` records the state changed by renderer, HUD, frontend and
developer-overlay callers through the GL setters it wraps. Renderer helpers
query that CPU copy when saving/restoring state. `-DGLS_VERIFY` compares tracked
getters with the driver and aborts on a mismatch. Uniform readbacks and some
HUD/frontend queries remain in the GL reference. An experimental Vulkan
offscreen backend exists, without presentation or DebugUI. For Windows builds
and hardware validation, see [WINDOWS.md](WINDOWS.md). See [issue #14](https://github.com/whoismept/OpenUG2/issues/14).

### Batch construction

`upload_world_batches` excludes sky/glow, sorts ordinary meshes by spatial
cell, resolved GL texture and effective draw mode, splits runs before the
`u16` vertex ceiling, then
sorts the final batch list by texture. The post-sort batch index is not the
emission index. Diagnostics must replay the recorded emission run; re-deriving
membership after the final sort can attribute the wrong object.

Each uploaded `BatchedVertex` contains position, UV, generated normal and
source prelight colour. Normals are generated per source mesh so unrelated
objects are not smoothed together.

Sky and glow use `upload_cat_batches` and separate depth/blend behaviour.
Vista batches exist only for the experimental full tier.

### Authored sky

`SKYDOME` is not a camera-locked flat colour. It is a world-space shell with
an exact two-range material partition: an opaque dome and a DXT3 alpha cap.
Their source sunrise keys live in `LOC4DYNTEX.BIN`; `--sky` remaps only those
keys to the matching shipped `night` (default), `sunrise`, or `sunset` pair
before the normal texture-binding pass. Invalid profiles exit with status 2.

The sky pass uses the real camera view, a 30 km far plane and depth writes off.
It enables the narrow `uEmissiveTex` shader gate, draws the dome first and the
alpha-blended cap second, then restores blending, depth mask, fog density,
shader gates and the ordinary MVP. Exact `SKYDOME`/`SKY_` classification is an
invariant: broad substring matching moves buildings and factory skylights into
this special pass and is forbidden.

### Authored district lights

`world_load_ex` extracts enabled `0x135003` light records while each
`WRegion.data` buffer is still owned by the world. It appends exact-unique
records to dynamic `World.lights` storage before texture upload releases the
STREAM bytes. `main` frees that array at shutdown; scene meshes and texture
objects do not own it.

Light records have no mesh texture slot, so `world_bind_textures` explicitly
requests the shipped `SFX_FLARE_GLOWA` key through the same regional/LOC4/master
resolver as world materials. Do not add a second texture decoder or keep
region bytes alive after binding merely for lights.

### Unresolvable textures and the black light-shaft wedges

`XO_*SPOTLIGHT*` / `*BEAMYA*` submeshes (747 of them in L4RA) are the authored
light shafts. They name texture key `2e95ce7c` = `SFX_LIGHT_BEAMA`, a 32x256
DXT3 record in `GLOBAL/InGameCommon.bun` whose draw descriptor is
`(order,usage,blend,wz) = (7,2,2,0)` -- a late-order additive layer.

The record once decoded to colour static because `n2_tpk_open` read pixels three
bytes late. The base is now resolved; see "TPK pixel base" in `docs/FORMATS.md`.
Do not exempt a key from `n2_tex_noise` to hide a decode failure.

When a texture stays unresolved, a world batch with no bound texture whose
meshes did name one is **not drawn**. Untextured it falls back to flat grey,
which under night ambient is the solid dark slab that made every light shaft
look like a black wedge hanging off a building. Skipping it also drops their
fill cost -- these cones cover large screen areas (36 batches / 575 meshes at
the L4RA clock-tower reference pose, 5316 -> 5280 draws). Terrain still gets
its baked grass fallback, and a batch that never named a texture keeps the
existing flat-colour treatment.

Run `--tex-audit` to list `TEXFAIL ... DECODED-BUT-REJECTED-AS-NOISE` with the
owning mesh whenever a surface goes missing or renders wrong.

`r_in` (10 m on every shipped L4RA record) and `r_out` (30 m) are the light's
**influence radii, not a sprite size**. Sizing the billboard from `r_in`
directly put a 10 m quad at the lamp's own position, where it intersected the
lamp post, the ground and nearby walls: the depth test then cut the additive
quad along those intersections and left hard-edged bright slabs and wedges
scattered through the night city. The sprite is therefore sized for a
near-constant *screen* footprint (`d * 0.07`, clamped to `r_in * 0.35` and a
0.45 m floor), nudged toward the camera by 0.9 of its size so a lamp cannot
clip its own flare, and faded out over the last quarter of the view range
instead of popping. Occlusion behind buildings still comes from the ordinary
depth test. `Lighting & Environment -> District lights` scales both size and
brightness at runtime; neither knob changes which sources are selected.

At night, sources within 200 m (the distance at which the original drops lamp
flares, per the [research notes](LIGHTING_RESEARCH.md); `flare range` in the
developer menu) and inside the fog-derived view distance draw as
camera-facing quads in `render_district_lights`. This late additive pass enables
depth testing, turns depth writes off, consumes texture alpha through
`uEmissiveTex`, and restores the incoming uniforms, texture, blend factors and
blend/depth enable/write state. Like other mesh draws, it sets vertex attributes
and buffers; the caller binds the main program on texture unit zero. Additive
emission fades toward zero, not fog RGB, so distant black sprite edges do not
add colored rectangles. `make light-state-test` verifies this on a real SDL/GL
context with synthetic textures, including an occluded light and deliberately
different incoming state; it requires no retail assets. Daylight
draws zero authored light quads. Before the 200 m range, fixed M136 reference
poses drew 197 of 2,228 L4RA sources and 64 of 193 L4RB sources; the counts are
lower now and have not been re-measured.

### Next lighting-fidelity milestone

The current lighting pass is intentionally small and several visible effects
are still approximations. Investigate them in this order, using fixed-pose
captures and source attribution rather than global brightness or draw-distance
changes:

1. **Headlight placement and road lighting.** Low/high beams use indexed lamp
   geometry, preferring the outer lens bounds, and follow the full body pose.
   Missing lamps do not create fallback sources. Per-lamp shadow maps let opaque
   and cutout world geometry block the beams. Compare several installed lamp
   styles; opponent-car lighting and shadows remain unimplemented.
2. **District and fixture lights.** Separate authored `0x135003` point-light
   records from ordinary mesh fixtures and emissive/glow materials. The
   current `SFX_FLARE_GLOWA` camera-facing quad can read as a flat texture;
   record source position, radius, colour, occlusion and material before
   deciding whether a sprite, mesh, or beam representation is correct.
3. **Road-closure and directional lights.** Audit the event-specific barrier
   groups (for example `BARRIERS_<id>` and `PLAYER_BARRIERS_*`) together with
   candidate light materials such as `SFX_LIGHT_BEAMB`. Prove whether missing
   lights come from group filtering, unresolved texture/material binding,
   render-pass classification, or an absent placement record. The material is
   a candidate only; its directional role is not yet established.
4. **Neon ground response.** Keep world glow meshes separate from the car's
   procedural underglow. The current underglow is an additive coloured pool;
   validate its footprint against the road surface normal, material and
   distance so the light is visibly grounded without hiding geometry or
   globally increasing emissive intensity.
5. **Wet/rainy asphalt.** First identify the road material inputs and the
   weather/state signal. Then add a measured wetness path for specular,
   clear-coat/reflection and rain-surface response while retaining the current
   dry default. Do not add a global reflective shader effect until a shipped
   texture/material or runtime state supports it.

Acceptance is a same-pose day/night and dry/wet capture set, with no
regression in `light-state-test`, ordinary-tier visibility, or existing
vehicle/world material tests. Lighting work must not bundle collision or
texture-decoder changes without their own evidence.

### Visibility tiers

- `baseline`: historical fixed 700 m gate, diagnostic only;
- `ordinary`: production default, view distance derived from fog, no vista;
- `full`: ordinary scene plus experimental authored panorama/LOD pass.

Ordinary does not build or draw vista batches. The current common
`world_bind_textures` pass can still decode/upload a vista key into the shared
key map before the later tier gate; treating that avoidable load-time work as
absent would be inaccurate. A change to full must be verified separately and
must not alter ordinary same-pose output unless that is the explicit task.

### Next map-visibility milestone: northern mountain roads

The northern mountain-road area is a reported gameplay/render gap: the route
network can lead into the area while the corresponding road geometry is not
visible. Treat this as an attribution problem, not a request to increase the
global draw distance. The investigation order is:

1. Pick one reproducible northern route pose and capture the same pose with
   `--tier baseline`, `ordinary` and `full`.
2. Compare route nodes from `TRACKS/ROUTES<REGION>/Paths*.bin` (`0x34148`)
   with ROAD/TERRAIN meshes emitted by the selected `STREAM*.BUN` resident.
3. Record selected district, bundle, resident generation, placement/model key
   and source object for every route segment with no visible road.
4. Classify the gap as missing resident coverage, wrong STREAM bundle/section,
   vista-only routing, ordinary-tier culling, scenery-group filtering,
   prototype/LOD resolution, or a material/transform/render failure.
5. Fix the owning stage and rerun the same-pose comparison; keep `ALL`, an
   oversized resident radius and `--tier full` out of the acceptance test.

The current policy is deliberately finite (`resident=1400 m`, `draw=933 m`)
and STREAM bundles are overlapping route/event working sets, not adjacent map
tiles. A mountain-road fix must prove which authored source is missing before
changing residency or visibility limits. Acceptance requires continuous ROAD
support and visible road geometry across the chosen route, with no change to
unrelated L4RA/L4RB reference poses.

### Alpha

`N2Tex.alpha == NULL` means fully opaque. P8, DXT1 and DXT3 world decoders
retain meaningful alpha; an all-255 plane is freed. Do not invent black
chromakey transparency. DXT1 transparency exists only in its three-colour mode.

### Draw modes (M135)

Authored records carry a draw-mode byte pair (`usage`/`blend`, see
`docs/FORMATS.md`); `n2_tex_mode` maps them to
`N2_DRAW_{OPAQUE,CUTOUT,BLEND,ADD}`. The mode is per-texture, resolved once in
`world_bind_textures` (optional trailing `modes` output array) and threaded
per-mesh into `upload_world_batches`/`upload_cat_batches` (optional trailing
`mtexmode` array), landing on `N2Batch.drawmode`. Callers that don't care
(sky/glow/vista/diagnostic-marker batches) pass `NULL` and get
`N2_DRAW_OPAQUE`, unchanged from before this field existed.

Texture mode is not sufficient evidence that an entire object owns that mode.
`n2_world_draw_mode` permits authored cutout/blend/additive only for an exact
`0x134B02 -> 0x134012` range or a true single-slot object. A malformed
multi-slot fallback is forced opaque, and batch construction keeps that opaque
fallback separate from exact ranges even when both resolve to the same GL
texture and effective draw mode.

The main world draw loop in `main.c` dispatches on `drawmode`:

- `OPAQUE`/`CUTOUT` share the ordinary pass (depth test+write on, no
  blending); `CUTOUT` additionally sets the shader's `uAlphaTest` uniform to
  1.0 for the duration of its run of batches, enabling a fragment-shader
  `discard` below 0.5 alpha. Toggled per-batch like the existing `lasttex`
  bind cache, reset to 0.0 after the loop.
- `BLEND`/`ADD` batches are collected into two separate arrays (`defblend`,
  `defadd`, grown to `nbatch` -- never silently capped) instead of being
  drawn inline, then drawn in one pass right after: depth write off (so
  they don't occlude what's behind or each other), depth test still on (so
  real opaque geometry still occludes them correctly). `defblend` is sorted
  back-to-front by `n2_sort_back_to_front` (GL-free, unit-tested in
  `tools/car_material_test.c`) on squared bbox-centre-to-camera distance,
  with a deterministic smaller-index tie-break; `defadd` draws after, in its
  original stable texture-sorted order (additive-over-additive order only
  affects rounding in an associative sum, not correctness, so it needs no
  per-frame sort). `glBlendFunc` is set per-batch (`GL_SRC_ALPHA,
  GL_ONE_MINUS_SRC_ALPHA` for `BLEND`, `GL_SRC_ALPHA, GL_ONE` for `ADD`).
  This mirrors the existing car-glass and vista translucent-pass shape
  elsewhere in the file.
- Authored alpha (M135-R): the shader's `uTextureAlpha` uniform, enabled for
  the whole deferred blend/add bracket, multiplies the sampled texture's own
  alpha into the fragment's output alpha (`t.a*uAlpha` instead of the flat
  `uAlpha` every other pass uses) -- otherwise a cutout-shaped blend/additive
  sheet (e.g. a lit-window texture with transparent gaps between windows)
  would draw fully opaque/full-strength through those gaps, since `uAlpha`
  alone carries no per-texel information. Disabled (0.0) everywhere else,
  including `CUTOUT`, cars, and every HUD/debug `uUnlit` pass.

Texture alpha is never gated on `uVColor`: per-vertex prelight strength and
authored texture transparency are independent and must not be conflated.

### Texture format dispatch (M135-R)

`n2_tpk_decode` selects P8/DXT1/DXT3 from the record's own `+0x3e` format
tag (`N2_TEXFMT_P8=0x08`, `_DXT1=0x22`, `_DXT3=0x24`), not the old
`Size`-vs-`w*h` heuristic -- independently verified against 2309 real
records across three files with zero contradictions (see `docs/FORMATS.md`).
`PaletteSize` is still cross-checked as a corruption guard (P8 requires a
real palette; DXT1/DXT3 require none); a tag that doesn't match any proven
format, or contradicts `PaletteSize`, is rejected outright rather than
falling back to a guess. `N2_TEXFMT_DXT5`/`_BGRA8` are named for
completeness (an external reference claims those byte values) but never
seen on real world data -- those belong to the car `TEXTURES.BIN`
offset-slot path (`n2_load_car_tex_by_key`), which has its own,
separately-proven compression byte and is not affected by this change.

### LOC4 fallback and draw modes (M135-R census)

`world_bind_textures` first tries the region's own
TPK, then `w->loc4` (`LOC4DYNTEX.BIN`, decoded through
`n2_load_car_tex_by_key`, the CAR texture-library reader) as a shared
fallback, then the master TPK. M138 retries still-unbound requests against
`GLOBAL/InGameCommon.bun` only after every original region attempt. Only
`n2_tpk_decode` reads the `order`/
`usage`/`blend`/`wz` draw-mode bytes; a key resolved through the LOC4
fallback keeps them at their zero default (`N2_DRAW_OPAQUE`), same as every
world texture had before the field existed. The original M135-R census resolved
ordinary world-material traffic directly from its regional TPK; this is not a
guarantee for objects restored later. M138's restored `421X_STARTFINGRAPHIC`
needs common `STARTLINE` (`96d35495`), a 64x64 DXT3 BLEND record whose decoded
alpha ranges from 153 to 204. M136
proved one intentional exception: the `SKYDOME` dome/cap pairs live in LOC4.
They bypass ordinary draw-mode dispatch and use the dedicated authored-sky
path, so the cap's decoded alpha is retained without inventing LOC4 header
metadata. Extend LOC4 draw-mode decoding only if a future ordinary world
texture is proven to require it.

`make world-texture-test` runs synthetic files through the real world loader,
decoder and hidden OpenGL upload. It checks common fallback for meshes, vistas
and lights, RGBA/mode preservation, duplicate requests, region/master precedence,
later-region precedence, unavailable keys and common-buffer cleanup. No retail
assets are required. `--tex-audit` reports `TEXSOURCE` for common-library hits.
Texture resolution is not event visibility: a restored start/finish graphic's
presence in free roam still needs an independently proven activation rule.

## 8. Car loading and presentation

See [Vehicle rendering status and audit notes](VEHICLE_RENDERING.md) for the
consolidated wheel fixes, capture operations, evidence coverage and unresolved
exhaust attachment.

The car path is:

```text
GEOMETRY.BIN
  -> n2_walk_car
  -> material-range split when a resolved texture key differs, OR a proven
     material class differs (0x134B02 matid -> 0x134013 hash, e.g.
     WINDSHIELD -> N2_CAR_GLASS, CARSKIN -> N2_CAR_BODY)
  -> n2_car_apply_config (KIT/STYLE override)
  -> n2_car_dedupe_lod (complete-tier selection, see below)
  -> n2_car_profile (body/tyre measurements)

TEXTURES.BIN
  -> offset-slot lookup
  -> JDLZ or HUFF decode
  -> embedded header validates key/dimensions/format
  -> DXT/BGRA decode and GPU upload

GLOBALB.BUN
  -> unique CARS\\<NAME>\\GEOMETRY.BIN anchor
  -> exact axle X and track Y fields
  -> conservative geometry fallback if absent/implausible
```

Vehicle presentation notes (M167): the car texture index is sized for the full
retail slot table (not just the first 64 entries), so late wheel/brake textures
are not silently dropped. The default `NFSU`/`STYLE01` wheel keeps the car's
authored stock mesh and diffuse; selecting another rim brand/style takes the
separate `CARS/WHEELS` library path, so the debug `W` control now has a visible
effect. Window panes are rendered two-sided with a lower Fresnel-driven alpha,
and the measured `0x010cb64a` inner-cabin material stays matte/dark instead of
being treated as painted bodywork. `K` cycles the KITnn variants actually found
in the selected GEOMETRY.BIN, rather than stopping at KIT02.

The fleet census also found a retail naming edge case: IMPREZAWRX and
LANCEREVO8 store the 28-byte `FRONT_WHEEL` part name as `FRONT_WHEE`. The car
classifier accepts that truncated token, so their authored wheels remain TIRE
meshes instead of being painted as BODY.

The retail car archives do not contain a chosen showroom paint colour; the
default silver and the debug paint override are therefore presentation choices,
not recovered Underground 2 career state. Standalone spoiler libraries
(`CARS/SPOILER*`) and their car-specific placement are still separate work.

`KIT00` remains the base car. Higher kit/style records override only matching
families. Roof, body, badge and light appearance must come from the same
material rules; never hard-code roof colour by part name.

### Material routing (`0x134B02.matid -> 0x134013`)

A `0x134B02` submesh record carries two positional indices, not one:
`mat` (`+0x1c`) into the object's `0x134012` texture-slot list (unchanged,
existing), and `matid` (`+0x20`) into a SEPARATE `0x134013` material-hash
list (`n2_mesh_matslots`). These answer different questions: `mat` says
which texture a range binds; `matid` says what CLASS of material it is,
independent of texture. A car object can (and does) put body paint and
window glass on the *same* texture slot while giving them different
`matid` values — `n2_walk_car`'s old texture-only split could never see
that difference and drew the whole thing as one opaque panel.

`n2_mat_class` maps WINDSHIELD to GLASS, CARSKIN to BODY and the measured
inner-surface material to INTERIOR. Other hashes inherit the object category.
Separately, `N2Mesh.car_material` retains the trusted source hash through
`GpuMesh`. Stock wheel objects and objects containing RUBBER also split on
material identity, preserving metal/rubber boundaries even when their texture
and category agree. Unsplit mixed or invalid data has material identity zero.
The wheel draw permits tint only on MAGSILVER/MAGCHROME; RUBBER, DULLPLASTIC
and backing ranges suppress metallic lighting. This does not change the body
material shader or claim to reproduce retail material parameters.

Before trusting a matid-driven (or texture-driven) split at all,
`n2_car_submesh_partition_ok` requires the `0x134B02` ranges to start at
index 0, chain contiguously with no gap or overlap, and end exactly at the
decoded index buffer's own end. Any violation keeps the old whole-object
path — a malformed partition can shrink coverage but must never grow or
duplicate it.

### Complete-tier LOD selection

Splitting a car object by material means two LOD tiers of the same part no
longer necessarily contain the same slices — a lower tier can lack a glass
slice entirely. `n2_car_dedupe_lod` therefore competes whole TIERS, not
individual meshes: every slice `n2_walk_car` emits from one `0x80134010`
occurrence carries the same `tierid` (a plain incrementing counter, reset
implicitly per car load, distinct from `namekey` which groups a part
ACROSS tiers). Tiers sharing a `namekey` and whose UNION bounding boxes
overlap compete as one family; the tier with the larger SUMMED `nidx`
(triangle index count) across all its slices wins, and every slice of
every other tier in that group is dropped. Do not score by summed
`nverts` — `n2_add_pair` duplicates the whole source vertex array per
split slice, so a heavily-split tier would win merely for having more
slices, independent of how much triangle detail it contributes. Ties keep
the earlier-encountered tier, matching the pre-M135 tie-break exactly.

Stock wheel placement now follows the source part, not its material category.
`N2Mesh.car_mount` survives material splitting and LOD/config selection: even an
INTERIOR-material slice of `FRONT_WHEEL` belongs at the wheel hubs. The stock
draw consumes every slice of the selected `tierid`, preserving source indices
and texture slots. Startup and kit reload share `n2_car_prepare_wheels`;
the stock path no longer deletes triangles by edge length. MIATA previously
drew only 120 of its wheel's 497 triangles at each hub, while a 16-triangle
wheel slice and both brake assemblies remained at the body origin.

`FRONT_BRAKE` / `REAR_BRAKE` assemblies now follow their respective axle's
hub travel and front steering, including on opponent cars. The caliper and
disc remain one non-spinning assembly; independent disc rotation is not yet
implemented. Stock coverage/attachments were checked across 29 player cars,
with left/right/underside captures for five. This does not establish complete
vehicle fidelity: opponent tyres remain procedural, and independent brake-disc
rotation is open. Stock exhaust attachment is covered below.

Brake discs also reference a shared texture outside the per-car pack. The car
parser now preserves exact texture keys on validated brake ranges, including
single-range parts, without changing unresolved-key handling for body/wheel
parts. Startup tries the car pack first, then the existing GLOBALB data for
brake mounts only. Shared textures enter the same GPU map used by kit reloads;
GLOBALB bytes and its temporary TPK index are released after upload. Brake
draws reuse `render_wheel_mesh` to honor authored cutout alpha and restore GL
state, eliminating the untextured dark disc and its opaque square corners.
No geometry, rotor sizing or hub transforms change. Validation covers all
29 stock cars' brake texture resolution, parser/sanitizer checks and mirrored
stock/library captures; evidence remains in `scratchpad/vehicle_brakes/`.

Player stock/library wheel draws no longer switch to a generic procedural
disc above 40 km/h. That switch discarded source geometry, alpha routing and
rubber material isolation, producing shiny filled wheels during motion.
The selected geometry now stays active at all speeds with the existing hub
rotation. The unused blur texture generator is removed; procedural geometry
remains only for opponents and missing player wheel geometry. Motion blur
needs a later solution that preserves the selected wheel. Controlled HUMMER
stock/NFSU02 speed sweeps and matched captures are reproducible under
`scratchpad/vehicle_wheel_motion/`.

Aftermarket rims now retain all material slices of the first selected source
`tierid`, through `n2_rim_select_tier`, and draw them at each hub. Different
size variants in the same STYLE remain alternatives, not stacked geometry.
The existing first-size choice and radius fitting are unchanged. An 80-style
library census confirmed one shared diffuse key within each selected tier;
the NFSU STYLE02 production draw changed from 120 to 433 triangles per hub in
the first coverage fix, and now retains all 435 source triangles. The geometric
edge-length filter is removed. Tier selection preserves source indices, UVs
and material slices.

The backing quad is now attributed: NFSU STYLE02 source triangles 433/434 use
material hash `0x010cb64a` and the transparent-corner region of its own wheel
atlas, not malformed index joins. MIATA and HUMMER stock wheels use the same
atlas layout. The car texture decoder now retains DXT1's one-bit alpha in the
CPU fallback and reads the embedded texture-info draw fields (relative to
BinKey: order `+0x2d`, usage `+0x31`, blend `+0x32`, writeZ `+0x33`). The
compressed GPU blocks remain unchanged. The existing body/vinyl decal policy
and LOC4 world fallback's opaque policy are explicitly preserved.

Source census: all 29 selected stock wheels are cutout; of 80 selected library
styles, 73 are cutout and seven are blended (ADVAN 01/02, AVUS 02, KONIG 07/08,
RACINGHART 06, ROTA 02). This is source-data validation, not a visual fleet
sign-off. Wheel draws now consume these modes through `render_wheel_mesh`:
cutout discards alpha below 0.5 with depth writes; blend uses texture alpha,
back-to-front indexed-range/hub ordering and no depth writes. The helper
restores the caller's texture/alpha/blend/depth state. Opaque opponents finish
before player glass and wheels. The existing body/vinyl/world policies are
unchanged; blended styles are not forced into binary cutout.

Alpha alone was insufficient: the first unfiltered aftermarket capture still
put a solid disc over the spokes. Unlike stock wheels, the library loader had
skipped the source-to-hub transform. Both paths now reuse
`n2_prepare_wheel_mesh` (`x=-x`, `y=width_midpoint-y`), once per fresh load,
before library radius fitting. NFSU STYLE02's backing moves from source
Y=+0.183822 to hub-local Y=-0.091438 m, behind the spokes on both mirrored
sides. An 80-style check preserves common slice pivots, indices, UVs and radius.
MIATA/HUMMER stock, NFSU02 cutout and ADVAN02 blend captures were inspected at
1920x1080, including opposite-side MIATA controls. Spokes remain visible with
all source triangles (ADVAN02: 457 -> 461 per hub). This does not establish
finished wheel materials: the later material-isolation fix protects tyre and
backing ranges, but ADVAN still has angular surfaces and sorting is not per-triangle or
whole-scene transparency ordering. Evidence: `scratchpad/vehicle_wheel_draw/`;
decoder fixtures and source metadata: `scratchpad/vehicle_materials/`.

`n2_load_car` now assembles stock exhaust slices after kit selection and LOD
deduplication, using object-owned rear-bumper sockets. `car_source` retains the
source object offset for every material slice. The shared attachment helper
converts source axes to the measured socket convention once per fresh load,
preserves UVs/materials, duplicates dual outlets and corrects reflected winding.
It prepares all copies before replacing geometry; unsupported or invalid
attachments keep the original source meshes. Startup and K kit reload use
the same loader. This is a source-measured convention, not recovered retail code.

Validation covers 84 configurations (28 cars, KIT00–02), parser fixtures and
ASan/UBSan. Wheel radii remain unchanged; one rear body bound extends about
1.1 mm. Four inspected 1080p views cover stock/kit reload, dual and angled
outlets. Further kits and aftermarket exhaust libraries are not verified.
Detailed source measurements, commands and captures remain local in
`scratchpad/vehicle_exhaust/ASSEMBLY.md`, superseding the earlier unresolved
orientation notes in that directory's historical report.

Wheel position and ride height remain separate concerns: axle/track data place
contact points, while the selected tyre radius/body profile determines
presentation. Spoilers and wheel libraries require separate asset loads.

### Next vehicle-presentation and modification milestone

The agreed shop-tab structure and vehicle-only reload contract are in
[Vehicle customization and in-place switching](VEHICLE_CUSTOMIZATION.md).
Car selection must preserve world/session resources; it is not a mesh-only
replacement that leaves the old car's profile or audio active.

The next vehicle pass is visual/asset attribution, not another physics
tuning pass. The current checklist is:

1. Finish tyre and rim rendering beyond the repaired stock slice path:
   wheel-library mesh selection, diffuse/material binding, high-speed transition
   and transform alignment must all be visible on every audited car.
2. Attribute the unexplained object rendered under the car centre to its exact
   source object, material slot, transform and category. Do not hide it with a
   global cull or renderer exception; fix the source classification or
   placement once proven.
3. Expose the proven asset families through the ImGui inspector as separate,
   reversible selections: bumpers, spoilers, rims, full body kits, headlights
   and roof/body stickers or vinyls. Headlight/taillight STYLE selections now
   feed emissive strength; `L` holds high beam and `J` flashes the headlights.

Each part must keep its authored mesh/material relationship, preserve the
stock fallback when an optional library is absent, and include one screenshot
or parser/runtime trace per car family before being called complete. The
existing `F6` rim and `K` kit controls are diagnostic entry points only; they
are not yet the final modification system.

## 9. Vehicle dynamics and contact

There are two coupled but distinct systems.

### Horizontal arcade model

Interactive play uses a 60 Hz accumulator, independently of rendering FPS.
Each frame executes zero or more shared player/AI/contact/race-timer ticks.
Catch-up is bounded to eight ticks; excess time from long stalls is discarded.
Fractional time remains for the next frame. Car/track/race preparation resets
that accumulator to avoid replaying loading time. Wheel spin, skid/smoke effects
and landing shake advance with simulation. The gameplay camera ([CAMERA.md](CAMERA.md))
steps its smoothers once per tick; the legacy chase spring (menu, orbit, `--shot-yaw`)
still eases by elapsed time.
Drag key presses survive zero-tick frames and are consumed once. Frame-driven
capture/audit modes keep one deterministic tick per output frame.
`make ground-motion-test` checks identical driving at 10/30/60/120/144/240 FPS.
Interactive rendering interpolates copies of the last two tick poses using the
remaining tick fraction. Player/AI bodies, wheel phases and suspension, lamps,
shadows and chase-camera targets share that displayed pose; gameplay stays on
the completed tick. Actual wheel travel preserves fast rotations across phase
wraps. Loads/grid moves and traffic births/respawns reset the history. Captures
and audits use the exact current tick. `make race-ai-test` checks smooth display
movement at mismatched rates, angle wraps and suspension/contact consistency.

`phys_car_step` runs at 60 Hz in metres per tick. It owns XY velocity,
heading, acceleration/braking, drag, speed-sensitive steering and lateral scrub.
`PhysSurface` multiplies road/terrain behaviour. `PhysVehicle` reads stock mass,
torque, steering response and four power/transmission levels from each car's
`GLOBALB.BUN` record; body and tyre measurements supply lateral grip and load
transfer. Stock engine samples are the pointwise sum of the two nine-sample
source arrays. Manual drag sampling uses the decoded gearbox and RPM limits;
the full retail drivetrain, brake packages and suspension upgrades are not
implemented. Torque units and the upgrade-selection graph remain provisional.

Audio's virtual gearbox is not a physics gearbox.

### Four-wheel sprung ride

The old player path assigned centre ground Z directly each frame. Current flow:

1. derive four wheel XY positions from heading, axles and half-tracks;
2. compute each wheel's current contact Z from `PhysRideState`;
3. call `world_wheel_support` with bounded reach up/down;
4. fill `PhysRideSupport`;
5. initialise once with `phys_ride_init`, then step at `1/60 s`;
6. render the body from sprung heave, pitch and roll.

A triangle covering XY is only a candidate. It is contact only inside the
wheel's reach window. A reachable rising ramp inside its actual triangle takes
priority over an overlapping lower floor. Flat layers, steep side faces and
extrapolated seams keep nearest-contact selection; a deck metres above the car
is never support. Reachable face gradients also permit the ride to follow an
authored incline beyond its generic tilt guard when at least two tyres carry
load. With no contacts, gravity integrates and
`air_frames` grows. Do not add a multi-metre “recovery” reach to hide a bad
spawn or layer transition.

The horizontal model uses metres/tick; the ride integrator uses metres/second.
Mixing those units creates violent launch or damping errors.

The ride damper uses wheel velocity relative to the selected face's height rate,
not absolute world-Z velocity. `phys_ride_support_vz` derives that rate from the
face normal, resolved XY velocity and accepted wheel rotation, converting to
metres/second. Positional wall pushes are not velocity; height differences across
unrelated faces/layers are not differenced into an impulse. Reach, spring tuning
and bump/droop limits are unchanged. `make ground-motion-test` also checks
continuous uphill/downhill contact, rotation/winding, rest and genuine free fall.

Before gathering support, `ground_motion_limit` (in `src/ground_motion.h`)
checks the XY move proposed by `phys_car_step`. `world_ground_sweep` finds
above-to-below crossings of actual ROAD/TERRAIN triangles by each wheel's
upper contact envelope. The move stops before a crossing; only velocity into
the face is removed. Z remains owned by the ride integrator, and overhead
layers are not recovery targets. The query uses the active ground grid without
a capped list of candidate meshes. Accepted yaw is reconstructed and rechecked
because wheel endpoints do not interpolate linearly through a turn.

Run `make ground-motion-test` for synthetic slope, overhead, winding, dense-grid
and turning regressions. This is sampled wheel-envelope protection, not full
rigid-body continuous collision detection. It does not cover subsequent wall
pushes, vertical/angular suspension integration, or restore missing support.
In particular, support loss can still leave the car at the ride tilt limit;
passing these tests is not evidence of retail handling or a playable lap.

### Collision

Original static wall data now comes from `0x80034130` packed polygons in
`TRACKS/STREAM<region>.BUN`, with a companion `0x3412f` group table. The default
is `WCOLLISION_BUN`; `--collision-source legacy` selects the saved
drawable/authored wall path. See [the packed format](FORMATS.md#packed-track-collision-0x80034130).
`src/ug2_track_collision.h` validates/owns decoded polygons;
`src/world_collision.h` selects named groups and emits wall-only meshes.
ROAD/TERRAIN ground support and local prop handling remain separate. Retail
material/activation semantics and loader-to-contact binding are incomplete;
the original spatial grid is not by itself proof of a runtime performance gain.

Building rectangles are broad phase only. `cw_mesh_feature` confirms a nearby
source-mesh face clipped to the car's vertical envelope, rejects combined wall
spans below `WALL_MIN_FACE_SPAN`, and returns the closest feature normal and
penetration. `collide_walls` pushes along that normal and removes only the
into-wall velocity component.
Clipping must happen **before** projecting the face into XY: overlapping Z
bounds alone allow a distant upper edge to cause a false ground-level contact.

The player uses `collide_body_walls`: an oriented capsule from the loaded body's
longitudinal bounds and half-width, with asymmetric model offsets retained.
The capsule axis is tested against the clipped face edges (including segment
intersections), rather than testing only a 1.3 m circle at the car centre.
This prevents the measured rear-axle excursion beyond the L4RB 4201 curb while
the centre is still outside it. `collide_walls` remains the zero-axis circle
wrapper; missing body measurements use its legacy fallback. Both share the
face-local resolution and preserve tangential velocity. Race-audit attribution
uses the returned production contacts, not a second circle-only query.

This is an inscribed rounded approximation, not full rectangular body/corner
coverage or swept rigid-body collision. It does not apply a yaw impulse, change
the suspension, or change the corridor/AI collision shapes. Sequential
contacts can still pin a vehicle against multiple faces; a supported wheel
mask is not proof of a playable route or an unobstructed chase camera.

`world_body_wall_push` handles near-vertical road/terrain walls and guardrails using
the same oriented body capsule and face-local velocity response. The 0.75 m
minimum face thickness rejects seams and sloping curbs. Tall retaining faces
also block when they overlap the body's actual height; the legacy rail census
ceiling does not apply to gameplay. `world_wall_clear_at` uses the same faces
for spawn probes; `world_wall_push` remains the legacy low-rail diagnostic.
These predicates retain separate ownership, so a threshold proven for one
is not automatically valid for another. Generated red race-corridor guides
have no physical collision; authored mesh barriers still use normal contacts.

### Next open-world collision investigation: overlapping instances

Some open-world contacts may come from authored meshes whose transformed
footprints overlap, from duplicate LOD/prototype copies, or from a placement
that is present in the scene but not visible in the render pass. Before
changing collision thresholds, audit each suspect contact against:

- collision mesh index and triangle;
- source type name and model key;
- `0x34103` placement row, translation, bounds and rotation/scale;
- scenery-group membership and resident generation;
- render visibility/material classification.

Classify the result as authored overlap, duplicate instance, wrong prototype/
LOD resolution, transform decode error or collision-only classification. The
fix must remove the incorrect source or classification; hiding all props or
loosening the wall predicate is not an acceptable workaround. Free-roam
static contacts and race-generated closure barriers must be logged separately.

Generated race-corridor closures are approximate 18 m visual guides inferred
from navigation links. Their dedicated collision/push has been removed: these
estimates must not create additional walls across a drivable race course.
Authored scenery barriers, walls and vehicle contacts remain physical. The
guides are drawn only for an event without its own `BARRIERS_<id>` group; every
shipped event has one, and the guides otherwise added an invented glowing fence,
for example across the 4311 drift stadium.

## 10. Racing, navigation and AI

### Original data and implementation boundaries

The [retail data map](FORMATS.md#retail-data-by-subsystem) distinguishes
vehicle identity, navigation, encounter handling and UI resources:

| Concern | Original source / current owner |
|---|---|
| Car presets and static career opponent associations | `GLOBAL/GLOBALB.BUN`: `0x30220` presets and `0x34a1d`/`0x34a11` career records; no production roster importer |
| Roaming rival selection | Exact table/pool unresolved; executable encounter labels are investigation leads |
| Free-roam route geometry and authored joins | Regional `RoutesFreeRoam.bin`, leaves `0x34121`/`0x34122`; bounded connectivity does not establish turn legality |
| Event route geometry and start grids | Regional `Paths<id>.bin`, `Routes<id>F/B.bin`, `TrackPosMarkersAll.bin` |
| Driving, density and off-screen policy | Current OpenUG2 decisions in `src/ai.c`; retail field bindings/scheduler untraced |

The career descriptor stride is 136 bytes, separate from the 272-byte Paths
catalog. Static name/preset/track associations do not certify an executed roster.
Do not treat all AI-named presets as roaming rivals, all connection records as
traffic emitters, or HUD script records as vehicle behavior. Keep unknown
flags opaque and validate road support, layer and body clearance when using
authored navigation links. See [career layouts](FORMATS.md#career-events-and-opponent-descriptors)
before adding an importer.

### Current navigation and racing flow

Content discovery maps `STREAM<stem>.BUN` to `ROUTES<stem>/`. Circuit lists
contain only closed `Paths*.bin` files from that region. When a region has no
circuits, its shipped sprint events can be selected instead.

`world_load_events` reads `0x3414c` before nav so each event's `0x34148`
node range can be tagged. `nav_build_adj` combines consecutive route edges and
5 m coincidence welds into CSR adjacency. `world_set_mode` masks roads outside
the active event corridor and derives visual closure guides at outgoing links.

`world_race_start` builds ordered gates from the event outline and loads
shipped grid slots. Start placement selects a supported grid from the correct
direction cluster; it must not project the car onto gate 0 when that XY has no
ground.

Live event opponents use `ai_race_step`: ordered source courses supply inputs
to shared vehicle dynamics, four-wheel support and world/body contacts. The
current conservative pace remains 50 km/h, reduced for turns, blocked corridor
previews and nearby vehicles. The legacy showcase `ai_step` remains separate.

When Paths and Routes distance ordering cannot produce a usable course,
`race_route_topology` reads checked segment ranges (`0x34149`) and node links
(`0x34148`) and reuses `world_route` between ordered event outline targets.
Grid preparation also retries this reader if the decoded course accepts no
supported starting slots; a usable existing grid keeps its course. The retry
requires a player-grid join and repeats normal support/body/contact checks.
Retail branch/direction activation is
not recovered; support, grid, gates and actual physics still decide feasibility.
`make race-ai-test` includes scrambled segment order, an unreachable distance
course with a usable linked grid, and corrupt/disconnected source checks.
`make race-events-check` builds the optional local-asset checker;
`./build/race_events_check /path/to/TRACKS --drive EVENT` checks the loaded scene
and neutral-car field completion, rather than equating parsing with racing.

`--ai-drive-audit PREFIX --track STREAML4RB --event 4201` runs an input-only
test driver through the normal player's steering response, physics, body/rail
collision and four-wheel ride. It reuses race-audit contact/source logging and
captures; it is **not** the `--shot` kinematic autopilot. Example from the repo:

```sh
./nfsu2 .. --car HUMMER --track STREAML4RB --event 4201 \
  --ai-drive-audit scratchpad/rb_ai --resident-realtime --frames 6000
```

The driver borrows the production XY path reader, rejects missing/non-finite,
closed or discontinuous chains (adjacent gaps over 120 m), and checks the actual
grid's proximity/direction before moving. It follows a fixed local polyline
with a short arc-length preview and a conservative 50 km/h test cap. It sends
only throttle/brake, steering and handbrake; it never corrects position, height,
heading, velocity or support. Resident activation does not replan the route.
`--resident-realtime` uses the normal background loader at paced 60 Hz; without
it, loading is synchronous for repeatable contact comparisons. `--frames` is
the race-frame budget (default 18000); startup/countdown are separate.

This first driver has no obstacle avoidance/reverse recovery and no decoded
traffic, segmented-route or elevation topology. It stops and reports failure
after five seconds without useful progress (including scraping below 3 km/h),
over 12 m cross-track error, prolonged loss of all support, or invalid state.
Timeout and interruption are not passes. `ROUTE_END` only means reaching/stopping
near the route endpoint; `race_finished` is the separate production gate result.
RB4201's current grid lies downstream of gate 0, so forward route coverage does
not establish race completion. Use `make ai-drive-test ai-drive-cli-test` for
the synthetic player-physics, validation and command-line checks.

### Next race-AI milestone: real opponents

After the open-world collision/source audit, extend the existing kinematic
opponent path into the production race loop. Start with the verified L4RA
circuit, then L4RB sprint events:

1. reuse authored grid slots, route nodes and ordered gates;
2. give each opponent a supported ground pose and bounded steering/throttle,
   without teleporting position or Z;
3. attribute opponent wall/rail/ground contacts separately from the player;
4. validate lap order, finish placement, recovery and deterministic replay.

The current `ai_step` remains a diagnostic baseline until these checks pass;
player physics and collision must not be weakened to match it.

### Route-selection direction arrow

The current ImGui map can draw a diagnostic GPS polyline, but it is not the
retail route-guidance arrow. The next route-guidance task must first separate
the data and presentation layers:

- **Route state:** ordered route nodes from `0x34148`, event outline/gates from
  `0x3414c`, and start/grid markers from `TrackPosMarkersAll.bin`.
- **Direction:** the tangent from the nearest valid route edge or next gate,
  transformed into camera/screen space; junction changes must select the next
  ordered edge rather than the nearest node alone.
- **Asset provenance:** search the in-game/global texture and HUD resources for
  the directional icon and its animation/colour states. The documented
  `U2_Menu_Arrow_White.tga` is a frontend selection arrow, not evidence of the
  race HUD arrow, so it must not be reused without a match.
- **Fallback behaviour:** if no retail arrow asset or state table is found,
  use a clearly marked geometric diagnostic arrow only; do not present it as
  recovered retail UI.

Acceptance requires the arrow to appear only after a route is selected, point
through the next gate/turn, update at junctions and resident swaps, remain
correct under camera rotation, and disappear when the route is cleared or the
player is off-route. Record the source resource, route-state input and a
same-route screenshot before integrating it into the eventual retail menu/HUD.

### Next in-game frontend milestone: driving and race HUD

The current prototype already uses live speed magnitude/truncation, optional
MPH presentation, bounded RPM telemetry and the skin-00 needle with fallback.
See [HUD_SPEED_READOUT.md](HUD_SPEED_READOUT.md), [HUD_TACHOMETER.md](HUD_TACHOMETER.md)
and [HUD_SPRITES.md](HUD_SPRITES.md). The contracts below describe remaining
integration and acceptance work, not a request to recreate those gauge helpers.

The retail menu/frontend and the in-game driving frontend are separate
surfaces. The next HUD pass must render from production gameplay state in both
free-roam/open-world driving and active races; the ImGui inspector remains a
debug tool and is not the final HUD. Keep state, layout and asset provenance
separate so a missing retail texture cannot silently change gameplay state.

Required state contracts:

1. **Driving gauges:** speed, engine RPM and gear must follow the same vehicle
   state used by physics. Any additional gauge (for example nitrous or damage)
   needs a measured source/state before it is exposed.
2. **Map and route:** open-world driving shows the player/map context and the
   selected route when one exists. Race mode shows the active course/gates and
   keeps the direction arrow tied to the ordered route state described above.
3. **Race position:** show grid/countdown state before the start, live position
   while the race is active, and the finish/result state after the final gate.
   Position must come from ordered race progress, not nearest-world distance.
4. **Money/economy:** show the career cash value in open-world/free-roam and
   the appropriate career/result screens; hide it while an active race HUD is
   displayed. Race entry fees, winnings and unlock/spend timing are gameplay
   rules that must be supplied or measured before wiring the economy.

Acceptance requires deterministic captures for open-world driving, pre-race
countdown, active race, finish/results and race exit. The captures must prove
that gauges remain tied to the vehicle, route/map state survives resident
swaps, race position changes with ordered progress, and money is absent during
the race but returns at the correct surrounding state. Do not use a permanent
HUD overlay, debug labels or a global money draw call as a substitute for these
state transitions.

## 11. Diagnostics and evidence

Prefer the narrowest diagnostic that observes the production path:

| question | useful diagnostic |
|---|---|
| object transform/ownership | `--transform-audit REGION` |
| source mesh vs uploaded batch | `--batch-audit REGION NAME` or `#N` |
| material range fallback | `--fallback-census`, `--mesh-material` |
| placement/render completeness | `--local-scene-audit`, same-pose screenshots |
| surface/layer selection | `--surface-stack`, `--cover-probe` |
| race start and progression | `--startline-audit`, `--grid-audit`, `--race-trace` |
| collision feature | `--wall-probe`, `--face-census`, rail census tools |
| legacy collision rects | `--face-census` (the only consumer left; world2 uses the resident's own arrays) |
| vinyl catalogue | `./build/vinyl_census DATAROOT CAR --all`, or `--vinyl list` |
| texture detail (anisotropy) | `--texture-detail N`, or the live slider in *Lighting & Environment* |
| texture rejection census | `--tex-audit` (one `TEXFAIL` line per discarded texture, with the owning mesh) |
| player HUD | `--hud` (dial/minimap/nav/status), `--hud-preview` (labelled sample values), `--hud-dest X,Y` (headless destination), `--hud-fit wide\|4:3` (widescreen fitment, default `wide`) |
| wrong picture on a mesh | `OPENUG2_SLOT_PROBE=<object name>` prints each submesh's texture slot and whether the bundle supplies it; `make texkey-probe && ./build/texkey_probe DATAROOT TRACK KEYHEX` then says what that key actually is (set `N2_PROBE_DIR` to dump the pixels) |
| panorama classification | `--vista-census` (add `0` to list every object, not just the giants), `--lod-census`, `tools/impostor_atlas_census.py` |

Audit code must not change production behaviour. If an audit needs an override,
gate it entirely inside the audit flag and prove the ordinary path is unchanged.
Do not select a conclusion from screenshots alone when a source mesh, triangle,
layer or batch can be attributed.

### Minimum verification

For every code change:

```sh
make
make debug
git diff --check
```

Also run the task-relevant deterministic self-test or headless reference:

- parser/material: object/face counts, partition equality, named target audit;
- renderer: same-pose before/after PNG plus ordinary-tier regression;
- physics/contact: `phys_selftest`, `collide_walls_selftest`, synthetic
  harness and L4RA/L4RB trace;
- scheduling: `make physics-clock-test` runs the core physics self-test and a
  synthetic input replay across fixed and irregular render cadences, invalid
  elapsed times and stall catch-up. It checks OpenUG2 contracts, not retail
  handling equivalence, and needs no game data, window or graphics context;
- race: supported start, ordered gate sequence and finish condition;
- portable code: `make gles` where the GLES2 development headers are available.

Boot currently calls the core physics, wall and ground self-tests. Zero warnings
is part of acceptance, not polish.

## 12. Evidence-driven change workflow

1. Reproduce on one named supported region/path.
2. Attribute the first wrong boundary: bytes → parser → scene → batch → shader,
   or input → horizontal physics → collision → support → ride.
3. State the hypothesis and the observation that would disprove it.
4. Add a read-only diagnostic or pure synthetic test.
5. Change the smallest owning function.
6. Verify the target and at least one unaffected reference path.
7. Update FORMATS for new byte facts and this guide for changed architecture.
8. Report result, evidence, files and the next smallest remaining limitation.

Do not bundle parser, renderer, physics and camera changes because they happen to
affect one screenshot. A fix belongs at the first boundary where data diverges.

## 13. Git and collaboration

- Base descriptive feature branches and pull requests on current `development`;
  never push directly to `main`. Reviewed integrations promote development work
  to `main`.
- Keep commits scoped and explain measured limitations honestly.
- Open a draft PR for review when collaborating through GitHub.
- Do not include “Codex” in branch, commit or PR names.
- Preserve unrelated local changes and untracked `scratchpad/` evidence.
- Never stage the local-only `CLAUDE.md`, `docs/PROJECT_STATE.md` or
  `docs/OPUS_TASK_TEMPLATE.md`; they are intentionally gitignored.

For an agent task, specify:

```text
Baseline: development branch and exact commit
Goal: one observable outcome
Read: exact guide/format section and owning functions
Evidence: baseline reproduction and named target
Scope: allowed files and explicit non-goals
Verify: deterministic tests and unaffected reference
Output: result / evidence / files / remaining limitation
```

Avoid role-play, praise, milestone-history dumps and broad “fix the map” prompts.
A capable coding model is most effective when the planner has already localized
the owning boundary and supplied a falsifiable acceptance test.

### Scenery group audit (M139)

Build `make world-group-test world-group-audit`, then run:

```sh
./build/world_group_audit /path/to/NFSU2/TRACKS L4RA
./build/world_group_audit /path/to/NFSU2/TRACKS L4RA BARRIERS_4144
```

The first command validates all companion group tables and their STREAM
section/placement targets. The second also prints members of that exact
authored group. No GL context or game launch is required. Exit 0 means the
structural checks passed, 1 means missing/corrupt/inconsistent data, and 2
means invalid arguments or a requested group with no members.

The reader validates the enclosing chunks before visiting payloads, then checks
group hashes, reference bounds/counts, placement row bounds and the copied
flags. It never treats placement `+0x1c` as a global override index. Input
buffers remain alive until the borrowed table view is no longer used.

This tool does **not** enable or disable groups in the engine. Event membership
is proven; activation timing, race direction and career-stage state are not.
Some venue graphics (six in RB) have no override membership. Do not convert
this audit into a blanket name-prefix filter or section-level suppression.

### Scenery selection (M140/M147, conservative; not live activation)

The checked reader is shared from `src/world_group_reader.h`. The selection
policy in `src/world_scenery.h` suppresses exclusively numeric-event
memberships; positive isolated races also omit exclusive career/demo closures.
Ordinary/shared/unknown placements remain. Both rendering and
collision are built from that same filtered scene. Captures and play with
`--no-career` select `free`; a live `--event` race selects that event's own
authored group (M160, below). Direction activation remains undecoded, so nothing
is filtered *within* the selected event.

Interactive career free roam uses existing shop progress to select the named
`BARRIERS_CAREER<n>` scenery and collision group for stages 1–4. Stage 5 opens
the city. This is a project choice based on the authored group names, not a
claim about original activation timing: a selection change rebuilds the resident
before driving continues. Explicit previews and captures keep their existing
selection. Ordinary wall response applies to all cars; navigation does not yet
avoid these closures, and saved positions beyond a closure are not relocated.

For a bounded city comparison, run these as three independent loads:

```sh
./nfsu2 /path/to/NFSU2 --world2 --track STREAML4RA \
  --spawn 1837.844,-791.08 --heading 90 --car GOLF \
  --scenery-preview free --shot free.png --frames 1
./nfsu2 /path/to/NFSU2 --world2 --track STREAML4RA \
  --spawn 1837.844,-791.08 --heading 90 --car GOLF \
  --scenery-preview 4144 --shot event4144.png --frames 1
# Repeat the first command with a different output name, then compare hashes.
```

`--instance-audit` can replace the capture flags for a GL-free assembly check.
The preview cannot be used interactively, with `--event`, race/drive audits,
or alternate-spawn captures/audits. Event selection here does not arm a race.
Inconsistent group data fails loading. A numeric event with no own group retains common/unknown scenery and keeps
foreign event-exclusive placements inactive (M160, below). Explicit selection
0 remains the unfiltered mode.

At this RA pose with the current 1000 m chunk, free suppresses 258 placements;
event 4144 suppresses 226, restoring 32 placements / 92 emitted meshes / 604
triangles. The fixed-camera start/finish strip returns without moving the road
or neighboring scenery.
The standard RB slot-16 neighborhood has no affected exclusive memberships;
its unchanged preview is a negative control, not evidence of missing filtering.

Run `make world-instance-test world-group-test world-cli-test` for synthetic
off/event/off coverage. The instance fixture uses identical model names for
five placements with different memberships; it checks emitted meshes and real
wall-contact responses, shared memberships, unknown events and corrupt targets.
Runtime direction/career selection is still unimplemented. Do not present this
preview as retail free-roam fidelity or automatic Enter/finish activation.

### Per-event race selection (M160)

`wg_runtime_selection` in `src/world_scenery.h` is the whole policy:

| caller state | selection |
|---|---|
| explicit `--scenery-preview` | the requested value (the CLI still forbids pairing it with `--event`, so this beats a race id only at the function level) |
| live race (`--event N`) | `N` — the event's own authored group |
| everything else | `-1`, conservative free roam |

Why it matters, measured on STREAML4RG event 4701: the bundle authors 4827
group placements and only 77 belong to `BARRIERS_4701`. 143 sit within 40 m of
the event's own `0x34148` racing line and 15 foreign-exclusive ones sit at
0.00 m from it, including event 4707's start/finish gantry pair 17.6 m from
4701's own start grid. Before M160 a race loaded all of them.

**A positive selection does not require an exclusive group.** Some layouts,
such as L4RB4201/4202/4203, have no own group. They retain shared/unknown
memberships; barriers owned exclusively by other events remain inactive.
Malformed tables, duplicate overrides and out-of-contract IDs still fail closed.
`wg_event_group_present` reports the authoring fact independently of selection.

`WInstStats.scenery_effective` retains the requested event. BUN collision uses
the same numeric selection even if its own activation table has no matching
group. This matters for L4RG4709: its scenery can select the event while the BUN
activation table lacks4709; degrading collision to0 activated unrelated URL
walls. The shared collision polygons remain solid after selection.

Check the actual selection in a local capture:

```sh
./nfsu2 /path/to/NFSU2 --car MIATA --track STREAML4RG --event 4701 \
  --race-audit /tmp/rg | grep 'SCENERY SELECTION'
```

Ownership of a specific contact is a separate question from selection. Barrier
geometry also ships **ungrouped**, and those placements are outside this system
entirely — no event selection can hide them. Attribute before assuming a
contact is filterable: match the collision AABB to its two authored end posts,
then look the posts up with `build/world_group_audit`.

`make world-group-test` covers present and missing own groups. The missing-group
world-instance fixture retains the shared rows and hides foreign-exclusive rows,
reporting the requested event. `make world-collision-test` verifies the matching
BUN policy: common/unknown solids remain, other events' solids are absent, and
explicit event0 stays unfiltered.

### Selection can never remove ground (M161)

Event selection filters the section walk only. Drivable surface is not in that
path at all:

- `winst_place_ground_prototypes` walks the model library, places every ROAD
  and TERRAIN mesh of every prototype, runs before the section walk, and takes
  no selection argument.
- `winst_build_visit`, the visitor the selection filters, skips every ROAD and
  TERRAIN mesh outright.

So hiding a placement removes only its non-ground meshes. This is load-bearing
on real data: 1292 authored placements across 17 L4RB and L4RC events carry
road-named prototypes (`TRN_ROADpiece*`, `TRN_ROADskid*`,
`TRN_traintracks_lighting_*`) that ARE hidden when a sibling event is raced.
`test_selection_never_hides_ground` pins both halves; it was verified to fail
when either is removed. Do not add a selection argument to the ground path, and
do not drop the ROAD/TERRAIN skip in the visitor.

Validate the whole selection path against shipped data with:

```sh
make route-membership-audit
./build/m160_route_audit /path/to/NFSU2/TRACKS --sweep 40   # all 105 events
./build/m160_route_audit /path/to/NFSU2/TRACKS --assets     # what groups can hide
```

The sweep reports per-event own/foreign counts, how many foreign placements sit
within the corridor of that event's own racing line, and any road-named
placement a selection hides. Expect 0 failures; `without_own_group` counts authoring absences, which still
receive ordinary event filtering. The audit exercises the selection path only and builds no scene, so a clean sweep is not
a claim that every event loads and drives.

Catalog exposure and runtime exposure are different numbers: L4RB/4211 has
road-named placements in the catalog but hides nothing at runtime, because they
sit outside the loaded neighborhood.

### Moving world neighborhood

The instance-driven world keeps one replaceable `WorldResident`. Persistent
navigation, districts, events and race state stay in `WorldCity`; geometry,
ground grid, regional texture sources, lights and bounds live in
`WorldNeighborhood`. `WorldResidentResources` borrows world textures from the
process-wide texture-key cache and owns its ordinary/sky/glow/vista batches,
per-mesh material maps and solid-collision
arrays. Do not cache a scene mesh or batch index outside that package.

Resident replacement is transactional. Normal driving prepares CPU geometry
on one worker; `--resident-sync` selects the synchronous diagnostic control:

1. `world_resident_target` snaps the player to a deterministic 400 m cell.
2. `world_resident_prepare` / `world_neighborhood_load` builds a detached CPU
   candidate without activating its grid or making GL calls.
3. CPU validation checks finite geometry/index/bounds, zero rejected instances
   and ROAD/TERRAIN support under the current player layer.
4. Background `world_resident_finish_step` resolves textures and uploads ordinary
   batches over multiple frames, then builds the remaining passes and collision
   from that same candidate. `world_resident_resources_build` drains the same
   upload cursor synchronously for startup/countdown/diagnostics.
5. At a frame boundary `world_resident_activate` swaps the complete owner and
   activates its ground grid; only then may the former resident be destroyed.

Build failure leaves the old resident active and the failed snapped cell is not
retried until the player targets another cell. Player position, velocity,
heading, sprung ride/contact state, camera and input are deliberately outside
the resident and must remain byte-identical across activation. Free-roam and
races use this path with one STREAM bundle, never `--track ALL`. Race countdown
prepares synchronously after grid placement, before the player can drive with
a neighborhood still centred kilometres away at the menu focus. A countdown
load failure exits with an error instead of starting with missing collision.
Scenery-group selection is unchanged. Race-audit source attribution snapshots
labels and includes the resident generation; mesh indices alone are not stable
across swaps.

The worker owns copied request strings and a zero-initialised candidate.
Completion is atomically published; the frame thread joins it before validating
the **current** player pose and starting GL-thread finishing. Texture binding
consumes at most eight uncached resolution attempts per frame, including misses;
already cached keys do not consume that quota. A small cursor retains the exact
region/pass/request order, with source bytes alive until binding completes or
the candidate is cancelled. There is only one in-flight binding, on the GL thread;
partial maps never reach the active renderer. The synchronous binding wrapper
drains the same cursor. Ordinary uploads then consume at most 128 complete
batches per frame. The exact cell/material/u16
partition, final texture order and mesh-to-batch mapping are shared with the
synchronous wrapper. Partial output belongs to an upload cursor, never to the
active renderer. Before activation, ground support is checked again at the
player's latest position. Obsolete partial candidates are cancelled; errors
retain the active owner, and shutdown joins any outstanding job before freeing
partial uploads and their borrowed CPU scene. Temporary cursor arrays reserve
up to one entry per source mesh; this is not a byte-level memory cap.
Previously resolved textures and final missing keys are reused across resident
builds; repeated keys preserve their GL name and authored draw mode. Source
precedence (region/LOC4/master before common) is unchanged. Residents must not
delete borrowed textures. `world_texture_cache_clear` releases them on the GL
thread after all residents are done, before destroying the context. Tests or
other callers changing source archives in-process must clear the cache first;
normal track changes re-exec. Allocation/upload failure rejects the candidate,
not the active resident. The cache retains visited keys for one bundle's run;
it is not a multi-bundle cache or an eviction system.

The texture and ordinary-batch quotas spread CPU work and GL submission. They
are not time deadlines: a single large texture, batch or driver call may still
stall. CPU validation, mesh texture mapping, partition sorting, sky/glow work
and final vista/collision work remain synchronous. Cold startup/countdown also
remain synchronous. The old complete scene stays active throughout, but
activation happens later; the route audit replans on activation, so its driving
trajectory can change. A lower peak step is not proof of better route completion.
Normal worker-driven swaps retire the old owner in 256 batch/mesh units per
frame, on the GL thread. This is a work quota, not a hard time deadline. Only
inactive arrays are consumed; the active render/collision scene is untouched.
There is one retired slot: a second swap arriving unusually early drains that
slot synchronously to preserve ownership and activate the new neighborhood on
time. Synchronous diagnostics/countdown retain immediate destruction. Shutdown
joins the loader and safely frees any partially retired owner before clearing
the texture cache/context. Cancellation/backlog draining can still block.
`--resident-drive-audit PREFIX --resident-realtime` exercises this worker with
physics paced at approximately 60 Hz; race audits and unpaced captures use the sync
control. A successful resident swap does not prove continuous ground contact.
An explicit `--frames N` bounds a resident-drive sample and writes its final
capture; without it the full route/control-run termination remains unchanged.
A bounded sample does not claim the full RDA route passed.
Sliced-drive timing reports distinguish `peak-step` (largest blocking finish
step including activation) from `total-work` (aggregate finish work across
frames, excluding inter-frame waiting). Phase totals must not be read as one
frame's latency. The CPU-worker time is separate from both metrics.

`WorldNeighborhood.master` records whether the master resource came from
`mmap`. Destruction must use `res_unmap_file` for mapped data and `free` only
for heap data; treating both as heap allocations caused a real L4RB shutdown
crash and is covered by `world-resident-test`.

The measured production policy is `{resident=1400, draw=933, safety=67,
cell=400}` metres. Its invariant is `resident >= draw + cell + safety`; 1200 m
is therefore invalid even if one test camera appears complete. Measurements at
the supported L4RA start / L4RB sprint-grid pose:

| radius | L4RA meshes / batches / textures / GPU ms | L4RB meshes / batches / textures / GPU ms |
|---:|---:|---:|
| 1000 | 15880 / 3214 / 424 / 511 | 3179 / 642 / 128 / 45 |
| 1200 | 19076 / 3780 / 570 / 701 | 3730 / 879 / 240 / 93 |
| **1400** | **23768 / 4528 / 694 / 1077** | **4142 / 1059 / 277 / 101** |
| 1600 | 31557 / 5397 / 777 / 1546 | 6916 / 1449 / 371 / 135 |

Use `--resident-audit RADIUS X Y` with one explicit `--track` to measure the
real loader/uploader. `--spawn` is optional. The audit is rejected for legacy,
`ALL` and `--event` modes. Times are synchronous development measurements, not
frame-budget promises. They predate the background CPU preparation above.

Use `--resident-route-audit PREFIX` with the same mode guards to exercise the
production transaction across two supported navigation points. The audit takes
`PREFIX_before.png`, `PREFIX_swap1.png`, `PREFIX_after1.png`,
`PREFIX_swap2.png` and `PREFIX_after2.png`, and fails if support, mesh-to-batch
or obstacle-source ownership is invalid. It freezes vehicle physics only; route
points come from the persistent navigation graph and must resolve to ROAD or
TERRAIN in the active resident.

The final deterministic routes were:

| region | resident centers | final mesh / batch / texture / obstacle counts |
|---|---|---:|
| L4RA | `(1600,-400)` -> `(1200,-400)` | 37728 / 6159 / 873 / 17745 |
| L4RB | `(800,400)` -> `(400,400)` | 4103 / 1020 / 253 / 1878 |

Two independent runs per region produced identical hashes for every
corresponding capture and repeated the same centers and counts. L4RB remained
visually coherent from road to suspension bridge. A persistent black
panel/strip family near the L4RA `(1200,-400)` resident appears in both swap and
post-swap captures; it is therefore a separate map/material defect, not a
one-frame residency tear.

## 14. Common failure patterns

- **Everything at the origin:** object transform was skipped or transposed.
- **One texture across a road/car panel:** submesh range was ignored.
- **Objects apparently scattered:** vista sheet, incompatible ALL composition,
  unsupported camera/spawn, or wrong material can imitate placement failure;
  attribute the source mesh before changing transforms.
- **Car teleports onto a deck:** support selected by global height instead of
  bounded wheel reach and continuity.
- **Car pins near a building:** broad AABB was used as contact, Z overlap was
  ignored, or response used the box axis rather than the touched face.
- **Thin seam behaves as a wall:** contacting-face union span was not checked.
- **Missing roadside content:** one corrupt vertex deleted a whole object,
  unresolved texture was mistaken for missing geometry, or view policy culled it.
- **Foreign circuit/start:** routes were selected outside the loaded region or
  a gate was substituted for the shipped supported grid.
- **Full-world screenshot looks worse than ordinary:** experimental vista
  sheets were treated as ordinary opaque geometry.

When one of these reappears, reuse its existing invariant and test. Do not add a
second workaround in the camera, shader or spawn code.

## Player HUD (`--hud`)

For original package contents, compression and unresolved dependencies, see
[in-game HUD formats](FORMATS.md#in-game-hud-and-interface-bundles).
`InGameCommon.bun` is shared presentation data; `InGameFreeRoam.bun` itself
stores a `HUD_SingleRace.fng` package. Filenames do not define the activation
of each screen object. `src/ugui` owns bundle/FEng/texture/animation decoding;
`src/hud.c` owns the current gameplay HUD and its telemetry/fallback decisions.
Keep stored placeholder values separate from live `HudState` availability.

```bash
./nfsu2 .. --world2 --track STREAML4RA --hud
```

Opt-in and independent of the `1` developer-overlay toggle. It **replaces** the
old diagnostic overlay rather than stacking on it, and without the flag the
rendered frame is byte-identical to a build without the module.

Art is decoded from the shipped packs with the existing TPK reader; nothing is
copied into the repo. `GLOBAL/InGameCommon.bun` supplies the minimap, Cingular
and NOS sprites, `GLOBAL/InGameRace.bun` the tachometer arc, and
`GLOBAL/HUD_CustomTextures_ALL.bin` the dial faces (`TACH_FILL_CUSTOM_00..10`;
the per-style `HUD_CustomTextures_00..10.bin` files hold no TPK records).

Two things are measured at load rather than assumed:

* **Dial geometry.** The needle pivot is a least-squares circle fit over
  `TACH_NOS_ALPHA`'s opaque texels, with the sweep taken from the largest
  angular gap. The shipped arc is centred at (0.373, 0.054) of the art width
  with radius 0.303 and sweeps 181°→29° — it is neither a semicircle nor
  centred on the art, so assuming either puts the needle outside the dial.
* **Art usability.** A record can decode to garbage; `ARROW_MARKERA` does.
  `hud_art_run_fraction` measures horizontal colour coherence — every usable
  sprite scores 0.719–0.996, that record scores 0.192 — and anything under
  `HUD_ART_RUN_MIN` is refused and named by `hud_missing()`. The navigation
  arrow then falls back to a drawn chevron, which is deliberately plain so it
  is not mistaken for retail art.

### What is real, and what is not

`HudState`'s availability flags carry this; the HUD draws an explicit empty
state rather than a plausible number.

| readout | source |
|---|---|
| speed | `PHYS_KMH(speed)` — real |
| RPM, gear | `g_engine.target_rpm` / `eng_gearbox_step` — **provisional**: this is the virtual *audio* gearbox, not a recovered drivetrain |
| nitrous | `nitro_active` — real but **binary**; no tank or depletion system exists, so the bar is an on/off indicator |
| turbo/boost | **absent** — no boost pressure anywhere in `src/`, and no gauge |
| money | **absent** — no career economy; reads `BANK N/A`, and is hidden entirely during a race |
| lap / progress | the authored event tracker (`World.city.race`: gates, laps), falling back to the legacy circuit-AI path |

A race is `race.active`, **not** `ai_race`: an armed event needs no AI
opponents, and reading `ai_race` alone leaves the HUD in free-roam dress during
a real event. Sprints show gate progress; printing laps there would be a
fabricated circuit readout. `--hud-preview` fills the absent readouts with
sample values *and* paints a `PREVIEW SAMPLE VALUES` banner.

### Map placement

The minimap uses `TRACKS/TRACKMAP4000.BIN` in free roam and
`TRACKS/TRACKMAP<id>.BIN` in race HUD layouts with a minimap. The matching
TrackInfo row in `GLOBALB.BUN` supplies the map origin and world extent.
Live markers share the same projection. If the race texture or its metadata
is unavailable, the HUD uses the city map with the runtime route overlay. `MINIMAP_MASK`
supplies the panel's circular coverage, and the four rotated
`MINIMAP_BORDER` quadrants form its ring.

Destination selection is a left-click on the minimap (`hud_map_pick` inverts
the same transform the frame drew); `G` clears guidance. The arrow's bearing is
to the next node **along the solved route**, never the straight line to the
target, and an unreachable destination leaves the route empty so nothing is
drawn. `make hud-test` covers the angle wrap, the map round-trip, aspect
invariance, the sprint/lap rule, money visibility and the art gate.

### Original-style lighting

Every Level Of Detail lights the road in the original game's manner, which the
retail executable names `worldheadlight.efx` with `HeadlightTex`, `HeadlightClipTex`
and `HeadlightWVP`: the additive pool texture `2PLAYERHEADLIGHT1` (GLOBALB, key
`0x45374719`) is laid on the road ahead instead of the per-pixel beams, and beam
shadows are off. `--lighting modern` brings back the per-pixel beams and their
shadow maps.

At night the world is shaded by its baked vertex light alone: the sun term and the
shader's 1.35 exposure are cancelled for world batches, and cars keep the shared
ambient and diffuse pair. `Lighting / Fog -> Night world: baked light only` turns
this off and `Night world brightness` scales it. Whether the original adds any
directional light at night is not established; see [the research notes](LIGHTING_RESEARCH.md).

`src/graphics_policy.h` turns the graphics settings into what is drawn, and the
pause-menu apply hook refreshes it, so changes take effect on the next frame.
`Car Headlight` off leaves the lenses lit but no light on the road, and `Light
Glow` off drops the lamp halos and district flares. Level 1's preset turns both
off, as the original does, so the projected pool first appears at level 2. With
no saved level every value reads 0, so the pool and the glow are kept instead.

The pool is one shared-vertex grid of `RENDER_POOL_ROWS` x `RENDER_POOL_COLS`
quads whose corners take the road height, drawn in one call with the car halo
pipeline. Redrawing the nearby world batches instead looked the same but cost
more than the beams on dense city blocks. On an Intel HD 520 at 1080p the pool
saves 0.7 ms of GPU time in the city and 1.35 ms in a three-car race. Its 15 m by
10 m size, 1.6 m offset, cool white colour and 0.55 brightness were matched by eye
to one retail night capture; the absent clip texture is still a guess. `Lighting &
Environment -> Headlights -> Road pool` changes all five live.

### Vehicle and road detail settings

`detail_policy` in `src/graphics_policy.h` maps three more option rows, at startup
and from the same apply hook. With no saved level the built-in defaults stay.

| Setting | Engine control |
| --- | --- |
| Car Reflection Update Rate | 0 skips the city capture; 1, 2 and 3 refresh a cube face every third frame, every other frame and every frame |
| Car Reflection Detail | Low captures 64 px faces, High 128 px |
| Car Shadow / Neon | 0 draws the square footprint; 1 and 2 project the body and wheels |
| Road Reflection Detail | 0 and 1 keep the wet surface highlights; 2 adds the scene reflections and 3 traces them with 32 steps instead of 16 |

`--vehicle-quality` keeps its car reflection and shadow values over the settings,
and `--road-reflections` or `--no-road-reflections` keeps its on/off choice. The
paint response still follows `--vehicle-quality` alone. In a rainy city at 720p
on an Intel HD 520, Level Of Detail 5 costs 1.0 ms of GPU time more than the
built-in defaults, and level 3 saves 0.4 ms. Level 1 saves 1.7 ms, including its
lighting changes. Fog, Horizon Fog and the remaining rows are not wired: the view
distance is derived from the fog density, so turning fog off would show the edge
where distant geometry is culled.

### Baked city map

The 500 m minimap window shows only 45 texels of the retail image, which is
what made it blurry at modern resolutions. `src/map_bake.h` rebuilds the map at
load time from the road meshes, the navigation links and the retail colours;
nothing is shipped. It is opt-in: the game shows the retail 512 maps unless
`--map-detail 1024|2048|4096` asks for a bake. The detail setting does not change
it. A baked map replaces TRACKMAP4000 in free roam, on L4RA only, because that
image covers that bundle.

Races use their own TRACKMAP at every detail level. `GLOBALB` TrackInfo gives
each map a frame, and they differ widely: about 11 m per texel for L4RA events,
10 for L4RG, 7.6 for L4RB and L4RD, but only 1.3 to 1.4 for the L4RC and L4RF
close-ups. Maps wider than `MB_RACE_MIN_EXTENT` (2000 m) are rebuilt when the
race loads, in the same frame, keeping that map's colours, dim roads and bright
route. Smaller maps are already as sharp as a baked one and stay as shipped.

A bake has two stages. `map_bake_layers` reads the scene on the main thread, once
per map frame and size. `map_bake_from_layers` then runs on a worker and touches
nothing else, so it stays safe while the world streams. A race shows its retail
image at once and swaps in the sharp map when the worker finishes; the texture
upload happens on the main thread. Captures set `hud_set_map_sync` so that a
`--shot` always shows the finished map.

Finished maps are kept in `<game>/OpenUG2Cache/`, a directory of our own; no game
file is ever written. A name holds the map, size, `MB_CACHE_VERSION` and a hash of
the source TRACKMAP, so a stale file is never opened. Bump the version whenever
the bake's output changes. A cached map needs neither the layers nor the bake.
Deleting the directory is always safe, a read-only game folder only means baking
again, and a damaged file is removed. `--no-map-cache` bakes every run.

Routing-graph links bridge breaks in the road layer, because material names miss
paved surfaces such as gravel lanes. A link is stroked only where no road mesh
lies under it, so existing roads keep their shape. Thin seams between adjoining
meshes are filled by size and width, which leaves junction islands alone.

Baked maps use a deliberately crisp style: road edges come from the geometry and
are antialiased over about a texel, with a thin dark casing, and land and sea are
flat palette zones. A race route comes from the engine's racing line, clipped to
the road; a race with no line falls back to the links that its map draws brightly.
The 512 image never shapes a route edge. A bundle holds only its own roads while
every map shows the whole city, so beyond the loaded links the retail strokes are
used on their own.

The retail image settles disagreements with the meshes. A road it draws with no
mesh under it is added from the stroke, and a mesh stub with neither a retail
line nor a nearby link is removed.
Rail surfaces share their textures with an unlit yard on the south coast, so
they are drawn only where the retail image shows a line. All roads use one grey
rather than the retail brightness. `make map-bake-test` covers the levels, the
world-to-texel frame, the links, that gate, the road colour and the road edge.

### Widescreen fitment (`--hud-fit`)

`--hud-fit wide|4:3` selects how the HUD is fitted to the window. This is an
OpenUG2 project policy, not original behaviour; the centred 4:3 fit remains the
reference for any comparison with the original captures. `wide` is the default.
Both policies scale uniformly by `s = min(W/640, H/480)` and never stretch.
Under `4:3` the whole 640x480 frame is centred and nothing moves. Under `wide`,
when `W/H > 4/3`, each top-level element group of the authored package (the
minimap, gauge cluster, Bank and top-left widget groups) is moved as a whole,
with all its descendants, by the extra logical half-width
`D = (W/H*480 - 640)/2`: groups whose composed bounds are centred left of
-640/6 move left by `D`, those right of +640/6 move right by `D`, the rest stay
put. At 4:3 and narrower the two policies are identical. Engine-drawn items
(the race minimap, drag/race readouts, status) apply the same rule to their own
centres, and the minimap click picking inverts the final placement under both
policies. Details, spec trace and the decisions behind them are in
[HUD_WIDESCREEN.md](HUD_WIDESCREEN.md). `make hud-test` and `make
hud-spec-test` (the `wide-policy.json` vectors) cover it.

### Fitted parts

A part that is not fitted is **removed from the cluster**, not drawn inert, so
a stock car shows a clean tachometer and nothing else. `hud_shows_nos()` gates
the N2O bar and `HudState.have_turbo` is the matching switch for a boost dial.

What the engine can actually report: the performance shop models four power
curves and four transmissions from GLOBALB and nothing more — its own panel
says turbo mapping and nitrous "remain pending". So today nitrous counts as
fitted (the engine grants every car a working boost on `N`, which really does
raise top speed) and a turbo never does.

The Drift HUD uses its compact angle backing next to the tachometer when the
turbo gauge is hidden. When a turbo is marked fitted, the split angle backing
leaves room for the skin's turbo face and scale. The face has no live needle
while boost telemetry is unavailable.

`--hud-fitted nos,turbo|none` overrides fitment for review. It changes what is
drawn, never a telemetry value.

One cosmetic limitation: the `N2O` legend is painted into `TACH_NOS_ALPHA`,
which is also the rev-counter arc, so the word remains on the dial even with
nitrous unfitted. Separating them needs art that does not ship.

## Planned wheel and VR support

### Steering wheels, pedals and force feedback

`src/controls_sdl.c` already identifies SDL wheel devices and reads raw joystick
axes and buttons. The current controls tests use an SDL virtual joystick.
Physical wheel input, calibration and steering torque still need hardware
validation. See the [controls implementation notes](cleanroom-settings/CONTROLS_IMPL_DESIGN.md).

1. **Verify wheel input first.** Calibrate steering centre and travel, pedal
   rest positions and inversion. Cover separate and combined pedal axes,
   paddles and independently connected pedals or shifters. Persist calibration
   per device and verify reconnects without changing existing bindings.
2. **Probe force feedback separately.** Use the selected wheel's SDL haptic
   capabilities to choose a supported steering torque effect. A wheel without
   torque support still drives normally. Start with a low default gain and a
   user-adjustable limit. Stop output on pause, focus loss, disconnect or
   shutdown, and let effects expire if updates stop. [SDL2 haptics](https://wiki.libsdl.org/SDL2/CategoryHaptic)
3. **Drive torque from vehicle contact.** Evaluate a bounded return-to-centre
   signal from front tyre contact and load at the physics tick. Check polarity,
   saturation and unloading before adding surface or impact effects. Keep
   device output separate from simulation state so replays stay deterministic.

Acceptance starts with synthetic axis, calibration and torque-limit tests.
Then verify steering and pedals, torque direction, and force clearing on pause
and disconnect with a physical wheel. Record the tested device, OS, driver
and supported effects before claiming compatibility.

### VR driving

Start with an optional OpenXR prototype on one headset, runtime and graphics
backend. Use the mounted camera frame as a starting point for head tracking.
A complete cockpit, VR menus and motion controllers can follow the driving
prototype. See [camera notes](CAMERA.md) and the [OpenXR specification](https://registry.khronos.org/OpenXR/specs/1.1-khr/pdf/xrspec.pdf).

1. **Prove stereo presentation.** Add the runtime session and per-eye render
   targets at the renderer boundary. Draw both eyes from one simulation snapshot
   using the headset poses and projections for the predicted display time.
   Keep the fixed physics tick independent of headset refresh and preserve the
   normal desktop path when VR is disabled or unavailable.
2. **Validate the mounted view.** Add recentering, seated camera placement and
   a legible HUD. Disable artificial shake and chase-camera motion in the first
   comfort profile. Handle tracking loss and session stop without leaving input
   or graphics resources active.
3. **Measure on hardware.** Check stereo alignment, scale, recentering and
   headset reconnect in free roam and one race. Record per-eye frame time and
   missed frames on the tested configuration, then rerun desktop camera and
   rendering checks.

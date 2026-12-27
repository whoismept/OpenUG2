# Provenance registry: proven vs inferred

Separates what the clean-room specs and vectors establish from what the implementation had to
decide. Only items that are **not** proven are listed. Everything the specs tag as data/static and
that a vector pins is treated as proven and is not tracked here.

How it is enforced:

- Each row has an ID (`CAM-01`, `PHY-07`, ...). In code, a comment containing `PROVENANCE[ID]` marks
  the site (inside an existing comment it is written as plain text).
- `tools/provenance_check.py` (`make provenance-check`) fails if a tag names an unknown ID, a listed
  file lacks its tag, a listed file is missing, an ID repeats, or a status is not in the list below.
  It also prints counts per status.
- To add an item: add a row here, add the tag in code, run the check. A `—` in the Code column means
  the behaviour has no single site (or is an absence, such as an omitted feature).

Statuses:

| Status | Meaning |
|---|---|
| inferred | one reasoning step beyond static evidence |
| guessed | no evidence; a value or rule picked to proceed |
| choice | implementation decision where the spec is silent or the engine differs |
| provisional | specified but explicitly marked provisional by the spec/reviewer |
| fixture | a test or placeholder value used as the runtime default |
| unknown | spec says the behaviour is unidentified; code supplies a neutral stand-in or omits it |

Spec refs: camera `docs/cleanroom-camera/SPEC.md` s13; HUD `docs/cleanroom-hud/SPEC.md`; settings
`docs/cleanroom-settings/SPEC*.md` and `QUESTIONS.md`; driving `docs/cleanroom-driving-physics/`
(`SPEC.md` U-n, `stageN/SPEC.md` UN-n, `tire-marks/SPEC.md` TM-Un).

## Camera

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| CAM-01 | Wheel surface id: ROAD->ROAD, TERRAIN->GRASS, airborne->NONE | choice | `src/main.c` | SPEC 13.15 |
| CAM-02 | Up-probe starts 0.3 m up, radius 0.05 m | choice | `src/main.c` | SPEC 13.16 |
| CAM-03 | Other-car collision box dimensions | choice | `src/main.c` | SPEC 13.17 |
| CAM-04 | Option stored in `camera.cfg` (engine has no save profile) | choice | `src/camera.c` | QUESTIONS 7 |
| CAM-05 | Shake `vmax` default 100 m/s | guessed | `src/main.c`, `src/camera.c` | SPEC 13.9 |
| CAM-06 | Chase clip radius 0.55 m | choice | `src/main.c` | docs/CAMERA.md |
| CAM-07 | Shake axes/signs and nitrous predicate | inferred | `src/camera.c` | SPEC 13.8, 13.10 |
| CAM-08 | Module-wide assumptions: car origin = model origin, acceleration in m/s^2, dt = 1/60, split-screen secondary camera, free roam keeps stored option, state S2 / look-back F / event E11 | inferred | — | SPEC 13.1-5, 11, 14, 18 |

## HUD

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| HUD-01 | Widescreen fit `min(W/640,H/480)` and group shift | provisional | `src/hud_asset.c` | SPEC fitment |
| HUD-02 | Tach needle: linear angle `235*rpm/scale` | provisional | `src/hud_asset.c` | C1-4 |
| HUD-03 | Tach scale family selection (7500/8500/9500/10500) | provisional | `src/hud_asset.c` | C1-4, C2-2 |
| HUD-04 | Inferred redline (opt-in, off by default) | inferred | `src/hud.h` | C1-5 |
| HUD-05 | Inferred NOS level arc (opt-in, off by default) | inferred | `src/hud.h` | C3-4 |
| GPS-01 | Looking into the original program established that free-roam searching and failed searches show the satellite group unless guidance is active; connected hides it, and each transition into connected sends common UI sound selector 18 (scanner index 17). The destination circle is separate. Dish art, language text and looping animation tracks come from the installed free-roam package; no animation sound command supplies the chime. Upstream routing, arrival and cancellation rules are retained. | program inspection / data | `src/gps_satellite.h`, `src/gps_signal_hud_draw.h`, `src/gps_guide.c`, `src/sfx_fe.c` | — |
| HUD-06 | N2O glow alpha wraps modulo 256 | inferred | `src/hud_asset.c` | E3 |
| HUD-07 | New glow event ignored while one runs | guessed | `src/hud_asset.c` | E3 |
| HUD-08 | Shift icon on with automatic transmission | guessed | `src/hud.h` | H4 |
| HUD-09 | Gear-1 standstill threshold 0.5 m/s | guessed | `src/hud_asset.h` | F1 |
| HUD-10 | Glyph overlap order, justification precedence, missing-glyph policy | provisional | `src/hud.c` | SPEC format |
| HUD-11 | Gear text colour rule | provisional | `src/hud_asset.h` | C1-3/C3-3/E1 |
| HUD-12 | Glow speed 0.82 ms per unit (fitted to captures) | fixture | `src/hud_asset.h` | capture set 5 |
| HUD-13 | D-pad centre figure omitted (lookup key unknown) | unknown | — | C1-9 |
| HUD-14 | Race leaderboard: the four rows of `HUD_SingleRace.fng`, `HUD_Short_Track.fng` and `HUD_Drift.fng` (place 0x4183E0A1.., name 0x2AF89FD7.., plates 0xFA3D7B71.. and 0x4FDDD64C..), with the own row in the colours of its authored second script 0x213D4FB7 (name 202,244,138; plate 0,0,0,255), and the authored `3rdperson_BoxLaps.tga` behind the laps. Rivals are named by the event record (0x34A11), the player by the profile. Drag has no such rows. Choices: with more than four cars the last row shows the player when further back; equal cars keep the order of the field; wrecks stand last | data / choice | `src/hud.c`, `src/race_standings.h` | `make race-standings-test` |
| DRIFT-01 | Handling in drift events: steering picks a slide angle (45 degrees on the throttle, 30 off it, 60 with the handbrake), the tyres' side force peaks early and falls off slowly, the engine pushes along the nose. Rivals keep their grip line; the slide they show and score with grows with the side acceleration of the corner and with their source skill. All numbers were chosen for this project on the game's drift courses; the original's drift handling is not known | choice | `src/drift_drive.h` | `make drift-drive-test` |
| DRIFT-02 | Downhill drift is driven alone against scores to beat: the career record (0x34A11) names three rivals with their skill although its field count is 0. The score itself, 25 to 80 points a metre by skill and up to 15 percent of the rival's own, is this project's choice, as is showing it by the part of the course already done | data (names, skill) / choice (scores) | `src/drift_targets.h`, `src/race_ai_source.h` | `make drift-drive-test race-ai-source-test` |
| STYLE-01 | Looking into the original program established that style scores, mode masks and occurrence limits come from the player's style records; Head Start uses a short post-start window and first place, and gained-position awards compare against the first position sampled after that window. Choices in this first piece: existing local race ranks, separate player messages shown for one second without animation, and borrowed race text for Street X where popup objects are absent. Route-dependent awards and the nitrous bottle/refill system remain unported. | inferred / choice | `src/style_points.h` | `make style-points-test`, `make style-data-check` |

## Car sounds

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| CAR-SOUND-01 | Looking into the original program established the nitrous startup, release and two held recording roles, upgrade bank selection, gain quantization, envelopes, pitch and delay fields, and engine-relative mix output with its first voice attenuation. Samples, descriptors and levels are read from the player's NOS banks and mix map; missing files are silent. Choices: upstream's existing legacy nitrous state uses the stock bank because it has no fitted nitrous upgrades; Master and Sound Effects options scale it; it follows the level this project plays the engine at, which keeps the balance of the two; pause, menus, films, finish and reset discard voices. Random pitch jitter, moving mix modifiers and exact pan remain unimplemented. | data / choice | `src/car_sounds_host.h`, `src/car_sounds.h` | Reference driving-sound evidence, Nitrous and induction |

## Settings backend

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| SET-01 | Unknown profile defaults (EA TRAX order/mode, autosave, prompt, names, bad-connection) | fixture | `src/settings.c` | QUESTIONS impl 1 |
| SET-02 | Unidentified float fields round-tripped (`unk28/32/36`) | unknown | `src/settings.h` | SPEC 5.2-5.4 |
| SET-03 | `controller_config` range 0..8 | inferred | `src/settings.h` | SPEC 5 |
| SET-04 | Preset level outside 0..5 clamped | choice | `src/settings.c` | impl 4 |
| SET-05 | Safe-mode `/s` matched case-insensitively | choice | `src/settings.c` | impl 5, SPEC 11.7 |
| SET-06 | Container trailing slack accepted; block B size must be 54930 | choice | — | impl 6-7 |
| SET-07 | EA TRAX masks indexed by track id; auto-detect stores performance level; autosave non-zero = set | choice | — | impl 2, 3, 8 |

## Options GUI

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| GUI-01 | Pointer behaviour on rows, arrows, value text; hover and wheel do nothing | guessed | `src/options_menu.c` | GUI impl 4, ART impl 9 |
| GUI-02 | Arrow hit box 24x24 | guessed | `src/options_menu.h` | ART impl 9 |
| GUI-03 | FSAA row hidden when the cap is unlimited | choice | `src/options_menu.c` | GUI impl 6 |
| GUI-04 | `session > 2` means connected; extra online flag is a plain input | inferred | `src/pause_entries.c`, `src/pause_screen.c` | ART 2.4, impl 6 |
| GUI-05 | Audio/Gameplay/Player hub entries inert; registry write failure silent; Start/Back ignored during exit; hidden slots parked at y=6969; highlight timing | choice | — | ART impl 3, 4, 10, 11; GUI impl 11 |
| GUI-06 | Dialog/exit-script ordering (AMEND1 B2); group scale/rotation order from FEngLib | inferred | — | AMEND1 B2, A3 |
| GUI-07 | Completed script leaves later application writes intact; carousel refreshes alpha after entry | recorded original-game icon appearance motivated investigation; package endpoints and current source support the change; lifetime rule inferred | `src/ugui/ugui_scene.c`, `src/gui_view.c` | [Observation and evidence](UI_SCRIPT_WRITES.md) |

Open decision: SPEC_GUI_ART's pause behaviour (static) replaced earlier rules from the user's own
observation (ART impl 1). Older vectors are skipped by name in the checkers.

## Driving physics (Stages 1-5, body, session)

All stage specs state that behaviour is inferred from static analysis and that no retail runtime trace
validates it (U-16, U3-5, U4-6, U5-1). Bit-exact x87 precision is not reproduced (U-14, U3-4, U4-3,
U5-5); vectors carry tolerances. The path is opt-in (`--drivetrain`); drag and drift races fall back
to the legacy model.

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| PHY-01 | Performance class `C` source unknown; default 0 makes the rule inert | unknown | `src/drivetrain.h` | U-11 |
| PHY-02 | Torque scale `G` = 1 and bonus flag off | fixture | `src/drivetrain.h` | U-6, U-7 |
| PHY-03 | Grip factor `q` = 1, location factor `X` = 0 | fixture | `src/drivetrain.h` | U-4, U4-4 |
| PHY-04 | Initial engine speed = idle | fixture | `src/drivetrain.h` | U-15 |
| PHY-05 | Shift jitter suppressed by default | unknown | `src/drivetrain.h` | U-3 |
| PHY-06 | Frame-time clamp is a test adapter, not retail timing | unknown | `src/drivetrain.h` | U-5, Q-16 |
| PHY-07 | Manual-assist initial state supplied by caller | unknown | `src/drivetrain.h` | U-2 |
| PHY-08 | m/s to mph factor 2.237 inferred from use | inferred | `src/drivetrain.c` | U-8 |
| PHY-09 | Shift-table intermediate rounding convention | provisional | `src/drivetrain.c` | U-14, Q-2 |
| PHY-10 | Initial lock mask and one-sided slip-relief switch are host inputs, not retail defaults | fixture | `src/drive_stage1.h` | U3-2, U3-3 |
| PHY-11 | 60 Hz box histories stand in for the unknown timed steering history | choice | `src/drive_stage1.h` | U4-2, U4-5 |
| PHY-12 | Inertia selector c=1, driver role p=1, session status 4 playing / 3 countdown | choice | `src/drive_contact.c`, `src/drive_session.h` | OM-1..4, U4-5, U5-6 |
| PHY-13 | Every world triangle gets numeric surface id 1 (no material-to-id mapping) | fixture | `src/main.c` | U5-2 |
| PHY-14 | Legacy physics kept for drag/drift; drivetrain stack only with `--drivetrain` | choice | `src/main.c` | docs/DRIVETRAIN.md |
| PHY-15 | Other host inputs: response scale 1, base grip 1, drafting/event zero, no damage/bonus/launch, bottoming impulse caps, force caps | fixture | — | U5-3, U5-6 |

## Tire marks

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| TM-08 | Gate `G` residuals: exact frames the per-vehicle effects flag flips; session states (paused/finished/replay); role↔mover-class mapping; host samples the player only | unknown | `src/tire_marks_drive.h` | TM-U2 residual |
| TM-09 | Suppression mask residual: any external source of non-zero values; "blown tyre" naming | guessed | `src/tire_marks.h` | TM-U3 residual |
| TM-03 | Missing ground probe: reuse the other, none = no mark | choice | `src/tire_marks.c` | TM-U7 |
| TM-04 | Out-of-range half-width/intensity saturates instead of wrapping | choice | `src/tire_marks.c` | TM-U10 |
| TM-05 | Mark draw order relative to cars, smoke and decals | unknown | `src/tire_marks.c` | TM-U4 |
| TM-06 | Frustum cull parity (strip-box quirk) | unknown | `src/tire_marks.h` | TM-U12 |
| TM-07 | Trail clearing on reset, replay, restart; width factor static under upgrades | unknown | — | TM-U5, TM-U9 |

2026-10-17: the former `TM-01` (gate `G` assumed true) and `TM-02` (mask default clear) were resolved by
static analysis and pinned by spec `vehicle_gate` vectors (tire-marks SPEC `TM-2`/`TM-3`, approved
sha256 `5b968486...`). The gate is a per-vehicle 3-term conjunction with a reserved venue block
`[4400,4499]`; the suppression mask has no gameplay writer. Their residual unknowns moved to `TM-08`/`TM-09`.
Round role log: `docs/cleanroom-driving-physics/tire-marks/PROVENANCE.md`. No retail runtime differential was run.

## Priority and difficulty

Ranked least to most important, by how much an item changes gameplay or fidelity. Both the ranking and
the difficulty ratings are the maintainers' judgement, not something the specs state.

| Code | Difficulty | What it needs |
|---|---|---|
| D | Decision | Pick and document; no new evidence |
| S | Static | More analysis of the original executable |
| C | Capture | A retail screenshot or runtime capture |
| R | Runtime trace | Retail runtime traces and differential testing (hardest) |

| Tier | IDs | Why it ranks here | Needs |
|---|---|---|---|
| 1. Negligible | SET-02, SET-03, SET-04, SET-05, SET-06, PHY-08, PHY-09, TM-04, TM-06, GUI-02, GUI-05, CAM-04, CAM-06, HUD-12 | Odd inputs only, round-tripped untouched, or an invisible constant | D; PHY-09 at most S |
| 2. Cosmetic / UI | TM-03, TM-05, TM-07, HUD-06 to HUD-11, HUD-13, GUI-01, GUI-03, GUI-04, GUI-06 | Small visual or pointer differences; no effect on driving | S for GUI-04, GUI-06, HUD-13; C for HUD-06 to 11, TM-05, GUI-01 |
| 3. Fidelity | CAM-08, CAM-07, CAM-05, CAM-01, CAM-02, CAM-03, HUD-01 to HUD-05, SET-01, SET-07, TM-08, TM-09 | Visible differences in camera feel, gauge accuracy, defaults and marks | C for most; S for CAM-01 to 03, TM-08, TM-09; HUD-03 also needs each car's max RPM; SET-01/07 need a fresh-profile capture |
| 4. Core driving | see order below | Changes how the car drives | R for most |

Tier 4, least to most important:

1. PHY-04, PHY-02, PHY-05, PHY-07: initial RPM, torque scale and bonus, shift jitter, manual-assist start state (S/R)
2. PHY-10, PHY-15: initial locks, relief switch, other fixed host inputs (R)
3. PHY-12: inertia selector and session status (S)
4. PHY-11: steering-history stand-in (R)
5. PHY-01: performance class, rule currently inert (S, then R)
6. PHY-03: grip factors `q` and `X`, affects every car (S/R)
7. PHY-14: drag and drift races still on legacy physics; needs new specs (S plus R)
8. PHY-13: all surfaces use id 1, so no surface-specific grip (S for the mapping, then R)
9. PHY-06: frame timing, which every stage depends on and which is unresolved end to end (R)

All driving items share one gap: no retail runtime trace validates any per-tick behaviour (U-16). The
best value for effort is PHY-13 (bounded static work) and PHY-01.

## Vehicle stance

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| VEH-02 | Bought wheels come in sizes (<brand>_STYLEnn_<rim inches>_<tyre inches> in CARS/WHEELS): the tyre nearest the car's own, with the largest rim made for it, which is what the preset cars wear (Celica, 3000GT and IS300 19_25, Eclipse 18_24, 350Z, G35, GTO, RX-8, TT 20_26), then fitted to the stock radius. Whether the retail shop offered a choice of size is unknown | data / inferred | `src/nfsu2.h` (`n2_rim_select_size`) | — |
| CAR-07 | Wide bodies (KITWnn, four per car): one shell for body, bumpers and skirts plus their own doors, panels and sills; the SUVs' are 12-triangle boxes and are not offered. Bumpers and skirts cannot be changed under one (the original's message). Their carbon parts use CARBONFIBRE of GLOBALB | data | `src/nfsu2.h`, `src/car_mod.h`, `src/main.c` | — |
| VEH-01 | Only for a car without a source table record: body lowered until 3.5 cm remains between tyre top and the lowest fender vertex over either axle (outboard of 0.55 m), capped at 25 cm. Cars with a record use the table's hub height, once: the dynamic body's origin already has it (until 27 Dec 2026 the driven car was drawn that much too low) | inferred | `src/main.c` | GAME_FLOW vehicle presentation |

## Career

OpenUG2's own state (`src/career.h`), not the retail career; see `docs/GAME_FLOW.md` for the research.

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| CAR-01 | Starting balance 0 | guessed | `src/career.h` | GAME_FLOW open items |
| CAR-02 | Only first place pays. A career event pays the i32 at +48 of its 0x34A11 record the first time: 250 in stage 1; in stage 2 300, 750 hidden, 1000 sponsor, 1100 URL; up to 2000, 4000, 10000 and 7000 in stage 5. A race that is no career event pays by kind (400/300/250/350/400/1000), which is a guess | data / guessed | `src/shop.h`, `src/career.h` | GAME_FLOW "reward amounts" |
| CAR-03 | A repeat win pays a quarter | guessed | `src/career.h` | — |
| CAR-04 | State kept in `career.sav`, separate from the retail profile | choice | `src/career.h` | Settings SPEC 3, 5 |
| CAR-05 | A new career starts in Rachel's borrowed 350Z, with guidance to the nearest car lot; that lot offers PEUGOT, FOCUS, COROLLA, 240SX, MIATA and CIVIC free, cannot be left without choosing (language key 0x272EBEBA, "Rachel needs her car back. You have to select a new car before you leave.", in GenericDialog_SMALL with its centre button), and the 350Z goes back when one is chosen. Basis: the walkthrough in GAME_FLOW for the 350Z, the first lot and the six North American starters, which are also car records 0..5 of GLOBALB; the text is in the language file. Choices: that any car lot serves, the start pose (the city's own, not the airport), the GPS guidance, the free price, and that shops and races stay open to the borrowed car. The loan is the key INTRO/350Z in `career.sav` | data / reported / choice | `src/career.h`, `src/main.c`, `src/shop_ui.c` | GAME_FLOW opening |
| CAR-06 | `--import-save`: bank at file offset 0xA16A; five bought-car records of 0x7F2 bytes from 0x5868, the car's hashed folder name at +0x1C and the bought flag at +0x431 (1 = bought) | published format notes (github.com/hackch/NFSU2-Savegame-Editor, `doc.md`), checked against one PC save: the balance is plausible, the three flagged records name installed cars, the two others are empty. Refusing an existing career, leaving out race results (their state values are undocumented), and driving the first bought car are choices | `src/save_import.h` | `settings.c` container |

## Shops

Sites, markers and screens come from shipped data: the `XEE_Event_<KIND>_IconA/RingA/SmokeA/SmokeB`
placements (STREAM chunk `0x35020`), their textures (`SHOP_ICON_*`, `XE_RINGWAVEA`, `SFX_SMOKE_A_CS`, named by
the definitions in region chunk `0x35021`) and the authored shop packages drawn through ugui.

| ID | Item | Status | Code | Ref |
|---|---|---|---|---|
| SHOP-01 | Entry within 14 m of the marker's ground ring, below 3 km/h | choice | `src/shop.h` | — |
| SHOP-02 | Prices from GLOBALB's career tables, located by tag (layout from Mert's local research note of 2026-12-01, every value checked against the local bytes): performance packages (0x34A15: per category and level, up to four parts with language key and price; a package costs the sum of its level's parts, no 10/20 % package discount); unlock groups (0x34A1C: three levels of rating, price, unlock kind, level, parameter); car Cost (0x34600 record +0x87C). Level of Car Specialties options from the part catalogue (0x34604 records, level in the top bits of +5, names in 0x34606) by name. Choices: body kits = front + rear bumper + skirt level-1 prices (the retail kit group has none), every body piece, rim, vinyl, paint and rim paint at its group's level-1 price because our styles are not yet tied to retail levels, purge level from the nozzle type (Type 1 = level 0, free), neons absent from the catalogue at level 2; the old guesses remain the fallback when the tables cannot be read; Car Lot charges the stored Cost though the retail career may not | data / choice | `src/shop.h`, `src/main.c` | — |
| SHOP-13 | A body part's and a rim's price and unlock follow its own level in the part catalogue (0x34604 byte 5, high three bits: 1-3 sold, 4 unique, 0 stock), found by the name the catalogue lists it under; until 27 Dec 2026 everything was sold at level 1. Level 4 (hoods 15, 19 and 21, spoilers 21, 23, 27 and 35, the wide bodies, some rims) is not on sale. Rims: only styles listed in the car's own sizes, 18_25 for cars, 24_32 for SUVs | data | `src/main.c` (`shop_part_level`), `src/shop.h` | — |
| SHOP-03 | Part unlocks from the 0x34A1C levels (layout and kind meanings from Mert's local research note of 2026-12-01, checked against the local bytes): kinds 0 and 6 open, 1 a named shop found (0x34A12 records: name hash, type +80, stage +157), 2/3/4 a number of ordinary / URL / sponsor wins in a stage (parameter: count in the low u16, stage in the third byte). Career events from 0x34A11 (stage +55, tracks at +24..+36, kind from _URL_ / _SPON_ in the name). Stage ends and event openings (layout from Mert's local research notes of 2026-12-01, checked against the local bytes): a stage is passed by winning its last event (0x34A18 +40: S2_URL_3, S3_URL_8, S4_URL_7, S5_CIRCUIT_36), stage 1, which has none, by its region message (0x34A17 SMS_LOC_TEXT_BEACON_HILL: five ordinary wins in stage 1); an event opens by its condition (0x34A11 +12 / +16..+19: an earlier event, its stage, N ordinary wins, or ordinary + sponsor + URL wins; kind 2 is a sponsor's choice, CAR-12). Choices: the player starts in stage 1 and the stage-0 GPS errands count as done (OpenUG2 has none); a won race counts for the open, not-yet-won career event of the player's stage that uses that track (else the highest earlier one); a shop counts as found from its own stage on, once that very shop was entered (its site is the type 14 trigger TRIGGER_<name> of the city; careers saved before 27 Dec 2026 keep what they had, by type and stage); items already bought stay usable; shop access conditions are not applied, car-lot purchase gates are described in SHOP-16, the Outrun rewards are CAR-08; `--unlock-all` lifts the locks | data / choice | `src/shop.h`, `src/main.c` | — |
| SHOP-04 | Which authored package shows each level (category carousels; `UI_GenericParts_Browser` for body work, specialties, paint and performance items; the car lot's stat bars hidden and its line drawn white), paint/neon/rim-paint colour lists, Safe House as free switching between owned cars | choice (the Engine category and its levels use the shipped engine picture PAINT_MOD_PART_ENGINE_A, PERFORMANCE_ENGINE being a car with an exhaust; Transmission uses PERFORMANCE_TRANSMISSIO) | `src/shop_ui.c` | — |
| SHOP-06 | Car lot bars: acceleration = first-gear peak wheel torque / mass, top speed = rev limit through top gear and final drive, handling = mean axle peak grip; each scaled to 0.25..1 across the listed cars | inferred | `src/main.c` | drivetrain SPEC S1 |
| SHOP-07 | Shop rooms: the platform stands where its own data puts it, its turntable DISC01 at (0, 5.4) under the car; the camera is SHOP-12's. (Until 25 Dec 2026 each room was shifted along its length to look right with a misread camera.) AudioShop01's BACKDROP object matrix scales it 0.462 x 1.091 x 0.940; that scale is not applied, since its floor (a separate, unscaled object) spans exactly the backdrop's unscaled box and the turntable base and side turntables only fit the unscaled room. Room prelight at twice the street MODULATE2X gain; room texture alpha that never passes 0x80 (turntable tops 119..136) read with 128 as opaque, colour too when it stays under 0x80 (AUD_SUBDISK), a pure black shade layer left as authored; the turntable tops (*_SUBDISK on DISC01..03) drawn solid at their stored colour and the street prelight gain, so neither the room floor nor its reflection shows through them; blended layers drawn floor first | fitted / choice | `src/main.c` | — |
| SHOP-08 | Shop screen extras after a retail Car Specialties frame: the PC button bar `UI_PC_Help_Bar.fng` under the shop screens (cash without the dollar sign, Back / Continue / Quit Game on ICON_3 / ICON_2 / ICON_1, the other three and the mouse-over glows hidden, its labels exempt from the bottom-strip hint rule), left out where a screen keeps the strip (car lot cars, Total Cost boxes); the room mirrored in its floor plane under the floor's own glaze (BACKDROP_FLOOR blended at its authored prelight alpha 110..184) when Road Reflection Detail is 1 or more (or no level is saved), else the floor drawn solid without it; on the turntable the neon pool 2.6 x 2.4 of the footprint at twice the street strength, with no car shadow under it; the neon tubes as four thin lit strips at the body's lower edge | the bar, its labels and the floor's blend and alpha are retail data; which screens keep the strip, the button placement, the reflection and the neon size are fitted to the frame | `src/shop_ui.c`, `src/main.c` | — |
| SHOP-10 | The PC bar's buttons take the mouse: hover lights the authored glow, a click on Back / Continue acts as Escape / Enter, Quit Game opens the in-game quit confirmation (`UI_InGameDialog.fng`, GD_QUIT in the career context: "Quit to Main Menu?" OK / Cancel) over the dimmed shop screen; OK goes to the Main Menu (FE-01), Cancel returns. Right click goes back. Hit boxes are the ICON_n images' own 144 x 24 placement | the dialog and its texts are retail; going to the Main Menu on OK is a choice | `src/shop_ui.c`, `src/main.c` | — |
| FE-01 | Front end (`src/main_menu.c`): `UG_LS_Splash.fng` with "Press Enter Key" (language key 0x1F182080) in its prompt text and the group's FadeIn started, its "Licensed by Some Company" placeholder hidden, the window outside the 4:3 picture black; `UI_Main.fng` and `UI_StartCareer.fng` bound as the standard carousel. Main Menu entries and order Career, Quick Race, Online, Online LAN, Customize, Profile Manager, Options (SPEC 6.4 / 15.9 order, the `UI_MAIN_*` labels and `MAIN_ICON_*` icons; Profile Manager 0xBCB18F38); all but Career, Quick Race, Profile Manager and Options disabled because the engine has no such mode. Options runs the pause menu's option screens from the front-end hub `UI_OptionsMain.fng` (key 0x1E74C936, enter 180 ms and exit 140 ms read from its own event-handler scripts, header 0xC7CA52ED "Options"), its four entries and icons taken from the in-game hub plus Controls; Start is ignored there (choice); Quit Game and Back on the bar. Career entries Resume Career (only with a saved career, icon MAIN_ICON_CAREER), Start New Career (MAIN_ICON_NEW_CAREER), Load Career (MAIN_ICON_LOAD_CAREER, profile chooser); header "Career" (the package's own header key reads "Options"). Quit asks "Are you sure you want to quit?" (0x9DE6B485), a new career over a save "Overwrite Existing Save Game?" (0x4E20C880), both in GenericDialog_SMALL, Yes / No. The PC bar as SHOP-08 (Continue and Quit Game, Back on the Career screen; no cash). Backdrop `PLATFORMS/Showroom.BIN` with the car on its turntable and the whole-car preset (SHOP-12). A new career empties `career.sav` and `garage.sav`, loads the borrowed 350Z stock (CAR-05; rims NFSU style 1; the current car when the 350Z is not installed) and puts it at the start pose of the city | packages, keys, texts and icons are retail; which entries are enabled, the Resume icon, the dialogs used, the backdrop framing and what a new career resets are choices | `src/main_menu.c`, `src/main.c` | — |
| FE-02 | Quick Race: `UI_QRModeSelect.fng` (header 0x679CE5E6), `UI_QRTrackSelect.fng` (0x6AF70496; its pool of slots 0xF5FF3DBC around the master 0x1CF6F873) and `UI_QRCarSelect.fng` (0x6563A4D7, stat bars as the car lot's). Tracks: the 0x34201 records of GLOBALB with a race mode, a length and a TRACK_NAME_<id> text whose Paths<id>.bin is installed; the map picture is that track's TRACKMAP<id>.BIN, stored with an all-zero alpha and drawn opaque; Distance is the record's length (one lap on a circuit) in km. Cars: the records of the 0x34600 car table whose +0x844 is 0 (the 31 racing cars; the 15 traffic cars hold 2), which also keeps traffic cars out of the career's car lot. Settings: `UI_QRModeOptions.fng` (header 0xDE3BCB92) and `UI_QRTrackOptions.fng` (0x86F0A661), option lists laid out as `UI_Options.fng`, with the language texts Opponents, Difficulty, Catch Up, Laps, Traffic Level; laps are asked where the region table 0x3414C flags a circuit. Difficulty picks the easy / medium / hard skill of the GLOBALB career drivers (`race_ai_source.h`), which 93 of the 102 tracks have. Choices: which setting stands on which of the two screens and their place in the flow (after the mode, after the track), the defaults (all opponents, Medium, Catch Up on, 2 laps, Low traffic), 1 to 10 laps, 1 to 3 opponents (5 in the URL), traffic of 0 / 4 / 8 / 16 cars. Track Direction (0xA88FFEB4, Forward 0x9E4C4648 / Reverse 0x22F254AF) stands where the region's markers hold a BackwardStartingPosition grid: Circuit, Sprint, Street X, URL and Drag, 86 tracks; Drift ships none (`race_events_check --drive --reverse`: the whole field finishes on 84; on 4202 and 4203, which no career race uses, a car leaves the road, forward as well). The race then takes that grid, the lanes of `Routes<id>B.bin` and the 0x3414C outline turned round, and keeps its own best lap. The start and finish graphics are those of the direction driven (placement flags 0x04 forward, 0x08 backward). Further choices: the order of the modes, the mode's icon on every track slot, Best Lap from OpenUG2's own `laps.sav` (`src/lap_records.h`): the best lap of a circuit, the whole run elsewhere, from career and Quick Race alike, none for drifting, "--" without one, every car and track open from the start, the hidden loose 256 x 256 box over the button bar, the return to the track list 5 s after the result | data / choice | `src/main_menu.c`, `src/main.c`, `src/ugui/ugui_assets.c` | — |
| FE-03 | Customize: the car in `UI_QRCarSelect.fng` (header 0x61032CE5 "Customize Car Select", its Race Mode box hidden), the shop in `UI_ChooseCustomizeCategory.fng` (header 0x059710BD "Customize Car", icons SHOP_ICON_*, the shops' own names), then that shop's screens and room as in the career. Choices: this order of screens, everything open and free with no price shown, setups in OpenUG2's own `custom.sav` (garage.h's format) apart from the career's `garage.sav`. The filter in the screen's corner (language texts Stock Cars 0xE798A2F7, My Cars 0xE7AB43D3, Career Cars 0x8D0DAFEC) says how the car stands: bare, as customized, as the career has it; Delete (0x4100ADA8, question 0x367161F5) removes a customized one. Choices there: Up / Down or the arrows turn the filter, empty ones are passed over, Customize lists as Stock Cars those not customized yet, one setup per car, the place of the Delete button | data / choice | `src/main_menu.c`, `src/main.c`, `src/shop_ui.c` | — |
| FE-04 | Options, Audio / Gameplay / Player: label keys, profile fields, domains and defaults from docs/cleanroom-settings SPEC 5.2-5.4, in `UI_Options.fng` / `UI_PauseOptions.fng`, kept in the OPENUG2 profile. Rows only for what the engine does: Master, Sound Effects, Engine and Tire Volume; Speedometer Units, Race and Explore Map Mode; Gauges, Race Position, Lap Info, Score, Camera. Choices: the order of the rows, road and wind noise under Tire Volume, collisions and scraping under Sound Effects, KM/H until the page is first saved (retail: MPH in English), Super Far left out of Camera because only drift events use it | spec / choice | `src/options_menu.c`, `src/main.c`, `src/audio.c`, `src/hud.c` | — |
| FE-05 | Display, Resolution and Vsync: the row lists the retail six sizes plus 1280x720, 1600x900, 1920x1080, 2560x1440 and 3840x2160, those that fit the desktop, and the window's present size; it stops at both ends as the retail row does. The choice is kept as `OpenUG2_Width` / `OpenUG2_Height` beside the retail settings, whose `g_RacingResolution` has no wide sizes and stays as it is; `--resolution` wins for one run. Vsync is on until its own row is changed (`OpenUG2_VSync`): the retail presets of Level Of Detail all switch it off, which older files saved unchosen | choice | `src/main.c`, `src/options_menu.c`, `src/rhi_gl.c`, `src/rhi_vk.c` | — |
| REN-AA | Full Screen Anti-Aliasing: level 0 off, 1 = 4 samples, 2 = 8, as far as the device goes; the frame is drawn into a multisampled target and resolved for the window, copies and readbacks. On at 4 samples until the player sets it; captures stay at one sample unless `--msaa N` asks | the option, its key g_FSAALevel and the preset table are retail; the samples per level and the default are choices | `src/rhi_gl.c`, `src/main.c` | settings SPEC 4.2 |
| REN-DECAL | Car decal slices (material 0x02A05578: panel gaps, fuel cap, handles, badges) blended over the finished body with their own alpha instead of cut at half alpha, which lost the thin lines and broke others into dots | the soft alpha is in the shipped textures; the blend is inferred from it | `src/nfsu2.h`, `src/main.c` | — |
| SHOP-13 | On a turntable (shops, main menu) the car stands level on its wheels, whatever the slope and springs of the street it was driven in from; the room's light comes over the camera's left shoulder and casts the shadow, the same for every street | choice (the original light is not known; the level stance agrees with both original frames) | `src/main.c`, `src/render.c` | SHOP-12 |
| SHOP-12 | Shop preview cameras (`src/shop_cam.h`): the retail preset tables as Mert's local research recorded them from the shipped executable's data (STORE_KAMERA_ACILARI_LOKAL, 2 Dec 2026; PartCameraInfoTable 49 normal + 49 SUV rows of 42 parts and 7 animation presets, the Hummer engine row, 14 vinyl rows, the `sedans`/`suvs` whole-car rows; record layout after the notes' public reference, values read from the local file by the analyst; no code was read for this). The category carousel shows the whole-car row (the same measured frame: its pitch is that row's, not the 1.43 degrees of the Hydraulics row; the car stands rear-on in it, so what turns the turntable there is still open, and it stays at the row's turn); once a category is opened it takes its part's row (bumpers, skirt, hood, headlights, brakelights, engine, trunk audio, spoiler, exhaust, roof, wide body for kits, front wheel for rims, neon, headlight bulb, hydraulics, door style, NOS purge, window tint, base paint, rim paint, vinyl layer 0); performance, car lot and safe house the whole-car row; ESCALADE, HUMMER and NAVIGATOR the SUV rows, the Hummer's engine its own. Meaning of the fields, measured: the camera of an original PC frame (Car Specialties with Hydraulics highlighted, a frame Mert supplied) was solved from 20 points of the platform's own geometry (1.7 px rms). It stands at depth -3.90, 1.42 m over the floor, looks 0.67 degrees down through a 35.2 degree lens; the whole-car row gives -4, 1.3997, 0.71 degrees and 32 x 1.1. So XRot, Zoom, YRot are the eye and XEye, XLook, YEye the point it looks at, both (x, depth, height) in the platform's space, whose turntable DISC01 stands at (0, 5.4) with its top at 0.16; FoV is the horizontal lens in degrees through the main view's projection; TurntableRot turns the car on its turntable (270 front, 90 rear, 0 right side, 180 left side, as the door and quarter decal rows name their sides); FrontWheelRot steers the front wheels (degrees, + left). A console body shop frame agrees by eye. AnimTime, Focus and the animation rows are unused; moving between rows eases over about half a second. The shop view also no longer yields to the driving camera or its street clipping | data / choice (field reading) | `src/shop_cam.h`, `src/main.c`, `src/shop_ui.c` | — |
| SHOP-11 | Career races in free roam: the offered races are the open, not yet won events of the player's stage and earlier (0x34A11: mode +15, hidden +127, SUV +13, stages +24.. with direction in the low bit of +26 and laps at +27), at most the stage's cap per mode (0x34A18 +48..+52: circuit, drag, street X, drift, sprint); each waits at its own place in the city, the trigger its record names at +40 (type 13 of TRACKS/ROUTESL4RA/PathsFreeRoam.bin, chunk 0x3414A), one race at a place, entered within the trigger's 8 m square and 2.5 m around it; without that file on its track's start line (TRACKS/ROUTES*/TrackPosMarkersAll.bin, chunk 0x34146, 48-byte markers, ForwardStartLine or BackwardStartLine by the stage's direction bit) under the XEE_Event_<mode> look the global effect definitions give (MODE_ICON_* over the XE_RINGWAVEA ring wave); hidden events get no map icon. Enter beside it opens UI_EngageEventDialog (subject the race type, message TRACK_NAME_<id> and the stage); Accept starts the race with the event's lap field, and its win counts for that event. Choices: ring size and colour; after the race the car stands at the marker again, facing the road point of its trigger; a race on a track of another load region (L4RB drag, L4RC drift, L4RD drag, L4RF Street X, L4RG speedway; the track's start line is found in that region's TrackPosMarkersAll.bin) is offered in the free-roam city like the others, and Accept loads that region's STREAML4R* scene through the in-process track switch, races there, and after the result has shown for 5 s returns to the city beside the marker; the region openings (SMS_LOC_TEXT_*) do not move any barrier | data / choice | `src/shop.h`, `src/main.c`, `src/shop_ui.c` | — |
| SHOP-14 | URL events of two or three races (stages at +24.. of the event record): the races follow each other in one scene, each place earns points and the event is won by the standings after the last. Points 8, 6, 4, 3, 2, 1: read from the table in the original program (the [NFS wiki](https://nfs.fandom.com/wiki/Need_for_Speed:_Underground_2/Underground_Racing_League) gives fourth place 2). On equal totals the original gives the win to the player. Choices: cars still racing when the player crosses the line are placed by how far they have come, between opponents equal points go to the better place in the latest race, five seconds between races, the prize paid once for the final place, and the standings told in the race banner | original program / choice | `src/tournament.h`, `src/main.c` | — |
| SHOP-15 | Paint: the catalogue's own colours (type 48 of 0x34604: 60 gloss, 60 metallic, 30 pearlescent, 60 for rims; neon type 54, levels 1 and 2) on the 60 swatches of `UI_Paint.fng`, priced and locked by their level in groups 37 / 38 / 39 / 77 / 25. A stock car wears its record's first factory paint (+0x84C), which costs nothing. Choices: catalogue values over 255 drawn at 1.5 times, measured against an original frame (white body 205 there; 1.37 fits the whitest metallic, 1.7 the whitest gloss, and which it shows is not known); the finishes differ in colour only, not in shine; pulsing neon left out | data / measured / choice | `src/shop.h`, `src/main.c` | — |
| SHOP-16 | Vinyls: the car's own designs by the catalogue's 28 kinds with their pictures (`VINYL_GROUP_*`), words, levels and price groups 41-68, and three pages of the 60 vinyl colours for designs that take the player's. Choices: one design at a time (the original has four layers), white, black and red to begin with, colours free, a design drawn at the paint's 1.5 times | data / choice | `src/main.c`, `src/shop.h`, `src/shop_ui.c` | — |
| CAR-06 | The borrowed 350Z of a new career wears its preset (DDAY_PLAYER_CAR in 0x30220): green METAL_L2_COLOR10, ART_F_6 and medium black windows; it is stock again once it has gone back. The rivals with presets wear their paint and STREETREAPER. Bumpers, skirts, hood, head and tail lamps, spoiler and rims come from the same record's name hashes (+72 by slot) for her and for them; wide body, exhaust tip and roof scoop too. The carbon finish of a hood is not | data | `src/main.c` | — |
| RACE-01 | An opponent that has not moved on for a second and a half backs up to 7 m, turning towards the course, and plans again, three times at one place at the most; one that gave up (off the road, or no way on) is put back on the course at rest after three seconds when the player is over 60 m away, after six wherever, and from twelve on a little farther along. Wrecked drag cars stay out | choice (how the original frees its opponents is not known) | `src/ai.c` | — |
| CAR-08 | The career's timed drives (28 of 0x34A1B): 20 magazine covers opened by races won in a stage, 8 unique parts opened by outruns won in it (hood 4 in stage 2; engine or gearbox 3 and rims 6 in stage 3; spoiler 4, vinyl 6 and performance 9 in stage 4; performance 6 and wide body 11 in stage 5). A star at the start trigger, the call with the time, the place or shop to reach, and a cover's title and $500 are all from the records (0x34A16 for covers). Choices: 12 m counts as there; being late can be tried again from the star; a reward menu left without choosing keeps the star; performance runs give a level 3 engine or gearbox package, the only two modelled; a car with nothing left to give gets $500. A cover is the original's printed layer (named by MAGAZINES_SHOWCASE.BIN or MAGAZINES_FRONTEND.BIN) in `UI_ShowCase_Magazine` over the car as it stands in the street, from one fixed view of ours; the original lets the player set the picture up | data / choice | `src/challenge.h`, `src/main.c` | `make challenge-test` |
| CAR-09 | An outrun pays or costs i16 +2 of its stage's 0x34A18 record (100, 100, 250, 400). That the field is this amount is inferred from its size and from the message that says outruns win and lose bank | inferred | `src/challenge.h` | — |
| CAR-12 | Sponsors: each stage from the second on has five (0x34A18 +8), on the original's `UI_RewardsSponsor` screen at the first standstill of the stage. From 0x34A19: the signing bonus (+12), the bank for each URL win (+2, added to the race's own prize) and the three race modes asked for (+4), which agree with the texts of the language file. Only the races one's own sponsor asks for are offered, the first of each mode not taken; a filled contract gives a free car at the lot, as its text says. Read as signing bonus and URL bank by their size and the screen's labels; the u16 at +14 (0 to 275) is not known. DVD covers, which the contracts also ask for, are not in OpenUG2 and not asked for. That a contract can be put off is a choice | data / inferred / choice | `src/challenge.h`, `src/shop.h`, `src/main.c` | `make career-check` |
| CAR-11 | A race offer is a phone message: the text is one of the language file's for its kind (ENGAGE_CIRCUIT_RANDOM_1 to 18 and so on, ENGAGE_SPON_ for sponsor races), picked by the event; the sender is the only name the file gives for it, Simon. The subject line names the track and stage, which the original may not | data / choice | `src/main.c` (`career_race_call`) | — |
| CAR-10 | Rachel's text messages: the 0x34A17 rows with their conditions (events won, wins of a kind in a stage, seconds of free roam, first outrun won and lost, a drive opened), texts from the language file. Left out: DVD covers (by stars), the garage and sponsor messages, loading tips. The general texts of a drive are picked by its name | data / choice | `src/challenge.h`, `src/shop_ui.c` | — |
| RACE-02 | Career opponents from the event record: how many (+124: five in URL, three elsewhere, two in three hidden and sponsor drags, one in the last race), their skill from the event's own row instead of the first row on that track, and the car of a rival with one (preset name hash at +68 + 12n, looked up in 0x30220: Caleb's GTO, Nikki's Mustang GT, Tom's G35, Al's RX-8, Nigel's 3000GT, Marcus' Celica, Scott's TT; the hash of RANDOM elsewhere). Choices: RANDOM takes different installed racing cars, SUVs in SUV races only; a rival's preset paint, vinyl, parts and rims are used (CAR-06); RANDOM ones take any gloss or metallic paint | data / choice | `src/main.c`, `src/race_ai_source.h` | — |
| RACE-03 | Race opening films: looking into the original program established the local variant filters for race type, car count, human grid slots, direction masks, SUV events, hydraulics and two views, and the six-step multiplicative screen flash. Camera cuts and flash times come from the installed scene files. Looking into the original program also established that scene event tracks set bounce intensity and extension separately for each car and named wheel, with initially cleared corner values. This part reads those controls from the installed files and reuses the existing local version’s hydraulic travel and tilt approximation; it does not establish exact original motion. Looking into the original program also established that car effect events retain a per-car effect intensity until replaced. Film flame, burnout and fitted-player purge controls now come from the same installed event file and use the host effect renderers. Looking into the original program established that nitro sequences start a flame latch at twice the authored strength two film frames after the row and clear it at five, while burnout sequences expand into timed smoke values with a rise and a fade. Expanded and direct rows share their per-car latches, including overlapping sequences and short burnouts. Flame strength controls particle count rather than size or lifetime. The existing host particle lifetime and size interpretation is retained. The smoke value adds driven-wheel rotation; its relation to rendered smoke density remains unknown, so the existing rear-tyre emission gate is retained while sampling the original amounts. Torque reaches body physics accumulators, but its units and resulting motion remain unclear and it is still ignored. No purge part is invented for rivals. Choices: preserve the host countdown, network presentation and input handling; fall back to its previous camera flight when an opening cannot be prepared; apply the flash after the world pass. | original program / data / choice | `src/race_intro_host.h` | — |
| FE-06 | Pause menu while racing: Resume Race, Restart, Return to Explore Mode (career), Options and Quit from the entry catalogue, with its questions about lost progress. Restart drives the same race again from its grid and leaves a tournament's points alone; Return to Explore Mode ends the race unrecorded and stands the car at the race's marker. Once a race is decided Restart and Explore are gone | data (entries, texts) / choice (what follows) | `src/main.c`, `src/pause_entries.c` | — |
| SHOP-09 | Car Specialties categories beyond trunk audio and neon, named from GLOBALB's part-name pool and the language table: Headlights (Stock, Xenon, Bright White/Xenon/Red/Blue/Green/Purple/Yellow), Hydraulics (No, Lvl 1-3), Doors (Stock, Scissor, Suicide), Nitrous Purge (No; Type 1 all nozzles; Type 2 and 3 in eleven nozzle sets each), Window Tint (Stock plus Light, Medium, Dark, Dark Pearl colours), with the shipped `VISUAL_PART_*` icons. Tint colours read from the `WINDSHIELD_TINT_*` 0x135200 material records (three floats at payload +0x44, normalised), each pool name paired with the record of its level and colour (LIGHT = L1, MEDIUM = L1_M, DARK = L2, DARK PEARL = L3; coral = PINK, magenta = LAVENDER, purple = GRAPE). Effects: headlight colour multiplies the headlight pool; tint darkens and colours the windows; hydraulics bounce the body on the turntable; purge fires white smoke from the nozzles in the shop every 3 s. Doors: the parts named DOOR_LEFT/RIGHT, DOOR_PANEL_* and *_SIDE_MIRROR (not DOOR_SILL) turn on the turntable about a hinge taken from their own box, scissor 72 degrees up about the width axis at the front edge, suicide 66 degrees out about the vertical at the rear edge (hinge places and angles chosen; the retail door animation is not decoded). Prices 400 + 300 x level | names and tint records are retail data; the field at +0x44, the tint pairing, every effect and price are inferred or chosen | `src/main.c`, `src/shop.h`, `src/garage.h` | — |
| SHOP-05 | Marker particles from the region definitions (chunk 0x35021, 0x220-byte records named at +0x180): rate +0x34, lifetime +0x3c, speed along the placement's z axis +0x44, spread +0x48, vertical acceleration +0x84, four RGBA keys +0xa0 and four size keys +0xe0, the keys taken as evenly spaced; alpha keys read with 128 as opaque and SFX_SMOKE_A_CS brought from half to full scale (it peaks at 129 colour, 68 alpha); smoke blended and ring additive as their TPK blend bytes say; the smoke not sinking below the ring; icon fixed at 4.5 m | inferred (field meaning from the layout across 37 records, never from code); key timing, the 128 scale and the ground floor are choices | `src/shop.h`, `src/main.c` | — |
| CAR-13 | Race messages use UI_EngageRaceDialog with the course map, Race Type, Distance and Purse beside the message. The layout and distance rule were learned by looking into the original program and the player's own files: the first course's stored length is multiplied by the stored single-precision 0.000625 constant and shown to three decimal places; the units setting changes only the localized suffix. Missing data or artwork keeps the existing plain message | original program / player files | `src/race_message_map.h`, `src/shop_ui.c`, `src/main.c` | `make race-message-map-test` |
| SHOP-16 | Car-lot availability reads optional GLOBALB.BUN career chunk 0x34A1F as twelve-byte records: car hash, event reference A, event reference B. An independent installed-file check finds 24 unique installed car hashes and 46 nonzero references, all naming career events. Application choices: either won reference opens a car; zero in either column means no prerequisite; unlisted cars and absent, partial or oversized tables keep their prior availability. Existing ownership, current car, first-car choice, no-career runs and --unlock-all bypass these purchase locks. Cars with no prerequisite supported by the forward-only race offers also keep their old availability (three installed cars). Regional selection is unresolved. | data / choice | `src/shop.h`, `src/main.c` | — |

### Player profile storage and menu

Named profile directories, the 32-profile limit, the Create / Load / Delete arrangement,
the profile chooser, and retaining the legacy Player profile are application choices.
The legacy career, garage, lap, keyboard and pad locations and formats are unchanged;
new profiles use a directory below `profiles/` beside the legacy career save. No retail
career structure is interpreted. Profile loading validates all members before applying
live state. A failed load permits neither replacement nor deletion through the menu.

The authored `UI_ProfileManager.fng` carousel and `UI_VirtualKeyboard.fng` identities
(header name 0x42adb44c, entry name 0x5dfa6642, key parent GUID 0x1130e) are data-file
facts. The optional profile menu test checks them against installed assets without
opening a window. The existing upstream carousel icons and generic Yes / No sheet
are reused as application choices. This does not claim the original program's profile
workflow. Existing profile container encoding and pad binding rules remain the settings
backend's existing implementation and provenance; this change adds no retail fields.
No new third-party code or dependencies are introduced. SDL2, zlib, libpng, libcrypto
and the graphics libraries are already upstream dependencies.

## Not covered

Not audited: world, AI, rendering, audio, resource loading, `main.c` outside the sites above, and the
HUD/camera code paths not named here. Items marked `—` have no tagged site yet.

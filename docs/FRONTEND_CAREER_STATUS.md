# Frontend and career implementation evidence

Source audit: 9 November 2026, development baseline
`02e306a9092a208ba361aa128f40b64850dd7f37`.
This index separates the reviewed presentation rules, the independent
implementation and the remaining main-menu/career questions. It does not define
new retail behavior or provide replacement layouts.

## What the documents establish

| Subject | Evidence | Implementation consequence |
| --- | --- | --- |
| Authored screen presentation | [SPEC_GUI_ART sections 1 and 8](cleanroom-settings/SPEC_GUI_ART.md), approved in [REVIEW](cleanroom-settings/REVIEW.md) | Parse packages, bind their objects, resolve original textures/fonts and evaluate their scripts. Missing required art makes the affected presentation unavailable. |
| Coordinate composition and anchors | [SPEC_GUI_ART_AMEND1](cleanroom-settings/SPEC_GUI_ART_AMEND1.md), [tvg12](cleanroom-settings/test-vectors-gui/tvg12_frames.json) | Use the existing virtual-screen transform and sample authored anchors before scripts move them. The pause/options measurements do not establish main-menu geometry. |
| Display/options navigation | [SPEC_GUI sections 1 and 5](cleanroom-settings/SPEC_GUI.md), [CONTROLS_SPEC section 2](cleanroom-settings/CONTROLS_SPEC.md) | The documented Display/Customize routes can use existing state machines. The main-to-options link is explicitly marked inferred in CONTROLS_SPEC. |
| Main/career package identities | [FRONTEND_ASSETS](FRONTEND_ASSETS.md#screen-graph-evidence) | `UI_Main.fng`, `UI_StartCareer.fng`, `UI_CareerSelect.fng`, crib, lot and map names are observed package references. Their names alone do not establish navigation, unlock conditions or profile operations. |
| Localized labels | [FRONTEND_ASSETS](FRONTEND_ASSETS.md#localization-and-rendering-implications), [SPEC_GUI identifiers](cleanroom-settings/SPEC_GUI.md) | Resolve label hashes through the requested language table and resolve the package's font resource. A readable caption is not proof that its language lookup succeeded. |
| Profile/career boundary | [Settings SPEC sections 3 and 5](cleanroom-settings/SPEC.md), [GAME_FLOW](GAME_FLOW.md#open-verification-items) | Settings and profile-container operations exist. Career/garage payload regions and exact progression/save semantics remain opaque or unverified; do not assign them invented fields or counters. |

## Existing code to reuse

- `src/ugui/ugui_assets.c`: installation file selection and resource ownership.
- `src/ugui/ugui_fng.c`, `ugui_scene.c`: parsed objects, resources, responses,
  authored scripts and the application-message queue.
- `src/ugui/ugui_strtab.c`, `ugui_ffont.c`, `ugui_tex.c`: label, font and texture
  decoding. Their synthetic fixtures live under `tools/ugui_vectors`.
- `tools/ugui_demo_orig.c`: original-package inspection and application-bound
  icon-scroller preview. This viewer is not a career controller.
- `src/gui_view.c`, `gui_carousel.c`, `gui_dialog.c`, `gui_timing.c`: the reviewed
  pause/options binding, application property-write and transition machinery.
- `src/settings.c`: existing settings/profile container handling; opaque career
  bytes are preserved rather than interpreted.

The bitmap-font frontend in `src/frontend` is provisional. It is not a source
for retail menu appearance, starting-car choice, career state or save behavior.
The earlier asset inventory predates much of the current `ugui` implementation;
its suggestion to add another JDLZ/FNG index reader is already covered by these
modules.

## Reproduced language-source defect

Before this change, the asset walker accepted the first decodable string table
from any loaded bundle. Frontend/global bundles load before the requested
`LANGUAGES/<language>.bin[.bacc]`. An unrelated table could therefore replace the
requested language; even a valid zero-entry table set `have_strings` and
prevented the requested table from loading.

The synthetic installation test reproduces this with the approved font and
string-table fixtures, without retail data. It covers a conflicting shared
label, an empty shared table, explicit French selection, missing/malformed
selected files, a shared in-game table and an empty selected-file chunk before
a usable table.

The loader now accepts localization tables only from the requested language
file. Empty chunks do not prevent a later nonempty table in that file from
loading. Missing or unusable selected data leaves `have_strings` clear and logs
an explicit warning. Screen/texture/font discovery remains usable; successful
package discovery does not imply successful localization. This fixes a
reproducible source-selection defect; it does not establish the cause of any
particular retail-data failure.

Validation: `make ugui-test`. The test is
`test_assets_selected_language_source` in `tools/ugui_test_assets.inc`.

## Engine-side career state

`src/career.h` keeps a bank balance and per-event results (best place, wins,
starts) in `career.sav` beside `camera.cfg`. Finishing an authored event records
the result and banks a payout for first place; the free-roam HUD Bank shows the
balance. `--no-career` and every capture run except `--menu` ones leave it out. It is OpenUG2's own
state: payouts and the starting balance are guesses (`PROVENANCE.md` CAR-01..04),
nothing is read from or written to the retail profile's career region, and it
has no stages or unlocks yet. `make career-test` needs no game data.

Shops follow the retail flow with the authored packages, through the same
`gui_view` code as the pause menu (`src/shop_ui.c`): `UI_EngageShopDialog.fng`
asks to enter, a category carousel follows (`UI_ChooseCustomizeCategory`,
`UI_ChoosePaintCategory`, `UI_ChoosePerformanceCategory`, `UI_CareerCrib`) and
the items are browsed in `UI_GenericParts_Browser.fng` (body work, specialties,
paint, performance; its carousel is a pool of same-named slots), `UI_Rims_Browser.fng`
(rims) and `UI_CareerCarLot.fng` (one car at a time with its logo). Past the engage
dialog the street is replaced by the shop's own interior, the retail platform
scene `FRONTEND/PLATFORMS/<name>.BIN` (PartsShop01 for the Body Shop,
AudioShop01, PaintShop01, PerfShop01, CarLot01, Crib01): its solid list and
texture packs are loaded on entry, and every key those packs hold is passed to
the scene loader so each material slice resolves its own texture (a backdrop
alone lists 13). The car stands on the front turntable (DISC01). On the category
carousel the camera shows the whole car with the retail whole-car preset, as
measured in an original PC frame; once a category is
opened it is the retail preview preset of that category (PROVENANCE SHOP-12):
the car turns on its turntable to show that part (front for the front bumper and
headlights, rear for the exhaust and trunk audio, the steered wheel for rims),
the lens narrows or widens, and the view eases from one preset to the next;
SUVs use their own rows. The presets' eye and look-at points are places in the
room itself, so the room stands still round its turntable and only the car turns
(the meaning of the fields was solved from an original frame, PROVENANCE SHOP-12).
The Car Specialties room keeps its authored width (the backdrop's object scale,
0.46 across, is not applied: its floor and turntables only fit the unscaled
room), the room's prelight is drawn at twice the street gain,
and the turntable tops are drawn solid at their stored colour so the floor
and its reflection do not show through them (PROVENANCE SHOP-07). The PC button bar (`UI_PC_Help_Bar`: cash, Back,
Continue, Quit Game) sits under the shop screens except where a screen keeps the
bottom strip; the floors reflect the room (the room mirrored under the floor's
own glaze) unless Road Reflection Detail is off, and the room brightness is
fixed (no setting drives it; Over Bright is not implemented), and a fitted neon lights the turntable (SHOP-08). The bar's buttons
take the mouse: Back and Continue act as Escape and Enter, Quit Game asks the
in-game quit confirmation and OK ends the game (SHOP-10). Car Specialties also sells Headlights, Hydraulics, Doors, Nitrous
Purge and Window Tint (the retail names and icons); tint colours come from the
game's own tint material records, headlights recolour the beam, hydraulics and
purge show on the turntable, and every choice is kept per car in `garage.sav`.
Scissor and suicide doors open on the turntable (SHOP-09). Traffic, the HUD and the street are not drawn. In the car lot and the safe house the car under the cursor is
switched in on the turntable (the engine's in-process car switch, position
kept); leaving without buying or selecting it brings back the car you came in
with, and a switched car starts with its own look rather than the previous
car's paint and neon. The platform files hold only the room and the three
turntables; the two rear turntables stay empty. The car lot's ACCELERATION,
TOP SPEED and HANDLING bars come from each car's own drivetrain record: first-gear
peak wheel torque over mass, rev limit through the top gear, and the axles' peak
grip, scaled across the cars listed.
Icons are the shipped `VISUAL_PART_*`, `VISUAL_RIMS_BRAND_*`, `NEON_COLORn`,
`PERFORMANCE_*` and `SECONDARY_LOGO_*` textures. Shop positions and their world
markers come from the authored `XEE_Event_<KIND>` effect placements; the
marker smoke and ring follow the region's particle definitions (each shop's
own colours, rates and size keys; SmokeA streams from above the door onto the
ring along its placement axis). Purchases
spend the career balance and record ownership (`own` lines in `career.sav`);
installing drives the same requests as the developer menu. Kits and parts are
charged only once the engine has installed them; one it cannot attach costs
nothing and the browser says why. What the shops install is kept per car in
`garage.sav` (`src/garage.h`) and replayed when that car loads, and the last
driven car is chosen at start unless `--car` names one. Paint and rim-paint
colours use the `UI_Paint` swatch grid (PAINT_SWATCH_1..60 tinted per colour, the
authored highlight frame on the chosen one, its name and price fields). Engine and
transmission levels open in `UI_ChoosePerformancePackage`: the levels in its
carousel, one Package Contents line naming the package (the retail contents are
not decoded, so the other lines stay hidden), its price, and the car's own stat
bars; the upgrade-gain bars stay hidden because the gains are not known. The
browsers' vertical column lists the items as its pool of dots around the chosen
one in the U2_mini_icon_backing, with the arrows hidden at either end. In Car Specialties the neon colours open in `UI_CustomNeonMain` and trunk audio in `UI_ICEMAIN`; neither package has a price field, so the caption carries the name with its price or state. Prices come
from GLOBALB's career tables: performance packages list their retail parts and
cost their sum, Car Specialties options cost their catalogue level's price,
cars their stored Cost, and body pieces, rims, paint and vinyls their group's
level-1 price until our styles are tied to retail levels. Items the career
has not unlocked keep their icon with the package's own U2_OL_LockIcon over
the chosen slot (its Show / Hide scripts), show LOCKED in their price, and
cannot be bought; a category none of whose items for sale is open carries the
same lock where its package has one (the Graphics and Performance category
screens; `UI_ChooseCustomizeCategory`, used by the Body Shop and Car
Specialties, has no lock object in the PC data): a win counts for the open career
event of its track, a stage is passed with its last event (stage 1 with five
ordinary wins), and entering a shop finds it (`PROVENANCE.md` SHOP-02, SHOP-03; `--unlock-all` lifts the locks). The career's
open races wait in free roam on their start lines under the retail race marker
look (the mode icon over a ring wave) and on the map; Enter beside one opens
`UI_EngageEventDialog` with the track's retail name, and Accept starts it;
drag, drift, Street X and speedway races load their own region's scene and
come back to the city after the result (SHOP-11). `--shop-open -2` beside a race marker captures its dialog, `-1`
accepts it. `make shop-test` needs
no game data; `--shop-open N --shop-pick M` captures a screen.

The PC language files have a 16-byte string-table header; the reader accepted only
the 32-byte form, so every authored screen showed its English fallback texts. Both
forms are read now.

The minimum payload is checked against the selected form: 532 bytes for the PC
16-byte header, or 548 for the named 32-byte header, including the code-map
length and all 256 map entries. Small valid PC tables must not be rejected by
the named form's larger minimum. `test_compact_pc_string_table` covers a
one-entry table and an empty table using synthetic bytes. Local read-only
inspection of `/opt/nfsu2/LANGUAGES/English.bin` confirmed header `0x10` and
3,925 entries; the current loader resolves all 3,925. This is local validation,
separate from the sandbox collector's gameplay checks.

## Title, main menu and career start

The game opens on the front end (`src/main_menu.c`), built from the authored
packages through the same `gui_view` code as the shops (PROVENANCE FE-01):
`UG_LS_Splash.fng` (the title picture, "Press Enter Key"), then `UI_Main.fng`
and `UI_StartCareer.fng`. Both menus are the standard icon carousel
(`OPTION_1..10`, `OPTION_MASTER`, `ICON_TITLE`, scroll bar), bound by
`gv_carousel_bind`. The Main Menu lists Career, Quick Race, Online, Online LAN,
Customize, Profile Manager and Options with their `MAIN_ICON_*` icons and
language labels; Career, Quick Race, Customize and Options work, the others stay at the
carousel's disabled alpha and focus skips them. Options opens the pause menu's
option screens through the front-end packages (`UI_OptionsMain.fng`, then
`UI_Options.fng`, `UI_PC_Customize_Options.fng`, `UI_Options_PC_Controller.fng`)
over the same backdrop, with Quit Game and Back on the PC bar. Audio, Gameplay
and Player edit the player's profile (PROVENANCE FE-04). Resolution lists the window
sizes that fit the desktop and resizes the window at once (FE-05). With no saved graphics settings the screens
start from the first run's detected preset instead of zeros. The Career screen lists Resume
Career (when a career is saved), Start New Career and Load Career (disabled: the
engine keeps no profiles). Escape goes back; on the Main Menu it asks
"Are you sure you want to quit?", and Start New Career over a saved career asks
"Overwrite Existing Save Game?" (both `GenericDialog_SMALL`, Yes / No). The PC
button bar sits under both menus (Continue and Quit Game; Back on the Career
screen). Behind the menus the car stands on its turntable in the retail
`FRONTEND/PLATFORMS/Showroom.BIN` room, framed by the whole-car shop preset.

Quick Race goes through `UI_QRModeSelect.fng`, `UI_QRModeOptions.fng` (opponents,
difficulty, catch up), `UI_QRTrackSelect.fng`, `UI_QRTrackOptions.fng` (laps on a
circuit, track direction, traffic level where the mode has traffic; passed over when neither applies)
and `UI_QRCarSelect.fng` (PROVENANCE FE-02). The settings last until the game is
closed and touch no career race. The list's Best Lap comes from `laps.sav`, kept
beside `career.sav` for every finished lap or run except drifting. The tracks are the named race events of
GLOBALB whose routes are installed, across all regions; each shows its own
`TRACKS/TRACKMAP<id>.BIN` picture, type and length. The car under the cursor
stands on the turntable, with its stored setup when it has one. A race in another
region loads that region's scene first. Nothing is recorded or paid; after the
result has shown for 5 s, or on Quit to Main Menu, the career's car and place come
back.

Customize (PROVENANCE FE-03) picks a car, then a shop, and opens that shop's own
screens with every part open and free. What is fitted is kept in `custom.sav` and
worn in the front end and in Quick Race only (their filter My Cars; Stock Cars and
Career Cars stand bare and as the career has them). Delete removes a setup; the career's car, cash and
`garage.sav` are not touched.

Resume Career goes to the city where the car stands. Start New Career empties
`career.sav` and `garage.sav` and starts the opening at the start of the city:
Rachel's 350Z is borrowed, the GPS leads to the nearest car lot, and that lot
offers the six starting cars free. Leaving it without one brings the retail
"Rachel needs her car back" message; choosing one makes it the player's and ends
the loan (PROVENANCE CAR-05). Quit to Main Menu in the pause menu (a race in progress ends
unrecorded) and Quit Game in a shop come back to the Main Menu. `--no-menu`
starts in free roam as before; captures skip the front end unless `--menu N`
(0 title, 1 main menu, 2 career) asks for a screen, and `--menu-keys` then
presses l / r / u / d / e(nter) / b(ack), one every 10 frames.

Messages from Rachel and the shops arrive while driving about: an envelope lights
beside the phone at the top left, and Read SMS (Tab) opens the newest unread one
in `UI_EngageMessageDialog`, or the list of them all in `UI_SMS_Mailbox`. Some
tell of a star on the map (PROVENANCE CAR-08): stopping there and pressing Enter
Race brings a call that gives so much time to reach a photographer, for a
magazine cover and $500, or a shop, for one of its unique parts. Late, the drive
can be tried again. Unique parts are locked everywhere else in the career.

From the second stage on a sponsor is chosen on `UI_RewardsSponsor`: it pays on
signing and for URL wins, and picks three of the stage's sponsor races
(PROVENANCE CAR-12).

Still open: the rest of the opening (the airport start, the garage and the
first races as authored events), setting up a cover's picture, DVD covers, profiles, and the
retail front-end music and camera animation.

`GAME_FLOW` remains a gameplay research reference. Its reported event inventories
are not decoded unlock counters, and its opening-car/district information is not
an implementation contract for these screen transitions.

Local inspection can use the game's existing capture mode with a read-only
installation, for example on ug2-ctl:

```sh
xvfb-run -a env LIBGL_ALWAYS_SOFTWARE=1 ./nfsu2 /opt/nfsu2 --no-career \
  --menu 1 --resolution 640x480 --frames 60 --shot /tmp/frontend-main.png
```

`--menu 0` selects the title and `--menu 2` the career menu. Full sandbox
comparisons still use the collector's reviewed entries. A frontend collector
entry must be added explicitly; retain the game executable, gameplay scene
names and result meanings of the current entries.

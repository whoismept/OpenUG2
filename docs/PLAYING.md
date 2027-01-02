# Playing OpenUG2

Use a legally acquired Underground 2 installation. Pass the directory
containing `CARS`, `TRACKS`, and `GLOBAL` to `--path`. Quote paths with spaces.
The [desktop test-build guide](TEST_BUILDS.md) covers downloaded previews.
They use the executable name `openug2` or `openug2.exe`.

## Build from source

The desktop build needs a C and C++ compiler, GNU Make, SDL2, OpenGL, zlib,
libpng, OpenSSL/libcrypto, `pkg-config`, and `xxd`. On Windows, use the
[MSYS2 UCRT64 instructions](WINDOWS.md).

On Debian or Ubuntu:

```sh
sudo apt install build-essential pkg-config libsdl2-dev zlib1g-dev libpng-dev libssl-dev libgl-dev xxd
```

On macOS, install the Xcode Command Line Tools, then run:

```sh
brew install sdl2 zlib libpng openssl@3 pkgconf
```

Check that `xxd` is on your PATH. On Arch Linux, the SDL2 headers and
`sdl2-config` are provided by [sdl2-compat](https://archlinux.org/packages/extra/x86_64/sdl2-compat/).
If you do not already have `xxd`, use [tinyxxd](https://archlinux.org/packages/extra/x86_64/tinyxxd/).

From a checkout of `development`, run:

```sh
make debug
./nfsu2 --path "/path/to/Underground 2" --hud
```

`make debug` includes the developer menu. Plain `make` builds the desktop
game with the same executable name. `make gles` targets OpenGL ES 2.0 and
needs target SDL2, zlib and GLES2 development libraries when cross-compiling.
See [Contributing](../CONTRIBUTING.md) for updating an existing checkout.

## Title and main menu

The game opens on the original title picture. Press Enter for the Main Menu, then
choose **Career**: **Resume Career** goes on with the saved career, **Start New
Career** begins again with an empty bank and garage (it asks before it overwrites a
saved career): you start in Rachel's borrowed 350Z, follow the arrow to the car lot
and choose your first car there, free. **Quick Race** races any of the game's tracks in any
car: choose the mode, the opponents and their difficulty, the track, its laps, direction and traffic, and the car. It leaves the career alone, and the
track list comes back after the result. **Customize** fits any car out in the four shops for free;
Quick Race then offers it under My Cars, beside Stock Cars and Career Cars (Up / Down changes the filter),
and the career's cars stay as they are. Delete removes a customized car. **Options** opens the same Audio, Display, Gameplay, Player
and Controls screens as the pause menu (volumes, speedometer units, map modes, which gauges to show, the camera);
Full Screen Anti-Aliasing works at once (4 samples per pixel by default, `--msaa N`
for one run). The other
Main Menu entries are shown dimmed until their modes exist. Escape goes back; on the Main Menu it asks to quit.
**Quit to Main Menu** in the pause menu, and Quit Game in a shop, come back here.
`--no-menu` starts straight in free roam.

## Player profiles

Profile Manager on the Main Menu creates, loads and deletes named profiles. Career's
Load Career opens the same chooser. Type a name and press Enter, or use the authored
keyboard with the arrows and Done. Load a profile before starting or resuming its career.
Each new profile keeps its career, garage, customized cars, controls and best laps separately.

Player uses the existing saves and controls in their original locations, so an older
version still finds them. The last successfully selected profile is loaded at startup when its files are readable. To delete another profile,
load a different one first, then choose Delete and answer Yes; No is selected initially.
Player is retained for compatibility. A profile with unreadable saves cannot be loaded
or deleted through the menu. Names use up to 15 printable ASCII characters; Windows
device names and names differing only in letter case are refused.

## Pick a car or start a race

With no track option, OpenUG2 starts in free roam on `STREAML4RA`, after the main
menu. The asset HUD
and the stock drivetrain are on by default; `--no-hud` and `--no-drivetrain`
turn them off.

```sh
./nfsu2 --path "/path/to/Underground 2" --car MIATA
./nfsu2 --path "/path/to/Underground 2" --track STREAML4RA --event 4083
./nfsu2 --path "/path/to/Underground 2" --track STREAML4RB --event 4201
```

Event 4083 is a circuit race. Event 4201 is a drag race. Specify the race
region with `--track`. For a closed-loop path directly, use
`--track STREAML4RA --circuit ROUTESL4RA/Paths4175.bin`.

- `--car NAME` selects a folder under `CARS`.
- `--hud-mph` displays speed in MPH. `--hud-fit 4:3` centres the HUD in a 4:3 frame.
  See [widescreen HUD](HUD_WIDESCREEN.md).
- The minimap is the original game's. `--map-detail 4096` bakes a sharper one. See [baked maps](DEVELOPER_GUIDE.md#baked-city-map).
- `--camera 0` through `--camera 4` choose a starting view. See [camera controls](CAMERA.md).
- The [stock drivetrain model](DRIVETRAIN.md) is on by default; `--no-drivetrain`
  uses the classic physics.
- Winning a race event adds prize money to the Bank shown in free roam. The
  balance is kept in `career.sav` in the config folder; `--no-career` turns it off.
- Messages: an envelope by the phone at the top left means Rachel or a shop has written; press the
  Read SMS key (Tab). When one tells of a star on the map, stop at it, press Enter Race and take the
  call: reach the photographer in time for a magazine cover and $500, or the shop for a unique part.
  Outruns won open the unique parts; they also pay, and losing one costs as much.
- Sponsors: from the second stage on, stop anywhere to be shown the stage's five contracts (Left and Right;
  Up and Down move through the terms). Each pays at once, adds to every URL win and asks for three
  races of its own; the stage's end brings a free car at the car lot.
- Shops show on the minimap and in front of their doors as the original marks them:
  the shop's icon over a ring wave in coloured smoke. Stop in the ring and press the
  Enter Race key, then Enter Shop: the car moves into the shop's interior. Left and Right move along the carousel, Enter
  buys or installs, Escape goes back. Each item is paid for once; owned items
  install for free. What you install stays on the car in `garage.sav`, and the
  game starts with the car you drove last unless `--car` names one. Engine and
  transmission upgrades only change the car with `--no-drivetrain`.
- The headlights use the original game's projected pool on the road.
  `--lighting modern` switches to the per-pixel beams with shadows.
- `--help` shows the command syntax. Select a single region for driving.
  `--track ALL` is a diagnostic mode.

## Continue from a save of the original game

`./nfsu2 DATA --import-save FILE` starts a career with the money and bought cars of a PC save.
The game keeps it in the Windows user folder, in `AppData/Local/NFS Underground 2/NAME/NAME`. Race
results, parts and paint do not come over. The save itself is only read. An existing OpenUG2 career
is never replaced: move `career.sav` and `garage.sav` away first. Use the option once.

## More controls

The [README](../README.md#controls) lists the driving basics. In drag races
you change gear yourself: Left Shift (or `;`) shifts up and Left Ctrl (or `.`) shifts down, and
Left / Right change lane instead of steering. Shift at the red line for a Perfect Shift; too long past it heats the
engine and then blows it. Hitting a wall, a pillar or traffic hard ends the race, brushing a rival does not.
Nitrous comes from the Performance shop in three sizes. Hold it on the throttle; the gauge shows what is left, a race
starts with a full bottle, and style points and time fill it again. In drift events
the car slides: hold the throttle and steer to keep the angle, let go to straighten up, steer the other way to
swing over, or tap the handbrake to start. Touching a wall or a car loses the points of the running slide. The Player options also offer Manual transmission
for ordinary driving; use the configured Shift Up and Shift Down controls. Hold the
right mouse button to look around.
`L` toggles high beam and `J` flashes the headlights.

In the pause menu, use the arrow keys and Enter. On a controller, Start
pauses or resumes, the D-pad navigates, A selects, and B goes back. Where
available, open **Options → Controls** to change bindings.

A controller SDL recognises drives with these defaults (Xbox names):

| Control | Action |
| --- | --- |
| RT / LT | Accelerate / brake and reverse, by how far they are pulled |
| Left stick or D-pad left / right | Steer |
| A / B | Nitrous / handbrake |
| X | Enter Race: shops, races, calls and outruns |
| Y / press the right stick | Change camera / look back |
| RB / LB | Shift up / down |
| View (Back) | Read SMS |
| Menu (Start) | Pause |

Bindings saved earlier are kept; **Reset Keys To Default** in the Controls menu
loads these. On a pad with more than six axes the triggers only work as on/off
buttons. Where there are no usable triggers, B accelerates, A brakes and Back is
nitrous.
A few old pads keep the layout the original game had for them.

## Developer menu (ImGui)

Press `1` in a debug build to open the **NFSU2 Master Inspector**. Add
`--devui` to open it at launch.

- **Modification** previews parts, wheels, paint, vinyls, neon, and performance
  settings. Stop before swapping parts. The [customization guide](VEHICLE_CUSTOMIZATION.md)
  describes the shop tabs and preview limits.
- **Vehicle Diagnostics** and **Lighting & Environment** show vehicle setup,
  camera, weather, and lighting controls.
- **World & Entities** and **Navigation & Races** show traffic, routes, and
  events. **Engine Telemetry** shows frame timing and scene counts.
- **Placement Marks** uses `F9` to mark a problem and `F10` to mark its expected
  position. Marks can be copied or exported to `placement_marks.txt`.
- **Race Log** records race telemetry. Press `.` to mark a problem during a run.

`F6` cycles rims and `K` cycles body kits. `F` enables the free camera.
In free flight use WASD, `Q` / `E` for height, and Shift for speed.

## Take a screenshot

```sh
./nfsu2 --path "/path/to/Underground 2" --car SKYLINE --hud --resolution 1280x720 --shot preview.png
```

The default resolution is 1920×1080. `--shot` writes a PNG from a hidden
window and exits. The log reports the actual drawable size. Add `--devui`
with a debug build to capture the inspector.

See the [map editor guide](../tools/MAP_EDITOR.md) for the separate map editing
tool and [texture overrides](TEXTURE_OVERRIDES.md) for loading your own DDS
replacements. For implementation and diagnostics, use the
[developer guide](DEVELOPER_GUIDE.md).

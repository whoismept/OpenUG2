# Desktop builds

Packages for Windows, Linux and macOS are under [Releases](https://github.com/whoismept/OpenUG2/releases), made from `main` as
[RELEASING.md](RELEASING.md) describes. `openug2 --version` tells which one you have.

These are **test builds**, not a claim of stable gameplay or GPU compatibility.
All primary binaries include **DebugUI**. No original game data is included;
you supply your own Underground 2 directory containing `CARS/`, `TRACKS/`, and
`GLOBAL/` through `--path`. Preserve the complete extracted package layout.

## Windows

See [WINDOWS.md](WINDOWS.md) for installation, runtime dependencies
and PowerShell commands. Runtime DLLs and their licenses are included. From the
extracted directory:

```powershell
.\openug2.exe --path "YOUR_GAME_DATA_DIRECTORY" --hud --devui
```

## macOS 15 or newer

Choose **arm64** for Apple Silicon, **x86_64** for Intel. Extract the `.tar.gz`.
In Terminal, enter the extracted directory:

```sh
./openug2 --path "/path/to/your/game/data" --hud --devui
```

SDL2, SDL3 (needed by SDL2 compatibility builds), libpng and libcrypto are
bundled under `lib/`, with relative dependency
paths and licenses. Homebrew is not needed to run the package. This initial
package is a command-line executable, not a `.app` installer; it is ad-hoc
signed, not Apple Developer ID signed or notarized. Follow macOS's normal
approval flow only after verifying the download came from this repository;
do not disable Gatekeeper globally.

## Linux x86_64 and arm64

The binaries are built on Ubuntu 22.04 (glibc 2.35) and are intended for compatible
distributions with working OpenGL drivers. It is not an AppImage and
does not bundle glibc or system graphics libraries. Install the runtime libraries
before launching. On Ubuntu 22.04:

```sh
sudo apt-get install libsdl2-2.0-0 libpng16-16 libssl3 zlib1g libgl1
```

On Ubuntu 24.04, the PNG/OpenSSL package names are `libpng16-16t64` and
`libssl3t64`. On Arch Linux, install `sdl2-compat`, `libpng`, `openssl`, `zlib`,
`libglvnd`, and the graphics driver appropriate to your GPU. Other distributions
need equivalent SDL2, PNG16, crypto3, zlib and OpenGL runtime libraries.
Extract the `.tar.gz`, enter its directory, and run:

```sh
./openug2 --path "/path/to/your/game/data" --hud --devui
```

Use `ldd ./openug2` to identify a missing runtime library. `BUILD.txt` records the
source revision; `RUNTIME-LIBRARIES.txt` records the build host's linkage.
Automated tests use Mesa software rendering, not your GPU.

## What to test and report

1. Start the OpenGL binary with your data directory. Check the world, car, HUD,
   and **1** to open/close DebugUI.
2. Take a repeatable capture:
   `./openug2 --path "DATA" --resolution 1280x720 --frames 1 --shot opengl.png`.
3. Include `BUILD.txt`, OS/CPU architecture, GPU/driver version, console output,
   and screenshots with your report. Never upload the original game assets.

CI proves compilation and the listed automated tests. Hardware rendering,
controller behavior, and real gameplay still require user testing. A stable
release should follow those reports, rather than treating a successful build
as proof that every supported machine works.

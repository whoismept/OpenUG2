#!/usr/bin/env bash
# One system's release package: install what it needs, build, test without game data, pack, and start the packed program.
#   release_build.sh deps    on the release machines only: installs packages
#   release_build.sh build   needs OPENUG2_VERSION; leaves build/OpenUG2-<system>-<arch>.{tar.gz,zip}
set -euo pipefail
cd "$(dirname "$0")/.."
system=$(uname -s)
jobs=$(getconf _NPROCESSORS_ONLN 2>/dev/null || echo 2)

deps() {
    case $system in
        Linux)
            export DEBIAN_FRONTEND=noninteractive
            apt-get update
            apt-get install -y --no-install-recommends build-essential pkg-config ca-certificates python3 xxd \
                libsdl2-dev zlib1g-dev libpng-dev libssl-dev libgl1-mesa-dev xvfb xauth libgl1-mesa-dri ;;
        Darwin) brew install sdl2 sdl3 libpng openssl@3 pkgconf ;;
        *) echo 'On Windows the workflow installs the MSYS2 packages.' ;;
    esac
}

build() {
    [[ ${OPENUG2_VERSION:?} =~ ^v[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "Not a version: $OPENUG2_VERSION" >&2; exit 1; }
    export OPENUG2_VERSION
    local tools=()
    [[ ${MSYSTEM:-} != CLANGARM64 ]] || tools=(CC=clang CXX=clang++)
    make -j"$jobs" debug ${tools[@]+"${tools[@]}"}
    # None of these needs game data. One at a time: several write the same file under build/.
    make check-gl resource-map-test dir-scan-test hud-race-test drivetrain-test data-path-cli-test ${tools[@]+"${tools[@]}"}
    local unpacked=build/unpacked program=openug2 archive
    rm -rf "$unpacked"; mkdir -p "$unpacked"
    case $system in
        Linux)
            xvfb-run -a env LIBGL_ALWAYS_SOFTWARE=1 make rhi-frame-test hud-caller-state-test
            bash tools/package_linux.sh ;;
        Darwin)
            python3 -m unittest discover -s tools -p package_macos_test.py
            python3 tools/package_macos.py --revision "$(git rev-parse HEAD)" --extra-library "$(brew --prefix sdl3)/lib/libSDL3.dylib" ;;
        *)
            bash tools/package_windows.sh
            local arch=x86_64 stage=build/windows-${MSYSTEM,,}
            [[ $MSYSTEM != CLANGARM64 ]] || arch=arm64
            program=openug2.exe
            mv "$stage" "build/OpenUG2-windows-$arch"
            (cd build && zip -qr "OpenUG2-windows-$arch.zip" "OpenUG2-windows-$arch") ;;
    esac
    # What people download, unpacked somewhere else, must know its version and find a data folder.
    archive=$(find build -maxdepth 1 -type f -name 'OpenUG2-*')
    [[ $(wc -l <<< "$archive") == 1 ]] || { echo "Expected one archive: $archive" >&2; exit 1; }
    case $archive in *.zip) unzip -q "$archive" -d "$unpacked" ;; *) tar -xzf "$archive" -C "$unpacked" ;; esac
    program=$(find "$unpacked" -name "$program" -type f)
    [[ $("$program" --version | tr -d '\r') == "OpenUG2 $OPENUG2_VERSION" ]] || { echo 'The packed program names another version.' >&2; exit 1; }
    sh tools/data_path_cli_test.sh "$program"
    echo "Ready: $archive"
}

case ${1:-} in deps) deps ;; build) build ;; *) echo 'Usage: release_build.sh deps|build' >&2; exit 2 ;; esac

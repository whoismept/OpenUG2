#!/usr/bin/env bash
# Fetch the pinned SDL2 and libpng sources into android/build/deps; Gradle builds them with the game.
# The same versions as the iOS build. Needs git and network access.
set -euo pipefail

SDL_TAG=release-2.32.10
SDL_SHA=5d249570393f7a37e037abf22cd6012a4cc56a71
PNG_TAG=v1.6.59
PNG_SHA=cd952f49f95bb27154ae77dbb103032d95f6e580

DEPS="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)/build/deps"
mkdir -p "$DEPS"

fetch() { # name url tag sha
    local dir="$DEPS/$1" got
    if [ ! -d "$dir/.git" ]; then
        git clone --depth 1 --branch "$3" "$2" "$dir"
    fi
    got="$(git -C "$dir" rev-parse HEAD)"
    if [ "$got" != "$4" ]; then
        echo "error: $1 $3 is $got, expected $4" >&2
        exit 1
    fi
}

fetch SDL2 https://github.com/libsdl-org/SDL.git "$SDL_TAG" "$SDL_SHA"
fetch libpng https://github.com/pnggroup/libpng.git "$PNG_TAG" "$PNG_SHA"
echo "dependencies ready in $DEPS"

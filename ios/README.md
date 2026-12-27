# iPhone and iPad build

Experimental arm64 build for iOS/iPadOS 16 or later.
**This branch has not yet been run on a device.**
Supply game data from your own PC copy of Need for Speed: Underground 2.

## Build

Use a Mac with Xcode and its iOS SDK, CMake, Ninja, Python 3 and XcodeGen.
Select the Xcode installation with `xcode-select` if necessary.
From the repository root:

```sh
bash ios/build-deps.sh
make src/generated_shaders.h src/generated_world_debug_shaders.h
python3 ios/tools/make_icon.py ios/Resources/Assets.xcassets/AppIcon.appiconset/AppIcon-1024.png
(cd ios && xcodegen generate)
open ios/OpenUG2.xcodeproj
```

The dependency script downloads pinned SDL2 and libpng sources when absent,
then builds static device libraries. Generated dependencies and the project
are local build products. There is no simulator dependency build.

In Xcode select the OpenUG2 target and your connected iPhone or iPad.
Under Signing & Capabilities select your development signing account and
replace `com.example.openug2` with your own unique bundle identifier.
Set Version and Build values, allow Xcode to create a development provisioning
profile, then build and run.

## Game data

Launch once to expose Documents through Files or Finder file sharing.
Copy your PC installation folder, renamed `NFSU2`, into Documents.
Keep `TRACKS`, `CARS` and `GLOBAL` intact. Return and tap **Check again**.
Startup checks Documents/NFSU2, Documents and visible immediate subfolders,
matching required filenames without regard to case. This checks only a few
required files, not the complete installation.
Settings and profiles use Application Support.

## Controls and device validation

Touch controls default on; `--no-touch` disables them. Controllers can be
connected or removed after launch. Landscape and a bounded drawable scale
are requested. Rendering waits while the app is in the background.

`N2_IOS` requires `N2_GLES`. Rendering uses SDL's UIKit framebuffer and binds
its colour renderbuffer before presentation. GLES depth copies remain
unsupported; road reflections use the existing GLES fallback.

A device is still needed to verify visible drawing and presentation,
rotation and drawable resizing, safe areas, touch/controller input,
suspend/resume, audio interruptions, memory use and performance.
The Mac dependency build, Xcode compilation, signing and installation
also remain unverified.

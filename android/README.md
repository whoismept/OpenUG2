# Android build

A starting point for an arm64 build on Android 5 (API 21) or later.
**It has not been built with the Android SDK or run on a device yet.**
Supply game data from your own PC copy of Need for Speed: Underground 2.

## Build

Use Android Studio (or Gradle 8.9 or later with JDK 17), with SDK platform 35,
NDK 27.2.12479018 and CMake 3.22.1 from its SDK manager. From the repository root,
on Linux or macOS:

```sh
bash android/build-deps.sh
make src/generated_shaders.h src/generated_world_debug_shaders.h
```

The script downloads the same pinned SDL2 and libpng sources as the iOS build.
Then open the `android` folder in Android Studio and run `app`, or use
`cd android && gradle assembleDebug`. There is no Gradle wrapper in the repository.
Replace `com.example.openug2` in `app/build.gradle` with your own application id
before you give the app to anyone.

## Game data

Start the app once: it says which folder to use. Copy the PC installation folder there,
renamed `NFSU2`, with `TRACKS`, `CARS` and `GLOBAL` intact, then tap **Check again**. For example:

```sh
adb push NFSU2 /sdcard/Android/data/com.example.openug2/files/
```

Startup checks only a few required files, not the complete installation. The app needs no
storage permission. Settings, profiles and the career are in its private storage, and
uninstalling the app deletes both. What the game prints goes to `openug2.log` beside `NFSU2`.

## Parts

- `app/CMakeLists.txt` builds `libmain.so` from the Makefile's source files with `N2_GLES` and `N2_ANDROID`.
- `platform_android.c` finds the data and sets the folders; its hooks are in `src/platform_android.h`.
- Touch controls are on by default. Controllers can be connected or removed after launch.
- `app/src/main/java` holds only a small subclass of SDL's own activity.

## Checks without a device

- `make android-check` compares the CMake sources with the Makefile and checks the manifest and the pinned versions.
- `make android-host` compiles the same code path on Linux. It runs there too:
  `OPENUG2_ANDROID_FILES=/folder/holding/NFSU2 ./build/nfsu2-android-host`

Still open: the first real build, drawing and speed on phones (many have no DXT textures, so
those are unpacked and take more memory), rotation, suspend and resume, audio, touch, and a signed release.

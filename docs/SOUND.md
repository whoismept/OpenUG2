# Menu sound playback

Menu interactions play samples from the player's own
`SOUND/GLOBAL/FE_COMMON_MB.abk`. No audio data is included. Missing banks,
unsupported samples or unavailable audio devices leave menus silent. The
existing engine and driving effects keep their current behavior. Ordinary
headless captures do not initialize the menu bus.

Files over 64 MiB are rejected before allocation.
The bank reader recognizes ABKC / BNKl containers and bounded PT tag lists,
and decodes mono EA-XA ADPCM, including raw predictor-reset frames. Unsupported
channel counts and codecs are reported as undecodable. The mixer resamples
with linear interpolation and adds saturated mono s16 samples into the existing
SDL callback. It performs no file access or allocation during rendering.

The menu models publish successful moves, activation, Back and refused input
through an optional observer. Opening or repainting a screen does not generate
a sound. Keyboard, controller and existing pointer activation paths share the
same models. Navigation at an unchanged carousel edge stays silent.

Sample roles are inferred from measurements of duration, level and timbre;
they are not a verified reconstruction of the original event dispatch table.
Indices below are zero-based in the bank reader's order. Gains and debounce
windows are playback choices, not recovered program constants.

| Role | Sample | Gain | Debounce (ms) |
| --- | ---: | ---: | ---: |
| Move | 14 | 0.55 | 70 |
| Accept | 9 | 0.60 | 120 |
| Back | 8 | 0.60 | 120 |
| Refused | 13 | 0.85 | 250 |

A different interaction interrupts the old click, so Back or Refused can be
heard during fast navigation. Repeated interactions obey the debounce window.
The queue holds at most 15 pending events and drops the newest on overflow.
Screen transitions and dialog lifecycle events have no playback hooks.

`audio_menu_start` installs the observer after device initialization.
`audio_menu_stop` removes it and releases the clips before device closure.
The game thread locks the SDL device for event publication and volume changes;
the callback owns rendering. Pause freezes driving audio while the callback continues menu playback.
Clips remain alive until the callback no longer has access to them. The menu bus is independent of any music mixer.

Menu sounds follow the active profile’s Master and Sound Effects levels.
Where enabled, collision and shift sounds follow those levels; skid and road
sounds follow Master and Tire. `audio_menu_volume`
provides an additional menu gain, clamped to 0..1. Muting drains the menu queue
and stops active voices.

Origin: the bank layout, PT fields and mono decoder derive from observations
of sound data and the existing engine decoder. Menu indices derive from
measurements of decoded clips; their role assignments are inferred. The
observer, queue, resampling, gain policy and SDL locking are implementation
choices. No original-program tables, disassembly or program structure are
included. No third-party code or new library dependency is introduced; SDL2
is already used by upstream.

## Cars and surroundings

`src/engine_voice.h` picks a car's engine recording, `src/rival_sounds_host.h` plays the other cars' engines and nitrous by
distance, `src/ambience_host.h` the turbo, wind, rain and traffic; the game feeds them once a frame from
`src/rival_sounds_frame.h`. Sources and choices: PROVENANCE ENG-SOUND-01 and ENV-SOUND-01. `make engine-voice-test
turbo-state-test rival-sounds-test DATA=...` prints and checks the levels without an audio device.

Synthetic checks, requiring no game files:

```
make -j2 sfx-bank-test sfx-play-test sfx-fe-test gui-nav-test
make sfx-audio-test
```

The bank test checks malformed/truncated inputs and made-up raw/ADPCM data;
the player test checks mixing, resampling and handle lifetime. The menu test
checks mapped samples, interruption, gain, mute, overflow and timing at 8 and
48 kHz. The navigation test checks model notifications without graphics. The audio test
uses SDL's dummy driver to exercise callback and clip lifetime across four
device starts and stops.

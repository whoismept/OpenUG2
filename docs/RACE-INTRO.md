# Race-start scenes

Interactive authored events play their camera and car paths before the existing
180-tick countdown. A fresh key, controller or joystick button, direction edge,
mouse button or touch skips the scene and consumes that press. The gameplay HUD
returns for the countdown. There is no new setting.

The module owns its decoded data and holds no car pointers. Car paths affect
presentation only; physics and grid placement remain upstream's responsibility.
Pausing simulation stops scene time. Starting another event resets the scene;
leaving the start state, opening the main menu or entering a shop stops its view.
Missing, unsupported or damaged files introduce no fallback delay. Captures,
audits and explicit `--frames` commands retain the existing flow.

`make race-intro-test nis-anim-test flyover-test` uses invented in-memory assets.
It checks selection, masks, timing, complete loading, missing files, relocation,
channel widths, truncation, invalid values, shot cuts, world/local transforms,
skipping and the unchanged countdown length. `make nis-data-test DATA=DIR`
optionally checks the player's files and skips cleanly when unavailable.

Readers bound counts, offsets and decoded values. Position magnitudes above one
million units, quaternion components above two, extreme tangents and unusable
lens values are rejected as damaged input. A coincident camera eye and target
uses a valid default pose. These limits are defensive policy.

The authored lens and camera distance have not been compared with the original;
a large car can pass very close to the camera. Tangents, aspect handling,
start-line height and the cut back to the grid still need visual comparison.
Characters, speech and scene effects are outside this change.

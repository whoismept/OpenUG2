# Finished UI scripts and application writes

## Recorded observation

Original-game menu captures showed bright, steady carousel icons after the
startup dialog closed. This was the reason to investigate the application
writes after entry animations. That visual observation does not establish an
internal script lifetime rule, and it has not been repeated for this change.

## Evidence and implementation

Inspection of the player's menu packages recorded that `UI_Main.fng` and
`UI_StartCareer.fng` slot fades end below full alpha. A fade's final value and
the application's subsequent icon colour are therefore different states.
This is package evidence, separate from the visual observation. No original
program instructions were used to derive this script-write change. Other
renderer work has separate evidence and is not part of this change.

In OpenUG2, `main_menu_update` updates the scene before calling
`gv_carousel_apply`. On `UI_Main.fng`, `OPTION_1` is one representative node:
the carousel writes its size and position each frame and its colour when the
cached application alpha changes (`src/gui_view.c`, `gv_carousel_apply` and
`set_color`). Those calls continue after `FadeIn` stops.

`ug_player_update` evaluates the final key before clearing `running`.
`ug_scene_app_write` must preserve a later write once that player stops;
reapplying its final delta would undo the write. Starting the script again
still evaluates it immediately, using the updated per-node base.

The carousel also refreshes each cached alpha once entry completes and that
slot's player stops. Otherwise
an alpha written during entry can stay cached while the fade leaves the node
at a different value. This refresh is application presentation policy. It is
not a change to the authored fade endpoint, and it is suppressed during exit.

## Verification scope

`make gui-view-test` uses synthetic packages and the shared scene and carousel
code. It checks an entry fade ending below full alpha, the subsequent icon
write, fade-in and fade-out endpoints, a restart using the changed base, and
later alpha surviving unrelated size/position writes and another update.
The fixtures contain made-up animation values, not copied package tracks.
`build/gui_view_test DATA_ROOT` optionally checks `UI_Main.fng` from the player's
installation without drawing it: `OPTION_1` reaches its authored endpoint,
receives the steady colour, and retains the right alpha through later updates
and carousel movement. An unavailable installation skips this optional check.
These are state checks. The running game was also compared before and after on
Linux with the same input: main menu, one step to the right, the career screen
and back. The icons were faint before and reach full brightness after the change.

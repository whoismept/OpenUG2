# Two players on one computer

Quick Race → Street X → track options → Players → 2 starts a local race.
`./nfsu2 /path/to/data --two-players` starts with that option selected.
Player one chooses the car as usual. Player two drives the first opponent's
stock car. The opponent count includes player two.

Player one is on top, player two below. Each has a camera, HUD, lap counter,
place and elapsed time. The finish time and place freeze separately. Results
stay for five seconds after both finish. Escape opens the shared pause menu;
quitting restores the ordinary one-player input routing.

With two controllers, player two gets the second opened controller. With one,
player two gets that controller. A joystick the game does not recognise counts
once it has been used. Player one keeps other controllers and WASD,
Space for handbrake, C for camera and B for look back. With no controller,
player two uses the arrows, Right Shift for handbrake, Insert for camera and
Delete for look back. The two keyboard sets are temporary and do not edit the
saved bindings. A disconnected player-two controller opens pause. Reconnecting during the
race is not implemented; quit and start again to assign a replacement.

This first part supports Street X courses whose complete validated route fits
inside its guarded interior, with 100 metres of route margin. A course outside
coverage or unavailable second-player resources reject the start with a console
message.
The existing resident stays active for the whole race; movement near its inner
edge is held until the car can turn back. There is no separation teleport.
These are port policies, not claims about a shipped two-player implementation.
Circuit, Sprint, Drag, Drift, URL, a second car selection and per-player audio
mixing are left for later parts. Road reflections and headlight shadow maps
are disabled with two views; one-player settings and rendering keep their
existing path. Both cars currently use the upstream automatic drivetrain.

`make split-view-test split-controls-test split-render-test` uses made-up
geometry and virtual controllers without installed game data. The render test
uses SDL's offscreen driver and checks the two rectangles, odd-height divider,
state restoration, resize and a multisampling request. Device play, real
controller mappings and two-player performance still need verification.

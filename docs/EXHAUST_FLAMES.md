# Exhaust flames

The player's exhaust emits while the existing nitrous state is active. The current stock drivetrain does not
supply that state; use `--no-drivetrain` for the live check.

The emitter, curves and texture are read from the player's files. Missing
records, textures or exhaust sockets produce no replacement effect. Particle
System off stops new emissions; existing particles finish. Pause freezes them.
Car, kit, track and career pose resets discard particles and refresh sockets.
Menus and shops clear the driving effect. Only the player's two exhaust tips
are supported. Motion is constant velocity, without car-velocity inheritance or drag.
Sampling, units and density are host choices awaiting visual comparison.

`make nitro-flame-test exhaust-flame-test` runs synthetic tests without game
files or a graphics device. `FLAME_DATA` optionally names a GLOBALB bundle;
an unavailable optional file skips that check.

For live input, set DATA to the game directory and run:

```sh
./nfsu2 --path "$DATA" --world2 --car 350Z --camera 3 --no-career --no-menu --no-drivetrain
```

Use the bound accelerator to start moving, then hold Nitrous (default Left or Right Alt).
Release Nitrous to see the particles finish; pause with Escape to freeze them.
Bindings and Particle System are available in Options.

For a fixed pose comparison, run each command with Particle System enabled:

```sh
./nfsu2 --path "$DATA" --world2 --track STREAML4RA --car 350Z --no-career --heading 0 --shot-yaw 25 --shot-pitch 12 --chase 6,1.3 --resolution 1280x720 --shot-empty --dev-flame 0 --shot-static build/scratch/flame-before.png
./nfsu2 --path "$DATA" --world2 --track STREAML4RA --car 350Z --no-career --heading 0 --shot-yaw 25 --shot-pitch 12 --chase 6,1.3 --resolution 1280x720 --shot-empty --dev-flame 1 --shot-static build/scratch/flame-after.png
```

`--dev-flame` is an unsaved diagnostic override. Ordinary static captures do
not emit. Existing smoke, showroom purge, settings and audio are unchanged.

# Wheel and brake placement

Origin: found by reading the original program and checked against the installed car data.

The original wheel setup (`speed2.exe`, `0x627164–0x6274b4`) places the wheel from its
outer face, rather than the physics hub Y. The car record stores that face at each
wheel entry's `+0x1c`. Read it from the installed GLOBALB file, per axle; keep live
track edits as an added shift. Both sides turn the wheel model without mirroring it.

The wheel's `MARKER_BRAKE` gives the brake depth inside the outer face. The original
lookup at `0x639096` reads its Y translation (`+0x44`); without a marker, use half
the tyre width. The prepared wheel carries both its face and brake origin through
rim fitting. The brake assembly keeps its size, steers at the front and does not
spin. Its authored outer side points towards negative Y.

This branch uses the same player matrices in the street, garage, shops and menus.
Other cars use the shared wheel matrix helper. Source mount side remains the side
identity in the dynamic body path. Suspension and physics mounts are unchanged.

Already working: car-record axle/track and wheel size reads, complete stock wheel
slices, and shared brake texture fallback at startup and car switching. Kit reloads
retain the shared texture map. No texture fallback change is needed here.

The visual width scale still changes geometry without scaling mount offsets, as in
the supplied fix. Exact tyre width parity remains open.

Not covered: wide bodies (this branch has no wide-body selection), a separate LAN
renderer (absent here), independent disc rotation, aftermarket tyre width parity,
the original small wheel roll, and a mirrored disc picture on one side. Visual
checks must be done with the local play instructions; the game was not run.

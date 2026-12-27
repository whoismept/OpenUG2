# Tyre smoke

The race cars, in ordinary driving and in drift events, use the billowing smoke of
`src/tyre_smoke.h`: soft puffs of the installed `SFX_SMOKE_B_CS` picture that swell,
turn, slow down and thin out. Which wheel smokes in ordinary driving is still decided as
below; how fast it slides sets how much. Without the picture the older rear-wheel puffs
stay. `make tyre-smoke-test` checks it without a window.

The rest of this page describes the authored emitter, which the race films still use.

# The authored emitter

With the normal drivetrain, contacting sliding wheels on the contact model's
default road emit the installed `XETT_RoadSk_SmkA` effect. The reader joins its
definition to its placement and resolves its named texture in `InGameCommon.bun`.
With missing or unsupported records or a missing texture, and on the legacy
driving path, the existing rear-wheel puffs stay.

The host chooses a slip magnitude above 1 m/s, combining longitudinal slip
with lateral velocity at the steered wheel, including body rotation. There is
no minimum body speed: a spinning front wheel can smoke while the car stands.
These are presentation choices, not a reconstruction of original thresholds.
The default road restriction is deliberately narrow; other road variants,
dirt, grass, puddles and spray are deferred.

Each axle has its own fixed particle pool. One update runs per simulation tick;
views only draw. Pausing freezes particles. Pose snaps, menu/shop entry and
leaving the driving session clear both pools. Resource ownership belongs to the
host adapter; it loads once and destroys its texture before renderer shutdown.

Particle geometry and simulation share the exhaust particle module unchanged:
metres, seconds, degrees, fractional variation, uniform box/cone sampling,
constant velocity, lifetime-normalized cubic curves, random atlas tiles,
square camera-facing sprites and 60 emitter-time units per second are host
interpretations. Pool limits and the deterministic seed are host choices.
No drag, inheritance, recovered slip ramp or surface-selection table is used.
Texture blend mode comes from the pack; decoded colour and alpha are unchanged.

`make tyre-fx-test nitro-flame-test` uses synthetic data without a window.
`make tyre-fx-test TYRE_FX_DATA=/path/to/data` also checks available player files;
unavailable files skip cleanly. The default-road mapping, visual density and
brightness still need comparison in the game.

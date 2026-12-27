# Drift chain scoring

Drift uses measured travel and velocity after contacts. The host converts its
metres-per-tick velocity to metres per second at the existing 60 Hz boundary.
The same policy runs for the player and opponents.

A grounded, forward slide above 35 km/h and between 10 and 80 degrees earns
metres × sin(slip angle) × 100 raw points. Each 1,000 raw chain points raises
the multiplier by one, up to five. Only the portion earned after a threshold
uses the higher multiplier. A second without a qualifying slide banks the
chain. Any reported collision cancels the pending chain and resets the
multiplier; banked points survive. Finishing banks every entrant's pending
chain once, then compares total points. Equal scores share a place.

These numbers and policies are provisional tuning, chosen by us on top of the
existing distance-based scorer. They were not recovered from game data, a
public specification, or the original program.
They do not establish original-game scoring accuracy.
The finish snapshot and invalid-input handling are project policies too.

The existing HUD displays the weighted pending chain and banked total.
There is no separate multiplier indicator in this draft. Scoring stops with
the existing simulation gates for countdown, pause, finish and frozen captures.
There are no new settings, files to load, or dependencies.

Run `make race-drift-rules-test` for synthetic scoring, host conversion,
threshold crossing, finish snapshot, collision, cap and ranking checks.

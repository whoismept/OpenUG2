# City world map

Pause in the career city and choose World Map. The screen uses the player's
in-game map package, texture and minimap art. Missing or damaged resources return
to pause. Back returns to pause; resume there to drive again.

Arrow keys or the controller D-pad pan. Mouse wheel, +/- or controller X/Y zoom
between 1x and 8x. Tab/Shift-Tab or controller shoulders cycle visible destinations.
Click an icon to select it; repeated clicks cycle overlapping destinations.
Enter, controller A or Activate GPS requests the selected destination through the
existing guide and returns to pause. The guide decides whether it is reachable.
No race or shop opens automatically. Simulation and audio remain paused.

Destinations are a snapshot of existing non-hidden race offers and discovered
shop types. Upstream stores discovery by type and stage, rather than individual
placements, so a discovered type reveals that type's city placements. No career
state, save format, settings or unlock calculation is added. Regional shop bundles
are optional; loaded sites remain available when regional bundles are missing.
An empty snapshot still shows the player and supports pan, zoom and Back.

Category filters, region windows, GPS confirmation, arrival handling and race
launching are outside this screen. The existing HUD minimap is unchanged.

Run `make -j2 worldmap-test` for synthetic resource, projection, camera, catalog,
clipping, input and destination handoff checks. `make -j2 pause-menu-test gui-art-test`
checks the existing pause screens. These tests require no game files or graphics
context and do not launch the game.

# Lap Knockout

In Quick Race, choose Circuit, a track, then turn **Lap KO** on in the track
options. Laps is hidden while this option is on: the distance is one lap per
opponent. Opponents, difficulty, catch up and traffic use the existing settings.
The option has no effect on other modes or career races and is not saved.

The last surviving car by checkpoint progress leaves after each newly completed
leader lap. An exact tie removes the higher entrant ID (player ID is zero).
The first eliminated car takes last place, then places count down. One survivor
wins. If the player is eliminated, the race ends immediately with their assigned
place and a persistent KNOCKED OUT result. Eliminated rivals stop and leave the
collision, avoidance, rendering and minimap lists. The HUD labels the mode
Lap KO and counts surviving cars. The existing Quick Race result
window returns to track selection after five simulated seconds.

Leader-lap timing, tie breaking, distance, immediate player exit, disappearing
rivals and the five-second result duration are choices for this implementation. They are not verified original-game
rules. Last-car elimination after each lap is the requested behavior.

The installed English table independently contains the Lap KO option and both
knocked-out captions. The installed track catalog has 131 records: 31 classify as
Circuit through the existing reader, and none has a knockout name. No separate
knockout event flag is established. This feature therefore uses Circuit courses
as an explicit option, rather than relabeling catalog events.

The Circuit candidates are 4001–4006, 4011–4015, 4021–4024, 4041–4045,
4061–4063 and 4081–4088. Availability still follows the existing menu's named
tracks, route and starting-grid checks.

Checks:

```
make -j2 lap-knockout-test hud-race-test
python3 tools/lap_knockout_catalog.py /path/to/installed/data
```

The catalog check reads only the installed files and skips when they are absent.
Synthetic checks cover elimination, same-lap repeats, ties, final places, invalid
samples, fresh fields, player loss, player win and the unchanged actor-presence
policy with Lap KO off. The HUD check keeps the eliminated banner visible over
600 samples even when an older notice is supplied.

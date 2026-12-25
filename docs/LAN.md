# Local network racing

Two players can race a Circuit or Sprint using their own installed data. Start
both copies with the same track bundle, event and lap count. Replace the sample
values with a supported event in that bundle and the host's private IPv4 address:

```
./nfsu2 --path DATA --track STREAML4RA --event 4083 --laps 2 --lan-host 2 --lan-name Host
./nfsu2 --path DATA --track STREAML4RA --event 4083 --laps 2 --lan-join 10.0.0.10 --lan-name Guest
```

The console reports discovery, room, loading, countdown, racing and results.
State numbers are 1 search, 2 join, 3 room, 4 loading, 5 countdown, 6 racing,
7 results and 8 lost. Readiness is automatic in this command-line flow. Both cars wait until both
machines have prepared their course. The host supplies the supported starting
positions; the guest checks both positions and their heights against local ground support before using them.
The existing countdown and race HUD show the race. Each machine drives its own
car; the opponent uses received poses and upstream's already loaded generic car
model. Car contacts are resolved locally and can differ between machines.
Parts, paint and matching the opponent's selected model are not sent.
Equal finish ticks are ordered by room slot, consistently on both machines.
A lost host ends the session; a lost guest leaves the host to finish alone.
Escape opens upstream's LAN pause context. The race clock continues while it is
open, and closing it resumes control. Quit exits this command-line session.
Restart both commands for another race. Car or track transitions end this session;
local race restart/mode controls are unavailable while connected. Course and grid
changes in newer in-flight snapshots are rejected.

No socket opens in ordinary play. Explicit hosting opens IPv4 UDP port 23017;
joining opens an ephemeral UDP port. Discovery uses only the typed address in this command-line flow. The room API
also supports local broadcast discovery. Send and receive reject addresses outside loopback,
RFC1918 private networks and IPv4 link-local networks. There is no DNS, account,
public server or automatic port forwarding. Outgoing IPv4 TTL is one, preventing
IP-router forwarding. These address ranges are a scope
restriction; session keys do not provide authentication against a LAN observer.

The project-specific protocol is version 3 and does not interoperate with the
original game or other protocol versions. Fields are written individually in
little-endian order, with bounded printable strings and finite floats. Datagrams
must fit 512 bytes and be consumed exactly. The largest two-car snapshot is
245 bytes. Each sender's monotonic sequence rejects repeated or reordered state;
pose ticks independently reject older poses. Disconnects require the stored
sender address, port and key. Retired participant keys cannot rejoin the same
room. After 64 departures a room must be recreated.

Snapshots replace lost state: 10 per second in the room/results, 30 during
countdown/racing. Each update drains at most 256 datagrams, admission is capped
at 128 datagrams per second, and discovery replies at four per second per room.
Shared receive budgets bound work; a saturated local network can still cause
loss or timeouts. Pose interpolation uses the latest two samples and extrapolates
at most 250 milliseconds. Countdown packets carry time remaining; race packets
carry elapsed time so a guest can recover even if it missed the countdown.
Five seconds of silence expires a peer once the countdown starts. Joining, room
and loading states allow 60 seconds because course preparation can block the host
before it announces loading. A host whose guest disappears while loading starts
alone once that allowance expires.

`make lan-test` runs synthetic packet and race-adapter checks without opening
sockets or requiring assets. `make lan-peer` builds a stand-in:

```
./build/lan_peer CAR_A 120
```

It discovers a room at loopback, readies itself, mirrors the host four metres to
the side and finishes with the host. Optional arguments after the duration
select a finish tick (zero means finish with the host) and a private host address.
The stand-in is a guest test participant and does not simulate course rules.

`make lan-socket-test` explicitly opens loopback sockets and checks discovery,
join, readiness, loading, countdown, poses, finishes, room return and host leave.
It is separate so restricted test runs can leave networking to their operator.

# Diagnostics on command

Plan 01, 6.2 and 6.3b. Decided by the user 2026-12-02: a command lets the
network and all its nodes send diagnostics — everything we can get — for
the complete network, periodically. 2026-12-03 (6.3b): **live only**
("show diagnostics data only when diagnostics is running … only do
realtime") and **On / Off** ("not a timeout etc."); the interval is a
setting. How it is built: proposed by Claude.

## The switch

The operator turns diagnostics on or off on Network › Diagnostics (or
`PUT /api/diagnostics {on}`); the interval is Network › Settings'
"Diagnostics: a round every" (`PUT /api/diagnostics {intervalS}`, null
back to the settings file's).

- **The interval** is the app key `diag.interval_s`: its initial value in
  the settings file (`CONFIG_ONRP_APP_DIAG_INTERVAL_S`, 30 s, 10–3600),
  reported by the gateway host with its settings (`doc/stack/
  settings.md`), the operator's value in the network row
  (`diag_interval_s`). Changed while on, the command goes out again at
  once.
- **On** is `onrp.diag.DiagCommand {seconds = 3600, interval_s}` to every
  enrolled gateway (`tb/<gw>/diag/cmd`, not retained) and to every joined
  node, in an `onrp.mesh.Envelope` through its gateway
  (`DeviceCommandFrame`, as the LED); told again every 30 min while on.
  The hour is a lease, not shown in the UI: a device whose Off got lost,
  or whose cloud is gone, stops by itself within it, so no battery
  drains (impl., proposed by Claude). A battery node gets the command at
  its next listen (≤ 10 s with the gateway's `battery` policy), a
  listening node at once.
- A gateway or node heard from while on that has had no command, or has
  sent no section for two intervals (+ 30 s) since its command or its
  last section, is told again: one that was off the air or restarted
  comes back in.
- **Off** is `seconds = 0` to every device; one still reporting while off
  is told again, at most once a minute. On stays on over a backend
  restart (`network.diag_on`).

## A round, in sections

`proto/diagnostics_001.proto`: every interval a device sends its round
in `onrp.diag.Report {seq, full, sections…}` — `seq` counts its rounds
since the command.

- **Node** — the payload costs airtime: one uplink transport block
  carries 180 octets of it (MCS3, a 4-subslot part, since 4.6; 26–28 at
  MCS2 with 2 subslots, when the rounds below were measured;
  `doc/stack/dlc.md`).
  Its round goes in as few Reports as fit its 256 octets of application
  payload. A **full** round (the first, every 10th, after a round not
  sent, when a counter went down): every section, counters as totals.
  Between them only what changed: `sync` always (the values that move:
  RSSI-2, drift, T2, CW, hold, queue, missed answers, route cost, FTs
  heard, uptime, battery); `mac` and `system` only when they changed;
  the counters as their rise since the last round, each left out when
  nothing rose. On a node the moving values are in `sync`, not in `mac`
  and `system`.
- **Radio**: one section per Report (a link frame each), always full.
- **Host**: one Report, its `host` section, full.

The first bench (2026-12-02, one message per section, all of them every
round) measured a node's round at about 200 octets in 5 messages: 10
transport blocks, 25 s of a battery node's 2.5 s allocations.

| Section | Node | Radio | Host | From |
|---|---|---|---|---|
| `mac` | yes | yes | — | `onrp_mac_status`: role, state, IDs, channel; FT: frame, scan, children, joining; PT: FT, drift, RSSI-2, route cost, candidates, association state, CW, hold, its allocation and the link the FT gave it; link HPC, T2, queued; Key Index, Power Const, pledge, MCS, TX power |
| `mac_stats` | yes | yes | — | `onrp_mac_stats`: TX / RX and errors, late, scans, beacons, missed, syncs, lost, random access (sent, LBT busy, no answer), association (requests, accepted, rejected), releases, MIC errors, replays |
| `data` | yes | yes | — | `onrp_mac_data_stats`: TBs, ACK / NACK, retransmissions, lost, SDUs, duplicates, HARQ responses, missing answers, keep-alives, forgotten children, T2, late, refused windows, TBs by random access |
| `net` | yes | yes | — | `onrp_net_stats` (DLC / CVG): SDUs in / out, PDUs, retransmissions, segments, drops by reason, expired, lost |
| `sync` | yes | — | — | node: what moves (above) |
| `system` | yes | yes | — | firmware (git describe at its build), modem firmware (AT+CGMR), reset cause (Zephyr hwinfo); radio: uptime; node: `mac power` |
| `fmap` | — | yes | — | the frame map: beacon area, block pitch and parts, guard, the door and what the beacon announced, the response block, the busy subslots of the last-minute scan |
| `child` | — | one per child | — | `onrp_mac_child_info`: IDs, Power Const, FT Mode, policy, link, link security, pledge, allocation, last seen, RSSI-2, SNR, T2, queued |
| `host` | — | — | yes | uptime, firmware, reset reason, heap free / lowest; the radio link (alive, version, heartbeat age, CRC errors, frames, radio resets, the radio's own counters); time sync, MQTT publishes and failures, node frames relayed and failed, joining, nodes in the registry |

Fields not filled yet (0): the heaps and the modem temperature of node
and radio. A field more is a proto field and a line in the firmware; the
cloud stores what arrives and needs no change for it.

## The paths

- **Node** (`firmware/node/app/src/modules/diag/`, with the sensor app —
  it takes the downlink; not on the DK): its own thread
  (`node_diag.c`), a round (`node_diag_round.c`) only while it is a
  member and associated. A Report waits for a free send buffer (four) up
  to half the interval; one not sent by then ends the round, and the
  next is full. A round still going when the next tick comes takes that
  tick (P). Up like the sensor reports: `tb/<gw>/dev/<eui64>/status`.
- **Radio** (`firmware/gateway/radio/src/modules/mac/gw_diag.c`): for the
  host's `?D seq` one `!D seq report` per section
  (`doc/gateway/host-link.md`); without a running FT only `system`.
- **Host** (`firmware/gateway/host/main/modules/gw_diag/`): the window
  and its timer; each round its own `host` section and `?D` to the radio.
  Each section — the radio's bytes unread — goes as
  `onrp.cloud.GatewayDiag {source, report}` on `tb/<gw>/gw/diag`.
- The stack's structs become the messages in one place for node and
  radio: `firmware/stack/src/diag/diag_pb.c` (`<onrp/diag_pb.h>`), which
  each compiles next to its generated `diagnostics_001.pb.h`. A Report's
  sections are nanopb callbacks (`onrp_diag_sec_set()`): each firmware
  encodes those it has from its own structs, the Report and the mesh
  Envelope stay small.

## The cloud

Live only: nothing is stored (`backend/src/diagnostics/`).

- `DiagLiveStore` keeps each reporter's latest round in memory — a
  gateway's radio and host, each node: per section its latest values,
  the radio's `child` sections one per child (a child missing from the
  last two rounds is gone), the time of the last round, the rounds since
  on. Turned off, it is emptied.
- A node's counters are kept as totals: the cloud adds each rise to the
  last full round's (`DiagTotals`). A round that went missing (its number
  skipped), or a backend restart, marks the node `approx` until its next
  full round. A section a round left out is as in the last one that had
  it.
- Each round is pushed to the UI as it comes (Socket.IO `diag:update`);
  `GET /api/diagnostics` gives {on, intervalS, intervalSet, live}.
- The UI shows the live values on the node, gateway and Network pages
  (Mesh, Traffic, Airtime, Security) while on; off, those places say
  so and offer to turn it on.

# Diagnostics on command

Plan 01, 6.2. Decided by the user 2026-12-02: a command with a time lets
the network and all its nodes send diagnostics — everything we can get —
for the complete network, periodically, kept 7 days in the cloud with a
JSON download. How it is built: proposed by Claude.

## The command

The operator starts it on the Network page (or `POST /api/diagnostics`
`{seconds, intervalS}`; `seconds` 0 stops it): for 10 min to 24 h, a
round every 10 s to 1 h.

- The cloud keeps the window in the network row and sends
  `onrp.diag.DiagCommand {seconds, interval_s}` to every enrolled
  gateway (`tb/<gw>/diag/cmd`, not retained) and to every joined node, in
  an `onrp.mesh.Envelope` through its gateway (`DeviceCommandFrame`, as
  the LED). A battery node gets it at its next listen (≤ 10 s with the
  gateway's `battery` policy), a listening node at once.
- A gateway or node heard from while it runs that has had no command, or
  has sent no section for two intervals (+ 30 s) since its command or its
  last section, is told again with the time left: one that was off the
  air or restarted comes back in.
- Every device ends by itself when its time is up. Diagnostics cost
  airtime and battery: that is why they have a time.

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

- One row per section (`diagnostics`: the gateway's time, received,
  gateway, device, source, round, section, `full`, `approx`, the fields
  as JSON with camelCase names, zeros included); rows older than 7 days
  are deleted every hour.
- A node's counters are stored as totals: the cloud adds each rise to
  the last full round's (`DiagTotals`). A round that went missing (its
  number skipped), or a backend restart, marks the rows `approx` until
  the node's next full round. A section a round left out is as in the
  last one that had it.
- `GET /api/diagnostics`: the window and what came in since it started
  (sections by source, nodes). `POST /api/diagnostics`: start / stop.
  `GET /api/diagnostics/export?from=&to=` (ISO times; default the last
  window, else 24 h): a JSON array, in the order the sections came, as a
  download.
- The Network page: start / stop with the time and the interval, what
  came in, the download (this run, 24 h, 7 days). The view over time
  comes with 6.3.

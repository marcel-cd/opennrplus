# Architecture

Status: design agreed 2026-11-27. Built: the PHY port with the nrf91
and sim backends, the MAC PDU codec, the MAC core (4.2d: FT channel
scan and beacons, PT search and frame sync; 4.2e: last-minute scan,
random access, association with MAC security mode 1, child table and
allocations; 4.2f: data on the allocation with HARQ, the time
correction T2, the link HPC, keep-alive and loss; 4.3a / 4.3c: the DLC
and CVG data path, `doc/stack/dlc.md`; 4.3b: the join path for pledges), the simulator and
the ping-pong test app. Decided, not built: the access profiles as
optional modules ("Profiles", 2026-11-30). Decisions here are binding
until changed in this file.

## Goals

- A mesh on **DECT NR+** for battery buttons and sensors and
  mains-powered routers under a gateway.
- **Measure the power** of DECT NR+ for battery nodes — the reason this
  project exists. Measurements go to `doc/node/power.md`.
- **ETSI TS 103 636 Release 2 compliant** from the start.
- Open source under Apache-2.0.

## Decisions

| Topic | Decision |
|---|---|
| Implementation | Own stack, Zephyr-native. No Contiki-NG code. Orchestra and RPL-lite are reimplemented as algorithms. |
| Standard | MAC TS 103 636-4 V2.x and DLC/CVG TS 103 636-5 V2.x, formats bit-exact. Subset first, the rest added later. Two profiles: the OpenNR+ profile (default, what this document describes; its airtime is configuration) and, as optional modules that are not built yet, the ETSI access profile TS 103 874-2 with its companions (P1, "Profiles"). |
| IP | None over the mesh. Applications use framed messages (nanopb envelopes) through the OpenNR+ API. The IPv6 endpoints of TS 103 874-3 stay reserved; IPv6 is not designed ("Profiles"). |
| Radio | nRF91x1 with Nordic's PHY-only firmware (`mfw-nr+-phy`, 2.0.0 supports Release 2), `nrf_modem_dect_phy` API. Nordic's MAC firmware is not used. |
| Nodes | nRF9151, battery and mains powered. Demo nodes: Thingy:91 X (BME688, ADXL367, nPM1300, button, RGB LED). |
| Gateway | ESP32 host + nRF9151 radio: Ethernet + PoE + Wi-Fi, LTE as add-on module. First gateway (2026-11-27): nRF9151 DK as radio + Olimex ESP32-PoE-ISO as host (classic ESP32, Ethernet on its EMAC, isolated 802.3af PoE), both CE-marked, in a 3D-printed enclosure — plan `doc/plans/01_gateway/`. A custom board (ESP32-S3 + nRF9151 SiP, `hardware/gateway/`) comes later. |
| Messages | The `_001` envelopes (`proto/`), nanopb-encoded, directly as the CVG payload on an OpenNR+ endpoint (W1); the TinyFrame types became CVG endpoints, the chunking CVG segmentation (4.3a / 4.3c). |
| Backend / join server | The join server runs on the gateway host and works without internet (J3, decided 2026-12-01): EDHOC with a key pair per node, then CoJP over OSCORE (K1); it hands out the MAC keys, Long RD ID and configuration (C1). The single-operator cloud in `cloud/` (decided 2026-11-27: one operator, no tenants, no master view) is optional: UI, policy, approvals, the network for its gateways. Cybersecurity requirements (CRA, EN 18031): `doc/security.md`. |
| Licence | Apache-2.0 (`LICENSE`, `NOTICE`). |

## Layers

```
App (tybus modules)
 └─ OpenNR+ API    unicast (QoS), to-root, broadcast, group, sleep, callbacks
     ├─ CVG        TS 103 636-5 cl. 6: endpoint mux (was the TinyFrame types), sequence numbers +
     │             duplicate removal, segmentation (4.3c), ARQ (= QoS 1, later)
     ├─ DLC        TS 103 636-5 cl. 5: service type 2 (sent again after a failed HARQ, 4.3c), routing header, uplink to sink, downlink (D1),
     │             group / broadcast by selective and hop-limited flooding (M1); as built: doc/stack/dlc.md
     ├─ MAC        TS 103 636-4: pdu (codec) | sec (mode 1) | ft | pt | sched (timetable) | config (C2)
     └─ PHY port   interface in the standard's terms only
          ├─ nrf91   Nordic nRF91x1 modem with mfw-nr+-phy
          ├─ sim     simulated air on the PC, many nodes in one process
          └─ (later) other DECT NR+ hardware, SDR
```

Decided 2026-11-28 ("clean architecture"; the hardware must be
exchangeable):

- **Dependencies only point down.** No layer knows the ones above it.
  No Nordic header is included anywhere above the `nrf91` backend; no
  Zephyr header in the MAC core and the PDU codec.
- **Functional core, thin shell.** The MAC (and later DLC / CVG) is an
  instance-based, event-driven core in plain C: a context struct per
  instance (no globals), inputs are PHY events, timer expiries and
  upper-layer requests, outputs are PHY operations, timer requests and
  indications. The OS glue is a thin shell: Zephyr (work queue,
  timers, settings, logging) in the firmware, a discrete-event loop in
  the simulator. MAC crypto is software AES in the application image
  (portable C by default, `doc/stack/mac.md`). As built (4.2c): the core
  `onrp/mac/core.h` (`src/mac/core/`), its configuration (C2)
  `onrp/mac/config.h`, the Zephyr shell `onrp/mac/zephyr.h`
  (`CONFIG_ONRP_MAC_ZEPHYR`); the simulator is the other shell.
- **Files:** one responsibility per file, ≤ 300 lines (CLAUDE.md).

### PHY port

The contract every backend implements (`firmware/stack/include/onrp/phy/`,
umbrella `<onrp/phy.h>`; as built in 4.2c):

- **Instances:** `struct onrp_phy` = operations table (`port.h`) +
  backend state + event callback and user pointer. Every call takes the
  instance (`api.h`, static-inline wrappers), so the simulator runs many
  radios in one process. nrf91: one instance, `onrp_phy_nrf91()`
  (`phy/nrf91.h`, `CONFIG_ONRP_PHY_NRF91`); sim: one per node.
- **Time:** one unit for the whole stack, derived from the standard's
  grid, not from a chip: 1 tick = 1 / (40 × 1.728 MHz) = 1 / 69.12 MHz,
  so frame (691 200), slot (28 800), subslot (14 400) and symbol (2 880,
  µ = 1) are whole numbers (`types.h`). Each backend converts to its own
  clock.
- **Operations** in TS 103 636-3/-4 terms (`ops.h`): send a packet with
  given PLCF fields at T (type 1, or type 2 format 000 / 001; with LBT
  the channel is assessed before T), receive from T for D
  (continuous, semi-continuous, single-shot), measure RSSI-1, cancel.
  Events (`events.h`): received (PCC + PDC, STF time, RSSI-2, SNR),
  receive error, operation done, RSSI result.
- **Results** (`result.h`): OpenNR+ codes (`ONRP_PHY_OK`, `_ERR_LATE`,
  `_ERR_LBT_BUSY`, `_ERR_CONFLICT`, `_ERR_NOT_SENT`, …); the backend maps
  its own. A request that is wrong in itself returns an errno.
- **Capabilities** in the standard's terms (`caps.h`): HARQ processing
  time D in subslots, HARQ processes, MCS max, bands with carrier range,
  power class and max TX power; per power profile the minimum lead per
  operation type (TX / RX / RSSI) and the minimum gap between
  operations; the HARQ responder's time budget.
- **Power profile** instead of vendor modes (`power.h`): `IMMEDIATE`
  (lowest latency, highest idle current), `STANDBY_LBT`,
  `STANDBY_NO_LBT`. The backend maps them (nrf91: the radio modes below).
- **HARQ responder** (fast path, `harq.h`): the MAC registers a
  callback that the backend invokes as soon as the control field of a
  HARQ-requesting packet addressed to us is decoded. It must return a
  prepared response within the backend's stated time budget and must
  not block; the backend sends it at subslot n + D + 1 (TS 103 636-4
  5.5.1). Where the callback runs (nrf91: the modem IPC interrupt; sim:
  the event loop) is the backend's business.
- **Portable parts are plain C** (PLCF codec, TBS, HARQ timing, the TX
  header, names; `<onrp/util.h>` instead of Zephyr's macros), checked by
  `make -C firmware/stack plain-check`. No Nordic header above
  `src/phy/nrf91/`; `CONFIG_ONRP_STACK` does not need the modem library.

### Simulation

`firmware/stack/sim/` (plain C, `<onrp/sim.h>`; how to write a
scenario: `doc/stack/sim.md`) runs the real MAC (and later DLC / CVG)
on the PC, many nodes in one process, in virtual time:

- a virtual clock in stack ticks and a discrete-event queue;
- a channel model: node positions with a log-distance path loss, or a
  loss set per pair; TX power → RSSI-2, noise floor → SNR; an overlap
  on the carrier within the capture margin breaks a reception; SNR
  thresholds per MCS; half duplex; optional seeded fading; background
  interferers per carrier;
- a clock per node (offset and drift, set per scenario): a radio and
  its MAC live in their own time;
- the `sim` PHY backend per node: TX / RX windows, LBT against the
  medium, RSSI-1, the HARQ responder at header time with the response
  at n + D + 1;
- the environment for MAC core instances (timers in the queue, a
  seeded `random()`).

Same seed → same trace (a hash over every transmission and radio
event), fast enough for CI (`tests/sim`). Scenarios as scripts (join,
multi-hop, router failure, mesh split and merge) come with the MAC
steps. Boards are then only needed for what the simulation cannot
show: real timing, radio quality, power.

## How Orchestra and RPL-lite fit into Release 2

| 6TiSCH / RPL concept | Release 2 mechanism | Clause |
|---|---|---|
| RPL rank in DIO | Route Info IE in the cluster beacon: sink ID, route cost 0–255, +≥1 per hop; formula left to us | -4 6.4.3.2 |
| DAO to root (non-storing) | Route Register IE to the backend address, naming the node's Source Routing ID, after each parent change and when the registration validity time ends (D1) | -5 5.2.9, 5.3.3.5; -4 5.13 |
| Source routing header | Next Hop Address IEs in front of the routing header (32-bit IDs, 5 B per hop) | -5 5.2.8.3, 5.3.3.4 |
| Route error | Route Error IE | -5 5.3.3.6 |
| TSCH Enhanced Beacon | Cluster Beacon (period 10 ms … 32 s), Frame Offset field | -4 6.4.2.3 |
| Orchestra shared cells | Random access resources in the beacon, LBT + exponential backoff | -4 5.3 |
| Orchestra unicast cells | Resource Allocation IE sent once in the Association Response: start subslot from our hash of the child's ID, repeat every N frames (≤255 = 2.55 s), validity 0xFF = permanent; unicast only (R1) | -4 5.4.2, 6.4.3.3 |
| Orchestra bulk-OTA cells | OTA window given to each child by unicast Resource Allocation (R1); each block sent once per hop with the RD Broadcasting header into it — no Group Assignment (R2) | -4 5.2, 6.3.3.4, 6.4.3.3 |
| Multicast group (`ff03::cb01:00gg`) | Address from the multicast range of the Long RD ID space; the range is set by configuration | -4 4.2.3.2 |
| SMRF / direct multicast downlink | Downlink selective flooding, routing type 011: forwarded down the tree, delivered where the node is a member (M1) | -5 5.2.8.3 |
| MPL | Hop-limited flooding, routing type 101: duplicates dropped by source + sequence number, hop limit, no Trickle (M1) | -5 5.2.8.4.1 |
| Enhanced ACK | HARQ feedback in the type-2 physical header | -4 5.5, 6.2.2 |
| QoS 1 exactly-once | CVG ARQ + duplicate removal (or ours above) | -5 6.2.5, 6.2.10 |
| TinyFrame types | CVG endpoint multiplexing | -5 6.2.4.2 |
| Network-wide ASN | None. Each router runs its frames at its parent's rate (drift from T2) with a phase it picks itself, so a parent change does not move its children (`doc/stack/mac.md`, Mesh); the spec leaves FT timing to the FT | — |
| LLSEC AES-CCM | MAC security mode 1: AES-128 CTR + CMAC, two keys, packet counters set per link by unicast (S1); key distribution left open (our CoJP/OSCORE delivers them) | -4 5.9 |
| Cloud-allocated 16-bit address | Long RD ID (32 bit, "application defined") = our allocated ID; Short RD ID (16 bit) is random per device, PHY header only | -4 4.2.3 |

Differences we accept:
- **Multi-channel by design:** every router scans and picks its own
  channel (-4 5.1.2). A router listens on its parent's channel as a
  child and on its own as a router; the scheduler places both sides.
- **More bytes per frame** than 6TiSCH with 16-bit short addresses:
  32-bit IDs in the routing header and per hop, IE headers, MIC.

## Implementation choices (binding)

Where the spec leaves a choice, OpenNR+ takes these. All of them stay
within TS 103 636 Release 2. Changing one needs an explicit decision,
recorded here. They are the OpenNR+ profile; the smart-city profile
may differ where TS 103 874-2 requires it (P1). Common thread: a node that sleeps between its slots does not listen to
beacons once it is synced (it syncs through the ACK, T2), so nothing
it needs may arrive only in a beacon or broadcast. The stack knows no
power source (decided by the user 2026-12-03: "there is no such thing
as battery in the stack"): whether a node sleeps is its airtime
policy, and what an application knows about its device it gives the
stack as a cost and as settings (A1, E1).

| ID | Rule | Spec basis | Why |
|---|---|---|---|
| S1 | **Security counters per link, set by unicast.** Beacons always carry Security IV type "One time HPC" (or go as plain text); a beacon never carries "Resynchronizing HPC". A link's HPC is initiated and resynchronised only in unicast MAC PDUs: the association itself uses "One time HPC" (-4 5.8.4 / 5.8.5), so the link HPC is set up by the first unicast PDUs after it ("Resynchronizing HPC" or "One time HPC with HPC request"), never by a beacon (wording decided 2026-11-28). | -4 5.9.1.3, 6.4.3.1 (Table 6.4.3.1-2): initiating / resynchronising by unicast is a defined procedure; the beacon variant applies only when the FT initiates there | A node that sleeps through beacons must not lose its link's counter because of a beacon it missed |
| R1 | **Resource allocation per link, by unicast.** The Resource Allocation IE goes only in unicast MAC PDUs (Association Response; Reconfiguration for changes), never in a beacon or broadcast. | -4 5.4.2, 6.4.3.3 | Allocations are per link and must be acknowledged (HARQ / ARQ); beacons are not, and would grow with the cluster |
| R2 | **No Group Assignment.** The Group Assignment IE is not used. Bulk OTA: the router gives each child the OTA window by unicast Resource Allocation (R1) — the same window for all, each child told separately — and sends each block once into it with the RD Broadcasting header (M1). Alternatives: per-child unicast, or the cluster's random-access resources. | -4 5.11 is optional ("may"); -4 5.2, 6.3.3.4 | Group state would have to reach every member by beacon; an OTA campaign is rare, one unicast per child is cheap, and a broadcast into a unicast-allocated window needs no group state |
| M1 | **Multicast and broadcast through the standard routing, forwarded deterministically.** Group addresses come from the multicast range of the Long RD ID space (range by configuration, C1). Downlink to a group or to all: routing type 011 (selective flooding down the tree); local: routing type 101 (hop-limited flooding). Each router forwards a packet once — per child, or as one RD Broadcasting transmission into a window its children got by unicast (R1, R2) — drops duplicates by source + sequence number and stops at the hop limit. Whether to forward never depends on probability, neighbour counts or load. A node that missed a broadcast fetches the data by unicast. | -4 4.2.3.2, 5.2, 6.3.3.4; -5 5.2.8.3, 5.2.8.4.1 | Predictable airtime and power; Trickle-style suppression (MPL) needs nodes that listen all the time, battery nodes don't |
| A1 | **Parent choice without Load Info.** No Load Info IE. A node picks its parent by route cost (Route Info IE) and link quality (RSSI / SNR). A full router rejects the association with the standard reject cause. The route cost formula is a setting (C2): hop count (as RPL's OF0) or link-quality weighted (as MRHOF). The application may give its node an own cost (`mesh.own_cost`, a number; the stack does not know why): it is added to the cost the node advertises as a router, and a node whose cost is above `mesh.router_max_cost` does not route (E1). A link's cost is measured (transmissions per radio block, from the HARQ counts; a link not used yet counts as 2 to 3), a parent whose link needs more than 4 is no parent, and a node moves to another parent only for a gain above `mesh.move_gain` or one that lasted `mesh.move_after_s` (as RPL-lite's MRHOF, read 2026-12-03; `doc/stack/mesh.md`). Decided by the user 2026-12-02 (the formulas proposed by Claude); reworded 2026-12-03 — it said "a router on battery adds a penalty", the user: "we have a cost, so a node with high cost should not become a router node". | -4 6.4.3.10 is optional | Route cost + link quality is what RPL-lite uses; fewer beacon bytes |
| C1 | **Configuration by unicast.** Network configuration reaches each node by unicast, from the join server (end-to-end secured, the CoJP model of RFC 9031) or by Reconfiguration. No broadcast of configuration descriptions / versions for on-request download. Before the DLC is implemented: check whether TS 103 636-5 Annex C is mandatory — if so, revisit. | -4 5.10; -5 Annex C, checked 2026-11-28 (4.3a): normative, but it acts only once an FT holds Configuration Data Content — none here, so nothing is announced or answered; the access profile TS 103 874-2 (cl. 12) requires it (open, `doc/stack/dlc.md`) | Configuration comes from the join server, not from neighbours |
| C2 | **Timings and options are dynamic configuration — but nothing that can break a running network.** One settings file per network, `firmware/conf/<name>.conf`, holds every setting of the network, its gateway (radio, host), its nodes and their apps; every firmware is built with it and takes its part, and the build stops without it, when a value does not end up in the build as written, or when the network's values do not fit together (`doc/stack/settings.md`). What a running network cannot change without breaking it — MCS, part length, random access door, MAC security mode, buffer sizes — is fixed there: given to the MAC once, no key, no setter, not in the Web UI. Every other MAC / mesh timing and option (beacon periods, RACH repetition and contention window, allocation cycles per device class, keep-alive and loss limits, TX power, channel, HARQ retransmissions, …) gets its initial value from the file and lives in a versioned network configuration held by the cloud, which may change it only within its safe range (no value in it breaks the network). The configuration reaches the gateway over the host link and every other node by unicast (C1: Join Response, later management messages); values the standard signals over the air (beacon periods, RACH IE, Resource Allocation, Association Control) are taken from it by the FT; a node takes the fixed ones from its FT too (MCS from the beacon, then the Association Response). Changes apply at runtime, without reflashing. Narrowed by the user 2026-12-03 ("an open stack has to be dummy proof"; plan 4.10). | -4 6.4.2.3, 6.4.3.3, 6.4.3.4, 6.4.3.18 carry most of these per FT / per link; the values themselves are implementation choices | One firmware for many installations; tuning airtime and latency without a firmware update; no setting that breaks the network from the UI or in running code; one file a stack user edits |
| T1 | **Router beacon timing reported once.** A router tells its parent its own beacon timing in the Association Request ("Time to next"), and again only when it changes (Reconfiguration) — never periodically. | -4 6.4.2.4 | The timing is fixed per cluster; periodic reports cost airtime |
| T2 | **Time sync through the ACK.** The parent measures the child's uplink STF against its slot grid and returns the error in the ACK (proprietary IE, -4 6.3.4 type 111110 / short 11110), sent at the received STF + a fixed delay. The child re-anchors on it and refines its drift estimate; it needs beacons only to (re)join. The ACK receive window uses a fixed, configured guard sized from measured jitter — not adapted per neighbour from observed ACK timing. As built (4.2f, design given for the step, 2026-11-28): the ACK is sealed before the uplink it answers (no AES in the HARQ interrupt), so it carries the error of the child's previous uplink, tagged with that uplink's SN and RV; the guard is `t2.guard_us` (doc/stack/mac.md, "T2 implementation"). | -4 6.3.4 (proprietary IE) | Measured: ±0.4 µs after 1 s sleep, no extra wake-up for sync (doc/node/pingpong.md); fixed guard = predictable power budget |
| T3 | **One plan per router frame: no collisions by construction.** A router is a PT and an FT on one radio. Every use of the radio has its place before anything is scheduled; nothing is ever cancelled or skipped for something else, and an overlap is a bug (the radio multiplexer refuses and counts it; the tests require 0). The cell runs at the parent's rate on a smooth clock (frame n of the cell ≈ the parent's frame n + a fixed offset, drawn from its Long RD ID, N1; every 100 ms the rate moves 1/8 of the way to the PT's estimate and the phase at most 2 ticks, 29 ns — never a jump), so the parent's times stay at fixed places in the router's frame and timing errors do not add up over hops. Each side plans what it controls, from what the standard tells it: the router's Cluster Beacons are at a frame drawn from its Long RD ID (N1; first "a quarter period after its parent's", which put every router of one level in the same frame), fixed before its Association Request, which names them (Time to next, T1); the parent gives a router child a slot outside those frames and the frame before them; the router places its Network Beacons and its door (frame phase announced in its RACH IE) once it has the slot, and reserves for its PT the slot (a subslot before, the block, a subslot after) and the parent's Cluster Beacon window — a slot it cannot plan around (a parent that ignores Time to next) leaves it a leaf. Children's slots and the scans use only what is left. While it has its slot, the PT sends only in it. Decided by the user 2026-12-03 ("a production ready mesh and no hotfix-junk"; the plan proposed by Claude, replacing a first version that arbitrated at runtime). **Healing (4.5c), added by the user 2026-12-04 ("1: yes", proposed by Claude):** (a) while the cell runs, every other operation of the PT — search and backup windows, a new parent's beacons, random access, "route for me" — goes only into time the cell does not use: the PT claims it from its FT, which grants only subslots outside its beacons, door and answer block, last-minute scans, children's blocks and planned answers (each a subslot wider either side, then the radio's gap), and keeps everything it plans later off a claim (a claim is a reservation like the slot's). Subslots, not whole frames: the cell's busy frames repeat with periods that divide the beacon period, so whole frames would hide about a quarter of the parents for good, their beacons locked onto those frames (refined by Claude while building it; confirmed by the user 2026-12-04, "1: ok"); (b) a router that changes its parent keeps its cell's frames: the new parent's grid lies at an offset (frames and a part of one), the cell follows only its rate, its children notice nothing; (c) a child whose slot meets the router's new reservations gets a new slot in its downlinks (Resource Allocation IE, from a frame both know); until then it keeps its frames, and the PT skips its own occurrences there — the one planned skip, as the standard has it. | -4 5.1 ("a single RD can operate both in FT and PT modes simultaneously"), 5.1.2, 5.4.2 (the FT sends allocations), 5.4.3 ("operations on scheduled resources take precedence"), 6.4.2.4, 6.4.3.3, 6.4.3.4 (SFN value) | Two schedulers on one radio collide; arbitrating at runtime loses slots and beacons on a schedule nobody chose |
| D1 | **Downlink to one node by Selective Source Routing (RPL-lite style, non-storing).** The sink announces it with the Source Routing IE in its beacons; every node sends a Route Register to the backend address after each parent change and when the registration validity time ends. The gateway keeps the tree and writes the path in front of the routing header as Next Hop Address IEs (routing type 100, 5 B per hop after the first). Destination unknown, or a Route Error back: selective flooding down the tree (type 011). Routers keep no routes (no Cached Downlink Routing). The hop limit of the Source Routing IE is a setting (C2): off (no IE: no registrations, every downlink flooded down the tree), N (source routing for the first N hops, below them the router at hop N floods its branch, -4 5.13.2) or the whole tree. Group and broadcast traffic: M1. Decided by the user 2026-12-02 (plan 4.4). As built (4.5d-1, Claude's): a node also registers after every new association (a gateway that restarted lost its table); defaults hop limit 15 (the whole tree), validity 30 min; the gateway keeps an entry two validity times, and a Route Error removes one only while it still goes through the reporting router. | -5 5.2.8.3, 5.2.9, 5.3.3.4–5.3.3.6; -4 5.13, 6.4.3.16 | One registration heals the whole subtree of a router that moved; nodes that only receive (actuators) stay reachable; a router's memory does not grow with the network; the gateway knows the tree (UI, loop check). Costs: one small uplink per parent change and per validity time, 5 B per extra hop in each downlink |
| W1 | **On-air application format: DLC + CVG as the access profile sets them, the Envelope directly.** Application data is a TS 103 636-5 DLC SDU — routing header with Hop-count and Delay (uplink to the backend: Dest_Add 010, type 000; downlink from the sink: Dest_Add 011, type 011 until D1) + CVG PDU with one Data EP IE — carrying the nanopb `onrp.mesh.Envelope` (or CoJP bytes) as it is; no `mesh_frame` / TinyFrame wrapper. DLC service type 2 for every PDU: a complete SDU, sent again when the MAC gave it up, until `dlc.tx_discard_ms` (C2). CVG service type 2 on every endpoint: segmentation end to end (a segment per DLC SDU, so a router forwards it as it is), reassembly per (source, endpoint, sequence number), Duplicate Removal; no CVG ARQ / security yet. Endpoints from one random block of the Annex A Free use range: 0x1C6E application, 0x1C6F CoJP, 0x1C70 CoJP management, 0x1C71 CoJP relay. History: 4.3a (2026-11-28) had DLC service type 1 with segmentation per link and CVG service type 1; the user chose the profile's data plane on 2026-11-29 (4.3c, built 2026-11-30). | -5 4.3.1.4, 5.2.3, 5.2.6, 5.2.7.2, 5.2.8.2, 5.2.8.3, 5.3.3.1, 5.3.4, 6.2.2.4, 6.2.4.2, 6.2.5, 6.2.7, 6.2.8, 6.3.5, Annex A; TS 103 874-2 clauses 8 and 9; RD Capability IE DLC service type 2 (-4 6.4.3.5) | The standard's layers in place of a private wrapper, in the form the profile and the conformance tests (TS 104 047-2) use, and the same for both profiles (P1): 19 octets in front of a payload (4.3a: 13, the old wrapper: 16). Details, field layouts, limits: `doc/stack/dlc.md` |
| O1 | **OTA commit without a time.** Mesh OTA: bulk per hop (R2, M1), unicast repair, local verify, then a two-phase commit. The commit message carries only the image ID; a node installs when it receives it — no switch time, no countdown. A node that misses the commit drops the staged image after a timeout. | — (application, above CVG) | Same contract as `OnrpMeshOtaCommit` (`proto/mesh-messages_001.proto`); install-on-receipt needs no network-wide clock |
| J1 | **Join over a plain link, the join only, while joining is open.** A pledge (no MAC keys yet) associates without MAC security to an FT of the secured network; the FT takes a few at a time (`join.max_pledges`) for a limited time (`join.pledge_time_s`) and carries nothing but the join endpoint over that link, both ways — the join protocol protects itself end to end (K1). A plain PDU never changes a secured link: no association in place of a secured child, no release of one. After the join the node comes back with its keys (S1) and its Long RD ID from the join server. Joining is announced: the FT's beacons carry the Joining Information IE with the join endpoint only while joining is open (J2), and only then does it accept pledges. A pledge knows no Network ID: it listens to every network, tries the ones that announce joining, the strongest beacon first, and the Join Response's Network ID binds it from then on (decided 2026-12-01). Decided 2026-11-28 (plan 4.3b), built 2026-11-30 (without the announcement); `doc/stack/mac.md`, "Join path". | -4 5.8.5 (reject cause 3 is what the FT sends when it has no room), 6.4.3.17 (Joining Information IE), 6.4.2.10 (Joining Beacon); TS 103 636-1 7.2 (Secure Joining "enabled when needed by the network owner … system-wide or only at a certain location"); TS 103 874-2 10.3; RFC 9031 (unsecured join traffic through a Join Proxy) | A fresh device has only its own key pair; the network keys must reach it through the network. The open door is small: bounded in number, time and content, and closed unless someone opened it |
| J2 | **Admission: closed by default, opened on purpose.** Three ways in, set per network: **Local** — a button on the gateway (or a command) opens joining at that gateway for `join.window_s` (default 120 s) for one node; the node takes part only after its own button press (join intent); admitted at once. **Remote** — joining stays open, an unknown node waits as pending until the operator approves it in the UI, which shows its key fingerprint to compare with the label. **Known** — a public key registered beforehand (lab, product line) is admitted whenever joining is open. Open at a gateway means open in its whole tree: its routers announce joining while their parent does, and pass the join messages on (decided by the user 2026-12-03: "that's important"; `doc/stack/mesh.md`). Every admission, refusal and unknown attempt is logged (J3). Decided 2026-12-01. | TS 103 636-1 7.2 (the network owner enables Secure Joining); CRA Annex I Part I (2)(b) secure by default, (d) protection from unauthorised access and reporting it (`doc/security.md`) | No device gets the network keys without a decision: a person at the gateway, the operator, or a registration made beforehand |
| J3 | **The gateway is the join server.** The join server (EDHOC, OSCORE, CoJP; K1) runs on the gateway host and works without internet. The cloud, when there is one, is optional: operator UI, policy, approvals for Remote, registry backup and audit; it gives each gateway the network (Network ID, MAC keys, the network's join key pair) and a block of Long RD IDs. A gateway without a cloud creates its network itself (standalone, Local only; admin later through a Bluetooth app on a gateway with the RAM for it). No offline coordination between gateways: several gateways in one network need the cloud. Decided 2026-12-01. | RFC 9031 (the JRC's location is the network's choice) | Open stack, unknown use cases: an installation must work without a backend, and one join server implementation serves both |
| G1 | **Adding a gateway to a cloud: three ways, no secret on the label.** The gateway generates its own key pair; the enrolment (certificate request, mTLS client certificate, `cloud-enrol_001.proto`) stays, only how the gateway proves itself and finds the cloud changes. **Pairing code:** the operator clicks "Add gateway", the cloud shows a one-time code (15 min) that carries the cloud's address; the user gives it to the gateway through the Bluetooth app, or through a setup page in the LAN that only opens for a few minutes after the gateway button is pressed. **Same LAN:** the gateway finds a cloud in its LAN by itself (mDNS / DNS-SD) and waits as pending until the operator approves it, comparing the fingerprint on its label. **Known:** a maker builds the cloud's address in and registers the gateway's public key beforehand; the user scans the label's QR code in the UI. The claim token on the sticker and the factory gateway registry as the only way go. Decided 2026-12-01. | CRA Annex I Part I (2)(b) secure by default, (d) authentication; EN 18031-1: no universal default credentials | A self-hosted cloud has no factory registry, and a secret printed on a sticker is a shared credential |
| K1 | **No pre-shared join key: EDHOC with a key pair per node.** A node generates its static key pair at first boot (in the application's flash; the crypto runs there with nrf_oberon, TF-M's minimal profile has no room for it, `doc/join/library.md`) — nothing secret is installed in production or the lab. The join is EDHOC (RFC 9528, static Diffie-Hellman keys both sides), whose OSCORE context (RFC 8613, RFC 9668) carries the CoJP Join Request and Response (RFC 9031) as before. At the first join both sides keep the other's public key (trust on first use): the join server the node's, the node the network's join key; every later join is authenticated both ways, and a joined node refuses other networks. Replaces the PSK of plan 5.1 (decided 2026-12-01). | RFC 9528, RFC 9668, RFC 8613, RFC 9031; CRA Annex I Part I (2)(e) confidentiality in transit (no network key in plain text), unique credentials per device | No secret to handle in production, no key shared by all devices; an eavesdropper on the join learns nothing |
| K2 | **Network keys change by Key Index.** The join server sends the new MAC key pair to every node by unicast over its OSCORE context (C1), with the time to switch; at that time every node takes the next Key Index into use (-4 6.4.3.1: "increase of the key index by one when taking a new key in use") and accepts the old index until its counters roll. A node that missed it joins again (K1, no approval needed). Removing a node always changes the network keys. Decided 2026-12-01. As built (plan 5.5, 2026-12-02, proposed by Claude, confirmed by the user 2026-12-02): no switch time to the node — the gateways open with the next pair from the start, so a node seals with it as soon as it has it; the gateways seal with it once every joined node holds it (at the latest after `rekey.switch_s`), and in the grace of `rekey.grace_s` they open with the old pair and seal to a node that still uses it with it (instead of "until its counters roll"); the cloud runs the phases (`doc/cloud/network-config.md`). | -4 5.9, 6.4.3.1 (Key Index); CRA Annex I Part I (2)(b) reset, (h)/(k) limit the impact of an incident, (m) removal | All nodes share the network keys: a removed or lost node keeps them until they change |
| P1 | **Two profiles, one stack.** The **OpenNR+ profile** (the rules of this table; how a node gets its airtime is configuration — airtime rules per device class, in the manner of Contiki-NG's Orchestra; configuration by unicast, our OTA, our messages) is the default and is in every build. The **smart-city profile** (ETSI TS 103 874-2, with Configuration Data Distribution and optionally the ETSI OTA of TS 103 874-4) is a set of build modules, off by default; a network runs one profile, named in its network configuration (C2). The core offers fixed extension points and never depends on a module; a module spans stack, gateway host and cloud. Details: "Profiles". Decided 2026-11-30, nothing built. | TS 103 874-1 4.1 (a device may support several profiles, together or separately); TS 104 047-2 4.1 (without a profile the vendor declares a configuration from the core specifications) | The user of the stack decides how his network works — battery nodes on rare dedicated slots, mains nodes that always listen, anything between; a product that must work with other makers' devices needs the ETSI profile. One stack serves both, and a build carries only what its product uses |
| E1 | **Routers are appointed by their parent; not every node routes.** A node says it can route (RD Capability IE: both modes) only while its cost is at most `mesh.router_max_cost` (A1). Only its parent makes it a router: by the parent's own choice, the children at the edge of its cell first, up to `mesh.routers_per_parent`; or because a node without a parent asked for one ("route for me", below) and the child passed that on — then the parent appoints it while below its limit, else waits until a router without children gives the role back. A router opens its cell on its parent's word and on nothing further up: a node deals with its next parent only. The two limits per parent are settings, `assoc.max_children` and `mesh.routers_per_parent` (never above the first; checked together). A router without a child for `mesh.router_idle_s` gives the role back (re-associates as PT only); its parent then appoints on need only ("route for me"): the next at the edge would be idle too (decided by the user 2026-12-03, "yes b", after a simulated hall where 14 of 19 routers had no child). A node without a parent asks with "route for me", an RD Broadcast that names nobody (decided by the user 2026-12-03, "1a"); members that listen always and may route pass it on, the parent appoints the one that heard it best — one router per asker, the limit holds. The parent names the channels near it in the appointment — its own, its parent's, its routers' — for the new cell to keep off: on one frame grid two cells on a channel collide, and a scan of one frame does not see sparse beacons (T3). So the new router also measures every channel for one Cluster Beacon period (2 s), not one frame, before it chooses: it then sees the cells of other branches too (decided by the user 2026-12-04; two cousins on one channel had cut off the end of a hall). Never used: a role chosen from how many routers a node hears, from a count of the network's routers, or by overhearing a join nobody answered. Decided by the user 2026-12-03 (the scheme proposed by Claude after the user rejected "every node routes"; the children per parent as a setting and "based on the next parent" by the user). | -1 5.3.1 ("an autonomous decision of the RD"); -4 5.2.2 (any RD may broadcast once it chose a channel), 6.4.3.5; the two messages are OpenNR+ IEs (-4 6.3.4) | Routers spread evenly with the tree and only where they are needed; the spares are the children that can route but were not appointed; forming and healing do not wait for the gateway |
| L1 | **No loops, by four rules.** A node never takes its own child as parent, and an FT refuses its own parent. A router without a parent beacons route cost 255, "no route", at once. While that spreads (one cluster beacon period per possible level) it takes only an FT whose cost is not higher than its own last cost; afterwards any. A packet's hop limit ends a circle, and a router that gets an uplink packet from its own parent, or its own packet back, leaves that parent. Decided by the user 2026-12-03 (proposed by Claude; stricter than RPL-lite, which lets a node sink and repairs). **The cost comes down in beacons (4.5c-2):** a router associates with CB_M 0 and keeps receiving its parent's Cluster Beacons — the Route Info IE is carried only there — so a change, "no route" too, reaches the next level within a beacon period (2 s) without any traffic, and a dead parent is noticed after `loss.max_missed` beacons; leaves keep CB_M 1 (they forward nothing). Decided by the user 2026-12-04, "yes" (proposed by Claude: until then every node used CB_M 1 and a router two levels down never heard its parent's cost change). | -4 6.4.3.2 (route cost 0–255, a tree needs at most 254: 255 is ours; the IE in beacons), 5.8.4 / 6.4.3.18 (CB_M); -5 5.3.4 (hop limit) | A circle carries nothing to the gateway and raises costs for ever |
| H1 | **A lost parent: said at once, the leaves held.** A router that lost its parent shows "no route" in its next beacon and keeps its cell. The routers below it move if they have another parent, else stay and show the same. Its leaves are not told for `mesh.orphan_hold_s`: it answers them, keeps their data and says "memory full" when its buffers are; after the hold it ends their associations (cause "not operating in FT mode") and searches as a plain node. Decided by the user 2026-12-03 (the hold as a setting; proposed by Claude from RPL-lite's "infinite rank, then leave after a delay"). | -4 6.4.2.6 (release causes), 6.4.3.13 (RD Status IE) | A gap its router rides out costs a leaf nothing — a search is its expensive event; a branch that cannot be saved lets go after a known time |
| F1 | **A cell changes its channel without a break.** An FT re-measures its channel while it runs and chooses again when it is loaded; it announces the next channel in its Cluster Beacons, tells the nodes that sleep by unicast, and all change at the same frame; slots, keys and time stay. No restart of the cell as a first version (the user 2026-12-03: "why not seamless? we do now something, which we have to change after?"). | -4 5.1.2 (scanStatusValid, CHANNEL_LOADED 80 %), 6.4.2.3 (Next Cluster Channel) | A cell stuck on a channel that turned bad is not a reliable mesh, and a restart throws every child out |
| N1 | **Draw, don't align.** What does not have to coincide must not: a choice is drawn from a hash of the node's Long RD ID (as Orchestra places a node's slots by a hash of its MAC address) or from a random number, a timer fires at a random point between half and the whole of its interval (as RPL-lite's), a search starts at a random channel. Only what shares one radio is planned together: inside a router its cell and its slot with its parent, inside a cell its children's slots — there a hash is the starting point and the plan's check makes it certain. Applied in 4.5c: a router's beacon frame and the frames of its cell (an offset to its parent's), its random access window, the search's first channel and the moment of "route for me", the pauses between searches. Periods inside a cell stay multiples of each other (the plan needs it); between cells sharing a channel a pair of slots that meets once meets every time, which only moving one of them ends (-4 5.4.3). Decided by the user 2026-12-04 ("it sounds like bad design when things align too easy … most things are random based, e.g. the MAC address"), after every router of one level beaconed in the same frame and two cells on one channel destroyed each other's beacons. | -4 5.4.2, 5.4.3 | Whatever lines up by default collides by default, and then every time |
| Q1 | **QoS 0 or 1 per message; QoS 1 is the standard's ARQ.** The application chooses per message: 0, best effort; 1, exactly once — the destination's CVG confirms, the sender repeats until it did or the lifetime ends, duplicates are dropped; unicast only. QoS 1 is a CVG flow of service type 4 (W1's type 2 stays for QoS 0). Events that must not be lost are kept by the node application in flash until the cloud confirmed each; that is the application's, not the stack's. Decided by the user 2026-12-03 (the two levels and the events' ring as the earlier product had them). | -5 6.2.2 (service type 4), 6.2.5, 6.2.10, 6.2.11, 6.3.9 | Over several hops a hop's acknowledgement no longer proves the message arrived; what sat in a router that died is lost and the sender never learns it |

Mandatory and therefore not a choice: random Short RD ID plus Long RD
ID (-4 4.2.3), the 8 LSB of the Network ID in the physical header
(-4 4.2.3.1).

## Profiles (decided 2026-11-30, not built)

A **profile** is a complete, coherent way to run a network: how a node
gets airtime, how configuration reaches it, how it is updated. OpenNR+
has two. Only the first is built; this section fixes where the second
plugs in, so that code written before it does not close the door.

| | **OpenNR+ profile** (`onrp`, default) | **Smart-city profile** (`smcb`) |
|---|---|---|
| Defined by | this document ("Implementation choices") | ETSI TS 103 874-2 (Smart Metering, City, Buildings) |
| Made for | whatever its user configures: battery buttons and sensors, mains-powered nodes, routers — one network may hold all of them | mains-powered lights and meters, devices of several makers in one network |
| MAC access | airtime rules chosen per device class by configuration (below): dedicated slots (R1), random access, always listening, … | fixed: random access into the receiver's RACH resources, both directions; no scheduled access |
| PHY | MCS and length by configuration (C2) | MCS1, 1–8 subslots |
| Data PDU | DATA MAC PDU header, link HPC (S1), T2 in the ACK | Unicast header, Security Info (One-time HPC) and Measurement Report in every PDU; plain ACK at MCS0 |
| Association | kept by the data and keep-alive (4.2f), periods by configuration | renewed within 48 s; Keep Alive and Configuration Request / Response PDUs |
| Beacons | RACH, Route Info | + Load Info, Neighbouring IE, the beacon timing rules, power control to −88 dBm |
| Configuration | by unicast from the join server (C1) | Configuration Data Distribution (`cdd`, -5 Annex C) — required by the profile |
| Software update | OpenNR+ OTA (O1, M1, R2; later plan) | OpenNR+ OTA, or the ETSI one (`etsi-ota`, TS 103 874-4) |
| Join | CoJP on our endpoints (4.3b) | the same; the profile only says how it is carried (its 10.3) |
| Application data | our messages on our endpoints (W1) | the same (the profile leaves the format open) |
| DLC / CVG | one data plane for both: the access profile's (W1, built in 4.3c) | |

### Airtime rules (OpenNR+ profile)

How a node gets airtime is not built into the OpenNR+ profile; its user
decides, as with the rules of Contiki-NG's Orchestra. An **airtime
rule** is a small unit that puts entries into the node's timetable
(`sched`); a **device class** is a named list of rules with their
parameters, held in the network configuration (C2) and given to a node
when it joins. The classes "battery", "mains" and "router" are defaults,
not code. **As built (4.7), decided by the user 2026-12-02: the
AirtimePolicy, decided by the network.** The airtime belongs to the
network: the FT allocates (-4 5.8.5), the gateway is the network app,
the node defines nothing and follows. A link is described in the
standard's terms — Repetition and Length of its Resource Allocation, or
none (random access only) — plus what the standard leaves to the
implementation (listen in every n-th allocation, receiver always on). A
policy is one struct: a name, a label for the UI, its link and which of
its fields are configuration (`airtime.<policy>.<field>`, C2; the stack
derives keys and ranges). The stack has only `default`; names such as
"battery" are the app's, not the standard's. Which node gets which
policy is code at the FT: the app's selection from the node's facts
(Power Const, FT Mode of its Association Request, its Long RD ID,
joining) and what the network knows of it (its hardware model). The FT
sends the link in the Association Response (Resource Allocation IE and
the OpenNR+ airtime IE). The gateway reports its policies to the cloud,
which shows them; a router gets its children's links from the gateway
(built with the mesh routing). A policy's own mechanism in the frame
needs the timetable with priorities: with 4.5 (proposed by Claude).
`doc/stack/mac.md`, "Airtime policies".

| Rule | What it puts into the timetable | Standard | State |
|---|---|---|---|
| Beacons | the FT's Cluster and Network Beacons; a PT's beacon windows while it is not synced | -4 5.1.5 | built |
| Random access | windows anyone may send into, with LBT and backoff (the standard's RACH): the FT's, announced in its beacons, for the association and the uplink data of a link without allocation | -4 5.3, 6.4.3.4 | built (association; data: 4.7, 2026-12-02) |
| Dedicated slots | a link's own UL and DL resources (scheduled access): length in subslots, repetition, "listen every n-th" | -4 5.4, R1 | built, per policy: Repetition, Length 2–8 subslots, listen every n-th (4.7) |
| Always listening | a node the FT told so keeps its receiver on between its other entries: data at any time, no waiting | impl. | built (4.7) |
| More while there is data | further slots at once while a queue is not empty (the remaining segments of a long message) | -4 5.4, 6.4.3.18 | open |
| Broadcast window | a window for group / OTA blocks, given by unicast | R2, M1 | open |
| Parent link | a router's slots towards its parent; they win over its own cluster's | T1 | 4.5 |
| Own rule | code of the product, through the same interface | — | open |

What stays fixed whatever the rules: the binding choices above (who may
tell whom what, and how: R1, S1, C1, …), the regulatory limits, and one
radio per node — the timetable settles conflicts by priority. A class
without regular uplinks cannot keep its clock through the ACK (T2); it
follows the beacons before it sends, and pays for that in listening.

The smart-city profile, seen from here, is one fixed class (random
access in both directions, nothing else) plus what TS 103 874-2
prescribes around it. Its module reuses these rules; it is not a second
timetable.

**Build modules** (each off by default, each with its own folder
`firmware/stack/src/profile/<name>/`):

| Module | Standard | Needs | Parts |
|---|---|---|---|
| `smcb` | TS 103 874-2 | `cdd` | stack (a second MAC mode); host: reads the radio's module list; cloud: the profile in the network configuration |
| `cdd` | TS 103 636-5 Annex C | the core only | stack (endpoints 0x8004 / 0x8005; the version rides in the Route Info IE of the beacons, the content goes by unicast); host: passes the content to the radio; cloud: makes the content |
| `etsi-ota` | TS 103 874-4 | `cdd`; CVG SDUs of 1 280 octets | stack (endpoint 0x8007); host: fetches image blocks from the cloud on demand, so the radio needs no image store; cloud: image store |

Dependencies point one way: `smcb` → `cdd` → core, `etsi-ota` → `cdd`.
`cdd` and `etsi-ota` belong to the smart-city profile: in an OpenNR+
network they would break C1 and O1.

Rules:

1. **One profile per network**, named in the network configuration
   (C2). A profile's values (MCS1, 48 s, −88 dBm, …) are a preset of
   that configuration, not constants.
2. **A module depends on the core; the core never includes a module's
   header.** A default build holds the OpenNR+ profile only.
3. **The rules of "Implementation choices" are the OpenNR+ profile.**
   A module follows TS 103 874 where that requires something else,
   inside the module only, and lists these points in its document.
4. **A module is a vertical slice**: its stack part, its handler on the
   gateway host, its part in the cloud, and its messages. The radio
   reports its modules to the host, the gateway to the cloud, a node in
   its join; the join server refuses a node that lacks a module its
   network uses.
5. **A build declares what it holds** — the PICS pro forma of
   TS 104 047-2 Annex B is the list — and the test cases of
   TS 104 047-2 that apply run in the simulator. For the OpenNR+
   profile the tested configuration is the one we declare from the core
   specifications (its clause 4.1).

Extension points — new code keeps to them:

| Point | Contract | OpenNR+ | Smart-city |
|---|---|---|---|
| MAC data service | `onrp_mac_data_send()`, `onrp_mac_data_max()` and the TX / RX indications (`onrp/mac/data.h`) are the only way the DLC reaches the MAC. How a PDU gets its airtime stays below this line | the airtime rules of the link's class | the peer's RACH resources (the random access rule) |
| PDU composition | The codec (`src/mac/pdu/`) encodes and decodes every header and IE of -4 6.3 / 6.4, whatever the profile. Which header and IEs go into a PDU, and what the ACK carries, belongs to the profile's MAC | as built | TS 103 874-2 clause 11 |
| Beacon content | The FT builds a beacon from a list of IE sources within a size budget | RACH, Route Info | + Load Info, Neighbouring; `cdd`: the version in Route Info |
| CVG endpoints | A user of the CVG registers its endpoints and the service it needs | application, CoJP (`onrp/cvg/ep.h`) | + 0x8004 / 0x8005, 0x8007 |
| Data plane | DLC service type 2 with the Delay and Hop-count fields in the routing header, CVG service type 2 (Data EP IE, segmentation in the CVG): W1, built in 4.3c. The largest SDU is build configuration (`ONRP_NET_SDU_MAX`) | 256 octets | 1 500 (`etsi-ota`: 1 280) |
| Gateway | The host link (`M` / `D`) and MQTT carry the CVG endpoint through. The host has one handler per endpoint it knows; an SDU on any other endpoint is published as it is on a generic topic, not dropped | application, CoJP | + the modules' handlers; another maker's endpoints reach the cloud raw |

**IPv6 (TS 103 874-3) is not designed.** Its endpoints 0x8002 / 0x8003
stay reserved and nothing above blocks it, but it is more than a module:
the gateway would route instead of translating to MQTT, and nodes get
addresses made of the sink's and their own Long RD ID. If it is wanted:
as a second framing of the same application messages (6LoWPAN-compressed
IPv6 / UDP header in front of the Envelope, built by the stack without
Zephyr's network stack), so that there is still one application path and
the host may end it or forward it as real UDP. A plan of its own decides.

Limits: a profile fixes the radio layers only — the endpoints for
application data, their format and the authentication protocol stay
system specific, so "profile conformant" does not mean that another
maker's application understands ours. Networks that mix both profiles
are not planned. The existing MAC (`src/mac/core/`) has the OpenNR+
profile's first rules built in for three fixed classes; it moves to
rules and classes from the configuration in plan 4.7 (before the
router of 4.5), and behind the other extension points when
the smart-city module is built, not before.

## Physical numbers (μ = 1, β = 1)

| Unit | Duration | Modem ticks (69.12 MHz) |
|---|---|---|
| Frame | 10 ms | 691 200 |
| Slot (24 per frame) | 416.67 µs | 28 800 |
| Subslot (2 per slot) | 208.33 µs | 14 400 |

Payload per packet (transport block size, TS 103 636-3 cl. 5.3), bytes:

| Packet length | MCS0 | MCS1 | MCS2 | MCS3 | MCS4 |
|---|---|---|---|---|---|
| 1 subslot | 0 | 4 | 7 | 11 | 18 |
| 1 slot | 17 | 37 | 57 | 77 | 117 |
| 2 slots | 50 | 103 | 157 | 209 | 311 |
| 4 slots | 115 | 233 | 343 | 463 | 700 |

One subslot carries almost nothing: the STF and the physical header
take most of it. A data packet is at least one slot; an ACK cannot
share the data packet's slot.

## Power profiles (nrf91 backend: Nordic radio modes)

| Profile | nrf91 radio mode | Between operations | LBT | Use |
|---|---|---|---|---|
| `IMMEDIATE` | `LOW_LATENCY` | IDLE (RX/TX partly on) | yes | gateway, routers listening most of the time |
| `STANDBY_LBT` | `LOW_LATENCY_WITH_STANDBY` | STANDBY / SLEEP | yes | battery nodes that need LBT (random access) |
| `STANDBY_NO_LBT` | `NON_LBT_WITH_STANDBY` | STANDBY / SLEEP, only RX or TX path on | no | battery nodes on allocated resources |

The MAC spec requires LBT only for random access (-4 5.3.1); scheduled
resources are chosen by the router's scan. So a battery node can use
the cheapest profile for its allocated slots and switch only for random
access. The cost of a profile switch is one of the measurements.

## Repository conventions

- tybus: event bus + `static const` state tables; cross-module events in
  the app's `events.h`, module-private ones in the `.c`.
- Radio-timed work runs in the stack's own thread (here: the PHY event
  thread), not in the tybus scheduler; tybus carries control and
  reports.
- Contract headers shared by node and gateway hold timing constants
  that must agree on both sides, derived from each other.

## Open

- Backend hosting location; an HSM for the network's join key.
- Regulatory check of the scheduler against EN 301 406-2.
- Modem firmware updates over the mesh (delta DFU) next to app OTA.
- Interop test against Nordic's MAC firmware once our MAC runs.
- DLC / CVG (`doc/stack/dlc.md`): sending the remaining segments
  of a long DL sooner (one per listen occurrence today; Buffer Status +
  DLdataReception, -4 6.2.2 / 6.4.3.18); CVG ARQ for "exactly once";
  an ETSI company block for the endpoint numbers.
- Airtime policies: built (4.7, `doc/stack/mac.md` "Airtime
  policies"); open: the timetable that settles conflicts by priority, for
  a policy's own entries (with 4.5); a changed link to an associated node
  without a new association (Reconfiguration, -4 5.10); a router getting
  its children's links from the gateway (with the mesh routing); each
  device's policy in the cloud.
- Profiles (P1): nothing built. First step when one is wanted: a plan
  of its own with the module's document (what it requires, where it
  leaves the OpenNR+ rules).
- Time sync across hops — decided: through the ACK (T2). Each node
  follows its parent (gateway = root), never its children; routers
  correct drift as a rate, not in steps, so their subtree sees a
  smooth clock. Background (TS 103 636-4 V2.2.1):
  - 5.5.1: HARQ feedback goes in subslot n+3 (or n+HARQ feedback
    delay+1) after the subslot n where the reception ended — counted
    in the receiver's subslot grid. Nordic's reference computes
    STF + length + delay instead (equal only for a perfectly synced
    sender).
  - 6.3.4: IE type 111110 (and 11110 for 0/1-byte short IEs) is
    reserved for proprietary extensions → the correction goes there.
  - ACK size: MAC Header Type 1 + DATA MAC PDU header 2 + short
    escape IE 2 = 5 B (2-byte value: 7 B); with MAC security mode 1
    + 5 B MIC (5.9.1). One subslot carries 4/7/11/18 B at MCS1/2/3/4,
    so an authenticated 1-subslot ACK needs MCS3 (1-byte value) or
    MCS4 (2-byte value).
  - The correction must be authenticated, or forged ACKs desync nodes.
  To verify: the scheduled start vs. on-air offset (ping-pong `dev`,
  ~0.3 µs per direction at MCS1/0 dBm/low latency) across MCS, size,
  TX power, power profile, LBT and board.

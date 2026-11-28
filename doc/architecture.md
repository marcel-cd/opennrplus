# Architecture

Status: design agreed 2026-11-27. Built: the PHY port with the nrf91
and sim backends, the MAC PDU codec, the MAC core (4.2d: FT channel
scan and beacons, PT search and frame sync; 4.2e: last-minute scan,
random access, association with MAC security mode 1, child table and
allocations; 4.2f: data on the allocation with HARQ, the time
correction T2, the link HPC, keep-alive and loss), the simulator and
the ping-pong test app. Decisions here are binding until
changed in this file.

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
| Standard | MAC TS 103 636-4 V2.x and DLC/CVG TS 103 636-5 V2.x, formats bit-exact. Subset first, the rest added later. |
| IP | None over the mesh. Applications use framed messages (nanopb envelopes) through the OpenNR+ API. |
| Radio | nRF91x1 with Nordic's PHY-only firmware (`mfw-nr+-phy`, 2.0.0 supports Release 2), `nrf_modem_dect_phy` API. Nordic's MAC firmware is not used. |
| Nodes | nRF9151, battery and mains powered. Demo nodes: Thingy:91 X (BME688, ADXL367, nPM1300, button, RGB LED). |
| Gateway | ESP32 host + nRF9151 radio: Ethernet + PoE + Wi-Fi, LTE as add-on module. First gateway (2026-11-27): nRF9151 DK as radio + Olimex ESP32-PoE-ISO as host (classic ESP32, Ethernet on its EMAC, isolated 802.3af PoE), both CE-marked, in a 3D-printed enclosure — plan `doc/plans/01_gateway/`. A custom board (ESP32-S3 + nRF9151 SiP, `hardware/gateway/`) comes later. |
| Messages | The `_001` envelopes (`proto/`), TinyFrame types and chunking, carried as convergence-layer payload. |
| Backend / join server | Single-operator cloud in `cloud/` (decided 2026-11-27): one operator, no tenants, no master view. Runs the CoJP join server (JRC, RFC 9031 over OSCORE), which hands out the MAC keys, Long RD ID and configuration (C1). Hosting location and trust model still open. |
| Licence | Apache-2.0 (`LICENSE`, `NOTICE`). |

## Layers

```
App (tybus modules)
 └─ OpenNR+ API    unicast (QoS), to-root, broadcast, group, sleep, callbacks
     ├─ CVG        TS 103 636-5 cl. 6: endpoint mux (= TinyFrame types), ARQ + duplicate removal (= QoS 1)
     ├─ DLC        TS 103 636-5 cl. 5: segmentation, routing header, uplink to sink, downlink (D1),
     │             group / broadcast by selective and hop-limited flooding (M1)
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
| DAO to root (non-storing) | Route Register IE to the backend address, naming the Source Routing ID (parent) — downlink design not fixed yet (D1) | -5 5.2.9, 5.3.3.5 |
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
recorded here. Common thread: a battery node does not listen to
beacons once it is synced (it syncs through the ACK, T2), so nothing
it needs may arrive only in a beacon or broadcast.

| ID | Rule | Spec basis | Why |
|---|---|---|---|
| S1 | **Security counters per link, set by unicast.** Beacons always carry Security IV type "One time HPC" (or go as plain text); a beacon never carries "Resynchronizing HPC". A link's HPC is initiated and resynchronised only in unicast MAC PDUs: the association itself uses "One time HPC" (-4 5.8.4 / 5.8.5), so the link HPC is set up by the first unicast PDUs after it ("Resynchronizing HPC" or "One time HPC with HPC request"), never by a beacon (wording decided 2026-11-28). | -4 5.9.1.3, 6.4.3.1 (Table 6.4.3.1-2): initiating / resynchronising by unicast is a defined procedure; the beacon variant applies only when the FT initiates there | A node that sleeps through beacons must not lose its link's counter because of a beacon it missed |
| R1 | **Resource allocation per link, by unicast.** The Resource Allocation IE goes only in unicast MAC PDUs (Association Response; Reconfiguration for changes), never in a beacon or broadcast. | -4 5.4.2, 6.4.3.3 | Allocations are per link and must be acknowledged (HARQ / ARQ); beacons are not, and would grow with the cluster |
| R2 | **No Group Assignment.** The Group Assignment IE is not used. Bulk OTA: the router gives each child the OTA window by unicast Resource Allocation (R1) — the same window for all, each child told separately — and sends each block once into it with the RD Broadcasting header (M1). Alternatives: per-child unicast, or the cluster's random-access resources. | -4 5.11 is optional ("may"); -4 5.2, 6.3.3.4 | Group state would have to reach every member by beacon; an OTA campaign is rare, one unicast per child is cheap, and a broadcast into a unicast-allocated window needs no group state |
| M1 | **Multicast and broadcast through the standard routing, forwarded deterministically.** Group addresses come from the multicast range of the Long RD ID space (range by configuration, C1). Downlink to a group or to all: routing type 011 (selective flooding down the tree); local: routing type 101 (hop-limited flooding). Each router forwards a packet once — per child, or as one RD Broadcasting transmission into a window its children got by unicast (R1, R2) — drops duplicates by source + sequence number and stops at the hop limit. Whether to forward never depends on probability, neighbour counts or load. A node that missed a broadcast fetches the data by unicast. | -4 4.2.3.2, 5.2, 6.3.3.4; -5 5.2.8.3, 5.2.8.4.1 | Predictable airtime and power; Trickle-style suppression (MPL) needs nodes that listen all the time, battery nodes don't |
| A1 | **Parent choice without Load Info.** No Load Info IE. A node picks its parent by route cost (Route Info IE) and link quality (RSSI / SNR). A full router rejects the association with the standard reject cause. | -4 6.4.3.10 is optional | Route cost + link quality is what RPL-lite uses; fewer beacon bytes |
| C1 | **Configuration by unicast.** Network configuration reaches each node by unicast, from the join server (end-to-end secured, the CoJP model of RFC 9031) or by Reconfiguration. No broadcast of configuration descriptions / versions for on-request download. Before the DLC is implemented: check whether TS 103 636-5 Annex C is mandatory — if so, revisit. | -4 5.10; -5 Annex C to check | Configuration comes from the join server, not from neighbours |
| C2 | **All timings and options are dynamic configuration.** Every MAC / mesh timing and option (beacon periods, RACH layout and contention window, allocation cycles per device class, keep-alive and loss limits, TX power, MCS, channel policy, HARQ retransmissions, …) lives in a versioned network configuration held by the cloud. Firmware only carries defaults. The configuration reaches the gateway over the host link and every other node by unicast (C1: Join Response, later management messages); values the standard signals over the air (beacon periods, RACH IE, Resource Allocation, Association Control) are taken from it by the FT. Changes apply at runtime, without reflashing. | -4 6.4.2.3, 6.4.3.3, 6.4.3.4, 6.4.3.18 carry most of these per FT / per link; the values themselves are implementation choices | One firmware for many installations; tuning airtime and latency without a firmware update |
| T1 | **Router beacon timing reported once.** A router tells its parent its own beacon timing in the Association Request ("Time to next"), and again only when it changes (Reconfiguration) — never periodically. | -4 6.4.2.4 | The timing is fixed per cluster; periodic reports cost airtime |
| T2 | **Time sync through the ACK.** The parent measures the child's uplink STF against its slot grid and returns the error in the ACK (proprietary IE, -4 6.3.4 type 111110 / short 11110), sent at the received STF + a fixed delay. The child re-anchors on it and refines its drift estimate; it needs beacons only to (re)join. The ACK receive window uses a fixed, configured guard sized from measured jitter — not adapted per neighbour from observed ACK timing. As built (4.2f, design given for the step, 2026-11-28): the ACK is sealed before the uplink it answers (no AES in the HARQ interrupt), so it carries the error of the child's previous uplink, tagged with that uplink's SN and RV; the guard is `t2.guard_us` (doc/stack/mac.md, "T2 implementation"). | -4 6.3.4 (proprietary IE) | Measured: ±0.4 µs after 1 s sleep, no extra wake-up for sync (doc/node/pingpong.md); fixed guard = predictable power budget |
| D1 | **Downlink routing: not fixed yet.** Selective Source Routing (-5 5.2.8 / 5.2.9, Route Register IE) vs. routes kept per router is decided before the DLC routing is implemented. Uplink (route cost towards the sink) comes first. Group and broadcast traffic is covered by M1. | -5 5.2.8, 5.2.9 | Open on purpose |
| O1 | **OTA commit without a time.** Mesh OTA: bulk per hop (R2, M1), unicast repair, local verify, then a two-phase commit. The commit message carries only the image ID; a node installs when it receives it — no switch time, no countdown. A node that misses the commit drops the staged image after a timeout. | — (application, above CVG) | Same contract as `OnrpMeshOtaCommit` (`proto/mesh-messages_001.proto`); install-on-receipt needs no network-wide clock |

Mandatory and therefore not a choice: random Short RD ID plus Long RD
ID (-4 4.2.3), the 8 LSB of the Network ID in the physical header
(-4 4.2.3.1).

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

- Backend hosting location and trust model (EDHOC instead of PSK, HSM).
- Regulatory check of the scheduler against EN 301 406-2.
- Modem firmware updates over the mesh (delta DFU) next to app OTA.
- Interop test against Nordic's MAC firmware once our MAC runs.
- Downlink routing (D1).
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

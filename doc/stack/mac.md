# MAC (plan 01, tasks 4.2 and 4.5)

Status: agreed 2026-11-28 (values: see Configuration). The
binding rules (S1, R1, A1, T2, …) are in `doc/architecture.md`; this
file fixes the parameters and the frame layout. 4.2 builds the base:
one FT (the gateway radio, sink) and several PTs (Thingy:91 X), single
hop, TS 103 636-4 V2.2.1. 4.5 adds routers (see "Mesh" below); the
base is built so that a router is "FT role + PT role" in one device. Choices the spec leaves open are marked
"(impl.)".

## Steps

| Step | Content | Test |
|---|---|---|
| 4.2a ✓ | PHY API: physical header type 1 and type 2 (format 000 / 001) with HARQ process, NDI, RV and feedback info in both directions; HARQ response fast path (`nrf_modem_dect_phy_tx_harq` from the PCC callback); RSSI measurement and RSSI reporting during RX | `pp` still runs |
| 4.2b ✓ | MAC PDU codec: MAC header type, common headers, multiplexing header, IEs and messages used below, bit-exact; unit tests (ztest on `native_sim`) against the spec tables | `make -C firmware/stack test` (68/68, 2026-11-28) |
| 4.2c ✓ | PHY port (`doc/architecture.md`, Layers): instance-based interface in the standard's terms, today's code becomes the `nrf91` backend; MAC core skeleton (instance-based, event-driven, no OS) with its configuration (C2) and Zephyr shell; `sim` backend + discrete-event simulator with a channel model (`doc/stack/sim.md`) | `make -C firmware/stack test` (91/91 with the simulator: FT broadcast to 2 PTs, range, collisions, LBT, RSSI, HARQ timing, determinism; 2026-11-28); `pp` on the boards: to re-run after flashing |
| 4.2d | FT: channel scan and selection, Network and Cluster Beacon. PT: scan, beacon decode, frame sync | in the simulator, then: Thingy logs the DK's beacons and SFN |
| 4.2e | Random access with LBT, association with reject cause / rejectTime, child table, Resource Allocation in the Association Response (R1) | simulator, then a Thingy associates; full FT rejects |
| 4.2f | Data on the allocation with HARQ, time correction (T2), keep-alive, loss detection, re-association | simulator (many nodes), then 2 Thingys, 24 h |

MAC security mode 1 (S1) is on from the start (decided 2026-11-28): 4.2b
includes the security IEs and ciphering/MIC, 4.2e–f run encrypted.
Until CoJP delivers the keys (4.3), they are pre-shared: the gateway
gets them in `!F`, the Thingy from its configuration.

## Configuration (C2)

Every value below is a **default** of the network configuration
(`doc/architecture.md`, C2): versioned, held by the cloud, delivered to
the gateway over the host link and to every other node by unicast (C1).
The FT computes its frame map and the values it signals over the air
(beacon periods, RACH IE, Resource Allocation, Association Control)
from it at runtime. "decided" = confirmed 2026-11-28; "default, tune in
6.1" = starting value, set from the measurements of the end-to-end run.

| Key | Default | Status | On air |
|---|---|---|---|
| `beacon.cluster_period_ms` | 2000 | decided | Cluster Beacon period code 6 |
| `beacon.network_period_ms` | 4000 (longest allowed) | decided | Network Beacon period code 6 (the Network Beacon itself is mandatory, A.2.1) |
| `rach.every_frames` | 10 (every 100 ms) | default, tune in 6.1 | RACH IE Repeat 01, Repetition 10 |
| `rach.length_slots` | 2 | default, tune in 6.1 | RACH IE Length |
| `rach.cw_min_sig`, `rach.cw_max_sig` | 1, 1 (CW 8 / 256) | default, tune in 6.1 | RACH IE |
| `alloc.repeat_frames.battery` | 250 (2.5 s) | decided via `listen_every`, see below | Resource Allocation Repetition |
| `alloc.listen_every.battery` | 4 (→ 10 s) | decided | — (impl.) |
| `alloc.repeat_frames.mains` | 100 (1 s) | default, tune in 6.1 | Resource Allocation Repetition |
| `alloc.repeat_frames.router_parent` | 10 (100 ms) | default, tune in 6.1 (4.5) | Resource Allocation Repetition |
| `keepalive.ul_period` | 10 s | decided | Association Control ULPeriod code 0 |
| `keepalive.forget_after` | 3 × UL period | decided | — |
| `radio.tx_power_dbm` | 10 | decided | PLCF TX power, Clusters Max TX Power |
| `radio.mcs` | 1 | default, tune in 6.1 | PLCF MCS |
| `radio.channel` | 0 = scan band 1 | default, tune in 6.1 | Cluster channel |
| `harq.max_retx` | 3 | default, tune in 6.1 | — |
| `loss.max_missed` | 3 | default, tune in 6.1 | — |
| `security.mode` | 1 (S1) | decided | MAC header, Security Info IE |

**Appointments longer than 2.55 s.** The Resource Allocation repeats at
most every 255 frames. A battery Thingy therefore gets an allocation
every 250 frames (2.5 s) and uses only every 4th occurrence (10 s): the
FT sends downlink to it only in those (FT's choice of DL scheduling),
the Thingy listens only in those and sends only when it has something
or the keep-alive is due. Which occurrence counts is fixed by the SFN
cycle (impl.). Events do not wait for it: they go through the RACH.

## Frame map (µ = 1: 10 ms frame, 24 slots, 48 subslots)

Computed from the configuration. With the defaults:

```
subslot  0 1 | 2 3 4 5           | 6 .............................. 47
         beacon (beacon frames)  | 7 scheduled blocks of 6 subslots
               | door (every 10th | [UL UL gap gap DL DL] × 7
               |  frame, 2 slots) |
```

- **Beacons** at slot 0 (cl. 6.4.2.3, no Frame Offset): Cluster Beacon
  every 200th frame, Network Beacon in slot 0 halfway between two.
- **Door (RACH)** in subslots 2–5 of every 10th frame: 0.8 % of the
  time reserved; a newcomer or an event waits at most 100 ms.
- **Blocks:** UL 2 subslots, gap D (HARQ processing time, default 2,
  cl. 5.5.1: feedback at n + D + 1), DL 2 subslots carrying the HARQ
  feedback and DL data. A larger modem `harq_feedback_delay` makes the
  blocks longer.
- **Allocation per child (R1):** one block per allocation cycle,
  Allocation Type 11 (DL + UL), only in the Association Response or a
  Reconfiguration. Position = hash(Long RD ID) over the block positions
  of the cycle (7 × 250 = 1750 at 2.5 s); on a collision the next free.

## Fixed choices (not configuration)

| Item | Value | Note |
|---|---|---|
| Channel scan | band 1, RSSI-1 per subslot over one frame per channel, free ≤ −85 dBm; all-free first, else fewest busy (cl. 5.1.2) | scanStatusValid 300 s; last-minute scan from the RSSI of the FT's continuous RX (cl. 5.1.3) |
| Network ID, FT Long RD ID | from the host (`!F`) | PT: configured until CoJP |
| Short RD ID | random at boot, regenerated on collision (cl. 4.2.3.3) | |
| PT temporary Long RD ID | from the device ID until the JRC assigns one | |
| Power profile | FT: IMMEDIATE. PT: STANDBY_LBT (LBT for RA) | STANDBY_NO_LBT for scheduled slots later |
| Association request | over RA, PLCF type 2 format 001, so the response window is one frame (cl. 6.4.3.4) | the FT needs the decoded request before it answers |
| Association response | normal TX in that frame, type 2 format 001; Resource Allocation + Association Control + RD Capability IE | |
| Access Token | FT puts a random 32-bit Beacon Nonce in every beacon, PT always echoes it, FT checks the last 3 (impl., resolves cl. 5.8.2 / 5.8.4 / 5.8.5) | |
| Association Control | CB_M = 1 (PT stops receiving beacons, T2), DLdataReception 0 | FT capability CB_MC = 1 |
| HARQ | UL format 000, FT answers at n + D + 1 via the modem's HARQ response with the DL PDU prepared in advance; DL format 000, PT feedback in its next UL; RV order 0, 2, 3, 1 | then the CVG layer (QoS 1) |
| Time correction (T2) | proprietary IE (short 11110 / normal 111110), signed 32-bit modem ticks, computed in the PCC callback | |
| Security | MAC security mode 1 (S1), pre-shared keys until CoJP (4.3) | |
| Crypto for MAC security | Software AES (CTR, CMAC) in the application image, not through TF-M (decided 2026-11-28): callable from the HARQ responder in interrupt context, no TF-M partition change. The network keys sit in normal RAM (product: debug port locked). The long-lived device key for CoJP may move to the protected side later | replaces the PSA/TF-M backend of `src/mac/sec/crypto_*`; to do before 4.2e |

## Mesh (4.5)

- **Router = FT + PT.** Towards its parent a router is a PT (association,
  one allocation, T2 corrections); towards its children it is an FT with
  the same frame layout as the gateway, on its own channel (scan), with
  a Route Info IE in its beacons (route cost = parent's + ≥ 1).
- **Rate-locked, phase chosen once (impl.).** Every modem clock is off
  by some ppm. A router with a free-running frame would see its parent
  appointment wander through its own frame (at 10 ppm once every
  ~17 min) and collide with its own beacon, RACH or children. So the
  router runs its own frames at the **parent's rate** (it applies the
  drift it learns from T2), but picks the **phase** itself: after
  associating it places its own frame so that the parent appointment
  falls into a block it keeps free. Its children track the slow rate
  adjustments through their own T2 corrections (sub-µs per cycle, far
  inside the guard).
- **Parent change:** the router keeps its frame phase (its children do
  not notice), follows the new parent's rate, and reserves the block
  where the new parent appointment lands. If that hits its beacon or
  RACH area, it shifts its frame once and its children re-sync (rare).
- **Parent link cycle:** routers are mains powered, so the router ↔
  parent allocation may repeat more often than once per second (e.g.
  every 10 frames), which keeps the per-hop delay small.
- **One radio:** while the router talks to its parent (on the parent's
  channel) it cannot serve its own cell; the parent appointment wins,
  the reserved block makes sure nothing else is planned there.
- **Downlink:** per D1 (task 4.4).

## PHY fast path

The HARQ response must be scheduled directly in the modem's PCC
callback, with the DL PDU already built
(`nrf_modem_dect_phy_tx_harq`). The PHY therefore calls a MAC
responder in the modem callback context for type 2 format 000 packets
addressed to us: the responder returns the prepared buffer (and fills in
the time correction from the PCC's STF time); the backend schedules it.
All other events go through the PHY event thread as today.

As built in 4.2a, port terms since 4.2c (contract:
`firmware/stack/include/onrp/phy/harq.h`), with these differences and
details:

- The responder (`onrp_phy_harq_responder_set(phy, fn, user)`) runs in
  the modem library's IPC **interrupt** (ISR stack), must not block and
  has `caps->harq_budget` (nrf91: 50 µs). The PDU is built and secured
  in the thread beforehand; the responder only patches it (T2
  correction). The sim backend calls it at header time.
- The PHY computes the start time: subslot n + D + 1 of the grid set
  with `onrp_phy_harq_timing_set(phy, grid, D)` (FT: its frame start), n
  from STF + length − GI, so a sender up to one GI (18.5 µs) late still
  hits its subslot (impl.). Without a grid the STF counts as a subslot
  boundary (= Nordic's STF + length + D). D defaults to the modem's
  `harq_feedback_delay`; the MAC signals the same D in its RD Capability
  IE.
- The response's feedback is forced to format 1 for the sender's
  process with NACK; the modem sets ACK when the PDC CRC passes. Its own
  header may be format 001 or 000 (DL data that wants feedback).
- **Continuous RX does not receive format 000** (modem). The FT listens
  to HARQ uplinks with semi-continuous or single-shot RX, which stop
  after the unicast; 4.2d–e plan their RX around that.
- Every response the responder returns ends in one OP_DONE, also when
  it never reached the modem (`ONRP_PHY_ERR_NOT_SENT`).
- Open: with S1 the correction is under the MIC, so the MIC (AES-CMAC
  over the PDU) must be computed in the responder. Check before 4.2e whether
  the PSA / CC310 path is ISR-safe and fast enough; otherwise software
  AES on the few blocks of an ACK PDU.

## Open points

- Band 1 channel numbers and centre frequencies (TS 103 636-2), STF + GI
  duration for RA start positions (TS 103 636-3): to check before 4.2c.
  The PHY assumes GI = 4/9 symbol (`ONRP_PHY_GI_TICKS`), to verify too.
- The modem's `harq_feedback_delay`, HARQ process count, soft buffer
  and bands: read and logged at init since 4.2a (`onrp_phy_caps(phy)`,
  `pp latency`); note the hardware values here and size the block from
  them.

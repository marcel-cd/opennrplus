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
| 4.2d ✓ (sim) | FT: channel scan and selection, Network and Cluster Beacon. PT: scan, beacon decode, frame sync | `make -C firmware/stack test` (111/111, 2026-11-28; `tests/sim`: FT picks the quiet channel, fewest busy, then fewest possible; `radio.channel` overrides; re-scan after 300 s without a lost beacon; beacons at slot 0 on the periods, Network Beacon halfway; new period at runtime; octets byte-exact; PT finds an FT on an unknown channel after one pass, 22.2 s; under ±20 ppm the first prediction is 80 µs off, then ≤ 1 tick; route cost before RSSI). Boards: "Bench test 4.2d" below, to run after flashing |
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
| `beacon.count_to_trigger` | 4 | default, tune in 6.1 (impl. value) | Cluster Beacon countToTrigger (mobility, not used by our PTs yet) |
| `beacon.rel_quality_db` | 3 | default, tune in 6.1 (impl. value) | Cluster Beacon RelQuality |
| `beacon.min_quality_db` | 3 | default, tune in 6.1 (impl. value) | Cluster Beacon MinQuality: the PT takes an FT only above MIN_SENSITIVITY_LEVEL + this (5.1.4) |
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
| `radio.channel` | 0 = scan band 1 | default, tune in 6.1 | Cluster channel. ≠ 0: the FT uses it without scanning, the PT searches only there |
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
  As built (4.2d): Cluster Beacons from frame 0; the next one comes
  where the last one's period field said, so a new period applies after
  it (C2). Network Beacons every network period from half a cluster
  period on; a frame with a Cluster Beacon carries only that.
- **Door (RACH)** in subslots 2–5 of every 10th frame: 0.8 % of the
  time reserved; a newcomer or an event waits at most 100 ms. As built
  (4.2d): the door starts after the Cluster Beacon. With the defaults
  (MCS1) the Network Beacon is 34 octets (1 slot) but the Cluster Beacon
  39 (3 subslots: Beacon header 8, Cluster Beacon 6, RACH IE 9, RD
  capability short 2, Access Token 6, Route Info 8).
- **Beacon area (decided 2026-11-28):** in a frame that carries a beacon
  (Cluster or Network, 1 in 200 resp. 400 frames), the beacon gets the
  first 2 slots (subslots 0–3). Scheduled blocks that overlap them are
  skipped in exactly those frames; every other frame uses those
  subslots normally. Cost about 0.5 % of the block capacity; the beacon
  stays at the robust MCS and has room to grow. The PT's beacon window
  is sized for 2 slots (`pt.c`, 4.2d bench fix). Where the door and the
  blocks sit in the frame is fixed in 4.2e under this rule.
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
| Channel scan | band 1, RSSI-1 per subslot over one frame per channel, free ≤ −85 dBm; all-free first, else fewest busy (cl. 5.1.2) | scanStatusValid 300 s; last-minute scan from the RSSI of the FT's continuous RX (cl. 5.1.3). As built (4.2d, `src/mac/core/chan.c`, `ft_scan.c`): channels = band 1 of the radio's capabilities, every second carrier from the lowest (1657 … 1677 = 11, the set without overlap, TS 103 636-2 5.4), from a random start; possible ≤ RSSI_THRESHOLD_MAX = −52 dBm − max TX power (-4 7.2; max TX power from the power class, -2 Table 6.2.1-1; class I: −75 dBm); unmeasured or saturated subslots count as busy; after fewest possible the lower highest RSSI-1. Re-scan when scanStatusValid expires, each channel in a frame without own beacons; the FT stays on its channel (moving needs Next Cluster Channel in the beacons first). No last-minute scan yet (needed before 4.2e announces resources) |
| FT selection (PT) | cl. 5.1.4, A1 | As built (4.2d, `pt.c`, `pt_select.c`): every candidate channel (or only `radio.channel`) for one cluster period + 2 frames (C1: the PT has the network's configuration); every FT of our Network ID noted (PLCF Short Network ID + Beacon header 24 MSB); RSSI-2 ≥ MIN_SENSITIVITY_LEVEL (−99.7 dBm, the reference sensitivity of TS 103 636-2 Table 7.2-1) + MinQuality; lowest route cost (no Route Info = worst), then RSSI-2; none passes: the strongest. A Network Beacon alone gives channel and time of the next Cluster Beacon |
| Frame sync (PT) | grid from the Cluster Beacon | As built (4.2d, `pt_grid.c`): frame start = Cluster Beacon STF, SFN from it; drift between two Cluster Beacons, smoothed by 1/4; RX window per Cluster Beacon ± (50 ppm × time since the last + 50 µs); `loss.max_missed` misses in a row: sync lost, search again. Until T2 (4.2f) the PT follows every Cluster Beacon |
| Network ID, FT Long RD ID | from the host (`!F`) | PT: configured until CoJP |
| Short RD ID | random at boot, regenerated on collision (cl. 4.2.3.3) | |
| PT temporary Long RD ID | from the device ID until the JRC assigns one | |
| Power profile | FT: IMMEDIATE. PT: STANDBY_LBT (LBT for RA) | STANDBY_NO_LBT for scheduled slots later |
| Association request | over RA, PLCF type 2 format 001, so the response window is one frame (cl. 6.4.3.4) | the FT needs the decoded request before it answers |
| Association response | normal TX in that frame, type 2 format 001; Resource Allocation + Association Control + RD Capability IE | |
| Access Token | FT puts a random 32-bit Beacon Nonce in every beacon, PT always echoes it, FT checks the last 3 (impl., resolves cl. 5.8.2 / 5.8.4 / 5.8.5) | As built (4.2d): a new nonce per beacon (Network and Cluster), the last 3 kept |
| Beacon PDU | plain text (S1), PLCF type 1 (cl. 5.2.3) at `radio.mcs` / `radio.tx_power_dbm` | As built (4.2d, `ft_beacon.c`): Beacon header, Network Beacon or Cluster Beacon + RACH IE (door: Repeat 01 every `rach.every_frames`, `rach.length_slots` slots, CW from config, response window 4 subslots — impl., revisit in 4.2e), RD capability short IE (CB_MC = 1, D, MCS headroom), Access Token, Route Info (sink = own Long RD ID, cost 0); all mux headers with a length (MAC_Ext 01) |
| Association Control | CB_M = 1 (PT stops receiving beacons, T2), DLdataReception 0 | FT capability CB_MC = 1 |
| HARQ | UL format 000, FT answers at n + D + 1 via the modem's HARQ response with the DL PDU prepared in advance; DL format 000, PT feedback in its next UL; RV order 0, 2, 3, 1 | then the CVG layer (QoS 1) |
| Time correction (T2) | proprietary IE (short 11110 / normal 111110), signed 32-bit modem ticks, computed in the PCC callback | |
| Security | MAC security mode 1 (S1), pre-shared keys until CoJP (4.3) | |
| Crypto for MAC security | Software AES (CTR, CMAC) in the application image, not through TF-M (decided 2026-11-28): callable from the HARQ responder in interrupt context, no TF-M partition change. The network keys sit in normal RAM (product: debug port locked). The long-lived device key for CoJP may move to the protected side later | As built: `src/mac/sec/` — CMAC and CTR (`crypto.c`) on an AES-128 block backend (`aes.h`); keys expanded, CMAC subkeys derived at import; no lock, no allocation, no PSA. `CONFIG_ONRP_MAC_SEC_AES_PORTABLE` (default, also simulator and PC tests): own plain C, one 1 KiB table, ≈ 0.7–0.95k cycles per block = 11–15 µs at 64 MHz (estimate), not constant time. `_OBERON`: nrfxlib's nrf_oberon, bitsliced, constant time, ≈ 1.75k cycles = 27 µs (estimate). MIC over a 20-octet PDU = 2 blocks: ≈ 25–32 µs portable, ≈ 58 µs nrf_oberon |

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
- With S1 the correction is under the MIC, so the MIC (AES-CMAC over
  the PDU) is computed in the responder: software AES, see "Crypto for
  MAC security" (20-octet PDU: 2 blocks, ≈ 25–32 µs portable). Open for
  4.2e: whether the responder also runs CTR over the ciphered part (2
  more blocks) or applies a keystream prepared with the PDU in the thread.

## Bench test 4.2d (boards)

What the simulator cannot show: the real radio, its timing and clocks.
The user flashes (never the agent).

**Setup A — the gateway.** Flash the gateway radio (nRF9151 DK,
`make -C firmware/gateway radio-build`, then its flash target) and a
Thingy:91 X with the node firmware (`make -C firmware/node build
BOARD=thingy`, `make flash BOARD=thingy`). In the host's dev shell
(`make host-shell`) push a complete `!F` — the Network ID must be the
node's `CONFIG_ONRP_NODE_NETWORK_ID` (default `0x00DECE01`), the keys
any non-zero value (beacons are plain text, S1), channel 0 = scan:

```
radio-net set 0x00DECE01 0x00000001 00112233445566778899aabbccddeeff 0f0e0d0c0b0a09080706050403020100 0
```

The radio console (`make radio-monitor`) shows the scan and the start:

```
scan: 11 channels from 16xx, one frame each (free <= -85 dBm, possible <= -75 dBm)
scan: channel 1665 (free 48, possible 0, busy 0 of 48)
cluster channel 1665 by scan of 11 channels: free 48 possible 0 busy 0
FT 0x00000001 (short 0x…) on channel 1665: Cluster Beacon every 200 frames, Network Beacon every 400, MCS1, power code 10
```

`mac status` there counts the beacons; the host's heartbeat state is 2
(MAC running). On the Thingy: `mac pt start`. It logs every beacon it
hears while searching, chooses after one pass over the 11 channels
(≈ 22 s), then one line per Cluster Beacon (every 2 s):

```
Cluster Beacon from FT 0x00000001 (0x…) ch 1665 SFN 44, RSSI -52.5 dBm, cost 0
PT: 1 FT(s) heard, chose 0x00000001 on channel 1665 (cost 0, RSSI -52 dBm)
synced to FT 0x00000001 on channel 1665, SFN 44 at … us, offset 0 ticks (0 ns), drift 0 ppb (not yet), RSSI …
tracking FT 0x00000001 on channel 1665, SFN 244 at … us, offset … ticks (… ns), drift … ppb, RSSI …
```

It works if the SFN goes up by 200 (mod 256) per line, `offset` stays
small once the drift is measured (sub-µs expected; the number to note
here), and `mac status` shows no "missed" and no "lost".

- Runtime configuration (C2): on the radio, `mac set
  beacon.cluster_period_ms 500` — after the next Cluster Beacon the
  Thingy tracks one every 0.5 s without losing sync.
- Override: `radio-net set … 1671` on the host — the radio restarts on
  1671 without a scan; the Thingy logs "sync lost" after 3 missed
  beacons and finds the FT again on 1671 after one pass.

**Setup B — two node boards** (no gateway): on a DK with the node
firmware `mac ft start` (`mac set radio.channel 1671` first to skip the
scan), on the Thingy `mac pt start`. `mac stop` before using `pp` again.

## Open points

- Moving the cluster to another channel (re-scan finds a better one, or
  the own channel turns loaded): needs Next Cluster Channel / Current in
  the beacons (6.4.2.2, 6.4.2.3) and the PT following it. Not built.
- Last-minute scan (5.1.3) and excluding busy subslots from announced
  resources (5.1.2 step 8): before 4.2e announces the door and allocates.
- Checked against TS 103 636-2 / -3 V2.2.1 (2026-11-28): band 1 channels
  1657–1677 on a 0.864 MHz raster, neighbours ≥ 1.728 MHz apart (-2
  5.4) — the scan's every-second-carrier list is the set without
  overlap; MIN_SENSITIVITY_LEVEL = reference sensitivity −99.7 dBm (-2
  Table 7.2-1); RSSI_THRESHOLD_MAX = −52 dBm − max TX power (-4 7.2),
  max TX power per power class from -2 Table 6.2.1-1 (class I 23 dBm →
  −75 dBm); GI = 4/9 symbol = 18.52 µs at µ = 1 (-3 5.2.1, Table 4.3-1).
  The modem reports the power class counted from 1: the nRF9151 says
  "2" for band 1 and sends at 21 dBm without an over-limit error, so
  class II = 21 dBm (busy threshold −73 dBm); band 4 says "3" = class III
  = 19 dBm (bench, 2026-11-28).
- Zephyr shell `now()` (4.2c open point, done in 4.2d): the kernel clock
  (32768 Hz) extrapolated from one modem time read per second; error
  −90 µs … +1.1 ms, inside the 2 ms margin (`mac_zephyr_clock.c`). To
  confirm on the board.

- STF duration for the RA start positions (TS 103 636-3): to read
  before 4.2e implements random access.
- The modem's `harq_feedback_delay`, HARQ process count, soft buffer
  and bands: read and logged at init since 4.2a (`onrp_phy_caps(phy)`,
  `pp latency`); note the hardware values here and size the block from
  them.

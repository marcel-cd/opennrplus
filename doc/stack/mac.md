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
| 4.2e ✓ sim + board | Random access with LBT, association with reject cause / rejectTime, child table, Resource Allocation in the Association Response (R1), MAC security mode 1 on the association, last-minute scan, frame map as built | `make -C firmware/stack test` (127/127, 2026-11-28; `tests/sim` 54: every PDU sent fills its transport block, a sealed one arrives with RX length = TBS and opens — "Bench finding" under Bench test 4.2e; one PT associates sealed, battery class, both sides agree on block / repeat / SFN, PT in standby+LBT; two PTs collide with CW 0, back off (CW 1, 2) and both get in; FT full → "no HW capacity", no request during the 5 s rejectTime, again rejected, PT1 releases, PT2 gets the place; stale Beacon Nonce → "security error" with the Association Nonce; foreign key / changed octet dropped without answer; plain request → "non-secured"; a real PT's request replayed → dropped; Short RD ID conflict → cause 2, new Short RD ID, accepted; 6 PTs of two classes: no two blocks meet, none on the busy subslots 20–22, none in the beacon area of a beacon frame or the door of a door frame; door with subslot 11 busy announced as 8–10; PT re-associates after an FT restart and keeps its place after its own restart; FT release reaches a mains PT after 0.8 s, a battery PT at its listen occurrence after 8.9 s; same seed, same trace). Boards (bench 2026-11-28, "Bench test 4.2e" below): a Thingy associated encrypted ~0.5 s after its sync, both sides agree on the allocation (UL subslot 16, DL subslot 20, every 250 frames, listen every 4) |
| 4.2f ✓ (sim) | Data on the allocation with HARQ, time correction (T2), link HPC (S1), keep-alive, loss detection, re-association ("Data on the allocation" below) | `make -C firmware/stack test` (141/141, 2026-11-28; `tests/sim` 66: an SDU up with ACK in the answer at n + D + 1; a payload error → NACK → RV 2, same NDI → delivered once; DL data waits for the battery PT's listen occurrence (7.1 s in the test) and arrives there, ACK in its next UL 2.5 s later, a lost DL TB again at the next listen occurrence; 3 PTs in adjacent blocks every frame: 600 SDUs in 2 s, none lost, no window refused; T2 alone for 1 h at FT +20 / PT −20 ppm: 361 corrections, grid error ≤ 2 ticks (28 ns), drift −39 999 ppb, no beacon heard; T2 missing → beacons again, then T2 again; keep-alive every 10.0 s when idle, nothing else sent; FT forgets a silent child 30.1 s after its last uplink; FT gone → 3 answers missed → lost → associated again when it is back; link HPC set up by the first uplink, then DATA headers, replays refused both ways; plain mode; same seed, same trace). Boards: "Bench test 4.2f" below, to run after flashing; then 2 Thingys, 24 h |

MAC security mode 1 (S1) is on from the start (decided 2026-11-28): 4.2b
includes the security IEs and ciphering/MIC, 4.2e–f run encrypted.
Until CoJP delivers the keys (4.3), they are pre-shared: the gateway
gets them in `!F`, the Thingy from its configuration — as built (4.2e)
the shell command `mac keys <cipher> <integrity>` (32 hex digits each,
an optional `0x`, the byte order of the host's `radio-net`); since
2026-11-28 stored in the node's flash, and the PT starts by itself after
a reset ("Bench setup").

## Configuration (C2)

All values come from the settings file, `firmware/conf/<name>.conf`
(plan 4.10, `doc/stack/settings.md`). Two kinds (C2 as narrowed by the
user 2026-12-03: "an open stack has to be dummy proof"):

**Fixed:** what a running network cannot change without breaking it.
Set when building, given to the MAC once (`struct onrp_mac_fixed`), no
key, no setter; the build checks that they fit together.

| Setting | Default | On air |
|---|---|---|
| `CONFIG_ONRP_NET_MCS` | 3 (decided by the user 2026-12-03; MCS2 4.3c–4.5) | PLCF MCS of everything the FT sends, the link's in the OpenNR+ airtime IE. A PT: the highest it takes (RD Capability Max MCS); it sends at its FT's beacon MCS until associated, then at the link's; an FT rejects a PT below its MCS ("no radio capacity", impl.) |
| `CONFIG_ONRP_NET_PART_LEN` | 4 subslots | a link's UL / DL part where its airtime policy leaves the length open (0); at MCS3 a 209-octet block, 180 octets of payload up, 173 down |
| `CONFIG_ONRP_NET_DOOR` | 8 subslots (two parts) | RACH IE Length |
| `CONFIG_ONRP_NET_SECURITY` | 1 (S1) | MAC header, Security Info IE |
| `CONFIG_ONRP_PHY_RX_MAX_LEN`, `CONFIG_ONRP_NET_SDU_MAX`, `_TX_BUFS`, `_RX_BUFS` | 256, 256, 4, 4 | — (buffers) |

**Runtime keys:** every value below is the **initial** value of the
network configuration (`CONFIG_ONRP_CFG_<KEY>` in the file): versioned,
held by the cloud, delivered to the gateway over the host link (built
2.4: `doc/cloud/network-config.md`, the radio applies it at runtime) and
to every other node by unicast (C1; not built yet). The cloud may set a
key only within its safe range (`src/mac/config/cfg_ranges.h`: no value
in it breaks the network; the radio refuses a configuration outside, the
build a file outside).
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
| `rach.cw_min_sig`, `rach.cw_max_sig` | 1, 1 (CW 8 / 256) | default, tune in 6.1 | RACH IE |
| `airtime.<policy>.<field>` | the policy's own values (the stack's `default`: repetition 100, the network's length, listen_every 1, always_listen 0; the length is code, never a key (4.10); the gateway's: "Airtime policies") | default, tune in 6.1 | Resource Allocation Repetition and Length; repetition 0: no Resource Allocation IE; the rest in the OpenNR+ airtime IE ("Airtime policies") |
| `assoc.max_children` | 32 (= `ONRP_MAC_CHILD_MAX`, the table) | default (impl.) | more get reject cause "no sufficient HW capacity" |
| `join.max_pledges` | 2 | default (4.3b) | — (impl.): children the FT takes without MAC security at a time, for the join only ("Join path"); 0: none, a plain request gets reject cause 3 |
| `join.pledge_time_s` | 120 | default (4.3b) | — (impl.): after that the FT releases a pledge (Association Release, cause 0) |
| `join.window_s` | 120 | decided (J2) | — (impl.): the join server's Local window, for one node (`doc/join/protocol.md`; gateway host) |
| `join.session_s` | 180 | default (2.5) | — (impl.): a join server session unused this long is free again (gateway host) |
| `join.retry_after_s` | 30 | default (2.5) | — (impl.): the Join Response's `retry_after_s` to a pending pledge (gateway host) |
| `join.reply_s` | 60 | default (5.2) | — (impl.): the pledge starts EDHOC over when no answer came this long (node) |
| `join.attempts` | 3 | default (5.2) | — (impl.): EDHOC runs a pledge makes on one network before it gives up there (node) |
| `join.search_s` | 180 | default (5.2c) | — (impl.): a join that has not associated with a network announcing joining after this long ends; the node goes back to what it was (node, battery) |
| `rekey.retry_s` | 30 | default (5.5) | — (impl.): the join server hands a node that has not answered the next MAC key pair again after this long (gateway host) |
| `rekey.switch_s` | 300 | default (5.5) | — (impl.): how long the cloud hands the next pair out before the gateways seal with it (cloud) |
| `rekey.grace_s` | 600 | default (5.5) | — (impl.): how long the gateways still open with the old pair after the switch (cloud) |
| `assoc.reject_time_s` | 60 | default, tune in 6.1 | Association Response rejectTime (code 4); also the PT's pause after the FT released it (impl.). A Short RD ID conflict is rejected with 0 s |
| `keepalive.ul_period` | 10 s | decided | Association Control ULPeriod code 0 (4.2f: the PT's KeepAlivePeriod, counted in the FT's frames; the FT's value in the response is binding) |
| `keepalive.forget_after` | 3 × UL period (safe: at least 3) | decided | — (4.2f: the FT drops a child without an uplink for that long) |
| `radio.tx_power_dbm` | 10 (safe: 0..23 dBm, decided by the user 2026-12-03) | decided | PLCF TX power, Clusters Max TX Power |
| `radio.channel` | 0 = scan band 1 | default, tune in 6.1 | Cluster channel. ≠ 0: the FT uses it without scanning, the PT searches only there |
| `harq.max_retx` | 3 | default, tune in 6.1 | — (4.2f: per TB, both directions; then the TB is given up) |
| `loss.max_missed` | 3 (safe: at least 2) | default, tune in 6.1 | — (PT: Cluster Beacons missed in a row while it follows them; associated, answers missing in a row) |
| `t2.guard_us` | 50 | default, tune in 6.1 (4.2f) | — (the fixed guard of the windows on the allocation, T2; in front of a window right after another operation only what the radio's gap leaves: 1 844 ticks = 27 µs on the nRF9151) |
| `t2.fallback_after` | 3 | default (impl., 4.2f) | — (PT: UL periods without a correction until it follows the Cluster Beacons again) |

**Appointments longer than 2.55 s.** The Resource Allocation repeats at
most every 255 frames. A battery Thingy therefore gets an allocation
every 250 frames (2.5 s) and uses only every 4th occurrence (10 s): the
FT sends downlink to it only in those (FT's choice of DL scheduling),
the Thingy listens only in those and sends only when it has something
or the keep-alive is due. Which occurrence counts (as built, impl.):
every 4th counted from the first one the Resource Allocation IE names —
both sides know that frame; the "SFN cycle" does not work, 256 being no
multiple of 250. Events do not wait for it: they go through the RACH.

## Frame map (µ = 1: 10 ms frame, 24 slots, 48 subslots)

Computed by the FT from its radio (D, the minimum gap between two
operations) and the configuration (`src/mac/core/fmap.c`). As built
(4.2e) with the nRF9151 values and the defaults:

```
subslot   0 1 2 3 4 5 6 7 | 8 ..... 15 | 16 ... 23 | 24 ... 31 | 32 ... 39 | 40 ... 47
block     0               | 1          | 2         | 3         | 4         | 5
a block:  UL UL | gap gap (D = 2) | DL DL | guard guard (G = 2)
beacon frames (1 CB + NB, 3 per 4 s): beacon area 0-3, block 0 not used
door frames (every 10th):             door 8-11, block 1 not used; block 5 kept for the answers
```

- **Block** = UL 2 subslots | gap D | DL 2 subslots | guard G. D is the
  HARQ processing time (cl. 5.5.1: feedback at n + D + 1), so the DL
  answers the UL of the same block. The guard (new in 4.2e) is sized
  from the measured gap: the FT turns from the DL TX of one block to the
  UL RX of the next, and the nRF9151 needs 26 956 ticks (1.87 subslots)
  between two operations: G = ⌈gap / subslot⌉ = 2, pitch 8, **6 blocks
  per frame**. The 4.2d sketch (7 blocks of 6 back to back) would leave
  0 ticks there. Inside the block D = 2 subslots = 28 800 ticks covers
  the UL → DL turn with 1 844 ticks to spare. A larger D or gap
  lengthens the blocks (D = 6: 4 blocks).
- **Beacon area** (decision c): subslots 0–3, only in frames that carry
  a beacon. Block 0 overlaps it. Two periodic sets of frames {a + i·p}
  and {b + j·q} meet exactly when a ≡ b mod gcd(p, q), so the FT gives
  block 0 only at a phase whose occurrences never meet a Cluster or
  Network Beacon frame: block 0 is used in every frame except beacon
  frames, and the PT needs no knowledge of the beacon frames (it stops
  listening to them with T2). Cluster Beacon 39 octets (3 subslots at
  MCS1, 4 at MCS0), Network Beacon 34 (2): both fit.
- **Door (RACH)**: the fixed door's subslots (`CONFIG_ONRP_NET_DOOR`)
  from the first block boundary after the beacon area: subslots 8–15
  (8) in every `rach.every_frames`-th frame from frame 0. The blocks it
  meets, with the guard G after it (the radio turns from the door's RX:
  8–17), are not given at phases that meet a door frame — on the FT's
  grid blocks 1 and 2, on that of 4-subslot parts blocks 0 and 1 (impl.;
  found 2026-12-03: an answer right after a door ending on a block
  boundary clashed with the door's RX). The FT receives the door area
  (continuous RX for its Short RD ID; opened up to 1 844 ticks early:
  what the guard of block 0 leaves after the gap). 10 start positions
  (STF + GI = 5 760 ticks, TS 103 636-3 5.1/5.2.1: STF 14/9, GI 4/9
  symbol); an Association Request at MCS1 (47 octets, 3 subslots) fits
  at positions 0–2.
- **Response block**: the last block (5, subslots 40–47) is not given at
  phases that meet a door frame; the FT answers random access there, or
  in the first block free in that frame within the window (no child, no
  beacon or door, no scan, no other TX, no busy subslot). From the end
  of a request (subslot ≤ 11) to subslot 40: 29 subslots = 6 ms for
  event, decipher, decide, build, seal and the TX lead (Zephyr: 0.42 ms
  + 2 ms margin).
- **Last-minute scan** (5.1.3, DECT_PROTECTED; `ft_lms.c`): RSSI-1 of
  one frame on the cluster channel two frames before every Cluster
  Beacon (in before the beacon is built) and at least every 80 frames
  (dectProTime for scheduled resources, 800 ms). That frame taken — a
  child's occurrence, a door, a router's PT time — an earlier one, never
  the frame right before a beacon: a whole frame measured there leaves
  the radio no gap for the beacon (plan 4.5a, 30 nodes: every beacon
  of two routers was refused). The first one in frame −2 (the FT's grid
  starts two frames after the channel is known; a router's in the
  latest frame before frame 0 its PT does not use);
  valid 1.6 s. Busy subslots (> RSSI_THRESHOLD_MAX = −73 dBm at power
  class II) are left out of the door the Cluster Beacon announces (the
  longest free run of the door area; Validity 0 if none, impl.; 5.3.2)
  and of the allocations (no block with a busy UL or DL subslot; blocks
  with only free subslots first, then "possible", 5.4.2). Subslots the
  FT's children use in the measured frame keep their status (5.1.2
  step 6).

**Capacity** (defaults since 4.6: parts of 4 subslots, a door of 8): 4
blocks per frame (pitch 12) = 400 per second. Positions (phase × block)
per Repetition and what the rules take away (the gateway's policies,
"Airtime policies"):

| Policy | Repetition | Positions | Not given | Usable |
|---|---|---|---|---|
| `battery` | 250 frames (2.5 s) | 1000 | blocks 0, 1 (the door with its guard, 8–17) and 3 (the response block): 25 phases each (≡ 0 mod 10 meet a door frame; the beacon frames among them) | 925 |
| `default` | 100 (1 s) | 400 | blocks 0, 1, 3: 10 each | 370 |
| `router` | 10 (100 ms) | 40 | blocks 0, 1, 3: 1 each | 37 |

With parts of 2 subslots (4.2e–4.5): 6 blocks a frame, 1445 / 579 / 57
usable. Across Repetitions an allocation blocks the phases of the other
that are congruent modulo the gcd (a block every 100 frames takes 5 of
the 250-frame phases of its block). Today the child table binds first:
32 per FT (`ONRP_MAC_CHILD_MAX`, `assoc.max_children`). Reserved
airtime: blocks 0, 1 and 3 in every 10th frame (7.5 % of the blocks;
the beacon frames are among them), the guard 2 of 12 subslots of every
block (the price of the radio's gap).

**Allocation per child (R1, as built):** one Resource Allocation IE in
the Association Response: Allocation Type 11 (DL first, then UL), Add 0,
ID 0 (unicast), Repeat 001 every Repetition frames of its link,
SFN 1 = the first occurrence is the next frame with that SFN (at most
`repeat` frames after the response, so one SFN value names it),
Validity 0xFF, lengths = the policy's part. Position = hash(Long RD ID)
(MurmurHash3 finaliser) mod (repeat × blocks of that part length's
grid), on a clash the next free position; a child that associates again
keeps its place while its link is unchanged, named by its next
occurrence. The policy: "Airtime policies" below.

## Airtime policies (4.7, as built)

The network decides which airtime a node's link gets, the node follows
(`doc/architecture.md`, "Airtime rules"; decided by the user 2026-12-02,
`include/onrp/mac/airtime.h`). The FT allocates (-4 5.8.5), the gateway
is the network app.

- **A link** (`struct onrp_airtime_link`) in the standard's terms:
  Repetition (frames between allocations; 0: none, random access only)
  and Length (subslots of its UL and DL part) of the Resource Allocation
  (6.4.3.3); and what the standard leaves to the implementation:
  `listen_every` (the node listens in every n-th allocation) and
  `always_listen` (its receiver is on between its operations).
- **A policy** (`struct onrp_airtime_policy`): a name, a label for the
  UI, its link and which fields are `tunable`. The stack derives the keys
  `airtime.<name>.<field>` (field: `repetition`, `length`,
  `listen_every`, `always_listen`), their ranges (0–255, 2–8, 1–255, 0–1)
  and hashes (FNV-1a, how the configuration keeps them); the network
  configuration sets them (C2), the radio gets them in `!C`. The stack
  has one, `default` (repetition 100, length 4, every allocation, all
  tunable, always registered); the app registers its own at start-up
  (`onrp_airtime_policy_register()`: a bad name or label, a value out of
  range or a key hash taken refuse it).
- **The selection is code** at the FT: the app's function
  (`onrp_airtime_selector_set()`) from the node's facts — its Association
  Request's Power Const and FT Mode (6.4.2.4), its Long RD ID, joining
  (no MAC security) — to a policy; NULL, no selector, or a policy not
  registered: `default`. The node defines nothing.
- **The FT tells the node** (`ft_assoc.c`, `pt_resp.c`): the Resource
  Allocation IE (none for Repetition 0) and in every accepted response
  the OpenNR+ airtime IE (escape IE, sub-type 3, 3 octets:
  `include/onrp/mac/ie.h`) with its length, `listen_every` and
  `always_listen`. A response without it (another FT): every allocation
  listened to, never always listening (impl.). The link is checked at the
  FT (`core/airtime.c`): length 2..8 and its transport block within the
  PDU buffers at the MCS, `listen_every` at least 1.
- **The gateway's policies** (`firmware/gateway/radio/src/modules/mac/
  gw_airtime.c`): `battery` (Power Const: every 250 frames, listened to
  every 4th = 10 s), `router` (FT Mode: every 10 frames), `listening` (a
  Thingy:91 X without Power Const, from the fleet table: no allocation,
  always listening), else and every pledge `default`; all with parts of
  4 subslots (4.6). The radio reports
  them to the host (`!A`, `doc/gateway/host-link.md`), the host to the
  cloud (`GatewayStatus.airtime`), where the Network page shows them with
  their tunable fields. On a node, `mac power battery|mains|default` sets
  its Power Const (stored; default: the board).
- **Routers** (decided by the user 2026-12-02, built with the mesh
  routing): a router gets its children's links from the gateway — it
  admits a new child with `default`, reports its facts upward, the
  gateway's selection answers, the router changes the link by the
  standard's Reconfiguration (-4 5.10; proposed by Claude).
- **Part length.** Parts of L subslots have blocks of their own
  pitch, UL L | gap D | DL L | guard G (L = 5: 14, three a frame); an
  allocation is a subslot range every `repeat` frames, a clash an overlap
  of two ranges (guard included) in a common frame; the beacon area, the
  door and the response block are ranges too (`fmap.c`, `alloc.c`). The
  FT's own grid (door, response block, its unicast TX) keeps L = 2. PDU
  buffers: `CONFIG_ONRP_PHY_RX_MAX_LEN` 256 (L = 4 at MCS3 is 209 octets,
  L = 5 271), `ONRP_MAC_SDU_MAX` 224; a longer length is shortened at the
  FT to the longest whose transport block fits (at MCS3: 4). Default
  length 4 (`ONRP_AIRTIME_LENGTH_DEFAULT`, the gateway's policies too):
  pitch 12, four blocks a frame. The FT's MAC SDU size is per child
  (`onrp_mac_data_max_to()`).
- **No allocation** (Repetition 0): no Resource Allocation IE in the
  response; the node follows the Cluster Beacons (Association Control
  CB_M 0: T2 needs uplinks on an allocation).
- **Uplink by random access** (no allocation, -4 5.3; `pt_ra_data.c`): every
  UL TB — SDU, feedback, Resynchronizing HPC, keep-alive — goes into the
  FT's door with LBT and backoff, PLCF format 001 with the feedback for
  the FT's DL TB in its header, as long as half the door (at most the
  length and MAX RACH Length). The FT (`ft_ra.c`) opens it on the
  link's counter (a repeat after a lost answer: answered again, not
  delivered again) and answers in the response window at the first free
  block, filling the part: its DL TB, or a control PDU with a One time
  HPC of its own — the answer to the Resynchronizing HPC must open before
  the PT knows the link HPC. A PDU of the FT in the window is the
  acknowledgement (5.3.4); none: CW doubles, the same TB again,
  harq.max_retx.
- **Always listening** (`always_listen`; `pt_lis.c`): the FT said so in
  the airtime IE; the PT keeps a continuous RX to its Short RD ID between
  its other operations (ended the radio's gap before the next; cancelled when
  one is planned earlier). The FT sends it a DL TB at once, in the first
  free block of its own frame (format 001: a continuous RX does not
  receive format 000; impl.: its own resource, no LBT); the feedback
  comes by random access at the next door, without it within 3 door
  periods the TB goes again. Simulator: the DL arrives 2 ms after it was
  queued.
- **Without listening and without slots** a node gets DL only in the
  answer to its own uplinks (as LoRaWAN class A).
- **Bench 2026-12-02** (plan 4.7, first round: fixed classes chosen by
  both sides, the same mechanisms): a Thingy without slots, on random access, always
  listening, part 5 — reports by random access, 27 of 27 TBs answered in
  3.5 min; LED downlinks delivered and acknowledged 42–214 ms after the
  radio queued them; the battery Thingy unchanged.
- **Mechanisms.** Each stays in its own files — beacons, random access,
  dedicated slots, always listening — and a policy's link switches them.
  A policy's own mechanism (its own entries in the frame) needs the
  timetable that settles conflicts by priority: with 4.5, where a router
  first runs both sides at once (proposed by Claude).

## Fixed choices (not configuration)

| Item | Value | Note |
|---|---|---|
| Channel scan | band 1, RSSI-1 per subslot over one frame per channel, free ≤ −85 dBm; all-free first, else fewest busy (cl. 5.1.2) | scanStatusValid 300 s; last-minute scan from the RSSI of the FT's continuous RX (cl. 5.1.3). As built (4.2d, `src/mac/core/chan.c`, `ft_scan.c`): channels = band 1 of the radio's capabilities, every second carrier from the lowest (1657 … 1677 = 11, the set without overlap, TS 103 636-2 5.4), from a random start; possible ≤ RSSI_THRESHOLD_MAX = −52 dBm − max TX power (-4 7.2; max TX power from the power class, -2 Table 6.2.1-1; class I: −75 dBm); unmeasured or saturated subslots count as busy; after fewest possible the lower highest RSSI-1. Re-scan when scanStatusValid expires, each channel in a frame without own beacons, door or last-minute scan; the FT stays on its channel (moving needs Next Cluster Channel in the beacons first). Last-minute scan (4.2e): see Frame map |
| FT selection (PT) | cl. 5.1.4, A1 | As built (4.2d, `pt.c`, `pt_select.c`): every candidate channel (or only `radio.channel`) for one cluster period + 2 frames (C1: the PT has the network's configuration); every FT of our Network ID noted (PLCF Short Network ID + Beacon header 24 MSB); RSSI-2 ≥ MIN_SENSITIVITY_LEVEL (−99.7 dBm, the reference sensitivity of TS 103 636-2 Table 7.2-1) + MinQuality; lowest route cost (no Route Info = worst), then RSSI-2; none passes: the strongest. A Network Beacon alone gives channel and time of the next Cluster Beacon |
| Frame sync (PT) | grid from the Cluster Beacon, then T2 | As built (4.2d, `pt_grid.c`): frame start = Cluster Beacon STF, SFN from it; drift between two Cluster Beacons, smoothed by 1/4; RX window per Cluster Beacon ± (50 ppm × time since the last + 50 µs); `loss.max_missed` misses in a row: sync lost, search again. 4.2f: associated, it follows the beacons until the first T2 correction, then no more (CB_M = 1) — "T2 implementation" below |
| Network ID, FT Long RD ID | from the host (`!F`) | PT: configured until CoJP |
| Short RD ID | random at boot, regenerated on collision (cl. 4.2.3.3) | |
| PT temporary Long RD ID | until the JRC assigns one: a CRC-32 of the node's EUI-64, 0x00010000 or above (the JRC hands out 0x0001–0xEFFF) and off 0xFFFFFFFE / 0xFFFFFFFF | As built (5.1): the node's `identity` module, `doc/node/identity.md` |
| Power profile | FT: IMMEDIATE. PT: STANDBY_LBT (LBT for RA) | As built (4.2e): the PT core switches to STANDBY_LBT before its first random access (the node starts it there anyway). STANDBY_NO_LBT for scheduled slots later |
| Association request | over RA, PLCF type 2 format 001, so the response window is one frame (cl. 6.4.3.4) | the FT needs the decoded request before it answers. As built: "Random access and association" below |
| Association response | normal TX in that frame, type 2 format 001; Resource Allocation + Association Control + RD Capability IE | As built: in the door frame's response block (block 5), else the first free block in the window |
| Access Token | FT puts a random 32-bit Beacon Nonce in every beacon, PT always echoes it, FT checks the last 3 (impl., resolves cl. 5.8.2 / 5.8.4 / 5.8.5) | As built (4.2d): a new nonce per beacon (Network and Cluster), the last 3 kept. 4.2e: checked with and without security; the PT rebuilds a request whose nonce is no longer the latest before sending it |
| Beacon PDU | plain text (S1), PLCF type 1 (cl. 5.2.3) at the network's MCS (`CONFIG_ONRP_NET_MCS`) / `radio.tx_power_dbm` | As built (4.2d, `ft_beacon.c`): Beacon header, Network Beacon or Cluster Beacon + RACH IE (door: Repeat 01 every `rach.every_frames`, CW from config; 4.2e: the door from the frame map without busy subslots, response window value 3 = 4 subslots kept for a HARQ answer — a format 001 request waits one frame anyway, 6.4.3.4), RD capability short IE (CB_MC = 1, D, MCS headroom), Access Token, Route Info (sink = own Long RD ID, cost 0), Joining Information (the CoJP endpoint, only while joining is open; 4.9, "Join path"), Padding IE up to the transport block (5.6; 4.2e bench finding); all mux headers with a length (MAC_Ext 01) |
| Association Control | CB_M = 1 (PT stops receiving beacons, T2), DLdataReception 0 | FT capability CB_MC = 1 |
| HARQ | UL format 000, FT answers at n + D + 1 via the modem's HARQ response with the DL PDU prepared in advance; DL format 000, PT feedback in its next UL; RV order 0, 2, 3, 1 | As built (4.2f): "Data on the allocation" below. One process per direction (impl.), `harq.max_retx`; then the CVG layer (QoS 1) |
| Time correction (T2) | proprietary IE (normal 111110), tagged with the uplink it was measured on | As built (4.2f): sub-type 0x02, RV + MAC SN of that uplink, int16 ticks; the DL PDU is sealed in the thread before the uplink it answers, so it carries the correction of the child's previous decoded uplink — "T2 implementation" below. The untagged short (int8) and normal (int32) forms stay in the codec |
| Security | MAC security mode 1 (S1), pre-shared keys until CoJP (4.3) | As built (4.2e): association signalling sealed, One time HPC, counters per link — below |
| Crypto for MAC security | Software AES (CTR, CMAC) in the application image, not through TF-M (decided 2026-11-28): callable from the HARQ responder in interrupt context, no TF-M partition change. The network keys sit in normal RAM (product: debug port locked). The long-lived device key for CoJP may move to the protected side later | As built: `src/mac/sec/` — CMAC and CTR (`crypto.c`) on an AES-128 block backend (`aes.h`); keys expanded, CMAC subkeys derived at import; no lock, no allocation, no PSA. `CONFIG_ONRP_MAC_SEC_AES_PORTABLE` (default, also simulator and PC tests): own plain C, one 1 KiB table, ≈ 0.7–0.95k cycles per block = 11–15 µs at 64 MHz (estimate), not constant time. `_OBERON`: nrfxlib's nrf_oberon, bitsliced, constant time, ≈ 1.75k cycles = 27 µs (estimate). MIC over a 20-octet PDU = 2 blocks: ≈ 25–32 µs portable, ≈ 58 µs nrf_oberon |

## Random access and association (4.2e, as built)

**PT** (`pt_ra.c`, `pt_ra_plan.c`, `pt_assoc.c`, `pt_resp.c`,
`pt_listen.c`):

1. Synced, keys there (security mode 1) and association on (`mac pt
   assoc`, the default): it switches to STANDBY_LBT (5.3.1: LBT for
   random access; nothing is scheduled at that moment) and builds the
   Association Request.
2. RACH from the latest Cluster Beacon (also the one heard while
   searching): door, Repetition, SFN, MAX RACH Length, CW_MIN = 8 ×
   CWmin_sig, CW_MAX = 256 × CWmax_sig. Valid for min(2 Cluster Beacon
   periods, Validity) after that beacon (impl. reading of 5.3.3 "a
   minimum of 2 times … and the received validity"). A new RACH IE stops
   dectRachResourceFailure (5.3.3).
3. Backoff (5.3.1, 5.3.3): uniform in [0, CW_CURRENT] start positions,
   CW_CURRENT from CW_MIN (not stated, digest 5.3), counted through door
   positions only, from the first position the radio can still reach
   (STANDBY_LBT TX lead 1.7 ms + margin; unreachable ones not counted,
   impl.).
4. Where it ends: the PDU fits the rest of the door (and MAX RACH
   Length) → LBT for STF + GI before it ("free or possible" = RSSI-1 ≤
   RSSI_THRESHOLD_MAX) and PLCF type 2 format 001 to the FT's Short RD
   ID; else deferred to the next door at a random position the PDU fits
   (impl.: 5.3.3 leaves the position open — position 0 for all would line
   the deferred PTs up). LBT busy → a new backoff from the next position.
   An attempt whose LBT, TX or response window would touch the next
   Cluster Beacon window moves on (impl.). A request whose Beacon Nonce
   is no longer the latest is rebuilt before it goes to the radio.
5. Response window from subslot n + D + 1 (D: the FT's RD capability
   short IE, DECT_Delay 0), one frame (format 001 with a MAC PDU
   expected, 6.4.3.4), semi-continuous RX for its own Short RD ID. Empty
   → a collision (5.3.4): CW doubles (0 → 1) up to CW_MAX,
   dectRachResourceFailure (10 s) starts if not running, a fresh request
   (next SN / HPC, latest nonce) goes through 3–5. Expiry: RACH invalid,
   association released, FT selection again. Answered → CW = CW_MIN,
   timer stopped.

**Association Request** (5.8.4, 6.4.2.4; 47 octets = 3 subslots at
MCS1, padded to their 69-octet transport block): Unicast header (Reset 1, the link's SN), Security Info IE (One
time HPC), Association Request (setup cause "initial", "re-association
after error" once it was associated; Power const = battery; one flow,
user plane flow 1; HARQ processes TX / RX as count − 1, impl., digest
9.4; MAX HARQ Re-TX 500 ms, revisit in 4.2f), RD Capability IE (Release 2
— this MAC's, A.2.0, not the modem's version; PT, scheduled access,
security mode 1, DLC service type 0 until 4.3; from the radio: power
class II, MCS 4, 25 344 B, 8 processes, D 2), Association Control IE
(CB_M 1, ULPeriod code of `keepalive.ul_period_s`, DLdataReception 0),
Access Token IE (the latest Beacon Nonce), Padding IE, MIC. MAX HARQ
Re-TX stays 500 ms (code 30, the longest the table has; 4.2f: a
retransmission comes an occurrence later — open points).

**FT** (`ft_assoc.c`, `ft_child.c`, `ft_utx.c`): opens it; MIC wrong,
foreign key, no keys → dropped, no answer (5.9.1.2); a plain request while
the security mode is 1 → a pledge's ("Join path" below) while there is room
for one, else a plain reject "non-secured association requests not
accepted" (cause 3); the exact (HPC, SN) it accepted last from that
Long RD ID → a replay, dropped. Then the first failing check is the
reject cause (Table 6.4.2.5-2): no RD Capability IE → other (4); Beacon
Nonce not one of its last 3 → security error (5, 5.8.5); its Short RD ID
with another Long RD ID → Short RD ID conflict (2, rejectTime 0); table
full → no HW capacity (1); no usable position → no radio capacity (0).
The answer (5.8.5; 54 octets, 3 subslots, padded to 69) in the response block:
Association Response (accepted with the request's HARQ configuration and
all flows, or cause + `assoc.reject_time_s`), RD Capability IE (FT, mesh),
Association Control IE (CB_M 1 — T2 replaces beacon monitoring —,
ULPeriod, DLdataReception 0), Resource Allocation IE (accepted only, R1),
Access Token IE = the Association Nonce (the request's HPC), One time HPC
of the child's link counter (rejects: a counter of their own). Child
table: Long / Short RD ID, Power Const / FT Mode, airtime policy and link, allocation, last seen, RSSI-2 / SNR,
link security, link counter, the request's (HPC, SN).

**PT on the answer** (`pt_resp.c`): its Access Token must be the
request's HPC, else discarded and FT selection again (5.8.5; also for a
reject, impl.: a replayed old reject would otherwise lock it out).
Accepted: the allocation is taken (first occurrence = the next frame
with the SFN value); one it cannot use (not DL + UL every n frames) is
released. Rejected: no request to that FT for rejectTime (5.8.5); cause 2
first draws a new Short RD ID (4.2.3.3).

**Listening and release** (5.8.6): associated, the PT opens the DL part
of its listen occurrences (battery: every 4th, 10 s; mains: every one,
1 s) — semi-continuous, 4 subslots + guard (4.2f: "Data on the
allocation"). `mac pt release` sends an Association Release in the next
occurrence of its allocation (4.2f; 5.8.6 "on a RACH or scheduled
resource" — a T2-only PT has no fresh RACH IE), over random access only
without one; released when the PHY sent it.
The FT's `mac release <id>` puts one into the child's next listen
occurrence and removes the child when it went out (also when it could
not: local release). A release must be newer on the sender's link
counter than the association, else it is a replay. After the FT's
release the PT waits `assoc.reject_time_s`, then associates again
(impl.). Sync lost → the association goes with it (local release, LOST);
the next one has setup cause "re-association after error".

**MAC security of the association (S1, as built):** every association
PDU is MAC security 10, the Security Info IE (One time HPC, as 5.8.4 and
5.8.5 require on both ends) right after the Unicast header, the rest
ciphered with IV = TX Long ID | RX Long ID | HPC | SN, CMAC truncated to
5 octets (5.9.1.2, 5.9.1.3). Each link has a TX counter (12-bit SN,
HPC + 1 on the wrap) started at a random value (5.9.1.1): the PT one per
FT, the FT one per child, rejects of strangers one of their own. Replay
protection: the Beacon Nonce (fresh for the FT's last 3 beacons), the
Association Nonce, the per-Long-ID check of the request and the "newer
than the association" check of releases (both ends). Beacons stay plain
with the Access Token. The link's shared HPC (Table 6.4.3.1-2
"Resynchronizing HPC … in both uplink and downlink") is **not** set up by
the association — a One time HPC is valid for its PDU only; the first
unicast PDU on the link after it initiates it with Resynchronizing HPC,
by unicast and never in a beacon (S1, wording of 2026-11-28; as built in
4.2f: "Link HPC" below).

## Join path (4.3b, as built)

A node that has no MAC keys yet — a **pledge** — reaches the join server
(the join server on the gateway host, J3) through an FT of the secured network (security mode 1), like the
unsecured join traffic of 6TiSCH (RFC 9031) and the Secure Joining of
TS 103 874-2 10.3 (unsecured association, only the authentication
endpoint forwarded). Rule J1 in `doc/architecture.md`.

- **The pledge** (`onrp_mac_pledge_set()`; node: `mac pt pledge`): a PT
  that sends its Association Request plain, whatever the security mode
  says, and takes plain PDUs. It asks as a mains node (no Power const),
  so the Join Response comes in its 1 s occurrences instead of the
  battery's 10 s listen occurrences. Its Long RD ID is a temporary one
  (today: the one made from the hardware ID; the join server allocates the real
  one, 3.2).
- **Joining announced (4.9):** the FT takes pledges only while joining
  is open (`onrp_mac_join_open()`: seconds, or until closed; the
  gateway's radio from the host's `!J`). Then its Network and Cluster
  Beacons carry the Joining Information IE (-4 6.4.3.17, 3 octets + its
  mux header: one EP, the CoJP endpoint) after the Route Info IE
  (TS 103 874-2 11.2.1 / 11.2.2); beacons are plain anyway (S1), as -4
  6.4.2.2 / 6.4.2.3 require with that IE. The window ends by itself;
  closing it leaves pledges already there on their join link. Joining
  Beacons (-4 6.4.2.10) are not sent: the access profile allows the IE
  in Network and Cluster Beacons instead (TS 103 874-2 10.3.2). A pledge
  chooses only FTs whose last beacon carried the IE with the CoJP
  endpoint (TS 103 874-2 7.2.1.4); refused with cause 3 it searches
  again (and keeps `assoc.reject_time_s` for that FT). `mac status`
  shows `joining open, … s left` / `joining closed`.
- **The search over every network (5.2c):** `onrp_mac_pledge_search_set()`
  — `any`: while searching the PHY receives without the Short Network ID
  filter (`onrp_phy_rx.any_network`; beacons are type 1, descrambled
  with the 8 LSB they carry, -3 7.6.6), the PT notes FTs by Network ID
  (24 MSB from the Beacon header, 8 LSB from the physical header) and
  Long RD ID, chooses as always (route cost, then RSSI-2) among those
  that announce joining and takes the chosen one's Network ID
  (`onrp_phy_network_id_set()`); `exclude`: up to 4 Network IDs it skips
  (-4 5.1.4, networks it failed to authenticate with). The dwell per
  channel is its own Cluster Beacon period, so a network with a longer
  one may take more passes.
- **The FT** takes a plain request as a **join link** while joining is
  open and fewer than `join.max_pledges` pledges are there, else rejects
  it with cause 3 and `assoc.reject_time_s` (as with
  `join.max_pledges` 0). The answer and
  every PDU on that link are plain: DATA header without MIC, no link
  HPC; the secured children beside it are not touched. `mac children`
  shows it as `pledge, plain`, the log as `joined, …, as a pledge`.
- **Never a downgrade:** a plain request with the Long RD ID of a
  secured child is rejected (cause 3) and the child stays as it is; a
  plain Association Release ends a join link only; a sealed PDU on a
  join link is dropped (`MIC errors`).
- **Only the join passes** (the data service, `doc/stack/dlc.md`): over
  a join link the CoJP endpoint alone, both ways — anything else is
  refused when sent and dropped when received, before any reassembly
  state is spent (`not join` in `mac status`). The MAC marks it:
  `onrp_mac_data_rx.pledge`, `onrp_mac_link_pledge()`. What the pledge
  sends is not authenticated by anybody but the join server (EDHOC, OSCORE).
- **For a while:** `join.pledge_time_s` after its first association as a
  pledge the FT releases it (asking again does not extend the time);
  silent pledges go like every child (`keepalive.forget_after`).
- **After the join** the node ends the join link (Association Release,
  plain) and starts again with its keys and its Long RD ID: a sealed
  request, the link HPC, its own Power Const. A sealed request from the
  Long RD ID of a pledge turns that child into a secured one.

Cost of a join on the air (simulator, MCS2): an 80-octet Join Response
down to a mains pledge takes 8.9 s (5 segments, one per 2 s:
`doc/stack/dlc.md`, Timing); to a battery PT it would take about 50 s.
Not built: a pledge through a router (4.5). The join protocol itself:
`doc/join/protocol.md` (the node's join client, the join server on the
gateway host).

## Data on the allocation (4.2f, as built)

API `<onrp/mac/data.h>`: `onrp_mac_data_send(mac, peer, sdu, len)` (a
handle), `onrp_mac_data_max()`, indications `ONRP_MAC_IND_DATA` (an SDU
arrived) and `_DATA_TX` (delivered = HARQ ACK, or given up), counters
in `stats.data`, T2 and link state in `status.data` (the fourth line of
`mac status`). Files: `dpdu.c` (PDUs), `ft_resp.c` (the answer, the HARQ
responder), `ft_dl.c` (DL HARQ), `ft_data.c` (FT occurrences), `pt_data.c`,
`pt_harq.c`, `pt_t2.c`, `pt_cb.c` (PT), `data_api.c`, `status_data.c`.

One occurrence (one block of the frame map, every `repeat` frames):

```
subslot   u    u+1 | u+2  u+3 | u+4  u+5 | u+6  u+7
PT        UL TB    |          | its window        (27 µs early, 50 µs late)
FT        UL window| D = 2    | answer at n + D + 1 | guard G = 2
```

- **PT (5.4.3):** a UL only when it has something — an SDU, a
  retransmission, feedback for a DL TB, its Resynchronizing HPC, a
  release, or the keep-alive is due; otherwise it skips the occurrence.
  PLCF type 2 format 000, process 0 (impl.: one TB per occurrence), NDI
  toggled per TB, RV 0, 2, 3, 1 (5.5.1), feedback for the FT's DL TB in
  the same header (format 1). The TB fills the whole UL part (impl.: so
  the answer at n + D + 1 is always the block's DL part). Its window at
  n + D + 1, opened as early as the radio's gap after its own TX allows
  (28 800 − 26 956 = 1 844 ticks = 27 µs), `t2.guard_us` after.
- **FT:** a semi-continuous RX over every child's UL part (format 000 is
  not received in continuous RX), 27 µs early — what the guard of 2
  subslots leaves after the previous block's DL — and 50 µs late. The
  HARQ responder hands over the answer sealed in advance ("T2
  implementation"); the modem sets ACK / NACK from the payload CRC.
- **The answer:** the child's DL TB if one is ready (format 000 with the
  FT's DL process; the child answers in its next UL, 5.5.1 "or in the
  next packet"), else a control PDU (format 001): T2 correction, header
  by link state.
- **DL when the child sends nothing:** in its next listen occurrence
  (every `listen_every`-th its link has — the gateway's `battery`: 4th =
  10 s; `default`: every one) as a scheduled TX in the DL part, format 000; the FT does not open
  the UL window of that occurrence (impl.: the radio cannot turn from it
  to a TX 2 subslots later). A UL the PT sends into such an occurrence is
  not received; the PT sees the DL without feedback for its process and
  sends the same TB again next time (not counted as a retransmission).
- **Outcome:** ACK → TB done, its SDU delivered; NACK → the next RV;
  format 6 → the next with RV 0 (5.5.2); no answer at all → as NACK and a
  miss (loss); after `harq.max_retx` retransmissions the TB is given up
  ("lost"). DL alike, the PT's feedback in its next UL; no feedback
  there counts as NACK.
- **Duplicates (5.5.2):** our ACK got lost and the TB comes again: the
  same NDI and the same MAC SN as the TB accepted last on that process →
  not delivered again, ACKed. The 1-bit NDI alone aliases after two lost
  TBs (found in the simulator: the FT took a new TB for a duplicate and
  forgot the child); in mode 1 the replay window refuses the SN, in plain
  mode the SN is compared.
- **PDU** (`dpdu.c`; 5.6 fill order): DATA MAC PDU header, MAC security
  01 on the link HPC — until it is set up the Unicast header with a
  Security Info IE (One time HPC, Resynchronizing HPC, HPC request);
  Association Release (release on the allocation); MAC IEs: T2, Keep
  alive; the SDU as user plane data flow 1 (Table 6.3.4-2); Padding IE
  to the part's TBS; MIC. Reset bit 0 (no reordering, impl.).
- **Sizes** (2-subslot parts): MCS1 (TBS 37) UL SDU ≤ 27 octets, DL ≤ 20
  (the T2 IE takes 7), 12 in the Resync PDU; MCS2 (TBS 57): 47 / 40;
  MCS4 107 / 100. The default since 4.6, MCS3 with 4-subslot parts
  (TBS 209): 199 / 192 (queue entries hold `ONRP_MAC_SDU_MAX` 224). MCS0 (17) cannot carry the Resync PDU: data needs
  an MCS ≥ 1. Queues: PT 4 SDUs, FT 8 for all children; one TB per
  direction and child in flight.
- **Not before the grid has a rate:** no occurrence until the drift is
  known (two Cluster Beacons, or T2). A single-beacon anchor 1 s old is
  40 µs off at 40 ppm, and the answer then lands one subslot later (n is
  where the reception ended) — found in the simulator.
- **Last-minute scan:** it now avoids frames with a child occurrence (and
  a block-0 one in the next frame). If every frame is taken (repeat 1)
  it finds none in 20 frames and costs each child that occurrence
  (simulator: 6 missed answers in 600 SDUs, all delivered by HARQ).

## T2 implementation (4.2f)

**The problem.** T2: the FT returns the error of the child's uplink in
its answer. The modem sends that answer at n + D + 1, 2 subslots after
the uplink ended, from the HARQ responder in its IPC interrupt (budget
50 µs). With MAC security mode 1 the correction is ciphered and under
the MIC: the current measurement in it means AES in the interrupt.

**As built** (design given for 4.2f, 2026-11-28) — no crypto in the
interrupt:

1. The thread seals the child's next answer in advance — after the
   association, after each of its uplinks, when DL data or the link
   state changes — into the free half of a double buffer and publishes
   it with one atomic store (valid, buffer, Short RD ID). The responder
   finds the child by its Short RD ID and hands the published buffer to
   the modem; it notes which one it handed out (`ft_resp.c`).
2. So the answer carries the correction of the child's previous decoded
   uplink, tagged with that uplink's MAC SN (12 bits) and RV (2 bits):
   proprietary IE 111110, sub-type 0x02, int16 ticks (`onrp/mac/ie.h`).
   The FT measures STF − (its frame start + UL subslot × subslot), > 0 =
   late, on uplinks that decoded (it needs the SN).
3. The PT keeps its last 4 uplinks (SN, RV, frame, send time, and the
   anchor and drift they were planned on), takes each correction once,
   and runs the pp beacon-mode algorithm (`doc/node/pingpong.md`,
   `pingpong_anchor.c`): anchor — the FT's frame of that uplink started
   `corr` before the plan —; drift — residual = −corr / span from the
   anchor that uplink was planned on, gain 1/2, on the drift that plan
   used; no rate update when that anchor was a Cluster Beacon (a beacon
   anchor lacks the chain delays a T2 anchor holds; the same rule the
   other way round when a beacon follows a T2 anchor).
4. Associated (CB_M = 1) the PT follows the Cluster Beacons until the
   first correction (in the answer to its second uplink: the
   keep-alive, ~10 s after the first), then none. Without a correction
   for `t2.fallback_after` (3) UL periods it follows them again, from
   the last one received, until a correction comes; also when the
   association ends.
5. Guards: fixed `t2.guard_us` (T2: "a fixed, configured guard"), in
   front of a window right after another operation only what the
   radio's gap leaves (27 µs).

**Accuracy (simulator; no clock jitter, no chain delay):** one hour, FT
+20 ppm, PT −20 ppm, battery PT, a keep-alive every 10 s: 361
corrections, |grid error| ≤ 2 ticks (28 ns) from the first minute on,
drift −39 999 ppb (true −39 999). On the boards expect the STF timestamp
resolution (~20 ticks) and what the pp beacon mode saw (±25 ticks after
1 s) plus the drift over 20 s.

**What the delay costs:** the prediction for uplink k+1 rests on the
anchor of uplink k−1 (20 s at the defaults). With the drift known to
~1 ppb (sim) that is ≤ 1 tick; with 0.1 ppm left (pp bench) 2 µs — far
inside the 27 µs in front of the window. The loop converges like the pp
one (the drift error halves per correction).

**Alternative, not built:** the responder writes the current correction
and computes the MIC itself — 20 octets = 2 AES blocks ≈ 25–32 µs with
the portable AES (≈ 58 µs nrf_oberon: over the budget) — and either runs
CTR over the ciphered part (2 more blocks) or XORs a keystream prepared
in the thread. It removes the one-uplink delay at the cost of the
interrupt budget; open if the bench shows the delay matters.

## Link HPC (S1, 4.2f, as built)

- **Association:** One time HPC on both ends (5.8.4, 5.8.5), each side's
  TX counter random (5.9.1.1); each receiver notes the other's (HPC, SN)
  of the request / response as the start of its RX counter.
- **Set up by the first unicast PDU after it:** the PT's first uplink
  (its first occurrence once the grid has a rate) carries the Unicast
  header, MAC security 10, Security Info IE "Resynchronizing HPC", HPC =
  the higher of its own and the FT's last + 1 (5.9.1.3 "at least by
  one").
- **Both directions** (Table 6.4.3.1-2: "using this HPC value in both
  uplink and downlink"): the FT syncs its RX counter to it and its TX
  counter adopts it (only forward; were its own higher it keeps One time
  HPC and asks for another, impl.). From then on the FT sends DATA MAC
  PDU headers, MAC security 01 (PSN = SN, IV with the link's Long RD
  IDs). The PT switches when the FT ACKed the TB that carried it, and
  expects the FT on that HPC from then on.
- **Replays:** every PDU of the link goes through the RX counter — DATA
  headers by the window of 32 (`onrp_sec_rx_hpc`), PDUs with their own
  HPC by `onrp_sec_rx_check` (new: newer than the highest accepted, or a
  hole in the window). Simulator: a replayed data uplink, the replayed
  Resync PDU (both with a new NDI, so no HARQ duplicates) and a replayed
  answer are refused, nothing delivered twice.
- **Out of sync:** the FT, on a MIC failure or a DATA header it has no
  HPC for, sends "One time HPC with HPC request"; the PT, on that or on
  a DL it cannot open, sends a new Resynchronizing HPC. A DL TB sealed
  before a link change is sealed again as a new TB (new NDI).
- Plain mode (`CONFIG_ONRP_NET_SECURITY` 0): DATA headers without MIC, no link HPC.

## Keep-alive and loss (4.2f, as built)

- **PT (5.8.7):** KeepAlivePeriod = UL_PERIOD (the FT's ULPeriod of the
  response, binding), restarted by every uplink the FT answered and
  counted in the FT's frames (a time-based expiry slipped to the next
  occurrence under drift — 12.5 s instead of 10 s, simulator). Expired
  with nothing else to send: a UL with a Keep alive IE, resent by HARQ
  without an answer. An idle battery PT: one UL every 10.0 s, every other
  occurrence skipped.
- **FT:** a child without a decoded uplink for `keepalive.forget_after`
  UL periods (30 s) is dropped (5.8.7 "may consider the association
  lost"): `ONRP_MAC_IND_ASSOC` LOST, its DL SDUs given up; the gateway
  sends the host an `E` "child lost" (since 4.3a every child; one not in
  the fleet table under its pseudo EUI-64).
- **PT loss:** `loss.max_missed` (3) uplinks in a row without any answer
  → SYNC_LOST and association LOST → search, then associate again
  ("re-association after error"). With the FT gone: the next keep-alive
  (≤ 10 s) and two retransmissions 2.5 s apart.
- **Release on the allocation** (5.8.6): `mac pt release` while
  associated goes in the next occurrence (Unicast header, One time HPC,
  Association Release); released once the PHY sent it; the FT frees the
  child when it decodes it.
- dectScheduledResourceFailure (5.4.3): not built (open points).

## Hardware values (nRF9151 + mfw-nr+-phy, bench 2026-11-28)

Read at init (`onrp_phy_caps()`, `pp latency`) and measured on the
boards. The simulator's default radio has them since 4.2e
(`sim/src/sim_radio.c`, the largest gap for every profile).

| What | Value | Used for |
|---|---|---|
| HARQ processing time D | 2 subslots | the block's gap, n + D + 1 |
| HARQ processes, soft buffer | 8, 25 344 B | RD Capability IE (codes 3, 1) |
| Lead IMMEDIATE, TX / RX | 29 030 / 24 192 ticks (420 / 350 µs) | the FT |
| Lead STANDBY_LBT, TX / RX | 116 812 / 111 974 ticks (1.69 / 1.62 ms) | the PT's random access |
| Lead STANDBY_NO_LBT, TX / RX | 71 884 / 67 046 ticks (1.04 / 0.97 ms) | the PT's allocation (4.2f) |
| Minimum gap between operations | 25 920 – 26 956 ticks (375 – 390 µs, 1.80 – 1.87 subslots) | the block guard G = 2 |
| Power class, band 1 | II = 21 dBm | RSSI_THRESHOLD_MAX −73 dBm, RD Capability IE |
| Beacon tracking | offset ±173 ns (timestamp resolution ~20 ticks = 0.29 µs); DK ↔ Thingy drift 10–70 ppb | RX guards (50 µs), T2 |

## Mesh (4.5)

Rule T3 (`doc/architecture.md`): one plan per router frame, no
collisions by construction. As built in 4.5a:

- **Router = FT + PT, one radio.** Two MAC instances on the radio
  multiplexer (`<onrp/phy/mux.h>`): it gives each its own handles, routes
  every event to its owner and shares the identity (one Short RD ID, the
  PT's). It decides nothing between them: an operation that overlaps one
  of the other instance is a bug, refused and counted (the tests require
  0). The router associates as a router (FT Mode in its Association
  Request, -4 6.4.2.4) once its FT has chosen its channel; its parent
  gives it the router policy (every 10 frames).
- **The cell's clock** (`ft_follow.c`). Frame n of the router's cell
  starts near where its PT expects the parent's frame n + off, so the
  parent's slot stays at one place in the router's frame. Every 100 ms,
  after a frame's work: the rate moves 1/8 of the way to the PT's drift
  estimate, the phase by at most 2 ticks (29 ns) — never a jump. The
  PT's estimate jumps after every T2 correction; its children estimate
  their rate over 100 ms, where 14 ticks already read as 2 ppm, so what
  jumps in one cell jumps more in the next. Found in the simulator
  (±15 ppm, then 30 nodes): copying the PT's grid moved the frames by
  0.3, 7 and 11 µs at the first, second and third router; correcting the
  phase only, the third router's child saw 17 µs and lost it.
- **Reserved for the PT** (the cell plans nothing there):
  - its slot: one subslot before it (the cell's phase may wander), the
    block, one subslot after it — the PT's DL window closes 50 µs (T2
    guard) after the DL part, the radio needs 390 µs, the next block's
    window opens 27 µs early: 467 µs, more than the block's guard of
    417 µs;
  - the parent's Cluster Beacon window (the router hears "no route" there,
    4.5c).
- **Each side plans what it controls** (from what the standard tells
  it):
  - the router's Cluster Beacons: a quarter period after the parent's
    (rounded to the door period), fixed before its Association Request,
    which names them (Time to next, rule T1);
  - the parent gives a router child (FT Mode) a slot outside those
    frames and the frame before them — the subslot after a slot at the
    end of a frame reaches into the next one;
  - the router, once it has the slot: its Network Beacons and its door's
    frame phase where the slot is not (the door announced in the RACH IE,
    SFN value, -4 6.4.3.4). A slot it cannot plan around — a parent that
    ignores Time to next — leaves it a leaf, never a cell that collides.
- **What is left** carries the children's slots; last-minute scans and
  channel scans take whole frames without a reservation, without a
  child's occurrence and not right after another whole-frame
  measurement (`mac_ft_quiet_frame()`; 4.5b: a re-scan refused
  children's windows and met the last-minute scan — at a gateway too).
- **While the router has its slot** its PT sends only in it (data,
  keep-alive, release); random access only without a slot — and before
  its cell's first beacon.
- **Becoming a router, and back** (4.5b, rule E1; `ft_route.c`,
  `pt_route.c`). The parent's ask is the OpenNR+ route IE in its answers
  (with the channels near it). The node starts its FT; before the scan
  the FT lays its frames on the parent's grid and reserves the PT's
  slot (`mac_ft_follow_prepare()`), the scan keeps off the channels the
  parent named and those the PT heard. Once it has a channel the PT
  re-associates with setup cause "change operating mode" (-4 6.4.2.4,
  by random access, 5.8.4): it follows the parent's beacons for a fresh
  nonce, keeps its slot, link, HARQ and queue meanwhile, and takes only
  the new slot from the answer (an association restarted from scratch
  would drop its queue without telling the data service). Its cell
  starts on the FT Mode association. Back: no child for
  `mesh.router_idle_s`, the node stops its FT, the same change says PT
  only. A PT that may route listens always only while it does not
  route and is not asked to (`pt_lis.c`): from the ask on, the gaps
  between its PT's operations belong to its FT (T3) — the listening RX
  is cancelled before the node starts its FT.
- **"Route for me"** (4.5b, rule E1; `pt_ask.c`, `ft_route.c`). Without
  a parent after a search pass, the PT sends before each channel's
  search window an RD Broadcast (-4 6.3.3.4): PLCF type 2 format 001 to
  the broadcast Short RD ID (a continuous RX receives it), LBT as random
  access, sealed with the network keys — the IV's receiver the
  broadcast address (-4 5.9.1.3), a One time HPC from its own counter,
  started at random (5.9.1.1); plain from a pledge. The search window
  opens after it on the same plan. A member that listens always, may
  route and does not passes the last one it heard on in its next uplink
  (`mac_pt_ul_wanted()`; beside an SDU only if both fit, else in the
  next TB). Its parent takes it into its next appointment round
  (`mac_ft_route_tick()`): within two periods, eligible, the strongest
  RSSI first; one router per asker; a plain one only while joining is
  open. A replayed ask makes at worst a spare route until it gives the
  role back; the limit holds.
- **Drawn, not aligned** (4.5c, rule N1; `ft_follow.c`, `ft_resv.c`):
  a router's beacon frame (2 .. period - 2 after its parent's), its
  frames' offset to its parent's (-24 .. 23 whole subslots; its
  reservations map through it, rounded out) and its door's first phase
  to try come from a hash of its Long RD ID; a gateway's door phase too.
  Time to next in the FT Mode request names the beacon to the µs; the
  parent keeps the slot out of every frame the beacon touches and the
  frame before (`mac_ft_router_beacons()`).
- **A router's channel scan** measures each channel one Cluster Beacon
  period, in runs of frames its PT does not use, each subslot by its
  highest RSSI-1 (-4 5.1.2 step 3); a gateway's and a re-scan: one frame.
- **Losing the parent** (4.5c, rules L1, H1; `ft_hold.c`, `pt_lost.c`,
  `pt_select.c`): the FT says "no route" (255) while its PT has no
  parent; a PT never takes an FT that says so, nor its own child, nor —
  during the wait — one above its old cost; an FT refuses its own parent
  and new children while it has no route. After `mesh.orphan_hold_s`
  the FT releases its children (cause 12); its PT then has the node stop
  it. Backups, pauses, the random first channel: section 6 of the mesh
  design. `onrp_mac_parent_leave()`: the data service saw its own uplink
  come back.
- **Memory full** (4.5c, H1): `onrp_mac_memory_full_set()` from the data
  service; the RD Status IE in every answer while set; a PT holds its
  SDUs (keep-alives still go) while its FT's last answer carried it.
- **A slot moves** (4.5c; `ft_move.c`, `pt_move.c`; -4 5.4.2, 5.4.3):
  the new slot drawn at random among the free ones (hash ^ a random
  salt), in none of the old one's frames; the Resource Allocation IE in
  every answer, its SFN from the frame that answer goes in (the answer
  is sealed before each occurrence); the old slot served too — UL
  windows, kept out of other allocations — until the child is heard in
  the new one; no DL TB meanwhile. Why: two uplinks in a row that failed
  or came again from a child 6 dB above the quality line (the repair),
  or a router's new reservations (rule T3 c, next).
- **Found while building 4.5c** (each a collision on one radio, by the
  simulator's check): random access while the PT keeps its slot (a mode
  change) keeps off that slot (`pt_ra_plan.c`); a slot repeating with
  the door never sits in a door frame or the frame after
  (`ft_alloc.c`); a last-minute scan planned before a new slot moves off
  it (`mac_ft_lms_recheck()`), and a block-0 window after a scan frame
  is skipped as the scan frame's own; a Cluster Beacon window planned
  before T2 re-anchored the grid is planned again (`pt_t2.c`).
- **The cost** (`mesh_cost.c`, rule A1): a TB's transmissions (1 +
  retransmissions, one more when given up), 8 each, averaged 1/8 per TB;
  before the first, 16 — 24 when the beacon is within 6 dB of the
  quality line. The parent measures each child's UL the same way, from
  the Redundancy Version of each new TB.
- **A window the radio did not run says nothing about the parent**
  (`pt_search.c`, `pt_cb.c`, `pt_data.c`): a refused search window is tried
  again after 1 s, not taken as a pass; a refused Cluster Beacon window
  is not a missed beacon; a DL window refused before its UL went takes
  the UL back (the TB waits for the next occurrence) and is not a missed
  answer. Counted as `windows refused`. With one MAC on a radio nothing
  refused them; a router's first version did, and its PT then dropped
  its parent and searched in a loop.
- **Claims** (4.5c, rule T3 a; `ft_claim.c`, `pt_claim.c`,
  `pt_search.c`): while the cell runs and its PT has no parent, or is
  getting one, every PT operation asks its FT for time
  (`mac_pt_claim()`). The FT grants the first stretch of subslots its
  cell leaves — not its beacon area, a last-minute scan's or re-scan's
  frame, the door and the answer block, a child's block (the old one
  too while it moves), an answer planned, the PT's reservations; each a
  subslot wider either side (windows open early), then the radio's gap
  and the margin. Two claims at a time: a window (a search part, a
  beacon) and random access. What the FT plans later keeps off them
  (`mac_ft_resv_hit()`). A channel's search window comes in parts of at
  least 8 subslots (a beacon fits), "route for me" before the first part
  it fits in; a Cluster Beacon window the FT cannot grant is skipped
  (`claim skip`).
- **A new parent, the cell kept** (4.5c, rule T3 b, c; `ft_plan.c`):
  once associated, before the slot's first occurrence,
  `mac_ft_follow_replan()`: the parent's frame nearest the cell's next
  one gives the offset in frames, the rest is `delta` (ticks, within
  half a frame); the reservations anew; children whose blocks meet them
  move (until each took its new slot, the PT skips its own occurrences
  and Cluster Beacon windows on their old ones — the one planned skip);
  a plan that fails lets the children go (`mac_ft_let_go()`). Time to
  next is measured on the running cell, in µs.
- **Found while building the scenarios** (4.5c-1, simulator): a router
  without a parent still re-anchors its clock every 100 ms at its last
  rate — the radio's HARQ grid counts plain subslots from the anchor,
  and at 7 ppm it was a subslot off after 5 s: a child's uplink ending
  at a boundary was answered a subslot late, its slot "failed", it was
  moved and lost the link (`ft_follow.c`); the PT's data service begins
  before the association is indicated, so what the upper layer queues
  in that indication stays (a router's kept uplinks had been flushed,
  `pt_resp.c`); a cell that starts again starts without the old cell's
  channel and let-go mark (its PT had told the parent "routes" into the
  new scan's windows, and the old mark stopped the new cell at once,
  `ft.c`); the door's RX opens before its first subslot, so the claims'
  busy map is a subslot wider everywhere.
- **A router follows its parent's beacons** (4.5c-2, rule L1; `pt_assoc.c`,
  `ft_assoc_pdu.c`, `pt_t2.c`, `pt_cb.c`): it asks CB_M 0, the FT grants
  CB_M 1 only to whom asked for it (and has an allocation). While T2 is
  fresh a beacon only says what it carries — the parent's cost, its
  signal, its period (`mac_pt_grid_heard()`) — and the grid stays T2's;
  the window has T2's guard and is clipped to the room its cell keeps
  free (`mac_ft_resv_room()`). That room: the window, the radio's gap and
  the margin either side, and a subslot for the cell's phase
  (`mac_ft_resv_beacon()`; one subslot either side was too little: the
  window's end came 23 500 ticks before the door, the radio needs
  26 956).
- **Looking around** (4.5c-2, -4 5.7; `pt_look.c`, `pt_look_eval.c`):
  routers only, `mesh.scan_interval_s` (300 s): one channel per look,
  every 300 s / channels drawn between half and one and a half of it, a
  Cluster Beacon period + 2 frames in claimed parts (T3 a, now also with
  a parent). Its FTs refresh the backups (the cheapest two). Cheaper by
  more than `mesh.move_gain` (12): measured at once; cheaper at all:
  noted, measured after `mesh.move_after_s` (600 s) of looks that say
  so. Measured: a window at each of its next Cluster Beacons, claimed
  whole or skipped; countToTrigger (4) beacons in a row, the look's
  counting: it moves. Windows: the PT's RX kind with `MAC_LOOK_SEQ` (the
  four kind bits are all taken).
- **The move** (`pt_look_eval.c`): Association Release, cause mobility,
  in the next occurrence; after it (`mac_pt_look_released()`) the target
  as after a search, setup cause mobility; its cell kept (T3 b, c) and
  its last cost meanwhile (`mac_ft_route_update()`). Refused, beacons
  lost, random access failed: a search (`mac_pt_look_stop()`).
- **Found while building 4.5c-2** (simulator): a child's HARQ answer
  goes in its block's DL part (`resp_at`, set when its UL window opens):
  from the reception's end a child more than a GI (18.5 µs) late was
  answered a subslot late — after its router took a new parent's rate,
  25 µs within a 5 s uplink period — into the router's own plans, and
  lost its link; random access keeps the reception's end (positions
  every 0.4 subslot, the sender computes the same). Claims are a
  subslot wider across frame edges too (a re-scan of whole frames ended
  past its last one: one tick inside the radio's gap). A re-plan
  re-checks the planned last-minute scan; a re-scan waits while a look
  runs.
- **Source routing information** (4.5d, rule D1; `mesh_sr.c`, -4 5.13,
  6.4.3.16): the gateway sends its Source Routing IE (its ID, Hop-count
  0, `mesh.sr_hop_limit` 15, `mesh.sr_validity_s` 1800 s) in every
  Cluster Beacon; a router its own one hop further (its parent's ID
  copied past the hop limit); every FT also in its Association Response
  (a leaf does not follow beacons). The PT indicates
  `ONRP_MAC_IND_SOURCE_ROUTING` (the routing service registers) on a new
  Sink ID or Source Routing ID, on every new association (impl.: a
  gateway that restarted lost its table) and when the validity runs
  out. `onrp_mac_child_is()`, `onrp_mac_child_routers()`: the routing
  service's view of the FT's members.
- **Whole-frame operations keep the radio's gap to reservations**
  (`mac_ft_resv_frame()`, 4.5d): a last-minute scan ended a subslot
  before the PT's uplink at the start of the next frame (simulator, a
  hall, once registrations added uplinks).

## PHY fast path

The HARQ response must be scheduled directly in the modem's PCC
callback, with the DL PDU already built
(`nrf_modem_dect_phy_tx_harq`). The PHY therefore calls a MAC
responder in the modem callback context for type 2 format 000 packets
addressed to us: the responder returns the prepared buffer; the backend
schedules it. All other events go through the PHY event thread as today.
(4.2f: the buffer is sealed in the thread and handed over unchanged — the
correction it carries is the previous uplink's, "T2 implementation".)

As built in 4.2a, port terms since 4.2c (contract:
`firmware/stack/include/onrp/phy/harq.h`), with these differences and
details:

- The responder (`onrp_phy_harq_responder_set(phy, fn, user)`) runs in
  the modem library's IPC **interrupt** (ISR stack), must not block and
  has `caps->harq_budget` (nrf91: 50 µs). The PDU is built and secured
  in the thread beforehand; the MAC's responder (`ft_resp.c`) only finds
  the child's published buffer and hands it over. The sim backend calls
  it at header time.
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
- With S1 the correction is under the MIC. As built (4.2f) no AES runs
  in the responder: the answer is sealed before the uplink, with the
  correction of the previous one ("T2 implementation"). The alternative
  — MIC in the responder, 2 blocks ≈ 25–32 µs portable, plus CTR or a
  prepared keystream — stays an option, not built.

## Bench setup (node keys, autostart)

The node keeps its MAC keys across a reset and joins by itself
(`firmware/node/app/src/modules/mac/node_mac_store.c`,
`CONFIG_ONRP_NODE_MAC_STORE`, 2026-11-28):

- **Keys once per board**, cipher key then integrity key, the same as
  in the gateway's `!F`:

  ```
  mac keys 00112233445566778899aabbccddeeff 0f0e0d0c0b0a09080706050403020100
  MAC keys set and stored, KCV fde4fb/e53113 (cipher/integrity); autostart on
  ```

  The keys are never echoed or logged. The key check value (KCV) is the
  first 3 octets of AES-128(key, 0^128) per key
  (`onrp_sec_key_check_value()`, impl.: not in TS 103 636-4): the same
  keys give the same KCV on the gateway. The bench keys above give
  `fde4fb` / `e53113`.
- **After every reset** the node logs, once the radio is up,
  `autostart: PT with stored keys (KCV fde4fb/e53113)` and starts the PT
  as `mac pt start` does (search, sync, association).
- `mac status` ends with `keys KCV fde4fb/e53113 (cipher/integrity),
  stored; autostart on`; `mac keys` alone prints that line.
- `mac auto off` keeps the keys and starts nothing at boot (then `mac pt
  start` by hand); `mac auto on` again (the default). `mac keys clear`
  deletes the keys from flash and RAM; a running MAC keeps its copy
  until `mac stop`.
- The radio is shared: `mac stop` before `pp …`, `mac ft start` or
  `radio gap` (`pp ping|pong|ft|pt` refuse while the MAC runs).
- Storage: Zephyr settings on NVS, entries `mac/keys` (32 octets) and
  `mac/auto` (1 octet), in the partition manager's `settings_storage`
  (8 KiB). nRF9151 DK: internal flash 0xF8000–0xFA000, the start of the
  non-secure storage region (the app partition ends there: 960 KiB
  instead of 992 KiB, one 32 KiB TrustZone region). Thingy:91 X: the
  partition of Nordic's factory layout in the external flash (0x4D0000,
  SPI NOR). The measurement builds (`MEAS=floor|idle`, `meas.conf`) have
  neither the storage nor the autostart. Plain flash: open points.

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
scan; with stored keys `mac stop` first, or `mac auto off` once), on the
Thingy `mac pt start`. `mac stop` before using `pp` again.

## Bench test 4.2e (boards)

What the simulator cannot show: real timing of random access with LBT
in standby, the association over the air, the stacks of the real
threads. The user flashes (never the agent).

**Flash.** The gateway radio (nRF9151 DK: `make -C firmware/gateway
radio-build`, then its flash target) and a Thingy:91 X (`make -C
firmware/node build BOARD=thingy`, `make flash BOARD=thingy`; it is the
battery class, `CONFIG_ONRP_NODE_BATTERY`). Optionally a second node on
a DK (`BOARD=dk`, mains class) for the reject and collision checks.

**Gateway.** In the host's dev shell (`make host-shell`) a complete `!F`
with keys (the same on every node):

```
radio-net set 0x00DECE01 0x00000001 00112233445566778899aabbccddeeff 0f0e0d0c0b0a09080706050403020100 0
```

The radio console (`make radio-monitor`) shows the scan, the start and
the frame map:

```
FT 0x00000001 (short 0x…) on channel 16xx: Cluster Beacon every 200 frames, Network Beacon every 400, MCS1, power code 10
frame map: 6 blocks of 8 subslots (UL 2, gap 2, DL 2), beacon area 4, door subslots 8-11 every 10 frames, response block 5
```

**Thingy.** Keys first (cipher, then integrity — as in `!F`), then the PT:

```
mac keys 00112233445566778899aabbccddeeff 0f0e0d0c0b0a09080706050403020100
mac pt start
```

The keys are stored: after a reset the PT starts by itself ("Bench
setup").

Expected: the search as in 4.2d (≈ 22 s over 11 channels), then within
≈ 0.1–0.3 s of "synced to":

```
synced to FT 0x00000001 on channel 16xx, SFN …
associated to FT 0x00000001 (0x…), battery: UL subslot u, DL subslot u+4 (2 each), every 250 frames, listen every 4, first SFN …, next SFN … at … us
```

and on the radio `child 0x… (0x…) joined, battery: UL subslot u, …`
(the same numbers). `mac status` on the Thingy, third line:
`association associated: … ; RA sent 1, LBT busy 0, no response 0, CW 8,
MIC errors 0`; on the radio `mac status` (`children 1/32, requests 1
(accepted 1, rejected 0) …`) and `mac children` (class battery, mode 1,
block, next SFN, seen … ms ago, RSSI). The host gets an `E` "child
joined" (since 4.3a also when the Thingy is not in its fleet table,
under its pseudo EUI-64), and `!H` children = 1.

To note here: time from "synced to" to "associated", RA attempts and LBT
busy counts, RSSI.

**Result (2026-11-28):** after the padding fix below, a Thingy:91 X
(battery) synced to the gateway radio and associated encrypted ~0.5 s
later; both sides agree on the allocation (UL subslot 16, DL subslot
20, every 250 frames, listen every 4).

**Bench finding (2026-11-28): every Association Request dropped with a
MIC error.** Same keys, same AES on both sides, the simulator passed.
The radio sends whole transport blocks — the TBS of the MCS and the
packet length in subslots (TS 103 636-3 5.3) — and fills the rest of a
shorter payload with zeros; the receiving modem delivers the whole
block. Our sealed PDUs went out at their built length (request: 47
octets in a 69-octet block), so the gateway took the MIC from the last
5 octets of the block — zeros. Beacons are not sealed: their zero tail
parsed as padding, so they decoded. The simulator delivered exactly the
length sent and could not see it.

Fix (TS 103 636-4 5.6: "if the MAC PDU content is not full: include
padding … to obtain the next possible packet length"; 6.4.3.8: the
Padding IE is the last part of the PDU, "or just before the MIC when the
MAC security is used", ciphered and in the MIC like any other IE;
5.9.1.2: the MIC at the end of the MAC PDU): every PDU the MAC sends
fills its block (`src/mac/core/tb.c`, used by the unicast builder
`updu.c` and the beacons `ft_beacon.c`): packet length in subslots for
content + MIC at the MCS, a Padding IE up to that TBS, then the MIC.
The PHY takes the same subslot count from the length. Plain PDUs and
beacons are padded the same way. Receive side: a PDU is opened over the
whole block, the MIC is its last 5 octets, padding is skipped by the
parser. Tolerance (impl.): a zero tail behind a plain PDU still reads as
padding (MAC_Ext 00, type 0, to the end); behind a sealed one the MIC
position is not searched for (one CMAC per candidate, each a further
chance for a forged MIC) — such a sender does not follow 5.6 / 6.4.3.8.
Buffers hold a whole block (`ONRP_MAC_TB_MAX` 128 = the default
`ONRP_PHY_RX_MAX_LEN`); association PDUs before padding are capped at
`ONRP_MAC_PDU_MAX` 77, whose block fits 128 octets at every MCS 0–4.
The simulator now behaves like the modem (doc/stack/sim.md); without
the padding step 14 of its 54 tests fail (the FT counts the MIC errors),
with it all pass.

**Checks.**

- Release by the PT: `mac pt release` on the Thingy → radio
  `association with 0x… released by the peer, cause 0`, `mac children`
  empty; `mac pt assoc` → associated again.
- Release by the FT: on the radio `mac set assoc.reject_time_s 5`, then
  `mac release 0x<Thingy Long RD ID>` → the Thingy logs `association with
  0x00000001 released by the peer` at its next listen occurrence (≤ 10 s),
  associates again 5 s later.
- Full FT: `mac set assoc.max_children 1` on the radio, second node on a
  DK with the same `mac keys` and `mac pt start` → `FT 0x00000001
  rejected us: no HW capacity, again in 5 s` every 5 s; `mac pt release`
  on the Thingy → the DK gets in.
- Wrong keys: `mac keys` on the Thingy with other values (then `mac
  stop`, `mac pt start`) → the radio's `MIC errors` count up, no answer;
  the Thingy's "no response" count and CW grow, it keeps trying (every
  Cluster Beacon stops dectRachResourceFailure). The KCV differs from
  the gateway's. `mac keys` stores them: the right ones again afterwards.
- FT restart: push `!F` with another channel (or `radio-reset` in the
  host shell) → the Thingy logs `sync lost`, `association with FT … lost`,
  finds the FT again and associates (setup cause "re-association").

## Bench test 4.2f (boards)

What the simulator cannot show: the HARQ fast path on the modem
(`nrf_modem_dect_phy_tx_harq` from the PCC interrupt with a buffer sealed
in the thread), the real STF timestamps and chain delays under T2, the
radio's real turnaround, the stacks of the threads. The user flashes
(never the agent). Setup as in 4.2e: gateway radio (`make -C
firmware/gateway radio-build`, flash), `!F` with keys from the host
shell, a Thingy:91 X (`make -C firmware/node build BOARD=thingy`, `make
flash BOARD=thingy`, battery class) with `mac keys …` once (stored; the
PT starts by itself, or `mac pt start`).
Optionally a node on a DK (`BOARD=dk`, mains class, every second).

**1. Link HPC and the first uplinks.** Within ~2–5 s of "associated":

```
Thingy:  PT: link HPC with 0x00000001 set up (HPC …)
radio:   link HPC with 0x<Thingy> set up (HPC …)          (the same HPC)
```

About 10 s later (the keep-alive) the Thingy logs `PT: grid by T2,
Cluster Beacons not followed`. `mac status`, fourth line, on the Thingy:
`link HPC set up; T2 only (no beacons), n applied, grid error x ticks …`;
on the radio `mac children`: `link HPC, T2 x ticks`.

**2. Uplink data.** On the Thingy `mac send hello world`. Since 4.3a the
text goes through DLC + CVG (`doc/stack/dlc.md`: 28 octets in one
uplink at MCS2, longer in segments; the lines are those of Bench test
4.3c). Within one occurrence (≤ 2.5 s) the radio logs `data from
0x<Thingy> on endpoint 0x1c6e (application) #…, 11 octets, RSSI … dBm:
"hello world"` and the Thingy `data 1 to the backend: delivered, 1
segment(s)`; the MAC's own data lines are at debug level.

**3. Downlink data.** On the radio `mac send 0x<Thingy> hi there` (21
octets fit one DL at MCS2; as run in 4.3a at MCS1 this took 2 segments,
the lines below). It arrives in the
Thingy's listen occurrences (≤ 10 s each) or in the answer to its next
uplink — the Thingy logs `data from the backend on endpoint 0x1c6e
(application) #… in 2 segments, 8 octets …: "hi there"`; the radio `data
1 to 0x<Thingy>: delivered, 2 segment(s)`.

**4. T2 on the board.** Leave it idle for 30 min, `mac status` every few
minutes on both. To note: the PT's grid error (the last correction) and
its max, the FT's last T2; expected around the timestamp resolution
(±20 ticks, 0.3 µs) — the first one after the beacon anchor carries the
chain delays (~48 ticks, as in the pp beacon mode); `missed 0`, `windows
refused 0`, `late 0`; the drift (first line) steady. Not more than ~1 µs
anywhere: the window in front of the answer is 27 µs.

**5. Keep-alive, loss, return.** Idle: `TBs sent` on the Thingy grows by
one per 10 s (`keep-alives` too), `HARQ responses` alike on the radio.
Switch the Thingy off: after ~30 s the radio logs `child 0x… silent for 3
UL periods: lost` (and the host gets an `E` "child lost", under the
Thingy's pseudo EUI-64 if it is not in the fleet table). Switch it on again: with the stored keys it
starts the PT by itself and is associated again. FT gone: `radio-reset`
in the host shell → the Thingy logs `PT: 3 responses of 0x00000001
missing: lost` within ~15 s (`sync
lost …, 3 beacons missed` is the same indication), finds the FT again
and associates (setup cause re-association).

**6. Release on the allocation.** `mac pt release` on the Thingy → it is
released in its next occurrence (≤ 2.5 s) without a beacon; the radio
logs `association with 0x… released by the peer`.

**7. The frame-map guard (open point "the guard costs a quarter of the
frame").** The FT turns from one block's DL TX to the next block's UL RX
in G = ⌈26 956 / 14 400⌉ = 2 subslots; G = 0 would give 8 blocks per
frame instead of 6. Two steps, the default map unchanged until both pass:

- *Scheduled TX → RX on one board* (node firmware on a DK, nothing else
  running): `radio gap` — a TX of 2 subslots, then a single-shot RX of
  one subslot starting `gap` ticks after the TX ended, for gap = 28 800
  (today's guard), 26 956 (the reported gap), 25 920, 24 000, 20 000,
  16 000, 12 000, 8 000, 4 000, 1 844, 0 ticks (or your own list: `radio
  gap 20000 10000 0`). It prints `TX ok, RX ok` or the result (conflict,
  late, …) per gap. Look for the smallest gap where both are `ok`, and
  whether the RX really ran (not dropped silently: try twice; a refused
  one shows `conflict` / `late`). If everything down to 0 passes,
  the modem turns faster than its reported gap for a scheduled TX.
- *The HARQ answer → the next block's UL window* (the case that
  matters): needs children in adjacent blocks of the same frame. On the
  radio `mac set airtime.default.repetition 1` before the nodes
  associate, two or three mains nodes (DKs, `BOARD=dk`) — they get
  blocks 2, 3, 4 every frame (simulator: `test_data_load.c`); each sends
  (`mac send …` repeatedly). With today's G = 2 the radio's `windows
  refused` and `late` must stay 0 and the nodes' `missed` only grow at
  last-minute scan frames (every ≤ 80 frames, the scan finds no quiet
  frame then: open point). Trying G < 2 needs a frame-map override that
  is not built: only if the first step shows the modem accepts an RX
  within ~1 subslot of a TX end. Record the `radio gap` table here.

## Bench test 4.3b (boards)

The join link on the real radios; the join protocol itself comes with
5.2 / 3.2, so text stands in for the Join Request and Response. Flash
the radio and the Thingy (the host and the cloud are unchanged). The
Thingy keeps its stored keys and starts secured as before: `mac stop`
first.

Run 2026-11-30 (DK radio, Thingy:91 X, −38 dBm): steps 1–4, 6 and 7 as
written — the release came 120 s after the association to the second;
step 5 (the `P` frame from MQTT) not run yet.

**1. A pledge.** Thingy: `mac stop`, `mac pt pledge`.

```
Thingy:  associated to FT 0x00000001 (0x…), mains, as a pledge (no MAC security, join only): UL subslot …, every 100 frames, listen every 1, …
radio:   child 0x<id> (0x…) joined, mains, as a pledge (no MAC security, join only): …
radio:   mac children  →  0x<id> (0x…) mains, pledge, plain, block …
```

No `link HPC` line: there is none on a join link.

**2. The join traffic passes.** Thingy: `mac send join request` — the
shell says `CoJP (pledge) endpoint 0x1c6f`.

```
radio:   data from 0x<id> on endpoint 0x1c6f (CoJP) #…, 12 octets, RSSI … dBm: "join request" (pledge, no MAC security)
radio:   M to the host: 024f4e52<id>, endpoint 0x1c6f, 12 octets
host:    cojp_relay publishes it on tb/<gw>/dev/024f4e52<id>/cojp
cloud:   a warning: not an OSCORE message (the text is none) — expected
```

**3. Nothing else does.** Thingy: `mac report` → `a pledge sends on the
CoJP endpoint only (join link)`; `mac status`: `not join 1`.

**4. Down, from the radio shell.** `mac send 0x<id> join response`: the
radio says `on the CoJP (pledge, no MAC security) endpoint`; the Thingy
logs `data from the backend … on endpoint 0x1c6f (CoJP) #…: "join
response" (not handled yet)` within about 2 s.

**5. Down, from MQTT (a `P` frame).** (As run 2026-11-30: the host's
CoJP relay to the cloud went in 3.4a; a pledge's CoJP goes to the join
server on the host now, `doc/gateway/join-server.md`, and steps 2 and 5
see it answer instead.) Within 5 minutes of step 2 (the host remembers
which way the pledge came), a CoAP response — code 2.04, as a Join
Response has it:

```
printf '\x60\x44\x12\x34join-response' | mosquitto_pub -h localhost -p 1884 -t tb/GW-01/dev/024f4e52<id>/cojp_cmd -s
host:    → radio 'P' 024f4e52<id> endpoint 0x1c6f, 17 B
radio:   P to 0x<id>, endpoint 0x1c6f, 17 octets: data <n> queued
Thingy:  data from the backend … on endpoint 0x1c6f (CoJP) #…, 17 octets, …
```

The same with a CoAP request (`\x40\x01…`) is a management request, a
`D` frame: the radio refuses it for a pledge (`D to a joined node
only`).

**6. For a while.** 120 s (`join.pledge_time_s`) after step 1 the radio
logs `pledge 0x<id> here for 120 s: released`, the Thingy `association
with 0x00000001 released by the peer`; it asks again after 60 s
(`assoc.reject_time_s`).

**7. After the join.** Thingy: `mac stop`, `mac pt start` (its stored
keys): `child 0x<id> … joined, battery: …` without "pledge", `link HPC
… set up`; `mac send hello` goes on the application endpoint again, and
`mac children` shows `mode 1`.

## Open points

- Moving the cluster to another channel (re-scan finds a better one, or
  the own channel turns loaded): needs Next Cluster Channel / Current in
  the beacons (6.4.2.2, 6.4.2.3) and the PT following it. Not built.
- Done in 4.2e: last-minute scan and busy subslots out of the door and
  the allocations (Frame map); the STF duration (14/9 symbol, start
  positions every STF + GI = 5 760 ticks, TS 103 636-3 5.1, 6.3.6); the
  hardware values (above).
- Link HPC: done in 4.2f (S1 wording of 2026-11-28: the first unicast
  PDUs after the association set it up; "Link HPC" above). Open: an FT
  whose own HPC is higher than the PT's Resynchronizing HPC (only after
  ≥ 4096 FT PDUs the PT has not seen) keeps One time HPC and asks again,
  but the PT then expects the FT at its HPC — not reachable in practice,
  not handled.
- HPC across reboots (5.9.1.1 "maintained over the device boot"): the
  counters start at a random 32-bit value at every start; persisting
  them (settings) is open. The node's keys are stored since 2026-11-28,
  the counters not.
- Node keys in plain flash (bench, "Bench setup"): Zephyr settings on
  NVS, readable with a debugger; `mac keys clear` only marks the NVS
  entry deleted, the octets stay until NVS recycles the sector. CoJP
  (4.3) delivers the keys and protected storage (TF-M internal trusted
  storage / the KMU) holds them; `mac keys` and the stored copy go then.
- The block guard G = 2 costs a quarter of the frame. If the modem turns
  from a TX to the next RX faster than its reported gap (e.g. after a
  HARQ response from `nrf_modem_dect_phy_tx_harq`), G = 0 gives 8 blocks:
  the experiment is "Bench test 4.2f" step 7 (`radio gap`); the default
  stays until it is proven, and a frame-map override for the second step
  is not built.
- The last-minute scan takes a whole frame of the FT's radio (one in
  ~80). Since 4.2f it avoids frames with a child occurrence; when every
  frame is taken (repeat 1) the children's UL there is lost (HARQ sends
  again) — measure with RSSI during RX (`rssi_interval`) instead.
- HARQ retransmissions come an occurrence later (100 ms – 2.5 s, battery
  DL: 10 s), longer than the longest MAX HARQ Re-TX code (500 ms) we
  signal: whether the modem still combines soft bits across that is to be
  seen on the bench; if not, every retransmission with RV 0 (a one-line
  change in `mac_rv()`).
- T2 relies on an uplink at least every UL_PERIOD (the keep-alive). With
  a longer `keepalive.ul_period_s` (minutes, hours) the drift between two
  corrections may outgrow the 27 µs in front of the PT's window; then a
  separate "sync" UL rate (or the beacon fallback) is needed. The
  correction is one uplink old (T2 implementation).
- A UL the PT sends into a DL occurrence (a listen occurrence with DL
  data ready) is not received and goes again an occurrence later; cheap
  (only with DL data), but a Buffer Status hint (6.2.2) in the answers
  could let the PT stay silent there.
- dectScheduledResourceFailure and the Measurement Report IE (5.4.3, when
  the quality of the scheduled resources is bad): not built; needs
  thresholds and a Reconfiguration (5.10).
- Data on the allocation needs an MCS ≥ 1: at MCS0 the 2-subslot
  part (17 octets) cannot carry the Resync PDU.
- A changed beacon period or door (C2 at runtime) keeps existing
  allocations; one that then meets a beacon or door frame needs a
  Reconfiguration (5.10), not built.
- Children are dropped after `keepalive.forget_after` UL periods
  without an uplink (4.2f). `E` frames: since 4.3a for every child, one
  not in the fleet table under its pseudo EUI-64
  (`doc/gateway/host-link.md`).
- Interop: Power const as "battery" for a PT-only RD, listen occurrences
  and the response block are OpenNR+ choices; a foreign PT gets the mains
  class and must listen through the whole response window (it does,
  5.3.4).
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

- The modem's `harq_feedback_delay`, HARQ process count, soft buffer
  and bands: read and logged at init since 4.2a (`onrp_phy_caps(phy)`,
  `pp latency`); recorded under "Hardware values", the block is sized
  from them (4.2e).

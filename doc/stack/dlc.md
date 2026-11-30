# DLC / CVG (plan 01, task 4.3a)

Status: built 2026-11-28 (4.3a, simulator); boards: "Bench test 4.3a"
below, to run after flashing. Application data goes node → radio →
host → MQTT → cloud and back through the DLC and the convergence layer
(CVG) of **TS 103 636-5 V2.2.1** (2026-01), single hop. The binding rule
is W1 in `doc/architecture.md`; the MAC underneath: `doc/stack/mac.md`.
Choices the spec leaves open are marked "(impl.)". Not in 4.3a: the
join path for pledges and keys from CoJP (4.3b), forwarding (4.5),
multicast (M1), CVG ARQ, CVG security.

Code: `firmware/stack` — `<onrp/dlc.h>` (`src/dlc/`: DLC header, routing
header), `<onrp/cvg.h>` and `<onrp/cvg/ep.h>` (`src/cvg/`: CVG IEs,
endpoint numbers), `<onrp/net.h>` (`src/net/`: the data service on the
MAC — routing service, segmentation and reassembly, CVG flows, text),
`<onrp/id.h>` (the pseudo EUI-64). Plain C like the MAC core (`make -C
firmware/stack plain-check`). Users: `firmware/node/.../node_data.c`,
`firmware/gateway/radio/.../gw_data.c`.

## What goes over the air

A `mac send hello` from a PT, uplink, MCS1, a 2-subslot UL part
(transport block 37 octets, TS 103 636-3 5.3):

| Layer | Octets | Content |
|---|---|---|
| MAC Header Type | 1 | MAC security 01 (link HPC), DATA MAC PDU header (-4 6.3.2) |
| DATA MAC PDU header | 2 | Reset, SN (-4 6.3.3.1) |
| MAC multiplexing header | 2 | MAC_Ext 01, IE type user plane flow 1, length 18 (-4 6.3.4) |
| **DLC header** | **2** | `20 00`: service type 1 with routing header, SI 00, DLC SN (-5 5.3.3.1) |
| **Routing header** | **6** | `00 10` + source Long RD ID: QoS 000, Dest_Add 010 (to the backend), routing type 000 (-5 5.3.4) |
| **CVG Data EP IE** | **5** | `02 1c 6e` + SI/SLI/SN: endpoint 0x1C6E, complete SDU, 12-bit CVG SN (-5 6.3.5) |
| Payload | 5 | `hello` |
| Padding IE | 9 | to the TBS (-4 6.4.3.8) |
| MIC | 5 | MAC security mode 1 (-4 5.9.1) |
| **Total** | **37** | |

DLC + CVG take **13 octets** in front of an application payload (11 for
the CoJP endpoints, which are transparent). The old wire (8-octet
`mesh_frame` + 8-octet TinyFrame) took 16; what happened to each of its
fields: "The old wrapper" below.

A downlink from the sink: the same, routing header `00 1b` + destination
Long RD ID (Dest_Add 011: the source is the backend, routing type 011),
in the FT's answer or DL occurrence; the MAC SDU room there is 7 octets
less (the T2 IE, `doc/stack/mac.md`).

## Field layouts as built

Bit 0 of an octet is its MSB, multi-octet fields big-endian (-5 4.4).

**DLC header** (-5 5.3.1–5.3.3.1, Tables 5.3.1-1 and 5.3.3.1-1)

```
octet 0   IE Type (0-3) | SI (4-5) | SN bits 9-8 (6-7)     service type 1
octet 1   SN bits 7-0
[2..3]    Segmentation offset (16)                         SI 10 (last) / 11 (middle)
```

IE Type 0010 (with routing header) on every PDU we send. SI 00: the
complete SDU (2-octet header); 01: the first segment (2 octets, offset
0); 11: a middle one and 10: the last one (4 octets, the offset of the
segment's first octet in the SDU). Received: types 0 (`IE Type |
Reserved`, one octet, 0000 / 0001) and 1–3 (0010 / 0011), complete and
segments; Timers configuration (0100), Extension header (0101 / 0110),
Escape (1110): not handled (-ENOTSUP); reserved types refused.

**Routing header** (-5 5.3.4, Figure 5.3.4-1, Tables 5.3.4-1 / -2)

```
octet 0   Reserved (0-3) | QoS (4-6) | Delay (7)
octet 1   Hop-count/limit (0-1) | Dest_Add (2-4) | Routing type (5-7)
          Source Address (4)        unless Dest_Add 011 / 100
          Destination Address (4)   for Dest_Add 000 / 011
          Hop-count (1), Hop-limit (1)   as Hop-count/limit says
          Delay (4)                  Delay bit
          Sequence number (1)        routing type 101
```

| We send | Dest_Add | Routing type | Addresses | Octets |
|---|---|---|---|---|
| PT → backend (5.2.8.2) | 010 | 000 uplink | source = own Long RD ID | 6 |
| sink → RD (5.2.8.3) | 011 | 011 downlink selective flooding | destination | 6 |

Received: every code the table defines (implied addresses filled in:
backend 0xFFFFFFFE, broadcast 0xFFFFFFFF); reserved Hop-count/limit,
Dest_Add and routing type codes and the address 0 refused.

**CVG** (-5 6.3.2–6.3.6, header format 1: `CVG Ext (0-1) | MT 0 (2) |
CVG IE Type (3-7)`)

| Endpoint service | IEs | Octets |
|---|---|---|
| sequence numbering, type 1 (6.2.2.3) — application | Data EP IE `02` + Endpoint mux (2) + `SI 00 | SLI 0 | Resv | SN (12)` (2) | 5 |
| transparent (6.2.3) — CoJP, CoJP management, CoJP relay | EP Mux IE `00` + Endpoint mux (2), Data Transparent IE `03` | 4 |

One data IE per CVG PDU, so no length field (CVG Ext 00: 6.2.4.2 asks
for one only with more than one data IE); the IE runs to the end, which
the DLC SDU length gives. Received: formats 1 and 2 (Mux tag, F2C), 8 and
16-bit lengths (for F2C 10 the length counts the IE Type octet, impl.
reading of 6.3.4), EP Mux IE + Data Transparent / Data IE, Data EP IE
(complete SDUs); CVG Ext 11 discarded (6.3.2 "shall"); a Security IE
first, or a segment: not handled.

## Choices

| Choice | Clause | Why |
|---|---|---|
| **DLC service type 1 for every PDU**, also when the SDU fits one PDU (SI 00) | -5 4.3.1.3, 5.2.2, 5.2.4; RD Capability IE DLC service type = 1 (-4 Table 6.4.3.5-1, -5 B.1.2) | The capability field codes "type 0", "type 1", "types 1-3" or "types 0-3": type 0 for short and 1 for long SDUs could only be announced by claiming types 2 and 3, which are not built. Costs 1 octet per PDU against type 0. Type 0 is still received. |
| No DLC ARQ (types 2 / 3) | -5 5.2.6 | The MAC HARQ confirms every hop (`ONRP_MAC_IND_DATA_TX`). A segment the MAC gives up loses its SDU. |
| Segmentation per radio link (hop by hop) | -5 4.2.2 (a DLC entity set per link), 4.3.1.3 / 5.2.2.2 / 5.2.5 (the reassembled SDU goes to the routing service), 5.3.1 (the routing header is the start of the SDU) | A relay (4.5) reassembles what comes in on one link, the routing service reads the routing header and the outgoing link's DLC cuts the SDU again for its own MAC SDU size. The code keys reassembly by the link peer, so 4.5 only adds the forwarding. |
| Cut to what the next occurrence carries; one segment per link in the MAC, the next when it is delivered | -5 4.3.3, 5.2.4 | `onrp_mac_data_max()` at the time; the MAC has one HARQ process per link anyway, and its queues (PT 4, FT 8 for all children) stay free. |
| One DLC sequence number counter for all links (10 bits) (impl.) | -5 5.2.2.1 "assign a sequence number for the SDU" | Reassembly is by (link, SN); gaps on a link mean nothing in service type 1. |
| IE Type 0010 on segments after the first (impl. reading) | Table 5.3.1-1 | The type says whether the SDU starts with a routing header; only the first segment holds it. |
| `dlc.rx_discard_ms` = 180 s (RX_PDU_discard_timer, from the first segment) | -5 5.2.7.3, Table 5.3.3.2-2 | The spec has no default; its codes go up to 60 s or infinity. The largest SDU (16 segments) down to a battery PT takes ~160 s (Timing). Local configuration (C2), not exchanged: no DLC Timers configuration IE sent or taken (open point). |
| Routing: uplink type 000; downlink type 011 with Dest_Add 011 | -5 5.2.8.2, 5.2.8.3 | The plain cases; D1 (4.4) decides Selective Source Routing (100) or Cached Downlink Routing for 4.5. |
| QoS by endpoint: CoJP 110 high priority signalling, the rest 000 (impl.) | Table 5.3.4-1 | Nothing ranks by it yet. |
| No Hop-count by default (`routing.hop_count`, C2), no Delay field | 5.3.4 | One hop, nothing to count; the Delay needs the buffering time (open point). |
| At the sink a child speaks only for itself: source ≠ MAC peer is dropped (impl.) | — | MAC security authenticates the link, not the routing header; 4.5 allows a router's subtree. |
| A PDU without routing header at the sink goes to the host as if for the backend (impl.) | -5 5.2.1.2 | The radio has no application of its own. |
| CVG: endpoint multiplexing; application with sequence numbers + Duplicate Removal; CoJP transparent | -5 6.2.4.2, 6.2.2.3, 6.2.5, 6.2.3 | Duplicates: an SDU sent again after a lost HARQ ACK (end to end over relays in 4.5). CoAP / OSCORE number their own messages. |
| Duplicate window (impl. reading of "within the current cycle"): the 32 numbers below the highest; ahead by < 2048 = new; further back = the sender restarted | -5 6.2.5 | Single hop a duplicate is the next occurrence. A new association forgets the flows (a new CVG entity, 6.1); the first number is random (MAC env), so a rebooted peer does not look like a duplicate. |
| CVG and DLC sequence numbers both | -5 4.3.2, 6.2.5; 5.2.2 | Not redundant: the DLC one is per link and service type 1 removes no duplicates; the CVG one is end to end and does. |
| An endpoint we do not serve: discarded, no Flow Status IE (impl.) | -5 6.2.4.2 "may" | |
| Configuration Data Distribution not built | -5 Annex C | Normative, but it acts only once an FT holds Configuration Data Content; we hold none (configuration by unicast, C1). A CDD-capable PT would ask on 0x8004 and get no answer (open point). |

**Access profile.** TS 103 874-2 V2.1.1 (Smart Metering, City and
Buildings) asks for DLC service type 2, CVG service type 2 (Data EP IE
with a length field), and the Delay and Hop-count fields in the routing
header (its 8.1–9.3). That is 2 + 11 + 6 = 19 octets in front of a
payload: 8 left up and 1 down at MCS1 in one PDU. OpenNR+ does not claim
the profile (open point).

## Endpoints

TS 103 636-5 Annex A: Free use 0x0100–0x40FF (closed systems and
development, "should be randomized"), public specifications 0x8000–0x84FF
and company blocks 0xA000–0xBFFF allocated by ETSI. The ETSI register
(portal "DECT-2020 NR Endpoint Multiplexing Addresses", read 2026-11-28)
holds 0x8002 IPv6, 0x8003 IPv6 with header compression, 0x8004 / 0x8005
CDD request / response (Annex C), 0x8006 test mode, 0x8007 OTA
management (TS 103 874-4), and company blocks; nothing for us. OpenNR+
takes one block drawn at random from the Free use range (`<onrp/cvg/ep.h>`):

| Endpoint | Value | CVG service | Carries | Was (TinyFrame type) |
|---|---|---|---|---|
| application | 0x1C6E | type 1 + duplicate removal | nanopb `onrp.mesh.Envelope`; `mac send` text | 0x10 |
| CoJP | 0x1C6F | transparent | RFC 9031 Join Request / Response (OSCORE), from 4.3b | 0x43 |
| CoJP management | 0x1C70 | transparent | cloud → bonded node OSCORE requests and answers | 0x45 |
| CoJP relay | 0x1C71 | transparent | RFC 9031 6 stateless encapsulation {pledge EUI-64, OSCORE}, 4.5 | 0x44 |

The radio passes these four to the host and takes `D` frames for them;
the node serves the application, CoJP and CoJP management endpoints.
A company block from ETSI would replace the values before a public
release (open point).

## Payload limits

MAC SDU room of a 2-subslot part: TBS − 10 up (MAC header 1, DATA header
2, mux header 2, MIC 5), 7 less down (T2 IE); `ONRP_MAC_SDU_MAX` 100.
Application payload with DLC 2 + routing 6 + CVG 5:

| Allocation part | MAC SDU up / down | In one PDU up / down | Segments of 100 octets up / down |
|---|---|---|---|
| MCS1, 2 subslots (today) | 27 / 20 | **14 / 7** | 5 / 7 |
| MCS2, 2 subslots | 47 / 40 | 34 / 27 | 3 / 4 |
| MCS3, 2 subslots | 67 / 60 | 54 / 47 | 2 / 2 |
| MCS1, 4 subslots | 93 / 86 | 80 / 73 | 2 / 2 |

CoJP endpoints one octet more. With segmentation an SDU (routing header
+ CVG + payload) holds up to `ONRP_NET_SDU_MAX` = 256 octets: **245
octets** of application payload (246 CoJP); longer is refused
(`-EMSGSIZE`, counted "too long"). Up to `ONRP_NET_TX_BUFS` = 4 SDUs wait
to be sent, `ONRP_NET_RX_BUFS` = 4 are reassembled at a time (all links
together; a fifth is dropped and counted "discarded").

RAM per instance (`struct onrp_net`): 3.3 KiB — 40 CVG flows 800 B, 4 TX
buffers 1.15 KiB, 4 RX buffers 1.2 KiB. The radio adds its queues to the
host link (4 uplinks, 2 downlinks of 272 B) and three working copies:
6.2 KiB in all (build 2026-11-28: radio RAM 79.4 of 211 KB, node DK 59.8
KB). Four RX buffers for up to 32 children: four children can be in the
middle of a long uplink at once; each more buffer is 308 B
(`-DONRP_NET_RX_BUFS=…`).

## Timing

Segments ride on the allocation occurrences, one MAC SDU per occurrence
and direction. Simulator (`tests/sim/src/test_net_data.c`, default
configuration, 2026-11-28), 100 octets of application payload, one
direction at a time:

| PT | Up (5 segments) | Down (7 segments) |
|---|---|---|
| mains (occurrence every 1 s, listen every one) | 4.9 s | 12.9 s |
| battery (every 2.5 s, listen every 4th) | 12.4 s | 67.4 s |

Up: one segment per occurrence. Down: the FT seals each answer before
the uplink it answers (no AES in the HARQ interrupt, T2), so the answer
to the PT's feedback for segment k cannot carry segment k + 1; it waits
for the next listen occurrence (mains 2 s, battery 10 s per segment).
Both directions at once on mains halve both: the FT does not receive the
UL part of a DL occurrence (`doc/stack/mac.md`, open points).

Ways to send the remaining segments sooner (not built, open point):

1. **Two answers sealed in advance** (MAC, `ft_resp.c`): one with segment
   k again, one with k + 1; the HARQ responder picks by the PT's feedback
   bit. Down then follows the uplinks: every occurrence while the PT
   sends feedback — 1 s / 2.5 s per segment. Medium change, no new
   signalling.
2. **Buffer Status + DLdataReception** (TS 103 636-4 6.2.2 Table 6.2.2-4,
   6.4.3.18): the sender puts the octets left in its buffer into the
   physical header's feedback info; the Association Control IE's
   DLdataReception (0–80 ms) tells a PT that does not follow beacons to
   keep receiving that long after a DL with Buffer Status > 0. The FT
   could then send the next segments in the following frames. The spec's
   own "more data"; needs PT receive windows outside the allocation and
   FT scheduling around the other blocks — not small.
3. Up: the PT's Buffer Status tells the FT; more UL resources only by a
   new Resource Allocation (-4 5.4.2, Reconfiguration 5.10).
4. A shorter repeat for a class (`alloc.repeat_frames.*`, C2): more
   occurrences, more power.

## The old wrapper

The old wire put an 8-octet `mesh_frame` and an 8-octet TinyFrame around
the Envelope (`firmware/gateway/host/main/framing/`, removed in 4.3a).
Where each field went:

| Old field | DECT NR+ place | 4.3a |
|---|---|---|
| TinyFrame SOF, LEN (2), CRC (2); `mesh_frame` payload_len (2) | MAC SDU length (-4 6.3.4), PHY CRC, MAC MIC (-4 5.9.1) | gone (redundant) |
| TinyFrame TYPE; `mesh_frame` type | CVG endpoint (-5 6.2.4.2) | built |
| `mesh_frame` version | the endpoint names the format; a new proto generation gets its own | built (by endpoint) |
| `mesh_frame` seq (2) | CVG sequence number (-5 6.3.5), Duplicate Removal (6.2.5) | built, application endpoint |
| `mesh_frame` flags: QoS bit "exactly once (destination ACK + dedup)", ACK bit | CVG service type 4: ARQ (6.2.10, ARQ Feedback IE 6.3.9) + duplicate removal | dedup built; ARQ planned (4.5: end to end over relays; single hop the MAC HARQ confirms) |
| `mesh_frame` group | DLC routing destination: a multicast Long RD ID (-4 4.2.3.2), routing type 011 / 101 (-5 5.2.8.3, 5.2.8.4.1) | planned (M1) |
| TinyFrame ID (2) | none: a second number; request / response pairs use `Envelope.request_id` | gone |
| chunking (`mesh_chunk`: FIRST/LAST, message_id, offset) | DLC service type 1 segmentation (-5 5.2.4, 5.3.3.1) | built |

QoS on the downlink path today: only `cojp_relay` set the bit (`P`: QoS
0, `D` — Join Proxy relay, management: QoS 1); the cloud's
`LeafAssignmentFrame` asks for "mesh QoS 1" in `proto/cloud-downlink_001`
but nothing publishes it now, `LeafEventAckFrame` is QoS 0 by its
comment. The planned mapping: QoS 1 → CVG service type 4 on that
endpoint (a second application endpoint, or the CVG TX Services Config
IE 6.3.8 per flow); QoS 0 → service type 1 as now. CoJP keeps its CoAP
CON retransmission end to end.

## Counters

`mac status` on node and radio, the line after the MAC's:

```
DLC/CVG: in 3, out 2, segments out 7 / in 5, unknown endpoint 0, too long 0, bad header 0, not ours 0, duplicates 0, discarded 0, lost 0
```

in / out: SDUs delivered / sent completely; segments: DLC PDUs to the
MAC / received segments; unknown endpoint (6.2.4.2); too long (over the
reassembly buffer); bad header (DLC, routing, CVG); not ours (another
destination, or a source the link cannot have); duplicates (6.2.5);
discarded (incomplete: the timer, no buffer); lost (a segment the MAC
gave up).

## Tests

`make -C firmware/stack test` (183/183, 2026-11-28): `tests/net` (36:
DLC header and routing
header octets against the tables, every Dest_Add case, reserved codes;
CVG IEs, formats 1 and 2, lengths; the data service's PDUs, limits,
delivery and drops; segmentation boundaries, any order, duplicates, a
lost segment discarded by the timer, two links interleaved, no buffer;
duplicate removal over the 12-bit cycle; the pseudo EUI-64) and
`tests/sim/src/test_net_data.c` (3: both ways on two endpoints,
duplicates, 100 octets mains and battery with the times above, the
limits). On the way, `tests/sim/src/test_scan.c`: the FT's re-scan logs
"now looks better" only for a better class (free / busy / possible
counts, -4 5.1.2 step 5), not for a quieter level among equals (the
bench's every-5-minutes line); a test each way.

## Bench test 4.3a (boards)

What the simulator cannot show: the host link, the host and the cloud,
the real stacks. The user flashes (never the agent). Builds: `make -C
firmware/gateway radio-build host-build`, `make -C firmware/node build
BOARD=thingy`. Flash the radio, the host (dev mode) and the Thingy —
radio and host together: the link version is 2 now, a host with version
1 keeps resetting a new radio (and the other way round). The Thingy
keeps its stored keys (`doc/stack/mac.md`, "Bench setup"). Cloud:
`pnpm infra:up` and `pnpm dev` in `cloud/` (MQTT plain listener
localhost:1884, Postgres 5433, see `cloud/.env.example` and your
`.env`); the gateway (here GW-01) enrolled and online. The node is not
joined in the cloud (4.3b): it appears under its pseudo EUI-64.

**1. Association and limits.** As in 4.2e / 4.2f. The radio logs at the
FT start `data: up to 245 octets of application payload to a child, 7
of them in one DL (MAC SDU 20 - DLC 2 - routing/CVG 11)`, the Thingy
after `associated` `data: up to 245 octets of application payload, 14 of
them in one uplink (MAC SDU 27 - DLC 2 - routing/CVG 11)`. Note the
Thingy's Long RD ID (`mac status`, first line): its pseudo EUI-64 is
`024f4e52` + the 8 hex digits, e.g. `024f4e52a1b2c3d4`. The host gets an
`E` frame "child joined" with that EUI-64 when the Thingy is not in the
fleet table (the host has no `E` handler yet).

**2. Text up.** Thingy: `mac send hello`.

```
Thingy:  data 1: text, 5 octets, application endpoint 0x1c6e, from the next UL occurrence on
Thingy:  data 1 to the backend: delivered, 1 segment(s)
radio:   data from 0x<id> on endpoint 0x1c6e (application) #<n>, 5 octets, RSSI … dBm: "hello"
radio:   M to the host: 024f4e52<id>, endpoint 0x1c6e, 5 octets
host:    M from 024f4e52<id>, endpoint 0x1c6e, 5 B
host:    024f4e52<id> application, 5 B: not an Envelope (…) — dropped, head 68 65 6c 6c
```

The cloud gets nothing: there is no topic for raw bytes (no schema
change in 4.3a).

**3. A status report up to the cloud.** Thingy: `mac report` (an
Envelope with an OnrpStatusReport: uptime, RSSI of the FT, depth 1;
9–12 octets, one PDU).

```
radio:   data from 0x<id> on endpoint 0x1c6e (application) #<n+1>, 10 octets, RSSI … dBm: a20107…
host:    → tb/<gw>/dev/024f4e52<id>/status proto id=… (… B, env=10 B)
cloud:   [MqttIngress] drop: gateway GW-01, node 024f4e52<id> (pseudo EUI-64 of Long RD ID 0x<id>) has no joined device — tb/GW-01/dev/024f4e52<id>/status, … B (next note for it in 60 s)
```

A second `mac report` within a minute: no second cloud line. On the bus:
`mosquitto_sub -h localhost -p 1884 -t 'tb/+/dev/#' -v` (or
`cloud/tools/mqtt-tap`).

**4. Segments up.** Thingy: `mac send-len 100` (100 octets
`0123456789abcdef…`): 5 segments, ~12.5 s for the battery Thingy; the
radio logs it once, `… #<n> in 5 segments, 100 octets …`; the host drops
it as "not an Envelope". `mac status` on both: `segments out 5` /
`segments in 5`, `discarded 0`, `lost 0`.

**5. Down from the radio shell.** `mac send 0x<id> hi` (or `mac send
024f4e52<id> hi`): within one listen occurrence (≤ 10 s) the Thingy logs
`data from the backend on endpoint 0x1c6e (application) #…, 2 octets, …:
"hi"`, the radio `data 1 to 0x<id>: delivered, 1 segment(s)`. Long: `mac
send-len 0x<id> 100`: 7 segments, ~70 s for the battery Thingy (Timing).

**6. Down from MQTT.** The host relays `cojp_cmd`; a CoAP request
there is a management request and goes as a `D` frame on the CoJP
management endpoint, which the Thingy logs (CoJP comes with 4.3b):

```
printf '\x40\x01\x12\x34ping' | mosquitto_pub -h localhost -p 1884 -t tb/GW-01/dev/024f4e52<id>/cojp_cmd -s
host:    → radio 'D' 024f4e52<id> endpoint 0x1c70, 8 B
radio:   D to 0x<id>, endpoint 0x1c70, 8 octets: data <n> queued
Thingy:  data from the backend on endpoint 0x1c70 (CoJP management), 8 octets, …: 4001123470696e67 (not handled yet)
```

Not tested on the bench yet: the `P` path (4.3b), a node in the fleet
table (its real EUI-64 then names it on every surface).

## Open points

- Sending the remaining segments sooner (Timing, 1–4).
- The DLC Timers configuration Control IE (5.3.3.2): not sent, a
  received one not taken (-ENOTSUP); the timer is our configuration.
- TX_SDU_discard_timer (5.2.7.2, "may"): not built; the MAC gives up a
  segment after `harq.max_retx`.
- The routing header's Delay field (needs the queueing time) and the
  Hop-count on by default once routers forward (4.5).
- CVG ARQ (service type 4) for "exactly once" end to end (the old QoS 1);
  CVG security (6.2.13) is not planned (OSCORE end to end for CoJP, MAC
  security per hop).
- The access profile TS 103 874-2: its DLC / CVG part replaces this
  data plane in plan 4.3c (decided 2026-11-29); its MAC part and
  Configuration Data Distribution (-5 Annex C) are optional modules,
  not built (P1 and "Profiles" in `doc/architecture.md`).
- Endpoint numbers from the Free use range: ask ETSI for a company block
  before a public release.
- `M` frames carry no RSSI / hop count yet: the cloud's
  `GatewayDeviceFrame.mesh_rssi_dbm` / `hop_count` stay empty.
- Pseudo EUI-64 prefix 02:4f:4e:52: the lab tool (5.1) must not hand
  out node EUI-64s with it.

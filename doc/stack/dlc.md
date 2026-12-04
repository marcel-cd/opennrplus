# DLC / CVG (plan 01, tasks 4.3a and 4.3c)

Status: built and run on the boards 2026-11-30 (4.3c; the first form,
4.3a, ran 2026-11-29); boards: "Bench test 4.3c" below. Application data goes node → radio → host → MQTT → cloud and
back through the DLC and the convergence layer (CVG) of **TS 103 636-5
V2.2.1** (2026-01), single hop, in the form the access profile
**TS 103 874-2 V2.1.1** (clauses 8 and 9) and the conformance tests
TS 104 047-2 use: DLC service type 2, the routing header with Hop-count
and Delay, CVG service type 2 with a Data EP IE. Only this data plane is
the profile's; the MAC underneath is the OpenNR+ profile's
(`doc/architecture.md`, "Profiles"; `doc/stack/mac.md`). The binding rule
is W1 in `doc/architecture.md`. Choices the spec leaves open are marked
"(impl.)". Not built: the join path for pledges and keys from CoJP
(4.3b), forwarding down (4.5d), multicast (M1), CVG ARQ, CVG security.
Built with 4.5a: a router forwards its children's uplinks (Choices).

Code: `firmware/stack` — `<onrp/dlc.h>` (`src/dlc/`: DLC header, routing
header), `<onrp/cvg.h>` and `<onrp/cvg/ep.h>` (`src/cvg/`: CVG IEs,
endpoint numbers), `<onrp/net.h>` (`src/net/`: the data service on the
MAC — routing service, CVG segmentation and reassembly, CVG flows, the
DLC's retransmission, text), `<onrp/id.h>` (the pseudo EUI-64). Plain C
like the MAC core (`make -C firmware/stack plain-check`). Users:
`firmware/node/.../node_data.c`, `firmware/gateway/radio/.../gw_data.c`.

## What goes over the air

A `mac send hello` from a PT, uplink, MCS2, a 2-subslot UL part
(transport block 57 octets, TS 103 636-3 5.3):

| Layer | Octets | Content |
|---|---|---|
| MAC Header Type | 1 | MAC security 01 (link HPC), DATA MAC PDU header (-4 6.3.2) |
| DATA MAC PDU header | 2 | Reset, SN (-4 6.3.3.1) |
| MAC multiplexing header | 2 | MAC_Ext 01, IE type user plane flow 1, length 24 (-4 6.3.4) |
| **DLC header** | **2** | `20 00`: service types 1–3 with routing header, SI 00, DLC SN (-5 5.3.3.1) |
| **Routing header** | **11** | `01 50` + source Long RD ID + Hop-count `01` + Delay (4): QoS 000, Delay present, Hop-count/limit 01, Dest_Add 010 (to the backend), routing type 000 (-5 5.3.4) |
| **CVG Data EP IE** | **6** | `42 09 1c 6e` + SI/SLI/SN: 8-bit length, endpoint 0x1C6E, complete SDU, 12-bit CVG SN (-5 6.3.5) |
| Payload | 5 | `hello` |
| Padding IE | 23 | to the TBS (-4 6.4.3.8) |
| MIC | 5 | MAC security mode 1 (-4 5.9.1) |
| **Total** | **57** | |

DLC + CVG take **19 octets** in front of a payload, on every endpoint —
the figure of TS 103 874-2 (2 + 11 + 6); a later segment of a long
payload takes 21 (the offset). 4.3a took 13, the old wire (8-octet
`mesh_frame` + 8-octet TinyFrame) 16; what happened to each of its
fields: "The old wrapper" below. `routing.hop_count` and `routing.delay`
(C2) switch those two fields off: 5 octets less, outside the profile.

A downlink from the sink: the same, routing header `01 5b` + destination
Long RD ID (Dest_Add 011: the source is the backend, routing type 011),
in the FT's answer or DL occurrence; the MAC SDU room there is 7 octets
less (the T2 IE, `doc/stack/mac.md`).

## Field layouts as built

Bit 0 of an octet is its MSB, multi-octet fields big-endian (-5 4.4).

**DLC header** (-5 5.3.1–5.3.3.1, Tables 5.3.1-1 and 5.3.3.1-1)

```
octet 0   IE Type (0-3) | SI (4-5) | SN bits 9-8 (6-7)     service types 1-3
octet 1   SN bits 7-0
[2..3]    Segmentation offset (16)                         SI 10 / 11: types 1 and 3 only
```

IE Type 0010 (with routing header) and SI 00 on every PDU we send
(service type 2: a complete SDU, 5.2.3.1). Received: types 0 (`IE Type |
Reserved`, one octet, 0000 / 0001) and 1–3 (0010 / 0011) with SI 00; a
DLC segment (SI ≠ 00) is discarded (5.2.3.2, counted "bad header");
Timers configuration (0100), Extension header (0101 / 0110), Escape
(1110): not handled (-ENOTSUP); reserved types refused.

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

| We send | Dest_Add | Routing type | Fields | Octets |
|---|---|---|---|---|
| PT → backend (5.2.8.2) | 010 | 000 uplink | source = own Long RD ID, Hop-count 1, Delay | 11 |
| sink → RD (5.2.8.3) | 011 | 011 downlink selective flooding | destination, Hop-count 1, Delay | 11 |

Received: every code the table defines (implied addresses filled in:
backend 0xFFFFFFFE, broadcast 0xFFFFFFFF); reserved Hop-count/limit,
Dest_Add and routing type codes and the address 0 refused.

**CVG** (-5 6.3.2–6.3.6, header format 1: `CVG Ext (0-1) | MT 0 (2) |
CVG IE Type (3-7)`)

```
octet 0     CVG Ext 01 (8-bit length; 10: 16-bit) | MT 0 | IE Type 00010    Data EP IE
1 [..2]     Length: the octets after it
+0..1       Endpoint mux
+2..3       SI (0-1) | SLI 0 (2) | Resv (3) | Sequence number (12)
[+4..5]     Segmentation offset                                            SI 10 / 11
...         the SDU, or its segment
```

One Data EP IE per CVG PDU on every endpoint: 6 octets in front of a
complete SDU (SI 00) or a first segment (SI 01), 8 in front of a middle
(SI 11) or last one (SI 10). The length field is 8 bits while the octets
after it are at most 255, else 16 (TS 103 874-2 Table 9.3.4-1: "CVG Ext
01, 10 … depending on the length"). Received: formats 1 and 2 (Mux tag,
F2C), no / 8 / 16-bit lengths (for F2C 10 the length counts the IE Type
octet, impl. reading of 6.3.4), EP Mux IE + Data Transparent / Data IE,
Data EP IE, complete or segments, SLI 1; CVG Ext 11 discarded (6.3.2
"shall"); a Security IE first: not handled.

## Downlink over routers (4.5d, rule D1)

- **The DLC Extension header chain** (`dlc_ext.c`, -5 5.3.3.3-5.3.3.6),
  IE Type 0110: Next Hop Address IEs, the routing header, then a CVG
  PDU, a Route Register IE or a Route Error IE — each behind its
  Extension header (DLC Ext 00 sent; 01 / 10 received). That the CVG PDU
  has one too is our reading of Figure 5.3.3.5-2 (impl.).
- **Registration** (`net_route.c`, 5.2.9.3): on the MAC's indication, a
  Route Register with the Source Routing ID to the backend, a DLC SDU of
  its own (repeats, lifetime; QoS signalling). The gateway keeps node →
  that ID, newest wins, for two validity times; a Route Error removes
  the next hop it names while that one's entry still goes through the
  router reporting it (one that moved may have registered anew).
- **The gateway's downlink** (`net_dl.c`, 5.2.8.3): a member — one hop,
  type 011; a path known — to its first hop, type 100, the Next Hop
  Address IEs for the hops after it (the node last, unless its entry is
  the router at the hop limit: then that router floods its branch); else
  flooded to every member in FT mode, the first through our own buffer,
  copies for the others.
- **A router** (`net_down.c`): the first Next Hop Address IE a member:
  it goes, the rest on; not a member: all go, flooded below, a Route
  Error ("next hop lost") to the backend; no IEs: to the destination if
  a member, else to every member in FT mode, else discarded. No routes
  kept (D1).
- **Links** (`net_fwdq.c`): what goes on — forwarded up or down, a
  Route Register or Error, a flooded copy — waits per link (MAC and
  peer), one PDU in the MAC each, with the Hop-count, the Delay and a
  DLC header of the link; a chain without IEs left goes on as 0010.
- Measured (simulator, `test_mesh_down.c`): three hops by the path in
  977 ms (Hop-count 3), the same flooded; a node gone from its router —
  one Route Error, the gateway forgot it, back by the path in 979 ms;
  hop limit 1 — the path ends at the first router, which floods its
  branch; after a router moved, the downlink follows once its Route
  Register is in (one sent before took the old path and was lost there:
  only end-to-end QoS 1 repeats it, 4.5f).

## Choices

| Choice | Clause | Why |
|---|---|---|
| **The access profile's data plane**: DLC service type 2, routing header with Hop-count and Delay, CVG service type 2 with one Data EP IE and a length | TS 103 874-2 8.2.3, 8.3.1, 8.3.3, 9.2.1, 9.3.4; TS 104 047-2 (DLC/RETX, DLC/ROU, CVG/DR, CVG/SEG cases) | Decided 2026-11-29: what the profile and the conformance tests use, and one data plane for the OpenNR+ and the smart-city profile (`doc/architecture.md`, "Profiles"). Costs 6 octets per PDU against 4.3a. |
| DLC service type 2 for every PDU; RD Capability IE "DLC service type 2" | -5 4.3.1.4, 5.2.3; -4 Table 6.4.3.5-1 code 2, -5 B.1.2 | One complete DLC SDU per PDU; a received DLC segment is discarded (5.2.3.2). Type 0 is still received. |
| **The DLC sends a PDU again** when the MAC gave it up (HARQ, `harq.max_retx`), before anything new, with the same DLC sequence number, until `dlc.tx_discard_ms` = 60 s after the DLC SDU was formed (`CONFIG_ONRP_NET_TX_DISCARD_MS`, the settings file, plan 4.10) | -5 5.2.6, 5.2.7.2, Table 5.3.3.2-2 (60 s is its longest finite value) | The spec has no default. Checked when the MAC reports (the NOTE in 5.2.7.2). An SDU whose association ended (`flushed`, -4 5.8.6: the MAC's buffers go with it), or one the MAC refuses for want of an association, waits for the next one within its lifetime (4.5c-2: a router that moves or loses its parent keeps what it queued; before, it was lost — Claude's, 2026-12-04). A PT gives its link up after `loss.max_missed` (3) occurrences without an answer, before `harq.max_retx` (3) is used up. |
| One PDU per link in the MAC at a time; the next when it is delivered | -5 4.3.3 | The MAC has one HARQ process per link, and its queues (PT 4, FT 8 for all children) stay free. |
| One DLC sequence number counter for all links (10 bits) (impl.) | -5 5.2.3.1 "assign a sequence number for the SDU" | Nothing reads it in service type 2 but a test system: it tells a PDU sent again from a new one. |
| **Segmentation in the CVG, end to end**: a segment per DLC SDU, each with its own routing header, cut to what the link's MAC SDU carries | -5 6.2.2.4, 6.2.7, 6.2.8 | A router forwards a segment as it is, without reassembling (4.5). The price: the 19 octets ride on every segment. Open for 4.5: a link further on may carry less than the first one (the DL has 7 octets less; another MCS) — the cut then has to follow the smallest link of the path. |
| Reassembly per (source, endpoint, CVG sequence number), any order; `cvg.rx_discard_ms` = 180 s from the first segment (impl.) | -5 6.2.8 names no limit | The largest SDU (14 segments at MCS2) down to a battery PT takes ~140 s (Timing). In the settings file (`CONFIG_ONRP_NET_RX_DISCARD_MS`, plan 4.10). |
| SLI 0: no SDU length in the IE | TS 103 874-2 Table 9.3.4-1 | The last segment gives the length. Received with SLI 1 too. |
| Duplicate Removal on every endpoint: a complete SDU by its number, a segment by number and offset (the octets were all there), a segment of an SDU delivered already by its number | -5 6.2.5; TS 103 874-2 9.2.4 "recommended" | A PDU sent again after a lost HARQ ACK — by the MAC or by the DLC — is taken once. CoAP / OSCORE on the CoJP endpoints number their own messages too; the CVG numbers cost nothing extra in a Data EP IE. |
| Duplicate window (impl. reading of "within the current cycle"): the 32 numbers below the highest; ahead by < 2048 = new; further back = the sender restarted | -5 6.2.5 | Single hop a duplicate is the next occurrence. A new association forgets the flows (a new CVG entity, 6.1); the first number is random (MAC env), so a rebooted peer does not look like a duplicate. |
| Routing: uplink type 000; downlink type 011 with Dest_Add 011 | -5 5.2.8.2, 5.2.8.3 | The plain cases; with routers (4.5) the downlink to one node becomes Selective Source Routing (100), type 011 its fallback (D1). |
| Hop-count/limit 01 = "Hop-count present, Hop-limit not" | -5 Table 5.3.4-1 | TS 103 874-2 Table 8.3.3-1 describes 01 and 10 the other way round; the core specification defines the field. |
| Delay = the time from the SDU's arrival at the data service to the moment its PDU goes to the MAC (impl.) | -5 5.3.4 "buffering time" | The MAC's wait for the occurrence (up to 2.5 s for a battery PT) is not in it yet (open point). |
| QoS by endpoint: CoJP 110 high priority signalling, the rest 000 (impl.) | Table 5.3.4-1 | Nothing ranks by it yet. |
| At the sink a child speaks for itself, a router child for its subtree: source ≠ MAC peer is dropped unless the peer said FT Mode in its Association Request (`onrp_mac_child_routes()`, impl.) | -4 6.4.2.4 | MAC security authenticates the link, not the routing header; a leaf cannot speak for others. |
| A router forwards a child's uplink as it came (`net_fwd.c`): the routing header with Hop-count + 1 (2 if the source sent none) and its time added to the Delay field, the CVG PDU untouched, under a DLC header of its uplink — the next DLC sequence number, its own lifetime and repeats; one forwarded PDU in the MAC at a time, beside its own | -5 5.2.8.2, 5.3.4 | The CVG runs end to end (dedup at the sink); a segment stays a segment. |
| Loops (rule L1, 4): an uplink of our own that comes back is dropped (`loop`); so is one whose Hop-count reached the source's Hop-limit, or 32 without one (`hop_limit`; impl.: the standard's Hop-limit is for flooding) | -5 5.3.4 | A circle carries nothing to the sink; both counters should stay 0. |
| A PDU without routing header at the sink goes to the host as if for the backend (impl.) | -5 5.2.1.2 | The radio has no application of its own. |
| An endpoint we do not serve: discarded, no Flow Status IE (impl.) | -5 6.2.4.2 "may" | |
| Over a join link (a pledge without MAC security, J1) the CoJP endpoint only, both ways: refused when sent (`-EPERM`), dropped when received before the duplicate and reassembly state (impl.) | TS 103 874-2 10.3.4 ("shall discard any other data") | Nothing on that link is authenticated by the MAC; the join protocol is (OSCORE). Counted "not join" (`doc/stack/mac.md`, "Join path"). |
| Configuration Data Distribution not built | -5 Annex C | Normative, but it acts only once an FT holds Configuration Data Content; we hold none (configuration by unicast, C1). A CDD-capable PT would ask on 0x8004 and get no answer. A module of the smart-city profile (`doc/architecture.md`, "Profiles"). |

**Access profile.** Of TS 103 874-2 V2.1.1 (Smart Metering, City and
Buildings) OpenNR+ follows clauses 8 and 9 (DLC, CVG) as above, with one
limit: the profile asks for CVG SDUs of 1 500 octets (9.2.6), the build
default is 256 (`ONRP_NET_SDU_MAX`). Its MAC (clauses 7, 10, 11) and
Configuration Data Distribution (12) are not followed: OpenNR+ does not
claim the profile.

## Endpoints

TS 103 636-5 Annex A: Free use 0x0100–0x40FF (closed systems and
development, "should be randomized"), public specifications 0x8000–0x84FF
and company blocks 0xA000–0xBFFF allocated by ETSI. The ETSI register
(portal "DECT-2020 NR Endpoint Multiplexing Addresses", read 2026-11-28)
holds 0x8002 IPv6, 0x8003 IPv6 with header compression, 0x8004 / 0x8005
CDD request / response (Annex C), 0x8006 test mode, 0x8007 OTA
management (TS 103 874-4), and company blocks; nothing for us. OpenNR+
takes one block drawn at random from the Free use range (`<onrp/cvg/ep.h>`):

| Endpoint | Value | Carries | Was (TinyFrame type) |
|---|---|---|---|
| application | 0x1C6E | nanopb `onrp.mesh.Envelope`; `mac send` text | 0x10 |
| CoJP | 0x1C6F | RFC 9031 Join Request / Response (OSCORE), from 4.3b | 0x43 |
| CoJP management | 0x1C70 | cloud → bonded node OSCORE requests and answers | 0x45 |
| CoJP relay | 0x1C71 | RFC 9031 6 stateless encapsulation {pledge EUI-64, OSCORE}, 4.5 | 0x44 |

All four with CVG service type 2 (segmentation) and Duplicate Removal.

The radio passes these four to the host and takes `D` frames for them;
the node serves the application, CoJP and CoJP management endpoints.
A company block from ETSI would replace the values before a public
release (open point).

## Payload limits

MAC SDU room of a part: TBS − 10 up (MAC header 1, DATA header
2, mux header 2, MIC 5), 7 less down (T2 IE); `ONRP_MAC_SDU_MAX` 224.
Payload with DLC 2 + routing 11 + CVG 6 (a later segment: CVG 8):

| Allocation part | MAC SDU up / down | In one PDU up / down | In a later segment up / down | PDUs for 100 octets up / down |
|---|---|---|---|---|
| MCS1, 2 subslots | 27 / 20 | 8 / 1 | 6 / 0 | 17 / — |
| MCS2, 2 subslots (4.3c–4.5) | 47 / 40 | 28 / 21 | 26 / 19 | 4 / 6 |
| MCS3, 2 subslots | 67 / 60 | 48 / 41 | 46 / 39 | 3 / 3 |
| MCS1, 4 subslots | 93 / 86 | 74 / 67 | 72 / 65 | 2 / 2 |
| **MCS3, 4 subslots (default)** | 199 / 192 | **180 / 173** | 178 / 171 | 1 / 1 |

The MCS is 3 with parts of 4 subslots by default since 4.6 (decided by
the user 2026-12-03: 180 octets of payload in one PDU; MCS2 with 2
subslots from 4.3c, 2026-11-29), fixed in the settings file since 4.10
(`CONFIG_ONRP_NET_MCS`, `CONFIG_ONRP_NET_PART_LEN`;
`doc/stack/settings.md`); 4.6 measures the range per MCS. MCS3 needs a
few dB more than MCS2 for the same loss (16-QAM). At MCS1 with 2
subslots a downlink PDU has no room for a later segment, so nothing
longer than 1 octet goes down there (`onrp_net_send()` refuses it,
`-EMSGSIZE`). The beacons and the association go at the same MCS.

With segmentation a payload holds up to `ONRP_NET_SDU_MAX` = **256
octets** (2 PDUs either way at the default; 10 up, 14 down at MCS2 with
2 subslots); longer is refused (`-EMSGSIZE`,
counted "too long"). Up to `ONRP_NET_TX_BUFS` = 4 SDUs wait to be sent,
`ONRP_NET_RX_BUFS` = 4 are reassembled at a time (all sources together;
a fifth is dropped and counted "discarded").

RAM per instance (`struct onrp_net`): 3.4 KiB — 40 CVG flows 800 B, 4 TX
buffers 1.2 KiB, 4 RX buffers 1.25 KiB. The radio adds its queues to the
host link (4 uplinks, 2 downlinks of 272 B) and three working copies:
about 6.3 KiB in all. Four RX buffers for up to 32 children: four
children can be in the middle of a long uplink at once; each more buffer
is 312 B (`-DONRP_NET_RX_BUFS=…`).

## Timing

Segments ride on the allocation occurrences, one MAC SDU per occurrence
and direction. Simulator (`tests/sim/src/test_net_data.c`, default
configuration with MCS2, 2026-11-30), 100 octets of payload, one
direction at a time:

| PT | Up (4 segments) | Down (6 segments) |
|---|---|---|
| mains (occurrence every 1 s, listen every one) | 3.9 s | 10.9 s |
| battery (every 2.5 s, listen every 4th) | 9.9 s | 57.4 s |

Up: one segment per occurrence. Down: the FT seals each answer before
the uplink it answers (no AES in the HARQ interrupt, T2), so the answer
to the PT's feedback for segment k cannot carry segment k + 1; it waits
for the next listen occurrence (mains 2 s, battery 10 s per segment).
Both directions at once on mains halve both: the FT does not receive the
UL part of a DL occurrence (`doc/stack/mac.md`, open points).

A PDU the MAC gave up costs `harq.max_retx` + 1 occurrences before the
DLC hands it over again; an FT that does not hear its child at all gets
no feedback and keeps the TB until the child's next uplink
(`doc/stack/mac.md`).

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
4. A shorter Repetition for an airtime policy
   (`airtime.<policy>.repetition`, C2): more occurrences, more power.

## The old wrapper

The old wire put an 8-octet `mesh_frame` and an 8-octet TinyFrame around
the Envelope (`firmware/gateway/host/main/framing/`, removed in 4.3a).
Where each field went:

| Old field | DECT NR+ place | Today |
|---|---|---|
| TinyFrame SOF, LEN (2), CRC (2); `mesh_frame` payload_len (2) | MAC SDU length (-4 6.3.4), PHY CRC, MAC MIC (-4 5.9.1) | gone (redundant) |
| TinyFrame TYPE; `mesh_frame` type | CVG endpoint (-5 6.2.4.2) | built |
| `mesh_frame` version | the endpoint names the format; a new proto generation gets its own | built (by endpoint) |
| `mesh_frame` seq (2) | CVG sequence number (-5 6.3.5), Duplicate Removal (6.2.5) | built, every endpoint |
| `mesh_frame` flags: QoS bit "exactly once (destination ACK + dedup)", ACK bit | CVG service type 4: ARQ (6.2.10, ARQ Feedback IE 6.3.9) + duplicate removal | dedup built; ARQ planned (4.5: end to end over relays; single hop the MAC HARQ confirms) |
| `mesh_frame` group | DLC routing destination: a multicast Long RD ID (-4 4.2.3.2), routing type 011 / 101 (-5 5.2.8.3, 5.2.8.4.1) | planned (M1) |
| TinyFrame ID (2) | none: a second number; request / response pairs use `Envelope.request_id` | gone |
| chunking (`mesh_chunk`: FIRST/LAST, message_id, offset) | CVG service type 2 segmentation (-5 6.2.7, 6.3.5; in 4.3a: DLC service type 1) | built |

QoS on the downlink path: only the host's CoJP relay set the bit (`P`: QoS
0, `D` — Join Proxy relay, management: QoS 1), and it went in plan 3.4a; the cloud's
`LeafAssignmentFrame` asks for "mesh QoS 1" in `proto/cloud-downlink_001`
but nothing publishes it now, `LeafEventAckFrame` is QoS 0 by its
comment. The planned mapping: QoS 1 → CVG service type 4 on that
endpoint (a second application endpoint, or the CVG TX Services Config
IE 6.3.8 per flow); QoS 0 → service type 2 as now. CoJP keeps its CoAP
CON retransmission end to end.

## Counters

`mac status` on node and radio, the line after the MAC's:

```
DLC/CVG: in 3, out 2, PDUs out 7 (+0 again), segments in 5, unknown endpoint 0, too long 0, bad header 0, not ours 0, duplicates 0, discarded 0, not join 0, expired 0, lost 0
```

in / out: SDUs delivered / sent completely; PDUs out: DLC PDUs to the
MAC, and how many of them again (5.2.6); segments in: CVG segments
received; unknown endpoint (6.2.4.2); too long (over the reassembly
buffer); bad header (DLC, routing, CVG; a DLC segment); not ours
(another destination, or a source the link cannot have); duplicates
(6.2.5); discarded (incomplete: the timer, no buffer); not join (not the
CoJP endpoint over a join link, 4.3b); expired
(`dlc.tx_discard_ms` over); lost (SDUs given up in all: expired, refused
by the MAC for good).

## Tests

`make -C firmware/stack test` (189/189, 2026-11-30): `tests/net` (38:
DLC header and routing header octets against the tables, every Dest_Add
case, reserved codes; CVG IEs, formats 1 and 2, the segments' SI and
offset, the 8 / 16-bit length; the data service's PDUs, limits at MCS1
and MCS2, delivery and drops; segmentation boundaries, each segment a
DLC SDU with its routing header, any order, duplicates by offset and of
a delivered SDU, a lost segment discarded by the timer, two sources
interleaved, no buffer; duplicate removal over the 12-bit cycle; the
pseudo EUI-64), `tests/sim/src/test_net_data.c` (3: both ways on two
endpoints, duplicates, 100 octets mains and battery with the times
above, the limits) and `tests/sim/src/test_net_arq.c` (4: a PDU the MAC
gave up sent again until delivered, taken once by the receiver, given up
when `dlc.tx_discard_ms` is over, not sent again when the association
ended). The MAC tests keep MCS1 (`cfg_on_carrier()`), the data tests run
the default.

## Bench test 4.3c (boards)

What the simulator cannot show: the host link, the host and the cloud,
the real stacks. 4.3a ran on the boards 2026-11-29 (uplink text, report
and 100 octets in 5 segments up to the host; the cloud then rejected the
report for its missing firmware field — fixed); 4.3c changes every octet
on the air, so the same steps again. The user flashes (never the
agent). Builds: `make -C firmware/gateway radio-build host-build`, `make
-C firmware/node build BOARD=thingy`. Flash the **radio and the Thingy
together** (new formats and MCS2 on both sides; an old one does not
understand a new one); the host is unchanged since 4.3a. The Thingy keeps
its stored keys (`doc/stack/mac.md`, "Bench setup"). Cloud: `pnpm
infra:up` and `pnpm dev` in `cloud/` (MQTT plain listener
localhost:1884, Postgres 5433, see `cloud/.env.example` and your
`.env`); the gateway (here GW-01) enrolled and online. The node is not
joined in the cloud (4.3b): it appears under its pseudo EUI-64.

**1. Association and limits.** As in 4.2e / 4.2f; the beacon line says
`MCS2`. The radio logs at the FT start `data: up to 256 octets of
application payload to a child, 21 of them in one DL (MAC SDU 40 - DLC 2
- routing/CVG 17); longer in CVG segments`, the Thingy after
`associated` `data: up to 256 octets of application payload, 28 of them
in one uplink (MAC SDU 47 - DLC 2 - routing/CVG 17)`. Note the Thingy's
Long RD ID (`mac status`, first line): its pseudo EUI-64 is `024f4e52` +
the 8 hex digits, e.g. `024f4e52a1b2c3d4`.

**2. Text up.** Thingy: `mac send hello`.

```
Thingy:  data 1: text, 5 octets, application endpoint 0x1c6e, from the next UL occurrence on
Thingy:  data 1 to the backend: delivered, 1 segment(s), 0 sent again
radio:   data from 0x<id> on endpoint 0x1c6e (application) #<n>, 5 octets, RSSI … dBm: "hello"
radio:   M to the host: 024f4e52<id>, endpoint 0x1c6e, 5 octets
host:    M from 024f4e52<id>, endpoint 0x1c6e, 5 B
host:    024f4e52<id> application, 5 B: not an Envelope (…) — dropped, head 68 65 6c 6c
```

The cloud gets nothing: there is no topic for raw bytes.

**3. A status report up to the cloud.** Thingy: `mac report` (an
Envelope with an OnrpStatusReport: uptime, RSSI of the FT, depth 1;
9–12 octets, one PDU).

```
radio:   data from 0x<id> on endpoint 0x1c6e (application) #<n+1>, 9 octets, RSSI … dBm: a20106…
host:    → tb/<gw>/dev/024f4e52<id>/status proto id=… (… B, env=9 B)
cloud:   [MqttIngress] drop: gateway GW-01, node 024f4e52<id> (pseudo EUI-64 of Long RD ID 0x<id>) has no joined device — tb/GW-01/dev/024f4e52<id>/status, … B (next note for it in 60 s)
```

A second `mac report` within a minute: no second cloud line. On the bus:
`mosquitto_sub -h localhost -p 1884 -t 'tb/+/dev/#' -v` (or
`cloud/tools/mqtt-tap`).

**4. Segments up.** Thingy: `mac send-len 100` (100 octets
`0123456789abcdef…`): 4 segments, ~10 s for the battery Thingy; the
radio logs it once, `… #<n> in 4 segments, 100 octets …`; the host drops
it as "not an Envelope". `mac status`: the Thingy `PDUs out 6 (+0
again)`, the radio `segments in 4`, both `discarded 0`, `lost 0`.

**5. Down from the radio shell.** `mac send 0x<id> hi` — the Thingy's
Long RD ID, not the endpoint — (or `mac send 024f4e52<id> hi`): within
one listen occurrence (≤ 10 s) the Thingy logs `data from the backend on
endpoint 0x1c6e (application) #…, 2 octets, …: "hi"`, the radio `data 1
to 0x<id>: delivered, 1 segment(s), 0 sent again`. Long: `mac send-len
0x<id> 100`: 6 segments, ~60 s for the battery Thingy (Timing).

**6. Down from MQTT.** (As run in 4.3a/4.3c; the host's CoJP relay went
in 3.4a, so this step no longer applies.) The host relayed `cojp_cmd`; a
CoAP request there was a management request and goes as a `D` frame on the CoJP
management endpoint, which the Thingy logs (CoJP comes with 4.3b):

```
printf '\x40\x01\x12\x34ping' | mosquitto_pub -h localhost -p 1884 -t tb/GW-01/dev/024f4e52<id>/cojp_cmd -s
host:    → radio 'D' 024f4e52<id> endpoint 0x1c70, 8 B
radio:   D to 0x<id>, endpoint 0x1c70, 8 octets: data <n> queued
Thingy:  data from the backend on endpoint 0x1c70 (CoJP management) #…, 8 octets, …: 4001123470696e67 (not handled yet)
```

Run 2026-11-30 (DK radio + Olimex host, Thingy:91 X as battery PT,
−38 dBm): steps 1–5 as written — `hello`, two reports (one cloud line),
100 octets up in 4 segments and down in 6 (~60 s), nothing sent again.
Not tested on the bench yet: step 6, the `P` path (4.3b), a node in the fleet
table (its real EUI-64 then names it on every surface), a PDU sent again
by the DLC (needs NACKs: the edge of the range).

## Open points

- Sending the remaining segments sooner (Timing, 1–4).
- The cut of a segment over several hops: the smallest MAC SDU of the
  path (4.5).
- The Delay field without the MAC's wait for the occurrence (also at a
  router: the time from arrival to the MAC).
- The DLC Timers configuration Control IE (5.3.3.2): not sent, a
  received one not taken (-ENOTSUP); the timers are our configuration.
- The data service's options (`routing.hop_count`, `routing.delay`,
  `dlc.tx_discard_ms`, `cvg.rx_discard_ms`) are defaults in the code;
  they join the network configuration with 2.4 (C2).
- An FT without any feedback from a child keeps its DL TB until the
  child's next uplink (MAC, `doc/stack/mac.md`).
- CVG ARQ (service type 4) for "exactly once" end to end (the old QoS 1);
  CVG security (6.2.13) is not planned (OSCORE end to end for CoJP, MAC
  security per hop).
- CVG SDUs of 1 500 octets (TS 103 874-2 9.2.6): the build default is
  256 (`ONRP_NET_SDU_MAX`), RAM per buffer.
- The rest of the access profile TS 103 874-2 — its MAC and
  Configuration Data Distribution (-5 Annex C) — are optional modules,
  not built (P1 and "Profiles" in `doc/architecture.md`).
- Endpoint numbers from the Free use range: ask ETSI for a company block
  before a public release.
- `M` frames carry no RSSI / hop count yet: the cloud's
  `GatewayDeviceFrame.mesh_rssi_dbm` / `hop_count` stay empty.
- Pseudo EUI-64 prefix 02:4f:4e:52: the lab tool (5.1) must not hand
  out node EUI-64s with it.

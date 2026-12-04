# 01 Gateway — details

Goal: a demo gateway, the **nRF9151 DK** (DECT NR+ radio, FT / sink)
plus the **Olimex ESP32-PoE-ISO** (host), and a **single-operator
cloud** running the CoJP join server.
**Thingy:91 X** nodes join through CoJP and send sensor data end to
end: Thingy → (router →) DECT NR+ → DK → UART → ESP32 → MQTT → cloud,
over one and two hops (multi-hop decided 2026-11-28).
Progress: [status.md](status.md).

Reused and adapted:
- the gateway host firmware (`firmware/gateway/host`);
- the host ↔ radio framing (SLIP; the TinyFrame wrapper went in 4.3a);
- the cloud (`cloud/`) with the JRC;
- the leaf side of CoJP (discovery / identity);
- the message envelopes (`proto/*_001`).

What is new: the DK as radio, the MAC, the Thingy app, and the OpenNR+
parameters in the Join Response.

Not in this plan: the enclosure, installations without a gateway (sink
election), LTE,
the custom gateway board, EDHOC instead of PSK, HSM, cloud hosting.

## 1 Hardware

### 1.1 Wiring and power

The link is a UART with RTS/CTS plus the nRF reset line, with common
GND.
- **Pins:** chosen in `hardware/gateway/README.md`. DK: uart1 is
  remapped to the free Arduino pins D2/D3/D6/D7. Olimex: pins that
  Olimex marks as free, away from the EMAC.
- **Levels:** set the DK's VDD_GPIO to 3.3 V in Board Configurator and
  measure it.

Power: the Olimex PoE converter delivers only **2 W (5 V / 400 mA)**.
Measure both boards with the Joulescope, then put the DK either on
that rail, on its own supply, or on a PoE splitter that feeds both.

Done when: the pin table and the power path are in
`hardware/gateway/README.md` and the cable is made.

## 2 Host: the gateway host on the Olimex

### 2.1 Port

Bring the gateway host (`firmware/gateway/host`, ESP-IDF 6.0, tybus)
up on the Olimex and change it:
- target `esp32` instead of `esp32-s3`;
- the EMAC with the Olimex PHY instead of W5500 in `net`;
- drop `tca9555`, `lte_power` and the product relays
  (assignment, flow, participant, team, project state);
- check memory: our board is a WROOM-32D, with 4 MB flash and no PSRAM
  (the ESP32-S3 the host was written for had 16 MB / 2 MB PSRAM).
  Wi-Fi and BLE stay off until the RAM budget is known.

Done when: the host boots on PoE and is on Ethernet.

### 2.2 Radio link

`slip_bridge`, `efr_ctrl` and `mesh_relay` were written for an EFR32
radio. Keep the framing (SLIP / TinyFrame) and adapt the payloads to
OpenNR+:
- source / destination ID, CVG endpoint;
- joined / lost events;
- reset and version of the radio;
- the network keys from the cloud passed down to the radio, as the
  fleet identity is today.

`cojp_relay` stays as it is: CoJP frames go to and from
`tb/<gw>/dev/<id>/cojp` / `cojp_cmd` as opaque OSCORE bytes. Write the
deltas into `doc/gateway/host-link.md`.

Done when: the host exchanges hello / version with the DK and resets
it when it hangs.

### 2.3 Cloud connection

Enrolment as host and cloud implement it: the gateway's EC P-256 key,
a client certificate from the cloud's dev CA, mTLS to Mosquitto with
per-gateway ACL, and the topic layout `tb/<gw>/…`, so host and cloud
code stay unchanged.

Done when: the gateway enrols, connects and shows online with its
status in the cloud.

### 2.4 Network configuration

Rule C2 (`doc/architecture.md`): all MAC / mesh timings and options
live in a versioned network configuration held by the cloud; the keys
and defaults are listed in `doc/stack/mac.md` (Configuration). Path:
cloud → retained MQTT message per gateway → host (stored in NVS) → radio
over a new link frame (spec in `doc/gateway/host-link.md`) → applied at
runtime; the radio's FT side derives beacon, RACH and allocation
parameters from it. Other nodes get it by unicast (C1): in the Join
Response (3.2) and, on a change, in a management message.

Done when: changing the cluster beacon period in the cloud changes the
period on air without a reboot.

### 2.5 Join server on the gateway host

Decided 2026-12-01 (`doc/architecture.md`, J2, J3, K1): the join server
moves from the cloud to the gateway host and works without internet.
- **Protocol:** EDHOC responder (RFC 9528, static Diffie-Hellman keys),
  OSCORE (RFC 8613 / RFC 9668), CoJP Join Request / Response (RFC 9031)
  with the OpenNR+ parameters of 3.2 (`doc/cloud/cojp.md`); in C on
  mbedTLS (P-256 or X25519, HKDF-SHA-256, AES-CCM-16-64-128). The same
  code as the node's where it can be (a shared C library, crypto behind
  a port).
- **Node registry on the gateway:** EUI-64, public key (kept at the
  first join), Long RD ID, state, in NVS; synced with the cloud when
  there is one. Long RD IDs from the gateway's block (3.4).
- **Admission (J2):** Local, Remote (the gateway asks the cloud and
  waits; the node retries every 30 s), Known.
- **Log (J3, `doc/security.md` (l)):** admissions, refusals, unknown
  attempts, removals, rekeys in a ring buffer in flash, to the cloud's
  audit when online.
- **RAM:** the classic ESP32 has no PSRAM; measure with `make host-size`.

Done when: a node joins through the gateway with the cloud unreachable
(Local), and with the operator's approval (Remote).

Steps (2026-12-01):
- **2.5a** The protocol for both sides in `firmware/join`, tested on the
  PC: EDHOC over CoAP, message_3 with the first Join Request (RFC 9668),
  the CoJP codec, the join server's and the pledge's cores
  (`doc/join/protocol.md`). Done.
- **2.5b** The join server on the host: the network's join key, the node
  registry and Long RD IDs in NVS, Local admission by `join open`, the
  join log, the dev shell; the `join.*` timers in the configuration (C2)
  (`doc/gateway/join-server.md`). Bench: a Thingy joins by `join open`
  and its button without the cloud.
- **2.5c** Remote and Known: an unknown node waits as pending while the
  host asks the cloud; the operator approves in the UI; Known nodes'
  keys come from the cloud. Together with 3.4.

### 2.6 Standalone gateway

A gateway that is not enrolled at a cloud creates its network: Network
ID (TS 103 636-4 4.2.3.1), MAC keys, the network's join key pair, all
Long RD IDs its own. Local only (J2). Wiping the gateway (`doc/security.md`
(m)) removes the network. Admin without a cloud through a Bluetooth app
comes later, on a gateway with the RAM for Bluetooth (ESP32-POE2 or the
custom board; the ESP32-PoE-ISO keeps Bluetooth off). Taking a
standalone network into a cloud later: the cloud gives new keys and the
network rekeys (5.5).

Done when: a gateway without a cloud runs its own network and a node
joins it by the buttons.

### 2.7 Adding a gateway to a cloud

Decided 2026-12-01 (G1). The gateway generates its key pair; the
enrolment protocol stays.
- **Pairing code:** "Add gateway" in the UI makes a one-time code
  (15 min) with the cloud's address; the gateway takes it through a
  setup page in the LAN that opens for a few minutes after its button
  is pressed (the Bluetooth app on later hardware, 2.6).
- **Same LAN:** the gateway looks for a cloud by mDNS / DNS-SD and
  enrols as pending; the UI lists it with its fingerprint, the operator
  approves.
- **Known:** the gateway's public key registered beforehand (factory
  CLI), the address built in; the user scans the label in the UI.
- The claim token and its sticker go; the setup page is closed except
  in the button window (`doc/security.md`).

Done when: a gateway joins a self-hosted cloud by a pairing code, and
in a second run by approval in the LAN, without a factory registration.

## 3 Cloud: single-operator cloud

### 3.1 Strip

`cloud/` is a plain directory, no submodule: NestJS + Fastify +
Drizzle, the React frontend, the shared Zod package
(`@opennrplus/shared`), `infra/` with Postgres, Mosquitto and the CA.

Remove:
- tenants: the `tenantId` parameters, and `TenantGuard` replaced by a
  single operator session;
- the master view (`MasterService`, `MasterAuthGuard`);
- the product modules: projects, flows, screens, states,
  participants, results, reports, counters, event / action
  definitions, schedule, destinations, integrations, releases,
  locations;
- OTA with MinIO (later plan);
- the HSM (dev keys only).

Keep: auth (one operator), gateways + gateway-registry, lab-registry,
ingress, jrc, devices, health.

Fresh migration baseline. Apache-2.0 like the rest; the layout table
in `README.md` gets `cloud/`.

Done when: `docker compose up` plus `pnpm dev` run, and the operator
logs in.

### 3.2 JRC for OpenNR+

(The join server moves to the gateway, 2.5 / 3.4, decided 2026-12-01;
the Join Response layout below stays.)

The `jrc` module as it is: RFC 9031 CoJP over OSCORE, PSK_JRC per
device from the registry, pending claim, operator approves, Join
Response.

Without tenants, the cross-tenant check and the per-tenant fleet go;
there is one network. The Join Response (CBOR) carries OpenNR+
parameters instead of the interim `_001` fields k1 / k2 / short_addr /
slotframe / pan_id:
- the MAC security keys (-4 5.9, mode 1);
- the **Long RD ID**, allocated by the JRC and unique in the network;
- the network ID;
- configuration per C1 (report interval and the like);
- `issued_at`.

The gateway gets the same network keys at enrolment (2.2).
Documented in `doc/cloud/cojp.md`: the CoJP / OSCORE flow and the
Join Response layout.

Done when: the JRC unit tests pass with an OpenNR+ Join Response.

### 3.3 Operator UI

The frontend reduced to:
- login;
- gateways (online / offline);
- pending joins (approve / reject);
- devices (status, last seen, RSSI);
- sensor values per device (table plus a simple chart);
- the LED command.

Done when: the whole join and data flow can be run from the UI.

### 3.4 Cloud as policy and registry

With the join server on the gateway (2.5, J3) the cloud keeps:
- the network: Network ID, MAC keys and the network's join key pair, to
  its gateways in the retained `NetworkConfig` (2.4), and a block of
  Long RD IDs per gateway;
- the node registry: public keys (Known nodes registered beforehand,
  the others learnt from the gateways), states, approvals for Remote;
  to the gateways with the roster;
- the audit of every gateway's join log;
- the commands: open joining at a gateway or everywhere (J2), remove a
  node (rekey, 5.5).

The PSK columns and the cloud's own OSCORE / CoJP code (3.2) go; the
Join Response layout of `doc/cloud/cojp.md` stays.

Done when: a node approved in the UI joins through the gateway's join
server, and the registry and audit show it.

Steps (2026-12-01):
- **3.4a** The cloud's own JRC goes: its OSCORE / CoJP code, the
  management requests, the PSK columns, the host's CoJP relay to the
  cloud. The node registry is keyed by EUI-64 (the serial is optional: a
  node joined Local has none); the approvals (pending joins) and the
  roster to the gateways move to a registry module of their own.
  `doc/cloud/cojp.md` keeps the Join Response layout and points to
  `doc/join/protocol.md`.
- **3.4b** The gateway reports what its join server decided: each node
  it admitted, joined again or removed (EUI-64, public key, Long RD ID,
  hardware model, how: Local / Remote / Known) and its whole registry
  after each connect; each join log entry. The cloud takes the public
  key it learnt, makes the device (so its data is no longer shed) and
  writes the decisions to the audit. Bench: a Thingy joined Local shows
  up in the UI with its key fingerprint, and its reports arrive.
- **3.4c** The network from the cloud: the NetworkConfig carries the
  network's join key pair (J3: every gateway of the network has the same,
  so a node's pinned key holds at all of them) and this gateway's block
  of Long RD IDs; the host uses them and keeps its own only without a
  cloud (2.6). Bench: after `join forget` the Thingy joins with the
  cloud's key; a second gateway's block does not overlap.
- **3.4d** Remote and Known (2.5c), in two steps (2026-12-01):
- **3.4d1** Known, and the operator's decisions at the gateway: the
  roster lists, besides the joined nodes, the ones the cloud decided on
  — Known (registered by the lab tool, not joined since), approved
  (3.4d2), blocked — Known and approved with their key's fingerprint
  (16 octets; the key the node proves in EDHOC must match it). The host
  keeps them apart from the joined ones the radio's fleet gets (at most
  64, in NVS). Admission: blocked refused; Known admitted whenever
  joining is open (how: Known; a Local window stays open for its node);
  approved admitted (Remote). A node the cloud released or blocked
  leaves the gateway's registry (listed as joined before, not any more),
  logged and reported. The cloud sends the roster after a lab
  registration, an approval and a block too. Bench: a Thingy registered
  by the lab tool joins while joining is open, reported as Known, the
  Local window still open after it; released in the UI it leaves the
  gateway's registry; blocked, it is refused.
- **3.4d2** Remote: the operator opens joining at a gateway or at every
  gateway from the UI (a JoinCommand on `tb/<gw>/join/cmd`: for a time,
  until closed, or closed; apart from the gateway's Local window),
  audited. An unknown node gets `pending` (`join.retry_after_s`) and the
  host reports it with its key (JoinNode pending), once per join; the
  cloud lists it under Pending joins with its fingerprint. Approved, the
  roster tells the gateway and the node's next Join Request is admitted
  (Remote), also after the window closed (the approval is the
  decision). The join log tells a Local window from a Remote one; the
  gateway's page shows whether joining is open. Bench: an unknown
  Thingy waits as pending until approved in the UI, then joins.
- **3.4e** Large downlinks: the host takes an MQTT message only in
  esp-mqtt's 1 KB buffer, so the roster holds about 60 joined nodes
  today and a large NetworkConfig would not arrive; the host reassembles
  a message up to a cap (`mqtt.c` split with it, 772 lines).

## 4 Radio: gateway firmware on the DK

### 4.1 Radio app

`firmware/gateway/radio`: Zephyr app for `nrf9151dk/nrf9151/ns`,
built from the node app as a template, with the stack, tybus and
the radio side of the link from 2.2. Makefile like the node's. The
check of the DK as FT moved to 4.2 (the MAC tests cover it).

Done when: the radio app runs on the DK and talks to the host.
Result (2026-11-28): link 1000/1000 echoes at 200 B, ~560 kbit/s per
direction, no CRC errors after moving the host's TX away from its RX
in the UEXT cable; supervision resets the radio after 3 missed
heartbeats.

### 4.2 Single-hop MAC

In `firmware/stack`, used by gateway and node:
- the PHY port with an `nrf91` and a `sim` backend, and a
  discrete-event simulator: every MAC step runs there first, on
  boards second (`doc/architecture.md`, Layers; steps in
  `doc/stack/mac.md`);
- channel scan (-4 5.1);
- network and cluster beacon with Random Access Resource and Route
  Info IE (6.4.2.2, 6.4.2.3);
- association over random access with LBT (5.3, 5.8), parent choice
  by A1;
- Resource Allocation only in the Association Response (R1), placed by
  hash of the Long RD ID;
- unicast data with HARQ (5.5) and the correction in the ACK (T2,
  logic from `pingpong_pt.c` / `pingpong_anchor.c`);
- a child table with loss detection and re-association.
- MAC security mode 1 from the start (S1), with pre-shared keys until
  CoJP delivers them (4.3b); design and parameters: `doc/stack/mac.md`.

Done when: two Thingys associate, send for 24 h, stay in sync without
beacons, and re-join after a power cycle.

### 4.3a DLC / CVG data path

Application data node → radio → host → MQTT → cloud and back through the
standard layers (W1 in `doc/architecture.md`; as built:
`doc/stack/dlc.md`):
- DLC (-5 5): service type 1 with segmentation and reassembly per link,
  the routing header to the backend address (5.2.8.2) and from it to a
  node by Long RD ID (5.2.8.3); the form 4.5 forwards.
- CVG (-5 6): endpoint multiplexing (6.2.4.2) — application, CoJP, CoJP
  management, CoJP relay — sequence numbers and duplicate removal on the
  application endpoint; the nanopb Envelope directly as payload, no
  TinyFrame / `mesh_frame`.
- Host link `M` / `D` with the CVG endpoint; nodes not in the fleet table
  under a pseudo EUI-64 (`doc/gateway/host-link.md`); the cloud sheds
  frames of unjoined nodes and notes them once a minute.
- Node: `mac send`, `mac send-len`, `mac report` (OnrpStatusReport);
  radio: `mac send` / `send-len` to a Long RD ID or EUI-64; counters in
  `mac status`.

Done when: `mac report` on a Thingy shows up in the cloud backend log
with the gateway and the node's EUI-64, a 100-octet message goes up and
down in segments, and a downlink from the radio shell and from MQTT
reaches the Thingy (Bench test 4.3a).

### 4.3c The access profile's data plane

Decided 2026-11-29, built after 4.3a and before 4.3b (CoJP needs the
segmentation). The DLC and CVG become the ones TS 103 874-2 (clauses 8
and 9) and the conformance tests TS 104 047-2 use; the MAC stays the
OpenNR+ profile's (`doc/architecture.md`, "Profiles").
- **DLC service type 2** (-5 5.2.3, 5.2.6, 5.2.7): one complete SDU per
  PDU, sent again when the MAC reports a failed HARQ, given up at the
  SDU lifetime (configuration, C2). The per-link segmentation of 4.3a
  (service type 1) goes.
- **Routing header** with the Delay and the Hop-count fields (-5 5.3.4).
- **CVG service type 2** (-5 6.2.2.3, 6.2.7, 6.2.8): Data EP IE,
  segmentation and reassembly end to end, so a router forwards a
  segment without reassembling it (4.5). The largest SDU is build
  configuration (245 octets today; the profile asks for 1 500).
- **Cost:** 19 octets in front of the payload of every PDU and 2 more
  on a segment, instead of 13 and then 4. At MCS2 with 2 subslots: 26
  octets up and 19 down per segment, 100 octets in 4 PDUs up and 6 down.
- **MCS2** becomes the default (`radio.mcs`, C2) until 4.6 measures it.
- Rule W1 in `doc/architecture.md` and `doc/stack/dlc.md` are rewritten
  with it.

Done when: the DLC retransmission, routing, duplicate removal and CVG
segmentation cases of TS 104 047-2 pass in the simulator, and the bench
test of 4.3a passes again with the new formats.

### 4.3b Join path, keys from CoJP

- **Join path:** a PT without keys may associate without MAC security.
  The FT accepts its data only on the CoJP endpoint, like the
  unsecured join traffic in 6TiSCH (RFC 9031). Until it has a Long RD ID from the JRC, it uses
  a temporary one derived from its device ID; host and cloud name it by
  its pseudo EUI-64 until then (4.3a).
- **Join as a mains node:** a pledge associates with the mains
  allocation (an occurrence every second), so a Join Response of 60–100
  octets (4–6 DL PDUs) arrives in about 9–11 s instead of 40–60 s over
  the battery's listen occurrences (decided 2026-11-29; measured in the
  simulator 2026-11-30: 80 octets in 8.9 s — not "well under a second"
  as first written: the mains class repeats every 100 frames, and a DL
  PDU takes two occurrences).
- **Limits (J1):** `join.max_pledges` at a time, `join.pledge_time_s`
  each; a plain PDU never touches a secured child.
- **After the join:** the PT re-associates with its Long RD ID and MAC
  security mode 1 (-4 5.9), with the keys from the Join Response and
  per-link counters (S1), and from then on as the device class it is
  (battery for the Thingy).

Done when: an unjoined Thingy gets only the CoJP endpoint through, and
after the join every PDU is encrypted.

### 4.4 Downlink routing (D1)

Decide how a message from the gateway finds its way down the tree,
before 4.5 implements forwarding: Selective Source Routing (the
gateway writes the path into the message, -5 5.2.8.3 / 5.2.9 with the
Route Register IE) or routes kept per router. Record the decision in
`doc/architecture.md` (D1).

Done when: D1 is decided and recorded.

Decided 2026-12-02 (the user; options and pros / cons discussed in the
chat, recommended by Claude): **Selective Source Routing, RPL-lite
style** (D1 in `doc/architecture.md`). Every node registers its parent
with the gateway (Route Register), the gateway writes the path into each
downlink to one node (Next Hop Address IEs); unknown destination or a
Route Error: flooding down the tree (type 011). Not taken: routers
remembering the way from the uplinks (Cached Downlink Routing — a
router that moved leaves every node below it unreachable until each
sends again, nodes that only receive are never learned), flooding every
downlink (airtime grows with the routers). Groups and broadcast stay
with M1.

### 4.7 Airtime rules and device classes

Decided 2026-11-30 (`doc/architecture.md`, "Profiles", Airtime rules):
how a node gets its airtime is configuration, as with the rules of
Contiki-NG's Orchestra. Built before 4.5, which adds the parent link as
one more rule. Today: three classes in the code (battery, mains, router
parent), one allocation of 2 subslots each (`alloc.*`).
- **Rule interface:** an airtime rule is one unit (a file) that puts
  its entries into the node's timetable and handles their events; the
  timetable settles conflicts by priority. Beacons, random access for
  the association and dedicated slots move under it unchanged.
- **Device classes in the network configuration (C2):** a class is a
  named list of rules with their parameters; a node gets its class in
  the Join Response (a pledge uses the join class, 4.3b). "battery",
  "mains" and "router" become defaults of the configuration and behave
  as before, bit for bit on the air.
- **Dedicated slots:** length of the UL and DL part (2–8 subslots),
  repetition and "listen every n-th" per class (the length is what 4.6
  measures and makes a key).
- **Random access for data** (-4 5.3): uplink into the FT's windows;
  downlink into windows the PT announces in its Association Request
  (-4 6.4.3.4). A class may use it alone (no dedicated slots) or beside
  them.
- **Always listening:** a mains node keeps its receiver on between its
  other entries, so a downlink does not wait.
- Without regular uplinks a class cannot keep its clock through the ACK
  (T2): it follows the beacons before it sends. The class says which.

Done when: the default classes pass the tests and the bench test
unchanged, and a class written only in the configuration — a mains node
on random access that always listens — works in the simulator and on the
boards without a new firmware.

**Block 2026-12-02 (with the part length of 4.6; the user: "yes go").**
Reworked twice the same day. A first build had a fixed table of four
classes — the user: "that is hard-coded, for an open stack very bad". A
second had AirtimePolicies with built-in `battery`, `router_parent`,
`listening`, `random_access` and the same selection on gateway and node
— the user: "Battery is not something DECT NR+ has", and "the nodes
define the policies?". Decided by the user 2026-12-02: **the network
decides, the node follows; the gateway is the network app; routers get
the policies from the gateway.**
- **A link in the standard's terms** (`struct onrp_airtime_link`):
  Repetition and Length of the Resource Allocation (6.4.3.3; Repetition
  0: none, random access only), plus what the standard leaves open:
  listen in every n-th allocation, receiver always on.
- **A policy is one struct** (`struct onrp_airtime_policy`): name, label
  for the UI, its link, which fields are `tunable`. The stack derives the
  keys `airtime.<name>.<field>` (C2), their ranges and hashes. The stack
  has only `default` (repetition 100, length 2); every other name is the
  app's.
- **The selection is code at the FT** (`onrp_airtime_selector_set()`):
  from the node's facts — Power Const and FT Mode of its Association
  Request, its Long RD ID, joining — to a policy; NULL: `default`.
- **The FT tells the node**: Resource Allocation IE and the OpenNR+
  airtime IE (escape, sub-type 3: length, listen every, always listen)
  in the Association Response. The node has no policy code; the
  Join Response carries no airtime keys.
- **The gateway's policies** (`gw_airtime.c`, P): `battery` (Power
  Const: 250 frames, listen every 4th), `router` (FT Mode: 10 frames),
  `listening` (a Thingy:91 X without Power Const, by the fleet table:
  no allocation, always listening), else `default`.
- **To the cloud**: the radio's `!A` (link version 5), the host's
  `GatewayStatus.airtime` (first status after connecting, after a new
  report), the Network page lists each policy with its gateways and
  tunable fields (`GET /api/network/airtime`); the hand-kept list in the
  cloud is gone.
- **Routers** (the user: "routers should receive the policies from the
  gateway"; how: proposed by Claude, built with the mesh routing): a
  router admits a new child with `default`, reports its facts upward, the
  gateway decides, the router changes the link by Reconfiguration.
- **Node:** `mac power battery|mains|default` sets its Power Const.
- **Part length (from 4.6), random access for data, always listening**:
  the mechanisms of the first round (below), unchanged.

Third round built 2026-12-02: the stack (`airtime.h`,
`cfg_airtime.c` with `default`, `core/airtime.c`, the airtime IE in
`ie_control.c`; the device kind enum gone, child info and status show
Power Const / FT Mode, the policy and the link; simulator and codec:
213 tests — the older ones with the tests' own network app
(`airtime_app.c`: Power Const → every 250 frames, FT Mode → 10), part 5
by `airtime.default.length`, a listening and a random-access-only
policy known to the node only from the FT's IE, an app's `sensor`
with its Repetition from the configuration, an unregistered policy →
`default`, the IE's octets), radio (`gw_airtime.c`, `!A`), host (`!A`
into the status by nanopb callbacks, the Join Response as before 4.7),
join library unchanged (40 tests), node (its policy code and the
membership record v3 gone), cloud (proto, the `airtime_policies` column,
migration 0011, the card from the reports; 105 tests).

Bench of the third round 2026-12-02 (radio, host, both Thingys flashed):
- The radio's `!A` reached the cloud with the host's first status (172
  B): `default`, `battery`, `router`, `listening` with their tunable
  fields; `airtime.listening.length` 5 set from the API, the radio took
  it at once (`!C` v26).
- The battery Thingy (0x0107): "power constrained, policy battery", the
  allocation of before (UL subslot 24, DL 28, every 250 frames, listen
  every 4), T2.
- The second Thingy (0x0108) had lost its membership: its first-round
  record (with the classes) does not read (P: no migration of a record
  that never left the bench). Back in with `join start` while joining was
  open from the cloud — its first pledge request refused ("non-secured
  not accepted": the gateway still held it as a secured child under the
  temporary ID, nobody downgrades one), in after that child timed out.
  As a member: "no power constraints, policy listening, random access
  only, always listening: no allocation" on both sides — the gateway by
  the fleet table's hardware model, the node from the airtime IE only.
- In 4 min: 27 TBs by random access, 27 answered, none again; 28 RA
  sends, no missing answer; the reports every 60 s; three LED downlinks
  delivered and acknowledged 149–205 ms after the radio queued them (the
  acknowledgement by random access at the next door included).
- The uplink by random access stays at half the door (2 subslots, MAC
  SDU 47 octets); the length 5 is the downlink's. The radio refused 3
  listening windows (as in the first round: open point).

First round (fixed classes, replaced the same day): built 2026-12-02 —
the stack (`classes.c`, `fmap.c` /
`alloc.c` by part length, `ft_ra.c`, `pt_ra_data.c`, `pt_lis.c`,
`cfg_classes.c`; simulator: 210 tests, 3 new — part 5 with 150 octets in
one PDU each way, random access + always listening with the DL 2 ms
after it was queued and acknowledged, the keep-alive holding the link
40 s; random access without listening, DL only in the answer; every
other test unchanged), the join library (cfg key 2, 91 octets, 40
tests), node (`mac power`, the classes stored with the membership),
radio and host (64 MAC keys, the classes in the Join Response), cloud
(the keys, the "Device classes" card; 104 tests). Found on the way:
`make help` of the node ran `make monitor` (backticks in an echo) —
fixed.

Bench of the first round 2026-12-02 — its mechanisms are the second
round's (radio, host, both Thingys flashed; the second one new
on the bench, J-Link 823001637, its modem already on the DECT NR+
firmware):
- Default classes: the first Thingy (battery) associated as "battery,
  class 0" with the allocation of before (UL subslot 24, DL 28, 2 each,
  every 250 frames, listen every 4); its reports every 60 s, nothing
  sent again.
- Class 3 in the "Device classes" card (the API it uses): no slots,
  random access, always listening, part 5; `class.mains` 3. The radio
  took it from `!C` (v25, 5 keys, applied).
- The second Thingy, `mac power mains`, joined by Remote approval (as a
  pledge in the join class: "mains, class 1"), 0x0108; its Join Response
  carried the classes and it associated as "mains, class 3: no
  allocation"; its link HPC set up and its first report delivered by
  random access 0.1 s later.
- Three LED downlinks: delivered — acknowledged by random access — 42,
  170 and 214 ms after the radio queued them; the time to the Thingy the
  same for all three (its clock against the radio's within 1 ms), so
  under 42 ms.
- 3.5 min: 27 TBs by random access, 27 answered, none missing, 0 MIC
  errors at both ends; 16 keep-alives; the cloud has the readings of
  both. Open: the radio refused 2 of the Thingy's listening windows
  (`windows refused 2`), a downlink then waits for the 3-door
  retransmission.

### 4.5 Multi-hop

Builds on 4.2 and 4.3a / 4.3b. **The design is `doc/stack/mesh.md`**,
decided point by point with the user on 2026-12-03 ("it's not only
about PT/FT, its also about forming the mesh and healing it"; how fast
and how large "should be configurable, different use cases have
different requirements"); its rules are binding in
`doc/architecture.md`: E1 (routers are appointed by their parent, not
every node routes), L1 (no loops), H1 (a lost parent), F1 (a cell
changes its channel without a break), Q1 (QoS 0 / 1), A1 (cost; the
stack knows no power source), J2 (joining open in a gateway's whole
tree), D1 (downlink). Order of work, decided by the user: the design,
then the simulator, then boards.

What was read for it, after the user asked for it: Contiki-NG's
RPL-lite, the earlier product's firmware (parent choice, transmit
power, QoS and the events' outbox), ETSI's evaluation report, a 2026
study of DECT NR+ topology construction, Thread, and the patents on
electing routers (`doc/stack/mesh.md`, section 1).

The mechanics, unchanged from before the design:
- **Router:** one device is a PT towards its parent and an FT for its
  own children: own channel by scan, own beacons with Route Info IE,
  own RACH and allocations. One timetable for both sides; the parent
  appointment wins (`doc/stack/mac.md`, Mesh).
- **Own clock per cell:** a router's frames run at its parent's rate
  with a start it chose; its children follow only the router (T2). A
  parent change does not move the router's frames.
- **Forwarding:** up towards the sink hop by hop (-5 5.2.8.2), down by
  source routing (D1, -5 5.2.8.3) with flooding as the fallback.
- **Router hardware:** the second Thingy:91 X (its own J-Link
  823001637), on USB power (the user 2026-12-03: "use one of the
  thingy as router").

Steps, proposed by Claude 2026-12-03 — four cycles (a+b, c+d, e+f, g);
a to f are proven in the simulator, one scenario per case of
`doc/stack/mesh.md` section 15, each with numbers; g is the boards.

- **4.5a Router mechanics and uplink over hops.** The simulator from 16
  to 64 nodes, with the tools the scenarios need (switch a node off and
  on, block or weaken a link, read who is whose parent, time without
  data per node, messages lost). A node as FT and PT on one radio; its
  cost in its beacon; forwarding up; the gateway takes a router's
  branch. Roles set by hand. Done when: a line of 5 and a grid of 30
  with hand-set routers report over up to 4 hops.
  **Done 2026-12-03** (simulator; rule T3, `doc/stack/mac.md` "Mesh"):
  the radio multiplexer, the router's cell planned around its PT's
  slot on a smooth clock (the parent keeps a router's slot out of its
  beacon frames, from Time to next), FT Mode in the Association
  Request, forwarding up (`net_fwd.c`), the sink taking a router's
  subtree. Line of 5: 24 / 24 reports per node in 2 min at 1–4 hops;
  the same at ±15 ppm, 60 / 60 in 10 min. Grid of 30 (5 routers, 3
  deep, ±10 ppm): 30 / 30 per node in 5 min, leaves at 1–4 hops (4, 8,
  8, 4), the longest gap the report interval. Every test checks rule
  T3: no overlap, nothing late, no window refused, every plan fit.
  Found and fixed on the way, not routers' alone: the simulator checked
  the radio's gap in world time (a drifting node's DL windows were
  refused); the PT took a window the radio refused as a missed answer
  or a search pass (it dropped its parent, then searched in a loop at
  one instant); the last-minute scan, its frame taken, moved to the
  frame right before the beacon and the radio refused the beacon.
  Moved to 4.5c: switching a node off and on in the scenarios (the
  links can be blocked or weakened, `onrp_sim_link_loss_set()`).
- **4.5b Who routes, and cost (E1, A1).** A link's measured cost, the
  own cost, the choice by the node's own cost through each FT,
  `mesh.router_max_cost`; the appointment by the parent (the edge
  first, `mesh.routers_per_parent`, checked with
  `assoc.max_children`), a node without a parent asking a member, an
  unused router giving way; a router's ordinary slot until it has
  children. Done when: "30 in one room", "30 over a hall" and "a node
  out of every router's range" give their numbers, and no node that a
  spare could serve stays alone.
  **Done (simulator, 2026-12-03):** the measured cost and the
  choice by it; the mesh keys (`mesh.routers_per_parent`,
  `mesh.router_max_cost`, `mesh.cost`, `mesh.router_idle_s`; the first
  never above `assoc.max_children`, checked at validation and build);
  the appointment and its re-association; idle routers giving the role
  back (the user's choice b); a router's channel off the channels near
  it. "30 in one room", 2 / 3 / 4 per parent: every router gives the
  role back, all 29 stay with the gateway. "30 over a hall": 2 routers
  remain, both serving, every node with a parent, 3 levels, 348 / 348
  reports in 2 min. Every test checks rule T3 (no overlap, nothing late,
  no window refused). "Route for me" without a name (the user's "1a"):
  a node out of every router's range, a member near it that may route
  — it joins that member's new cell 44.5 s after its start (11 asks,
  its reports over 2 hops); without such a member it asks on and
  nothing else changes; a pledge's ask makes a router only while
  joining is open, one per asker. Moved to 4.5c: a router's ordinary
  slot until it has children (a new slot needs the plan made again).
  To 4.5d: a pledge's join through the router made for it. To 4.5g:
  the gateway's application gives nodes that may route an
  always-listening policy (the simulator's app has it: "spare").
  Dropped: routers reporting their child count — at its limit a parent
  waits until an idle router gives the role back (section 17 of the
  design).
- **4.5c Healing (L1, H1, T3 a–c).** In two cycles (the user
  2026-12-04):
  - **4.5c-1 Losing and finding a parent.** "No route" at once; the
    four loop rules; the hold (`mesh.orphan_hold_s`) with "memory full"
    (RD Status IE) and the release after it; two backups from the last
    search; pauses that double when nothing is found
    (`mesh.search_pause_max_s`). A router keeps its cell through it
    (T3 a–c): its PT claims the frames its cell does not use for
    search, beacons and random access; with a new parent the cell keeps
    its frames at an offset to the parent's; children whose slots meet
    the new ones are moved (Resource Allocation IE). Done when: a
    router dying (another in range, none in range) and the gateway
    restarting (10 s, 60 s, on another channel) give their numbers —
    time without data per node, what was lost, who searched; every run
    without an overlap; no loop survives.
  - **4.5c-2 A better parent.** The look around
    (`mesh.scan_interval_s`, in claimed frames), when to move
    (`mesh.move_gain`, `mesh.move_after_s`), the move keeping the cell.
    Done when: a stale cost forced by hand and two equal parents under
    a noisy signal give their numbers. First, from 4.5c-1's numbers (the
    user 2026-12-04, "ok"): the lost parent's channel right after the
    backups' in every pass, taken at once — a gateway restart of 10 s:
    its router back after 25 s instead of 46; of 60 s: 62 s instead
    of 84.
    **Done (simulator, 2026-12-04):** a router keeps receiving its
    parent's beacons (CB_M 0, the user: "yes") — "no route" two routers
    down 1.4 s behind the first, without traffic; only routers look
    around (the user: "yes"); a better parent (16 against 18) taken
    after 950 s, once, nothing lost; two equal parents under fading ±6 dB
    never traded in 30 min. The stale cost became "its own uplink back":
    a loop cannot come from looking around (a node below shows the
    router's cost plus 8 a hop, its link counts 16) — handed in, the
    router left its parent and was back after 2 s. Found and planned out
    on the way (`doc/stack/mac.md` "Mesh"): the room for the parent's
    beacon window, a child's HARQ answer at its block's DL part, claims
    across frame edges, a re-plan's last-minute scan, a move's queued
    SDUs kept (`doc/stack/dlc.md`).
  **4.5c-1 done (simulator, 2026-12-04):** "no route", the loop
  rules, the hold and its release, "memory full", backups, pauses;
  rule N1 (the user: "draw, don't align") — a router's beacon frame,
  frame offset and door drawn from its ID, the search's channel, ask and
  pauses at random; a new router's 2 s scan per channel (a hall's far
  end had been cut off by cousins on one channel); a failing slot moved
  (-4 5.4.3, simulator: an interferer on one uplink, moved after two
  periods, link held). The router's search, beacons and random access
  in time its cell leaves, claimed at the subslot level (whole frames
  would hide about a quarter of the parents for good — their beacons
  lock onto the cell's door and its router children's slots); its cell
  kept through a new parent, children in the way moved. Scenarios
  (`doc/stack/mesh.md` section 8): a router dies with another in range
  (back after 24 s, its leaf noticed nothing, nothing lost) and with
  none (the leaf let go after 65 s); the gateway restarts after 10 s
  (the router back after 46 s, its leaf held, nothing lost), 60 s (let
  go at the hold's end, back after 84 s, the leaf joined it again) and
  on another channel (back after 24 s, held). Every run without an
  overlap, no loop. What the simulator found on the way is planned out
  (`doc/stack/mac.md` "Mesh"), the last of it: the door's window opening
  into a claim, the router's HARQ grid drifting without a parent, its
  kept uplinks flushed at re-association, a restarted cell stopped by
  the old one's let-go.
- **4.5d Downlink, joining and keys over hops (D1, J2, K2).** Route
  Register and the gateway's tree, source routes, flooding and Route
  Error; the join through routers (the CoJP relay endpoint), open and
  closed in the whole tree — also for a pledge out of range, through the
  router made on its "route for me" (4.5b); a router sealing to each
  child with the Key Index that child uses; configuration changes
  reaching routers. Done when: a downlink over 3 hops, a join two hops
  away (open: yes, closed: no), a key change and a setting change with
  routers in the tree. In three cycles (Claude, 2026-12-04):
  - **4.5d-1 Downlink over hops.** The Source Routing IE (-4 6.4.3.16):
    the gateway's in its beacons, a router's with its own ID one hop
    further (its parent's copied past the hop limit), to a leaf in its
    Association Response; the routing service told (-4 5.13.3). Route
    Register (-5 5.2.9.3) after a parent change and when the validity
    runs out; the gateway's table (node → its parent's ID) and the path
    in Next Hop Address IEs (-5 5.2.8.3, 5.3.3.3-5.3.3.6); a router
    takes the first, else floods its routers and sends a Route Error;
    unknown: flooded down the tree. Settings: the hop limit (off, N,
    the whole tree; default the whole tree) and the validity (default
    30 min). Done when: a downlink over 3 hops, after a router moved,
    after a router died (Route Error, then flooding, then the new path),
    and with the hop limit at 1 — numbers: delivery, time, airtime.
    **Done (simulator, 2026-12-04):** 3 hops by the path in 977 ms, the
    same flooded; a node gone — one Route Error, back by the path in
    979 ms; hop limit 1 — the path ends at the first router, which
    floods; after a router moved, by the new path once its registration
    is in. Airtime: the same in a line (one transmission a hop); in a
    tree flooding costs one per router child per level. Found on the
    way: a Route Error must not remove an entry that moved; whole-frame
    scans keep the radio's gap to the PT's slot in the next frame.
  - **4.5d-2 Joining through routers.** A router announces joining
    while its parent does (it hears its beacons, 4.5c-2); takes pledges
    as the gateway does (J1); relays their CoJP on 0x1C71 (RFC 9031 6,
    {pledge EUI-64, OSCORE}) and the answers back; the gateway host's
    join server serves the relay; a pledge out of range through the
    router made on its ask. Done when: a join two hops away, open yes,
    closed no; one out of range.
  - **4.5d-3 Keys and settings with routers.** A key change and a
    setting change reaching every node through routers; a router seals
    to each child with that child's Key Index. Done when: both with
    routers in the tree, no link lost.
- **4.5e A cell changes its channel without a break (F1).** Done when:
  an interferer loads a cell's channel, the cell moves, and only the
  children that missed the announcement search.
- **4.5f QoS and the events' outbox (Q1).** A CVG flow of service type
  4; QoS 0 / 1 per message in the node's, the gateway's and the
  cloud's sending; the node application's ring of events with the
  cloud's confirmation. Done when: a router dies holding QoS 1
  messages and each still arrives once; an event survives a gateway
  outage and a node restart.
- **4.5g Boards.** Thingy 2 as router, Thingy 1 kept from the gateway
  (a development-only list of FTs a node ignores, or distance); the
  new keys in the settings file, reported and shown (Network ›
  Settings); the gateway's application gives a node that may route an
  always-listening link (a policy like the simulator's "spare", 4.5b);
  routers, hops and cost in the diagnostics and on the UI's
  Mesh tab; a sleeping node's cost of healing measured into
  `doc/node/power.md`. Done when: a Thingy joins through a router,
  sends data over two hops and gets a downlink; it survives a router
  restart.

### 4.6 MCS and packet length

The user 2026-12-02: "our payload is definitely too small". At MCS2
with a 2-subslot part an uplink transport block of 57 octets carries 26–28
octets of payload: MAC 10 (header, sequence, multiplexing header, MIC),
DLC / CVG 19 (`doc/stack/dlc.md`). The levers here: a longer part per
policy (`airtime.<policy>.length`, 4 subslots: about four times the
payload per block), a longer random access window for links without an
allocation (`rach.length_slots`), a higher MCS where the link holds;
each with its power measured.

MCS1 with 2 subslots leaves 14 octets of application payload up and 7
down per PDU (4.3a, `doc/stack/dlc.md`); MCS2 was the default from 4.3c
on (decided 2026-11-29).

**Decided by the user 2026-12-03:** about 180 octets of payload in one
block as the target, and **MCS3 with parts of 4 subslots** as the
default for everything the MAC sends (`radio.mcs` 3, the stack's
`default` and the gateway's `battery`, `router`, `listening` with
length 4): a 209-octet transport block, 180 octets of payload up, 173
down. MCS3 (16-QAM 1/2) needs a few dB more than MCS2 (QPSK 3/4) for
the same loss, so less range; the bench links have 24–27 dB SNR
(diagnostics 2026-12-02). One `radio.mcs` for beacons, association and
data: a node that hears the network can carry its data. Built
2026-12-03 (proposed by Claude):
- `rach.length_slots` 4: a door of 8 subslots, so a link without an
  allocation sends 4-subslot parts by random access (half the door).
- The frame map counts the guard after the door as door (`fmap.c`): with
  the door ending on a block boundary (8–15), the FT's Association
  Response in the next block clashed with the door's RX (simulator).
  Door frames now leave blocks 0, 1 and 3 of the 4-subslot grid out
  (`doc/stack/mac.md`, "Capacity": 4 blocks a frame, 925 / 370 / 37
  usable for battery / default / router).
- A longer length is cut at the FT to the longest whose transport block
  fits 256 octets: at MCS3 that is 4 (the dev network's
  `airtime.listening.length` 5 runs as 4).
- Simulator: the MAC tests keep MCS1, 2-subslot parts and a door of 4
  (`cfg_on_carrier()`); the firmware's defaults (`cfg_firmware()`) run in
  `test_net_data.c` (180 / 173 in one PDU; 250 octets in 2 segments
  either way: mains 1.9 s up / 2.9 s down, battery 4.9 s / 17.4 s) and
  `test_airtime.c` (a listening node, 150 octets up by random access
  and down, one PDU each).
Still open here: the range per MCS measured, the power of the longer
parts on the battery Thingy, link adaptation.
- **Measure:** packet loss over distance / attenuation per MCS (1–4) and
  per length (2, 4, 8 subslots), DK and Thingy, at the same TX power.
  TS 103 636-2 Table 7.2-1 gives one reference sensitivity
  (−99.7 dBm), not one per MCS.
- **Choose:** default MCS and length per device class from it (C2);
  same airtime and TX energy per PDU at any MCS, so a higher MCS costs
  only range.
- **Adapt per link:** each link picks its MCS / length from its measured
  RSSI / SNR and HARQ results, with a margin (link adaptation), told to
  the peer by unicast (R1).
- **Packet length as configuration (C2, added 2026-12-01):** today the
  frame map fixes every data part at 2 subslots in the code and
  `ONRP_MAC_SDU_MAX` caps a MAC SDU at 100 octets. The length of the UL
  and DL part becomes a key per device class (4.7), the frame map is
  built from it, and the SDU cap follows the longest part. Our headers
  take 29 octets up and 36 down per PDU: half of a 2-subslot packet at
  MCS2, 14 % of a 5-subslot one. Application payload in one PDU, up /
  down (TS 103 636-3 transport block sizes, `onrp_phy_tbs_bytes()`):

  | Part | Transport block | Payload up / down |
  |---|---|---|
  | MCS2, 2 subslots (4.3c–4.5) | 57 | 28 / 21 |
  | MCS2, 5 subslots (1.04 ms) | 205 | 176 / 169 |
  | **MCS3, 4 subslots (default since 2026-12-03)** | 209 | 180 / 173 |
  | MCS2, 8 subslots | 343 | 314 / 307 |

  A longer part reserves more air for every child of the class, used or
  not, so battery sensors with short reports keep short parts, routers
  and mains nodes get long ones.

Done when: the default is set from the measurement, a link at the
coverage edge falls back to a lower MCS by itself, and the part length
is a key per class that changes the frame map without a new firmware.

### 4.8 Long messages: up to 1500 octets

Added 2026-12-01. Today a message holds up to `ONRP_NET_SDU_MAX` = 256
octets after segmentation (`doc/stack/dlc.md`, "Payload limits"). It
goes up to 1500 octets, so an IPv6 packet fits (IPv6 needs an MTU of at
least 1280, RFC 8200), still end to end in the CVG (service type 2).
- **Buffers:** four reassembly buffers of 1500 octets are 6 KiB on the
  gateway radio; a node needs one TX and one RX message at a time. The
  buffers become a pool sized by Kconfig per firmware, not a fixed array
  of the largest size.
- **Host link and host:** `M` / `D` frames and the host's queues carry
  1500 octets (today 272-octet queue entries); the ESP32 has no PSRAM,
  so check `make host-size`.
- **Time:** 1500 octets are 54 PDUs up at MCS2 with 2-subslot parts, 9
  with 5-subslot parts (4.6). A battery node sends one PDU every 2.5 s,
  so a long uplink takes minutes there; `cvg.rx_discard_ms` (180 s) and
  `dlc.tx_discard_ms` (60 s) become per-class values that cover it.
- **Flow control:** service type 2 has none; a long message can fill a
  router's queues. Either CVG service type 3 (flow control, -5 6.2.9,
  with ARQ feedback) or a limit per source in the router — decided in
  this task.

Done when: 1500 octets go up and down over one and two hops in the
simulator and on the bench, and the RAM per firmware is measured and
documented.

### 4.9 Joining announced

Decided 2026-12-01 (J1, J2): the FT puts the Joining Information IE
(TS 103 636-4 6.4.3.17, the join endpoint; TS 103 874-2 10.3.2) into its
beacons only while joining is open, and accepts pledges only then.
- Opened by the host: the gateway's button (Local, `join.window_s`, one
  node) or a command from the cloud or the join server (Remote: open
  until closed).
- The pledge (5.2) tries only networks that announce joining, the
  strongest beacon first.
- Joining Beacons (-4 6.4.2.10, every 500 ms in the access profile):
  not needed while the Network and Cluster Beacons carry the IE; decided
  in this task.

Done when: a pledge finds the gateway only while its button window is
open, and the FT refuses pledges outside it.

Steps (2026-12-01):
- **4.9a** The stack: the Joining Information IE (-4 6.4.3.17) with the
  CoJP endpoint, after the Route Info IE (TS 103 874-2 11.2.1 / 11.2.2),
  in the Network and Cluster Beacons while joining is open
  (`onrp_mac_join_open()`, with an end time); beacons are plain anyway
  (S1, as -4 6.4.2.2 / 6.4.2.3 require with the IE). While closed the FT
  refuses plain Association Requests ("non-secured"); pledges already on
  their join link keep it for `join.pledge_time_s`. A pledge (PT) chooses
  only FTs whose IE lists the CoJP endpoint (TS 103 874-2 7.2.1.4).
  Joining Beacons (-4 6.4.2.10): not sent — the access profile allows
  the IE in Network and Cluster Beacons instead (10.3.2). Simulator tests.
- **4.9b** The gateway: a host-link frame `!J` (open with the seconds
  left, or closed) from the join server's window, sent again after the
  radio's `?F`; the radio closes by itself when the time is up (a host
  that dies does not leave joining open). The gateway's button (Olimex
  BUT1) opens a Local window of `join.window_s`, like `join open`.
  Bench: a pledge finds the gateway only in the window.

### 4.10 One settings file: what a running network cannot change

Decided by the user 2026-12-03, after `radio.mcs` turned out to be
settable from the cloud, the shell and the API:
- "Every change to a network which breaks communication should not be
  possible from the Web UI or dynamic in code — an open stack has to be
  dummy proof." Values like the MCS are set before compiling. Rule C2
  (all timings and options at runtime) is narrowed to that
  (`doc/architecture.md`).
- **One file** for all settings of a network (the user: "we spoke of
  ONE file"): the network's, the gateway's (radio and host), the
  nodes' and their apps'. Every firmware build takes its part from it
  and stops without it.
- **Network ID:** not fixed. The file gives the initial one; the cloud
  (or later a local web page on the gateway) sets it as today (`!F`).
- **Buffer sizes** in the file too.
- **Nodes** read their part of it (their own and their app's
  settings); the network's settings still reach them over the air, so a
  node that joins another network follows that one.
- **The master file for all settings** (the user, same day: "much
  easier for a user of the stack"): besides the fixed ones it holds the
  initial value of everything changeable at runtime (Network ID,
  channel, report interval, every MAC timing) and the gateway's own
  settings. The stack defines what exists (name, safe range, meaning,
  in its Kconfig); the file only sets values. The cloud keeps no copy:
  the gateway reports every key with its value from the file, its range
  and the current value (as `!A` the airtime policies); the cloud stores
  only the operator's changes. `MAC_CONFIG_DEFAULTS`, the key list and
  the airtime ranges leave `cloud/packages/shared/src/entities/
  network-config.ts`; the network row's defaults (channel 0, report
  interval 60) come from the gateway's report.
- **The stack's own constants** (beacon area, response window, RACH
  fail time, scan validity, …) are implementation choices, not settings:
  named and explained in one header, out of the `.c` files.
- **App settings** (a Thingy's report interval) are the app's, not the
  stack's: in the same file; the stack never reads them.

How (proposed by Claude):
- **File:** `firmware/conf/<name>.conf`, Kconfig lines
  (`CONFIG_…=…`), selected by `NETWORK=<name>` (command line or
  `.makelocal`). Every `make … config` stops without it, and each build
  checks it again (the stack's CMake for radio and node, the host's for
  the host): no settings file, no firmware. Secrets (Wi-Fi
  and MQTT passwords, enrol token) stay out of it, in local files as
  today.
- **Its parts**, by the symbol's name: network and stack
  (`CONFIG_ONRP_NET_*`, `_PHY_*`, `_MAC_*`) and radio
  (`CONFIG_ONRP_RADIO_*`) to the radio build, node and app
  (`CONFIG_ONRP_NODE_*`, `CONFIG_ONRP_APP_*`) to the node build, the
  rest to the host build (the radio's `ONRP_GW_*` symbols become
  `ONRP_RADIO_*`, the host keeps its names).
  - Network: its name, the initial Network ID and channel, MCS, the
    part length, the door size (`rach.length_slots` today), the
    children an FT takes.
  - Buffers: the largest transport block (`ONRP_PHY_RX_MAX_LEN`), the
    largest message (`ONRP_NET_SDU_MAX`), messages queued and
    reassembled (`ONRP_NET_TX_BUFS`, `ONRP_NET_RX_BUFS`).
  - Radio: link heartbeat, link frame size, fleet size.
  - Host: gateway code, region, transport, enrol URL, broker overrides,
    status period (what `sdkconfig.defaults*` sets per installation).
  - Node: its radio limits (largest transport block, highest MCS), its
    power (battery or mains), its join and diagnostics settings.
  - App: what the sensor app reports and how often (the initial report
    interval; the cloud can change it, as today with the join).
- **Checked when building** (the stack, `BUILD_ASSERT`): the transport
  block of the MCS and the part length fits the buffers; the door holds
  two parts (a part by random access is half of it); MCS 0–4. A
  combination that does not fit does not build.
- **Out of the runtime configuration:** `radio.mcs`,
  `rach.length_slots` and `airtime.<policy>.length` leave
  `struct onrp_mac_cfg`, the keys, `!C`, `mac set`, the cloud's key list
  and the Network page. The MAC gets them once, at init, from the
  shell's environment (`struct onrp_mac_env`: on Zephyr from the file,
  in the simulator from the test); there is no call that changes them.
  A policy's length is code; length 0 is the network's.
- **Nodes:** their part of the file holds only their own limits (the
  largest transport block, the highest MCS), announced in the Association
  Request (RD Capability IE, TS 103 636-4 6.4.3.5); the FT gives a link
  within them or rejects. The node sends its Association Request at the
  MCS of the FT's beacons (every PLCF names its MCS), then at the MCS
  the Association Response names (the OpenNR+ airtime IE gets the MCS
  next to the length; decided by the user 2026-12-03): 4.6's per-link
  MCS later only changes that value. Part length and door come as today (Association Response,
  RACH IE), the Network ID at join.
- **The other runtime keys** are checked one by one: can any value in
  its range break communication? Then the range is narrowed or the key
  moves into the file. Known so far: `radio.tx_power_dbm` (−40 dBm is
  allowed; stays at runtime with a safe range, decided by the user
  2026-12-03), `keepalive.forget_after` (1: a node is dropped after one
  missed keep-alive), the channel (every node searches again; like the
  Network ID an initial value in the file that the cloud can change,
  within the band).
- **The cloud** shows the fixed settings read-only: the gateway reports
  them in its status (file name, MCS, part length, door, buffers).

Built 2026-12-03 (doc/stack/settings.md): `firmware/conf/` (`dev.conf`,
`test.conf`, `conf.cmake` splits the parts, `conf_verify.cmake` checks
them after Kconfig, `conf.mk` the `CONF` of the Makefiles); the stack's
settings with their only defaults in `firmware/stack/Kconfig.conf`, the
safe ranges in `cfg_ranges.h`, the build's checks in
`src/conf/conf_check.c` (the transport block sizes as constant
expressions, `<onrp/phy/tbs_table.h>`); `struct onrp_mac_fixed` in the
MAC's environment; `radio.mcs`, `rach.length_slots`, `security.mode`
and a policy's length no keys any more (the cloud's list neither; a key
stored before is not sent); the airtime IE carries the link's MCS (4
octets); a node sends at the beacon's MCS, then the link's; an FT rejects
a node below its MCS; safe ranges TX power 0..23 dBm,
`keepalive.forget_after` at least 3, `loss.max_missed` at least 2; the
radio's `ONRP_GW_*` settings became `ONRP_RADIO_*`; the sensor app's
fallback report interval a setting (60 s, was 300 in the code). Sim
215/215, cloud 112; radio, node (Thingy, DK), host build with
`CONF=dev`; a file with MCS 4 and 4-subslot parts, a TX power of −5 dBm,
an out-of-range buffer or an unknown setting does not build.
Bench 2026-12-03 (radio and both Thingys flashed, built with
`CONF=dev`): the FT at MCS3; the battery Thingy on `battery` with parts
of 4 subslots (UL subslot 36, DL 42: block 3 of the 12-subslot grid),
the second on `listening` (random access through the 8-subslot door);
180 octets up from each in one segment, 173 down to each in one segment
(the listening one at once, the battery one at its listen occurrence);
diagnostics: radio and both nodes report MCS 3, both links length 4; a
node's full round 199 / 166 octets in one message (2 / 1 blocks), the
rounds between 50–52 octets in one block (2 at MCS2). The retained
configuration v26 still had `airtime.listening.length`: the radio
skipped it as unknown.
Still open: the cloud takes the keys, values and ranges from the
gateway's report instead of its copy (`MAC_CONFIG_DEFAULTS`); the
stack's own constants into one header (next block, decided by the user
2026-12-03).

**4.10b The cloud from the gateway** (started 2026-12-03, the user: the
cloud keeps no copy; how: proposed by Claude):
- The radio sends its settings after every `!V` in `!S` frames (link
  version 7): the file's name and the fixed settings, then every runtime
  key — its value from the file, the running one, its safe range, for a
  coded key its allowed values — and the airtime policies' tunable
  fields. The stack lists them (`onrp_mac_cfg_key_info()`), so the
  ranges stay in `cfg_ranges.h` and the code tables.
- The host adds the app settings the network hands out (the report
  interval, `CONFIG_ONRP_APP_*`: now in the host's part too) and
  publishes `onrp.cloud.GatewaySettings`, retained, on
  `tb/<gw>/gw/settings`.
- The cloud stores the last report per gateway, checks the operator's
  changes against it (a known key, within its range or codes), shows the
  fixed settings read-only and every key with the file's value and its
  range. `MAC_CONFIG_KEYS`, `MAC_CONFIG_DEFAULTS` and the airtime ranges
  leave `network-config.ts`. Gateways built from another file are
  flagged.
- Channel and report interval: the network row holds them only when the
  operator set them (null: the file's); `NetworkConfig` sends them only
  then (proto3 `optional`), the gateway takes its file's otherwise.
- The stack's own constants (beacon area, response window, RACH fail
  time, scan validity, …) named and explained in one header.

Built 2026-12-03: `onrp_mac_cfg_key_range()` (`cfg_info.c`); the radio's
`gw_settings.c` and `!S` (link version 7, the parts as many keys as fit
a 600-octet frame); the host's `gw_settings` (the parts concatenated on
the heap while a report is put together, its own part, retained
`gw/settings`), the channel and report interval from the file when the
cloud sends none, the join server's 300 s replaced by the file's;
`firmware/conf/Kconfig.apps` (the apps' settings, node and host);
`proto/settings_001.proto`, `NetworkConfig.channel` optional; the cloud's
`SettingsService`, `changeProblems()`, `GET /api/network/settings`,
migration 0013 (gateways' settings; channel and report interval NULL
for the file's — the old defaults 0 and 60 became NULL), the Network
page's "Built with" card and the keys from the report;
`MAC_CONFIG_KEYS`, `MAC_CONFIG_DEFAULTS` and the airtime ranges gone.
Also: the message discard times (`CONFIG_ONRP_NET_TX_DISCARD_MS`,
`_RX_DISCARD_MS`) settings; the MAC's constants in `mac_consts.h`. Sim
217/217, cloud 116; radio, node (Thingy, DK), host build with `CONF=dev`.

Bench 2026-12-03 (radio and host flashed): link 7; the host published the
settings (1280 octets) 8 s after its boot; the cloud: GW-01 built with
`dev` (radio and host), MCS 3, parts of 4, door 8, security 1, buffers
256 / 256 / 4 / 4, 35 keys with the file's value, the running one and
their range or codes, `report_interval_s` 60 (10..86400). Refused with
400 and the reason: TX power 30 (0..23), `radio.mcs` (no key), a Cluster
Beacon period of 1234 ms (not one of its codes), a report interval of
5 s; TX power 12 taken — configuration v27 applied by the radio, the
running 12 in the cloud 1 s later, back to the file's 10 with null.
Found: the radio's report at boot came before the host's broker
connection and was lost (here the report after `!C` came through);
since then the host asks for it again (`?V`) at every broker connect
(bench after the host flash: broker connected at 6.1 s, the settings in the cloud 0.3 s later).

Done when: a gateway build without its file stops with a message that
says what to do; a file whose MCS and part length do not fit the
buffers does not build; nothing in the Web UI, `!C`, the shells or the
API changes MCS, part length or door; a node takes them from the
network; the Thingys run at MCS3 with 4-subslot parts (bench).

## 5 Demo node: Thingy:91 X

### 5.1 Identity and lab flashing

An `identity` module on the node and a lab tool
(`firmware/node/tools/lab/onrp_provision.py`): each Thingy gets an
EUI-64 (the chip's device ID, locally administered), a 32-byte PSK_JRC
and its serial, written once over the shell and stored apart from the
MAC keys (settings tree `id`), so `mac keys clear` and a factory reset
leave them. The lab tool registers (serial, EUI-64, PSK, hardware
model) at the cloud's lab registry. No Network ID in the identity: the
pledge searches (5.2; decided 2026-12-01). The temporary Long RD ID
comes from the EUI-64, above the join server's range.
`doc/node/identity.md`.

Done when: a Thingy is lab-flashed and appears in the registry.

**Rework (decided 2026-12-01, K1):** no PSK. The node generates a static
key pair at first boot (PSA, protected storage) and keeps EUI-64, key
pair and serial; `id` shows the public key's fingerprint. The lab tool
becomes optional: it reads the public key and registers the node as
Known (J2) directly in the cloud — no secret leaves the node. A sticker
with a QR code (EUI-64 and the key's fingerprint) to scan in the UI,
for devices whose lab cannot reach the user's cloud: later (decided
2026-12-01).

### 5.2 Join client (EDHOC, CoJP)

A join client on the node, the counterpart of 2.5 (K1):
- **Pledge search (J1, 4.9):** listen to every network (no Network ID
  filter), try only those that announce joining, the strongest beacon
  first; Local needs the node's own button press first (join intent).
- **Join:** EDHOC initiator with the node's key pair, then the CoJP
  Join Request over OSCORE on the join endpoint; retry every 30 s while
  pending (Remote).
- **After the join:** keep the network's join key (trust on first use),
  the MAC keys, Network ID, Long RD ID and configuration; re-associate
  secured (4.3b). A joined node joins only its own network again.

Done when: a fresh Thingy joins by the buttons without internet and,
in a second run, after approval in the UI; it keeps its membership
across reboots.

Steps (2026-12-01):
- **5.2a** The pledge's side of the protocol (with 2.5a). Done.
- **5.2b** The join client on the node: the button or `join start`, the
  join thread, MAC keys / Network ID / Long RD ID stored, the network's
  key pinned, the PT restarted secured with its Long RD ID
  (`doc/node/join.md`). Bench together with 2.5b.
- **5.2c** The pledge search over every network that announces joining,
  the strongest first (J1); until then a pledge searches on its build's
  Network ID. With 4.9. The PHY receives without the Short Network ID
  filter while a pledge searches (`onrp_phy_rx.any_network`; beacons
  are type 1, descrambled with the 8 LSB in their own header, -3
  7.6.6); the MAC notes FTs of every network that announce joining and
  takes the chosen one's Network ID (24 MSB from the Beacon header, 8
  LSB from the physical header) for the association; the join client
  excludes for this join a network that refused it or answered with
  another join key (-4 5.1.4) and searches again; a joined node searches
  only its own Network ID. The dwell per channel is the pledge's own
  Cluster Beacon period (another network with a longer one may take
  more passes). Bench: a Thingy built with another Network ID joins the
  gateway.

### 5.3 Sensor app

`firmware/node` on `thingy91x`.
- Reports every 60 s (interval from the Join Response / downlink):
  - BME688 temperature, humidity, pressure, gas resistance (Zephyr
    `bme680` driver; no IAQ, Bosch BSEC is closed);
  - nPM1300 battery voltage and charging state.
- Events: ADXL367 motion and the button.
- RGB LED: join state, and settable by downlink.

Between reports the radio stays activated (~2 mA, `doc/node/power.md`).

Done when: reports and events reach the cloud, and the LED follows the
UI.

### 5.4 Messages

The envelopes of `proto/mesh-messages_001.proto` with new messages
for the sensor report, the motion event and the LED command, in
`proto/`, with Zod schemas in `@opennrplus/shared`.

Done when: codecs exist for node, host and cloud.

### Block: the Thingy's data in the UI (5.4, 5.3, 3.3)

Planned 2026-12-01 as one block — one build, one flash, one bench, one
commit — over one hop (multi-hop is 4.5):
- **Messages (5.4):** in `proto/mesh-messages_001.proto`
  `OnrpSensorReport` (Envelope 21: temperature 0.01 °C, humidity
  0.01 %, pressure Pa, gas resistance Ω, battery mV, charging),
  `OnrpNodeEvent` (43: button, motion) and `OnrpLedSet` (52: red,
  green, blue 0..255); nanopb on node and host, Zod and protobufjs in
  the cloud.
- **Report interval (C1, C2):** `report_interval_s` in the network's
  configuration (NetworkConfig field, default 60 s); the join server
  puts it into the Join Response (key 14, `doc/cloud/cojp.md`), the node
  keeps it with its membership.
- **Node (5.3):** a sensors module — BME688 (Zephyr `bme680`), nPM1300
  charger (battery voltage, charging), a sensor report every interval
  while joined; ADXL367 motion (activity threshold, at most one event
  per minute) and the button as events — a press while joined is an
  event, while not joined (or held 3 s) a join. The RGB LED (PWM):
  joining blue, joined green 1 s, refused red 1 s, else the operator's
  colour. All of it off in the measurement builds.
- **Host:** the downlink to a node — `DeviceCommandFrame` on
  `tb/<gw>/dev/+/cmd` as a `D` frame on the application endpoint (the
  radio maps the EUI-64); sensor reports up on `…/status`, events on
  `…/event`.
- **Cloud (3.3):** sensor readings and node events stored per device;
  the device page shows the latest values, a 24 h chart, the events,
  and sets the LED (`POST /api/devices/<id>/led`, a `DeviceCommandFrame`
  to the gateway that admitted the node).

Bench: the Thingy's values arrive every 60 s and show in the UI with
the chart; moving it and pressing its button show as events; a colour
set in the UI lights its LED, the time to it measured.

Done 2026-12-02: reports every 60 s, in the database ~1 s after sending;
button and motion as events; the LED 1.2 s after the API call. The UI
is the devices page with an inspector (list left, the node right: LED,
latest values, 24 h charts of temperature, humidity and pressure,
events), recharts. Changed on the bench: no gas resistance (Zephyr's
driver does not run the BME688's gas measurement), the first report
when the link is up instead of 10 s after the join, the LED shows the
search for the network. Results: `doc/node/sensor-app.md`.

### Block: network settings, large downlinks, rekey (3.3, 3.4e, 5.5)

Planned 2026-12-02 as one block — one build, one flash, one bench, one
commit.

- **3.4e Large downlinks (host):** esp-mqtt hands a message over 1 KB
  in pieces (`current_data_offset`, `total_data_len`); the host joins
  them in one buffer up to a cap (8 KB, a Kconfig) before the topic's
  handler runs; a longer one is dropped and logged. `mqtt.c` (772 lines)
  split: client and state machine, subscriptions with the reassembly,
  publishing.
- **3.3 Network settings (cloud, UI):** the operator's page "Network":
  the report interval, the channel, every MAC configuration key with
  its default and the value set (empty = default), grouped (beacon,
  rach, alloc, assoc, join, keepalive, radio, harq, t2, loss, rekey);
  save sends one change (a new NetworkConfig version to every gateway).
  The page also shows the Network ID, the configuration version, the
  join key's fingerprint, the MAC key index and a running rekey, with
  "Change network keys". The operator's API (`/api/network`, operator
  session) next to the admin one; each change audited.
- **5.5 Rekey (K2), as built:**
  - **Stack:** two key pairs by Key Index (0..3, TS 103 636-4 6.4.3.1):
    one the MAC seals with, the other only opened. A PDU with a Security
    Info IE names its key; one without (data on the link's HPC) is
    opened with the key its link last named. The FT seals with the index
    it is told; a PT takes its FT's new index into use with the first
    PDU of its FT under it (impl.: the switch time stays at the gateway,
    the node follows its FT — no clock on the node), and reports a
    beacon of its network under an index it does not hold.
  - **Join:** the Join Response carries the key's index (key 15). After
    the join both sides keep the OSCORE context (node: settings `join/osc`;
    host: NVS per registry entry), written at every message (rekeys are
    rare). The **Parameter Update** (RFC 9031 8.4.2 in our CBOR map):
    the join server POSTs `/j` over OSCORE to the member, `{2, 3, 15}`
    (integrity, cipher, index); the node stores the pair as its other
    key and answers 2.04.
  - **Gateway:** `NetworkConfig` gets `key_index` (of fields 3 / 4, the
    key the radio seals with) and `other_key` (index and pair: the next
    one while it is handed out, the previous one during the grace). The
    radio gets the second pair in a new `!K` (link version 4). The host
    hands the newest pair to every joined node that does not hold it,
    again every `rekey.retry_s` until it answers, on the CoJP endpoint
    over the secured link (`D` to a member); it reports each node's
    index to the cloud (JoinNode `CHANGE_KEYS`).
  - **Cloud:** the network's keys with their index; a rekey runs in
    phases, each a NetworkConfig: hand out (current + next); switch
    (seal with next, accept the old) as soon as every joined node holds
    the next pair, at the latest after `rekey.switch_s`; after
    `rekey.grace_s` done (only the new one). Started by "Change network
    keys" and by every release or block of a joined node (K2); audited.
    The devices show their key index.
  - **Configuration (C2):** `rekey.retry_s` (host, default 30),
    `rekey.switch_s` (cloud, 300), `rekey.grace_s` (cloud, 600) in the
    MAC configuration, as the `join.*` keys are.
  - **Not in this block:** a node that missed a rekey joins again only
    while joining is open (J1: a pledge takes only a gateway that
    announces joining) — K2's "joins again without approval" needs a
    member's way back in, later. Bench: a node shut out keeps asking to
    associate (about 50 failed MICs a minute at the radio) — its back-off
    belongs to the same later item.

Built 2026-12-02: the stack's two pairs (sim: 206 tests,
4 new — the link through every phase, a late node still hears its FT in
the grace, a node with only the old pair no longer associates), the join library's update (40 tests, 62 octets),
node, radio (`!K`, link version 4), host (`mqtt_sub.c` reassembly,
`join_osc.c`, `join_rekey.c`), cloud (`RekeyService`, migration 0010,
the Network page; 104 tests).

Bench 2026-12-02. The first run failed: the Thingy's update was queued
2 s before the switch and sent under the new pair, which it did not
hold; it was lost after the grace. Fixed with the early switch (cloud),
the child's `key_pref` (stack: sealing to a late node with its pair)
and the host's retry timing; second run, switch and grace 60 s:
- 3.4e: a roster of 2245 octets (1 joined, 45 test nodes) arrived in
  pieces and was decoded whole; all 34 MAC keys set through the API (the page's `PUT /api/network`) reached
  the radio (`34 key(s) set, applied`; before, the 32-key limit of host
  and radio dropped the `t2.*` keys — now 48).
- 3.3: a cluster period change on the Network page at the radio 1 s
  after the save, audited.
- Rekey: the Thingy joined at Key Index 1 (53 s). "Change network keys"
  (13:02:29): Key Index 2 handed out, the host's update 62 B, the
  Thingy took it at 13:02:57 (battery, listening every 4th frame), the
  host reported it 2 s later, the cloud switched at 13:03:03 (34 s, not
  60), the old pair went at 13:04:03; its reports (data 2–6) delivered
  throughout, nothing sent again, 0 MIC errors.
- Release (13:05:19): the gateway's registry dropped it the same
  second, Key Index 3 handed out, the switch 4 s later (no joined node
  left); its report in the grace still arrived; the old pair went at
  13:06:24, the radio lost it at 13:06:47; in the next 90 s it did not
  associate, its requests failing the MIC.
- Restored: joined again as Known in an open window, Long RD ID 0x0107,
  Key Index 3.

### 5.5 Rekey

Decided 2026-12-01 (K2): the join server sends the new MAC key pair to
every node by unicast over its OSCORE context, with the time to switch;
at that time all take the next Key Index (TS 103 636-4 6.4.3.1) into
use, the old one is accepted until the counters roll over. The stack
holds two key pairs (today one). A node that missed it joins again
(known key, no approval). Removing a node triggers it.

Done when: after removing a node, the others run on new keys without a
reboot, and the removed node no longer reaches the network.

## 6 End to end

### 6.1 Demo run

1. A fresh Thingy is lab-flashed.
2. It associates without security and sends its Join Request.
3. The operator approves it in the UI.
4. It receives its keys and re-associates secured.
5. It starts sending data.

Then two or more Thingys run for 24 h, with the gateway on PoE. Record the delivery rate and latency per node,
re-joins, and radio and host resets. Results with their date go into
`doc/gateway/`.

Done when: the report is written.

### 6.2 Diagnostics on command

Decided by the user 2026-12-02: a command with a time lets the network
and all its nodes send diagnostics, everything we can get; for the
complete network, periodically, kept 7 days in the cloud with a JSON
download. Before 6.1 (the 24 h run reads them) and 6.3 (the UI shows
them). How, proposed by Claude:
- **The command** (`onrp.diag.DiagCommand`: seconds, 0 stops; interval):
  the operator starts it in the UI for the whole network. The cloud
  sends it to every gateway (`tb/<gw>/diag/cmd`) and to every node
  (`DeviceCommandFrame` with an `onrp.mesh.Envelope`, as the LED); a
  node that reports while it runs and has not had it gets it then. Each
  device ends by itself when its time is up; the cloud keeps the window
  (it survives a restart of the backend).
- **A round every interval, in sections** (`proto/diagnostics_001.proto`,
  `onrp.diag.Report`: the round's number and one section): one message
  per section, so none is longer than a node's 256 octets of payload or
  a link frame. Node: `mac` (state, sync, association, link, allocation,
  Key Index), `mac_stats`, `data`, `net` (DLC / CVG), `system` (uptime,
  versions, reset cause, battery, `mac power`). Radio: `mac`, `fmap` (the
  frame map, busy subslots), `mac_stats`, `data`, `net`, `system`, one
  `child` per child (facts, policy, link, allocation, RSSI, SNR, T2,
  queued). Host: `host` (link counters, radio resets, MQTT, heap,
  uptime, reset reason, network, time sync, join server). A field more
  is a proto field and a line in the firmware; the cloud stores what
  arrives as JSON and needs no change for it.
- **Paths**: a node's sections go up like its sensor reports
  (`tb/<gw>/dev/<eui64>/status`); the host asks the radio every interval
  (`?D`, link version 6), the radio answers one `!D` per section, the
  host publishes each as `GatewayDiag` on `tb/<gw>/gw/diag` with its own
  section.
- **Cloud**: one row per section (`diagnostics`: time, gateway, device,
  source, round, section, JSON), older than 7 days deleted; `POST
  /api/diagnostics` (start / stop), `GET /api/diagnostics` (the window,
  counts), `GET /api/diagnostics/export` (JSON download). The page: a
  start / stop with duration and interval, what came in, the download —
  the full view with 6.3.
- Cost: airtime and battery while it runs. A battery node with an
  allocation every 2.5 s carries one TB each: a round of 5 sections
  takes it about a minute, so its round is skipped while the last one is
  still going (P).

Done when: on the bench a command for 10 min brings every section of
the radio, the host and both Thingys every interval, and the download
has them.

Built 2026-12-02, bench pending (`doc/stack/diagnostics.md`): proto
(`diagnostics_001.proto`, the Envelope's `onrp_diag` / `onrp_diag_cmd`,
`GatewayDiag`, `diag_command`), stack (`src/diag/diag_pb.c`; the PT's
link in its status), node (`modules/diag/`), radio (`gw_diag.c`,
`?D` / `!D`, link version 6), host (`modules/gw_diag/`, MQTT and relay
counters), cloud (migration 0012, `DiagnosticsService`, API, the card,
108 tests); simulator 213 tests.

Bench 2026-12-02 (10 min, every 30 s): 20 rounds of every device, every
section of each — host 20, radio 160 (two children), nodes 200 — and
each device stopped by itself. But a node's round was about 200 octets
in 5 messages: 10 transport blocks of 26–28 octets of payload each, 25 s
of the battery Thingy's allocations. The user: "We need really work on
payload size" — decided: smaller diagnostics now, the payload per block
with 4.6. Reworked the same day (proposed by Claude): a node packs its
round into as few Reports as fit, sends a full round every 10th and in
between only what changed — `sync` (the moving values), `mac` / `system`
when changed, counters as their rise; the cloud adds the rises up and
marks rows `approx` after a missing round (`DiagTotals`, 4 tests).
Bench of the rework 2026-12-02 (10 min, every 30 s): 20 rounds of every
device; a node's full round in one message of 165–205 octets, a round
between in one of 48–52 (2 transport blocks) — 2.6 blocks a round on
average, was 10; host 20, radio 160, nodes 168 sections; the totals the
cloud added up meet each full round, no row approximate; `mac` and
`system` only in the full rounds.

### 6.3 The web UI for developers

The user 2026-12-02: "the UI is terrible (from the whole network
section). We will have here a lot of data". 2026-12-03: "the complete
web site is made for very technical people, not nice, not user
friendly." Decided by the user 2026-12-03:
- **For whom:** (future) OpenNR+ developers without any knowledge of
  the stack or of OpenNR+. The web is their base to make tests and to
  build their own products on.
- **First screen:** statistics and information about the network.
- **Mockups first**, five screens: Home, Devices (the list and one
  device), adding a device (the join with its approval), Network (health
  and settings in plain words), Problems.
- **Look:** not the brand it has now (it follows another product): its
  icon and colour scheme go; a light look of its own.
- **English only** (the German texts go).

Decided by the user on the mockups, 2026-12-03:
- **Nodes, not devices**, and **Gateways as a section of their own**.
  Navigation: Home, Nodes, Gateways, Network, Problems.
- **The more information, the better**, for developers learning DECT
  NR+: a node's routing, link, MAC state, time sync, security and
  traffic; a gateway's radio (FT), channel choice, frame, host, the
  link between them, join server, cloud connection; each item
  explained, with its clause. Network tabs: Overview, Mesh, Traffic,
  Airtime, Settings, Security, Diagnostics. No drawing of the gateway's
  hardware ("it sits on the table").
- **Diagnostics are live only**: "show diagnostics data only when
  diagnostics is running, and not log it to files to get older logs
  etc. Only do realtime." The statistics (Mesh, Traffic, a node's and a
  gateway's counters) show while a run is on and are empty otherwise;
  nothing is stored, no download. This replaces 6.2's "kept 7 days in
  the cloud with a JSON download": the `diagnostics` table, its
  clean-up and `GET /api/diagnostics/export` go with 6.3 (how, proposed
  by Claude: the cloud keeps each device's latest round in memory, the
  page shows it as it comes). Claude's proposal of
  counters sent continuously with every reading: rejected ("too
  complicated").
- **Diagnostics On / Off**, "not a timeout etc.": no duration, no time
  left, no extending. The interval of the rounds is a setting (asked
  "where can I set the diagnostics interval?"; proposed by Claude: in
  the settings file like the report interval, changed on Network ›
  Settings).

The plan, proposed by Claude 2026-12-03 — three build cycles of two
items each (6.3a+b, c+d, e+f); every cycle: cloud tests, typecheck,
lint, the screens walked through in a browser, the user looks; the
firmwares built when they are touched. Files ≤ 300 lines.

**6.3a The base: look, shell, routes, English only** (frontend).
- The look of the mockup: colour and type tokens, Inter and JetBrains
  Mono bundled from npm (no request to a font service), light only.
  `styles.css` (922 lines) goes; small files per area (tokens, base,
  shell, tables, forms, cards). The old brand goes: its icon, colours,
  the per-gateway colour in the UI.
- Sidebar: Home, Nodes, Gateways, Network, Problems; Docs links to
  `doc/` in the repository (a URL from the build's env, hidden without).
- English only: i18next and both locale files go, the texts sit in the
  components (proposed by Claude: one language needs no keys).
- Routes: `/`, `/nodes`, `/nodes/$id`, `/nodes/add`, `/gateways`,
  `/gateways/$id`, `/gateways/add`, `/network/{overview, mesh, traffic,
  airtime, settings, security, diagnostics}`, `/problems`. The old pages
  (devices, registered nodes, pending claims, join log, network) go;
  what they do moves into the new ones. The API keeps its paths
  (`/api/devices`); the UI says nodes (proposed by Claude).
- Done when: every route renders in the new shell with its title and
  tabs, nothing of the old brand is left, `pnpm typecheck` / `lint`
  clean.

**6.3b Diagnostics live, On / Off** (cloud, host, settings file).
- The interval: `CONFIG_ONRP_APP_DIAG_INTERVAL_S` in the settings file
  (initial 30, 10–3600), the host reports it as an app key like
  `report_interval_s`; the cloud's override in the network row
  (`diag_interval_s`); Network › Settings changes it, while on the
  command goes out again at once.
- The wire stays (`DiagCommand {seconds, interval_s}`). On: the cloud
  sends 1 h and again every 30 min, and tells a device heard without a
  command (as now); Off: 0. A device whose Off got lost, or whose cloud
  is gone, stops by itself within the hour, so no battery drains
  (proposed by Claude; not shown in the UI).
- Live only: the cloud keeps each device's latest round in memory —
  per section the values, the counters as the totals `DiagTotals` adds
  up, the time of its last round, the rounds received. A migration
  drops the `diagnostics` table, `diag_until` and `diag_started_at`, and
  adds `diag_on` (on stays on over a backend restart). `GET
  /api/diagnostics` {on, intervalS, devices}, `PUT /api/diagnostics`
  {on}; the export goes; Socket.IO `diag:update` per device and round.
  The UI: Network › Diagnostics (On / Off, who reports, what a round
  holds), the "Live · diagnostics on" mark in the headers, a hook the
  live sections share.
- Done when (bench, one host flash): turned on, every device's values
  in the UI within a round (a battery node within its next listen and
  a round); an interval change applied while on; turned off, every
  device stops within a round; the database holds no diagnostics.

**6.3c Nodes** (frontend, small backend).
- The list: name, model, EUI-64, status (heard within 3 report
  intervals), the gateway it joined through, Long RD ID, latest
  reading, battery, last heard; while on also signal ↓ / ↑, margin,
  policy, hops, Short RD ID. `GET /api/devices` gets the gateway, Long
  RD ID, how and when admitted, and the latest reading.
- One node: readings and the 24 h chart; always: joined how and when,
  gateway, Long RD ID, key index, firmware; live: routing, radio link,
  MAC state, time sync, security counters, traffic, system — each value
  explained in a line, with its clause. Actions: LED, rename, remove.
- Add nodes: the three ways — at the gateway (how), approve here
  (open / close joining, approve, reject, block), registered beforehand
  (new: `POST /api/registered-nodes` {eui64, name, public key} for the
  operator; today only the registry token and the lab tool can) — the
  registered nodes with block / remove, the join log.

**6.3d Gateways** (frontend).
- The list: name, model, online, nodes, Long RD ID, link version,
  settings file, firmware, uptime, joining; while on also the channel.
- One gateway: always: certificate, settings file, joining, the airtime
  policies, the beacons field by field (built from its settings and the
  Network ID); live: the radio (state, IDs, channel and scan, frame
  counter, frame map), its counters, the host, the host ↔ radio link,
  the join server, the cloud connection. Actions: open joining, remove.
- Add gateways: the claim (serial, token) as today; pairing stays 2.7.

**6.3e Network** (frontend).
- Overview: gateways online, nodes joined, air reserved (from the
  settings: beacons, door, answers), deepest node; live: the tree,
  traffic per node. Mesh and Traffic: live. Airtime: the frames drawn
  from the settings, the policies, room for nodes; live: each node's
  slot. Settings: the fixed values, the keys in groups with plain names
  and ranges, the pending-changes bar, the diagnostics interval.
  Security: keys and rekey, the ways to join, per node key index (live:
  wrong MIC, replays), the gateways' certificates, events from the join
  log. Diagnostics: 6.3b.

**6.3f Home and Problems** (frontend, small backend).
- Home: the health line, nodes reporting, readings in 24 h (new: a
  count in `GET /api/network`), payload per radio message and air
  reserved (from the settings), the nodes, the gateway, recent activity
  (audit and join log), "how it fits together".
- Problems, worked out in the UI from what it has: a gateway offline, a
  node silent for 3 report intervals, a node waiting for approval, a
  low battery, a key change not yet taken by every node; each links to
  its page and says what to check first.

Not in 6.3: the frame log (needs a trace in the stack), counters for
bytes and airtime used (stack), gateway pairing (2.7).

Built 2026-12-03 (all six items in one cycle, the user: "do full 6.3").
Cloud: `diagnostics/` live (`DiagLiveStore`, `DiagTell`: On as a
1-hour lease told again every 30 min, Off told again to one still
reporting), migrations 0014 / 0015 (the table and the window gone,
`diag_on`), `PUT /api/diagnostics {on, intervalS}`, `diag:update`;
`POST /api/registered-nodes` (audited `node_registered`), `GET
/api/readings/latest`; the frontend rewritten (`pages/`, `components/`,
`lib/` — the mockup's look, Inter and JetBrains Mono from npm, i18next
gone), 123 backend tests (7 new). Host: `diag.interval_s` reported
(`CONFIG_ONRP_APP_DIAG_INTERVAL_S` in `Kconfig.apps`, 30 in `dev.conf`).
Tried on the bench with the running firmware (2026-12-03): every
device's live round in the UI 15 s after On; the interval changed to
20 s while on, every device then every 20 s; Off: in the 80 s after it
the bus carried no diagnostics. Asked by the user on the screens: the
content uses the window's width (no fixed 1200 px), table cells wrap.
Bench 2026-12-03 with the host flashed: it reports `diag.interval_s` with
the file's 30 s and its range 10–3600; 5 s and 4000 s refused with the
reason (shown in the UI); on, host, radio and both Thingys live within
25 s; off, nothing more.

The first idea for the Network section (proposed by Claude, 2026-12-02),
now one part of it: tabs Overview (health, airtime used, errors),
Links (one row per node: parent, policy, link in words, RSSI / SNR, last
seen, T2, queued), Airtime (the policies, per gateway the frame map),
Diagnostics (6.2's data over time), Configuration (the keys grouped by
area, with plain names, units, ranges, a pending-changes bar, the
versions), Security (Network ID, join key, Key Index, rekey).

## 7 Software update

Added 2026-12-02 at the user's request; the split into three tasks is
Claude's proposal. The design is in `doc/architecture.md`: O1 (commit
without a time), R2 (one window for all children, given by unicast), M1
(each block once per hop), and the open point on the modem firmware.

### 7.1 Node OTA over the mesh

- **Image:** signed (MCUboot), app only first; delta images later. The
  cloud keeps the images and runs a campaign (which nodes, which
  image) from the UI.
- **Transport:** the host fetches the blocks from the cloud as it needs
  them, so the radio keeps no image. The gateway and every router send
  each block once into the broadcast window of their cell (R2, M1); a
  node writes the blocks into its second slot.
- **Repair:** a node reports the blocks it is missing (bitmap) and gets
  them by unicast (D1).
- **Commit (O1):** the node checks the image itself, reports it ready;
  the commit names only the image ID and the node installs when it
  gets it; a node that misses it drops the staged image after a
  timeout (C2). After the reboot it reports its new version, a failed
  boot rolls back.
- **Needs:** routers (4.5), longer parts (4.6: 290 KB are about 14 000
  packets at today's 21 B down, 1 700 at 169 B), the broadcast window as
  an airtime rule (4.7), long messages (4.8).

Done when: two Thingys, one of them two hops away, get a new app image in
one campaign, install it on the commit and report the new version; a
node that missed the commit drops the image; an image with a wrong
signature is refused; a failed boot rolls back.

### 7.2 Gateway update

- **Host:** the ESP32's two app partitions, image from the cloud,
  verified before the switch, rolled back if the new one does not come
  up.
- **Radio:** image from the host over the link into the DK's second
  slot (MCUboot), then a reset.
- Both versions in the gateway's status in the UI.

Done when: host and radio are updated from the UI, and a bad image rolls
back by itself.

### 7.3 Modem firmware

The DECT NR+ modem firmware (`mfw-nr+*`) may not be distributed openly,
so it is never in the repo or in an image the project ships. Decide how
an update reaches DK and Thingys (for example: the operator uploads the
image to their own cloud, which sends it like 7.1; or only by cable).

Done when: decided and recorded in `doc/architecture.md`.

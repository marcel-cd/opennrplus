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
election), OTA (M1, O1), LTE,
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
- **Dedicated slots:** length (2 / 4 / 8 subslots), repetition and
  "listen every n-th" per class (the length is what 4.6 measures).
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

### 4.5 Multi-hop

Builds on 4.2 and 4.3a / 4.3b; design notes in `doc/stack/mac.md` (Mesh),
the DLC's per-link segmentation and routing service in `doc/stack/dlc.md`.
- **Router role:** one device is a PT towards its parent and an FT for
  its own children: own channel by scan, own beacons with Route Info
  IE (route cost = parent's + ≥ 1), own RACH and allocations. One
  timetable for both sides; the parent appointment wins.
- **Own clock per cell:** a router's frame timing is its own; its
  children follow only the router (T2). A parent change does not move
  the router's frames.
- **Parent choice:** lowest route cost, then RSSI / SNR (A1).
- **Forwarding:** up towards the sink hop by hop (-5 5.2.8.2), down per
  D1. A router's link to its parent may use a shorter allocation cycle
  (mains powered), so the waiting stays at the battery leaf.
- **CoJP through a router:** the join request of a pledge two hops away
  reaches the gateway and back (the Join Proxy of RFC 9031).
- **Router hardware:** a Thingy:91 X on USB power, or a second DK.

Done when: a Thingy joins through a router, sends data over two hops
and gets downlink; it survives a router restart (re-join).

### 4.6 MCS and packet length

MCS1 with 2 subslots leaves 14 octets of application payload up and 7
down per PDU (4.3a, `doc/stack/dlc.md`); MCS2 is the default from 4.3c
on (decided 2026-11-29) until this task replaces it with measured values.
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

Done when: the default is set from the measurement and a link at the
coverage edge falls back to a lower MCS by itself.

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

### 5.2 CoJP join

A `discovery` module on the node (`join_request.c`, `oscore_ctx.c`,
`coap_min.c`, uOSCORE from NCS):
- as a pledge, listen to every network (no Network ID filter) and try
  the ones that take pledges in turn (J1, decided 2026-12-01); the
  Network ID in the Join Response binds the node from then on;
- after the unsecured association, send the Join Request over the
  CoJP endpoint to the backend address;
- retry every 30 s while the claim is pending;
- store the Join Response (like `onrp_provisioning`) and re-associate
  secured (4.3b).

Done when: a fresh Thingy joins after approval in the UI and keeps its
membership across reboots.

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

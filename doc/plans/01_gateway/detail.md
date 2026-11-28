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
- the host ↔ radio framing (SLIP / TinyFrame);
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
  CoJP delivers them (4.3); design and parameters: `doc/stack/mac.md`.

Done when: two Thingys associate, send for 24 h, stay in sync without
beacons, and re-join after a power cycle.

### 4.3 DLC / CVG, join path, security

- DLC routing header to the backend address (-5 5.2.8.2, 5.3.4) and
  CVG endpoints (-5 6.2.4.2).
- **Join path:** a PT without keys may associate without MAC security.
  The FT accepts its data only on the CoJP endpoint, like the
  unsecured join traffic in 6TiSCH (RFC 9031). Until it has a Long RD ID from the JRC, it uses
  a temporary one derived from its device ID.
- **After the join:** the PT re-associates with its Long RD ID and MAC
  security mode 1 (-4 5.9), with the keys from the Join Response and
  per-link counters (S1).

Done when: an unjoined Thingy gets only the CoJP endpoint through, and
after the join every PDU is encrypted.

### 4.4 Downlink routing (D1)

Decide how a message from the gateway finds its way down the tree,
before 4.5 implements forwarding: Selective Source Routing (the
gateway writes the path into the message, -5 5.2.8.3 / 5.2.9 with the
Route Register IE) or routes kept per router. Record the decision in
`doc/architecture.md` (D1).

Done when: D1 is decided and recorded.

### 4.5 Multi-hop

Builds on 4.2 and 4.3; design notes in `doc/stack/mac.md` (Mesh).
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

## 5 Demo node: Thingy:91 X

### 5.1 Identity and lab flashing

An `onrp_identity` module and a lab tool (`lab_flash.sh` /
`onrp_provision.py`): each Thingy gets a 64-bit device ID and a 32-byte PSK_JRC in a
partition that survives a factory reset. The lab tool registers
(ID, PSK, serial) at the cloud's lab registry.

Done when: a Thingy is lab-flashed and appears in the registry.

### 5.2 CoJP join

A `discovery` module on the node (`join_request.c`, `oscore_ctx.c`,
`coap_min.c`, uOSCORE from NCS):
- after the unsecured association, send the Join Request over the
  CoJP endpoint to the backend address;
- retry every 30 s while the claim is pending;
- store the Join Response (like `onrp_provisioning`) and re-associate
  secured (4.3).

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

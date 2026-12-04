# 01 Gateway — status

Details per task: [detail.md](detail.md). `[ ]` open · `[~]` in progress · `[x]` done

## 1 Hardware

- [~] 1.1 Wire DK ↔ Olimex and settle the power path

## 2 Host: the gateway host on the Olimex

- [~] 2.1 Port the gateway host (`firmware/gateway/host`) to the ESP32-PoE-ISO
- [x] 2.2 Replace the EFR link with the OpenNR+ radio link (incl. CoJP relay)
- [x] 2.3 Enrol at the cloud, MQTT over mTLS, status and roster
- [x] 2.4 Network configuration (C2): cloud → host → radio, applied at runtime (bench 2026-11-30: cloud keys taken by the running FT, cluster period 1000 ms on air without a reboot, back to the default, an invalid period refused by the radio; the nodes' part with C1 later)
- [x] 2.5a Join protocol for both sides in `firmware/join`: EDHOC over CoAP, message_3 with the first Join Request (RFC 9668), CoJP codec, join server and pledge cores (2026-12-01, 37 PC tests; doc/join/protocol.md)
- [x] 2.5b Join server on the gateway host (J3, K1): node registry and Long RD IDs in NVS, Local admission (`join open`), join log, `join` dev shell; the `join.*` timers in the configuration (C2) (bench 2026-12-01: a Thingy admitted Local by `join open` and `join start` without the cloud, Long RD ID 0x0100, in the radio's fleet table; a rejoin with joining closed admitted, after `join remove` refused "joining closed", the log holds each decision; 0.9 s of crypto on the host, heap 139 KB lowest)
- [x] 2.5c Remote and Known at the gateway: the host asks the cloud for unknown nodes, the operator approves; Known keys from the cloud (with 3.4d1, 3.4d2; bench 2026-12-01 there)
- [ ] 2.6 Standalone gateway: its own network without a cloud (Local only); Bluetooth admin app later
- [ ] 2.7 Adding a gateway to a cloud (G1): pairing code, approval in the LAN, Known; no claim token on the sticker

## 3 Cloud: single-operator cloud

- [x] 3.1 Strip `cloud/` to one operator: drop tenants, master and the product modules
- [x] 3.2 JRC for OpenNR+: registry, claim approval, Join Response with OpenNR+ parameters (MAC keys, Network ID, Long RD ID; unit tests 2026-11-30; the network configuration beyond the report interval comes with 2.4)
- [x] 3.3 Operator UI: gateways, pending joins, devices, sensor values, LED command, network configuration (registered nodes list built 2026-12-01; joining controls and pending joins with the key 2026-12-01; devices with the inspector — sensor values, charts, events, LED — 2026-12-02; the Network page 2026-12-02 — bench: a cluster period change at the radio 1 s after the save, audited; all 34 MAC keys set reached the radio, applied)
- [x] 3.4a The cloud's own JRC and the PSK go (OSCORE / CoJP code, management requests, PSK columns, the host's CoJP relay); the node registry keyed by EUI-64, the serial optional; approvals and the roster in a registry module of their own (2026-12-01, migration 0005; the lab-registered Thingy kept)
- [x] 3.4b Nodes the gateway admitted reach the cloud: the host reports its registry and join log (MQTT), the cloud keeps them in its node registry, makes the devices and audits the decisions; data from a Local-joined node arrives (bench 2026-12-01: after the host's connect the Thingy committed with its key, Long RD ID and "Local", its device made, the 17 log entries in the join log; its status report stored; `join remove` released it at once, a new Local join 56 s later committed it again as 0x0103, the log entries live)
- [x] 3.4c The network from the cloud: the network's join key and a block of Long RD IDs per gateway in the NetworkConfig; the host takes them (its own key and IDs only standalone, 2.6) (bench 2026-12-01: the host loads the cloud's key 92c92a75… from NVS at boot, NetworkConfig v8 with block 0x0100-0x01FF; the Thingy still pinning the gateway's old key refused it at message_2 in 39 ms; after `join forget` it joined in 56 s, pinned the cloud's key, Long RD ID 0x0104 from the block; a second gateway row got block 2 against the dev database)
- [x] 3.4d Remote and Known (with 2.5c), in two steps:
- [x] 3.4d1 Known and the operator's decisions at the gateway: the roster lists Known, approved and blocked nodes with their key's fingerprint; Known admitted whenever joining is open, blocked refused; a node released or blocked in the cloud leaves the gateway's registry (bench 2026-12-01: "Delete device" took the Thingy out of the gateway's registry 1 s later; registered again by the lab tool it reached the gateway as Known, joined in a Local window (`join start`, 46 s) as Known, 0x0105, the window still open after it (57 s left at host and radio); blocked in the UI it left the registry 1 s later and its next join in an open window was refused "blocked"; the cloud's join log has each step)
- [x] 3.4d2 Remote: the operator opens joining at a gateway or everywhere from the UI (MQTT command), an unknown node waits as pending and is reported, approved in the UI it is admitted (bench 2026-12-01: opened for 600 s through the API, host, radio and the cloud's gateway status had it within 1 s; the unknown Thingy waited as pending 44 s after `join start`, in the cloud with its key's fingerprint e80246e2…; approved, the roster reached the gateway the same second and the node's next Join Request 21 s later was admitted Remote, 0x0106; closed through the API within 1 s; the log has each window with Local / Remote, the audit the operator's open and close)
- [x] 3.4e Large downlinks: the host reassembles MQTT messages over 1 KB (the roster of more than about 60 nodes, a large NetworkConfig); `mqtt.c` split (bench 2026-12-02: a roster of 2245 octets with 45 test nodes arrived in pieces and was decoded whole; host and radio take 48 MAC keys, the cloud sends 34)

## 4 Radio: gateway firmware on the DK

- [x] 4.1 Radio app `firmware/gateway/radio` with the host link
- [x] 4.2 Single-hop MAC in the stack (beacons, association, allocation, data + ACK correction), encrypted from the start
- [x] 4.3a Data path node → radio → host → MQTT → cloud and back: DLC (routing header, segmentation) + CVG (endpoints, sequence numbers) in the stack (bench 2026-11-29: uplink text, report and 100 octets in 5 segments up to the host; its formats were replaced by 4.3c, whose bench test covers the cloud log and the downlink)
- [x] 4.3c The access profile's data plane: DLC service type 2, Delay and Hop-count in the routing header, segmentation in the CVG (service type 2); MCS2 as default (bench 2026-11-30: text, report into the cloud log, 100 octets up in 4 and down in 6 segments)
- [x] 4.3b Join path for pledges without MAC security (bench 2026-11-30: pledge association, CoJP up and down, other endpoints refused, released after 120 s, secured again with the stored keys; the keys from CoJP come with 5.2 / 3.2)
- [x] 4.4 Decide downlink routing (D1): Selective Source Routing, RPL-lite style, flooding down the tree as the fallback (decided by the user 2026-12-02)
- [x] 4.7 Airtime policies, decided by the network: the gateway (the network app) chooses each node's link from its facts, the node follows; dedicated slots, random access for data, always listening — before 4.5 (bench 2026-12-02, third round: the radio's four policies in the cloud; the battery Thingy on `battery` with its allocation of before; the second Thingy, rejoined, on `listening` by its hardware model — no allocation, 27 of 27 TBs by random access answered, three LED downlinks delivered 149–205 ms after the radio queued them; `airtime.listening.length` 5 from the UI; the timetable with priorities in 4.5, detail.md)
- [ ] 4.5 Multi-hop: forming and healing the mesh — the design decided with the user 2026-12-03 (`doc/stack/mesh.md`; architecture E1, L1, H1, F1, Q1, A1): routers appointed by their parent, not every node; no loops; a lost parent said at once, the leaves held; a cell changes its channel without a break; QoS 0 / 1; the stack knows no power source. Simulator first, then boards
  - [x] 4.5a Router mechanics and uplink over hops: the simulator to 64 nodes, FT and PT on one radio planned without collisions (rule T3), forwarding up — line of 5 and grid of 30 report over up to 4 hops, nothing lost (2026-12-03)
  - [x] 4.5b Who routes, and cost: measured link cost, own cost, the parent appoints (the edge first, the two limits), a node without a parent asks — 2026-12-03, simulator
  - [ ] 4.5c-1 Losing and finding a parent: "no route", the loop rules, the hold and its release, "memory full", backups, growing pauses; a router keeps its cell through a new parent (T3 a–c)
  - [ ] 4.5c-2 A better parent: the look around, when to move
  - [ ] 4.5d Downlink, joining and keys over hops: source routes and flooding, the join through routers and open in the whole tree, keys and settings to routers
  - [ ] 4.5e A cell changes its channel without a break
  - [ ] 4.5f QoS 0 / 1 on CVG ARQ, the events' outbox in the node application
  - [ ] 4.5g Boards: Thingy 2 as router, the keys in the settings file and the UI, the bench
- [ ] 4.6 MCS and packet length: range per MCS measured, default from the measurement, MCS / length per link (link adaptation); the part length per link, the MAC SDU cap with it (done with 4.7, 2026-12-02: a policy's `length`); the payload per block (the user 2026-12-02: "definitely too small": 26–28 octets of a 57-octet block at MCS2); **MCS3 with 4-subslot parts the default** (decided by the user 2026-12-03: 180 octets up / 173 down in one block; a door of 8 subslots; built, sim 214/214; benched with 4.10 2026-12-03) — open: range per MCS, power of the longer parts, link adaptation
- [ ] 4.8 Long messages: up to 1500 octets through segmentation (IPv6 MTU), buffer pool, host link, per-class discard timers
- [x] 4.9a Joining announced in the stack: the Joining Information IE (CoJP endpoint) in the Network and Cluster Beacons only while joining is open, plain Association Requests refused while closed, a pledge picks only FTs that announce joining (J1; simulator 2026-12-01: closed after init, a pledge does not even ask; open → associated within 5 s; the window ends by itself; pledges kept and secured nodes unaffected when closing; a refused pledge searches again)
- [x] 4.9b Joining opened at the gateway: `!J` on the host link from the join server's window, the gateway's button (Local, `join.window_s`), `join open`; the radio closes by itself when the time is up (bench 2026-12-01, link version 3: closed after boot, a member still associates; open 1 s after `join open` and after the Olimex button, closed 0.2 s after the admission; a 20 s window closed after 20.0 s; the button's window closed by the radio itself at its end; a radio reset in a 60 s window reopened it for the 55 s left)
- [ ] 4.10 One settings file: what a running network cannot change (decided by the user 2026-12-03: "an open stack has to be dummy proof") — ONE file per network with all settings: the network's (fixed: MCS, part length, door, buffers; initial: Network ID, channel, timings — the cloud can change those), the gateway's (radio, host), the nodes' and their apps'; every build stops without it and checks that the values fit; the cloud keeps no copy (the gateway reports keys, values, ranges); MCS, part length and door leave the runtime configuration, nodes take the network's over the air; the stack's own constants in one header; the other runtime keys get safe ranges (C2 narrowed) — built 2026-12-03 (sim 215/215, cloud 112, all firmwares build with `CONF=dev`, bad files refused); bench 2026-12-03: both Thingys at MCS3 with 4-subslot parts, 180 octets up and 173 down in one segment each, the listening one through the 8-subslot door, diagnostics rounds between 50–52 octets in one block; 4.10b built 2026-12-03: the gateway reports its settings (`!S`, retained `gw/settings`), the cloud shows and checks against them and keeps no copy, channel and report interval the file's unless the operator set them, the MAC's constants in one header (sim 217/217, cloud 116); bench 2026-12-03: the report in the cloud 0.3 s after the broker connect, out-of-range changes refused with the reason, a valid one applied and its running value back in 1 s

## 5 Demo node: Thingy:91 X

- [x] 5.1 Identity and lab registration: EUI-64, a key pair the node makes at the first start, optional serial; the lab tool registers a Known node's public key (reworked 2026-12-01 for K1 with the shared EDHOC / OSCORE library `firmware/join/`; bench 2026-12-01: PSK record converted with the serial kept, key kept across a reset, registered by the tool, same fingerprint in the UI, `id renew` detected as another key)
- [x] 5.2a The pledge's side of the protocol: EDHOC initiator, Join Request, retries, pending, trust on first use (with 2.5a)
- [x] 5.2b Join client on the node: the button / `join start` as join intent, the join thread, keys / Network ID / Long RD ID stored, the network's key pinned (K1), secured restart with its Long RD ID (bench 2026-12-01 with 2.5b: joined in 30 s from the association, 0.1 s of crypto, back as a secured battery child with its Long RD ID, membership kept across a reset, the network's key pinned)
- [x] 5.2c Pledge search over every network that announces joining, the strongest first (J1, with 4.9): the PHY without the Short Network ID filter while searching, the chosen network's ID taken, networks that refused excluded, `join.search_s` (simulator: another network's gateway taken when only it announces joining, the stronger of two, an excluded one skipped; bench 2026-12-01: a Thingy built for network 0x00b0b001 heard the gateway's 0x00dece01 beacons and did not ask while closed, joined it 29 s after `join open` (search pass) + 31 s, Long RD ID 0x0102; as a member its button searched only 0x00dece01 and it was admitted again)
- [x] 5.3 Sensor app: reports, events, LED by downlink (2026-12-02; no gas resistance until a BME688 driver; doc/node/sensor-app.md)
- [x] 5.4 Demo messages in `proto/` (2026-12-02)
- [x] 5.5 Rekey by Key Index; removing a node changes the network keys (K2) (bench 2026-12-02, switch and grace 60 s: the Thingy took the next pair 28 s after "Change network keys", the cloud switched 34 s in as it reported it, the old pair went 60 s later, its reports went on with nothing resent; released, it got no pair, the rekey switched 4 s later, it lost the network 31 s after the old pair went and its requests then failed the MIC; open: a member's way back after a missed rekey, detail.md)

## 6 End to end

- [ ] 6.1 Fresh Thingy → join approved → data over two hops, 24 h run, results documented
- [x] 6.2 Diagnostics on command (decided by the user 2026-12-02): the operator turns them on for the complete network for a time; every gateway (host, radio) and every node reports all it has every interval until then; the cloud keeps them 7 days, JSON download (bench 2026-12-02, 10 min every 30 s: 20 rounds of every device, complete; a node's round in one message, 48–52 octets between full rounds of 165–205 — 2.6 transport blocks a round, was 10)
- [ ] 6.3 The web UI for developers (the user 2026-12-03: "made for very technical people, not nice, not user friendly") — for OpenNR+ developers who know neither the stack nor OpenNR+, their base for tests and own products; first screen: the network's statistics; mockups first; a light look of its own, not the current brand; English only. On the mockups: Nodes and Gateways as sections, as much information as we have; diagnostics live only (nothing stored, no download — replaces 6.2's 7 days and JSON), On / Off without a time, the interval a setting
  - [x] 6.3a The base: the mockup's look, sidebar, routes, English only, the old brand and pages gone
  - [x] 6.3b Diagnostics live and On / Off: interval in the settings file (host reports it), the cloud keeps the latest round in memory and pushes it, table and export gone — built 2026-12-03; on, interval and off tried on the bench with the running firmware; bench with the host flashed 2026-12-03: it reports `diag.interval_s` 30 (10–3600), 5 and 4000 refused with the reason, on: all four devices live within 25 s, off: none reports
  - [x] 6.3c Nodes: list, one node (always and live), adding (three ways, register by the operator, block, join log)
  - [x] 6.3d Gateways: list, one gateway (always, live, the beacons field by field), adding (claim)
  - [x] 6.3e Network: Overview, Mesh, Traffic, Airtime, Settings, Security, Diagnostics
  - [x] 6.3f Home and Problems

## 7 Software update (added 2026-12-02)

- [ ] 7.1 Node OTA over the mesh (O1, R2, M1): signed image from the cloud, each block once per hop, repair by unicast, two-phase commit — after 4.5, 4.6, 4.7, 4.8
- [ ] 7.2 Gateway update: host and radio from the cloud, rollback on a failed boot
- [ ] 7.3 Decide how a modem firmware update reaches the devices (`mfw-nr+` is never in the repo)

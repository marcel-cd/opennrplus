# OpenNR+ documentation

All documentation of the monorepo lives in this folder. Component
READMEs (`firmware/*/`, `proto/`, `hardware/*/`) only say what their
folder contains; the CLAUDE.md files hold the working rules.

```
doc/
├── README.md               this index
├── architecture.md         design and decisions
├── security.md             CRA / EN 18031 requirements and how OpenNR+ meets them
├── gateway/                gateway (host + radio)
│   ├── bom-stock.md
│   ├── hardware.md
│   ├── host-link.md
│   └── layout.md
├── cloud/                  cloud: the join, the network configuration
│   ├── cojp.md
│   └── network-config.md
├── join/                   the join security library (EDHOC, OSCORE)
│   └── library.md
├── node/                   node firmware (nRF9151): identity, tools, measurements
│   ├── identity.md
│   ├── pingpong.md
│   └── power.md
├── stack/                  the stack: MAC, DLC/CVG, simulator
│   ├── diagnostics.md
│   ├── dlc.md
│   ├── mac.md
│   ├── mesh.md
│   └── sim.md
├── plans/                  numbered plans, one folder each
│   └── 01_gateway/
│       ├── status.md       steps and tasks, one line each, with state
│       └── detail.md       the description of every task
└── private/                local only, gitignored — not in the repository
```

| Document | Content |
|---|---|
| [architecture.md](architecture.md) | Goals, decisions, layers, Orchestra / RPL-lite mapped onto ETSI Release 2, physical numbers, open items |
| [security.md](security.md) | Living map of the EU cybersecurity requirements (CRA Annex I, RED / EN 18031) to the OpenNR+ design, with state; the join in one picture (J1–J3, K1, K2) |
| [cloud/network-config.md](cloud/network-config.md) | The network configuration cloud → gateway → radio (C2): the retained `NetworkConfig`, the admin API to change it, the bench test |
| [cloud/cojp.md](cloud/cojp.md) | The CoJP join, cloud side: the way of a Join Request, OSCORE keys and identities, claim states, the Join Response with the OpenNR+ parameters (keys, Network ID, Long RD ID) |
| [gateway/hardware.md](gateway/hardware.md) | Gateway board rev A (KiCad): blocks, decisions, power, ESP32-S3 and nRF9151 pin maps, nRF update path, mikroBUS LTE add-on, antennas (positions, DECT / LTE isolation, LTE band lock), bill of materials (rules, sources, changed parts), checks before production |
| [gateway/bom-stock.md](gateway/bom-stock.md) | Gateway board rev A: stock snapshot of the BOM parts at Mouser and DigiKey (dated), parts in stock at neither |
| [gateway/join-server.md](gateway/join-server.md) | The join server on the gateway host (plan 2.5): the network's join key, the node registry and Long RD IDs, Local admission, the join log, the `join` dev shell, memory |
| [gateway/host-link.md](gateway/host-link.md) | UART link host ↔ radio: SLIP framing, CRC, versions, heartbeat, the `!F` network configuration, `M` / `D` with the CVG endpoint, node identity (fleet table, pseudo EUI-64) |
| [gateway/layout.md](gateway/layout.md) | Gateway board rev A layout: PCBWay stack-up and rules, net classes, placement, routing done (GND planes, 3V3 as tracks, RF, USB, Ethernet per WIZnet guide), what is left for manual routing |
| [join/protocol.md](join/protocol.md) | The join on the air: EDHOC over CoAP, message_3 with the first Join Request (RFC 9668), CoJP over OSCORE; sizes, timers, the join server's sessions and the pledge's states |
| [join/library.md](join/library.md) | The join security library shared by node and gateway (`firmware/join/`): EDHOC method 3 / suite 2 with trust on first use, OSCORE, CoAP, CBOR on the PSA crypto API; message driven; tests against RFC 9529 and RFC 8613 |
| [node/identity.md](node/identity.md) | The node's identity (EUI-64, a key pair it makes itself, optional serial): storage, the key fingerprint, the `id` shell, the lab tool that registers Known nodes' public keys, the temporary Long RD ID, bench test 5.1 |
| [node/join.md](node/join.md) | The node's join client (plan 5.2): the button as join intent, EDHOC and CoJP over the join link, trust on first use, what a join stores, the `join` shell, bench test 2.5 / 5.2 |
| [node/sensor-app.md](node/sensor-app.md) | The demo node's application (plan 5.3): sensor reports, button and motion events, the RGB LED, the report interval from the Join Response |
| [node/pingpong.md](node/pingpong.md) | The `pp` tool: ping-pong and beacon mode (time sync with the correction in the ACK) — timing, commands, packet format, results |
| [node/power.md](node/power.md) | Power measurements: setup, measurement builds (`MEAS=…`), results, conclusion on the DECT NR+ current of the nRF9151 |
| [stack/diagnostics.md](stack/diagnostics.md) | Diagnostics on command (plan 6.2): the operator's command with a time, the sections every device sends each round (node, radio, host), their paths, the cloud's rows, API and download |
| [stack/dlc.md](stack/dlc.md) | DLC / CVG (4.3a): what goes over the air per layer, field layouts as built, the choices with their clauses, endpoint numbers, payload limits, segmentation and its timing, the old wrapper's fields, counters, bench test 4.3a |
| [stack/mac.md](stack/mac.md) | Single-hop MAC: steps 4.2a–f, frame layout, parameters, association, data on the allocation with HARQ, T2 implementation, link HPC, keep-alive, HARQ fast path, bench tests |
| [stack/mesh.md](stack/mesh.md) | The mesh (plan 4.5), the design decided 2026-12-03, not built: who routes, how a network comes up, loops, a lost parent, backups, a better parent, restarts, joining and keys over several hops, the settings, the simulator scenarios |
| [stack/settings.md](stack/settings.md) | The settings file (plan 4.10): one file per network for every firmware, its parts, fixed versus initial settings, safe ranges, what the build checks |
| [stack/sim.md](stack/sim.md) | The simulator: run it, write a scenario, what the channel model does and does not |
| [plans/01_gateway/](plans/01_gateway/status.md) | Plan: demo gateway (nRF9151 DK + Olimex ESP32-PoE-ISO), single-operator cloud with the CoJP join server, Thingy:91 X nodes and a router; one and two hops, end to end |

Conventions:

- One topic folder per area (`node/`, later `gateway/`, `proto/`,
  `hardware/`, …). New documents go into the matching folder, and
  into the table above.
- Plans: `plans/NN_name/` with `status.md` (steps and one-line tasks
  with IDs and state) and `detail.md` (one section per task ID: what,
  how, done when). The state is kept in `status.md` only.
- File names lowercase with hyphens, no spaces.
- Measurement and research results carry their date.

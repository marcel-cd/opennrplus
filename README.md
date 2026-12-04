# OpenNR+

An open-source mesh network for **DECT NR+** (ETSI TS 103 636,
DECT-2020 NR), written for Zephyr on the Nordic nRF91x1 family.

- **Standard:** MAC (TS 103 636-4) and DLC/convergence layer
  (TS 103 636-5) built to **Release 2** from the start — the message
  formats and procedures are the spec's, bit for bit.
- **Scheduling and routing:** Orchestra-style deterministic slot
  allocation and RPL-lite-style routing, implemented inside what the
  spec leaves to the implementation (the router's resource allocation
  policy, route cost, Selective Source Routing). Own implementation —
  no Contiki-NG code.
- **No IP over the mesh:** applications exchange framed messages
  (nanopb envelopes) through a small, Bluetooth-host-style API.
- **Radio:** Nordic's PHY-only DECT NR+ modem firmware; the modem does
  the microsecond timing, the stack schedules operations ahead in
  modem time.

Status: **bring-up.** The PHY layer and a ping-pong test app exist;
the MAC does not yet.

## Layout

One repository for everything: the node firmware, the gateway, the
shared mesh stack, the schema and the gateway hardware. A change that
touches several of them is one commit.

| Path | What |
|---|---|
| `firmware/stack/` | Zephyr module: the mesh itself (PHY layer → MAC → DLC/routing → API), shared by node and gateway radio |
| `firmware/tybus/` | Zephyr module: event bus + table-driven state machines used by the apps |
| `firmware/conf/` | The settings files: one per network, every firmware is built with it (`CONF=<name>`; `doc/stack/settings.org`) |
| `firmware/node/` | Node firmware (Zephyr, nRF9151) |
| `firmware/gateway/` | Gateway firmware: `host/` (ESP-IDF, ESP32) + `radio/` (Zephyr, nRF9151 DK: PHY + host link; MAC / mesh root to come) |
| `cloud/` | Cloud (Node.js / TypeScript): gateway enrolment, CoJP join server, MQTT ingress, operator UI; single operator, one network |
| `proto/` | Protobuf schema (nanopb) shared by node, gateway and backend — not started |
| `hardware/gateway/` | Gateway hardware: wiring of the first gateway (nRF9151 DK + Olimex) and the custom board (KiCad), one folder per revision (`revA/`) |
| `doc/` | All documentation — architecture, node tools and measurements; index in `doc/README.org` |

No submodules. Each firmware builds from its own directory with
`make …`, the cloud with `pnpm …`; its README / CLAUDE.md has the
details.

## Hardware

- nRF9151 DK and Thingy:91 X (both nRF9151). The original Thingy:91
  (nRF9160) cannot run DECT NR+.
- The DECT NR+ **PHY** modem firmware (`mfw-nr+-phy_nrf91x1_*`) from
  Nordic Semiconductor. It is not public — ask Nordic sales — and its
  licence forbids open distribution, so it is not in this repository
  (`.gitignore` keeps it out).

## Toolchain

nRF Connect SDK 3.3.0, Zephyr SDK 0.17.4. Paths are set in each
firmware's `Makefile` and can be overridden in a gitignored
`.makelocal`.

## Licence

Apache-2.0 (`LICENSE`, `NOTICE`). Source files carry
`SPDX-License-Identifier: Apache-2.0` and the copyright line
`SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>`.

Before operating a radio: DECT NR+ uses regulated spectrum. Check the
carrier, TX power and channel-access rules for your country (EU:
ETSI EN 301 406-2).

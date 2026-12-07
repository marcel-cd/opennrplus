# CLAUDE.md — OpenNR+ gateway

Gateway firmware: `host/` (ESP-IDF 6.0, classic ESP32) bridges the
mesh to the cloud's MQTT broker; `radio/` (Zephyr / NCS 3.3.0, nRF9151
DK) runs the stack's node as the mesh's sink (`<onrp/node.h>`: radio,
FT, data service) and the link to the host.
The link between them: `doc/gateway/host-link.org` — change code and
spec together. The monorepo rules in `../../CLAUDE.md` apply.

**Trust the code over any doc** — `host/main/app/app.c` is the
authoritative wiring of what's compiled in.

## Build

```bash
cd firmware/gateway
make host-build  CONF=dev   # first run configures (target esp32)
make radio-build CONF=dev   # first run configures (nrf9151dk/nrf9151/ns)
make help
```

`CONF` names the settings file, `firmware/conf/<name>.conf` (plan 4.10,
doc/stack/settings.org; or `CONF := dev` in `.makelocal`): no build
without one. The host takes a changed file only with `make host-config`
(ESP-IDF keeps its sdkconfig; the build says so).

The DK's J-Link serial goes into `.makelocal` (`RADIO_JLINK_SERIAL`,
gitignored). The radio's shell is on VCOM0 (`make radio-monitor`):
`link stats | cfg | fleet | test`, `mac status | children | release |
move | send | send-q1 | cfg | set` (`mac move [channel]`: the cell changes
its channel without a break, plan 4.5e; `mac send-q1`: with QoS 1, plan
4.5f) (the FT, started by a complete `!F`, keys from it;
`mac send <long_id|eui64> <text>` / `send-len` send data to a child
through DLC + CVG; data from children goes to the host as `M` frames,
`D` frames from the host go down — layouts in doc/stack/dlc.org and
doc/gateway/host-link.org, link version 2: flash radio and host
together; a pledge — a child without MAC security, "Join path" in
doc/stack/mac.org — gets `P` frames and the CoJP endpoint only, and
`mac send` to it uses that). The host's dev shell has
`radio-link`, `radio-net`, `radio-supervise`, `radio-reset`, and
`join` (open / close / nodes / remove / log): the join server on the
host (`modules/join_server`, plan 2.5, doc/gateway/join-server.org) —
pledges' CoJP messages go to it, not to the cloud. Its window (`join
open` or the Olimex button BUT1) reaches the radio as `!J` (plan 4.9,
link version 3; version 4 adds `!K`, the MAC key pairs by Key Index of
a rekey, plan 5.5; version 5 `!A`, the airtime policies, plan 4.7;
version 6 `?D` / `!D`, the diagnostics, plan 6.2; version 7 `!S`, what
the radio was built with, plan 4.10b; version 8 `!C` / `!S` as numbered
protobuf settings, `onrp.cfg.MacConfig`, and `!A` with each policy's id,
plan 4.5d-3a; version 9 QoS 1: `M` / `D` on the endpoint 0x1C72, plan
4.5f; version 10 frames of up to 1536 octets — a message of 1500, plan
4.8): only then do the beacons announce joining and the FT
take pledges (`mac status`: `joining open, … s left`). The operator
opens joining from the UI too (Remote, plan 3.4d2: `tb/<gw>/join/cmd`,
an unknown node waits as pending until approved); `join close` closes
both. The
radio's network (`!F`) and MAC configuration (`!C`) come from the
cloud's retained `NetworkConfig` (`modules/net_config`,
doc/cloud/network-config.org); `radio-net set` is for a bench without
cloud and is replaced by the next `NetworkConfig`.

## Hardware

| Board | Notes |
|---|---|
| Olimex ESP32-PoE-ISO, WROOM-32D (now) | 4 MB flash, no PSRAM. Ethernet: internal EMAC + LAN8710A. Radio UART + nRF reset on UEXT. |
| Olimex ESP32-POE2 (next) | WROVER-E, 8 MB PSRAM; GPIO16/17 are PSRAM — the radio pin plan changes. |
| nRF9151 DK | Radio. uart1 on Arduino D2/D3/D6/D7, VDD_GPIO 3.3 V. |

Wiring and power: `hardware/gateway/README.org`. Pins in code:
`host/main/radio_pins.h` (Kconfig defaults) and the Ethernet menu in
`host/main/Kconfig.projbuild`.

## Rules

- **Never commit, never flash** without an explicit per-action
  instruction in the immediately preceding user message
  (`make host-flash`, radio flashing). The user flashes.
- **Never `make MODE=release host-flash` on a dev board** — the first
  flash burns eFuses (flash encryption, secure boot), one way.
- **Switching MODE needs a fresh sdkconfig**: `make host-distclean`
  first (idf.py fullclean keeps `host/sdkconfig`).
- **Dev shell: `make host-shell` (picocom), not `host-monitor`** —
  idf.py monitor mangles linenoise. Exit picocom with Ctrl-A Ctrl-X.
- **Cloud wire is the `_001` generation**: MQTT topic root `tb/`, the
  `proto/*_001` envelopes (protobuf `onrp.*`, append-only). The radio
  link is SLIP framing as specified in `doc/gateway/host-link.org`
  (CRC, versions, heartbeat, `!F`, Long RD IDs); both sides follow
  that spec.
- **Supervision resets the radio** after 3 missed heartbeats. While
  debugging the radio (halted in a debugger), run `radio-supervise off`
  in the host shell first.
- **The modem firmware (`mfw-nr+*`) never goes into the tree**;
  `make radio-modem-flash` takes it from the repo root or ~/Downloads.
- **Without PSRAM, RAM is tight**: Wi-Fi and BLE stay off; no new
  large static buffers without checking `make host-size`. A node's
  message (up to 1500 octets) is a callback field in the cloud envelopes:
  encode it from, decode it into the link frame (`mesh_relay.c`,
  `mesh_down.c`) — never a static field of that size.
- Licence header on every source file: `SPDX-License-Identifier:
  Apache-2.0` plus the copyright line `SPDX-FileCopyrightText:
  Copyright 2026 Marcel Graber <marcel@clever.design>`. Docs only in
  `doc/`.
- tybus pattern as in the node: `static const` tables, cross-module
  events in `host/main/bus/events.h`.

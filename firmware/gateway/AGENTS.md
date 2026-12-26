# AGENTS.md — OpenNR+ gateway

Gateway firmware: `host/` (ESP-IDF 6.1.1, the ESP32 or rev A's ESP32-S3) bridges the
mesh to the cloud's MQTT broker; `radio/` (Zephyr / NCS 3.4.3, nRF9151
DK) runs the stack's node as the mesh's sink (`<onrp/node.h>`: radio,
FT, data service) and the link to the host.
The link between them: `doc/gateway/host-link.org` — change code and
spec together. The monorepo rules in `../../AGENTS.md` apply.

**Trust the code over any doc** — `host/main/app/app.c` is the
authoritative wiring of what's compiled in.

## Build

```bash
cd firmware/gateway
make setup                  # the tools, once (setup folder, ~/.opennrplus)
make host-build  CONF=dev   # first run configures (target esp32)
make radio-build CONF=dev   # first run configures (nrf9151dk/nrf9151/ns)
make radio-build CONF=dev BOARD=reva   # the gateway board, rev A (opennrplus_gateway/nrf9151/ns)
make host-build  CONF=dev BOARD=reva   # its host (target esp32s3; a board change configures anew)
make help
```

`make flash` flashes both with a release's images from GitHub, without a
build (`make setup-flash`: esptool and nrfutil only); a release has a set
for each board (`onrp-gateway-<version>-olimex|reva`, `RELEASE_BOARD`).
Where esptool cannot put the host into its bootloader (rev A's CP2105 in
GPIO mode) `release/host_boot.sh` asks for BOOT and RESET by hand. `RELEASE` in the
Makefile is the version that goes with the tree: `make release` builds its
archive from the last commit (`release/build.sh`, always dev.conf and
MODE=dev), `make flash IMAGES=<folder>` tries it on the bench. On GitHub
a pushed tag `gateway/<version>` builds the same and puts it on the release
(`.github/workflows/gateway-release.yml`, the secret `RADIO_SIGN_KEY`) —
the tag is the user's, by hand. Raise `RELEASE` in the commit a new release
is built from: the workflow refuses a tag that differs from it.

`CONF` names the settings file, `firmware/conf/<name>.conf`
(doc/stack/settings.org; or `CONF := dev` in `.makelocal`): no build
without one. The host takes a changed file only with `make host-config`
(ESP-IDF keeps its sdkconfig; the build says so).

The DK's J-Link serial goes into `.makelocal` (`RADIO_JLINK_SERIAL`,
gitignored). The radio's shell is on VCOM0 (`make radio-monitor`):
`update` (the node update it gives: control element and CDD number, the
child served with its offset and rate, the ones waiting their turn, the
transfer slot's TBs, the host link's reads; `gw_update_shell.c`),
`link stats | cfg | fleet | test`, `mac status | children | release |
move | send | send-q1 | cfg | set` (`mac status` ends with the data
service's send buffers in use: for whom, how far, how long they wait;
`mac children` shows under each child its DL TB, what is queued, how it
listens and its transfer slot;
`mac move [channel]`: the cell changes
its channel without a break; `mac send-q1`: with QoS 1) (the FT, started once the host gave both a usable `!F` — keys from
it — and the whole MAC configuration, `!C`; `mac status` and `link cfg` say
which one is missing;
`mac send <long_id|eui64> <text>` / `send-len` send data to a child
through DLC + CVG; data from children goes to the host as `M` frames,
`D` frames from the host go down — layouts in doc/stack/dlc.org and
doc/gateway/host-link.org, link version 2: flash radio and host
together; a pledge — a child without MAC security, "Join path" in
doc/stack/mac.org — gets `P` frames and the CoJP endpoint only, and
`mac send` to it uses that). The host's dev shell has
`radio-link`, `radio-net`, `radio-supervise`, `radio-reset`, and
`join` (open / close / nodes / remove / log): the join server on the
host (`modules/join_server`, doc/gateway/join-server.org) —
pledges' CoJP messages go to it, not to the cloud. Its window (`join
open` or the Olimex button BUT1) reaches the radio as `!J` (link
version 3; version 4 adds `!K`, the MAC key pairs by Key Index of
a rekey; version 5 `!A`, the airtime profiles; version 6 `?D` / `!D`,
the diagnostics; version 7 `!S`, what the radio was built with; version 8 `!C` / `!S` as numbered
protobuf settings, `onrp.cfg.MacConfig`, and `!A` with each profile's id;
version 9 QoS 1: `M` / `D` on the endpoint 0x1C72; version 10 frames of
up to 1536 octets — a message of 1500; version 11 `!C` as the whole MAC configuration, the radio has none of
its own; version 12 `U`, the node update's file and control: the host keeps the files in its `update` partition, `modules/update`,
the radio is the first parent, `modules/mac/gw_update.c`; version 13 `M` /
`D` on the app's own endpoint 0x1C74 / 0x1C75 — the host passes those
unread to `tb/<gw>/dev/<eui64>/app` and takes a command's `app_message`
down, `doc/cloud/app-messages.org`; version 14 `M` with the message's hops
and delay, and `Q` / `R`: a message to a node with a reference and what
became of it): only then do the beacons announce joining and the FT
take pledges (`mac status`: `joining open, … s left`). The operator
opens joining from the UI too (Remote: `tb/<gw>/join/cmd`,
an unknown node waits as pending until approved); `join close` closes
both. The
network lives in its gateway (J3, doc/gateway/network-owner.org): the
host makes it at its first start (`modules/net_config`,
`net_config_make.c`) and keeps it; from the cloud's retained
`NetworkConfig` it takes by its role (`radio/role`): an owner the
settings and the key change requests, a follower another gateway's
whole network, RESTORE a dead gateway's network as its own. The owner
runs the key changes (K2, `net_config_rekey*.c`; dev shell `net`, `net
rekey`) and publishes `NetworkState` retained on
`tb/<gw>/network/state`. The setup page shows the network and its
nodes, removes one, changes the keys, downloads and restores the backup
(`modules/backup`) and the app messages (`modules/app_msgs`).
`radio-net set` is for a bench.

The host is the master of the MAC configuration (rule C2): it holds the
starting values (the settings file's `CONFIG_ONRP_CFG_*`, which the
radio's build does not take), puts the cloud's changes on top in one
place (`modules/net_config/net_config_cfg.c`; the join server takes it
from there) and sends the radio every field as `!C` — always, also
without a cloud. The radio keeps its MAC down without it; a field the
host's firmware does not know yet it takes from its own build, and
`mac status` names it (update the host). The link's heartbeat period
and frame size are no settings: constants next to the link version (the
radio's `link.h`, the host's `slip_bridge.h`). `make host-test` checks that path too (`t_cfg`,
`t_initial`: they need the host built).

## Cloud

A gateway without a certificate says hello to a cloud until an operator
adds it there (G1, `doc/cloud/gateways.org`; `host/main/cloud/`:
`hello*.c`, `discover.c`): the address from a pairing code first, then
`CONFIG_ONRP_CLOUD_URL` (a maker's), then the cloud that announces
`_opennrplus._tcp` in the LAN. The answer brings its certificate and its
code (`identity_get_code()`: the root of its topics; never built in).
Shell: `cloud` (state, fingerprint, code, its cloud), `cloud check`,
`cloud forget`, `cloud pair <address> <code>`, `cloud accept <address>`.
Whoever adds a gateway gets its network's keys: one that belongs to no cloud
and has nodes (`join_registry_is_empty()`) only notes a cloud found in the
LAN (`hello_offer.c`) until a person accepts its address.

BUT1 held for 3 s opens the setup page (`modules/setup_page`,
`http://onrp-gw-xxxxxx.local/`) for ten minutes: plain HTTP, no login. It
answers only requests to the gateway's own address or name
(`page_guard.c`), and a POST changes nothing by itself: it leaves one
action that waits for 3 to 5 short presses, the number shown only to the
browser that asked (`setup_page_ask()`, `page_confirm.c`): a stranger's
action that waits instead of the user's is not confirmed. A new form goes
the same way. One short press alone opens joining. A connection has 30 s
(`page_conn.c`). Never log a pairing code or a passphrase.

Once added, the gateway asks its cloud where it stands (`hello_check()`,
`cloud/standing.c`: three failed broker connections, a minute after
start, daily): not listed there any more, it forgets and says
hello again; the same certificate with another broker or code: it stores
those and connects again (`enrol_store.c`). It keeps the CA of the cloud that added it and takes
certificates from that one only (`enrol_pin.c`) until a person lets it go
(Disconnect, `cloud forget`, a pairing code). Every forget publishes
`CLOUD_EVENT_FORGOTTEN`: a module that holds anything of the cloud's
clears it there (device_roster, join_server, mqtt); an owner keeps its
network, registry, join records and log, a follower forgets the network
it followed (`NETCFG_EVENT_LEFT`) and makes its own. A board whose cloud
put a new board in its place answers REPLACED to its hello: with a proof
of the pinned CA over its key, Network ID and the hello's random nonce
(`enrol_pin_replaced()`) it forgets the cloud and its network goes as a
follower's (`net_config_leave()`); without one nothing goes.
Native tests of that logic: `make host-test`.

The join servers of a network share each member's join record through the
cloud (doc/gateway/join-server.org): the join server sends a
member changes and new keys over the OSCORE context of its join, so every
node report carries that record (`join_report.c`), and a gateway that hears
a member it has no record of asks the cloud for it (`JoinNode` NEED →
`JoinCommand.record`; `join_need.c`, `join_import.c`). Each gateway numbers
its updates `(counter << 8) | block` (`join_ssn.c`); a gateway of a cloud
sends none without a broker session; a node that answers none waits until
it is heard again (`join_ask.c`). Never log a join record. Native tests:
`make host-test` (`t_ssn`, `t_ask`; `t_osc` needs the host built).

## The gateway's update

One file updates a gateway (rule U1, `doc/gateway/update.org`): the
host's image with the radio's MCUboot image inside. `modules/radio_image`
keeps the radio at that image: at a cold start, and when the carried
image's hash is not the one in NVS (`radio/img`), it resets the radio
before the host link takes UART2, asks MCUboot's serial recovery (it
waits 500 ms after every reset) for slot 0's hash and uploads its own
copy when they differ (SMP over serial: `smp_frame.c`, `smp_cbor.c`; the
hash from the image's TLVs: `mcuboot_tlv.c`). Only a build given
`idf.py -DRADIO_IMAGE=<zephyr.signed.bin>` carries one (CMake refuses a
file without MCUboot's header and keeps the value cached:
`-DRADIO_IMAGE=` builds without one again); without it the radio is left
alone. `modules/gw_image` writes an image from `tb/<gw>/gw/image` into
the other OTA slot and restarts into it. The new image is on trial
(`CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`; the bootloader comes by cable):
good once its radio check passed, the host link is up with this link
version and the broker took its session; else, after 10 min, it writes
why into `gw/ota_why` and the old image runs again and reports it. Every
step goes out as a `TYPE_OTA_PROGRESS` event. Native tests: `t_smp`,
`t_cbor`, `t_tlv`, `t_head`.

## Hardware

| Board | Notes |
|---|---|
| Olimex ESP32-POE-WROVER, WROVER-E | 4 MB flash, 8 MB PSRAM (on). Ethernet: internal EMAC + LAN8710A, clock out of GPIO0. Radio UART + nRF reset on UEXT; CTS on GPIO33 (GPIO16/17 are the PSRAM's). |
| nRF9151 DK | Radio. uart1 on Arduino D2/D3/D6/D7, VDD_GPIO 3.3 V. |
| OpenNR+ gateway board, rev A (`BOARD=reva`) | ESP32-S3-WROOM-1U-N16R8 host (16 MB flash, octal PSRAM; W5500 Ethernet on SPI2, `eth_w5500.c`) and nRF9151 radio on one board. Host: the target decides the board (`host/main/Kconfig.board`: pins, `ONRP_GW_BOARD_REVA`; `sdkconfig.defaults.<target>`; one `dependencies.lock.<target>` each); the radio's reset is high-active. Radio: Zephyr board `radio/boards/opennrplus_gateway/` (pins in its `_common.dtsi`), MCUboot `sysbuild/mcuboot_opennrplus_gateway.overlay`; SWD on the TC2030 (an external J-Link). Host port and radio console: the CP2105's first and second port; a new CP2105's ECI is in GPIO mode (no DTR): esptool cannot enter download mode until it is set to modem mode (doc/gateway/hardware.org, "CP2105"); until then `make` asks for BOOT and RESET by hand (`release/host_boot.sh`). |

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
  `make radio-modem-flash` (J-Link) and `make radio-modem-update` (the
  radio's console, its `modem_update`) take it from the repo root or
  ~/Downloads.
- **RAM**: the PSRAM is part of the heap (blocks under 4 KiB stay
  internal); internal RAM is still the scarce one: no new large static
  buffers without checking `make host-size`. A node's
  message (up to 1500 octets) is a callback field in the cloud envelopes:
  encode it from, decode it into the link frame (`mesh_relay.c`,
  `mesh_down.c`) — never a static field of that size.
- Licence header on every source file: `SPDX-License-Identifier:
  Apache-2.0` plus the copyright line `SPDX-FileCopyrightText:
  Copyright 2026 Marcel Graber <marcel.graber@gmail.com>`. Docs only in
  `doc/`.
- tybus pattern as in the node: `static const` tables, cross-module
  events in `host/main/bus/events.h`.

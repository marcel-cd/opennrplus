# AGENTS.md — OpenNR+ node

Node firmware (Zephyr, NCS 3.3.0) for nRF9151: nRF9151 DK and
Thingy:91 X. It runs the stack's node (`<onrp/node.h>`: radio, MAC,
data service, keys) with the demo sensor app, the join client and the
measurement tool (ping-pong) on top: the project's own node, built as
every node app is (`apps/app.mk`, `apps/app.cmake`, `apps/node.conf`,
`apps/boards/`). The monorepo rules in `../../AGENTS.md` apply (no
commits / no flashing without an explicit ask, the modem firmware never
goes into git).

## Build

```bash
cd firmware/node
make setup                      # the tools, once (setup folder, ~/.opennrplus)
make config BOARD=dk CONF=dev   # pristine; BOARD=thingy for the Thingy:91 X
make build  BOARD=dk CONF=dev   # incremental
make flash-all                  # every JLINK_SERIAL_dk* / JLINK_SERIAL_thingy* in .makelocal
make help
```

`CONF` names the settings file, `firmware/conf/<name>.conf` (plan 4.10,
doc/stack/settings.org; or `CONF := dev` in `.makelocal`): no build
without one. A node takes the network's MCS, part length and door from
its FT; its part of the file is its own and its apps' settings.

The PHY power profile: the node sets its own at each start (a member
standby with LBT, the sink immediate); each ping-pong role sets its own
when it starts (ft / pong: immediate; pt / ping: standby without LBT),
`pp set mode` overrides it; idle after boot the build's
(`CONFIG_ONRP_NODE_PROFILE_*`, what `MEAS=idle` measures). The node
brings the radio up (the nrf91 backend, `app_phy()` in `app/app.c`).

Builds land in `build-dk/` and `build-thingy/`. Probe serials and
serial ports go in a gitignored `.makelocal` (see the Makefile header).

Both boards run MCUboot (plan 7.1a, doc/node/update.org): the image is
signed with `SIGN_KEY` (default `firmware/keys/node-mcuboot.pem`, made on
the first `make config`, never in git; a board takes only images signed
with the key its MCUboot was built with). The version is `app/VERSION`,
the hardware model `CONFIG_ONRP_NODE_HW_MODEL` and, in the signed image,
TLV 0xa0 from `app/boards/<board>.conf` (the build checks they agree).

## MAC keys and autostart (bench)

```
mac keys <cipher> <integrity>   once per board, as in the gateway's !F (32 hex
                                digits each, optional 0x): stored in flash,
                                printed back as key check values (KCV) only
mac keys                        KCVs, stored or not, autostart
mac keys clear                  delete the keys (flash and RAM), after `mac stop`
mac auto on|off                 start the PT at boot with the stored keys; without a network look for one (default on)
mac power battery|mains|default Power Const in its Association Request; the gateway's airtime profile decides its link from it (plan 4.7)
mac route on|off                the node may route (plan 4.5g): its PT and an FT on the radio's multiplexer, from the next restart (CONFIG_ONRP_NODE_ROUTING)
mac ignore <Long RD ID>|off     development: an FT this node never takes as its parent (boards on one desk all hear each other)
mac move [channel]              a router's cell changes its channel without a break (plan 4.5e); no channel: the quietest other one
mac send-q1 <text>              to the backend with QoS 1 (plan 4.5f): repeated until the gateway's radio confirmed it
mac event                       as a short press of the button: an event through the outbox (bench)
mac send-len <n>                n generated octets to the backend, up to 1500 (plan 4.8: in CVG segments)
mac report [n]                  a status report Envelope; n: padded to n octets with a field every reader skips — a long message the host and the backend take (bench)
mac status                      … last line: keys (KCV) and autostart
```

After each reset the node logs `autostart: PT with stored keys (KCV
…/…)` and starts the PT as `mac pt start` does. `mac stop` before `pp
…` (refused while the MAC runs), `mac ft start` or `radio gap`. Never
echo or log the keys. Storage: Zephyr settings on NVS in the
`settings_storage` partition (DK internal flash, Thingy external flash),
`CONFIG_ONRP_NODE_MAC_STORE`: the stack's node keeps `mac/keys` and
`mac/cost` (`CONFIG_ONRP_NODE_STORE`; and `mac/cfg`, the network's settings from the
join server; the update's `upd/key`, `upd/file`, `upd/took`), this app `app/auto`, `app/power`, `app/route` and
`app/ignore`, the sensor app's events' outbox `ob/meta` and `ob/e/<n>`
(doc/node/sensor-app.org). Details: doc/stack/mac.org, "Bench setup".

`mac pt pledge` starts the PT without keys instead (4.3b): a join link
without MAC security that carries the CoJP endpoint only (`mac send`
uses it then). Never let anything but the join client trust what comes
over it. doc/stack/mac.org, "Join path".

## Identity and lab tool (5.1)

```
id                     EUI-64, key fingerprint, serial, hardware model
id pub                 the public key (no secret)
id serial <DNR-...>    set the serial, once
id renew <eui64>       a new key pair: a new device to the network
```

The node makes its P-256 key pair at the first start (`firmware/join`
crypto, nrf_oberon); the private key is never printed or logged.
`tools/lab/onrp_provision.py` registers a Known node's public key at the
cloud (optional, no secret). The `id` lines are parsed by the tool — keep
their form. Settings tree `id`, apart from the MAC keys
(`CONFIG_ONRP_NODE_IDENTITY_STORE`, which pulls in `CONFIG_ONRP_JOIN`;
off in the measurement builds). doc/node/identity.org.

## Join (5.2)

```
join           the network joined, a running join's state, without a
               network the next join
join start     join now (as the button sw0; a member holds it 3 s, its
               short press is a sensor-app event): MAC as a pledge, EDHOC + CoJP
join stop      end the running join; none starts by itself until 'join
               start', the button or a restart
join forget    leave the network: MAC keys, IDs, pinned network key
```

A node without a network (no membership, no MAC keys) looks for one by
itself (`modules/join/join_auto.c`, J2's join intent): a join at boot, and
after one that ended without a network another after a pause, 30 s
doubling up to `CONFIG_ONRP_NODE_JOIN_AUTO_PAUSE_MAX_S` (Thingy 600 s, DK
30 s; 0: only the button). The button and `join start` start one at once
and the pauses anew; `join forget` looks again after 30 s. Not with bench
keys or `mac auto off`; a try waits while the radio is off or in use
(ping-pong, a sink, a pledge by hand). The log says what it does:
`no network: looking for one that is open for joining`,
`none open: looking again in 60 s`.

Joined: `mac/keys` and `join/net` (Network ID, Long RD ID, the network's
join key pinned on first use) and `join/osc` (the OSCORE context of the
join: the join server's Parameter Update, the next MAC pair of a rekey,
comes over it, plan 5.5); the PT restarts secured with
its Long RD ID. `mac/keys` holds up to two pairs by Key Index (v2). A pledge takes only a gateway that announces joining (its window
open, 4.9); one that is no member searches every network and excludes
the ones that refused it (5.2c), a member only its own; `join.search_s`
ends a join that found none. The join is the stack's (`<onrp/node_join.h>`,
`firmware/stack/src/node/zephyr/join/`, plan 4.5n): its own thread, never
the radio's or the MAC's work queue; this app has the button and the
`join` shell, and follows it through the node's `before_join` / `joined`
hooks. `CONFIG_ONRP_NODE_JOIN` (with `CONFIG_ONRP_JOIN`; off in the
measurement builds). doc/node/join.org, doc/join/protocol.org.

## Update (7.1c)

```
update                 the update: control element, file, transfer and its
                       rate (from its parent; to the child it serves, the
                       ones waiting), the key's KCV, the image (on test?),
                       the last failed take
update key <32 hex>    the product's update key (AES-128, from
                       tools/ota/onrp_ota.py keygen), once per board:
                       stored, shown as its KCV only
update key             its KCV, or none
update key clear       delete it
```

The stack's (`CONFIG_ONRP_NODE_UPDATE`, `firmware/stack/src/node/zephyr/update/`):
the file's store in the external flash (written and erased on the update's
queue, never in the radio's thread: three block buffers, erased ahead; the
alias `onrp-update-flash` in
`apps/boards/<board>.overlay`; DK 1 MB from 0, Thingy 1 MB from 0x500000),
taking it into use (decrypt, unpack into MCUboot's second slot, restart),
the new image's confirmation once its link is up (else MCUboot goes back
after `CONFIG_ONRP_NODE_UPDATE_CONFIRM_S`). Never echo or log the update
key. Off in the measurement builds. doc/node/update.org, "On the node";
doc/stack/update.org, "On a Zephyr node (as built)".

## Boards

| BOARD | Zephyr board | Notes |
|---|---|---|
| `dk` | `nrf9151dk/nrf9151/ns` | Current measurement header for the nRF9151 — the board we measure. Console on the DK's VCOM. MCUboot from `app/sysbuild.conf`, both slots (448 KB) in the internal flash; `make flash` keeps the settings partition (0xF8000). |
| `thingy` | `thingy91x/nrf9151/ns` | Nordic's factory partition layout, so sysbuild adds MCUboot (+ b0). Flash via SWD with an external J-Link on the debug connector: `make flash` (nrfutil erases internal flash + UICR itself, no `recover` needed; the external flash with the MAC keys and the identity stays) or `make flash-app` (only the application slot, fastest). Console via the nRF5340 USB bridge. |

Both need the DECT NR+ **PHY** modem firmware (`make modem-flash`)
once. With LTE modem firmware, `onrp_phy_init()` fails at "init".

## Structure

```
app/src/
├── main.c                  banner + app_init()
├── app/app.c               composition root: modules first, then the radio
├── app/events.{h,c}        cross-module tybus events (APP_EVENT_PHY_UP, …)
├── modules/radio/          `radio on|off|shutdown`: PHY power states
│                           (onrp_phy_power_set) for floor measurements;
│                           `radio gap`: TX → RX turnaround (radio_gap.c,
│                           the frame-map guard, bench test 4.2f)
├── modules/identity/       the product's part of the identity: the
│                           serial's format, the hardware model, the `id`
│                           shell (the identity: the stack's <onrp/node_id.h>)
├── modules/join/           the join button, a node without a network
│                           looking for one (join_auto.c; the join intent,
│                           J2) and the `join` shell (the join: the stack's
│                           <onrp/node_join.h>)
├── modules/mac/            the stack's node (<onrp/node.h>: radio, MAC,
│                           data service, keys) as a member — or the
│                           sink for tests (`mac ft start`) — its hooks
│                           and the `mac` shell commands (PT search /
│                           sync / association, `mac send`, FT beacons
│                           and children); shares the radio with
│                           ping-pong, one at a time (the node's tap)
│   ├── node_mac_keys.c     the keys through the node: `mac keys`, the
│                           Join Response, the Parameter Update
│   ├── node_mac_store.c    autostart flag and battery/mains in flash
│                           (settings tree `app`), the PT start at boot
│   ├── node_mac_keys_shell.c  `mac keys`, `mac auto`, `mac power` (node_mac_shell.h)
│   ├── node_data.c         application data through the stack's DLC + CVG
│                           (doc/stack/dlc.org); node_data_shell.c: `mac
│                           send`, `send-len`
│   └── node_report.c       `mac report`: an Envelope with an
│                           OnrpStatusReport (nanopb)
├── modules/about/          what the node is: an OnrpNodeInfo (model,
│                           firmware version, build) once after each start
│                           and join, QoS 1 (plan 7.1a)
├── modules/report/         every member's report: an OnrpSensorReport every
│                           interval (C1), one owed until the link is up;
│                           its uptime, an app adds its readings (a DK
│                           without the sensor app: uptime only)
├── modules/sensor_app/     the demo node (5.3, doc/node/sensor-app.org):
│                           its thread — its readings in each report,
│                           button and motion events through the events'
│                           outbox (outbox.c, outbox_store.c: kept in flash
│                           until the backend confirmed each, 4.5f);
│                           sensor_read.c (BME688, nPM1300), sensor_motion.c
│                           (ADXL367); CONFIG_ONRP_NODE_SENSOR_APP
├── modules/downlink/       what the backend sends a member (every node):
│                           decoded on the work queue; the DiagCommand to
│                           diag, the LED colour and the events' acks to
│                           the sensor app where there is one
├── modules/diag/           diagnostics on command (plan 6.2,
│                           doc/stack/diagnostics.org): the operator's
│                           DiagCommand, a round of onrp.diag.Report
│                           sections every interval; CONFIG_ONRP_NODE_DIAG
├── modules/led/            the RGB LED (led.c, with the sensor app): the
│                           join and the link (searching, up), a button
│                           press, the operator's colour; without it one
│                           plain LED (led_gpio.c, led0): blinking while
│                           a join runs or the link searches, on while up
└── modules/pingpong/       measurement tool + `pp` shell commands
    ├── pingpong.c          shared state, tybus, start / stop
    ├── pingpong_cfg|stats|msg|run.c
    │                       settings, statistics, wire format, PHY events
    ├── pingpong_ping|pong.c  ping / pong
    ├── pingpong_ft|pt|anchor.c
    │                       beacon mode (ft / pt): time sync with the
    │                       correction in the ACK (pingpong_sync.h)
    ├── pingpong*_shell.c   `pp` commands (pingpong_shell.h)
    └── pingpong_priv.h     internals shared by the files (not an API)
```

Shared code: `../stack` (PHY, MAC, DLC/CVG), `../tybus` and `../join`
(EDHOC, OSCORE), pulled in as extra Zephyr modules by
`app/CMakeLists.txt`.

## Rules

- tybus pattern: `static const` tables, cross-module events
  in `app/events.h`, module-private ones in the `.c`, states always
  private.
- Radio-timed work (scheduling the next operation after an RX) runs in
  the PHY thread callback, never in the tybus scheduler (lowest
  priority). tybus carries control (start/stop/done) and reports.
- Every operation handle carries the module's session number; events
  of an old run are ignored after a stop/start.
- Power is measured with flag builds that have no UART, shell, logs
  or GPIO (`make config MEAS=floor`, app/floor.conf) and run their
  scenario on their own — never with runtime console tricks. Setup and
  results: doc/node/power.org. Don't add always-on peripherals (UART, GPIOTE
  IN channels, timers) to the measured builds. They never start the MAC:
  meas.conf turns `CONFIG_ONRP_NODE_MAC_STORE` and
  `CONFIG_ONRP_NODE_IDENTITY_STORE` off (no flash driver, no settings,
  no autostart).
- `app/board_sleep.c` puts unused board parts to sleep at boot (DK:
  external SPI flash → deep power-down by hand, unless its driver runs it:
  the update's store, device runtime PM, `apps/boards/nrf9151dk_nrf9151_ns.*`);
  every build calls it first.

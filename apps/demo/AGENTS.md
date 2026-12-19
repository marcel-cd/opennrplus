# AGENTS.md — the demo app

The project's sensor demo (Zephyr, NCS 3.4.3, nRF9151: nRF9151 DK and
Thingy:91 X) and the firmware of its bench: the Thingy's sensors every
report interval, its button and motion as events kept until the backend
confirmed them, the LED. An app like any other in `apps/`: the network —
radio, MAC, joining, keys, the update, the diagnostics, the shell — is the
stack's (`<onrp/node.h>`), built with the shared rules (`../app.mk`,
`../app.cmake`, `../node.conf`, `../boards/`). The monorepo rules in
`../../AGENTS.md` apply (no commits / no flashing without an explicit ask,
the modem firmware never goes into git).

## Build

```bash
cd apps/demo
make setup                      # the tools, once (setup folder, ~/.opennrplus)
make config BOARD=dk CONF=dev   # pristine; BOARD=thingy for the Thingy:91 X
make build  BOARD=dk CONF=dev   # incremental
make flash-all                  # every JLINK_SERIAL_dk* / JLINK_SERIAL_thingy* in .makelocal
make build BOARD=dk BENCH=1     # with the radio's test tools (bench.conf): build-dk-bench/
make help
```

`CONF` names the settings file, `firmware/conf/<name>.conf`
(doc/stack/settings.org; or `CONF := dev` in `.makelocal`): no build
without one. Builds land in `build-dk/` and `build-thingy/`; probe serials
and serial ports go in the gitignored `.makelocal`.

Both boards run MCUboot (doc/node/update.org): the image is
signed with `SIGN_KEY` (default `firmware/keys/node-mcuboot.pem`, made on
the first `make config`, never in git; a board takes only images signed
with the key its MCUboot was built with). The version is `VERSION`, the
hardware model `CONFIG_ONRP_NODE_HW_MODEL` and, in the signed image, TLV
0xa0 from `../boards/<board>.conf` (the build checks they agree).

## On the shell (the stack's)

`mac`, `id`, `join`, `update` are the stack's commands
(`CONFIG_ONRP_NODE_SHELL`, `firmware/stack/src/node/zephyr/shell/`); `pp`
and `radio` its radio test tools (`CONFIG_ONRP_BENCH_RADIO`,
`firmware/stack/src/bench/`), in a build with `BENCH=1` (bench.conf, with
`kernel thread stacks`). `mac stop` before `pp …` or `radio gap`. Never
echo or log keys.

```
mac, mac status                 state, counters, the keys' check values (KCV)
mac start | stop                onrp_node_start() / onrp_node_stop()
mac keys <cipher> <integrity>   keys by hand (a network without a join); `mac keys clear`
mac power battery|mains|default a low-power device or not, over the app's answer
mac route on|off|default        the node may route, from the next restart
                                (default: a board on mains may, one on a battery not)
mac ignore <Long RD ID>|gateways|off  a parent this node never takes, or no
                                gateway: through a router (boards on one desk)
mac move [channel]              a router's cell changes its channel without a break
mac release | assoc             Association Release, stay out | associate again
mac send <text> | send-q1 <text> | send-len <n>   a message to the backend
mac cfg, mac set <key> <value>  the settings
id, id pub, id serial <serial>, id renew <eui64>  the device's identity
join, join start | stop | forget                  the network joined
```

At boot the node starts (`onrp_node_start()`): a member of its network, or
with keys given by hand; a board without a network joins one by itself
(the DK looks again after 5 s; the Thingy saves power and pauses up to
`CONFIG_ONRP_NODE_JOIN_PAUSE_MAX_S`, 600 s).
The button (sw0): a press joins; a member holds it 3 s, its short press is
an event of the sensor app. `firmware/tools/lab/onrp_provision.py`
registers a Known node's public key at the cloud; it parses the `id`
lines.

## Update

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
src/
├── main.c                  banner + app_init()
├── app/app.c               composition root: modules first, then the node
├── app/events.{h,c}        cross-module tybus events (APP_EVENT_LINK_UP, …)
├── app/board_sleep.c       unused board parts to sleep at boot
├── modules/mac/            the node (<onrp/node.h>): its configuration and
│                           hooks (node_mac.c), its endpoints and what
│                           arrives on them (node_data.c)
├── modules/join/           the join button
├── modules/report/         every member's report: an OnrpSensorReport every
│                           interval (C1), one owed until the link is up;
│                           its uptime, the sensor app adds its readings
├── modules/sensor_app/     the demo (doc/node/sensor-app.org): its thread —
│                           its readings in each report, button and motion
│                           events through the events' outbox (outbox.c,
│                           outbox_store.c: kept in flash until the backend
│                           confirmed each); sensor_read.c (BME688,
│                           nPM1300), sensor_motion.c (ADXL367);
│                           CONFIG_ONRP_NODE_SENSOR_APP
├── modules/downlink/       what the backend sends a member: the LED colour
│                           and the events' acks
└── modules/led/            the RGB LED (led.c, with the sensor app): the
                            join and the link, a button press, the
                            operator's colour; without it one plain LED
                            (led_gpio.c, led0)
```

## Rules

- tybus pattern: `static const` tables, cross-module events in
  `app/events.h`, module-private ones in the `.c`, states always private.
- Power is measured with flag builds that have no UART, shell, logs or
  GPIO (`make config MEAS=floor`, floor.conf; `MEAS=idle`, meas.conf) and
  run on their own — never with runtime console tricks. Setup and results:
  doc/node/power.org. Don't add always-on peripherals (UART, GPIOTE IN
  channels, timers) to the measured builds. They never start the node.
- `app/board_sleep.c` puts unused board parts to sleep at boot (DK:
  external SPI flash → deep power-down by hand, unless its driver runs it:
  the update's store, device runtime PM, `../boards/nrf9151dk_nrf9151_ns.*`);
  every build calls it first.

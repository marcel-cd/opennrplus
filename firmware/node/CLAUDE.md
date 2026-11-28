# CLAUDE.md — OpenNR+ node

Node firmware (Zephyr, NCS 3.3.0) for nRF9151: nRF9151 DK and
Thingy:91 X. Today it is the PHY bring-up and measurement tool
(ping-pong); it becomes the mesh node once the MAC exists. The
monorepo rules in `../../CLAUDE.md` apply (no commits / no flashing
without an explicit ask, the modem firmware never goes into git).

## Build

```bash
cd firmware/node
make config BOARD=dk        # pristine; BOARD=thingy for the Thingy:91 X
make build  BOARD=dk        # incremental
make help
```

The PHY power profile is application logic, not a build option: each
ping-pong role sets its own when it starts (ft / pong: immediate;
pt / ping: standby without LBT). `pp set mode` overrides it. The radio
is the nrf91 backend of the stack's PHY port (`app_phy()` in
`app/app.c`).

Builds land in `build-dk/` and `build-thingy/`. Probe serials and
serial ports go in a gitignored `.makelocal` (see the Makefile header).

## Boards

| BOARD | Zephyr board | Notes |
|---|---|---|
| `dk` | `nrf9151dk/nrf9151/ns` | Current measurement header for the nRF9151 — the board we measure. Console on the DK's VCOM. |
| `thingy` | `thingy91x/nrf9151/ns` | Nordic's factory partition layout, so sysbuild adds MCUboot (+ b0). Flash via SWD with an external J-Link on the debug connector. Console via the nRF5340 USB bridge. |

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
├── modules/mac/            the stack's MAC core + `mac` shell commands
│                           (`mac keys`, PT search / sync / association,
│                           `mac send` data on the allocation, FT beacons
│                           and children for tests); shares the radio
│                           with ping-pong, one at a time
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

Shared code: `../stack` (PHY layer, later MAC/DLC) and
`../tybus`, pulled in as extra Zephyr modules by `app/CMakeLists.txt`.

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
  results: doc/node/power.md. Don't add always-on peripherals (UART, GPIOTE
  IN channels, timers) to the measured builds.
- `app/board_sleep.c` puts unused board parts to sleep at boot (DK:
  external SPI flash → deep power-down); every build calls it first.

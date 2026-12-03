# The settings file

Plan 01, 4.10; rule C2 (`doc/architecture.md`). Decided by the user
2026-12-03: every change to a network that breaks communication must
not be possible from the Web UI or in running code ("an open stack has
to be dummy proof"); values like the MCS are set before compiling; ONE
file holds all settings of a network, the master a stack user edits;
the build checks that it is set. How it is built: proposed by Claude.

## One file per network

`firmware/conf/<name>.conf`, Kconfig lines (`CONFIG_ONRP_…=…`) and
comments, nothing else. `dev.conf` is the development network,
`test.conf` the simulator tests'. Every firmware of the network is built
with it:

```bash
make -C firmware/gateway radio-config CONF=dev   # or CONF := dev in .makelocal
make -C firmware/gateway host-config  CONF=dev
make -C firmware/node    config BOARD=thingy CONF=dev
```

Each build takes its part by the settings' names (`firmware/conf/
conf.cmake`):

| Names | Go to | What |
|---|---|---|
| `CONFIG_ONRP_CONF_NAME` | every build | the file names itself (checked) |
| `CONFIG_ONRP_NET_*`, `CONFIG_ONRP_PHY_RX_MAX_LEN` | radio, node, host | the network's fixed settings and buffers (`firmware/stack/Kconfig.conf`) |
| `CONFIG_ONRP_CFG_*` | radio, node, host | the runtime keys' initial values (`firmware/stack/Kconfig.conf`) |
| other `CONFIG_ONRP_PHY_*`, `CONFIG_ONRP_MAC_*` | radio, node | the stack's build options |
| `CONFIG_ONRP_RADIO_*` | gateway radio | initial Network ID, start carrier, host link, fleet size |
| `CONFIG_ONRP_NODE_*` | node | the node's own |
| `CONFIG_ONRP_APP_*` | node, gateway host | the apps' settings (`firmware/conf/Kconfig.apps`): the report interval the network hands out, the diagnostics interval the cloud's command carries (6.3b) |
| any other `CONFIG_ONRP_*` | gateway host | enrol URL, broker, transport, region, status period |

Not in the file: secrets (Wi-Fi and MQTT passwords, enrol tokens: local
files as before), a device's identity (gateway code, keys), the board's
wiring and features (pins, battery, sensors: board files), the build
mode (`MODE=dev|release`, the host's eFuses).

## Fixed, initial, the rest

- **Fixed** (`CONFIG_ONRP_NET_*`): what a running network cannot change
  — MCS, part length, random access door, MAC security mode — and the
  buffers. The MAC gets them once with its environment (`struct
  onrp_mac_fixed`, `<onrp/mac/config.h>`): no configuration key, no
  `mac set`, not in `!C`, not in the Web UI; `onrp_mac_init()` refuses
  ones that do not fit. A node takes the network's over the air: it
  sends at the MCS of its FT's beacon until associated, then at the one
  the Association Response names (OpenNR+ airtime IE), at most its own
  (`CONFIG_ONRP_NET_MCS` on a node is its highest, announced as RD
  Capability Max MCS; an FT rejects a node below its MCS). Part length
  and door come in the Association Response and the RACH IE. An airtime
  policy's length is code; 0 is the network's.
- **Initial** (`CONFIG_ONRP_CFG_*`, `CONFIG_ONRP_RADIO_NETWORK_ID`): the
  runtime keys (`doc/stack/mac.md`, "Configuration") and the Network
  ID. The cloud may change a key within its **safe range**
  (`firmware/stack/src/mac/config/cfg_ranges.h`: no value in it breaks
  the network — e.g. TX power 0..23 dBm, a child dropped after 3 silent
  UL periods at the earliest); the radio refuses a configuration outside
  it. The Network ID and the channel come from the cloud as before
  (`!F`).
- **The rest**: the gateway's and the nodes' own settings.

## What the build checks

- **No file, no firmware.** `make … config` stops without `CONF`;
  `conf.cmake` stops without the file, or when it does not name itself
  (`CONFIG_ONRP_CONF_NAME="<name>"`); the stack's CMake stops when a
  build has no settings name.
- **Every value as written.** Zephyr stops on an unknown setting or a
  value out of its Kconfig range; `conf_verify.cmake` compares every
  value of the part with the build's after Kconfig and stops on any
  difference (ESP-IDF only warns; the host takes a changed file only with
  `make host-config`).
- **The network's values fit together** (`firmware/stack/src/conf/
  conf_check.c`, static assertions): a runtime key's initial value within
  its safe range; the transport block of the MCS and the part length
  within `CONFIG_ONRP_PHY_RX_MAX_LEN` (`<onrp/phy/tbs_table.h>`, the
  transport block sizes as constant expressions); the door at least two
  parts and an Association Request; security mode 0 or 1. The coded keys
  (beacon periods, countToTrigger, quality, rejectTime, ULPeriod) are
  checked against their code tables when the MAC starts.

Tried 2026-12-03 on the radio: no `CONF` — stopped before configuring;
MCS 4 with 4-subslot parts (311 octets) and a TX power of −5 dBm — both
named by the compiler; `CONFIG_ONRP_PHY_RX_MAX_LEN=900` and an unknown
`CONFIG_ONRP_RADIO_NO_SUCH` — stopped by Kconfig.

## Defaults and ranges: one place each

- Defaults: `firmware/stack/Kconfig.conf` (the stack's: the fixed
  settings, the buffers and the message discard times, the runtime keys),
  `firmware/conf/Kconfig.apps` (the apps'), the firmwares' Kconfig
  (theirs). The plain-C check reads `Kconfig.conf` too
  (`scripts/conf_header.py`); the gateway host sources it.
- Safe ranges: `cfg_ranges.h`, for the runtime check and the build.
- The stack's own constants (beacon area, response window, …) are
  implementation choices, not settings.

## The cloud: from the gateway (4.10b)

The cloud keeps no copy of the keys, their initial values or their
ranges. The radio sends what it was built with after every `!V` and
after a configuration applied, in `!S` parts (`doc/gateway/host-link.md`;
`proto/settings_001.proto`; the keys from the stack, `onrp_mac_cfg_key_
range()`): the file's name, the fixed settings, every runtime key with
the file's value, the running one and its safe range or allowed values.
The host concatenates them, adds its own (its file's name, the apps'
settings: `report_interval_s` its join server hands out,
`diag.interval_s` the cloud's diagnostics command carries) and publishes
them retained on `tb/<gw>/gw/settings`; at every broker connect it asks
the radio for them again (`?V`), so none is lost before the connection.
The cloud stores the last report per gateway (`gateways.settings`),
shows them on Network › Settings (the fixed values, the keys in groups
with plain names, the file's value, the one in use and the range) and
checks the operator's changes against them (`changeProblems()`, `GET
/api/network/settings`); gateways built with another file or other fixed
settings are flagged. Channel and report interval are stored only when
the operator set them; else each gateway takes its file's.

## The stack's own constants

What the standard fixes and the implementation chose — not settings —
is named and explained in one header, `firmware/stack/src/mac/core/
mac_consts.h` (dectRachResourceFailure, dectProTime, scanStatusValid;
beacon area, RACH response window, RX guard, clock error, search and
retry counts).

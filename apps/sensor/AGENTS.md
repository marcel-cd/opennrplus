# AGENTS.md — sensor

A node app on OpenNR+, the DECT NR+ mesh: it joins the network by itself,
sends a reading to the backend every minute and shows its link on the
LED. It runs on the nRF9151 (nRF9151 DK, Thingy:91 X) and uses the network
through the node, `<onrp/node.h>`. The headers are the reference
(`node.h`, `node_join.h`, `node_zephyr.h` in
`firmware/stack/include/onrp/`); `doc/node/guide.org` explains them.

## Build

```bash
make setup                        # the tools, once (~/.opennrplus)
make build BOARD=dk CONF=dev      # BOARD=thingy for the Thingy:91 X
make sim CONF=dev                 # the app in the simulator: sim/*.sim
make help                         # flash, update file, monitor, ...
```

`make sim` runs this app's own code on simulated nodes, no board needed
(`doc/simulator/guide.org`, "Your app in your network"): the scenarios in `sim/`
place the nodes; the output is one JSON event per line — the app's log
(`"ev":"app"`), its pins (`"gpio"`), its messages at the gateway with
their bytes (`"msg"`, `"hex"`), then the report. Try a change there
first, then on a board.

`CONF` names the network's settings file, `firmware/conf/<name>.conf`, or
gives a file's path: an app in a repository of its own has its own,
`conf/<name>.conf`, which its Makefile names (or `CONF := dev` in
`.makelocal`). The board's J-Link serial goes into
`.makelocal` (`JLINK_SERIAL_dk := ...`; `make probes` lists them).

Paths such as `firmware/…` and `doc/…` are OpenNR+'s: the repository's
root here, or where `make help` says for an app in a repository of its
own.

## Adding to it

How, with an example (a thermometer on the Thingy's BME688):
`doc/getting-started/first-app.org`.

- A file: any `.c` in `src/` is built.
- What one board needs (a sensor switched on in the devicetree, its
  driver): `boards/<board>.overlay` and `boards/<board>.conf`, the board's
  full name (`nrf9151dk_nrf9151_ns`, `thingy91x_nrf9151_ns`). A new file
  there takes `make config BOARD=…` (a fresh build folder).
- The app's own build options: `Kconfig` (beside the network's) and
  `prj.conf`.
- Done when both boards build (`make build BOARD=dk`, `BOARD=thingy`) and
  `make sim` runs.

## Rules

- Everything of this app is in this folder. Nothing outside it changes:
  not the stack, not the shared build in `apps/` (`app.mk`, `app.cmake`,
  `node.conf`, `boards/`), not other apps. When the stack lacks
  something, say so instead of changing it.
- The stack only through its public headers, `firmware/stack/include/onrp/`.
- Every source file begins with
  `SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>`
  and `SPDX-License-Identifier: Apache-2.0`.
- Small files: one responsibility per file, about 300 lines at most.
  Every `.c` under `src/` is built (for the board and for the simulator).
- Nothing that blocks: no `k_sleep()` or waiting loops — work items
  (`k_work_schedule()`) and the node's hooks. Of Zephyr's API the
  simulator has work items, timers, mutexes, logging, GPIO (its
  interrupts as configured: an edge, a level) and byte order; a part
  that needs more (a sensor's driver) goes into its own file, with a
  stand-in under `#ifdef ONRP_SIM_APP`.
- Never flash a board, never commit, unless asked to.
- The Nordic modem firmware (`mfw-nr+*`) never goes into git; nor do the
  keys in `keys/` (MCUboot's signing key, the update key).
- The app's version is `VERSION`; its product ID for updates is
  `CONFIG_ONRP_NODE_UPDATE_PRODUCT_UUID` in `prj.conf`.
- Its messages go on `ONRP_NODE_ENDPOINT_APP`, in the app's own format; they
  reach its backend as they are, on the cloud's broker (`app/<eui64>/up`,
  and `app/<eui64>/down` back: `doc/cloud/guide.org`, "Your node's
  messages"). The app has
  that endpoint without declaring it; how sure a message is, is chosen per
  message in `onrp_node_send()` (`ONRP_NODE_QOS_0`, `ONRP_NODE_QOS_1`).

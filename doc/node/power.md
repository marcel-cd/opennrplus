# Power measurements

Purpose: measure what a DECT NR+ battery node costs. Board:
nRF9151 DK (the node). Instrument: Joulescope.

## Setup

- Joulescope in series in **VDD_nRF on P22**, P22 jumper removed.
- DK powered via **P20**, **USB unplugged**. With USB connected the
  µA readings were wrong (tens of µA, once a negative average): the
  powered debugger side of the DK gets into the measurement.
- Power-cycle after flashing (an attached debugger keeps the debug
  domain on until a power-on reset).
- P22 covers VDD_nRF only. The I/O supply VDD_GPIO (1.8 V, from the
  DK's nPM1300) is not in the reading (Nordic, DevZone case 345499).
- The trace is spiky (tens of mA for µs): the nRF9151's internal
  regulator draws in pulses at light load. Only averages over ≥ 10 s
  count.

## Builds

Measurement builds have no UART, shell, logs or GPIO driver and run on
their own from power-on — nothing to type.

| Build | Command | What runs |
|---|---|---|
| floor | `make config BOARD=dk MEAS=floor` | nothing: modem started once and shut down, then the CPU sleeps in idle |
| idle | `make config BOARD=dk MEAS=idle` | the normal node firmware without UART: radio on in `nolbt`, nothing scheduled |
| console | `make config BOARD=dk` | the normal build (UART, shell, logs) — for comparison only |

Flash with the same flags: `make flash BOARD=dk MEAS=idle`.

Every build first puts the DK's external SPI flash (GD25WB256) into
deep power-down (`app/src/app/board_sleep.c`); left alone its pins float.

## Results

| Date | Build / state | Setup | Average |
|---|---|---|---|
| 2026-11-27 | **floor** | P20, no USB | **2.2 µA** — the nRF9151 datasheet value for "MCU idle, modem off, RTC on" |
| 2026-11-27 | **console**, `nolbt`, radio on, nothing scheduled | P20, no USB | **2.2 mA** |
| 2026-11-27 | **idle** (`MEAS=idle`): radio activated in `nolbt`, nothing scheduled, no UART | P20, no USB | **2.0 mA** — the UART adds ~0.2 mA |
| 2026-11-27 | floor, flash in deep power-down, modem never started | USB connected | 48 µA (setup not trustworthy at µA) |
| 2026-11-27 | floor, flash pins floating | USB connected | 51 µA (same) |
| 2026-11-27 | console build, `nolbt`, PHY on, nothing scheduled | USB connected | 1.68 mA — to repeat as a flag build |
| 2026-11-27 | console build, `low-latency`, pt uplink every 1 s | USB connected | 28 mA |

Findings:

- A modem that was never started after reset is **not** in its lowest
  state. Starting the modem library once and shutting it down
  (`nrf_modem_lib_init()` + `nrf_modem_lib_shutdown()`) is Nordic's
  recipe for the nRF91 floor; the floor build does exactly that.
- `low-latency` keeps RX/TX partly on while idle (Nordic) — a node
  uses `nolbt` (the pt / ping roles pick it).
- Switching the UART off at runtime made no measurable difference;
  measured builds have no UART at all.

## Conclusion (2026-11-27)

An activated DECT NR+ modem on the nRF9151 (mfw-nr+ 2.0.0) idles at
**~2 mA** even in its lowest-power radio mode with nothing scheduled —
three orders of magnitude above the 2.2 µA floor. Nordic confirms it
(DevZone 128658, Nordic staff): "the device's minimum operational
current in low-power mode", "no available API or AT command" to go
lower, "no power-optimization improvements are currently planned";
the advice is to "deactivate the device when it is not needed", with
reactivation taking ~40 ms ("on the PHY API it is 80ms with init and
activate"). The datasheet lists only low-latency figures: idle 37 mA,
RX 47 mA, TX 235 mA at 19 dBm.

Consequences:

- A node that stays reachable is not a battery device on this chip.
  Routers (FTs) need mains power.
- Battery operation is only possible with the modem deactivated or
  shut down between exchanges: µA in between, but ~40–80 ms of
  start-up per wake-up (vs. tens of µs for the 802.15.4 radios of the
  nRF52 / nRF54). That suits leaf nodes with rare uplinks at best; not measured
  further.
- The nRF9151 is efficient for LTE (PSM / eDRX), not for DECT NR+.

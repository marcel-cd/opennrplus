# OpenNR+ gateway hardware

First gateway: nRF9151 DK (radio) + Olimex ESP32-PoE-ISO (host) in a
3D-printed enclosure. Wiring, power path and board variants are
recorded here; the plan is `doc/plans/01_gateway/`.

## Boards

| Board | Variant / revision | Notes |
|---|---|---|
| Olimex ESP32-POE2 (ordered 2026-11-27, replaces the ISO) | ESP32-WROVER-E (4 MB flash, 8 MB PSRAM) | PoE output up to 25 W, enough to feed the DK as well; **not isolated** (USB isolator when debugging on PoE). GPIO16/17 are taken by the PSRAM: the UEXT pin plan below is redone when it arrives. |
| Olimex ESP32-PoE-ISO (until the POE2 arrives) | ESP32-WROOM-32D (4 MB flash, no PSRAM); revision *to record* (printed on the PCB) | Latest revision O. Ethernet PHY LAN8710A (RMII, clock out on GPIO17; GPIO0 on WROVER). Olimex provides files for a 3D-printed case: `HARDWARE/3D printed case` in their GitHub repo. |
| nRF9151 DK | *to record:* board revision, board controller firmware | VDD_GPIO default 1.8 V. No physical switch (unlike the nRF9160 DK): Board Configurator (nRF Connect for Desktop) sets the nPM1300 VOUT1, which feeds VDD, VIO and VDD_GPIO, to 3.3 V; needs board controller firmware ≥ 1.1.0 |

## Wiring host ↔ radio

UART at 1 Mbaud with RTS/CTS, plus the nRF reset, all on the Olimex
UEXT connector (one 10-pin IDC cable). Only signals and GND are
connected — **no supply line between the boards** (UEXT 1, +3.3 V,
stays open).

| UEXT | Olimex | Signal | Direction | nRF9151 DK |
|---|---|---|---|---|
| 2 | GND | GND | — | GND |
| 3 | GPIO4 | RTS host → nRF CTS | ESP out → nRF in | P0.03, Arduino D3 (uart1 CTS) |
| 4 | GPI36 (input only, 2.2k pull-up) | RX radio → host | nRF out → ESP in | P0.02, Arduino D2 (uart1 TX) |
| 5 | GPIO16 (WROOM only, 2.2k pull-up) | CTS host ← nRF RTS | nRF out → ESP in | P0.06, Arduino D6 (uart1 RTS) |
| 6 | GPIO13 (2.2k pull-up) | nRF reset | ESP open drain → nRESET | Arduino header RESET — *check* that it reaches nRESET |
| 10 | GPIO5 (10k pull-up) | TX host → radio | ESP out → nRF in | P0.07, Arduino D7 (uart1 RX) |
| 1, 7, 8, 9 | +3.3 V, GPIO15, GPIO2, GPIO14 | not connected | | |

Why these pins:
- **Olimex inputs:** the inputs (RX, CTS) sit on pins with no boot
  function: GPI36, and GPIO16, which is free on the WROOM (WROVER uses
  it for PSRAM). The pull-ups make CTS read "not clear" while the nRF is
  in reset.
- **Olimex reset:** GPIO13 has a pull-up and no boot glitch, so the nRF
  keeps running while the ESP boots.
- **Olimex TX away from RX:** the first plan had host TX on UEXT 3,
  right next to RX (UEXT 4) in the flat cable. Measured 2026-11-27 with
  the echo test: every frame the host received while sending was
  corrupted (bits pulled low), 50 % loss at 200-byte frames. TX moved to
  UEXT 10 (GPIO5), RTS to UEXT 3; the wires stay, only both firmwares
  changed. GPIO5 is a strapping pin that toggles at boot: the radio sees
  a few bad bytes while the ESP32 boots.
- **Olimex, pins left open:** GPIO2 and GPIO15 are strapping pins and
  GPIO2 / 14 / 15 go to the SD card, so they stay unconnected.
- **Shared pins:** GPIO4, 5, 13, 16 and GPI36 are also on the EXT
  header; don't use them there.
- **DK:** D2, D3, D6, D7 are not used by the DK's LEDs (P0.00, 01, 04,
  05), buttons (P0.08, 09), switches (P0.18, 19) or SPI / flash
  (P0.10–13, 20). uart1 is remapped to them in the radio firmware's
  overlay. uart1's default pins (P0.28/29, VCOM1 for modem traces) and
  VCOM0 (uart0, console) stay as they are.
- **Levels:** both sides run at 3.3 V once the DK's VDD_GPIO is set to
  3.3 V. Measure it at a header pin after setting it: some DKs keep
  1.8 V despite the setting. If it stays at 1.8 V, a level shifter is
  needed.

## Power

The Olimex +5 V and +3.3 V outputs together deliver at most **2 W
(0.4 A at 5 V)**, including the 3.3 V output (Olimex pinout). That is
for everything the Olimex powers itself, ESP32 and Ethernet included.

| Option | Feeds the DK from | Note |
|---|---|---|
| (a) | Olimex +5 V | Only if the measurement leaves clear headroom; unlikely with DECT TX peaks |
| (b) | its own 5 V USB supply | Two supplies, the gateway needs a socket next to the PoE switch |
| (c) | a PoE splitter (5 V, ≥ 2 A) feeding both | One cable; gives up the Olimex isolation |

Measured: *to do* (Olimex with Ethernet up; DK as FT, RX on, TX bursts).
Chosen: *to do*.

## Custom board

One folder per board revision. `revA/` holds rev A (ordered
2026-11-30): KiCad 10 project `revA/opennrplus-gateway.kicad_pro`,
ESP32-S3 + nRF9151 + W5500 + CP2105 + microSD, USB-C powered, LTE on a
mikroBUS click. In that folder: `opennrplus-gateway-bom.csv` is the
bill of materials exported from the schematic; `out/` holds the
schematic as PDF; `3d/` holds 3D models that KiCad's library does not
ship (STEP models of the ESP32-S3-WROOM-1U, the nRF9151, the RJ45 jack
and an LTE Cat.1 7 Click shown plugged into the mikroBUS socket), which
the board refers to relative to the project folder; `gateway.kicad_sym`
(listed in `sym-lib-table`) holds the one schematic symbol KiCad's
library lacks, the TPS25200. Design notes, decisions, pin maps and BOM
rules: `doc/gateway/hardware.md`, layout: `doc/gateway/layout.md`.
`revB/` is the next revision in work; it starts as a copy of rev A, and
its changes are listed in `doc/gateway/layout.md`.

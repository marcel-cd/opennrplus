# Gateway board (rev A)

The custom gateway board: ESP32-S3 host + nRF9151 DECT NR+ radio on
one PCB. KiCad project: `hardware/gateway/opennrplus-gateway.kicad_pro`
(KiCad 10, one sheet per block). Status 2026-11-28: schematic complete,
ERC clean; placed on 4 layers, critical nets routed, the rest is manual routing. The sheets connect parts through net labels,
not drawn wires — they need tidying before review.

## What is on the board

| Block | Part | Sheet |
|---|---|---|
| Host | ESP32-S3-WROOM-1U-N16R8 (16 MB flash, 8 MB octal PSRAM, U.FL on the module) | `esp32` |
| Radio | nRF9151-LACA SiP, DECT NR+ PHY firmware, U.FL for the 1.9 GHz antenna | `radio` |
| Ethernet | WIZnet W5500 on SPI, RJ45 with magnetics (Hanrun HR911105A) | `ethernet` |
| USB | USB-C (power + data), CP2105: two serial ports, ECI → ESP32 UART0, SCI → nRF console | `usb_uart` |
| Storage | microSD (Hirose DM3AT), SDMMC 4-bit + card detect | `storage` |
| Power | 5 V from USB-C, 3.3 V buck, 3.8 V buck for the nRF, delayed nRF I/O supply, switched 5 V for the add-on | `power` |
| Add-on (LTE) | mikroBUS socket for a Click board, e.g. an LTE Cat-1 click | `mikrobus` |

## Decisions

| Topic | Choice | Who |
|---|---|---|
| Power | USB-C only, no PoE on rev A | user |
| ESP32 | the largest WROOM-1U: N16R8. N16R16VA (16 MB PSRAM) is the same footprint but sold on request only | user (largest), variant: proposal |
| USB-serial | CP2105, one USB-C, two COM ports | user |
| Storage | microSD | user |
| nRF flashing on the desk | Tag-Connect TC2030-NL footprint (no legs), SWD + reset | user |
| nRF updates in the field | over the host-link UART, as in Klikk (below) — no SWD from the ESP32 | user |
| LTE | add-on on a mikroBUS socket (not an own connector, not on the board); no 2G-only modules | user |
| SD bus | SDMMC 4-bit + card detect (7 pins) | proposal |
| nRF supply | own 3.8 V buck, cut-able jumper + header for an ammeter | proposal |

## Power

- **5 V** from USB-C through a 3 A polyfuse (F101) and a TVS (D101).
  The board sinks USB-C with 5.1 kΩ on CC1/CC2.
- **+3V3** (U101, TLV62569, 2 A): ESP32-S3, W5500, microSD, CP2105 I/O.
  Peaks: ESP32-S3 Wi-Fi TX about 350 mA, W5500 about 130 mA.
- **VDD_NRF 3.8 V** (U102, TLV62569): nRF9151 VDD and ENABLE. Nordic
  allows 3.0–5.5 V (nominal 3.7 V) including ripple and drops; DECT NR+
  TX at power level 13 (19 dBm) averages 235 mA, RX 47 mA
  (nRF9151 PS, DECT NR+ current table). For current measurements cut
  JP101 and put the ammeter on J101.
- **VDD_GPIO_NRF** (U103, load switch from +3V3): the nRF's I/O
  supply. Nordic's hardware design guidelines require VDD_GPIO at
  least 6 ms after VDD/ENABLE and to be removed first; otherwise mA of
  leakage and undefined GPIO states. R105/C107 delay it by about 30 ms;
  D102 empties C107 when VDD_NRF goes away, so it switches off first.
- **+5V_MB** (U104, load switch from 5 V, enable MB_PWR_EN = ESP32
  IO46, off at boot): the mikroBUS 5 V pin, so the ESP32 can
  power-cycle a hung modem. LTE modules draw bursts of up to about 2 A
  — with an LTE click fitted, the board needs a 5 V / 3 A USB-C supply.
  The socket's 3.3 V pin stays on (see below).

## ESP32-S3 pins

The N16R8 uses IO35–IO37 for its octal PSRAM; 33 pins remain, all 33
are used. The ESP32-S3's own USB (IO19/20) is not used — flashing and
the console go through the CP2105.

| GPIO | Net | Use |
|---|---|---|
| IO0 | ESP_IO0 | boot strap: BOOT button, auto-flash transistor; user button at runtime |
| IO43 / IO44 | ESP_TXD0 / ESP_RXD0 | UART0 ↔ CP2105 ECI (console, flashing) |
| EN | ESP_EN | 10 kΩ / 1 µF, RESET button, auto-flash transistor (DTR/RTS → EN/IO0, Q301/Q302) |
| IO4 | RADIO_TXD | → nRF P0.03 (RX) |
| IO5 | RADIO_RXD | ← nRF P0.02 (TX) |
| IO6 | RADIO_RTS | → nRF P0.01 (CTS) |
| IO7 | RADIO_CTS | ← nRF P0.00 (RTS) |
| IO15 | RADIO_RESET | **high = nRF in reset** (via Q401, see below) |
| IO16 | RADIO_BOOT | → nRF P0.28; low while the nRF leaves reset = MCUboot serial recovery |
| IO9–IO14 | ETH_RST, ETH_CS, ETH_MOSI, ETH_SCLK, ETH_MISO, ETH_INT | W5500 on SPI2, IO MUX pins (full SPI speed) |
| IO38–IO42, IO47 | SD_CMD, SD_CLK, SD_D0–D2, SD_D3 | microSD, SDMMC 4-bit |
| IO48 | SD_CD | card detect, low = card inserted |
| IO45 | ESP_LED | status LED to GND. Strap pin (VDD_SPI): the LED keeps it low at boot |
| IO46 | MB_PWR_EN | mikroBUS 5 V on. Strap pin (must be low for download mode): R106 pull-down |
| IO17 / IO18 | MB_TX / MB_RX | mikroBUS UART (UART2): TX = ESP32 output |
| IO1 | MB_AN | mikroBUS AN, ADC1 channel 0 |
| IO2 | MB_RST | mikroBUS RST |
| IO3 | MB_CS | mikroBUS CS (SPI shared with the W5500) |
| IO8 | MB_INT | mikroBUS INT |
| IO21 | MB_PWM | mikroBUS PWM |
| IO19 / IO20 | MB_SCL / MB_SDA | mikroBUS I²C, 4.7 kΩ pull-ups |

## nRF9151 pins

The pins differ from the nRF9151 DK setup: they were remapped
(2026-11-28, user's decision) so the host-link tracks run straight —
the nRF pins along the side facing the ESP32 follow the ESP32's pin
order. Any nRF GPIO can carry any UART signal; the radio firmware gets
a board definition (devicetree) for this board.

| Pin | Net | Use |
|---|---|---|
| P0.03 / P0.02 / P0.01 / P0.00 | RX / TX / CTS / RTS | host link (`host-link.md`); series resistors: 330 Ω on nRF outputs, 1 kΩ on nRF inputs |
| P0.28 | NRF_BOOT_IN | MCUboot serial-recovery input, 10 kΩ pull-up |
| P0.27 / P0.26 | NRF_CON_TXD / NRF_CON_RXD | console → CP2105 SCI (second COM port) |
| P0.04 / P0.05 | LED1 green / LED2 yellow | status LEDs |
| nRESET | — | 1 kΩ + 100 nF (Nordic), from TC2030, reset button and Q401 |
| ANT | NRF_ANT | π network (0 Ω + two DNP shunts) → U.FL |
| GPS, AUX, SIM_*, MAGPIO*, COEX*, MIPI | — | unused, open (SIM_DET must float) |

**Series resistors:** Nordic recommends 100 Ω–1 kΩ on GPIO lines. The
inputs get 1 kΩ: the CP2105 drives 3.45 V (above VDD_GPIO 3.32 V), and
lines can be high while VDD_GPIO is still off (the 30 ms delay, or
JP101 cut) — the resistor limits the current through the nRF's ESD
diodes to about 3 mA. At 1 Mbaud, 1 kΩ with ~10 pF is a 10 ns edge.

**Reset:** nRESET has an internal 13 kΩ pull-up to 2.2 V and must not
get an external pull-up. The ESP32 therefore drives a 2N7002 (Q401)
that pulls nRESET low (Nordic's "always connected" variant). This
**inverts** the reset line compared with the Olimex setup (GPIO13,
open drain, low = reset): the host firmware's reset polarity becomes a
board option.

## CP2105: one-time setup at bring-up

From the CP2105 data sheet (rev 1.4):

- **A new CP2105 has both interfaces in GPIO mode** (section 7): pin 15
  is GPIO.0_ECI, not DTR_ECI, so the ESP32 auto-flash circuit (DTR/RTS)
  does not work until the ECI is switched to **modem mode**. The mode
  lives in a one-time PROM: it can be set once and never back.
- Programming over USB needs a 4.7 µF capacitor on VPP (pin 16, C207,
  fitted permanently) and VIO ≥ 3.3 V. VIO is therefore tied to the
  CP2105's own regulator output (VDD, 3.45 V typical, 3.3 V minimum),
  as Figure 9, note 3 allows; the +3V3 rail (3.32 V) would be too close.
- Do it on every new board before the first ESP32 flash, with Silicon
  Labs' CP210x configuration tool (API: AN978). The SCI can stay in GPIO
  mode (only TX/RX are used). The USB product string can be set in the
  same step.
- Limits: ECI 300 bps–2 Mbps, SCI 2400–921600 bps; regulator 100 mA
  including the CP2105. Connection otherwise as Figure 9 (bus-powered):
  1 µF on REGIN, 1–5 µF + 100 nF on VDD, RST pull-up optional, USB ESD
  at the connector (U201).

## Updating the nRF9151

- **Application, in the field** — as in Klikk: the ESP32 keeps the
  image (its flash or the SD card), holds RADIO_BOOT low, pulses
  RADIO_RESET and sends the image to MCUboot's serial recovery
  (mcumgr SMP over the host-link UART). MCUboot writes slot 0 itself
  (single slot), so an interrupted transfer only means: start again.
  The whole 1 MB flash minus MCUboot is available for the application.
  Alternative: the application receives the image into a second slot
  and MCUboot swaps — needs half the flash per slot.
- **Modem firmware (mfw-nr+), in the field** — MCUboot cannot do it.
  The nRF application puts the modem into its bootloader mode
  (nrf_modem bootloader API) and streams the full image from the
  ESP32 (the `.cbor` / segments in the mfw package, about 550 kB). No
  extra flash on the nRF; if interrupted, the ESP32 retries.
- **On the desk** — J-Link with a Tag-Connect TC2030-CTX-NL cable on
  J401 (no legs, held by hand or a retaining clip).

## LTE add-on: mikroBUS socket

LTE comes on a Click board in a mikroBUS socket (decided 2026-11-28).
The ESP32-S3 has three UARTs: console, radio, mikroBUS. Example
board: LTE Cat.1 2 Click (EU), MIKROE-5906, Telit Cinterion ELS62-E
(check its bands before buying). 2G-only boards are out — 2G is
switched off in Switzerland and shutting down in Europe (e.g. the
MIKROE-1375, GSM 2 Click, Quectel M95).

- **Mechanics:** two 1×8 female headers (J701 AN…GND, J702 PWM…GND),
  2.54 mm pitch, rows 22.86 mm (0.9 in) apart, standard mikroBUS pin
  order. KiCad has no mikroBUS part; place the two headers by hand.
- **Power:** 5 V switched (U104, MB_PWR_EN), 3.3 V always on, because
  SPI is shared with the W5500 and an unpowered click would clamp the
  bus through its protection diodes. A click that feeds its modem from
  3.3 V would load the 2 A +3V3 buck — pick clicks that use 5 V.
  100 µF + 10 µF at the socket.
- **Signals:** all mikroBUS pins except SPI go to their own ESP32
  GPIOs (table above). The GPIO matrix places UART TX/RX and RTS/CTS on
  whichever pins a click uses (LTE clicks put flow control and the
  power key on CS / INT / PWM / RST differently), so the mapping is
  firmware configuration per click.
- **SPI:** SCK/MISO/MOSI are the W5500 bus, through 0 Ω links
  (R703–R705): leave them off when no SPI click is used, so the
  W5500 bus has no stub to the socket.
- The SMLIGHT A7672G board (USB CDC-ACM on the SLZB-Ultima) does not
  fit: mikroBUS has no USB.

## Layout (placement 2026-11-28)

- **Board:** 100 × 70 mm (accepted 2026-11-28), four M3 holes in the
  corners (3.5 mm from the edges).
- **Fab:** PCBWay, standard 4-layer process, 1.6 mm, ENIG (the nRF9151
  LGA and the QFNs want a flat finish). Order with **impedance control**:
  50 Ω single-ended on F.Cu referenced to In1.
- **Layers (4), decided 2026-11-28 (user, "option 1"):** F.Cu signals +
  RF + GND pour, In1 GND plane, In2 GND plane, B.Cu signals + a +3V3
  pour (with the W5500 +3V3A island). All parts on F.Cu. Reason:
  Nordic's nRF9151 HW design guidelines ("PCB stack-up") ask for a
  ground plane next to every signal layer — with In2 as a 3V3 plane, the
  B.Cu tracks returned over 3V3. The B.Cu 3V3 pour sits 0.2 mm from the
  In2 GND (about 1.4 nF plane capacitance, low inductance); the earlier
  In1 GND / In2 3V3 pair, 1.065 mm apart, gave only about 0.26 nF.
  Manual routing on B.Cu cuts the 3V3 pour: check after routing that it
  stays one piece (DRC reports +3V3 as unconnected otherwise).
- **Stack-up** (in the board file; PCBWay does not publish one, this is
  the usual 1.6 mm build — confirm with PCBWay): 35 µm / prepreg 7628
  0.2 mm / 17.5 µm / core 1.065 mm / 17.5 µm / prepreg 0.2 mm / 35 µm.
- **Rules** (`.kicad_pro`, PCBWay standard process: 0.1 mm track and
  space minimum, holes ≥ 0.2 mm without surcharge, 0.15 mm annular
  ring, 0.15 mm hole to copper): minimum track / clearance 0.1 mm,
  vias ≥ 0.5 mm with ≥ 0.15 mm ring, minimum hole 0.2 mm (the
  ESP32-S3-WROOM-1U footprint has 0.2 mm thermal vias), copper to edge
  0.3 mm.
- **Net classes** (widths from microstrip formulas for h = 0.2 mm,
  εr ≈ 4.4; PCBWay adjusts for impedance control):

| Class | Nets | Track / gap | Via |
|---|---|---|---|
| Default | everything else | 0.15 / 0.15 mm | 0.6 / 0.3 mm |
| Power | 5 V, VBUS, +3V3, nRF supplies, buck SW nodes, GND | 0.5 mm, clearance 0.15 mm | 0.6 / 0.3 mm |
| RF_50 | NRF_ANT, NRF_ANT_CONN | 0.35 mm (≈ 50 Ω) | — |
| ETH_100 | W5500 ↔ magnetics pairs | pair 0.25 / 0.25 mm (≈ 100 Ω) | — |
| USB_90 | USB D+ / D− | pair 0.25 / 0.2 mm (≈ 95 Ω, full speed) | — |
- **Floor plan**, from the ESP32's pin sides (radio pins left, W5500
  SPI bottom, SD and UART0 right):

| Area | Parts |
|---|---|
| Top edge | nRF reset + LEDs (left), ESP32 RESET / BOOT + LEDs + power LED (right) |
| Left top | nRF9151, Nordic supply filter, TC2030 (J401), U.FL J402 under the ANT pad with the π network |
| Left middle | nRF 3.8 V buck, JP101 / J101, VDD_GPIO switch U103 |
| Left bottom | mikroBUS J701 / J702 (S-size click outline on Dwgs.User), +5V_MB switch U104, 100 µF C701 outside the click area |
| Centre | ESP32-S3-WROOM-1U (its U.FL at the top edge), radio-link resistors between nRF and ESP32 |
| Below the ESP32 | W5500 with crystal and decoupling, front end, RJ45 at the bottom edge |
| Right | microSD at the right edge (slot outward), USB-C at the right edge, CP2105, auto-flash transistors, 3.3 V buck and USB input protection |

- **Under the click:** only parts below about 5 mm (female headers are
  8.5 mm); M- and L-size clicks are longer than the drawn S outline —
  check the chosen click.
- **Long but slow lines, by design:** nRF console ↔ CP2105 (about
  50 mm, 115200 baud), the mikroBUS SPI branch (0 Ω links), LED and
  reset lines.

## Routing (critical parts, 2026-11-28)

Routed by script (user's decision: critical parts by Claude, no
autorouter; the rest by hand in KiCad). DRC: no errors (silkscreen
overlaps only); 114 connections left for manual routing.

- **Planes and pours:** In1 and In2 GND (whole board), GND pour on
  F.Cu, +3V3 pour on B.Cu with a +3V3A island for the W5500 analog
  supply (x 141–161, y 131.6–147.4 mm, FB501 straddles its edge). Every
  GND / +3V3 / +3V3A SMD pad has a 0.5 / 0.2 mm via next to it (GND to
  both inner planes, +3V3 / +3V3A to the B.Cu pour). Filled zones: each
  one piece (F.Cu GND in 16 pieces, all tied to GND by vias).
- **nRF9151:** filled vias in the nine centre GND pads (**via-in-pad**:
  order PCBWay's "via in pad, filled and capped"), short stubs with vias
  on the edge GND pads, VDD chain (buck → JP101 / J101 → bulk caps →
  FB401 → C404 → pin 14, R401 to ENABLE), VDD_GPIO from U103 on B.Cu to
  pin 65 with C405 / C406.
- **RF:** ANT pad → C409 → R405 → C410 → J402 in one straight 0.35 mm
  line on F.Cu, GND via fence on both sides; `opennrplus-gateway.kicad_dru`
  keeps pours 0.4 mm away from RF_50 nets.
- **USB:** D+ pads joined outside the connector pads, D− inside, through
  the USBLC6 (flow-through) and one via pair (D− on B.Cu) to swap the
  pair before the CP2105; CC resistors; VBUS on a short B.Cu spine to
  the fuse, the ESD VBUS pin and the CP2105 REGIN / VBUS.
- **Ethernet:** W5500 → 0 Ω series → terminations → magnetics. The pair
  polarity is reversed between the W5500 and the jack, so the + lines
  (TD+, RD+) drop to B.Cu after their series parts and reach the jack's
  through-hole pins from below; RCT on B.Cu; TCT, EXRES, chassis (pin 8,
  both shield pads, C518).
- **Power:** both buck loops (input cap at VIN/GND, SW to the inductor,
  output caps, FB divider above the IC, EN to VIN); +5V from the fuse /
  TVS on a 1 mm B.Cu trunk below the RJ45 to U101, U104 (mikroBUS) and
  U102 (nRF); +5V_MB to the socket, C701, C702, C110; the load switches'
  CT / QOD / ON parts.
- **Left for manual routing:** ESP32 ↔ W5500 SPI (and its 0 Ω branch to
  mikroBUS), ESP32 ↔ nRF link and its series resistors, mikroBUS signals,
  SD card, CP2105 UARTs and auto-flash transistors, LEDs, buttons, nRF
  reset / SWD (J401) / BOOT, the crystal, CP2105 reset pull-up,
  MB_PWR_EN.
- The placement and routing were generated by throw-away scripts; after
  manual edits the KiCad file is the only source — do not regenerate.
- Silkscreen cleanup still to do (reference texts overlap).

## To check before layout

- TLV62569 (U101/U102): inductor, capacitors and feedback values
  against TI's datasheet (feedback resistors are E96 picks for 3.32 V
  and 3.82 V with a 0.6 V reference).
- TPS22917 (U103/U104): CT values (rise time) and the ON threshold
  with the R105/C107 delay.
- nRF antenna π network: values need a VNA and the chosen antenna.
- W5500 TX/RX series resistors are 0 Ω as in WIZnet's reference;
  WIZnet found 33 Ω best for EMI.
- mikroBUS: the TX/RX naming (socket TX = host output) against the
  chosen click's schematic; the firmware can swap them anyway.

## Sources

- nRF9151 Product Specification and Hardware Design Guidelines
  (docs.nordicsemi.com): reference circuit, VDD / ENABLE / VDD_GPIO
  sequencing, nRESET, ANT.
- WIZnet W5500 datasheet v1.1.0 and reference schematic
  "W5500-Ref-RJ45WithMag" (docs.wiznet.io).
- Espressif ESP32-S3-WROOM-1/1U datasheet (ordering table, strapping
  pins).
- Silicon Labs CP2105 data sheet rev 1.4: Figure 9 (bus-powered
  connection), section 7 (GPIO / modem mode), Table 5 (regulator).

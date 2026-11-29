# Gateway board (rev A)

The custom gateway board: ESP32-S3 host + nRF9151 DECT NR+ radio on
one PCB. KiCad project: `hardware/gateway/opennrplus-gateway.kicad_pro`
(KiCad 10, one sheet per block). Status 2026-11-28: schematic complete,
ERC clean; placed on 4 layers, critical nets routed, the rest is manual
routing — layout and routing: `layout.md`. The sheets are drawn as
framed functional blocks with wires and power symbols; nets that cross
sheets are global labels.

## What is on the board

| Block | Part | Sheet |
|---|---|---|
| Host | ESP32-S3-WROOM-1U-N16R8 (16 MB flash, 8 MB octal PSRAM, U.FL on the module) | `esp32` |
| Radio | nRF9151-LACA SiP, DECT NR+ PHY firmware, edge-mount SMA for the 1.9 GHz antenna | `radio` |
| Ethernet | WIZnet W5500 on SPI, RJ45 with magnetics (Würth 7499010211A) | `ethernet` |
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
| nRF updates in the field | over the host-link UART (below) — no SWD from the ESP32 | user |
| LTE | add-on on a mikroBUS socket (not an own connector, not on the board); no 2G-only modules | user |
| SD bus | SDMMC 4-bit + card detect (7 pins) | proposal |
| nRF supply | own 3.8 V buck, cut-able jumper + header for an ammeter | proposal |
| Click sizes | room for an L-size click (57 mm): RJ45 and W5500 moved left, socket right of the RJ45 | user (2026-11-28) |
| 3.3 V regulator | between the ESP32 and the socket, not under the click | user (2026-11-28) |
| Connectors and enclosure | 3D-printed enclosure, 2 mm wall assumed: RJ45 front 1.5 mm, USB-C front 1.0 mm beyond the board edge | user (enclosure), proposal (values) |
| DECT antenna port | edge-mount SMA (not a U.FL with pigtail), no matching parts, antenna line as on Nordic's nRF9151 SMA DK | user (2026-11-28) |
| Antennas / board sides | DECT NR+ SMA at the left edge, Wi-Fi (ESP32 module U.FL) at the top, LTE click at the right; the two cellular-band radios at opposite ends (DECT NR+ 1.88–1.90 GHz sits between LTE band 3 downlink and band 1 uplink) | user (2026-11-28) |

## Power

- **5 V** from USB-C through a 3 A polyfuse (F101) and an overvoltage
  switch (U105, TPS25200; added 2026-11-29, user's decision). The
  switch takes up to 20 V at its input, holds its output at 5.4 V and
  switches off above 7.6 V in; the regulators and load switches behind
  it allow 6 V at most. Current limit 2.4 A typical (R111 40.2 kΩ),
  below the fuse's 3 A hold current. EN is tied to the input through
  R110 (300 kΩ, as the datasheet asks); FAULT is not used. The TVS
  D101 and the 22 µF C101 sit on the protected side; the input side
  has only C113 (100 nF, 50 V). The CP2105 and the USB ESD part take
  their 5 V behind the switch as well, so a wrong voltage on the cable
  reaches only the connector, the fuse and U105.
  The board sinks USB-C with 5.1 kΩ on CC1/CC2.
- **+3V3** (U101, TLV62569, 2 A): ESP32-S3, W5500, microSD, CP2105 I/O.
  Peaks: ESP32-S3 Wi-Fi TX about 350 mA, W5500 about 130 mA.
- **VDD_NRF 3.8 V** (U102, TLV62569): nRF9151 VDD and ENABLE. Nordic
  allows 3.0–5.5 V (nominal 3.7 V) including ripple and drops; DECT NR+
  TX at power level 13 (19 dBm) averages 235 mA, RX 47 mA
  (nRF9151 PS, DECT NR+ current table). For current measurements cut
  JP101 and put the ammeter on J101.
- **Load-switch input capacitors:** C111 (U103) and C112 (U104),
  1 µF at VIN (added 2026-11-28, user's decision; value as recalled
  from TI's TPS22917 data sheet — confirm with the other TPS22917
  values, see checks).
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
| IO43 / IO44 | ESP_TXD0 / ESP_RXD0 | UART0 ↔ CP2105 ECI (console, flashing); R306 499 Ω in series on TXD0 (Espressif: against 80 MHz harmonics) |
| EN | ESP_EN | 10 kΩ / 1 µF, RESET button, auto-flash transistor (DTR/RTS → EN/IO0, Q301/Q302) |
| IO4 | RADIO_TXD | → nRF P0.19 (RX) |
| IO5 | RADIO_RXD | ← nRF P0.18 (TX) |
| IO6 | RADIO_RTS | → nRF P0.17 (CTS) |
| IO7 | RADIO_CTS | ← nRF P0.16 (RTS) |
| IO15 | RADIO_RESET | **high = nRF in reset** (via Q401, see below) |
| IO16 | RADIO_BOOT | → nRF P0.08; low while the nRF leaves reset = MCUboot serial recovery |
| IO9–IO14 | ETH_RST, ETH_CS, ETH_MOSI, ETH_SCLK, ETH_MISO, ETH_INT | W5500 on SPI2, IO MUX pins (full SPI speed) |
| IO1, IO2, IO42, IO41, IO40, IO39 | SD_D2, SD_D3, SD_CMD, SD_CLK, SD_D0, SD_D1 | microSD, SDMMC 4-bit. All on the module's right side, in the order of the card contacts |
| IO38 | SD_CD | card detect, low = card inserted |
| IO45 | ESP_LED | status LED to GND. Strap pin (VDD_SPI): the LED keeps it low at boot |
| IO46 | MB_PWR_EN | mikroBUS 5 V on. Strap pin (must be low for download mode): R106 pull-down |
| IO17 / IO18 | MB_TX / MB_RX | mikroBUS UART (UART2): TX = ESP32 output |
| IO8 | MB_AN | mikroBUS AN, ADC1 channel 7 |
| IO21 | MB_RST | mikroBUS RST |
| IO3 | MB_CS | mikroBUS CS (SPI shared with the W5500) |
| IO47 | MB_INT | mikroBUS INT |
| IO48 | MB_PWM | mikroBUS PWM |
| IO19 / IO20 | MB_SCL / MB_SDA | mikroBUS I²C, 4.7 kΩ pull-ups |

## nRF9151 pins

The pins differ from the nRF9151 DK setup: they were remapped
(2026-11-28, user's decision) so the host-link tracks run straight.
The SiP is rotated so its ANT side faces the left board edge; the side
facing the ESP32 then carries P0.13–P0.19 and P0.08, and the host link
follows the ESP32's pin order there. The console is on the DK's pins
(side facing the bottom edge); the LEDs are on P0.23 / P0.22, on the
side facing the top edge, right below the LED row. Any nRF GPIO can carry any
UART signal; the radio firmware gets a board definition (devicetree)
for this board.

| Pin | Net | Use |
|---|---|---|
| P0.19 / P0.18 / P0.17 / P0.16 | RX / TX / CTS / RTS | host link (`host-link.md`); series resistors: 330 Ω on nRF outputs, 1 kΩ on nRF inputs |
| P0.08 | NRF_BOOT_IN | MCUboot serial-recovery input, 10 kΩ pull-up |
| P0.27 / P0.26 | NRF_CON_TXD / NRF_CON_RXD | console → CP2105 SCI (second COM port) |
| P0.23 / P0.22 | LED1 green / LED2 yellow | status LEDs in the top-edge LED row (user, 2026-11-28) |
| nRESET | — | 1 kΩ + 100 nF (Nordic), from TC2030, reset button and Q401 |
| ANT | NRF_ANT | 50 Ω line straight to the SMA J402. No matching network: the pin is a 50 Ω interface (nRF9151 PS), and Nordic's nRF9151 SMA DK (PCA10201) has none either |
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

- **Application, in the field** — the ESP32 keeps the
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
  order. KiCad has no mikroBUS part; the two headers are placed as a
  pair. The socket sits at the bottom, right of the RJ45, and is
  rotated: the click runs from the socket to the right board edge, with
  its top end (where LTE clicks have their antenna connectors) at the
  edge; J701 is the upper row with pin 1 on the right. There is room
  for all three click sizes (S 28.6, M 42.9, L 57.15 mm long; the
  headers are at a click's bottom end) — details in `layout.md`.
- **Power:** 5 V switched (U104, MB_PWR_EN), 3.3 V always on, because
  SPI is shared with the W5500 and an unpowered click would clamp the
  bus through its protection diodes. A click that feeds its modem from
  3.3 V would load the 2 A +3V3 buck — pick clicks that use 5 V.
  2 × 10 µF at the socket; the 100 µF electrolytic (5.7 mm high) sits
  above the socket, not under the click.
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

## Antennas

Three external antennas (user, 2026-11-28): DECT NR+ on the left
(edge-mount SMA J402 at the left board edge, through the wall, about
19 mm from the top board edge), Wi-Fi at the top (U.FL on the ESP32
module), LTE on the right (the click's own connector at the right board
edge, about 21 mm from the bottom board edge with an L-size click).
Only Wi-Fi is on a pigtail to a bulkhead connector, so only that
antenna can be placed freely in the enclosure. The SMA saves the
pigtail's loss (about 0.4–0.5 dB each way, typical values) and is the
conducted test port.

| Pair | Distance on the board | Frequency gap |
|---|---|---|
| DECT ↔ LTE | about 97 mm | LTE band 1 uplink 1920–1980 MHz and band 3 downlink 1805–1880 MHz are next to DECT NR+ 1880–1900 MHz |
| DECT ↔ Wi-Fi | about 55 mm | 500 MHz, uncritical |
| Wi-Fi ↔ LTE | about 61 mm | only LTE band 7 (2.5–2.69 GHz) is next to 2.4 GHz |

Estimates (2026-11-28, free space, same polarisation, not measured):
two antennas 10 cm apart are isolated by about 18 dB at 1.9 GHz, 20 cm
by about 24 dB. A 23 dBm LTE burst then reaches the DECT antenna at
about +5 dBm, 20 MHz off its band — the DECT receiver is deaf while
the modem transmits on band 1, and DECT bursts disturb LTE band 3
reception the same way. The board cannot fix this; left / right is the
largest distance it offers.

What to do, most effective first:

1. **Lock the LTE modem to bands away from 1.9 GHz** (for example
   bands 28 / 20 / 8 at 700 / 800 / 900 MHz; no band 1 and 3, no band 7
   because of Wi-Fi). A modem setting in the host firmware (C2: runtime
   configuration). Needs the operator's coverage on those bands and a
   click whose module supports them.
2. **LTE antenna on a cable**, 1–3 m away from the gateway.
3. Dipole-type antennas (no ground plane needed) in a plastic
   enclosure; stubby monopoles need a metal enclosure as counterpoise.
4. Different polarisation helps a little; DECT stays vertical for the
   nodes.
5. **Cable routing:** every antenna cable goes straight to its wall.
   The 3.3 V buck (U101 / L101) and the USB port sit under and next to
   the LTE click: a click with a U.FL instead of an edge SMA gets its
   pigtail led off the right edge, not across L101. The Wi-Fi pigtail
   leaves over the top edge.

## Bill of materials

Every part carries four fields in the schematic — Manufacturer, MPN,
Distributor, Link. KiCad's BOM tool (Tools → Generate Bill of
Materials) shows them as columns; its preset "Order list" gives the
order list, and `hardware/gateway/opennrplus-gateway-bom.csv` is that
preset exported (65 lines, 149 parts; J401 and JP101 are copper only
and excluded). Rules (user,
2026-11-28): main manufacturers, parts named in the reference kits
where they fit, everything sold by Mouser or DigiKey.

- **Checked 2026-11-28** with the BOM tools of Mouser and DigiKey
  (list uploaded by the user): 51 of 58 different parts are in stock
  at one of them, and the BOM links each to a distributor that had it.
  Seven were in stock at neither. Three got equivalents that are in
  stock (47 µF: Samsung CL21A476MQYNNNE, 6.3 V; 4.7 µF: Murata
  GRM155R60J475ME47D, 6.3 V; inductor: Murata DFE322520FD-2R2M=P2 —
  its current rating is to be confirmed in the datasheet). The other
  four were chosen by hand: 22 µF KEMET C0805C226M8PACTU, 1 µF KEMET
  C0402C105M9PAC (6.3 V; the two positions on 5 V, C202 and C112, get
  the 10 V C0402C105K8PACTU), 10 µF Yageo CC0603MPX5R5BB106 (6.3 V) and
  the diode Comchip CDBU0340-HF — all chosen by the user.
  Numbers and the open parts: `bom-stock.md`.
- **From Nordic's nRF9151 SMA DK BOM:** the ferrite BLM18SD220SN1D. The
  kit's 10 µF, 4.7 µF and 1 µF parts were the first choice too, but had
  no stock at either distributor and were replaced (`bom-stock.md`). The kits name no part for generic resistors and
  small capacitors; those are Murata GRM and Yageo RC0402.
- **Parts changed for availability** (the first choices are not sold by
  Mouser or DigiKey):
  - RJ45: Würth 7499010211A instead of HanRun HR911105A. Same pinout
    and pin positions, only the four LED pins sit differently (own
    footprint).
  - USB-C: GCT USB4105-GF-A instead of HRO TYPE-C-31-M-12, on KiCad's
    footprint for the GCT part (pegs and shell slots are where the HRO
    ones were; the contact pads sit 0.36 mm nearer the body).
- **Parts changed for other reasons:**
  - Buck inductors: Murata DFE3225 series, 2.2 µH on a 1210 land (first
    DFE322520F-2R2M=P2 with Isat 4.4 A and 40 mΩ, then the FD type
    because of stock) — the earlier value "2.2 µH 3 A" had no real part
    in its 3 × 3 mm footprint.
  - Fuse: Littelfuse 1812L300MR (3 A hold, 5 A trip, 6 V).
  - D102: Comchip CDBU0340-HF, a 40 V Schottky in 0603 (the footprint
    changed from SOD-323 to a 0603 diode; no SOD-323 Schottky from the
    usual makers was in stock). Q401: onsemi 2N7002LT1G.
  - Green LEDs: Würth 150060VS75000 (2.0 V); the first pick needed
    3.2 V and would have stayed dark on 3.3 V through 1 kΩ.
  - Blue LED D301 (about 3.2 V): its resistor R305 is 100 Ω instead of
    1 kΩ (user, 2026-11-28), about 1–4 mA depending on the LED's
    forward voltage.
  - Not Murata: C518 1 nF 2 kV (KEMET C1206C102KGRACTU, Murata has no
    2 kV part in 1206 at the distributors), C701 100 µF (Nichicon
    UWT1A101MCL1GB, the Panasonic parts of that size are "not for new
    designs"), R103 536 kΩ (Yageo AC0402FR-07536KL, the automotive
    version, because only that one had a product page).

- **Footprints checked against the manufacturers' drawings**
  (2026-11-28) for the parts that changed:

  | Part | Footprint | Result |
  |---|---|---|
  | RJ45 Würth 7499010211A | KiCad's footprint for this part | every hole position and drill as in Würth's drawing; pin numbers and LED polarity agree |
  | USB-C GCT USB4105-GF-A | KiCad's footprint for the USB4105 | pads, pegs and shell slots as in GCT's drawing |
  | Inductor Murata DFE322520F | generic 1210 | usable: pads 0.125 mm further under the body and 0.175 mm further out than Murata's land (0.95 × 2.8 mm, 3.7 mm span); terminals lie fully on the pads |
  | Fuse Littelfuse 1812L300MR | generic 1812 | usable: pads 0.66 mm shorter than Littelfuse's (1.78 × 3.15 mm, 7.0 mm span). The 3 A hold figure is for Littelfuse's pads; smaller pads carry less heat away |

  Murata's spec forbids copper of another net and vias under this
  inductor type on the mounting layer: both coils have a keep-out area
  between their pads on F.Cu (`layout.md`).

## To check before production

- ESP32-S3-WROOM-1U-N16R8 is rated −40…65 °C (the 8 MB PSRAM variant).
- Fuse F101: its 3 A hold derates to about 2.6 A at 40 °C and 2.25 A
  at 60 °C; 6 V rating has no margin above USB's 5 V.
- The 1 µF capacitors below 5 V are 6.3 V parts and lose capacitance
  under bias: the delay R105 / C107 gets shorter than the 30 ms noted
  above (it must stay above 6 ms) — measure it at bring-up.
- TLV62569 (U101/U102): inductor, capacitors and feedback values
  against TI's datasheet (feedback resistors are E96 picks for 3.32 V
  and 3.82 V with a 0.6 V reference).
- TPS22917 (U103/U104): CT values (rise time) and the ON threshold
  with the R105/C107 delay.
- nRF antenna line: order with impedance control (50 Ω coplanar on
  F.Cu referenced to In2, see `layout.md`) and check the return loss
  at the SMA with a VNA; the printed wall must support the SMA.
- W5500 TX/RX series resistors are 0 Ω as in WIZnet's reference;
  WIZnet found 33 Ω best for EMI.
- mikroBUS: the TX/RX naming (socket TX = host output) against the
  chosen click's schematic; the firmware can swap them anyway.
- Antennas: isolation between the DECT and LTE antenna ports in the
  real enclosure (VNA, S21), and the LTE bands of the chosen click and
  operator for the band lock (see Antennas).

## Sources

- Nordic nRF9151 SMA DK hardware files 1.1.0 (PCA10201, nordicsemi.com):
  schematic and copper layers of the antenna path — read as reference,
  nothing copied.
- Nordic nRF9151 SMA DK bill of materials (PCA10201_BOM_Web.xls in the
  hardware files): named parts for the BOM.
- nRF9151 Product Specification and Hardware Design Guidelines
  (docs.nordicsemi.com): reference circuit, VDD / ENABLE / VDD_GPIO
  sequencing, nRESET, ANT.
- WIZnet W5500 datasheet v1.1.0, reference schematic
  "W5500-Ref-RJ45WithMag" and "WIZnet Ethernet Design Guide"
  (docs.wiznet.io).
- Espressif ESP32-S3-WROOM-1/1U datasheet (ordering table, strapping
  pins).
- Silicon Labs CP2105 data sheet rev 1.4: Figure 9 (bus-powered
  connection), section 7 (GPIO / modem mode), Table 5 (regulator).

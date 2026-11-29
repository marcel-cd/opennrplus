# Gateway board (rev A) — layout

PCB layout of the gateway board described in `hardware.md`: board,
fab, stack-up, rules, placement and the routing done so far. KiCad
project: `hardware/gateway/opennrplus-gateway.kicad_pro`.

## Placement (2026-11-28)

- **Board:** 100 × 70 mm (accepted 2026-11-28), four M3 holes in the
  corners (3.5 mm from the edges).
- **Fab:** PCBWay, standard 4-layer process, 1.6 mm, ENIG (the nRF9151
  LGA and the QFNs want a flat finish). Order with **impedance control**:
  50 Ω coplanar line on F.Cu (NRF_ANT), referenced to In2 with In1
  opened below it — see "Routing", RF.
- **Layers (4), decided 2026-11-28 (user):** F.Cu signals + RF, In1
  GND plane, In2 GND plane, B.Cu signals. GND pours on F.Cu and B.Cu.
  **No power planes or pours, no analog islands** — islands and split
  planes tend to cause EMC problems (slots and edges act as antennas);
  +3V3 and the W5500's +3V3A are routed as tracks. Every signal layer
  has a GND plane next to it (Nordic nRF9151 HW design guidelines, "PCB
  stack-up"). All parts on F.Cu.
- **Stack-up** (in the board file; PCBWay's 4-layer 1.6 mm build for
  inner layers with more than 60 % copper, from their stack-up page,
  2026-11-29): 35 µm / prepreg 7628 0.1855 mm (εr 4.74) / 35 µm /
  core 1.03 mm (εr 4.6) / 35 µm / prepreg 0.1855 mm / 35 µm.
  With these numbers the antenna line (1.27 mm wide, 0.25 mm gaps,
  In2 1.25 mm below) comes out at 50 Ω and its 0.3 mm neck over In1
  at 50 Ω too (closed-form estimates; copper thickness and the edges
  of the In1 opening pull the line a few ohms lower).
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
| RF_50 | NRF_ANT | 1.27 mm coplanar, 0.25 mm gaps to the F.Cu ground, In1 opened below (≈ 50 Ω, estimate) | — |
| ETH_100 | W5500 ↔ magnetics pairs | pair 0.25 / 0.25 mm (≈ 100 Ω) | — |
| USB_90 | USB D+ / D− | pair 0.25 / 0.2 mm (≈ 95 Ω, full speed) | — |
- **Floor plan** (reworked 2026-11-28, user: DECT antenna left, Wi-Fi
  top, LTE right): the ESP32's pin sides decide the middle (radio pins
  left, W5500 SPI bottom, SD and UART0 right); the two radios sit at
  opposite ends.

| Area | Parts |
|---|---|
| Top edge | nRF supply filter, nRF status LEDs D401 / D402, TC2030 (J401), nRF RESET (left); ESP32 RESET / BOOT + LEDs + power LED (right) |
| Left | nRF9151 rotated 270° (ANT side to the left edge), edge-mount SMA J402 at the left edge (9.6 mm beyond it); VDD_GPIO switch U103, C405 / C406 and R411 on the side facing the ESP32; console resistors below the SiP |
| Bottom left | nRF 3.8 V buck with JP101 / J101, 16 mm from the SiP and 18 mm from J402 |
| Centre | ESP32-S3-WROOM-1U (its U.FL at the top edge), radio-link resistors at its left pins; below its right half the 3.3 V buck (user, 2026-11-28: not under the click), coil 6.4 mm from the module pins and on the side away from them |
| Bottom, left of centre | W5500 with crystal and decoupling, front end, RJ45 at the bottom edge — moved 17.5 mm left as one block (user, 2026-11-28) so the click does not reach over the jack, and 2 mm down for the enclosure wall |
| Right top | microSD at the right edge (slot outward), USB-C at the right edge, CP2105, auto-flash transistors |
| Bottom right | mikroBUS J701 / J702 right of the RJ45, rotated: the click runs from the socket to the right edge, its top end (antenna connectors on LTE clicks) at the edge. Under the click: +5V_MB switch U104, I²C pull-ups, USB fuse and TVS (nothing that switches); 0 Ω SPI links and the 100 µF C701 above the socket |

- **Click sizes** (mikroBUS standard v2.00, "Add-on board size and
  shape"): 25.4 mm wide; S 28.6, M 42.9, L 57.15 mm long. The headers
  sit at the click's bottom end (pin 8 is 3.81 mm from the bottom
  edge), so a click reaches 7.0 / 21.3 / 35.6 mm beyond pin 1. The
  three outlines are on Dwgs.User. The click's bottom edge is 0.6 mm
  right of the RJ45's courtyard; an L click ends 0.2 mm inside the
  right board edge, an edge-mounted SMA on it reaches beyond the board.
  Mounting hole H4 is under the corner of an L click: fit that screw
  before plugging the click (S and M leave it free).

- **Radio separation:** DECT NR+ (1.88–1.90 GHz) sits between LTE
  band 3 downlink (1.805–1.88 GHz) and band 1 uplink
  (1.92–1.98 GHz). A DECT burst next to an LTE module blocks its
  band 3 receiver, and the LTE transmitter (up to 23 dBm) desensitises
  the nRF. On the board the click starts 20 mm right of the SiP
  (socket 29 mm) and runs away from it; J402 at the left edge and the
  click's antenna end at the right edge are about 95 mm apart. That
  distance alone is not enough isolation (about 18 dB at 10 cm): see
  "Antennas" in `hardware.md` for the LTE band lock and the antenna
  placement. DECT TX power is a runtime setting (C2) if the link budget
  allows less.

- **Enclosure** (3D-printed, not designed yet; user, 2026-11-28): the
  connector fronts stick out past the board edge for a 2 mm wall — RJ45
  1.5 mm beyond the bottom edge, USB-C 1.0 mm beyond the right edge
  (more would leave too little board around its mounting legs). The
  printed wall needs a pocket around the USB-C opening for the plug's
  grip. Connectors are on all four sides: RJ45 bottom; USB-C, microSD
  and the click's antenna right; the DECT SMA left (9.6 mm beyond the
  edge; the wall must support it against the antenna's leverage);
  Wi-Fi top.
- **Under the click:** only parts below about 5 mm (female headers are
  8.5 mm; some clicks carry parts on their underside). Measured on the
  3D model of an LTE Cat.1 7 Click (L size, on J701 in the board's 3D
  view): its board underside is 11.0 mm above ours and its lowest
  bottom-side part 7.8 mm. That click has two U.FL antenna connectors
  at its top end, at the right board edge, and no SMA.
- **Long but slow lines, by design:** nRF console ↔ CP2105 (about
  75 mm, 115200 baud); mikroBUS UART / I²C / INT from the ESP32's left
  pins to the socket (about 50 mm; the ESP32 pins cannot move: W5500
  needs the SPI2 IO MUX pins, SD the right side); the SPI branch (0 Ω
  links above the socket); reset lines. The W5500 SPI is about 12 mm
  longer than before the move.

## Routing (critical parts, 2026-11-28)

Routed by script (user's decision: critical parts by Claude, no
autorouter; the rest by hand in KiCad). DRC: no errors (silkscreen
overlaps only); 117 connections left for manual routing.

- **Ground:** In1 and In2 GND planes, GND pours on F.Cu and B.Cu. Every
  GND SMD pad has a 0.5 / 0.2 mm via to the planes next to it.
- **+3V3 as tracks:** trunks on B.Cu from the buck output (via at
  C103 / C104): 0.6 mm up to a line under the
  ESP32 (y 124.6 mm) feeding the ESP32 (C301 / C302 at pin 2), the
  W5500 VDD (pin 28, C509) and FB501; 0.5 mm branches to U103, and
  to the mikroBUS 3.3 V pin and on, left of the socket and under the
  RJ45, to its LED anodes.
  Every other +3V3 pad has a via next to it and a short checked B.Cu
  branch (0.4 mm) to the nearest trunk.
- **+3V3A as tracks:** FB501 → B.Cu branches (0.35 mm) to the W5500
  analog pins' capacitors and the MDI pull-ups; no island, the W5500
  sits on the common GND planes.
- **nRF9151:** 2 × 2 filled vias in each of the nine centre GND pads (36,
  **via-in-pad**: order PCBWay's "via in pad, filled and capped"; pad
  108 is the PA's main thermal path), short stubs with vias
  on the edge GND pads, VDD chain: buck → JP101 / J101 → 0.8 mm on
  B.Cu up the SiP side facing the ESP32 and along the top edge (away
  from the RF feed, two GND planes in between) → bulk caps C401–C403 →
  FB401 → C404 → pin 14, R401 to ENABLE; VDD_GPIO from U103 on F.Cu to
  pin 65 past C405 / C406 / R411.
- **RF** (as on Nordic's nRF9151 SMA DK, user's decisions 2026-11-28):
  ANT pad → 1 mm neck (0.3 mm) between the SiP's ground pads → one
  straight 1.27 mm line (the SMA centre pad's width) to J402, 9.8 mm in
  all, no parts in it. Coplanar: F.Cu ground 0.25 mm beside it
  (`opennrplus-gateway.kicad_dru`), a via row on each side, and **In1
  opened in a 1.8 mm channel under the line and the pad** (a rule area)
  so the line refers to In2, 1.3 mm down. In2 stays solid there; the
  via rows tie the ground layers together on both sides. This is the
  one opening in In1. The SMA's ground legs connect solid, without
  thermal spokes.
- **USB:** D+ pads joined outside the connector pads, D− inside, through
  the USBLC6 (flow-through) and one via pair (D− on B.Cu) to swap the
  pair before the CP2105; CC resistors; VBUS on a short B.Cu spine to
  the fuse, the ESD VBUS pin and the CP2105 REGIN / VBUS.
- **Ethernet:** the block moved 17.5 mm left unchanged (every track
  length equals the version before the move). W5500 → 0 Ω series →
  terminations → magnetics. The pair
  polarity is reversed between the W5500 and the jack, so the + lines
  (TD+, RD+) drop to B.Cu after their series parts and reach the jack's
  through-hole pins from below; RCT on B.Cu; TCT, EXRES, chassis (pin 8,
  both shield pads, C518).
- **W5500 against WIZnet's Ethernet design guide** (checked
  2026-11-28):
  - decoupling: one 100 nF at the AVDD pins between the TX and RX pairs
    (C502), two at the bottom-right corner (C503 / C504, pin 11), three
    on the right side aligned to pins 15 / 17 / 21 (C505–C507), TOCAP
    and 1V2O next to pins 20 / 22, C509 at VDD pin 28, C501 10 µF at
    FB501;
  - MDI pairs equal length, pad to jack pin: TX 13.89 / 13.90 mm,
    RX 14.44 / 14.44 mm (meanders on TD− and RD−; TD+ ends one jack row
    lower);
  - F.Cu GND pour between the TX and RX pairs; keep other signals out of
    the MDI area (W5500 bottom side to the jack) when routing by hand;
  - crystal: no vias in its path, one chip per crystal;
  - AGND / DGND are **not** split (the guide suggests it, but also says
    to merge them when the AGND area cannot be large; here: common GND,
    user's decision against islands).
- **Under the coils:** L101 / L102 (Murata DFE, metal alloy core) have
  a rule area between their pads on F.Cu: no ground fill, no track, no
  via there (Murata spec; the core's insulation resistance is low).
- **Power:** both buck loops (input cap at VIN/GND, SW to the inductor,
  output caps, FB divider above the IC, EN to VIN); +5V from the fuse /
  TVS on a 1 mm B.Cu trunk under the click (U104), down left of
  the socket and below the RJ45's LED pins to U102 (nRF) at the bottom
  left; a branch to U101 runs up between two socket pins (0.5 mm
  there, 0.8 mm elsewhere); +5V_MB from U104 straight to J702 pin 7 with C110 / C702 at the
  socket, and on F.Cu past the socket's left end to C701; the load
  switches' CT / QOD / ON parts.
- **Left for manual routing:** ESP32 ↔ W5500 SPI (and its 0 Ω branch to
  mikroBUS), ESP32 ↔ nRF link and its series resistors (the SiP's
  P0.16–P0.19 face the resistor column), mikroBUS signals,
  SD card **with the 3V3 of its pull-ups R602–R607** (place them so the
  bus stays on one layer), CP2105 UARTs and auto-flash transistors,
  LEDs, buttons, nRF reset / SWD (J401) / BOOT and its pull-up R411,
  the crystal, CP2105 reset pull-up, power LED (R107 / D103), MB_PWR_EN,
  R306 (U0TXD series resistor, placed at the ESP32 pin).
- The placement and routing were generated by throw-away scripts; after
  manual edits the KiCad file is the only source — do not regenerate.
- Silkscreen: the designators are placed so they overlap no pad, part
  or other text (0.8 mm high, 0.15 mm lines). C502–C504 at the W5500
  found no room and are hidden on the silkscreen (they stay on F.Fab).
  In the densest groups a designator sits next to its part but not
  always unmistakably — use the assembly drawing there.

## Checked against the chip vendors' layout guides (2026-11-28)

**nRF9151** (Nordic HW design guidelines: GND, footprint, component
placement, thermal, OTA, VDD, ANT, stack-up):

- GND: solid planes around the SiP, many filled vias (36 in the centre
  pads); C404's ground via goes to the planes, not through pin 15 / 40
  (those reach GND only through the shield and must not be a reference).
- Footprint: KiCad's footprint has NSMD pads with 0.05 mm mask
  expansion (Nordic: 50 µm, 100 µm resist slivers) and no pad beyond the
  package outline. Stencil 80–100 µm, to be agreed with the assembler.
- RF: 50 Ω, no vias, no matching parts (ANT is a 50 Ω interface),
  9.8 mm to the edge SMA. External DECT
  antenna and the ESP32 Wi-Fi antenna: keep them apart in the enclosure
  (Nordic: two antennas never adjacent).
- Noisy parts (Nordic: keep the SiP away from bucks and LEDs), courtyard
  to courtyard: L102 15.8 mm and U102 17.0 mm from the SiP, L102 16.3 mm
  from J402 (shielded inductor). The status LEDs D401 / D402 are 7 mm
  above the SiP in the top-edge row: static GPIO LEDs — do not PWM
  them. Since the RJ45
  moved, the W5500 is 9.6 mm and its crystal about 10.6 mm from the SiP (on
  the side away from the RF feed; J402 is 24 mm from the W5500).

**Decoupling, measured pad to pad (audit 2026-11-28):**

| Supply pin | Capacitors (distance to the pin) |
|---|---|
| nRF VDD (14) | C404 10 µF 1.5 mm, behind FB401; bulk C401–C403 before the ferrite |
| nRF VDD_GPIO (65) | C405 100 nF 2.3 mm, C406 4.7 µF 3.5 mm, both on the track from U103 to the pin |
| nRF DEC0 (24) | C407 1.5 mm |
| ESP32 3V3 (2) | C302 100 nF 2.2 mm, C301 22 µF 3.2 mm (the module has its own decoupling) |
| W5500 | 100 nF at 1.7–3.7 mm per supply pin (WIZnet list above); VDD (28): C509 2.4 mm, bulk C508 4.2 mm |
| CP2105 | VDD: C204–C206 1.5–3.2 mm; REGIN / VBUS: C202 / C203 2.7 / 3.3 mm |
| Bucks U101 / U102 | input cap 1.8 mm from VIN, 1.7 mm from GND (TI layout example: CIN at the pins) |
| microSD VDD (4) | C601 10 µF 2.2 mm, straddling the CLK row between the VDD and GND pins; C602 100 nF 3.9 mm in the VDD row — no signal row is blocked |
| mikroBUS | 3.3 V pin: C703 3.6 mm, C704 5.6 mm; 5 V pin: C110 / C702 at the pin, C701 bulk |
| Load switches U103 / U104 (VIN) | C111 / C112 1 µF, 1.8 / 1.7 mm, on the track between the supply via and the pin |

Every capacitor's GND pad has its own via to the planes within about
1 mm.

**ESP32-S3** (Espressif hardware design guidelines, PCB layout and
schematic checklist):

- 4 layers, solid GND under the module; the module's GND pad has 12 vias
  (≥ 9 required).
- EN: 10 kΩ / 1 µF RC; strapping pins as in `hardware.md`.
- Crystals (also the W5500's): no vias in the clock path, no tracks
  under the crystal — the 3V3 branch to the W5500 VDD runs below it,
  from the FB501 node.
- SD card (SDIO), for the manual routing: all lines on one layer without
  vias, 50 Ω single-ended, CMD / D0–D3 within ±1.27 mm of CLK length,
  total under about 51 mm, CLK surrounded by GND; R601 (CLK series)
  sits at the ESP32.
- UART0: keep U0TXD / U0RXD short with GND around them. R306 (499 Ω)
  in series on U0TXD at the module pin against 80 MHz harmonics
  (Espressif's checklist; user's decision 2a, 2026-11-28).
- Module antenna placement rules do not apply (WROOM-1U has a U.FL).

## Sources

- Nordic nRF9151 SMA DK hardware files 1.1.0 (PCA10201): antenna line
  and ground opening.
- Nordic nRF9151 Hardware Design Guidelines (docs.nordicsemi.com):
  "PCB stack-up", GND, footprint / solder resist / stencil, component
  placement, OTA performance, thermal design, VDD / VDD_GPIO / nRESET /
  ANT layout notes.
- Espressif ESP Hardware Design Guidelines, ESP32-S3: "PCB Layout
  Design" and "Schematic Checklist" (docs.espressif.com).
- WIZnet "Ethernet Design Guide" and reference schematic
  "W5500-Ref-RJ45WithMag" (docs.wiznet.io).
- PCBWay capabilities and manufacturing tolerances (pcbway.com).

# Gateway board (rev A) — layout

PCB layout of the gateway board described in `hardware.md`: board,
fab, stack-up, rules, placement and the routing done so far. KiCad
project: `hardware/gateway/opennrplus-gateway.kicad_pro`.

## Placement (2026-11-28)

- **Board:** 100 × 70 mm (accepted 2026-11-28), four M3 holes in the
  corners (3.5 mm from the edges).
- **Fab:** PCBWay, standard 4-layer process, 1.6 mm, ENIG (the nRF9151
  LGA and the QFNs want a flat finish). Order with **impedance control**:
  50 Ω single-ended on F.Cu referenced to In1.
- **Layers (4), decided 2026-11-28 (user):** F.Cu signals + RF, In1
  GND plane, In2 GND plane, B.Cu signals. GND pours on F.Cu and B.Cu.
  **No power planes or pours, no analog islands** — islands and split
  planes tend to cause EMC problems (slots and edges act as antennas);
  +3V3 and the W5500's +3V3A are routed as tracks. Every signal layer
  has a GND plane next to it (Nordic nRF9151 HW design guidelines, "PCB
  stack-up"). All parts on F.Cu.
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
| Left middle | VDD_GPIO switch U103 (next to the nRF), below it the nRF 3.8 V buck with JP101 / J101, about 12 mm from the SiP |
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
overlaps only); 119 connections left for manual routing.

- **Ground:** In1 and In2 GND planes, GND pours on F.Cu and B.Cu. Every
  GND SMD pad has a 0.5 / 0.2 mm via to the planes next to it.
- **+3V3 as tracks:** trunks on B.Cu from the buck output (via under
  C103 / C104): 0.6 mm north to a line under the ESP32 (y 124.6 mm)
  feeding the ESP32 (C301 / C302 at pin 2), the W5500 VDD (pin 28,
  C509) and FB501; 0.5 mm west below the RJ45 (y 164.85 mm, hops over
  the +5V trunk on F.Cu) to the mikroBUS, the RJ45 LED anodes and U103.
  Every other +3V3 pad has a via next to it and a short checked B.Cu
  branch (0.4 mm) to the nearest trunk.
- **+3V3A as tracks:** FB501 → B.Cu branches (0.35 mm) to the W5500
  analog pins' capacitors and the MDI pull-ups; no island, the W5500
  sits on the common GND planes.
- **nRF9151:** 2 × 2 filled vias in each of the nine centre GND pads (36,
  **via-in-pad**: order PCBWay's "via in pad, filled and capped"; pad
  108 is the PA's main thermal path), short stubs with vias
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
- **Power:** both buck loops (input cap at VIN/GND, SW to the inductor,
  output caps, FB divider above the IC, EN to VIN); +5V from the fuse /
  TVS on a 1 mm B.Cu trunk below the RJ45 to U101, U104 (mikroBUS) and
  U102 (nRF); +5V_MB to the socket, C701, C702, C110; the load switches'
  CT / QOD / ON parts.
- **Left for manual routing:** ESP32 ↔ W5500 SPI (and its 0 Ω branch to
  mikroBUS), ESP32 ↔ nRF link and its series resistors, mikroBUS signals,
  SD card **with the 3V3 of its pull-ups R602–R607** (place them so the
  bus stays on one layer), CP2105 UARTs and auto-flash transistors,
  LEDs, buttons, nRF reset / SWD (J401) / BOOT and its pull-up R411,
  the crystal, CP2105 reset pull-up, power LED (R107 / D103), MB_PWR_EN,
  R306 (U0TXD series resistor, placed at the ESP32 pin).
- The placement and routing were generated by throw-away scripts; after
  manual edits the KiCad file is the only source — do not regenerate.
- Silkscreen cleanup still to do (reference texts overlap).

## Checked against the chip vendors' layout guides (2026-11-28)

**nRF9151** (Nordic HW design guidelines: GND, footprint, component
placement, thermal, OTA, VDD, ANT, stack-up):

- GND: solid planes around the SiP, many filled vias (36 in the centre
  pads); C404's ground via goes to the planes, not through pin 15 / 40
  (those reach GND only through the shield and must not be a reference).
- Footprint: KiCad's footprint has NSMD pads with 0.05 mm mask
  expansion (Nordic: 50 µm, 100 µm resist slivers) and no pad beyond the
  package outline. Stencil 80–100 µm, to be agreed with the assembler.
- RF: 50 Ω, no vias, π network at the U.FL, about 7 mm. External DECT
  antenna and the ESP32 Wi-Fi antenna: keep them apart in the enclosure
  (Nordic: two antennas never adjacent).
- Noisy parts (Nordic: keep the SiP away from bucks and LEDs): the nRF
  buck moved down (user's decision 1a, 2026-11-28) and swapped places
  with the quiet VDD_GPIO switch U103. Courtyard to courtyard: L102 is
  12.3 mm from the SiP (was about 5.6 mm), U102 15.4 mm; J402 is
  10.9 mm from L102 (shielded inductor). The status LEDs D401 / D402
  stay 3.5 mm above the SiP: static GPIO LEDs — do not PWM them.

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

- Nordic nRF9151 Hardware Design Guidelines (docs.nordicsemi.com):
  "PCB stack-up", GND, footprint / solder resist / stencil, component
  placement, OTA performance, thermal design, VDD / VDD_GPIO / nRESET /
  ANT layout notes.
- Espressif ESP Hardware Design Guidelines, ESP32-S3: "PCB Layout
  Design" and "Schematic Checklist" (docs.espressif.com).
- WIZnet "Ethernet Design Guide" and reference schematic
  "W5500-Ref-RJ45WithMag" (docs.wiznet.io).
- PCBWay capabilities and manufacturing tolerances (pcbway.com).

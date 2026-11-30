# Gateway board (rev A) — BOM stock check

Stock snapshot of the parts in `hardware/gateway/revA/opennrplus-gateway-bom.csv`,
taken **2026-11-28** from the BOM tools of Mouser and DigiKey (the user
uploaded the list to both; the exports give stock per line). Stock changes
daily: repeat the upload before ordering. BOM rules and the parts
themselves: `hardware.md`, "Bill of materials".

- 58 different parts. Mouser recognised all of them, DigiKey all but
  SMAJ5.0A (the number is not unique there; Mouser has it).
- In stock at Mouser: 46. In stock at DigiKey: 46.
  In stock at one of them: 51. At neither: 7; all seven were replaced
  (below).
- The BOM links each part to a distributor that had it: Mouser where
  Mouser had stock, else DigiKey.
- Parts for one board at single-piece prices: about 70 CHF (Mouser) or
  67 CHF (DigiKey), without the PCB.

## At neither distributor

Seven parts had no stock at either distributor. Three were replaced the
same day by equivalents that Mouser's BOM tool showed in stock (a list of
candidates was uploaded):

| Was | Now | Mouser stock |
|---|---|---|
| GRM21BR61A476ME15L (Murata 47 µF 10 V 0805) | Samsung CL21A476MQYNNNE (47 µF 6.3 V 0805) | 26 197 |
| GRM155R61A475MEAAD (Murata 4.7 µF 10 V 0402) | Murata GRM155R60J475ME47D (4.7 µF 6.3 V 0402) | 4 318 401 |
| DFE322520F-2R2M=P2 (Murata 2.2 µH) | Murata DFE322520FD-2R2M=P2 (2.2 µH, same size) | 2 573 |

The other four were chosen by the user from the distributors' sites the
same day; their stock is **not** in the exports above:

| Was | Now | Note |
|---|---|---|
| GRM21BR61E226ME44L (22 µF 25 V 0805) | KEMET C0805C226M8PACTU (22 µF 10 V) | |
| GRT155R61C105KE01D (1 µF 16 V 0402) | KEMET C0402C105M9PAC (1 µF 6.3 V), six positions up to 3.8 V; KEMET C0402C105K8PACTU (1 µF 10 V) for the two on 5 V (C202, C112) | |
| GRM188C81A106MA73D (10 µF 10 V 0603) | Yageo CC0603MPX5R5BB106 (10 µF 6.3 V) | at the nRF supply pin, 3.8 V |
| BAT54WS-7-F (Schottky, SOD-323) | Comchip CDBU0340-HF (40 V, 350 mA, 0603) | other package: D102's footprint is now a 0603 diode. No SOD-323 Schottky from the usual makers was in stock |

The table below is the snapshot before these seven replacements.

## All parts

| Part number | Manufacturer | Per board | Mouser | DigiKey | Linked to |
|---|---|---|---|---|---|
| 150060BS75000 | Würth Elektronik | 1 | 209 558 | 220 560 | Mouser |
| 150060VS75000 | Würth Elektronik | 2 | 648 232 | 474 087 | Mouser |
| 150060YS75000 | Würth Elektronik | 1 | 166 535 | 84 808 | Mouser |
| 1812L300MR | Littelfuse Inc. | 1 | 1 514 | 2 777 | Mouser |
| 2N7002LT1G | onsemi | 1 | 334 214 | 1 783 046 | Mouser |
| 61300211121 | Würth Elektronik | 1 | 317 975 | 369 290 | Mouser |
| 61300811821 | Würth Elektronik | 2 | 21 359 | 14 260 | Mouser |
| 7499010211A | Würth Elektronik | 1 | 1 542 | 2 418 | Mouser |
| AC0402FR-07536KL | YAGEO | 1 | 120 000 | 33 270 | Mouser |
| BAT54WS-7-F | Diodes Incorporated | 1 | 0 | 0 | DigiKey |
| BLM18PG121SN1D | Murata Electronics | 1 | 971 685 | 2 393 594 | Mouser |
| BLM18SD220SN1D | Murata Electronics | 1 | 75 824 | 21 859 | Mouser |
| C1206C102KGRACTU | KEMET | 1 | 380 353 | 559 135 | Mouser |
| CP2105-F01-GM | Silicon Labs | 1 | 50 | 1 908 | Mouser |
| DFE322520F-2R2M=P2 | Murata Electronics | 2 | 0 | 0 | DigiKey |
| DM3AT-SF-PEJM5 | Hirose Electric Co Ltd | 1 | 83 678 | 63 485 | Mouser |
| ECS-250-18-33-JGN-TR | ECS Inc. | 1 | 13 795 | 12 576 | Mouser |
| ESP32-S3-WROOM-1U-N16R8 | Espressif Systems | 1 | 3 396 | 1 816 | Mouser |
| GRM1555C1H180JA01D | Murata Electronics | 2 | 236 422 | 449 721 | Mouser |
| GRM155R61A475MEAAD | Murata Electronics | 3 | 0 | 0 | DigiKey |
| GRM155R71C104KA88D | Murata Electronics | 15 | 739 757 | 0 | Mouser |
| GRM155R71H102KA01D | Murata Electronics | 1 | 348 156 | 2 917 790 | Mouser |
| GRM155R71H103KA88D | Murata Electronics | 3 | 58 824 | 2 533 406 | Mouser |
| GRM155R71H223KA12D | Murata Electronics | 1 | 0 | 1 086 | DigiKey |
| GRM155R71H472KA01D | Murata Electronics | 1 | 13 955 | 0 | Mouser |
| GRM155R71H682KA88D | Murata Electronics | 2 | 16 212 | 196 102 | Mouser |
| GRM188C81A106MA73D | Murata Electronics | 1 | 0 | 0 | DigiKey |
| GRM188R61E475KE11D | Murata Electronics | 1 | 0 | 29 703 | DigiKey |
| GRM21BR61A476ME15L | Murata Electronics | 1 | 0 | 0 | DigiKey |
| GRM21BR61E106KA73L | Murata Electronics | 8 | 0 | 1 506 878 | DigiKey |
| GRM21BR61E226ME44L | Murata Electronics | 5 | 0 | 0 | DigiKey |
| GRT155R61C105KE01D | Murata Electronics | 8 | 0 | 0 | DigiKey |
| MMBT3904LT1G | onsemi | 2 | 238 655 | 2 107 770 | Mouser |
| PTS810SJM250SMTRLFS | C&K | 3 | 26 090 | 66 969 | Mouser |
| RC0402FR-07100KL | YAGEO | 5 | 15 087 782 | 9 760 446 | Mouser |
| RC0402FR-07100RL | YAGEO | 1 | 10 492 685 | 2 260 954 | Mouser |
| RC0402FR-0710KL | YAGEO | 14 | 18 688 033 | 14 886 667 | Mouser |
| RC0402FR-0710RL | YAGEO | 1 | 1 573 481 | 1 572 126 | Mouser |
| RC0402FR-0712K4L | YAGEO | 1 | 367 277 | 230 | Mouser |
| RC0402FR-071KL | YAGEO | 9 | 7 948 268 | 7 516 003 | Mouser |
| RC0402FR-071ML | YAGEO | 2 | 3 185 208 | 547 242 | Mouser |
| RC0402FR-07330RL | YAGEO | 5 | 886 826 | 2 290 931 | Mouser |
| RC0402FR-0733RL | YAGEO | 1 | 1 928 984 | 1 818 234 | Mouser |
| RC0402FR-07453KL | YAGEO | 1 | 2 040 168 | 142 122 | Mouser |
| RC0402FR-07499RL | YAGEO | 1 | 354 266 | 0 | Mouser |
| RC0402FR-0749R9L | YAGEO | 4 | 2 437 070 | 1 402 872 | Mouser |
| RC0402FR-074K7L | YAGEO | 3 | 4 240 336 | 441 377 | Mouser |
| RC0402FR-075K1L | YAGEO | 2 | 1 706 600 | 1 614 572 | Mouser |
| RC0402JR-070RL | YAGEO | 10 | 4 639 285 | 0 | Mouser |
| SMA-J-P-H-ST-EM1 | Samtec Inc. | 1 | 29 127 | 32 585 | Mouser |
| SMAJ5.0A | Littelfuse | 1 | 1 924 | — | Mouser |
| TLV62569DRLR | Texas Instruments | 2 | 267 | 5 975 | Mouser |
| TPS22917DBVR | Texas Instruments | 2 | 0 | 126 640 | DigiKey |
| USB4105-GF-A | GCT | 1 | 369 623 | 300 714 | Mouser |
| USBLC6-2SC6 | STMicroelectronics | 1 | 71 586 | 78 477 | Mouser |
| UWT1A101MCL1GB | Nichicon | 1 | 2 734 | 29 591 | Mouser |
| W5500 | WIZnet | 1 | 0 | 7 371 | DigiKey |
| nRF9151-LACA-R7 | Nordic Semiconductor ASA | 1 | 1 647 | 4 606 | Mouser |

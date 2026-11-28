# gateway

Gateway firmware, split into a host and a radio:

| Path | What |
|---|---|
| `host/` | ESP-IDF 6.0 app on a classic ESP32 — now the Olimex ESP32-PoE-ISO (WROOM-32D), next the Olimex ESP32-POE2: Ethernet, MQTT, cloud enrolment, SLIP link to the radio, CoJP relay. |
| `radio/` | Zephyr app on the nRF9151 DK: PHY up (nrf91 backend, immediate power profile), link to the host (`src/modules/link`); the MAC (mesh root / sink) comes with plan task 4.2 |
| `Makefile` | `make help` |

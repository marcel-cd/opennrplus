# Sensor app (demo node)

Status: built 2026-12-01, bench passed 2026-12-02 (plan 01, 5.3 / 5.4,
with 3.3; results below).
The demo application of the Thingy:91 X: what it measures, what it
sends, what the LED shows. Code: `firmware/node/app/src/modules/sensor_app/`
and `modules/led/`; `CONFIG_ONRP_NODE_SENSOR_APP` (default on for the
Thingy, off on the DK and in the measurement builds).

## What it sends

While the node is a member of a network (`join`), on the application
endpoint (CVG 0x1C6E), as `onrp.mesh.Envelope` (`proto/mesh-messages_001.proto`):

| Message | When | Gateway topic |
|---|---|---|
| `OnrpSensorReport` (21) | every report interval; one as soon as the link is up after a boot or a join, or after one that could not be sent | `tb/<gw>/dev/<eui64>/status` |
| `OnrpNodeEvent` button (43) | a short press of the button | `…/event` |
| `OnrpNodeEvent` motion (43) | the ADXL367's activity threshold, at most one per report interval | `…/event` |

The **report interval** comes from the Join Response (key 14, C1): the
network's `report_interval_s` (cloud: `network.report_interval_s`,
default 60 s; to the gateways in the NetworkConfig) — the node keeps it
with its membership (`join/net` record v2) and takes a new one with its
next join. Without one it reports every 300 s.

| Field | Source | Unit |
|---|---|---|
| temperature, humidity, pressure | BME688 (Zephyr `bme680`, one forced measurement per report) | 0.01 °C, 0.01 %, Pa |
| battery voltage, charging | nPM1300 charger (`npm13xx_charger`) | mV; trickle, constant current or constant voltage |

A value the node could not read is left out of the report (proto3
`optional`); the cloud stores NULL.

**No gas resistance yet.** Zephyr's `bme680` driver enables the gas
measurement with the BME680's bit (CTRL_GAS_1 `run_gas`, bit 4); the
BME688 has it in bit 5 and its gas result in other registers, so the
value never changed (12.89 MΩ in every report on the bench). The field
stays in the message (`gas_ohm`) for a BME688 driver; an IAQ index
would need Bosch BSEC, which is closed.

## What it receives

`OnrpLedSet` (52) from the inspector of the cloud's devices page: the gateway gets a
`DeviceCommandFrame` on `tb/<gw>/dev/<eui64>/cmd` and sends its Envelope
down as a `D` frame (`doc/gateway/host-link.md`); the radio delivers it
at the node's next listen (the gateway's `battery` airtime policy:
`airtime.battery.listen_every`, `doc/stack/mac.md` "Airtime policies").

## The LED and the button

First match wins:

| LED | Meaning |
|---|---|
| blue, blinking 0.5 s | a join runs |
| green, 1 s | joined, or the link to the gateway is up (associated) |
| red, 1 s | the join ended without (refused, failed, stopped) |
| white, 0.2 s | a member's short button press (sent as an event) |
| yellow flash every second | a member searching its network (after a boot ~20–50 s: 11 channels, 2 s each) or its link lost |
| else | the operator's colour, off by default |

The link states come from the MAC's PT as `APP_EVENT_LINK_SEARCH`,
`LINK_UP`, `LINK_OFF` (`node_mac.c`, not while a pledge); the sensor
app sends an owed report on `LINK_UP`.

The button: not a member — a press starts a join (the join intent, J2);
a member — a short press is an event, held 3 s it starts a join.

## Threads

The app has its own thread (2 KB, priority 10) and a queue: the report
timer, the button, motion and downlinks arrive there, so the BME688's
measurement never runs on the MAC's or the PHY's thread. The
accelerometer's interrupt runs on the system work queue
(`ADXL367_TRIGGER_GLOBAL_THREAD`).

## Bench 2026-12-02

One hop, Thingy:91 X ↔ gateway GW-01, report interval 60 s:

- **Interval:** the gateway's retained NetworkConfig was older than the
  field (`reports every 0 s`); republished as v9 with 60 s, the host took
  it at once, the Thingy with its next join (`join start`).
- **Reports:** every 60 s, 21 octets (26 with the gas field); in
  `sensor_readings` ~1 s after the node sent it (node → radio → host →
  MQTT → cloud). After a reboot the first report went 24 s after boot,
  as the link came up. Values: 21.6–22.6 °C, 29.6–31.3 %, 926.6 hPa,
  4.17 V.
- **Events:** a button press and a motion each arrived as one event and
  showed in the devices page.
- **LED:** blue from the UI lit the LED 1.2 s after the API call
  (battery class: the node listens every 4th allocation, 2.5 s).
- **Fixed on the bench:** the first report after a join was lost
  (-EAGAIN, sent 10 s after the join, before the association); the gas
  value (above); a searching node showed nothing (now the yellow flash).

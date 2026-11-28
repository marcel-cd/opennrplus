# Ping-pong

PHY bring-up and the base for the power measurements. One board pings,
the other answers. No MAC: the payload follows the DECT NR+ physical
header (type 2, format 001) directly.

Status: **runs on hardware** since 2026-11-27 (DK pings, Thingy:91 X
pongs, see "First run results").

## Timing

Everything is scheduled in stack time (69.12 MHz ticks, the modem's
clock on the nRF91):

```
pinger   ──[TX ping]────────────────────────[RX window]────────── sleep ── next ping
           T                          T+offset-guard  T+offset+pkt+guard  T+interval
ponger   ──[RX ......... ping STF at S]─────[TX pong]───[RX ...
                                            S+offset
```

- The pinger plans T, T+interval, … ahead in modem time; nothing on the
  app core is time-critical.
- The ponger answers at the ping's STF + offset in **its** clock, so
  the pong reaches the pinger at T + offset whatever the two clocks
  read. The deviation from T + offset (`dev`, in ticks of 14.5 ns)
  shows the timing accuracy.
- The pinger's radio is on only for the ping and the RX window. With a
  long interval and a standby power profile the pinger behaves like a
  battery node.
- The ponger listens continuously (like a mains-powered router).

## First run

0. Probes: `make probes` lists the J-Links and the chip behind each
   (an unpowered board shows "no target"). Put the serials into
   `.makelocal` as `JLINK_SERIAL_dk` / `JLINK_SERIAL_thingy`; flashing
   refuses to run without one. Console ports are found automatically.
1. Modem firmware, once per board: `make modem-flash BOARD=dk`,
   `make modem-flash BOARD=thingy`.
2. App: `make config BOARD=dk`, `make config BOARD=thingy`, then
   `make flash BOARD=dk`, `make flash BOARD=thingy`. Each role sets
   its power profile when it starts: ft / pong immediate (nrf91: low
   latency), pt / ping standby without LBT (nrf91: non-LBT with
   standby) (`pp info` shows it; `pp set mode` overrides). (The first
   runs below were made with both boards in low latency.)
   Over the
   Thingy's factory image, run `make recover BOARD=thingy` first (its
   UICR holds the factory bootloader keys; error "contains UICR data,
   but your device already has data there"). Recover keeps the modem
   firmware.
3. Consoles: `make monitor BOARD=dk` / `make monitor BOARD=thingy`
   (115200 baud). The boot log shows `DECT PHY up: short id 0x…`.
4. Thingy: `pp pong`. DK: `pp ping 20`.
5. Each pong logs `dev`, RSSI and SNR in both directions; `pp stats`
   shows the totals.

If it doesn't work:
- `DECT PHY failed to start` / `init: …` → PHY modem firmware missing
  (LTE firmware on the chip).
- `too late to answer` on the ponger → `pp set offset 24` (10 ms) on
  both boards.
- `op-start-time-late` → `pp set lead 5000`.
- Pongs never arrive but pings do → raise `pp set guard 1000`; check
  `pp info` (same carrier and network ID on both).

## First run results (2026-11-27)

DK pinger, Thingy:91 X ponger, defaults (1 s, 10 B, MCS1, 0 dBm,
offset 12 slots, guard 200 µs, low-latency), boards on the desk:

| | |
|---|---|
| Exchanges | 20 sent, 20 received, 0 lost / errors / late |
| `dev` | 36 or 56 ticks (520 / 810 ns), avg 50 |
| RSSI | -28 … -29 dBm both directions |
| SNR | 23.5 … 27.75 dB |

- `dev` takes only two values, 20 ticks apart (289 ns, half a sample
  at 1.728 MS/s): presumably the resolution of the STF timestamp.
  The constant ~46 ticks is the TX/RX chain delay of both boards.
- Timing over the 5 ms offset is accurate to < 1 µs: the 200 µs guard
  is far larger than needed here (the guard sweep shows how far down).
- The log timestamps on both boards advance ~1.00004 s per 1 s
  modem-time interval: the app clock (32 kHz RTC) and the DK's modem
  clock differ by ~40 ppm. Not yet clear which side is off.
- -28 dBm at 0 dBm TX is a strong signal; at +19 dBm the receiver
  likely saturates at this distance.

## Beacon mode (time sync)

The battery node's real job: stay on the parent's slot grid while
sleeping, with the correction in the ACK (option b in
`doc/architecture.md`, "Time sync across hops"). Status: **runs on
hardware** since 2026-11-27, see "Beacon mode results".

```
ft  ─[beacon n]── listen ──[uplink, slot u]──────[ACK + correction]── listen ──[beacon n+1]
                             STF S                S + offset
pt     sleep ...    TX at its estimate of slot u   RX window ±guard    sleep ...
```

- **ft** (parent, mains; Thingy): owns the grid, slot u starts at
  t0 + u · 416.7 µs. Beacon every `beacon` ms, listens in between. For
  each uplink it measures the STF against its grid
  (correction = STF − start of slot u) and returns it in the ACK, sent
  at the uplink's STF + offset.
- **pt** (child, battery; DK): scans until it has two beacons (offset
  and a first drift estimate), then only wakes for its uplink — halfway
  between two beacons, every `interval` ms rounded to beacon periods —
  and the ACK window. Each correction moves its copy of the grid onto
  the FT's and refines the drift (gain 1/2; the first ACK after a
  beacon only re-anchors, since a beacon anchor carries the chain
  delay). After 3 uplinks without an ACK it rescans.
- The ACK is timed from the received uplink, so it lands where the pt
  expects it even when the pt is off: the ACK window (`guard`) only
  has to cover the chain jitter, not the drift.
- Drift: positive = the pt's modem clock runs faster than the ft's.

First run:

1. Thingy: `pp ft`. DK: `pp pt 30`.
2. The DK logs `synced to FT 0x…`, then one line per ACK: `error`
   (the correction, in ticks and ns) and the drift estimate. The
   Thingy logs each uplink with the same error.
3. Expected: the first error is about the chain delay (~46 ticks, as
   in ping-pong — the beacon anchor carries it). From then on the error
   stays around 0 within about ±20 ticks (the timestamp resolution)
   plus whatever the drift does during the sleep, and the drift
   settles at a stable value. The ACK itself always arrives ~46 ticks
   after the centre of the pt's window (chain delay of both boards).

### Beacon mode results (2026-11-27)

ft on the DK (0xd27b), pt on the Thingy:91 X (0x7425), defaults
(beacon and uplink 1 s, MCS1, 0 dBm, ACK window ±200 µs, low latency),
boards on the desk:

| | |
|---|---|
| Uplinks / ACKs | 10 / 10, nothing lost, no resync |
| First error (after the beacon anchor) | 48 ticks (694 ns) = the chain delay, as expected |
| Error afterwards | -25 … +16 ticks (-361 … +231 ns), mean ≈ +1 |
| Drift (Thingy modem vs. DK modem) | -0.04 ppm from the two beacons, then -0.15 … +0.02 ppm |

- After 1 s of sleep the pt sits on the ft's grid within ±0.4 µs.
- The two **modem** clocks agree within ~0.1 ppm. The ~40 ppm seen
  in the first ping-pong run is between each board's 32 kHz app clock
  (crystal on both) and its modem clock, not between the boards —
  irrelevant here, everything radio-timed runs in modem time.
- Not yet known: whether that holds over temperature and for other
  boards, and whether the modem corrects its own frequency to what it
  receives (which would make the near-zero drift partly an artefact
  that shows up after long sleeps). The sleep-length test answers it.

Measurements (Joulescope on the DK):

- Guard sweep: `pp set guard 200 … 5` on the DK. The ACK should keep
  arriving down to a few µs; where it stops is the real floor.
- Sleep length: `pp set interval 1000 … 60000` on the DK (multiples of
  the beacon period). The error after each sleep shows the residual
  drift, i.e. how far an uncorrected node would walk off.
- Charge per exchange (uplink + ACK window) per power profile, compared
  with the ping-pong numbers.

## Commands

| Command | |
|---|---|
| `pp ping [count]` | start pinging (0 = until `pp stop`) |
| `pp pong` | answer pings |
| `pp ft` | beacon mode, parent: beacons + time correction in each ACK |
| `pp pt [count]` | beacon mode, child: sync to an ft, then `count` uplinks (0 = until `pp stop`) |
| `pp stop` | stop, print the summary |
| `pp stats [reset]` | statistics |
| `pp info` | radio and ping-pong settings |
| `pp latency` | the radio's capabilities (release, MCS, HARQ processes and D, responder budget, bands) and, per power profile, the minimum lead for TX / RX / RSSI and the minimum gap between operations, in ticks (nrf91: lead = the mode's operation start-up + the path's idle → active time, gap = the operation transition) |
| `pp tbs` | payload bytes per packet length and MCS |
| `pp set interval <ms>` | time between pings / pt uplinks (default 1000) |
| `pp set beacon <ms>` | ft beacon period, multiple of 10, ≥ 50 (default 1000) |
| `pp set offset <slots>` | pong / ACK delay after the ping / uplink (default 12 = 5 ms) — same on both boards |
| `pp set guard <us>` | pinger / pt RX window margin (default 200) |
| `pp set lead <us>` | minimum scheduling lead (default 2000; the radio's own lead for TX and RX is used if larger) |
| `pp set mcs <0-4>` | pinger's MCS (the pong uses the ping's) |
| `pp set power <dBm>` | TX power (default 0 dBm) |
| `pp set size <bytes>` | payload size (default 10; the pong echoes it) |
| `pp set peer <id\|any>` | address one ponger (needed with two pongers) |
| `pp set lbt <on\|off>` | listen before pings, uplinks and beacons |
| `pp set mode <auto\|immediate\|standby-lbt\|standby>` | power profile for the next run (the old names `ll`, `lls`, `nolbt` still work); `auto` (default): per role — ft / pong immediate, pt / ping standby without LBT (standby with LBT when LBT is on) |
| `pp set carrier <n>` | carrier, same band group (default 1677, EU band 1) |
| `pp set verbose <on\|off>` | log every exchange |

## Packet

Raw test payload after the physical header, little endian. Not the
Release 2 MAC — in the MAC the correction becomes a proprietary IE.

| Byte | Field |
|---|---|
| 0 | magic `0xD1` |
| 1 | type: 1 ping, 2 pong, 3 beacon, 4 uplink, 5 ACK |
| 2–3 | sequence number |
| 4–5 | payload size (the pong echoes it) |
| 6–7 | pong / ACK: RSSI-2 of the request at the answerer (0.5 dB) |
| 8–9 | pong / ACK: SNR of the request at the answerer (0.25 dB) |
| 10… | type-specific, then padding up to `size` |

| Type | Bytes 10… |
|---|---|
| beacon | u32 slot of this beacon, u16 beacon period (ms) |
| uplink | u32 slot the pt aimed at |
| ACK | u32 slot (echo), i32 correction in ticks (> 0: the uplink arrived late) |

## Power measurements

Setup, builds and results: [power.md](power.md). Measure with builds
that have no UART (`MEAS=…`), not with the console build.

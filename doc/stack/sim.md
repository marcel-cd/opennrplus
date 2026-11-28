# Simulator

Many simulated radios in one process, in virtual time, running the
real MAC core (`firmware/stack/sim/`, API `<onrp/sim.h>`; design:
`doc/architecture.md`, Simulation). Plain C; the tests use ztest on
`native_sim`.

## Run

```bash
make -C firmware/stack test                    # plain-C check + all suites
make -C firmware/stack test TESTS=tests/sim    # the simulator suites only
```

A scenario is a ztest file in `firmware/stack/tests/sim/src/`; helpers
for worlds, raw radios and MAC nodes are in `scenario.h`.

## Write a scenario

```c
static struct onrp_sim w;           /* large: keep it static */
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;

ZTEST(my_suite, test_ft_and_pt)
{
	world_init(&w, 1 /* seed */, 0 /* fading dB */);
	int a = node_at(&w, 0, 0);          /* metres */
	int b = node_at(&w, 25, 0);

	mac_node(&w, b, &pt, ONRP_MAC_ROLE_PT, 0x201, NULL, &pt_log);
	mac_node(&w, a, &ft, ONRP_MAC_ROLE_FT, 0x101, NULL, &ft_log);
	onrp_sim_run_for(&w, ONRP_PHY_MS_TO_TICKS(5000));

	zassert_true(pt_log.rx > 0);
}
```

- **Nodes:** `onrp_sim_node_add()` with a position (mm) and optional
  capabilities (`struct onrp_phy_caps`; default: band 1, D = 2, 50 µs
  lead immediate / 500 µs from standby).
- **Channel:** log-distance path loss (38 dB at 1 m, exponent 3) or
  `onrp_sim_link_loss_set()` per pair (`ONRP_SIM_LOSS_BLOCKED`); noise
  floor -105 dBm, capture margin 6 dB, fading off — all in
  `struct onrp_sim_cfg`.
- **MAC nodes:** `onrp_sim_mac_attach()` initialises the node's radio
  with its events going to the MAC; `onrp_mac_start()` starts it.
  Indications go to the callback, logs to `onrp_sim_log_set()`.
- **Raw radios** (PHY tests): `onrp_phy_init(onrp_sim_phy(&w, n), …)`
  with your own callback, then schedule TX / RX / RSSI as on a board.
- **Time:** `onrp_sim_run_until()` / `_run_for()` run every event up
  to that time. Nothing happens between calls.

## What the model does and does not

Modelled: TX at its start time (lead and gap of the power profile, LBT
over the period before the start), RX windows (a packet whose STF is in
the window is received to its end; single-shot / semi-continuous stop
after it; continuous drops format 000, as the nrf91 modem), RSSI-2 /
SNR, collisions (an overlap within the capture margin breaks the
header or the payload), MCS thresholds, half duplex, RSSI-1 per
subslot, the HARQ responder at header time (STF + 2 symbols) with the
response at n + D + 1 and ACK only if the payload passed.

Not modelled: clock offset and drift between nodes, propagation delay,
multipath, adjacent channels, AGC, RSSI reporting during RX, real
decoding, the radio's CPU time. Thresholds are rough AWGN figures, not
measured.

## Determinism

Every transmission and every radio event goes into a hash
(`onrp_sim_trace_hash()`); the same seed and scenario give the same
hash. Equal times run in the order they were queued. Each node draws
its randomness (Short RD ID, …) from its own seeded stream.
`onrp_sim_overflows()` must stay 0 (fixed tables: 16 nodes, 8
operations per radio, 48 transmissions on the medium, 512 events).

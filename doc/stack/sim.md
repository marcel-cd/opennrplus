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
for worlds, interferers, raw radios and MAC nodes (indications
collected: beacons, sync, channel, TX, association, data) are in
`scenario.h`: `mac_node_keyed()` starts a node with the tests' MAC keys
(security mode 1), `until_link()` runs until a PT's link HPC is set up
(4.2f: its first uplink after the association), `world_log()` prints
every node's MAC log with the world time.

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

	onrp_sim_node_clock_set(&w, b, 0, ONRP_SIM_PPM(-20)); /* PT 20 ppm slow */
	interferer(&w, 1657, -60);                            /* channel 1657 busy */
	mac_node(&w, b, &pt, ONRP_MAC_ROLE_PT, 0x201, NULL, &pt_log);
	mac_node(&w, a, &ft, ONRP_MAC_ROLE_FT, 0x101, NULL, &ft_log);
	onrp_sim_run_for(&w, ONRP_PHY_MS_TO_TICKS(30000));

	zassert_equal(pt_log.locked, 1);  /* FT scanned, beaconed; PT found it */
}
```

- **Nodes:** `onrp_sim_node_add()` with a position (mm) and optional
  capabilities (`struct onrp_phy_caps`). Default since 4.2e: the
  nRF9151 as measured (doc/stack/mac.md, "Hardware values"): band 1 =
  carriers 1657…1677 at power class II (21 dBm), D = 2, 8 HARQ
  processes, 25 344 B soft buffer; lead TX / RX immediate 29 030 /
  24 192 ticks, standby+LBT 116 812 / 111 974, standby-no-LBT 71 884 /
  67 046; 26 956 ticks gap between two operations in every profile. An
  operation closer than the lead fails LATE, one within the gap of
  another CONFLICT — as on the modem, and in the node's own clock, as
  the modem counts them: a drifting node's gap is not as long in world
  time (found with routers at ±15 ppm, plan 4.5a — checked in world
  time, every DL window right after an UL was refused).
- **Clocks:** every node has its own: `clock_offset` (ticks at world
  time 0) and `clock_ppb` in the node config, or
  `onrp_sim_node_clock_set(w, n, offset, ONRP_SIM_PPM(20))`. local =
  offset + world × (1 + ppb / 10⁹), integer and monotonic, set not drawn.
  The node's radio and MAC see only their own clock (time_get, every
  start_time, stf_time, event time, MAC timer);
  `onrp_sim_local_time()` / `onrp_sim_global_time()` convert, so a test
  can compare an FT's grid with a PT's copy of it.
- **Channel:** log-distance path loss (38 dB at 1 m, exponent 3) or
  `onrp_sim_link_loss_set()` per pair (`ONRP_SIM_LOSS_BLOCKED`); noise
  floor -105 dBm, capture margin 6 dB, fading off — all in
  `struct onrp_sim_cfg`. Transmissions on different carriers do not
  interfere.
- **Interferers:** `onrp_sim_interferer_add()` puts a background
  signal on one carrier (another system, a busy channel): the same level
  at every node, always on or `on` ticks of every `period` from `phase`
  (world time; up to 16). RSSI-1, LBT and receptions on that carrier
  see it — so a channel scan has something to find.
- **MAC nodes:** `onrp_sim_mac_attach()` initialises the node's radio
  with its events going to the MAC; `onrp_mac_start()` starts it. A
  router (plan 4.5) has two: `onrp_sim_mac_attach_phy()` puts each on a
  user of the radio multiplexer (`<onrp/phy/mux.h>`), each with its own
  environment and timer.
  Indications go to the callback, logs to `onrp_sim_log_set()`.
- **Raw radios** (PHY tests): `onrp_phy_init(onrp_sim_phy(&w, n), …)`
  with your own callback, then schedule TX / RX / RSSI as on a board.
- **Time:** `onrp_sim_run_until()` / `_run_for()` run every event up
  to that time. Nothing happens between calls.
- **Faults:** `onrp_sim_payload_drop(w, node, n)` — the payload of the
  node's next n transmissions fails at every receiver while the header
  still decodes, so a HARQ answer says NACK (4.2f, `test_data.c`). Not
  traced. A raw radio can play a sniffer (semi-continuous RX with the
  receiver filter of the node it listens for: HARQ packets are not
  received in continuous RX) or a rogue that replays captured PDUs
  (`test_link_hpc.c`).
- **An FT's grid** starts two frames after it is started (the
  last-minute scan of frame −2): a PT started at the same instant ends
  its first search dwell (one Cluster Beacon period + 2 frames) right on
  Cluster Beacon 200; scenarios start PTs 10 ms after the FT.

## What the model does and does not

Modelled: TX at its start time (lead and gap of the power profile, LBT
over the period before the start), RX windows (a packet whose STF is in
the window is received to its end; single-shot / semi-continuous stop
after it; continuous drops format 000, as the nrf91 modem), RSSI-2 /
SNR, collisions (an overlap within the capture margin breaks the
header or the payload), MCS thresholds, half duplex, RSSI-1 per
subslot, the HARQ responder at header time (STF + 2 symbols) with the
response at n + D + 1 and ACK only if the payload passed.

Also modelled (4.2d): clock offset and drift per node, background
interferers per carrier (a reception survives one only with the capture
margin, like a transmission).

Transport blocks (4.2e bench finding, doc/stack/mac.md): like the nRF91
modem, a transmission carries its whole transport block — the TBS of
its MCS and packet length (TS 103 636-3 5.3), zeros behind the payload
it was given — and a receiver gets all of it (`sim_medium.c`). Before,
the sim delivered exactly the length sent, so a sealed PDU without
padding opened in the sim and failed its MIC on the boards.
`tests/sim/src/test_tb.c` sends one both ways and checks that every PDU
the MAC sends fills its block.

MAC timer (4.2f): one per node like a delayable work item — a new
start queues an event only if none is queued at or before its expiry,
an early event queues the next one (`sim_env.c`). Before, every start
queued an event and a PT that re-armed at each occurrence (repeat 1)
filled the queue with stale far-future ones.

Not modelled: clock jitter (a node's clock is exact in its own terms,
so STF timestamps carry no noise), propagation delay, multipath,
adjacent channels, AGC, RSSI reporting during RX, real decoding, the
radio's CPU time. Thresholds are rough AWGN figures, not measured.

## Determinism

Every transmission and every radio event goes into a hash
(`onrp_sim_trace_hash()`); the same seed and scenario give the same
hash. Equal times run in the order they were queued. Each node draws
its randomness (Short RD ID, …) from its own seeded stream.
`onrp_sim_overflows()` must stay 0 (fixed tables: 64 nodes, 16
operations per radio, 192 transmissions on the medium, 4096 events, 16
interferers; plan 4.5 raised them for meshes). Clocks and interferers are set, not drawn: with offset 0
and no drift a node's time is the world's, and old traces stay the
same.

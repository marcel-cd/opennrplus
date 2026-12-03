# Network configuration (cloud → gateway → radio)

Status: built 2026-11-30 (plan 01, task 2.4; cloud unit tests, firmware
builds); bench test below. Rule C2 in `doc/architecture.md`: the
network's values and its MAC timings and options live in the cloud and
reach the radio at runtime.

## The path

```
cloud (network table)
  └─ NetworkConfig, retained on tb/<gw>/network  (proto/cloud-downlink_001.proto)
      └─ gateway host: checks, stores in NVS     (firmware/gateway/host/main/modules/net_config)
          ├─ `!F`  Network ID, its Long RD ID, MAC keys, channel
          ├─ `!K`  the MAC key pairs by Key Index (5.5)
          ├─ `!C`  the MAC configuration keys set      (doc/gateway/host-link.md)
          │   └─ radio: onrp_mac_config_set() while it runs (gw_mac_cfg.c)
          └─ the join server: the network's join key, the Long RD ID block (3.4c)
```

`NetworkConfig` carries:

| Field | Meaning |
|---|---|
| `version` | counts up with every change |
| `network_id` | the 32-bit DECT NR+ Network ID (TS 103 636-4 4.2.3.1) |
| `mac_integrity_key`, `mac_cipher_key` | MAC security mode 1 keys (5.9.1), 16 octets each |
| `sink_long_rd_id` | this gateway's Long RD ID (4.2.3.2) |
| `channel` | the operating channel, 0 = the radio scans |
| `mac` | `{key, value}` for every MAC configuration key that differs from the firmware default (names in `doc/stack/mac.md`, Configuration) |
| `join_key` | the network's join key (plan 3.4c, J3): the join servers' P-256 private key, 32 octets, the same at every gateway, so the key a node pinned (K1) holds at all of them; empty: the gateway keeps its own (standalone, 2.6) |
| `long_rd_first`, `long_rd_last` | this gateway's block of Long RD IDs for the nodes it admits; 0, 0: none (its own range) |
| `report_interval_s` | how often the nodes report (C1, plan 5.3): the join server puts it into each Join Response (`doc/cloud/cojp.md` key 14); 0: the gateway's 300 s. Admin API: `reportIntervalS` (10..86400), a node takes a new one with its next join |
| `key_index` | the Key Index (TS 103 636-4 6.4.3.1) of `mac_integrity_key` / `mac_cipher_key`, the pair the radio seals with (plan 5.5) |
| `other_key` | a second pair `{index, integrity_key, cipher_key}` while a rekey runs: the next one while it is handed out, the previous one in the grace after the switch; absent otherwise |

**Rekey (K2, plan 5.5).** The cloud changes the MAC keys in three
NetworkConfigs:
1. *handing out*: the next pair (Key Index + 1 mod 4) as `other_key`; the
   radio opens with both, each join server hands the next pair to every
   joined node in a Parameter Update (`doc/cloud/cojp.md`) and again
   every `rekey.retry_s` until it answers; a node seals with it as soon
   as it has it;
2. as soon as every joined node holds it (the gateways report each
   node's Key Index), at the latest after `rekey.switch_s`: the next pair
   in fields 3 / 4 with its `key_index`, the old one as `other_key` — the
   radio seals with the new pair and opens with the old one for
   `rekey.grace_s`; to a node that still seals with the old pair it seals
   with that one, so a late node still gets its update (stack: the
   child's `key_pref`; bench 2026-12-02: without it a battery node whose
   update was queued 2 s before the switch never got it);
3. then the old pair goes: a node without the new one — released,
   blocked, or away — no longer reaches the network.

Started by the operator ("Change network keys", `POST /api/network/rekey`)
and by every release or block of a joined node; a new start during the
grace ends it first. The phase is in the `network` row, so a cloud
restart carries on; each step is audited (`network_rekey`). Each gateway
reports the Key Index every node holds (JoinNode `CHANGE_KEYS`), the
devices page shows it.

The join key is made when a gateway first needs it (`network.join_key`);
the admin view (`GET /api/admin/network`) shows its fingerprint
(`joinKeyFingerprint`, what a node's `join` shows). Like the MAC keys it
travels only inside the gateway's mTLS session and sits in the broker's
retained message under the gateway's ACL. **Blocks:** the gateways' own
Long RD IDs (the sinks') come from the network counter, 0x0001..0x00FF;
block *b* (1..239, `gateways.long_rd_block`, the lowest free one at the
first NetworkConfig) is *b* × 0x100 .. *b* × 0x100 + 0xFF, so no two
gateways hand out the same ID.

The cloud publishes it at a gateway's enrol, when a gateway comes online
after a gap, and to every gateway on a change. Retained, so a gateway
gets the latest at every (re-)connect; it keeps the last one in NVS and
gives it to the radio at every radio start. The enrol response no longer
carries a network block (its field 6 is reserved).

The other nodes get their configuration by unicast (C1): today only what
the Join Response carries (`doc/cloud/cojp.md`); the rest of C2 for nodes
comes with a management message (open point).

## Changing it

The operator's page "Network" (plan 3.3): the channel, the report
interval, the MAC keys with their rekey, the airtime policies (plan 4.7)
and every other MAC configuration key with its default. The policies are
code in the gateways' radio firmware, which report them in their
`gw/status` (`GatewayStatus.airtime`: in the first status after
connecting and after the radio reported them again); the page lists each
with the gateways that run it and its tunable fields, the
`airtime.<policy>.<field>` keys, with the firmware's value and range.
Which node gets which policy is the gateway firmware's choice, not
configuration. The radio takes a change at once (`!C`); a node gets its
new link when it associates again. Its API, with the operator's session:
`GET /api/network`, `GET /api/network/airtime` (the reported policies),
`PUT /api/network` (as below, audited as `network_config_changed`),
`POST /api/network/rekey`. For tools the admin
API stays, with the bearer `PLATFORM_ADMIN_TOKEN` (`cloud/.env`):

```
T=$(grep '^PLATFORM_ADMIN_TOKEN=' cloud/.env | cut -d= -f2-)
curl -s -H "Authorization: Bearer $T" localhost:3000/api/admin/network
curl -s -X PUT -H "Authorization: Bearer $T" -H 'content-type: application/json' \
     -d '{"mac": {"beacon.cluster_period_ms": 1000}}' localhost:3000/api/admin/network
```

- `PUT /api/admin/network` `{"channel"?: n | null, "reportIntervalS"?: n |
  null, "mac"?: {"<key>": value | null}}` — `null` puts a value back to
  the gateways' settings file's; the answer says how many gateways got
  it. Which keys exist, the file's values and the safe ranges: the
  gateways' reports (plan 4.10b, `GET /api/network/settings`; retained
  `gw/settings`, `proto/settings_001.proto`) — the cloud keeps no copy.
  A key they do not know, a value out of its range or codes: 400; no
  gateway reported yet: 409. Not here: `radio.channel` (use `channel`),
  `version`, nor what a running network cannot change — MCS, door,
  security mode, a policy's part length are fixed in the settings file
  (plan 4.10, `doc/stack/settings.md`). A gateway gets only the keys its
  gateways report (one stored before it became fixed is not sent), the
  channel and the report interval only when the operator set them
  (`NetworkConfig.channel` absent, `report_interval_s` 0: the file's).
- `PUT /api/admin/network/keys` `{"networkId": n, "macIntegrityKey": "<32
  hex>", "macCipherKey": "<32 hex>"}` — replaces the Network ID and the
  keys (for example to take over the values a bench network already runs
  on). Every node with the old ones loses the network until it gets the
  new ones.
- `GET /api/admin/network` — Network ID, version, channel, the keys set;
  never the MAC keys.

## Bench test 2.4 (boards)

Flash the host and the radio (new `!C` frame; the host also reads the
roster's renamed fields). Cloud: `pnpm --filter @opennrplus/backend
db:migrate` (migration `0002_network_config`) and `pnpm dev`.

1. **The cloud's keys.** The radio and the Thingy run on Network ID
   `0x00dece01` (the Thingy's `CONFIG_ONRP_NODE_NETWORK_ID`). Give the
   cloud that Network ID with its keys (`PUT /api/admin/network/keys`;
   never in a log). Host: `NetworkConfig v2 from the cloud: Network ID
   0x00dece01, sink 0x00000001, channel 0, 0 MAC key(s)`; radio: `MAC
   keys from `!F` replaced` — the FT keeps running. The Thingy loses the
   link until it has the same keys (`mac keys <cipher> <integrity>`,
   until CoJP brings them, 5.2); its key check values (`mac keys`) match
   AES-128(key, 0^128)[0..2] of the cloud's keys, and it associates
   again.
2. **A key at runtime.** `PUT /api/admin/network` with
   `{"mac": {"beacon.cluster_period_ms": 1000}}`. Host: `NetworkConfig
   v… 1 MAC key(s)`, `MAC configuration v… to the radio: 1 key(s) set`;
   radio: `MAC configuration v…: 1 key(s) set, applied`, `mac cfg` shows
   `beacon.cluster_period_ms 1000`. On air: the Thingy, synced but not
   associated (`mac pt release`, `mac pt start`; `mac pt assoc` takes it
   back in), logs `tracking FT …` every 1 s, the SFN 100 frames on,
   instead of every 2 s — without a reboot. (Associated, a battery PT
   runs on its own grid, "grid by T2", and does not log Cluster Beacons.)
3. **Back.** `{"mac": {"beacon.cluster_period_ms": null}}`: `0 key(s)`,
   the radio back at 2000 ms.
4. **Refused.** `{"mac": {"beacon.cluster_period_ms": 1234}}` (not a
   Cluster Beacon period of TS 103 636-4): the cloud takes it, the radio
   logs `MAC configuration v… refused: beacon.cluster_period_ms has no
   Cluster Beacon period code — kept the running one`. Put it back with
   `null`, or every reconnect brings the refused set again.
5. **After a host reboot** the host logs the stored NetworkConfig going
   to the radio at link-up, and the broker replays the retained one.

## Open points

- The operator UI (3.3) for these values.
- The configuration of the other nodes (C1: a management message).
- The data service's options (`routing.*`, `dlc.tx_discard_ms`,
  `cvg.rx_discard_ms`, `doc/stack/dlc.md`) are not keys of it yet.
- A key the radio refuses is only in the radio's log; the cloud does not
  learn it (a report in the gateway status would).

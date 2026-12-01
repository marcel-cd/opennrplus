# CoJP join (cloud side)

Status: the Join Response with the OpenNR+ parameters built 2026-11-30
(plan 01, task 3.2; unit tests), the node's identity and the lab tool
2026-12-01 (5.1, `doc/node/identity.md`), the gateway's network from the
cloud 2026-11-30 (2.4). Not yet run end to end: the node's join client
is task 5.2.

**Changing (decided 2026-12-01, `doc/architecture.md` J2, J3, K1):** the
join server moves to the gateway host and works without internet; the
join runs EDHOC with a key pair per node instead of the PSK; admission
is Local, Remote or Known. The Join Response below stays. This page
describes the cloud JRC as built.

A node without MAC keys — a pledge — joins through a gateway: it
associates over a join link without MAC security (`doc/stack/mac.md`,
"Join path", rule J1) and talks to the join server (JRC) in the cloud
with **CoJP (RFC 9031) over OSCORE (RFC 8613)**. The radio, the host and
MQTT carry opaque bytes; only the node and the cloud hold the key.
Code: `cloud/backend/src/jrc/`.

## The way of a join

```
pledge                 gateway radio / host            cloud (JRC)
  │ Join Request (OSCORE, CoJP endpoint 0x1C6F)             │
  ├──── join link, plain ────► M ──► tb/<gw>/dev/<eui>/cojp ─►│ kid → registry row → PSK
  │                                                          │ claim state machine
  │◄─── join link, plain ───── P ◄── …/cojp_cmd ◄────────────┤ Join Response (OSCORE)
```

- `<eui>` in the topic is what the radio calls the pledge: its pseudo
  EUI-64 (`02 4f 4e 52` + its temporary Long RD ID,
  `doc/gateway/host-link.md`). It only routes the answer back. The cloud
  finds the device by the **OSCORE kid** in the request.
- The host remembers for 5 minutes which way a pledge's request came and
  sends the answer as a `P` frame; the radio passes it over the join link
  on the CoJP endpoint.
- The pledge asks again every `retry_after_s` (30 s) while its claim is
  pending.

## Keys and identities

| | Value |
|---|---|
| PSK_JRC | the PSK version as built: 32 octets per device. Replaced by the node's key pair and EDHOC (K1, `doc/node/identity.md`); the lab tool registers public keys now |
| OSCORE Master Secret | PSK_JRC |
| Master Salt | ASCII `onrp-cojp-v1`, zero-padded to 16 octets |
| ID Context | the device's EUI-64 (8 octets), never on the wire |
| Sender ID of the node (kid) | the low 7 octets of its EUI-64 (AES-CCM-16-64-128 allows 7) |
| Sender ID of the JRC | ASCII `jrc` |
| AEAD | AES-CCM-16-64-128 (COSE algorithm 10) |
| Replay | the node's sequence numbers in a 64-wide window per device; the cloud's own counter per device, never reused |

## Claim states

| State | Join Response | How it moves on |
|---|---|---|
| unclaimed | `pending` | the first Join Request opens the claim (`pending_admin`) |
| pending_admin | `pending` | the operator approves or rejects it in the UI |
| approved / committed | `ok` | the same answer on every repeat (a lost answer is asked for again) |
| blocked | `blocked` + reason | — |

The operator UI lists every registry row with its state under
"Registered nodes" (`GET /api/registered-nodes`, operator session, never
the PSK), the ones in `pending_admin` and `blocked` under "Pending joins".
A node the cloud does not know (no registry row for the kid) gets no
answer. At the commit the node gets its Long RD ID from the network's
address counter (0x0001–0xEFFF, never reused; the gateways draw from the
same counter), a `devices` row, and a place in the roster the gateway
receives (`tb/<gw>/devices/roster`), so the radio maps its Long RD ID to
its EUI-64.

## Join Response

CBOR map with integer keys, the plaintext inside OSCORE. A key number
keeps its meaning for good; the ones the `_001` generation used for
802.15.4 parameters are reserved.

| Key | Field | Type | In | Meaning |
|---|---|---|---|---|
| 1 | status | tstr | always | `ok`, `pending`, `blocked`, `unknown_eui64` |
| 2 | mac_integrity_key | bstr(16) | ok | MAC security mode 1 integrity key (TS 103 636-4 5.9.1.2) |
| 3 | mac_cipher_key | bstr(16) | ok | MAC security mode 1 cipher key (5.9.1.3) |
| 4 | network_id | uint | ok | the 32-bit Network ID (4.2.3.1) |
| 8 | issued_at | uint | ok, if the join server knows the time | unix seconds |
| 10 | retry_after_s | uint | pending | when to ask again |
| 11 | long_rd_id | uint | ok | the node's Long RD ID (4.2.3.2) |
| 13 | reason | tstr | errors, optional | for the log |
| 14 | cfg | map | ok | configuration by unicast (C1): `{1: report_interval_s}` (300 until the network configuration of 2.4 carries it) |

5, 6, 7, 9, 12: reserved (were fleet_id, serial, tenant_id, expires_at,
slotframe). An `ok` response is about 63 octets of CBOR — it reaches the
pledge in DECT NR+ segments (about 9 s for 80 octets to a mains pledge,
`doc/stack/mac.md`), so nothing rides in it that the node does not need.

The **Join Request** is `{15: hw_model}` (RFC 9031 8.4.1 allows `{}`);
the join on the air: `doc/join/protocol.md`.

With the response the node knows the network's keys and its own
address: it ends the join link and associates again, secured (J1).

## Where the values live

The `network` table (one row): `network_id` (random, neither its 24 MSB
nor its 8 LSB zero, TS 103 636-4 4.2.3.1), `mac_integrity_key`,
`mac_cipher_key`, and the counter `next_long_rd_id`. `node_registry`
holds per node the serial, EUI-64, the node's public key (`public_key`,
migration `0004`: the node's EDHOC credential, K1; registered by the
lab tool for Known nodes), hardware model and claim state; `psk_jrc`
stays for the cloud JRC as built until it goes (plan 3.4). `long_rd_id` in
`gateways`, `node_registry` and `node_mgmt_commands` (renamed from the
`_001` names in migration `0001_long_rd_id`, 2026-11-30).

The gateway gets the same Network ID and keys, with its own Long RD ID
(the sink's), in the retained `NetworkConfig` on `tb/<gw>/network`
(`doc/cloud/network-config.md`); the roster names a node's Long RD ID
`long_rd_id`.

## Open points

- The node side: the join client (5.2), with the pledge's search over
  every network that takes pledges (J1).
- Key change (rekeying) and a node's keys expiring: not designed.

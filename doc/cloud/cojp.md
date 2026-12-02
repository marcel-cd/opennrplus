# Join (cloud side)

Status: since plan 01, 3.4a (2026-12-01) the cloud joins no node itself.
The join server runs on the gateway host (`doc/gateway/join-server.md`;
rule J3 in `doc/architecture.md`): EDHOC with the node's key pair, then
CoJP over OSCORE (`doc/join/protocol.md`). Nothing of the join passes
through the cloud; its own JRC (OSCORE with a PSK per node, management
requests) went in 3.4a.

The cloud keeps the network's **policy and record**: the node registry,
the operator's approvals, the roster to the gateways, the gateways'
reports of their joins and their join logs (3.4b), the network's join
key and a block of Long RD IDs per gateway (3.4c,
`doc/cloud/network-config.md`), the decisions the gateways act on —
Known, approved, blocked (3.4d1) — and joining opened from the UI
(Remote, 3.4d2). Code: `cloud/backend/src/nodes/`,
`lab-registry/`.

## Node registry

`node_registry`, one row per node, keyed by its **EUI-64**. The serial
is optional: the lab tool registers a Known node with its serial and
public key (`doc/node/identity.md`), a node that joined Local without a
lab registration has none. Its `devices` row has the serial as `code`,
or the EUI-64 in hex.

| State | Meaning |
|---|---|
| unclaimed | registered (Known), not joined yet; or released |
| pending_admin | asked to join through a gateway (Remote, 3.4d); the operator approves (`admin_approved`) or rejects it |
| committed | joined: a gateway admitted it; in the roster |
| blocked | rejected by the operator, with a reason |

**Joining opened by the operator** (Remote, plan 3.4d2;
`nodes/joining.service.ts`): `POST /api/gateways/<id>/joining
{seconds}` (60..28800, or null until closed), `…/joining/close`, and
`POST /api/joining` / `/api/joining/close` for every gateway — a
`JoinCommand` on `tb/<gw>/join/cmd` (not retained), audited
(`joining_opened`, `joining_closed`, with the operator). The gateway's
status says whether joining is open and which window
(`gateways.joining_left_sec`, `joining_how`); the gateway page and
"Pending joins" have the buttons. An unknown node that asks meanwhile is
reported `pending` with its key: the row becomes `pending_admin` with
that key (a new one, or one released before); asked again with another
key, an approval no longer holds. A committed or blocked row stays.

The UI lists every row under "Registered nodes" (`GET
/api/registered-nodes`, with the key fingerprint), the `pending_admin`
and `blocked` ones under "Pending joins" with the key's fingerprint to
compare with the node's label (`GET /api/pending-claims`,
`POST /api/devices/<eui64>/approve | reject`). "Delete device" releases
the node: back to `unclaimed`, its Long RD ID retired, the roster
without it to every gateway; it keeps the network keys until they
change (K2, plan 5.5).

**The gateways' reports** (`tb/<gw>/gw/join`, `JoinNode` and
`JoinLogEntry`, `doc/gateway/join-server.md`; `nodes/join-report.service.ts`):
a node admitted or joined again becomes `committed` with the public key,
Long RD ID, how (`admitted_how`: local / remote / known), the gateway
(`admitted_by_gateway_id`) and when (`admitted_at`), and gets its
device; one removed at the gateway is released. A sync after the
gateway's connect fills in what the cloud missed but never undoes the
operator: a node released (its device released) or blocked here stays
so. A gateway's Long RD ID wins over a stale one in the registry. Each
log entry is kept once per gateway and `seq` in `join_log`, listed by
`GET /api/join-log` (the UI's "Join log").

The roster (`tb/<gw>/devices/roster`, retained, `DevicesRoster`,
`nodes/roster.service.ts`) lists the committed nodes — EUI-64, serial
(empty if none), hardware model, Long RD ID — so the gateway's radio
names a node by its EUI-64; and, with a `state`, the ones the gateways'
join servers need the cloud's decision on (plan 3.4d1):

| State | Rows | The gateway |
|---|---|---|
| joined | committed | names it; a node no longer listed was released: out of its registry |
| known | unclaimed with a public key and no `admitted_at` (registered by the lab tool, not joined since) | admits it whenever joining is open, if its key matches `key_fp` |
| approved | pending_admin, `admin_approved` | admits it, if its key matches `key_fp` |
| blocked | blocked | refuses it, takes it out of its registry |

`key_fp` is the key's fingerprint (the first 16 octets of SHA-256(x‖y)).
The gateway keeps 64 decided-on nodes; with more, the cloud sends the
approved, then the blocked, then the newest Known ones. The roster goes
out after every change — a join report, a release, a lab registration,
an approval, a block — and when the backend starts (a change made
straight in the database reaches the gateways). A node released once is no longer Known: to come
back it needs a decision (Local at the gateway, or the operator's
approval).

## Join Response

CBOR map with integer keys, the plaintext inside OSCORE, sent by the
gateway's join server. A key number keeps its meaning for good; the ones
the `_001` generation used for 802.15.4 parameters are reserved.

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
| 14 | cfg | map | ok | configuration by unicast (C1): `{1: report_interval_s}` — the network's (`network.report_interval_s`, default 60, in the NetworkConfig since plan 5.3), else the gateway's 300 |
| 15 | key_index | uint | ok, if not 0 | the Key Index of keys 2 / 3 (TS 103 636-4 6.4.3.1; plan 5.5); absent: 0 |

5, 6, 7, 9, 12: reserved (were fleet_id, serial, tenant_id, expires_at,
slotframe). An `ok` response is about 63 octets of CBOR — it reaches the
pledge in DECT NR+ segments (about 9 s for 80 octets to a mains pledge,
`doc/stack/mac.md`), so nothing rides in it that the node does not need.

The **Parameter Update** (plan 5.5, K2; RFC 9031 8.4.2 in this map):
after the join both sides keep the OSCORE context of the join; the join
server POSTs `/j` to the member over it — the roles turned, the join
server the client — with `{2: mac_integrity_key, 3: mac_cipher_key, 15:
key_index}`, the next pair; the member stores it, seals with it from then
on, and answers 2.04 without a payload. 62 octets as OSCORE request
(`firmware/join` tests), on the CoJP endpoint over the secured link.

The **Join Request** is `{15: hw_model}` (RFC 9031 8.4.1 allows `{}`).
With the response the node knows the network's keys and its own
address: it ends the join link and associates again, secured (J1).

## Where the values live

The `network` table (one row): `network_id` (random, neither its 24 MSB
nor its 8 LSB zero, TS 103 636-4 4.2.3.1), `mac_integrity_key`,
`mac_cipher_key`, the network's join key `join_key` (3.4c), the counter
`next_long_rd_id` (now only the gateways' own, 0x0001..0x00FF; the
nodes' come from each gateway's block, `gateways.long_rd_block`). The gateway gets the
Network ID and keys, with its own Long RD ID (the sink's), in the
retained `NetworkConfig` on `tb/<gw>/network`
(`doc/cloud/network-config.md`). Migration `0005_gateway_join_server`
dropped the JRC's columns (`psk_jrc`, the OSCORE counters) and table
(`node_mgmt_commands`) and keyed `node_registry` by EUI-64;
`0006_join_reports` added `join_log` and the `admitted_*` columns.

## Open points

- A node that missed a rekey joins again only while joining is open (J1):
  K2's "joins again without approval" needs a member's way back in.

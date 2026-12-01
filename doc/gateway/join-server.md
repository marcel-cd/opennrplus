# Join server on the gateway host

Status: built and bench-tested 2026-12-01 (plan 01, 2.5b): Local
admission, the node registry, the join log (the bench:
`doc/node/join.md`); its reports to the cloud (3.4b, below). Remote (the
operator's approval) and Known (registered beforehand) come with the
cloud as policy (3.4d). The protocol: `doc/join/protocol.md`.

The gateway host is the join server (`doc/architecture.md` J3): a
pledge that reaches this gateway's radio directly sends its CoJP
messages (`M` frames, CoJP endpoint) to the host, which answers with `P`
frames — no cloud on the way. Code: `host/main/modules/join_server/`,
on the join library (`firmware/join`, the PSA backend on ESP-IDF's
mbedTLS).

## What it holds

| What | Where | Note |
|---|---|---|
| The network's join key pair | the cloud's in the NetworkConfig (`join.net`, plan 3.4c), else its own in NVS `join/sk` | what pledges pin (K1). A gateway of a cloud uses the network's, so all its gateways show the same one; its own (made at the first start) only without a cloud (2.6). A new one from the cloud is taken at once; joins under way start over |
| The node registry | NVS `join/n000`… one record per node, an index in RAM | EUI-64, public key, Long RD ID, hardware model, how it came in (Local / Remote / Known); up to 128 nodes |
| The next Long RD ID | NVS `join/next` | in this gateway's block from the NetworkConfig (3.4c; GW-01: 0x0100..0x01FF), else 0x0100..0xEFFF; never one in use (registry, the cloud's roster, the sink's) |
| The join log | NVS `join/log` | the last 32 decisions (`doc/security.md` (l)) |

The Network ID and MAC keys it hands out are the network's (`!F`,
`modules/net_config`).

## Admission (J2)

After EDHOC proved the node's key:

- in the registry with this key: ok (a rejoin; Long RD ID as before;
  an open window stays open);
- in the registry with another key: refused ("another key"), logged —
  `join remove` first;
- unknown, joining open (Local window): admitted, the window closes —
  one node per window, and the radio stops announcing joining (the
  pledge keeps its join link);
- unknown otherwise: refused ("joining closed", `unknown_eui64`),
  logged.

An admitted node goes into the radio's fleet table at once (Long RD ID
→ EUI-64), so it is named by its EUI-64 when it comes back secured.

The protocol runs on its own task (10 KB stack, priority 3), never on
the SLIP receive task; a child the radio reports lost (`E` 0x02) ends
its session. The `join.*` timers (`doc/stack/mac.md`, Configuration)
come from the cloud's NetworkConfig like the MAC's, else the defaults.

## Dev shell

```
join                   the network's join key, the window, sessions, nodes,
                       stack and heap
join open [s]          joining open for one node (default join.window_s, 120 s)
join close
join nodes             EUI-64, Long RD ID, hardware model, how, key fingerprint
join remove <eui64>    out of the registry and the radio's fleet table (the
                       network keys change only with plan 5.5)
join log               the decisions, oldest first
```

**Joining announced (plan 4.9):** the radio's beacons carry the Joining
Information IE only while the window is open, and only then does it
take pledges; the host tells it by `!J` (`doc/gateway/host-link.md`)
when the window opens, closes or is used up, and again after the
radio's boot. The radio closes by itself at the window's end.

**The gateway's button** (Olimex BUT1, GPIO34,
`CONFIG_ONRP_GW_JOIN_BUTTON_GPIO`, -1 for none) opens the window like
`join open`: the interrupt queues the press, the join task opens the
window if the button is still held (presses within 300 ms are bounce).

## To the cloud (plan 3.4b)

With a broker the host reports what its join server decided, on
`tb/<gw>/gw/join` (`proto/cloud-uplink_001.proto`, `join_report.c`):

- **`JoinNode`** for each node admitted (with its public key, Long RD
  ID, hardware model and how), joined again, or removed (`join
  remove`), and for every node of the registry after each broker connect
  (`SYNC`);
- **`JoinLogEntry`** for each new log entry, with its `seq` (its number
  among all ever written), and the whole log after each connect.

The cloud keeps the node in its registry and makes its device, so the
node's data is no longer shed; the log goes into its `join_log` (once
per gateway and `seq`), the UI's "Join log". A sync never undoes the
operator: a node released or blocked in the cloud stays so there.
Offline nothing is sent; the next connect sends it all again.

Bench 2026-12-01 (3.4c): the host loads the cloud's join key (92c92a75…)
and its block 0x0100..0x01FF from the NetworkConfig; a Thingy that still
pinned the gateway's own old key refused the join at message_2 (39 ms,
"another network's join key") and kept its membership — the join server
sees no error, the node just stops; after `join forget` it joined (56 s),
pinned the cloud's key and got 0x0104 from the block.

Bench 2026-12-01: after the host's connect the Thingy (lab-registered,
admitted Local before) became committed in the cloud with the same key,
its Long RD ID and "Local", got its device, and the gateway's 17 log
entries arrived; its next status report was stored (it had been shed
before). `join remove` released it in the cloud at once; a new Local
join (`join open`, `join start`, 56 s) committed it again as 0x0103, the
log entries (removed, joining open, admitted) arriving as they
happened.

## Memory

Static RAM about 10 KB (four sessions 3 KB, the registry index 4 KB,
the log 0.5 KB, buffers), the task's 10 KB stack and a queue of three
messages (0.8 KB) on the heap; code 13 KB for the library, 6 KB for the
module. `join` prints the stack never used and the heap's free and
lowest values.

Measured 2026-12-01 on the ESP32-PoE-ISO (mbedTLS P-256, 240 MHz):
655 ms from message_1 to message_2, 239 ms for message_3, the admission
and the Join Response; the task used 3.9 KB of its 10 KB stack; heap
151 KB free, 139 KB the lowest since boot.

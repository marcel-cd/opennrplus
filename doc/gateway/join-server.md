# Join server on the gateway host

Status: built and bench-tested 2026-12-01 (plan 01, 2.5b): Local
admission, the node registry, the join log (the bench:
`doc/node/join.md`). Remote (the operator's
approval) and Known (registered beforehand) come with the cloud as
policy (3.4). The protocol: `doc/join/protocol.md`.

The gateway host is the join server (`doc/architecture.md` J3): a
pledge that reaches this gateway's radio directly sends its CoJP
messages (`M` frames, CoJP endpoint) to the host, which answers with `P`
frames — no cloud on the way. Code: `host/main/modules/join_server/`,
on the join library (`firmware/join`, the PSA backend on ESP-IDF's
mbedTLS).

## What it holds

| What | Where | Note |
|---|---|---|
| The network's join key pair | NVS `join/sk` | made at the first start; what pledges pin (K1). A gateway of a cloud gets the network's from the cloud later (3.4), so all its gateways show the same one |
| The node registry | NVS `join/n000`… one record per node, an index in RAM | EUI-64, public key, Long RD ID, hardware model, how it came in (Local / Remote / Known); up to 128 nodes |
| The next Long RD ID | NVS `join/next` | from 0x0100 up to 0xEFFF, never one in use (registry, the cloud's roster, the sink's) — until the cloud gives each gateway a block (3.4) |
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

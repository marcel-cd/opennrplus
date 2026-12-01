# Node join client

Status: built and bench-tested 2026-12-01 (plan 01, 5.2b; Thingy:91 X
and the gateway, results below). The
protocol: `doc/join/protocol.md`; the join server: `doc/gateway/join-server.md`.

A node without a network joins one (`doc/architecture.md` J1, J2, K1):

1. **Join intent:** the button (`sw0`) or `join start`. The MAC
   restarts as a pledge with the temporary Long RD ID (join link, no MAC
   security, the CoJP endpoint only).
2. **Associated:** the pledge runs EDHOC with the node's key pair and
   the CoJP Join Request over OSCORE; answers and timers on the join
   thread (8 KB stack, `CONFIG_ONRP_NODE_JOIN_STACK_SIZE`), never in the
   PHY event thread or the MAC's work queue.
3. **Joined:** the MAC keys go to `mac/keys` (as `mac keys` stores
   them), the Network ID, Long RD ID and the network's join key to
   `join/net`; the PT starts again, secured, with its Long RD ID and as
   the device class it is.
4. **Refused, or no answer** after `join.attempts` EDHOC runs of
   `join.reply_s` each: the MAC goes back to what it ran before (a
   member's PT, bench keys, or off). Press the button again.

**Trust on first use (K1):** the first join pins the network's join
key; later joins accept only that key (`-EACCES`: another network's).
`join forget` drops it with the rest.

**Network ID:** a node searches on its build's Network ID
(`CONFIG_ONRP_NODE_NETWORK_ID`) until it joined; then on the joined
network's, from boot. The search over every network that announces
joining comes with plan 4.9 (J1).

## Shell

```
join           the network joined (ID, Long RD ID, pinned key) and a running join's state
join start     a join now, as the button
join stop      end the running join
join forget    leave the network: MAC keys, IDs, pinned key
```

## Bench test 2.5 / 5.2 (Local, without the cloud)

1. Flash the gateway host (`make host-flash`) and the Thingy (`make
   flash BOARD=thingy`). Host log: `join_key: created: the network's
   join key …`, `join server up`.
2. Host shell: `join open`. Thingy: the button (or `join start`).
3. Thingy log: `join: a pledge now`, message sizes (63 / 140 / 156 /
   81 octets), the time per step, `joined network 0x00dece01 as Long
   RD ID 0x0100; the network's key … pinned`, then the PT associates
   secured. Host: `admitted (Local), Long RD ID 0x0100`; `join nodes`,
   `join log`.
4. Reset the Thingy: `member of network …`, it associates with its
   Long RD ID and the stored keys.
5. Without `join open`: `join start` on a node the host does not know
   is refused ("joining closed"); on a known one it is ok (a rejoin).

**Result 2026-12-01** (Thingy:91 X, gateway DK + Olimex, the cloud
running but not used by the join):

| Step | Time |
|---|---|
| search and sync as a pledge (11 channels) | 22 s |
| message_1 up (63 octets, 2 segments) | 1 s |
| message_2 down (140 octets) | 15 s |
| message_3 + Join Request up (156 octets, 5 segments) | 5 s |
| Join Response down (81 octets) | 10 s |
| association to joined | 30 s |
| search and secured association again | 23 s |

Crypto on the Thingy (nrf_oberon, 64 MHz): 106 ms from message_2 to
message_3, 1 ms for the Join Response; the join thread used 2.9 KB of
its 8 KB stack. Admitted as Long RD ID 0x0100 with the network's key
pinned, back as a secured battery child 0x00000100; after a reset
`member of network …` and secured again with the stored keys; a rejoin
with joining closed admitted with the same Long RD ID; after `join
remove` on the host refused ("joining closed", `unknown_eui64`) and back
on its old membership; admitted again in a new window as 0x0101 (IDs
are not reused).

## Open points

- The node stops its MAC as soon as the Join Response is complete, so
  the radio logs that response as lost (its last HARQ ACK never came);
  harmless, a short wait would tidy it.
- The pledge search over every network (5.2c, with 4.9).

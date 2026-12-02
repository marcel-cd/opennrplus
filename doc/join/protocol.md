# Join protocol

Status: built and tested on the PC 2026-12-01 (plan 01, 2.5a / 5.2a):
`firmware/join` `jrc.h` (the join server's side) and `pledge.h` (the
node's), 37 tests with `make -C firmware/join test`; on the air the same
day between a Thingy:91 X and the gateway (`doc/node/join.md`: 30 s from
association to joined).

How a pledge gets the network's keys (`doc/architecture.md` J1, J2, K1):
EDHOC with the node's own key pair, then the CoJP Join Request and Join
Response (RFC 9031) over the OSCORE context EDHOC made. Library parts:
`doc/join/library.md`; the Join Response's fields: `doc/cloud/cojp.md`.

## On the air

Every message is one CoAP message (RFC 7252, without UDP) in one CVG
SDU on the CoJP endpoint 0x1C6F, over the pledge's join link
(`doc/stack/mac.md`, "Join path"); the radio and the gateway host carry
it to the join server on the host.

```
pledge (Initiator, CoAP client)                      join server (Responder)
POST /.well-known/edhoc   true, message_1   ──────►   message_2 (its key by value)
                    2.04  message_2         ◄──────
POST, EDHOC option, OSCORE                  ──────►   message_3 checked,
     message_3 ‖ {POST /j  Join Request}              the node's key proven: admit()
                    2.04, OSCORE {Join Response} ◄──
POST /j, OSCORE (while "pending")           ──────►   admit() again
```

- **EDHOC** (RFC 9528): method 3, cipher suite 2, as in
  `doc/join/library.md`. message_1 goes to the EDHOC resource with CBOR
  `true` in front (RFC 9528 A.2.1). Both sides send their credential **by
  value** — the node's on every join, so a join server that has not seen
  it (another gateway, a lost registry) can still admit it; the join
  server's, so a pledge on its first join can pin it. The node's
  credential is a CCS with its EUI-64 as kid (`doc/node/identity.md`).
- **message_3 rides with the first Join Request** (RFC 9668, EDHOC +
  OSCORE request): the EDHOC option, message_3 in front of the OSCORE
  payload. One round trip less, about 10 s on this link.
- **OSCORE** (RFC 8613): each side's Sender ID is the other's connection
  identifier (RFC 9528 A.1). A pledge's C_I is one octet 0x00..0x17, the
  join server's C_R one octet 0x20..0x37: always different, as A.1
  requires.
- **CoAP:** NON requests (CON is answered piggybacked), a new 2-octet
  token per request; the answer is 2.04 Changed with the request's token.
  No Content-Format option.
- **Join Request:** `{15: hw_model}` (the hardware model, for the
  registry and the operator's view of a pending node); RFC 9031 8.4.1
  allows the map to be empty.

## Sizes (measured in the tests)

| Message | Octets | PDUs at MCS2, 2 subslots |
|---|---|---|
| message_1 | 63 | 3 up |
| message_2 | 140 | 8 down |
| message_3 + Join Request | 156 | 6 up |
| Join Response (ok) | 81 | 5 down |
| Join Request again (pending) | 27 | 1 up |

About 30 s of radio time for a mains pledge (13 PDUs down at about two
occurrences each, 9 up), plus four P-256 multiplications on each side —
measured 2026-12-01: 31 s on the air, 0.1 s of crypto on the node, 0.9 s
on the gateway host.
Sending the y coordinate compressed in the two credentials would save 64
octets (open point).

## Timers and retries

All in the runtime configuration (C2, the `join.*` keys of
`doc/stack/mac.md`, "Configuration", set by the cloud's NetworkConfig
like the MAC's); the defaults:

| Who | What | Default |
|---|---|---|
| pledge | no answer for `join.reply_s`: EDHOC starts over (new ephemeral key, new identifiers) | 60 s |
| pledge | EDHOC runs before it gives up on this network (`join.attempts`) | 3 |
| pledge | no network that announces joining took it within `join.search_s` of the start: the join ends (node) | 180 s |
| pledge | while "pending": the Join Request again after the answer's `retry_after_s` | 30 s |
| join server | a session unused for `join.session_s` is free again | 180 s |
| join server | `retry_after_s` in a pending answer (`join.retry_after_s`) | 30 s |
| join server | the Local window, one node (`join.window_s`, J2) | 120 s |

Nothing is resent unchanged: the DLC sends a PDU again for up to 60 s
(`doc/stack/dlc.md`), the CVG drops duplicates, and anything lost beyond
that costs a new EDHOC run. A lost Join Response therefore means a new
EDHOC and a second admission of the same node and key — the admission
answers it the same way.

## The join server

`onrp_jrc_rx(peer, message)` → the answer to send to `peer` (the radio's
name for the pledge). Up to 4 sessions at a time (`ONRP_JRC_SESSIONS`,
about 1 KB each); a fifth pledge gets no answer until one ends (event
"busy"). A session ends with an ok or refused answer, when the radio
releases the pledge (`onrp_jrc_drop()`), or after `join.session_s`;
while "pending" it keeps the OSCORE context for the next Join Request.

**Admission** is the caller's (`admit()`), after EDHOC, with the node's
EUI-64 and its proven public key (J2): ok with the Join Response's
fields, pending, blocked or unknown_eui64 with a reason. **Events** for
the log (`doc/security.md` (l)): EDHOC failed, busy, a message without a
session or garbled. Not answered: anything that is not one of the three
requests, a replayed Join Request (OSCORE replay window), a message_3
for a session that finished EDHOC.

## After the join: the Parameter Update

Both sides keep the OSCORE context of the join (plan 5.5, K2): the join
server's `joined()` callback hands it over after the "ok", the pledge's
`onrp_pledge_oscore()` until its wipe. With it the join server sends a
member the next MAC key pair (`onrp_member_update_request()`, POST `/j`
`{2, 3, 15}`, `doc/cloud/cojp.md`); the member opens it
(`onrp_member_update_serve()`), and its 2.04 goes back
(`onrp_member_update_answer()`). The callers store the context after
every call that changed it — the sender's sequence number, the
receiver's replay window — or a context that went back after a reset
would repeat a nonce or take a replay (RFC 8613 B.1). A replayed update
is refused.

## The pledge

`onrp_pledge_start()` → message_1; `onrp_pledge_rx()` with each answer,
`onrp_pledge_tick()` at `onrp_pledge_due()`. It ends **joined** (the
Join Response and the join server's key to pin), **refused** (blocked,
unknown_eui64), or **failed**: no answer after the attempts
(`-ETIMEDOUT`), or a join server whose key is not the pinned one
(`-EACCES`: another network, K1). Answers with another token or that do
not open under OSCORE are ignored.

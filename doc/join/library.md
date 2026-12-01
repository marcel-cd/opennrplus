# Join security library (`firmware/join/`)

Status: built and unit-tested 2026-12-01 (plan 01, 5.1 rework, then
2.5 / 5.2): 37 tests on native_sim, against RFC 9529 trace 2 and RFC
8613 Appendix C, and the join end to end. Not yet in a firmware: the
gateway's join server (2.5) and the node's join client (5.2) come next.
The protocol on the air: `doc/join/protocol.md`.

The code a node and its join server share (`doc/architecture.md` K1):
EDHOC to agree on keys without a pre-shared secret, OSCORE to protect
the CoJP Join Request and Response with them. Plain C, used by the
node (Zephyr, TF-M) and the gateway host (ESP-IDF); own implementation
because the library in NCS (uOSCORE / uEDHOC) cannot take a credential
it has not seen before and blocks for a whole exchange (decided
2026-12-01).

## What is in it

| Part | Files | Scope |
|---|---|---|
| Crypto port | `include/onrp/join/crypto.h`, `src/crypto/` | SHA-256, HMAC / HKDF, P-256 key pairs and ECDH, AES-CCM-16-64-128, random — two backends: PSA (`crypto_psa.c`: the gateway host on ESP-IDF 6.0's mbedTLS 4, the PC tests on native_sim) and nrf_oberon (`crypto_oberon.c`: the node), see "Crypto backends". `hkdf.c` and `p256.c` (y from x: EDHOC sends only the x of an ephemeral key, both backends take full points) are shared |
| CBOR | `cbor.h`, `src/cbor/` | integers, byte / text strings, array and map heads, the raw span of an item; definite lengths, shortest form |
| EDHOC | `edhoc.h`, `src/edhoc/` | method 3 (static DH both sides), cipher suite 2 (P-256, AES-CCM-16-64-128, SHA-256, MAC 8). Credentials: CCS with a P-256 COSE_Key, by value (`kccs`, label 14) or by `kid` (compact in the PLAINTEXT). No message_4, no EAD sent; non-critical EAD received is skipped |
| CoAP | `coap.h`, `src/coap/` | one message as a struct: header, token, up to 6 options, payload |
| OSCORE | `oscore.h`, `src/oscore/` | one context per peer, no ID Context; client requests with a Partial IV, server responses without (the request's nonce); class U options Uri-Host, Uri-Port, Proxy-Uri, Proxy-Scheme, every other option encrypted; replay window of 32 |
| CoJP | `cojp.h`, `src/cojp/` | Join Request / Join Response codec (`doc/cloud/cojp.md`); the EDHOC and join resources; the EDHOC + OSCORE request (RFC 9668) built and split |
| Join server | `jrc.h`, `src/jrc/` | the protocol of `doc/join/protocol.md` for up to 4 pledges at a time; admission and log through callbacks |
| Pledge | `pledge.h`, `src/pledge/` | the node's side: states, timers, trust on first use |

## EDHOC, message driven

Nothing blocks and nothing is sent by the library; the caller carries
the messages (the join link, the host link, MQTT):

```
node (Initiator)                         join server (Responder)
onrp_edhoc_msg1()          message_1 ─►  onrp_edhoc_msg2(message_1)
onrp_edhoc_msg3(message_2) ◄─ message_2
                           message_3 ─►  onrp_edhoc_finish(message_3)
onrp_edhoc_oscore()                      onrp_edhoc_oscore()
```

Each side's OSCORE Sender ID is the other side's connection identifier
(RFC 9528 A.1). The join server holds one context per running join
(`struct onrp_edhoc`, about 600 octets), no task per join.

**Trust on first use.** The callback `peer_cred` sees how the peer
named its credential: by `kid` (look it up: a known node, a rejoin) or
by value (a first join: accept it or not, by the admission rules J2).
It runs before the peer has proven its key; the application pins the
credential only after the exchange succeeded (`onrp_edhoc_peer_cred()`).

**Key fingerprint.** `onrp_edhoc_fingerprint()`: the first 16 octets of
SHA-256(x ‖ y) of a public key — what node, join server and operator UI
show to compare a key (never used as a key).

**Message sizes** (P-256, one-octet identifiers): message_1 37 octets;
message_2 45 by kid, about 150 with the credential by value; message_3
19 by kid, about 125 by value.

## Crypto backends (decided 2026-12-01)

`CONFIG_ONRP_JOIN_CRYPTO_OBERON` on TF-M builds (the node), else
`CONFIG_ONRP_JOIN_CRYPTO_PSA`. Why the node does not go through PSA /
TF-M (checked 2026-12-01 with Thingy:91 X and DK builds):

- TF-M's minimal profile, which the node uses, serves random numbers
  and hashing only; its key, MAC, AEAD and key agreement modules are
  hidden in that profile. The library would build and every key
  operation would fail at runtime.
- A fuller profile does not fit: on the Thingy:91 X, Nordic's factory
  layout fixes TF-M at 32,256 octets of flash and 32 KB of RAM, and the
  minimal TF-M with SHA-256 alone fills 97.5 % of the flash. The
  "small" profile (DK build) takes 95 KB of flash and reserves 88 KB of
  RAM — 56 KB of RAM less for the application.
- The CryptoCell-310 would not help: it is reachable from the secure
  side only, and in these builds NCS computes P-256, AES-CCM, HMAC and
  SHA-256 with Oberon in software inside TF-M too; the CryptoCell makes
  the random numbers.

So the node computes in the application with nrf_oberon, as the MAC's
AES does (2026-11-28), and takes its random numbers from TF-M
(`psa_generate_random()`, the CryptoCell's DRBG). Cost on the nRF9151:
about 8.3 KB for the library and 7.7 KB for the Oberon code it pulls
in. Time: four P-256 multiplications per join (tens of ms each, to be
measured), next to about 30 s of radio exchange — in the join thread,
never in the PHY event thread or the MAC's work queue. The private key
sits in the application's flash like the MAC keys; a product locks the
debug port (`doc/security.md`). Keys inside TF-M (a custom layout with
a larger TF-M) stay possible later.

## Tests

`make -C firmware/join test` (plain-C check, then twister on
native_sim, PSA backend); `make -C firmware/join test-dk` builds the same
suites for the nRF9151 DK with the Oberon backend (run them on a board
with twister `--device-testing`):

| Suite | Checks |
|---|---|
| `onrp.join.crypto` | trace 2: y from x, public key from private key, G_XY / G_RX / G_IY both ways, PRK_2e, SALT_3e2m, AES-CCM (CIPHERTEXT_3), a tag that fails; a fresh key pair |
| `onrp.join.edhoc` | trace 2: Responder and Initiator byte for byte (message_1 .. message_3, PRK_out, OSCORE secret, salt, sender IDs); CCS build / parse; unknown kid refused; a first join by value both ways; refused credential; tampered MAC_2 and message_3; another cipher suite |
| `onrp.join.oscore` | Appendix C.1 keys and IV; C.4 request and C.7 response byte for byte, opened by the other side; a replay and a tampered request refused |
| `onrp.join.flow` | the codec (an ok Join Response of 63 octets, decode rules, RFC 9668 build / split); a pledge and a join server in memory: first join with trust on first use both ways, rejoin with the pinned key, another network's key, pending then ok, refused, two pledges; a lost message_2 and Join Response, no answer, all sessions busy, stray and garbled messages, a tampered message_3, a replayed Join Request, another token |

`tests/common/rfc9529_trace2.h` is generated from the RFC text.

## Open

- The private key comes in as raw octets and is kept in flash (above).
- The Oberon backend's test suites have only been built for the DK; the
  backend itself runs on the Thingy:91 X in the join since 2026-12-01
  (106 ms from message_2 to message_3, `doc/node/join.md`).
- EDHOC error messages (ERR_CODE 1 / 2) to the peer: the join protocol
  decides when to send one.
- The OSCORE Sender Sequence Number is not stored: fine for a context
  that lives for one join; a long-lived context (configuration C1,
  rekey K2) needs it kept across a reset (RFC 8613 7.5).
- Code size on the nRF9151 and the ESP32: measured when the firmwares
  use it.

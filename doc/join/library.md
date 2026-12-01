# Join security library (`firmware/join/`)

Status: built and unit-tested 2026-12-01 (plan 01, 5.1 rework): 17
tests on native_sim, against RFC 9529 trace 2 and RFC 8613 Appendix C.
Not yet in a firmware: the node's join client (5.2) and the gateway's
join server (2.5) come next.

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
| Crypto port | `include/onrp/join/crypto.h`, `src/crypto/` | SHA-256, HMAC / HKDF, P-256 key pairs and ECDH, AES-CCM-16-64-128, random — on the PSA crypto API (TF-M on the node, mbedTLS 4 on ESP-IDF 6.0, mbedTLS on native_sim). `p256.c`: y from x, because EDHOC sends only the x of an ephemeral key and PSA takes full points |
| CBOR | `cbor.h`, `src/cbor/` | integers, byte / text strings, array and map heads, the raw span of an item; definite lengths, shortest form |
| EDHOC | `edhoc.h`, `src/edhoc/` | method 3 (static DH both sides), cipher suite 2 (P-256, AES-CCM-16-64-128, SHA-256, MAC 8). Credentials: CCS with a P-256 COSE_Key, by value (`kccs`, label 14) or by `kid` (compact in the PLAINTEXT). No message_4, no EAD sent; non-critical EAD received is skipped |
| CoAP | `coap.h`, `src/coap/` | one message as a struct: header, token, up to 6 options, payload |
| OSCORE | `oscore.h`, `src/oscore/` | one context per peer, no ID Context; client requests with a Partial IV, server responses without (the request's nonce); class U options Uri-Host, Uri-Port, Proxy-Uri, Proxy-Scheme, every other option encrypted; replay window of 32 |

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

**Message sizes** (P-256, one-octet identifiers): message_1 37 octets;
message_2 45 by kid, about 150 with the credential by value; message_3
19 by kid, about 125 by value.

## Tests

`make -C firmware/join test` (plain-C check, then twister on
native_sim):

| Suite | Checks |
|---|---|
| `onrp.join.crypto` | trace 2: y from x, public key from private key, G_XY / G_RX / G_IY both ways, PRK_2e, SALT_3e2m, AES-CCM (CIPHERTEXT_3), a tag that fails; a fresh key pair |
| `onrp.join.edhoc` | trace 2: Responder and Initiator byte for byte (message_1 .. message_3, PRK_out, OSCORE secret, salt, sender IDs); CCS build / parse; unknown kid refused; a first join by value both ways; refused credential; tampered MAC_2 and message_3; another cipher suite |
| `onrp.join.oscore` | Appendix C.1 keys and IV; C.4 request and C.7 response byte for byte, opened by the other side; a replay and a tampered request refused |

`tests/common/rfc9529_trace2.h` is generated from the RFC text.

## Open

- The private key comes in as raw octets; protected storage (TF-M
  internal trusted storage) on the node with the identity rework.
- EDHOC error messages (ERR_CODE 1 / 2) to the peer: the join protocol
  decides when to send one.
- The OSCORE Sender Sequence Number is not stored: fine for a context
  that lives for one join; a long-lived context (configuration C1,
  rekey K2) needs it kept across a reset (RFC 8613 7.5).
- Code size on the nRF9151 and the ESP32: measured when the firmwares
  use it.

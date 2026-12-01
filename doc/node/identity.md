# Node identity and lab registration

Status: plan 01, task 5.1. Built 2026-12-01 with a pre-shared key,
reworked the same day for `doc/architecture.md` K1: a key pair the node
makes itself, no secret in the lab; bench-tested 2026-12-01 on the
Thingy:91 X (steps below). The join client that uses it is task 5.2.

## What a node holds

| Field | Size | Meaning |
|---|---|---|
| EUI-64 | 8 octets | The node's name: to the join server, in `node_registry` and in the node topics |
| Key pair | P-256 | Made at the first start. The private key never leaves the node; the public key (x ‖ y, 64 octets) is its credential for the join (EDHOC, K1) and is no secret |
| Serial | `DNR-` + 1..12 of `[A-Z0-9]` | Optional, as printed on the device; the lab tool sets it for Known nodes, a node without one gets its serial from the cloud at the join |

The hardware model (64 Thingy:91 X, 65 nRF9151 DK,
`cloud/packages/shared/src/entities/hw-models.ts`) comes from the
firmware build. **No Network ID:** a pledge looks for any network that
announces joining (J1); the Join Response names the network.

**The EUI-64** is the chip's: the nRF9151's 64-bit device ID with the
first octet's low nibble set to `2` — locally administered, unicast, in
the AAI quadrant of IEEE 802c. No IEEE address block is needed.

**The key fingerprint**, shown wherever a key is compared (the node's
`id`, the lab tool, the operator UI), is the first 16 octets of
SHA-256(x ‖ y) (`onrp_edhoc_fingerprint()`), written as 32 hex digits,
in the UI in groups of four.

**The credential** the node presents in EDHOC is a CCS (RFC 9528 3.5.2)
with the EUI-64 as subject and as kid, and the public key as COSE_Key
(`identity_cred()`).

**The temporary Long RD ID** (TS 103 636-4 4.2.3.2: the value is the
application's choice), until the join server gives one: a CRC-32 of the
EUI-64, moved to 0x00010000 or above (the join server hands out
0x0001–0xEFFF) and off 0xFFFFFFFE / 0xFFFFFFFF.

## Storage

Zephyr settings on NVS, tree `id` (`id/rec`: version 2, EUI-64, private
key, serial), in the `settings_storage` partition of the MAC keys —
Thingy:91 X external flash, nRF9151 DK internal flash — apart from them:
`mac keys clear` leaves the identity. A record of version 1 (the PSK of
the first 5.1) is migrated at boot: EUI-64 and serial kept, the PSK
dropped, a key pair made.

The key pair is made with the join library's crypto (`firmware/join`,
nrf_oberon in the application, random numbers from TF-M). Plain flash,
like the MAC keys: a product locks the debug port (`doc/security.md`).
On the Thingy it survives `make flash`; on the DK a full flash erases
it (a new identity at the next start). Code:
`firmware/node/app/src/modules/identity/`,
`CONFIG_ONRP_NODE_IDENTITY_STORE` (off in the measurement builds: they
have the chip's EUI-64 only).

## Shell

```
id                     identity EUI-64 <eui64> key <fingerprint> serial <serial|-> hw <n>
                       then the temporary Long RD ID
id pub                 identity public <x || y, 128 hex digits>
id serial <DNR-...>    set the serial, once
id renew <eui64>       a new key pair, the serial cleared: a new device to the
                       network (the EUI-64 as a check)
```

The private key is never printed. The lab tool parses these lines: keep
their form.

## Lab tool (Known nodes)

`firmware/node/tools/lab/onrp_provision.py` (Python 3, `pyserial`).
Optional: only for nodes that should join without the operator's
approval (Known, J2). No secret passes through it.

```
firmware/node/tools/lab/onrp_provision.py [--port PORT] [--serial DNR-…]
        [--cloud http://localhost:3000] [--env cloud/.env]
```

1. Reads `id` and `id pub` over the node's shell (default port: the
   Thingy:91 X's first USB serial interface) and checks the public key
   against the fingerprint the node shows.
2. Sets the serial if the node has none (default `DNR-` and the EUI-64's
   last 8 hex digits).
3. Registers serial, EUI-64, public key and hardware model at
   `POST /api/admin/registry/nodes` (bearer `PLATFORM_ADMIN_TOKEN` from
   the environment or `cloud/.env`); the cloud checks the key is a point
   on P-256.

Run again it says "already provisioned". A registry row for the same
EUI-64 with another key (or none, from the PSK version) is removed with
`factory-cli node-delete --serial …` first.

The node then shows in the operator UI under "Registered nodes" with its
key fingerprint, `unclaimed` until it joins.

## Bench test 5.1

1. Flash the node firmware on the Thingy (`make flash BOARD=thingy`).
   Boot log: `<inf> identity: created: EUI-64 …, key …, serial -` — or,
   with the record of the first 5.1, `PSK dropped, key pair created: …`.
2. After a reset: `<inf> identity: loaded: EUI-64 …, key …` with the same
   fingerprint.
3. `onrp_provision.py`: `provisioned DNR-…: … key …, registry unclaimed`;
   the UI shows the same fingerprint.
4. The tool again: `already provisioned`.
5. `id renew <eui64>`: a new fingerprint; the tool then reports a
   registry row with another key.

## Open points

- The private key in protected storage and a locked debug port: product
  (`doc/security.md`).
- Stickers with a QR code (EUI-64 and fingerprint) for Known nodes whose
  lab cannot reach the user's cloud: later.
- A factory reset that wipes the MAC keys and keeps or renews the
  identity, by choice.

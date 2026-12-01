# Node identity and lab provisioning

Status: built and bench-tested 2026-12-01 (plan 01, task 5.1). The join
client that uses the identity is task 5.2.

**Changing (decided 2026-12-01, `doc/architecture.md` K1):** the PSK
goes. The node generates a static key pair at first boot, the join runs
EDHOC, and the lab tool only registers the public key of Known nodes
(plan 5.1 rework). The rest of this page describes the PSK version as
built.

A node joins a network with CoJP (`doc/cloud/cojp.md`). For that it
needs a name the join server knows and a key it shares with it alone.
Both are written once in the lab; the network's keys and the node's
Long RD ID come later, in the Join Response.

## What a node holds

| Field | Size | Meaning |
|---|---|---|
| EUI-64 | 8 octets | The node's name: OSCORE ID Context, its low 7 octets the OSCORE kid, the cloud's key in `node_registry` and in the node topics |
| PSK_JRC | 32 octets | The OSCORE Master Secret, shared with the join server only |
| serial | `DNR-` + 1..12 of `[A-Z0-9]` | As printed on the device; the cloud's device code |

The hardware model (64 Thingy:91 X, 65 nRF9151 DK,
`cloud/packages/shared/src/entities/hw-models.ts`) comes from the
firmware build, not from the record.

**No Network ID** (decided 2026-12-01, rule J1): a pledge looks for any
network that takes pledges and tries them in turn; the Join Response
names the network (key 4), and from then on the node stays on it. That
search is part of 5.2; until then the node runs on the compiled
`CONFIG_ONRP_NODE_NETWORK_ID`.

### The EUI-64

By default the chip's: the nRF9151's 64-bit device ID (`hwinfo`) with
the first octet's low nibble set to `2` — locally administered, unicast,
in the AAI quadrant of IEEE 802c. No IEEE address block is needed, and
the value is fixed per chip. The lab tool can write another one.

### The temporary Long RD ID

Until the join server assigns one, the node needs a Long RD ID for the
MAC (TS 103 636-4 4.2.3.2 leaves the value to the application): a
CRC-32 of the EUI-64, moved to 0x00010000 or above and off 0xFFFFFFFE /
0xFFFFFFFF. The join server hands out 0x0001–0xEFFF, so a temporary ID
never names a joined node. The gateway names a pledge by its pseudo
EUI-64 built from it (`doc/gateway/host-link.md`).

## Storage

Zephyr settings on NVS, tree `id` (`id/rec`: version, EUI-64, PSK_JRC,
serial), in the same `settings_storage` partition as the MAC keys —
Thingy:91 X external flash, nRF9151 DK internal flash — but apart from
them: `mac keys clear` leaves the identity, and a factory reset must too.

On the Thingy:91 X it survives `make flash` (that erases the internal
flash only). On the DK a full flash erases it; run the lab tool again.

Plain flash, readable over the debug port, like the MAC keys. A product
locks the debug port and moves the PSK to protected storage (open
points). Code: `firmware/node/app/src/modules/identity/`,
`CONFIG_ONRP_NODE_IDENTITY_STORE` (off in the measurement builds).

## Shell

```
id                              identity EUI-64 <eui64> serial <serial> hw <n> psk-check <kcv>/<kcv>
                                or: identity none chip-EUI-64 <eui64> hw <n>
                                then the temporary Long RD ID
id set <eui64> <serial> <psk>   write it, once (16 and 64 hex digits); the lab tool
                                types it with the shell echo off
id erase <eui64>                delete it; the stored EUI-64 as a check
```

The PSK is never printed. Its check value is the key check value
(AES-128(k, 0^128), 3 octets, as for the MAC keys) of each 16-octet
half. The lab tool parses these lines: keep their form.

## Lab tool

`firmware/node/tools/lab/onrp_provision.py` (Python 3, `pyserial`,
`cryptography`). The node runs the node firmware; the cloud runs.

```
firmware/node/tools/lab/onrp_provision.py [--port PORT] [--serial DNR-…]
        [--cloud http://localhost:3000] [--env cloud/.env] [--force]
```

1. Reads `id` over the node's shell (default port: the Thingy:91 X's
   first USB serial interface).
2. Generates the PSK_JRC (32 random octets) and types `id set` with the
   shell echo off; compares the check value the node prints with its own.
3. Registers serial, EUI-64, PSK and hardware model at
   `POST /api/admin/registry/nodes` (bearer `PLATFORM_ADMIN_TOKEN` from
   the environment or `cloud/.env`). If the cloud refuses, it erases the
   identity on the node again: a node never keeps a PSK the cloud does
   not know.

The serial defaults to `DNR-` and the EUI-64's last 8 hex digits. The
PSK is never printed and never written to a file. Run it again and it
says "already provisioned". A node with an identity the cloud does not
know needs `--force` (erases and provisions again); a registry row
without its node is removed with `factory-cli node-delete --serial …`.

Afterwards the node is `unclaimed` in the registry, listed in the
operator UI under "Registered nodes". Its first Join Request opens the
claim and puts it under "Pending joins" (`doc/cloud/cojp.md`, claim
states).

## Bench test 5.1

1. Flash the node firmware on the Thingy (`make flash BOARD=thingy`).
   Boot log: `no identity yet (lab tool, 'id set'): chip EUI-64 …`.
2. `onrp_provision.py`: `provisioned DNR-…: EUI-64 …, hardware model
   64, PSK check …, registry unclaimed`.
3. `id` on the node shows the same EUI-64, serial and check value;
   after a reset the boot log reads `<inf> identity: EUI-64 …, serial …`.
4. The registry lists it: in the operator UI under "Registered nodes"
   (`GET /api/registered-nodes`), `factory-cli node-list` or
   `GET /api/admin/registry/nodes` — never with the PSK.
5. The tool again: `already provisioned`.

## Open points

- Protected storage for the PSK (TF-M internal trusted storage or the
  KMU) and a locked debug port: product.
- The factory key pair for EDHOC (the registry's factory key is
  optional until then).
- A factory reset that keeps `id/`.

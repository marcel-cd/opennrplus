# Host ↔ radio link

The UART link between the gateway host (ESP32, `firmware/gateway/host`)
and the gateway radio (nRF9151, `firmware/gateway/radio`): SLIP
frames with a CRC-16, each starting with a one-byte frame type. This
document lists every frame type. Link version: **1**.

## Layer 1 — UART

1 Mbaud, 8N1, **RTS/CTS hardware flow control**. Pins:
`hardware/gateway/README.md`.

## Layer 2 — SLIP + CRC

RFC 1055 SLIP, plus a **CRC-16** at the end of every
frame. The CRC is CRC-16/CCITT-FALSE (poly 0x1021, init 0xFFFF, no
reflection, xorout 0). It covers the unescaped frame and is appended
little-endian before escaping. A frame with a wrong CRC is dropped and
counted (`crc_errors` in the heartbeat). Frames before the first good
one after boot or after a radio reset are dropped without counting:
the line carries noise while the radio is in reset.

## Layer 3 — frames

The first byte is `!` (control reply / config push), `?`
(control query), or the tag of an application frame. Multi-byte
integers are little-endian.

### Control frames

| Direction | Frame | Payload | Meaning |
|---|---|---|---|
| host → radio | `?M` | — | Identity query |
| radio → host | `!M<hex>` | 16 ASCII hex chars | The radio's 64-bit device ID (nRF FICR DEVICEID) |
| host → radio | `?V` | — | Version query |
| radio → host | `!V` | `link_version(1)` `fw_len(1)` `fw[fw_len]` `mfw_len(1)` `mfw[mfw_len]` | Link version, radio firmware version, modem firmware version. Also sent unsolicited at radio boot |
| radio → host | `!H` | `uptime_s(4)` `rx_frames(4)` `tx_frames(4)` `crc_errors(2)` `children(2)` `state(1)` | Heartbeat every 2 s. `children`: associated children of the FT (since 4.2e). `state`: 0 PHY down, 1 PHY up, 2 MAC running |
| host → radio | `!F` | see below | Network configuration |
| radio → host | `?F` | — | Radio booted: push `!F` and the fleet table (`F` HW_MODEL entries). Sent once at boot; the host treats it as "link up" too |

`!F` (44 bytes including the tag):

```
 0   1   2..5        6..9              10..25          26..41            42..43
'!' 'F'  network_id  sink_long_rd_id   key_cipher[16]  key_integrity[16]  channel
```

- `network_id`: the 32-bit Network ID (-4 4.2.3.1).
- `sink_long_rd_id`: the gateway's own Long RD ID (-4 4.2.3.2), from
  the cloud.
- `key_cipher`, `key_integrity`: MAC security mode 1 keys (-4 5.9),
  pre-shared until CoJP delivers them; since 4.2e the FT seals and
  opens the association signalling with them (S1). New keys with
  otherwise the same `!F` are taken over without a restart.
- `channel`: the operating channel, or 0 to let the radio scan
  (-4 5.1).

With all-zero keys or a zero ID the radio keeps the MAC down (PHY up,
no beacons). A change of `network_id`, `sink_long_rd_id` or `channel`
restarts the MAC (the FT: scan or the given channel, then beacons;
heartbeat state 2 while it runs). Idempotent.

**Supervision:** if the host misses 3 heartbeats (6 s), or the link
versions don't match, it pulses the nRF reset line (GPIO13) and reports
it in the gateway status.

### Application frames

| Direction | Tag | Payload | Meaning |
|---|---|---|---|
| radio → host | `M` | `eui64[8]` + mesh frame | The node's mesh frame (mesh-frame header + TinyFrame) as received in the CVG payload |
| host → radio | `D` | `eui64[8]` + mesh frame | Sent MAC-secured to a joined node |
| host → radio | `P` | `eui64[8]` + mesh frame | Sent without MAC security to a pledge (CoJP Join Response), single hop |
| both | `F` | `sub_type(1)` + … | Fleet table: 0x01 HW_MODEL (host → radio) `eui64[8]` `hw_model(1)` `long_rd_id(4)`; 0x02 SYNC_REQUEST (radio → host), no payload; 0x03 REMOVE (host → radio) `eui64[8]` |
| radio → host | `E` | `sub_type(1)` `eui64[8]` `long_rd_id(4)` | 0x01 child joined (associated), 0x02 child lost (released; 4.2f: also lost by timeout). Since 4.2e, for children in the fleet table only (the pseudo-EUI of a pledge is still to be defined, 4.3) |
| both | `X` | `sub_type(1)` + opaque bytes | Bench test: 0x01 echo request (the receiver sends the same frame back with 0x02), 0x02 echo reply (counted). Radio shell `link test` |
| — | `O`, `G` | — | Not used (mesh OTA and group downlink come later, M1 / O1) |

Identity: the host and cloud name a node by its EUI-64 (device ID).
On air, nodes use their Long RD ID. The radio maps between
them with the fleet table (`F`). A pledge not in the table appears
under a pseudo-EUI derived from its temporary Long RD ID, and replies
go back to that same value.

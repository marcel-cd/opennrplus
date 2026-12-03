# Host ↔ radio link

The UART link between the gateway host (ESP32, `firmware/gateway/host`)
and the gateway radio (nRF9151, `firmware/gateway/radio`): SLIP
frames with a CRC-16, each starting with a one-byte frame type. This
document lists every frame type. Link version: **7** (since 4.10b: `!S`
the settings; version 6, since 6.2: `?D` / `!D` diagnostics; version 5,
since 4.7: `!A` the airtime policies;
version 4, since 5.5: `!K` the MAC key pairs by
Key Index; version 3, since 4.9: `!J` joining open
/ closed; version 2, since 4.3a: `M`, `D` and `P` carry the CVG
endpoint; version 1 had the old mesh-frame payload).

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
| radio → host | `!A` | `count(1)` { `name_len(1)` `name` `label_len(1)` `label` `tunable(1)` `repetition(1)` `length(1)` `listen_every(1)` `always_listen(1)` } × count | The radio's airtime policies (plan 4.7, `doc/stack/mac.md` "Airtime policies"): the stack's `default` and the network app's, at most 8; name at most 15 characters, label 31; `tunable` bits 0 repetition, 1 length, 2 listen_every, 3 always_listen. After every `!V`. The host takes them to the cloud in its `gw/status` |
| radio → host | `!S` | `index(1)` `total(1)` `part[]` | What the radio was built with (plan 4.10b, `doc/stack/settings.md`): `part` one encoded `onrp.settings.Settings` (`proto/settings_001.proto`) — the first with the settings file's name and the fixed settings, every part as many runtime keys (the file's value, the running one, the safe range, a coded key's allowed values) as fit a frame; `index` of `total`, in order. After every `!V` and after a `!C` was applied. The host concatenates the parts (protobuf merges them), adds its own and publishes `gw/settings`, retained |
| host → radio | `?D` | `seq(4)` | Diagnostics (plan 6.2, `doc/stack/diagnostics.md`): a round, its number |
| radio → host | `!D` | `seq(4)` `report[]` | One section of round `seq`: an encoded `onrp.diag.Report` (at most a frame); the host forwards it unread in a `GatewayDiag` on `tb/<gw>/gw/diag` |
| radio → host | `!H` | `uptime_s(4)` `rx_frames(4)` `tx_frames(4)` `crc_errors(2)` `children(2)` `state(1)` | Heartbeat every 2 s. `children`: associated children of the FT (since 4.2e). `state`: 0 PHY down, 1 PHY up, 2 MAC running |
| host → radio | `!F` | see below | Network configuration |
| host → radio | `!C` | see below | MAC configuration keys (rule C2, plan 2.4) |
| host → radio | `!J` | `seconds(4)` | Joining open for that long (plan 4.9, J1): 0 closed, 0xFFFFFFFF until closed |
| host → radio | `!K` | see below | The MAC key pairs by Key Index (plan 5.5, K2) |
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

Where the host has the values: the cloud's retained `NetworkConfig` on
`tb/<gw>/network` (`doc/cloud/network-config.md`), kept in NVS; or, on
a bench without cloud, the dev shell `radio-net set` — the next
`NetworkConfig` replaces that.

`!C`, the MAC configuration keys that differ from the firmware defaults
(`doc/stack/mac.md`, Configuration), by name, in one or more frames:

```
 0   1   2      3..6     7      then count × { key_len(1)  key[key_len]  value(4) }
'!' 'C'  flags  version  count
```

- `flags`: bit 0 the first frame of a set — the radio starts from its
  firmware defaults; bit 1 the last — the set is complete. The host
  keeps a frame under 400 bytes.
- `version`: the cloud's configuration version; every frame of a set
  has the same.
- `value`: signed, little-endian; `key`: ASCII, at most 40 characters.

The radio applies a complete set at runtime (`onrp_mac_config_set()`:
new beacon periods from the next Cluster Beacon on) or, with the MAC
down, at its next start. Refused as a whole when a value is out of
range or the set does not validate (the running configuration stays);
an unknown key is skipped with a warning — so is what a running network
cannot change (MCS, door, security mode, a policy's length: the settings
file, plan 4.10); `radio.channel` (comes with `!F`) and `version` are
not taken. `!A` reports a policy's length as the link gets it (0, the
network's, as the settings file's). The host sends the
stored set after every `!F`; none stored (no `NetworkConfig` yet): no
`!C`, the radio keeps its own (`mac set` on its shell).

`!K` (68 bytes including the tag), right after every `!F`:

```
 0   1   2           3..18        19..34          35           36..51        52..67
'!' 'K'  seal_index  seal_cipher  seal_integrity  other_index  other_cipher  other_integrity
```

The pair the FT seals with and a second one it opens with too, each
under its Key Index (-4 6.4.3.1, 0..3); `other_index` 0xFF: none (its
octets zero). During a rekey the second pair is the next one while the
nodes get it, then the previous one in the grace after the switch
(`doc/cloud/network-config.md`). Once a `!K` came, the FT takes its keys
from it, not from `!F` (whose pair is the sealing one anyway); without
one, the `!F` pair under Key Index 0. Taken by the running FT at once,
kept across its restarts; idempotent. The keys are never logged, the Key
Indexes are.

`!J` (6 bytes): the join server's window (`doc/gateway/join-server.md`).
While open, the FT's Network and Cluster Beacons carry the Joining
Information IE (-4 6.4.3.17) with the CoJP endpoint, and a plain
Association Request becomes a pledge (`join.max_pledges`); while closed
it is refused, and pledges already there keep their join link. The
radio keeps the end in its uptime, so a MAC restart (a new `!F`) opens
it again for the time left, and it closes by itself at the end — a host
that goes silent does not leave joining open. The host sends it when
the window opens or closes (`join open`, the gateway's button, one node
admitted) and again after the radio's `?F` while a window is open.
Closed after the radio's boot.

**Supervision:** if the host misses 3 heartbeats (6 s), or the link
versions don't match, it pulses the nRF reset line (GPIO13) and reports
it in the gateway status.

### Application frames

| Direction | Tag | Payload | Meaning |
|---|---|---|---|
| radio → host | `M` | `eui64[8]` `cvg_endpoint(2)` payload | Data from a node for the backend, after the radio removed the DLC and CVG headers (`doc/stack/dlc.md`): the node's EUI-64 (Identity, below), the CVG endpoint, the payload as the node's application sent it (reassembled, duplicates removed). Only the four endpoints below |
| host → radio | `D` | `eui64[8]` `cvg_endpoint(2)` payload | (The cloud's commands to a node: a `DeviceCommandFrame` on `tb/<gw>/dev/<eui64>/cmd`, its Envelope on the application endpoint, `mesh_down.c`, plan 5.3.) To a node, MAC-secured, through DLC + CVG on that endpoint (in CVG segments if longer than one DL; up to 256 octets of payload on every endpoint). Dropped and logged by the radio: an EUI-64 it cannot map, an endpoint it does not serve, too long, MAC down |
| host → radio | `P` | `eui64[8]` `cvg_endpoint(2)` payload | To a pledge over its join link, without MAC security (CoJP Join Response), single hop (4.3b; `doc/stack/mac.md`, "Join path"). The EUI-64 is the pledge's pseudo EUI-64 as its `M` frame named it. Refused and logged by the radio: not the CoJP endpoint, or the node is not a pledge (a `D` to a pledge is refused the same way) |
| both | `F` | `sub_type(1)` + … | Fleet table: 0x01 HW_MODEL (host → radio) `eui64[8]` `hw_model(1)` `long_rd_id(4)`; 0x02 SYNC_REQUEST (radio → host), no payload; 0x03 REMOVE (host → radio) `eui64[8]` |
| radio → host | `E` | `sub_type(1)` `eui64[8]` `long_rd_id(4)` | 0x01 child joined (associated), 0x02 child lost (released, or lost by timeout). Every child; one not in the fleet table under its pseudo EUI-64 (since 4.3a) |
| both | `X` | `sub_type(1)` + opaque bytes | Bench test: 0x01 echo request (the receiver sends the same frame back with 0x02), 0x02 echo reply (counted). Radio shell `link test` |
| — | `O`, `G` | — | Not used (mesh OTA and group downlink come later, M1 / O1) |

`cvg_endpoint` is little-endian like every integer on this link (on air
it is big-endian, TS 103 636-5 6.3.3). The values (`<onrp/cvg/ep.h>`,
shared by radio, host and node; `doc/stack/dlc.md`, "Endpoints"):

| Endpoint | Value | Payload | Host |
|---|---|---|---|
| application | 0x1C6E | nanopb `onrp.mesh.Envelope` (`proto/mesh-messages_001.proto`), or bench text | `mesh_relay`: by `which_payload` to `tb/<gw>/dev/<eui64>/status` or `/event` in a `GatewayDeviceFrame`; not an Envelope: logged, dropped |
| CoJP | 0x1C6F | EDHOC, then OSCORE (Join Request / Response, `doc/join/protocol.md`) | `join_server` on the host (plan 2.5); its answers as `P` |
| CoJP management | 0x1C70 | OSCORE (management request / answer) | not served (plan 5.5): logged, dropped |
| CoJP relay | 0x1C71 | CBOR {pledge EUI-64, OSCORE} (RFC 9031 6, 4.5) | not served (plan 4.5): logged, dropped |

Each replaces a TinyFrame type of the old wire (0x10, 0x43, 0x45,
0x44); the `mesh_frame` and TinyFrame wrappers are gone.

### Identity

The host and cloud name a node by its EUI-64 (device ID); on air it has
a Long RD ID (TS 103 636-4 4.2.3.2). The radio maps between them:

- **Radio → host (`M`, `E`):** the EUI-64 of the fleet table entry with
  that Long RD ID (`F` HW_MODEL); a node not in the table gets its
  **pseudo EUI-64**:

  ```
  02 4f 4e 52 <Long RD ID, 4 octets big-endian>      e.g. 024f4e5212345678
  ```

  0x02: U/L bit 1, I/G bit 0 — a locally administered unicast address,
  so it cannot collide with an EUI-64 from an IEEE-assigned block;
  `4f 4e 52` ("ONR") marks it as OpenNR+. Node EUI-64s handed out by the
  lab tool (plan task 5.1) must not start with these four octets.
- **Host → radio (`D`, `P`):** a pseudo EUI-64 stands for the Long RD ID
  in its low four octets (0, 0xFFFFFFFE and 0xFFFFFFFF excepted),
  whether the fleet table knows the node or not; any other EUI-64 is
  looked up in the fleet table. Unknown: dropped, logged.
- The cloud sees the pseudo EUI-64 in the topic (`tb/<gw>/dev/<eui64>/…`)
  and has no joined device for it: the frame is shed and noted once a
  minute per node (`[MqttIngress] drop: gateway …, node … (pseudo EUI-64
  of Long RD ID 0x…) has no joined device …`). The join (CoJP, 4.3b)
  gives the node its registered EUI-64 and fleet entry.

Code: `<onrp/id.h>` (`firmware/stack/src/net/id.c`), the radio's
`link_eui_of()` / `link_long_id_of()` (`radio/src/modules/link/fleet.c`).

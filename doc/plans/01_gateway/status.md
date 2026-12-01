# 01 Gateway — status

Details per task: [detail.md](detail.md). `[ ]` open · `[~]` in progress · `[x]` done

## 1 Hardware

- [~] 1.1 Wire DK ↔ Olimex and settle the power path

## 2 Host: the gateway host on the Olimex

- [~] 2.1 Port the gateway host (`firmware/gateway/host`) to the ESP32-PoE-ISO
- [x] 2.2 Replace the EFR link with the OpenNR+ radio link (incl. CoJP relay)
- [x] 2.3 Enrol at the cloud, MQTT over mTLS, status and roster
- [x] 2.4 Network configuration (C2): cloud → host → radio, applied at runtime (bench 2026-11-30: cloud keys taken by the running FT, cluster period 1000 ms on air without a reboot, back to the default, an invalid period refused by the radio; the nodes' part with C1 later)

## 3 Cloud: single-operator cloud

- [x] 3.1 Strip `cloud/` to one operator: drop tenants, master and the product modules
- [x] 3.2 JRC for OpenNR+: registry, claim approval, Join Response with OpenNR+ parameters (MAC keys, Network ID, Long RD ID; unit tests 2026-11-30; the network configuration beyond the report interval comes with 2.4)
- [ ] 3.3 Operator UI: gateways, pending joins, devices, sensor values, LED command, network configuration (registered nodes list built 2026-12-01)

## 4 Radio: gateway firmware on the DK

- [x] 4.1 Radio app `firmware/gateway/radio` with the host link
- [x] 4.2 Single-hop MAC in the stack (beacons, association, allocation, data + ACK correction), encrypted from the start
- [x] 4.3a Data path node → radio → host → MQTT → cloud and back: DLC (routing header, segmentation) + CVG (endpoints, sequence numbers) in the stack (bench 2026-11-29: uplink text, report and 100 octets in 5 segments up to the host; its formats were replaced by 4.3c, whose bench test covers the cloud log and the downlink)
- [x] 4.3c The access profile's data plane: DLC service type 2, Delay and Hop-count in the routing header, segmentation in the CVG (service type 2); MCS2 as default (bench 2026-11-30: text, report into the cloud log, 100 octets up in 4 and down in 6 segments)
- [x] 4.3b Join path for pledges without MAC security (bench 2026-11-30: pledge association, CoJP up and down, other endpoints refused, released after 120 s, secured again with the stored keys; the keys from CoJP come with 5.2 / 3.2)
- [ ] 4.4 Decide downlink routing (D1)
- [ ] 4.7 Airtime rules and device classes from the configuration: dedicated slots, random access for data, always listening — before 4.5
- [ ] 4.5 Multi-hop: router role (FT + PT in one device), route cost, parent choice, forwarding up and down, CoJP through a router
- [ ] 4.6 MCS and packet length: range per MCS measured, default from the measurement, MCS / length per link (link adaptation)

## 5 Demo node: Thingy:91 X

- [x] 5.1 Identity and lab flashing (device ID + PSK, registered in the cloud; bench 2026-12-01: Thingy provisioned by the lab tool as DNR-8726F2B2, identity kept across a reset, `unclaimed` in the registry, a second run "already provisioned"; associated again under the temporary Long RD ID from its EUI-64)
- [ ] 5.2 CoJP join (`discovery` module)
- [ ] 5.3 Sensor app: reports, events, LED by downlink
- [ ] 5.4 Demo messages in `proto/`

## 6 End to end

- [ ] 6.1 Fresh Thingy → join approved → data over two hops, 24 h run, results documented

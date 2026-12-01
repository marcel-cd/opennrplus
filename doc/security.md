# Security requirements (CRA, EN 18031)

A living map from the EU cybersecurity requirements to what OpenNR+
does about each, with its state. Every design decision that touches
security is checked against it and updates it. Started 2026-12-01.

Not legal advice. The wording below summarises the texts; check them
before a product release.

## Which rules apply

| Text | Applies | To what |
|---|---|---|
| Cyber Resilience Act, Regulation (EU) 2024/2847 | reporting of exploited vulnerabilities from 11 Sep 2026, everything else from 11 Dec 2027 | products with digital elements placed on the EU market: every gateway and node someone sells with OpenNR+ |
| Radio Equipment Directive, Delegated Regulation (EU) 2022/30, harmonised standards EN 18031-1/-2/-3 | since 1 Aug 2025, until the CRA takes over | radio equipment that talks to the internet, also indirectly: a DECT NR+ node behind a gateway |

The manufacturer of a product is responsible for it, also for the
open-source parts it contains (CRA Art. 13). OpenNR+ itself is
free and open source; it aims to make conformity easy for whoever
builds a product on it.

## Annex I Part I: properties of the product

| Requirement (CRA Annex I Part I (2)) | OpenNR+ | State |
|---|---|---|
| (a) no known exploitable vulnerabilities | vulnerability handling, Part II below | open |
| (b) secure by default, reset to the original state | joining closed unless opened on purpose (J2); a node and a gateway can be wiped (keys, identity, network) | designed 2026-12-01 |
| (c) security updates, automatic by default | OTA for gateway and nodes (O1); an installation without internet needs a local way through the gateway | not in plan 01 |
| (d) protection from unauthorised access, report possible unauthorised access | nodes: admission only by a person at the gateway, the operator or a registration beforehand (J2); refused and unknown join attempts logged and reported. Gateways: pairing code, approval in the LAN or a registered key, no secret on the label (G1) | designed 2026-12-01 |
| (e) confidentiality of data at rest and in transit, state of the art | MAC security mode 1 on every link after the join (S1); the join by EDHOC + OSCORE, never a key in plain text (K1; `firmware/join/`, `doc/join/library.md`); keys at rest in protected storage | MAC built; EDHOC / OSCORE library built and tested 2026-12-01; storage designed |
| (f) integrity of data, commands and configuration | MAC MIC on every secured PDU; OSCORE on the join and on configuration from the join server (C1) | MAC built |
| (g) data minimisation | the join carries identity, hardware model and firmware only | designed |
| (h) availability, resilience against denial of service | join door limited in number, time and rate (J1); a router keeps forwarding while joining is open | partly built (4.3b) |
| (i) little impact on other devices and networks | duty cycle and LBT per EN 301 406-2; airtime rules (4.7) | check open (`architecture.md`, Open) |
| (j) small attack surface | the join link carries the join endpoint only (J1); shell, debug port and logs off in product builds | J1 built; product builds open |
| (k) limit the impact of an incident | network keys change by Key Index; removing a node changes them (K2) | designed 2026-12-01 |
| (l) record security-relevant events, with opt-out | join, refusal, removal, rekey, configuration change in the gateway's log, to the cloud's audit when online | cloud audit built; gateway log designed |
| (m) remove all data and settings securely | node: keys and identity wiped, key pair new; gateway: network and registry wiped | designed |

## Annex I Part II: vulnerability handling

| Requirement | OpenNR+ | State |
|---|---|---|
| components identified, SBOM | per firmware: Zephyr / NCS, ESP-IDF, nanopb, crypto libraries | open |
| fix without delay, security updates free of charge, for the support period (at least 5 years, Art. 13) | releases tagged per project (`node/`, `gateway/`, `cloud/`) | open |
| coordinated vulnerability disclosure, a contact address | a `SECURITY.md` with the policy | open |
| secure distribution of updates | signed images (MCUboot, ESP-IDF secure boot in the release mode) | gateway release mode exists; nodes open |

## EN 18031-1 (network protection), mechanisms to cover

Authentication (no universal default credentials; the gateway's
Bluetooth admin needs a per-device secret), secure storage of keys,
secure communication, resilience, secure update, logging of security
events, cryptography with recognised algorithms (AES-128 for MAC
security, P-256 / X25519 and HKDF-SHA-256 for EDHOC). Each one gets a
line here when its design is done.

## The join, in one picture

```
node (key pair from first boot)        gateway host (join server, J3)        cloud (optional)
  pledge ── plain link, join only (J1) ──► EDHOC ──► OSCORE ──► CoJP ◄──── policy, approval (Remote),
  ◄── Join Response: MAC keys, Network ID, Long RD ID, configuration         registry backup, audit
```

- Admission (J2): Local (buttons on gateway and node, 120 s, one node),
  Remote (operator approves, fingerprint shown), Known (public key
  registered beforehand). Closed otherwise.
- Trust on first use (K1): an active attacker in range at the moment
  of the first join is the remaining risk; Known and the fingerprint
  check close it for those who need it.
- Rekey (K2): new network keys to every node by unicast, switched by
  Key Index; after every removal.

## Open

- The node's private key: in the application's flash (TF-M's minimal
  profile has no trusted storage and its partitions on the Thingy:91 X
  are full, `doc/join/library.md`); a product locks the debug port
  (APPROTECT) and uses secure boot. The gateway's keys: flash
  encryption in the release mode only today.
- Product builds without shell, logs and open debug port.
- `SECURITY.md`, SBOM per release, support period.
- OTA with a local path for installations without internet.

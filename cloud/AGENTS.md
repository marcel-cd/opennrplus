# AGENTS.md

Guidance for coding agents working in `cloud/`. The repo rules in
`../AGENTS.md` apply; this file adds the cloud's.

## Project

The OpenNR+ cloud: adding gateways (`../doc/cloud/gateways.org`), the
network's policy and record (node registry, approvals, the roster to the
gateways; the join itself runs at the gateways' join servers,
`../doc/cloud/cojp.org`) and the operator UI. One operator account, one network, no tenants, no master
view, no product modules, no HSM. Node updates: update files and
the network's update control (`backend/src/firmware/`, the Updates page).

**The wire is the `_001` generation the gateway host speaks**: MQTT
topic root `tb/`, protobuf `onrp.*` from `../proto/*_001.proto`, the
enrol protobuf, the cert profile. The gateway's Join Response carries
the OpenNR+ parameters (MAC keys, Network ID, Long RD ID:
`../doc/cloud/cojp.org`), and the database and the code name them so
(`network_id`, `mac_integrity_key`, `mac_cipher_key`, `long_rd_id`).
The network lives in its gateway (J3): the first gateway added runs it
and reports it in its retained `NetworkState` on `tb/<gw>/network/state`,
which the `network` row mirrors (`network/network-state.service.ts`); the
cloud makes no network and runs no key change. Each gateway gets the
retained `NetworkConfig` on `tb/<gw>/network` by its role
(`../doc/gateway/network-owner.org`, `../doc/cloud/network-config.org`;
admin API `/api/admin/network`): the owner the settings and the
operator's key requests, a follower or a new board of the owner the
network too. Not in the enrol response.

## Workspace layout

| Path | Purpose |
|---|---|
| `backend/` | NestJS + Fastify + Drizzle, `/api/*`. |
| `frontend/` | Vite + React + TanStack Router / Query, English only: Home, Nodes (adding them), Gateways, Network (overview, mesh, traffic, airtime, settings, security, diagnostics), Problems. |
| `packages/shared/` | `@opennrplus/shared` — Zod schemas, MQTT topic builders, protobuf codecs (generated bindings in `src/proto/generated/`). |
| `tools/factory-cli/` | Node registry tool (direct Postgres). |
| `tools/mqtt-tap/` | Decodes the MQTT bus to JSON. |
| `infra/` | docker-compose (Postgres, Mosquitto), Mosquitto config + ACL, dev CA bootstrap. |

## Commands

Node.js and pnpm come from the setup folder: `make` runs pnpm with them
(`make help`; any pnpm command: `make pnpm ARGS="..."`).

First start: `make setup`, `./infra/ca/make-dev-ca.sh` (dev PKI, generated
locally), `cp .env.example .env` and fill in the placeholders,
`make broker-address` (this machine's LAN address into the broker cert and
`MQTT_HOST`: what a gateway is given), `make install`, `make infra-up`,
`make migrate`, `make dev`, log in with
`OPERATOR_EMAIL` / `OPERATOR_PASSWORD`.

`make dev`, `make typecheck`, `make test`, `make lint`, `make format`,
`make infra-up` / `infra-down`. Backend: `make pnpm ARGS="--filter
@opennrplus/backend db:generate"` (or `db:studio`). After editing
`../proto/`: `make pnpm ARGS="--filter @opennrplus/shared codegen:proto"`.

Dev: `http://localhost:5173/`; Vite proxies `/api/*` (and the Socket.IO
path `/api/realtime`) to the backend on :3000.

## Conventions

- **Single-source Zod schemas in `@opennrplus/shared`** for every wire shape
  (REST body, MQTT payload, response). The backend validates with
  `ZodValidationPipe`; the frontend uses `z.infer<>`.
- **Drizzle migrations**: `drizzle/0000_baseline.sql` is the fresh
  baseline. Edit `backend/src/db/schema/*.ts`, run
  `db:generate`, hand-edit the output, keep the journal in step.
- **Auth surfaces.** Operator UI → `OperatorGuard` (Better-Auth session
  cookie; sign-up disabled, the account is seeded from `OPERATOR_*` at
  boot). Node registry and network admin (`/api/admin/*`) →
  `PlatformAdminGuard` (bearer `PLATFORM_ADMIN_TOKEN`). A gateway's hello
  (`POST /api/gateways/hello`) → no session: a pairing code, or a direct
  connection from the LAN and an operator's Add (G1).
- **Audit security-relevant events** through `gateway_audit` (added,
  replaced, released, online / offline, spoof_attempt, node release /
  unprovision, …), with the operator's user id for operator actions.
- **A gateway's certificate is revoked** at its release, at a board's
  replacement and at a renewal (`gateways/revocation.service.ts`): the
  signed list (CRL) goes to `MQTT_CRL_PATH`, the dev broker re-reads it
  (`infra/mosquitto-run.sh`), and the gateway's session is ended by a
  connection with its client ID (`broker-session.service.ts`).
- **Time is UTC**: `timestamptz` in the DB, UTC on the wire.
- **Keys are generated, never committed**: the dev CA by
  `infra/ca/make-dev-ca.sh`, network keys by the gateway that runs the
  network (J3); a node makes its own key pair (K1), the lab tool
  registers only its public key.
- **Comments explain why**, short, no emoji. Cite ETSI TS 103 636 clauses
  where a field or procedure comes from the spec.

## Stuff easily missed

- **A node app's own messages** (`../doc/cloud/app-messages.org`): the
  gateway's `tb/<gw>/dev/<eui64>/app` (`GatewayDeviceFrame.app_message`)
  goes out unread on `app/<eui64>/up`; the app's backend publishes on
  `app/<eui64>/down`, sent in a `DeviceCommandFrame.app_message` through
  the node's gateway (`ingress/app-messages.service.ts`). The backend logs
  in on the broker's third listener (8884, TLS, `APP_MQTT_USER` /
  `APP_MQTT_PASSWORD`, `app/#` only; `infra/mosquitto-run.sh` writes its
  password file and ACL). Nothing of them is stored.
- **EUI-64 in node topics**: `tb/<gw>/dev/<eui64hex>/{status|event}`,
  the node's identity EUI, `node_registry`'s key (the serial is
  optional). The ingress resolves the `devices` row through the registry;
  a frame without a joined device is shed.
- **`devices` rows come from the gateways' join reports**
  (`code` = serial, or the EUI-64 in hex); there is no manual
  provisioning. "Delete device" releases the node (registry back to
  unclaimed, Long RD ID retired, the roster without it to the gateways).
- **`hwModel` is a uint8 code** from `packages/shared/src/entities/hw-models.ts`;
  cloud, gateway host and tools must agree on the table.
- **`routeTree.gen.ts`** is generated by the TanStack Router plugin;
  gitignored, never hand-edited.

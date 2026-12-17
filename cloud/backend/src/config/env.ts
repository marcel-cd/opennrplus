// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { z } from 'zod';

const MAKE_SECRETS_KEY =
  "put this cloud's key into .env; a new cloud makes one with `openssl rand -base64 32`";

const envSchema = z.object({
  NODE_ENV: z.enum(['development', 'test', 'production']).default('development'),
  LOG_LEVEL: z.enum(['fatal', 'error', 'warn', 'info', 'debug', 'trace']).default('info'),

  BACKEND_HOST: z.string().default('0.0.0.0'),
  BACKEND_PORT: z.coerce.number().int().positive().default(3000),
  // Origin Better-Auth issues its URLs for.
  PUBLIC_URL: z.string().url().default('http://localhost:5173'),

  DATABASE_URL: z.string().url(),

  // Privileged service connection (plain listener, cluster-internal).
  MQTT_URL: z.string().default('mqtt://localhost:1883'),
  MQTT_USERNAME: z.string().optional(),
  MQTT_PASSWORD: z.string().optional(),
  MQTT_CLIENT_ID: z.string().default('opennrplus-backend'),
  // How long the broker keeps the backend's session, and with it what the
  // gateways publish meanwhile, after the backend went away (seconds).
  MQTT_SESSION_KEEP_S: z.coerce.number().int().min(0).max(604_800).default(86_400),
  // When true every uplink must come from an `active` gateway (by cert
  // fingerprint user property, or by the CN-pinned Mosquitto ACL);
  // otherwise it is dropped and audited as `spoof_attempt`.
  MQTT_REQUIRE_MTLS: z
    .string()
    .default('false')
    .transform((s) => s === 'true' || s === '1'),
  // Adding a gateway (rule G1). A gateway in the cloud's LAN may
  // say hello and wait for the operator's Add; a cloud on the internet
  // turns this off and takes gateways by pairing code only.
  GATEWAY_LAN_ADDING: z
    .string()
    .default('true')
    .transform((s) => s === 'true' || s === '1'),
  // The cloud announces itself in its LAN (mDNS, _opennrplus._tcp) so a
  // gateway there finds it without an address.
  GATEWAY_LAN_ANNOUNCE: z
    .string()
    .default('true')
    .transform((s) => s === 'true' || s === '1'),
  // What a user types at a gateway beside the pairing code; unset: PUBLIC_URL.
  GATEWAY_CLOUD_ADDRESS: z.string().optional(),
  // Broker address returned to a gateway in its enrol response.
  MQTT_HOST: z.string().default('localhost'),
  MQTT_TLS_PORT: z.coerce.number().int().positive().default(8883),

  // IoT issuing CA from `infra/ca/make-dev-ca.sh` (generated locally, never
  // committed). Paths are relative to `backend/`.
  IOT_CA_CERT_PATH: z.string().default('../infra/ca/iot.pem'),
  IOT_CA_KEY_PATH: z.string().default('../infra/ca/iot-key.pem'),
  IOT_CA_CHAIN_PATH: z.string().default('../infra/ca/ca-chain.pem'),
  // Where the backend writes the certificate revocation list the broker
  // reads (`crlfile`), relative to `backend/` too. Not writable (a broker
  // elsewhere): that broker fetches `GET /api/gateways/crl.pem`.
  MQTT_CRL_PATH: z.string().default('../infra/ca/crl.pem'),

  AUTH_SECRET: z
    .string()
    .min(32, 'AUTH_SECRET must be at least 32 characters')
    .refine((s) => !s.startsWith('<'), 'AUTH_SECRET is still the .env.example placeholder'),
  AUTH_TRUSTED_ORIGINS: z
    .string()
    .default('http://localhost:5173')
    .transform((s) => s.split(',').map((o) => o.trim())),

  // The key the secrets in the database are encrypted with: the network's
  // keys, the join key, the nodes' join records (secrets/secret-box.ts).
  // 32 octets in base64, made once at setup; kept like the database's
  // password, never in the database or its backups.
  SECRETS_KEY: z
    .string({ error: `SECRETS_KEY is not set: ${MAKE_SECRETS_KEY}` })
    .trim()
    .refine((s) => !s.startsWith('<'), {
      message: `SECRETS_KEY is the .env.example placeholder: ${MAKE_SECRETS_KEY}`,
      abort: true,
    })
    .refine(
      (s) => /^[A-Za-z0-9+/]{43}=?$/.test(s) && Buffer.from(s, 'base64').length === 32,
      `SECRETS_KEY is not 32 octets in base64: ${MAKE_SECRETS_KEY}`,
    )
    .transform((s) => Buffer.from(s, 'base64')),

  // The one operator account, created (or its password reset) at boot.
  // Unset = no seeding; sign-up is disabled either way.
  OPERATOR_EMAIL: z.string().email().optional(),
  OPERATOR_PASSWORD: z
    .string()
    .min(10)
    .refine((s) => !s.startsWith('<'), 'OPERATOR_PASSWORD is still the .env.example placeholder')
    .optional(),
  OPERATOR_NAME: z.string().min(1).max(120).default('Operator'),

  // Bearer token for `/api/admin/*`: the registry (factory-cli, lab tool), the network.
  // Empty = every request refused (fail-closed). Never reuse AUTH_SECRET.
  PLATFORM_ADMIN_TOKEN: z.string().default(''),
});

function loadEnv() {
  const parsed = envSchema.safeParse(process.env);
  if (!parsed.success) {
    console.error('Invalid environment variables:', parsed.error.flatten().fieldErrors);
    process.exit(1);
  }
  return parsed.data;
}

export const env = loadEnv();
export type Env = typeof env;

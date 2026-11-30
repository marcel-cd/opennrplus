#!/usr/bin/env tsx
// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Registry CLI for the dev cloud. Talks to Postgres directly, so it works
 * without the backend running (the backend's equivalent is
 * `POST /api/admin/registry`, gated by PLATFORM_ADMIN_TOKEN).
 *
 *   register --serial <s> [--token <t>] [--rev <r>] [--hw-model <m>] [--batch <b>] [--notes <n>]
 *      Registers a gateway. Without --token a random 16-char base32 token
 *      is generated. Prints the plaintext token once; the cloud keeps only
 *      its SHA-256.
 *   disable --serial <s> --reason <r> / enable --serial <s>
 *      Block / unblock claim and enrol for a serial.
 *   list
 *   gateway-delete --serial <s> / gateway-delete-all --confirm
 *      Hard-delete registry entries and gateway rows (to re-test enrolment).
 *   node-list
 *   node-delete --serial <s> / node-delete-all --confirm
 *      Hard-delete node registry rows and their devices rows.
 *
 *   pnpm --filter @opennrplus/factory-cli start -- register --serial GW-01
 */

import { createHash, randomBytes } from 'node:crypto';
import { HW_MODELS_BY_CODE, hwModelFromInput, hwModelLabel } from '@opennrplus/shared';
import pg from 'pg';

const BASE32 = 'ABCDEFGHJKMNPQRSTUVWXYZ23456789'; // skip 0/O/1/I/L for legibility
const TOKEN_LENGTH = 16;

function generateToken(): string {
  const buf = randomBytes(TOKEN_LENGTH);
  let out = '';
  for (let i = 0; i < TOKEN_LENGTH; i++) {
    out += BASE32[buf[i]! % BASE32.length];
  }
  return out;
}

function hashToken(plaintext: string): string {
  return createHash('sha256').update(plaintext, 'utf8').digest('hex');
}

// The operator UI's claim sheet splits `<scheme>://<serial>/<token>`.
function qrFor(serial: string, token: string): string {
  return `onrp://${serial}/${token}`;
}

function parseFlags(argv: string[]): Map<string, string> {
  const out = new Map<string, string>();
  for (let i = 0; i < argv.length; i++) {
    const a = argv[i]!;
    if (!a.startsWith('--')) continue;
    const key = a.slice(2);
    const next = argv[i + 1];
    if (next != null && !next.startsWith('--')) {
      out.set(key, next);
      i++;
    } else {
      out.set(key, '');
    }
  }
  return out;
}

function need(flag: string, value: string | undefined): string {
  if (!value) {
    console.error(`Missing required flag: --${flag}`);
    process.exit(2);
  }
  return value;
}

async function cmdRegister(client: pg.Client, flags: Map<string, string>): Promise<void> {
  const serial = need('serial', flags.get('serial')).toUpperCase();
  const token = (flags.get('token') ?? generateToken()).toUpperCase();
  const hardwareRev = flags.get('rev') ?? null;
  // A numeric code (`--hw-model 1`) or a slug (`--hw-model Gateway-DK-PoE`);
  // unknown values are rejected, absent stays NULL.
  const hwModelRaw = flags.get('hw-model');
  let hwModel: number | null = null;
  if (hwModelRaw !== undefined && hwModelRaw !== '') {
    const resolved = hwModelFromInput(hwModelRaw);
    if (resolved == null) {
      console.error(
        `unknown --hw-model "${hwModelRaw}" — see HW_MODELS in packages/shared/src/entities/hw-models.ts`,
      );
      process.exit(2);
    }
    if (HW_MODELS_BY_CODE[resolved]?.kind !== 'gateway') {
      console.error(`hwModel ${hwModelRaw} is not a gateway variant`);
      process.exit(2);
    }
    hwModel = resolved;
  }
  const batchId = flags.get('batch') ?? null;
  const notes = flags.get('notes') ?? null;

  try {
    await client.query(
      `INSERT INTO gateway_registry (serial, claim_token_hash, hardware_rev, hw_model, batch_id, notes)
       VALUES ($1, $2, $3, $4, $5, $6)`,
      [serial, hashToken(token), hardwareRev, hwModel, batchId, notes],
    );
  } catch (err) {
    if ((err as { code?: string }).code === '23505') {
      console.error(`serial ${serial} already registered`);
      process.exit(1);
    }
    throw err;
  }

  console.log('==> registered');
  console.log(`    serial:  ${serial}`);
  console.log(`    token:   ${token}`);
  console.log(`    qr:      ${qrFor(serial, token)}`);
  if (hardwareRev) console.log(`    rev:     ${hardwareRev}`);
  if (hwModel != null) console.log(`    hwModel: ${hwModelLabel(hwModel)}`);
  if (batchId) console.log(`    batch:   ${batchId}`);
  console.log(
    '\nThe gateway presents this token at enrolment. The cloud only stores its SHA-256 hash.',
  );
}

async function cmdDisable(client: pg.Client, flags: Map<string, string>): Promise<void> {
  const serial = need('serial', flags.get('serial')).toUpperCase();
  const reason = need('reason', flags.get('reason'));
  const res = await client.query(
    `UPDATE gateway_registry SET disabled_at = now(), disabled_reason = $2 WHERE serial = $1`,
    [serial, reason],
  );
  if (res.rowCount === 0) {
    console.error(`serial ${serial} not registered`);
    process.exit(1);
  }
  console.log(`==> disabled ${serial} — ${reason}`);
}

async function cmdEnable(client: pg.Client, flags: Map<string, string>): Promise<void> {
  const serial = need('serial', flags.get('serial')).toUpperCase();
  const res = await client.query(
    `UPDATE gateway_registry SET disabled_at = NULL, disabled_reason = NULL WHERE serial = $1`,
    [serial],
  );
  if (res.rowCount === 0) {
    console.error(`serial ${serial} not registered`);
    process.exit(1);
  }
  console.log(`==> enabled ${serial}`);
}

async function cmdList(client: pg.Client): Promise<void> {
  const res = await client.query<{
    serial: string;
    manufactured_at: Date;
    hardware_rev: string | null;
    hw_model: number | null;
    batch_id: string | null;
    disabled_at: Date | null;
    disabled_reason: string | null;
  }>(
    `SELECT serial, manufactured_at, hardware_rev, hw_model, batch_id, disabled_at, disabled_reason
       FROM gateway_registry
   ORDER BY manufactured_at DESC, serial ASC`,
  );
  if (res.rows.length === 0) {
    console.log('(registry empty)');
    return;
  }
  for (const r of res.rows) {
    const status = r.disabled_at ? `DISABLED (${r.disabled_reason ?? '-'})` : 'OK';
    const meta = [
      r.hardware_rev && `rev=${r.hardware_rev}`,
      r.hw_model != null && `hwModel=${hwModelLabel(r.hw_model)}`,
      r.batch_id && `batch=${r.batch_id}`,
    ]
      .filter(Boolean)
      .join(' · ');
    console.log(
      `  ${r.serial}  ${r.manufactured_at.toISOString()}  ${status}${meta ? `  ${meta}` : ''}`,
    );
  }
}

async function cmdGatewayDelete(client: pg.Client, flags: Map<string, string>): Promise<void> {
  const serial = need('serial', flags.get('serial')).toUpperCase();
  // gateways → cascades to gateway_audit via the FK; clear that first
  // so the registry delete reports the right count.
  const g = await client.query(`DELETE FROM gateways WHERE serial = $1`, [serial]);
  const r = await client.query(`DELETE FROM gateway_registry WHERE serial = $1`, [serial]);
  if (g.rowCount === 0 && r.rowCount === 0) {
    console.error(`serial ${serial} not found in gateway_registry or gateways`);
    process.exit(1);
  }
  console.log(`==> deleted ${serial}: gateways=${g.rowCount} gateway_registry=${r.rowCount}`);
}

async function cmdGatewayDeleteAll(client: pg.Client, flags: Map<string, string>): Promise<void> {
  if (!flags.has('confirm')) {
    console.error('refusing to delete-all without --confirm');
    process.exit(2);
  }
  await client.query('BEGIN');
  const g = await client.query(`DELETE FROM gateways`);
  const r = await client.query(`DELETE FROM gateway_registry`);
  await client.query('COMMIT');
  console.log(`==> wiped: gateways=${g.rowCount} gateway_registry=${r.rowCount}`);
}

async function cmdNodeList(client: pg.Client): Promise<void> {
  const res = await client.query<{
    serial: string;
    eui64: Buffer;
    hw_model: number | null;
    claim_state: string;
    admin_approved: boolean;
    long_rd_id: number | null;
    created_at: Date;
  }>(
    `SELECT serial, eui64, hw_model, claim_state, admin_approved, long_rd_id, created_at
       FROM node_registry
   ORDER BY created_at DESC, serial ASC`,
  );
  if (res.rows.length === 0) {
    console.log('(node_registry empty)');
    return;
  }
  for (const r of res.rows) {
    const approved = r.admin_approved ? 'yes' : 'no ';
    const addr = r.long_rd_id != null ? `0x${r.long_rd_id.toString(16).padStart(4, '0')}` : '—';
    console.log(
      `  ${r.serial}  eui=${r.eui64.toString('hex')}  ${r.claim_state.padEnd(13)} ` +
        `approved=${approved}  long_rd_id=${addr}  hw=${hwModelLabel(r.hw_model)}  ${r.created_at.toISOString()}`,
    );
  }
}

async function cmdNodeDelete(client: pg.Client, flags: Map<string, string>): Promise<void> {
  const serial = need('serial', flags.get('serial')).toUpperCase();
  await client.query('BEGIN');
  const found = await client.query(`SELECT 1 FROM node_registry WHERE serial = $1`, [serial]);
  if (found.rowCount === 0) {
    await client.query('ROLLBACK');
    console.error(`serial ${serial} not in node_registry`);
    process.exit(1);
  }
  // The devices row carries the serial as code; its telemetry cascades.
  const dev = (await client.query(`DELETE FROM devices WHERE code = $1`, [serial])).rowCount ?? 0;
  const reg = await client.query(`DELETE FROM node_registry WHERE serial = $1`, [serial]);
  await client.query('COMMIT');
  console.log(`==> deleted ${serial}: node_registry=${reg.rowCount} devices=${dev}`);
}

async function cmdNodeDeleteAll(client: pg.Client, flags: Map<string, string>): Promise<void> {
  if (!flags.has('confirm')) {
    console.error('refusing to delete-all without --confirm');
    process.exit(2);
  }
  await client.query('BEGIN');
  const dev = await client.query(
    `DELETE FROM devices WHERE code IN (SELECT serial FROM node_registry)`,
  );
  const reg = await client.query(`DELETE FROM node_registry`);
  await client.query('COMMIT');
  console.log(`==> wiped: node_registry=${reg.rowCount} devices=${dev.rowCount}`);
}

async function main(): Promise<void> {
  // pnpm sometimes inserts a leading `--` separator before user args
  // (`pnpm start -- list ...` → argv contains `--` before `list`).
  // Filter it out so the subcommand parses cleanly either way.
  const argv = process.argv.slice(2).filter((a) => a !== '--');
  const subcommand = argv[0];
  const rest = argv.slice(1);
  if (!subcommand || subcommand === '--help' || subcommand === '-h') {
    console.log(
      'factory-cli — OpenNR+ registry tool\n' +
        '\nGateway registry:\n' +
        '  register            --serial <s> [--token <t>] [--rev <r>] [--hw-model <m>] [--batch <b>] [--notes <n>]\n' +
        '  disable             --serial <s> --reason <r>\n' +
        '  enable              --serial <s>\n' +
        '  list\n' +
        '  gateway-delete      --serial <s>\n' +
        '  gateway-delete-all  --confirm\n' +
        '\nNode registry:\n' +
        '  node-list\n' +
        '  node-delete         --serial <s>\n' +
        '  node-delete-all     --confirm\n',
    );
    process.exit(subcommand ? 0 : 1);
  }

  const databaseUrl = process.env.DATABASE_URL;
  if (!databaseUrl) {
    console.error(
      'DATABASE_URL not set (try `pnpm --filter @opennrplus/factory-cli start -- ...`)',
    );
    process.exit(2);
  }

  const flags = parseFlags(rest);
  const client = new pg.Client({ connectionString: databaseUrl });
  await client.connect();
  try {
    switch (subcommand) {
      case 'register':
        await cmdRegister(client, flags);
        break;
      case 'disable':
        await cmdDisable(client, flags);
        break;
      case 'enable':
        await cmdEnable(client, flags);
        break;
      case 'list':
        await cmdList(client);
        break;
      case 'gateway-delete':
        await cmdGatewayDelete(client, flags);
        break;
      case 'gateway-delete-all':
        await cmdGatewayDeleteAll(client, flags);
        break;
      case 'node-list':
        await cmdNodeList(client);
        break;
      case 'node-delete':
        await cmdNodeDelete(client, flags);
        break;
      case 'node-delete-all':
        await cmdNodeDeleteAll(client, flags);
        break;
      default:
        console.error(`unknown subcommand: ${subcommand}`);
        process.exit(2);
    }
  } finally {
    await client.end();
  }
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});

#!/usr/bin/env tsx
// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Node registry CLI for the dev cloud. Talks to Postgres directly, so it
 * works without the backend running. (A gateway needs no registration: it
 * is added in the UI, doc/cloud/gateways.org.)
 *
 *   node-list
 *   node-delete --serial <s> / node-delete-all --confirm
 *      Hard-delete node registry rows and their devices rows.
 *
 *   pnpm --filter @opennrplus/factory-cli start -- node-list
 */

import { hwModelLabel } from '@opennrplus/shared';
import pg from 'pg';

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
      'factory-cli — OpenNR+ node registry tool\n' +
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

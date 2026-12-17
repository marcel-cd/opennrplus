// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { drizzle } from 'drizzle-orm/node-postgres';
import pg from 'pg';
import * as schema from './schema/index.js';

const { Pool } = pg;

let pool: pg.Pool | undefined;

export function getPool(databaseUrl: string): pg.Pool {
  if (!pool) {
    pool = new Pool({ connectionString: databaseUrl, max: 10 });
    // An idle pooled connection can die from under us — a DB restart, failover,
    // or an admin `pg_terminate_backend`. Without an 'error' listener node treats
    // it as unhandled and crashes the whole process. The pool already discards
    // the dead client and reconnects on the next query, so just log and recover.
    pool.on('error', (err) => {
      console.error(`[db] idle pool client error (recovering): ${err.message}`);
    });
  }
  return pool;
}

export function createDb(databaseUrl: string) {
  return drizzle(getPool(databaseUrl), { schema });
}

export type Db = ReturnType<typeof createDb>;
export { schema };

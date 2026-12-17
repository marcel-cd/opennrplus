// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * NestJS DI token for the Drizzle `Db` instance. Lives in its own file
 * (not `db.module.ts`) so that test/spec files can import the token
 * without transitively pulling `env.ts` — env.ts calls `process.exit`
 * on missing `DATABASE_URL`, which breaks specs that don't actually
 * touch the DB.
 *
 * Production code path: `db.module.ts` re-exports this same symbol and
 * registers the provider that constructs the real `Db` via env.
 */
export const DB = Symbol('DB');

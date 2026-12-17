// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { migrate } from 'drizzle-orm/node-postgres/migrator';
import { env } from '../config/env.js';
import { createDb } from './client.js';

const db = createDb(env.DATABASE_URL);

await migrate(db, { migrationsFolder: './drizzle' });
console.log('migrations applied');
process.exit(0);

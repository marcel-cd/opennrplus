// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { betterAuth } from 'better-auth';
import { drizzleAdapter } from 'better-auth/adapters/drizzle';
import type { Db } from '../db/client.js';

export interface AuthConfig {
  db: Db;
  secret: string;
  trustedOrigins: string[];
  baseURL: string;
}

export function createAuth(cfg: AuthConfig) {
  return betterAuth({
    secret: cfg.secret,
    baseURL: cfg.baseURL,
    trustedOrigins: cfg.trustedOrigins,
    database: drizzleAdapter(cfg.db, {
      provider: 'pg',
      usePlural: true,
    }),
    emailAndPassword: {
      enabled: true,
      // One operator, seeded from env at boot (OperatorSeedService).
      disableSignUp: true,
      minPasswordLength: 10,
    },
    session: {
      expiresIn: 60 * 60 * 24 * 7, // 7 days
      updateAge: 60 * 60 * 24, // refresh once per day
      cookieCache: { enabled: true, maxAge: 300 },
    },
    advanced: {
      database: {
        // The schema uses Postgres uuid columns; Better-Auth's default id
        // is a 32-char random string, not a valid uuid.
        generateId: () => crypto.randomUUID(),
      },
      defaultCookieAttributes: {
        secure: process.env.NODE_ENV === 'production',
        sameSite: 'lax',
      },
    },
  });
}

export type AuthInstance = ReturnType<typeof createAuth>;

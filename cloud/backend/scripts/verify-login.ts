// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * Diagnostic: sign in through Better-Auth's programmatic API to tell a wrong
 * stored password from a transport problem (proxy, cookie, CORS, base URL).
 *
 *   pnpm --filter @opennrplus/backend tsx:env scripts/verify-login.ts [email] [password]
 *
 * Defaults to OPERATOR_EMAIL / OPERATOR_PASSWORD from the env.
 */
import { createAuth } from '../src/auth/auth.instance.js';
import { env } from '../src/config/env.js';
import { createDb } from '../src/db/client.js';

const email = process.argv[2] ?? env.OPERATOR_EMAIL;
const password = process.argv[3] ?? env.OPERATOR_PASSWORD;

async function main() {
  if (!email || !password) {
    console.log('[verify] no email / password (args or OPERATOR_EMAIL / OPERATOR_PASSWORD)');
    process.exit(1);
  }
  const auth = createAuth({
    db: createDb(env.DATABASE_URL),
    secret: env.AUTH_SECRET,
    trustedOrigins: env.AUTH_TRUSTED_ORIGINS,
    baseURL: env.PUBLIC_URL,
  });
  try {
    const result = await auth.api.signInEmail({ body: { email, password } });
    console.log(
      result && 'user' in result && result.user
        ? `[verify] SUCCESS — ${email} signs in`
        : '[verify] UNEXPECTED — signInEmail returned no user',
    );
  } catch (err) {
    console.log(`[verify] FAIL — ${err instanceof Error ? err.message : String(err)}`);
  }
  process.exit(0);
}

main().catch((err) => {
  console.error('[verify] fatal:', err instanceof Error ? err.message : err);
  process.exit(1);
});

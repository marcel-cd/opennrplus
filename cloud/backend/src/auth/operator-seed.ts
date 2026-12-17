// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { AuthInstance } from './auth.instance.js';

export interface OperatorSeed {
  email: string;
  password: string;
  name: string;
}

export type SeedOutcome = 'created' | 'password_reset' | 'unchanged';

/**
 * Make the operator account match the env: create it if missing, reset
 * its password if it no longer verifies. Goes through Better-Auth's own
 * adapter and hasher, so sign-in checks against the same scheme. Sign-up
 * stays disabled; this is the only way an account comes to exist.
 */
export async function seedOperator(auth: AuthInstance, seed: OperatorSeed): Promise<SeedOutcome> {
  const ctx = await auth.$context;
  const email = seed.email.toLowerCase();
  const hash = await ctx.password.hash(seed.password);

  const found = await ctx.internalAdapter.findUserByEmail(email, { includeAccounts: true });
  if (!found) {
    const user = await ctx.internalAdapter.createUser(
      { email, name: seed.name, emailVerified: true },
      { method: 'admin' },
    );
    await ctx.internalAdapter.linkAccount({
      userId: user.id,
      providerId: 'credential',
      accountId: user.id,
      password: hash,
    });
    return 'created';
  }

  const credential = found.accounts.find((a) => a.providerId === 'credential');
  if (!credential) {
    await ctx.internalAdapter.linkAccount({
      userId: found.user.id,
      providerId: 'credential',
      accountId: found.user.id,
      password: hash,
    });
    return 'password_reset';
  }
  if (credential.password) {
    const same = await ctx.password.verify({ password: seed.password, hash: credential.password });
    if (same) return 'unchanged';
  }
  await ctx.internalAdapter.updatePassword(found.user.id, hash);
  return 'password_reset';
}

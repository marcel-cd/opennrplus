// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * True when `err` or anything in its `cause` chain carries Postgres error
 * `code`. Drizzle wraps pg errors in a DrizzleQueryError without `.code`.
 */
export function hasPgCode(err: unknown, code: string): boolean {
  let cur: unknown = err;
  for (let i = 0; cur && i < 8; i++) {
    if ((cur as { code?: string }).code === code) return true;
    cur = (cur as { cause?: unknown }).cause;
  }
  return false;
}

/**
 * The database's own word on a failed statement, for a log line. Drizzle's
 * message repeats the statement with its parameters: where one of them is a
 * secret, log this instead of `err.message`.
 */
export function pgMessage(err: unknown): string {
  let cur: unknown = err;
  for (let i = 0; cur && i < 8; i++) {
    const e = cur as { code?: unknown; message?: unknown; cause?: unknown };
    if (typeof e.code === 'string' && typeof e.message === 'string') {
      return `${e.code}: ${e.message}`;
    }
    cur = e.cause;
  }
  return 'no word from the database';
}

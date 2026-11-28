// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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

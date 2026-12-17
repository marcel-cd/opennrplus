// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { useCallback } from 'react';
import { LOCALE } from '../../lib/format.js';

/**
 * X-axis tick and tooltip label for ISO timestamps, in the browser's zone:
 * `2 Dec, 14:05`; a midnight (a day bucket) without the time. Anything
 * not ISO-shaped passes through.
 */
export function useXTickFormatter(): (value: unknown) => string {
  return useCallback((value: unknown) => {
    if (value === null || value === undefined) return '';
    if (typeof value !== 'string') return String(value);
    if (!/^\d{4}-\d{2}-\d{2}/.test(value)) return value;
    const d = new Date(value);
    if (Number.isNaN(d.getTime())) return value;
    const midnight = d.getHours() === 0 && d.getMinutes() === 0 && d.getSeconds() === 0;
    return d.toLocaleString(LOCALE, {
      month: 'short',
      day: 'numeric',
      ...(midnight ? {} : { hour: '2-digit', minute: '2-digit' }),
    });
  }, []);
}

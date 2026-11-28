// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { useCallback } from 'react';
import { useTranslation } from 'react-i18next';

// Every timestamp from the API is a UTC instant; it is shown in the
// browser's zone, in the UI language. 24-hour, day-first formats.
const DATE_LOCALE: Record<string, string> = { de: 'de-DE', en: 'en-GB' };

export function useDateLocale(): string {
  const { i18n } = useTranslation();
  return DATE_LOCALE[i18n.resolvedLanguage ?? 'de'] ?? 'de-DE';
}

export function useFormatDate() {
  const locale = useDateLocale();
  return useCallback(
    (value: Date | string | number, options?: Intl.DateTimeFormatOptions) =>
      new Date(value).toLocaleString(locale, options),
    [locale],
  );
}

/** Compact "12s ago" / "3d ago" for last-seen readouts; "—" for never. */
export function formatAgo(date: Date | string | null | undefined): string {
  if (!date) return '—';
  const ms = Date.now() - new Date(date).getTime();
  const s = Math.max(0, Math.floor(ms / 1000));
  if (s < 60) return `${s}s ago`;
  const m = Math.floor(s / 60);
  if (m < 60) return `${m}m ago`;
  const h = Math.floor(m / 60);
  if (h < 24) return `${h}h ago`;
  return `${Math.floor(h / 24)}d ago`;
}

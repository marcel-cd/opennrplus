// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// Every time from the API is a UTC instant, shown in the browser's zone,
// 24 hours, day first (English only).
export const LOCALE = 'en-GB';

export function fmtDateTime(v: Date | string | number | null | undefined): string {
  if (v == null) return '—';
  return new Date(v).toLocaleString(LOCALE, {
    day: 'numeric',
    month: 'short',
    hour: '2-digit',
    minute: '2-digit',
  });
}

/** When something ends by a clock that may have stood still: a time that has passed is not told. */
export function endText(at: Date | string | number, now = Date.now()): string {
  return new Date(at).getTime() > now ? `until ${fmtDateTime(at)} at the latest` : 'not over yet';
}

export function fmtDate(v: Date | string | number | null | undefined): string {
  if (v == null) return '—';
  return new Date(v).toLocaleDateString(LOCALE, {
    day: 'numeric',
    month: 'short',
    year: 'numeric',
  });
}

export function fmtTime(v: Date | string | number | null | undefined): string {
  if (v == null) return '—';
  return new Date(v).toLocaleTimeString(LOCALE, { hour: '2-digit', minute: '2-digit' });
}

/** "12 s ago" / "3 min ago" / "2 h ago" / "4 d ago"; "never". */
export function ago(v: Date | string | null | undefined): string {
  if (!v) return 'never';
  const s = Math.max(0, Math.floor((Date.now() - new Date(v).getTime()) / 1000));
  if (s < 60) return `${s} s ago`;
  const m = Math.floor(s / 60);
  if (m < 60) return `${m} min ago`;
  const h = Math.floor(m / 60);
  if (h < 48) return `${h} h ago`;
  return `${Math.floor(h / 24)} d ago`;
}

/** A duration in seconds in its largest unit: "45 s", "12 min", "3 h", "2 d". */
export function dur(s: number | null | undefined): string {
  if (s == null) return '—';
  if (s < 120) return `${Math.round(s)} s`;
  if (s < 7200) return `${Math.round(s / 60)} min`;
  if (s < 172800) return `${Math.round(s / 3600)} h`;
  return `${Math.round(s / 86400)} d`;
}

/** A Long RD ID as the stack logs it: 0x00000107. */
export function hex32(n: number | null | undefined): string {
  return n == null ? '—' : `0x${(n >>> 0).toString(16).toUpperCase().padStart(8, '0')}`;
}

/** A Short RD ID: 0xB0F5. */
export function hex16(n: number | null | undefined): string {
  return n == null ? '—' : `0x${(n & 0xffff).toString(16).toUpperCase().padStart(4, '0')}`;
}

/** "3263d2d66636fe5e…" as "3263 d2d6 6636 fe5e …": easier to compare by eye. */
export function groupHex(h: string): string {
  return h.match(/.{1,4}/g)?.join(' ') ?? h;
}

export function plural(n: number, one: string, many = `${one}s`): string {
  return `${n} ${n === 1 ? one : many}`;
}

/** 10 ms frames as time: 250 → "2.5 s". */
export function frames(n: number): string {
  const ms = n * 10;
  return ms < 1000 ? `${ms} ms` : `${+(ms / 1000).toFixed(2)} s`;
}

export function pct(x: number, digits = 2): string {
  return `${(x * 100).toFixed(digits)} %`;
}

/** Seconds as a countdown: 872 → "14:32", 3723 → "1:02:03". */
export function clock(s: number): string {
  const t = Math.max(0, Math.floor(s));
  const ss = String(t % 60).padStart(2, '0');
  const m = Math.floor(t / 60);
  return m < 60 ? `${m}:${ss}` : `${Math.floor(m / 60)}:${String(m % 60).padStart(2, '0')}:${ss}`;
}

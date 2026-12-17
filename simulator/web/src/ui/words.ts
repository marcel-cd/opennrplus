// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

// The engine's names in plain words, as the page says them.

import type { Kind, Link } from '../scenario/query';

export const LINK_WORDS: Record<Link, string> = {
  listen: 'always listening, a slot every second; may route',
  slot: 'a slot every second only; does not route',
  sleep: 'sleeping, a slot every 2.5 s; does not route',
};

export const LINK_SHORT: Record<Link, string> = {
  listen: 'listens, may route',
  slot: 'slot only',
  sleep: 'sleeps',
};

/** A kind for a list: its name and its link. */
export const kindLabel = (k: Kind) =>
  `${k.name} (${LINK_SHORT[k.link]}${k.builtin ? ', built in' : ''})`;

/** A node's kind as the page says it. */
export function nodeKindLabel(kind: string, ks: Kind[]): string {
  if (kind === 'sink') return 'gateway';
  if (kind === 'app') return 'your app (not in the page)';
  const k = ks.find((x) => x.name === kind);
  return k ? kindLabel(k) : `${kind} (no such kind)`;
}

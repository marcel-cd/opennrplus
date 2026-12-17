// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/** "3263d2d66636fe5e…" as "3263 d2d6 6636 fe5e …": easier to compare by eye. */
export function groupHex(h: string): string {
  return h.match(/.{1,4}/g)?.join(' ') ?? h;
}

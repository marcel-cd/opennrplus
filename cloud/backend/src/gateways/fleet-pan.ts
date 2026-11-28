// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * PAN values never allocated (the interim 802.15.4 fleet binding, kept
 * until task 3.2 replaces it with the OpenNR+ network ID):
 *   0x0000  "unset" sentinel
 *   0xCAFE  lab default PAN of a dev firmware build
 *   0xFFFE  IEEE reserved
 *   0xFFFF  broadcast
 */
export const RESERVED_PANS: ReadonlySet<number> = new Set<number>([0x0000, 0xcafe, 0xfffe, 0xffff]);

/** Allocation starts here; 0x0001..0x0fff stays free for ad-hoc test PANs. */
export const FIRST_ALLOCATABLE_PAN = 0x1000;

/** Highest PAN the allocator may hand out. */
export const LAST_ALLOCATABLE_PAN = 0xfffd;

/** The next PAN above `maxInUse` (null = none yet), skipping reserves. */
export function pickNextPan(maxInUse: number | null): number {
  let candidate = Math.max(maxInUse ?? 0, FIRST_ALLOCATABLE_PAN - 1) + 1;
  while (RESERVED_PANS.has(candidate)) candidate++;
  if (candidate > LAST_ALLOCATABLE_PAN) {
    throw new Error('PAN space exhausted — every fleet_pan up to 0xFFFD is taken');
  }
  return candidate;
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import type { Gateway } from '@opennrplus/shared';
import { plural } from './format.js';

/*
 * A gateway that runs a network with nodes does not let a cloud it found
 * in its LAN take it over: somebody at the gateway has to accept the cloud
 * (rule G1). What the operator is told until it has connected.
 */

/** Whether it was added with nodes of its own and waits for that yes. */
export function waitsToBeAccepted(g: Pick<Gateway, 'waitsWithNodes'>): boolean {
  return (g.waitsWithNodes ?? 0) > 0;
}

/** Why it waits. */
export function acceptReason(nodes: number): string {
  return `It runs a network with ${plural(nodes, 'node')}, so it takes this cloud only once somebody at the gateway accepts it.`;
}

/** What to do at the gateway, in order. */
export function acceptSteps(g: Pick<Gateway, 'cloudAddress'>): string[] {
  return [
    "Hold the gateway's button for 3 seconds: its setup page opens for 10 minutes.",
    g.cloudAddress
      ? `Open its setup page. Accept the cloud there only if the page shows this cloud's address, http://${g.cloudAddress}.`
      : "Open its setup page. Accept the cloud there only if the page shows this cloud's address.",
    'Press the button as many times as the page then says.',
  ];
}

/**
 * The page behind the link may be anybody's: nothing here is ever typed into it, and the
 * fingerprint tells whether it is this gateway's.
 */
export const ACCEPT_CARE =
  'Compare the fingerprint the page shows with the one here. It needs no pairing code and no password: enter none.';

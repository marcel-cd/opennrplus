// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a gateway becomes in the network when it is added
 * (doc/architecture.org J3, G1): the rules without a database. The
 * network lives in its gateway; the cloud has one network.
 */

/** Runs the network (owner), follows it, or is a new board of the owner (restore). */
export type AddRole = 'owner' | 'follower' | 'restore';

/**
 * - No gateway runs the cloud's network yet: this one becomes the one
 *   that does, with the network it brings (a new board too).
 * - One does: a gateway with nodes is not added (it runs a network of its
 *   own, and the cloud shows one); one without nodes follows the owner's,
 *   or, as the owner's new board, takes it over.
 * null: not added.
 */
export function addRole(
  ownerId: string | null,
  replacesId: string | null,
  networkNodes: number,
): AddRole | null {
  if (ownerId == null) return 'owner';
  if (networkNodes > 0) return null;
  return replacesId === ownerId ? 'restore' : 'follower';
}

/** Why a gateway is not added, for the operator. */
export function notAddedBecause(networkNodes: number): string {
  return (
    `This gateway runs its own network with ${networkNodes} node${networkNodes === 1 ? '' : 's'}, ` +
    'and this cloud has a network already: only a gateway without nodes joins it.'
  );
}

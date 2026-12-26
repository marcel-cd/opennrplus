// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a hello of a gateway that was added says about it: where it and
 * this cloud meet in the LAN, and whether it waits for somebody at the
 * gateway to accept this cloud (rule G1).
 */

import { GATEWAY_ONLINE_THRESHOLD_MS } from '@opennrplus/shared';
import type { GatewayRow } from '../db/schema/gateways.js';
import type { HelloInput } from './adding.hello.js';
import { lanAddressOf } from './adding.rules.js';

/** The gateway's address and this cloud's own, both in the LAN; null, null: it is elsewhere. */
export type Place = Pick<GatewayRow, 'lanAddress' | 'cloudAddress'>;

export function placeOf(h: {
  remoteIp?: string | null;
  direct: boolean;
  cloudAddress: string | null;
}): Place {
  const lanAddress = lanAddressOf(h.remoteIp, h.direct);
  return { lanAddress, cloudAddress: lanAddress ? h.cloudAddress : null };
}

/**
 * An added gateway says hello only without its certificate: it was
 * disconnected at the gateway, or reset. With nodes, and without a
 * pairing code, it takes its certificate again only after a yes there.
 * One that is online says no hello: that is an old one, played again.
 */
export function waitsAgain(
  gw: Pick<GatewayRow, 'lastSeenAt' | 'waitsWithNodes'>,
  h: Pick<HelloInput, 'networkNodes' | 'pairingCode'>,
  now = Date.now(),
): number | null {
  if (now - (gw.lastSeenAt?.getTime() ?? 0) < GATEWAY_ONLINE_THRESHOLD_MS) return gw.waitsWithNodes;
  return h.pairingCode === '' && h.networkNodes > 0 ? h.networkNodes : null;
}

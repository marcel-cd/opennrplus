// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A gateway's hello (rule G1): what it carries and what it is
 * answered with.
 */

import { X509Certificate } from 'node:crypto';
import type { GatewayRow } from '../db/schema/gateways.js';

export interface HelloInput {
  csrDer: Uint8Array;
  hwModel: number;
  firmware: string;
  pairingCode: string;
  /** The network it runs (J3): its Network ID and how many nodes it has; 0, 0: none. */
  networkId: number;
  networkNodes: number;
  /** The hello's random octets (16), signed into a REPLACED proof; empty: a firmware from before. */
  nonce: Uint8Array;
  /** The connection's own peer address, and whether it came without a proxy. */
  remoteIp: string | undefined;
  direct: boolean;
  /** This cloud's own end of the connection, `address:port`; never what the hello says. */
  cloudAddress: string | null;
}

export type HelloResult =
  | { state: 'pending' | 'refused' }
  | { state: 'added'; code: string; certDer: Uint8Array; validUntil: Date }
  /** A new board took its place and its network: the CA's proof (adding.replaced.ts). */
  | { state: 'replaced'; proof: Uint8Array };

/** The answer to an added gateway: its certificate; null where it has none. */
export function added(gw: GatewayRow | undefined): HelloResult | null {
  if (!gw?.certPem || !gw.certExpiresAt) return null;
  const certDer = new Uint8Array(new X509Certificate(gw.certPem).raw);
  return { state: 'added', code: gw.code, certDer, validUntil: gw.certExpiresAt };
}

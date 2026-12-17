// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { type MacConfig, macKnown } from '@opennrplus/shared';
import { onrp } from '@opennrplus/shared/proto';
import type { NetworkConfigRow, NetworkParams } from '../gateways/network.service.js';

/** What a gateway takes of its NetworkConfig (doc/architecture.org J3). */
export type NetworkRole = 'owner' | 'follower' | 'restore';

const ROLES: Record<NetworkRole, onrp.cloud.NetworkConfig.Role> = {
  owner: onrp.cloud.NetworkConfig.Role.OWNER,
  follower: onrp.cloud.NetworkConfig.Role.FOLLOWER,
  restore: onrp.cloud.NetworkConfig.Role.RESTORE,
};

/** The network for a follower or a new board: the owner's, with this gateway's place in it. */
export interface NetworkPart {
  params: NetworkParams;
  /** The gateway's own Long RD ID (the sink's; TS 103 636-4 4.2.3.2). */
  sinkLongRdId: number;
  /** The Long RD IDs it gives its nodes; null: none. */
  range: { first: number; last: number } | null;
}

/** The role of a gateway in the network row: the owner, its new board, or a follower. */
export function roleOf(
  gatewayId: string,
  owner: { ownerGatewayId: string | null; restoring: boolean },
  hasNetwork: boolean,
): NetworkRole {
  if (owner.ownerGatewayId !== gatewayId) return 'follower';
  // Nothing reported to restore: the new board runs its own.
  return owner.restoring && hasNetwork ? 'restore' : 'owner';
}

/**
 * What a gateway gets (onrp.cloud.NetworkConfig) by its role (J3):
 * - owner: it runs its own network — the settings (channel, MAC
 *   configuration, report interval) and the operator's requests for new
 *   keys (K2) only; no network field;
 * - follower: it runs the owner's — every field, its own sink and block;
 * - restore: a new board of the owner — the owner's network, its sink and
 *   block, to run as its own (and the requests, to take as counted).
 * The MAC configuration as onrp.cfg.MacConfig (rule C2), with its own
 * version (up only when it changes: a node gets settings only then).
 * `known`: the highest values its gateways report — a field the operator
 * stored that they no longer have (e.g. one now fixed) is not sent.
 * Channel and report interval only when the operator set them: else the
 * gateway's settings file's. Returns null for a follower or a new board
 * without a network to give.
 */
export function buildNetworkConfig(
  role: NetworkRole,
  config: NetworkConfigRow,
  now: Date,
  net: NetworkPart | null,
  known?: MacConfig | null,
  followers?: { count: number; away: number },
): onrp.cloud.INetworkConfig | null {
  if (role !== 'owner' && !net) return null;
  const mac = macKnown(config.mac, known ?? null);
  const settings: onrp.cloud.INetworkConfig = {
    version: config.version,
    role: ROLES[role],
    ...(config.channel != null ? { channel: config.channel } : {}),
    // The airtime sorted, so the same configuration gives the same bytes
    // (the fields go in the protobuf's order anyway).
    macConfig: {
      ...mac,
      // The owner counts the version itself and ignores this one; a
      // follower and a new board run the owner's number, the one its nodes
      // know (C2). The cloud's own count until the owner reported.
      version: config.settingsVersion ?? config.macVersion,
      ...(mac.airtime
        ? {
            airtime: [...mac.airtime].sort(
              (a, b) => (a.profile ?? 0) - (b.profile ?? 0) || (a.field ?? 0) - (b.field ?? 0),
            ),
          }
        : {}),
    },
    generatedAt: { seconds: Math.floor(now.getTime() / 1000), nanos: 0 },
    reportIntervalS: config.reportIntervalS ?? 0,
    // A follower starts no key change: it gets the owner's keys instead.
    ...(role !== 'follower' ? { rekeyRequests: config.rekeyRequests } : {}),
    // The owner holds a key change back while a follower is away (K2).
    ...(role === 'owner' && followers
      ? { followers: followers.count, followersAway: followers.away }
      : {}),
  };
  if (role === 'owner' || !net) return settings;
  const p = net.params;
  return {
    ...settings,
    networkId: p.networkId,
    macIntegrityKey: p.macIntegrityKey,
    macCipherKey: p.macCipherKey,
    // A key change: the pair above under its Key Index, a second one.
    keyIndex: p.keyIndex,
    ...(p.other
      ? {
          otherKey: {
            index: p.other.index,
            integrityKey: p.other.integrity,
            cipherKey: p.other.cipher,
          },
        }
      : {}),
    sinkLongRdId: net.sinkLongRdId,
    ...(p.joinKey ? { joinKey: p.joinKey } : {}),
    ...(net.range ? { longRdFirst: net.range.first, longRdLast: net.range.last } : {}),
  };
}

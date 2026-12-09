// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { type MacConfig, macKnown } from '@opennrplus/shared';
import type { onrp } from '@opennrplus/shared/proto';
import { blockRange } from '../gateways/join-network.js';
import type { NetworkConfigRow, NetworkParams } from '../gateways/network.service.js';

/** The join servers' part (plan 3.4c): the network's join key, the gateway's block. */
export interface JoinPart {
  joinKey: Uint8Array;
  block: number | null;
}

/**
 * What a gateway gets (onrp.cloud.NetworkConfig), from the network and its
 * own row. The MAC configuration as onrp.cfg.MacConfig (rule C2, plan
 * 4.5d-3a), with its own version (up only when it changes: a node gets
 * settings only then, plan 4.5d-3c). `known`: the highest values
 * its gateways report (plan 4.10b) — a field the operator stored that they
 * no longer have (e.g. one fixed since plan 4.10) is not sent. Channel and
 * report interval only when the operator set them: else the gateway's
 * settings file's.
 */
export function buildNetworkConfig(
  params: NetworkParams,
  config: NetworkConfigRow,
  sinkLongRdId: number,
  now: Date,
  join?: JoinPart,
  known?: MacConfig | null,
): onrp.cloud.INetworkConfig {
  const mac = macKnown(config.mac, known ?? null);
  const range = join?.block != null ? blockRange(join.block) : null;
  return {
    version: config.version,
    networkId: params.networkId,
    macIntegrityKey: params.macIntegrityKey,
    macCipherKey: params.macCipherKey,
    // The rekey (plan 5.5): the pair above under its Key Index, a second one.
    keyIndex: params.keyIndex,
    ...(params.other
      ? {
          otherKey: {
            index: params.other.index,
            integrityKey: params.other.integrity,
            cipherKey: params.other.cipher,
          },
        }
      : {}),
    sinkLongRdId,
    ...(config.channel != null ? { channel: config.channel } : {}),
    // The airtime sorted, so the same configuration gives the same bytes
    // (the fields go in the protobuf's order anyway).
    macConfig: {
      ...mac,
      version: config.macVersion,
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
    ...(join ? { joinKey: join.joinKey } : {}),
    ...(range ? { longRdFirst: range.first, longRdLast: range.last } : {}),
  };
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import type { onrp } from '@opennrplus/shared/proto';
import type { NetworkConfigRow, NetworkParams } from '../gateways/network.service.js';

/** What a gateway gets (onrp.cloud.NetworkConfig), from the network and its own row. */
export function buildNetworkConfig(
  params: NetworkParams,
  config: NetworkConfigRow,
  sinkLongRdId: number,
  now: Date,
): onrp.cloud.INetworkConfig {
  return {
    version: config.version,
    networkId: params.networkId,
    macIntegrityKey: params.macIntegrityKey,
    macCipherKey: params.macCipherKey,
    sinkLongRdId,
    channel: config.channel,
    // Sorted, so the same configuration gives the same bytes.
    mac: Object.keys(config.mac)
      .sort()
      .map((key) => ({ key, value: config.mac[key] })),
    generatedAt: { seconds: Math.floor(now.getTime() / 1000), nanos: 0 },
  };
}

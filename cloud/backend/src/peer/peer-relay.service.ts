// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  Inject,
  Injectable,
  Logger,
  type OnModuleDestroy,
  type OnModuleInit,
} from '@nestjs/common';
import type { DecodedUplink } from '@opennrplus/shared/mqtt/encoding';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { gatewaysByIds, servingByLongRdId } from './peer-lookup.js';
import { PeerRelay } from './peer-relay.js';

/** How often what is held is looked at: over ones dropped, a gateway that is back served. */
export const PEER_SWEEP_MS = 5_000;

/**
 * The cloud's part of node to node (rule D2, doc/cloud/peer.org): what a
 * gateway publishes on `tb/<gw>/gw/peer` goes to the gateway that serves
 * the other end on `tb/<gw>/peer/cmd` (PeerRelay); what is held for a
 * gateway that is away goes out when it is online again.
 */
@Injectable()
export class PeerRelayService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('PeerRelay');
  private readonly relay: PeerRelay;
  private timer: NodeJS.Timeout | null = null;

  constructor(
    @Inject(DB) db: Db,
    @Inject(MqttPublisherService) publisher: MqttPublisherService,
    @Inject(GatewaysService) private readonly gateways: GatewaysService,
  ) {
    this.relay = new PeerRelay({
      serving: (longRdId) => servingByLongRdId(db, longRdId),
      gateways: (ids) => gatewaysByIds(db, ids),
      publish: (gatewayCode, out) => publisher.publishPeer(gatewayCode, out),
      log: this.log,
    });
  }

  onModuleInit(): void {
    // A gateway just added has nothing held for it yet.
    this.gateways.addLifecycleListener({
      enrolled: () => {},
      online: (id) => this.relay.flush(id),
    });
    this.timer = setInterval(() => {
      this.relay
        .sweep()
        .catch((err) => this.log.warn(`peer sweep failed: ${(err as Error).message}`));
    }, PEER_SWEEP_MS);
    this.timer.unref?.();
  }

  onModuleDestroy(): void {
    if (this.timer) clearInterval(this.timer);
    this.timer = null;
  }

  /** An uplink on `tb/<gw>/gw/peer` from the gateway `gatewayCode` (checked by the ingress). */
  async handle(gatewayCode: string, decoded: DecodedUplink): Promise<void> {
    if (decoded.kind === 'gw/peer-message') await this.relay.message(decoded.data, gatewayCode);
    else if (decoded.kind === 'gw/peer-word') await this.relay.word(decoded.data, gatewayCode);
  }
}

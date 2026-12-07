// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { hostname } from 'node:os';
import { Injectable, Logger, type OnModuleDestroy, type OnModuleInit } from '@nestjs/common';
import { Bonjour, type Service } from 'bonjour-service';
import { env } from '../config/env.js';

/**
 * The cloud announces itself in its LAN (rule G1, plan 2.7): DNS-SD
 * service `_opennrplus._tcp` on the backend's port, with the path of its
 * API. A gateway without a cloud looks for it and says hello there
 * (adding.service.ts). Off for a cloud that is not in its gateways' LAN
 * (GATEWAY_LAN_ANNOUNCE=false); a container needs the host's network for
 * it to be heard.
 */
@Injectable()
export class LanAnnounceService implements OnModuleInit, OnModuleDestroy {
  private readonly log = new Logger('LanAnnounce');
  private bonjour: Bonjour | null = null;
  private service: Service | null = null;

  onModuleInit(): void {
    if (!env.GATEWAY_LAN_ANNOUNCE || !env.GATEWAY_LAN_ADDING) return;
    try {
      this.bonjour = new Bonjour();
      this.service = this.bonjour.publish({
        name: 'OpenNR+ cloud',
        type: 'opennrplus',
        protocol: 'tcp',
        port: env.BACKEND_PORT,
        // An mDNS host name ends in .local; the system's often does not.
        host: `${hostname().split('.')[0]}.local`,
        txt: { path: '/api', v: '1' },
      });
      this.service.on('error', (err: Error) => this.log.warn(`announce: ${err.message}`));
      this.log.log(`announced in the LAN: _opennrplus._tcp, port ${env.BACKEND_PORT}`);
    } catch (err) {
      // No multicast here (a container without the host's network): the
      // pairing code still works.
      this.log.warn(`not announced in the LAN: ${(err as Error).message}`);
    }
  }

  async onModuleDestroy(): Promise<void> {
    await new Promise<void>((resolve) => {
      if (!this.bonjour) return resolve();
      this.bonjour.unpublishAll(() => {
        this.bonjour?.destroy();
        resolve();
      });
    });
  }
}

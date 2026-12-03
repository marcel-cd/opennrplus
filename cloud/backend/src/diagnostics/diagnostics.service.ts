// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, type OnModuleInit } from '@nestjs/common';
import {
  DIAG_INTERVAL_DEFAULT_S,
  DIAG_INTERVAL_KEY,
  type DiagnosticsChange,
  type DiagnosticsState,
  type DiagUplink,
} from '@opennrplus/shared';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { network } from '../db/schema/network.js';
import { GatewayAuditService } from '../gateways/audit.service.js';
import { SettingsService } from '../gateways/settings.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { DiagLiveStore } from './diag-live.js';
import { DiagTell } from './diag-tell.js';

/**
 * Diagnostics On / Off, live only (plan 6.3b; the user 2026-12-03). The
 * switch and the operator's interval live in the network row (on stays on
 * over a backend restart); the rounds only in memory (DiagLiveStore),
 * pushed to the UI as they come. Who is told what and when: DiagTell.
 */
@Injectable()
export class DiagnosticsService implements OnModuleInit {
  private readonly log = new Logger('Diagnostics');
  private on = false;
  private intervalSet: number | null = null;
  private fileIntervalS: number | null = null;
  private readonly live = new DiagLiveStore();

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(DiagTell) private readonly tell: DiagTell,
    @Inject(GatewayAuditService) private readonly audit: GatewayAuditService,
    @Inject(SettingsService) private readonly settings: SettingsService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  async onModuleInit(): Promise<void> {
    const [row] = await this.db
      .select({ on: network.diagOn, iv: network.diagIntervalS })
      .from(network)
      .limit(1);
    this.on = row?.on ?? false;
    this.intervalSet = row?.iv ?? null;
    await this.settingsChanged();
  }

  /** The interval in use: the operator's, else the file's, else 30 s. */
  intervalS(): number {
    return this.intervalSet ?? this.fileIntervalS ?? DIAG_INTERVAL_DEFAULT_S;
  }

  /** A gateway reported its settings: the file's interval may differ. */
  async settingsChanged(): Promise<void> {
    const v = await this.settings.view().catch(() => null);
    this.fileIntervalS = v?.app.find((k) => k.name === DIAG_INTERVAL_KEY)?.value ?? null;
  }

  async change(c: DiagnosticsChange, actorUserId: string): Promise<void> {
    const before = this.intervalS();
    const turn = c.on !== undefined && c.on !== this.on;
    if (c.intervalS !== undefined) this.intervalSet = c.intervalS;
    if (turn) this.on = c.on === true;
    await this.db
      .update(network)
      .set({ diagOn: this.on, diagIntervalS: this.intervalSet, updatedAt: new Date() })
      .where(eq(network.singleton, 1));
    if (turn) {
      this.live.clear();
      await this.tell.all(this.on, this.intervalS());
      await this.audit.record({
        gatewayId: null,
        event: this.on ? 'diagnostics_started' : 'diagnostics_stopped',
        detail: { intervalS: this.intervalS(), actorUserId },
      });
      this.log.log(this.on ? `diagnostics on, every ${this.intervalS()} s` : 'diagnostics off');
    } else if (this.on && this.intervalS() !== before) {
      await this.tell.all(true, this.intervalS());
    }
    this.realtime.publishCacheInvalidate(['diagnostics']);
  }

  state(): DiagnosticsState {
    return {
      on: this.on,
      intervalS: this.intervalS(),
      intervalSet: this.intervalSet,
      live: this.on ? this.live.list() : [],
    };
  }

  /** A Report from a gateway (`deviceId` null) or a node. */
  report(d: DiagUplink, gw: { id: string; code: string }, node: NodeRef | null): void {
    if (!this.on) {
      // Its Off got lost: tell it again (at most every few rounds).
      if (node) this.tell.node(node.id, gw.code, node.eui64Hex, false, this.intervalS());
      else this.tell.gateway(gw.id, gw.code, false, this.intervalS());
      return;
    }
    this.tell.heard(node ? `dev:${node.id}` : `gw:${gw.id}`);
    const e = this.live.apply(d, gw.id, node?.id ?? null);
    this.realtime.publishDiagLive(e);
  }

  /** A gateway's status: tell it if it needs it. */
  seenGateway(id: string, code: string): void {
    if (this.on) this.tell.gatewayIfDue(id, code, this.intervalS());
  }

  /** A node's uplink through `gatewayCode`: tell it if it needs it. */
  seenNode(deviceId: string, gatewayCode: string, eui64Hex: string): void {
    if (this.on) this.tell.nodeIfDue(deviceId, gatewayCode, eui64Hex, this.intervalS());
  }
}

export interface NodeRef {
  id: string;
  eui64Hex: string;
}

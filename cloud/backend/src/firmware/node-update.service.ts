// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { NodeUpdateUplink } from '@opennrplus/shared';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { nodeUpdates } from '../db/schema/node-updates.js';
import { toDevice } from '../devices/device-view.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { notItsFile } from './update-nodes.js';
import { UpdateQueueService } from './update-queue.service.js';

/** A node's word on the update (NodeUpdateReport): kept per node, the page told. */
@Injectable()
export class NodeUpdateService {
  private readonly log = new Logger('NodeUpdate');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
    @Inject(UpdateQueueService) private readonly queue: UpdateQueueService,
  ) {}

  async onReport(deviceId: string, r: NodeUpdateUplink): Promise<void> {
    const row = {
      deviceId,
      processId: r.processId,
      imageId: r.imageId,
      state: r.state,
      percent: r.percent,
      forThisNode: r.forThisNode,
      headerRead: r.headerRead,
      reason: r.reason ?? null,
      at: new Date(),
    };
    await this.db
      .insert(nodeUpdates)
      .values(row)
      .onConflictDoUpdate({ target: nodeUpdates.deviceId, set: row });
    if (r.state !== 'receiving') {
      this.log.log(`device ${deviceId}: update ${r.state}${r.reason ? ` (${r.reason})` : ''}`);
    }
    if (r.state === 'installing') await this.restarts(deviceId, row.at);
    this.realtime.publishCacheInvalidate(['updates']);
    // It may be the last node the update waited for: it has the file, it
    // failed, or the file is not its own.
    const fetching = r.state === 'receiving' || r.state === 'waiting';
    if (!fetching || notItsFile(row)) await this.queue.check();
  }

  /** It restarts now: offline until its first word after the restart. */
  private async restarts(deviceId: string, at: Date): Promise<void> {
    const [updated] = await this.db
      .update(devices)
      .set({ offlineSince: at, updatedAt: at })
      .where(eq(devices.id, deviceId))
      .returning();
    if (updated) this.realtime.publishDeviceUpdate(toDevice(updated));
  }
}

// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger } from '@nestjs/common';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { UpdateControlService } from './update-control.service.js';
import { nodeRows, queueNodes } from './update-nodes.js';
import { queueStep, queueWaits } from './update-queue.js';

/**
 * An update for several hardware models goes on by itself: the
 * network carries one file at a time, so the files are brought and
 * installed one after the other. The decision is `queueStep`
 * (update-queue.ts); this reads what it needs and does what it says.
 */
@Injectable()
export class UpdateQueueService {
  private readonly log = new Logger('UpdateQueue');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(UpdateControlService) private readonly control: UpdateControlService,
  ) {}

  /**
   * Called when a node reported on the update or named the version it
   * runs. A failure here is logged: the node's report is stored already.
   */
  async check(): Promise<void> {
    try {
      await this.control.exclusive(() => this.step());
    } catch (err) {
      this.log.error(`update queue: ${(err as Error).message}`);
    }
  }

  private async step(): Promise<void> {
    const r = await this.control.row();
    if (!r?.firmwareId) return;
    // Most reports come while nothing can follow: do not read the nodes then.
    if (!queueWaits(r, r.queue.length)) return;
    const file = await this.control.head(r.firmwareId);
    const queue = await this.control.heads(r.queue);
    const nodes = queueNodes(await nodeRows(this.db), { ...file, processId: r.processId });
    const step = queueStep({ action: r.action, autoInstall: r.autoInstall, file, queue, nodes });
    if (step.kind === 'install') {
      await this.control.takeIntoUse(r);
    } else if (step.kind === 'next') {
      const next = queue.find((f) => f.id === step.firmwareId);
      if (next) await this.control.bring(next, r, step.queue, r.autoInstall);
    } else if (step.kind === 'drop') {
      await this.control.write({ ...r, queue: [] });
    }
  }
}

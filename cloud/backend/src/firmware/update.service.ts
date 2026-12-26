// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  ConflictException,
  Inject,
  Injectable,
  Logger,
  NotFoundException,
  type OnApplicationBootstrap,
} from '@nestjs/common';
import { HW_MODELS_BY_CODE, type UpdateStatus } from '@opennrplus/shared';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { UpdateControlService } from './update-control.service.js';
import { gatewayUpdateFiles } from './update-gateways.js';
import { offersFile } from './update-in-effect.js';
import { allDone, nodeRows, updateNodes } from './update-nodes.js';
import { BRING, NONE, nodesToUpdate } from './update-queue.js';
import { UpdateQueueService } from './update-queue.service.js';

const modelName = (code: number) => HW_MODELS_BY_CODE[code]?.description ?? `model ${code}`;

/**
 * The node update in the network (doc/node/update.org), in two
 * steps: start brings the file to every node (the gateways get it, the
 * control element says "distribute"); install, once every node of the
 * file's model has it, says "take into use". A router that installed while
 * its children still pull from it would cut them off. An update with files
 * for several hardware models runs them one after the other: the network
 * carries one file at a time (update-queue.service.ts goes on to the next).
 */
@Injectable()
export class UpdateService implements OnApplicationBootstrap {
  private readonly log = new Logger('Update');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(UpdateControlService) private readonly control: UpdateControlService,
    @Inject(GatewaysService) private readonly gatewaysSvc: GatewaysService,
    @Inject(UpdateQueueService) private readonly queue: UpdateQueueService,
  ) {}

  async onApplicationBootstrap(): Promise<void> {
    this.gatewaysSvc.addLifecycleListener({
      enrolled: (id) => this.control.toGateway(id),
      online: () => undefined, // the control is retained, the file is in its flash
    });
    try {
      await this.control.exclusive(() => this.control.tellAll());
    } catch (err) {
      this.log.error(`an update without its file not ended: ${(err as Error).message}`);
    }
  }

  /**
   * Step 1: the first file to every gateway, every node told to fetch it;
   * the other files wait for their turn, in the order given. A file whose
   * nodes all run its version already is left out.
   */
  async start(firmwareIds: string[]): Promise<UpdateStatus> {
    await this.control.exclusive(async () => {
      const prev = await this.control.row();
      // A done update stays in effect until the next one replaces it.
      if (offersFile(prev) && (await this.status()).step !== 'done') {
        throw new ConflictException('an update is running: stop it first');
      }
      const ids = [...new Set(firmwareIds)];
      const files = await this.control.heads(ids);
      if (files.length !== ids.length) throw new NotFoundException('no such update file');
      const nodes = await this.db
        .select({ hwModel: devices.hwModel, firmware: devices.firmware })
        .from(devices);
      for (const f of files) {
        // A node's store holds one file: a second one for its model would replace the first.
        if (files.some((o) => o !== f && o.hwModel === f.hwModel)) {
          throw new BadRequestException(`more than one file for ${modelName(f.hwModel)}`);
        }
        if (!nodes.some((n) => n.hwModel === f.hwModel)) {
          throw new BadRequestException(`no ${modelName(f.hwModel)} node in the network`);
        }
      }
      const [first, ...rest] = files.filter((f) => nodesToUpdate(f, nodes).length > 0);
      if (!first) {
        const [only] = files;
        throw new BadRequestException(
          files.length === 1 && only
            ? `every node of this model runs ${only.version} already`
            : 'every node of these models runs its version already',
        );
      }
      await this.control.bring(
        first,
        prev,
        rest.map((f) => f.id),
        false,
      );
    });
    return this.status();
  }

  /**
   * Step 2: every node of the file's model has it — take it into use. The
   * files that follow are installed without asking from here on. A node
   * whose report says the file is not its own is not asked for; with
   * `evenIfMissing` the nodes without the file are left out, and the next
   * file starts once the nodes that hold it installed (update-queue.ts).
   */
  async install(evenIfMissing: boolean): Promise<UpdateStatus> {
    await this.control.exclusive(async () => {
      const prev = await this.control.row();
      if (!prev?.firmwareId || prev.action !== BRING) {
        throw new ConflictException('no update is bringing a file to the nodes');
      }
      // A node that runs the version already needs nothing.
      const { version } = await this.control.head(prev.firmwareId);
      const todo = (await this.status()).nodes.filter(
        (n) => !n.passesOn && !n.notItsFile && n.firmware !== version,
      );
      if (todo.length === 0) {
        throw new BadRequestException(`every node runs ${version} already: nothing to install`);
      }
      const missing = todo.filter((n) => n.state !== 'has_file');
      if (missing.length && !evenIfMissing) {
        throw new BadRequestException(
          `${missing.length === 1 ? '1 node does' : `${missing.length} nodes do`} not have the file yet: ${missing.map((n) => n.name).join(', ')}`,
        );
      }
      await this.control.takeIntoUse(prev);
    });
    // No node holds the file (all left out): the next file starts now.
    await this.queue.check();
    return this.status();
  }

  /**
   * Stop: the nodes drop what they did not take into use yet, no file
   * follows; a done update no longer goes to nodes that join later.
   */
  async stop(): Promise<UpdateStatus> {
    await this.control.exclusive(async () => {
      const prev = await this.control.row();
      if (prev) await this.control.end(prev);
    });
    return this.status();
  }

  /** Where the update stands: the step, each node, each gateway, what follows. */
  async status(): Promise<UpdateStatus> {
    const r = await this.control.row();
    const f = r?.firmwareId ? await this.control.head(r.firmwareId) : null;
    const current = r && f ? { ...f, processId: r.processId } : null;
    const nodes = updateNodes(await nodeRows(this.db), current);
    const running = r != null && f != null && r.action !== NONE;
    const next = running ? await this.control.heads(r.queue) : [];
    const step = !r?.firmwareId
      ? 'none'
      : r.action === BRING
        ? 'bringing'
        : r.action === NONE
          ? 'stopped'
          : f && r.queue.length === 0 && allDone(nodes, f.version)
            ? 'done'
            : 'installing';
    return {
      step,
      firmwareId: r?.firmwareId ?? null,
      processId: r?.processId ?? 0,
      since: r?.updatedAt ?? null,
      nodes: f && HW_MODELS_BY_CODE[f.hwModel] ? nodes : [],
      gateways: await gatewayUpdateFiles(this.db),
      next: next.map((q) => ({ firmwareId: q.id, version: q.version, hwModel: q.hwModel })),
      autoInstall: running && r.autoInstall,
    };
  }
}

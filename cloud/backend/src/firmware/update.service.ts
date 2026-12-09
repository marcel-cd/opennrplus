// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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
import { HW_MODELS_BY_CODE, type UpdateNode, type UpdateStatus } from '@opennrplus/shared';
import { eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { devices } from '../db/schema/devices.js';
import { firmwareImages } from '../db/schema/firmware-images.js';
import { gateways } from '../db/schema/gateways.js';
import { nodeUpdates } from '../db/schema/node-updates.js';
import { type UpdateControlRow, updateControl } from '../db/schema/update-control.js';
import { GatewaysService } from '../gateways/gateways.service.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { gatewayUpdateFiles } from './update-gateways.js';

/** TS 103 874-4 Annex A actions. */
const NONE = 0;
const BRING = 1; // distribute, do not take into use
const INSTALL = 2; // distribute and take into use

/**
 * The node update in the network (plan 7.1c, doc/node/update.org), in two
 * steps: start brings the file to every node (the gateways get it, the
 * control element says "distribute"); install, once every node of the
 * file's model has it, says "take into use". A router that installed while
 * its children still pull from it would cut them off. The control element
 * goes retained to every gateway's CDD; a gateway added later gets it and,
 * while an update runs, the file.
 */
@Injectable()
export class UpdateService implements OnApplicationBootstrap {
  private readonly log = new Logger('Update');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(GatewaysService) private readonly gatewaysSvc: GatewaysService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  onApplicationBootstrap(): void {
    this.gatewaysSvc.addLifecycleListener({
      enrolled: (id) => this.toGateway(id),
      online: () => undefined, // the control is retained, the file is in its flash
    });
  }

  private async control(): Promise<UpdateControlRow | null> {
    const [r] = await this.db.select().from(updateControl).where(eq(updateControl.id, 1));
    return r ?? null;
  }

  private async file(id: string) {
    const [f] = await this.db.select().from(firmwareImages).where(eq(firmwareImages.id, id));
    if (!f) throw new NotFoundException('no such update file');
    return f;
  }

  private async codes(gatewayId?: string): Promise<string[]> {
    const rows = await this.db
      .select({ code: gateways.code })
      .from(gateways)
      .where(gatewayId ? eq(gateways.id, gatewayId) : undefined);
    return rows.map((r) => r.code);
  }

  /** Step 1: the file to every gateway, every node told to fetch it (a new process). */
  async start(firmwareId: string): Promise<UpdateStatus> {
    const f = await this.file(firmwareId);
    const prev = await this.control();
    if (prev && (prev.action === BRING || prev.action === INSTALL)) {
      throw new ConflictException('an update is running: stop it first');
    }
    const of = await this.db
      .select({ firmware: devices.firmware })
      .from(devices)
      .where(eq(devices.hwModel, f.hwModel));
    if (of.length === 0) throw new BadRequestException('no node of this model in the network');
    if (of.every((d) => d.firmware === f.version)) {
      throw new BadRequestException(`every node of this model runs ${f.version} already`);
    }
    const row = await this.write({
      firmwareId,
      processId: ((prev?.processId ?? -1) + 1) % 256,
      action: BRING,
    });
    const codes = await this.codes();
    for (const code of codes) this.publisher.publishUpdateFile(code, Buffer.from(f.data));
    await this.publishAll(row);
    this.log.log(`update ${f.version} (model ${f.hwModel}) started: ${codes.length} gateway(s)`);
    return this.status();
  }

  /** Step 2: every node of the file's model has it — take it into use. */
  async install(evenIfMissing: boolean): Promise<UpdateStatus> {
    const prev = await this.control();
    if (!prev?.firmwareId || prev.action !== BRING) {
      throw new ConflictException('no update is bringing a file to the nodes');
    }
    // A node that runs the version already needs nothing.
    const version = (await this.file(prev.firmwareId)).version;
    const todo = (await this.status()).nodes.filter((n) => !n.passesOn && n.firmware !== version);
    if (todo.length === 0) {
      throw new BadRequestException(`every node runs ${version} already: nothing to install`);
    }
    const missing = todo.filter((n) => n.state !== 'has_file');
    if (missing.length && !evenIfMissing) {
      throw new BadRequestException(
        `${missing.length === 1 ? '1 node does' : `${missing.length} nodes do`} not have the file yet: ${missing.map((n) => n.name).join(', ')}`,
      );
    }
    await this.publishAll(await this.write({ ...prev, action: INSTALL }));
    this.log.log(`update process ${prev.processId}: install`);
    return this.status();
  }

  /** Stop: the nodes drop what they did not take into use yet. */
  async stop(): Promise<UpdateStatus> {
    const prev = await this.control();
    if (prev?.firmwareId) await this.publishAll(await this.write({ ...prev, action: NONE }));
    return this.status();
  }

  private async write(v: { firmwareId: string | null; processId: number; action: number }) {
    const values = { id: 1, ...v, delayUnit: 0, delay: 0, updatedAt: new Date() };
    const [r] = await this.db
      .insert(updateControl)
      .values(values)
      .onConflictDoUpdate({ target: updateControl.id, set: values })
      .returning();
    if (!r) throw new Error('update control not stored');
    this.realtime.publishCacheInvalidate(['updates']);
    return r;
  }

  private async publishAll(r: UpdateControlRow): Promise<void> {
    for (const code of await this.codes()) await this.publish(code, r);
  }

  private async publish(code: string, r: UpdateControlRow): Promise<void> {
    if (!r.firmwareId) return;
    const f = await this.file(r.firmwareId);
    this.publisher.publishUpdateControl(code, {
      processId: r.processId,
      imageId: f.imageId,
      length: f.size - 24, // the file's Length field: after its 24-octet header (4.2)
      action: r.action,
      delayUnit: r.delayUnit,
      delay: r.delay,
    });
  }

  /** A gateway added: the file (while an update runs) and the control. */
  private async toGateway(gatewayId: string): Promise<void> {
    const r = await this.control();
    const [code] = await this.codes(gatewayId);
    if (!r?.firmwareId || !code) return;
    if (r.action !== NONE) {
      this.publisher.publishUpdateFile(code, Buffer.from((await this.file(r.firmwareId)).data));
    }
    await this.publish(code, r);
  }

  /** Where the update stands: the step, each node, each gateway. */
  async status(): Promise<UpdateStatus> {
    const r = await this.control();
    const f = r?.firmwareId ? await this.file(r.firmwareId) : null;
    const rows = await this.db
      .select({ d: devices, u: nodeUpdates })
      .from(devices)
      .leftJoin(nodeUpdates, eq(nodeUpdates.deviceId, devices.id));
    const nodes: UpdateNode[] = [];
    for (const { d, u } of rows) {
      const current = u && r && u.processId === r.processId && f && u.imageId === f.imageId;
      const mine = f != null && d.hwModel === f.hwModel;
      // Another model's node is listed only while it passes the file on to
      // its children: it holds it, or receives it (past its first block —
      // a node without children leaves after that one).
      const passes =
        current &&
        !u.forThisNode &&
        (u.state === 'has_file' || (u.state === 'receiving' && u.percent > 0));
      if (!mine && !passes) continue;
      nodes.push({
        deviceId: d.id,
        name: d.name ?? d.code,
        hwModel: d.hwModel,
        firmware: d.firmware,
        state: current ? (u.state as UpdateNode['state']) : null,
        percent: current ? u.percent : 0,
        passesOn: !mine,
        reason: current ? u.reason : null,
        at: current ? u.at : null,
        seenAt: d.lastSeenAt ?? null,
      });
    }
    nodes.sort((a, b) => Number(a.passesOn) - Number(b.passesOn) || a.name.localeCompare(b.name));
    const step = !r?.firmwareId
      ? 'none'
      : r.action === BRING
        ? 'bringing'
        : r.action === NONE
          ? 'stopped'
          : 'installing';
    return {
      step,
      firmwareId: r?.firmwareId ?? null,
      processId: r?.processId ?? 0,
      since: r?.updatedAt ?? null,
      nodes: f && HW_MODELS_BY_CODE[f.hwModel] ? nodes : [],
      gateways: await gatewayUpdateFiles(this.db),
    };
  }
}

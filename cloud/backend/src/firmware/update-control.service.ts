// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import { Inject, Injectable, Logger, NotFoundException } from '@nestjs/common';
import { eq, inArray } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type FirmwareImageRow, firmwareImages } from '../db/schema/firmware-images.js';
import { gateways } from '../db/schema/gateways.js';
import { type UpdateControlRow, updateControl } from '../db/schema/update-control.js';
import { MqttPublisherService } from '../ingress/mqtt-publisher.service.js';
import { RealtimeGateway } from '../realtime/realtime.gateway.js';
import { offersFile } from './update-in-effect.js';
import { BRING, INSTALL, NONE } from './update-queue.js';

/** An update file without its bytes. */
export type UpdateFileHead = Pick<
  FirmwareImageRow,
  'id' | 'hwModel' | 'version' | 'imageId' | 'size'
>;

const head = {
  id: firmwareImages.id,
  hwModel: firmwareImages.hwModel,
  version: firmwareImages.version,
  imageId: firmwareImages.imageId,
  size: firmwareImages.size,
};

type ControlValues = Pick<
  UpdateControlRow,
  'firmwareId' | 'processId' | 'action' | 'queue' | 'autoInstall'
>;

/**
 * The update control row and its way to the gateways: the
 * control element goes retained to every gateway's CDD, the current file
 * to every gateway's flash. The operator's actions (update.service.ts) and
 * the queue (update-queue.service.ts) both change the update through here.
 */
@Injectable()
export class UpdateControlService {
  private readonly log = new Logger('Update');
  private last: Promise<unknown> = Promise.resolve();

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(MqttPublisherService) private readonly publisher: MqttPublisherService,
    @Inject(RealtimeGateway) private readonly realtime: RealtimeGateway,
  ) {}

  /**
   * One change of the update at a time: two node reports that arrive
   * together would otherwise both start the next file.
   */
  exclusive<T>(fn: () => Promise<T>): Promise<T> {
    const run = this.last.then(fn);
    this.last = run.catch(() => undefined);
    return run;
  }

  async row(): Promise<UpdateControlRow | null> {
    const [r] = await this.db.select().from(updateControl).where(eq(updateControl.id, 1));
    return r ?? null;
  }

  async head(id: string): Promise<UpdateFileHead> {
    const [f] = await this.db.select(head).from(firmwareImages).where(eq(firmwareImages.id, id));
    if (!f) throw new NotFoundException('no such update file');
    return f;
  }

  /** The files of these ids that are still stored, in the order given. */
  async heads(ids: string[]): Promise<UpdateFileHead[]> {
    if (ids.length === 0) return [];
    const rows = await this.db
      .select(head)
      .from(firmwareImages)
      .where(inArray(firmwareImages.id, ids));
    return ids.flatMap((id) => rows.find((f) => f.id === id) ?? []);
  }

  private async data(id: string): Promise<Buffer> {
    const [f] = await this.db
      .select({ data: firmwareImages.data })
      .from(firmwareImages)
      .where(eq(firmwareImages.id, id));
    if (!f) throw new NotFoundException('no such update file');
    return Buffer.from(f.data);
  }

  private async codes(gatewayId?: string): Promise<string[]> {
    const rows = await this.db
      .select({ code: gateways.code })
      .from(gateways)
      .where(gatewayId ? eq(gateways.id, gatewayId) : undefined);
    return rows.map((r) => r.code);
  }

  async write(v: ControlValues): Promise<UpdateControlRow> {
    const values = {
      id: 1,
      firmwareId: v.firmwareId,
      processId: v.processId,
      action: v.action,
      queue: v.queue,
      autoInstall: v.autoInstall,
      updatedAt: new Date(),
    };
    const [r] = await this.db
      .insert(updateControl)
      .values(values)
      .onConflictDoUpdate({ target: updateControl.id, set: values })
      .returning();
    if (!r) throw new Error('update control not stored');
    this.realtime.publishCacheInvalidate(['updates']);
    return r;
  }

  /**
   * A file's turn (a new process): the file to every gateway, every node
   * told to fetch it. `queue` holds the files that follow it.
   */
  async bring(
    f: UpdateFileHead,
    prev: UpdateControlRow | null,
    queue: string[],
    autoInstall: boolean,
  ): Promise<UpdateControlRow> {
    const row = await this.write({
      firmwareId: f.id,
      processId: ((prev?.processId ?? -1) + 1) % 256,
      action: BRING,
      queue,
      autoInstall,
    });
    const data = await this.data(f.id);
    const codes = await this.codes();
    for (const code of codes) this.publisher.publishUpdateFile(code, data);
    await this.publishAll(row);
    this.log.log(
      `update ${f.version} (model ${f.hwModel}) started: ${codes.length} gateway(s), ${queue.length} file(s) follow`,
    );
    return row;
  }

  /**
   * The nodes take the current file into use. From the first install on,
   * the files that follow are installed without asking.
   */
  async takeIntoUse(prev: UpdateControlRow): Promise<UpdateControlRow> {
    const row = await this.write({ ...prev, action: INSTALL, autoInstall: true });
    await this.publishAll(row);
    this.log.log(`update process ${row.processId}: install`);
    return row;
  }

  /** The nodes drop what they did not take into use yet; nothing follows. */
  async end(prev: UpdateControlRow): Promise<void> {
    await this.publishAll(
      await this.write({ ...prev, action: NONE, queue: [], autoInstall: false }),
    );
  }

  /**
   * At the backend's start every gateway is told the update as it stands:
   * its retained control may be older than the row (the backend ended
   * between the two). One that knows it already ignores the message. A row
   * that lost its file (deleted while the update was in effect) ends.
   */
  async tellAll(): Promise<void> {
    const r = await this.row();
    if (!r) return;
    if (!r.firmwareId && r.action !== NONE) {
      this.log.warn(`update process ${r.processId} has no file any more: ended`);
      await this.end(r);
    } else {
      await this.publishAll(r);
    }
  }

  private async publishAll(r: UpdateControlRow): Promise<void> {
    for (const code of await this.codes()) await this.publish(code, r);
  }

  private async publish(code: string, r: UpdateControlRow): Promise<void> {
    // Its file is gone: "none", retained like any other. An empty message
    // would only clear the topic; a gateway away now would keep the old one.
    if (!r.firmwareId) {
      const none = { processId: r.processId, imageId: 0, length: 0, action: NONE };
      this.publisher.publishUpdateControl(code, none);
      return;
    }
    const f = await this.head(r.firmwareId);
    this.publisher.publishUpdateControl(code, {
      processId: r.processId,
      imageId: f.imageId,
      length: f.size - 24, // the file's Length field: after its 24-octet header (4.2)
      action: r.action,
    });
  }

  /** A gateway added: the file (while an update runs) and the control. */
  async toGateway(gatewayId: string): Promise<void> {
    const r = await this.row();
    const [code] = await this.codes(gatewayId);
    if (!r || !code) return;
    if (offersFile(r)) this.publisher.publishUpdateFile(code, await this.data(r.firmwareId));
    await this.publish(code, r);
  }
}

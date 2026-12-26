// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

import {
  BadRequestException,
  ConflictException,
  Inject,
  Injectable,
  Logger,
  NotFoundException,
} from '@nestjs/common';
import { type FirmwareImage, HW_MODELS_BY_CODE } from '@opennrplus/shared';
import { desc, eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type FirmwareImageRow, firmwareImages } from '../db/schema/firmware-images.js';
import { OtaFileError, readOtaFile } from './ota-file.js';
import { UpdateControlService } from './update-control.service.js';
import { keptBecause } from './update-in-effect.js';

function toImage(r: Omit<FirmwareImageRow, 'data'>): FirmwareImage {
  return {
    id: r.id,
    hwModel: r.hwModel,
    version: r.version,
    size: r.size,
    imageLength: r.imageLength,
    imageHash: Buffer.from(r.imageHash).toString('hex'),
    imageId: r.imageId,
    vendor: r.vendor,
    note: r.note,
    uploadedAt: r.uploadedAt,
  };
}

const listed = {
  id: firmwareImages.id,
  hwModel: firmwareImages.hwModel,
  version: firmwareImages.version,
  size: firmwareImages.size,
  imageLength: firmwareImages.imageLength,
  imageHash: firmwareImages.imageHash,
  imageId: firmwareImages.imageId,
  vendor: firmwareImages.vendor,
  note: firmwareImages.note,
  uploadedAt: firmwareImages.uploadedAt,
};

/**
 * Node update files (doc/node/update.org): uploaded, checked
 * and kept. A file must be a whole TS 103 874-4 OTA file for a node's
 * hardware model; its contents are encrypted for the product's nodes —
 * the cloud reads only the header in clear.
 */
@Injectable()
export class FirmwareService {
  private readonly log = new Logger('Firmware');

  constructor(
    @Inject(DB) private readonly db: Db,
    @Inject(UpdateControlService) private readonly control: UpdateControlService,
  ) {}

  async list(): Promise<FirmwareImage[]> {
    const rows = await this.db
      .select(listed)
      .from(firmwareImages)
      .orderBy(desc(firmwareImages.uploadedAt));
    return rows.map(toImage);
  }

  async upload(data: Buffer, note: string | null): Promise<FirmwareImage> {
    let f: ReturnType<typeof readOtaFile>;
    try {
      f = readOtaFile(data);
    } catch (err) {
      if (err instanceof OtaFileError) throw new BadRequestException(err.message);
      throw err;
    }
    if (HW_MODELS_BY_CODE[f.hwModel]?.kind !== 'node') {
      throw new BadRequestException(`hardware model ${f.hwModel} is no node model`);
    }
    const [same] = await this.db
      .select({ version: firmwareImages.version })
      .from(firmwareImages)
      .where(eq(firmwareImages.imageHash, f.imageHash));
    if (same) throw new ConflictException(`this image is here already (${same.version})`);
    const [row] = await this.db
      .insert(firmwareImages)
      .values({
        hwModel: f.hwModel,
        version: f.version,
        size: f.size,
        imageLength: f.imageLength,
        imageHash: f.imageHash,
        imageId: f.imageId,
        vendor: f.vendor,
        note,
        data,
      })
      .returning(listed);
    if (!row) throw new Error('update file not stored');
    this.log.log(`update file ${f.version} for model ${f.hwModel}, ${f.size} octets`);
    return toImage(row);
  }

  /**
   * Refused (409) while an update needs the file. In turn with the update's
   * own changes: none of them starts with a file that goes meanwhile.
   */
  async remove(id: string): Promise<void> {
    await this.control.exclusive(async () => {
      const why = keptBecause(await this.control.row(), id);
      if (why) throw new ConflictException(why);
      const gone = await this.db
        .delete(firmwareImages)
        .where(eq(firmwareImages.id, id))
        .returning({ id: firmwareImages.id });
      if (gone.length === 0) throw new NotFoundException('no such update file');
    });
  }
}

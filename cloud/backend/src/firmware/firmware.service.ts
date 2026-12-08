// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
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
import { ImageError, readMcubootImage } from './mcuboot-image.js';

function toImage(r: Omit<FirmwareImageRow, 'data'>): FirmwareImage {
  return {
    id: r.id,
    hwModel: r.hwModel,
    version: r.version,
    size: r.size,
    imageHash: Buffer.from(r.imageHash).toString('hex'),
    keyHash: r.keyHash ? Buffer.from(r.keyHash).toString('hex') : null,
    note: r.note,
    uploadedAt: r.uploadedAt,
  };
}

const listed = {
  id: firmwareImages.id,
  hwModel: firmwareImages.hwModel,
  version: firmwareImages.version,
  size: firmwareImages.size,
  imageHash: firmwareImages.imageHash,
  keyHash: firmwareImages.keyHash,
  note: firmwareImages.note,
  uploadedAt: firmwareImages.uploadedAt,
};

/**
 * Node firmware images (plan 7.1d, doc/node/update.org): uploaded,
 * checked and kept. An image must be a whole, signed MCUboot image that
 * names a node's hardware model; its signature is the node's MCUboot's
 * to check.
 */
@Injectable()
export class FirmwareService {
  private readonly log = new Logger('Firmware');

  constructor(@Inject(DB) private readonly db: Db) {}

  async list(): Promise<FirmwareImage[]> {
    const rows = await this.db
      .select(listed)
      .from(firmwareImages)
      .orderBy(desc(firmwareImages.uploadedAt));
    return rows.map(toImage);
  }

  async upload(data: Buffer, note: string | null): Promise<FirmwareImage> {
    let img: ReturnType<typeof readMcubootImage>;
    try {
      img = readMcubootImage(data);
    } catch (err) {
      if (err instanceof ImageError) throw new BadRequestException(err.message);
      throw err;
    }
    if (img.hwModel == null) {
      throw new BadRequestException(
        'the image names no hardware model (TLV 0xa0): build it with the node firmware',
      );
    }
    if (HW_MODELS_BY_CODE[img.hwModel]?.kind !== 'node') {
      throw new BadRequestException(`hardware model ${img.hwModel} is no node model`);
    }
    const [same] = await this.db
      .select({ version: firmwareImages.version })
      .from(firmwareImages)
      .where(eq(firmwareImages.imageHash, img.imageHash));
    if (same) throw new ConflictException(`this image is here already (${same.version})`);
    const [row] = await this.db
      .insert(firmwareImages)
      .values({
        hwModel: img.hwModel,
        version: img.version,
        size: img.size,
        imageHash: img.imageHash,
        keyHash: img.keyHash,
        note,
        data,
      })
      .returning(listed);
    if (!row) throw new Error('image not stored');
    this.log.log(`image ${img.version} for model ${img.hwModel}, ${img.size} octets`);
    return toImage(row);
  }

  async remove(id: string): Promise<void> {
    const gone = await this.db
      .delete(firmwareImages)
      .where(eq(firmwareImages.id, id))
      .returning({ id: firmwareImages.id });
    if (gone.length === 0) throw new NotFoundException('no such image');
  }
}

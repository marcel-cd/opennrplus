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
import { espChipName, type GatewayImage } from '@opennrplus/shared';
import { desc, eq } from 'drizzle-orm';
import type { Db } from '../db/client.js';
import { DB } from '../db/db.module.js';
import { type GatewayImageRow, gatewayImages } from '../db/schema/gateway-images.js';
import { GatewayImageError, readGatewayImage } from './gateway-image-file.js';

const listed = {
  id: gatewayImages.id,
  version: gatewayImages.version,
  project: gatewayImages.project,
  chipId: gatewayImages.chipId,
  size: gatewayImages.size,
  sha256: gatewayImages.sha256,
  uploadedAt: gatewayImages.uploadedAt,
};

function toImage({ chipId, ...r }: Omit<GatewayImageRow, 'data'>): GatewayImage {
  return { ...r, chip: espChipName(chipId), sha256: Buffer.from(r.sha256).toString('hex') };
}

/**
 * Gateway images (rule U1, doc/gateway/update.org): uploaded, checked
 * and kept until the operator deletes them.
 */
@Injectable()
export class GatewayImagesService {
  private readonly log = new Logger('GatewayImages');

  constructor(@Inject(DB) private readonly db: Db) {}

  async list(): Promise<GatewayImage[]> {
    const rows = await this.db
      .select(listed)
      .from(gatewayImages)
      .orderBy(desc(gatewayImages.uploadedAt));
    return rows.map(toImage);
  }

  /** The image with its file, to send it. */
  async get(id: string): Promise<GatewayImageRow> {
    const [row] = await this.db.select().from(gatewayImages).where(eq(gatewayImages.id, id));
    if (!row) throw new NotFoundException('no such gateway image');
    return row;
  }

  async upload(data: Buffer): Promise<GatewayImage> {
    let f: ReturnType<typeof readGatewayImage>;
    try {
      f = readGatewayImage(data);
    } catch (err) {
      if (err instanceof GatewayImageError) throw new BadRequestException(err.message);
      throw err;
    }
    const [same] = await this.db
      .select({ version: gatewayImages.version })
      .from(gatewayImages)
      .where(eq(gatewayImages.sha256, f.sha256));
    if (same) throw new ConflictException(`this image is here already (${same.version})`);
    const [row] = await this.db
      .insert(gatewayImages)
      .values({
        version: f.version,
        project: f.project,
        chipId: f.chipId,
        size: f.size,
        sha256: f.sha256,
        data,
      })
      .returning(listed);
    if (!row) throw new Error('gateway image not stored');
    this.log.log(`gateway image ${f.version} for ${espChipName(f.chipId)}, ${f.size} octets`);
    return toImage(row);
  }

  async remove(id: string): Promise<void> {
    const gone = await this.db
      .delete(gatewayImages)
      .where(eq(gatewayImages.id, id))
      .returning({ id: gatewayImages.id });
    if (gone.length === 0) throw new NotFoundException('no such gateway image');
  }
}

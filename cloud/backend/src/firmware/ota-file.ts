// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * A node's update file (doc/node/update.org, "The update file"): TS 103
 * 874-4's OTA file header (4.2), then the software image file — a header
 * in clear and the MCUboot image compressed and encrypted under the
 * product's key. The cloud reads only what is in clear; it holds no key.
 */
export interface OtaFile {
  /** The product's UUID (Vendor ID type 0x02, Table 4.2-2). */
  vendor: string;
  /** OTA Software Image ID: CRC-16 of the software image file (4.2). */
  imageId: number;
  /** The hardware model's number (hw-models.ts). */
  hwModel: number;
  /** major.minor.revision+build of the MCUboot image inside. */
  version: string;
  /** The MCUboot image's length unpacked (what a second slot must hold). */
  imageLength: number;
  /** MCUboot's SHA-256 of the image inside. */
  imageHash: Buffer;
  /** The file's length. */
  size: number;
}

const OTA_HEADER_LEN = 24; // version 1, length 4, image ID 2, vendor type 1, UUID 16
const CLEAR_LEN = 58; // format 1, model 1, version 8, length 4, hash 32, nonce 12
const TAG_LEN = 16;
const VENDOR_UUID = 0x02;
const FORMAT = 1;

export class OtaFileError extends Error {}

/** TS 103 636-3 6.1.2: gCRC16(D) = D^16 + D^12 + D^5 + 1, no initial value. */
export function crc16(data: Uint8Array): number {
  let crc = 0;
  for (const b of data) {
    crc ^= b << 8;
    for (let i = 0; i < 8; i++)
      crc = crc & 0x8000 ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff;
  }
  return crc;
}

function uuidText(b: Buffer): string {
  const h = b.toString('hex');
  return `${h.slice(0, 8)}-${h.slice(8, 12)}-${h.slice(12, 16)}-${h.slice(16, 20)}-${h.slice(20)}`;
}

/** Reads and checks an update file; throws OtaFileError with the reason. */
export function readOtaFile(buf: Buffer): OtaFile {
  if (buf.length < OTA_HEADER_LEN + CLEAR_LEN + TAG_LEN) {
    throw new OtaFileError('too short for an update file: upload the .ota file of the build');
  }
  if (buf.readUInt8(0) !== 0) throw new OtaFileError('not an update file (OTA header version)');
  const length = buf.readUInt32BE(1);
  const imageId = buf.readUInt16BE(5);
  if (buf.readUInt8(7) !== VENDOR_UUID) throw new OtaFileError('vendor ID is not a UUID');
  const body = buf.subarray(OTA_HEADER_LEN);
  if (body.length !== length) throw new OtaFileError('the length in the header does not match');
  if (crc16(body) !== imageId)
    throw new OtaFileError('the image ID does not match: a damaged file');
  if (body.readUInt8(0) !== FORMAT)
    throw new OtaFileError(`unknown file format ${body.readUInt8(0)}`);
  return {
    vendor: uuidText(buf.subarray(8, 24)),
    imageId,
    hwModel: body.readUInt8(1),
    version: `${body.readUInt8(2)}.${body.readUInt8(3)}.${body.readUInt16BE(4)}+${body.readUInt32BE(6)}`,
    imageLength: body.readUInt32BE(10),
    imageHash: Buffer.from(body.subarray(14, 46)),
    size: buf.length,
  };
}

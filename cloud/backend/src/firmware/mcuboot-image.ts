// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

import { createHash } from 'node:crypto';

/**
 * A signed MCUboot image as `imgtool sign` writes it (MCUboot's
 * bootutil/image.h), read without the signing key: the header, the
 * protected TLVs (signed with the image) and the unprotected ones (the
 * hash, the key's hash, the signature). The cloud cannot check the
 * signature — the node's MCUboot does — but it checks the hash and reads
 * what the image says of itself (doc/node/update.org, plan 7.1a): its
 * version and its hardware model (TLV 0xa0, one octet).
 */
export interface McubootImage {
  /** major.minor.revision+build, as `imgtool dumpinfo` shows it. */
  version: string;
  /** The hardware model's number (hw-models.ts); null: the image names none. */
  hwModel: number | null;
  /** SHA-256 of header, image and protected TLVs: MCUboot's image hash. */
  imageHash: Buffer;
  /** SHA-256 of the public key it was signed with; null: none in the image. */
  keyHash: Buffer | null;
  /** The file's length (what a node's second slot must hold). */
  size: number;
}

const IMAGE_MAGIC = 0x96f3b83d;
const HEADER_SIZE = 32;
const TLV_INFO_MAGIC = 0x6907;
const TLV_PROT_INFO_MAGIC = 0x6908;
const TLV_KEYHASH = 0x01;
const TLV_SHA256 = 0x10;
const TLV_ECDSA_SIG = 0x22;
/** The image's hardware model (impl., MCUboot's vendor range 0xa0–0xfffe). */
export const TLV_HW_MODEL = 0xa0;
/** imgtool's encryption flags (IMAGE_F_ENCRYPTED_*): such an image is not ours. */
const FLAGS_ENCRYPTED = 0x04 | 0x08 | 0x2000;

export class ImageError extends Error {}

/** TLVs of one area: its info header, then type (u16) + length (u16) + value. */
function tlvs(buf: Buffer, off: number, magic: number): { map: Map<number, Buffer>; end: number } {
  if (off + 4 > buf.length || buf.readUInt16LE(off) !== magic) {
    throw new ImageError(`no TLV area (magic 0x${magic.toString(16)}) at ${off}`);
  }
  const end = off + buf.readUInt16LE(off + 2);
  if (end > buf.length) throw new ImageError('TLV area runs past the end of the file');
  const map = new Map<number, Buffer>();
  for (let p = off + 4; p < end; ) {
    if (p + 4 > end) throw new ImageError('a TLV header runs past its area');
    const type = buf.readUInt16LE(p);
    const len = buf.readUInt16LE(p + 2);
    if (p + 4 + len > end) throw new ImageError(`TLV 0x${type.toString(16)} runs past its area`);
    map.set(type, buf.subarray(p + 4, p + 4 + len));
    p += 4 + len;
  }
  return { map, end };
}

/** Reads and checks an image; throws ImageError with the reason. */
export function readMcubootImage(buf: Buffer): McubootImage {
  if (buf.length < HEADER_SIZE || buf.readUInt32LE(0) !== IMAGE_MAGIC) {
    throw new ImageError('not an MCUboot image (no header magic): upload the signed image');
  }
  const hdrSize = buf.readUInt16LE(8);
  const protSize = buf.readUInt16LE(10);
  const imgSize = buf.readUInt32LE(12);
  const flags = buf.readUInt32LE(16);
  const version =
    `${buf.readUInt8(20)}.${buf.readUInt8(21)}.${buf.readUInt16LE(22)}` +
    `+${buf.readUInt32LE(24)}`;
  if (flags & FLAGS_ENCRYPTED) throw new ImageError('an encrypted image is not supported');
  const bodyEnd = hdrSize + imgSize;
  if (hdrSize < HEADER_SIZE || bodyEnd > buf.length) {
    throw new ImageError('header sizes do not fit the file');
  }

  let hwModel: number | null = null;
  let off = bodyEnd;
  if (protSize > 0) {
    const prot = tlvs(buf, off, TLV_PROT_INFO_MAGIC);
    if (prot.end - off !== protSize) throw new ImageError('protected TLV size does not match');
    const m = prot.map.get(TLV_HW_MODEL);
    if (m && m.length !== 1) throw new ImageError('hardware model TLV is not one octet');
    hwModel = m ? (m[0] ?? null) : null;
    off = prot.end;
  }
  const un = tlvs(buf, off, TLV_INFO_MAGIC);
  const hash = un.map.get(TLV_SHA256);
  if (hash?.length !== 32) throw new ImageError('no SHA-256 in the image');
  const actual = createHash('sha256').update(buf.subarray(0, off)).digest();
  if (!actual.equals(hash)) throw new ImageError('the image hash does not match: a damaged file');
  if (!un.map.has(TLV_ECDSA_SIG)) throw new ImageError('the image is not signed (no ECDSA P-256)');
  const key = un.map.get(TLV_KEYHASH);
  return {
    version,
    hwModel,
    imageHash: hash,
    keyHash: key && key.length === 32 ? key : null,
    size: buf.length,
  };
}

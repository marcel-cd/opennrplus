#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
"""The update file of a node (doc/node/update.org, "The update file").

  onrp_ota.py keygen KEYFILE                   a new update key (AES-128), once per product
  onrp_ota.py pack IMAGE OUT --key KEYFILE --vendor UUID
                                               a signed MCUboot image -> the update file
  onrp_ota.py info FILE                        what an update file says (no key needed)

The file is TS 103 874-4's OTA file: its header (4.2), then the software image
file: a header in clear (model, version, length, hash, nonce) and the MCUboot
image compressed with LZMA2 and encrypted with AES-128-GCM. The key never
leaves the key file; it is printed only as its check value (KCV).
"""

import argparse
import hashlib
import lzma
import os
import struct
import sys
import uuid

from cryptography.hazmat.primitives.ciphers.aead import AESGCM

OTA_HEADER_VERSION = 0
VENDOR_UUID = 0x02          # TS 103 874-4 Table 4.2-2
FORMAT = 1                  # the software image file's layout (impl.)
DICT_SIZE = 8 * 1024        # LZMA2 dictionary: what the node unpacks with
# LZMA properties (nrf_compress reads them): lp 1 for Thumb code, two
# octets aligned; lc + lp = 1 keeps the node's table at 7 KB (16 KB with
# lc 3), and the file comes out a little smaller than with lc 3.
LC, LP, PB = 0, 1, 2
CLEAR_FMT = ">BB BBHI I 32s 12s"   # format, model, version, length, hash, nonce
CLEAR_LEN = struct.calcsize(CLEAR_FMT)
OTA_HDR_FMT = ">BIHB16s"           # version, length, image ID, vendor type, UUID
OTA_HDR_LEN = struct.calcsize(OTA_HDR_FMT)
TAG_LEN = 16

IMAGE_MAGIC = 0x96F3B83D
TLV_INFO, TLV_PROT_INFO, TLV_SHA256, TLV_HW_MODEL = 0x6907, 0x6908, 0x10, 0xA0


def crc16(data: bytes) -> int:
    """TS 103 636-3 6.1.2, gCRC16(D) = D^16 + D^12 + D^5 + 1, no initial value."""
    crc = 0
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc


def mcuboot_facts(img: bytes):
    """Version, hardware model (TLV 0xa0) and image hash of a signed image."""
    if len(img) < 32 or struct.unpack_from("<I", img, 0)[0] != IMAGE_MAGIC:
        sys.exit("not a signed MCUboot image (zephyr.signed.bin)")
    hdr_size, prot_size, img_size = struct.unpack_from("<HHI", img, 8)
    ver = struct.unpack_from("<BBHI", img, 20)
    off, model, digest = hdr_size + img_size, None, None
    for magic in (TLV_PROT_INFO, TLV_INFO):
        if magic == TLV_PROT_INFO and prot_size == 0:
            continue
        m, total = struct.unpack_from("<HH", img, off)
        if m != magic:
            sys.exit(f"no TLV area 0x{magic:04x}")
        p, end = off + 4, off + total
        while p < end:
            t, n = struct.unpack_from("<HH", img, p)
            v = img[p + 4:p + 4 + n]
            if t == TLV_HW_MODEL and n == 1:
                model = v[0]
            if t == TLV_SHA256:
                digest = v
            p += 4 + n
        off = end
    if model is None or digest is None:
        sys.exit("the image names no hardware model (TLV 0xa0) or has no SHA-256")
    if hashlib.sha256(img[:hdr_size + img_size + prot_size]).digest() != digest:
        sys.exit("the image hash does not match: a damaged file")
    return ver, model, digest


def lzma2(data: bytes) -> bytes:
    """Raw LZMA2 with the two-octet header nrf_compress reads."""
    filt = [{"id": lzma.FILTER_LZMA2, "preset": 9, "dict_size": DICT_SIZE,
             "lc": LC, "lp": LP, "pb": PB}]
    # Dictionary size code as LZMA2 writes it: (2 | (i & 1)) << (i / 2 + 11).
    code = next(i for i in range(40) if DICT_SIZE <= ((2 | (i & 1)) << (i // 2 + 11)))
    return bytes([code, (PB * 5 + LP) * 9 + LC]) + lzma.compress(
        data, format=lzma.FORMAT_RAW, filters=filt)


def read_key(path: str) -> bytes:
    key = bytes.fromhex(open(path).read().strip())
    if len(key) != 16:
        sys.exit(f"{path}: not an AES-128 key (32 hex digits)")
    return key


def kcv(key: bytes) -> str:
    """Key check value: the first 3 octets of AES-GCM over nothing (impl.)."""
    return AESGCM(key).encrypt(bytes(12), b"", b"KCV")[:3].hex()


def cmd_keygen(a):
    if os.path.exists(a.keyfile):
        sys.exit(f"{a.keyfile} exists: an update key is made once per product")
    os.makedirs(os.path.dirname(os.path.abspath(a.keyfile)), exist_ok=True)
    key = os.urandom(16)
    fd = os.open(a.keyfile, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(key.hex() + "\n")
    print(f"new update key {a.keyfile}, KCV {kcv(key)} — keep it")


def cmd_pack(a):
    img = open(a.image, "rb").read()
    (major, minor, rev, build), model, digest = mcuboot_facts(img)
    key, nonce = read_key(a.key), os.urandom(12)
    clear = struct.pack(CLEAR_FMT, FORMAT, model, major, minor, rev, build,
                        len(img), digest, nonce)
    sealed = AESGCM(key).encrypt(nonce, lzma2(img), clear)  # ciphertext || tag
    body = clear + sealed
    head = struct.pack(OTA_HDR_FMT, OTA_HEADER_VERSION, len(body), crc16(body),
                       VENDOR_UUID, uuid.UUID(a.vendor).bytes)
    with open(a.out, "wb") as f:
        f.write(head + body)
    print(f"{a.out}: model {model}, {major}.{minor}.{rev}+{build}, image {len(img)} "
          f"-> file {len(head) + len(body)} octets ({100 * len(body) // len(img)} %), "
          f"image ID 0x{crc16(body):04x}, key KCV {kcv(key)}")


def cmd_info(a):
    data = open(a.file, "rb").read()
    ver, length, image_id, vtype, vendor = struct.unpack_from(OTA_HDR_FMT, data, 0)
    body = data[OTA_HDR_LEN:]
    fmt, model, major, minor, rev, build, img_len, digest, _ = struct.unpack_from(
        CLEAR_FMT, body, 0)
    ok = len(body) == length and crc16(body) == image_id
    print(f"OTA header v{ver}, vendor type {vtype} {uuid.UUID(bytes=vendor)}, "
          f"length {length}, image ID 0x{image_id:04x} {'ok' if ok else 'WRONG'}")
    print(f"format {fmt}, model {model}, version {major}.{minor}.{rev}+{build}, "
          f"image {img_len} octets, hash {digest.hex()[:16]}…")
    return 0 if ok else 1


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    k = sub.add_parser("keygen")
    k.add_argument("keyfile")
    p = sub.add_parser("pack")
    p.add_argument("image")
    p.add_argument("out")
    p.add_argument("--key", required=True)
    p.add_argument("--vendor", required=True, help="the product's UUID")
    i = sub.add_parser("info")
    i.add_argument("file")
    a = ap.parse_args()
    return {"keygen": cmd_keygen, "pack": cmd_pack, "info": cmd_info}[a.cmd](a) or 0


if __name__ == "__main__":
    sys.exit(main())

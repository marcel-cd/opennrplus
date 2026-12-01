#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0

"""Lab provisioning of a node (plan 01, 5.1; doc/node/identity.md).

Over the node's shell: read its EUI-64 (the chip's), generate its
PSK_JRC, write the identity once (`id set`, shell echo off), compare the
check value; then register serial, EUI-64, PSK and hardware model at the
cloud's lab registry. The PSK is never printed and never written to a
file; it lives in the node and in the cloud only.

  onrp_provision.py [--port PORT] [--serial DNR-…] [--cloud URL] [--env FILE]

The node runs the OpenNR+ node firmware (flashed before). Needs pyserial
and cryptography.
"""

import argparse
import glob
import os
import re
import secrets
import sys

from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes

# Its own folder, also under `python3 -I`.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from node_shell import NodeShell, ShellError
from registry import Registry, RegistryError

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../../.."))
RE_HAVE = re.compile(
    r"identity EUI-64 ([0-9a-f]{16}) serial (DNR-[A-Z0-9]+) hw (\d+) psk-check ([0-9a-f]{6}/[0-9a-f]{6})"
)
RE_NONE = re.compile(r"identity none chip-EUI-64 ([0-9a-f]{16}) hw (\d+)")
RE_STORED = re.compile(r"identity stored psk-check ([0-9a-f]{6}/[0-9a-f]{6})")
RE_ERR = re.compile(r"id (set|erase): ([^\r\n]+)")
RE_ERASED = re.compile(r"identity erased")
RE_SERIAL = re.compile(r"^DNR-[A-Z0-9]{1,12}$")


def kcv(key16):
    """AES-128(key, 0^128), 3 octets: what the node prints."""
    enc = Cipher(algorithms.AES(bytes(key16)), modes.ECB()).encryptor()
    return (enc.update(bytes(16)) + enc.finalize())[:3].hex()


def psk_check(psk):
    return kcv(psk[:16]) + "/" + kcv(psk[16:])


def find_port():
    found = sorted(glob.glob("/dev/serial/by-id/*Thingy*91*X*-if01*"))
    if len(found) != 1:
        sys.exit("give --port: no single Thingy:91 X shell port found under /dev/serial/by-id")
    return found[0]


def load_token(env_file):
    if os.environ.get("PLATFORM_ADMIN_TOKEN"):
        return os.environ["PLATFORM_ADMIN_TOKEN"]
    try:
        with open(env_file) as f:
            for line in f:
                if line.startswith("PLATFORM_ADMIN_TOKEN="):
                    return line.split("=", 1)[1].strip()
    except OSError:
        pass
    sys.exit(f"no PLATFORM_ADMIN_TOKEN in the environment or in {env_file}")


def read_identity(sh):
    i, m = sh.command("id", [RE_HAVE, RE_NONE])
    if i == 0:
        return {"have": True, "eui64": m[1], "serial": m[2], "hw": int(m[3]), "check": m[4]}
    return {"have": False, "eui64": m[1], "hw": int(m[2])}


def erase(sh, eui64):
    i, m = sh.command(f"id erase {eui64}", [RE_ERASED, RE_ERR])
    if i != 0:
        raise ShellError(f"id erase refused: {m[2]}")


def provision(sh, reg, args):
    node = read_identity(sh)
    if node["have"]:
        known = reg.find(eui64=node["eui64"])
        if known:
            print(f"already provisioned: {known['serial']}, EUI-64 {known['eui64']}, "
                  f"PSK check {node['check']}, registry {known['claimState']}")
            return 0
        if not args.force:
            print(f"the node holds identity {node['serial']} / {node['eui64']}, which the cloud "
                  "does not know; --force erases it on the node and provisions it again")
            return 2
        erase(sh, node["eui64"])
        node = read_identity(sh)

    eui64 = node["eui64"]
    serial = args.serial or "DNR-" + eui64[-8:].upper()
    if not RE_SERIAL.match(serial):
        sys.exit(f"serial {serial}: DNR- and 1..12 of [A-Z0-9]")
    hw = args.hw_model or node["hw"]
    if not hw:
        sys.exit("the firmware does not know its hardware model: give --hw-model")
    for clash in (reg.find(eui64=eui64), reg.find(serial=serial)):
        if clash:
            sys.exit(f"the registry has {clash['serial']} / {clash['eui64']} already "
                     "(factory-cli node-delete --serial … to start over)")

    psk = bytearray(secrets.token_bytes(32))
    psk_hex = psk.hex()
    want = psk_check(psk)
    try:
        i, m = sh.secret_command(f"id set {eui64} {serial} {psk_hex}", psk_hex,
                                 [RE_STORED, RE_ERR])
        if i != 0:
            raise ShellError(f"id set refused: {m[2]}")
        if m[1] != want:
            erase(sh, eui64)
            raise ShellError(f"check value {m[1]} from the node, {want} expected: erased again")
        try:
            entry = reg.register(serial, eui64, psk_hex, hw)
        except RegistryError:
            erase(sh, eui64)  # the node must not keep a PSK the cloud does not know
            raise
    finally:
        psk[:] = bytes(len(psk))
    print(f"provisioned {serial}: EUI-64 {eui64}, hardware model {hw}, PSK check {want}, "
          f"registry {entry['claimState']}")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--port", help="the node's shell port (default: the Thingy:91 X's)")
    ap.add_argument("--serial", help="DNR-… (default: DNR- and the EUI-64's last 8 hex digits)")
    ap.add_argument("--hw-model", type=int, help="override the firmware's hardware model code")
    ap.add_argument("--cloud", default="http://localhost:3000")
    ap.add_argument("--env", default=os.path.join(REPO, "cloud/.env"),
                    help="file with PLATFORM_ADMIN_TOKEN (or set it in the environment)")
    ap.add_argument("--force", action="store_true",
                    help="erase an identity the cloud does not know and provision again")
    args = ap.parse_args()

    reg = Registry(args.cloud, load_token(args.env))
    try:
        with NodeShell(args.port or find_port()) as sh:
            return provision(sh, reg, args)
    except (ShellError, RegistryError) as e:
        print(f"failed: {e}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

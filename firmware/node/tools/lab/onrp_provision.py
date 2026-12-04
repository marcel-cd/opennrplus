#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0

"""Register a node as Known at the cloud (plan 01, 5.1; doc/node/identity.org).

The node made its key pair at its first start. Over its shell: read its
EUI-64 and public key (no secret), set its serial if it has none, then
register serial, EUI-64, public key and hardware model at the cloud's
lab registry. A Known node joins without the operator's approval
(doc/architecture.org J2).

  onrp_provision.py [--port PORT] [--serial DNR-…] [--cloud URL] [--env FILE]

The node runs the OpenNR+ node firmware (flashed before). Needs pyserial.
"""

import argparse
import glob
import hashlib
import os
import re
import sys

# Its own folder, also under `python3 -I`.
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from node_shell import NodeShell, ShellError
from registry import Registry, RegistryError

REPO = os.path.abspath(os.path.join(os.path.dirname(__file__), "../../../.."))
RE_ID = re.compile(
    r"identity EUI-64 ([0-9a-f]{16}) key ([0-9a-f]{32}) serial (DNR-[A-Z0-9]+|-) hw (\d+)")
RE_NOKEY = re.compile(r"identity EUI-64 ([0-9a-f]{16}) key none")
RE_PUB = re.compile(r"identity public ([0-9a-f]{128})")
RE_SERIAL_OK = re.compile(r"identity serial (DNR-[A-Z0-9]+) stored")
RE_ERR = re.compile(r"id (serial|pub): ([^\r\n]+)")
RE_SERIAL = re.compile(r"^DNR-[A-Z0-9]{1,12}$")


def fingerprint(pub_hex):
    """What the node shows: SHA-256(x || y), the first 16 octets."""
    return hashlib.sha256(bytes.fromhex(pub_hex)).hexdigest()[:32]


def group(h):
    return " ".join(h[i:i + 4] for i in range(0, len(h), 4))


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


def read_node(sh):
    i, m = sh.command("id", [RE_ID, RE_NOKEY])
    if i == 1:
        raise ShellError("the node has no key pair (a firmware without the identity store?)")
    node = {"eui64": m[1], "fp": m[2], "serial": None if m[3] == "-" else m[3], "hw": int(m[4])}
    i, m = sh.command("id pub", [RE_PUB, RE_ERR])
    if i != 0:
        raise ShellError(f"id pub refused: {m[2]}")
    node["pub"] = m[1]
    if fingerprint(node["pub"]) != node["fp"]:
        raise ShellError("the public key does not match the fingerprint the node shows")
    return node


def provision(sh, reg, args):
    node = read_node(sh)
    eui64, pub, fp = node["eui64"], node["pub"], node["fp"]

    known = reg.find(eui64=eui64)
    if known:
        if known.get("publicKeyHex") == pub:
            print(f"already provisioned: {known['serial']}, EUI-64 {eui64}, key {group(fp)}, "
                  f"registry {known['claimState']}")
            return 0
        print(f"the registry has {known['serial']} for EUI-64 {eui64} with "
              f"{'another key' if known.get('publicKeyHex') else 'no key'}: remove it with "
              f"factory-cli node-delete --serial {known['serial']}, then run again")
        return 2

    serial = node["serial"] or args.serial or "DNR-" + eui64[-8:].upper()
    if args.serial and node["serial"] and args.serial != node["serial"]:
        sys.exit(f"the node's serial is {node['serial']} already (id renew to start over)")
    if not RE_SERIAL.match(serial):
        sys.exit(f"serial {serial}: DNR- and 1..12 of [A-Z0-9]")
    hw = args.hw_model or node["hw"]
    if not hw:
        sys.exit("the firmware does not know its hardware model: give --hw-model")
    clash = reg.find(serial=serial)
    if clash:
        sys.exit(f"the registry has {serial} already, for EUI-64 {clash['eui64']}")

    if node["serial"] is None:
        i, m = sh.command(f"id serial {serial}", [RE_SERIAL_OK, RE_ERR])
        if i != 0:
            raise ShellError(f"id serial refused: {m[2]}")

    entry = reg.register(serial, eui64, pub, hw)
    print(f"provisioned {serial}: EUI-64 {eui64}, hardware model {hw}, key {group(fp)}, "
          f"registry {entry['claimState']}")
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--port", help="the node's shell port (default: the Thingy:91 X's)")
    ap.add_argument("--serial", help="DNR-… for a node without one "
                                     "(default: DNR- and the EUI-64's last 8 hex digits)")
    ap.add_argument("--hw-model", type=int, help="override the firmware's hardware model code")
    ap.add_argument("--cloud", default="http://localhost:3000")
    ap.add_argument("--env", default=os.path.join(REPO, "cloud/.env"),
                    help="file with PLATFORM_ADMIN_TOKEN (or set it in the environment)")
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

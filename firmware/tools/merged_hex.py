#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
"""One hex file of everything `west flash` writes for a sysbuild build.

  merged_hex.py BUILD_DIR      writes BUILD_DIR/merged.hex

The images in the order west flashes them (BUILD_DIR/domains.yaml,
flash_order), each with the hex file its runner flashes (the image's
zephyr/runners.yaml, hex_file): bootloaders, the signed application, the
provisioning data. Where two overlap, the later one wins, as on the chip.
For the Makefiles' flashing with nrfutil and the gateway's release.
"""

import os
import sys

import yaml
from intelhex import IntelHex


def image_hex(build_dir):
    with open(os.path.join(build_dir, "zephyr", "runners.yaml")) as f:
        hex_file = yaml.safe_load(f)["config"]["hex_file"]
    return os.path.normpath(os.path.join(build_dir, "zephyr", hex_file))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    top = sys.argv[1]
    with open(os.path.join(top, "domains.yaml")) as f:
        domains = yaml.safe_load(f)
    dirs = {d["name"]: d["build_dir"] for d in domains["domains"]}
    merged = IntelHex()
    for name in domains["flash_order"]:
        part = IntelHex(image_hex(dirs[name]))
        merged.merge(part, overlap="replace")
    merged.write_hex_file(os.path.join(top, "merged.hex"))


if __name__ == "__main__":
    main()

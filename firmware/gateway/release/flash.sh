#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Flashes a gateway with a release's images (`make flash`): the radio,
# then the host, both from one commit. The images come from GitHub into
# the setup folder, once, or from IMAGES. The host keeps its settings and
# its cloud (its nvs partition is not written; `make erase` before: as new).
#
#   release/flash.sh <host port> <radio J-Link serial>
#   RELEASE, RELEASE_URL, ESPTOOL from the Makefile; IMAGES: a folder that
#   release/build.sh made, instead of a download
set -euo pipefail

port=$1 probe=$2
name=onrp-gateway-$RELEASE
sdk=${ONRP_SDK_DIR:-$HOME/.opennrplus}

die() { printf 'flash: %s\n' "$*" >&2; exit 1; }

if [ -n "${IMAGES:-}" ]; then
	d=$IMAGES
else
	d=$sdk/gateway/$name
	if [ ! -f "$d/radio/merged.hex" ]; then
		url=$RELEASE_URL/gateway%2F$RELEASE/$name.tar.gz
		echo "Gateway $RELEASE from $url"
		mkdir -p "$sdk/gateway"
		curl -fsSL --retry 3 -o "$d.part" "$url" ||
			die "no gateway release $RELEASE there (others: RELEASE=<version>)"
		mv "$d.part" "$d.tar.gz"
		tar -C "$sdk/gateway" -xzf "$d.tar.gz"
	fi
fi
[ -f "$d/host/flash_args" ] && [ -f "$d/radio/merged.hex" ] || die "no gateway images in $d"
head -2 "$d/README.txt"

host() { "$ESPTOOL" --chip esp32 -p "$port" -b 460800 --before default-reset "$@"; }

# The host waits in its bootloader while the radio is flashed: running, it
# resets a radio it has not heard for 6 s (slip_supervise.c), also one half
# erased, and that one comes up locked. Radio refused: the host runs again.
echo "Host: $port, held while the radio is flashed"
host --after no-reset flash-id >/dev/null || die "the host does not answer on $port"
trap 'host --after hard-reset flash-id >/dev/null 2>&1 || true' EXIT

# As `west flash` does it: only what the image covers, read back, reset.
echo "Radio: J-Link $probe"
nrfutil device program --firmware "$d/radio/merged.hex" --serial-number "$probe" \
	--options chip_erase_mode=ERASE_RANGES_TOUCHED_BY_FIRMWARE,verify=VERIFY_READ,reset=RESET_PIN ||
	die "the radio refused it: make radio-recover, then again (a locked DK)"

# As `idf.py flash` does it: the files and places of flash_args.
echo "Host: $port"
cd "$d/host"
host --after hard-reset write-flash "@flash_args"
trap - EXIT
echo "Both flashed. A gateway that ran before keeps its key, network and cloud (make erase first: as new)."
echo "The gateway looks for its cloud: doc/getting-started/first-network.org"

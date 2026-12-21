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
#   RELEASE, RELEASE_URL, RELEASE_BOARD (olimex, reva), HOST_TARGET (the
#   host's chip), ESPTOOL from the Makefile; IMAGES: a folder that
#   release/build.sh made, instead of a download
set -euo pipefail

port=$1 probe=$2
name=onrp-gateway-$RELEASE-$RELEASE_BOARD
sdk=${ONRP_SDK_DIR:-$HOME/.opennrplus}
. "$(dirname "${BASH_SOURCE[0]}")/host_boot.sh"

die() { printf 'flash: %s\n' "$*" >&2; exit 1; }

# get <archive name>: true when the release has it, unpacked in the setup
# folder.
get() {
	local url=$RELEASE_URL/gateway%2F$RELEASE/$1.tar.gz
	curl -fsSL --retry 3 -o "$sdk/gateway/$1.part" "$url" 2>/dev/null || { rm -f "$sdk/gateway/$1.part"; return 1; }
	echo "Gateway $RELEASE from $url"
	mv "$sdk/gateway/$1.part" "$sdk/gateway/$1.tar.gz"
	tar -C "$sdk/gateway" -xzf "$sdk/gateway/$1.tar.gz"
}

if [ -n "${IMAGES:-}" ]; then
	d=$IMAGES
else
	d=$sdk/gateway/$name
	# The releases before rev A's: the Olimex's only, no board in the name.
	old=$sdk/gateway/onrp-gateway-$RELEASE
	[ "$RELEASE_BOARD" = olimex ] && [ ! -f "$d/radio/merged.hex" ] && [ -f "$old/radio/merged.hex" ] && d=$old
	if [ ! -f "$d/radio/merged.hex" ]; then
		mkdir -p "$sdk/gateway"
		if get "$name"; then :
		elif [ "$RELEASE_BOARD" = olimex ] && get "onrp-gateway-$RELEASE"; then d=$old
		else die "no gateway release $RELEASE for $RELEASE_BOARD there (others: RELEASE=<version>)"
		fi
	fi
fi
[ -f "$d/host/flash_args" ] && [ -f "$d/radio/merged.hex" ] || die "no gateway images in $d"
b=$(sed -n 's/^board *//p' "$d/README.txt")
[ -z "$b" ] || [ "$b" = "$RELEASE_BOARD" ] || die "the images in $d are for $b, not $RELEASE_BOARD (BOARD=)"
head -2 "$d/README.txt"

# The host waits in its bootloader while the radio is flashed: running, it
# resets a radio it has not heard for 6 s (slip_supervise.c), also one half
# erased, and that one comes up locked. Radio refused: the host runs again.
echo "Host: $port, held while the radio is flashed"
host_boot "$ESPTOOL" "$HOST_TARGET" "$port" || die "the host does not answer on $port"
host() { "$ESPTOOL" --chip "$HOST_TARGET" -p "$port" -b 460800 --before "$ONRP_HOST_BEFORE" "$@"; }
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
[ "$ONRP_HOST_BEFORE" = default-reset ] || echo "If the host does not start by itself: press RESET."
echo "The gateway looks for its cloud: doc/getting-started/first-network.org"

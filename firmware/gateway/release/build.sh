#!/usr/bin/env bash
# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The images of a gateway release (`make release`): host and radio from
# the last commit, in a clone of its own — no local settings, keys or
# changes get in — with the default settings file (dev.conf) and the
# host's MODE=dev: a release-mode host needs its maker's own signing key
# and burns eFuses. For each board (the Olimex with the nRF9151 DK, rev A)
# it makes build/release/onrp-gateway-<version>-<board>.tar.gz:
#   host/      what esptool writes, and where (flash_args)
#   radio/     the radio's merged.hex (MCUboot and the radio); not Nordic's
#              modem firmware (its licence forbids passing it on)
#   gateway-<version>-<board>.bin  the update file for the cloud: the host's
#              image with the radio's inside (rule U1, doc/gateway/update.org)
#   licences/  of everything linked in
# The radio's image is signed with the maker's key (RADIO_SIGN_KEY, default
# firmware/gateway/radio/keys/mcuboot.pem of this tree): every release of a
# gateway with the same one, or its radios refuse the next.
# and says the command that puts it on GitHub: that one by hand.
#
#   release/build.sh <version>
set -euo pipefail

version=${1:-}
gw=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
root=$(cd "$gw/../.." && pwd)
sdk=${ONRP_SDK_DIR:-$HOME/.opennrplus}
. "$root/setup/versions"
ncs=$sdk/ncs/$NCS_VERSION
zsdk=$sdk/zephyr-sdk-$ZEPHYR_SDK_VERSION
idf=$sdk/esp-idf/$IDF_VERSION

die() { printf 'release: %s\n' "$*" >&2; exit 1; }

[[ $version =~ ^[0-9]+\.[0-9]+\.[0-9]+(-[0-9a-z.]+)?$ ]] || die "a version like 0.1.0, not '$version'"
git -C "$root" diff-index --quiet HEAD -- ||
	die "nothing built: there are uncommitted changes, and a release is built from the last commit. Commit them, then make release again."
commit=$(git -C "$root" rev-parse HEAD)
sign_key=${RADIO_SIGN_KEY:-$gw/radio/keys/mcuboot.pem}
[ -f "$sign_key" ] || die "no radio signing key at $sign_key: make radio-build makes one (keep it), or RADIO_SIGN_KEY=<path>"

# A fresh folder per build; what an earlier one left goes.
out=$gw/build/release
name=onrp-gateway-$version
src=$out/src
rm -rf "${gw:?}/build/release"
mkdir -p "$out"
git clone -q "$root" "$src"
# Both firmwares take their version from this tag; only the clone has it
# until the release is on GitHub.
if tagged=$(git -C "$src" rev-parse -q --verify "gateway/$version^{commit}"); then
	[ "$tagged" = "$commit" ] || die "gateway/$version is another commit: raise RELEASE in the Makefile"
else
	git -C "$src" tag "gateway/$version"
fi

# board <BOARD> <its name in the release> <host> <radio>: its images, the
# radio first (the host carries its image: make gateway-image), in
# $out/$name-<its name>/ and its archive.
board() {
	local b=$1 rb=$2 d=$out/$name-$2 hb=$src/firmware/gateway/host/build
	rm -f "$src/firmware/gateway/build/gateway-$version.bin"
	for part in radio gateway; do
		target=$part-build; [ "$part" = gateway ] && target=gateway-image
		echo "release: $part of $version for $rb, log $out/$rb-$part.log"
		env -u MAKEFLAGS -u MFLAGS -u MAKELEVEL -u MAKEOVERRIDES ONRP_SDK_DIR="$sdk" \
			make -C "$src/firmware/gateway" "$target" BOARD="$b" CONF=dev HOST_MODE=dev \
			RADIO_SIGN_KEY="$sign_key" \
			>"$out/$rb-$part.log" 2>&1 || { tail -20 "$out/$rb-$part.log" >&2; die "$part for $rb: no build"; }
	done

	# The host's files at the paths its flash_args names; the radio's one file.
	mkdir -p "$d/host" "$d/radio" "$d/licences"
	cp "$hb/flash_args" "$d/host/"
	awk '$1 ~ /^0x/ {print $2}' "$hb/flash_args" | while read -r f; do
		mkdir -p "$d/host/$(dirname "$f")"
		cp "$hb/$f" "$d/host/$f"
	done
	cp "$src/firmware/gateway/radio/build/merged.hex" "$d/radio/"
	cp "$src/firmware/gateway/build/gateway-$version.bin" "$d/gateway-$version-$rb.bin" ||
		die "no gateway-$version.bin for $rb: the host took another version than the tag"
	# The host's symbols, beside the archive and not in it: with them the
	# addresses of a crash a gateway reports become functions and lines.
	# They name this machine's paths, so only GitHub's build publishes them.
	mkdir -p "$out/symbols"
	xz -c -6 "$hb/onrp_gateway_host.elf" >"$out/symbols/gateway-$version-$rb.elf.xz" ||
		die "no symbols for $rb"
	licences "$d"

	cat >"$d/README.txt" <<EOF
OpenNR+ gateway $version
commit    $commit
board     $rb
settings  firmware/conf/dev.conf, host MODE=dev (its shell on, no eFuses)
host      $3
radio     $4, with Nordic's DECT NR+ PHY modem firmware on it (not in
          here: from Nordic)

To flash both, in the repository's firmware/gateway:
  make setup-flash && make flash RELEASE=$version BOARD=$b
To update a gateway from its cloud: gateway-$version-$rb.bin, Updates › Gateways.
Licences: LICENSE, NOTICE, licences/.
EOF

	# Nothing of this machine in the images.
	if find "$d/host" "$d/gateway-$version-$rb.bin" -name '*.bin' -exec strings -n 6 {} + | grep -F "$HOME"; then
		die "a path of this machine in the host's images ($rb)"
	fi
	tar -C "$out" -czf "$d.tar.gz" "$name-$rb"
	echo "release: $d.tar.gz"
}

# licences <folder>: the texts of everything linked in, the tree's own.
licences() {
	local d=$1
	# licence <name> <file>
	licence() { cp "$2" "$d/licences/$1.txt" || die "no licence text for $1: $2"; }
	cp "$src/LICENSE" "$src/NOTICE" "$d/"
	licence radio-nrf-connect-sdk "$ncs/nrf/LICENSE"
	licence radio-mcuboot "$ncs/bootloader/mcuboot/LICENSE"
	licence radio-nrf-modem-library "$ncs/nrfxlib/nrf_modem/license.txt"
	licence radio-nrf-oberon "$ncs/nrfxlib/crypto/nrf_oberon/license.txt"
	licence radio-nrf-cc310 "$ncs/nrfxlib/crypto/nrf_cc310_platform/license.txt"
	licence radio-hal-nordic "$ncs/modules/hal/nordic/zephyr/LICENSE.txt"
	licence radio-zephyr "$ncs/zephyr/LICENSE"
	licence radio-trusted-firmware-m "$ncs/modules/tee/tf-m/trusted-firmware-m/license.rst"
	licence radio-mbedtls "$ncs/modules/crypto/mbedtls/LICENSE"
	licence radio-oberon-psa-crypto "$ncs/modules/crypto/oberon-psa-crypto/LICENSE"
	licence radio-cmsis "$ncs/modules/hal/cmsis_6/LICENSE"
	licence radio-nanopb "$ncs/modules/lib/nanopb/LICENSE.txt"
	licence radio-picolibc "$zsdk/gnu/arm-zephyr-eabi/share/licenses/picolibc/COPYING.picolibc"
	licence radio-gcc-runtime "$zsdk/gnu/arm-zephyr-eabi/share/licenses/gcc/COPYING.RUNTIME"
	licence host-esp-idf "$idf/LICENSE"
	licence host-esp-wifi "$idf/components/esp_wifi/lib/LICENSE"
	licence host-esp-phy "$idf/components/esp_phy/lib/LICENSE"
	licence host-freertos "$idf/components/freertos/FreeRTOS-Kernel/LICENSE.md"
	licence host-lwip "$idf/components/lwip/lwip/COPYING"
	licence host-mbedtls "$idf/components/mbedtls/mbedtls/LICENSE"
	licence host-wpa-supplicant "$idf/components/wpa_supplicant/COPYING"
	licence host-http-parser "$idf/components/http_parser/LICENSE.txt"
	licence host-argtable3 "$idf/components/console/argtable3/LICENSE"
	licence host-linenoise "$idf/components/console/linenoise/LICENSE"
	licence host-picolibc "$idf/components/esp_libc/COPYING.picolibc"
	# The components of this board's host (its chip's: its Ethernet).
	for c in "$src"/firmware/gateway/host/managed_components/*/; do
		licence "host-$(basename "$c")" "$(ls "$c"LICENSE* | head -1)"
	done
}

board dk olimex "Olimex ESP32-POE-WROVER (ESP32-WROVER-E)" "nRF9151 DK"
board reva reva "OpenNR+ gateway board, rev A (ESP32-S3-WROOM-1U-N16R8)" "its nRF9151"

# The release's notes (GitHub's release page).
cat >"$out/notes.txt" <<EOF
OpenNR+ gateway $version, commit $commit. One set of images for each board:

- onrp-gateway-$version-olimex.tar.gz, gateway-$version-olimex.bin: the Olimex
  ESP32-POE-WROVER with the nRF9151 DK as its radio
- onrp-gateway-$version-reva.tar.gz, gateway-$version-reva.bin: the OpenNR+
  gateway board, rev A
- gateway-$version-<board>.elf.xz (GitHub's build only): the host's symbols,
  for the addresses in a crash a gateway reports

To flash, in the repository's firmware/gateway: make setup-flash && make flash
RELEASE=$version (BOARD=reva for rev A). To update a gateway from its cloud:
gateway-$version-<board>.bin, Updates › Gateways; the cloud sends it only to
gateways of that board. Built with firmware/conf/dev.conf, host MODE=dev. Not
in here: Nordic's modem firmware.
EOF

echo "Try it on the bench: make flash IMAGES=$out/$name-olimex (BOARD=reva IMAGES=$out/$name-reva)"
echo "Then to GitHub (the commit pushed before), by the tag: the workflow builds it there"
echo "(.github/workflows/gateway-release.yml, the secret RADIO_SIGN_KEY):"
echo "  git tag gateway/$version $commit && git push origin gateway/$version"
echo "or with these files:"
echo "  gh release create gateway/$version --target $commit --title 'Gateway $version' --notes-file $out/notes.txt \\"
echo "    $out/$name-*.tar.gz $out/$name-*/gateway-$version-*.bin"

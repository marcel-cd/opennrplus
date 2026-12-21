# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The gateway's host into its ROM bootloader, for esptool (sourced by
# release/flash.sh and the Makefile's hold-host). By its USB bridge's
# lines first (esptool's default-reset); where they cannot do it — rev A's
# CP2105 has no DTR until it is set to modem mode (doc/gateway/
# hardware.org, "CP2105") — by hand: BOOT held while RESET is pressed.
#
#   host_boot <esptool> <chip> <port>
#
# Sets ONRP_HOST_BEFORE, esptool's --before for the next calls: the host
# waits in its bootloader then. False: it does not answer.

host_boot() {
	ONRP_HOST_BEFORE=default-reset
	"$1" --chip "$2" -p "$3" -b 460800 --before default-reset --after no-reset flash-id \
		>/dev/null 2>&1 && return 0
	[ -t 0 ] || return 1
	echo "The host does not go into its bootloader by its USB lines (rev A: its CP2105"
	echo "is not in modem mode). Hold BOOT, press RESET, let go of BOOT, then Enter."
	read -r _ || return 1
	ONRP_HOST_BEFORE=no-reset
	"$1" --chip "$2" -p "$3" -b 460800 --before no-reset --after no-reset flash-id >/dev/null 2>&1
}

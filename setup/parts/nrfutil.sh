# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# nrfutil and its device command, for flashing the nRF91. Its J-Link
# library comes from SEGGER's J-Link software on the host.

nrfutil_dir() { printf '%s\n' "$ONRP_SDK_DIR/nrfutil"; }
nrfutil_want() { printf '%s\n' "$NRFUTIL_VERSION device $NRFUTIL_DEVICE_VERSION"; }

nrfutil_install() {
	local a bin=$ONRP_SDK_DIR/bin/nrfutil
	# The download is always the newest; self-upgrade pins the version.
	a=$(fetch "https://files.nordicsemi.com/artifactory/swtools/external/nrfutil/executables/$NRFUTIL_TRIPLE/nrfutil" \
		"nrfutil-$NRFUTIL_TRIPLE")
	install -m 755 "$a" "$bin"
	NRFUTIL_HOME=$(nrfutil_dir)
	export NRFUTIL_HOME
	"$bin" self-upgrade --to-version "$NRFUTIL_VERSION"
	"$bin" install "device=$NRFUTIL_DEVICE_VERSION" --force
}

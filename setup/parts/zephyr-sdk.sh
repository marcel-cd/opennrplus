# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
# SPDX-License-Identifier: Apache-2.0
#
# The Zephyr SDK: the minimal bundle and its ARM toolchain only (nRF91).

zephyr_sdk_dir() { printf '%s\n' "$ONRP_SDK_DIR/zephyr-sdk-$ZEPHYR_SDK_VERSION"; }
zephyr_sdk_want() { printf '%s\n' "$ZEPHYR_SDK_VERSION arm-zephyr-eabi"; }

zephyr_sdk_install() {
	local url=https://github.com/zephyrproject-rtos/sdk-ng/releases/download/v$ZEPHYR_SDK_VERSION
	local sdk=zephyr-sdk-${ZEPHYR_SDK_VERSION}_${ZSDK_HOST}_minimal.tar.xz
	local arm=toolchain_${ZSDK_HOST}_arm-zephyr-eabi.tar.xz
	local d a b
	d=$(zephyr_sdk_dir)
	a=$(fetch "$url/$sdk" "$sdk")
	b=$(fetch "$url/$arm" "zephyr-sdk-$ZEPHYR_SDK_VERSION-$arm")
	rm -rf "$d"
	extract "$a" "$ONRP_SDK_DIR"
	extract "$b" "$d"
}

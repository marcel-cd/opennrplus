# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# Emscripten: the simulator compiled to WebAssembly for a web page.

emsdk_dir() { printf '%s\n' "$ONRP_SDK_DIR/emsdk/$EMSDK_VERSION"; }
emsdk_want() { printf '%s\n' "$EMSDK_VERSION"; }

emsdk_install() {
	local d
	d=$(emsdk_dir)
	[ -d "$d/.git" ] || git clone -q --depth 1 --branch "$EMSDK_VERSION" \
		https://github.com/emscripten-core/emsdk.git "$d"
	(cd "$d" && ./emsdk install "$EMSDK_VERSION" && ./emsdk activate "$EMSDK_VERSION" >/dev/null)
}

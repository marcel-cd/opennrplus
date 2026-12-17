# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# esptool in a Python venv of its own: flashes a gateway host with a
# release's images, without ESP-IDF (which brings its own one).

esptool_dir() { printf '%s\n' "$ONRP_SDK_DIR/venv/esptool-$ESPTOOL_VERSION"; }
esptool_want() { printf '%s\n' "$ESPTOOL_VERSION python $PYTHON_VERSION"; }

esptool_install() {
	local venv
	venv=$(esptool_dir)
	[ -x "$venv/bin/python" ] || uv venv -q --python "$PYTHON_VERSION" "$venv"
	uv pip install -q --python "$venv/bin/python" "esptool==$ESPTOOL_VERSION"
}

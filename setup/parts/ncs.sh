# SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
# SPDX-License-Identifier: Apache-2.0
#
# The nRF Connect SDK of setup/west.yml as a west workspace, and the
# Python venv of its builds: west, cmake, ninja and what Zephyr, the SDK
# and MCUboot need to build and test.

ncs_dir() { printf '%s\n' "$ONRP_SDK_DIR/ncs/$NCS_VERSION"; }
ncs_venv() { printf '%s\n' "$ONRP_SDK_DIR/venv/ncs-$NCS_VERSION"; }
ncs_want() {
	printf '%s\n' "$NCS_VERSION west $WEST_VERSION cmake $CMAKE_VERSION ninja $NINJA_VERSION" \
		"manifest $(sum_of "$SETUP_DIR/west.yml")"
}

ncs_install() {
	local ws venv
	ws=$(ncs_dir)
	venv=$(ncs_venv)
	grep -q "revision: $NCS_VERSION\$" "$SETUP_DIR/west.yml" ||
		die "setup/west.yml does not name $NCS_VERSION (setup/versions)"
	[ -x "$venv/bin/python" ] || uv venv -q --seed --python "$PYTHON_VERSION" "$venv"
	uv pip install -q --python "$venv/bin/python" \
		"west==$WEST_VERSION" "cmake==$CMAKE_VERSION" "ninja==$NINJA_VERSION"
	mkdir -p "$ws/manifest"
	cp "$SETUP_DIR/west.yml" "$ws/manifest/west.yml"
	[ -d "$ws/.west" ] || "$venv/bin/west" init -l "$ws/manifest"
	# Shallow: only the pinned revision of each project.
	(cd "$ws" && "$venv/bin/west" update --narrow -o=--depth=1)
	# What building and testing on the PC needs, in the versions the SDK
	# was tested with (requirements-fixed.txt): not Zephyr's extras and
	# linters, not its tools for tests on hardware, not the SDK's docs.
	# From PyPI: requirements-fixed.txt names Nordic's mirror as the
	# index, and the mirror has listed files it then answers with 404.
	local rt=$ONRP_SDK_DIR/cache/zephyr-run-test-$NCS_VERSION.txt
	grep -v -E '^(opencv-python|numpy|pyocd|python-can|spdx-tools)' \
		"$ws/zephyr/scripts/requirements-run-test.txt" >"$rt"
	uv pip install -q --python "$venv/bin/python" --index-url https://pypi.org/simple \
		-c "$ws/nrf/scripts/requirements-fixed.txt" \
		-r "$ws/zephyr/scripts/requirements-base.txt" \
		-r "$ws/zephyr/scripts/requirements-build-test.txt" \
		-r "$rt" \
		-r "$ws/nrf/scripts/requirements-base.txt" \
		-r "$ws/nrf/scripts/requirements-build.txt" \
		-r "$ws/bootloader/mcuboot/scripts/requirements.txt"
}
